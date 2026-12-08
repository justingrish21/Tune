#include "Workspace.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/PanelChrome.h"

namespace tune::ui
{
namespace
{
    constexpr int dividerSize = metrics::panelGap;   // the gap between floating panels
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
        // The gap between two panels; a short grip shows while the mouse is on it.
        if (isMouseOverOrDragging())
        {
            g.setColour (colours().accent.withAlpha (0.7f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().withSizeKeepingCentre (36.0f, 3.0f), 1.5f);
        }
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
/** A detached editor's window. Its content passes commands on to the main window, so
    shortcuts and menus work the same from here. */
class Workspace::EditorWindow  : public juce::DocumentWindow
{
public:
    EditorWindow (Workspace& w, Pane& p)
        : juce::DocumentWindow (p.title, colours().window, juce::DocumentWindow::allButtons),
          owner (w), pane (p)
    {
        setUsingNativeTitleBar (true);
        setResizable (true, false);
        setResizeLimits (360, 200, 10000, 10000);

        holder.target = owner.commandTarget;
        holder.addAndMakeVisible (*pane.component);
        setContentNonOwned (&holder, false);

        const auto saved = owner.settings.getValue (settingsKey());

        if (saved.isEmpty() || ! restoreWindowStateFromString (saved))
            centreWithSize (960, 520);
    }

    ~EditorWindow() override
    {
        owner.settings.setValue (settingsKey(), getWindowStateAsString());
        holder.removeChildComponent (pane.component);
        clearContentComponent();
    }

    void closeButtonPressed() override
    {
        // Deleting the window from inside its own callback isn't safe: do it next time round.
        juce::Component::SafePointer<Workspace> safeOwner (&owner);
        auto* c = pane.component;
        juce::MessageManager::callAsync ([safeOwner, c] { if (safeOwner != nullptr) safeOwner->setDetached (*c, false); });
    }

    void activeWindowStatusChanged() override
    {
        if (! isActiveWindow() && owner.onWindowDeactivated)
            owner.onWindowDeactivated();
    }

    void lookAndFeelChanged() override
    {
        juce::DocumentWindow::lookAndFeelChanged();
        setBackgroundColour (colours().window);
    }

private:
    struct Holder  : public juce::Component,
                     public juce::ApplicationCommandTarget
    {
        juce::ApplicationCommandTarget* target = nullptr;

        void resized() override
        {
            for (auto* c : getChildren())
                c->setBounds (getLocalBounds());
        }

        juce::ApplicationCommandTarget* getNextCommandTarget() override  { return target; }
        void getAllCommands (juce::Array<juce::CommandID>&) override {}
        void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override {}
        bool perform (const InvocationInfo&) override  { return false; }
    };

    Workspace& owner;
    Pane& pane;
    Holder holder;

    juce::String settingsKey() const  { return "tune.pane." + pane.key + ".window"; }
};

//==============================================================================
Workspace::Workspace (juce::PropertiesFile& s) : settings (s)
{
    setOpaque (true);
}

Workspace::~Workspace()
{
    for (auto& p : panes)
        p.window.reset();
}

void Workspace::addPane (juce::Component& c, const juce::String& key, const juce::String& title,
                         bool shownByDefault, double defaultWeight, int minHeight)
{
    auto& p = panes.emplace_back();
    p.component = &c;
    p.key = key;
    p.title = title;
    p.minHeight = minHeight;
    p.shown = settings.getBoolValue ("tune.pane." + key + ".shown", shownByDefault);
    p.weight = juce::jlimit (0.05, 20.0, settings.getDoubleValue ("tune.pane." + key + ".weight", defaultWeight));
    p.detached = settings.getBoolValue ("tune.pane." + key + ".detached", false);
    addChildComponent (c);
    p.frame = std::make_unique<PanelFrame>();
    addChildComponent (*p.frame);
    layout();
}

void Workspace::restoreDetached()
{
    for (auto& p : panes)
        if (p.detached)
            openWindow (p);

    layout();
}

void Workspace::openWindow (Pane& p)
{
    removeChildComponent (p.component);
    p.window = std::make_unique<EditorWindow> (*this, p);

    if (onWindowCreated)
        onWindowCreated (*p.window);

    p.component->setVisible (true);
    p.window->setVisible (p.shown);
}

void Workspace::closeWindow (Pane& p)
{
    p.window.reset();
    addChildComponent (p.component);
}

bool Workspace::isDetached (const juce::Component& c) const
{
    for (auto& p : panes)
        if (p.component == &c)
            return p.detached;

    return false;
}

juce::DocumentWindow* Workspace::getWindow (const juce::Component& c) const
{
    for (auto& p : panes)
        if (p.component == &c)
            return p.window.get();

    return nullptr;
}

void Workspace::setDetached (juce::Component& c, bool detach)
{
    auto* p = find (c);

    if (p == nullptr || p->detached == detach)
        return;

    p->detached = detach;
    p->shown = true;

    if (detach)
        openWindow (*p);
    else
        closeWindow (*p);

    save();
    layout();
    repaint();

    if (detach)
        p->window->toFront (true);

    c.grabKeyboardFocus();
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

        if (p->window != nullptr)
        {
            p->window->setVisible (shown);

            if (shown)
                p->window->toFront (true);
        }

        save();
        layout();
        repaint();
    }
}

std::vector<Workspace::Pane*> Workspace::shownPanes()
{
    std::vector<Pane*> result;

    for (auto& p : panes)
        if (p.shown && ! p.detached && (maximised == nullptr || p.component == maximised))
            result.push_back (&p);

    return result;
}

void Workspace::setMaximised (juce::Component* c)
{
    maximised = c;
    layout();
}

void Workspace::save()
{
    for (auto& p : panes)
    {
        settings.setValue ("tune.pane." + p.key + ".shown", p.shown);
        settings.setValue ("tune.pane." + p.key + ".weight", p.weight);
        settings.setValue ("tune.pane." + p.key + ".detached", p.detached);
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
        if (! p.detached)
            p.component->setVisible (p.shown && (maximised == nullptr || p.component == maximised));

    // Frames follow their panels once these are laid out (and hide with them).
    struct Frames
    {
        std::list<Pane>& panes;
        ~Frames()
        {
            for (auto& p : panes)
                if (p.frame != nullptr)
                    p.frame->track (*p.component);
        }
    } frames { panes };

    repaint();   // the shadows under the panels move with them

    if (shown.empty())
        return;

    // Floating panels: a gap all round and between them.
    auto r = getLocalBounds().reduced (metrics::panelGap);
    const auto available = juce::jmax (0, r.getHeight() - dividerSize * ((int) shown.size() - 1));
    double totalWeight = 0.0;

    for (auto* p : shown)
        totalWeight += p->weight;

    // Heights by weight; then a pane with a minimum (the mixer, for its faders) takes what it
    // lacks from the others, as long as there's room for every minimum.
    std::vector<double> heights;
    double minimums = 0.0, deficit = 0.0, othersTotal = 0.0;

    for (auto* p : shown)
    {
        heights.push_back (available * p->weight / totalWeight);
        minimums += p->minHeight;
    }

    if (minimums < available)
    {
        for (size_t i = 0; i < shown.size(); ++i)
        {
            if (heights[i] < shown[i]->minHeight)
            {
                deficit += shown[i]->minHeight - heights[i];
                heights[i] = shown[i]->minHeight;
            }
            else if (shown[i]->minHeight == 0)
            {
                othersTotal += heights[i];
            }
        }

        if (deficit > 0.0 && othersTotal > deficit)
            for (size_t i = 0; i < shown.size(); ++i)
                if (shown[i]->minHeight == 0)
                    heights[i] *= (othersTotal - deficit) / othersTotal;
    }

    for (size_t i = 0; i < shown.size(); ++i)
    {
        const bool last = i + 1 == shown.size();
        const auto h = last ? r.getHeight() : juce::roundToInt (heights[i]);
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

    for (auto& p : panes)
        if (p.component->isVisible() && p.component->getParentComponent() == this)
            chrome::drawPanelShadow (g, p.component->getBounds());

    if (shownPanes().empty())
    {
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText ("Show the playlist (F5), the channel rack (F6) or the piano roll (F7) from the View menu.",
                          getLocalBounds().reduced (metrics::xl), juce::Justification::centred, 2);
    }
}

} // namespace tune::ui
