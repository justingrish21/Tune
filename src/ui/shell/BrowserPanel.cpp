#include "BrowserPanel.h"
#include "ui/design/Theme.h"

namespace tune::ui
{
static constexpr const char* tabKey = "tune.browser.tab";

BrowserPanel::BrowserPanel (Session& s, AppActions& a)
    : settings (s.engine().getSettings()),
      plugins (s.engine().getPluginCatalog(), a),
      samples (s, a)
{
    plugins.setTitleShown (false);
    plugins.onFinishedSearching = [this] { if (onFinishedSearching) onFinishedSearching(); };
    samples.onFinishedSearching = [this] { if (onFinishedSearching) onFinishedSearching(); };
    addChildComponent (plugins);
    addChildComponent (samples);

    // The tabs sit in the header the two browsers leave free (they're added last, so on top).
    pluginsTab.setConnectedEdges (juce::Button::ConnectedOnRight);
    samplesTab.setConnectedEdges (juce::Button::ConnectedOnLeft);
    pluginsTab.setTooltip ("Plugins (Ctrl+F to search)");
    samplesTab.setTooltip ("Samples (Ctrl+Alt+F to search)");

    for (auto* t : { &pluginsTab, &samplesTab })
    {
        t->setWantsKeyboardFocus (false);
        addAndMakeVisible (t);
    }

    pluginsTab.onClick = [this] { showTab (Tab::plugins); };
    samplesTab.onClick = [this] { showTab (Tab::samples); };

    showTab (settings.getValue (tabKey) == "samples" ? Tab::samples : Tab::plugins);
}

void BrowserPanel::showTab (Tab t)
{
    tab = t;
    plugins.setVisible (t == Tab::plugins);
    samples.setVisible (t == Tab::samples);
    pluginsTab.setToggleState (t == Tab::plugins, juce::dontSendNotification);
    samplesTab.setToggleState (t == Tab::samples, juce::dontSendNotification);
    settings.setValue (tabKey, t == Tab::samples ? "samples" : "plugins");
}

void BrowserPanel::resized()
{
    plugins.setBounds (getLocalBounds());
    samples.setBounds (getLocalBounds());

    auto tabs = getLocalBounds().removeFromTop (44).reduced (metrics::m, 0).removeFromLeft (164).withSizeKeepingCentre (164, 26);
    pluginsTab.setBounds (tabs.removeFromLeft (tabs.getWidth() / 2));
    samplesTab.setBounds (tabs);
}

} // namespace tune::ui
