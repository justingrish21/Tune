#include "TransportBar.h"
#include "app/CommandIDs.h"
#include "engine/Music.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"

namespace tune::ui
{
//==============================================================================
class TransportBar::ModeSwitch  : public juce::Component,
                                 public juce::SettableTooltipClient
{
public:
    explicit ModeSwitch (TransportBar& o) : owner (o)
    {
        setRepaintsOnMouseActivity (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void refresh()
    {
        const bool nowSong = owner.session.project().getPlayMode() == Project::PlayMode::song;

        if (nowSong != song)
        {
            song = nowSong;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto r = getLocalBounds().toFloat();
        g.setColour (c.sunken);
        g.fillRoundedRectangle (r, metrics::radiusSmall);

        auto left = r.removeFromLeft (r.getWidth() * 0.5f);
        const auto selected = (song ? r : left).reduced (2.0f);
        g.setColour (c.accent);
        g.fillRoundedRectangle (selected, metrics::radiusSmall - 1.0f);

        g.setFont (fonts::semibold (fonts::caption));
        g.setColour (song ? c.textSecondary : c.textOnAccent);
        g.drawText ("PAT", left, juce::Justification::centred, false);
        g.setColour (song ? c.textOnAccent : c.textSecondary);
        g.drawText ("SONG", r, juce::Justification::centred, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const bool wantSong = e.position.x >= (float) getWidth() * 0.5f;

        if (wantSong != song)
            owner.invoke (commands::toggleSongMode);
    }

private:
    TransportBar& owner;
    bool song = false;
};

//==============================================================================
TransportBar::TransportBar (Session& s, juce::ApplicationCommandManager& cm)
    : session (s), commands (cm), patternSelector (s, cm)
{
    setOpaque (true);
    modeSwitch = std::make_unique<ModeSwitch> (*this);
    addAndMakeVisible (*modeSwitch);

    playButton.onClick          = [this] { invoke (commands::playStop); };
    recordButton.onClick        = [this] { invoke (commands::toggleRecord); };
    recordButton.setOnColour (colours().danger);
    loopButton.onClick          = [this] { invoke (commands::toggleLoop); };
    metronomeButton.onClick     = [this] { invoke (commands::toggleMetronome); };
    undoButton.onClick          = [this] { invoke (commands::undo); };
    redoButton.onClick          = [this] { invoke (commands::redo); };
    browserButton.onClick       = [this] { invoke (commands::toggleBrowser); };
    inspectorButton.onClick     = [this] { invoke (commands::toggleInspector); };
    appearanceButton.onClick    = [this] { invoke (commands::toggleAppearance); };
    settingsButton.onClick      = [this] { invoke (commands::showAudioSettings); };

    for (auto* b : { &playButton, &recordButton, &loopButton, &metronomeButton, &undoButton, &redoButton,
                     &browserButton, &inspectorButton, &appearanceButton, &settingsButton })
        addAndMakeVisible (b);

    // Tempo
    bpmField.setRange (te::TempoSetting::minBPM, te::TempoSetting::maxBPM, 1.0, 0.01);
    bpmField.format = [] (double v) { return juce::String (v, std::abs (v - std::round (v)) < 0.005 ? 0 : 2); };
    bpmField.setTextWidthHint ("000.00");
    bpmField.setTooltip ("Tempo in BPM. Drag up or down (Shift for fine), scroll, or double-click to type.");
    bpmField.getValue = [this] { return session.project().getBpm(); };
    bpmField.setValue = [this] (double v) { session.project().setBpm (v); };
    bpmField.onEditStart = [this] { session.project().beginUndoStep(); };

    // Time signature
    numeratorField.setRange (1, 32, 1, 1);
    numeratorField.format = [] (double v) { return juce::String ((int) v); };
    numeratorField.setTextWidthHint ("00");
    numeratorField.setTooltip ("Beats per bar");
    numeratorField.getValue = [this] { return (double) session.project().getTimeSigNumerator(); };
    numeratorField.setValue = [this] (double v)
    {
        auto& p = session.project();
        p.setTimeSignature ((int) v, p.getTimeSigDenominator());
    };
    numeratorField.onEditStart = [this] { session.project().beginUndoStep(); };

    denominatorField.setChoices ({ 2, 4, 8, 16 });
    denominatorField.format = [] (double v) { return juce::String ((int) v); };
    denominatorField.setTextWidthHint ("16");
    denominatorField.setTooltip ("Beat unit");
    denominatorField.getValue = [this] { return (double) session.project().getTimeSigDenominator(); };
    denominatorField.setValue = [this] (double v)
    {
        auto& p = session.project();
        p.setTimeSignature (p.getTimeSigNumerator(), (int) v);
    };
    denominatorField.onEditStart = [this] { session.project().beginUndoStep(); };

    // The current pattern's length
    addAndMakeVisible (patternSelector);
    loopBarsField.setRange (1, Project::maxPatternBars, 1, 1);
    loopBarsField.format = [] (double v) { return juce::String ((int) v) + ((int) v == 1 ? " bar" : " bars"); };
    loopBarsField.setTextWidthHint ("000 bars");
    loopBarsField.setTooltip ("Pattern length: the steps in the channel rack, and the loop while it plays");
    loopBarsField.getValue = [this] { return (double) session.project().getLoopBars(); };
    loopBarsField.setValue = [this] (double v) { session.project().setLoopBars ((int) v); };
    loopBarsField.onEditStart = [this] { session.project().beginUndoStep(); };

    for (auto* f : { &bpmField, &numeratorField, &denominatorField, &loopBarsField })
    {
        f->setFontHeight (fonts::body);
        addAndMakeVisible (f);
    }

    addAndMakeVisible (masterMeter);

    session.addListener (this);
    attach();
    startTimerHz (5); // the position follows the display refresh (vblank); the rest changes rarely
}

TransportBar::~TransportBar()
{
    session.project().removeListener (this);
    session.removeListener (this);
}

void TransportBar::invoke (int commandID)
{
    commands.invokeDirectly (commandID, false);
}

void TransportBar::setCommandTooltip (IconButton& b, int commandID)
{
    juce::String tip;

    if (auto* info = commands.getCommandForID (commandID))
        tip = info->shortName;

    const auto keys = commands.getKeyMappings()->getKeyPressesAssignedToCommand (commandID);

    if (! keys.isEmpty())
        tip << "  (" << keys.getFirst().getTextDescriptionWithIcons() << ")";

    b.setTooltip (tip);
}

void TransportBar::updateTooltips()
{
    setCommandTooltip (playButton, commands::playStop);
    setCommandTooltip (recordButton, commands::toggleRecord);
    setCommandTooltip (loopButton, commands::toggleLoop);
    setCommandTooltip (metronomeButton, commands::toggleMetronome);

    juce::String modeTip = "Pattern mode plays the current pattern; song mode plays the playlist";
    const auto modeKeys = commands.getKeyMappings()->getKeyPressesAssignedToCommand (commands::toggleSongMode);

    if (! modeKeys.isEmpty())
        modeTip << "  (" << modeKeys.getFirst().getTextDescriptionWithIcons() << ")";

    modeSwitch->setTooltip (modeTip);
    setCommandTooltip (undoButton, commands::undo);
    setCommandTooltip (redoButton, commands::redo);
    setCommandTooltip (browserButton, commands::toggleBrowser);
    setCommandTooltip (inspectorButton, commands::toggleInspector);
    setCommandTooltip (appearanceButton, commands::toggleAppearance);
    setCommandTooltip (settingsButton, commands::showAudioSettings);
}

void TransportBar::attach()
{
    auto& p = session.project();
    p.addListener (this);
    masterMeter.setSource (p.getMasterMeter());
    masterMeter.postGainDb = [this] { return session.project().getMasterVolumeDb(); };
    refreshFields();
    refreshButtons();
    updatePosition();
}

void TransportBar::sessionProjectAboutToChange()
{
    masterMeter.setSource (nullptr);
    session.project().removeListener (this);
}

void TransportBar::sessionProjectChanged()
{
    session.project().removeListener (this); // saveAs also reports a change without a swap
    attach();
}

void TransportBar::setPanelStates (bool browserVisible, bool inspectorVisible)
{
    browserButton.setToggleState (browserVisible, juce::dontSendNotification);
    inspectorButton.setToggleState (inspectorVisible, juce::dontSendNotification);
}

void TransportBar::refreshFields()
{
    for (auto* f : { &bpmField, &numeratorField, &denominatorField, &loopBarsField })
        f->refresh();
}

void TransportBar::refreshButtons()
{
    auto& p = session.project();
    const bool playing = p.isPlaying();

    playButton.setIcon (playing ? "square" : "play");
    playButton.setToggleState (playing, juce::dontSendNotification);
    recordButton.setToggleState (p.isRecording(), juce::dontSendNotification);
    metronomeButton.setToggleState (p.isMetronomeEnabled(), juce::dontSendNotification);
    loopButton.setToggleState (p.isLoopEnabled(), juce::dontSendNotification);
    loopButton.setEnabled (p.getPlayMode() == Project::PlayMode::song);
    modeSwitch->refresh();
    undoButton.setEnabled (p.canUndo());
    redoButton.setEnabled (p.canRedo());
    appearanceButton.setIcon (Theme::get().getAppearance() == Appearance::dark ? "sun" : "moon");
}

void TransportBar::updatePosition()
{
    auto& p = session.project();
    const auto [bar, beats] = p.getBarAndBeat();
    auto newPosition = music::formatBarsBeatsTicks (bar, beats);
    auto newTime = music::formatMinutesSeconds (p.getPositionSeconds());

    if (newPosition != positionText || newTime != timeText)
    {
        positionText = newPosition;
        timeText = newTime;
        repaint (positionArea);
    }
}

void TransportBar::timerCallback()
{
    // Undo state, play state set from elsewhere and the CPU load aren't announced, so they
    // are polled a few times a second.
    refreshButtons();
    refreshFields();

    const auto newCpu = session.engine().getCpuUsage();

    if (std::abs (newCpu - cpu) > 0.004f)
    {
        cpu = newCpu;
        repaint (cpuArea);
    }
}

void TransportBar::lookAndFeelChanged()
{
    recordButton.setOnColour (colours().danger);
    refreshButtons();
    repaint();
}

//==============================================================================
void TransportBar::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);
    g.setColour (c.separator);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    // Position display
    auto pos = positionArea.toFloat();
    g.setColour (c.sunken);
    g.fillRoundedRectangle (pos, metrics::radius);
    g.setColour (c.textPrimary);
    fonts::drawTabular (g, positionText, fonts::semibold (fonts::display), pos.withTrimmedBottom (14.0f).translated (0, 2),
                        juce::Justification::centred);
    g.setColour (c.textSecondary);
    fonts::drawTabular (g, timeText, fonts::regular (fonts::caption), pos.withTrimmedTop (pos.getHeight() - 18.0f),
                        juce::Justification::centred);

    // Captions
    g.setFont (fonts::medium (9.5f));
    g.setColour (c.textTertiary);
    g.drawText ("BPM", bpmCaption, juce::Justification::centred, false);
    g.drawText ("TIME", sigCaption, juce::Justification::centred, false);
    g.drawText ("PATTERN", patternCaption, juce::Justification::centred, false);
    g.drawText ("LENGTH", loopCaption, juce::Justification::centred, false);
    g.drawText ("MODE", modeCaption, juce::Justification::centred, false);

    g.setColour (c.textSecondary);
    g.setFont (fonts::medium (fonts::body));
    g.drawText ("/", sigSlash, juce::Justification::centred, false);

    // CPU
    auto cpuR = cpuArea.toFloat();
    icons::draw (g, "cpu", cpuR.removeFromLeft (16.0f).withSizeKeepingCentre (14.0f, 14.0f), c.textSecondary);
    cpuR.removeFromLeft (6.0f);
    const auto pct = juce::jlimit (0.0f, 1.0f, cpu);
    const auto barArea = cpuR.removeFromBottom (cpuR.getHeight() * 0.5f).withSizeKeepingCentre (cpuR.getWidth(), 3.0f)
                             .translated (0.0f, -6.0f);
    g.setColour (pct > 0.85f ? c.danger : pct > 0.6f ? c.warning : c.textPrimary);
    fonts::drawTabular (g, juce::String (juce::roundToInt (pct * 100.0f)) + "%", fonts::medium (fonts::caption),
                        cpuR.withTrimmedBottom (2.0f), juce::Justification::centredLeft);
    g.setColour (c.sunken);
    g.fillRoundedRectangle (barArea, 1.5f);
    g.setColour (pct > 0.85f ? c.danger : pct > 0.6f ? c.warning : c.accent);
    g.fillRoundedRectangle (barArea.withWidth (barArea.getWidth() * pct), 1.5f);
}

void TransportBar::resized()
{
    auto r = getLocalBounds().reduced (metrics::m, 0);
    const int cy = getHeight() / 2;
    const int fieldH = 24;
    const int fieldY = cy - fieldH / 2 - 5;
    auto captionFor = [&] (juce::Rectangle<int> field) { return juce::Rectangle<int> (field.getX(), field.getBottom() + 1, field.getWidth(), 12); };

    playButton.setBounds (r.removeFromLeft (44).withSizeKeepingCentre (44, 36));
    recordButton.setBounds (r.removeFromLeft (34).withSizeKeepingCentre (30, 30));
    r.removeFromLeft (metrics::m);

    auto mode = r.removeFromLeft (84).withY (fieldY).withHeight (fieldH);
    modeSwitch->setBounds (mode);
    modeCaption = captionFor (mode);
    r.removeFromLeft (metrics::m);

    positionArea = r.removeFromLeft (128).withSizeKeepingCentre (128, 42);
    r.removeFromLeft (metrics::l);

    auto bpm = r.removeFromLeft (bpmField.getIdealWidth()).withY (fieldY).withHeight (fieldH);
    bpmField.setBounds (bpm);
    bpmCaption = captionFor (bpm);
    r.removeFromLeft (metrics::m);

    auto num = r.removeFromLeft (numeratorField.getIdealWidth()).withY (fieldY).withHeight (fieldH);
    numeratorField.setBounds (num);
    sigSlash = r.removeFromLeft (12).withY (fieldY).withHeight (fieldH);
    auto den = r.removeFromLeft (denominatorField.getIdealWidth()).withY (fieldY).withHeight (fieldH);
    denominatorField.setBounds (den);
    sigCaption = captionFor (num.getUnion (den));
    r.removeFromLeft (metrics::m);

    auto pattern = r.removeFromLeft (patternSelector.getIdealWidth()).withY (fieldY).withHeight (fieldH);
    patternSelector.setBounds (pattern);
    patternCaption = captionFor (pattern);
    r.removeFromLeft (metrics::s);
    auto loop = r.removeFromLeft (loopBarsField.getIdealWidth()).withY (fieldY).withHeight (fieldH);
    loopBarsField.setBounds (loop);
    loopCaption = captionFor (loop);
    r.removeFromLeft (metrics::s);

    loopButton.setBounds (r.removeFromLeft (30).withSizeKeepingCentre (30, 30));
    metronomeButton.setBounds (r.removeFromLeft (30).withSizeKeepingCentre (30, 30));

    // Right side, from the edge inwards.
    for (auto* b : { &inspectorButton, &browserButton, &appearanceButton, &settingsButton })
    {
        b->setBounds (r.removeFromRight (30).withSizeKeepingCentre (30, 30));
        r.removeFromRight (2);
    }

    r.removeFromRight (metrics::m);
    masterMeter.setBounds (r.removeFromRight (110).withSizeKeepingCentre (110, 12));
    r.removeFromRight (metrics::m);
    cpuArea = r.removeFromRight (64).withSizeKeepingCentre (64, 30);
    r.removeFromRight (metrics::m);

    redoButton.setBounds (r.removeFromRight (30).withSizeKeepingCentre (30, 30));
    undoButton.setBounds (r.removeFromRight (30).withSizeKeepingCentre (30, 30));
}

} // namespace tune::ui
