#pragma once

#include "TracktionIncludes.h"

/** The effects that come with Tune: Tracktion's EQ, compressor, reverb and filter, and
    Tune's own limiter and delay. They are listed with the installed plugins (PluginCatalog::getPlugins),
    under Tune's names, and have Apple-style windows (ui::EffectEditor). */
namespace tune::builtin
{
    /// Descriptions of the built-in effects, in the order they're offered.
    juce::Array<juce::PluginDescription> getEffects();

    bool isBuiltIn (const juce::PluginDescription&);
    /// True for a plugin made from one of the built-in effects.
    bool isBuiltIn (const te::Plugin&);

    /// The name Tune shows for a plugin: built-ins by Tune's names ("Channel EQ"), others by their own.
    juce::String nameOf (te::Plugin&);
    juce::String vendorOf (te::Plugin&);

    /// The track a sidechained effect (the compressor) listens to instead of its input, or null.
    te::AudioTrack* getSidechainSource (te::Plugin&);
    /// Sets (or, with null, clears) the sidechain source and turns the compressor's sidechain
    /// trigger on or off with it. Undoable.
    void setSidechainSource (te::Plugin&, te::AudioTrack* sourceOrNull);
}
