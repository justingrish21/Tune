#pragma once

#include "TracktionIncludes.h"

namespace tune
{
/**
    Tune's delay: a stereo echo with time, feedback, mix and an optional ping-pong.

    Written for Tune (rather than using Tracktion's delay) because the buffer must never grow on
    the audio thread: it holds maxTimeSeconds and is made in initialise(). Changes of time glide
    (interpolated reads), so turning the knob doesn't click.
*/
class StereoDelayPlugin  : public te::Plugin
{
public:
    StereoDelayPlugin (te::PluginCreationInfo);
    ~StereoDelayPlugin() override;

    static const char* xmlTypeName;
    static constexpr double maxTimeSeconds = 2.0;

    te::AutomatableParameter::Ptr timeParam, feedbackParam, mixParam;
    juce::CachedValue<bool> pingPong;

    juce::String getName() const override                   { return "Delay"; }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getVendor() override                       { return "Tune"; }
    juce::String getShortName (int) override                { return "Delay"; }
    juce::String getSelectableDescription() override        { return "Delay"; }
    int getNumOutputChannelsGivenInputs (int) override      { return 2; }
    BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
    double getTailLength() const override                   { return maxTimeSeconds * 4.0; }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

private:
    juce::CachedValue<float> timeValue, feedbackValue, mixValue;

    juce::AudioBuffer<float> buffer;    // made in initialise()
    int writePos = 0;
    double sampleRate = 44100.0;
    juce::SmoothedValue<float> delaySamples;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StereoDelayPlugin)
};

} // namespace tune
