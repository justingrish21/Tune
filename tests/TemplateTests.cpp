#include "TestHelpers.h"
#include <catch2/catch_approx.hpp>
#include "engine/Templates.h"

using namespace tune;

TEST_CASE ("Templates save a project under a name and start untitled copies of it", "[templates]")
{
    test::TempFolder temp;
    const auto folder = temp.folder.getChildFile ("Templates");
    CHECK (templates::list (folder).isEmpty());

    auto source = Project::createNew (test::engine());
    source->setBpm (92.0);

    auto wav = test::writeWav (temp.folder.getChildFile ("Kick.wav"), 0.5, [] (int i)
    {
        return 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 60.0 * i / test::wavRate);
    });

    juce::String error;
    auto* kick = source->addSamplerChannel (wav, error);
    REQUIRE (kick != nullptr);
    test::addNote (*kick, 60, 1.0);
    test::settle (*source);

    // A freeze file belongs to its project: the template keeps the channel live.
    REQUIRE (source->freezeChannel (*kick, error));
    REQUIRE (source->isChannelFrozen (*kick));

    CHECK (templates::save (*source, folder, "  ", error) == juce::File());
    CHECK (error.isNotEmpty());

    const auto beat = templates::save (*source, folder, "Boom Bap", error);
    REQUIRE (beat.existsAsFile());
    REQUIRE (templates::save (*source, folder, "Ambient", error).existsAsFile());
    CHECK (source->isChannelFrozen (*kick));   // writing the template doesn't touch the project

    auto names = templates::list (folder);
    REQUIRE (names.size() == 2);
    CHECK (templates::nameOf (names[0]) == "Ambient");
    CHECK (templates::nameOf (names[1]) == "Boom Bap");

    // A new project from it: untitled, not edited, same contents, its own ID.
    auto made = Project::createFromTemplate (test::engine(), beat, error);
    REQUIRE (made != nullptr);
    test::settle (*made);
    CHECK (made->getFile() == juce::File());
    CHECK (! made->hasUnsavedChanges());
    CHECK (made->getBpm() == Catch::Approx (92.0));
    REQUIRE (made->getChannels().size() == 1);
    CHECK (! made->isChannelFrozen (*made->getChannels()[0]));
    CHECK (made->getEdit().getProjectItemRef() != source->getEdit().getProjectItemRef());

    auto second = Project::createFromTemplate (test::engine(), beat, error);
    REQUIRE (second != nullptr);
    CHECK (second->getEdit().getProjectItemRef() != made->getEdit().getProjectItemRef());

    // Saving again under a name replaces that template.
    source->setBpm (120.0);
    REQUIRE (templates::save (*source, folder, "Boom Bap", error) == beat);
    CHECK (templates::list (folder).size() == 2);

    CHECK (Project::createFromTemplate (test::engine(), folder.getChildFile ("Missing.tune"), error) == nullptr);
    CHECK (error.isNotEmpty());
}

TEST_CASE ("A project with notes isn't marked as edited once it has opened", "[project]")
{
    // MidiClip re-sends "mute" when the tempo track settles after loading; that isn't an edit.
    test::TempFolder temp;
    auto source = Project::createNew (test::engine());
    auto wav = test::writeWav (temp.folder.getChildFile ("Tone.wav"), 0.5, [] (int) { return 0.1f; });
    juce::String error;
    auto* channel = source->addSamplerChannel (wav, error);
    REQUIRE (channel != nullptr);
    test::addNote (*channel, 60, 1.0);
    test::settle (*source);
    REQUIRE (source->saveAs (temp.folder.getChildFile ("Song.tune")));

    auto opened = Project::load (test::engine(), temp.folder.getChildFile ("Song.tune"), error);
    REQUIRE (opened != nullptr);
    test::settle (*opened);
    CHECK (! opened->hasUnsavedChanges());
}
