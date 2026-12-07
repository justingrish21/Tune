#pragma once

#include "TracktionIncludes.h"

namespace tune
{
class Project;

/**
    Periodic autosave and crash detection.

    While Tune runs, a session marker file sits in the autosave folder. A clean quit deletes
    it, so if it is still there at the next launch Tune crashed (or was killed) and the
    autosave it points at holds the unsaved work.

    Snapshots are taken on the message thread and written by a background thread, so a
    large project never stalls the UI while it is being written.
*/
class Autosave  : private juce::Timer
{
public:
    explicit Autosave (juce::File autosaveFolder, int intervalSeconds = 60);
    ~Autosave() override;

    /// Starts tracking a project (or nothing). Writes the session marker.
    void setProject (Project*);

    /// Writes the current project now if it has changed since the last autosave.
    /// Returns once the write has finished.
    void saveNowAndWait();

    /// Call on a clean quit (after any save prompts): removes the marker and autosave.
    void endSessionCleanly();

    struct Recovery
    {
        juce::File autosaveFile;    ///< Holds the unsaved work.
        juce::File originalFile;    ///< The project it belongs to; empty if never saved.
        juce::Time savedAt;
    };

    /// Looks for unsaved work left by a session that didn't end cleanly.
    static std::optional<Recovery> findRecovery (const juce::File& autosaveFolder);

    /// Removes a leftover marker/autosave once the user has decided what to do with it.
    static void discardRecovery (const juce::File& autosaveFolder);

    juce::File getAutosaveFile() const  { return autosaveFile; }

private:
    juce::File folder, markerFile, autosaveFile;
    Project* project = nullptr;
    juce::uint64 lastSavedCounter = 0;
    juce::ThreadPool writer { juce::ThreadPoolOptions{}.withThreadName ("Tune autosave").withNumberOfThreads (1) };

    void writeMarker();
    void autosaveIfNeeded (bool wait);
    void timerCallback() override;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Autosave)
    JUCE_DECLARE_NON_COPYABLE (Autosave)
};

} // namespace tune
