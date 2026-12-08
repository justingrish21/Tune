#include "Inspector.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"
#include "ui/panels/PluginWindow.h"
#include "ui/controls/Fader.h"
#include "ui/shell/Mixer.h"
#include "engine/Music.h"
#include "engine/BuiltInEffects.h"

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
        g.drawText (builtin::nameOf (*plugin), text.withTrimmedBottom (text.getHeight() * 0.5f - 1.0f),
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
            sub = builtin::vendorOf (*plugin);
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
            appActions.flash (builtin::nameOf (*p) + " can't open a window because it didn't load.");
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
        auto* list = owner.effectList();
        if (list == nullptr)
            return;

        const auto count = project().getEffects (*list).size();
        const auto to = juce::jlimit (0, count - 1, effectIndex + delta);

        if (to != effectIndex)
        {
            project().beginUndoStep();
            project().moveEffect (*list, effectIndex, to);
        }
    }

    void showMenu()
    {
        juce::PopupMenu m;
        m.addItem ("Show Window", TuneUIBehaviour::hasEditor (*plugin), false, [this] { open(); });

        if (isEffect)
        {
            const auto count = owner.effectList() != nullptr ? project().getEffects (*owner.effectList()).size() : 0;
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
/** One send of the shown insert: where it goes, its level, and a button to remove it. */
class Inspector::SendRow  : public juce::Component
{
public:
    SendRow (Inspector& o, te::AudioTrack& fromTrack, te::AudioTrack& toTrack) : owner (o), from (&fromTrack), to (&toTrack)
    {
        level.defaultValue = te::decibelsToVolumeFaderPosition (0.0f);
        level.getValue = [this] { return te::decibelsToVolumeFaderPosition (project().getSendLevelDb (*from, *to)); };
        level.setValue = [this] (float pos) { project().setSendLevelDb (*from, *to, te::volumeFaderPositionToDB (pos)); };
        level.format = [] (float pos) { return music::formatDb (te::volumeFaderPositionToDB (pos)); };
        level.onEditStart = [this] { project().beginUndoStep(); };
        level.setTooltip ("Send level (after the fader)");
        addAndMakeVisible (level);

        removeButton.onClick = [this]
        {
            juce::Component::SafePointer<Inspector> safe (&owner);
            juce::WeakReference<Project> proj (&project());
            const auto fromID = from->itemID, toID = to->itemID;

            // Removing rebuilds the rows, including this one: after this click, found again by ID.
            juce::MessageManager::callAsync ([safe, proj, fromID, toID]
            {
                if (safe == nullptr || proj == nullptr)
                    return;

                auto* f = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), fromID));
                auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), toID));

                if (f != nullptr && t != nullptr)
                {
                    proj->beginUndoStep();
                    proj->removeSend (*f, *t);
                }
            });
        };
        addAndMakeVisible (removeButton);
    }

    void refresh()
    {
        level.refresh();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        g.setColour (c.control);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0.0f, 2.0f), metrics::radius);

        auto t = textArea;
        g.setColour (to->getColour());
        g.fillEllipse (t.removeFromLeft (10).toFloat().withSizeKeepingCentre (8.0f, 8.0f));
        t.removeFromLeft (metrics::s);

        g.setColour (c.textPrimary);
        g.setFont (fonts::medium (fonts::body));
        g.drawText (mixerTrackNumber (project(), to.get()) + "  " + to->getName(), t, juce::Justification::centredLeft, true);

        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::caption));
        g.drawText (music::formatDb (project().getSendLevelDb (*from, *to)), dbArea, juce::Justification::centredRight, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (metrics::s, 0);
        removeButton.setBounds (r.removeFromRight (26).withSizeKeepingCentre (26, 26));
        r.removeFromRight (metrics::xs);
        dbArea = r.removeFromRight (52);
        level.setBounds (r.removeFromRight (juce::jmin (110, r.getWidth() / 2)).withSizeKeepingCentre (juce::jmin (110, r.getWidth() / 2), 22));
        r.removeFromRight (metrics::s);
        textArea = r;
    }

private:
    Inspector& owner;
    te::AudioTrack::Ptr from, to;
    Fader level;
    IconButton removeButton { "x", "Remove this send" };
    juce::Rectangle<int> textArea, dbArea;

    Project& project() const    { return owner.session.project(); }
};

//==============================================================================
Inspector::Inspector (Session& s, AppActions& a, bool mixerWell) : session (s), actions (a), followsMixer (mixerWell)
{
    setOpaque (true);

    if (followsMixer)
        addMouseListener (this, true);   // a click anywhere in the well picks its track

    addEffectButton.setLabel ("Add Effect");
    addEffectButton.setStyle (IconButton::Style::filled);
    addEffectButton.onClick = [this] { actions.showAddEffectMenu (&addEffectButton); };
    addChildComponent (addEffectButton);

    addSendButton.setLabel ("Add Send");
    addSendButton.setStyle (IconButton::Style::filled);
    addSendButton.onClick = [this] { showAddSendMenu(); };
    addChildComponent (addSendButton);

    session.addListener (this);
    attach();
    startTimerHz (4);
}

Inspector::~Inspector()
{
    instrumentSlot.reset();
    effectSlots.clear();
    sendRows.clear();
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
    sendRows.clear();
    track = nullptr;
    showingChannel = showingMaster = false;
    session.project().removeListener (this);
}

void Inspector::sessionProjectChanged()
{
    session.project().removeListener (this);
    attach();
}

void Inspector::projectSelectionChanged()
{
    // The mixer's well only changes when another mixer track is picked: selecting the one it
    // shows (a click in the well does) mustn't rebuild the slot being clicked.
    if (followsMixer && session.project().getMixerCursor() == track.get() && ! showingChannel
         && showingMaster == (track == nullptr))
        return;

    rebuild();
}

void Inspector::mouseDown (const juce::MouseEvent&)
{
    if (! followsMixer)
        return;

    auto& p = session.project();

    if (! p.isMixerTrackSelected() || p.getSelectedMixerTrack() != track.get())
        p.setSelectedMixerTrack (track.get());
}

te::PluginList* Inspector::effectList() const
{
    if (showingMaster)
        return &session.project().getEdit().getMasterPluginList();

    return track != nullptr ? &track->pluginList : nullptr;
}

void Inspector::rebuild()
{
    auto& p = session.project();
    const bool mixer = followsMixer || p.isMixerTrackSelected();
    auto* audio = mixer ? nullptr : p.getSelectedAudioTrack();
    track = followsMixer ? p.getMixerCursor() : mixer ? p.getSelectedMixerTrack() : audio != nullptr ? audio : p.getSelectedChannel();
    showingMaster = mixer && track == nullptr;
    showingChannel = ! mixer && audio == nullptr && track != nullptr;

    instrumentSlot.reset();
    effectSlots.clear();
    sendRows.clear();

    if (showingChannel)
        if (auto* instrument = p.getInstrument (*track))
        {
            instrumentSlot = std::make_unique<Slot> (*this, *instrument, false, -1);
            addAndMakeVisible (*instrumentSlot);
        }

    if (auto* list = effectList())
    {
        const auto effects = p.getEffects (*list);
        for (int i = 0; i < effects.size(); ++i)
            addAndMakeVisible (effectSlots.add (new Slot (*this, *effects[i], true, i)));

        const auto what = showingChannel ? juce::String ("channel") : track != nullptr && Project::isAudioTrack (*track) ? juce::String ("audio track") : juce::String ("mixer track");
        addEffectButton.setEnabled (effects.size() < Project::maxEffectSlots);
        addEffectButton.setTooltip (effects.size() < Project::maxEffectSlots ? "Add an effect to this " + what
                                                                             : juce::String ("All ten effect slots are in use"));
    }

    const bool showingInsert = mixer && track != nullptr;

    if (showingInsert)
    {
        for (auto* to : p.getSendTargets (*track))
            addAndMakeVisible (sendRows.add (new SendRow (*this, *track, *to)));

        bool canAdd = false;
        for (auto* to : p.getInserts())
            canAdd = canAdd || (p.canSend (*track, *to) && ! p.getSendTargets (*track).contains (to));

        addSendButton.setEnabled (canAdd);
        addSendButton.setTooltip (canAdd ? "Send this insert to another (after its fader)"
                                         : "Add another insert to send to (sends can't loop back)");
    }

    addEffectButton.setVisible (effectList() != nullptr);
    addSendButton.setVisible (showingInsert);
    updateLatency();
    fitToViewport();
    resized();
    repaint();
}

void Inspector::showAddSendMenu()
{
    auto& p = session.project();

    if (track == nullptr || ! (followsMixer || p.isMixerTrackSelected()))
        return;

    juce::WeakReference<Project> proj (&p);
    const auto fromID = track->itemID;
    const auto existing = p.getSendTargets (*track);
    juce::PopupMenu m;

    for (auto* to : p.getInserts())
    {
        if (to == track.get() || existing.contains (to))
            continue;

        const auto toID = to->itemID;
        m.addItem (mixerTrackNumber (p, to) + "   " + to->getName(), p.canSend (*track, *to), false, [proj, fromID, toID]
        {
            if (proj == nullptr)
                return;

            auto* f = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), fromID));
            auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), toID));

            if (f != nullptr && t != nullptr)
            {
                proj->beginUndoStep();
                proj->addSend (*f, *t);
            }
        });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addSendButton));
}

int Inspector::getContentHeight() const
{
    int h = 48;

    if (showingChannel)
        h += 24 + slotHeight + metrics::l;

    h += 24 + juce::jmax (26, effectSlots.size() * slotHeight) + metrics::s + 30 + metrics::l;

    if (addSendButton.isVisible())
        h += 24 + juce::jmax (26, sendRows.size() * slotHeight) + metrics::s + 30 + metrics::l;

    return h + 34 + metrics::l;
}

void Inspector::fitToViewport()
{
    if (auto* vp = findParentComponentOfClass<juce::Viewport>())
        setSize (vp->getMaximumVisibleWidth(), juce::jmax (vp->getMaximumVisibleHeight(), getContentHeight()));
}

void Inspector::updateLatency()
{
    juce::String text;

    if (auto* list = effectList())
    {
        double seconds = 0.0;
        for (auto* plugin : *list)
            seconds += plugin->getLatencySeconds();

        text = seconds > 0.0005 ? "Plugin latency " + juce::String (seconds * 1000.0, 1)
                                    + " ms, compensated automatically."
                                : showingChannel ? juce::String ("No plugin latency on this channel.")
                                : track != nullptr && Project::isAudioTrack (*track) ? juce::String ("No plugin latency on this audio track.")
                                                 : juce::String ("No plugin latency on this mixer track.");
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

    for (auto* r : sendRows)
        r->refresh();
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

    if (effectList() == nullptr)
        return;

    const auto from = slot.getEffectIndex();
    auto to = dropIndexFor (y);
    if (to > from) --to; // dropping below itself: the slot leaves a gap first

    if (to != from)
    {
        juce::WeakReference<Project> proj (&session.project());
        juce::Component::SafePointer<Inspector> safe (this);

        // Moving rebuilds the slots, including the one being dragged: after this event, on the
        // chain shown then (the project's selection, looked up again).
        juce::MessageManager::callAsync ([safe, proj, from, to]
        {
            if (safe == nullptr || proj == nullptr)
                return;

            if (auto* list = proj->getSelectedEffectList())
            {
                proj->beginUndoStep();
                proj->moveEffect (*list, from, to);
            }
        });
    }
}

//==============================================================================
void Inspector::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (followsMixer ? c.sunken : c.panel);

    if (effectList() == nullptr)
    {
        auto area = getLocalBounds().reduced (metrics::xl).withSizeKeepingCentre (getWidth() - 2 * metrics::xl, 80);
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText ("Select a channel, an audio track or a mixer track to see its effects.", area, juce::Justification::centred, 3);
        return;
    }

    // Header: the channel or mixer track, with what it is underneath.
    auto h = headerArea;
    g.setColour (track != nullptr ? track->getColour() : c.accent);
    g.fillEllipse (h.removeFromLeft (12).toFloat().withSizeKeepingCentre (10.0f, 10.0f));
    h.removeFromLeft (metrics::s);

    auto& p = session.project();
    const auto kind = showingChannel ? juce::String()
                    : track != nullptr && Project::isAudioTrack (*track) ? juce::String ("Audio track")
                    : showingMaster  ? juce::String ("Mixer")
                                     : "Mixer insert " + mixerTrackNumber (p, track.get());
    auto nameArea = kind.isEmpty() ? h : h.withTrimmedBottom (h.getHeight() / 2 - 2);

    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    g.drawText (showingMaster ? juce::String ("Master") : track->getName(), nameArea,
                kind.isEmpty() ? juce::Justification::centredLeft : juce::Justification::bottomLeft, true);

    if (kind.isNotEmpty())
    {
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::caption));
        g.drawText (kind, h.withTrimmedTop (h.getHeight() / 2 + 2), juce::Justification::topLeft, true);
    }

    g.setFont (fonts::semibold (fonts::caption));
    g.setColour (c.textSecondary);

    if (showingChannel)
        g.drawText ("INSTRUMENT", instrumentHeading, juce::Justification::bottomLeft, false);

    const auto count = effectSlots.size();
    g.drawText ("EFFECTS", effectsHeading, juce::Justification::bottomLeft, false);
    g.drawText (juce::String (count) + " / " + juce::String (Project::maxEffectSlots), effectsHeading,
                juce::Justification::bottomRight, false);

    if (addSendButton.isVisible())
        g.drawText ("SENDS", sendsHeading, juce::Justification::bottomLeft, false);

    g.setColour (c.textSecondary);
    g.setFont (fonts::regular (fonts::caption));

    if (count == 0)
        g.drawText ("No effects yet.", effectsHeading.translated (0, effectsHeading.getHeight() + 4).withHeight (20),
                    juce::Justification::centredLeft, false);

    if (addSendButton.isVisible() && sendRows.isEmpty())
        g.drawText ("No sends.", sendsHeading.translated (0, sendsHeading.getHeight() + 4).withHeight (20),
                    juce::Justification::centredLeft, false);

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

    if (showingChannel)
    {
        instrumentHeading = r.removeFromTop (20).withTrimmedLeft (4);
        r.removeFromTop (4);
        if (instrumentSlot != nullptr)
            instrumentSlot->setBounds (r.removeFromTop (slotHeight));

        r.removeFromTop (metrics::l);
    }

    effectsHeading = r.removeFromTop (20).withTrimmedLeft (4).withTrimmedRight (4);
    r.removeFromTop (4);

    if (effectSlots.isEmpty())
        r.removeFromTop (26);

    for (auto* s : effectSlots)
        s->setBounds (r.removeFromTop (slotHeight));

    r.removeFromTop (metrics::s);
    addEffectButton.setBounds (r.removeFromTop (30).withWidth (addEffectButton.getIdealWidth (30)));
    r.removeFromTop (metrics::l);

    if (addSendButton.isVisible())
    {
        sendsHeading = r.removeFromTop (20).withTrimmedLeft (4).withTrimmedRight (4);
        r.removeFromTop (4);

        if (sendRows.isEmpty())
            r.removeFromTop (26);

        for (auto* s : sendRows)
            s->setBounds (r.removeFromTop (slotHeight));

        r.removeFromTop (metrics::s);
        addSendButton.setBounds (r.removeFromTop (30).withWidth (addSendButton.getIdealWidth (30)));
        r.removeFromTop (metrics::l);
    }

    latencyArea = r.removeFromTop (34).withTrimmedLeft (4);
}

} // namespace tune::ui
