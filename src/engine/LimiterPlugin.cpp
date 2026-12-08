#include "LimiterPlugin.h"

namespace tune
{
const char* LimiterPlugin::xmlTypeName = "tuneLimiter";

namespace
{
    const juce::Identifier inputID ("input"), ceilingID ("ceiling"), releaseID ("release");

    juce::String db (float v)       { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; }
    juce::String ms (float v)       { return juce::String (juce::roundToInt (v)) + " ms"; }
    float parse (const juce::String& s)  { return s.getFloatValue(); }
}

LimiterPlugin::LimiterPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    juce::NormalisableRange<float> releaseRange (1.0f, 1000.0f);
    releaseRange.setSkewForCentre (100.0f);

    inputParam   = addParam ("input", "Gain", { 0.0f, 24.0f }, db, parse);
    ceilingParam = addParam ("ceiling", "Ceiling", { -24.0f, 0.0f }, db, parse);
    releaseParam = addParam ("release", "Release", releaseRange, ms, parse);

    auto* um = getUndoManager();
    inputValue.referTo (state, inputID, um, 0.0f);
    ceilingValue.referTo (state, ceilingID, um, -0.3f);
    releaseValue.referTo (state, releaseID, um, 100.0f);

    inputParam->attachToCurrentValue (inputValue);
    ceilingParam->attachToCurrentValue (ceilingValue);
    releaseParam->attachToCurrentValue (releaseValue);
}

LimiterPlugin::~LimiterPlugin()
{
    notifyListenersOfDeletion();

    for (auto* p : getAutomatableParameters())
        p->detachFromCurrentValue();
}

void LimiterPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    lookAhead = juce::jmax (1, juce::roundToInt (lookAheadSeconds * sampleRate));

    // One more slot than the look-ahead: a sample comes out exactly lookAhead samples later.
    delayLine.setSize (2, lookAhead + 1);
    targetGains.assign ((size_t) lookAhead + 1, 1.0f);
    reset();
}

void LimiterPlugin::deinitialise()
{
}

void LimiterPlugin::reset()
{
    delayLine.clear();
    std::fill (targetGains.begin(), targetGains.end(), 1.0f);
    writePos = 0;
    gain = 1.0f;
    reductionDb.store (0.0f, std::memory_order_relaxed);
}

void LimiterPlugin::applyToBuffer (const te::PluginRenderContext& rc)
{
    if (rc.destBuffer == nullptr || targetGains.empty())
        return;

    auto& buffer = *rc.destBuffer;
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    const int start = rc.bufferStartSample, numSamples = rc.bufferNumSamples;

    if (numChannels == 0)
        return;

    const auto inputGain = juce::Decibels::decibelsToGain (inputParam->getCurrentValue());
    const auto ceiling = juce::Decibels::decibelsToGain (ceilingParam->getCurrentValue());
    const auto size = lookAhead + 1;

    // Attack: most of the way down within the look-ahead. Release: the parameter's time.
    const auto attackCoeff = 1.0f - std::exp (-5.0f / (float) lookAhead);
    const auto releaseCoeff = 1.0f - std::exp (-1.0f / (float) (releaseParam->getCurrentValue() * 0.001 * sampleRate));

    float* channels[2] = { buffer.getWritePointer (0, start),
                           buffer.getWritePointer (numChannels > 1 ? 1 : 0, start) };
    float* delayed[2] = { delayLine.getWritePointer (0), delayLine.getWritePointer (1) };
    float lowestGain = 1.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float peak = 0.0f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto in = channels[ch][i] * inputGain;
            delayed[ch][writePos] = in;
            peak = juce::jmax (peak, std::abs (in));
        }

        targetGains[(size_t) writePos] = peak > ceiling ? ceiling / peak : 1.0f;

        // The lowest gain any sample still in the look-ahead window needs.
        float needed = 1.0f;
        for (auto g : targetGains)
            needed = juce::jmin (needed, g);

        gain += (needed - gain) * (needed < gain ? attackCoeff : releaseCoeff);
        lowestGain = juce::jmin (lowestGain, gain);

        const auto readPos = (writePos + 1) % size;

        for (int ch = 0; ch < numChannels; ++ch)
            channels[ch][i] = juce::jlimit (-ceiling, ceiling, delayed[ch][readPos] * gain);

        writePos = readPos;
    }

    reductionDb.store (juce::Decibels::gainToDecibels (lowestGain, -60.0f), std::memory_order_relaxed);
}

void LimiterPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, inputValue, ceilingValue, releaseValue);

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

} // namespace tune
