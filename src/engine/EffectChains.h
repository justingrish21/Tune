#pragma once

#include "Project.h"

namespace tune::chains
{
/**
    Effect chain presets: the effects of a channel, insert or the master saved under a name
    into "<settings>/Effect Chains/<name>.tunechain" (each effect's full state, in order).
    Project::applyEffectChain adds one to any effect list. The browser lists them and drags
    them as chainDragDescription().
*/
static constexpr const char* fileExtension = ".tunechain";

/// "<settings>/Effect Chains".
juce::File getFolder (TuneEngine&);

/// The chains in a folder, by name.
juce::Array<juce::File> list (const juce::File& folder);

/// Saves the list's effects (not instruments, faders or sends) as a chain named name,
/// replacing one of that name. Returns the file, or an empty File with error filled in.
juce::File save (Project&, te::PluginList&, const juce::File& folder, const juce::String& name, juce::String& error);

/// The effects' states in a chain file, in order (empty if it can't be read).
juce::Array<juce::ValueTree> read (const juce::File&);

/// The effects' names, for showing what a chain holds.
juce::StringArray describe (const juce::File&);

inline juce::String nameOf (const juce::File& f)     { return f.getFileNameWithoutExtension(); }

/// Drag-and-drop: "chain:<path>".
inline juce::String chainDragDescription (const juce::File& f)   { return "chain:" + f.getFullPathName(); }
inline juce::File fileFromDragDescription (const juce::String& d)
{
    return d.startsWith ("chain:") ? juce::File (d.fromFirstOccurrenceOf ("chain:", false, false)) : juce::File();
}

} // namespace tune::chains
