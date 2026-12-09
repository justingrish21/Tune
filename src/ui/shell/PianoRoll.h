#pragma once

#include "app/Session.h"
#include "app/AppActions.h"
#include "EditorCommands.h"
#include "ui/controls/IconButton.h"
#include "engine/Music.h"

namespace tune::ui
{
/**
    The piano roll (FL Studio's): the selected channel's notes in the current pattern.

    Click empty space to draw a note (as long as the last one touched) and drag it into
    place; drag a note to move it, or its right edge to resize it; right-click or
    right-drag deletes; Ctrl/Cmd-drag selects with a rubber band, Shift-click adds to the
    selection. Up/Down transpose the selection (Shift: an octave), Left/Right nudge it by
    the snap. The keys on the left play the channel; the lane at the bottom sets velocity.
    Commands (select all, cut/copy/paste, duplicate, quantize, delete, zoom) come from the
    main window's Edit and View menus.

    Tools (FL's): draw (the above), paint (drag across to lay down a run of notes), delete
    (click or drag over notes), select (drag a box; drag a note to move the selection) and
    slice (drag a line across notes to split them there), chord (click to stamp a chord,
    in the project key when there is one). Ghost notes show the other
    channels' notes in the same pattern, faded, to stay in key.
*/
class PianoRoll  : public juce::Component,
                   public EditorCommands,
                   private Session::Listener,
                   private Project::Listener,
                   private juce::ScrollBar::Listener
{
public:
    PianoRoll (Session&, AppActions&);
    ~PianoRoll() override;

    bool hasChannel() const;
    bool hasNotes() const;
    bool hasSelection() const override;
    static bool canPaste();

    bool canEdit() const override           { return hasChannel(); }
    bool hasItems() const override          { return hasNotes(); }
    bool canPasteItems() const override     { return canPaste(); }
    juce::String getItemName() const override { return "Notes"; }

    void selectAll() override;
    void deleteSelected() override;
    void copySelected() override;
    void cutSelected() override;
    /// Pastes the copied notes where they were copied from, selected, ready to drag.
    void paste() override;
    /// Copies the selection (or every note) to just after itself (Ctrl+B).
    void duplicate() override;
    /// Moves note starts (the selection's, or all) to the nearest snap line.
    void quantize() override;
    /// Horizontal zoom around the centre of the view.
    void zoom (double factor) override;

    enum class Tool { draw, paint, erase, select, slice, chord };
    Tool getTool() const noexcept           { return tool; }
    void setTool (Tool);
    static juce::String toolName (Tool);

    bool areGhostNotesShown() const noexcept { return ghostNotes; }
    void setGhostNotesShown (bool);

    /// "Show All Key Labels": every key on the keyboard shows its note name, not just the Cs.
    bool areKeyLabelsShown() const noexcept  { return keyLabels; }
    void setKeyLabelsShown (bool);

    /// Fills the keyboard's right-click menu: the owner adds its commands, so they show their
    /// shortcuts and ticks as in the main menus.
    std::function<void (juce::PopupMenu&)> addKeyboardMenuItems;

    /// The full screen button; the owner decides what full screen means here.
    std::function<void()> onFullScreenClicked;
    void setFullScreenShown (bool);

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    class Keys;
    class Grid;
    class Ruler;
    class VelocityLane;

private:
    Session& session;
    AppActions& actions;

    std::unique_ptr<Keys> keys;
    std::unique_ptr<Grid> grid;
    std::unique_ptr<Ruler> ruler;
    std::unique_ptr<VelocityLane> velocityLane;
    juce::ScrollBar hScroll { false }, vScroll { true };
    juce::ComboBox snapBox;
    IconButton drawButton { "pencil", {} }, paintButton { "paintbrush", {} }, eraseButton { "eraser", {} },
               selectButton { "box-select", {} }, sliceButton { "slice", {} }, chordButton { "layers", {} };
    juce::ComboBox chordBox;
    music::Chord chord = music::Chord::inKeyTriad;
    void rebuildChordBox();

    // The project key (shades the rows outside its scale) and key lock (notes stay in it).
    std::optional<music::Key> projectKey() const;
    bool isScaleLocked() const;
    int fitPitch (int pitch) const;
    std::optional<music::Key> shownKey;
    IconButton cutButton { "scissors", "Cut" }, copyButton { "copy", "Copy" }, pasteButton { "clipboard-paste", "Paste" };
    IconButton ghostButton { "ghost", "Ghost notes: show the other channels' notes in this pattern (Alt+G)" };
    IconButton fullScreenButton { "maximize-2", "Full screen piano roll (Ctrl+Shift+F)" };
    juce::Rectangle<int> toolsArea;
    Tool tool = Tool::draw;
    bool ghostNotes = true;
    bool keyLabels = false;
    void updateToolButtons();
    void sliceNotes (double beat, int lowPitch, int highPitch);
    juce::Rectangle<int> headerArea;

    // View: pixels per beat, the beat at the left edge, the scroll offset from the top
    // of the note range (MIDI 127 at the top).
    double pixelsPerBeat = 96.0, viewBeat = 0.0;
    int viewY = 0;
    static constexpr int rowHeight = 14;

    juce::Array<juce::ValueTree> selection;  // note states
    double lastLength = 0.25;
    int lastVelocity = 100;
    int auditioning = -1;
    te::EditItemID shownChannel;
    bool needsCentring = true;

    struct NoteData { int pitch; double start, length; int velocity; };
    static std::vector<NoteData>& clipboard();

    Project& project() const    { return session.project(); }
    te::AudioTrack* track() const;
    te::MidiList* notes() const;
    void edit (const std::function<void (te::MidiList&, juce::UndoManager&)>&);

    double snapBeats() const;
    double snapFloor (double beat) const;
    double snapRound (double beat) const;
    double totalBeats() const;

    float beatToX (double beat) const       { return (float) ((beat - viewBeat) * pixelsPerBeat); }
    double xToBeat (float x) const          { return viewBeat + x / pixelsPerBeat; }
    float pitchToY (int pitch) const        { return (float) ((127 - pitch) * rowHeight - viewY); }
    int yToPitch (float y) const            { return juce::jlimit (0, 127, 127 - (int) std::floor ((y + (float) viewY) / rowHeight)); }
    juce::Rectangle<float> noteBounds (const te::MidiNote&) const;

    bool isSelected (const te::MidiNote&) const;
    void pruneSelection();
    void transposeSelection (int semitones);
    void stepSelectionInScale (int steps);  // key lock: Up/Down move each note a scale step
    void nudgeSelection (double beats);
    void addNotes (const std::vector<NoteData>&, double offset);

    void audition (int note);
    void stopAudition();

    void setViewBeat (double);
    void setViewY (int);
    void centreOnNotes();
    void updateScrollBars();
    void repaintNotes();
    void channelOrPatternChanged();

    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override;
    void projectNotesChanged() override;
    void projectSelectionChanged() override;
    void projectPatternsChanged() override;
    void projectStructureChanged() override;
    void projectTransportSettingsChanged() override;

    double lastPlayBeat = -1.0;
    void updatePlayhead();
    juce::VBlankAttachment vblank { this, [this] { updatePlayhead(); } };

    friend class Keys;
    friend class Grid;
    friend class Ruler;
    friend class VelocityLane;

    JUCE_DECLARE_NON_COPYABLE (PianoRoll)
};

} // namespace tune::ui
