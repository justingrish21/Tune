#include "Mixer.h"
#include "ui/controls/ColourMenu.h"
#include "engine/Music.h"
#include "engine/EffectChains.h"
#include "ui/controls/Fader.h"
#include "ui/controls/Knob.h"
#include "ui/controls/LevelMeter.h"
#include "ui/design/Theme.h"
#include "ui/controls/ParameterMenu.h"
#include "ui/design/Fonts.h"
#include "ui/design/PanelChrome.h"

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
                     public juce::SettableTooltipClient,
                     public juce::DragAndDropTarget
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
        fader.onPopupMenu = [this] { if (auto* vp = volumePlugin()) showParameterMenu (fader, *vp->volParam); };
        fader.setTooltip ("Volume");
        addAndMakeVisible (fader);

        pan.bipolar = true;
        pan.defaultValue = 0.5f;
        pan.format = [] (float v) { return music::formatPan (v * 2.0f - 1.0f); };
        pan.onEditStart = [this] { select(); project().beginUndoStep(); };
        pan.onPopupMenu = [this] { if (auto* vp = volumePlugin()) showParameterMenu (pan, *vp->panParam); };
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
        constexpr float radius = 12.0f;

        // The selected insert wears the blue tint; the one the selected channel plays into an outline.
        if (selected || isMouseOver (true) || dropHover)
        {
            g.setColour (selected || dropHover ? c.accentSubtle : c.controlHover.withAlpha (0.6f));
            g.fillRoundedRectangle (r, radius);
        }

        if (dropHover)
        {
            // An effect chain is about to land here.
            g.setColour (c.accent);
            g.drawRoundedRectangle (r.reduced (1.0f), radius, 2.0f);
        }
        else if (selected || isSelectedChannelsOutput())
        {
            g.setColour (c.accent.withAlpha (selected ? 0.5f : 0.35f));
            g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
        }

        // The number, recessed.
        const auto numberFont = fonts::monoMedium (fonts::caption);
        const auto numberWidth = juce::jmax (26.0f, juce::GlyphArrangement::getStringWidth (numberFont, number) + 14.0f);
        const auto pill = numberArea.toFloat().withSizeKeepingCentre (numberWidth, (float) numberArea.getHeight());
        chrome::fillWell (g, pill, pill.getHeight() * 0.5f);
        g.setColour (c.textSecondary);
        g.setFont (numberFont);
        g.drawText (number, pill, juce::Justification::centred, false);

        // The level in dB, in mono.
        g.setColour (c.textSecondary);
        fonts::drawTabular (g, music::formatDb (volumeDb), fonts::mono (fonts::caption), dbArea.toFloat(), juce::Justification::centred);

        // The colour chip, and under it a dot for each channel routed here in its colour.
        auto chip = chipArea.toFloat();
        g.setColour (colour);
        g.fillRoundedRectangle (chip.removeFromTop (6.0f), 3.0f);

        if (! routedColours.isEmpty())
        {
            chip.removeFromTop (3.0f);
            const auto dot = 5.0f, gap = 2.0f;
            const auto count = juce::jmin (routedColours.size(), (int) ((chip.getWidth() + gap) / (dot + gap)));
            auto x = chip.getCentreX() - ((float) count * (dot + gap) - gap) * 0.5f;

            for (int i = 0; i < count; ++i, x += dot + gap)
            {
                g.setColour (routedColours[i]);
                g.fillEllipse (x, chip.getY(), dot, dot);
            }
        }
    }

    void resized() override
    {
        // Top to bottom: number, pan, meter and fader, level, mute and solo, name, colour chip.
        auto r = getLocalBounds().reduced (metrics::xs, metrics::s);
        numberArea = r.removeFromTop (20);
        r.removeFromTop (metrics::s);
        pan.setBounds (r.removeFromTop (30).withSizeKeepingCentre (30, 30));
        r.removeFromTop (metrics::s);

        chipArea = r.removeFromBottom (14).reduced (metrics::s, 0);
        r.removeFromBottom (metrics::xs);
        nameLabel.setBounds (r.removeFromBottom (18));
        r.removeFromBottom (metrics::xs);

        if (insert != nullptr)
        {
            auto b = r.removeFromBottom (24).withSizeKeepingCentre (52, 24);
            muteButton.setBounds (b.removeFromLeft (26));
            soloButton.setBounds (b.removeFromLeft (26));
            r.removeFromBottom (metrics::xs);
        }

        dbArea = r.removeFromBottom (16);
        r.removeFromBottom (metrics::xs);

        auto middle = r.withSizeKeepingCentre (10 + 8 + 24, r.getHeight());
        meter.setBounds (middle.removeFromLeft (10).reduced (0, 6));
        middle.removeFromLeft (8);
        fader.setBounds (middle.removeFromLeft (24));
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

    //==============================================================================
    // Effect chains dragged from the browser land on the strip they're dropped on.
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        return chains::fileFromDragDescription (d.description.toString()) != juce::File();
    }

    void itemDragEnter (const SourceDetails&) override   { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override    { dropHover = false; repaint(); }

    void itemDropped (const SourceDetails& d) override
    {
        dropHover = false;
        repaint();
        select();

        auto& list = insert != nullptr ? insert->pluginList : project().getEdit().getMasterPluginList();
        owner.actions.applyEffectChain (chains::fileFromDragDescription (d.description.toString()), &list);
    }

private:
    Mixer& owner;
    te::AudioTrack::Ptr insert;
    bool dropHover = false;
    LevelMeter meter;
    Fader fader;
    Knob pan;
    juce::Label nameLabel;
    IconButton muteButton { "volume-2", "Mute" };
    IconButton soloButton { "headphones", "Solo" };
    juce::Rectangle<int> numberArea, dbArea, chipArea;
    juce::String number;
    juce::Colour colour;
    juce::Array<juce::Colour> routedColours;
    float volumeDb = 0.0f;
    bool wasSelected = false, wasOutput = false;

    Project& project() const    { return owner.session.project(); }

    /// The fader and pan's plugin: the insert's, or the master's.
    te::VolumeAndPanPlugin* volumePlugin() const
    {
        return insert != nullptr ? insert->getVolumePlugin() : project().getEdit().getMasterVolumePlugin().get();
    }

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
Mixer::Mixer (Session& s, AppActions& a) : session (s), actions (a), effectWell (s, a, true)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    effectViewport.setViewedComponent (&effectWell, false);
    effectViewport.setScrollBarsShown (true, false);
    effectViewport.setScrollBarThickness (8);
    addAndMakeVisible (effectViewport);

    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::never);
    addAndMakeVisible (viewport);

    addButton.setStyle (IconButton::Style::plain);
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
    addAndMakeVisible (addButton);   // a header tool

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
    int x = 0;

    for (int i = 0; i < strips.size(); ++i)
    {
        strips[i]->setBounds (x, metrics::s, stripWidth, juce::jmax (0, h - 2 * metrics::s));
        x += stripWidth + (i == 0 ? metrics::l : stripGap);   // the master stands apart
    }

    content.setSize (juce::jmax (viewport.getMaximumVisibleWidth(), x + metrics::s), h);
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

    const auto inserts = session.project().getInserts().size();
    chrome::drawPaneTitle (g, headerArea.reduced (metrics::l, 0), "Mixer",
                           inserts == 0 ? juce::String() : juce::String (inserts));

    // The effect well.
    if (! wellArea.isEmpty())
        chrome::fillWell (g, wellArea.toFloat());
}

void Mixer::resized()
{
    auto r = getLocalBounds();
    headerArea = r.removeFromTop (metrics::paneHeaderHeight);

    // Header: title and count, then Add Insert; full screen at the right.
    auto header = headerArea.reduced (metrics::l, 0);
    fullScreenButton.setBounds (header.removeFromRight (28).withSizeKeepingCentre (28, 26));
    header.removeFromLeft (chrome::paneTitleWidth ("Mixer", "00") + metrics::m);
    addButton.setBounds (header.removeFromLeft (28).withSizeKeepingCentre (28, 26));

    r = r.reduced (metrics::l, 0).withTrimmedBottom (metrics::l);

    // The effect well on the right, when there's room for strips beside it.
    const int wellWidth = r.getWidth() > 640 ? 260 : 0;
    wellArea = r.removeFromRight (wellWidth);
    effectViewport.setVisible (wellWidth > 0);

    if (wellWidth > 0)
    {
        r.removeFromRight (metrics::m);
        effectViewport.setBounds (wellArea.reduced (metrics::xs, metrics::s));
        effectWell.fitToViewport();
    }

    viewport.setBounds (r);
    layoutStrips();
}

void Mixer::setFullScreenShown (bool isFullScreen)
{
    fullScreenButton.setIcon (isFullScreen ? "minimize-2" : "maximize-2");
    fullScreenButton.setTooltip (isFullScreen ? "Leave full screen (Ctrl+Shift+F9)" : "Full screen mixer (Ctrl+Shift+F9)");
}

} // namespace tune::ui
