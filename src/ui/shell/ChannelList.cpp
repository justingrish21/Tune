#include "ChannelList.h"
#include "engine/Music.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"
#include "ui/panels/PluginWindow.h"
#include "SampleBrowser.h"
#include "Mixer.h"
#include "app/CommandIDs.h"

namespace tune::ui
{
static constexpr int rowHeight = 56;
static constexpr int nameWidth = 150;
static constexpr int minStepWidth = 14, maxStepWidth = 30;
/// Row width taken by everything left of the steps, plus margins.
static constexpr int fixedRowWidth = 8 + 4 + 8 + 28 + 28 + 8 + 30 + 4 + 30 + 12 + nameWidth + 8 + 6 + 8 + 28 + 12 + 16;
static constexpr int headerHeight = 48;

//==============================================================================
/**
    A channel's steps in the rack: one cell per sixteenth note of the pattern, grouped by
    beat. Click toggles a step; drag paints the same state across; right-click/drag erases.
    A whole click or drag undoes in one go.

    When the channel's notes in the pattern are more than steps (other pitches, lengths or
    off-grid timing from the piano roll), it shows them in miniature instead, like FL Studio;
    clicking that opens the piano roll.
*/
class ChannelList::StepStrip  : public juce::Component,
                               public juce::SettableTooltipClient
{
public:
    StepStrip (Session& s, AppActions& a, te::AudioTrack& t) : session (s), actions (a), track (&t)
    {
        setRepaintsOnMouseActivity (false);
        refresh();
    }

    /// Re-reads the steps from the project (after note, length or time signature changes).
    void refresh()
    {
        auto& p = session.project();
        std::vector<bool> now ((size_t) p.getPatternSteps());
        std::vector<Mini> notesNow;
        bool stepsOnly = true;

        if (auto* clip = p.getPatternClip (*track))
        {
            const auto step = p.getStepLength().inBeats();

            for (auto* n : clip->getSequence().getNotes())
            {
                const auto start = n->getStartBeat().inBeats();
                const auto index = (int) std::round (start / step);
                notesNow.push_back ({ start, n->getLengthBeats().inBeats(), n->getNoteNumber() });

                if (std::abs (start - index * step) > 1.0e-4 || n->getNoteNumber() != Project::defaultStepNote
                     || std::abs (n->getLengthBeats().inBeats() - step) > 1.0e-4)
                    stepsOnly = false;
                else if (juce::isPositiveAndBelow (index, (int) now.size()))
                    now[(size_t) index] = true;
            }
        }

        const auto perBeat = p.getStepsPerBeat();
        const auto perBar = p.getStepsPerBar();
        const auto beats = p.getPatternLengthBeats();

        if (now != on || perBeat != stepsPerBeat || perBar != stepsPerBar || colour != track->getColour()
             || stepsOnly != showSteps || notesNow != mini || beats != lengthBeats)
        {
            // A drag that started on a longer pattern must not carry its old step over.
            if (now.size() != on.size())
                lastStep = -1;

            on = std::move (now);
            mini = std::move (notesNow);
            showSteps = stepsOnly;
            lengthBeats = beats;
            stepsPerBeat = perBeat;
            stepsPerBar = perBar;
            colour = track->getColour();
            setTooltip (showSteps ? juce::String() : "Notes from the piano roll: click to edit them there (F7)");
            setMouseCursor (showSteps ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
            repaint();
        }
    }

    void setPlayingStep (int step)
    {
        if (step == playing)
            return;

        repaint (cellBounds (playing).expanded (1));
        playing = step;
        repaint (cellBounds (playing).expanded (1));
    }

    void paint (juce::Graphics& g) override
    {
        if (showSteps)
            paintSteps (g);
        else
            paintPreview (g);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! showSteps)
        {
            session.project().setSelectedChannel (track.get());
            actions.showPianoRoll();
            return;
        }

        const auto step = stepAt (e.x);

        if (step < 0)
            return;

        paintValue = ! e.mods.isPopupMenu() && ! on[(size_t) step];
        lastStep = step;
        session.project().beginUndoStep();
        set (step);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! showSteps || on.empty())
            return;

        const auto step = juce::jlimit (0, (int) on.size() - 1, stepAt (juce::jlimit (0, getWidth() - 1, e.x)));

        if (lastStep < 0 || step == lastStep)
            return;

        // Fill every step the mouse passed over, so a fast drag doesn't skip any.
        for (int s = juce::jmin (step, lastStep); s <= juce::jmax (step, lastStep); ++s)
            set (s);

        lastStep = step;
    }

    void mouseUp (const juce::MouseEvent&) override   { lastStep = -1; }

private:
    struct Mini
    {
        double start, length;
        int pitch;
        bool operator== (const Mini& o) const  { return start == o.start && length == o.length && pitch == o.pitch; }
        bool operator!= (const Mini& o) const  { return ! operator== (o); }
    };

    Session& session;
    AppActions& actions;
    te::AudioTrack::Ptr track;
    std::vector<bool> on;
    std::vector<Mini> mini;
    bool showSteps = true;
    double lengthBeats = 4.0;
    int stepsPerBeat = 4, stepsPerBar = 16, playing = -1, lastStep = -1;
    bool paintValue = true;
    juce::Colour colour;

    void paintSteps (juce::Graphics& g)
    {
        const auto& c = colours();

        for (int i = 0; i < (int) on.size(); ++i)
        {
            auto cell = cellBounds (i).toFloat();

            if (! g.clipRegionIntersects (cell.getSmallestIntegerContainer()))
                continue;

            const bool oddBeat = (i / juce::jmax (1, stepsPerBeat)) % 2 == 1;

            if (on[(size_t) i])
                g.setColour (colour);
            else
                g.setColour (oddBeat ? c.controlHover : c.control);

            g.fillRoundedRectangle (cell, metrics::radiusSmall);

            if (i == playing)
            {
                g.setColour (on[(size_t) i] ? juce::Colours::white.withAlpha (0.45f) : c.textTertiary.withAlpha (0.45f));
                g.fillRoundedRectangle (cell, metrics::radiusSmall);
            }
        }
    }

    void paintPreview (juce::Graphics& g)
    {
        const auto& c = colours();
        auto area = getLocalBounds().toFloat().reduced (1.0f, 4.0f);
        g.setColour (c.control);
        g.fillRoundedRectangle (area, metrics::radiusSmall);

        // Bar lines.
        const auto barBeats = lengthBeats / juce::jmax (1.0, (double) on.size() / juce::jmax (1, stepsPerBar));
        g.setColour (c.separator);
        for (double b = barBeats; b < lengthBeats - 1.0e-6; b += barBeats)
            g.fillRect ((float) (area.getX() + area.getWidth() * b / lengthBeats), area.getY(), 1.0f, area.getHeight());

        int lowest = 127, highest = 0;
        for (auto& n : mini)
        {
            lowest = juce::jmin (lowest, n.pitch);
            highest = juce::jmax (highest, n.pitch);
        }

        const auto inner = area.reduced (2.0f, 4.0f);
        const auto range = (float) juce::jmax (12, highest - lowest + 1);
        const auto rowH = juce::jmax (1.5f, inner.getHeight() / range);
        const auto bottomPitch = (float) lowest - (range - (float) (highest - lowest + 1)) * 0.5f;
        g.setColour (colour);

        for (auto& n : mini)
        {
            if (n.start >= lengthBeats)
                continue;

            const auto x = inner.getX() + inner.getWidth() * (float) (n.start / lengthBeats);
            const auto w = juce::jmax (2.0f, inner.getWidth() * (float) (juce::jmin (n.length, lengthBeats - n.start) / lengthBeats) - 1.0f);
            const auto y = inner.getBottom() - ((float) n.pitch - bottomPitch + 1.0f) * inner.getHeight() / range;
            g.fillRoundedRectangle (x, y, w, rowH, 1.0f);
        }

        if (playing >= 0 && ! on.empty())
        {
            g.setColour (c.textPrimary.withAlpha (0.6f));
            g.fillRect (inner.getX() + inner.getWidth() * (float) playing / (float) on.size(), area.getY(), 1.5f, area.getHeight());
        }
    }

    float cellWidth() const     { return on.empty() ? 0.0f : (float) getWidth() / (float) on.size(); }

    juce::Rectangle<int> cellBounds (int step) const
    {
        if (! juce::isPositiveAndBelow (step, (int) on.size()))
            return {};

        if (! showSteps)
            return getLocalBounds();

        const auto w = cellWidth();
        // A wider gap at each bar line, so bars read at a glance.
        const auto gapLeft = (step % juce::jmax (1, stepsPerBar) == 0 && step > 0) ? 3.0f : 1.0f;
        return juce::Rectangle<float> (w * (float) step + gapLeft, 4.0f, w - gapLeft - 1.0f, (float) getHeight() - 8.0f)
                   .getSmallestIntegerContainer();
    }

    int stepAt (int x) const
    {
        const auto w = cellWidth();
        const auto step = w > 0.0f ? (int) ((float) x / w) : -1;
        return juce::isPositiveAndBelow (step, (int) on.size()) ? step : -1;
    }

    void set (int step)
    {
        if (! juce::isPositiveAndBelow (step, (int) on.size()) || on[(size_t) step] == paintValue)
            return;

        on[(size_t) step] = paintValue;  // show it now; the project confirms on its next notification
        repaint (cellBounds (step).expanded (1));
        session.project().setStep (*track, step, paintValue);
    }
};

//==============================================================================
/** The mixer track a channel plays into ("M" or the insert's number), as on FL's channel
    rack. Click to pick another. */
class RouteBox  : public juce::Component,
                  public juce::SettableTooltipClient
{
public:
    std::function<void()> onClick;

    void setText (const juce::String& t, juce::Colour c)
    {
        if (t != text || c != colour)
        {
            text = t;
            colour = c;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (isMouseOver() ? c.controlHover : c.sunken);
        g.fillRoundedRectangle (r, metrics::radiusSmall);
        g.setColour (colour.withAlpha (0.9f));
        g.fillRoundedRectangle (r.removeFromBottom (2.0f).reduced (4.0f, 0.0f), 1.0f);
        g.setColour (c.textSecondary);
        g.setFont (fonts::semibold (fonts::caption));
        g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }
    void mouseDown (const juce::MouseEvent&) override   { if (onClick) onClick(); }

private:
    juce::String text;
    juce::Colour colour;
};

//==============================================================================
class ChannelList::Row  : public juce::Component
{
public:
    Row (ChannelList& o, te::AudioTrack& t)
        : owner (o), track (&t), audio (Project::isAudioTrack (t)), steps (o.session, o.actions, t)
    {
        muteButton.setClickingTogglesState (false);
        muteButton.setOnColour (colours().warning);
        muteButton.onClick = [this] { track->setMute (! track->isMuted (false)); refresh(); };
        addAndMakeVisible (muteButton);

        soloButton.setOnColour (colours().accent);
        soloButton.onClick = [this] { track->setSolo (! track->isSolo (false)); refresh(); };
        addAndMakeVisible (soloButton);

        nameLabel.setFont (fonts::semibold (fonts::body));
        nameLabel.setEditable (false, true, false);
        nameLabel.setMinimumHorizontalScale (1.0f);
        nameLabel.setInterceptsMouseClicks (false, false); // the row handles clicks; F2 / double-click edit
        nameLabel.onTextChange = [this]
        {
            auto newName = nameLabel.getText().trim();
            auto& p = project();

            if (newName.isNotEmpty() && newName != track->getName())
            {
                p.beginUndoStep();
                p.renameChannel (*track, newName);
            }

            nameLabel.setText (track->getName(), juce::dontSendNotification);
        };
        // When the editor closes (Return/Escape), give the keyboard back to the list so shortcuts
        // keep working. If the user clicked somewhere else, leave focus where they put it.
        nameLabel.onEditorHide = [this]
        {
            auto* focused = juce::Component::getCurrentlyFocusedComponent();

            if (focused == nullptr || focused == &nameLabel || nameLabel.isParentOf (focused))
                if (auto* list = findParentComponentOfClass<ChannelList>())
                    list->grabKeyboardFocus();
        };
        addAndMakeVisible (nameLabel);

        if (auto* lm = track->getLevelMeterPlugin())
            meter.setSource (&lm->measurer, lm);
        addAndMakeVisible (meter);

        volume.defaultValue = te::decibelsToVolumeFaderPosition (0.0f);
        volume.getValue = [this] { return te::decibelsToVolumeFaderPosition (project().getChannelVolumeDb (*track)); };
        volume.setValue = [this] (float pos) { project().setChannelVolumeDb (*track, te::volumeFaderPositionToDB (pos)); };
        volume.format = [] (float pos) { return music::formatDb (te::volumeFaderPositionToDB (pos)); };
        volume.onEditStart = [this] { project().beginUndoStep(); };
        volume.setTooltip ("Volume");
        addAndMakeVisible (volume);

        pan.bipolar = true;
        pan.defaultValue = 0.5f;
        pan.getValue = [this] { return (project().getChannelPan (*track) + 1.0f) * 0.5f; };
        pan.setValue = [this] (float v) { project().setChannelPan (*track, v * 2.0f - 1.0f); };
        pan.format = [] (float v) { return music::formatPan (v * 2.0f - 1.0f); };
        pan.onEditStart = [this] { project().beginUndoStep(); };
        pan.setTooltip ("Pan");
        addAndMakeVisible (pan);

        route.onClick = [this]
        {
            select();
            showChannelOutputMenu (owner.session, owner.actions, *track, route);
        };
        addAndMakeVisible (route);

        if (audio)
        {
            // An audio track: an arm button where a channel has its instrument and steps.
            armButton.setClickingTogglesState (false);
            armButton.setOnColour (colours().danger);
            armButton.onClick = [this] { toggleArmed(); };
            addAndMakeVisible (armButton);
        }
        else
        {
            windowButton.onClick = [this] { openInstrument(); };
            addAndMakeVisible (windowButton);
            addAndMakeVisible (steps);
        }

        refresh();
    }

    ~Row() override
    {
        meter.setSource (nullptr);
    }

    te::AudioTrack& getTrack() const    { return *track; }
    StepStrip& getSteps()               { return steps; }
    bool isAudio() const                { return audio; }

    bool isSelected() const
    {
        auto& p = project();
        return audio ? p.getSelectedAudioTrack() == track.get()
                     : p.getSelectedAudioTrack() == nullptr && p.getSelectedChannel() == track.get();
    }

    void select()
    {
        if (audio)  project().setSelectedAudioTrack (track.get());
        else        project().setSelectedChannel (track.get());
    }

    void toggleArmed()
    {
        auto& p = project();
        p.setArmedTrack (p.getArmedTrack() == track.get() ? nullptr : track.get());
        refresh();
    }

    void refresh()
    {
        const bool muted = track->isMuted (false);
        muteButton.setToggleState (muted, juce::dontSendNotification);
        muteButton.setIcon (muted ? "volume-x" : "volume-2");
        soloButton.setToggleState (track->isSolo (false), juce::dontSendNotification);

        if (! nameLabel.isBeingEdited() && nameLabel.getText() != track->getName())
            nameLabel.setText (track->getName(), juce::dontSendNotification);

        auto* instrument = audio ? nullptr : project().getInstrument (*track);
        juce::String newDetail;
        bool missing = false;

        if (audio)
        {
            const bool armed = project().getArmedTrack() == track.get();
            armButton.setToggleState (armed, juce::dontSendNotification);
            int clips = 0;

            for (auto* c : track->getClips())
                clips += dynamic_cast<te::WaveAudioClip*> (c) != nullptr ? 1 : 0;

            newDetail = "Audio" + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (clips) + (clips == 1 ? " clip" : " clips");

            if (armed)
                newDetail << juce::String::fromUTF8 ("  \xc2\xb7  ") << "armed";

            const auto effects = project().getEffects (*track).size();
            if (effects > 0)
                newDetail << juce::String::fromUTF8 ("  \xc2\xb7  ") << effects << (effects == 1 ? " effect" : " effects");
        }
        else if (instrument == nullptr)
        {
            newDetail = "No instrument";
        }
        else
        {
            missing = ! TuneUIBehaviour::hasEditor (*instrument);
            newDetail = missing ? "Couldn't load " + instrument->getName() : instrument->getName();
            const auto effects = project().getEffects (*track).size();
            if (effects > 0)
                newDetail << juce::String::fromUTF8 ("  \xc2\xb7  ") << effects << (effects == 1 ? " effect" : " effects");
        }

        if (project().isChannelFrozen (*track))
            newDetail = "Frozen" + juce::String::fromUTF8 ("  \xc2\xb7  ") + newDetail;

        windowButton.setEnabled (instrument != nullptr && ! missing);

        auto* insert = project().getChannelInsert (*track);
        route.setText (mixerTrackNumber (project(), insert), insert != nullptr ? insert->getColour() : colours().textTertiary);
        const auto routeTip = "Plays into " + (insert != nullptr ? insert->getName() : juce::String ("the master")) + " (click to change)";
        if (routeTip != route.getTooltip())
            route.setTooltip (routeTip);

        if (newDetail != detail || missing != instrumentMissing || colour != track->getColour())
        {
            detail = newDetail;
            instrumentMissing = missing;
            colour = track->getColour();
            steps.refresh();
            repaint();
        }

        volume.refresh();
        pan.refresh();
    }

    void startRenaming()
    {
        nameLabel.showEditor();
    }

    void openInstrument()
    {
        // Building the editor can run the plugin's own event loop, during which this row may be
        // rebuilt away: use nothing of it afterwards.
        if (te::Plugin::Ptr instrument = project().getInstrument (*track))
        {
            auto& appActions = owner.actions;

            if (! TuneUIBehaviour::showEditor (*instrument))
                appActions.flash (instrument->getName() + " has no window to show.");
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto r = getLocalBounds().toFloat().reduced (metrics::s, 2.0f);
        const bool selected = isSelected();

        g.setColour (selected ? c.accentSubtle : isMouseOver (true) ? c.controlHover.withAlpha (0.45f) : c.surface);
        g.fillRoundedRectangle (r, metrics::radius);

        if (selected)
        {
            g.setColour (c.accent.withAlpha (0.6f));
            g.drawRoundedRectangle (r.reduced (0.5f), metrics::radius, 1.0f);
        }

        // Colour tab
        g.setColour (colour);
        g.fillRoundedRectangle (r.removeFromLeft (4.0f).reduced (0.0f, 8.0f), 2.0f);

        g.setColour (instrumentMissing ? c.danger : c.textSecondary);
        g.setFont (fonts::regular (fonts::caption));
        g.drawText (detail, detailArea, juce::Justification::topLeft, true);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (metrics::s, 2).withTrimmedLeft (4 + metrics::s).withTrimmedRight (metrics::s);
        const int cy = r.getCentreY();

        // FL's channel rack order: mute/solo, pan and volume, name, then the steps.
        muteButton.setBounds (r.removeFromLeft (28).withSizeKeepingCentre (28, 28));
        soloButton.setBounds (r.removeFromLeft (28).withSizeKeepingCentre (28, 28));
        r.removeFromLeft (metrics::s);
        pan.setBounds (r.removeFromLeft (30).withSizeKeepingCentre (30, 30));
        r.removeFromLeft (metrics::xs);
        volume.setBounds (r.removeFromLeft (30).withSizeKeepingCentre (30, 30));
        r.removeFromLeft (metrics::s);
        route.setBounds (r.removeFromLeft (24).withSizeKeepingCentre (24, 20));
        r.removeFromLeft (metrics::m);

        auto nameArea = r.removeFromLeft (nameWidth);
        nameLabel.setBounds (nameArea.withHeight (20).withY (cy - 19).translated (-3, 0));
        detailArea = nameArea.withY (cy + 2).withHeight (16);
        r.removeFromLeft (metrics::s);
        meter.setBounds (r.removeFromLeft (6).reduced (0, 10));
        r.removeFromLeft (metrics::s);
        (audio ? static_cast<juce::Component&> (armButton) : windowButton).setBounds (r.removeFromLeft (28).withSizeKeepingCentre (28, 28));
        r.removeFromLeft (metrics::m);

        const auto numSteps = juce::jmax (1, owner.session.project().getPatternSteps());
        steps.setBounds (r.withWidth (juce::jmin (r.getWidth(), numSteps * maxStepWidth)));
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        select();
        owner.grabKeyboardFocus();

        if (e.mods.isPopupMenu())
            showMenu();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (nameLabel.getBounds().contains (e.getPosition()))
            startRenaming();
        else if (! audio)
            openInstrument();
    }

private:
    ChannelList& owner;
    te::AudioTrack::Ptr track;
    const bool audio;
    IconButton muteButton { "volume-2", "Mute (Alt+M)" };
    IconButton soloButton { "headphones", "Solo (Alt+S)" };
    RouteBox route;
    IconButton windowButton { "app-window", "Show the instrument's window (Return)" };
    IconButton armButton { "mic", "Arm for recording: Record (Alt+R) records into this track" };
    juce::Label nameLabel;
    LevelMeter meter { true };
    Knob volume;
    StepStrip steps;
    Knob pan;
    juce::String detail;
    bool instrumentMissing = false;
    juce::Colour colour;
    juce::Rectangle<int> detailArea;

    Project& project() const    { return owner.session.project(); }

    void showMenu()
    {
        juce::PopupMenu colourMenu;
        for (auto col : Project::getChannelPalette())
        {
            juce::PopupMenu::Item item;
            item.text = juce::String();
            item.colour = col;
            item.isTicked = track->getColour() == col;
            item.action = [this, col] { project().beginUndoStep(); project().setChannelColour (*track, col); };

            // A swatch as the item's icon.
            auto swatch = std::make_unique<juce::DrawablePath>();
            juce::Path p;
            p.addRoundedRectangle (0.0f, 0.0f, 14.0f, 14.0f, 3.0f);
            swatch->setPath (p);
            swatch->setFill (col);
            item.image = std::move (swatch);
            item.text = "     ";
            colourMenu.addItem (std::move (item));
        }

        juce::PopupMenu m;

        if (audio)
        {
            m.addItem ("Arm for Recording", true, project().getArmedTrack() == track.get(), [this] { toggleArmed(); });
            m.addItem ("Rename", [this] { startRenaming(); });
            m.addSubMenu ("Colour", colourMenu);
            m.addSeparator();
            m.addItem ("Route to New Insert", [&acts = owner.actions] { acts.runCommand (commands::routeToNewInsert); });
        }
        else
        {
            auto* instrument = project().getInstrument (*track);
            m.addItem ("Show Instrument Window", instrument != nullptr && TuneUIBehaviour::hasEditor (*instrument),
                       false, [this] { openInstrument(); });
            m.addItem ("Piano Roll", [this] { project().setSelectedChannel (track.get()); owner.actions.showPianoRoll(); });
            m.addItem ("Rename", [this] { startRenaming(); });
            m.addSubMenu ("Colour", colourMenu);
            m.addItem ("Clone Channel", [this]
            {
                project().beginUndoStep();
                project().cloneChannel (*track); // may rebuild the rows: nothing after this touches the row
            });
            m.addSeparator();
            {
                // These act on the selected channel: this one (selected on the click that opened the menu).
                auto& acts = owner.actions;
                m.addItem (project().isChannelFrozen (*track) ? "Unfreeze" : "Freeze", [&acts] { acts.runCommand (commands::freezeChannel); });
                m.addItem ("Bounce Pattern to Sampler", [&acts] { acts.runCommand (commands::bounceChannel); });
                m.addItem ("Route to New Insert", [&acts] { acts.runCommand (commands::routeToNewInsert); });
            }
        }
        m.addSeparator();
        m.addItem ("Mute", true, track->isMuted (false), [this] { track->setMute (! track->isMuted (false)); refresh(); });
        m.addItem ("Solo", true, track->isSolo (false), [this] { track->setSolo (! track->isSolo (false)); refresh(); });
        m.addSeparator();
        m.addItem (audio ? "Delete Audio Track and Its Clips" : "Delete Channel", [this]
        {
            juce::Component::SafePointer<ChannelList> list (&owner);
            juce::WeakReference<Project> proj (&project());
            const auto id = track->itemID;
            // Deleting rebuilds the rows (including this one), so do it after the menu has gone.
            // Found again by ID: holding the track could outlive its project.
            juce::MessageManager::callAsync ([list, proj, id]
            {
                if (list == nullptr || proj == nullptr)
                    return;

                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), id)))
                {
                    proj->beginUndoStep();
                    proj->removeChannel (*t);
                }
            });
        });

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition()); // closes if this goes away
    }
};

//==============================================================================
ChannelList::ChannelList (Session& s, AppActions& a) : session (s), actions (a)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    addButton.setLabel ("Add Instrument");
    addButton.onClick = [this] { actions.showAddInstrumentMenu (&addButton); };
    addAndMakeVisible (addButton);

    viewport.setViewedComponent (&rowHolder, false);
    viewport.setScrollBarsShown (true, true);
    viewport.setWantsKeyboardFocus (false);
    addAndMakeVisible (viewport);

    session.addListener (this);
    attach();
    startTimerHz (10);
}

ChannelList::~ChannelList()
{
    rows.clear();
    session.project().removeListener (this);
    session.removeListener (this);
}

void ChannelList::attach()
{
    session.project().addListener (this);
    rebuild();
}

void ChannelList::sessionProjectAboutToChange()
{
    rows.clear();
    session.project().removeListener (this);
}

void ChannelList::sessionProjectChanged()
{
    session.project().removeListener (this);
    attach();
}

void ChannelList::rebuild()
{
    // Instrument channels, then audio tracks (FL's audio clip channels).
    auto channels = session.project().getChannels();
    channels.addArray (session.project().getAudioTracks());
    bool same = channels.size() == rows.size();

    for (int i = 0; same && i < channels.size(); ++i)
        same = &rows[i]->getTrack() == channels[i];

    if (same)
    {
        for (auto* row : rows)
            row->refresh();
    }
    else
    {
        rows.clear();

        for (auto* t : channels)
            rowHolder.addAndMakeVisible (rows.add (new Row (*this, *t)));

        layoutRows();
    }

    repaint();
}

void ChannelList::projectSelectionChanged()
{
    for (auto* row : rows)
        row->repaint();

    scrollToSelected();
}

void ChannelList::projectNotesChanged()
{
    for (auto* row : rows)
        row->getSteps().refresh();
}

void ChannelList::projectTransportSettingsChanged()
{
    // Loop length or time signature may have changed the number of steps.
    layoutRows();

    for (auto* row : rows)
    {
        row->resized();
        row->getSteps().refresh();
    }
}

void ChannelList::updatePlayingStep()
{
    const auto step = session.project().getPlayingStep();

    if (step == playingStep)
        return;

    playingStep = step;

    for (auto* row : rows)
        row->getSteps().setPlayingStep (step);
}

void ChannelList::scrollToSelected()
{
    for (auto* row : rows)
    {
        if (row->isSelected())
        {
            auto b = row->getBounds();
            auto view = viewport.getViewArea();

            if (b.getY() < view.getY())
                viewport.setViewPosition (0, b.getY());
            else if (b.getBottom() > view.getBottom())
                viewport.setViewPosition (0, b.getBottom() - view.getHeight());
        }
    }
}

void ChannelList::startRenamingSelected()
{
    for (auto* row : rows)
        if (row->isSelected())
        {
            scrollToSelected();
            row->startRenaming();
        }
}

void ChannelList::timerCallback()
{
    // Volume and pan aren't announced when they change (e.g. by undo), so rows poll them.
    for (auto* row : rows)
        row->refresh();
}

bool ChannelList::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::deleteKey) || key.isKeyCode (juce::KeyPress::backspaceKey))
    {
        auto& p = session.project();

        if (auto* t = p.getSelectedAudioTrack() != nullptr ? p.getSelectedAudioTrack() : p.getSelectedChannel())
        {
            p.beginUndoStep();
            p.removeChannel (*t);
            return true;
        }
    }

    return false;
}

void ChannelList::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.window);

    auto header = getLocalBounds().removeFromTop (headerHeight).reduced (metrics::l, 0);
    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    g.drawText ("Channel Rack", header, juce::Justification::centredLeft, false);

    if (! rows.isEmpty())
    {
        g.setColour (c.textTertiary);
        g.setFont (fonts::regular (fonts::body));
        const auto w = juce::GlyphArrangement::getStringWidth (fonts::semibold (fonts::title), "Channel Rack");
        g.drawText (juce::String (rows.size()), header.withTrimmedLeft ((int) w + metrics::s), juce::Justification::centredLeft, false);
    }

    if (rows.isEmpty())
    {
        auto area = getLocalBounds().withTrimmedTop (headerHeight).reduced (metrics::xl);
        auto block = area.withSizeKeepingCentre (juce::jmin (420, area.getWidth()), 150);

        icons::draw (g, "piano", block.removeFromTop (40).toFloat().withSizeKeepingCentre (36.0f, 36.0f), c.textTertiary);
        block.removeFromTop (metrics::m);
        g.setColour (c.textPrimary);
        g.setFont (fonts::semibold (fonts::title));
        g.drawText ("No channels yet", block.removeFromTop (22), juce::Justification::centred, false);
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText ("Click Add Instrument, or double-click an instrument in the browser. "
                          "Then play it with your computer keyboard or a MIDI keyboard.",
                          block.removeFromTop (44), juce::Justification::centred, 3);
    }
}

void ChannelList::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (headerHeight).reduced (metrics::l, 0);
    addButton.setBounds (header.removeFromRight (addButton.getIdealWidth (30)).withSizeKeepingCentre (addButton.getIdealWidth (30), 30));

    viewport.setBounds (r);
    layoutRows();
}

void ChannelList::layoutRows()
{
    // Steps never get narrower than minStepWidth: a long pattern scrolls sideways instead.
    const int needed = fixedRowWidth + session.project().getPatternSteps() * minStepWidth;
    const int w = juce::jmax (viewport.getMaximumVisibleWidth(), needed);
    int y = 0;

    for (auto* row : rows)
    {
        row->setBounds (0, y, w, rowHeight);
        y += rowHeight;
    }

    rowHolder.setSize (w, y + metrics::s);
}

//==============================================================================
ChannelList::Row* ChannelList::rowAt (juce::Point<int> p) const
{
    if (! viewport.getBounds().contains (p))
        return nullptr;

    // Samples drop onto instrument channels; an audio track's row is "below the channels".
    for (auto* row : rows)
        if (! row->isAudio() && getLocalArea (row, row->getLocalBounds()).contains (p))
            return row;

    return nullptr;
}

void ChannelList::setDropTarget (juce::Point<int> p)
{
    auto* row = rowAt (p);
    const auto id = row != nullptr ? row->getTrack().itemID : te::EditItemID();

    if (! dropping || id != dropChannel)
    {
        dropping = true;
        dropChannel = id;
        repaint();
    }
}

void ChannelList::clearDropTarget()
{
    if (dropping)
    {
        dropping = false;
        repaint();
    }
}

void ChannelList::dropSamples (const juce::Array<juce::File>& files, juce::Point<int> p)
{
    clearDropTarget();

    if (files.isEmpty())
        return;

    // The first sample replaces the sound of the channel it was dropped on; the rest (or all
    // of them, dropped below the channels) become new sampler channels.
    int first = 0;

    if (auto* row = rowAt (p))
    {
        actions.setChannelSample (row->getTrack().itemID, files[0]);
        first = 1;
    }

    for (int i = first; i < files.size(); ++i)
        actions.addSamplerChannel (files[i]);
}

bool ChannelList::isInterestedInDragSource (const SourceDetails& d)
{
    return sampleFromDragDescription (d.description) != juce::File();
}

void ChannelList::itemDropped (const SourceDetails& d)
{
    dropSamples ({ sampleFromDragDescription (d.description) }, d.localPosition.toInt());
}

bool ChannelList::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (SampleLibrary::isAudioFile (juce::File (f)))
            return true;

    return false;
}

void ChannelList::filesDropped (const juce::StringArray& paths, int x, int y)
{
    juce::Array<juce::File> files;

    for (auto& path : paths)
        if (SampleLibrary::isAudioFile (juce::File (path)))
            files.add (juce::File (path));

    dropSamples (files, { x, y });
}

void ChannelList::paintOverChildren (juce::Graphics& g)
{
    if (! dropping)
        return;

    const auto& c = colours();
    g.setColour (c.accent);

    Row* target = nullptr;
    for (auto* row : rows)
        if (row->getTrack().itemID == dropChannel)
            target = row;

    if (target != nullptr)
    {
        // Onto a channel: outline it.
        auto area = getLocalArea (target, target->getLocalBounds()).getIntersection (viewport.getBounds());
        g.drawRoundedRectangle (area.toFloat().reduced (1.5f), metrics::radius, 2.0f);
    }
    else
    {
        // Below the channels: a new one.
        auto area = viewport.getBounds().reduced (metrics::s);
        g.drawRoundedRectangle (area.toFloat(), metrics::radiusLarge, 2.0f);
        g.setFont (fonts::semibold (fonts::body));
        g.drawText ("Drop to add a sampler channel", area.removeFromBottom (36), juce::Justification::centred, false);
    }
}

} // namespace tune::ui
