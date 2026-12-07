#pragma once

#include "engine/PluginCatalog.h"
#include "ui/controls/IconButton.h"
#include "ui/controls/SearchField.h"

namespace tune::ui
{
/**
    Plugin Manager: scan for plugins, turn individual plugins on or off, mark favourites,
    search, manage custom VST3 folders, and retry plugins the scanner blocked.
*/
class PluginManager  : public juce::Component,
                       private PluginCatalog::Listener,
                       private juce::TableListBoxModel,
                       private juce::Timer
{
public:
    explicit PluginManager (PluginCatalog&);
    ~PluginManager() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum class Page { plugins, folders, blocked };

    PluginCatalog& catalog;
    Page page = Page::plugins;

    juce::TextButton scanButton { "Scan for New Plugins" }, rescanButton { "Rescan All" }, cancelButton { "Stop" };
    juce::TextButton pluginsTab { "Plugins" }, foldersTab { "Folders" }, blockedTab { "Blocked" };
    SearchField search { "Search plugins" };
    double progress = 0.0;
    juce::ProgressBar progressBar { progress };
    juce::Label scanStatus;

    juce::TableListBox table;
    juce::Array<juce::PluginDescription> rows;
    int sortColumn = 3;
    bool sortForwards = true;

    juce::Component foldersPage, blockedPage;
    juce::Viewport foldersView, blockedView;
    juce::OwnedArray<juce::Component> folderItems, blockedItems;
    juce::TextButton addFolderButton { "Add Folder..." };
    std::unique_ptr<juce::FileChooser> chooser;

    void showPage (Page);
    void refreshRows();
    void rebuildFolders();
    void rebuildBlocked();
    void updateScanState();

    // PluginCatalog::Listener
    void pluginCatalogChanged() override;
    void pluginScanStateChanged() override;
    void timerCallback() override;

    // TableListBoxModel
    int getNumRows() override;
    void paintRowBackground (juce::Graphics&, int row, int w, int h, bool selected) override;
    void paintCell (juce::Graphics&, int row, int column, int w, int h, bool selected) override;
    void cellClicked (int row, int column, const juce::MouseEvent&) override;
    void toggleCell (int row, int column);
    void sortOrderChanged (int newSortColumnId, bool isForwards) override;
    juce::String getCellTooltip (int row, int column) override;
    void returnKeyPressed (int row) override;
};

} // namespace tune::ui
