#include "TestHelpers.h"
#include <catch2/catch_approx.hpp>
#include "engine/EffectChains.h"
#include "engine/BuiltInEffects.h"

using namespace tune;

namespace
{
    juce::PluginDescription builtInNamed (const juce::String& name)
    {
        const auto effects = builtin::getEffects();
        const auto* found = std::find_if (effects.begin(), effects.end(), [&] (auto& d) { return d.name == name; });
        REQUIRE (found != effects.end());
        return *found;
    }
}

TEST_CASE ("Effect chains save an effect list and add it to any other, settings included", "[chains]")
{
    test::TempFolder temp;
    const auto folder = temp.folder.getChildFile ("Effect Chains");
    auto p = Project::createNew (test::engine());

    juce::String error;
    auto* source = p->addInsert (error);
    auto* target = p->addInsert (error);
    REQUIRE (source != nullptr);
    REQUIRE (target != nullptr);
    test::settle (*p);

    // Nothing to save from an empty list.
    CHECK (chains::save (*p, source->pluginList, folder, "Empty", error) == juce::File());
    CHECK (error.isNotEmpty());

    auto* eq = p->addEffect (*source, builtInNamed ("Channel EQ"), error);
    auto* reverb = p->addEffect (*source, builtInNamed ("Reverb"), error);
    REQUIRE (eq != nullptr);
    REQUIRE (reverb != nullptr);

    auto param = reverb->getAutomatableParameter (0);
    REQUIRE (param != nullptr);
    param->setParameter (0.83f, juce::sendNotificationSync);
    test::settle (*p);

    const auto vocal = chains::save (*p, source->pluginList, folder, "Vocal Space", error);
    REQUIRE (vocal.existsAsFile());
    CHECK (vocal.getFileName() == "Vocal Space.tunechain");
    CHECK (chains::describe (vocal) == juce::StringArray { "Channel EQ", "Reverb" });
    REQUIRE (chains::list (folder).size() == 1);

    CHECK (chains::fileFromDragDescription (chains::chainDragDescription (vocal)) == vocal);
    CHECK (chains::fileFromDragDescription ("sample:C:/x.wav") == juce::File());

    // Applied to another insert: the same effects, in order, with the saved settings, new IDs.
    REQUIRE (p->applyEffectChain (target->pluginList, vocal, error) == 2);
    test::settle (*p);
    auto added = p->getEffects (*target);
    REQUIRE (added.size() == 2);
    CHECK (builtin::nameOf (*added[0]) == "Channel EQ");
    CHECK (builtin::nameOf (*added[1]) == "Reverb");
    CHECK (added[1]->getAutomatableParameter (0)->getCurrentValue() == Catch::Approx (0.83f).margin (0.001));
    CHECK (added[0]->itemID != eq->itemID);
    CHECK (added[1]->itemID != reverb->itemID);
    CHECK (p->getEffects (*source).size() == 2);   // the source is untouched

    // And to the master, twice: each copy is its own.
    auto& master = p->getEdit().getMasterPluginList();
    REQUIRE (p->applyEffectChain (master, vocal, error) == 2);
    test::settle (*p);
    REQUIRE (p->applyEffectChain (master, vocal, error) == 2);
    test::settle (*p);
    auto onMaster = p->getEffects (master);
    REQUIRE (onMaster.size() == 4);
    CHECK (onMaster[0]->itemID != onMaster[2]->itemID);

    // One undo takes a whole chain away.
    p->undo();
    test::settle (*p);
    CHECK (p->getEffects (master).size() == 2);

    // A chain that doesn't fit adds nothing.
    for (int i = p->getEffects (*target).size(); i < Project::maxEffectSlots - 1; ++i)
        REQUIRE (p->addEffect (*target, builtInNamed ("Filter"), error) != nullptr);

    test::settle (*p);
    CHECK (p->applyEffectChain (target->pluginList, vocal, error) == 0);
    CHECK (error.contains ("room for 1"));
    CHECK (p->getEffects (*target).size() == Project::maxEffectSlots - 1);

    // A damaged file is refused.
    const auto junk = folder.getChildFile ("Junk.tunechain");
    REQUIRE (junk.replaceWithText ("not a chain"));
    CHECK (p->applyEffectChain (master, junk, error) == 0);
    CHECK (error.isNotEmpty());
}

TEST_CASE ("The master holds as many effects as a mixer track", "[chains][mixer]")
{
    // Tracktion's default limit was 4 master plugins (3 effects after the meter).
    auto p = Project::createNew (test::engine());
    auto& master = p->getEdit().getMasterPluginList();
    juce::String error;

    for (int i = 0; i < Project::maxEffectSlots; ++i)
        REQUIRE (p->addEffect (master, builtInNamed ("Filter"), error) != nullptr);

    CHECK (p->getEffects (master).size() == Project::maxEffectSlots);
    CHECK (p->addEffect (master, builtInNamed ("Filter"), error) == nullptr);
    CHECK (error.contains (juce::String (Project::maxEffectSlots)));
}
