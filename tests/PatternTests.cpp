#include "TestHelpers.h"

using namespace tune;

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

    juce::Array<int> stepsOn (Project& p, te::AudioTrack& t)
    {
        juce::Array<int> on;

        for (int s = 0; s < p.getPatternSteps(); ++s)
            if (p.isStepOn (t, s))
                on.add (s);

        return on;
    }

    double clipLengthSeconds (Project& p, te::AudioTrack& t)
    {
        auto* clip = p.getPatternClip (t);
        REQUIRE (clip != nullptr);
        return clip->getPosition().getLength().inSeconds();
    }

    double loopEndSeconds (Project& p)
    {
        return p.getEdit().getTransport().getLoopRange().getEnd().inSeconds();
    }

    struct NotesListener : Project::Listener
    {
        int notes = 0, structure = 0;
        void projectNotesChanged() override      { ++notes; }
        void projectStructureChanged() override  { ++structure; }
    };

    /// Every change to a tree, for reporting what happened when a test fails.
    struct TreeLog : juce::ValueTree::Listener
    {
        juce::StringArray events;
        void valueTreePropertyChanged (juce::ValueTree& t, const juce::Identifier& id) override
            { events.add ("property " + t.getType().toString() + "." + id.toString()); }
        void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override
            { events.add ("added " + child.getType().toString() + " to " + parent.getType().toString()); }
        void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int) override
            { events.add ("removed " + child.getType().toString() + " from " + parent.getType().toString()); }
        void valueTreeChildOrderChanged (juce::ValueTree& parent, int from, int to) override
            { events.add ("moved " + parent.getChild (to).getType().toString() + " in " + parent.getType().toString()
                          + " " + juce::String (from) + " -> " + juce::String (to)); }
    };
}

TEST_CASE ("A pattern has a sixteenth-note step grid as long as the pattern", "[pattern]")
{
    auto p = Project::createNew (test::engine());

    CHECK (p->getLoopBars() == 1);
    CHECK (p->getStepsPerBar() == 16);
    CHECK (p->getStepsPerBeat() == 4);
    CHECK (p->getPatternSteps() == 16);
    CHECK_THAT (p->getStepLength().inBeats(), Catch::Matchers::WithinAbs (0.25, 1.0e-9));

    p->setLoopBars (2);
    CHECK (p->getPatternSteps() == 32);

    p->setTimeSignature (3, 4);
    CHECK (p->getStepsPerBar() == 12);
    CHECK (p->getPatternSteps() == 24);

    p->setTimeSignature (6, 8);
    CHECK (p->getStepsPerBar() == 12);
    CHECK (p->getStepsPerBeat() == 2);

    // A 6/8 bar is six eighths, so its 12 steps are still sixteenths, whatever Tracktion
    // counts as a beat: 12 steps make exactly one bar.
    const auto barStart = p->getEdit().tempoSequence.toBeats (te::tempo::BarsAndBeats { 1, {} });
    CHECK_THAT (p->getStepLength().inBeats() * 12, Catch::Matchers::WithinAbs (barStart.inBeats(), 1.0e-9));
}

TEST_CASE ("Steps turn notes on and off in the channel's pattern clip", "[pattern]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);

    CHECK (p->getPatternClip (track) == nullptr); // made on first use
    CHECK (stepsOn (*p, track).isEmpty());

    p->beginUndoStep();
    p->setStep (track, 0, true);
    p->setStep (track, 4, true);
    p->setStep (track, 4, true); // already on: no second note
    p->setStep (track, 15, true);
    p->setStep (track, 16, true); // past the end: ignored
    p->setStep (track, -1, true);

    auto* clip = p->getPatternClip (track);
    REQUIRE (clip != nullptr);
    CHECK (stepsOn (*p, track) == juce::Array<int> { 0, 4, 15 });
    CHECK (clip->getSequence().getNotes().size() == 3);

    auto* note = clip->getSequence().getNotes()[1];
    CHECK (note->getNoteNumber() == Project::defaultStepNote);
    CHECK (note->getVelocity() == Project::defaultStepVelocity);
    CHECK_THAT (note->getStartBeat().inBeats(), Catch::Matchers::WithinAbs (1.0, 1.0e-9));
    CHECK_THAT (note->getLengthBeats().inBeats(), Catch::Matchers::WithinAbs (0.25, 1.0e-9));

    CHECK_THAT (clipLengthSeconds (*p, track), Catch::Matchers::WithinAbs (loopEndSeconds (*p), 1.0e-6));
    CHECK (clip->getPosition().getStart() == te::TimePosition());

    p->beginUndoStep();
    p->setStep (track, 4, false);
    CHECK (stepsOn (*p, track) == juce::Array<int> { 0, 15 });

    SECTION ("each action undoes in one go")
    {
        p->undo();
        CHECK (stepsOn (*p, track) == juce::Array<int> { 0, 4, 15 });
        p->undo();
        CHECK (p->getPatternClip (track) == nullptr);
        p->redo();
        CHECK (stepsOn (*p, track) == juce::Array<int> { 0, 4, 15 });
        p->redo();
        CHECK (stepsOn (*p, track) == juce::Array<int> { 0, 15 });
    }

    SECTION ("steps are announced as note changes, not structure changes")
    {
        // Let the channel's own asynchronous setup (track sort, plugin init) land first: on a
        // slow machine it can still be arriving and would count as a structure change.
        NotesListener listener;
        p->addListener (&listener);
        test::settle (*p);
        listener.notes = listener.structure = 0;
        TreeLog log;
        p->getEdit().state.addListener (&log);

        p->beginUndoStep();
        p->setStep (track, 8, true);

        for (int i = 0; i < 40 && listener.notes == 0; ++i)
            test::pumpMessages (25);

        p->getEdit().state.removeListener (&log);
        INFO ("tree changes: " << log.events.joinIntoString ("; "));
        CHECK (listener.notes >= 1);
        CHECK (listener.structure == 0);
        p->removeListener (&listener);
    }

    SECTION ("other channels have their own pattern")
    {
        auto& other = addSynthChannel (*p);
        CHECK (stepsOn (*p, other).isEmpty());
        p->setStep (other, 2, true);
        CHECK (stepsOn (*p, other) == juce::Array<int> { 2 });
        CHECK (stepsOn (*p, track) == juce::Array<int> { 0, 15 });
    }
}

TEST_CASE ("Pattern clips follow the pattern length, tempo and time signature", "[pattern]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);
    p->beginUndoStep();
    p->setStep (track, 0, true);

    const auto oneBar = loopEndSeconds (*p);
    CHECK_THAT (clipLengthSeconds (*p, track), Catch::Matchers::WithinAbs (oneBar, 1.0e-6));

    p->beginUndoStep();
    p->setLoopBars (4);
    CHECK_THAT (clipLengthSeconds (*p, track), Catch::Matchers::WithinAbs (loopEndSeconds (*p), 1.0e-6));
    CHECK_THAT (loopEndSeconds (*p), Catch::Matchers::WithinAbs (oneBar * 4, 1.0e-6));

    p->setLoopBars (1);
    CHECK_THAT (clipLengthSeconds (*p, track), Catch::Matchers::WithinAbs (oneBar, 1.0e-6));

    p->beginUndoStep();
    p->setBpm (p->getBpm() * 2.0);
    CHECK_THAT (clipLengthSeconds (*p, track), Catch::Matchers::WithinAbs (oneBar / 2.0, 1.0e-6));
    CHECK (p->isStepOn (track, 0));

    p->undo(); // only restores the stored tempo; the clip has to catch up
    CHECK_THAT (clipLengthSeconds (*p, track), Catch::Matchers::WithinAbs (oneBar, 1.0e-6));
    CHECK (p->isStepOn (track, 0));

    p->beginUndoStep();
    p->setTimeSignature (3, 4);
    CHECK_THAT (clipLengthSeconds (*p, track), Catch::Matchers::WithinAbs (loopEndSeconds (*p), 1.0e-6));
}

TEST_CASE ("Steps are saved in the project and play", "[pattern][file]")
{
    test::TempFolder temp;
    const auto file = temp.folder.getChildFile ("Steps.tune");

    {
        auto p = Project::createNew (test::engine());
        auto& track = addSynthChannel (*p);

        for (int s : { 0, 3, 8, 12 })
            p->setStep (track, s, true);

        REQUIRE (p->saveAs (file));
    }

    juce::String error;
    auto p = Project::load (test::engine(), file, error);
    INFO (error);
    REQUIRE (p != nullptr);
    REQUIRE (p->getChannels().size() == 1);

    auto& track = *p->getChannels().getFirst();
    CHECK (stepsOn (*p, track) == juce::Array<int> { 0, 3, 8, 12 });
    CHECK_FALSE (p->hasUnsavedChanges());

    // The steps make sound.
    juce::TemporaryFile wav (".wav");
    REQUIRE (te::Renderer::renderToFile (p->getEdit(), wav.getFile(), false));

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav.getFile()));
    REQUIRE (reader != nullptr);
    REQUIRE (reader->lengthInSamples > 0);

    juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
    reader->read (&buffer, 0, (int) reader->lengthInSamples, 0, true, true);
    CHECK (buffer.getMagnitude (0, buffer.getNumSamples()) > 0.01f);
}

TEST_CASE ("No step is playing while stopped", "[pattern]")
{
    auto p = Project::createNew (test::engine());
    CHECK (p->getPlayingStep() == -1);
}

TEST_CASE ("Patterns are added, cloned, renamed, recoloured and deleted, all undoably", "[pattern]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);

    REQUIRE (p->getNumPatterns() == 1);
    const auto first = p->getCurrentPattern();
    CHECK (p->getPatternName (first) == "Pattern 1");
    CHECK_FALSE (p->canDeletePattern());

    p->beginUndoStep();
    p->setStep (track, 0, true);

    p->beginUndoStep();
    const auto second = p->addPattern();
    CHECK (p->getPatternIds() == juce::Array<int> { first, second });
    CHECK (p->getCurrentPattern() == second);
    CHECK (p->getPatternName (second) == "Pattern 2");
    CHECK (p->getPatternColour (second) != p->getPatternColour (first));
    CHECK (stepsOn (*p, track).isEmpty()); // a new pattern starts empty

    p->beginUndoStep();
    p->renamePattern (second, "  Drums ");
    CHECK (p->getPatternName (second) == "Drums");
    p->renamePattern (second, "   "); // blank names are ignored
    CHECK (p->getPatternName (second) == "Drums");

    p->beginUndoStep();
    p->setPatternColour (second, juce::Colours::orange);
    CHECK (p->getPatternColour (second) == juce::Colours::orange);

    p->beginUndoStep();
    p->setCurrentPattern (first);
    const auto clone = p->clonePattern (first);
    CHECK (p->getPatternIds() == juce::Array<int> { first, clone, second }); // just after the original
    CHECK (p->getCurrentPattern() == clone);
    CHECK (p->getPatternName (clone) == "Pattern 1 #2");
    CHECK (stepsOn (*p, track) == juce::Array<int> { 0 });

    // The clone's notes are its own.
    p->beginUndoStep();
    p->setStep (track, 4, true);
    CHECK (stepsOn (*p, track) == juce::Array<int> { 0, 4 });
    p->setCurrentPattern (first);
    CHECK (stepsOn (*p, track) == juce::Array<int> { 0 });

    p->beginUndoStep();
    p->deletePattern (first);
    CHECK (p->getPatternIds() == juce::Array<int> { clone, second });
    CHECK (p->getCurrentPattern() == clone); // the next one down the list

    SECTION ("undo brings each change back in turn")
    {
        p->undo(); // delete
        CHECK (p->getPatternIds() == juce::Array<int> { first, clone, second });
        p->setCurrentPattern (first);
        CHECK (stepsOn (*p, track) == juce::Array<int> { 0 });

        p->undo(); // the clone's extra step
        p->setCurrentPattern (clone);
        CHECK (stepsOn (*p, track) == juce::Array<int> { 0 });

        p->undo(); // the clone
        CHECK (p->getPatternIds() == juce::Array<int> { first, second });
        CHECK (p->getCurrentPattern() != clone);

        p->undo(); // colour
        CHECK (p->getPatternColour (second) != juce::Colours::orange);
        p->undo(); // name
        CHECK (p->getPatternName (second) == "Pattern 2");
        p->undo(); // the new pattern
        CHECK (p->getPatternIds() == juce::Array<int> { first });
        CHECK (p->getCurrentPattern() == first);
        CHECK (stepsOn (*p, track) == juce::Array<int> { 0 });

        while (p->canRedo())
            p->redo();

        CHECK (p->getPatternIds() == juce::Array<int> { clone, second });
        CHECK (p->getPatternName (second) == "Drums");
    }

    SECTION ("the last pattern stays")
    {
        p->deletePattern (clone);
        CHECK (p->getPatternIds() == juce::Array<int> { second });
        p->deletePattern (second);
        CHECK (p->getPatternIds() == juce::Array<int> { second });
    }

    SECTION ("removing a channel takes its notes in every pattern, and undo brings them back")
    {
        p->beginUndoStep();
        p->removeChannel (track);
        CHECK (p->getChannels().isEmpty());
        p->undo();
        REQUIRE (p->getChannels().size() == 1);
        auto& back = *p->getChannels().getFirst();
        p->setCurrentPattern (clone);
        CHECK (stepsOn (*p, back) == juce::Array<int> { 0, 4 });
    }
}

TEST_CASE ("Each pattern has its own stretch of the timeline, and playing loops the current one", "[pattern]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);
    auto& transport = p->getEdit().getTransport();

    const auto first = p->getCurrentPattern();
    p->setStep (track, 0, true);
    p->setLoopBars (2);

    const auto second = p->addPattern();
    p->setStep (track, 1, true);
    p->setPatternBars (second, 3);

    const auto oneBar = p->getEdit().tempoSequence.toTime (te::tempo::BarsAndBeats { 1, {} }).inSeconds();

    // Laid out one after another.
    CHECK_THAT (p->getPatternTimeRange (first).getStart().inSeconds(), Catch::Matchers::WithinAbs (0.0, 1.0e-9));
    CHECK_THAT (p->getPatternTimeRange (second).getStart().inSeconds(), Catch::Matchers::WithinAbs (2 * oneBar, 1.0e-6));
    CHECK_THAT (p->getPatternTimeRange (second).getLength().inSeconds(), Catch::Matchers::WithinAbs (3 * oneBar, 1.0e-6));

    auto* clip = p->getPatternClip (track, second);
    REQUIRE (clip != nullptr);
    CHECK_THAT (clip->getPosition().getStart().inSeconds(), Catch::Matchers::WithinAbs (2 * oneBar, 1.0e-6));
    CHECK_THAT (clip->getPosition().getLength().inSeconds(), Catch::Matchers::WithinAbs (3 * oneBar, 1.0e-6));

    // The loop and the playhead are on the current pattern.
    CHECK_THAT (transport.getLoopRange().getStart().inSeconds(), Catch::Matchers::WithinAbs (2 * oneBar, 1.0e-6));
    CHECK (transport.looping.get());
    CHECK (p->getPositionSeconds() == 0.0);
    CHECK (p->getBarAndBeat().first == 0);

    // Lengthening the first pattern moves the second along.
    p->beginUndoStep();
    p->setPatternBars (first, 4);
    CHECK_THAT (clip->getPosition().getStart().inSeconds(), Catch::Matchers::WithinAbs (4 * oneBar, 1.0e-6));
    CHECK_THAT (transport.getLoopRange().getStart().inSeconds(), Catch::Matchers::WithinAbs (4 * oneBar, 1.0e-6));
    CHECK_THAT (transport.getPosition().inSeconds(), Catch::Matchers::WithinAbs (4 * oneBar, 1.0e-6));

    p->undo();
    CHECK_THAT (clip->getPosition().getStart().inSeconds(), Catch::Matchers::WithinAbs (2 * oneBar, 1.0e-6));

    p->setCurrentPattern (first);
    CHECK_THAT (transport.getLoopRange().getEnd().inSeconds(), Catch::Matchers::WithinAbs (2 * oneBar, 1.0e-6));
    CHECK_THAT (transport.getPosition().inSeconds(), Catch::Matchers::WithinAbs (0.0, 1.0e-6));

    p->selectAdjacentPattern (1);
    CHECK (p->getCurrentPattern() == second);
    p->selectAdjacentPattern (1); // wraps
    CHECK (p->getCurrentPattern() == first);
    p->selectAdjacentPattern (-1);
    CHECK (p->getCurrentPattern() == second);
}

TEST_CASE ("Notes written past the end lengthen the pattern", "[pattern]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);

    p->beginUndoStep();
    p->editPatternNotes (track, [] (te::MidiList& notes, juce::UndoManager& um)
    {
        notes.addNote (64, te::BeatPosition::fromBeats (9.5), te::BeatDuration::fromBeats (1.0), 90, 0, &um);
    });

    CHECK (p->getLoopBars() == 3); // ends in the third bar of 4/4
    REQUIRE (p->getPatternClip (track) != nullptr);
    CHECK (p->getPatternClip (track)->getSequence().getNotes().size() == 1);

    p->undo();
    CHECK (p->getLoopBars() == 1);
    CHECK (p->getPatternClip (track) == nullptr);
}

TEST_CASE ("Patterns and the current pattern are saved", "[pattern][file]")
{
    test::TempFolder temp;
    const auto file = temp.folder.getChildFile ("Patterns.tune");
    int second = 0;

    {
        auto p = Project::createNew (test::engine());
        auto& track = addSynthChannel (*p);
        p->setStep (track, 2, true);
        second = p->addPattern();
        p->renamePattern (second, "Hats");
        p->setPatternBars (second, 2);
        p->setStep (track, 5, true);
        p->setStep (track, 20, true);
        REQUIRE (p->saveAs (file));
    }

    juce::String error;
    auto p = Project::load (test::engine(), file, error);
    INFO (error);
    REQUIRE (p != nullptr);
    CHECK (p->getNumPatterns() == 2);
    CHECK (p->getCurrentPattern() == second);
    CHECK (p->getPatternName (second) == "Hats");
    CHECK (p->getLoopBars() == 2);
    CHECK_FALSE (p->hasUnsavedChanges());

    auto& track = *p->getChannels().getFirst();
    CHECK (stepsOn (*p, track) == juce::Array<int> { 5, 20 });
    p->selectAdjacentPattern (1);
    CHECK (stepsOn (*p, track) == juce::Array<int> { 2 });
    CHECK_FALSE (p->hasUnsavedChanges()); // choosing a pattern isn't an edit

    // New patterns never reuse an id.
    const auto third = p->addPattern();
    CHECK (third > second);
}

TEST_CASE ("A version 1 project's single pattern becomes Pattern 1", "[pattern][file]")
{
    test::TempFolder temp;
    const auto file = temp.folder.getChildFile ("Old.tune");

    {
        auto p = Project::createNew (test::engine());
        auto& track = addSynthChannel (*p);
        p->setLoopBars (2);

        for (int s : { 0, 6, 17 })
            p->setStep (track, s, true);

        REQUIRE (p->saveAs (file));
    }

    // Rewrite it the way version 1 saved it: no pattern list, the loop length on TUNE and
    // the pattern clip marked tunePattern="1".
    auto xml = juce::parseXML (file);
    REQUIRE (xml != nullptr);
    auto* tune = xml->getChildByName ("TUNE");
    REQUIRE (tune != nullptr);
    tune->setAttribute ("version", 1);
    tune->setAttribute ("loopBars", 2);
    tune->deleteAllChildElementsWithTagName ("PATTERNS");
    REQUIRE (xml->writeTo (file));

    juce::String error;
    auto p = Project::load (test::engine(), file, error);
    INFO (error);
    REQUIRE (p != nullptr);
    REQUIRE (p->getNumPatterns() == 1);
    CHECK (p->getPatternName (p->getCurrentPattern()) == "Pattern 1");
    CHECK (p->getLoopBars() == 2);
    CHECK (stepsOn (*p, *p->getChannels().getFirst()) == juce::Array<int> { 0, 6, 17 });
}

TEST_CASE ("A recorded take overdubs or replaces the pattern's notes, quantized if asked", "[pattern][record]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);
    test::settle (*p);

    // The settings are the app's: put them back afterwards.
    const auto mode = p->getMidiRecordMode();
    const auto quantize = p->isQuantizeOnRecord();
    const auto countIn = p->getCountInBars();

    p->setCountInBars (5);
    CHECK (p->getCountInBars() == 2);

    p->beginUndoStep();
    p->setStep (track, 0, true);
    p->setStep (track, 8, true);
    p->addPlacement (p->getCurrentPattern(), 0, 0.0);
    test::settle (*p);

    // Stands in for Tracktion: what it merges into the pattern's clip while recording.
    auto play = [&] (double beat, int note)
    {
        auto* clip = p->getPatternClip (track);
        REQUIRE (clip != nullptr);
        clip->getSequence().addNote (note, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (0.5),
                                     100, 0, &p->getEdit().getUndoManager());
    };

    auto starts = [&] (te::MidiClip& clip)
    {
        juce::Array<double> s;

        for (auto* n : clip.getSequence().getNotes())
            s.add (n->getStartBeat().inBeats());

        s.sort();
        return s;
    };

    SECTION ("overdub keeps the old notes; the song copy follows")
    {
        p->setMidiRecordMode (Project::MidiRecordMode::overdub);
        p->setQuantizeOnRecord (false);
        p->beginUndoStep();
        p->beginMidiTake (track);
        play (1.1, 64);
        p->endMidiTake();
        test::settle (*p);

        CHECK (starts (*p->getPatternClip (track)) == juce::Array<double> { 0.0, 1.1, 2.0 });
        REQUIRE (p->getSongClips().size() == 1);
        CHECK (dynamic_cast<te::MidiClip*> (p->getSongClips()[0])->getSequence().getNumNotes() == 3);

        p->undo();
        test::settle (*p);
        CHECK (starts (*p->getPatternClip (track)) == juce::Array<double> { 0.0, 2.0 });
    }

    SECTION ("quantize moves the new notes' starts to steps, not the old ones")
    {
        p->setMidiRecordMode (Project::MidiRecordMode::overdub);
        p->setQuantizeOnRecord (true);
        p->beginUndoStep();
        p->beginMidiTake (track);
        play (1.1, 64);
        play (3.95, 65); // rounds to the end of the pattern: kept on the last step
        p->endMidiTake();

        CHECK (starts (*p->getPatternClip (track)) == juce::Array<double> { 0.0, 1.0, 2.0, 3.75 });
    }

    SECTION ("replace takes the old notes away, but only when something was played")
    {
        p->setMidiRecordMode (Project::MidiRecordMode::replace);
        p->setQuantizeOnRecord (false);

        p->beginUndoStep();
        p->beginMidiTake (track);
        p->endMidiTake();   // nothing played
        CHECK (starts (*p->getPatternClip (track)) == juce::Array<double> { 0.0, 2.0 });

        p->beginUndoStep();
        p->beginMidiTake (track);
        play (0.5, 67);
        p->endMidiTake();
        CHECK (starts (*p->getPatternClip (track)) == juce::Array<double> { 0.5 });
    }

    SECTION ("a channel with no clip for the pattern gets one to record into")
    {
        auto& other = addSynthChannel (*p);
        test::settle (*p);
        CHECK (p->getPatternClip (other) == nullptr);
        p->beginUndoStep();
        p->beginMidiTake (other);
        CHECK (p->getPatternClip (other) != nullptr);
        p->endMidiTake();
    }

    p->setMidiRecordMode (mode);
    p->setQuantizeOnRecord (quantize);
    p->setCountInBars (countIn);
}
