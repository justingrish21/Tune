#include "SamplerPlugin.h"

namespace tune
{
const char* SamplerPlugin::xmlTypeName = "tuneSampler";
std::function<std::unique_ptr<te::Plugin::EditorComponent> (SamplerPlugin&)> SamplerPlugin::editorFactory;

namespace
{
    namespace ids
    {
        const juce::Identifier file ("file"), root ("root"), tune ("tune"), fine ("fine"), volume ("volume"),
                               attack ("attack"), decay ("decay"), sustain ("sustain"), release ("release"),
                               start ("start"), end ("end"), cutoff ("cutoff"), resonance ("resonance"),
                               reverse ("reverse"), slices ("slices");
    }

    constexpr float minimumDb = -60.0f;      // the bottom of the volume range is silence
    constexpr double maximumSeconds = 20.0 * 60.0;
    constexpr juce::uint32 retireMs = 2000;  // far longer than any audio block

    juce::AudioFormatManager& formats()
    {
        struct Formats  : juce::AudioFormatManager
        {
            Formats()   { registerBasicFormats(); }
        };

        static Formats f;
        return f;
    }

    SamplerPlugin::Sample::Ptr readSample (const juce::File& file, juce::String& error)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats().createReaderFor (file));

        if (reader == nullptr)
        {
            error = file.existsAsFile() ? file.getFileName() + " isn't an audio file Tune can read."
                                        : file.getFullPathName() + " can't be found.";
            return {};
        }

        if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        {
            error = file.getFileName() + " is empty.";
            return {};
        }

        if (reader->lengthInSamples > (juce::int64) (maximumSeconds * reader->sampleRate))
        {
            error = file.getFileName() + " is longer than 20 minutes, too long for the sampler.";
            return {};
        }

        auto s = juce::ReferenceCountedObjectPtr<SamplerPlugin::Sample> (new SamplerPlugin::Sample());
        s->file = file;
        s->sampleRate = reader->sampleRate;
        s->audio.setSize (juce::jlimit (1, 2, (int) reader->numChannels), (int) reader->lengthInSamples);
        reader->read (&s->audio, 0, (int) reader->lengthInSamples, 0, true, true);
        return s;
    }

    // Four-point Hermite interpolation; positions outside the audio read the nearest sample.
    inline float interpolate (const float* data, int length, double position) noexcept
    {
        const auto i = (int) std::floor (position);
        const auto f = (float) (position - i);

        auto at = [data, length] (int index) { return data[juce::jlimit (0, length - 1, index)]; };
        const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);

        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    juce::String noteName (float v)
    {
        // FL Studio's octave numbering: middle C (60) is C5.
        return juce::MidiMessage::getMidiNoteName (juce::roundToInt (v), true, true, 5);
    }

    juce::String percent (float v)      { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }

    juce::String seconds (float v)
    {
        return v < 1.0f ? juce::String (juce::roundToInt (v * 1000.0f)) + " ms" : juce::String (v, 2) + " s";
    }

    float parse (const juce::String& s)  { return s.getFloatValue(); }
}

//==============================================================================
SamplerPlugin::SamplerPlugin (te::PluginCreationInfo info)
    : te::Plugin (info)
{
    juce::NormalisableRange<float> envelopeRange (0.0f, 10.0f);
    envelopeRange.setSkewForCentre (0.5f);
    juce::NormalisableRange<float> cutoffRange (20.0f, 20000.0f);
    cutoffRange.setSkewForCentre (1000.0f);

    rootParam      = addParam ("root", "Root Key", { 0.0f, 127.0f, 1.0f }, noteName, parse);
    tuneParam      = addParam ("tune", "Pitch", { -24.0f, 24.0f, 1.0f },
                               [] (float v) { return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)) + " st"; }, parse);
    fineParam      = addParam ("fine", "Fine", { -100.0f, 100.0f },
                               [] (float v) { return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)) + " ct"; }, parse);
    volumeParam    = addParam ("volume", "Volume", { minimumDb, 12.0f },
                               [] (float v) { return v <= minimumDb ? juce::String ("-inf dB")
                                                                     : juce::String (v, 1) + " dB"; }, parse);
    attackParam    = addParam ("attack", "Attack", envelopeRange, seconds, parse);
    decayParam     = addParam ("decay", "Decay", envelopeRange, seconds, parse);
    sustainParam   = addParam ("sustain", "Sustain", { 0.0f, 1.0f }, percent, parse);
    releaseParam   = addParam ("release", "Release", envelopeRange, seconds, parse);
    startParam     = addParam ("start", "Start", { 0.0f, 1.0f }, percent, parse);
    endParam       = addParam ("end", "End", { 0.0f, 1.0f }, percent, parse);
    cutoffParam    = addParam ("cutoff", "Cutoff", cutoffRange,
                               [] (float v) { return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz"
                                                                  : juce::String (juce::roundToInt (v)) + " Hz"; }, parse);
    resonanceParam = addParam ("resonance", "Resonance", { 0.0f, 1.0f }, percent, parse);

    auto* um = getUndoManager();
    rootValue.referTo (state, ids::root, um, 60.0f);
    tuneValue.referTo (state, ids::tune, um, 0.0f);
    fineValue.referTo (state, ids::fine, um, 0.0f);
    volumeValue.referTo (state, ids::volume, um, 0.0f);
    attackValue.referTo (state, ids::attack, um, 0.002f);
    decayValue.referTo (state, ids::decay, um, 0.1f);
    sustainValue.referTo (state, ids::sustain, um, 1.0f);
    releaseValue.referTo (state, ids::release, um, 0.05f);
    startValue.referTo (state, ids::start, um, 0.0f);
    endValue.referTo (state, ids::end, um, 1.0f);
    cutoffValue.referTo (state, ids::cutoff, um, 20000.0f);
    resonanceValue.referTo (state, ids::resonance, um, 0.0f);
    reverse.referTo (state, ids::reverse, um, false);
    fileValue.referTo (state, ids::file, um);
    slicesValue.referTo (state, ids::slices, um);

    rootParam->attachToCurrentValue (rootValue);
    tuneParam->attachToCurrentValue (tuneValue);
    fineParam->attachToCurrentValue (fineValue);
    volumeParam->attachToCurrentValue (volumeValue);
    attackParam->attachToCurrentValue (attackValue);
    decayParam->attachToCurrentValue (decayValue);
    sustainParam->attachToCurrentValue (sustainValue);
    releaseParam->attachToCurrentValue (releaseValue);
    startParam->attachToCurrentValue (startValue);
    endParam->attachToCurrentValue (endValue);
    cutoffParam->attachToCurrentValue (cutoffValue);
    resonanceParam->attachToCurrentValue (resonanceValue);

    loadFromState();
    applySlices();

    // Follows the file in the state (undo, redo, loading a project) and frees retired samples.
    startTimerHz (4);
}

SamplerPlugin::~SamplerPlugin()
{
    stopTimer();
    notifyListenersOfDeletion();
    playing.store (nullptr);

    for (auto* p : { rootParam.get(), tuneParam.get(), fineParam.get(), volumeParam.get(), attackParam.get(),
                     decayParam.get(), sustainParam.get(), releaseParam.get(), startParam.get(), endParam.get(),
                     cutoffParam.get(), resonanceParam.get() })
        p->detachFromCurrentValue();
}

//==============================================================================
juce::String SamplerPlugin::getWildcard()
{
    return formats().getWildcardForAllFormats();
}

bool SamplerPlugin::canLoad (const juce::File& f)
{
    return f.existsAsFile() && f.hasFileExtension (getWildcard().removeCharacters ("*")); // ".wav;.aif;..."
}

bool SamplerPlugin::setSampleFile (const juce::File& file, juce::String& error)
{
    Sample::Ptr s;

    if (file != juce::File())
    {
        s = readSample (file, error);

        if (s == nullptr)
            return false;
    }

    loadError = {};
    loadedPath = file.getFullPathName();
    fileValue = loadedPath;   // undoable
    publish (s);
    return true;
}

juce::File SamplerPlugin::getSampleFile() const
{
    return fileValue.get().isNotEmpty() ? juce::File (fileValue.get()) : juce::File();
}

void SamplerPlugin::setSlices (const juce::Array<float>& startFractions)
{
    juce::StringArray parts;

    for (int i = 0; i < juce::jmin (maxSlices, startFractions.size()); ++i)
        parts.add (juce::String (juce::jlimit (0.0f, 1.0f, startFractions[i]), 6));

    slicesValue = parts.joinIntoString (",");   // undoable
    applySlices();
}

juce::Array<float> SamplerPlugin::getSlices() const
{
    juce::Array<float> result;

    for (auto& s : juce::StringArray::fromTokens (slicesValue.get(), ",", {}))
        if (s.trim().isNotEmpty() && result.size() < maxSlices)
            result.add (juce::jlimit (0.0f, 1.0f, s.getFloatValue()));

    std::sort (result.begin(), result.end());
    return result;
}

void SamplerPlugin::applySlices()
{
    // The count goes to zero first and up last, so the audio thread never reads a start
    // that isn't written yet (at worst it misses a slice for one block).
    const auto slices = getSlices();
    numSlices.store (0, std::memory_order_release);

    for (int i = 0; i < slices.size(); ++i)
        sliceStarts[(size_t) i].store (slices[i], std::memory_order_relaxed);

    numSlices.store (slices.size(), std::memory_order_release);
    appliedSlices = slicesValue.get();
}

void SamplerPlugin::publish (Sample::Ptr s)
{
    if (sample != nullptr)
        retired.push_back ({ sample, juce::Time::getMillisecondCounter() });

    sample = std::move (s);
    playing.store (sample.get(), std::memory_order_release);
}

void SamplerPlugin::loadFromState()
{
    const auto path = fileValue.get();
    loadedPath = path;
    loadError = {};

    if (path.isEmpty())
    {
        publish (nullptr);
        return;
    }

    juce::String error;
    auto s = readSample (juce::File (path), error);
    loadError = error;
    publish (s);
}

void SamplerPlugin::timerCallback()
{
    if (slicesValue.get() != appliedSlices)
        applySlices();

    if (fileValue.get() != loadedPath)
        loadFromState();

    const auto now = juce::Time::getMillisecondCounter();
    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [now] (const Retired& r) { return now - r.time > retireMs; }),
                   retired.end());
}

void SamplerPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, rootValue, tuneValue, fineValue, volumeValue, attackValue, decayValue,
                                      sustainValue, releaseValue, startValue, endValue, cutoffValue, resonanceValue,
                                      reverse, fileValue, slicesValue);

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();

    loadFromState();
    applySlices();
}

std::unique_ptr<te::Plugin::EditorComponent> SamplerPlugin::createEditor()
{
    return editorFactory != nullptr ? editorFactory (*this) : nullptr;
}

//==============================================================================
void SamplerPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    outputRate = info.sampleRate;

    filter.prepare ({ info.sampleRate, (juce::uint32) juce::jmax (1, info.blockSizeSamples), 2 });
    filter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    smoothedGain.reset (info.sampleRate, 0.02);

    for (auto& v : voices)
    {
        v.envelope.setSampleRate (info.sampleRate);
        v.active = false;
    }
}

void SamplerPlugin::deinitialise()
{
}

void SamplerPlugin::reset()
{
    for (auto& v : voices)
        v.active = false;

    filter.reset();
}

void SamplerPlugin::startVoice (int note, float velocity, const Sample& s)
{
    stopNote (note); // retriggering a held key restarts it, like FL's sampler

    // Sliced: each key from the root up plays one slice; other keys play nothing.
    int slice = -1;

    if (const int slices = numSlices.load (std::memory_order_acquire); slices > 0)
    {
        slice = note - juce::roundToInt (rootParam->getCurrentValue());

        if (slice < 0 || slice >= slices)
            return;
    }

    Voice* voice = nullptr;

    for (auto& v : voices)
        if (! v.active)
            { voice = &v; break; }

    if (voice == nullptr) // all busy: take over the oldest
        voice = &*std::min_element (voices.begin(), voices.end(),
                                    [] (const Voice& a, const Voice& b) { return a.age < b.age; });

    voice->active = true;
    voice->key = note;
    voice->note = note;
    voice->slice = slice;
    voice->sample = &s;
    voice->position = 0.0;
    voice->gain = velocity;
    voice->age = nextAge++;
    voice->envelope.reset();
    voice->envelope.noteOn();
}

void SamplerPlugin::stopNote (int note)
{
    for (auto& v : voices)
    {
        if (v.active && v.note == note)
        {
            v.envelope.noteOff();
            v.note = -1; // releasing; a later note-off for this key is for a newer voice
        }
    }
}

void SamplerPlugin::renderVoices (juce::AudioBuffer<float>& buffer, int start, int numSamples, const Sample* s)
{
    if (s == nullptr || numSamples <= 0)
        return;

    const int length = s->audio.getNumSamples();
    const auto startFraction = juce::jlimit (0.0f, 1.0f, startParam->getCurrentValue());
    const auto endFraction = juce::jlimit (0.0f, 1.0f, endParam->getCurrentValue());
    const int wholeStart = (int) (startFraction * (float) length);
    const int wholeEnd = (int) (endFraction * (float) length);
    const int slices = numSlices.load (std::memory_order_acquire);

    const bool backwards = reverse.get();
    const auto rootNote = rootParam->getCurrentValue();
    const auto offset = tuneParam->getCurrentValue() + fineParam->getCurrentValue() / 100.0f;
    const auto rateRatio = s->sampleRate / outputRate;

    const float* left = s->audio.getReadPointer (0);
    const float* right = s->audio.getReadPointer (juce::jmin (1, s->audio.getNumChannels() - 1));
    float* outL = buffer.getWritePointer (0);
    float* outR = buffer.getWritePointer (juce::jmin (1, buffer.getNumChannels() - 1));
    const bool monoOut = buffer.getNumChannels() < 2;

    for (auto& v : voices)
    {
        if (! v.active)
            continue;

        // A slice plays from its start to the next one's (the last to the end marker).
        int regionStart = wholeStart, regionEnd = wholeEnd;

        if (v.slice >= 0)
        {
            if (v.slice >= slices)
            {
                v.active = false; // the slices changed under it
                continue;
            }

            regionStart = (int) (sliceStarts[(size_t) v.slice].load (std::memory_order_relaxed) * (float) length);
            regionEnd = v.slice + 1 < slices ? (int) (sliceStarts[(size_t) v.slice + 1].load (std::memory_order_relaxed) * (float) length)
                                             : wholeEnd;
        }

        const int regionLength = regionEnd - regionStart;

        if (regionLength <= 1)
        {
            v.active = false;
            continue;
        }

        // Pitch follows the knobs live: semitones from the root key (a slice plays at its own
        // pitch), plus tune and fine.
        const auto semitones = (double) ((v.slice >= 0 ? 0.0f : (float) v.key - rootNote) + offset);
        const auto increment = rateRatio * std::pow (2.0, semitones / 12.0);

        for (int i = start; i < start + numSamples; ++i)
        {
            if (v.position >= (double) regionLength)
            {
                v.active = false; // reached the end of the region
                break;
            }

            const auto level = v.envelope.getNextSample();

            if (! v.envelope.isActive())
            {
                v.active = false; // released
                break;
            }

            const auto at = backwards ? (double) regionEnd - 1.0 - v.position
                                      : (double) regionStart + v.position;
            const auto g = level * v.gain;
            const auto l = interpolate (left, length, at) * g;
            const auto r = interpolate (right, length, at) * g;

            if (monoOut)
            {
                outL[i] += 0.5f * (l + r);
            }
            else
            {
                outL[i] += l;
                outR[i] += r;
            }

            v.position += increment;
        }
    }
}

void SamplerPlugin::applyToBuffer (const te::PluginRenderContext& rc)
{
    if (rc.destBuffer == nullptr)
        return;

    auto& buffer = *rc.destBuffer;
    const int start = rc.bufferStartSample, numSamples = rc.bufferNumSamples;

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, start, numSamples);

    auto* s = playing.load (std::memory_order_acquire);

    // A voice only ever reads the sample that is current in this block.
    for (auto& v : voices)
        if (v.active && v.sample != s)
            v.active = false;

    const juce::ADSR::Parameters envelope { attackParam->getCurrentValue(), decayParam->getCurrentValue(),
                                            sustainParam->getCurrentValue(), releaseParam->getCurrentValue() };
    for (auto& v : voices)
        v.envelope.setParameters (envelope);

    int done = 0;

    if (auto* midi = rc.bufferForMidiMessages)
    {
        if (midi->isAllNotesOff)
            for (auto& v : voices)
                v.active = false;

        for (auto& m : *midi)
        {
            const int at = juce::jlimit (0, numSamples, juce::roundToInt (m.getTimeStamp() * outputRate));

            if (at > done)
            {
                renderVoices (buffer, start + done, at - done, s);
                done = at;
            }

            if (m.isNoteOn())
            {
                if (s != nullptr)
                    startVoice (m.getNoteNumber(), m.getFloatVelocity(), *s);
            }
            else if (m.isNoteOff())
            {
                stopNote (m.getNoteNumber());
            }
            else if (m.isAllNotesOff() || m.isAllSoundOff())
            {
                for (auto& v : voices)
                    v.active = false;
            }
        }
    }

    renderVoices (buffer, start + done, numSamples - done, s);

    // Volume, then the filter (skipped when it's wide open).
    const auto db = volumeParam->getCurrentValue();
    smoothedGain.setTargetValue (db <= minimumDb ? 0.0f : juce::Decibels::decibelsToGain (db));

    const auto cutoff = cutoffParam->getCurrentValue();
    const bool filtering = cutoff < 19900.0f;

    if (filtering)
    {
        filter.setCutoffFrequency (juce::jmin (cutoff, (float) (outputRate * 0.45)));
        filter.setResonance (0.7071f + resonanceParam->getCurrentValue() * 9.0f);
    }

    const int channels = juce::jmin (2, buffer.getNumChannels());

    for (int i = start; i < start + numSamples; ++i)
    {
        const auto gain = smoothedGain.getNextValue();

        for (int ch = 0; ch < channels; ++ch)
        {
            auto x = buffer.getSample (ch, i) * gain;

            if (filtering)
                x = filter.processSample (ch, x);

            buffer.setSample (ch, i, x);
        }
    }
}

} // namespace tune
