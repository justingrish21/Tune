#include "CommandPalette.h"
#include "app/FuzzyMatch.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/PanelChrome.h"

namespace tune::ui
{
namespace
{
    constexpr int panelWidth = 580, rowHeight = 36, maxRows = 10, maxResults = 80;
}

CommandPalette::CommandPalette (std::vector<Item> items, juce::StringArray r)
    : all (std::move (items)), recent (std::move (r))
{
    setInterceptsMouseClicks (true, true);
    setWantsKeyboardFocus (false);

    search.onChange = [this] { filter(); };
    search.onEscape = [this] { if (onDismiss) onDismiss(); };
    search.onNavigationKey = [this] (const juce::KeyPress& key)
    {
        const auto rows = getNumRows();
        const auto selected = list.getSelectedRow();

        if (key == juce::KeyPress::downKey && rows > 0)
            list.selectRow (juce::jmin (rows - 1, selected + 1));
        else if (key == juce::KeyPress::upKey && rows > 0)
            list.selectRow (juce::jmax (0, selected - 1));
        else if (key == juce::KeyPress::returnKey)
            choose (selected);
        else
            return false;

        return true;
    };

    list.setModel (this);
    list.setRowHeight (rowHeight);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    list.setWantsKeyboardFocus (false);

    addAndMakeVisible (search);
    addAndMakeVisible (list);
    filter();
}

const CommandPalette::Item* CommandPalette::getResult (int i) const
{
    return juce::isPositiveAndBelow (i, (int) shown.size()) ? shown[(size_t) i] : nullptr;
}

void CommandPalette::setQuery (const juce::String& q)
{
    search.setText (q);
    filter();
}

void CommandPalette::filter()
{
    const auto query = search.getText().trim();
    extra = (searchMore != nullptr && query.length() >= 2) ? searchMore (query) : std::vector<Item>();

    struct Scored { const Item* item; int score; };
    std::vector<Scored> scored;

    auto recency = [this] (const Item& item)
    {
        const auto i = recent.indexOf (item.key);
        return i < 0 ? 0 : 60 - juce::jmin (i, 30) * 2;  // the most recent first, fading
    };

    for (auto* pool : { &all, &extra })
        for (auto& item : *pool)
        {
            if (query.isEmpty())
            {
                // Nothing typed: recent items, then the commands.
                if (recent.contains (item.key))
                    scored.push_back ({ &item, 1000 + recency (item) });
                else if (item.kind == "Command")
                    scored.push_back ({ &item, 0 });

                continue;
            }

            const auto s = juce::jmax (fuzzy::score (query, item.title),
                                       fuzzy::score (query, item.kind + " " + item.title) - 20);

            if (s >= 0)
                scored.push_back ({ &item, s + recency (item) });
        }

    std::stable_sort (scored.begin(), scored.end(), [] (const Scored& a, const Scored& b)
    {
        if (a.score != b.score)
            return a.score > b.score;

        return a.item->title.compareNatural (b.item->title) < 0;
    });

    shown.clear();

    for (auto& s : scored)
        if ((int) shown.size() < maxResults)
            shown.push_back (s.item);

    list.updateContent();
    list.selectRow (shown.empty() ? -1 : 0);
    list.repaint();
    resized();
    repaint();
}

void CommandPalette::choose (int row)
{
    if (auto* item = getResult (row))
    {
        const auto chosen = *item; // the palette may be deleted by the action

        if (onChosen)
            onChosen (chosen);
    }
}

void CommandPalette::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    auto* item = getResult (row);

    if (item == nullptr)
        return;

    const auto& c = colours();
    auto r = juce::Rectangle<int> (0, 0, width, height).reduced (metrics::s, 2);

    if (selected)
    {
        g.setColour (c.accentSubtle);
        g.fillRoundedRectangle (r.toFloat(), metrics::radius);
    }

    r.reduce (metrics::m, 0);

    // Right side: the kind, then the shortcut or detail in mono.
    g.setFont (fonts::mono (fonts::caption));
    const auto detailWidth = item->detail.isEmpty() ? 0 : juce::jmin (200, (int) juce::GlyphArrangement::getStringWidth (fonts::mono (fonts::caption), item->detail) + 4);
    g.setColour (c.textSecondary);
    g.drawText (item->detail, r.removeFromRight (detailWidth), juce::Justification::centredRight, true);

    g.setFont (fonts::regular (fonts::caption));
    auto kind = r.removeFromRight (100);
    g.drawText (item->kind, kind.withTrimmedRight (metrics::m), juce::Justification::centredRight, true);

    g.setColour (c.textPrimary);
    g.setFont (fonts::regular (fonts::body));
    g.drawText (item->title, r, juce::Justification::centredLeft, true);
}

void CommandPalette::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    choose (row);
}

void CommandPalette::paint (juce::Graphics& g)
{
    const auto& c = colours();
    chrome::drawPanelShadow (g, panel);
    g.setColour (c.panel);
    g.fillRoundedRectangle (panel.toFloat(), metrics::panelRadius);
    g.setColour (c.panelBorder);
    g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), metrics::panelRadius, 1.0f);

    if (shown.empty())
    {
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawText ("Nothing matches.", list.getBounds(), juce::Justification::centred, false);
    }
}

void CommandPalette::resized()
{
    const auto rows = juce::jlimit (1, maxRows, (int) shown.size());
    const auto height = metrics::m + metrics::controlHeight + metrics::s + rows * rowHeight + metrics::s;
    const auto width = juce::jmin (panelWidth, getWidth() - 2 * metrics::xl);
    panel = juce::Rectangle<int> ((getWidth() - width) / 2, juce::jmin (90, getHeight() / 8), width, height);

    auto r = panel.reduced (metrics::m);
    search.setBounds (r.removeFromTop (metrics::controlHeight));
    r.removeFromTop (metrics::s);
    list.setBounds (r.withTrimmedLeft (-metrics::s).withTrimmedRight (-metrics::s));
}

void CommandPalette::mouseDown (const juce::MouseEvent& e)
{
    if (! panel.contains (e.getPosition()) && onDismiss)
        onDismiss();
}

} // namespace tune::ui
