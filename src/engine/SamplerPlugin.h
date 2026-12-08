#pragma once

#include "TracktionIncludes.h"

namespace tune
{
/**
    Tune's sampler: plays one audio file across the keyboard (FL Studio's Sampler channel).

    Settings: root key, pitch (semitones and cents), volume, an ADSR envelope, the start and
    end of the region that plays (fractions of the file), a low-pass filter and reverse. All
    but reverse are automatable parameters; everything is saved in the plugin's state, and
    the sample is referred to by its full path.

    The audio thread never allocates or locks: the file is read on the message thread into
    a Sample, published through an atomic pointer, and an old Sample is freed (on the
    message thread) only once it has been retired for a while.
*/
class SamplerPlugin  : public te::Plugin,
                       private juce::Timer
{
public:
    SamplerPlugin (te::PluginCreationInfo);
    ~SamplerPlugin() override;

    static const char* xmlTypeName;
    static constexpr int maxVoices = 32;

    //==============================================================================
    /// Loads a file (undoably: the path is part of the state). False and an error if it
    /// can't be read. An empty file clears the sample.
    bool setSampleFile (const juce::File&, juce::String& error);
    juce::File getSampleFile() const;
    /// The loaded audio (null when there is none): for drawing the waveform.
    struct Sample  : public juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<Sample>;
        juce::File file;
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
        double lengthSeconds() const { return sampleRate > 0 ? audio.getNumSamples() / sampleRate : 0.0; }
    };
    Sample::Ptr getSample() const        { return sample; }
    /// Why the saved file couldn't be loaded (it moved, say), or empty.
    juce::String getLoadError() const    { return loadError; }

    /// Audio files the sampler (and the sample browser) can open.
    static juce::String getWildcard();
    static bool canLoad (const juce::File&);

    te::AutomatableParameter::Ptr rootParam, tuneParam, fineParam, volumeParam,
                                  attackParam, decayParam, sustainParam, releaseParam,
                                  startParam, endParam, cutoffParam, resonanceParam;
    juce::CachedValue<bool> reverse;

    /** Slices (FL's chop): the starts of the slices, as fractions of the file, ascending.
        With slices, the root key plays the first slice, the key above the second, and so
        on, each at its own pitch (tune and fine still apply); a slice runs to the next one's
        start, the last to the end marker. Undoable (part of the state). Empty: no slices. */
    void setSlices (const juce::Array<float>& startFractions);
    juce::Array<float> getSlices() const;
    static constexpr int maxSlices = 64;

    /// Set by the app: builds the sampler's window.
    static std::function<std::unique_ptr<te::Plugin::EditorComponent> (SamplerPlugin&)> editorFactory;

    //==============================================================================
    juce::String getName() const override                   { return "Sampler"; }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getVendor() override                       { return "Tune"; }
    juce::String getShortName (int) override                { return "Smplr"; }
    juce::String getSelectableDescription() override        { return "Sampler"; }
    bool isSynth() override                                 { return true; }
    bool takesMidiInput() override                          { return true; }
    bool takesAudioInput() override                         { return false; }
    bool producesAudioWhenNoAudioInput() override           { return true; }
    int getNumOutputChannelsGivenInputs (int) override      { return 2; }
    BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;
    std::unique_ptr<EditorComponent> createEditor() override;

private:
    juce::CachedValue<float> rootValue, tuneValue, fineValue, volumeValue,
                             attackValue, decayValue, sustainValue, releaseValue,
                             startValue, endValue, cutoffValue, resonanceValue;
    juce::CachedValue<juce::String> fileValue, slicesValue;
    juce::String appliedSlices;
    void applySlices();   // the state's slices to the audio thread's copy

    // Message thread.
    Sample::Ptr sample;
    juce::String loadedPath, loadError;
    struct Retired { Sample::Ptr sample; juce::uint32 time; };
    std::vector<Retired> retired;
    void publish (Sample::Ptr);
    void loadFromState();
    void timerCallback() override;

    // Audio thread.
    std::atomic<Sample*> playing { nullptr };
    std::array<std::atomic<float>, maxSlices> sliceStarts {};
    std::atomic<int> numSlices { 0 };

    struct Voice
    {
        bool active = false;
        int key = 60;      // the key that started it (sets the pitch)
        int note = -1;     // the key whose note-off releases it; -1 once releasing
        int slice = -1;    // the slice it plays, or -1 for the whole region
        const Sample* sample = nullptr;
        double position = 0.0;
        float gain = 0.0f;
        juce::uint32 age = 0;
        juce::ADSR envelope;
    };

    std::array<Voice, maxVoices> voices;
    juce::uint32 nextAge = 0;
    double outputRate = 44100.0;
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::SmoothedValue<float> smoothedGain;

    void startVoice (int note, float velocity, const Sample&);
    void stopNote (int note);
    void renderVoices (juce::AudioBuffer<float>&, int start, int numSamples, const Sample*);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerPlugin)
};

} // namespace tune
