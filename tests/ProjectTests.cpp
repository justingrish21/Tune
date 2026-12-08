#include "TestHelpers.h"

using namespace tune;

TEST_CASE ("A new project is untitled, unedited and has nothing to undo", "[project]")
{
    auto p = Project::createNew (test::engine());

    CHECK (p->getName() == "Untitled");
    CHECK (p->getFile() == juce::File());
    CHECK_FALSE (p->hasUnsavedChanges());
    CHECK_FALSE (p->canUndo());
    CHECK_FALSE (p->save()); // no file yet
    CHECK (p->getChannels().isEmpty());
    CHECK (p->getMasterMeter() != nullptr);
}

TEST_CASE ("Tempo and time signature edits are undoable", "[project][undo]")
{
    auto p = Project::createNew (test::engine());

    p->beginUndoStep();
    p->setBpm (140.0);
    CHECK (p->hasUnsavedChanges());
    CHECK (p->canUndo());

    p->beginUndoStep();
    p->setTimeSignature (3, 4);

    p->undo();
    CHECK (p->getTimeSigNumerator() == 4);
    CHECK (p->getBpm() == 140.0);

    p->undo();
    CHECK (p->getBpm() == 120.0);

    p->redo();
    CHECK (p->getBpm() == 140.0);
    p->redo();
    CHECK (p->getTimeSigNumerator() == 3);
}

TEST_CASE ("One undo step covers a whole drag", "[project][undo]")
{
    auto p = Project::createNew (test::engine());

    p->beginUndoStep();
    for (double bpm = 121.0; bpm <= 130.0; bpm += 1.0)
        p->setBpm (bpm);

    p->undo();
    CHECK (p->getBpm() == 120.0);
}

TEST_CASE ("Save and load round-trips the project", "[project][file]")
{
    test::TempFolder temp;
    auto file = temp.folder.getChildFile ("Song");

    {
        auto p = Project::createNew (test::engine());
        p->setBpm (97.5);
        p->setTimeSignature (7, 8);
        p->setLoopBars (8);
        p->setMetronomeEnabled (true);
        p->setLoopEnabled (true);

        REQUIRE (p->saveAs (file));
        CHECK (p->getFile().getFileName() == "Song.tune");
        CHECK (p->getName() == "Song");
        CHECK_FALSE (p->hasUnsavedChanges());
    }

    juce::String error;
    auto loaded = Project::load (test::engine(), file.withFileExtension (".tune"), error);
    REQUIRE (loaded != nullptr);
    CHECK (error.isEmpty());
    CHECK (loaded->getBpm() == 97.5);
    CHECK (loaded->getTimeSigNumerator() == 7);
    CHECK (loaded->getTimeSigDenominator() == 8);
    CHECK (loaded->getLoopBars() == 8);
    CHECK (loaded->isMetronomeEnabled());
    CHECK (loaded->isLoopEnabled());
    CHECK_FALSE (loaded->hasUnsavedChanges());
    CHECK_FALSE (loaded->canUndo());
}

TEST_CASE ("Saving overwrites safely and clears the edited flag", "[project][file]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    REQUIRE (p->saveAs (temp.folder.getChildFile ("A.tune")));

    p->beginUndoStep();
    p->setBpm (150.0);
    CHECK (p->hasUnsavedChanges());
    REQUIRE (p->save());
    CHECK_FALSE (p->hasUnsavedChanges());

    juce::String error;
    auto loaded = Project::load (test::engine(), p->getFile(), error);
    REQUIRE (loaded != nullptr);
    CHECK (loaded->getBpm() == 150.0);
}

TEST_CASE ("Loading something that isn't a project fails with a message", "[project][file]")
{
    test::TempFolder temp;
    juce::String error;

    auto missing = Project::load (test::engine(), temp.folder.getChildFile ("nope.tune"), error);
    CHECK (missing == nullptr);
    CHECK (error.contains ("doesn't exist"));

    auto junk = temp.folder.getChildFile ("junk.tune");
    junk.replaceWithText ("not xml at all");
    error = {};
    CHECK (Project::load (test::engine(), junk, error) == nullptr);
    CHECK (error.contains ("isn't a Tune project"));
}

TEST_CASE ("Transport toggles and stop returns to the start", "[project][transport]")
{
    auto p = Project::createNew (test::engine());

    CHECK (p->isLoopEnabled()); // new projects loop their pattern
    CHECK_FALSE (p->hasUnsavedChanges());
    p->setMetronomeEnabled (true);
    CHECK (p->isMetronomeEnabled());
    p->setLoopEnabled (false);
    CHECK_FALSE (p->isLoopEnabled());

    p->getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (3.0));
    p->stop();
    CHECK (p->getPositionSeconds() == 0.0);
    CHECK_FALSE (p->isPlaying());
}

TEST_CASE ("Listeners hear about transport setting changes", "[project]")
{
    struct L : Project::Listener
    {
        int transport = 0, structure = 0;
        void projectTransportSettingsChanged() override  { ++transport; }
        void projectStructureChanged() override          { ++structure; }
    } listener;

    auto p = Project::createNew (test::engine());
    p->addListener (&listener);

    p->setBpm (100.0);
    p->setTimeSignature (6, 8);
    test::pumpMessages();
    CHECK (listener.transport >= 1);

    p->removeListener (&listener);
}
