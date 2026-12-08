#pragma once

#include "TracktionIncludes.h"

namespace tune
{
/**
    Tune's limiter: keeps the output under a ceiling, the last thing on the master.

    Input gain, ceiling and release are automatable parameters. Gain reduction is linked across
    the channels and looks 1.5 ms ahead (reported as latency, which Tracktion compensates),
    so the gain is already down when a peak arrives; a hard clip at the ceiling catches what
    the envelope misses. The audio thread doesn't allocate: the look-ahead buffers are made
    in initialise().
*/
class LimiterPlugin  : public te::Plugin
{
public:
    LimiterPlugin (te::PluginCreationInfo);
    ~LimiterPlugin() override;

    static const char* xmlTypeName;
    static constexpr double lookAheadSeconds = 0.0015;

    te::AutomatableParameter::Ptr inputParam, ceilingParam, releaseParam;

    /// The gain reduction applied most recently, in dB (0 or below). Read by the editor.
    float getGainReductionDb() const noexcept   { return reductionDb.load (std::memory_order_relaxed); }

    juce::String getName() const override                   { return "Limiter"; }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getVendor() override                       { return "Tune"; }
    juce::String getShortName (int) override                { return "Limit"; }
    juce::String getSelectableDescription() override        { return "Limiter"; }
    int getNumOutputChannelsGivenInputs (int numInputs) override  { return juce::jmin (numInputs, 2); }
    BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
    double getLatencySeconds() override                     { return lookAheadSeconds; }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

private:
    juce::CachedValue<float> inputValue, ceilingValue, releaseValue;

    // Audio thread state, sized in initialise().
    juce::AudioBuffer<float> delayLine;     // the delayed signal, per channel
    std::vector<float> targetGains;         // the gain each sample in the window needs
    int lookAhead = 1, writePos = 0;
    float gain = 1.0f;
    double sampleRate = 44100.0;
    std::atomic<float> reductionDb { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LimiterPlugin)
};

} // namespace tune
