#pragma once

#include "app/Session.h"
#include "app/AppActions.h"
#include "ui/controls/IconButton.h"
#include "ui/controls/Fader.h"
#include "ui/controls/Knob.h"
#include "ui/controls/LevelMeter.h"

namespace tune::ui
{
/**
    The phase 2 channel list: one row per instrument channel with mute, solo, name,
    level meter, volume and pan, and a button for the instrument's own window.
    Click a row to select it (the computer keyboard and MIDI inputs play the selected channel).
    Phase 3 grows this into the channel rack.
*/
class ChannelList  : public juce::Component,
                     private Session::Listener,
                     private Project::Listener,
                     private juce::Timer
{
public:
    ChannelList (Session&, AppActions&);
    ~ChannelList() override;

    /// Starts editing the selected channel's name (F2).
    void startRenamingSelected();

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    class Row;

private:
    Session& session;
    AppActions& actions;
    juce::OwnedArray<Row> rows;
    juce::Viewport viewport;
    juce::Component rowHolder;
    IconButton addButton { "plus", "Add an instrument channel", IconButton::Style::accent };

    void rebuild();
    void layoutRows();
    void scrollToSelected();
    void attach();

    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override;
    void projectStructureChanged() override     { rebuild(); }
    void projectSelectionChanged() override;
    void timerCallback() override;
};

} // namespace tune::ui
