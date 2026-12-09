# Tune

A cross-platform DAW (Windows and macOS) with an FL Studio-style workflow and an
Apple-like look. C++20, JUCE + Tracktion Engine, CMake.

## Rules that never bend

- **Audio thread:** no allocation, no locks, no file or network I/O, no logging. Tune's
  own code does not run on the audio thread at all: Tracktion owns the graph. UI reads
  engine state by polling (timers) or through Tracktion's thread-safe accessors.
- **No stubs or fake UI.** A button, menu item or panel exists only once it works.
  Not-yet-built features are absent, not greyed out.
- **Every action is an ApplicationCommand** with a keyboard shortcut (see table below),
  defined once in `MainComponent::getCommandInfo` and performed in `MainComponent::perform`.
  Keep FL Studio's shortcuts where FL has one.
- **Design (Daylight):** Inter for text, JetBrains Mono for every number, Lucide icons, light
  first with a matching dark theme, one accent colour (blue #0A6CFF by default). See "Daylight"
  below.
  Components never hard-code colours or sizes: they read `ui::colours()` and `ui::metrics`.
- **Engine tests** live in `tests/` and run in CI on both platforms. New engine behaviour
  gets a test.
- **Performance is a feature.** Animated UI (meters, playhead) updates from a
  `juce::VBlankAttachment`, only repaints when its value changed, and repaints only its own
  area. Setters that repaint check for a change first. Slow-changing state is polled at
  4-5 Hz. Nothing heavy on the message thread while playing (autosave writes on a thread).
- Non-ASCII text in code uses `juce::String::fromUTF8` (a plain `const char*` with UTF-8
  bytes trips a JUCE assertion).

## Layout

```
CMakeLists.txt          top level: JUCE + Tracktion (submodule), options, Mac deployment target
cmake/                  Dependencies.cmake (ASIO SDK, Catch2), TuneDeps.cmake (tune_deps static lib)
external/tracktion_engine   pinned submodule (develop, includes JUCE as its own submodule)
resources/fonts, icons  Inter (OFL) and Lucide (ISC) - embedded as TuneBinaryData
resources/AppIcon.svg   the app icon (source of the .icns/.ico)
src/engine/             tune_core: no UI. TuneEngine, Project (+ ProjectPatterns, ProjectPlaylist, ProjectIDs), PluginCatalog,
                        PluginScanner (out-of-process scan helper), ProcessUtils, CrashLog, Autosave, LiveInput,
                        SamplerPlugin (Tune's sampler), SamplePreview, SampleLibrary, Music.h, ProjectMixer
                        (inserts, sends, freeze/bounce), ProjectAudio (audio clips, recording, takes, slicer),
                        BuiltInEffects, LimiterPlugin, StereoDelayPlugin, ExportPack, SampleAnalysis, AutoFreeze,
                        Versions, Templates, EffectChains
src/app/                Main, Session (open/save/recovery), MainComponent (commands, menus), ComputerKeyboard,
                        PluginWindowKeys, CrashReporter ("Tune quit unexpectedly" window), FuzzyMatch.h (palette)
src/ui/design/          Theme (palette, metrics, contrast), Fonts, Icons, TuneLookAndFeel, PanelChrome (panels, wells,
                        pills, segmented controls, pane titles), Motion (Tween)
src/ui/controls/        IconButton, ValueField, Knob, Fader, LevelMeter, ReadoutBubble, SearchField, ColourMenu,
                        SegmentedControl
src/ui/shell/           TransportBar, PatternSelector, StatusBar, Workspace (the panes, detachable), Playlist,
                        ChannelList (the channel rack), PianoRoll, EditorCommands, Inspector, BrowserPanel
                        (PluginBrowser + SampleBrowser), Mixer, CommandPalette
src/ui/panels/          AudioSettings, PluginManager, PluginWindow (TuneUIBehaviour), PanelWindow, ExportPanel, AboutPanel,
                        SamplerEditor, EffectEditor (the built-in effects' windows), VersionsPanel
tests/                  Catch2 engine tests (link tune_core)
```

`tune_deps` compiles JUCE + Tracktion once as a static library; `tune_core` (engine) and the
`Tune` app and `tune_tests` link it.

## Build

Windows (VS 2022, x64). From PowerShell:

```
cmake --preset windows
cmake --build --preset windows-debug --target Tune -- /m /v:minimal
cmake --build --preset windows-debug --target tune_tests -- /m /v:minimal
ctest --preset windows-debug
```

From Git Bash, MSBuild switches need `-- -m -v:minimal`.

The app is `build/windows/src/Tune_artefacts/Debug/Tune.exe`.

### Mac build

Target Mac: 16-inch MacBook Pro 2019 (Intel Core i7-9750H, 6 cores), macOS 26 Tahoe.
Built only in GitHub Actions on the native Intel runner `macos-26-intel`: Intel (x86_64)
only, deployment target macOS 26.0 (`TUNE_MACOS_DEPLOYMENT_TARGET` in the top-level
CMakeLists.txt, the `macos` preset and `ci.yml`), ad-hoc signed, uploaded as the
`Tune-macos-intel` artifact.

Release builds on the Mac are -O3 with ThinLTO (`TUNE_LTO`) and `-march=haswell
-mtune=skylake` (AVX2 + FMA; every Intel Mac that runs macOS 26 has AVX2).

### Patched Tracktion

`cmake/patches/tracktion-*.patch` are applied to the submodule at configure time (see
`cmake/patches/README.md`). Re-check them whenever the submodule moves.

## Tracktion notes (learned the hard way)

- `Edit::hasChanged` is set asynchronously by the UndoManager. `Project::writeTo` calls
  `getUndoManager().dispatchPendingMessages()` first so a save really clears "edited".
- Volume/pan parameters follow their CachedValues asynchronously; call
  `AutomatableParameter::updateFromAttachedValue()` after setting one so audio follows at once.
- Volume and pan changes don't notify `Project::Listener`; the UI polls them.
- Undo/redo put plugin parameter values back in the state, but Tracktion's parameters don't
  re-read it (`AutomatableParameter::valueTreePropertyChanged` only notifies), so the
  control moved back while the sound kept the undone value. `Project::undo`/`redo` call
  `refreshParametersFromState` (every plugin's `updateFromAttachedValue`). That re-writes a
  property the undo removed as an explicit default, a new undo action that would wipe redo,
  so it runs in its own transaction and takes that back with `undoCurrentTransactionOnly()`
  (which restores the stashed redo history).
- Plugin windows: `TuneUIBehaviour::createPluginWindow`; open with
  `plugin.windowState->showWindowExplicitly()`, close with `closeWindowExplicitly()`.
- Plugin scanning runs out of process: the scanner is another instance of Tune
  (`te::PluginManager::startChildProcessPluginScan` in `initialise`), so
  `moreThanOneInstanceAllowed()` must return true.
- Built-in effects (`BuiltInEffects`): six, listed with the plugins (format label
  "Built-in", vendor "Tune"): Channel EQ (`te::EqualiserPlugin`), Compressor
  (`te::CompressorPlugin`, sidechain through `builtin::setSidechainSource`), Limiter
  (Tune's `LimiterPlugin`, 1.5 ms look-ahead), Reverb (`te::ReverbPlugin`), Delay (Tune's
  `StereoDelayPlugin`: Tracktion's `DelayPlugin` calls `ensureMaxBufferSize` on the audio
  thread, which allocates) and Filter (`te::LowPassPlugin`). Their windows are Tune's
  (`ui::createEffectEditor`, used by `PluginWindow` when `createEditor` returns null).
  Tracktion's other built-in plugins are not offered. Tune's own plugins register with
  `createBuiltInType`; the sampler's editor comes through a factory MainComponent sets
  (`SamplerPlugin::editorFactory`), so the engine stays free of UI.
- Mixer (`ProjectMixer.cpp`): inserts are audio tracks made on demand (up to 32) and marked
  as inserts; a channel's output is the `name` of its track's OUTPUTDEVICES/DEVICE child
  ("track N" by audio-track number, resolved to `destTrackID` at runtime), so routing is
  undoable and already notifies. Inserts output to the master only. Sends are post-fader
  (`te::AuxSendPlugin` → `AuxReturnPlugin` on the target insert). The inspector edits the
  *selected effect list*: a channel's, an insert's or the master's
  (`Project::getSelectedEffectList`); selecting a channel ends a mixer selection.
- The master's VolumeAndPan applies a -3 dB pan law at centre, so a 0.25 sine renders at
  about 0.177. Render tests compare against a reference render rather than absolute levels.
- Rendering: `te::Renderer::renderToFile (Edit&, File, bool)` unmutes every track (it uses a
  solo isolator), and `renderToFile (String, Parameters)` needs
  `UIBehaviour::runTaskWithProgressBar`, which Tracktion leaves unimplemented. Tune's
  `BasicUIBehaviour` (TuneEngine.h) runs the job synchronously; tests and bounce call
  `te::render_utils::createRenderTask` directly and loop `runJob()`.
- Freeze: Tracktion refuses to freeze a track that outputs to another track, so
  `Project::freezeChannel` points it at the master (no undo) for the duration
  (`ScopedOutputToMaster`). `frozenIndividually` is set without the undo manager and freezes
  synchronously (wait cursor), so freeze is not undoable. The freeze point is pre-fader: the
  fader and pan stay live. A frozen channel refuses new effects.
- Bounce (`Project::bounceChannel`): renders the current pattern of one channel post-fader,
  pre-insert, into `<project> Bounces/` next to the project (Documents/Tune/Bounces when
  unsaved), adds a sampler channel playing it (one note, pitch 60, the pattern's length),
  routes it to the same insert and mutes the original. Undoable apart from the file.
- Tracktion's `Edit` starts a new undo transaction 350 ms after the last change
  (`Edit::UndoTransactionTimer`). Anything that blocks the message thread (a synchronous
  render) leaves that timer overdue, so it closes the transaction before Tracktion's
  asynchronous re-sorts land, and an undo then takes back only the re-sort. Hold a
  `te::Edit::UndoTransactionInhibitor` across it (bounce keeps one for 500 ms).
- `LevelMeter::postGainDb` offsets the readings: the master meter reads before the master
  fader, so the transport bar adds `getMasterVolumeDb`.
- Sampler (`SamplerPlugin`): the sample is read on the message thread and published to the
  audio thread through an atomic pointer; the old one is freed 2 s later by a timer, never on
  the audio thread. The `file` property is the source of truth (undo, project load): a 4 Hz
  timer reloads when it differs from what is loaded. Samples are referred to by absolute path.
  Slices (`setSlices`, the `slices` property: start fractions) make key root+i play slice i at
  its own pitch; the audio thread reads them from a fixed array of atomics (`numSlices` drops
  to 0 while they are rewritten). `Project::sliceAudioClipToSampler` (FL's chop) makes a
  sampler channel from a playlist clip, a slice per hit (at least a 64th note long), and writes
  a note per slice into the current pattern, so the loop follows the tempo by retriggering.
  `Project::setChannelSample` swaps a non-sampler instrument for a sampler at index 0 and
  keeps the effects.
- Sample browser: `SampleLibrary` keeps the folders and favourites (settings) and indexes the
  folders on a background thread for search. Drag descriptions are `sample:<path>`
  (`sampleDragDescription`); MainComponent is the DragAndDropContainer, and the channel rack,
  the sampler window and OS file drops accept them. `SamplePreview` plays a file in an Edit of
  its own made by `Edit::createEditForPreviewingFile`, matched to the project tempo (loops with
  tempo metadata are stretched: Signalsmith Stretch, MIT, `TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH`).
- Tracktion sorts the Edit's tracks asynchronously, through the undo manager, after a track is
  added (`TrackList::handleAsyncUpdate`). A test that adds a channel and then undoes and redoes
  must pump messages first, or the late sort clears the redo history.
- Plugin windows float above the main window only while Tune is the foreground app
  (`PluginWindow::timerCallback`), like Ableton's.
- Plugins run in process, so a plugin can still take Tune down. Defences: C++ exceptions
  from `createEditor` are caught and reported; the project is autosaved right after a
  plugin is added (before its window opens); crashes write a stack trace to
  `<settings folder>/Crash.log` (Windows: `%APPDATA%\Tune`, Mac:
  `~/Library/Application Support/Tune`).
- **Kontakt 7 on the Windows dev PC: the Kontakt install is broken, not Tune.** The Kontakt 7
  standalone app (7.10.6) crashes on launch exactly as the VST3 does inside Tune: stderr
  `cannot resolve resource: resources_ENG`, then a ZeroMQ `epoll.cpp:100` assertion, then
  abort() (0x40000015). Don't spend time on it in Tune; test with Surge XT instead.
- Live play: an input device instance needs a target track, `track.acceptsInput()` and
  `MonitorMode::on` (`automatic` only plays while armed). Tracktion recreates MIDI devices
  on every rescan and a recreated virtual device can come back as `automatic`, so
  `LiveInput::routeTo` re-applies `on` each time and then calls `edit.restartPlayback()`.
- Typing keyboard in plugin windows (FL-style): a plugin editor is a native view, so its keys
  never reach JUCE. `PluginWindowKeys` (`_mac.mm`: local NSEvent monitor; `_windows.cpp`:
  WH_GETMESSAGE hook) takes the piano keys typed into plugin windows before the plugin sees
  them, unless Cmd/Ctrl/Alt is held or a native text field has focus. On Windows a
  JUCE-based plugin installs its own key hook when its editor opens, and hooks run newest
  first, so Tune re-installs its hook each time a plugin window is activated
  (`PluginWindowKeys::moveToFront`). Text boxes a plugin draws itself can't be told apart,
  so with the typing keyboard on (Ctrl+T) their piano letters play notes, as in FL. Other
  keys the plugin passes on reach `PluginWindow::keyPressed`, which runs Tune's shortcut on
  the main window, so Space and friends work from a plugin window too.
- Patterns (`ProjectPatterns.cpp`): the list lives in `TUNE/PATTERNS/PATTERN` (id, name,
  colour, bars; `nextId` on PATTERNS, ids never reused). A channel's notes for a pattern are
  a `MidiClip` on its track marked `tunePattern=<id>` (version 1's single pattern wrote
  `true`, which reads back as id 1, so old projects load as "Pattern 1"; its `loopBars`
  becomes that pattern's bars). Each pattern has its own slot on the timeline, one after
  another from bar 0; the transport loop is the current pattern's slot and patterns always
  loop. Clip positions and the loop are **derived**: `syncTimeline()` writes them without the
  undo manager whenever tempo, time signature, a pattern's length or the pattern list change,
  or a clip/track comes back (undo/redo). Rule that keeps undo safe: derived writes are
  property writes only; every child add/remove (clips, notes, patterns) goes through the
  undo manager in a mutator, never from a listener. (JUCE's ValueTree undo re-adds and removes
  children *by index*, so an unrecorded child add/remove in the same parent breaks it.)
  Which pattern is current is a member (saved as `PATTERNS/current` at save time, under
  `ignoreTreeChanges`), so switching isn't an edit. Positions shown to the user (bar:beat,
  time, playing step, piano-roll playhead) are relative to the current pattern's slot.
  Steps are sixteenths (`getStepsPerBar` = numerator × 16 / denominator); a step is "on"
  when a note starts exactly on it. The rack shows a mini piano roll instead of steps once
  a channel's notes aren't plain steps (other pitch, length or off-grid). Note edits notify
  `projectNotesChanged`, not `projectStructureChanged`, so the rack doesn't rebuild on every
  click. The piano roll edits through `Project::editPatternNotes`, which lengthens the
  pattern to fit notes drawn or moved past its end.
- Playlist (`ProjectPlaylist.cpp`): placements live in `TUNE/PLAYLIST/PLACEMENT` (id, pattern,
  lane, start and length in beats; no `length` means "as long as the pattern", so it follows
  pattern-length changes until resized; `nextId` on PLAYLIST). Each placement gets a **copy**
  of its pattern's clip on every channel with a clip for that pattern, marked
  `tunePlacement=<id>`, looping the pattern (`loopStartBeats`/`loopLengthBeats`). Copies are
  made, refilled and removed by mutators through the undo manager (`addPlacement`,
  `removePlacement`, `deletePattern`, and `propagatePatternNotes` after every `setStep` /
  `editPatternNotes`: it copies changed note properties when the notes line up one-to-one, so
  a drag stays one coalesced undo step, else `copyFrom`). Copy positions are derived in
  `syncTimeline`. The song is [0, end of the last placement's bar); pattern slots start a
  bar after it (at 0 with an empty playlist). **Tracktion re-sorts a track's clips by start
  time asynchronously, through the undo manager, whenever a clip moves** (`ClipOwner`
  ClipList::handleAsyncUpdate): so clip positions must depend only on undoable state. Moving
  clips for a non-undoable reason (the play mode, say) would leave a stray undo step of
  MoveChildActions that kills redo. In tests, pump messages between actions as the app does.
- Play mode (pattern/song, `Alt+L`) is a member saved as `PLAYLIST/playMode` at save time, like
  the current pattern. Song mode: the loop is the song, `looping = songLoop` (Ctrl+L, not
  undoable), and `SongEndWatcher` stops at the end when not looping; positions are absolute;
  stop returns to where song playback started (`setSongPosition`, the playlist ruler). An
  empty song can't play (`canPlay`). `getPatternPlayBeat` in song mode is the position inside
  the playing placement of the current pattern, so the piano roll and rack follow the song.
- Export: `Project::exportAudio` renders with `te::EditRenderer` on its own thread,
  `allowedClips` = the song copies (or the pattern's clips), 2 s `endAllowance`, master
  plugins on; the callback is posted to the message thread.
- Detached editors: `Workspace::setDetached` moves a pane into an `EditorWindow` whose content
  is an `ApplicationCommandTarget` passing commands on to MainComponent; MainComponent adds the
  key mappings and ComputerKeyboard as key listeners. Closing the window re-attaches it.
- The Edit menu commands go to `MainComponent::editor()`: whichever of the playlist and the
  piano roll had focus last (`ui::EditorCommands`).
- Piano roll tools (`PianoRoll::Tool`) and ghost notes are remembered in settings
  (`tune.pianoRoll.tool`, `tune.pianoRoll.ghostNotes`). Tool shortcuts are Alt+number because
  plain letters belong to the typing keyboard.
- Show All Key Labels (v0.11.1, Alt+N, View → Piano Roll or right-click the keyboard;
  `tune.pianoRoll.keyLabels`): every key gets `music::keyLabel` (note name; dimmed outside the
  scale only while key lock is on). The font fits the row height and the widest label across a
  black key (min 7 px); black keys use `keyTextOnBlack`, tested for 4.5:1 in `ThemeTests`. The
  keyboard's right-click menu is filled by MainComponent (`addKeyboardMenuItems`) with command
  items, so it shows the shortcut and tick like the main menu.
- Full screen (`MainComponent::switchFullScreen (pane)`, any of the four panes): hides the
  browser, inspector and other panes (`Workspace::setMaximised`) and fills the screen; a
  detached pane's own window goes full screen instead. Another pane's full screen takes its
  place, and `showPianoRoll`/`showChannelRack` (double-clicking a clip) swap it over. Showing
  or hiding a pane, or detaching one, leaves full screen first.
- Channel order is the Edit's track order: `Project::moveChannels` (Alt+Up/Down, a selected
  block moves together) and `moveChannelsTo` (drag) use `Edit::moveTrack`, so it's undoable.
- Channel selection: `selectedChannelID` (the current one: keyboard, piano roll) plus
  `alsoSelectedChannels`; instrument channels only. Fill/clear, move, group and route act on
  all of them. Selecting a channel moves the mixer cursor to its insert;
  `getMixerCursor()` is the insert last selected (kept after a channel is selected), the
  target of Ctrl+Alt+L. So: select channels, then the insert, then route.
- Channel groups (FL's filter groups): `TUNE/GROUPS/GROUP` (id, name; `nextId`), a track's
  group is its `tuneGroup` property (undoable). The shown group is a member saved as
  `TUNE/shownGroup` at save time, like the current pattern, so filtering isn't an edit; new
  channels join the shown group. The rack (`isShownInRack`) and Up/Down selection follow it.
- Auto-route (`routeChannelsToOwnInserts`): free inserts (nothing routed, no effects) first,
  then new ones; channels already alone on an insert are skipped. `getChannelsRoutedTo`
  counts audio tracks too. A channel's own insert (alone on it, same colour) follows the
  channel's colour (`setChannelColour`).
- Playlist clip previews (`Playlist::Grid::previewFor`): cached per pattern, cleared on note,
  pattern, structure, transport or look-and-feel changes. A channel whose notes share one
  pitch is a hit row (bottom of the clip when melodic notes exist); other notes are a mini
  piano roll scaled to the clip. Notes wear their channel's colour; repeats outside the
  visible clip are culled.
- Playlist double-click: a pattern clip opens the piano roll when one channel has notes in
  it, else the channel rack; an audio clip opens its clip menu; empty space places the
  current pattern (the first click already did, as in FL) without opening it.
- Popup menus use `PopupMenu::Item` + action: `addItem (String)` leaves item ID -1/0, which
  JUCE treats as a separator/dismiss (that was the v0.7 channel colour bug). Colour pickers
  are `ui::makeColourMenu` (ColourMenu.h).
- Testing live on the Windows dev PC: computer-use often drops modifiers (Ctrl/Shift on
  clicks, Alt on keys), and injected right-clicks can close menus early. If a UI step fails
  only because of the test environment, cover the logic with an engine test and put the
  step on the Mac checklist instead of debugging it. PowerShell `keybd_event`/`mouse_event`
  delivers real modifiers. Click coordinates are in the screenshot's *coordinate frame*
  (1456x819 here), not the pixels of a scaled-down image: at scale 0.6 divide image positions
  by 0.6. Logical screen points = frame × 1.0549 (the screen is 1536x864 at 125%). A click
  that "does nothing" is usually a wrong frame, not a hung app.
- App icon: `resources/AppIcon.svg` is the only source. `juce_add_gui_app(ICON_BIG ...)` makes
  the Mac .icns and the Windows .ico from it at build time, and the About window draws it
  from binary data. Keep it to what JUCE's SVG parser reads (paths, gradients, opacity).
- `Project::cloneChannel` copies the track state (plugins flushed first, so instrument and
  effect state come along) minus its clips, with new IDs, just below the original.
- When testing with computer use on the dev PC, part of the screen can be covered by an
  invisible window of the Claude app (screenshots hide it, clicks land on it). If clicks in
  one area do nothing, check `WindowFromPoint` before suspecting Tune.
- `MidiInputDeviceNode` throws away live MIDI that arrives while the graph isn't processing
  (a gap longer than about 2 blocks + 100 ms, or while a rebuilt graph takes over). A lost
  note-off hangs a note, so `LiveInput` repeats each note-off 250 ms and 1 s later; pressing
  the key again cancels the repeats.
- Plugin scanning (`PluginScanner`) replaces Tracktion's scanner: each VST3/AU file is described
  in a helper process (Tune itself, `--TunePluginScan:`), which Tune hard-kills by PID when done
  (JUCE's worker only notices "connection lost" on its message thread, which a hung plugin
  blocks, and Tracktion's helper ran `exit()`, letting plugin static destructors crash). The
  helper `_Exit`s on crash signals (SIGTRAP included) and when Tune's PID disappears. A file
  gets `perFileTimeoutMs` (120 s); hangs and crashes (twice) put it on the blocked list. The
  tests run `tune_tests` itself as the helper with a fake `TuneTest` format.
- Crash logs (`CrashLog`): a `Running` file marks a live session. The Mac handler is
  `sigaction` + async-signal-safe writes from prepared buffers, then re-raises so macOS writes
  its .ips too (JUCE's handler SIGKILLs, which suppresses the .ips, and allocates). The next
  launch archives Crash.log + the newest `Tune*.ips` to `Crash Reports/` and shows it.
  `CrashLogTests` crashes a child `tune_tests` to check the log.
- Shortcuts typed in a plugin window run via `callAsync`: the command may delete that plugin
  (Undo, Delete Channel, New) while its window is still delivering the key. Popup menus are
  attached to their component (`withTargetComponent`) so they close when it's deleted, and
  async callbacks look tracks/plugins up again by ID through a `WeakReference<Project>`
  rather than holding a `Ptr` that could outlive its Edit.
- `LiveInput::routeTo` restarts the playback graph only when the route actually changed.
- Audio threads: the device's own callback thread is real-time already. Tracktion's worker
  threads (they run plugins in parallel) join the device's audio workgroup
  (`EditPlaybackContext::enableAudioWorkgroup`, set in `TuneEngine`) and are real-time via
  the patch above; one worker per physical core (`getNumberOfCPUsToUseForAudio`). A device
  change keeps old playback contexts, so `TuneEngine` rebuilds them when the workgroup
  changes. JUCE doesn't pass the workgroup to hosted plugins (VST3 has no API for it; JUCE's
  AU hosting doesn't implement it), so a plugin's *own* extra threads are outside it.
- First launch asks for 48 kHz / 128 samples (`tune.audioDefaultsApplied`); the device picks
  the nearest it supports. JUCE's device latency figures already include the buffer.
- Launch reopens the most recent project after the window has painted. If that crashes
  Tune, `tune.reopeningProject` is still set next time and the reopen is skipped.
- Performance test: `tune_tests "[perf]"` renders 8 FourOsc synths + 32 built-in effects in
  128-sample blocks and reports time per block against the real-time budget; CI runs it on
  the Release builds and posts the figure on the run's summary page. Hidden from the default
  run (Debug numbers mean nothing).
- Audio clips (`ProjectAudio.cpp`): `te::WaveAudioClip`s on audio tracks marked `tuneAudio`
  (one per imported file or recording; shown in the channel rack after the channels, with an
  arm button and no steps). The playlist lane is the clip property `tuneLane`; positions are
  song time, so audio plays in song mode. Every edit goes through the undo manager.
  - Tracktion's proxy path (`usesTimeStretchedProxy`) leaves the time-stretcher's latency
    uncompensated (the audio comes about 0.1 s late), so every clip gets
    `setUsesProxy (false)` and stretches in real time, which primes the latency away.
  - A clip's `getLoopInfo()` guesses a tempo for any file. Whether a file is a loop comes from
    its metadata: `te::AudioFile (...).getInfo().loopInfo.isLoopable()`.
  - Reverse renders a reversed copy of the source; `clip.getAudioFile()` is that copy (draw and
    analyse it, not `getOriginalFile()`).
  - Waveforms: `te::SmartThumbnail` per file, drawn with `drawChannels` for the visible part.
- Recording: arm one audio track (`setArmedTrack`); Record plays the song from the play
  position and lands a clip on the first lane free there. Monitoring is `automatic` (input
  heard while armed). Files go to `<project> Recordings/` (Documents/Tune/Recordings when
  unsaved). `stopRecording` holds an `UndoTransactionInhibitor` for 500 ms so the clip and
  Tracktion's late re-sort are one undo step.
  - Punch records inside the transport loop range, which is the playlist's **time selection**
    (drag in the ruler; saved, not undoable; song mode loops over it). Punch needs a
    selection and starts playback a bar before it.
  - Loop recording (song loop on, punch off, loop of at least 2 s: Tracktion refuses
    shorter, and can't loop and punch at once) keeps each pass as a take: "X Take 1.wav" plus
    `_take_N` files listed in the clip's TAKES tree. `WaveAudioClip::setCurrentTake` needs
    Tracktion ProjectItems and drops takes it can't resolve, so Tune switches takes by file:
    `SourceFileReference::findFileFromString` on each take, then
    `getSourceFileReference().setToFile (file, PathStyle::chooseBest, false)`.
- A clip re-sort also shifts the track's other children (PLUGIN, CLIPSLOTS...), so
  `valueTreeChildOrderChanged` counts a reorder as a structure change only when a child passes
  another of its own type; otherwise every clip move would rebuild the channel rack.
- Real-plugin render test: `tune_tests "[external]"` loads Surge XT (or the VST3 in
  `TUNE_TEST_INSTRUMENT`), plays a note offline and checks the output isn't silent. Hidden
  from the default run and CI, which have no plugins installed.
- Automation (`ProjectAutomation.cpp`, v0.10): right-click a knob or fader (`ui::showParameterMenu`,
  items from `MainComponent::addParameterMenuItems`, the `ui::ParameterActions`) → Create
  Automation Clip. An automation channel is an audio track marked `tuneAutomation` (shown in
  the rack after audio tracks: rename, colour, group, mute, delete; not selectable). Its
  points (0..1, with a curve per segment) live in `TUNEPOINTS`; the song clip (`tuneAutoClip`,
  lane, start) and a copy per pattern (`tuneAutoPattern`) are MIDI clips carrying a Tracktion
  `AutomationCurveModifier` absolute curve written from the points. Tracktion skips empty
  curves, so a muted automation channel writes empty curves (mute and curves change together,
  undoably). Pattern slots start a bar after *any* song content (placements, audio and
  automation clips). `getAutomationShape` evaluates the curve with a standalone
  `te::AutomationCurve` (the playlist draws and bends with it), in normalised space.
  Playlist: click the curve to add a point, drag points (clamped between neighbours), drag a
  segment's bend handle, drag the clip's right edge for length, right-click a point to delete.
- MIDI recording (v0.10, `startMidiRecording`): with no audio track armed, Record records
  notes into the selected channel's current pattern (pattern mode, looping, from the slot
  start). Count-in (`edit->setCountInMode`, 0-2 bars), overdub/replace and quantize-on-record
  are settings (`tune.record.countIn`, `.mode`, `.quantize`; Transport menu). Tracktion
  merges each loop pass into the first MIDI clip overlapping the loop (`mergeRecordings`),
  which is the pattern's clip; `beginMidiTake` snapshots the notes and `endMidiTake` treats
  the rest as the take (quantize the starts to the step, replace drops the old notes only if
  something was played), then `propagatePatternNotes`. Stopping holds an
  `UndoTransactionInhibitor` like audio recording.
- MIDI learn (controller links, v0.10): Tracktion parses CCs on each MIDI input and calls
  `ParameterControlMappings::sendChange` on the *focused* Edit (`UIBehaviour::getLastFocusedEdit`:
  `BasicUIBehaviour::focusedEdit`, which Project sets). The patch
  `tracktion-controller-hook.patch` adds `onControllerMoved`, which Project takes
  (`handleControllerMove`). Controller numbers are Tracktion's (0x10000 + CC). Project links:
  `TUNE/LINKS/LINK` (midiChannel, controller, plugin item ID, param), undoable. Links for all
  projects: settings `tune.controllerLinks` (XML), naming a role instead of a plugin: master
  (volume/pan), channel (the *selected* channel's volume/pan) or instrument (the selected
  channel's instrument, same plugin type and param ID). A move goes through
  `AutomatableParameter::midiControllerMoved`.
- Export pack (`ExportPack`, v0.10): one dialog writes the mix as WAV and/or MP3 and a WAV
  stem per insert into a remembered folder, named `Project::getExportBaseName()`
  ("<name> - <bpm> BPM - <key>"); stems go in "<name> Stems". Jobs run one after another
  (`Project::exportAudio`, then LAME on a thread of its own). A stem
  (`Project::getStems`) is an insert rendered alone (`tracksToDo` = the insert; Tracktion
  pulls in the tracks routed to it), or "Master" for channels routed straight to the master,
  without the master's plugins and fader. An insert reached only through sends gets no stem.
  MP3 needs 44.1/48 kHz, so at 88.2/96 kHz the mix is rendered again at half the rate to a
  temp file. LAME 3.100 (LGPL) is built from source by `cmake/Dependencies.cmake` with Tune's
  `cmake/lame/config.h`. Tracktion's render writer doesn't truncate an existing file, so
  `exportAudio` deletes the target first (re-exporting used to leave the old audio).
- MIDI devices: Tracktion builds its MIDI device list on a timer after each rescan, so
  `TuneEngine` enables the typing-keyboard and "All MIDI Ins" devices (monitor on) from its
  `te::DeviceManager` change callback (`enableMidiDevices`), not at startup. The patch
  `tracktion-midi-first-scan.patch` fixes Tracktion cancelling the first scan when its saved
  scan interval is 0 (it saves 0 after one slow scan), which left no MIDI devices at all.
- Project key (`getKey`/`setKey`, `TUNE/projectKey`, undoable): written like the browser's
  key chips ("Am", "F#"; `music::keyName`/`parseKey`). `detectKey` runs Krumhansl-Kessler on
  every pattern's melodic notes (a channel whose notes share one pitch is a drum).
- Key lock (v0.11, `isScaleLocked`/`setScaleLocked`, `TUNE/scaleLock`, undoable): the top bar's
  KEY field (`TransportBar::KeyField`) opens the key menu (`MainComponent::showKeyMenu`). With a
  key the piano roll shades rows outside the scale and marks scale keys; with the lock on, draw,
  paint and moves snap to the scale (`music::snapToScale`) and Up/Down step in scale degrees.
  The chord tool (`PianoRoll::Tool::chord`, Alt+6) stamps `music::chordNotes` (in-key triads and
  sevenths stack scale thirds; without a key they fall back to major/maj7). A sample dropped
  into a sampler while locked is pitched into the key (`Project::fitSamplerToKey`: one-shots onto
  the tonic, loops by the shortest shift; drums are left alone), through the sampler's `tune`
  property + `tuneParam->updateFromAttachedValue()`.
- Smart sample browser (v0.11, `SampleAnalysis`): `SampleAnalyser` analyses the library on a
  low-priority thread into `<settings>/Cache/SampleAnalysis.xml` (keyed by path, size, date):
  length, tempo, key (chromagram + Krumhansl-Kessler), tags (kick/snare/clap/hat/808/perc/loop;
  the file name wins where it says) and 8 sound features for Find Similar (right-click a file).
  Filters: tag, key, tempo range (compact combo boxes: the `compact` component property in
  `TuneLookAndFeel`). The sync toggle on the preview bar previews at the project tempo and key.
- Command palette (v0.11, Ctrl+K, `CommandPalette` + `FuzzyMatch.h`): every command, plugin,
  sample, channel, pattern and insert, fuzzy-matched on each keystroke, recent first
  (`tune.palette.recent`), shortcuts shown.
- Auto-freeze (v0.11, `AutoFreeze`, on by default, Ctrl+Alt+Shift+F): freezes one heavy, idle,
  unselected channel at a time, only while stopped and after `quietSeconds` without a mouse or
  key event anywhere (`MainComponent::ActivityWatcher`; commands count too), because freezing
  renders on the message thread. Any change to the channel's notes, instrument or effects, or
  selecting it, or opening its plugin window, unfreezes at once. Hand-frozen channels are left
  alone. Rack rows show a snowflake and "Auto-frozen". Which channels it froze isn't saved.
- Versions (v0.11, `Versions`, File → Versions..., Ctrl+Alt+H): a snapshot (autosave XML) every
  5 minutes while the project changes (never while playing) and on every save, in
  `<settings>/Versions/<name> <path hash>/` with a `Versions.xml` index; the last 50 are kept.
  `Session::restoreVersion` keeps the current work as "Before restore" first, then loads like
  crash recovery. A/B (`beginCompare`/`showCompared`/`endCompare`) stashes the current work in
  `Versions/Compare A.tune` and swaps whole projects; saving, opening or New ends it.
- Templates (v0.11, `Templates.h`): File → Save as Template... writes the project (frozen
  channels unfrozen) to `<settings>/Templates/<name>.tune`. With templates, New (Ctrl+N) asks:
  Empty Project or a template (also File → New From Template). `Project::createFromTemplate`
  gives the copy a new `projectID` so freeze files and caches aren't shared.
- Effect chains (v0.11, `EffectChains.h`): Mixer → Save Effect Chain... (Ctrl+Alt+Shift+E)
  saves the selected effect list's effects with their state to
  `<settings>/Effect Chains/<name>.tunechain`. The plugin browser lists them under "Effect
  Chains" (All and Effects); double-click adds to the selected mixer track, or drag
  (`chain:<path>`) onto a mixer strip. `Project::applyEffectChain` remaps IDs and is one undo
  step; it refuses a chain that doesn't fit `maxEffectSlots` or a frozen channel.
- Edit limits: `TuneEngine::Behaviour::getEditLimits` raises Tracktion's defaults (4 master
  plugins, 16 per track) to 16 and 64; with 4 the master held only 3 effects.
- `MidiClip::pitchTempoTrackChanged` re-sends `mute` on every MIDI clip as a redraw nudge (also
  just after a project loads), so `Project::valueTreePropertyChanged` ignores MIDICLIP `mute`:
  otherwise every opened project showed "Edited" and every tempo change rebuilt the rack.

## Daylight (the design, v0.9)

- **Tokens** live in `Theme.cpp` (`Palette`), light and dark. Light: window #E9E9EE, bars
  #F7F7F9, panels white (16 px radius, hairline, two cached shadows), wells #F2F2F5 (10 px),
  text #1D1D1F / #68686E, meter and track backgrounds #E3E3E8, accent #0A6CFF (selection
  tint 9%), meters #34C759, the seven channel colours. Dark keeps the shapes and the blue.
- **Contrast is tested** (`tests/ThemeTests.cpp`, `[theme]`): primary and secondary text reach
  4.5:1 on every surface in both themes, on the selection tint and the focused tint, and the
  text on every accent. That is why secondary text is #68686E (the spec's #6A6A70 is 4.44 on
  the window) and the light yellow/green accents are darker. `textTertiary` is only for
  disabled text and placeholders; anything informative is `textSecondary`. Clip name strips
  use `Theme::readableFill` (the channel colour darkened until white text reaches 4.5:1).
- **PanelChrome**: `drawPanelShadow` (cached `DropShadow` images, no live blur), `fillWell`,
  `fillPill`, `drawSegmented`, `drawPaneTitle` (title + count, counts in mono). Panels float
  with `panelGap` around them; `PanelFrame` overlays round the corners. Pane headers are
  `metrics::paneHeaderHeight` (40): title, tools, full screen at the right.
- **Controls**: pills for buttons, chips, search fields and `SegmentedControl` (a well with a
  white pill that slides, 180 ms). `IconButton::Style::round` / `roundAccent` for the
  transport. Knobs: white body with a blue arc; faders: white rounded cap. Numbers use
  `fonts::mono` / `monoMedium` (JetBrains Mono, OFL, in `resources/fonts`).
- **Motion**: `ui::Tween` (Motion.h) runs a 60 Hz timer only while animating, cubic ease-out,
  120-180 ms. During playback only the playhead and meters move (VBlank).
- **Rack rows**: colour tab, `MuteLed` (click mutes, right-click solos), pan/vol knobs, route
  pill, name, steps grouped by beat (`stepGap`/`beatGap`/`barGap`), a thin level bar after the
  steps. **Mixer**: strips with number pill, pan, meter + fader, dB, mute/solo, name, colour
  chip; the selected insert's effects sit in a well on the right: an `Inspector` constructed
  with `followsMixer = true` (shows `getMixerCursor()`, a click selects that track; it doesn't
  rebuild while the cursor is unchanged, so a clicked slot isn't deleted mid-click).
- **Sample browser**: folder rows show `SampleLibrary::getFileCount` (cached, cleared on
  re-index); file rows show `music::keyFromFileName` as a chip (the key the file name states;
  a bare capital letter counts only with a tempo-like number); the preview bar at the bottom
  shows `SamplePreview::getProgress`, repainting at 20 Hz only while a preview plays.
- **Dialogs** fill with `c.panel` (white), not the window grey.

## Shortcuts

`Ctrl` is `Cmd` on the Mac (`ModifierKeys::commandModifier`).

| Action | Shortcut |
|---|---|
| New / Open / Save / Save As | Ctrl+N / Ctrl+O / Ctrl+S / Ctrl+Shift+S |
| Command palette | Ctrl+K |
| Versions / Save as template | Ctrl+Alt+H / Ctrl+Alt+Shift+S |
| Project key menu / Key lock | Ctrl+Shift+K / Ctrl+Alt+K |
| Auto-freeze idle channels (on/off) | Ctrl+Alt+Shift+F |
| Save effect chain (selected mixer track) | Ctrl+Alt+Shift+E |
| Undo / Redo | Ctrl+Z / Ctrl+Y or Ctrl+Shift+Z |
| Play / Stop | Space |
| Pattern / song mode | Alt+L |
| Loop song (song mode) / Metronome | Ctrl+L / Ctrl+M |
| Export (WAV, MP3, stems) | Ctrl+R |
| Add instrument | Ctrl+Shift+A |
| Delete channel | Ctrl+Delete (or Delete in the channel list) |
| Rename channel | F2 |
| Select next / previous channel | Down / Up |
| Show instrument window | Return |
| Mute / Solo selected channel | Alt+M / Alt+S |
| New pattern | F4 |
| Clone pattern | Ctrl+Shift+C |
| Rename pattern | Shift+F2 |
| Delete pattern | Ctrl+Shift+Delete |
| Previous / next pattern | Numpad - / Numpad + or Alt+Page Up / Alt+Page Down (or scroll over the pattern selector) |
| Selected channels: fill each 2 / 4 / 8 steps, clear steps | Ctrl+Alt+2 / 4 / 8, Ctrl+Alt+Backspace |
| Move selected channels up / down | Alt+Up / Alt+Down (or drag rows) |
| Select more channels / a range | Ctrl+click / Shift+click |
| Group selected channels / show next group | Ctrl+Shift+G / Ctrl+Alt+G |
| Route selected channels to the selected insert | Ctrl+Alt+L |
| Route each channel (or the selected ones) to its own insert | Alt+Shift+L |
| Full screen playlist / channel rack / piano roll / mixer | Ctrl+Shift+F5 / F6 / F7 (or Ctrl+Shift+F) / F9 |
| Playlist / Channel rack / Piano roll (show, hide) | F5 / F6 / F7 |
| Detach (or re-attach) playlist / channel rack / piano roll | Shift+F5 / Shift+F6 / Shift+F7 |
| Playlist or piano roll (last used): select all, cut, copy, paste | Ctrl+A, Ctrl+X, Ctrl+C, Ctrl+V |
| Playlist or piano roll: duplicate, quantize, delete | Ctrl+B, Ctrl+Q (Control, also on the Mac), Delete |
| Playlist: deselect | Escape |
| Piano roll: transpose (octave), nudge, deselect | Up/Down (Shift), Left/Right, Escape |
| Piano roll tools: draw, paint, delete, select, slice, chord | Alt+1 … Alt+6 |
| Piano roll ghost notes / show all key labels | Alt+G / Alt+N |
| Clone channel | Alt+C |
| Mixer (show, hide) / detach | F9 / Shift+F9 |
| Add insert / Delete selected insert | Ctrl+Shift+I / Alt+Delete |
| Route selected channel to a new insert | Ctrl+Shift+L |
| Mixer: select previous / next strip, rename, delete insert | Left / Right, double-click the name, Delete |
| Freeze (or unfreeze) channel / Bounce pattern to sampler | Alt+Shift+F / Alt+Shift+B |
| Record (notes into the selected channel, or audio into the armed track) / Punch in-out / Monitor input | Alt+R / Alt+P / Alt+I |
| Count-in (off, 1, 2 bars) / Replace or overdub notes / Quantize when recording | Ctrl+Alt+C / Ctrl+Alt+O / Ctrl+Alt+Q |
| Knob or fader: create automation clip, link to MIDI controller | right-click |
| Add audio track / Import audio | Ctrl+Shift+T / Ctrl+Shift+E |
| Selected audio clips: reverse / follow tempo | Alt+Shift+R / Alt+Shift+T |
| Selected audio clips: pitch up / down a semitone | Alt+Shift+Up / Alt+Shift+Down |
| Selected audio clips: gain up / down 1 dB | Alt+Shift+Page Up / Alt+Shift+Page Down |
| Selected audio clips: next / previous take | Alt+Shift+Right / Alt+Shift+Left |
| Selected audio clips: slice on the grid / at hits | Alt+Shift+G / Alt+Shift+H |
| Selected audio clip: slice to a sampler channel (a slice a key) | Alt+Shift+S |
| Playlist ruler: time selection / clear it | drag / double-click (Escape clears clips, then it) |
| Quit | Cmd+Q on the Mac, Alt+F4 elsewhere (Ctrl+Q is Quantize) |
| About Tune | F1 (app menu on the Mac, Options elsewhere) |
| Playlist or piano roll zoom in / out | Ctrl+= / Ctrl+- (or Ctrl+scroll) |
| Browser | Alt+F8 or Ctrl+Alt+B |
| Inspector | Ctrl+Alt+I |
| Find plugin | Ctrl+F |
| Find sample / Add sample folder | Ctrl+Alt+F / Ctrl+Shift+O |
| Dark / light appearance | Ctrl+Shift+D |
| Audio & MIDI settings | F10 or Ctrl+, |
| Plugin manager / Scan for new plugins | Ctrl+Shift+P / Ctrl+Shift+R |
| Typing keyboard on/off | Ctrl+T |
| Typing keyboard octave down / up | - / = |

Typing keyboard: bottom row `Z S X D C V G B H N J M , L . ; /`, top row
`Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P` one octave up (FL's layout). MIDI 60 is C5 (FL naming).

## Settings keys

All in Tracktion's settings file, prefixed `tune.`: `daylight.appearance` (was `appearance` before
v0.9, so everyone starts in light once), `accent`, `showBrowser`,
`showInspector`, `windowState`, `window.*`, `recentFiles`, `lastProjectFolder`,
`typingKeyboard`, `typingKeyboardOctave`, `pane.<playlist|rack|pianoRoll>.shown`, `pane.<...>.weight`,
`pane.<...>.detached`, `pane.<...>.window`, `pianoRoll.snap`, `playlist.snap`, `export.sampleRate`,
`export.bitDepth`, `export.folder`, `export.wav`, `export.mp3`, `export.mp3Kbps`, `export.stems`, `window.exportPack`, `record.mode`, `record.quantize`, `record.countIn`, `controllerLinks`, `firstScanDone`, `midiInputsInitialised`,
`audioDefaultsApplied`, `reopeningProject`, `browser.tab`, `samples.folders`, `samples.favourites`, `samples.openness`,
`pianoRoll.tool`, `pianoRoll.ghostNotes`, `pianoRoll.keyLabels`, `pianoRoll.chord`, `pane.mixer.*`, `palette.recent`,
`samples.filterTag`, `samples.filterKey`, `samples.filterTempo`, `samples.syncPreview`, `autoFreeze`,
`window.versions`, plus PluginCatalog's favourites,
disabled plugins and custom folders.

## Phases

1. Shell: transport, status bar, audio settings, theme toggle. **(done)**
2. Plugins and a simple channel list: hosting, scanning, browser, inspector, typing keyboard. **(done)**
3. Channel rack, step sequencer, piano roll, multiple patterns. **(done)**
4. Playlist / arrangement, detachable editors, WAV export. **(done)**
5. Mixer and effects, freeze/bounce. **(done)**
6. Audio recording (monitoring, punch, loop takes), audio clips (trim, fade, gain, reverse,
   stretch/pitch), slicer. **(done)**
7. Tune's own plugins.

## Commits

Commit and push to `main` at milestones; tag a release at the end of each phase.
