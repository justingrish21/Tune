#include "Inspector.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"
#include "ui/panels/PluginWindow.h"

namespace tune::ui
{
static constexpr int slotHeight = 44;

//==============================================================================
class Inspector::Slot  : public juce::Component
{
public:
    Slot (Inspector& o, te::Plugin& p, bool effect, int index)
        : owner (o), plugin (&p), isEffect (effect), effectIndex (index)
    {
        windowButton.onClick = [this] { open(); };
        addAndMakeVisible (windowButton);

        if (isEffect)
        {
            bypassButton.setOnColour (colours().accent);
            bypassButton.onClick = [this] { toggleBypass(); };
            addAndMakeVisible (bypassButton);

            removeButton.onClick = [this] { remove(); };
            addAndMakeVisible (removeButton);

            setRepaintsOnMouseActivity (true);
        }

        refresh();
    }

    te::Plugin& getPlugin() const   { return *plugin; }
    int getEffectIndex() const      { return effectIndex; }

    void refresh()
    {
        const bool loaded = TuneUIBehaviour::hasEditor (*plugin);
        windowButton.setEnabled (loaded);
        bypassButton.setToggleState (plugin->isEnabled(), juce::dontSendNotification);
        bypassButton.setTooltip (plugin->isEnabled() ? "On (click to bypass)" : "Bypassed (click to turn on)");
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto r = getLocalBounds().toFloat().reduced (0.0f, 2.0f);

        g.setColour (dragging ? c.controlPressed : isMouseOver (true) ? c.controlHover : c.control);
        g.fillRoundedRectangle (r, metrics::radius);

        auto text = textArea.toFloat();
        const bool loaded = TuneUIBehaviour::hasEditor (*plugin);
        const bool on = plugin->isEnabled();

        if (isEffect)
            icons::draw (g, "grip-vertical", gripArea.toFloat().withSizeKeepingCentre (14.0f, 14.0f), c.textTertiary);
        else
            icons::draw (g, "piano", gripArea.toFloat().withSizeKeepingCentre (15.0f, 15.0f), c.textSecondary);

        g.setColour (! loaded ? c.danger : on ? c.textPrimary : c.textTertiary);
        g.setFont (fonts::medium (fonts::body));
        g.drawText (plugin->getName(), text.withTrimmedBottom (text.getHeight() * 0.5f - 1.0f),
                    juce::Justification::bottomLeft, true);

        juce::String sub;
        if (! loaded)
        {
            auto* external = dynamic_cast<te::ExternalPlugin*> (plugin.get());
            sub = external != nullptr && external->getLoadError().isNotEmpty() ? external->getLoadError()
                                                                             : juce::String ("Not installed on this computer");
        }
        else
        {
            sub = plugin->getVendor();
            if (! on) sub = "Bypassed";
        }

        g.setColour (! loaded ? c.danger.withAlpha (0.8f) : c.textSecondary);
        g.setFont (fonts::regular (fonts::caption));
        g.drawText (sub, text.withTrimmedTop (text.getHeight() * 0.5f + 1.0f), juce::Justification::topLeft, true);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (metrics::s, 0);
        gripArea = r.removeFromLeft (18);
        r.removeFromLeft (4);

        if (isEffect)
        {
            removeButton.setBounds (r.removeFromRight (26).withSizeKeepingCentre (26, 26));
            windowButton.setBounds (r.removeFromRight (26).withSizeKeepingCentre (26, 26));
            bypassButton.setBounds (r.removeFromRight (26).withSizeKeepingCentre (26, 26));
        }
        else
        {
            windowButton.setBounds (r.removeFromRight (26).withSizeKeepingCentre (26, 26));
        }

        r.removeFromRight (4);
        textArea = r;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            showMenu();
            return;
        }

        draggingFromGrip = isEffect && gripArea.contains (e.getPosition());
        if (draggingFromGrip)
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! draggingFromGrip || e.getDistanceFromDragStart() < 4)
            return;

        dragging = true;
        repaint();
        owner.dragSlot (*this, owner.getLocalPoint (this, e.getPosition()).y);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);

        if (dragging)
        {
            dragging = false;
            repaint();
            owner.dropSlot (*this, owner.getLocalPoint (this, e.getPosition()).y);
        }

        draggingFromGrip = false;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! gripArea.contains (e.getPosition()))
            open();
    }

private:
    Inspector& owner;
    te::Plugin::Ptr plugin;
    const bool isEffect;
    const int effectIndex;
    IconButton windowButton { "app-window", "Show the plugin's window" };
    IconButton bypassButton { "power", "Bypass" };
    IconButton removeButton { "x", "Remove this effect" };
    juce::Rectangle<int> gripArea, textArea;
    bool draggingFromGrip = false, dragging = false;

    Project& project() const    { return owner.session.project(); }

    void open()
    {
        // A plugin building its editor can run its own event loop (an authorisation dialog),
        // during which this slot may be rebuilt away: use nothing of it afterwards.
        te::Plugin::Ptr p = plugin;
        auto& appActions = owner.actions;

        if (! TuneUIBehaviour::showEditor (*p))
            appActions.flash (p->getName() + " can't open a window because it didn't load.");
    }

    void toggleBypass()
    {
        project().beginUndoStep();
        plugin->setEnabled (! plugin->isEnabled());
        refresh();
    }

    void remove()
    {
        juce::Component::SafePointer<Inspector> safe (&owner);
        juce::WeakReference<Project> proj (&project());
        const auto id = plugin->itemID;

        // Removing rebuilds the slots, including this one, so finish this click first. Found
        // again by ID: holding the plugin could outlive its project.
        juce::MessageManager::callAsync ([safe, proj, id]
        {
            if (safe == nullptr || proj == nullptr)
                return;

            if (auto p = te::findPluginForID (proj->getEdit(), id))
            {
                TuneUIBehaviour::closeEditor (*p);
                proj->beginUndoStep();
                proj->removePlugin (*p);
            }
        });
    }

    void move (int delta)
    {
        if (owner.track == nullptr)
            return;

        const auto count = project().getEffects (*owner.track).size();
        const auto to = juce::jlimit (0, count - 1, effectIndex + delta);

        if (to != effectIndex)
        {
            project().beginUndoStep();
            project().moveEffect (*owner.track, effectIndex, to);
        }
    }

    void showMenu()
    {
        juce::PopupMenu m;
        m.addItem ("Show Window", TuneUIBehaviour::hasEditor (*plugin), false, [this] { open(); });

        if (isEffect)
        {
            const auto count = owner.track != nullptr ? project().getEffects (*owner.track).size() : 0;
            m.addItem ("Bypass", true, ! plugin->isEnabled(), [this] { toggleBypass(); });
            m.addSeparator();
            m.addItem ("Move Up", effectIndex > 0, false, [this] { move (-1); });
            m.addItem ("Move Down", effectIndex < count - 1, false, [this] { move (1); });
            m.addSeparator();
            m.addItem ("Remove", [this] { remove(); });
        }

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition()); // closes if this goes away
    }
};

//==============================================================================
Inspector::Inspector (Session& s, AppActions& a) : session (s), actions (a)
{
    setOpaque (true);

    addEffectButton.setLabel ("Add Effect");
    addEffectButton.setStyle (IconButton::Style::filled);
    addEffectButton.onClick = [this] { actions.showAddEffectMenu (&addEffectButton); };
    addChildComponent (addEffectButton);

    session.addListener (this);
    attach();
    startTimerHz (4);
}

Inspector::~Inspector()
{
    instrumentSlot.reset();
    effectSlots.clear();
    session.project().removeListener (this);
    session.removeListener (this);
}

void Inspector::attach()
{
    session.project().addListener (this);
    rebuild();
}

void Inspector::sessionProjectAboutToChange()
{
    instrumentSlot.reset();
    effectSlots.clear();
    track = nullptr;
    session.project().removeListener (this);
}

void Inspector::sessionProjectChanged()
{
    session.project().removeListener (this);
    attach();
}

void Inspector::rebuild()
{
    auto& p = session.project();
    track = p.getSelectedChannel();

    instrumentSlot.reset();
    effectSlots.clear();

    if (track != nullptr)
    {
        if (auto* instrument = p.getInstrument (*track))
        {
            instrumentSlot = std::make_unique<Slot> (*this, *instrument, false, -1);
            addAndMakeVisible (*instrumentSlot);
        }

        const auto effects = p.getEffects (*track);
        for (int i = 0; i < effects.size(); ++i)
            addAndMakeVisible (effectSlots.add (new Slot (*this, *effects[i], true, i)));

        addEffectButton.setEnabled (effects.size() < Project::maxEffectSlots);
        addEffectButton.setTooltip (effects.size() < Project::maxEffectSlots ? "Add an effect to this channel"
                                                                             : "All ten effect slots are in use");
    }

    addEffectButton.setVisible (track != nullptr);
    updateLatency();
    fitToViewport();
    resized();
    repaint();
}

int Inspector::getContentHeight() const
{
    return 48 + 24 + slotHeight + metrics::l + 24 + juce::jmax (26, effectSlots.size() * slotHeight)
             + metrics::s + 30 + metrics::l + 34 + metrics::l;
}

void Inspector::fitToViewport()
{
    if (auto* vp = findParentComponentOfClass<juce::Viewport>())
        setSize (vp->getMaximumVisibleWidth(), juce::jmax (vp->getMaximumVisibleHeight(), getContentHeight()));
}

void Inspector::updateLatency()
{
    juce::String text;

    if (track != nullptr)
    {
        double seconds = 0.0;
        for (auto* plugin : track->pluginList)
            seconds += plugin->getLatencySeconds();

        text = seconds > 0.0005 ? "Plugin latency " + juce::String (seconds * 1000.0, 1)
                                    + " ms, compensated automatically."
                                : juce::String ("No plugin latency on this channel.");
    }

    if (text != latencyText)
    {
        latencyText = text;
        repaint (latencyArea);
    }
}

void Inspector::timerCallback()
{
    // Latency and bypass can change inside a plugin's own window without any announcement.
    updateLatency();

    if (instrumentSlot != nullptr)
        instrumentSlot->refresh();

    for (auto* s : effectSlots)
        s->refresh();
}

int Inspector::dropIndexFor (int y) const
{
    int index = 0;

    for (auto* s : effectSlots)
        if (y > s->getBounds().getCentreY())
            ++index;

    return index; // 0..count: position between slots
}

void Inspector::dragSlot (Slot&, int y)
{
    const auto index = dropIndexFor (y);
    const auto newY = effectSlots.isEmpty() ? -1
                    : index < effectSlots.size() ? effectSlots[index]->getY()
                                                 : effectSlots.getLast()->getBottom();
    if (newY != dropIndicatorY)
    {
        dropIndicatorY = newY;
        repaint();
    }
}

void Inspector::dropSlot (Slot& slot, int y)
{
    dropIndicatorY = -1;
    repaint();

    if (track == nullptr)
        return;

    const auto from = slot.getEffectIndex();
    auto to = dropIndexFor (y);
    if (to > from) --to; // dropping below itself: the slot leaves a gap first

    if (to != from)
    {
        juce::WeakReference<Project> proj (&session.project());
        const auto id = track->itemID;
        juce::Component::SafePointer<Inspector> safe (this);

        // Moving rebuilds the slots, including the one being dragged. Found again by ID:
        // holding the track could outlive its project.
        juce::MessageManager::callAsync ([safe, proj, id, from, to]
        {
            if (safe == nullptr || proj == nullptr)
                return;

            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), id)))
            {
                proj->beginUndoStep();
                proj->moveEffect (*t, from, to);
            }
        });
    }
}

//==============================================================================
void Inspector::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);

    if (track == nullptr)
    {
        auto area = getLocalBounds().reduced (metrics::xl).withSizeKeepingCentre (getWidth() - 2 * metrics::xl, 80);
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText ("Select a channel to see its instrument and effects.", area, juce::Justification::centred, 3);
        return;
    }

    // Channel header
    auto h = headerArea;
    g.setColour (track->getColour());
    g.fillEllipse (h.removeFromLeft (12).toFloat().withSizeKeepingCentre (10.0f, 10.0f));
    h.removeFromLeft (metrics::s);
    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    g.drawText (track->getName(), h, juce::Justification::centredLeft, true);

    g.setFont (fonts::semibold (fonts::caption));
    g.setColour (c.textTertiary);
    g.drawText ("INSTRUMENT", instrumentHeading, juce::Justification::bottomLeft, false);

    const auto count = effectSlots.size();
    g.drawText ("EFFECTS", effectsHeading, juce::Justification::bottomLeft, false);
    g.drawText (juce::String (count) + " / " + juce::String (Project::maxEffectSlots), effectsHeading,
                juce::Justification::bottomRight, false);

    if (count == 0)
    {
        g.setColour (c.textTertiary);
        g.setFont (fonts::regular (fonts::caption));
        g.drawText ("No effects yet.", effectsHeading.translated (0, effectsHeading.getHeight() + 4).withHeight (20),
                    juce::Justification::centredLeft, false);
    }

    g.setColour (c.textTertiary);
    g.setFont (fonts::regular (fonts::caption));
    g.drawFittedText (latencyText, latencyArea, juce::Justification::topLeft, 2);

    if (dropIndicatorY >= 0)
    {
        g.setColour (c.accent);
        g.fillRoundedRectangle ((float) metrics::m, (float) dropIndicatorY - 1.5f, (float) (getWidth() - 2 * metrics::m), 3.0f, 1.5f);
    }
}

void Inspector::resized()
{
    auto r = getLocalBounds().reduced (metrics::m, 0);
    headerArea = r.removeFromTop (48).withTrimmedLeft (4);

    instrumentHeading = r.removeFromTop (20).withTrimmedLeft (4);
    r.removeFromTop (4);
    if (instrumentSlot != nullptr)
        instrumentSlot->setBounds (r.removeFromTop (slotHeight));

    r.removeFromTop (metrics::l);
    effectsHeading = r.removeFromTop (20).withTrimmedLeft (4).withTrimmedRight (4);
    r.removeFromTop (4);

    if (effectSlots.isEmpty())
        r.removeFromTop (26);

    for (auto* s : effectSlots)
        s->setBounds (r.removeFromTop (slotHeight));

    r.removeFromTop (metrics::s);
    addEffectButton.setBounds (r.removeFromTop (30).withWidth (addEffectButton.getIdealWidth (30)));
    r.removeFromTop (metrics::l);
    latencyArea = r.removeFromTop (34).withTrimmedLeft (4);
}

} // namespace tune::ui
