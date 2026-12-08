#include "Workspace.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
namespace
{
    constexpr int dividerSize = 6;
    constexpr int minPaneHeight = 90;
}

//==============================================================================
/** The bar between two panes: drag it to share their height differently. */
class Workspace::Divider  : public juce::Component
{
public:
    explicit Divider (Workspace& w) : owner (w)
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setRepaintsOnMouseActivity (true);
    }

    Pane* above = nullptr;
    Pane* below = nullptr;

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        g.fillAll (c.window);
        g.setColour (isMouseOverOrDragging() ? c.accent.withAlpha (0.7f) : c.separator);
        g.fillRect (0, getHeight() / 2, getWidth(), 1);
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (above == nullptr || below == nullptr)
            return;

        startAbove = above->component->getHeight();
        startBelow = below->component->getHeight();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (above == nullptr || below == nullptr || startAbove + startBelow <= 0)
            return;

        const auto total = startAbove + startBelow;
        const auto newAbove = juce::jlimit (juce::jmin (minPaneHeight, total / 2), juce::jmax (total / 2, total - minPaneHeight),
                                            startAbove + e.getDistanceFromDragStartY());
        const auto weights = above->weight + below->weight;
        above->weight = weights * newAbove / total;
        below->weight = weights - above->weight;
        owner.layout();
    }

    void mouseUp (const juce::MouseEvent&) override  { owner.save(); }

private:
    Workspace& owner;
    int startAbove = 0, startBelow = 0;
};

//==============================================================================
Workspace::Workspace (juce::PropertiesFile& s) : settings (s)
{
    setOpaque (true);
}

Workspace::~Workspace() = default;

void Workspace::addPane (juce::Component& c, const juce::String& key, bool shownByDefault, double defaultWeight)
{
    panes.push_back ({ &c, key,
                       settings.getBoolValue ("tune.pane." + key + ".shown", shownByDefault),
                       juce::jlimit (0.05, 20.0, settings.getDoubleValue ("tune.pane." + key + ".weight", defaultWeight)) });
    addChildComponent (c);
    layout();
}

Workspace::Pane* Workspace::find (const juce::Component& c)
{
    for (auto& p : panes)
        if (p.component == &c)
            return &p;

    return nullptr;
}

bool Workspace::isShown (const juce::Component& c) const
{
    for (auto& p : panes)
        if (p.component == &c)
            return p.shown;

    return false;
}

void Workspace::setShown (juce::Component& c, bool shown)
{
    if (auto* p = find (c); p != nullptr && p->shown != shown)
    {
        p->shown = shown;
        save();
        layout();
        repaint();
    }
}

std::vector<Workspace::Pane*> Workspace::shownPanes()
{
    std::vector<Pane*> result;

    for (auto& p : panes)
        if (p.shown)
            result.push_back (&p);

    return result;
}

void Workspace::save()
{
    for (auto& p : panes)
    {
        settings.setValue ("tune.pane." + p.key + ".shown", p.shown);
        settings.setValue ("tune.pane." + p.key + ".weight", p.weight);
    }
}

void Workspace::resized()
{
    layout();
}

void Workspace::layout()
{
    auto shown = shownPanes();

    while (dividers.size() < (int) shown.size() - 1)
        addAndMakeVisible (dividers.add (new Divider (*this)));

    while (dividers.size() > juce::jmax (0, (int) shown.size() - 1))
        dividers.removeLast();

    for (auto& p : panes)
        p.component->setVisible (p.shown);

    if (shown.empty())
        return;

    auto r = getLocalBounds();
    const auto available = juce::jmax (0, r.getHeight() - dividerSize * ((int) shown.size() - 1));
    double totalWeight = 0.0;

    for (auto* p : shown)
        totalWeight += p->weight;

    for (size_t i = 0; i < shown.size(); ++i)
    {
        const bool last = i + 1 == shown.size();
        const auto h = last ? r.getHeight() : juce::roundToInt (available * shown[i]->weight / totalWeight);
        shown[i]->component->setBounds (r.removeFromTop (h));

        if (! last)
        {
            auto* d = dividers[(int) i];
            d->above = shown[i];
            d->below = shown[i + 1];
            d->setBounds (r.removeFromTop (dividerSize));
        }
    }
}

void Workspace::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.window);

    if (shownPanes().empty())
    {
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText ("Show the channel rack (F6) or the piano roll (F7) from the View menu.",
                          getLocalBounds().reduced (metrics::xl), juce::Justification::centred, 2);
    }
}

} // namespace tune::ui
