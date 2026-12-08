#include "TestHelpers.h"
#include <catch2/catch_approx.hpp>
#include "engine/Versions.h"

using namespace tune;

TEST_CASE ("Versions snapshot a project, list newest first, restore and keep the last 50", "[versions]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    Versions versions (temp.folder.getChildFile ("Versions"));

    // Nothing to list before there's a project.
    CHECK (versions.getVersions().isEmpty());
    CHECK (! versions.snapshot ("Nothing"));

    int changes = 0;
    versions.onChanged = [&] { ++changes; };
    versions.setProject (p.get());
    CHECK (versions.getFolder() == temp.folder.getChildFile ("Versions").getChildFile ("Untitled"));

    p->setBpm (100.0);
    REQUIRE (versions.snapshot ("First"));
    p->setBpm (140.0);
    REQUIRE (versions.snapshot ("Second"));

    auto list = versions.getVersions();
    REQUIRE (list.size() == 2);
    CHECK (list[0].note == "Second");
    CHECK (list[1].note == "First");
    CHECK (list[0].time >= list[1].time);
    CHECK (changes >= 2);

    // Restoring is loading the snapshot as a recovered project.
    juce::String error;
    auto restored = Project::loadRecovered (test::engine(), list[1].file, {}, error);
    REQUIRE (restored != nullptr);
    CHECK (restored->getBpm() == Catch::Approx (100.0));
    restored.reset();

    // A saved project gets a folder of its own, named after it.
    const auto song = temp.folder.getChildFile ("My Song.tune");
    REQUIRE (p->saveAs (song));
    CHECK (versions.getFolder().getFileName().startsWith ("My Song "));
    CHECK (versions.getFolder() != temp.folder.getChildFile ("Versions").getChildFile ("Untitled"));
    CHECK (versions.getVersions().isEmpty());

    // Only the last 50 are kept, oldest dropped first, their files too.
    for (int i = 0; i < Versions::maxVersions + 3; ++i)
        REQUIRE (versions.snapshot ("v" + juce::String (i)));

    list = versions.getVersions();
    CHECK (list.size() == Versions::maxVersions);
    CHECK (list.getFirst().note == "v" + juce::String (Versions::maxVersions + 2));
    CHECK (list.getLast().note == "v3");
    CHECK (versions.getFolder().getNumberOfChildFiles (juce::File::findFiles, "*.tune") == Versions::maxVersions);

    versions.setProject (nullptr);
}

TEST_CASE ("Auto-snapshots wait for a change, a few minutes and a stopped transport", "[versions]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    Versions versions (temp.folder);
    versions.setProject (p.get());

    const auto later = juce::Time::getCurrentTime() + juce::RelativeTime::minutes (Versions::autoSnapshotMinutes + 1);

    // No change yet: nothing to keep.
    CHECK (! versions.maybeAutoSnapshot (later));

    // A change, but too soon.
    p->setBpm (128.0);
    CHECK (! versions.maybeAutoSnapshot (juce::Time::getCurrentTime()));

    // A change and long enough.
    CHECK (versions.maybeAutoSnapshot (later));
    REQUIRE (versions.getVersions().size() == 1);
    CHECK (versions.getVersions()[0].note == "Auto");

    // Unchanged since: no second copy.
    CHECK (! versions.maybeAutoSnapshot (later + juce::RelativeTime::minutes (10)));

    versions.setProject (nullptr);
}
