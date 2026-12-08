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
