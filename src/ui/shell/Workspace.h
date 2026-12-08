#pragma once

#include "engine/TracktionIncludes.h"

namespace tune::ui
{
/**
    The middle of the main window: the editors (channel rack, piano roll, and the playlist
    from phase 4) stacked top to bottom, each shown or hidden by its command, with dividers
    to drag between them. Which are shown, and their sizes, are remembered.
*/
class Workspace  : public juce::Component
{
public:
    explicit Workspace (juce::PropertiesFile&);
    ~Workspace() override;

    /// Adds an editor; key names its settings ("tune.pane.<key>.*"). Call in display order.
    void addPane (juce::Component&, const juce::String& key, bool shownByDefault, double defaultWeight);

    bool isShown (const juce::Component&) const;
    void setShown (juce::Component&, bool);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Pane
    {
        juce::Component* component;
        juce::String key;
        bool shown;
        double weight;
    };

    class Divider;

    juce::PropertiesFile& settings;
    std::vector<Pane> panes;
    juce::OwnedArray<Divider> dividers;

    Pane* find (const juce::Component&);
    std::vector<Pane*> shownPanes();
    void save();
    void layout();
};

} // namespace tune::ui
