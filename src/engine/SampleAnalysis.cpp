#include "SampleAnalysis.h"

#include <juce_dsp/juce_dsp.h>

namespace tune
{
//==============================================================================
juce::ValueTree SampleInfo::toTree() const
{
    juce::ValueTree t ("INFO");
    t.setProperty ("seconds", seconds, nullptr);

    if (bpm > 0.0)
        t.setProperty ("bpm", bpm, nullptr);

    if (key.isNotEmpty())
        t.setProperty ("key", key, nullptr);

    t.setProperty ("tags", tags.joinIntoString (","), nullptr);

    juce::StringArray f;
    for (auto v : features)
        f.add (juce::String (v, 4));

    t.setProperty ("features", f.joinIntoString (","), nullptr);
    return t;
}

SampleInfo SampleInfo::fromTree (const juce::ValueTree& t)
{
    SampleInfo info;
    info.seconds = t["seconds"];
    info.bpm = t["bpm"];
    info.key = t["key"].toString();
    info.tags.addTokens (t["tags"].toString(), ",", {});
    info.tags.removeEmptyStrings();

    juce::StringArray f;
    f.addTokens (t["features"].toString(), ",", {});

    for (size_t i = 0; i < info.features.size() && (int) i < f.size(); ++i)
        info.features[i] = f[(int) i].getFloatValue();

    return info;
}

//==============================================================================
namespace analysis
{
static juce::StringArray nameTokens (const juce::String& fileName)
{
    // Split on separators and at lower→upper and letter↔digit changes: "OpenHat02" → open hat 02.
    juce::String spaced;
    const auto name = fileName.containsChar ('.') ? fileName.upToLastOccurrenceOf (".", false, false) : fileName;

    for (int i = 0; i < name.length(); ++i)
    {
        const auto c = name[i];
        const juce::juce_wchar prev = i > 0 ? name[i - 1] : 0;

        const bool letterPrev = juce::CharacterFunctions::isLetter (prev), letterNow = juce::CharacterFunctions::isLetter (c);
        const bool digitPrev = juce::CharacterFunctions::isDigit (prev), digitNow = juce::CharacterFunctions::isDigit (c);

        if (i > 0 && ((juce::CharacterFunctions::isLowerCase (prev) && juce::CharacterFunctions::isUpperCase (c))
                       || (letterPrev && digitNow) || (digitPrev && letterNow)))
            spaced << ' ';

        spaced << (juce::String ("_-.()[]{},+&").containsChar (c) ? juce::juce_wchar (' ') : c);
    }

    juce::StringArray tokens;
    tokens.addTokens (spaced.toLowerCase(), " ", {});
    tokens.removeEmptyStrings();
    return tokens;
}

juce::StringArray tagsFromName (const juce::String& fileName)
{
    static const std::vector<std::pair<const char*, juce::StringArray>> words {
        { "kick",  { "kick", "kicks", "kck", "bd", "bassdrum" } },
        { "snare", { "snare", "snares", "snr", "sd", "rimshot" } },
        { "clap",  { "clap", "claps", "clp" } },
        { "hat",   { "hat", "hats", "hihat", "hihats", "hh", "ohh", "chh", "oh", "ch", "openhat", "closedhat", "cymbal", "ride", "crash" } },
        { "808",   { "808", "808s", "sub", "subbass" } },
        { "perc",  { "perc", "percs", "percussion", "shaker", "tom", "toms", "conga", "bongo", "rim", "cowbell", "tamb", "tambourine", "clave", "snap", "fx" } },
        { "loop",  { "loop", "loops", "lp", "groove", "break", "breaks", "fill" } },
    };

    const auto tokens = nameTokens (fileName);
    juce::StringArray tags;

    for (auto& [tag, list] : words)
        for (auto& t : tokens)
            if (list.contains (t) || (juce::String (tag) == "808" && t.startsWith ("808")))
            {
                tags.addIfNotAlreadyThere (tag);
                break;
            }

    return tags;
}

double bpmFromName (const juce::String& fileName)
{
    for (auto& t : nameTokens (fileName))
    {
        auto digits = t.endsWith ("bpm") ? t.dropLastCharacters (3) : t;

        if (digits.containsOnly ("0123456789.") && digits.isNotEmpty())
        {
            const auto v = digits.getDoubleValue();

            if (v >= 50.0 && v <= 220.0 && (t.endsWith ("bpm") || digits.containsOnly ("0123456789")))
                return v;
        }
    }

    return 0.0;
}

//==============================================================================
// Spectral frames shared by the detectors.
namespace
{
    struct Spectra
    {
        int order = 10, size = 1024, hop = 256;
        std::vector<std::vector<float>> frames;   // magnitudes, size/2 bins each
    };

    Spectra spectra (const juce::AudioBuffer<float>& mono, int order, int hop)
    {
        Spectra s;
        s.order = order;
        s.size = 1 << order;
        s.hop = hop;

        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) s.size, juce::dsp::WindowingFunction<float>::hann, false);
        std::vector<float> buffer ((size_t) s.size * 2);
        const auto* data = mono.getReadPointer (0);
        const int n = mono.getNumSamples();

        for (int start = 0; start + s.size <= n; start += hop)
        {
            std::fill (buffer.begin(), buffer.end(), 0.0f);
            std::copy (data + start, data + start + s.size, buffer.begin());
            window.multiplyWithWindowingTable (buffer.data(), (size_t) s.size);
            fft.performFrequencyOnlyForwardTransform (buffer.data(), true);
            s.frames.emplace_back (buffer.begin(), buffer.begin() + s.size / 2);
        }

        return s;
    }

    std::vector<float> onsetEnvelope (const Spectra& s)
    {
        std::vector<float> env;
        std::vector<float> previous;

        for (auto& frame : s.frames)
        {
            float flux = 0.0f;

            for (size_t k = 0; k < frame.size(); ++k)
            {
                const auto m = std::log1p (100.0f * frame[k]);
                if (! previous.empty())
                    flux += juce::jmax (0.0f, m - previous[k]);
            }

            previous.resize (frame.size());
            for (size_t k = 0; k < frame.size(); ++k)
                previous[k] = std::log1p (100.0f * frame[k]);

            env.push_back (flux);
        }

        return env;
    }

    /// Peaks of the onset envelope (local maxima above an adaptive threshold).
    int countOnsets (const std::vector<float>& env, std::vector<int>* positions = nullptr)
    {
        if (env.size() < 3)
            return 0;

        const auto maxValue = *std::max_element (env.begin(), env.end());

        if (maxValue <= 0.0f)
            return 0;

        int count = 0, lastPeak = -100;

        for (size_t i = 1; i + 1 < env.size(); ++i)
        {
            // Local mean over ~0.1 s on each side.
            float mean = 0.0f;
            int m = 0;

            for (size_t j = (i > 8 ? i - 8 : 0); j < juce::jmin (env.size(), i + 9); ++j, ++m)
                mean += env[j];

            mean /= (float) juce::jmax (1, m);

            if (env[i] > env[i - 1] && env[i] >= env[i + 1] && env[i] > 0.2f * maxValue && env[i] > 1.5f * mean
                 && (int) i - lastPeak > 4)
            {
                ++count;
                lastPeak = (int) i;

                if (positions != nullptr)
                    positions->push_back ((int) i);
            }
        }

        return count;
    }
}

double detectBpm (const juce::AudioBuffer<float>& mono, double sampleRate)
{
    const auto seconds = mono.getNumSamples() / sampleRate;

    if (seconds < 1.5)
        return 0.0;

    const int hop = sampleRate > 60000.0 ? 512 : 256;
    const auto s = spectra (mono, 10, hop);
    auto env = onsetEnvelope (s);

    if (countOnsets (env) < 4)
        return 0.0;

    const auto mean = std::accumulate (env.begin(), env.end(), 0.0f) / (float) env.size();
    for (auto& e : env)
        e -= mean;

    const auto framesPerSecond = sampleRate / hop;
    double bestBpm = 0.0, bestScore = 0.0;

    for (double bpm = 60.0; bpm <= 200.0; bpm += 0.5)
    {
        const auto lag = framesPerSecond * 60.0 / bpm;
        double sum = 0.0;
        int count = 0;

        // Autocorrelation at one, two and four beats, interpolated.
        for (auto multiple : { 1.0, 2.0, 4.0 })
        {
            const auto l = lag * multiple;
            const auto li = (int) l;
            const auto frac = (float) (l - li);

            for (size_t i = 0; i + (size_t) li + 1 < env.size(); ++i)
            {
                sum += env[i] * (env[i + (size_t) li] * (1.0f - frac) + env[i + (size_t) li + 1] * frac);
                ++count;
            }
        }

        if (count == 0)
            continue;

        // A gentle preference for the usual tempos, against half and double errors.
        const auto prior = std::exp (-0.5 * std::pow (std::log2 (bpm / 120.0) / 0.6, 2.0));
        const auto score = sum / count * (0.5 + prior);

        if (score > bestScore)
        {
            bestScore = score;
            bestBpm = bpm;
        }
    }

    if (bestBpm <= 0.0)
        return 0.0;

    // A loop is usually a whole number of bars (or beats): snap to that when it's close.
    double snapped = 0.0, snappedError = 1.0;

    for (int beats : { 2, 4, 8, 12, 16, 24, 32, 48, 64 })
    {
        const auto bpm = 60.0 * beats / seconds;
        const auto error = std::abs (bpm - bestBpm) / bestBpm;

        if (bpm >= 60.0 && bpm <= 200.0 && error < snappedError)
        {
            snapped = bpm;
            snappedError = error;
        }
    }

    const auto result = snappedError < 0.04 ? snapped : bestBpm;
    return std::round (result * 10.0) / 10.0;
}

juce::String detectKey (const juce::AudioBuffer<float>& mono, double sampleRate, bool oneShot)
{
    const auto s = spectra (mono, 13, 4096); // 8192-point frames: ~5 Hz bins at 44.1 kHz
    std::array<double, 12> chroma {};

    for (auto& frame : s.frames)
        for (size_t k = 1; k < frame.size(); ++k)
        {
            const auto hz = k * sampleRate / s.size;

            if (hz < 50.0 || hz > 2000.0)
                continue;

            const auto midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
            const auto nearest = std::round (midi);

            if (std::abs (midi - nearest) > 0.3)  // between notes: noise, not pitch
                continue;

            chroma[(size_t) (((int) nearest % 12 + 12) % 12)] += frame[k] * frame[k];
        }

    const auto total = std::accumulate (chroma.begin(), chroma.end(), 0.0);

    if (total <= 0.0)
        return {};

    const auto peak = *std::max_element (chroma.begin(), chroma.end());
    const auto mean = total / 12.0;

    if (peak < 2.0 * mean)   // flat: drums and noise have no key
        return {};

    // A one-shot (an 808, a stab) is named by its note, as sample packs do.
    if (oneShot)
        return music::keyName ({ (int) (std::max_element (chroma.begin(), chroma.end()) - chroma.begin()), false });

    const auto key = music::estimateKey (chroma);
    return key.has_value() ? music::keyName (*key) : juce::String();
}

SampleInfo analyse (const juce::AudioBuffer<float>& mono, double sampleRate, const juce::String& fileName)
{
    SampleInfo info;
    const int n = mono.getNumSamples();

    if (n == 0 || sampleRate <= 0.0)
        return info;

    info.seconds = n / sampleRate;
    const auto* data = mono.getReadPointer (0);

    // Sound features.
    const auto s = spectra (mono, 10, 512);
    double low = 0.0, high = 0.0, total = 0.0, centroidSum = 0.0;

    for (auto& frame : s.frames)
        for (size_t k = 0; k < frame.size(); ++k)
        {
            const auto e = (double) frame[k] * frame[k];
            const auto hz = k * sampleRate / s.size;
            total += e;
            centroidSum += e * hz;
            low += hz < 150.0 ? e : 0.0;
            high += hz > 5000.0 ? e : 0.0;
        }

    const auto centroid = total > 0.0 ? centroidSum / total : 0.0;
    const auto lowRatio = total > 0.0 ? low / total : 0.0;
    const auto highRatio = total > 0.0 ? high / total : 0.0;

    int crossings = 0;
    for (int i = 1; i < n; ++i)
        crossings += (data[i - 1] < 0.0f) != (data[i] < 0.0f) ? 1 : 0;
    const auto zcr = crossings / (double) n;

    // Attack and decay of the envelope.
    int peakIndex = 0;
    float peakValue = 0.0f;
    for (int i = 0; i < n; ++i)
        if (std::abs (data[i]) > peakValue) { peakValue = std::abs (data[i]); peakIndex = i; }

    int decayEnd = peakIndex;
    for (int i = n - 1; i > peakIndex; --i)
        if (std::abs (data[i]) > peakValue * 0.03f) { decayEnd = i; break; }

    const auto attack = peakIndex / sampleRate;
    const auto decay = (decayEnd - peakIndex) / sampleRate;

    std::vector<int> onsetPositions;
    const auto onsets = countOnsets (onsetEnvelope (s), &onsetPositions);
    const bool loopLike = info.seconds >= 1.5 && onsets >= 4;

    // Tags: the name's, else the sound's.
    info.tags = tagsFromName (fileName);

    if (loopLike)
        info.tags.addIfNotAlreadyThere ("loop");

    // The key, for anything tonal (one-shot drums aren't, except 808s).
    const bool oneShot = ! info.tags.contains ("loop") && ! loopLike;
    const auto nameKey = music::keyFromFileName (fileName);
    info.key = nameKey.isNotEmpty() ? nameKey : detectKey (mono, sampleRate, oneShot);

    if (info.tags.isEmpty() && oneShot)
    {
        const bool tonal = info.key.isNotEmpty();

        if (lowRatio > 0.5 && tonal && decay > 0.35)
            info.tags.add ("808");
        else if (lowRatio > 0.35 && centroid < 1000.0)
            info.tags.add ("kick");
        else if (highRatio > 0.3 && centroid > 4500.0)
            info.tags.add ("hat");
        else if (! tonal && centroid > 1000.0)
        {
            // A clap is a few quick hits in its first 50 ms.
            int early = 0;
            for (auto pos : onsetPositions)
                early += pos * s.hop / sampleRate < 0.06 ? 1 : 0;

            info.tags.add (early >= 2 ? "clap" : "snare");
        }
        else
        {
            info.tags.add ("perc");
        }
    }

    // One-shot drums have no key worth filtering on.
    if (oneShot && ! info.tags.contains ("808") && std::any_of (info.tags.begin(), info.tags.end(), [] (const juce::String& t) { return juce::StringArray { "kick", "snare", "clap", "hat", "perc" }.contains (t); }))
        info.key = nameKey;

    if (info.tags.contains ("loop") || loopLike)
    {
        const auto nameBpm = bpmFromName (fileName);
        info.bpm = nameBpm > 0.0 ? nameBpm : detectBpm (mono, sampleRate);
    }

    info.features = { (float) juce::jlimit (0.0, 1.0, std::log2 (info.seconds + 0.05) / 6.0 + 0.5),
                      (float) juce::jlimit (0.0, 1.0, std::log (juce::jmax (20.0, centroid) / 20.0) / std::log (1000.0)),
                      (float) lowRatio, (float) highRatio,
                      (float) juce::jlimit (0.0, 1.0, zcr * 10.0),
                      (float) juce::jlimit (0.0, 1.0, attack * 10.0),
                      (float) juce::jlimit (0.0, 1.0, decay / 2.0),
                      (float) juce::jlimit (0.0, 1.0, onsets / juce::jmax (0.5, info.seconds) / 10.0) };
    return info;
}

SampleInfo analyseFile (const juce::File& file, double maxSeconds)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return {};

    const auto length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (maxSeconds * reader->sampleRate));
    const auto channels = (int) juce::jmin (2u, reader->numChannels);
    juce::AudioBuffer<float> buffer (juce::jmax (1, channels), length);
    reader->read (&buffer, 0, length, 0, true, channels > 1);

    juce::AudioBuffer<float> mono (1, length);
    mono.copyFrom (0, 0, buffer, 0, 0, length);

    if (channels > 1)
    {
        mono.addFrom (0, 0, buffer, 1, 0, length);
        mono.applyGain (0.5f);
    }

    auto info = analyse (mono, reader->sampleRate, file.getFileName());
    info.seconds = (double) reader->lengthInSamples / reader->sampleRate; // the whole file
    return info;
}

float distance (const SampleInfo& a, const SampleInfo& b)
{
    float d = 0.0f;

    for (size_t i = 0; i < a.features.size(); ++i)
        d += (a.features[i] - b.features[i]) * (a.features[i] - b.features[i]);

    bool shared = a.tags.isEmpty() && b.tags.isEmpty();

    for (auto& t : a.tags)
        shared = shared || b.tags.contains (t);

    return std::sqrt (d) + (shared ? 0.0f : 1.0f);
}
} // namespace analysis

//==============================================================================
SampleAnalyser::SampleAnalyser (juce::File f) : juce::Thread ("Tune sample analysis"), cacheFile (std::move (f))
{
    load();
}

SampleAnalyser::~SampleAnalyser()
{
    stopThread (10000);
    cancelPendingUpdate();

    if (unsaved > 0)
        save();
}

bool SampleAnalyser::isCurrent (const Cached& c, const juce::File& f)
{
    return c.size == f.getSize() && c.modified == f.getLastModificationTime().toMilliseconds();
}

void SampleAnalyser::load()
{
    if (auto xml = juce::parseXML (cacheFile))
    {
        const auto tree = juce::ValueTree::fromXml (*xml);
        const juce::ScopedLock sl (lock);

        for (auto entry : tree)
        {
            Cached c;
            c.size = (juce::int64) entry["size"];
            c.modified = (juce::int64) entry["modified"];
            c.info = SampleInfo::fromTree (entry.getChild (0));
            cache[entry["path"].toString()] = c;
        }
    }
}

void SampleAnalyser::save()
{
    juce::ValueTree tree ("SAMPLEANALYSIS");
    {
        const juce::ScopedLock sl (lock);

        for (auto& [path, c] : cache)
        {
            juce::ValueTree entry ("FILE");
            entry.setProperty ("path", path, nullptr);
            entry.setProperty ("size", c.size, nullptr);
            entry.setProperty ("modified", c.modified, nullptr);
            entry.appendChild (c.info.toTree(), nullptr);
            tree.appendChild (entry, nullptr);
        }
    }

    unsaved = 0;
    cacheFile.getParentDirectory().createDirectory();

    if (auto xml = tree.createXml())
        xml->writeTo (cacheFile);
}

void SampleAnalyser::setFiles (const juce::Array<juce::File>& files)
{
    {
        const juce::ScopedLock sl (lock);
        queue.clear();

        for (auto& f : files)
        {
            auto it = cache.find (f.getFullPathName());

            if (it == cache.end() || ! isCurrent (it->second, f))
                queue.add (f);
        }
    }

    if (! queue.isEmpty() && ! isThreadRunning())
        startThread (juce::Thread::Priority::background);
    else
        notify();
}

std::optional<SampleInfo> SampleAnalyser::get (const juce::File& f) const
{
    const juce::ScopedLock sl (lock);

    if (auto it = cache.find (f.getFullPathName()); it != cache.end())
        return it->second.info;

    return std::nullopt;
}

std::optional<SampleInfo> SampleAnalyser::getOrAnalyse (const juce::File& f)
{
    {
        const juce::ScopedLock sl (lock);

        if (auto it = cache.find (f.getFullPathName()); it != cache.end() && isCurrent (it->second, f))
            return it->second.info;
    }

    auto info = analysis::analyseFile (f);

    if (info.seconds <= 0.0)
        return std::nullopt;

    const juce::ScopedLock sl (lock);
    cache[f.getFullPathName()] = { f.getSize(), f.getLastModificationTime().toMilliseconds(), info };
    ++unsaved;
    return info;
}

int SampleAnalyser::getNumPending() const
{
    const juce::ScopedLock sl (lock);
    return queue.size();
}

bool SampleAnalyser::waitUntilIdle (int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;

    while (getNumPending() > 0)
    {
        if (juce::Time::getMillisecondCounter() > end)
            return false;

        juce::Thread::sleep (20);
    }

    return true;
}

void SampleAnalyser::run()
{
    int sinceNotify = 0;

    while (! threadShouldExit())
    {
        juce::File next;
        {
            const juce::ScopedLock sl (lock);

            if (! queue.isEmpty())
                next = queue.getFirst();
        }

        if (next == juce::File())
        {
            if (unsaved > 0)
                save();

            if (sinceNotify > 0)
            {
                triggerAsyncUpdate();
                sinceNotify = 0;
            }

            wait (-1);
            continue;
        }

        auto info = analysis::analyseFile (next);
        {
            const juce::ScopedLock sl (lock);
            queue.removeFirstMatchingValue (next);

            if (info.seconds > 0.0)
                cache[next.getFullPathName()] = { next.getSize(), next.getLastModificationTime().toMilliseconds(), info };
        }

        ++unsaved;

        if (++sinceNotify >= 25)
        {
            triggerAsyncUpdate();
            sinceNotify = 0;
        }

        if (unsaved >= 200)
            save();
    }
}

void SampleAnalyser::handleAsyncUpdate()
{
    listeners.call ([] (Listener& l) { l.sampleAnalysisChanged(); });
}

} // namespace tune
