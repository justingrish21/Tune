# Patches to the pinned Tracktion Engine checkout

The top-level `CMakeLists.txt` applies every `tracktion-*.patch` here to
`external/tracktion_engine` at configure time, once (it skips a patch that is already
applied). `.gitmodules` sets `ignore = dirty`, so the patched submodule doesn't show up in
`git status`.

If the submodule is moved to a newer Tracktion commit and a patch no longer applies,
configuring stops with an error: check whether upstream has fixed the problem, then delete
or regenerate the patch (`git -C external/tracktion_engine diff > cmake/patches/<name>.patch`).

| Patch | Why |
|---|---|
| `tracktion-realtime-worker-threads.patch` | Tracktion's audio worker threads (they run plugins in parallel) are meant to get real-time priority, but upstream upgrades the thread that *creates* them instead (on macOS that is often the message thread), with processing-time options computed from a block size of 0. With the patch each worker makes itself a macOS time-constraint thread before joining the audio device's workgroup, and on Windows keeps Tracktion's time-critical priority. |
| `tracktion-controller-hook.patch` | MIDI learn. Tracktion sends every controller move to the focused Edit's `ParameterControlMappings::sendChange`, whose own learning needs Tracktion's mapping UI and keeps its mappings in a format Tune doesn't use. The patch adds an `onControllerMoved` hook that sees each move first; Tune's `Project::handleControllerMove` takes it (links per project and for every project). |
| `tracktion-midi-first-scan.patch` | No MIDI devices at all, the typing keyboard included, on any machine where one MIDI scan ever took over 0.2 s. Tracktion then saves the MIDI scan interval as 0, and on every later launch `DeviceManager::initialise` queued its first MIDI scan and *then* called `restartMidiCheckTimer`, which with an interval of 0 stops the timer and so cancels that scan. The patch queues the first scan after. |
