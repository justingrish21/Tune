#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/**
    A floating window for a panel (Audio & MIDI Settings, Plugin Manager). Uses the
    system title bar, follows the theme, and remembers its size and position.
*/
class PanelWindow  : public juce::DocumentWindow
{
public:
    PanelWindow (const juce::String& title, std::unique_ptr<juce::Component> content,
                 juce::PropertiesFile& settings, const juce::String& settingsKey,
                 juce::Point<int> defaultSize);
    ~PanelWindow() override;

    /// Called when the user closes the window. The owner deletes it.
    std::function<void()> onClose;

    void closeButtonPressed() override;
    bool keyPressed (const juce::KeyPress&) override;
    void lookAndFeelChanged() override;

private:
    juce::PropertiesFile& settings;
    juce::String key;
};

} // namespace tune::ui
