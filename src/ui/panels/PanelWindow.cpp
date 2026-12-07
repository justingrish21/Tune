#include "PanelWindow.h"
#include "ui/design/Theme.h"

namespace tune::ui
{
PanelWindow::PanelWindow (const juce::String& title, std::unique_ptr<juce::Component> content,
                          juce::PropertiesFile& s, const juce::String& settingsKey, juce::Point<int> defaultSize)
    : juce::DocumentWindow (title, colours().window, juce::DocumentWindow::closeButton),
      settings (s), key (settingsKey)
{
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (420, 320, 4000, 4000);
    setContentOwned (content.release(), false);

    const auto saved = settings.getValue (key);

    if (saved.isEmpty() || ! restoreWindowStateFromString (saved))
        centreWithSize (defaultSize.x, defaultSize.y);

    setVisible (true);
}

PanelWindow::~PanelWindow()
{
    settings.setValue (key, getWindowStateAsString());
}

void PanelWindow::closeButtonPressed()
{
    if (onClose)
        onClose();
}

bool PanelWindow::keyPressed (const juce::KeyPress& k)
{
    if (k.isKeyCode (juce::KeyPress::escapeKey))
    {
        closeButtonPressed();
        return true;
    }

    return juce::DocumentWindow::keyPressed (k);
}

void PanelWindow::lookAndFeelChanged()
{
    juce::DocumentWindow::lookAndFeelChanged();
    setBackgroundColour (colours().window);
}

} // namespace tune::ui
