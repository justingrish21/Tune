#include "PluginBrowser.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"
#include "engine/EffectChains.h"

namespace tune::ui
{
static constexpr int itemRowHeight = 40;

juce::PopupMenu makePluginMenu (PluginCatalog& catalog, bool instruments,
                                std::function<void (const juce::PluginDescription&)> onChosen,
                                std::function<void()> openPluginManager)
{
    juce::PopupMenu menu;
    juce::Array<juce::PluginDescription> matching, favourites;

    for (auto& d : catalog.getPlugins())
    {
        if (d.isInstrument != instruments || catalog.isDisabled (PluginCatalog::idOf (d)))
            continue;

        matching.add (d);
        if (catalog.isFavourite (PluginCatalog::idOf (d)))
            favourites.add (d);
    }

    auto addItem = [&] (juce::PopupMenu& m, const juce::PluginDescription& d)
    {
        m.addItem (d.name + "  (" + d.manufacturerName + ")", [onChosen, d] { onChosen (d); });
    };

    if (matching.isEmpty())
    {
        menu.addItem (instruments ? "No instruments found" : "No effects found", false, false, nullptr);
        menu.addSeparator();
        menu.addItem ("Open Plugin Manager...", openPluginManager);
        return menu;
    }

    if (! favourites.isEmpty())
    {
        menu.addSectionHeader ("Favourites");
        for (auto& d : favourites)
            addItem (menu, d);
        menu.addSeparator();
    }

    if (instruments)
    {
        for (auto& d : matching)
            addItem (menu, d);
    }
    else
    {
        // Effects by category, each as a submenu.
        std::map<juce::String, juce::PopupMenu> byCategory;

        for (auto& d : matching)
            addItem (byCategory[PluginCatalog::categoryOf (d)], d);

        for (auto& [category, sub] : byCategory)
            menu.addSubMenu (category, sub);
    }

    return menu;
}

//==============================================================================
PluginBrowser::PluginBrowser (PluginCatalog& c, AppActions& a) : catalog (c), actions (a)
{
    setOpaque (true);

    search.onChange = [this] { rebuild(); };
    search.onEscape = [this] { if (onFinishedSearching) onFinishedSearching(); };
    search.onNavigationKey = [this] (const juce::KeyPress& key)
    {
        const auto current = list.getSelectedRow();

        if (key.isKeyCode (juce::KeyPress::returnKey))
        {
            activate (current >= 0 ? current : nextItemRow (-1, 1));
            return true;
        }

        const auto next = nextItemRow (current, key.isKeyCode (juce::KeyPress::downKey) ? 1 : -1);
        if (next >= 0)
        {
            list.selectRow (next);
            list.scrollToEnsureRowIsOnscreen (next);
        }
        return true;
    };
    addAndMakeVisible (search);

    favouritesTab.setOnColour (colours().warning);
    addAndMakeVisible (favouritesTab);

    for (auto* tab : { &allTab, &instrumentsTab, &effectsTab })
    {
        tab->setWantsKeyboardFocus (false);
        addAndMakeVisible (tab);
    }
    allTab.onClick          = [this] { setFilter (Filter::all); };
    instrumentsTab.onClick  = [this] { setFilter (Filter::instruments); };
    effectsTab.onClick      = [this] { setFilter (Filter::effects); };
    favouritesTab.onClick   = [this] { setFilter (Filter::favourites); };

    manageButton.onClick = [this] { actions.showPluginManager(); };
    addAndMakeVisible (manageButton);

    list.setModel (this);
    list.setRowHeight (itemRowHeight);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setOutlineThickness (0);
    addAndMakeVisible (list);

    scanButton.getProperties().set ("primary", true);
    scanButton.onClick = [this] { catalog.startScan (false); };
    foldersButton.onClick = [this] { actions.showPluginManager(); };
    addChildComponent (scanButton);
    addChildComponent (foldersButton);

    catalog.addListener (this);
    setFilter (Filter::all);
}

PluginBrowser::~PluginBrowser()
{
    catalog.removeListener (this);
}

void PluginBrowser::focusSearch()
{
    search.focus();
}

void PluginBrowser::setFilter (Filter f)
{
    filter = f;
    allTab.setToggleState (f == Filter::all, juce::dontSendNotification);
    instrumentsTab.setToggleState (f == Filter::instruments, juce::dontSendNotification);
    effectsTab.setToggleState (f == Filter::effects, juce::dontSendNotification);
    favouritesTab.setToggleState (f == Filter::favourites, juce::dontSendNotification);
    rebuild();
}

void PluginBrowser::rebuild()
{
    const auto selectedID = juce::isPositiveAndBelow (list.getSelectedRow(), (int) entries.size())
                              ? entries[(size_t) list.getSelectedRow()].key() : juce::String();
    const auto query = search.getText().trim();
    const auto all = catalog.getPlugins();

    juce::Array<juce::PluginDescription> instruments;
    std::map<juce::String, juce::Array<juce::PluginDescription>> effects;
    int enabledCount = 0;

    for (auto& d : all)
    {
        const auto id = PluginCatalog::idOf (d);

        if (catalog.isDisabled (id))
            continue;

        ++enabledCount;

        if (filter == Filter::instruments && ! d.isInstrument)      continue;
        if (filter == Filter::effects && d.isInstrument)            continue;
        if (filter == Filter::favourites && ! catalog.isFavourite (id)) continue;

        if (query.isNotEmpty() && ! (d.name.containsIgnoreCase (query) || d.manufacturerName.containsIgnoreCase (query)
                                     || PluginCatalog::categoryOf (d).containsIgnoreCase (query)))
            continue;

        if (d.isInstrument)
            instruments.add (d);
        else
            effects[PluginCatalog::categoryOf (d)].add (d);
    }

    entries.clear();

    if (! instruments.isEmpty())
    {
        entries.push_back ({ true, "Instruments", {} });
        for (auto& d : instruments)
            entries.push_back ({ false, d.name, d });
    }

    for (auto& [category, list_] : effects)
    {
        entries.push_back ({ true, category, {} });
        for (auto& d : list_)
            entries.push_back ({ false, d.name, d });
    }

    // Effect chain presets (saved from a mixer track) after the effects.
    if (filter == Filter::all || filter == Filter::effects)
    {
        bool headerAdded = false;

        for (auto& file : actions.getEffectChains())
        {
            const auto name = chains::nameOf (file);
            const auto detail = chains::describe (file).joinIntoString (juce::String::fromUTF8 ("  \xe2\x86\x92  "));

            if (query.isNotEmpty() && ! name.containsIgnoreCase (query) && ! detail.containsIgnoreCase (query))
                continue;

            if (! std::exchange (headerAdded, true))
                entries.push_back ({ true, "Effect Chains", {} });

            Entry e { false, name, {} };
            e.chain = file;
            e.detail = detail;
            entries.push_back (e);
        }
    }

    // What to say when the list is empty, and which buttons help.
    const bool scanning = catalog.isScanning();
    const bool noPluginsAtAll = all.isEmpty();

    if (! entries.empty())                  emptyMessage.clear();
    else if (scanning)                      emptyMessage = "Scanning for plugins...";
    else if (noPluginsAtAll)                emptyMessage = "No plugins found yet.\nScan to find the VST3 plugins installed on this computer.";
    else if (enabledCount == 0)             emptyMessage = "Every plugin is turned off.\nTurn some on in the Plugin Manager.";
    else if (query.isNotEmpty())            emptyMessage = "No plugins match \"" + query + "\".";
    else if (filter == Filter::favourites)  emptyMessage = "No favourites yet.\nClick the star next to a plugin to add it here.";
    else if (filter == Filter::instruments) emptyMessage = "No instrument plugins found.";
    else                                    emptyMessage = "No effect plugins found.";

    scanButton.setVisible (entries.empty() && noPluginsAtAll && ! scanning);
    foldersButton.setVisible (entries.empty() && ! scanning && (noPluginsAtAll || enabledCount == 0));

    list.updateContent();

    // Keep the same plugin selected if it's still listed.
    int reselect = -1;
    for (size_t i = 0; i < entries.size(); ++i)
        if (! entries[i].isHeader && entries[i].key() == selectedID)
            reselect = (int) i;

    if (reselect >= 0)  list.selectRow (reselect, true, true);
    else                list.deselectAllRows();

    list.repaint();
    resized();
    repaint();
}

int PluginBrowser::nextItemRow (int from, int direction) const
{
    for (int i = from + direction; i >= 0 && i < (int) entries.size(); i += direction)
        if (! entries[(size_t) i].isHeader)
            return i;

    return -1;
}

void PluginBrowser::activate (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) entries.size()) || entries[(size_t) row].isHeader)
        return;

    if (entries[(size_t) row].isChain())
    {
        actions.applyEffectChain (entries[(size_t) row].chain);
        return;
    }

    const auto desc = entries[(size_t) row].desc;

    if (desc.isInstrument)
        actions.addInstrument (desc);
    else
        actions.addEffect (desc);
}

//==============================================================================
void PluginBrowser::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);

    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    if (titleShown)
        g.drawText ("Plugins", getLocalBounds().reduced (metrics::l, 0).removeFromTop (44), juce::Justification::centredLeft, false);

    if (entries.empty() && emptyMessage.isNotEmpty())
    {
        auto area = list.getBounds().reduced (metrics::l).removeFromTop (90);
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText (emptyMessage, area, juce::Justification::centredTop, 4);
    }
}

void PluginBrowser::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (44).reduced (metrics::m, 0);
    manageButton.setBounds (header.removeFromRight (28).withSizeKeepingCentre (28, 28));

    r.reduce (metrics::m, 0);
    search.setBounds (r.removeFromTop (30));
    r.removeFromTop (metrics::s);

    auto tabs = r.removeFromTop (24);
    const int starW = 34;
    const int each = (tabs.getWidth() - starW - 3 * 4) / 3;
    allTab.setBounds (tabs.removeFromLeft (each));            tabs.removeFromLeft (4);
    instrumentsTab.setBounds (tabs.removeFromLeft (each));    tabs.removeFromLeft (4);
    effectsTab.setBounds (tabs.removeFromLeft (each));        tabs.removeFromLeft (4);
    favouritesTab.setBounds (tabs);

    r.removeFromTop (metrics::s);
    list.setBounds (r.withLeft (0).withRight (getWidth()));

    auto buttons = list.getBounds().reduced (metrics::l).withTrimmedTop (96);
    const int bw = juce::jmin (180, buttons.getWidth());
    scanButton.setBounds (buttons.removeFromTop (metrics::controlHeight).withSizeKeepingCentre (bw, metrics::controlHeight));
    buttons.removeFromTop (metrics::s);
    foldersButton.setBounds (buttons.removeFromTop (metrics::controlHeight).withSizeKeepingCentre (bw, metrics::controlHeight));
}

//==============================================================================
int PluginBrowser::getNumRows()     { return (int) entries.size(); }

void PluginBrowser::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) entries.size()))
        return;

    const auto& c = colours();
    const auto& e = entries[(size_t) row];
    auto r = juce::Rectangle<int> (w, h).reduced (metrics::s, 0);

    if (e.isHeader)
    {
        g.setColour (c.textSecondary);
        g.setFont (fonts::semibold (fonts::caption));
        g.drawText (e.title.toUpperCase(), r.reduced (metrics::s, 0).withTrimmedTop (h / 3), juce::Justification::centredLeft, true);
        return;
    }

    if (selected)
    {
        const bool focused = list.hasKeyboardFocus (true) || search.hasKeyboardFocus (true);
        g.setColour (c.accentSubtle.withMultipliedAlpha (focused ? 1.4f : 1.0f));
        g.fillRoundedRectangle (r.toFloat().reduced (0.0f, 1.0f), metrics::radius);
    }

    const auto primary = c.textPrimary;
    const auto secondary = c.textSecondary;

    if (e.isChain())
    {
        r.removeFromLeft (metrics::s);
        icons::draw (g, "layers", r.removeFromLeft (16).toFloat().withSizeKeepingCentre (15.0f, 15.0f), c.accent);
        r.removeFromLeft (metrics::s);
        r.removeFromRight (metrics::s);

        g.setColour (primary);
        g.setFont (fonts::medium (fonts::body));
        g.drawText (e.title, r.withTrimmedBottom (h / 2 - 2), juce::Justification::bottomLeft, true);

        g.setColour (secondary);
        g.setFont (fonts::regular (fonts::caption));
        g.drawText (e.detail, r.withTrimmedTop (h / 2 + 1), juce::Justification::topLeft, true);
        return;
    }

    const auto id = PluginCatalog::idOf (e.desc);
    const bool fav = catalog.isFavourite (id);

    auto starArea = r.removeFromRight (28).toFloat();
    if (fav)
        icons::draw (g, "star", starArea.withSizeKeepingCentre (14.0f, 14.0f), c.warning);
    else if (list.getRowContainingPosition (list.getMouseXYRelative().x, list.getMouseXYRelative().y) == row)
        icons::draw (g, "star", starArea.withSizeKeepingCentre (14.0f, 14.0f), secondary.withAlpha (0.5f));

    r.removeFromLeft (metrics::s);
    icons::draw (g, e.desc.isInstrument ? "piano" : "audio-waveform",
                 r.removeFromLeft (16).toFloat().withSizeKeepingCentre (15.0f, 15.0f), secondary);
    r.removeFromLeft (metrics::s);

    g.setColour (primary);
    g.setFont (fonts::medium (fonts::body));
    g.drawText (e.desc.name, r.withTrimmedBottom (h / 2 - 2), juce::Justification::bottomLeft, true);

    g.setColour (secondary);
    g.setFont (fonts::regular (fonts::caption));
    g.drawText (e.desc.manufacturerName + juce::String::fromUTF8 ("  \xc2\xb7  ") + PluginCatalog::formatLabelOf (e.desc),
                r.withTrimmedTop (h / 2 + 1), juce::Justification::topLeft, true);
}

void PluginBrowser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) entries.size()) || entries[(size_t) row].isHeader)
        return;

    if (entries[(size_t) row].isChain())
    {
        if (e.mods.isPopupMenu())
        {
            const auto file = entries[(size_t) row].chain;
            juce::PopupMenu m;
            m.addItem ("Add to Selected Mixer Track", [this, row] { activate (row); });
            m.addItem ("Show in Folder", [file] { file.revealToUser(); });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
        }

        return;
    }

    const auto id = PluginCatalog::idOf (entries[(size_t) row].desc);

    if (e.x > list.getVisibleRowWidth() - 36)
    {
        catalog.setFavourite (id, ! catalog.isFavourite (id));
        return;
    }

    if (e.mods.isPopupMenu())
    {
        const auto desc = entries[(size_t) row].desc;
        juce::PopupMenu m;
        m.addItem (desc.isInstrument ? "Add as New Channel" : "Add to Selected Channel", [this, row] { activate (row); });
        m.addItem (catalog.isFavourite (id) ? "Remove from Favourites" : "Add to Favourites",
                   [this, id] { catalog.setFavourite (id, ! catalog.isFavourite (id)); });
        m.addSeparator();
        m.addItem ("Turn Off (hide from browser)", [this, id] { catalog.setDisabled (id, true); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition()); // closes if this goes away
    }
}

void PluginBrowser::listBoxItemDoubleClicked (int row, const juce::MouseEvent& e)
{
    const bool chain = juce::isPositiveAndBelow (row, (int) entries.size()) && entries[(size_t) row].isChain();

    if (chain || e.x <= list.getVisibleRowWidth() - 36)
        activate (row);
}

juce::var PluginBrowser::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    // Chains drag onto mixer strips; plugins aren't dragged.
    if (rows.size() == 1 && juce::isPositiveAndBelow (rows[0], (int) entries.size()) && entries[(size_t) rows[0]].isChain())
        return chains::chainDragDescription (entries[(size_t) rows[0]].chain);

    return {};
}

void PluginBrowser::returnKeyPressed (int row)
{
    activate (row);
}

void PluginBrowser::selectedRowsChanged (int lastRowSelected)
{
    // Headers can't be selected: skip over them in the direction of travel.
    if (juce::isPositiveAndBelow (lastRowSelected, (int) entries.size()) && entries[(size_t) lastRowSelected].isHeader)
    {
        auto next = nextItemRow (lastRowSelected, 1);
        if (next < 0)
            next = nextItemRow (lastRowSelected, -1);

        if (next >= 0)  list.selectRow (next);
        else            list.deselectAllRows();
    }
}

juce::String PluginBrowser::getTooltipForRow (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) entries.size()) || entries[(size_t) row].isHeader)
        return {};

    if (entries[(size_t) row].isChain())
        return "Double-click to add these effects to the selected mixer track, or drag onto a mixer strip";

    return entries[(size_t) row].desc.isInstrument ? "Double-click to add as a new channel"
                                                   : "Double-click to add to the selected channel";
}

} // namespace tune::ui
