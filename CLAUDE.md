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
- **Design:** Inter font, Lucide icons, dark first with a light mode, one accent colour.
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
src/engine/             tune_core: no UI. TuneEngine, Project (+ ProjectPatterns, ProjectIDs), PluginCatalog,
                        Autosave, LiveInput, Music.h
src/app/                Main, Session (open/save/recovery), MainComponent (commands, menus), ComputerKeyboard,
                        PluginWindowKeys
src/ui/design/          Theme (palette, metrics), Fonts, Icons, TuneLookAndFeel
src/ui/controls/        IconButton, ValueField, Knob, Fader, LevelMeter, ReadoutBubble, SearchField
src/ui/shell/           TransportBar, PatternSelector, StatusBar, Workspace (the panes), ChannelList (the
                        channel rack), PianoRoll, Inspector, PluginBrowser
src/ui/panels/          AudioSettings, PluginManager, PluginWindow (TuneUIBehaviour), PanelWindow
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
- Plugin windows: `TuneUIBehaviour::createPluginWindow`; open with
  `plugin.windowState->showWindowExplicitly()`, close with `closeWindowExplicitly()`.
- Plugin scanning runs out of process: the scanner is another instance of Tune
  (`te::PluginManager::startChildProcessPluginScan` in `initialise`), so
  `moreThanOneInstanceAllowed()` must return true.
- Tracktion's built-in plugins are not offered: they have no editor yet, and showing them
  without one would be fake UI.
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
- The loop toggle (Ctrl+L) is song-mode looping (`TUNE/songLoop`, not undoable); it does
  nothing until the playlist arrives, so the command is disabled. Tempo, time signature and
  pattern lengths are undoable.
- When testing with computer use on the dev PC, part of the screen can be covered by an
  invisible window of the Claude app (screenshots hide it, clicks land on it). If clicks in
  one area do nothing, check `WindowFromPoint` before suspecting Tune.
- `MidiInputDeviceNode` throws away live MIDI that arrives while the graph isn't processing
  (a gap longer than about 2 blocks + 100 ms, or while a rebuilt graph takes over). A lost
  note-off hangs a note, so `LiveInput` repeats each note-off 250 ms and 1 s later; pressing
  the key again cancels the repeats.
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
- Real-plugin render test: `tune_tests "[external]"` loads Surge XT (or the VST3 in
  `TUNE_TEST_INSTRUMENT`), plays a note offline and checks the output isn't silent. Hidden
  from the default run and CI, which have no plugins installed.

## Shortcuts

`Ctrl` is `Cmd` on the Mac (`ModifierKeys::commandModifier`).

| Action | Shortcut |
|---|---|
| New / Open / Save / Save As | Ctrl+N / Ctrl+O / Ctrl+S / Ctrl+Shift+S |
| Undo / Redo | Ctrl+Z / Ctrl+Y or Ctrl+Shift+Z |
| Play / Stop | Space |
| Loop song (playlist, phase 4) / Metronome | Ctrl+L / Ctrl+M |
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
| Previous / next pattern | Numpad - / Numpad + or Alt+Up / Alt+Down (or scroll over the pattern selector) |
| Channel rack / Piano roll (show, hide) | F6 / F7 |
| Piano roll: select all, cut, copy, paste | Ctrl+A, Ctrl+X, Ctrl+C, Ctrl+V |
| Piano roll: duplicate, quantize, delete notes | Ctrl+B, Ctrl+Q (Control, also on the Mac), Delete |
| Piano roll: transpose (octave), nudge, deselect | Up/Down (Shift), Left/Right, Escape |
| Piano roll zoom in / out | Ctrl+= / Ctrl+- (or Ctrl+scroll) |
| Browser | Alt+F8 or Ctrl+Alt+B |
| Inspector | Ctrl+Alt+I |
| Find plugin | Ctrl+F |
| Dark / light appearance | Ctrl+Shift+D |
| Audio & MIDI settings | F10 or Ctrl+, |
| Plugin manager / Scan for new plugins | Ctrl+Shift+P / Ctrl+Shift+R |
| Typing keyboard on/off | Ctrl+T |
| Typing keyboard octave down / up | - / = |

Typing keyboard: bottom row `Z S X D C V G B H N J M , L . ; /`, top row
`Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P` one octave up (FL's layout). MIDI 60 is C5 (FL naming).

## Settings keys

All in Tracktion's settings file, prefixed `tune.`: `appearance`, `accent`, `showBrowser`,
`showInspector`, `windowState`, `window.*`, `recentFiles`, `lastProjectFolder`,
`typingKeyboard`, `typingKeyboardOctave`, `pane.<rack|pianoRoll>.shown`, `pane.<...>.weight`,
`pianoRoll.snap`, `firstScanDone`, `midiInputsInitialised`,
`audioDefaultsApplied`, `reopeningProject`, plus PluginCatalog's favourites,
disabled plugins and custom folders.

## Phases

1. Shell: transport, status bar, audio settings, theme toggle. **(done)**
2. Plugins and a simple channel list: hosting, scanning, browser, inspector, typing keyboard. **(done)**
3. Channel rack, step sequencer, piano roll, multiple patterns. **(done)**
4. Playlist / arrangement, detachable editors, WAV export.
5. Mixer and effects, freeze/bounce.
6. Audio recording, sampler, file browser (the Record button arrives here).
7. Tune's own plugins.

## Commits

Commit and push to `main` at milestones; tag a release at the end of each phase.
