#include "StereoDelayPlugin.h"

namespace tune
{
const char* StereoDelayPlugin::xmlTypeName = "tuneDelay";

namespace
{
    const juce::Identifier timeID ("time"), feedbackID ("feedback"), mixID ("mix"), pingPongID ("pingPong");

    juce::String percent (float v)       { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
    juce::String ms (float v)            { return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " ms" : juce::String (v / 1000.0f, 2) + " s"; }
    float parse (const juce::String& s)  { return s.getFloatValue(); }
}

StereoDelayPlugin::StereoDelayPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    juce::NormalisableRange<float> timeRange (1.0f, (float) (maxTimeSeconds * 1000.0));
    timeRange.setSkewForCentre (300.0f);

    timeParam     = addParam ("time", "Time", timeRange, ms, parse);
    feedbackParam = addParam ("feedback", "Feedback", { 0.0f, 0.95f }, percent, parse);
    mixParam      = addParam ("mix", "Mix", { 0.0f, 1.0f }, percent, parse);

    auto* um = getUndoManager();
    timeValue.referTo (state, timeID, um, 375.0f);
    feedbackValue.referTo (state, feedbackID, um, 0.35f);
    mixValue.referTo (state, mixID, um, 0.3f);
    pingPong.referTo (state, pingPongID, um, false);

    timeParam->attachToCurrentValue (timeValue);
    feedbackParam->attachToCurrentValue (feedbackValue);
    mixParam->attachToCurrentValue (mixValue);
}

StereoDelayPlugin::~StereoDelayPlugin()
{
    notifyListenersOfDeletion();

    for (auto* p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void StereoDelayPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    buffer.setSize (2, (int) std::ceil (maxTimeSeconds * sampleRate) + 4);
    delaySamples.reset (sampleRate, 0.08);
    delaySamples.setCurrentAndTargetValue ((float) (timeParam->getCurrentValue() * 0.001 * sampleRate));
    reset();
}

void StereoDelayPlugin::deinitialise()
{
}

void StereoDelayPlugin::reset()
{
    buffer.clear();
    writePos = 0;
}

void StereoDelayPlugin::applyToBuffer (const te::PluginRenderContext& rc)
{
    if (rc.destBuffer == nullptr || buffer.getNumSamples() == 0)
        return;

    auto& dest = *rc.destBuffer;
    const int start = rc.bufferStartSample, numSamples = rc.bufferNumSamples;
    const int size = buffer.getNumSamples();

    if (dest.getNumChannels() == 0)
        return;

    const auto feedback = feedbackParam->getCurrentValue();
    const auto mix = mixParam->getCurrentValue();
    const bool cross = pingPong.get();
    delaySamples.setTargetValue (juce::jlimit (1.0f, (float) (size - 3), (float) (timeParam->getCurrentValue() * 0.001 * sampleRate)));

    float* left = dest.getWritePointer (0, start);
    float* right = dest.getNumChannels() > 1 ? dest.getWritePointer (1, start) : nullptr;
    float* lineL = buffer.getWritePointer (0);
    float* lineR = buffer.getWritePointer (1);

    auto read = [size] (const float* line, float pos)
    {
        // Linear interpolation between the two samples around a fractional position.
        const auto i = (int) pos;
        const auto frac = pos - (float) i;
        const auto a = line[i % size], b = line[(i + 1) % size];
        return a + (b - a) * frac;
    };

    for (int i = 0; i < numSamples; ++i)
    {
        const auto inL = left[i];
        const auto inR = right != nullptr ? right[i] : inL;

        auto readPos = (float) writePos - delaySamples.getNextValue();
        if (readPos < 0.0f)
            readPos += (float) size;

        const auto echoL = read (lineL, readPos), echoR = read (lineR, readPos);

        // Ping-pong: each channel's echo feeds the other side, starting from a mono sum on the left.
        if (cross)
        {
            lineL[writePos] = 0.5f * (inL + inR) + echoR * feedback;
            lineR[writePos] = echoL * feedback;
        }
        else
        {
            lineL[writePos] = inL + echoL * feedback;
            lineR[writePos] = inR + echoR * feedback;
        }

        JUCE_UNDENORMALISE (lineL[writePos]);
        JUCE_UNDENORMALISE (lineR[writePos]);

        left[i] = inL * (1.0f - mix) + echoL * mix;
        if (right != nullptr)
            right[i] = inR * (1.0f - mix) + echoR * mix;

        writePos = (writePos + 1) % size;
    }
}

void StereoDelayPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, timeValue, feedbackValue, mixValue, pingPong);

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

} // namespace tune
