#pragma once

#include "engine/TracktionIncludes.h"

namespace tune::ui
{
/**
    Supplies Tracktion with windows for plugin editors. Tracktion owns each window (through
    the plugin's PluginWindowState), remembers where it was, and saves that in the project.
    Opening and closing go through Plugin::showWindowExplicitly / closeWindowExplicitly.
*/
class TuneUIBehaviour  : public te::UIBehaviour
{
public:
    std::unique_ptr<juce::Component> createPluginWindow (te::PluginWindowState&) override;
    void recreatePluginWindowContentAsync (te::Plugin&) override;

    void showWarningAlert (const juce::String& title, const juce::String& message) override;
    void showInfoMessage (const juce::String&) override {}
    void showWarningMessage (const juce::String&) override {}

    /// Opens (or brings to front) the editor window of a plugin. Returns false if it has none.
    static bool showEditor (te::Plugin&);
    static bool hasEditor (te::Plugin&);
    static bool isEditorOpen (te::Plugin&);
    static void closeEditor (te::Plugin&);

    /// The title plugin windows show: "Channel — Plugin".
    static juce::String windowTitleFor (te::Plugin&);

    /// True for the top-level windows that hold plugin editors.
    static bool isPluginWindow (const juce::Component&);

    /// Keys that reach a plugin window without being used (the plugin passed them on) go
    /// here, so Tune's shortcuts (Space, Ctrl+S, ...) still work while a plugin is in front.
    std::function<bool (const juce::KeyPress&)> onUnusedKey;

    /// Called when a plugin window stops being the active window (keys released after that
    /// never reach Tune, so held typing-keyboard notes must be let go).
    std::function<void()> onWindowDeactivated;
};

} // namespace tune::ui
