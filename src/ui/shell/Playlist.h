#pragma once

#include "app/Session.h"
#include "app/AppActions.h"
#include "EditorCommands.h"
#include "ui/controls/IconButton.h"

namespace tune::ui
{
/**
    The playlist (FL Studio's): patterns and audio clips placed on lanes along the song.

    Click empty space to place the current pattern and drag it into position; drag a clip
    to move it (across lanes too), or its right edge to make it longer (it repeats its
    pattern) or shorter; right-click or right-drag deletes; Ctrl/Cmd-drag selects with a
    rubber band, Shift-click adds to the selection. Clicking a clip makes its pattern
    current. Click in the ruler to move the song position (this switches to song mode);
    drag in it to make a time selection, which the song loops over and punch records into.
    Commands (select all, cut/copy/paste, duplicate, quantize, delete, zoom) come from the
    Edit and View menus.

    Audio clips (recorded, or audio files dropped from the browser or the desktop) show
    their waveform: drag either edge to trim, the handles at the top corners to fade, and
    the arrow at the top left for the clip's menu (gain, pitch, reverse, tempo, takes,
    slicing). The audio clip commands act on the selected audio clips.
*/
class Playlist  : public juce::Component,
                  public EditorCommands,
                  public juce::DragAndDropTarget,
                  public juce::FileDragAndDropTarget,
                  private Session::Listener,
                  private Project::Listener,
                  private juce::ScrollBar::Listener
{
public:
    Playlist (Session&, AppActions&);
    ~Playlist() override;

    bool canEdit() const override               { return true; }
    bool hasItems() const override;
    bool hasSelection() const override          { return ! selection.isEmpty() || ! audioSelection.isEmpty(); }
    bool canPasteItems() const override         { return ! clipboard().empty(); }
    juce::String getItemName() const override   { return "Clips"; }

    void selectAll() override;
    void deleteSelected() override;
    void copySelected() override;
    void cutSelected() override;
    /// Pastes the copied clips where they were copied from, selected, ready to drag.
    void paste() override;
    /// Copies the selection (or every clip) to just after itself.
    void duplicate() override;
    /// Moves clip starts (the selection's, or all) to the nearest snap line.
    void quantize() override;
    void zoom (double factor) override;

    //==============================================================================
    /// The selected audio clips (still in the project), left to right.
    juce::Array<te::WaveAudioClip*> getSelectedAudioClips() const;
    bool hasAudioSelection() const              { return ! getSelectedAudioClips().isEmpty(); }

    // The audio clip commands: each acts on the selected audio clips as one undo step.
    void reverseSelectedAudio();
    void toggleFollowTempoOfSelectedAudio();
    void sliceSelectedAudio (bool atHits);   // at hits, or on the snap grid (a beat with no snap)
    /// FL's chop: the first selected clip to a new sampler channel, a slice a key.
    void sliceSelectedAudioToSampler();
    void transposeSelectedAudio (float semitones);
    void changeGainOfSelectedAudio (float db);
    void changeTakeOfSelectedAudio (int delta);

    /// The lane recording would land on: the first one free at the play position.
    int findFreeLaneAtPlayPosition() const;
    /// Asks for audio files and places them at the play position, one lane each.
    void importAudio();

    /// Opens a pattern (FL's double-click on a pattern clip): in the piano roll when only one
    /// channel has notes in it (that channel), otherwise in the channel rack.
    void openPattern (int pattern);
    /// Opens an audio clip's settings (its menu, at screenPos) and selects its audio track.
    void openAudioClip (te::WaveAudioClip&, juce::Point<int> screenPos);

    /// The full-screen button (the main window does the work) and its state.
    std::function<void()> onFullScreenClicked;
    void setFullScreenShown (bool);

    //==============================================================================
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // Audio files from the sample browser or the desktop land where they're dropped.
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    class Grid;
    class Ruler;
    class LaneHeaders;

private:
    Session& session;
    AppActions& actions;

    std::unique_ptr<Grid> grid;
    std::unique_ptr<Ruler> ruler;
    std::unique_ptr<LaneHeaders> laneHeaders;
    juce::ScrollBar hScroll { false }, vScroll { true };
    juce::ComboBox snapBox;
    IconButton fullScreenButton { "maximize-2", "Full screen playlist (Ctrl+Shift+F5)" };
    juce::Rectangle<int> headerArea;

    double pixelsPerBeat = 24.0, viewBeat = 0.0;
    int viewY = 0;
    static constexpr int laneHeight = 46;

    juce::Array<int> selection;                     // placement ids
    juce::Array<te::EditItemID> audioSelection;     // audio and automation clips

    /// A copied clip: a pattern placement, an audio clip (copied from the clip, which must
    /// still exist when pasted) or an automation clip (of an automation channel).
    struct ClipData { int pattern, lane; double start, length; te::EditItemID audio, automationTrack; };
    static std::vector<ClipData>& clipboard();

    // Where a dragged file would land (drawn as a ghost), while dragging over.
    bool dropping = false;
    int dropLane = 0;
    double dropBeat = 0.0;

    Project& project() const    { return session.project(); }

    double snapBeats() const;
    double snapFloor (double beat) const;
    double snapRound (double beat) const;
    double totalBeats() const;

    float beatToX (double beat) const       { return (float) ((beat - viewBeat) * pixelsPerBeat); }
    double xToBeat (float x) const          { return viewBeat + x / pixelsPerBeat; }
    float laneToY (int lane) const          { return (float) (lane * laneHeight - viewY); }
    int yToLane (float y) const             { return juce::jlimit (0, Project::maxLanes - 1, (int) std::floor ((y + (float) viewY) / laneHeight)); }
    double timeToBeat (te::TimePosition) const;
    juce::Rectangle<float> clipBounds (const Project::Placement&) const;
    juce::Rectangle<float> clipBounds (te::Clip&) const;   // an audio or automation clip

    bool isSelected (int id) const          { return selection.contains (id); }
    bool isSelected (const te::Clip& c) const { return audioSelection.contains (c.itemID); }
    void clearSelection()                   { selection.clear(); audioSelection.clear(); }
    void pruneSelection();
    void addClips (const std::vector<ClipData>&, double offset);
    void showAudioClipMenu (te::WaveAudioClip&, juce::Point<int> screenPos);
    void dropFiles (const juce::Array<juce::File>&, juce::Point<int> positionInThis);
    void addFiles (const juce::Array<juce::File>&, int lane, double beat);
    std::unique_ptr<juce::FileChooser> chooser;
    void setDropPosition (juce::Point<int> positionInThis);

    void setViewBeat (double);
    void setViewY (int);
    void updateScrollBars();
    void repaintAll();

    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override;
    void projectPlaylistChanged() override;
    void projectPatternsChanged() override;
    void projectNotesChanged() override;
    void projectStructureChanged() override;
    void projectTransportSettingsChanged() override;

    double lastPlayBeat = -1.0;
    bool wasRecording = false;
    double recordStartBeat = 0.0;
    void updatePlayhead();
    juce::VBlankAttachment vblank { this, [this] { updatePlayhead(); } };

    friend class Grid;
    friend class Ruler;
    friend class LaneHeaders;

    JUCE_DECLARE_NON_COPYABLE (Playlist)
};

} // namespace tune::ui
