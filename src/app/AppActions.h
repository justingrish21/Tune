#pragma once

#include "engine/TracktionIncludes.h"

namespace tune
{
/**
    Actions the panels ask the main window to carry out, so each one is implemented once
    (with its undo step, wait cursor and error reporting) however it was triggered.
*/
struct AppActions
{
    virtual ~AppActions() = default;

    /// New channel playing this instrument.
    virtual void addInstrument (const juce::PluginDescription&) = 0;
    /// Appends an effect to the selected channel.
    virtual void addEffect (const juce::PluginDescription&) = 0;
    /// New channel playing an audio file in Tune's sampler.
    virtual void addSamplerChannel (const juce::File&) = 0;
    /// Makes a channel play an audio file (see Project::setChannelSample).
    virtual void setChannelSample (te::EditItemID channel, const juce::File&) = 0;

    /// Menus of installed instruments / effects, shown under the given component.
    virtual void showAddInstrumentMenu (juce::Component* target) = 0;
    virtual void showAddEffectMenu (juce::Component* target) = 0;

    virtual void showPluginManager() = 0;
    virtual void startRenamingSelectedChannel() = 0;
    /// Shows the piano roll (for the selected channel) and gives it the keyboard.
    virtual void showPianoRoll() = 0;
    /// Shows the channel rack (for the current pattern) and gives it the keyboard.
    virtual void showChannelRack() = 0;

    /// A short message in the status bar.
    virtual void flash (const juce::String&) = 0;

    /// Adds an effect chain preset (EffectChains.h) to an effect list: target, or with null
    /// the selected one (the selected mixer track's, else the channel's), as addEffect.
    virtual void applyEffectChain (const juce::File& chainFile, te::PluginList* target = nullptr) = 0;
    /// The saved effect chain presets, by name.
    virtual juce::Array<juce::File> getEffectChains() = 0;

    /// Whether auto-freeze (not the user) froze this channel.
    virtual bool isAutoFrozen (const te::AudioTrack&) const   { return false; }

    /// Runs one of the commands in CommandIDs.h, as its menu item or shortcut would.
    virtual void runCommand (int commandID) = 0;
};

} // namespace tune
