#include "ChannelList.h"
#include "ui/controls/ColourMenu.h"
#include "engine/Music.h"
#include "ui/design/Theme.h"
#include "ui/controls/ParameterMenu.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"
#include "ui/design/PanelChrome.h"
#include "ui/panels/PluginWindow.h"
#include "SampleBrowser.h"
#include "Mixer.h"
#include "app/CommandIDs.h"

namespace tune::ui
{
static constexpr int rowHeight = 52;
static constexpr int nameWidth = 150;
static constexpr int minStepWidth = 14, maxStepWidth = 30;
/// Row width taken by everything left of the steps, plus margins.
// margin, tab, LED, pan, volume, route, name, window button, then after the steps the level bar.
static constexpr int fixedRowWidth = 8 + 4 + 10 + 18 + 8 + 30 + 4 + 30 + 10 + 26 + 10 + nameWidth + 6 + 26 + 10 + 12 + 4 + 12;
static constexpr int headerHeight = metrics::paneHeaderHeight;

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

            // Daylight: off steps alternate two greys a beat at a time; lit ones wear the channel colour.
            const bool oddBeat = (i / juce::jmax (1, stepsPerBeat)) % 2 == 1;
            const auto radius = juce::jmin ((float) metrics::stepRadius, cell.getWidth() * 0.4f);

            g.setColour (on[(size_t) i] ? colour : oddBeat ? c.stepOffAlt : c.stepOff);
            g.fillRoundedRectangle (cell, radius);

            if (i == playing)
            {
                g.setColour (on[(size_t) i] ? juce::Colours::white.withAlpha (0.4f) : c.accent.withAlpha (0.22f));
                g.fillRoundedRectangle (cell, radius);
            }
        }
    }

    void paintPreview (juce::Graphics& g)
    {
        const auto& c = colours();
        auto area = getLocalBounds().toFloat().reduced (1.0f, 4.0f);
        g.setColour (c.stepOff);
        g.fillRoundedRectangle (area, (float) metrics::stepRadius);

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

    // Steps are grouped by beat: a 2 px gap between steps, 6 px between beats, 10 px between bars.
    static constexpr float stepGap = 2.0f, beatGap = 6.0f, barGap = 10.0f;

    /// Where step i starts, and how wide each step is.
    float stepX (int i, float unit) const
    {
        const int perBeat = juce::jmax (1, stepsPerBeat), perBar = juce::jmax (1, stepsPerBar);
        const int beatsBefore = i / perBeat, barsBefore = i / perBar;
        return (float) i * unit + (float) beatsBefore * (beatGap - stepGap) + (float) barsBefore * (barGap - beatGap);
    }

    float unitWidth() const
    {
        if (on.empty())
            return 0.0f;

        const int n = (int) on.size();
        const auto extra = stepX (n, 0.0f) - (float) ((n % juce::jmax (1, stepsPerBeat)) == 0 ? (beatGap - stepGap) : 0.0f)
                         - (float) ((n % juce::jmax (1, stepsPerBar)) == 0 ? (barGap - beatGap) : 0.0f);
        return juce::jmax (1.0f, ((float) getWidth() - extra) / (float) n);
    }

    juce::Rectangle<int> cellBounds (int step) const
    {
        if (! juce::isPositiveAndBelow (step, (int) on.size()))
            return {};

        if (! showSteps)
            return getLocalBounds();

        const auto unit = unitWidth();
        return juce::Rectangle<float> (stepX (step, unit), 5.0f, juce::jmax (2.0f, unit - stepGap), (float) getHeight() - 10.0f)
                   .getSmallestIntegerContainer();
    }

    int stepAt (int x) const
    {
        const auto unit = unitWidth();

        if (unit <= 0.0f)
            return -1;

        // The step under x, or the nearest one before it (x in a gap counts for the step it follows).
        int found = -1;

        for (int i = 0; i < (int) on.size() && stepX (i, unit) <= (float) x; ++i)
            found = i;

        return found;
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
        // A recessed pill with the number in mono and a hairline of the insert's colour under it.
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (isMouseOver() ? c.controlHover : c.sunken);
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (colour.withAlpha (0.9f));
        g.fillRoundedRectangle (r.removeFromBottom (2.0f).reduced (7.0f, 0.0f), 1.0f);
        g.setColour (c.textSecondary);
        g.setFont (fonts::monoMedium (fonts::caption));
        g.drawText (text, getLocalBounds().translated (0, -1), juce::Justification::centred, false);
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }
    void mouseDown (const juce::MouseEvent&) override   { if (onClick) onClick(); }

private:
    juce::String text;
    juce::Colour colour;
};

//==============================================================================
/** FL's mute LED: lit (green) while the channel plays. Click mutes; right-click solos (a
    ring in the accent colour shows it). */
class MuteLed  : public juce::Component,
                 public juce::SettableTooltipClient
{
public:
    std::function<void()> onMute, onSolo;

    MuteLed()
    {
        setTooltip ("Mute (Alt+M); right-click to solo (Alt+S)");
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setRepaintsOnMouseActivity (true);
    }

    void setState (bool isMuted, bool isSolo)
    {
        if (isMuted != muted || isSolo != solo)
        {
            muted = isMuted;
            solo = isSolo;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto r = getLocalBounds().toFloat().withSizeKeepingCentre (12.0f, 12.0f);

        if (solo)
        {
            g.setColour (c.accent);
            g.drawEllipse (r.expanded (2.5f), 1.5f);
        }

        g.setColour (muted ? c.track : c.meterLow);
        g.fillEllipse (r);
        g.setColour (muted ? c.border : c.meterLow.darker (0.25f));
        g.drawEllipse (r.reduced (0.5f), 1.0f);

        if (isMouseOver())
        {
            g.setColour (c.textPrimary.withAlpha (0.08f));
            g.fillEllipse (r.expanded (5.0f));
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onSolo) onSolo(); }
        else                      { if (onMute) onMute(); }
    }

private:
    bool muted = false, solo = false;
};

//==============================================================================
class ChannelList::Row  : public juce::Component
{
public:
    Row (ChannelList& o, te::AudioTrack& t)
        : owner (o), track (&t), audio (Project::isAudioTrack (t) || Project::isAutomationTrack (t)),
          automation (Project::isAutomationTrack (t)), steps (o.session, o.actions, t)
    {
        mute.onMute = [this] { select(); toggleMute(); };
        mute.onSolo = [this] { select(); track->setSolo (! track->isSolo (false)); refresh(); };

        if (automation)
        {
            mute.onSolo = nullptr;
            mute.setTooltip ("Mute: the control goes back to where its knob is");
        }
        addAndMakeVisible (mute);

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
        volume.onPopupMenu = [this] { if (auto* vp = track->getVolumePlugin()) showParameterMenu (volume, *vp->volParam); };
        volume.setTooltip ("Volume");
        addAndMakeVisible (volume);

        pan.bipolar = true;
        pan.defaultValue = 0.5f;
        pan.getValue = [this] { return (project().getChannelPan (*track) + 1.0f) * 0.5f; };
        pan.setValue = [this] (float v) { project().setChannelPan (*track, v * 2.0f - 1.0f); };
        pan.format = [] (float v) { return music::formatPan (v * 2.0f - 1.0f); };
        pan.onEditStart = [this] { project().beginUndoStep(); };
        pan.onPopupMenu = [this] { if (auto* vp = track->getVolumePlugin()) showParameterMenu (pan, *vp->panParam); };
        pan.setTooltip ("Pan");
        addAndMakeVisible (pan);

        route.onClick = [this]
        {
            select();
            showChannelOutputMenu (owner.session, owner.actions, *track, route);
        };
        addAndMakeVisible (route);

        if (automation)
        {
            // An automation channel: no sound of its own, so no knobs, routing or level.
            for (auto* c : std::initializer_list<juce::Component*> { &volume, &pan, &route, &meter })
                c->setVisible (false);
        }
        else         if (audio)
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
    bool isAutomation() const           { return automation; }

    bool isSelected() const
    {
        auto& p = project();
        if (automation)
            return false;

        return audio ? p.getSelectedAudioTrack() == track.get()
                     : p.getSelectedAudioTrack() == nullptr && p.isChannelSelected (*track);
    }

    void select()
    {
        if (automation)
            return;

        if (audio)  project().setSelectedAudioTrack (track.get());
        else        project().setSelectedChannel (track.get());
    }

    void toggleMute()
    {
        auto& p = project();
        p.beginUndoStep();

        if (automation)
            p.setAutomationMuted (*track, ! track->isMuted (false));
        else
            track->setMute (! track->isMuted (false));

        refresh();
    }

    void toggleArmed()
    {
        auto& p = project();
        p.setArmedTrack (p.getArmedTrack() == track.get() ? nullptr : track.get());
        refresh();
    }

    void refresh()
    {
        mute.setState (track->isMuted (false), track->isSolo (false));

        if (! nameLabel.isBeingEdited() && nameLabel.getText() != track->getName())
            nameLabel.setText (track->getName(), juce::dontSendNotification);

        auto* instrument = audio ? nullptr : project().getInstrument (*track);
        juce::String newDetail;
        bool missing = false;

        if (automation)
        {
            auto* param = project().getAutomationParameter (*track);
            newDetail = param != nullptr ? "Automation" + juce::String::fromUTF8 ("  \xc2\xb7  ") + project().describeParameter (*param)
                                         : juce::String ("Automation (its control has gone)");

            if (track->isMuted (false))
                newDetail << juce::String::fromUTF8 ("  \xc2\xb7  ") << "muted";
        }
        else if (audio)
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

        // Frozen (by hand or by auto-freeze): a snowflake before the detail line.
        const bool isFrozen = project().isChannelFrozen (*track);

        if (isFrozen)
            newDetail = (owner.actions.isAutoFrozen (*track) ? "Auto-frozen" : "Frozen")
                          + juce::String::fromUTF8 ("  \xc2\xb7  ") + newDetail;

        windowButton.setEnabled (instrument != nullptr && ! missing);

        auto* insert = project().getChannelInsert (*track);
        route.setText (mixerTrackNumber (project(), insert), insert != nullptr ? insert->getColour() : colours().textTertiary);
        const auto routeTip = "Plays into " + (insert != nullptr ? insert->getName() : juce::String ("the master")) + " (click to change)";
        if (routeTip != route.getTooltip())
            route.setTooltip (routeTip);

        if (newDetail != detail || missing != instrumentMissing || colour != track->getColour() || isFrozen != frozen)
        {
            detail = newDetail;
            instrumentMissing = missing;
            frozen = isFrozen;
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

        // The selected row wears the blue tint; hovering a light grey.
        if (selected || isMouseOver (true))
        {
            g.setColour (selected ? c.accentSubtle : c.controlHover.withAlpha (0.7f));
            g.fillRoundedRectangle (r, (float) metrics::wellRadius);
        }

        // Colour tab
        g.setColour (colour);
        g.fillRoundedRectangle (r.removeFromLeft (4.0f).reduced (0.0f, 9.0f).translated (4.0f, 0.0f), 2.0f);

        auto detailText = detailArea.toFloat();

        if (frozen)
        {
            icons::draw (g, "snowflake", detailText.removeFromLeft (11.0f).withHeight (11.0f).translated (0.0f, 1.5f), c.accent);
            detailText.removeFromLeft (4.0f);
        }

        g.setColour (instrumentMissing ? c.danger : c.textSecondary);
        g.setFont (fonts::regular (fonts::caption));
        g.drawText (detail, detailText, juce::Justification::topLeft, true);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (metrics::s, 2).withTrimmedLeft (4 + 10).withTrimmedRight (metrics::m);
        const int cy = r.getCentreY();

        // Daylight's rack row: mute LED, pan and volume, the route number, the name, the
        // instrument button, the steps; a thin level bar at the right end.
        mute.setBounds (r.removeFromLeft (18).withSizeKeepingCentre (18, 18));
        r.removeFromLeft (8);
        pan.setBounds (r.removeFromLeft (30).withSizeKeepingCentre (30, 30));
        r.removeFromLeft (4);
        volume.setBounds (r.removeFromLeft (30).withSizeKeepingCentre (30, 30));
        r.removeFromLeft (10);
        route.setBounds (r.removeFromLeft (26).withSizeKeepingCentre (26, 20));
        r.removeFromLeft (10);

        auto nameArea = r.removeFromLeft (nameWidth);
        nameLabel.setBounds (nameArea.withHeight (20).withY (cy - 19).translated (-3, 0));
        detailArea = nameArea.withY (cy + 2).withHeight (16);
        r.removeFromLeft (6);
        (audio ? static_cast<juce::Component&> (armButton) : windowButton).setBounds (r.removeFromLeft (26).withSizeKeepingCentre (26, 26));
        r.removeFromLeft (10);

        meter.setBounds (r.removeFromRight (4).reduced (0, 12));
        r.removeFromRight (12);

        const auto numSteps = juce::jmax (1, owner.session.project().getPatternSteps());
        steps.setBounds (r.withWidth (juce::jmin (r.getWidth(), numSteps * maxStepWidth)));

        // The level bar sits right after the steps (where they would end, on an audio row).
        meter.setBounds (meter.getBounds().withX (juce::jmin (meter.getX(), steps.getRight() + 12)));
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& p = project();

        // Ctrl/Cmd-click adds or removes a channel, Shift-click selects a range (FL's way);
        // right-clicking a selected channel keeps the selection for the menu to act on.
        // A plain click on a channel of a multiple selection keeps the selection until the
        // mouse comes up without a drag, so the whole selection can be dragged.
        selectOnMouseUp = false;
        const bool wasSelected = isSelected();

        if (! audio && ! e.mods.isPopupMenu() && e.mods.isCommandDown())
            p.toggleChannelSelected (*track);
        else if (! audio && ! e.mods.isPopupMenu() && e.mods.isShiftDown())
            p.selectChannelsTo (*track);
        else if (! audio && ! e.mods.isPopupMenu() && isSelected() && p.getSelectedChannels().size() > 1)
        {
            selectOnMouseUp = true;
            p.makeSelectedChannelCurrent (*track);
        }
        else if (! (e.mods.isPopupMenu() && isSelected()))
            select();
        else if (! audio && p.getSelectedChannel() != track.get())
            p.makeSelectedChannelCurrent (*track);

        owner.grabKeyboardFocus();

        if (e.mods.isPopupMenu())
        {
            // A menu opened in the same message as a new selection was closed again by the
            // selection's side effects (live input re-routing), so it waits for them.
            if (wasSelected)
                showMenu();
            else
                juce::MessageManager::callAsync ([row = juce::Component::SafePointer<Row> (this)]
                {
                    if (row != nullptr)
                        row->showMenu();
                });
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        // Drag a channel (or the selected channels) up or down to reorder them.
        if (audio || e.mods.isPopupMenu() || e.mods.isCommandDown() || e.mods.isShiftDown())
            return;

        if (owner.reordering || std::abs (e.getDistanceFromDragStartY()) > 5)
            owner.dragRows (e.getEventRelativeTo (&owner));
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (owner.reordering)
        {
            selectOnMouseUp = false;
            owner.dropRows (*track);   // may rebuild the rows: nothing after this touches the row
            return;
        }

        if (selectOnMouseUp)
        {
            selectOnMouseUp = false;
            select();
        }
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
    const bool automation;
    MuteLed mute;
    RouteBox route;
    IconButton windowButton { "app-window", "Show the instrument's window (Return)" };
    IconButton armButton { "mic", "Arm for recording: Record (Alt+R) records into this track" };
    juce::Label nameLabel;
    LevelMeter meter { true, true };   // one thin bar
    Knob volume;
    StepStrip steps;
    Knob pan;
    juce::String detail;
    bool instrumentMissing = false, frozen = false;
    juce::Colour colour;
    juce::Rectangle<int> detailArea;
    bool selectOnMouseUp = false;

    Project& project() const    { return owner.session.project(); }

    void showMenu()
    {
        // Looks the track up again by ID: the menu may outlive this row.
        auto colourMenu = makeColourMenu (track->getColour(),
                                          [proj = juce::WeakReference<Project> (&project()), id = track->itemID] (juce::Colour col)
        {
            if (proj != nullptr)
            {
                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), id)))
                {
                    proj->beginUndoStep();
                    proj->setChannelColour (*t, col);
                }
            }
        });

        // Group: for every selected channel (this one's selected: the click selected it), or
        // just this audio track. Found again by ID when picked.
        juce::PopupMenu groupMenu;
        {
            auto& p = project();
            juce::Array<te::EditItemID> ids;

            if (audio)
                ids.add (track->itemID);
            else
                for (auto* t : p.getSelectedChannels())
                    ids.add (t->itemID);

            auto assign = [proj = juce::WeakReference<Project> (&p), ids] (int group)
            {
                return [proj, ids, group]
                {
                    if (proj == nullptr)
                        return;

                    proj->beginUndoStep();

                    for (auto id : ids)
                        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (proj->getEdit(), id)))
                            proj->setChannelGroup (*t, group);
                };
            };

            const auto current = p.getChannelGroup (*track);
            groupMenu.addItem ("No Group", true, current == 0, assign (0));

            for (auto g : p.getChannelGroups())
                groupMenu.addItem (p.getChannelGroupName (g), true, current == g, assign (g));

            if (! audio)
            {
                groupMenu.addSeparator();
                groupMenu.addItem ("New Group from Selected Channels", [&acts = owner.actions] { acts.runCommand (commands::groupSelectedChannels); });
            }
        }

        juce::PopupMenu m;

        if (automation)
        {
            m.addItem ("Rename", [this] { startRenaming(); });
            m.addSubMenu ("Colour", colourMenu);
            m.addSubMenu ("Group", groupMenu);
        }
        else if (audio)
        {
            m.addItem ("Arm for Recording", true, project().getArmedTrack() == track.get(), [this] { toggleArmed(); });
            m.addItem ("Rename", [this] { startRenaming(); });
            m.addSubMenu ("Colour", colourMenu);
            m.addSubMenu ("Group", groupMenu);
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
            m.addSubMenu ("Group", groupMenu);
            m.addSeparator();
            {
                // These act on the selected channels: this one is among them (the click that
                // opened the menu selected it, or kept the selection it was part of).
                auto& acts = owner.actions;
                auto& p = project();
                const auto chosen = p.getSelectedChannels().size();
                const auto which = chosen > 1 ? juce::String (" (") + juce::String (chosen) + " channels)" : juce::String();

                m.addItem ("Fill Each 2 Steps" + which, [&acts] { acts.runCommand (commands::fillEach2Steps); });
                m.addItem ("Fill Each 4 Steps" + which, [&acts] { acts.runCommand (commands::fillEach4Steps); });
                m.addItem ("Fill Each 8 Steps" + which, [&acts] { acts.runCommand (commands::fillEach8Steps); });
                m.addItem ("Clear Steps" + which, [&acts] { acts.runCommand (commands::clearSteps); });
                m.addSeparator();
                m.addItem ("Move Up", [&acts] { acts.runCommand (commands::moveChannelUp); });
                m.addItem ("Move Down", [&acts] { acts.runCommand (commands::moveChannelDown); });
                m.addSeparator();
                m.addItem (p.isChannelFrozen (*track) ? "Unfreeze" : "Freeze", [&acts] { acts.runCommand (commands::freezeChannel); });
                m.addItem ("Bounce Pattern to Sampler", [&acts] { acts.runCommand (commands::bounceChannel); });
                m.addItem ("Route to New Insert", [&acts] { acts.runCommand (commands::routeToNewInsert); });

                auto* mixerCursor = p.getMixerCursor();
                m.addItem ("Route" + which + " to " + (mixerCursor != nullptr ? mixerTrackNumber (p, mixerCursor) + " " + mixerCursor->getName() : juce::String ("the Master")),
                           [&acts] { acts.runCommand (commands::routeSelectedChannels); });
            }
        }
        m.addSeparator();
        m.addItem ("Mute", true, track->isMuted (false), [this] { toggleMute(); });

        if (! automation)
            m.addItem ("Solo", true, track->isSolo (false), [this] { track->setSolo (! track->isSolo (false)); refresh(); });
        m.addSeparator();
        m.addItem (automation ? "Delete Automation and Its Clips" : audio ? "Delete Audio Track and Its Clips" : "Delete Channel", [this]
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
/** The rack header's group picker (FL's filter groups): shows "All" or the group shown,
    and opens the group menu when clicked. */
class ChannelList::GroupPicker  : public juce::Component,
                                  public juce::SettableTooltipClient
{
public:
    explicit GroupPicker (ChannelList& o) : owner (o)
    {
        setRepaintsOnMouseActivity (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Channel group shown in the rack (Ctrl+Alt+G shows the next)");
    }

    juce::String getText() const
    {
        auto& p = owner.session.project();
        const auto g = p.getShownChannelGroup();
        return g != 0 ? p.getChannelGroupName (g) : juce::String ("All");
    }

    int getIdealWidth() const
    {
        return juce::jlimit (64, 180, (int) juce::GlyphArrangement::getStringWidth (fonts::semibold (fonts::body), getText()) + 40);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto r = getLocalBounds().toFloat();
        const bool filtered = owner.session.project().getShownChannelGroup() != 0;

        // A chip (pill): the blue tint and outline while a group is shown.
        chrome::fillPill (g, r, filtered ? c.panel.overlaidWith (c.accentSubtle) : isMouseOver() ? c.controlHover : c.control,
                          filtered ? c.accent.withAlpha (0.6f) : c.border);

        auto content = r.reduced (10.0f, 0.0f);
        icons::draw (g, "chevron-down", content.removeFromRight (12.0f).withSizeKeepingCentre (12.0f, 12.0f), c.textSecondary);
        g.setColour (filtered ? c.textPrimary : c.textSecondary);
        g.setFont (fonts::semibold (fonts::body));
        g.drawText (getText(), content.withTrimmedRight (4.0f), juce::Justification::centredLeft, true);
    }

    void mouseDown (const juce::MouseEvent&) override   { owner.showGroupMenu(); }

private:
    ChannelList& owner;
};

//==============================================================================
ChannelList::ChannelList (Session& s, AppActions& a) : session (s), actions (a)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    addButton.setLabel ("Add Instrument");
    addButton.onClick = [this] { actions.showAddInstrumentMenu (&addButton); };
    addAndMakeVisible (addButton);

    fullScreenButton.onClick = [this] { if (onFullScreenClicked) onFullScreenClicked(); };
    addAndMakeVisible (fullScreenButton);

    groupPicker = std::make_unique<GroupPicker> (*this);
    addAndMakeVisible (*groupPicker);

    groupNameEditor.setFont (fonts::semibold (fonts::body));
    groupNameEditor.setJustification (juce::Justification::centredLeft);
    groupNameEditor.onReturnKey = [this] { finishRenamingGroup (true); };
    groupNameEditor.onEscapeKey = [this] { finishRenamingGroup (false); };
    groupNameEditor.onFocusLost = [this] { finishRenamingGroup (true); };
    addChildComponent (groupNameEditor);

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
    // Instrument channels, then audio tracks (FL's audio clip channels): those in the group
    // shown, if one is.
    auto& p = session.project();
    juce::Array<te::AudioTrack*> channels;

    for (auto* t : p.getChannels())
        if (p.isShownInRack (*t))
            channels.add (t);

    for (auto* t : p.getAudioTracks())
        if (p.isShownInRack (*t))
            channels.add (t);

    for (auto* t : p.getAutomationTracks())
        if (p.isShownInRack (*t))
            channels.add (t);

    layoutHeader();   // the group's name may have changed
    groupPicker->repaint();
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
    // Plain Delete or Backspace only: with modifiers they are other commands' shortcuts
    // (Ctrl+Alt+Backspace clears steps), which isKeyCode alone would swallow.
    if ((key.isKeyCode (juce::KeyPress::deleteKey) || key.isKeyCode (juce::KeyPress::backspaceKey))
        && ! key.getModifiers().isAnyModifierKeyDown())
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
    g.fillAll (c.panel);

    chrome::drawPaneTitle (g, getLocalBounds().removeFromTop (headerHeight).reduced (metrics::l, 0), "Channel Rack",
                           rows.isEmpty() ? juce::String() : juce::String (rows.size()));

    if (rows.isEmpty() && session.project().getShownChannelGroup() != 0)
    {
        auto area = getLocalBounds().withTrimmedTop (headerHeight).reduced (metrics::xl);
        auto block = area.withSizeKeepingCentre (juce::jmin (420, area.getWidth()), 70);
        g.setColour (c.textPrimary);
        g.setFont (fonts::semibold (fonts::title));
        g.drawText ("No channels in this group", block.removeFromTop (22), juce::Justification::centred, false);
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText ("Show All, then right-click a channel and choose Group.", block.removeFromTop (40),
                          juce::Justification::centred, 2);
    }
    else if (rows.isEmpty())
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
    r.removeFromTop (headerHeight);
    layoutHeader();
    viewport.setBounds (r);
    layoutRows();
}

void ChannelList::layoutHeader()
{
    // Title and count, then the tools (group picker, Add Instrument); full screen at the right.
    auto header = getLocalBounds().removeFromTop (headerHeight).reduced (metrics::l, 0);
    fullScreenButton.setBounds (header.removeFromRight (28).withSizeKeepingCentre (28, 26));
    header.removeFromRight (metrics::s);
    addButton.setBounds (header.removeFromRight (addButton.getIdealWidth (28)).withSizeKeepingCentre (addButton.getIdealWidth (28), 28));

    header.removeFromLeft (chrome::paneTitleWidth ("Channel Rack", "000") + metrics::m);
    const auto w = juce::jmin (groupPicker->getIdealWidth(), juce::jmax (0, header.getWidth() - metrics::m));
    groupPicker->setBounds (header.removeFromLeft (w).withSizeKeepingCentre (w, 26));
    groupNameEditor.setBounds (groupPicker->getBounds().withWidth (juce::jmax (160, w)));
}

void ChannelList::setFullScreenShown (bool isFullScreen)
{
    fullScreenButton.setIcon (isFullScreen ? "minimize-2" : "maximize-2");
    fullScreenButton.setTooltip (isFullScreen ? "Leave full screen (Ctrl+Shift+F6)" : "Full screen channel rack (Ctrl+Shift+F6)");
}

void ChannelList::showGroupMenu()
{
    auto& p = session.project();
    juce::WeakReference<Project> proj (&p);
    const auto shown = p.getShownChannelGroup();

    auto show = [proj] (int group) { return [proj, group] { if (proj != nullptr) proj->setShownChannelGroup (group); }; };

    juce::PopupMenu m;
    m.addItem ("All", true, shown == 0, show (0));

    for (auto g : p.getChannelGroups())
        m.addItem (p.getChannelGroupName (g), true, shown == g, show (g));

    m.addSeparator();
    m.addItem ("New Group from Selected Channels", p.getSelectedChannel() != nullptr, false,
               [&acts = actions] { acts.runCommand (commands::groupSelectedChannels); });

    if (shown != 0)
    {
        m.addItem ("Rename Group", [this] { startRenamingGroup(); });
        m.addItem ("Delete Group (Keeps Its Channels)", [proj, shown]
        {
            if (proj != nullptr)
            {
                proj->beginUndoStep();
                proj->removeChannelGroup (shown);
            }
        });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (groupPicker.get()));
}

void ChannelList::startRenamingGroup()
{
    auto& p = session.project();

    if (p.getShownChannelGroup() == 0)
        return;

    groupNameEditor.setText (p.getChannelGroupName (p.getShownChannelGroup()), false);
    groupNameEditor.setVisible (true);
    groupNameEditor.selectAll();
    groupNameEditor.grabKeyboardFocus();
}

void ChannelList::finishRenamingGroup (bool keep)
{
    if (! groupNameEditor.isVisible())
        return;

    groupNameEditor.setVisible (false);   // first: losing focus calls this again
    auto& p = session.project();
    const auto group = p.getShownChannelGroup();
    const auto name = groupNameEditor.getText().trim();

    if (keep && group != 0 && name.isNotEmpty() && name != p.getChannelGroupName (group))
    {
        p.beginUndoStep();
        p.renameChannelGroup (group, name);
    }

    grabKeyboardFocus();
}

juce::Array<te::AudioTrack*> ChannelList::shownChannels() const
{
    juce::Array<te::AudioTrack*> result;

    for (auto* row : rows)
        if (! row->isAudio())
            result.add (&row->getTrack());

    return result;
}

void ChannelList::dragRows (const juce::MouseEvent& e)
{
    reordering = true;
    viewport.autoScroll (e.x - viewport.getX(), e.y - viewport.getY(), 20, 8);

    // The gap nearest the mouse among the instrument channels' rows.
    const auto y = e.y - viewport.getY() + viewport.getViewPositionY();
    const auto index = juce::jlimit (0, shownChannels().size(), juce::roundToInt ((double) y / rowHeight));

    if (index != reorderIndex)
    {
        reorderIndex = index;
        repaint();
    }
}

void ChannelList::dropRows (te::AudioTrack& dragged)
{
    const auto shown = shownChannels();
    const auto index = reorderIndex;
    reordering = false;
    reorderIndex = -1;
    repaint();

    if (index < 0)
        return;

    // The dragged channel, or all selected ones if it's one of them.
    auto& p = session.project();
    auto moving = p.isChannelSelected (dragged) ? p.getSelectedChannels() : juce::Array<te::AudioTrack*> { &dragged };

    // The insertion point in the full channel list (other groups' channels may sit between).
    const auto all = p.getChannels();
    const auto target = index < shown.size() ? all.indexOf (shown[index]) : all.indexOf (shown.getLast()) + 1;

    // Dropped where it already is: nothing to do.
    const auto from = all.indexOf (moving.getFirst());
    if (moving.size() == 1 && (target == from || target == from + 1))
        return;

    p.beginUndoStep();
    p.moveChannelsTo (moving, target);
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
    if (reordering && reorderIndex >= 0)
    {
        // Where the dragged channels will go: a line between rows.
        const auto y = viewport.getY() + reorderIndex * rowHeight - viewport.getViewPositionY();
        g.setColour (colours().accent);
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) metrics::s, (float) y - 1.5f,
                                                        (float) (viewport.getWidth() - 2 * metrics::s), 3.0f), 1.5f);
    }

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
