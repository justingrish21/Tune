#pragma once

#include "app/Session.h"
#include "app/AppActions.h"
#include "EditorCommands.h"

namespace tune::ui
{
/**
    The playlist (FL Studio's): patterns placed on lanes along the song.

    Click empty space to place the current pattern and drag it into position; drag a clip
    to move it (across lanes too), or its right edge to make it longer (it repeats its
    pattern) or shorter; right-click or right-drag deletes; Ctrl/Cmd-drag selects with a
    rubber band, Shift-click adds to the selection. Clicking a clip makes its pattern
    current. Click or drag in the ruler to move the song position (this switches to song
    mode). Commands (select all, cut/copy/paste, duplicate, quantize, delete, zoom) come from
    the Edit and View menus.
*/
class Playlist  : public juce::Component,
                  public EditorCommands,
                  private Session::Listener,
                  private Project::Listener,
                  private juce::ScrollBar::Listener
{
public:
    Playlist (Session&, AppActions&);
    ~Playlist() override;

    bool canEdit() const override               { return true; }
    bool hasItems() const override;
    bool hasSelection() const override          { return ! selection.isEmpty(); }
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

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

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
    juce::Rectangle<int> headerArea;

    double pixelsPerBeat = 24.0, viewBeat = 0.0;
    int viewY = 0;
    static constexpr int laneHeight = 46;

    juce::Array<int> selection;  // placement ids

    struct ClipData { int pattern, lane; double start, length; };
    static std::vector<ClipData>& clipboard();

    Project& project() const    { return session.project(); }

    double snapBeats() const;
    double snapFloor (double beat) const;
    double snapRound (double beat) const;
    double totalBeats() const;

    float beatToX (double beat) const       { return (float) ((beat - viewBeat) * pixelsPerBeat); }
    double xToBeat (float x) const          { return viewBeat + x / pixelsPerBeat; }
    float laneToY (int lane) const          { return (float) (lane * laneHeight - viewY); }
    int yToLane (float y) const             { return juce::jlimit (0, Project::maxLanes - 1, (int) std::floor ((y + (float) viewY) / laneHeight)); }
    juce::Rectangle<float> clipBounds (const Project::Placement&) const;

    bool isSelected (int id) const          { return selection.contains (id); }
    void pruneSelection();
    void addClips (const std::vector<ClipData>&, double offset);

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
    void projectTransportSettingsChanged() override;

    double lastPlayBeat = -1.0;
    void updatePlayhead();
    juce::VBlankAttachment vblank { this, [this] { updatePlayhead(); } };

    friend class Grid;
    friend class Ruler;
    friend class LaneHeaders;

    JUCE_DECLARE_NON_COPYABLE (Playlist)
};

} // namespace tune::ui
