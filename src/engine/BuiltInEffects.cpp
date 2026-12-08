#include "BuiltInEffects.h"
#include "LimiterPlugin.h"
#include "StereoDelayPlugin.h"

namespace tune::builtin
{
namespace
{
    struct Effect
    {
        const char* type;       // Tracktion's xmlTypeName
        const char* name;
        const char* category;   // VST3-style, for the browser's categories
    };

    const Effect effects[] =
    {
        { te::EqualiserPlugin::xmlTypeName,  "Channel EQ", "Fx|EQ" },
        { te::CompressorPlugin::xmlTypeName, "Compressor", "Fx|Dynamics" },
        { LimiterPlugin::xmlTypeName,        "Limiter",    "Fx|Dynamics" },
        { te::ReverbPlugin::xmlTypeName,     "Reverb",     "Fx|Reverb" },
        { StereoDelayPlugin::xmlTypeName,    "Delay",      "Fx|Delay" },
        { te::LowPassPlugin::xmlTypeName,    "Filter",     "Fx|Filter" },
    };

    const Effect* find (const juce::String& type)
    {
        for (auto& e : effects)
            if (type == e.type)
                return &e;

        return nullptr;
    }
}

juce::Array<juce::PluginDescription> getEffects()
{
    juce::Array<juce::PluginDescription> result;

    for (auto& e : effects)
    {
        juce::PluginDescription d;
        d.name = e.name;
        d.descriptiveName = e.name;
        d.pluginFormatName = te::PluginManager::builtInPluginFormatName;
        d.category = e.category;
        d.manufacturerName = "Tune";
        d.fileOrIdentifier = e.type;
        d.uniqueId = (int) juce::String (e.type).hashCode();
        d.isInstrument = false;
        d.numInputChannels = d.numOutputChannels = 2;
        result.add (d);
    }

    return result;
}

bool isBuiltIn (const juce::PluginDescription& d)
{
    return te::PluginManager::isBuiltInPlugin (d) && find (d.fileOrIdentifier) != nullptr;
}

bool isBuiltIn (const te::Plugin& p)
{
    return find (const_cast<te::Plugin&> (p).getPluginType()) != nullptr;
}

juce::String nameOf (te::Plugin& p)
{
    if (auto* e = find (p.getPluginType()))
        return e->name;

    return p.getName();
}

juce::String vendorOf (te::Plugin& p)
{
    return isBuiltIn (p) ? juce::String ("Tune") : p.getVendor();
}

te::AudioTrack* getSidechainSource (te::Plugin& p)
{
    const auto id = p.getSidechainSourceID();
    return id.isValid() ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (p.edit, id)) : nullptr;
}

void setSidechainSource (te::Plugin& p, te::AudioTrack* source)
{
    if (! p.canSidechain() || source == p.getOwnerTrack())
        return;

    p.setSidechainSourceID (source != nullptr ? source->itemID : te::EditItemID());

    // Wire the sidechain input to the plugin's trigger input the first time.
    if (source != nullptr && p.getNumWires() == 0)
        p.guessSidechainRouting();

    if (auto* comp = dynamic_cast<te::CompressorPlugin*> (&p))
        comp->useSidechainTrigger = source != nullptr;
}

} // namespace tune::builtin
