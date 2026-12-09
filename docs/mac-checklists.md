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

## v0.11.0 — Palette, smart browser, key lock, auto-freeze, versions, templates, chains

1. Command palette: Cmd+K, type "pia" → "Piano Roll" commands show their shortcuts; Return
   runs one. Type part of a plugin, sample, channel, pattern or insert name and pick it.
   Open the palette again: what you just ran is listed first.
2. Sample browser: after adding a sample folder, give it a minute; file rows get key and
   tempo chips and tags. The three filter boxes (Sound, Key, BPM) narrow the list and are
   remembered. Right-click a file → "Find Similar Sounds": the closest sounds come first.
   The sync button on the right of the preview bar: on, a loop previews at the project
   tempo and in the project key; off, as recorded.
3. Top bar KEY field: click it → pick a key (or "Detect From Notes"); "Key Lock" in the same
   menu (Cmd+Alt+K) shows a lock next to the key. The piano roll shades rows outside the
   scale; with the lock on, drawn and moved notes land in the scale and Up/Down steps by
   scale degree. Cmd+Z undoes the key and the lock.
4. Chord tool: click the toolbar's layers button (or Alt+6): a chord box appears; choose
   "Triad in key", "7th in key", "Maj7"... Click in the grid: the chord is stamped and can
   be dragged straight away. Without a key the in-key items aren't offered.
5. With a key and Key Lock on, drag a tonal one-shot (a bass or synth note with a key in its
   name, say "Bass_F") from the browser onto the channel rack: the status bar says it was
   pitched by N semitones to fit, and it plays in key. Drums aren't pitched.
6. Auto-freeze: with a few heavy synth channels (Surge XT), play for a few seconds, stop,
   then leave the Mac alone for about two minutes: the channels you didn't select show a
   snowflake and "Auto-frozen" in the rack, and the CPU meter drops. Select one: it unfreezes
   at once. Channel → Auto-Freeze Idle Channels (Cmd+Alt+Shift+F) turns it off.
7. Versions: File → Versions... (Cmd+Alt+H). Save a version with a note; change something;
   select the version → Compare: the A / B switch swaps your work and the version; Keep
   Current or Keep Version ends it. Restore: the project goes back, and "Before restore" is
   listed so you can undo the restore. Cmd+S adds a "Saved" version.
8. Templates: File → Save as Template... (Cmd+Alt+Shift+S), name it (you can type at once).
   Cmd+N now shows "Empty Project" and your templates under the project name; arrow keys and
   Return work. A project from a template is "Untitled", not "Edited". File → New From
   Template lists them too, with "Show Templates Folder".
9. Effect chains: select a mixer insert with a couple of effects → Mixer → Save Effect
   Chain... (Cmd+Alt+Shift+E). The browser (Plugins) lists it under "Effect Chains" with its
   effects. Drag it onto another mixer strip (the strip lights up blue): the effects are
   added with their settings; Cmd+Z takes the whole chain away. Double-clicking it adds it to
   the selected insert. Try the master strip too: it now takes up to 10 effects (it stopped at
   3 before this release).
10. Opening a saved project no longer shows "Edited" straight away.
11. The "Tune quit unexpectedly" window's Close button: on Windows one click didn't close it
    (the title bar's X did). Check it closes with one click on the Mac.

Checked live on Windows: the sample browser filters, sync and preview; the key menu, key
lock, lock icon and scale shading; stamping a chord in key and undoing it; auto-freeze
(three idle Surge channels frozen, selecting one unfroze it); versions (save, compare A/B,
keep current, restore, which crashed at first and was fixed); templates (save, the New
chooser, a project from a template); effect chains (save, drag onto a strip).
Not checked live: Find Similar (right-click), pitching a dropped sample, choosing in the
chord box and the chord toolbar button (clicks there were ignored by the test setup).

## v0.11.1 — Show All Key Labels

1. Piano roll: View → Piano Roll → Show All Key Labels (Opt+N), or right-click the piano
   keyboard. Every key shows its name (C5, C#5, D5...), black keys in light text inside the
   key, the Cs a little bolder. Turning it off leaves only the Cs labelled.
2. The labels stay readable in light and dark (Cmd+Shift+D), and with the piano roll
   detached (Shift+F7) or full screen.
3. Set a key (KEY in the top bar, say A minor) and turn Key Lock on: the scale marks stay
   on the right of the keyboard and the labels of notes outside the scale (all the black
   keys in A minor) are dimmed. Key lock off: nothing is dimmed.
4. Quit and reopen Tune: the setting is remembered.
5. Opt+N on the Mac: check it toggles the labels and doesn't type a character instead
   (Option+N is a dead key for "~" on some layouts).

Checked live on Windows: the menu item and Alt+N, the right-click menu, labels in light and
dark, dimming with key lock in A minor, the setting kept after a relaunch.
