#include "TestHelpers.h"

using namespace tune;

// The channel rack's v0.8 features: fill steps, reordering, groups, routing, colours.

namespace
{
    te::AudioTrack& addChannel (Project& p, const juce::String& name)
    {
        juce::String error;
        auto* t = p.addInstrumentChannel (test::builtIn<te::FourOscPlugin> (true), error);
        INFO (error);
        REQUIRE (t != nullptr);
        p.renameChannel (*t, name);
        return *t;
    }

    juce::StringArray channelNames (Project& p)
    {
        juce::StringArray names;
        for (auto* t : p.getChannels())
            names.add (t->getName());
        return names;
    }

    juce::String stepsOf (Project& p, te::AudioTrack& t)
    {
        juce::String s;
        for (int i = 0; i < p.getPatternSteps(); ++i)
            s << (p.isStepOn (t, i) ? "x" : ".");
        return s;
    }
}

TEST_CASE ("Fill each N steps replaces the channel's notes in the pattern, one undo step", "[rack][undo]")
{
    auto p = Project::createNew (test::engine());
    auto& kick = addChannel (*p, "Kick");
    test::settle (*p);
    REQUIRE (p->getPatternSteps() == 16);

    p->beginUndoStep();
    p->setStep (kick, 1, true);
    test::settle (*p);

    p->beginUndoStep();
    p->fillSteps (kick, 4);
    test::settle (*p);
    CHECK (stepsOf (*p, kick) == "x...x...x...x...");

    p->beginUndoStep();
    p->fillSteps (kick, 2);
    test::settle (*p);
    CHECK (stepsOf (*p, kick) == "x.x.x.x.x.x.x.x.");

    p->beginUndoStep();
    p->fillSteps (kick, 8);
    test::settle (*p);
    CHECK (stepsOf (*p, kick) == "x.......x.......");

    p->beginUndoStep();
    p->fillSteps (kick, 0);   // clear
    test::settle (*p);
    CHECK (stepsOf (*p, kick) == "................");

    p->undo();
    test::settle (*p);
    CHECK (stepsOf (*p, kick) == "x.......x.......");
    p->undo();
    p->undo();
    p->undo();
    test::settle (*p);
    CHECK (stepsOf (*p, kick) == ".x..............");
}

TEST_CASE ("Channels move up and down the rack, undoably", "[rack][undo]")
{
    auto p = Project::createNew (test::engine());
    auto& a = addChannel (*p, "A");
    auto& b = addChannel (*p, "B");
    auto& c = addChannel (*p, "C");
    auto& d = addChannel (*p, "D");
    test::settle (*p);
    REQUIRE (channelNames (*p).joinIntoString ("") == "ABCD");

    p->beginUndoStep();
    CHECK (p->moveChannels ({ &c }, -1));
    test::settle (*p);
    CHECK (channelNames (*p).joinIntoString ("") == "ACBD");

    // A block moves together; one at the edge stays.
    p->beginUndoStep();
    CHECK (p->moveChannels ({ &a, &c }, 1));
    test::settle (*p);
    CHECK (channelNames (*p).joinIntoString ("") == "BACD");

    CHECK_FALSE (p->moveChannels ({ &b }, -1));

    p->beginUndoStep();
    p->moveChannelsTo ({ &b, &d }, 1);   // before A (index 1), the first channel there that stays
    test::settle (*p);
    CHECK (channelNames (*p).joinIntoString ("") == "BDAC");

    p->beginUndoStep();
    p->moveChannelsTo ({ &b }, 4);       // to the end
    test::settle (*p);
    CHECK (channelNames (*p).joinIntoString ("") == "DACB");

    p->undo();
    test::settle (*p);
    CHECK (channelNames (*p).joinIntoString ("") == "BDAC");
    p->undo();
    p->undo();
    p->undo();
    test::settle (*p);
    CHECK (channelNames (*p).joinIntoString ("") == "ABCD");
    p->redo();
    test::settle (*p);
    CHECK (channelNames (*p).joinIntoString ("") == "ACBD");
    juce::ignoreUnused (d);
}

TEST_CASE ("Channel groups filter the rack and are saved with the project", "[rack][undo]")
{
    test::TempFolder temp;
    const auto file = temp.folder.getChildFile ("Groups.tune");

    {
        auto p = Project::createNew (test::engine());
        auto& kick = addChannel (*p, "Kick");
        auto& snare = addChannel (*p, "Snare");
        auto& lead = addChannel (*p, "Lead");
        test::settle (*p);

        p->beginUndoStep();
        const auto drums = p->addChannelGroup ("Drums");
        p->setChannelGroup (kick, drums);
        p->setChannelGroup (snare, drums);
        test::settle (*p);

        p->beginUndoStep();
        const auto melody = p->addChannelGroup ({});
        p->setChannelGroup (lead, melody);
        test::settle (*p);

        CHECK (p->getChannelGroups() == juce::Array<int> { drums, melody });
        CHECK (p->getChannelGroupName (melody) == "Group 2");
        p->beginUndoStep();
        p->renameChannelGroup (melody, "Melody");
        test::settle (*p);
        CHECK (p->getChannelGroupName (melody) == "Melody");

        CHECK (p->getShownChannelGroup() == 0);
        CHECK (p->isShownInRack (lead));

        const auto changes = p->getChangeCounter();
        p->setShownChannelGroup (drums);
        CHECK (p->isShownInRack (kick));
        CHECK_FALSE (p->isShownInRack (lead));
        CHECK (p->getChangeCounter() == changes);   // showing a group isn't an edit

        // A channel added while a group is shown joins it.
        p->beginUndoStep();
        auto& hat = addChannel (*p, "Hat");
        test::settle (*p);
        CHECK (p->getChannelGroup (hat) == drums);

        // Undo takes the melody rename back, then the group.
        p->undo();   // the hat
        p->undo();   // the rename
        test::settle (*p);
        CHECK (p->getChannelGroupName (melody) == "Group 2");
        p->redo();
        p->redo();
        test::settle (*p);
        CHECK (p->getChannelGroupName (melody) == "Melody");

        REQUIRE (p->saveAs (file));
    }

    juce::String error;
    auto loaded = Project::load (test::engine(), file, error);
    INFO (error);
    REQUIRE (loaded != nullptr);
    test::settle (*loaded);

    const auto groups = loaded->getChannelGroups();
    REQUIRE (groups.size() == 2);
    CHECK (loaded->getChannelGroupName (groups[0]) == "Drums");
    CHECK (loaded->getChannelGroupName (groups[1]) == "Melody");
    CHECK (loaded->getShownChannelGroup() == groups[0]);

    int inDrums = 0;
    for (auto* t : loaded->getChannels())
        inDrums += loaded->getChannelGroup (*t) == groups[0] ? 1 : 0;
    CHECK (inDrums == 3);

    // Removing a group keeps its channels (in no group) and shows them all.
    loaded->beginUndoStep();
    loaded->removeChannelGroup (groups[0]);
    test::settle (*loaded);
    CHECK (loaded->getChannelGroups().size() == 1);
    CHECK (loaded->getShownChannelGroup() == 0);
    CHECK (loaded->getChannels().size() == 4);

    for (auto* t : loaded->getChannels())
        CHECK (loaded->getChannelGroup (*t) != groups[0]);

    loaded->undo();
    test::settle (*loaded);
    CHECK (loaded->getChannelGroups().size() == 2);
    CHECK (loaded->getChannelGroup (*loaded->getChannels()[0]) == groups[0]);
}

TEST_CASE ("Routing channels to their own inserts uses free inserts first, in one undo step", "[rack][mixer][undo]")
{
    auto p = Project::createNew (test::engine());
    auto& kick = addChannel (*p, "Kick");
    auto& snare = addChannel (*p, "Snare");
    auto& lead = addChannel (*p, "Lead");
    test::settle (*p);

    juce::String error;
    p->beginUndoStep();
    auto* used = p->addInsert (error);
    auto* free = p->addInsert (error);
    REQUIRE (used != nullptr);
    REQUIRE (free != nullptr);
    p->setChannelInsert (lead, used);   // lead already has an insert of its own
    test::settle (*p);

    p->setChannelColour (kick, juce::Colours::orange);
    test::settle (*p);

    p->beginUndoStep();
    CHECK (p->routeChannelsToOwnInserts (p->getChannels(), error) == 2);
    CHECK (error.isEmpty());
    test::settle (*p);

    CHECK (p->getChannelInsert (kick) == free);   // the free one first
    CHECK (free->getName() == "Kick");
    CHECK (free->getColour() == juce::Colours::orange);
    REQUIRE (p->getChannelInsert (snare) != nullptr);
    CHECK (p->getChannelInsert (snare)->getName() == "Snare");
    CHECK (p->getChannelInsert (lead) == used);
    CHECK (p->getInserts().size() == 3);

    p->undo();
    test::settle (*p);
    CHECK (p->getInserts().size() == 2);
    CHECK (p->getChannelInsert (kick) == nullptr);
    CHECK (p->getChannelInsert (snare) == nullptr);
    CHECK (free->getName() == "Insert 2");
}

TEST_CASE ("Audio tracks count as routed to their insert", "[rack][mixer]")
{
    auto p = Project::createNew (test::engine());
    juce::String error;
    auto* audio = p->addAudioTrack ("Vocals", error);
    REQUIRE (audio != nullptr);
    test::settle (*p);

    // Its own insert is not free for the next channel, and deleting the insert sends it
    // back to the master.
    p->beginUndoStep();
    CHECK (p->routeChannelsToOwnInserts ({ audio }, error) == 1);
    test::settle (*p);
    auto* insert = p->getChannelInsert (*audio);
    REQUIRE (insert != nullptr);
    CHECK (p->getChannelsRoutedTo (*insert) == juce::Array<te::AudioTrack*> { audio });

    auto& lead = addChannel (*p, "Lead");
    test::settle (*p);
    p->beginUndoStep();
    CHECK (p->routeChannelsToOwnInserts ({ &lead }, error) == 1);
    test::settle (*p);
    CHECK (p->getChannelInsert (lead) != insert);

    p->beginUndoStep();
    p->removeInsert (*insert);
    test::settle (*p);
    CHECK (p->getChannelInsert (*audio) == nullptr);
}

TEST_CASE ("Routing the selected channels goes to the insert last picked in the mixer", "[rack][mixer]")
{
    auto p = Project::createNew (test::engine());
    auto& a = addChannel (*p, "A");
    auto& b = addChannel (*p, "B");
    auto& c = addChannel (*p, "C");
    test::settle (*p);

    juce::String error;
    auto* insert = p->addInsert (error);
    REQUIRE (insert != nullptr);

    p->setSelectedChannel (&a);
    p->toggleChannelSelected (c);
    CHECK (p->getSelectedChannels() == juce::Array<te::AudioTrack*> { &a, &c });
    CHECK (p->getSelectedChannel() == &c);

    p->setSelectedMixerTrack (insert);
    CHECK (p->getSelectedChannels().size() == 2);   // picking an insert keeps the rack selection
    CHECK (p->getMixerCursor() == insert);

    p->makeSelectedChannelCurrent (a);
    CHECK (p->getMixerCursor() == insert);          // still, after the rack is clicked again

    p->selectChannelsTo (c);
    CHECK (p->getSelectedChannels() == juce::Array<te::AudioTrack*> { &a, &b, &c });

    p->setSelectedChannel (&b);
    CHECK (p->getSelectedChannels() == juce::Array<te::AudioTrack*> { &b });
}

TEST_CASE ("A channel's own insert follows the channel's colour", "[rack][mixer][undo]")
{
    auto p = Project::createNew (test::engine());
    auto& kick = addChannel (*p, "Kick");
    auto& snare = addChannel (*p, "Snare");
    test::settle (*p);

    juce::String error;
    p->beginUndoStep();
    auto* own = p->addInsert (error);
    auto* shared = p->addInsert (error);
    REQUIRE (own != nullptr);
    REQUIRE (shared != nullptr);
    own->setColour (kick.getColour());
    p->setChannelInsert (kick, own);
    p->setChannelInsert (snare, shared);
    test::settle (*p);

    p->beginUndoStep();
    p->setChannelColour (kick, juce::Colours::red);
    p->setChannelColour (snare, juce::Colours::blue);
    test::settle (*p);

    CHECK (kick.getColour() == juce::Colours::red);
    CHECK (own->getColour() == juce::Colours::red);       // its own, same colour: follows
    CHECK (snare.getColour() == juce::Colours::blue);
    CHECK (shared->getColour() != juce::Colours::blue);   // coloured differently: left alone

    p->undo();
    test::settle (*p);
    CHECK (kick.getColour() != juce::Colours::red);
    CHECK (own->getColour() == kick.getColour());
}
