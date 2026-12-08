#include "Playlist.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
namespace
{
    constexpr int headerHeight = 40;
    constexpr int rulerHeight = 22;
    constexpr int laneHeaderWidth = 72;
    constexpr int scrollBarSize = 10;
    constexpr double minPixelsPerBeat = 2.0, maxPixelsPerBeat = 240.0;
    constexpr float resizeEdge = 6.0f;

    enum SnapId { snapBar = 1, snapBeat, snapStep, snapNone };
}

//==============================================================================
/** The lanes, with the clips placed on them, bar lines, the song end and the playhead. */
class Playlist::Grid  : public juce::Component
{
public:
    explicit Grid (Playlist& o) : owner (o) {}

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        const auto w = (float) getWidth();
        auto& p = owner.project();

        // Lanes, alternately shaded.
        const auto clip = g.getClipBounds();

        for (int lane = owner.yToLane ((float) clip.getY()); lane <= owner.yToLane ((float) clip.getBottom()); ++lane)
        {
            const auto y = owner.laneToY (lane);
            g.setColour (lane % 2 == 0 ? c.surface : c.sunken.interpolatedWith (c.surface, 0.5f));
            g.fillRect (0.0f, y, w, (float) laneHeight);
            g.setColour (c.separator.withAlpha (0.5f));
            g.fillRect (0.0f, y + laneHeight - 1.0f, w, 1.0f);
        }

        // Bar and beat lines.
        const auto bar = p.getBeatsPerBar();
        const auto beat = p.getStepLength().inBeats() * p.getStepsPerBeat();
        const auto first = owner.xToBeat (0.0f), last = owner.xToBeat (w);
        const bool drawBeats = beat * owner.pixelsPerBeat >= 8.0;
        const auto barPixels = bar * owner.pixelsPerBeat;
        const int barEvery = barPixels >= 12.0 ? 1 : barPixels >= 6.0 ? 2 : barPixels >= 3.0 ? 4 : 8;

        for (int i = juce::jmax (0, (int) std::floor (first / beat)); i * beat <= last; ++i)
        {
            const auto b = i * beat;
            const auto x = std::round (owner.beatToX (b));
            const bool isBar = std::abs (std::remainder (b, bar)) < 1.0e-6;

            if (isBar)
            {
                const auto barIndex = (int) std::round (b / bar);

                if (barIndex % barEvery != 0)
                    continue;

                g.setColour (barIndex % (barEvery * 4) == 0 ? c.textTertiary.withAlpha (0.55f) : c.separator);
            }
            else
            {
                if (! drawBeats)
                    continue;

                g.setColour (c.separator.withAlpha (0.35f));
            }

            g.fillRect (x, 0.0f, 1.0f, (float) getHeight());
        }

        // The song's end.
        if (p.getSongLengthBeats() > 0.0)
        {
            const auto endX = owner.beatToX (p.getEdit().tempoSequence.toBeats (p.getSongTimeRange().getEnd()).inBeats());

            if (endX < w)
            {
                g.setColour (c.window.withAlpha (0.35f));
                g.fillRect (juce::jmax (0.0f, endX), 0.0f, w - juce::jmax (0.0f, endX), (float) getHeight());
            }
        }

        // Clips.
        for (auto& placement : p.getPlacements())
        {
            const auto r = owner.clipBounds (placement);

            if (g.clipRegionIntersects (r.getSmallestIntegerContainer().expanded (1)))
                drawClip (g, placement, r);
        }

        // Rubber band.
        if (dragMode == DragMode::select)
        {
            const auto band = juce::Rectangle<float> (bandStart, bandEnd);
            g.setColour (c.accent.withAlpha (0.15f));
            g.fillRect (band);
            g.setColour (c.accent);
            g.drawRect (band, 1.0f);
        }

        // Song position.
        if (owner.lastPlayBeat >= 0.0)
        {
            g.setColour (c.accent);
            g.fillRect (owner.beatToX (owner.lastPlayBeat) - 0.5f, 0.0f, 1.5f, (float) getHeight());
        }
    }

    void drawClip (juce::Graphics& g, const Project::Placement& placement, juce::Rectangle<float> r)
    {
        const auto& c = colours();
        auto& p = owner.project();
        const auto colour = p.getPatternColour (placement.pattern);
        const bool selected = owner.isSelected (placement.id);
        const bool current = placement.pattern == p.getCurrentPattern();
        const auto body = r.reduced (0.5f, 1.5f);

        g.setColour (colour.withAlpha (selected ? 0.55f : 0.32f));
        g.fillRoundedRectangle (body, 3.0f);

        // Title strip with the pattern's name.
        auto title = body.withHeight (15.0f);
        g.setColour (colour.withAlpha (selected ? 1.0f : 0.85f));
        g.fillRoundedRectangle (title, 3.0f);
        g.fillRect (title.withTrimmedTop (8.0f));

        if (body.getWidth() > 18.0f)
        {
            g.setColour (colour.contrasting (0.8f));
            g.setFont (fonts::medium (10.0f));
            g.drawText (p.getPatternName (placement.pattern), title.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
        }

        // The pattern's notes (every channel), repeated across the clip.
        auto notesArea = body.withTrimmedTop (16.0f).reduced (2.0f, 3.0f);
        drawNotes (g, placement, notesArea, colour);

        // Where the pattern repeats.
        const auto patternBeats = p.getBeatsPerBar() * p.getPatternBars (placement.pattern);
        g.setColour (colour.withAlpha (0.6f));

        for (double b = patternBeats; b < placement.length - 1.0e-6; b += patternBeats)
        {
            const auto x = owner.beatToX (placement.start + b);
            g.fillRect (x, body.getY() + 16.0f, 1.0f, body.getHeight() - 16.0f);
        }

        g.setColour (selected ? juce::Colours::white : current ? colour.brighter (0.4f) : colour.darker (0.3f));
        g.drawRoundedRectangle (body, 3.0f, selected ? 1.5f : 1.0f);
        juce::ignoreUnused (c);
    }

    void drawNotes (juce::Graphics& g, const Project::Placement& placement, juce::Rectangle<float> area, juce::Colour colour)
    {
        auto& p = owner.project();

        if (area.getHeight() < 4.0f || area.getWidth() < 4.0f)
            return;

        int lowest = 127, highest = 0;
        juce::Array<te::MidiList*> lists;

        for (auto* track : p.getChannels())
            if (auto* clip = p.getPatternClip (*track, placement.pattern))
            {
                auto& list = clip->getSequence();
                lists.add (&list);

                for (auto* n : list.getNotes())
                {
                    lowest = juce::jmin (lowest, n->getNoteNumber());
                    highest = juce::jmax (highest, n->getNoteNumber());
                }
            }

        if (lowest > highest)
            return;

        lowest -= 1;
        highest += 1;
        const auto rows = (float) (highest - lowest + 1);
        const auto rowH = juce::jmin (4.0f, area.getHeight() / rows);
        const auto top = area.getCentreY() - rowH * rows * 0.5f;
        const auto patternBeats = p.getBeatsPerBar() * p.getPatternBars (placement.pattern);
        const juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (area.getSmallestIntegerContainer());
        g.setColour (colour.darker (0.55f));

        for (double offset = 0.0; offset < placement.length - 1.0e-6; offset += patternBeats)
            for (auto* list : lists)
                for (auto* n : list->getNotes())
                {
                    const auto start = n->getStartBeat().inBeats();

                    if (start >= patternBeats || offset + start >= placement.length)
                        continue;

                    const auto x = owner.beatToX (placement.start + offset + start);
                    const auto len = juce::jmin (n->getLengthBeats().inBeats(), placement.length - offset - start);
                    const auto y = top + (float) (highest - n->getNoteNumber()) * rowH;
                    g.fillRect (x, y, juce::jmax (1.0f, (float) (len * owner.pixelsPerBeat) - 1.0f), juce::jmax (1.0f, rowH - 0.5f));
                }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto hit = clipAt (e.position);
        setMouseCursor (hit.id != 0 && isOnRightEdge (hit, e.position.x) ? juce::MouseCursor::LeftRightResizeCursor
                        : hit.id != 0 ? juce::MouseCursor::DraggingHandCursor
                                      : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        owner.grabKeyboardFocus();
        auto& p = owner.project();
        p.beginUndoStep();
        const auto hit = clipAt (e.position);

        if (e.mods.isPopupMenu())
        {
            dragMode = DragMode::erase;
            eraseAt (e.position);
            return;
        }

        if (e.mods.isCommandDown() || (hit.id == 0 && e.mods.isShiftDown()))
        {
            dragMode = DragMode::select;
            bandStart = bandEnd = e.position;
            selectionBefore = e.mods.isShiftDown() ? owner.selection : juce::Array<int>();
            return;
        }

        if (hit.id != 0)
        {
            if (e.mods.isShiftDown())
            {
                if (owner.isSelected (hit.id))  owner.selection.removeFirstMatchingValue (hit.id);
                else                            owner.selection.add (hit.id);

                repaint();
                dragMode = DragMode::none;
                return;
            }

            if (! owner.isSelected (hit.id))
                owner.selection = { hit.id };

            p.setCurrentPattern (hit.pattern);
            dragMode = isOnRightEdge (hit, e.position.x) ? DragMode::resize : DragMode::move;
            startDrag (hit, e.position);
            repaint();
            return;
        }

        // Empty space: place the current pattern, and keep dragging it.
        const auto start = juce::jmax (0.0, owner.snapFloor (owner.xToBeat (e.position.x)));
        const auto id = p.addPlacement (p.getCurrentPattern(), owner.yToLane (e.position.y), start);

        if (id != 0)
        {
            owner.selection = { id };
            dragMode = DragMode::move;
            startDrag (p.getPlacement (id), e.position);
        }

        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        switch (dragMode)
        {
            case DragMode::move:    dragClips (e.position, false); break;
            case DragMode::resize:  dragClips (e.position, true); break;
            case DragMode::erase:   eraseAt (e.position); break;
            case DragMode::select:
            {
                bandEnd = e.position;
                const auto band = juce::Rectangle<float> (bandStart, bandEnd);
                auto newSelection = selectionBefore;

                for (auto& placement : owner.project().getPlacements())
                    if (band.intersects (owner.clipBounds (placement)))
                        newSelection.addIfNotAlreadyThere (placement.id);

                owner.selection = newSelection;
                repaint();
                break;
            }
            case DragMode::none:
                break;
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragMode == DragMode::select)
            repaint();

        dragMode = DragMode::none;
        originals.clear();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.mods.isCommandDown())
        {
            const auto beatAtMouse = owner.xToBeat (e.position.x);
            owner.pixelsPerBeat = juce::jlimit (minPixelsPerBeat, maxPixelsPerBeat,
                                                owner.pixelsPerBeat * std::pow (1.0025, wheel.deltaY * 120.0 * (wheel.isReversed ? -1 : 1)));
            owner.setViewBeat (beatAtMouse - e.position.x / owner.pixelsPerBeat);
            return;
        }

        const auto dx = wheel.deltaX != 0.0f ? wheel.deltaX : (e.mods.isShiftDown() ? wheel.deltaY : 0.0f);
        const auto dy = e.mods.isShiftDown() ? 0.0f : wheel.deltaY;

        if (dx != 0.0f)
            owner.setViewBeat (owner.viewBeat - dx * 240.0 / owner.pixelsPerBeat);

        if (dy != 0.0f)
            owner.setViewY (owner.viewY - juce::roundToInt (dy * 240.0f));
    }

private:
    enum class DragMode { none, move, resize, select, erase };

    Playlist& owner;
    DragMode dragMode = DragMode::none;
    std::vector<Project::Placement> originals;
    double anchorBeat = 0.0, anchorStart = 0.0, anchorEnd = 0.0;
    int anchorLane = 0;
    juce::Point<float> bandStart, bandEnd;
    juce::Array<int> selectionBefore;

    Project::Placement clipAt (juce::Point<float> pos) const
    {
        const auto all = owner.project().getPlacements();

        for (int i = all.size(); --i >= 0;)  // the last drawn is on top
            if (owner.clipBounds (all.getReference (i)).contains (pos))
                return all[i];

        return {};
    }

    bool isOnRightEdge (const Project::Placement& placement, float x) const
    {
        const auto r = owner.clipBounds (placement);
        return r.getWidth() > resizeEdge * 2.0f && x >= r.getRight() - resizeEdge;
    }

    void startDrag (const Project::Placement& anchor, juce::Point<float> pos)
    {
        originals.clear();

        for (auto& placement : owner.project().getPlacements())
            if (owner.isSelected (placement.id))
                originals.push_back (placement);

        anchorBeat = owner.xToBeat (pos.x);
        anchorLane = owner.yToLane (pos.y);
        anchorStart = anchor.start;
        anchorEnd = anchor.start + anchor.length;
    }

    void dragClips (juce::Point<float> pos, bool resizing)
    {
        if (originals.empty())
            return;

        auto& p = owner.project();
        const auto rawDelta = owner.xToBeat (pos.x) - anchorBeat;
        const auto snap = owner.snapBeats();
        const auto minLength = snap > 0.0 ? snap : p.getStepLength().inBeats();

        if (resizing)
        {
            // The anchor clip's end lands on the snap grid; the others change by as much.
            const auto newEnd = juce::jmax (anchorStart + minLength, owner.snapRound (anchorEnd + rawDelta));
            const auto change = newEnd - anchorEnd;

            for (auto& o : originals)
                p.setPlacementLength (o.id, juce::jmax (minLength, o.length + change));

            return;
        }

        // Moving: the anchor clip's start lands on the snap grid; the rest keep their spacing.
        auto change = owner.snapRound (anchorStart + rawDelta) - anchorStart;
        auto lanes = owner.yToLane (pos.y) - anchorLane;
        double earliest = std::numeric_limits<double>::max();
        int lowest = Project::maxLanes, highest = 0;

        for (auto& o : originals)
        {
            earliest = juce::jmin (earliest, o.start);
            lowest = juce::jmin (lowest, o.lane);
            highest = juce::jmax (highest, o.lane);
        }

        change = juce::jmax (change, -earliest);
        lanes = juce::jlimit (-lowest, Project::maxLanes - 1 - highest, lanes);

        for (auto& o : originals)
            p.movePlacement (o.id, o.lane + lanes, o.start + change);
    }

    void eraseAt (juce::Point<float> pos)
    {
        if (const auto hit = clipAt (pos); hit.id != 0)
        {
            owner.selection.removeFirstMatchingValue (hit.id);
            owner.project().removePlacement (hit.id);
            repaint();
        }
    }
};

//==============================================================================
/** Bar numbers above the lanes. Click or drag to move the song position. */
class Playlist::Ruler  : public juce::Component,
                         public juce::SettableTooltipClient
{
public:
    explicit Ruler (Playlist& o) : owner (o)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Click to play the song from here");
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto& p = owner.project();
        g.fillAll (c.panel);

        const auto bar = p.getBeatsPerBar();
        const auto last = owner.xToBeat ((float) getWidth());
        const auto barWidth = bar * owner.pixelsPerBeat;
        const int labelEvery = barWidth >= 32.0 ? 1 : barWidth >= 16.0 ? 2 : barWidth >= 8.0 ? 4 : barWidth >= 4.0 ? 8 : 16;
        const auto songEnd = p.getSongLengthBeats();

        for (int i = juce::jmax (0, (int) std::floor (owner.xToBeat (0.0f) / bar)); i * bar <= last; ++i)
        {
            if (i % labelEvery != 0)
                continue;

            const auto x = std::round (owner.beatToX (i * bar));
            g.setColour (c.textTertiary);
            g.fillRect (x, (float) getHeight() - 9.0f, 1.0f, 9.0f);
            g.setColour (i * bar < songEnd ? c.textSecondary : c.textTertiary);
            g.setFont (fonts::medium (fonts::caption));
            g.drawText (juce::String (i + 1), juce::Rectangle<float> (x + 3.0f, 0.0f, 40.0f, (float) getHeight() - 2.0f),
                        juce::Justification::centredLeft, false);
        }

        if (owner.lastPlayBeat >= 0.0)
        {
            const auto x = owner.beatToX (owner.lastPlayBeat);
            juce::Path head;
            head.addTriangle (x - 5.0f, 0.0f, x + 5.0f, 0.0f, x, 7.0f);
            g.setColour (c.accent);
            g.fillPath (head);
        }

        g.setColour (c.separator);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void mouseDown (const juce::MouseEvent& e) override  { setPosition (e.position.x); }
    void mouseDrag (const juce::MouseEvent& e) override  { setPosition (e.position.x); }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        owner.grid->mouseWheelMove (e.getEventRelativeTo (owner.grid.get()), wheel);
    }

private:
    Playlist& owner;

    void setPosition (float x)
    {
        owner.project().setSongPosition (juce::jmax (0.0, owner.snapFloor (owner.xToBeat (x))));
        owner.updatePlayhead();
    }
};

//==============================================================================
/** Lane numbers down the left. */
class Playlist::LaneHeaders  : public juce::Component
{
public:
    explicit LaneHeaders (Playlist& o) : owner (o) {}

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        g.fillAll (c.panel);
        const auto clip = g.getClipBounds();

        for (int lane = owner.yToLane ((float) clip.getY()); lane <= owner.yToLane ((float) clip.getBottom()); ++lane)
        {
            const auto y = owner.laneToY (lane);
            g.setColour (c.textSecondary);
            g.setFont (fonts::medium (fonts::caption));
            g.drawText ("Track " + juce::String (lane + 1), juce::Rectangle<float> (metrics::m, y, (float) getWidth() - metrics::m, (float) laneHeight),
                        juce::Justification::centredLeft, false);
            g.setColour (c.separator.withAlpha (0.5f));
            g.fillRect (0.0f, y + laneHeight - 1.0f, (float) getWidth(), 1.0f);
        }

        g.setColour (c.separator);
        g.fillRect (getWidth() - 1, 0, 1, getHeight());
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        owner.grid->mouseWheelMove (e.getEventRelativeTo (owner.grid.get()), wheel);
    }

private:
    Playlist& owner;
};

//==============================================================================
Playlist::Playlist (Session& s, AppActions& a) : session (s), actions (a)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    grid = std::make_unique<Grid> (*this);
    ruler = std::make_unique<Ruler> (*this);
    laneHeaders = std::make_unique<LaneHeaders> (*this);

    for (auto* c : std::initializer_list<juce::Component*> { grid.get(), ruler.get(), laneHeaders.get() })
        addAndMakeVisible (c);

    for (auto* sb : { &hScroll, &vScroll })
    {
        sb->setAutoHide (false);
        sb->addListener (this);
        addAndMakeVisible (sb);
    }

    snapBox.addItem ("Bar", snapBar);
    snapBox.addItem ("Beat", snapBeat);
    snapBox.addItem ("Step", snapStep);
    snapBox.addItem ("None", snapNone);
    snapBox.setSelectedId (session.engine().getSettings().getIntValue ("tune.playlist.snap", snapBar), juce::dontSendNotification);
    snapBox.setTooltip ("Snap: where clips land when placed, moved and resized");
    snapBox.setWantsKeyboardFocus (false);
    snapBox.onChange = [this] { session.engine().getSettings().setValue ("tune.playlist.snap", snapBox.getSelectedId()); };
    addAndMakeVisible (snapBox);

    session.addListener (this);
    project().addListener (this);
}

Playlist::~Playlist()
{
    project().removeListener (this);
    session.removeListener (this);
}

std::vector<Playlist::ClipData>& Playlist::clipboard()
{
    static std::vector<ClipData> clips;
    return clips;
}

bool Playlist::hasItems() const
{
    return ! project().getPlacements().isEmpty();
}

double Playlist::snapBeats() const
{
    auto& p = project();
    const auto step = p.getStepLength().inBeats();

    switch (snapBox.getSelectedId())
    {
        case snapBeat:  return step * p.getStepsPerBeat();
        case snapStep:  return step;
        case snapNone:  return 0.0;
        case snapBar:
        default:        return p.getBeatsPerBar();
    }
}

double Playlist::snapFloor (double beat) const
{
    const auto s = snapBeats();
    return s > 0.0 ? std::floor (beat / s + 1.0e-6) * s : beat;
}

double Playlist::snapRound (double beat) const
{
    const auto s = snapBeats();
    return s > 0.0 ? std::round (beat / s) * s : beat;
}

double Playlist::totalBeats() const
{
    auto& p = project();
    const auto visible = grid->getWidth() / pixelsPerBeat;
    return juce::jmax (p.getSongLengthBeats() + p.getBeatsPerBar() * 16.0, p.getBeatsPerBar() * 64.0, viewBeat + visible);
}

juce::Rectangle<float> Playlist::clipBounds (const Project::Placement& placement) const
{
    const auto x = beatToX (placement.start);
    const auto w = juce::jmax (4.0f, (float) (placement.length * pixelsPerBeat));
    return { x, laneToY (placement.lane), w, (float) laneHeight };
}

void Playlist::pruneSelection()
{
    auto& p = project();

    for (int i = selection.size(); --i >= 0;)
        if (p.getPlacement (selection.getUnchecked (i)).id == 0)
            selection.remove (i);
}

//==============================================================================
void Playlist::selectAll()
{
    selection.clear();

    for (auto& placement : project().getPlacements())
        selection.add (placement.id);

    grid->repaint();
}

void Playlist::deleteSelected()
{
    if (selection.isEmpty())
        return;

    const auto doomed = selection;
    selection.clear();
    project().beginUndoStep();

    for (auto id : doomed)
        project().removePlacement (id);

    grid->repaint();
}

void Playlist::copySelected()
{
    if (selection.isEmpty())
        return;

    auto& board = clipboard();
    board.clear();

    for (auto& placement : project().getPlacements())
        if (isSelected (placement.id))
            board.push_back ({ placement.pattern, placement.lane, placement.start, placement.length });

    actions.flash (board.size() == 1 ? "Copied 1 clip." : "Copied " + juce::String ((int) board.size()) + " clips.");
}

void Playlist::cutSelected()
{
    copySelected();
    deleteSelected();
}

void Playlist::addClips (const std::vector<ClipData>& data, double offset)
{
    auto& p = project();
    juce::Array<int> added;

    for (auto& d : data)
    {
        if (const auto id = p.addPlacement (d.pattern, d.lane, d.start + offset); id != 0)
        {
            if (std::abs (p.getPlacement (id).length - d.length) > 1.0e-9)
                p.setPlacementLength (id, d.length);

            added.add (id);
        }
    }

    selection = added;
    grid->repaint();
}

void Playlist::paste()
{
    if (clipboard().empty())
        return;

    project().beginUndoStep();
    addClips (clipboard(), 0.0);
}

void Playlist::duplicate()
{
    std::vector<ClipData> data;
    double start = std::numeric_limits<double>::max(), end = 0.0;

    for (auto& placement : project().getPlacements())
    {
        if (selection.isEmpty() || isSelected (placement.id))
        {
            data.push_back ({ placement.pattern, placement.lane, placement.start, placement.length });
            start = juce::jmin (start, placement.start);
            end = juce::jmax (end, placement.start + placement.length);
        }
    }

    if (data.empty())
        return;

    // Like FL: the copy goes straight after, starting on a bar line.
    const auto bar = project().getBeatsPerBar();
    const auto from = std::floor (start / bar + 1.0e-6) * bar;
    const auto span = juce::jmax (bar, std::ceil ((end - from) / bar - 1.0e-6) * bar);

    project().beginUndoStep();
    addClips (data, span);
}

void Playlist::quantize()
{
    if (snapBeats() <= 0.0)
        return;

    auto& p = project();
    p.beginUndoStep();
    const bool onlySelected = ! selection.isEmpty();

    for (auto& placement : p.getPlacements())
        if (! onlySelected || isSelected (placement.id))
            p.movePlacement (placement.id, placement.lane, snapRound (placement.start));

    actions.flash (onlySelected ? "Quantized the selected clips." : "Quantized all clips.");
}

void Playlist::zoom (double factor)
{
    const auto centre = xToBeat ((float) grid->getWidth() * 0.5f);
    pixelsPerBeat = juce::jlimit (minPixelsPerBeat, maxPixelsPerBeat, pixelsPerBeat * factor);
    setViewBeat (centre - grid->getWidth() * 0.5 / pixelsPerBeat);
}

bool Playlist::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::escapeKey) && ! selection.isEmpty())
    {
        selection.clear();
        grid->repaint();
        return true;
    }

    return false;
}

//==============================================================================
void Playlist::setViewBeat (double beat)
{
    viewBeat = juce::jlimit (0.0, juce::jmax (0.0, totalBeats() - grid->getWidth() / pixelsPerBeat), beat);
    updateScrollBars();
    grid->repaint();
    ruler->repaint();
}

void Playlist::setViewY (int y)
{
    viewY = juce::jlimit (0, juce::jmax (0, Project::maxLanes * laneHeight - grid->getHeight()), y);
    updateScrollBars();
    grid->repaint();
    laneHeaders->repaint();
}

void Playlist::updateScrollBars()
{
    hScroll.setRangeLimits (0.0, totalBeats(), juce::dontSendNotification);
    hScroll.setCurrentRange (viewBeat, grid->getWidth() / pixelsPerBeat, juce::dontSendNotification);
    vScroll.setRangeLimits (0.0, (double) Project::maxLanes * laneHeight, juce::dontSendNotification);
    vScroll.setCurrentRange (viewY, grid->getHeight(), juce::dontSendNotification);
}

void Playlist::scrollBarMoved (juce::ScrollBar* bar, double newRangeStart)
{
    if (bar == &hScroll)    setViewBeat (newRangeStart);
    else                    setViewY (juce::roundToInt (newRangeStart));
}

void Playlist::repaintAll()
{
    updateScrollBars();
    repaint();
}

void Playlist::sessionProjectAboutToChange()
{
    selection.clear();
    project().removeListener (this);
}

void Playlist::sessionProjectChanged()
{
    project().removeListener (this);
    project().addListener (this);
    selection.clear();
    viewBeat = 0.0;
    viewY = 0;
    repaintAll();
}

void Playlist::projectPlaylistChanged()             { pruneSelection(); repaintAll(); }
void Playlist::projectPatternsChanged()             { repaintAll(); }
void Playlist::projectNotesChanged()                { grid->repaint(); }
void Playlist::projectTransportSettingsChanged()    { repaintAll(); }

void Playlist::updatePlayhead()
{
    auto& p = project();
    const auto beat = p.getSongPlayBeat();

    if (std::abs (beat - lastPlayBeat) < 1.0e-4)
        return;

    // Follow the song while it plays.
    if (beat >= 0.0 && p.isPlaying() && grid->getWidth() > 0)
    {
        const auto x = beatToX (beat);

        if (x > grid->getWidth() * 0.92f || x < 0.0f)
            setViewBeat (beat - grid->getWidth() * 0.05 / pixelsPerBeat);
    }

    const auto oldX = beatToX (lastPlayBeat), newX = beatToX (beat);
    const auto oldBeat = lastPlayBeat;
    lastPlayBeat = beat;

    for (auto x : { oldBeat >= 0.0 ? oldX : -100.0f, beat >= 0.0 ? newX : -100.0f })
    {
        if (x > -50.0f)
        {
            grid->repaint (juce::Rectangle<float> (x - 2.0f, 0.0f, 5.0f, (float) grid->getHeight()).getSmallestIntegerContainer());
            ruler->repaint (juce::Rectangle<float> (x - 6.0f, 0.0f, 13.0f, (float) ruler->getHeight()).getSmallestIntegerContainer());
        }
    }
}

//==============================================================================
void Playlist::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.window);

    auto header = headerArea.reduced (metrics::l, 0);
    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    g.drawText ("Playlist", header, juce::Justification::centredLeft, false);

    auto& p = project();
    const auto titleWidth = (int) juce::GlyphArrangement::getStringWidth (fonts::semibold (fonts::title), "Playlist");
    auto detail = header.withTrimmedLeft (titleWidth + metrics::m).withTrimmedRight (snapBox.getWidth() + metrics::m);
    g.setColour (c.textSecondary);
    g.setFont (fonts::regular (fonts::body));

    juce::String text;

    if (p.getPlacements().isEmpty())
        text = "Click to place " + p.getPatternName (p.getCurrentPattern()) + ".";
    else
        text = p.getPlayMode() == Project::PlayMode::song ? "Song mode" : "Pattern mode: switch to song mode to play the playlist";

    g.drawText (text, detail, juce::Justification::centredLeft, true);

    g.setColour (c.separator);
    g.fillRect (0, ruler->getY(), laneHeaderWidth, ruler->getHeight());
}

void Playlist::resized()
{
    auto r = getLocalBounds();
    headerArea = r.removeFromTop (headerHeight);
    snapBox.setBounds (headerArea.reduced (metrics::l, 0).removeFromRight (100).withSizeKeepingCentre (100, 26));

    hScroll.setBounds (r.removeFromBottom (scrollBarSize).withTrimmedLeft (laneHeaderWidth).withTrimmedRight (scrollBarSize));

    auto rulerRow = r.removeFromTop (rulerHeight);
    ruler->setBounds (rulerRow.withTrimmedLeft (laneHeaderWidth).withTrimmedRight (scrollBarSize));

    vScroll.setBounds (r.removeFromRight (scrollBarSize));
    laneHeaders->setBounds (r.removeFromLeft (laneHeaderWidth));
    grid->setBounds (r);

    setViewY (viewY);
    setViewBeat (viewBeat);
}

} // namespace tune::ui
