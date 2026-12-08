#include "PluginManager.h"
#include "engine/BuiltInEffects.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"

namespace tune::ui
{
namespace
{
    enum Column { colEnabled = 1, colFavourite, colName, colVendor, colType, colFormat };

    /// One line in the Folders or Blocked page: a path with an optional action button.
    class PathRow  : public juce::Component
    {
    public:
        PathRow (const juce::String& p, const juce::String& note, const juce::String& actionText, std::function<void()> action)
            : path (p), detail (note)
        {
            if (action != nullptr)
            {
                button.setButtonText (actionText);
                button.onClick = std::move (action);
                addAndMakeVisible (button);
            }
        }

        void paint (juce::Graphics& g) override
        {
            const auto& c = colours();
            auto r = getLocalBounds().reduced (metrics::m, 0);

            if (button.isVisible())
                r.removeFromRight (button.getWidth() + metrics::s);

            icons::draw (g, "folder", r.removeFromLeft (16).toFloat().withSizeKeepingCentre (16.0f, 16.0f), c.textSecondary);
            r.removeFromLeft (metrics::s);

            g.setColour (c.textPrimary);
            g.setFont (fonts::regular (fonts::body));
            g.drawText (path, r.removeFromTop (getHeight() / 2 + (detail.isEmpty() ? getHeight() / 2 : 2)),
                        detail.isEmpty() ? juce::Justification::centredLeft : juce::Justification::bottomLeft, true);

            if (detail.isNotEmpty())
            {
                g.setColour (c.textSecondary);
                g.setFont (fonts::regular (fonts::caption));
                g.drawText (detail, r, juce::Justification::topLeft, true);
            }

            g.setColour (c.separator);
            g.fillRect (metrics::m, getHeight() - 1, getWidth() - 2 * metrics::m, 1);
        }

        void resized() override
        {
            button.setBounds (getLocalBounds().removeFromRight (90 + metrics::m).withTrimmedRight (metrics::m)
                                .withSizeKeepingCentre (90, metrics::controlHeight));
        }

    private:
        juce::String path, detail;
        juce::TextButton button;
    };

    juce::String typeOf (const juce::PluginDescription& d)  { return PluginCatalog::categoryOf (d); }
}

PluginManager::PluginManager (PluginCatalog& c) : catalog (c)
{
    scanButton.getProperties().set ("primary", true);
    scanButton.onClick = [this] { catalog.startScan (false); };
    rescanButton.onClick = [this] { catalog.startScan (true); };
    cancelButton.onClick = [this] { catalog.cancelScan(); };
    addAndMakeVisible (scanButton);
    addAndMakeVisible (rescanButton);
    addChildComponent (cancelButton);
    addChildComponent (progressBar);

    scanStatus.setFont (fonts::regular (fonts::caption));
    scanStatus.setColour (juce::Label::textColourId, colours().textSecondary);
    scanStatus.setMinimumHorizontalScale (1.0f);
    addAndMakeVisible (scanStatus);

    for (auto* tab : { &pluginsTab, &foldersTab, &blockedTab })
    {
        tab->setClickingTogglesState (false);
        tab->setRadioGroupId (1);
        addAndMakeVisible (tab);
    }
    pluginsTab.onClick = [this] { showPage (Page::plugins); };
    foldersTab.onClick = [this] { showPage (Page::folders); };
    blockedTab.onClick = [this] { showPage (Page::blocked); };

    search.onChange = [this] { refreshRows(); };
    addAndMakeVisible (search);

    auto& header = table.getHeader();
    using Flags = juce::TableHeaderComponent::ColumnPropertyFlags;
    header.addColumn ("On", colEnabled, 44, 44, 44, Flags::notResizableOrSortable);
    header.addColumn ({}, colFavourite, 36, 36, 36, Flags::notResizableOrSortable);
    header.addColumn ("Name", colName, 240, 120, 600, Flags::defaultFlags);
    header.addColumn ("Vendor", colVendor, 170, 80, 400, Flags::defaultFlags);
    header.addColumn ("Type", colType, 120, 70, 300, Flags::defaultFlags);
    header.addColumn ("Format", colFormat, 70, 60, 120, Flags::defaultFlags);
    header.setSortColumnId (colName, true);
    header.setStretchToFitActive (true);
    table.setHeaderHeight (28);
    table.setRowHeight (32);
    table.setModel (this);
    table.setColour (juce::ListBox::backgroundColourId, colours().surface);
    table.setOutlineThickness (0);
    addAndMakeVisible (table);

    addFolderButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Add a VST3 Plugin Folder",
                                                       juce::File::getSpecialLocation (juce::File::userHomeDirectory));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (auto f = fc.getResult(); f.isDirectory())
                                  {
                                      catalog.addCustomFolder (f);
                                      catalog.startScan (false);
                                  }
                              });
    };
    foldersPage.addAndMakeVisible (addFolderButton);
    foldersView.setViewedComponent (&foldersPage, false);
    blockedView.setViewedComponent (&blockedPage, false);
    addChildComponent (foldersView);
    addChildComponent (blockedView);

    catalog.addListener (this);
    refreshRows();
    rebuildFolders();
    rebuildBlocked();
    updateScanState();
    showPage (Page::plugins);
}

PluginManager::~PluginManager()
{
    catalog.removeListener (this);
}

//==============================================================================
void PluginManager::showPage (Page p)
{
    page = p;
    pluginsTab.setToggleState (p == Page::plugins, juce::dontSendNotification);
    foldersTab.setToggleState (p == Page::folders, juce::dontSendNotification);
    blockedTab.setToggleState (p == Page::blocked, juce::dontSendNotification);

    table.setVisible (p == Page::plugins);
    search.setVisible (p == Page::plugins);
    foldersView.setVisible (p == Page::folders);
    blockedView.setVisible (p == Page::blocked);
    resized();
}

void PluginManager::refreshRows()
{
    const auto all = catalog.getPlugins();
    const auto query = search.getText().trim();
    rows.clearQuick();

    for (auto& d : all)
        if (query.isEmpty() || d.name.containsIgnoreCase (query) || d.manufacturerName.containsIgnoreCase (query)
             || typeOf (d).containsIgnoreCase (query))
            rows.add (d);

    auto key = [this] (const juce::PluginDescription& d) -> juce::String
    {
        switch (sortColumn)
        {
            case colVendor: return d.manufacturerName + " " + d.name;
            case colType:   return typeOf (d) + " " + d.name;
            case colFormat: return PluginCatalog::formatLabelOf (d) + " " + d.name;
            default:        return d.name;
        }
    };

    std::stable_sort (rows.begin(), rows.end(), [&] (const auto& a, const auto& b)
    {
        const auto cmp = key (a).compareNatural (key (b));
        return sortForwards ? cmp < 0 : cmp > 0;
    });

    pluginsTab.setButtonText ("Plugins (" + juce::String (all.size()) + ")");
    table.updateContent();
    table.repaint();
}

void PluginManager::rebuildFolders()
{
    folderItems.clear();

    auto addHeading = [this] (const juce::String& text)
    {
        auto* l = new juce::Label ({}, text);
        folderItems.add (l);
        l->setFont (fonts::semibold (fonts::body));
        l->setColour (juce::Label::textColourId, colours().textSecondary);
        foldersPage.addAndMakeVisible (l);
    };

    addHeading ("Standard locations (always scanned)");

    for (auto& f : catalog.getDefaultFolders())
        foldersPage.addAndMakeVisible (folderItems.add (new PathRow (f, {}, {}, nullptr)));

    addHeading ("Your folders (VST3)");

    for (auto& f : catalog.getCustomFolders())
        foldersPage.addAndMakeVisible (folderItems.add (new PathRow (f, juce::File (f).isDirectory() ? juce::String() : "Folder not found",
                                                                    "Remove", [this, f] { catalog.removeCustomFolder (f); })));

    if (catalog.getCustomFolders().isEmpty())
    {
        auto* l = new juce::Label ({}, "None yet. Add a folder if you keep plugins somewhere else.");
        folderItems.add (l);
        l->setFont (fonts::regular (fonts::body));
        l->setColour (juce::Label::textColourId, colours().textSecondary);
        foldersPage.addAndMakeVisible (l);
    }

    resized();
}

void PluginManager::rebuildBlocked()
{
    blockedItems.clear();
    const auto blocked = catalog.getBlockedFiles();

    auto* intro = new juce::Label ({}, blocked.isEmpty()
        ? "No blocked plugins. If a plugin crashes or hangs while being scanned, it's listed here and skipped from then on."
        : "These plugins crashed or hung while being scanned, so Tune skips them. Retry one after updating it.");
    blockedItems.add (intro);
    intro->setFont (fonts::regular (fonts::body));
    intro->setColour (juce::Label::textColourId, colours().textSecondary);
    intro->setJustificationType (juce::Justification::topLeft);
    blockedPage.addAndMakeVisible (intro);

    for (auto& f : blocked)
        blockedPage.addAndMakeVisible (blockedItems.add (new PathRow (f, {}, "Retry", [this, f]
        {
            catalog.unblockFile (f);
            catalog.startScan (false);
        })));

    blockedTab.setButtonText (blocked.isEmpty() ? juce::String ("Blocked") : "Blocked (" + juce::String (blocked.size()) + ")");
    resized();
}

void PluginManager::updateScanState()
{
    const bool scanning = catalog.isScanning();
    scanButton.setEnabled (! scanning);
    rescanButton.setEnabled (! scanning);
    cancelButton.setVisible (scanning);
    progressBar.setVisible (scanning);
    progress = scanning ? (double) catalog.getScanProgress() : 0.0;

    if (scanning)
    {
        auto file = catalog.getFileBeingScanned();
        scanStatus.setText (file.isEmpty() ? juce::String ("Looking for plugins...")
                                           : "Scanning " + juce::File (file).getFileName(), juce::dontSendNotification);
        startTimerHz (10);
    }
    else
    {
        int count = 0;   // installed ones: the built-in effects are always there
        for (auto& d : catalog.getPlugins())
            if (! builtin::isBuiltIn (d))
                ++count;

        scanStatus.setText (count == 0 ? juce::String ("No plugins found yet. Scan to find your VST3"
                                                       #if JUCE_MAC
                                                        " and Audio Unit"
                                                       #endif
                                                        " plugins.")
                                       : juce::String (count) + (count == 1 ? " plugin" : " plugins") + " installed. Turn off any you don't want in the browser.",
                            juce::dontSendNotification);
        stopTimer();
    }

    resized();
}

void PluginManager::timerCallback()
{
    updateScanState();
}

void PluginManager::pluginCatalogChanged()
{
    refreshRows();
    rebuildFolders();
    rebuildBlocked();
}

void PluginManager::pluginScanStateChanged()
{
    updateScanState();
    rebuildBlocked();
}

//==============================================================================
void PluginManager::paint (juce::Graphics& g)
{
    g.fillAll (colours().panel);
}

void PluginManager::resized()
{
    auto r = getLocalBounds().reduced (metrics::l);

    auto top = r.removeFromTop (metrics::controlHeight);
    scanButton.setBounds (top.removeFromLeft (170));
    top.removeFromLeft (metrics::s);
    rescanButton.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (metrics::m);

    if (cancelButton.isVisible())
    {
        cancelButton.setBounds (top.removeFromRight (64));
        top.removeFromRight (metrics::s);
        progressBar.setBounds (top.removeFromRight (juce::jmin (160, top.getWidth() / 3)));
        top.removeFromRight (metrics::s);
    }

    scanStatus.setBounds (top);

    r.removeFromTop (metrics::m);
    auto tabs = r.removeFromTop (metrics::controlHeight);
    pluginsTab.setBounds (tabs.removeFromLeft (120));
    foldersTab.setBounds (tabs.removeFromLeft (90));
    blockedTab.setBounds (tabs.removeFromLeft (110));
    tabs.removeFromLeft (metrics::m);
    search.setBounds (tabs.removeFromRight (juce::jmin (240, tabs.getWidth())));

    r.removeFromTop (metrics::m);
    table.setBounds (r);
    foldersView.setBounds (r);
    blockedView.setBounds (r);

    // Folders page
    {
        const int w = juce::jmax (300, r.getWidth() - foldersView.getScrollBarThickness());
        int y = 0;

        for (auto* item : folderItems)
        {
            const bool heading = dynamic_cast<juce::Label*> (item) != nullptr && item->getProperties().isEmpty();
            const int h = dynamic_cast<PathRow*> (item) != nullptr ? 40 : 28;
            if (heading && y > 0) y += metrics::s;
            item->setBounds (0, y, w, h);
            y += h;
        }

        y += metrics::s;
        addFolderButton.setBounds (metrics::m, y, 130, metrics::controlHeight);
        foldersPage.setSize (w, y + metrics::controlHeight + metrics::m);
    }

    // Blocked page
    {
        const int w = juce::jmax (300, r.getWidth() - blockedView.getScrollBarThickness());
        int y = 0;

        for (auto* item : blockedItems)
        {
            const int h = dynamic_cast<PathRow*> (item) != nullptr ? 40 : 48;
            item->setBounds (0, y, w, h);
            y += h;
        }

        blockedPage.setSize (w, y + metrics::m);
    }
}

//==============================================================================
int PluginManager::getNumRows()     { return rows.size(); }

void PluginManager::paintRowBackground (juce::Graphics& g, int row, int w, int h, bool selected)
{
    const auto& c = colours();
    g.fillAll (selected ? c.accentSubtle : (row % 2 == 0 ? c.surface : c.surface.interpolatedWith (c.panel, 0.5f)));

    if (juce::isPositiveAndBelow (row, rows.size()) && catalog.isDisabled (PluginCatalog::idOf (rows.getReference (row))))
    {
        g.setColour (c.window.withAlpha (0.35f));
        g.fillRect (0, 0, w, h);
    }
}

void PluginManager::paintCell (juce::Graphics& g, int row, int column, int w, int h, bool)
{
    if (! juce::isPositiveAndBelow (row, rows.size()))
        return;

    const auto& c = colours();
    const auto& d = rows.getReference (row);
    const auto id = PluginCatalog::idOf (d);
    const bool disabled = catalog.isDisabled (id);
    auto r = juce::Rectangle<int> (w, h);

    switch (column)
    {
        case colEnabled:
            getLookAndFeel().drawTickBox (g, table, (float) (w - 16) * 0.5f, (float) (h - 16) * 0.5f, 16.0f, 16.0f,
                                          ! disabled, true, false, false);
            break;

        case colFavourite:
        {
            const bool fav = catalog.isFavourite (id);
            icons::draw (g, "star", r.toFloat().withSizeKeepingCentre (15.0f, 15.0f),
                         fav ? c.warning : c.textTertiary.withAlpha (0.6f));
            break;
        }

        default:
        {
            juce::String text;
            if (column == colName)          text = d.name;
            else if (column == colVendor)   text = d.manufacturerName;
            else if (column == colType)     text = typeOf (d);
            else if (column == colFormat)   text = PluginCatalog::formatLabelOf (d);

            g.setColour (disabled ? c.textTertiary : column == colName ? c.textPrimary : c.textSecondary);
            g.setFont (column == colName ? fonts::medium (fonts::body) : fonts::regular (fonts::body));
            g.drawText (text, r.reduced (metrics::s, 0), juce::Justification::centredLeft, true);
            break;
        }
    }
}

void PluginManager::cellClicked (int row, int column, const juce::MouseEvent&)
{
    toggleCell (row, column);
}

void PluginManager::toggleCell (int row, int column)
{
    if (! juce::isPositiveAndBelow (row, rows.size()))
        return;

    const auto id = PluginCatalog::idOf (rows.getReference (row));

    if (column == colEnabled)
        catalog.setDisabled (id, ! catalog.isDisabled (id));
    else if (column == colFavourite)
        catalog.setFavourite (id, ! catalog.isFavourite (id));
}

void PluginManager::returnKeyPressed (int row)
{
    toggleCell (row, colEnabled);
}

void PluginManager::sortOrderChanged (int newSortColumnId, bool isForwards)
{
    sortColumn = newSortColumnId;
    sortForwards = isForwards;
    refreshRows();
}

juce::String PluginManager::getCellTooltip (int row, int column)
{
    if (! juce::isPositiveAndBelow (row, rows.size()))
        return {};

    const auto& d = rows.getReference (row);

    if (column == colEnabled)       return catalog.isDisabled (PluginCatalog::idOf (d)) ? "Turned off: hidden from the browser" : "Turn off to hide it from the browser";
    if (column == colFavourite)     return "Favourite";
    return d.fileOrIdentifier;
}

} // namespace tune::ui
