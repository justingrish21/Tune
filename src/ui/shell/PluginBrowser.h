#pragma once

#include "app/AppActions.h"
#include "engine/PluginCatalog.h"
#include "ui/controls/IconButton.h"
#include "ui/controls/SearchField.h"

namespace tune::ui
{
/**
    Builds a menu of installed plugins (favourites first, effects grouped by category).
    Plugins turned off in the Plugin Manager are left out.
*/
juce::PopupMenu makePluginMenu (PluginCatalog&, bool instruments,
                                std::function<void (const juce::PluginDescription&)> onChosen,
                                std::function<void()> openPluginManager);

/**
    The browser panel: every enabled plugin, searchable and filterable. Double-click (or
    Return) an instrument to add a channel; an effect goes onto the selected channel. Effect
    chain presets are listed after the effects: double-click one for the selected mixer track,
    or drag it onto a mixer strip.
*/
class PluginBrowser  : public juce::Component,
                       private PluginCatalog::Listener,
                       private juce::ListBoxModel
{
public:
    PluginBrowser (PluginCatalog&, AppActions&);
    ~PluginBrowser() override;

    /// Puts the cursor in the search box (Ctrl+F).
    void focusSearch();
    /// Off when a BrowserPanel draws the header (its tabs replace the title).
    void setTitleShown (bool shouldShow)   { titleShown = shouldShow; repaint(); }
    /// Re-reads the effect chain presets (after one is saved).
    void refreshChains()                    { rebuild(); }
    /// Where Escape in the search box sends keyboard focus.
    std::function<void()> onFinishedSearching;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum class Filter { all, instruments, effects, favourites };

    struct Entry
    {
        bool isHeader = false;
        juce::String title;
        juce::PluginDescription desc;
        juce::File chain;           ///< an effect chain preset row (desc unused)
        juce::String detail;        ///< its effects

        bool isChain() const        { return chain != juce::File(); }
        juce::String key() const    { return isChain() ? chain.getFullPathName() : PluginCatalog::idOf (desc); }
    };

    PluginCatalog& catalog;
    AppActions& actions;
    Filter filter = Filter::all;
    bool titleShown = true;
    std::vector<Entry> entries;

    SearchField search { "Search plugins" };
    juce::TextButton allTab { "All" }, instrumentsTab { "Instruments" }, effectsTab { "Effects" };
    IconButton favouritesTab { "star", "Favourites", IconButton::Style::filled };
    IconButton manageButton { "plug", "Plugin Manager" };
    juce::ListBox list;
    juce::TextButton scanButton { "Scan for Plugins" }, foldersButton { "Plugin Manager..." };
    juce::String emptyMessage;

    void setFilter (Filter);
    void rebuild();
    void activate (int row);
    int nextItemRow (int from, int direction) const;

    void pluginCatalogChanged() override    { rebuild(); }
    void pluginScanStateChanged() override  { rebuild(); }

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override;
    void selectedRowsChanged (int lastRowSelected) override;
    juce::String getTooltipForRow (int row) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
};

} // namespace tune::ui
