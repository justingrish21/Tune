#include "TestHelpers.h"
#include "engine/SamplerPlugin.h"
#include "engine/SampleLibrary.h"

#include <catch2/catch_approx.hpp>

using namespace tune;

namespace
{
    constexpr double rate = 44100.0;

    /// Writes a mono WAV: fn gives each sample.
    juce::File writeWav (const juce::File& file, double seconds, const std::function<float (int)>& fn)
    {
        const int n = (int) (seconds * rate);
        juce::AudioBuffer<float> buffer (1, n);

        for (int i = 0; i < n; ++i)
            buffer.setSample (0, i, fn (i));

        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
        REQUIRE (out != nullptr);
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate)
                                                                               .withNumChannels (1)
                                                                               .withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (buffer, 0, n);
        return file;
    }

    juce::File sine (const juce::File& folder, double hz = 441.0)
    {
        return writeWav (folder.getChildFile ("Sine.wav"), 1.0, [hz] (int i)
        {
            return 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate);
        });
    }

    /// Silent for the first half second, loud for the second.
    juce::File quietThenLoud (const juce::File& folder)
    {
        return writeWav (folder.getChildFile ("Step.wav"), 1.0, [] (int i)
        {
            return i < (int) (rate / 2) ? 0.0f : 0.5f * (float) std::sin (0.2 * i);
        });
    }

    SamplerPlugin* samplerOf (Project& p, te::AudioTrack& t)   { return dynamic_cast<SamplerPlugin*> (p.getInstrument (t)); }

    void addNote (te::AudioTrack& track, int note, double seconds)
    {
        auto clip = track.insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (seconds) }, nullptr);
        REQUIRE (clip != nullptr);
        // 120 bpm: two beats a second.
        clip->getSequence().addNote (note, te::BeatPosition(), te::BeatDuration::fromBeats (seconds * 2.0 - 0.25),
                                     127, 0, nullptr);
    }

    juce::AudioBuffer<float> render (Project& p)
    {
        juce::TemporaryFile wav (".wav");
        REQUIRE (te::Renderer::renderToFile (p.getEdit(), wav.getFile(), false));

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav.getFile()));
        REQUIRE (reader != nullptr);

        juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&buffer, 0, (int) reader->lengthInSamples, 0, true, true);
        return buffer;
    }

    int zeroCrossings (const juce::AudioBuffer<float>& b, int from, int to)
    {
        int count = 0;

        for (int i = juce::jmax (1, from); i < juce::jmin (to, b.getNumSamples()); ++i)
            if ((b.getSample (0, i - 1) < 0.0f) != (b.getSample (0, i) < 0.0f))
                ++count;

        return count;
    }

    float peak (const juce::AudioBuffer<float>& b, int from, int to)
    {
        to = juce::jmin (to, b.getNumSamples());
        return to > from ? b.getMagnitude (0, from, to - from) : 0.0f;
    }
}

TEST_CASE ("A sample becomes a sampler channel named after the file", "[sampler]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    juce::String error;

    auto* track = p->addSamplerChannel (sine (temp.folder), error);
    INFO (error);
    REQUIRE (track != nullptr);
    CHECK (track->getName() == "Sine");
    CHECK (p->getSelectedChannel() == track);

    auto* sampler = samplerOf (*p, *track);
    REQUIRE (sampler != nullptr);
    REQUIRE (sampler->getSample() != nullptr);
    CHECK (sampler->getSample()->lengthSeconds() == Catch::Approx (1.0).margin (0.001));
    CHECK (sampler->getSampleFile().getFileName() == "Sine.wav");

    // Not an audio file: refused, nothing added.
    auto text = temp.folder.getChildFile ("notes.txt");
    text.replaceWithText ("hello");
    CHECK (p->addSamplerChannel (text, error) == nullptr);
    CHECK (error.isNotEmpty());
    CHECK (p->getChannels().size() == 1);
}

TEST_CASE ("The sampler plays at the root key's pitch and transposes from it", "[sampler][render]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    juce::String error;
    auto* track = p->addSamplerChannel (sine (temp.folder), error);
    REQUIRE (track != nullptr);

    addNote (*track, 60, 0.5);   // C5, the default root
    auto atRoot = render (*p);
    REQUIRE (peak (atRoot, 0, (int) rate / 2) > 0.2f);

    auto* clip = dynamic_cast<te::MidiClip*> (track->getClips()[0]);
    REQUIRE (clip != nullptr);
    clip->getSequence().getNotes()[0]->setNoteNumber (72, nullptr); // an octave up
    auto octaveUp = render (*p);

    const auto base = zeroCrossings (atRoot, 1000, 15000);
    const auto up = zeroCrossings (octaveUp, 1000, 15000);
    CHECK (base == Catch::Approx (2.0 * 441.0 * 14000 / rate).epsilon (0.03));
    CHECK ((double) up / base == Catch::Approx (2.0).epsilon (0.03));

    // Pitch +12 at the root key does the same.
    clip->getSequence().getNotes()[0]->setNoteNumber (60, nullptr);
    samplerOf (*p, *track)->tuneParam->setParameter (12.0f, juce::sendNotificationSync);
    auto tuned = render (*p);
    CHECK ((double) zeroCrossings (tuned, 1000, 15000) / base == Catch::Approx (2.0).epsilon (0.03));
}

TEST_CASE ("The sampler's start, end, reverse and volume shape what plays", "[sampler][render]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    juce::String error;
    auto* track = p->addSamplerChannel (quietThenLoud (temp.folder), error);
    REQUIRE (track != nullptr);
    auto* sampler = samplerOf (*p, *track);
    REQUIRE (sampler != nullptr);
    addNote (*track, 60, 1.0);

    const int early = (int) (rate * 0.1);

    // Forwards: the quiet half first.
    CHECK (peak (render (*p), 0, early) < 0.01f);

    // Reversed: the loud half first.
    sampler->reverse = true;
    CHECK (peak (render (*p), 0, early) > 0.2f);

    // Forwards from halfway: loud at once.
    sampler->reverse = false;
    sampler->startParam->setParameter (0.5f, juce::sendNotificationSync);
    CHECK (peak (render (*p), 0, early) > 0.2f);

    // Ending at a quarter of the file: only the quiet part plays.
    sampler->startParam->setParameter (0.0f, juce::sendNotificationSync);
    sampler->endParam->setParameter (0.25f, juce::sendNotificationSync);
    CHECK (peak (render (*p), 0, (int) rate) < 0.01f);

    // Volume all the way down is silence.
    sampler->endParam->setParameter (1.0f, juce::sendNotificationSync);
    sampler->startParam->setParameter (0.5f, juce::sendNotificationSync);
    sampler->volumeParam->setParameter (-60.0f, juce::sendNotificationSync);
    CHECK (peak (render (*p), 0, (int) rate) < 0.001f);
}

TEST_CASE ("Dropping a sample on a channel swaps its instrument for a sampler, undoably", "[sampler][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    juce::String error;
    auto* track = p->addInstrumentChannel (test::builtIn<te::FourOscPlugin> (true), error);
    REQUIRE (track != nullptr);
    REQUIRE (p->addEffect (*track, test::builtIn<te::ReverbPlugin> (false), error) != nullptr);
    test::pumpMessages (100); // Tracktion sorts the new track into place asynchronously, through the undo manager

    p->beginUndoStep();
    REQUIRE (p->setChannelSample (*track, sine (temp.folder), error));
    CHECK (samplerOf (*p, *track) != nullptr);
    CHECK (track->getName() == "Sine");
    CHECK (p->getEffects (*track).size() == 1);     // effects stay
    CHECK (track->pluginList.getPlugins().indexOf (p->getInstrument (*track)) == 0);

    // A second sample on a sampler channel just loads it.
    auto* sampler = samplerOf (*p, *track);
    p->beginUndoStep();
    REQUIRE (p->setChannelSample (*track, quietThenLoud (temp.folder), error));
    CHECK (samplerOf (*p, *track) == sampler);
    CHECK (sampler->getSampleFile().getFileName() == "Step.wav");

    p->undo();
    test::pumpMessages (400); // the sampler follows its state on a timer
    CHECK (samplerOf (*p, *track)->getSampleFile().getFileName() == "Sine.wav");
    CHECK (samplerOf (*p, *track)->getSample()->file.getFileName() == "Sine.wav");
    CHECK (p->canRedo());

    p->undo();
    CHECK (dynamic_cast<te::FourOscPlugin*> (p->getInstrument (*track)) != nullptr);
    CHECK (track->getName() == "4OSC");

    p->redo();
    CHECK (samplerOf (*p, *track) != nullptr);
    CHECK (track->getName() == "Sine");
}

TEST_CASE ("Sampler settings and the sample are saved with the project", "[sampler][file]")
{
    test::TempFolder temp;
    auto file = temp.folder.getChildFile ("Song.tune");
    auto wav = sine (temp.folder);

    {
        auto p = Project::createNew (test::engine());
        juce::String error;
        auto* track = p->addSamplerChannel (wav, error);
        REQUIRE (track != nullptr);
        auto* sampler = samplerOf (*p, *track);
        sampler->rootParam->setParameter (64.0f, juce::sendNotificationSync);
        sampler->releaseParam->setParameter (0.7f, juce::sendNotificationSync);
        sampler->cutoffParam->setParameter (2500.0f, juce::sendNotificationSync);
        sampler->reverse = true;
        REQUIRE (p->saveAs (file));
    }

    juce::String error;
    auto loaded = Project::load (test::engine(), file, error);
    REQUIRE (loaded != nullptr);
    REQUIRE (loaded->getChannels().size() == 1);

    auto* sampler = samplerOf (*loaded, *loaded->getChannels()[0]);
    REQUIRE (sampler != nullptr);
    CHECK (sampler->getSampleFile() == wav);
    REQUIRE (sampler->getSample() != nullptr);
    CHECK (sampler->rootParam->getCurrentValue() == Catch::Approx (64.0f));
    CHECK (sampler->releaseParam->getCurrentValue() == Catch::Approx (0.7f));
    CHECK (sampler->cutoffParam->getCurrentValue() == Catch::Approx (2500.0f));
    CHECK (sampler->reverse.get());
}

//==============================================================================
namespace
{
    juce::PropertiesFile::Options settingsOptions()
    {
        juce::PropertiesFile::Options o;
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        return o;
    }

    void touch (const juce::File& f)
    {
        f.getParentDirectory().createDirectory();
        REQUIRE (f.replaceWithText ("x"));
    }
}

TEST_CASE ("The sample library remembers its folders and favourites", "[sampler][library]")
{
    test::TempFolder temp;
    auto settingsFile = temp.folder.getChildFile ("settings.xml");
    auto drums = temp.folder.getChildFile ("Drums");
    drums.createDirectory();
    auto kick = drums.getChildFile ("Kick.wav");
    touch (kick);

    {
        juce::PropertiesFile settings (settingsFile, settingsOptions());
        SampleLibrary library (settings);
        CHECK (library.getFolders().isEmpty());

        CHECK (library.addFolder (drums));
        CHECK_FALSE (library.addFolder (drums));                                  // already there
        CHECK_FALSE (library.addFolder (temp.folder.getChildFile ("Missing")));   // doesn't exist
        library.setFavourite (kick, true);
        CHECK (library.isFavourite (kick));
    }

    juce::PropertiesFile settings (settingsFile, settingsOptions());
    SampleLibrary library (settings);
    REQUIRE (library.getFolders().size() == 1);
    CHECK (library.getFolders()[0] == drums);
    CHECK (library.isFavourite (kick));

    library.setFavourite (kick, false);
    library.removeFolder (drums);
    CHECK (library.getFolders().isEmpty());
    CHECK (library.getFavourites().isEmpty());
}

TEST_CASE ("The sample library indexes its folders and searches them", "[sampler][library]")
{
    test::TempFolder temp;
    juce::PropertiesFile settings (temp.folder.getChildFile ("settings.xml"), settingsOptions());
    auto root = temp.folder.getChildFile ("Samples");
    touch (root.getChildFile ("Drums/808/Kick Deep.wav"));
    touch (root.getChildFile ("Drums/808/Snare.wav"));
    touch (root.getChildFile ("Drums/Acoustic/Kick Room.aiff"));
    touch (root.getChildFile ("Loops/Big Kick Loop.flac"));
    touch (root.getChildFile ("Docs/Kick notes.txt"));    // not audio

    SampleLibrary library (settings);
    library.addFolder (root);
    REQUIRE (library.waitForIndex (10000));
    CHECK (library.getNumIndexedFiles() == 4);

    auto kicks = library.search ("kick");
    REQUIRE (kicks.size() == 3);
    CHECK (kicks[0].getFileName().startsWith ("Kick"));     // names that start with the query come first
    CHECK (kicks[1].getFileName().startsWith ("Kick"));
    CHECK (kicks[2].getFileName() == "Big Kick Loop.flac");

    // Every word has to match somewhere in the path inside the folder.
    auto deep = library.search ("808 kick");
    REQUIRE (deep.size() == 1);
    CHECK (deep[0].getFileName() == "Kick Deep.wav");

    CHECK (library.search ("hihat").isEmpty());
    CHECK (library.search ("  ").isEmpty());
    CHECK (library.search ("kick", 1).size() == 1);

    // New files show up after a reindex.
    touch (root.getChildFile ("Drums/Hihat.wav"));
    library.reindex();
    REQUIRE (library.waitForIndex (10000));
    CHECK (library.search ("hihat").size() == 1);

    CHECK (SampleLibrary::isAudioFile (root.getChildFile ("Drums/808/Snare.wav")));
    CHECK_FALSE (SampleLibrary::isAudioFile (root.getChildFile ("Docs/Kick notes.txt")));
}
