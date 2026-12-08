#include "TestHelpers.h"

using namespace tune;
using Catch::Matchers::WithinAbs;

namespace
{
    te::AudioTrack& addSynthChannel (Project& p)
    {
        juce::String error;
        auto* t = p.addInstrumentChannel (test::builtIn<te::FourOscPlugin> (true), error);
        INFO (error);
        REQUIRE (t != nullptr);
        return *t;
    }

    /// The copies of a pattern that play the song on a channel, in timeline order.
    juce::Array<te::MidiClip*> songClips (Project& p, te::AudioTrack& t)
    {
        juce::Array<te::MidiClip*> result;

        for (auto* c : p.getSongClips())
            if (c->getTrack() == &t)
                result.add (dynamic_cast<te::MidiClip*> (c));

        std::sort (result.begin(), result.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        return result;
    }

    juce::Array<double> noteStarts (te::MidiClip& clip)
    {
        juce::Array<double> starts;

        for (auto* n : clip.getSequence().getNotes())
            starts.add (n->getStartBeat().inBeats());

        starts.sort();
        return starts;
    }

    double barSeconds (Project& p)
    {
        return p.getEdit().tempoSequence.toTime (te::tempo::BarsAndBeats { 1, {} }).inSeconds();
    }

    struct PlaylistListener : Project::Listener
    {
        int playlist = 0;
        void projectPlaylistChanged() override  { ++playlist; }
    };
}

TEST_CASE ("Placing a pattern copies its clips onto the song timeline", "[playlist]")
{
    auto p = Project::createNew (test::engine());
    auto& drums = addSynthChannel (*p);
    auto& bass = addSynthChannel (*p);
    const auto pattern = p->getCurrentPattern();
    const auto bar = barSeconds (*p);

    test::pumpMessages();

    p->beginUndoStep();
    p->setStep (drums, 0, true);
    p->setStep (drums, 8, true);

    CHECK (p->getSongLengthBeats() == 0.0);
    CHECK_THAT (p->getPatternTimeRange (pattern).getStart().inSeconds(), WithinAbs (0.0, 1.0e-9)); // empty song: patterns at 0

    test::pumpMessages();

    p->beginUndoStep();
    const auto first = p->addPlacement (pattern, 0, 4.0);  // bar 2
    const auto second = p->addPlacement (pattern, 1, 8.0); // bar 3, another lane

    REQUIRE (first != 0);
    REQUIRE (second != 0);
    CHECK (first != second);
    CHECK (p->getPlacements().size() == 2);
    CHECK (p->getPlacement (second).lane == 1);
    CHECK_THAT (p->getPlacement (first).length, WithinAbs (4.0, 1.0e-9)); // as long as the pattern
    CHECK_THAT (p->getSongLengthBeats(), WithinAbs (12.0, 1.0e-9));

    // Copies only on channels that have notes in the pattern.
    CHECK (songClips (*p, bass).isEmpty());
    auto copies = songClips (*p, drums);
    REQUIRE (copies.size() == 2);
    CHECK_THAT (copies[0]->getPosition().getStart().inSeconds(), WithinAbs (bar, 1.0e-6));
    CHECK_THAT (copies[0]->getPosition().getLength().inSeconds(), WithinAbs (bar, 1.0e-6));
    CHECK_THAT (copies[1]->getPosition().getStart().inSeconds(), WithinAbs (2 * bar, 1.0e-6));
    CHECK (noteStarts (*copies[0]) == juce::Array<double> { 0.0, 2.0 });

    // The pattern slots move after the song (3 bars) and a bar's gap.
    CHECK_THAT (p->getPatternTimeRange (pattern).getStart().inSeconds(), WithinAbs (4 * bar, 1.0e-6));
    CHECK_THAT (p->getPatternClip (drums)->getPosition().getStart().inSeconds(), WithinAbs (4 * bar, 1.0e-6));
    CHECK_THAT (p->getEdit().getTransport().getLoopRange().getStart().inSeconds(), WithinAbs (4 * bar, 1.0e-6));

    SECTION ("undo removes the placements and their copies; redo brings them back")
    {
        test::pumpMessages();
        p->undo();
        test::pumpMessages();
        CHECK (p->getPlacements().isEmpty());
        CHECK (songClips (*p, drums).isEmpty());
        CHECK_THAT (p->getPatternTimeRange (pattern).getStart().inSeconds(), WithinAbs (0.0, 1.0e-9));
        CHECK_THAT (p->getPatternClip (drums)->getPosition().getStart().inSeconds(), WithinAbs (0.0, 1.0e-6));

        test::pumpMessages();

        p->redo();
        test::pumpMessages();
        CHECK (p->getPlacements().size() == 2);
        copies = songClips (*p, drums);
        REQUIRE (copies.size() == 2);
        CHECK_THAT (copies[1]->getPosition().getStart().inSeconds(), WithinAbs (2 * bar, 1.0e-6));
        CHECK (noteStarts (*copies[1]) == juce::Array<double> { 0.0, 2.0 });
    }

    SECTION ("note edits reach every placement, and undo with them")
    {
        test::pumpMessages();
        p->beginUndoStep();
        p->setStep (drums, 4, true);
        p->setStep (bass, 2, true); // bass's first notes in the pattern: it gets copies too

        for (auto* c : songClips (*p, drums))
            CHECK (noteStarts (*c) == juce::Array<double> { 0.0, 1.0, 2.0 });

        REQUIRE (songClips (*p, bass).size() == 2);
        CHECK (noteStarts (*songClips (*p, bass)[0]) == juce::Array<double> { 0.5 });

        // A moved note (same notes, new start) and a whole rewrite.
        test::pumpMessages();
        p->beginUndoStep();
        p->editPatternNotes (drums, [] (te::MidiList& notes, juce::UndoManager& um)
        {
            notes.getNotes()[0]->setStartAndLength (te::BeatPosition::fromBeats (0.25), te::BeatDuration::fromBeats (0.25), &um);
        });

        for (auto* c : songClips (*p, drums))
        {
            auto starts = noteStarts (*c);
            CHECK (starts.size() == 3);
            CHECK (starts.contains (0.25));
        }

        test::pumpMessages();

        p->undo();
        test::pumpMessages();
        for (auto* c : songClips (*p, drums))
            CHECK (noteStarts (*c) == juce::Array<double> { 0.0, 1.0, 2.0 });

        test::pumpMessages();

        p->undo();
        test::pumpMessages();
        for (auto* c : songClips (*p, drums))
            CHECK (noteStarts (*c) == juce::Array<double> { 0.0, 2.0 });
        CHECK (songClips (*p, bass).isEmpty());
    }

    SECTION ("moving, resizing and removing placements")
    {
        test::pumpMessages();
        p->beginUndoStep();
        p->movePlacement (second, 3, 16.0);
        CHECK (p->getPlacement (second).lane == 3);
        CHECK_THAT (p->getSongLengthBeats(), WithinAbs (20.0, 1.0e-9));
        CHECK_THAT (songClips (*p, drums)[1]->getPosition().getStart().inSeconds(), WithinAbs (4 * bar, 1.0e-6));

        // Longer than the pattern: the copy loops it.
        test::pumpMessages();
        p->beginUndoStep();
        p->setPlacementLength (first, 10.0);
        auto* copy = songClips (*p, drums)[0];
        CHECK_THAT (copy->getPosition().getLength().inSeconds(), WithinAbs (2.5 * bar, 1.0e-6));
        CHECK (copy->isLooping());
        CHECK_THAT (copy->getLoopLengthBeats().inBeats(), WithinAbs (4.0, 1.0e-9));

        test::pumpMessages();

        p->beginUndoStep();
        p->removePlacement (second);
        CHECK (p->getPlacements().size() == 1);
        CHECK (songClips (*p, drums).size() == 1);
        CHECK_THAT (p->getSongLengthBeats(), WithinAbs (14.0, 1.0e-9));

        test::pumpMessages();

        p->undo();
        test::pumpMessages();
        CHECK (p->getPlacements().size() == 2);
        CHECK (songClips (*p, drums).size() == 2);

        test::pumpMessages();

        p->undo();

        test::pumpMessages();

        test::pumpMessages();

        p->undo();
        test::pumpMessages();
        CHECK (p->getPlacement (second).lane == 1);
        CHECK_THAT (p->getPlacement (first).length, WithinAbs (4.0, 1.0e-9));
        CHECK_THAT (songClips (*p, drums)[1]->getPosition().getStart().inSeconds(), WithinAbs (2 * bar, 1.0e-6));
    }

    SECTION ("a placement follows its pattern's length until it is resized")
    {
        test::pumpMessages();
        p->beginUndoStep();
        p->setPatternBars (pattern, 2);
        CHECK_THAT (p->getPlacement (first).length, WithinAbs (8.0, 1.0e-9));
        CHECK_THAT (songClips (*p, drums)[0]->getPosition().getLength().inSeconds(), WithinAbs (2 * bar, 1.0e-6));

        p->setPlacementLength (first, 2.0);
        p->setPatternBars (pattern, 3);
        CHECK_THAT (p->getPlacement (first).length, WithinAbs (2.0, 1.0e-9));
    }

    SECTION ("deleting a pattern removes its placements; undo restores them")
    {
        test::pumpMessages();
        p->beginUndoStep();
        const auto other = p->addPattern();
        p->setStep (bass, 0, true);
        p->addPlacement (other, 2, 0.0);
        REQUIRE (songClips (*p, bass).size() == 1);

        test::pumpMessages();

        p->beginUndoStep();
        p->deletePattern (pattern);
        CHECK (p->getPlacements().size() == 1);
        CHECK (songClips (*p, drums).isEmpty());

        test::pumpMessages();

        p->undo();
        test::pumpMessages();
        CHECK (p->getPlacements().size() == 3);
        CHECK (songClips (*p, drums).size() == 2);
    }
}

TEST_CASE ("Song mode plays the playlist", "[playlist]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);
    const auto pattern = p->getCurrentPattern();
    const auto bar = barSeconds (*p);
    auto& transport = p->getEdit().getTransport();

    test::pumpMessages();

    p->beginUndoStep();
    p->setStep (track, 0, true);
    p->addPlacement (pattern, 0, 0.0);
    p->addPlacement (pattern, 0, 6.0); // ends half way through bar 3
    test::pumpMessages();

    PlaylistListener listener;
    p->addListener (&listener);
    const auto counter = p->getChangeCounter();

    CHECK (p->getPlayMode() == Project::PlayMode::pattern);
    CHECK (p->getSongPlayBeat() < 0.0);
    CHECK (transport.looping.get());

    p->setPlayMode (Project::PlayMode::song);
    test::pumpMessages();
    CHECK (listener.playlist == 1);
    CHECK (p->getChangeCounter() == counter); // not an edit

    // The song is whole bars: it loops at the end of bar 3.
    CHECK_THAT (p->getSongTimeRange().getEnd().inSeconds(), WithinAbs (3 * bar, 1.0e-6));
    CHECK_THAT (transport.getLoopRange().getStart().inSeconds(), WithinAbs (0.0, 1.0e-9));
    CHECK_THAT (transport.getLoopRange().getEnd().inSeconds(), WithinAbs (3 * bar, 1.0e-6));
    CHECK_THAT (transport.getPosition().inSeconds(), WithinAbs (0.0, 1.0e-9));
    CHECK (transport.looping.get() == p->isLoopEnabled());

    p->setLoopEnabled (false);
    CHECK (! transport.looping.get());
    p->setLoopEnabled (true);
    CHECK (transport.looping.get());

    // The song position is absolute; stop returns to where song playback starts.
    p->setSongPosition (4.0);
    CHECK_THAT (p->getSongPlayBeat(), WithinAbs (4.0, 1.0e-6));
    CHECK (p->getBarAndBeat().first == 1);
    transport.setPosition (te::TimePosition::fromSeconds (2.5 * bar));
    p->stop();
    CHECK_THAT (p->getSongPlayBeat(), WithinAbs (4.0, 1.0e-6));

    // Pattern mode loops the pattern again, after the song.
    p->setPlayMode (Project::PlayMode::pattern);
    CHECK (transport.looping.get());
    CHECK_THAT (transport.getLoopRange().getStart().inSeconds(), WithinAbs (4 * bar, 1.0e-6));
    CHECK (p->getSongPlayBeat() < 0.0);

    p->removeListener (&listener);
}

TEST_CASE ("An empty song has nothing to play", "[playlist]")
{
    auto p = Project::createNew (test::engine());
    CHECK (p->canPlay());

    p->setPlayMode (Project::PlayMode::song);
    CHECK (! p->canPlay());
    p->play();
    CHECK (! p->isPlaying());

    p->beginUndoStep();
    p->addPlacement (p->getCurrentPattern(), 0, 0.0);
    CHECK (p->canPlay());
}

TEST_CASE ("The playlist and play mode are saved with the project", "[playlist]")
{
    test::TempFolder temp;
    const auto file = temp.folder.getChildFile ("song.tune");
    int placementId = 0;

    {
        auto p = Project::createNew (test::engine());
        auto& track = addSynthChannel (*p);
        test::pumpMessages();
        p->beginUndoStep();
        p->setStep (track, 0, true);
        placementId = p->addPlacement (p->getCurrentPattern(), 2, 8.0);
        p->setPlacementLength (placementId, 6.0);
        p->setPlayMode (Project::PlayMode::song);
        REQUIRE (p->saveAs (file));
    }

    juce::String error;
    auto p = Project::load (test::engine(), file, error);
    REQUIRE (p != nullptr);

    CHECK (p->getPlayMode() == Project::PlayMode::song);
    REQUIRE (p->getPlacements().size() == 1);
    const auto placement = p->getPlacement (placementId);
    CHECK (placement.lane == 2);
    CHECK_THAT (placement.start, WithinAbs (8.0, 1.0e-9));
    CHECK_THAT (placement.length, WithinAbs (6.0, 1.0e-9));
    CHECK (p->getSongClips().size() == 1);
    CHECK (! p->hasUnsavedChanges());

    // Ids are never reused.
    test::pumpMessages();
    p->beginUndoStep();
    CHECK (p->addPlacement (p->getCurrentPattern(), 0, 0.0) > placementId);
}

TEST_CASE ("The song and a pattern export to WAV files", "[playlist][export]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);
    test::TempFolder temp;

    juce::String error;
    Project::ExportOptions options;
    options.file = temp.folder.getChildFile ("song.wav");
    CHECK (p->exportAudio (options, [] (const juce::String&) {}, error) == nullptr); // nothing to render yet
    CHECK (error.isNotEmpty());

    p->beginUndoStep();
    for (int s = 0; s < 16; s += 4)
        p->setStep (track, s, true);
    p->addPlacement (p->getCurrentPattern(), 0, 0.0);
    p->addPlacement (p->getCurrentPattern(), 0, 4.0);
    test::pumpMessages();

    auto render = [&] (const Project::ExportOptions& o)
    {
        bool done = false;
        juce::String result = "not finished";
        error = {};
        auto handle = p->exportAudio (o, [&] (const juce::String& e) { done = true; result = e; }, error);
        INFO (error);
        REQUIRE (handle != nullptr);

        for (int i = 0; i < 600 && ! done; ++i)
            test::pumpMessages (50);

        REQUIRE (done);
        INFO (result);
        CHECK (result.isEmpty());
    };

    auto readBack = [] (const juce::File& f)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        REQUIRE (reader != nullptr);
        juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&buffer, 0, (int) reader->lengthInSamples, 0, true, true);
        return std::make_tuple (reader->sampleRate, (int) reader->bitsPerSample, buffer);
    };

    const auto bar = barSeconds (*p);

    options.sampleRate = 44100.0;
    options.bitDepth = 16;
    render (options);
    {
        auto [rate, bits, audio] = readBack (options.file);
        CHECK (rate == 44100.0);
        CHECK (bits == 16);
        CHECK (audio.getNumChannels() == 2);
        const auto seconds = audio.getNumSamples() / rate;
        CHECK (seconds >= 2 * bar - 0.01);
        CHECK (seconds <= 2 * bar + 2.1);
        CHECK (audio.getMagnitude (0, 0, audio.getNumSamples()) > 0.01f);
    }

    Project::ExportOptions patternOptions;
    patternOptions.file = temp.folder.getChildFile ("pattern.wav");
    patternOptions.wholeSong = false;
    patternOptions.bitDepth = 32;
    render (patternOptions);
    {
        auto [rate, bits, audio] = readBack (patternOptions.file);
        CHECK (rate == 48000.0);
        CHECK (bits == 32);
        CHECK (audio.getNumSamples() / rate <= bar + 2.1);
        CHECK (audio.getMagnitude (0, 0, audio.getNumSamples()) > 0.01f);
    }
}
