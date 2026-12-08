#pragma once

#include "Music.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include <array>
#include <map>

namespace tune
{
/**
    What the smart sample browser knows about a file: its length, tempo (loops), key (tonal
    sounds), tags (kick, snare, clap, hat, 808, perc, loop) and a few sound features to find
    similar ones. The file name wins where it says (a "120" or "Am" in the name); the audio
    fills in the rest.
*/
struct SampleInfo
{
    double seconds = 0.0;
    double bpm = 0.0;                // 0: not a loop, or no clear tempo
    juce::String key;                // "Am", "C"; empty: atonal or unclear
    juce::StringArray tags;
    std::array<float, 8> features {};

    juce::ValueTree toTree() const;
    static SampleInfo fromTree (const juce::ValueTree&);
};

namespace analysis
{
    inline const juce::StringArray allTags { "kick", "snare", "clap", "hat", "808", "perc", "loop" };

    /// Tags a file name states ("Kick_01", "HH Open", "808 Long", "Drum Loop 120").
    juce::StringArray tagsFromName (const juce::String& fileName);
    /// The tempo a file name states (a 50-220 number, or "120bpm"), or 0.
    double bpmFromName (const juce::String& fileName);

    /// Analyses mono audio (a file's channels summed). The name is used as described above.
    SampleInfo analyse (const juce::AudioBuffer<float>& mono, double sampleRate, const juce::String& fileName);
    /// Reads up to maxSeconds of a file and analyses it. Empty info (seconds 0) if unreadable.
    SampleInfo analyseFile (const juce::File&, double maxSeconds = 20.0);

    /// Tempo from the onsets (spectral flux autocorrelation, 60-200 BPM, refined so a loop is
    /// a whole number of bars when it nearly is). 0 when there's no pulse.
    double detectBpm (const juce::AudioBuffer<float>& mono, double sampleRate);
    /// Key from a chromagram (Krumhansl-Kessler); empty for atonal sounds.
    juce::String detectKey (const juce::AudioBuffer<float>& mono, double sampleRate, bool oneShot);

    /// How different two samples sound (0 = the same; tags that don't overlap add 1).
    float distance (const SampleInfo&, const SampleInfo&);
}

/**
    Analyses the sample library in the background, lowest priority, and keeps the results in
    a cache file (path, size and date: a changed file is analysed again). get() and the
    listener are message-thread only.
*/
class SampleAnalyser  : private juce::Thread,
                        private juce::AsyncUpdater
{
public:
    explicit SampleAnalyser (juce::File cacheFile);
    ~SampleAnalyser() override;

    /// The files to know about (the library's index); those not cached are queued.
    void setFiles (const juce::Array<juce::File>&);
    /// Analyses one file now if it isn't known (e.g. a file dropped from elsewhere).
    std::optional<SampleInfo> getOrAnalyse (const juce::File&);
    std::optional<SampleInfo> get (const juce::File&) const;
    int getNumPending() const;

    /// Waits for the queue to empty (tests).
    bool waitUntilIdle (int timeoutMs);

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void sampleAnalysisChanged() = 0;
    };

    void addListener (Listener* l)      { listeners.add (l); }
    void removeListener (Listener* l)   { listeners.remove (l); }

private:
    struct Cached
    {
        juce::int64 size = 0, modified = 0;
        SampleInfo info;
    };

    juce::File cacheFile;
    mutable juce::CriticalSection lock;
    std::map<juce::String, Cached> cache;
    juce::Array<juce::File> queue;
    std::atomic<int> unsaved { 0 };
    juce::ListenerList<Listener> listeners;

    static bool isCurrent (const Cached&, const juce::File&);
    void load();
    void save();
    void run() override;
    void handleAsyncUpdate() override;

    JUCE_DECLARE_NON_COPYABLE (SampleAnalyser)
};

} // namespace tune
