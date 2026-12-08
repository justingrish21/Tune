#include "TransportBar.h"
#include "app/CommandIDs.h"
#include "engine/Music.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"
#include "ui/design/PanelChrome.h"

namespace tune::ui
{
//==============================================================================
TransportBar::TransportBar (Session& s, juce::ApplicationCommandManager& cm)
    : session (s), commands (cm), patternSelector (s, cm)
{
    setOpaque (true);
    addAndMakeVisible (modeSwitch);
    modeSwitch.onSelect = [this] (int) { invoke (commands::toggleSongMode); };

    // Play starts (or stops) like Space; Stop only stops. Both are the Play/Stop command.
    playButton.onClick          = [this] { invoke (commands::playStop); };
    stopButton.onClick          = [this] { if (session.project().isPlaying()) invoke (commands::playStop); };
    recordButton.onClick        = [this] { invoke (commands::toggleRecord); };
    recordButton.setIconColour (colours().record);
    recordButton.setOnColour (colours().record);
    loopButton.onClick          = [this] { invoke (commands::toggleLoop); };
    metronomeButton.onClick     = [this] { invoke (commands::toggleMetronome); };
    undoButton.onClick          = [this] { invoke (commands::undo); };
    redoButton.onClick          = [this] { invoke (commands::redo); };
    browserButton.onClick       = [this] { invoke (commands::toggleBrowser); };
    inspectorButton.onClick     = [this] { invoke (commands::toggleInspector); };
    appearanceButton.onClick    = [this] { invoke (commands::toggleAppearance); };
    settingsButton.onClick      = [this] { invoke (commands::showAudioSettings); };

    for (auto* b : { &playButton, &stopButton, &recordButton, &loopButton, &metronomeButton, &undoButton, &redoButton,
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
        f->setFlat (f != &loopBarsField);   // tempo and time signature sit in the readout block
        addAndMakeVisible (f);
    }

    // The project key: a click shows the key menu (Project Key command).
    keyField.onClick = [this] { invoke (commands::showKeyMenu); };
    addAndMakeVisible (keyField);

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

    modeSwitch.setTooltip (modeTip);

    juce::String keyTip = "Project key: shades the piano roll rows outside its scale. Key lock keeps notes in it";
    const auto keyKeys = commands.getKeyMappings()->getKeyPressesAssignedToCommand (commands::showKeyMenu);

    if (! keyKeys.isEmpty())
        keyTip << "  (" << keyKeys.getFirst().getTextDescriptionWithIcons() << ")";

    keyField.setTooltip (keyTip);
    juce::String stopTip = "Stop";
    const auto playKeys = commands.getKeyMappings()->getKeyPressesAssignedToCommand (commands::playStop);

    if (! playKeys.isEmpty())
        stopTip << "  (" << playKeys.getFirst().getTextDescriptionWithIcons() << ")";

    stopButton.setTooltip (stopTip);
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

    keyField.set (session.project().getKey(), session.project().isScaleLocked());
}

//==============================================================================
TransportBar::KeyField::KeyField()
{
    setRepaintsOnMouseActivity (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void TransportBar::KeyField::set (const juce::String& newKey, bool newLocked)
{
    newLocked = newLocked && newKey.isNotEmpty();

    if (newKey != key || newLocked != locked)
    {
        key = newKey;
        locked = newLocked;
        repaint();
    }
}

void TransportBar::KeyField::paint (juce::Graphics& g)
{
    const auto& c = colours();
    auto r = getLocalBounds().toFloat();

    if (isMouseOver())   // like the readout's value fields: only hovering shows the field
    {
        g.setColour (c.textPrimary.withAlpha (0.06f));
        g.fillRoundedRectangle (r, 6.0f);
    }

    const auto font = fonts::monoMedium (fonts::body);
    const auto text = key.isNotEmpty() ? key : juce::String::fromUTF8 ("\xe2\x80\x93");   // an en dash
    const auto textW = fonts::tabularWidth (text, font);
    const auto lockW = locked ? 12.0f : 0.0f;
    auto content = r.withSizeKeepingCentre (textW + lockW, r.getHeight());

    g.setColour (key.isNotEmpty() ? c.textPrimary : c.textSecondary);
    fonts::drawTabular (g, text, font, content.removeFromLeft (textW), juce::Justification::centred);

    if (locked)
        icons::draw (g, "lock", content.withSizeKeepingCentre (10.0f, 10.0f).translated (2.0f, 0.0f), c.accent);
}

void TransportBar::KeyField::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasClicked() && contains (e.getPosition()) && onClick)
        onClick();
}

void TransportBar::refreshButtons()
{
    auto& p = session.project();
    const bool playing = p.isPlaying();

    playButton.setToggleState (playing, juce::dontSendNotification);
    stopButton.setEnabled (playing);
    recordButton.setToggleState (p.isRecording(), juce::dontSendNotification);
    metronomeButton.setToggleState (p.isMetronomeEnabled(), juce::dontSendNotification);
    loopButton.setToggleState (p.isLoopEnabled(), juce::dontSendNotification);
    loopButton.setEnabled (p.getPlayMode() == Project::PlayMode::song);
    modeSwitch.setSelected (p.getPlayMode() == Project::PlayMode::song ? 1 : 0);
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

    // The project name and whether it has unsaved changes.
    auto& p = session.project();
    const auto newName = p.getName();
    const bool newEdited = p.hasUnsavedChanges();

    if (newName != projectName || newEdited != edited)
    {
        projectName = newName;
        edited = newEdited;
        repaint (projectArea);
    }
}

void TransportBar::lookAndFeelChanged()
{
    recordButton.setIconColour (colours().record);
    recordButton.setOnColour (colours().record);
    refreshButtons();
    repaint();
}

//==============================================================================
void TransportBar::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.bar);
    g.setColour (c.separator);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    // Project name, and "Edited" under it while there are unsaved changes.
    if (projectArea.getWidth() > 24)
    {
        auto pr = projectArea.toFloat();
        const auto nameFont = fonts::semibold (fonts::body);

        if (edited)
        {
            auto top = pr.removeFromTop (pr.getHeight() * 0.5f);
            g.setColour (c.textPrimary);
            g.setFont (nameFont);
            g.drawText (projectName, top.withTrimmedBottom (1.0f), juce::Justification::bottomLeft, true);
            g.setColour (c.textSecondary);
            g.setFont (fonts::regular (fonts::caption));
            g.drawText ("Edited", pr.withTrimmedTop (2.0f), juce::Justification::topLeft, true);
        }
        else
        {
            g.setColour (c.textPrimary);
            g.setFont (nameFont);
            g.drawText (projectName, pr, juce::Justification::centredLeft, true);
        }
    }

    // The readout block: position, tempo and time signature in one recessed well.
    chrome::fillWell (g, readoutArea.toFloat());

    for (auto& d : readoutDividers)
    {
        g.setColour (c.separator);
        g.fillRect (d);
    }

    auto pos = positionArea.toFloat();
    g.setColour (c.textPrimary);
    fonts::drawTabular (g, positionText, fonts::monoMedium (18.0f), pos.withTrimmedBottom (15.0f).translated (0.0f, 3.0f),
                        juce::Justification::centred);
    g.setColour (c.textSecondary);
    fonts::drawTabular (g, timeText, fonts::mono (10.5f), pos.withTrimmedTop (pos.getHeight() - 17.0f),
                        juce::Justification::centred);

    g.setFont (fonts::medium (9.5f));
    g.setColour (c.textSecondary);
    g.drawText ("BPM", bpmCaption, juce::Justification::centred, false);
    g.drawText ("TIME", sigCaption, juce::Justification::centred, false);
    g.drawText ("KEY", keyCaption, juce::Justification::centred, false);

    g.setColour (c.textSecondary);
    g.setFont (fonts::mono (fonts::body));
    g.drawText ("/", sigSlash, juce::Justification::centred, false);

    // CPU: a label, the load in mono and a thin bar under it.
    auto cpuR = cpuArea.toFloat();
    const auto pct = juce::jlimit (0.0f, 1.0f, cpu);
    const auto level = pct > 0.85f ? c.danger : pct > 0.6f ? c.warning : c.accent;
    auto top = cpuR.removeFromTop (cpuR.getHeight() * 0.5f);
    g.setColour (c.textSecondary);
    g.setFont (fonts::medium (9.5f));
    g.drawText ("CPU", top.withTrimmedBottom (2.0f), juce::Justification::bottomLeft, false);
    g.setColour (pct > 0.6f ? level : c.textPrimary);
    fonts::drawTabular (g, juce::String (juce::roundToInt (pct * 100.0f)) + "%", fonts::monoMedium (fonts::caption),
                        top.withTrimmedBottom (1.0f).withTrimmedTop (top.getHeight() - 14.0f), juce::Justification::right);
    const auto barArea = cpuR.withHeight (4.0f).translated (0.0f, 3.0f);
    g.setColour (c.track);
    g.fillRoundedRectangle (barArea, 2.0f);
    g.setColour (level);
    g.fillRoundedRectangle (barArea.withWidth (juce::jmax (4.0f, barArea.getWidth() * pct)), 2.0f);
}

void TransportBar::resized()
{
    auto r = getLocalBounds().reduced (metrics::l, 0);
    const int h = getHeight();
    auto centred = [h] (juce::Rectangle<int> column, int height) { return column.withSizeKeepingCentre (column.getWidth(), height).withY ((h - height) / 2); };
    const int controlH = 30;

    // Right side, from the edge inwards.
    for (auto* b : { &inspectorButton, &browserButton, &appearanceButton, &settingsButton })
    {
        b->setBounds (centred (r.removeFromRight (30), 30));
        r.removeFromRight (2);
    }

    r.removeFromRight (metrics::m);
    masterMeter.setBounds (centred (r.removeFromRight (112), 10));
    r.removeFromRight (metrics::l);
    cpuArea = centred (r.removeFromRight (58), 26);
    r.removeFromRight (metrics::l);
    redoButton.setBounds (centred (r.removeFromRight (30), 30));
    undoButton.setBounds (centred (r.removeFromRight (30), 30));
    r.removeFromRight (metrics::m);

    // Left: the project name takes what the rest leaves (up to 180 px).
    const int modeW = modeSwitch.getIdealWidth (controlH);
    const int keyFieldWidth = 52;   // "C#m" and a lock
    const int readoutW = 118 + 1 + bpmField.getIdealWidth() + 8 + 1
                         + numeratorField.getIdealWidth() + 12 + denominatorField.getIdealWidth() + 8
                         + 1 + keyFieldWidth + 8;
    const int leftNeeded = 38 + 8 + 34 + 6 + 34 + metrics::l + readoutW + metrics::m + modeW + metrics::m
                           + patternSelector.getIdealWidth() + 6 + loopBarsField.getIdealWidth() + 6 + 30 + 30;
    const int projectW = juce::jlimit (0, 180, r.getWidth() - leftNeeded - metrics::l);
    projectArea = centred (r.removeFromLeft (projectW), 36);

    if (projectW > 0)
        r.removeFromLeft (metrics::l);

    playButton.setBounds (centred (r.removeFromLeft (38), 38));
    r.removeFromLeft (8);
    stopButton.setBounds (centred (r.removeFromLeft (34), 34));
    r.removeFromLeft (6);
    recordButton.setBounds (centred (r.removeFromLeft (34), 34));
    r.removeFromLeft (metrics::l);

    // The readout block.
    readoutArea = centred (r.removeFromLeft (readoutW), 44);
    {
        auto block = readoutArea;
        positionArea = block.removeFromLeft (118);
        readoutDividers[0] = block.removeFromLeft (1).reduced (0, 8);
        block.removeFromLeft (4);

        auto fieldRow = [&] (int width) { return block.removeFromLeft (width).withTrimmedBottom (16).withTrimmedTop (5); };
        auto bpm = fieldRow (bpmField.getIdealWidth());
        bpmField.setBounds (bpm);
        bpmCaption = { bpm.getX(), bpm.getBottom(), bpm.getWidth(), 12 };
        block.removeFromLeft (4);
        readoutDividers[1] = block.removeFromLeft (1).reduced (0, 8);
        block.removeFromLeft (4);

        auto num = fieldRow (numeratorField.getIdealWidth());
        numeratorField.setBounds (num);
        sigSlash = block.removeFromLeft (12).withY (num.getY()).withHeight (num.getHeight());
        auto den = fieldRow (denominatorField.getIdealWidth());
        denominatorField.setBounds (den);
        const auto sig = num.getUnion (den);
        sigCaption = { sig.getX(), sig.getBottom(), sig.getWidth(), 12 };
        block.removeFromLeft (4);
        readoutDividers[2] = block.removeFromLeft (1).reduced (0, 8);
        block.removeFromLeft (4);

        auto key = fieldRow (keyFieldWidth);
        keyField.setBounds (key);
        keyCaption = { key.getX(), key.getBottom(), key.getWidth(), 12 };
    }
    r.removeFromLeft (metrics::m);

    modeSwitch.setBounds (centred (r.removeFromLeft (modeW), controlH));
    r.removeFromLeft (metrics::m);

    patternSelector.setBounds (centred (r.removeFromLeft (patternSelector.getIdealWidth()), controlH));
    r.removeFromLeft (6);
    loopBarsField.setBounds (centred (r.removeFromLeft (loopBarsField.getIdealWidth()), controlH));
    r.removeFromLeft (6);
    loopButton.setBounds (centred (r.removeFromLeft (30), 30));
    metronomeButton.setBounds (centred (r.removeFromLeft (30), 30));
}

} // namespace tune::ui
