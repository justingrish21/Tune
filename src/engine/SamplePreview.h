#pragma once

#include "TracktionIncludes.h"

namespace tune
{
/// How the browser's "play in the project's tempo and key" setting changes a preview.
/// (Outside SamplePreview: clang won't take a nested struct with default member
/// initialisers as a default argument inside its own class.)
struct SamplePreviewSync
{
    double sourceBpm = 0.0;   // a loop's tempo (from analysis): stretched to the project's
    int semitones = 0;        // pitch shift into the project's key
};

/**
    Plays an audio file once, for auditioning in the sample browser. Loops with tempo
    information (Acid or Apple Loop metadata) are stretched to the project's tempo.

    Runs in a small Edit of its own, alongside the project, so it plays whether or not the
    project is playing. One file at a time: playing another replaces it.
*/
class SamplePreview  : private juce::Timer
{
public:
    explicit SamplePreview (te::Engine&);
    ~SamplePreview() override;

    using Sync = SamplePreviewSync;

    /// Plays a file from the start; matchTempoOf (the project) sets the tempo for loops.
    void play (const juce::File&, const te::Edit* matchTempoOf, Sync sync = {});
    void stop();

    bool isPlaying() const;
    juce::File getFile() const          { return isPlaying() ? file : juce::File(); }
    /// How far through the file the preview is (0 to 1), and how long the file plays for.
    double getProgress() const;
    double getLengthSeconds() const     { return length; }

    /// Called when playback starts or stops (on the message thread).
    std::function<void()> onStateChanged;

private:
    te::Engine& engine;
    std::unique_ptr<te::Edit> edit;
    juce::File file;
    double length = 0.0;
    double startedAt = 0.0;   // ms
    bool playing = false;

    void applySync (Sync, const te::Edit* project);
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE (SamplePreview)
};

} // namespace tune
