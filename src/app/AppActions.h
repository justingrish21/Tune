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

    /// Menus of installed instruments / effects, shown under the given component.
    virtual void showAddInstrumentMenu (juce::Component* target) = 0;
    virtual void showAddEffectMenu (juce::Component* target) = 0;

    virtual void showPluginManager() = 0;
    virtual void startRenamingSelectedChannel() = 0;
    /// Shows the piano roll (for the selected channel) and gives it the keyboard.
    virtual void showPianoRoll() = 0;

    /// A short message in the status bar.
    virtual void flash (const juce::String&) = 0;
};

} // namespace tune
