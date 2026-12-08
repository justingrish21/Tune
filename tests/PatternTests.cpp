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
}

TEST_CASE ("The pattern has a sixteenth-note step grid as long as the loop", "[pattern]")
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
        test::pumpMessages();
        NotesListener listener;
        p->addListener (&listener);

        p->beginUndoStep();
        p->setStep (track, 8, true);

        for (int i = 0; i < 40 && listener.notes == 0; ++i)
            test::pumpMessages (25);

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

TEST_CASE ("Pattern clips follow the loop length, tempo and time signature", "[pattern]")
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
