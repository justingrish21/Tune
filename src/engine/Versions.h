#pragma once

#include "Project.h"

namespace tune
{
/**
    A project's version history: snapshots taken every few minutes while it changes, and on
    every save, each with the time and a note ("Saved", "Auto", or the user's own). The last
    50 are kept, per project, in "<settings>/Versions/<project>/" (an untitled project's in
    "Untitled"), so they never clutter the project's folder.

    A snapshot is the same XML as an autosave, so restoring is Project::loadRecovered.
    Message-thread object.
*/
class Versions  : private juce::Timer
{
public:
    static constexpr int maxVersions = 50;
    static constexpr int autoSnapshotMinutes = 5;

    struct Version
    {
        juce::File file;
        juce::Time time;
        juce::String note;
    };

    explicit Versions (juce::File rootFolder);
    ~Versions() override;

    /// The project to watch (null for none). Auto-snapshots follow its changes.
    void setProject (Project*);

    /// Takes a snapshot now. Returns false if writing failed.
    bool snapshot (const juce::String& note);

    /// Newest first.
    juce::Array<Version> getVersions() const;

    /// The timer's check (every 30 s): snapshots "Auto" if the project changed since the last
    /// snapshot, at least autoSnapshotMinutes ago, and isn't playing. Returns true if it did.
    bool maybeAutoSnapshot (juce::Time now);

    /// The folder this project's versions are in.
    juce::File getFolder() const;

    /// Told when the list changes.
    std::function<void()> onChanged;

private:
    juce::File root;
    Project* project = nullptr;
    juce::uint64 lastSnapshotChange = 0;
    juce::Time lastSnapshotTime;

    void prune();
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE (Versions)
};

} // namespace tune
