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
- Non-ASCII text in code uses `juce::String::fromUTF8` (a plain `const char*` with UTF-8
  bytes trips a JUCE assertion).

## Layout

```
CMakeLists.txt          top level: JUCE + Tracktion (submodule), options, Mac deployment target
cmake/                  Dependencies.cmake (ASIO SDK, Catch2), TuneDeps.cmake (tune_deps static lib)
external/tracktion_engine   pinned submodule (develop, includes JUCE as its own submodule)
resources/fonts, icons  Inter (OFL) and Lucide (ISC) - embedded as TuneBinaryData
src/engine/             tune_core: no UI. TuneEngine, Project, PluginCatalog, Autosave, LiveInput, Music.h
src/app/                Main, Session (open/save/recovery), MainComponent (commands, menus), ComputerKeyboard
src/ui/design/          Theme (palette, metrics), Fonts, Icons, TuneLookAndFeel
src/ui/controls/        IconButton, ValueField, Knob, Fader, LevelMeter, ReadoutBubble, SearchField
src/ui/shell/           TransportBar, StatusBar, ChannelList, Inspector, PluginBrowser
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

Universal binary (arm64 + x86_64), ad-hoc signed, built only in GitHub Actions.
`TUNE_MACOS_DEPLOYMENT_TARGET` is `PLACEHOLDER` until the MacBook's macOS version is
known; configuring on macOS fails until it is set (top-level CMakeLists.txt, the `macos`
preset and `.github/workflows/ci.yml`). The macOS CI job is switched off (`if: false`)
until then.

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
| Loop / Metronome | Ctrl+L / Ctrl+M |
| Add instrument | Ctrl+Shift+A |
| Delete channel | Ctrl+Delete (or Delete in the channel list) |
| Rename channel | F2 |
| Select next / previous channel | Down / Up |
| Show instrument window | Return |
| Mute / Solo selected channel | Alt+M / Alt+S |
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
`typingKeyboard`, `typingKeyboardOctave`, `firstScanDone`, plus PluginCatalog's favourites,
disabled plugins and custom folders.

## Phases

1. Shell: transport, status bar, audio settings, theme toggle. **(done)**
2. Plugins and a simple channel list: hosting, scanning, browser, inspector, typing keyboard. **(done)**
3. Channel rack, step sequencer, piano roll (the channel list grows into the rack).
4. Playlist / arrangement, detachable editors, WAV export.
5. Mixer and effects, freeze/bounce.
6. Audio recording, sampler, file browser (the Record button arrives here).
7. Tune's own plugins.

## Commits

Commit and push to `main` at milestones; tag a release at the end of each phase.
