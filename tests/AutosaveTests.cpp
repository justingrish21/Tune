#include "TestHelpers.h"
#include "engine/Autosave.h"

using namespace tune;

TEST_CASE ("Unsaved work is autosaved and offered back after a crash", "[autosave]")
{
    test::TempFolder temp;
    auto projectFile = temp.folder.getChildFile ("Song.tune");

    {
        auto p = Project::createNew (test::engine());
        REQUIRE (p->saveAs (projectFile));

        Autosave autosave (temp.folder.getChildFile ("Autosave"));
        autosave.setProject (p.get());

        p->beginUndoStep();
        p->setBpm (133.0);
        autosave.saveNowAndWait();

        CHECK (autosave.getAutosaveFile().existsAsFile());

        // Simulate a crash: the Autosave goes away without endSessionCleanly().
    }

    auto recovery = Autosave::findRecovery (temp.folder.getChildFile ("Autosave"));
    REQUIRE (recovery.has_value());
    CHECK (recovery->originalFile == projectFile);
    CHECK (recovery->autosaveFile.existsAsFile());

    juce::String error;
    auto restored = Project::loadRecovered (test::engine(), recovery->autosaveFile, recovery->originalFile, error);
    REQUIRE (restored != nullptr);
    CHECK (restored->getBpm() == 133.0);
    CHECK (restored->getFile() == projectFile);
    CHECK (restored->hasUnsavedChanges());

    // The saved file itself still has the old tempo until the user saves.
    auto onDisk = Project::load (test::engine(), projectFile, error);
    REQUIRE (onDisk != nullptr);
    CHECK (onDisk->getBpm() == 120.0);

    Autosave::discardRecovery (temp.folder.getChildFile ("Autosave"));
    CHECK_FALSE (Autosave::findRecovery (temp.folder.getChildFile ("Autosave")).has_value());
}

TEST_CASE ("A clean quit leaves nothing to recover", "[autosave]")
{
    test::TempFolder temp;
    auto folder = temp.folder.getChildFile ("Autosave");

    auto p = Project::createNew (test::engine());
    Autosave autosave (folder);
    autosave.setProject (p.get());

    p->beginUndoStep();
    p->setBpm (99.0);
    autosave.saveNowAndWait();

    autosave.endSessionCleanly();
    CHECK_FALSE (Autosave::findRecovery (folder).has_value());
    CHECK_FALSE (autosave.getAutosaveFile().existsAsFile());
}

TEST_CASE ("Nothing is autosaved when nothing changed", "[autosave]")
{
    test::TempFolder temp;
    auto folder = temp.folder.getChildFile ("Autosave");

    auto p = Project::createNew (test::engine());
    Autosave autosave (folder);
    autosave.setProject (p.get());
    autosave.saveNowAndWait();

    CHECK_FALSE (autosave.getAutosaveFile().existsAsFile());

    // A crash with no unsaved work is detected but offers nothing, and cleans up after itself.
    CHECK_FALSE (Autosave::findRecovery (folder).has_value());
    CHECK_FALSE (folder.getChildFile ("Session.json").existsAsFile());
}

TEST_CASE ("Recovering an untitled project keeps it untitled", "[autosave]")
{
    test::TempFolder temp;
    auto folder = temp.folder.getChildFile ("Autosave");

    {
        auto p = Project::createNew (test::engine());
        Autosave autosave (folder);
        autosave.setProject (p.get());
        p->beginUndoStep();
        p->setTimeSignature (5, 4);
        autosave.saveNowAndWait();
    }

    auto recovery = Autosave::findRecovery (folder);
    REQUIRE (recovery.has_value());
    CHECK (recovery->originalFile == juce::File());

    juce::String error;
    auto restored = Project::loadRecovered (test::engine(), recovery->autosaveFile, recovery->originalFile, error);
    REQUIRE (restored != nullptr);
    CHECK (restored->getName() == "Untitled");
    CHECK (restored->getTimeSigNumerator() == 5);
    CHECK (restored->hasUnsavedChanges());
}
