#include "TestHelpers.h"
#include "engine/Music.h"

using namespace tune;
using Catch::Matchers::WithinAbs;

static double loopEndSeconds (Project& p)
{
    return p.getEdit().getTransport().getLoopRange().getEnd().inSeconds();
}

TEST_CASE ("New projects start at 120 BPM in 4/4 with a one-bar pattern loop", "[timing]")
{
    auto p = Project::createNew (test::engine());

    CHECK (p->getBpm() == 120.0);
    CHECK (p->getTimeSigNumerator() == 4);
    CHECK (p->getTimeSigDenominator() == 4);
    CHECK (p->getLoopBars() == Project::defaultPatternBars);
    CHECK (Project::defaultPatternBars == 1);
    CHECK_THAT (loopEndSeconds (*p), WithinAbs (2.0, 1.0e-6));
}

TEST_CASE ("Loop length follows tempo and time signature", "[timing]")
{
    auto p = Project::createNew (test::engine());

    for (auto [bpm, num, den] : { std::tuple { 120.0, 4, 4 }, { 90.0, 4, 4 }, { 140.0, 3, 4 }, { 75.0, 7, 4 } })
    {
        p->setBpm (bpm);
        p->setTimeSignature (num, den);
        p->setLoopBars (2);

        CAPTURE (bpm, num, den);
        CHECK_THAT (loopEndSeconds (*p), WithinAbs (2.0 * music::secondsPerBar (bpm, num, den), 1.0e-6));
    }
}

TEST_CASE ("Loop range is recomputed when the tempo changes through undo", "[timing][undo]")
{
    auto p = Project::createNew (test::engine());
    p->setLoopBars (4);

    p->beginUndoStep();
    p->setBpm (60.0);
    test::pumpMessages();
    CHECK_THAT (loopEndSeconds (*p), WithinAbs (16.0, 1.0e-6));

    p->undo();
    test::pumpMessages();
    CHECK (p->getBpm() == 120.0);
    CHECK_THAT (loopEndSeconds (*p), WithinAbs (8.0, 1.0e-6));
}

TEST_CASE ("Beat to time conversion across a tempo change", "[timing]")
{
    auto p = Project::createNew (test::engine());
    auto& tempo = p->getEdit().tempoSequence;

    // 120 BPM for the first two bars (8 beats = 4 s), then 60 BPM.
    tempo.insertTempo (te::BeatPosition::fromBeats (8.0), 60.0, 0.0f);

    CHECK_THAT (tempo.toTime (te::BeatPosition::fromBeats (4.0)).inSeconds(), WithinAbs (2.0, 1.0e-6));
    CHECK_THAT (tempo.toTime (te::BeatPosition::fromBeats (8.0)).inSeconds(), WithinAbs (4.0, 1.0e-6));
    CHECK_THAT (tempo.toTime (te::BeatPosition::fromBeats (12.0)).inSeconds(), WithinAbs (8.0, 1.0e-6));
    CHECK_THAT (tempo.toBeats (te::TimePosition::fromSeconds (6.0)).inBeats(), WithinAbs (10.0, 1.0e-6));
}

TEST_CASE ("Play position reads as bar and beat", "[timing]")
{
    auto p = Project::createNew (test::engine());
    p->getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (5.0));

    auto [bar, beat] = p->getBarAndBeat();
    CHECK (bar == 2);
    CHECK_THAT (beat, WithinAbs (2.0, 1.0e-6));
    CHECK (music::formatBarsBeatsTicks (bar, beat) == "3:3:00");
}

TEST_CASE ("Tempo and time signature are kept in range", "[timing]")
{
    auto p = Project::createNew (test::engine());

    p->setBpm (5.0);
    CHECK (p->getBpm() == te::TempoSetting::minBPM);
    p->setBpm (1000.0);
    CHECK (p->getBpm() == te::TempoSetting::maxBPM);

    p->setTimeSignature (0, 3);
    CHECK (p->getTimeSigNumerator() == 1);
    CHECK (p->getTimeSigDenominator() == 4);
}
