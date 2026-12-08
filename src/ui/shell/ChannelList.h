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
    The channel rack (FL Studio's): one row per instrument channel with mute, solo, pan,
    volume, name, level meter, a button for the instrument's window, and the channel's steps
    in the pattern. Click a row to select it (the computer keyboard and MIDI inputs play the
    selected channel). The current step lights up while playing.
*/
class ChannelList  : public juce::Component,
                     public juce::DragAndDropTarget,
                     public juce::FileDragAndDropTarget,
                     private Session::Listener,
                     private Project::Listener,
                     private juce::Timer
{
public:
    ChannelList (Session&, AppActions&);
    ~ChannelList() override;

    /// Starts editing the selected channel's name (F2).
    void startRenamingSelected();
    /// Starts editing the shown channel group's name (after Group Selected Channels).
    void startRenamingGroup();

    /// The full-screen button (the main window does the work) and its state.
    std::function<void()> onFullScreenClicked;
    void setFullScreenShown (bool);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void paintOverChildren (juce::Graphics&) override;

    // Samples dropped from the browser or the desktop: onto a channel replaces its sound,
    // anywhere else adds a sampler channel.
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails& d) override      { setDropTarget (d.localPosition.toInt()); }
    void itemDragMove (const SourceDetails& d) override       { setDropTarget (d.localPosition.toInt()); }
    void itemDragExit (const SourceDetails&) override         { clearDropTarget(); }
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int x, int y) override  { setDropTarget ({ x, y }); }
    void fileDragMove (const juce::StringArray&, int x, int y) override   { setDropTarget ({ x, y }); }
    void fileDragExit (const juce::StringArray&) override                 { clearDropTarget(); }
    void filesDropped (const juce::StringArray&, int x, int y) override;

    class Row;
    class StepStrip;

private:
    Session& session;
    AppActions& actions;
    juce::OwnedArray<Row> rows;
    juce::Viewport viewport;
    juce::Component rowHolder;
    IconButton addButton { "plus", "Add an instrument channel", IconButton::Style::accent };
    IconButton fullScreenButton { "maximize-2", "Full screen channel rack (Ctrl+Shift+F6)" };

    // Channel groups: the header's picker (All or one group) and its rename box.
    class GroupPicker;
    std::unique_ptr<GroupPicker> groupPicker;
    juce::TextEditor groupNameEditor;
    void showGroupMenu();
    void finishRenamingGroup (bool keep);

    // Dragging rows to reorder channels.
    bool reordering = false;
    int reorderIndex = -1;   // insertion point among the shown channel rows
    juce::Array<te::AudioTrack*> shownChannels() const;
    void dragRows (const juce::MouseEvent& inThis);
    void dropRows (te::AudioTrack& dragged);

    bool dropping = false;
    te::EditItemID dropChannel;   // invalid: a new channel
    void setDropTarget (juce::Point<int>);
    void clearDropTarget();
    Row* rowAt (juce::Point<int>) const;
    void dropSamples (const juce::Array<juce::File>&, juce::Point<int>);

    void rebuild();
    void layoutRows();
    void layoutHeader();
    void scrollToSelected();
    void attach();

    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override;
    void projectStructureChanged() override     { rebuild(); }
    void projectSelectionChanged() override;
    void projectNotesChanged() override;
    void projectTransportSettingsChanged() override;
    void timerCallback() override;

    int playingStep = -1;
    void updatePlayingStep();
    juce::VBlankAttachment vblank { this, [this] { updatePlayingStep(); } };
};

} // namespace tune::ui
