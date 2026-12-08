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

    // The Samples/Plugins switch sits in the header the two browsers leave free (added last, so on top).
    tabs.setTooltip ("Samples (Ctrl+Alt+F to search) or plugins (Ctrl+F)");
    tabs.onSelect = [this] (int i) { showTab (i == 0 ? Tab::samples : Tab::plugins); };
    addAndMakeVisible (tabs);

    showTab (settings.getValue (tabKey) == "samples" ? Tab::samples : Tab::plugins);
}

void BrowserPanel::showTab (Tab t)
{
    tab = t;
    plugins.setVisible (t == Tab::plugins);
    samples.setVisible (t == Tab::samples);
    tabs.setSelected (t == Tab::samples ? 0 : 1);
    settings.setValue (tabKey, t == Tab::samples ? "samples" : "plugins");
}

void BrowserPanel::resized()
{
    plugins.setBounds (getLocalBounds());
    samples.setBounds (getLocalBounds());

    const int w = tabs.getIdealWidth (28);
    tabs.setBounds (getLocalBounds().removeFromTop (44).reduced (metrics::m, 0).removeFromLeft (w).withSizeKeepingCentre (w, 28));
}

} // namespace tune::ui
