#pragma once

#include "ui/controls/SearchField.h"

namespace tune::ui
{
/**
    The command palette (Cmd+K): one search over commands, plugins, samples, channels,
    patterns and inserts. Matching is fuzzy (app/FuzzyMatch.h); what was used recently comes
    first, and with nothing typed the recent items lead the list. Each row shows what it is
    and, for a command, its shortcut. Up/Down move, Return runs, Escape or a click outside
    closes.

    It covers its parent (a see-through layer that catches the outside click) with a panel
    near the top. The owner fills it with items and runs the chosen one.
*/
class CommandPalette  : public juce::Component,
                        private juce::ListBoxModel
{
public:
    struct Item
    {
        juce::String kind;       // "Command", "Instrument", "Effect", "Sample", "Channel"...
        juce::String title;
        juce::String detail;     // a shortcut, a folder, a format
        juce::String key;        // stable id for the recent list ("cmd:12", "plugin:...")
        std::function<void()> run;
    };

    /// items: searched on every keystroke. recent: item keys, most recent first.
    CommandPalette (std::vector<Item> items, juce::StringArray recent);

    /// Items that depend on the query (samples: searched in the sample index), asked for
    /// whenever the query has at least two letters.
    std::function<std::vector<Item> (const juce::String& query)> searchMore;

    std::function<void (const Item&)> onChosen;
    std::function<void()> onDismiss;

    void focus()                         { search.focus(); }
    int getNumResults() const            { return (int) shown.size(); }
    const Item* getResult (int i) const;
    void setQuery (const juce::String&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    SearchField search { "Search commands, plugins, samples, channels..." };
    juce::ListBox list;
    std::vector<Item> all, extra;
    std::vector<const Item*> shown;
    juce::StringArray recent;
    juce::Rectangle<int> panel;

    void filter();
    void choose (int row);

    int getNumRows() override            { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override    { choose (row); }

    JUCE_DECLARE_NON_COPYABLE (CommandPalette)
};

} // namespace tune::ui
