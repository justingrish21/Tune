#pragma once

#include "PluginBrowser.h"
#include "SampleBrowser.h"
#include "ui/controls/SegmentedControl.h"

namespace tune::ui
{
/**
    The browser on the left: Plugins and Samples, switched by the segmented control in its header.
    The tab last shown is remembered.
*/
class BrowserPanel  : public juce::Component
{
public:
    BrowserPanel (Session&, AppActions&);

    enum class Tab { plugins, samples };
    void showTab (Tab);
    Tab getTab() const                  { return tab; }

    void focusPluginSearch()            { showTab (Tab::plugins); plugins.focusSearch(); }
    void focusSampleSearch()            { showTab (Tab::samples); samples.focusSearch(); }
    void addSampleFolder()              { showTab (Tab::samples); samples.chooseFolderToAdd(); }
    PluginBrowser& getPluginBrowser()   { return plugins; }

    /// Where Escape in a search box sends keyboard focus.
    std::function<void()> onFinishedSearching;

    void resized() override;

private:
    juce::PropertiesFile& settings;
    PluginBrowser plugins;
    SampleBrowser samples;
    SegmentedControl tabs { { "Samples", "Plugins" } };
    Tab tab = Tab::plugins;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BrowserPanel)
};

} // namespace tune::ui
