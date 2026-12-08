#include "EffectChains.h"
#include "BuiltInEffects.h"
#include "TuneEngine.h"

namespace tune::chains
{
namespace
{
    const juce::Identifier chainTag ("EFFECTCHAIN"), shownName ("tuneChainName");
}

juce::File getFolder (TuneEngine& engine)
{
    return engine.getSettingsFolder().getChildFile ("Effect Chains");
}

juce::Array<juce::File> list (const juce::File& folder)
{
    auto files = folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileExtension);

    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
    return files;
}

juce::File save (Project& project, te::PluginList& effectList, const juce::File& folder, const juce::String& name, juce::String& error)
{
    const auto legalName = juce::File::createLegalFileName (name.trim());

    if (legalName.isEmpty())
    {
        error = "The chain needs a name.";
        return {};
    }

    const auto effects = project.getEffects (effectList);

    if (effects.isEmpty())
    {
        error = "There are no effects to save.";
        return {};
    }

    juce::ValueTree chain (chainTag);

    for (auto* effect : effects)
    {
        effect->flushPluginStateToValueTree();
        auto copy = effect->state.createCopy();
        copy.setProperty (shownName, builtin::nameOf (*effect), nullptr);
        chain.appendChild (copy, nullptr);
    }

    const auto file = folder.getChildFile (legalName + fileExtension);
    auto xml = chain.createXml();

    if (xml == nullptr || ! folder.createDirectory() || ! xml->writeTo (file))
    {
        error = "\"" + file.getFullPathName() + "\" couldn't be written.";
        return {};
    }

    return file;
}

juce::Array<juce::ValueTree> read (const juce::File& file)
{
    juce::Array<juce::ValueTree> result;
    auto chain = juce::ValueTree::fromXml (file.loadFileAsString());

    if (! chain.hasType (chainTag))
        return result;

    for (auto effect : chain)
        if (effect.hasType (te::IDs::PLUGIN))
        {
            auto copy = effect.createCopy();
            copy.removeProperty (shownName, nullptr);
            result.add (copy);
        }

    return result;
}

juce::StringArray describe (const juce::File& file)
{
    juce::StringArray names;
    auto chain = juce::ValueTree::fromXml (file.loadFileAsString());

    for (auto effect : chain)
        if (effect.hasType (te::IDs::PLUGIN))
            names.add (effect[shownName].toString().isNotEmpty() ? effect[shownName].toString()
                                                                 : effect[te::IDs::name].toString());

    return names;
}

} // namespace tune::chains
