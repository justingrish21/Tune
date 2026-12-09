# Tune

A free, cross-platform digital audio workstation for Windows and macOS, with an
FL Studio-style workflow and a clean, Apple-like design.

> Early development. Phases 1 to 6 are done: the app shell, VST3/AU plugin hosting with
> an effect chain per channel, FL Studio-style patterns with a channel rack step sequencer
> and a piano roll, a playlist to arrange patterns and audio into a song and export it as
> WAV, a mixer with built-in effects, and audio recording. Tune's own instruments come next.

## What works now

- Transport: play/stop, pattern or song mode, song loop, tempo, time signature, pattern
  selector and length, metronome, CPU meter, master meter.
- Plugins: out-of-process VST3 scanning (AU too on the Mac), a searchable browser with
  favourites, a plugin manager (enable/disable, folders, blocked plugins).
- Samples: a sample browser with your own folders, search and favourites; click a sample to
  hear it (loops follow the project tempo), double-click or drag it to the channel rack for a
  sampler channel, or drop it on a channel to replace its sound.
- Sampler: root key, pitch, fine tune, volume, ADSR envelope, start/end markers on the
  waveform, low-pass filter with resonance, reverse.
- Channels: add an instrument, then up to ten effects; volume, pan, mute, solo, meters,
  rename, colour, clone (with the instrument's settings and effects), drag to reorder
  effects, bypass, plugin windows, latency compensation.
- Patterns: as many as you like; new, clone, rename, colour, delete, switch while playing.
  The current pattern loops.
- Channel rack: a sixteenth-note step sequencer per channel; channels with piano-roll notes
  show them in miniature. Select several channels (Ctrl/Shift-click), fill each 2, 4 or 8
  steps or clear them, drag channels (or Alt+Up/Down) to reorder, and sort them into
  groups (Drums, Melody...) with a picker at the top to show one group or all.
- Piano roll: FL's draw, paint, delete, select and slice tools; move and resize notes,
  velocity lane, snap, zoom, transpose, nudge, cut/copy/paste, duplicate into the next bar,
  quantize, ghost notes from the other channels, full screen; the keys play the channel.
- Playlist: place patterns on lanes, move, lengthen (a clip repeats its pattern), delete,
  select, cut/copy/paste, duplicate, quantize, snap, zoom; click the ruler to play the song
  from there. Clips show their pattern FL-style (drum hits and a mini piano roll in the
  channels' colours, the name on a header strip) and follow every edit. Double-click a
  pattern clip to edit it, an audio clip for its settings, empty space to place the pattern.
- Mixer (F9): a master and up to 32 inserts, each with a fader, pan, mute, solo, stereo meter,
  ten effect slots and post-fader sends; route channels to inserts from the rack, route the
  selected channels to the selected insert (Ctrl+Alt+L), or give every channel an insert
  of its own named and coloured after it (Alt+Shift+L).
- Full screen for any pane: the playlist, channel rack, piano roll or mixer (button on the
  pane, or Ctrl+Shift+F5/F6/F7/F9).
- Built-in effects with Tune's own windows: Channel EQ (drag the bands on the curve),
  Compressor (with sidechain from another channel), Limiter, Reverb, Delay (ping-pong) and
  Filter (low- or high-pass).
- Freeze a channel to free its plugins' CPU, or bounce its pattern to a sample on a new
  sampler channel.
- Audio: record from your audio interface into armed audio tracks (Alt+R, or the record
  button), with input monitoring, punch in/out over a time selection dragged in the playlist
  ruler, and loop recording that keeps every pass as a take. Import or drop audio files on
  the playlist. Audio clips show their waveform; trim either edge, drag fade handles, and
  change gain, pitch (keeping the length), reverse, or follow the project tempo. The slicer
  cuts clips on the grid or at their hits, or chops a clip into a sampler channel with a
  slice on each key from C5 up and a pattern that plays the loop at any tempo (Alt+Shift+S).
- Detach the playlist, channel rack, piano roll or mixer into windows of their own (Shift+F5/F6/F7/F9).
- Export (Ctrl+R): the song or the current pattern as WAV and/or MP3 (LAME, 128-320 kbps) and
  a WAV stem per insert, in one go, into a folder Tune remembers. Files are named
  "<project> - <bpm> BPM - <key>"; the key is the project's, or the one Tune hears in the notes.
- Automation clips: right-click any knob or fader → Create Automation Clip. Draw points and
  bend the curves between them in the playlist; plays in song and pattern mode; undoable.
- MIDI recording: with no audio track armed, Record (Alt+R) records notes into the selected
  channel's pattern, with a count-in, overdub or replace, and quantize as you record.
- MIDI learn: right-click a knob or fader → Link to Controller, then move a hardware knob.
  Links are saved with the project, or for every project (master, the selected channel's
  volume and pan, or the selected channel's instrument).
- Play the selected channel from the computer keyboard (FL's layout) or any MIDI input.
- Projects: new, open, save, undo/redo, autosave and crash recovery.
- The Daylight look: floating white panels on a soft grey window, pill controls, one blue
  accent, Inter for text and JetBrains Mono for every number. A matching dark Daylight
  (Ctrl+Shift+D) keeps the same shapes; the accent colour can still be changed.
- Smart sample browser: folders with sample counts; Tune works out each sample's key and
  tempo in the background and tags kicks, snares, claps, hats, 808s, percussion and loops.
  Filter by sound, key and tempo, right-click → Find Similar Sounds, and preview at the
  project's tempo and key.
- Command palette (Ctrl+K): type a few letters to run any command or find a plugin, sample,
  channel, pattern or mixer insert.
- Project key in the top bar, with Key Lock: the piano roll shades notes outside the scale
  and snaps to it, the chord tool (Alt+6) stamps chords in the key, and samples dropped into
  a sampler are pitched into it.
- Show All Key Labels (Alt+N, or right-click the piano keyboard): every key shows its note
  name; with Key Lock on, the notes outside the scale are dimmed.
- Auto-freeze: heavy channels you haven't touched for a while are frozen while Tune is idle
  (a snowflake in the channel rack) and unfrozen the moment you touch them.
- Versions (File → Versions...): a snapshot every few minutes and on every save, the last 50
  kept. Compare one with your current work (A/B) or restore it.
- Templates: File → Save as Template..., then New Project offers it. Effect chains: Mixer →
  Save Effect Chain... keeps a mixer track's effects with their settings; drag it from the
  browser onto any mixer strip.
- Every action has a keyboard shortcut; see `CLAUDE.md` for the list.

## Known issues

- A plugin that crashes takes Tune down with it (plugins run inside Tune's process). Tune
  autosaves right after a plugin is added, so choose **Restore** on the next launch to get
  your work back. On the next launch Tune also shows the crash report, with a button to
  copy it; reports are kept in the `Crash Reports` folder in Tune's settings folder.
  A plugin that crashes or hangs while being *scanned* only takes the scanner down: it is
  blocked and the scan carries on.

## Download

- **Releases:** [github.com/justingrish21/Tune/releases](https://github.com/justingrish21/Tune/releases)
  has `Tune-windows-x64.zip` and `Tune-macos-intel.zip` for each version.
- **Install or update on a Mac (Intel, macOS 26 or later)** in one step: paste this into
  Terminal. It downloads the latest release, quits Tune if it's open (you're asked about
  unsaved changes as usual), replaces /Applications/Tune.app, clears the quarantine flag and
  opens the new version.

  ```
  curl -fsSL https://raw.githubusercontent.com/justingrish21/Tune/main/scripts/update-mac.sh | bash
  ```

- **macOS builds between releases:** every push to `main` builds `Tune-macos-intel` in
  GitHub Actions (open the latest green CI run, then **Artifacts**). It is ad-hoc signed,
  not notarised, so macOS blocks it the first time: unzip it, move Tune.app to
  Applications, then either run `xattr -dr com.apple.quarantine /Applications/Tune.app`
  in Terminal, or open it once, click **Done**, and choose **Open Anyway** in
  System Settings > Privacy & Security.

## Building on Windows

Requirements: Visual Studio 2022 with "Desktop development with C++", CMake 3.25+, Git.

```
git clone --recursive https://github.com/justingrish21/tune.git
cd tune
cmake --preset windows
cmake --build --preset windows-release --target Tune
```

The app is at `build/windows/src/Tune_artefacts/Release/Tune.exe`.

Run the engine tests with:

```
cmake --build --preset windows-release --target tune_tests
ctest --preset windows-release
```

## Licence

GPLv3. See `LICENSE` and `THIRD_PARTY_NOTICES.md`.
