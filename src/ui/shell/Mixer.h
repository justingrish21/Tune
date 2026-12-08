#pragma once

#include "app/Session.h"
#include "app/AppActions.h"
#include "ui/controls/IconButton.h"
#include "Inspector.h"

namespace tune::ui
{
/**
    The mixer (FL Studio's, in Daylight): the master and the inserts side by side, each a
    strip with its number, pan, meter and fader, mute and solo, name and colour chip. The
    selected insert's effects and sends sit on the right in a recessed well. Channels play into the
    master or an insert (picked on the channel's row in the rack); inserts play into the
    master and can send to other inserts.

    Clicking a strip selects it: the inspector then shows its effects and sends. Strips
    are polled at 5 Hz for changes made elsewhere (undo, the inspector, automation).
*/
class Mixer  : public juce::Component,
               private Session::Listener,
               private Project::Listener,
               private juce::Timer
{
public:
    /// Room for a strip with a usable fader (the workspace keeps at least this much).
    static constexpr int minimumHeight = 300;

    Mixer (Session&, AppActions&);
    ~Mixer() override;

    /// Starts renaming the selected insert (if an insert is selected and shown).
    void startRenamingSelected();

    /// The full-screen button (the main window does the work) and its state.
    std::function<void()> onFullScreenClicked;
    void setFullScreenShown (bool);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;

    class Strip;

private:
    Session& session;
    AppActions& actions;
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<Strip> strips;         // the master first, then the inserts
    IconButton addButton { "plus", "Add an insert" };
    IconButton fullScreenButton { "maximize-2", "Full screen mixer (Ctrl+Shift+F9)" };
    Inspector effectWell;              // the picked insert's effects and sends
    juce::Viewport effectViewport;
    juce::Rectangle<int> headerArea, wellArea;
    juce::Array<te::EditItemID> shownInserts;

    void attach();
    void rebuild();
    void layoutStrips();
    void scrollToShow (Strip&);

    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override;
    void projectStructureChanged() override;
    void projectSelectionChanged() override;
    void timerCallback() override;
};

/// Short label for a mixer track: "M" for the master, else the insert's number ("3").
juce::String mixerTrackNumber (const Project&, const te::AudioTrack* insertOrNullForMaster);

/// The menu that picks which mixer track a channel plays into: the master, one of the
/// inserts, or a new insert named after the channel. Shown under target.
void showChannelOutputMenu (Session&, AppActions&, te::AudioTrack& channel, juce::Component& target);

/// Makes a new insert named and coloured after the channel, routes the channel into it and
/// selects it. One undo step. Returns false (with a message flashed) if the mixer is full.
bool routeChannelToNewInsert (Session&, AppActions&, te::AudioTrack& channel);

} // namespace tune::ui
