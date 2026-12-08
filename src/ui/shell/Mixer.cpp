#include "Mixer.h"
#include "ui/controls/ColourMenu.h"
#include "engine/Music.h"
#include "ui/controls/Fader.h"
#include "ui/controls/Knob.h"
#include "ui/controls/LevelMeter.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
static constexpr int stripWidth = 84;
static constexpr int stripGap = 6;

juce::String mixerTrackNumber (const Project& p, const te::AudioTrack* insert)
{
    if (insert == nullptr)
        return "M";

    const auto index = p.getInserts().indexOf (const_cast<te::AudioTrack*> (insert));
    return index >= 0 ? juce::String (index + 1) : juce::String ("?");
}

bool routeChannelToNewInsert (Session& session, AppActions& actions, te::AudioTrack& channel)
{
    auto& p = session.project();
    juce::String error;
    p.beginUndoStep();
    auto* insert = p.addInsert (error);

    if (insert == nullptr)
    {
        actions.flash (error);
        return false;
    }

    p.renameChannel (*insert, channel.getName());
    p.setChannelColour (*insert, channel.getColour());
    p.setChannelInsert (channel, insert);
    p.setSelectedMixerTrack (insert);
    actions.flash (channel.getName() + " now plays into its own insert.");
    return true;
}

void showChannelOutputMenu (Session& session, AppActions& actions, te::AudioTrack& channel, juce::Component& target)
{
    auto& p = session.project();
    juce::WeakReference<Project> proj (&p);
    const auto channelID = channel.itemID;
    auto* current = p.getChannelInsert (channel);

    // Each action finds the tracks again by ID: the menu may outlive them.
    auto routeTo = [proj, channelID] (te::EditItemID insertID)
    {
        return [proj, channelID, insertID]
        {
            if (proj == nullptr)
                return;

            auto* ch = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), channelID));
            auto* insert = insertID.isValid() ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), insertID))
                                              : nullptr;

            if (ch != nullptr && (insert != nullptr || ! insertID.isValid()))
            {
                proj->beginUndoStep();
                proj->setChannelInsert (*ch, insert);
            }
        };
    };

    juce::PopupMenu m;
    m.addSectionHeader ("Play " + channel.getName() + " Into");
    m.addItem ("Master", true, current == nullptr, routeTo ({}));

    const auto inserts = p.getInserts();
    for (int i = 0; i < inserts.size(); ++i)
        m.addItem (juce::String (i + 1) + "   " + inserts[i]->getName(), true, current == inserts[i],
                   routeTo (inserts[i]->itemID));

    m.addSeparator();
    m.addItem ("New Insert", inserts.size() < Project::maxInserts, false, [&session, &actions, proj, channelID]
    {
        if (proj == nullptr || &session.project() != proj.get())
            return;

        if (auto* ch = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), channelID)))
            routeChannelToNewInsert (session, actions, *ch);
    });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
}

//==============================================================================
class Mixer::Strip  : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    /// insert is null for the master.
    Strip (Mixer& o, te::AudioTrack* insertTrack) : owner (o), insert (insertTrack), meter (true), fader (true)
    {
        auto& p = project();

        if (insert != nullptr)
        {
            if (auto* lm = insert->getLevelMeterPlugin())
                meter.setSource (&lm->measurer, lm);

            fader.getValue = [this] { return te::decibelsToVolumeFaderPosition (project().getChannelVolumeDb (*insert)); };
            fader.setValue = [this] (float pos) { project().setChannelVolumeDb (*insert, te::volumeFaderPositionToDB (pos)); };
            pan.getValue = [this] { return (project().getChannelPan (*insert) + 1.0f) * 0.5f; };
            pan.setValue = [this] (float v) { project().setChannelPan (*insert, v * 2.0f - 1.0f); };

            muteButton.setClickingTogglesState (false);
            muteButton.setOnColour (colours().warning);
            muteButton.onClick = [this] { insert->setMute (! insert->isMuted (false)); refresh(); };
            addAndMakeVisible (muteButton);

            soloButton.setOnColour (colours().accent);
            soloButton.onClick = [this] { insert->setSolo (! insert->isSolo (false)); refresh(); };
            addAndMakeVisible (soloButton);

            nameLabel.setEditable (false, true, false);
            nameLabel.onTextChange = [this]
            {
                auto newName = nameLabel.getText().trim();

                if (newName.isNotEmpty() && newName != insert->getName())
                {
                    project().beginUndoStep();
                    project().renameChannel (*insert, newName);
                }

                nameLabel.setText (insert->getName(), juce::dontSendNotification);
            };
            nameLabel.onEditorHide = [this]
            {
                auto* focused = juce::Component::getCurrentlyFocusedComponent();

                if (focused == nullptr || focused == &nameLabel || nameLabel.isParentOf (focused))
                    owner.grabKeyboardFocus();
            };
        }
        else
        {
            meter.setSource (p.getMasterMeter());
            meter.postGainDb = [this] { return project().getMasterVolumeDb(); };
            fader.getValue = [this] { return te::decibelsToVolumeFaderPosition (project().getMasterVolumeDb()); };
            fader.setValue = [this] (float pos) { project().setMasterVolumeDb (te::volumeFaderPositionToDB (pos)); };
            pan.getValue = [this] { return (project().getMasterPan() + 1.0f) * 0.5f; };
            pan.setValue = [this] (float v) { project().setMasterPan (v * 2.0f - 1.0f); };
        }

        fader.defaultValue = te::decibelsToVolumeFaderPosition (0.0f);
        fader.format = [] (float pos) { return music::formatDb (te::volumeFaderPositionToDB (pos)); };
        fader.onEditStart = [this] { select(); project().beginUndoStep(); };
        fader.setTooltip ("Volume");
        addAndMakeVisible (fader);

        pan.bipolar = true;
        pan.defaultValue = 0.5f;
        pan.format = [] (float v) { return music::formatPan (v * 2.0f - 1.0f); };
        pan.onEditStart = [this] { select(); project().beginUndoStep(); };
        pan.setTooltip ("Pan");
        addAndMakeVisible (pan);

        addAndMakeVisible (meter);

        nameLabel.setFont (fonts::semibold (fonts::caption));
        nameLabel.setJustificationType (juce::Justification::centred);
        nameLabel.setMinimumHorizontalScale (0.8f);
        nameLabel.setInterceptsMouseClicks (false, false);  // the strip handles clicks; F2 / double-click edit
        addAndMakeVisible (nameLabel);

        setRepaintsOnMouseActivity (true);
        refresh();
    }

    ~Strip() override
    {
        meter.setSource (nullptr);
    }

    te::AudioTrack* getInsert() const   { return insert.get(); }

    bool isSelected() const
    {
        auto& p = project();
        return p.isMixerTrackSelected() && p.getSelectedMixerTrack() == insert.get();
    }

    /// Whether the selected channel plays into this strip (shown when no strip is selected).
    bool isSelectedChannelsOutput() const
    {
        auto& p = project();
        auto* channel = p.getSelectedChannel();
        return ! p.isMixerTrackSelected() && channel != nullptr && p.getChannelInsert (*channel) == insert.get();
    }

    void refresh()
    {
        auto& p = project();
        const auto name = insert != nullptr ? insert->getName() : juce::String ("Master");
        const auto newNumber = mixerTrackNumber (p, insert.get());
        const auto newColour = insert != nullptr ? insert->getColour() : colours().accent;
        const auto newVolume = insert != nullptr ? p.getChannelVolumeDb (*insert) : p.getMasterVolumeDb();

        // The colours of the channels routed here, as chips under the colour tab.
        juce::Array<juce::Colour> newRouted;
        if (insert != nullptr)
            for (auto* ch : p.getChannelsRoutedTo (*insert))
                newRouted.add (ch->getColour());

        if (! nameLabel.isBeingEdited() && nameLabel.getText() != name)
            nameLabel.setText (name, juce::dontSendNotification);

        if (insert != nullptr)
        {
            const bool muted = insert->isMuted (false);
            muteButton.setToggleState (muted, juce::dontSendNotification);
            muteButton.setIcon (muted ? "volume-x" : "volume-2");
            soloButton.setToggleState (insert->isSolo (false), juce::dontSendNotification);

            const auto routed = p.getChannelsRoutedTo (*insert).size();
            const auto sends = p.getSendTargets (*insert).size();
            juce::String tip = name + ": " + juce::String (routed) + (routed == 1 ? " channel" : " channels");
            if (sends > 0)
                tip << ", " << sends << (sends == 1 ? " send" : " sends");
            if (tip != getTooltip())
                setTooltip (tip);
        }

        const bool selected = isSelected(), output = isSelectedChannelsOutput();

        if (newNumber != number || newColour != colour || std::abs (newVolume - volumeDb) > 0.05f
             || selected != wasSelected || output != wasOutput || newRouted != routedColours)
        {
            number = newNumber;
            colour = newColour;
            volumeDb = newVolume;
            wasSelected = selected;
            wasOutput = output;
            routedColours = newRouted;
            repaint();
        }

        fader.refresh();
        pan.refresh();
    }

    void startRenaming()
    {
        if (insert != nullptr)
            nameLabel.showEditor();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto r = getLocalBounds().toFloat();
        const bool selected = isSelected();

        g.setColour (selected ? c.accentSubtle : isMouseOver (true) ? c.controlHover.withAlpha (0.45f) : c.surface);
        g.fillRoundedRectangle (r, metrics::radius);

        if (selected || isSelectedChannelsOutput())
        {
            g.setColour (c.accent.withAlpha (selected ? 0.6f : 0.35f));
            g.drawRoundedRectangle (r.reduced (0.5f), metrics::radius, 1.0f);
        }

        // Colour tab along the top.
        g.setColour (colour);
        const auto tab = r.removeFromTop (4.0f).reduced (metrics::m, 0.0f).translated (0.0f, 4.0f);
        g.fillRoundedRectangle (tab, 2.0f);

        // Under it, a chip for each channel routed here, in the channel's colour.
        if (! routedColours.isEmpty())
        {
            const auto chip = juce::jmin (10.0f, (tab.getWidth() - 2.0f * (float) (routedColours.size() - 1)) / (float) routedColours.size());

            for (int i = 0; i < routedColours.size(); ++i)
            {
                g.setColour (routedColours[i]);
                g.fillRoundedRectangle (tab.getX() + (float) i * (chip + 2.0f), tab.getBottom() + 2.0f, chip, 3.0f, 1.0f);
            }
        }

        g.setColour (c.textTertiary);
        g.setFont (fonts::semibold (fonts::caption));
        g.drawText (number, numberArea, juce::Justification::centred, false);

        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::caption));
        g.drawText (music::formatDb (volumeDb), dbArea, juce::Justification::centred, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (metrics::xs, 0);
        r.removeFromTop (10);
        numberArea = r.removeFromTop (16);
        nameLabel.setBounds (r.removeFromTop (20));
        r.removeFromTop (metrics::xs);
        pan.setBounds (r.removeFromTop (32).withSizeKeepingCentre (32, 32));
        r.removeFromTop (metrics::s);

        auto buttons = r.removeFromBottom (36).withTrimmedBottom (metrics::s);
        if (insert != nullptr)
        {
            auto b = buttons.withSizeKeepingCentre (60, 28);
            muteButton.setBounds (b.removeFromLeft (30));
            soloButton.setBounds (b.removeFromLeft (30));
        }

        dbArea = r.removeFromBottom (18);
        r.removeFromBottom (metrics::xs);

        auto middle = r.withSizeKeepingCentre (28 + 6 + 10, r.getHeight());
        fader.setBounds (middle.removeFromLeft (28));
        middle.removeFromLeft (6);
        meter.setBounds (middle.removeFromLeft (10).reduced (0, 6));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        select();

        if (e.mods.isPopupMenu())
            showMenu();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (insert != nullptr && e.y < nameLabel.getBottom() + 4)
            startRenaming();
    }

private:
    Mixer& owner;
    te::AudioTrack::Ptr insert;
    LevelMeter meter;
    Fader fader;
    Knob pan;
    juce::Label nameLabel;
    IconButton muteButton { "volume-2", "Mute" };
    IconButton soloButton { "headphones", "Solo" };
    juce::Rectangle<int> numberArea, dbArea;
    juce::String number;
    juce::Colour colour;
    juce::Array<juce::Colour> routedColours;
    float volumeDb = 0.0f;
    bool wasSelected = false, wasOutput = false;

    Project& project() const    { return owner.session.project(); }

    void select()
    {
        project().setSelectedMixerTrack (insert.get());
        owner.grabKeyboardFocus();
    }

    void showMenu()
    {
        auto& p = project();
        juce::WeakReference<Project> proj (&p);
        juce::PopupMenu m;

        if (insert == nullptr)
        {
            m.addItem ("Add Insert", p.getInserts().size() < Project::maxInserts, false, [this] { owner.addButton.triggerClick(); });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }

        const auto id = insert->itemID;
        // Menu actions find the insert again by ID: the menu may outlive this strip.
        auto withInsert = [proj, id] (std::function<void (Project&, te::AudioTrack&)> fn)
        {
            return [proj, id, fn]
            {
                if (proj != nullptr)
                    if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), id)))
                        fn (*proj, *t);
            };
        };

        auto colourMenu = makeColourMenu (insert->getColour(), [withInsert] (juce::Colour col)
        {
            withInsert ([col] (Project& pr, te::AudioTrack& t) { pr.beginUndoStep(); pr.setChannelColour (t, col); }) ();
        });

        juce::PopupMenu sendMenu;
        for (auto* target : p.getInserts())
        {
            if (target == insert.get())
                continue;

            const bool sending = p.getSendTargets (*insert).contains (target);
            const auto targetID = target->itemID;
            sendMenu.addItem (mixerTrackNumber (p, target) + "   " + target->getName(), sending || p.canSend (*insert, *target), sending,
                              withInsert ([sending, targetID] (Project& pr, te::AudioTrack& t)
                              {
                                  if (auto* to = dynamic_cast<te::AudioTrack*> (te::findTrackForID (pr.getEdit(), targetID)))
                                  {
                                      pr.beginUndoStep();
                                      if (sending) pr.removeSend (t, *to);
                                      else         pr.addSend (t, *to);
                                  }
                              }));
        }

        auto* channel = p.getSelectedChannel();
        m.addItem ("Rename", [this] { startRenaming(); });
        m.addSubMenu ("Colour", colourMenu);
        m.addSubMenu ("Send To", sendMenu, sendMenu.getNumItems() > 0);

        if (channel != nullptr)
        {
            const auto channelID = channel->itemID;
            m.addItem ("Route " + channel->getName() + " Here", p.getChannelInsert (*channel) != insert.get(), false,
                       withInsert ([channelID] (Project& pr, te::AudioTrack& t)
                       {
                           if (auto* ch = dynamic_cast<te::AudioTrack*> (te::findTrackForID (pr.getEdit(), channelID)))
                           {
                               pr.beginUndoStep();
                               pr.setChannelInsert (*ch, &t);
                           }
                       }));
        }

        m.addSeparator();
        m.addItem ("Mute", true, insert->isMuted (false), withInsert ([] (Project&, te::AudioTrack& t) { t.setMute (! t.isMuted (false)); }));
        m.addItem ("Solo", true, insert->isSolo (false), withInsert ([] (Project&, te::AudioTrack& t) { t.setSolo (! t.isSolo (false)); }));
        m.addSeparator();
        m.addItem ("Delete Insert", withInsert ([] (Project& pr, te::AudioTrack& t)
        {
            pr.beginUndoStep();
            pr.removeInsert (t);
        }));

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
};

//==============================================================================
Mixer::Mixer (Session& s, AppActions& a) : session (s), actions (a)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::never);
    addAndMakeVisible (viewport);

    addButton.setStyle (IconButton::Style::filled);
    addButton.onClick = [this]
    {
        auto& p = session.project();
        juce::String error;
        p.beginUndoStep();

        if (auto* insert = p.addInsert (error))
            p.setSelectedMixerTrack (insert);
        else
            actions.flash (error);
    };
    content.addAndMakeVisible (addButton);

    fullScreenButton.onClick = [this] { if (onFullScreenClicked) onFullScreenClicked(); };
    addAndMakeVisible (fullScreenButton);

    session.addListener (this);
    attach();
    startTimerHz (5);
}

Mixer::~Mixer()
{
    strips.clear();
    session.project().removeListener (this);
    session.removeListener (this);
}

void Mixer::attach()
{
    session.project().addListener (this);
    rebuild();
}

void Mixer::sessionProjectAboutToChange()
{
    strips.clear();
    shownInserts.clear();
    session.project().removeListener (this);
}

void Mixer::sessionProjectChanged()
{
    session.project().removeListener (this);
    attach();
}

void Mixer::rebuild()
{
    auto& p = session.project();
    const auto inserts = p.getInserts();
    juce::Array<te::EditItemID> ids;

    for (auto* t : inserts)
        ids.add (t->itemID);

    if (ids == shownInserts && ! strips.isEmpty())
    {
        for (auto* s : strips)
            s->refresh();
        return;
    }

    shownInserts = ids;
    strips.clear();
    content.addAndMakeVisible (strips.add (new Strip (*this, nullptr)));

    for (auto* t : inserts)
        content.addAndMakeVisible (strips.add (new Strip (*this, t)));

    addButton.setEnabled (inserts.size() < Project::maxInserts);
    addButton.setTooltip (inserts.size() < Project::maxInserts ? "Add an insert"
                                                               : "The mixer holds up to " + juce::String (Project::maxInserts) + " inserts");
    layoutStrips();
}

void Mixer::layoutStrips()
{
    const int h = viewport.getMaximumVisibleHeight();
    int x = metrics::s;

    for (int i = 0; i < strips.size(); ++i)
    {
        strips[i]->setBounds (x, metrics::s, stripWidth, juce::jmax (0, h - 2 * metrics::s));
        x += stripWidth + (i == 0 ? metrics::l : stripGap);   // the master stands apart
    }

    addButton.setBounds (x + metrics::xs, metrics::s, 36, 36);
    content.setSize (juce::jmax (viewport.getMaximumVisibleWidth(), x + 36 + metrics::l), h);
}

void Mixer::projectStructureChanged()
{
    rebuild();
}

void Mixer::projectSelectionChanged()
{
    for (auto* s : strips)
        s->refresh();

    // Bring a newly selected strip into view.
    for (auto* s : strips)
        if (s->isSelected())
            scrollToShow (*s);
}

void Mixer::scrollToShow (Strip& s)
{
    const auto view = viewport.getViewArea();

    if (s.getX() < view.getX())
        viewport.setViewPosition (juce::jmax (0, s.getX() - metrics::s), 0);
    else if (s.getRight() > view.getRight())
        viewport.setViewPosition (s.getRight() + metrics::s - view.getWidth(), 0);
}

void Mixer::timerCallback()
{
    for (auto* s : strips)
        s->refresh();
}

void Mixer::startRenamingSelected()
{
    for (auto* s : strips)
        if (s->isSelected())
            s->startRenaming();
}

bool Mixer::keyPressed (const juce::KeyPress& key)
{
    auto& p = session.project();

    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (auto* insert = p.getSelectedMixerTrack())
        {
            p.beginUndoStep();
            p.removeInsert (*insert);
            return true;
        }
    }

    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        // Move the selection along the strips.
        int index = 0;
        for (int i = 0; i < strips.size(); ++i)
            if (strips[i]->isSelected())
                index = i;

        index = juce::jlimit (0, strips.size() - 1, index + (key == juce::KeyPress::leftKey ? -1 : 1));
        if (auto* s = strips[index])
            p.setSelectedMixerTrack (s->getInsert());   // scrolled into view on the notification
        return true;
    }

    return false;
}

void Mixer::mouseDown (const juce::MouseEvent&)
{
    grabKeyboardFocus();
}

void Mixer::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);

    // The tool column on the right (full screen).
    g.setColour (c.separator);
    g.fillRect (viewport.getRight(), 0, 1, getHeight());
}

void Mixer::resized()
{
    auto r = getLocalBounds();
    auto tools = r.removeFromRight (toolColumnWidth);
    fullScreenButton.setBounds (tools.removeFromTop (28 + 2 * metrics::s).withSizeKeepingCentre (28, 26));
    viewport.setBounds (r);
    layoutStrips();
}

void Mixer::setFullScreenShown (bool isFullScreen)
{
    fullScreenButton.setIcon (isFullScreen ? "minimize-2" : "maximize-2");
    fullScreenButton.setTooltip (isFullScreen ? "Leave full screen (Ctrl+Shift+F9)" : "Full screen mixer (Ctrl+Shift+F9)");
}

} // namespace tune::ui
