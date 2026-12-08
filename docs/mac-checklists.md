# Mac test checklists

Things to try on the Mac (16" MacBook Pro 2019, macOS 26) after each release, mostly the
steps that couldn't be tested live on the Windows dev PC.

## v0.9.0 — Daylight

1. First launch after updating opens in the light theme (even if you used dark before).
   Cmd+Shift+D switches to dark Daylight and back; the blue accent stays the same.
2. Top bar: project name with "Edited" under it after a change; round Play (blue), Stop
   (enabled only while playing) and Record (red icon); the recessed readout (position, BPM,
   time signature); the Pattern/Song switch slides; CPU bar and master meter on the right.
3. Numbers (position, BPM, dB, route numbers, CPU, sample counts, keys) are in JetBrains Mono;
   everything else in Inter. Check that Retina rendering is crisp.
4. Panels float with even gaps, rounded corners and soft shadows; resizing the window and
   dragging pane dividers stays smooth (no stutter while the shadows redraw).
5. Channel rack: click a green LED to mute, right-click it to solo (Cmd and Ctrl+click
   variants too); knobs have the blue arc; steps are grouped by beat with alternating off
   colours; lit steps use the channel colour; a thin level bar moves after the steps while
   playing; the selected row is tinted blue.
6. Playlist: clip name strips in the channel colour with white text (readable on yellow
   too), tinted bodies with the preview, 2 px blue playhead.
7. Mixer: select an insert; its effects show in the well on the right; click Add Effect in
   the well and add one; click an effect slot (it shouldn't vanish under the click).
8. Sample browser: Samples/Plugins switch; folders show sample counts; files whose names
   state a key (e.g. "Loop_120_Am") show a key chip; click a sample: the preview bar at the
   bottom shows its name, time and progress; its button stops it; Escape stops it too.
9. Dialogs (Settings, Export, Plugin Manager, About, the built-in effects and the sampler)
   are white in light mode and look right in dark mode.
10. Full screen any pane (the button at the right of its header, or Ctrl+Shift+F5/F6/F7/F9)
    and back; the browser and inspector slide in and out (about 180 ms).
11. Play a project: nothing but the playhead and meters should move (no flicker elsewhere);
    the CPU figure should be no higher than in v0.8.

## v0.10.0 — Automation, recording, MIDI learn, export pack

Right-click menus and modifier keys can't be driven reliably on the Windows test PC, so
most of this release's gestures were checked by engine tests only. Please try:

1. Right-click a channel's volume knob in the rack → "Create Automation Clip". The playlist
   shows a new clip on the first empty lane, the rack lists "Automation · <channel> Volume"
   after the audio tracks.
2. In the automation clip: click the line to add a point, drag points (they stay between
   their neighbours; the value shows while dragging), drag a bend handle between two points
   to curve the segment, drag the clip's right edge to change its length, right-click a
   point to delete it. Cmd+Z undoes each step.
3. Play in song mode: the knob follows the curve. Switch to pattern mode (Alt+L): the curve
   plays in the pattern too. Mute the automation row in the rack: the knob is yours again.
4. Same from a mixer fader, a pan knob, the master fader, and a knob in a built-in effect
   window (Channel EQ, Compressor...).
5. MIDI recording: select a channel with an instrument, nothing armed, press Alt+R (or
   Transport → Record). One bar of count-in clicks, then play notes on the typing keyboard
   or a MIDI keyboard; the pattern loops and each pass adds notes (overdub). Stop: the notes
   are in the piano roll; Cmd+Z takes the whole take away.
6. Transport menu: Count-In (off / 1 / 2 bars, Cmd+Alt+C), Replace Notes When Recording
   (Cmd+Alt+O: a take replaces the pattern's notes, but only if you played something),
   Quantize When Recording (Cmd+Alt+Q: starts snap to the step).
7. MIDI learn (needs a hardware controller): right-click a knob → "Link to Controller...",
   move a knob on the controller: the status bar says "… is linked to CC n", and the knob
   follows. Save, reopen: still linked. Right-click → "Unlink Controller (CC n)".
8. "Link to Controller (All Projects)..." on a channel's volume: then select another
   channel: the same hardware knob now moves that channel's volume; it also works in a new
   project. Master volume and instrument parameters work the same way.
9. Export (Cmd+R): tick WAV, MP3 and Stems; pick a key (the notes' key is suggested); the
   preview line shows "<name> - <bpm> BPM - <key>.wav". Export: the folder gets the WAV, the
   MP3 and a "… Stems" folder with a WAV per insert (plus "Master" for unrouted channels).
   Open the MP3 in Music/QuickTime: right length, plays cleanly. Exporting again asks before
   replacing. Close and reopen the dialog: every choice and the folder are remembered.
10. The typing keyboard and MIDI keyboards still play after this release's MIDI device fix:
    Cmd+T, play a few keys on the selected channel; plug in a MIDI keyboard and play it.
    (Tracktion could stop scanning MIDI devices after one slow scan, leaving none at all;
    the Windows dev PC had hit this.)

Checked live on Windows: MIDI recording (count-in, notes into the pattern, one undo takes
the take away) and the export dialog (WAV + MP3 + stems, the Replace prompt, "Exported 5
files", settings remembered).
