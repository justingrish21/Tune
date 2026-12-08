#pragma once

#include "app/Session.h"
#include "ui/controls/IconButton.h"
#include "ui/controls/ValueField.h"
#include "ui/controls/LevelMeter.h"
#include "ui/controls/SegmentedControl.h"
#include "PatternSelector.h"

namespace tune::ui
{
/**
    The bar across the top (Daylight): the project name and save state; round play, stop and
    record; one recessed readout (position, tempo, time signature); the pattern/song switch;
    the pattern picker and length; loop and metronome; undo/redo, CPU load, master level and
    the panel and appearance toggles.
    Buttons invoke application commands, so each does exactly what its shortcut does.
*/
class TransportBar  : public juce::Component,
                      private Session::Listener,
                      private Project::Listener,
                      private juce::Timer
{
public:
    TransportBar (Session&, juce::ApplicationCommandManager&);
    ~TransportBar() override;

    /// Called by the main component when panel visibility or the appearance changes.
    void setPanelStates (bool browserVisible, bool inspectorVisible);

    PatternSelector& getPatternSelector()      { return patternSelector; }

    /// Reads each button's shortcut from the key mappings (call after commands are registered).
    void updateTooltips();

    void paint (juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;

private:
    Session& session;
    juce::ApplicationCommandManager& commands;

    IconButton playButton { "play", "Play", IconButton::Style::roundAccent };
    IconButton stopButton { "square", "Stop", IconButton::Style::round };
    IconButton recordButton { "circle", "Record", IconButton::Style::round };
    IconButton loopButton { "repeat", "Loop Song" };
    IconButton metronomeButton { "metronome", "Metronome" };
    IconButton undoButton { "undo-2", "Undo" };
    IconButton redoButton { "redo-2", "Redo" };
    IconButton browserButton { "panel-left", "Browser" };
    IconButton inspectorButton { "panel-right", "Inspector" };
    IconButton appearanceButton { "moon", "Appearance" };
    IconButton settingsButton { "settings", "Audio & MIDI Settings" };

    ValueField bpmField, numeratorField, denominatorField, loopBarsField;
    LevelMeter masterMeter;
    PatternSelector patternSelector;

    /// Pattern or song mode, like FL's PAT / SONG switch.
    SegmentedControl modeSwitch { { "Pattern", "Song" } };

    juce::String positionText, timeText, projectName;
    bool edited = false;
    float cpu = 0.0f;
    juce::Rectangle<int> projectArea, readoutArea, positionArea, cpuArea, bpmCaption, sigCaption, sigSlash;
    juce::Rectangle<int> readoutDividers[2];

    void attach();
    void refreshFields();
    void refreshButtons();
    void updatePosition();
    void invoke (int commandID);
    void setCommandTooltip (IconButton&, int commandID);

    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override;
    void projectTransportSettingsChanged() override     { refreshFields(); refreshButtons(); }
    void projectPlaylistChanged() override              { refreshButtons(); }
    void timerCallback() override;

    // The playhead updates once per display refresh, in the same frame as the level meters.
    juce::VBlankAttachment vblank { this, [this] { updatePosition(); } };
};

} // namespace tune::ui
