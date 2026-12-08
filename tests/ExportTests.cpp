#include "TestHelpers.h"
#include "engine/ExportPack.h"
#include "engine/Music.h"

using namespace tune;

namespace
{
    /// A sampler channel playing a 0.25 sine on the first step of the current pattern.
    te::AudioTrack& sineChannel (Project& p, const juce::File& folder, const juce::String& name, double hz)
    {
        auto wav = test::writeWav (folder.getChildFile (name + ".wav"), 2.0, [hz] (int i)
        {
            return 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / test::wavRate);
        });

        juce::String error;
        auto* track = p.addSamplerChannel (wav, error);
        REQUIRE (track != nullptr);
        p.setStep (*track, 0, true);
        return *track;
    }

    juce::AudioBuffer<float> readBack (const juce::File& f)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        REQUIRE (reader != nullptr);
        juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&buffer, 0, (int) reader->lengthInSamples, 0, true, true);
        return buffer;
    }

    /// Runs a pack to the end; returns its error (empty on success).
    juce::String runPack (ExportPack& pack)
    {
        bool done = false;
        juce::String result = "not finished";
        pack.onFinished = [&] (const juce::String& e) { done = true; result = e; };
        juce::String error;
        const bool started = pack.start (error);
        INFO (error);
        REQUIRE (started);

        for (int i = 0; i < 1200 && ! done; ++i)
            test::pumpMessages (50);

        REQUIRE (done);
        return result;
    }
}

TEST_CASE ("Keys are named, read and estimated from the notes' pitch classes", "[music][key]")
{
    CHECK (music::keyName ({ 9, true }) == "Am");
    CHECK (music::keyName ({ 6, false }) == "F#");
    CHECK (music::keyName ({ 10, true }) == "Bbm");

    for (auto [text, key] : { std::pair<const char*, music::Key> { "Am", { 9, true } }, { "A minor", { 9, true } },
                              { "F#", { 6, false } }, { "Gb", { 6, false } }, { "Dbm", { 1, true } },
                              { "Eb major", { 3, false } }, { "c", { 0, false } } })
    {
        INFO (text);
        REQUIRE (music::parseKey (text).has_value());
        CHECK (*music::parseKey (text) == key);
    }

    CHECK (! music::parseKey ("").has_value());
    CHECK (! music::parseKey ("H").has_value());
    CHECK (! music::parseKey ("C lydian").has_value());

    // A C major triad over its scale; an A minor triad over the same scale.
    std::array<double, 12> cMajor { 3, 0, 1, 0, 3, 1, 0, 3, 0, 1, 0, 1 };
    std::array<double, 12> aMinor { 3, 0, 1, 0, 3, 1, 0, 1, 0, 3, 0, 1 };
    CHECK (music::keyName (*music::estimateKey (cMajor)) == "C");
    CHECK (music::keyName (*music::estimateKey (aMinor)) == "Am");
    CHECK (! music::estimateKey ({}).has_value());

    CHECK (music::formatBpm (120.0) == "120");
    CHECK (music::formatBpm (92.5) == "92.5");
    CHECK (music::formatBpm (139.99) == "140");
}

TEST_CASE ("The project key is undoable and suggested by the melodic notes", "[export][key]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& drum = sineChannel (*p, temp.folder, "Kick", 100.0);
    auto& keys = sineChannel (*p, temp.folder, "Keys", 440.0);
    test::settle (*p);

    CHECK (p->getKey().isEmpty());

    // An A minor chord (A, C, E) held for a bar; the drum's one pitch (C) doesn't count.
    p->beginUndoStep();
    p->editPatternNotes (keys, [] (te::MidiList& notes, juce::UndoManager& um)
    {
        notes.clear (&um);
        for (auto note : { 57, 60, 64, 69 })
            notes.addNote (note, te::BeatPosition(), te::BeatDuration::fromBeats (4.0), 100, 0, &um);
    });
    for (int s = 0; s < 16; s += 2)
        p->setStep (drum, s, true);
    test::settle (*p);

    CHECK (p->detectKey() == "Am");

    p->beginUndoStep();
    p->setKey ("A minor");
    test::settle (*p);
    CHECK (p->getKey() == "Am");
    CHECK (p->getExportBaseName() == p->getName() + " - 120 BPM - Am");

    p->undo();
    test::settle (*p);
    CHECK (p->getKey().isEmpty());
    CHECK (p->getExportBaseName() == p->getName() + " - 120 BPM");
}

TEST_CASE ("The export pack writes the mix, an MP3 and a stem per insert", "[export]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& routed = sineChannel (*p, temp.folder, "Routed", 441.0);
    sineChannel (*p, temp.folder, "Direct", 882.0);

    juce::String error;
    p->beginUndoStep();
    auto* insert = p->addInsert (error);
    REQUIRE (insert != nullptr);
    p->setChannelInsert (routed, insert);

    // A channel with nothing to play, on an insert of its own: no stem (Tracktion would fail
    // to render it, which used to fail the whole export).
    auto& idle = sineChannel (*p, temp.folder, "Idle", 220.0);
    p->setStep (idle, 0, false);
    auto* idleInsert = p->addInsert (error);
    REQUIRE (idleInsert != nullptr);
    p->setChannelInsert (idle, idleInsert);

    p->setKey ("Am");
    p->addPlacement (p->getCurrentPattern(), 0, 0.0);
    test::settle (*p);

    const auto stems = p->getStems (true);
    REQUIRE (stems.size() == 2);
    CHECK (stems[0].name == insert->getName());
    CHECK (stems[1].name == "Master");
    CHECK (p->getStems (false).size() == 2);

    ExportPack::Options o;
    o.folder = temp.folder.getChildFile ("Out");
    o.sampleRate = 44100.0;
    o.bitDepth = 24;
    o.wav = o.mp3 = o.stems = true;
    o.mp3Kbps = 192;

    ExportPack pack (*p, o);
    const auto base = p->getName() + " - 120 BPM - Am";
    const auto stemFolder = o.folder.getChildFile (base + " Stems");
    const auto mix = o.folder.getChildFile (base + ".wav");
    const auto mp3 = o.folder.getChildFile (base + ".mp3");
    const auto insertStem = stemFolder.getChildFile (base + " - " + insert->getName() + ".wav");
    const auto masterStem = stemFolder.getChildFile (base + " - Master.wav");

    CHECK (pack.getTargets() == juce::Array<juce::File> { mix, mp3, insertStem, masterStem });
    CHECK (runPack (pack).isEmpty());
    CHECK (pack.getFiles().size() == 4);

    for (auto& f : pack.getTargets())
    {
        INFO (f.getFullPathName());
        CHECK (f.existsAsFile());
    }

    const auto mixAudio = readBack (mix);
    const auto routedAudio = readBack (insertStem);
    const auto directAudio = readBack (masterStem);
    CHECK (mixAudio.getMagnitude (0, mixAudio.getNumSamples()) > 0.05f);
    CHECK (routedAudio.getMagnitude (0, routedAudio.getNumSamples()) > 0.05f);
    CHECK (directAudio.getMagnitude (0, directAudio.getNumSamples()) > 0.05f);

    // Each stem holds only its own sine: correlate against 441 Hz (routed) and 882 Hz.
    auto energyAt = [] (const juce::AudioBuffer<float>& b, double hz)
    {
        double re = 0.0, im = 0.0;
        const int n = juce::jmin (b.getNumSamples(), 44100);

        for (int i = 0; i < n; ++i)
        {
            const auto phase = juce::MathConstants<double>::twoPi * hz * i / 44100.0;
            re += b.getSample (0, i) * std::cos (phase);
            im += b.getSample (0, i) * std::sin (phase);
        }

        return std::sqrt (re * re + im * im) / n;
    };

    CHECK (energyAt (routedAudio, 441.0) > 10.0 * energyAt (routedAudio, 882.0));
    CHECK (energyAt (directAudio, 882.0) > 10.0 * energyAt (directAudio, 441.0));

    // The MP3: a constant bit rate stream about as long as the mix.
    juce::MemoryBlock data;
    REQUIRE (mp3.loadFileAsData (data));
    REQUIRE (data.getSize() > 4);
    const auto* bytes = static_cast<const unsigned char*> (data.getData());
    CHECK (bytes[0] == 0xff);
    CHECK ((bytes[1] & 0xe0) == 0xe0);
    const auto expectedBytes = mixAudio.getNumSamples() / 44100.0 * 192000.0 / 8.0;
    CHECK ((double) data.getSize() > expectedBytes * 0.8);
    CHECK ((double) data.getSize() < expectedBytes * 1.2);

    // An insert's stem goes through its fader.
    p->setChannelVolumeDb (*insert, -100.0f);
    ExportPack::Options stemsOnly = o;
    stemsOnly.wav = stemsOnly.mp3 = false;
    ExportPack again (*p, stemsOnly);
    CHECK (runPack (again).isEmpty());
    CHECK (insertStem.existsAsFile());
    const auto silenced = readBack (insertStem);
    CHECK (silenced.getMagnitude (0, silenced.getNumSamples()) < 0.001f);
}

TEST_CASE ("An MP3 at 96 kHz is rendered again at 48 kHz", "[export]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    sineChannel (*p, temp.folder, "Sine", 441.0);
    p->beginUndoStep();
    p->addPlacement (p->getCurrentPattern(), 0, 0.0);
    test::settle (*p);

    ExportPack::Options o;
    o.folder = temp.folder.getChildFile ("Out");
    o.sampleRate = 96000.0;
    o.wav = false;
    o.mp3 = true;

    ExportPack pack (*p, o);
    REQUIRE (pack.getTargets().size() == 1); // the temporary render isn't a target
    CHECK (runPack (pack).isEmpty());
    CHECK (pack.getTargets()[0].getSize() > 10000);
    CHECK (o.folder.findChildFiles (juce::File::findFiles, false, "*.wav").isEmpty());
}
