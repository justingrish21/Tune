#include "TestHelpers.h"

using namespace tune;

/*
    Tests that need a real, installed plugin. Hidden from the default run (and CI) by the
    leading "." in the tag; run them with:

        tune_tests "[external]"

    The instrument is Surge XT (free) at its standard location, or whatever VST3 the
    TUNE_TEST_INSTRUMENT environment variable points at.
*/

namespace
{
    juce::File testInstrumentFile()
    {
        auto fromEnv = juce::SystemStats::getEnvironmentVariable ("TUNE_TEST_INSTRUMENT", {});

        if (fromEnv.isNotEmpty())
            return juce::File (fromEnv);

       #if JUCE_WINDOWS
        return juce::File ("C:\\Program Files\\Common Files\\VST3\\Surge Synth Team\\Surge XT.vst3");
       #elif JUCE_MAC
        return juce::File ("/Library/Audio/Plug-Ins/VST3/Surge XT.vst3");
       #else
        return {};
       #endif
    }

    std::optional<juce::PluginDescription> describe (const juce::File& file)
    {
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, file.getFullPathName());

        for (auto* d : found)
            if (d->isInstrument)
                return *d;

        return std::nullopt;
    }

    /// Renders the edit offline and returns the peak and RMS of the first `seconds`.
    std::pair<float, float> renderLevels (Project& p, double seconds)
    {
        juce::TemporaryFile wav (".wav");
        REQUIRE (te::Renderer::renderToFile (p.getEdit(), wav.getFile(), false));

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav.getFile()));
        REQUIRE (reader != nullptr);

        const auto numSamples = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (seconds * reader->sampleRate));
        REQUIRE (numSamples > 0);

        juce::AudioBuffer<float> buffer ((int) reader->numChannels, numSamples);
        reader->read (&buffer, 0, numSamples, 0, true, true);
        return { buffer.getMagnitude (0, numSamples), buffer.getRMSLevel (0, 0, numSamples) };
    }
}

TEST_CASE ("A real VST3 instrument renders audio", "[.external][render]")
{
    const auto file = testInstrumentFile();

    if (! file.exists())
        SKIP ("No test instrument at " + file.getFullPathName().toStdString());

    const auto desc = describe (file);
    REQUIRE (desc.has_value());
    INFO ("Instrument: " << desc->name << " " << desc->version);

    test::engine().get().getPluginManager().knownPluginList.addType (*desc);

    auto p = Project::createNew (test::engine());
    juce::String error;
    auto* track = p->addInstrumentChannel (*desc, error);
    INFO (error);
    REQUIRE (track != nullptr);

    auto* external = dynamic_cast<te::ExternalPlugin*> (p->getInstrument (*track));
    REQUIRE (external != nullptr);

    // Some plugins finish loading asynchronously.
    for (int i = 0; i < 100 && external->isInitialisingAsync(); ++i)
        test::pumpMessages (50);

    REQUIRE (external->getAudioPluginInstance() != nullptr);

    // A two-second clip with no notes: the instrument should be silent.
    auto clip = track->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (2.0) }, nullptr);
    REQUIRE (clip != nullptr);
    const auto [silentPeak, silentRms] = renderLevels (*p, 2.0);
    CHECK (silentPeak < 1.0e-3f);

    // Middle C for a second: it should make clearly audible sound.
    clip->getSequence().addNote (60, te::BeatPosition(), te::BeatDuration::fromBeats (2.0), 110, 0, nullptr);
    const auto [peak, rms] = renderLevels (*p, 2.0);

    WARN ("Peak " << juce::Decibels::gainToDecibels (peak) << " dBFS, RMS "
                     << juce::Decibels::gainToDecibels (rms) << " dBFS");
    CHECK (peak > 0.01f);  // above -40 dBFS
    CHECK (rms > 0.001f);  // above -60 dBFS
}
