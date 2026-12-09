#include "PianoRoll.h"
#include "engine/Music.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"

namespace tune::ui
{
namespace
{
    constexpr int headerHeight = metrics::paneHeaderHeight;
    constexpr int rulerHeight = 22;
    constexpr int keysWidth = 64;
    constexpr int velocityHeight = 76;
    constexpr int scrollBarSize = 10;
    constexpr double minPixelsPerBeat = 12.0, maxPixelsPerBeat = 960.0;
    constexpr float resizeEdge = 6.0f;

    bool isBlackKey (int note)
    {
        const auto n = note % 12;
        return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
    }

    // Snap choices; "Step" follows the time signature (a sixteenth).
    enum SnapId { snapBar = 1, snapBeat, snapHalf, snapThird, snapStep, snapSixth, snapEighth, snapNone };
}

//==============================================================================
/** The grid: notes over rows of keys, bar/beat/step lines and the playhead. */
class PianoRoll::Grid  : public juce::Component
{
public:
    explicit Grid (PianoRoll& o) : owner (o)
    {
        setRepaintsOnMouseActivity (false);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        const auto w = (float) getWidth();
        auto& p = owner.project();

        // Rows: black keys darker, or with a project key, the notes outside its scale (the
        // tonic tinted); a line under each C.
        const auto clip = g.getClipBounds();
        const int topPitch = owner.yToPitch ((float) clip.getY());
        const int bottomPitch = owner.yToPitch ((float) clip.getBottom());
        const auto key = owner.shownKey;

        for (int pitch = topPitch; pitch >= bottomPitch; --pitch)
        {
            const auto y = owner.pitchToY (pitch);
            const bool outside = key.has_value() ? ! music::isInScale (*key, pitch) : isBlackKey (pitch);
            g.setColour (outside ? c.sunken : c.surface);
            g.fillRect (0.0f, y, w, (float) rowHeight);

            if (key.has_value() && music::scaleDegree (*key, pitch) == 0)
            {
                g.setColour (c.accent.withAlpha (0.07f));
                g.fillRect (0.0f, y, w, (float) rowHeight);
            }

            if (pitch % 12 == 0)
            {
                g.setColour (c.separator);
                g.fillRect (0.0f, y + rowHeight - 1.0f, w, 1.0f);
            }
        }

        // Lines: steps, beats, bars (skipping the finer ones when zoomed out).
        const auto step = p.getStepLength().inBeats();
        const auto beat = step * p.getStepsPerBeat();
        const auto bar = p.getBeatsPerBar();
        const auto first = owner.xToBeat (0.0f), last = owner.xToBeat (w);
        const bool drawSteps = step * owner.pixelsPerBeat >= 6.0;
        const bool drawBeats = beat * owner.pixelsPerBeat >= 6.0;

        for (int i = juce::jmax (0, (int) std::floor (first / step)); i * step <= last; ++i)
        {
            const auto b = i * step;
            const auto x = std::round (owner.beatToX (b));
            const bool isBar = std::abs (std::remainder (b, bar)) < 1.0e-6;
            const bool isBeat = std::abs (std::remainder (b, beat)) < 1.0e-6;

            if (isBar)              g.setColour (c.border);
            else if (isBeat)        { if (! drawBeats) continue; g.setColour (c.separator); }
            else                    { if (! drawSteps) continue; g.setColour (c.separator.withAlpha (0.35f)); }

            g.fillRect (x, 0.0f, 1.0f, (float) getHeight());
        }

        // Past the end of the pattern.
        const auto endX = owner.beatToX (p.getPatternLengthBeats());

        if (endX < w)
        {
            g.setColour (c.window.withAlpha (0.55f));
            g.fillRect (juce::jmax (0.0f, endX), 0.0f, w - juce::jmax (0.0f, endX), (float) getHeight());
            g.setColour (c.textSecondary.withAlpha (0.6f));
            g.fillRect (endX, 0.0f, 1.5f, (float) getHeight());
        }

        // Ghost notes: the other channels' notes in this pattern, faded, behind this channel's.
        if (owner.ghostNotes)
        {
            for (auto* other : p.getChannels())
            {
                if (other == owner.track())
                    continue;

                if (auto* otherClip = p.getPatternClip (*other))
                {
                    g.setColour (other->getColour().withAlpha (0.28f));

                    for (auto* n : otherClip->getSequence().getNotes())
                    {
                        const auto r = owner.noteBounds (*n);

                        if (g.clipRegionIntersects (r.getSmallestIntegerContainer().expanded (1)))
                            g.fillRoundedRectangle (r.reduced (1.0f, 2.0f), 2.0f);
                    }
                }
            }
        }

        // Notes.
        if (auto* list = owner.notes())
        {
            const auto colour = owner.track() != nullptr ? owner.track()->getColour() : c.accent;

            for (auto* n : list->getNotes())
            {
                const auto r = owner.noteBounds (*n);

                if (! g.clipRegionIntersects (r.getSmallestIntegerContainer().expanded (1)))
                    continue;

                const bool selected = owner.isSelected (*n);
                const auto shade = 0.55f + 0.45f * (float) n->getVelocity() / 127.0f;
                auto fill = colour.withMultipliedBrightness (shade);

                if (selected)
                    fill = fill.interpolatedWith (juce::Colours::white, 0.35f);

                g.setColour (fill);
                const auto radius = juce::jmin (4.0f, r.getHeight() * 0.35f);
                g.fillRoundedRectangle (r.reduced (0.5f, 0.5f), radius);
                g.setColour (selected ? c.accent : colour.darker (0.45f).withAlpha (0.7f));
                g.drawRoundedRectangle (r.reduced (selected ? 0.75f : 0.5f), radius, selected ? 1.5f : 1.0f);

                if (r.getWidth() > 28.0f)
                {
                    g.setColour (Theme::contrast (juce::Colours::white, fill) >= 3.0f ? juce::Colours::white : c.textPrimary);
                    g.setFont (fonts::monoMedium (9.5f));
                    g.drawText (music::noteName (n->getNoteNumber()), r.reduced (4.0f, 0.0f),
                                juce::Justification::centredLeft, false);
                }
            }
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

        // Slice line.
        if (dragMode == DragMode::slice)
        {
            const auto x = owner.beatToX (sliceBeat);
            g.setColour (c.danger);
            g.drawLine (x, juce::jmin (bandStart.y, bandEnd.y) - 4.0f, x, juce::jmax (bandStart.y, bandEnd.y) + 4.0f, 2.0f);
        }

        // Playhead.
        if (owner.lastPlayBeat >= 0.0)
        {
            g.setColour (c.accent);
            g.fillRect (owner.beatToX (owner.lastPlayBeat) - 0.5f, 0.0f, 1.5f, (float) getHeight());
        }
    }

    void updateCursor()
    {
        setMouseCursor (cursorFor (getMouseXYRelative().toFloat()));
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (cursorFor (e.position));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        owner.grabKeyboardFocus();
        auto* t = owner.track();

        if (t == nullptr)
            return;

        auto& p = owner.project();
        p.beginUndoStep();
        auto* n = noteAt (e.position);
        const auto activeTool = owner.tool;

        if (e.mods.isPopupMenu() || activeTool == Tool::erase)
        {
            dragMode = DragMode::erase;
            eraseAt (e.position);
            return;
        }

        if (activeTool == Tool::slice)
        {
            dragMode = DragMode::slice;
            sliceBeat = juce::jmax (0.0, owner.snapRound (owner.xToBeat (e.position.x)));
            bandStart = bandEnd = e.position;
            repaint();
            return;
        }

        if (e.mods.isCommandDown() || (n == nullptr && (e.mods.isShiftDown() || activeTool == Tool::select)))
        {
            dragMode = DragMode::select;
            bandStart = bandEnd = e.position;
            selectionBefore = e.mods.isShiftDown() ? owner.selection : juce::Array<juce::ValueTree>();
            return;
        }

        if (n != nullptr)
        {
            if (e.mods.isShiftDown())
            {
                if (owner.isSelected (*n))  owner.selection.removeFirstMatchingValue (n->state);
                else                        owner.selection.add (n->state);

                owner.repaintNotes();
                dragMode = DragMode::none;
                return;
            }

            if (! owner.isSelected (*n))
                owner.selection = { n->state };

            dragMode = isOnRightEdge (*n, e.position.x) ? DragMode::resize : DragMode::move;
            owner.lastLength = n->getLengthBeats().inBeats();
            owner.lastVelocity = n->getVelocity();
            startDrag (*n, e.position);
            owner.audition (n->getNoteNumber());
            owner.repaintNotes();
            return;
        }

        // Empty space: draw a note (with key lock, the nearest in the scale), and keep dragging it.
        const auto pitch = owner.fitPitch (owner.yToPitch (e.position.y));
        const auto start = juce::jmax (0.0, owner.snapFloor (owner.xToBeat (e.position.x)));
        juce::ValueTree added;

        if (activeTool == Tool::chord)
        {
            // Stamp a chord on the clicked note, selected, and drag it into place.
            const auto chordNotes = music::chordNotes (owner.chord, pitch, owner.projectKey());
            juce::Array<juce::ValueTree> stamped;

            owner.edit ([&] (te::MidiList& list, juce::UndoManager& um)
            {
                for (auto p : chordNotes)
                    if (auto* note = list.addNote (p, te::BeatPosition::fromBeats (start),
                                                   te::BeatDuration::fromBeats (owner.lastLength), owner.lastVelocity, 0, &um))
                        stamped.add (note->state);
            });

            if (auto* list = owner.notes(); list != nullptr && ! stamped.isEmpty())
            {
                owner.selection = stamped;

                if (auto* root = list->getNoteFor (stamped.getFirst()))
                {
                    dragMode = DragMode::move;
                    startDrag (*root, e.position);
                    owner.audition (root->getNoteNumber());
                }
            }

            owner.repaintNotes();
            return;
        }

        owner.edit ([&] (te::MidiList& list, juce::UndoManager& um)
        {
            if (auto* note = list.addNote (pitch, te::BeatPosition::fromBeats (start),
                                           te::BeatDuration::fromBeats (owner.lastLength), owner.lastVelocity, 0, &um))
                added = note->state;
        });

        if (auto* list = owner.notes(); list != nullptr && added.isValid())
        {
            if (auto* note = list->getNoteFor (added))
            {
                owner.selection = { added };
                owner.audition (pitch);

                if (activeTool == Tool::paint)
                {
                    // Keep laying down notes, one per note length, as the mouse moves right.
                    dragMode = DragMode::paint;
                    paintNext = start + owner.lastLength;
                }
                else
                {
                    dragMode = DragMode::move;
                    startDrag (*note, e.position);
                }
            }
        }

        owner.repaintNotes();
    }

    void paintTo (juce::Point<float> pos)
    {
        const auto beat = owner.xToBeat (pos.x);
        const auto pitch = owner.fitPitch (owner.yToPitch (pos.y));

        if (beat < paintNext || owner.lastLength <= 0.0)
            return;

        owner.edit ([&] (te::MidiList& list, juce::UndoManager& um)
        {
            while (paintNext <= beat)
            {
                if (auto* note = list.addNote (pitch, te::BeatPosition::fromBeats (paintNext),
                                               te::BeatDuration::fromBeats (owner.lastLength), owner.lastVelocity, 0, &um))
                    owner.selection.add (note->state);

                paintNext += owner.lastLength;
            }
        });

        if (pitch != owner.auditioning)
            owner.audition (pitch);

        owner.repaintNotes();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        switch (dragMode)
        {
            case DragMode::move:    dragNotes (e.position, false); break;
            case DragMode::resize:  dragNotes (e.position, true); break;
            case DragMode::erase:   eraseAt (e.position); break;
            case DragMode::paint:   paintTo (e.position); break;
            case DragMode::slice:   bandEnd = e.position; repaint(); break;
            case DragMode::select:
            {
                bandEnd = e.position;
                const auto band = juce::Rectangle<float> (bandStart, bandEnd);
                auto newSelection = selectionBefore;

                if (auto* list = owner.notes())
                    for (auto* n : list->getNotes())
                        if (band.intersects (owner.noteBounds (*n)))
                            newSelection.addIfNotAlreadyThere (n->state);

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

        if (dragMode == DragMode::slice)
        {
            // Splits every note the line crossed (a click splits the note under it).
            const auto a = owner.yToPitch (bandStart.y), b = owner.yToPitch (bandEnd.y);
            dragMode = DragMode::none;
            owner.sliceNotes (sliceBeat, juce::jmin (a, b), juce::jmax (a, b));
            repaint();
        }

        dragMode = DragMode::none;
        originals.clear();
        owner.stopAudition();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.mods.isCommandDown())
        {
            // Zoom around the mouse.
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
    enum class DragMode { none, move, resize, select, erase, paint, slice };
    using Tool = PianoRoll::Tool;

    double paintNext = 0.0, sliceBeat = 0.0;

    juce::MouseCursor cursorFor (juce::Point<float> pos) const
    {
        switch (owner.tool)
        {
            case Tool::erase:   return juce::MouseCursor::CrosshairCursor;
            case Tool::slice:   return juce::MouseCursor::IBeamCursor;
            case Tool::draw:
            case Tool::paint:
            case Tool::select:
            case Tool::chord:   break;
        }

        auto* n = noteAt (pos);
        return n != nullptr && isOnRightEdge (*n, pos.x) ? juce::MouseCursor::LeftRightResizeCursor
             : n != nullptr ? juce::MouseCursor::DraggingHandCursor
                            : juce::MouseCursor::NormalCursor;
    }

    struct Original
    {
        juce::ValueTree state;
        double start, length;
        int pitch;
    };

    PianoRoll& owner;
    DragMode dragMode = DragMode::none;
    std::vector<Original> originals;
    double anchorBeat = 0.0, anchorStart = 0.0, anchorEnd = 0.0;
    int anchorPitch = 0, anchorNotePitch = 0;
    juce::Point<float> bandStart, bandEnd;
    juce::Array<juce::ValueTree> selectionBefore;

    te::MidiNote* noteAt (juce::Point<float> pos) const
    {
        if (auto* list = owner.notes())
        {
            const auto& all = list->getNotes();

            for (int i = all.size(); --i >= 0;)  // the last drawn is on top
                if (owner.noteBounds (*all[i]).contains (pos))
                    return all[i];
        }

        return nullptr;
    }

    bool isOnRightEdge (const te::MidiNote& n, float x) const
    {
        const auto r = owner.noteBounds (n);
        return r.getWidth() > resizeEdge * 2.0f && x >= r.getRight() - resizeEdge;
    }

    void startDrag (const te::MidiNote& anchor, juce::Point<float> pos)
    {
        originals.clear();

        if (auto* list = owner.notes())
            for (auto* n : list->getNotes())
                if (owner.isSelected (*n))
                    originals.push_back ({ n->state, n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getNoteNumber() });

        anchorBeat = owner.xToBeat (pos.x);
        anchorPitch = owner.yToPitch (pos.y);
        anchorNotePitch = anchor.getNoteNumber();
        anchorStart = anchor.getStartBeat().inBeats();
        anchorEnd = anchor.getEndBeat().inBeats();
    }

    void dragNotes (juce::Point<float> pos, bool resizing)
    {
        if (originals.empty())
            return;

        const auto rawDelta = owner.xToBeat (pos.x) - anchorBeat;
        const auto snap = owner.snapBeats();
        const auto minLength = snap > 0.0 ? snap : owner.project().getStepLength().inBeats() / 4.0;

        if (resizing)
        {
            // The anchor note's end lands on the snap grid; the others change by as much.
            const auto newEnd = juce::jmax (anchorStart + minLength, owner.snapRound (anchorEnd + rawDelta));
            const auto change = newEnd - anchorEnd;

            owner.edit ([&] (te::MidiList& list, juce::UndoManager& um)
            {
                for (auto& o : originals)
                    if (auto* n = list.getNoteFor (o.state))
                        n->setStartAndLength (te::BeatPosition::fromBeats (o.start),
                                              te::BeatDuration::fromBeats (juce::jmax (minLength, o.length + change)), &um);
            });

            owner.lastLength = newEnd - anchorStart;
            return;
        }

        // Moving: the anchor note's start lands on the snap grid; the rest keep their spacing.
        double change = owner.snapRound (anchorStart + rawDelta) - anchorStart;
        // With key lock the anchor note lands in the scale; the rest keep their intervals.
        int semitones = owner.yToPitch (pos.y) - anchorPitch;
        if (semitones != 0)
            semitones = owner.fitPitch (anchorNotePitch + semitones) - anchorNotePitch;

        double earliest = std::numeric_limits<double>::max();
        int lowest = 127, highest = 0;

        for (auto& o : originals)
        {
            earliest = juce::jmin (earliest, o.start);
            lowest = juce::jmin (lowest, o.pitch);
            highest = juce::jmax (highest, o.pitch);
        }

        change = juce::jmax (change, -earliest);
        semitones = juce::jlimit (-lowest, 127 - highest, semitones);

        owner.edit ([&] (te::MidiList& list, juce::UndoManager& um)
        {
            for (auto& o : originals)
            {
                if (auto* n = list.getNoteFor (o.state))
                {
                    const auto newStart = te::BeatPosition::fromBeats (o.start + change);

                    if (std::abs ((n->getStartBeat() - newStart).inBeats()) > 1.0e-9)
                        n->setStartAndLength (newStart, n->getLengthBeats(), &um);

                    if (n->getNoteNumber() != o.pitch + semitones)
                        n->setNoteNumber (o.pitch + semitones, &um);
                }
            }
        });

        owner.audition (anchorNotePitch + semitones);
    }

    void eraseAt (juce::Point<float> pos)
    {
        if (auto* n = noteAt (pos))
        {
            const auto state = n->state;
            owner.selection.removeFirstMatchingValue (state);

            owner.edit ([&] (te::MidiList& list, juce::UndoManager& um)
            {
                if (auto* note = list.getNoteFor (state))
                    list.removeNote (*note, &um);
            });

            owner.repaintNotes();
        }
    }
};

//==============================================================================
/** The keyboard down the left. Click or drag to play the channel. */
class PianoRoll::Keys  : public juce::Component
{
public:
    explicit Keys (PianoRoll& o) : owner (o) {}

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        const auto w = (float) getWidth();
        auto& live = owner.session.liveInput();
        const int top = owner.yToPitch (0.0f), bottom = owner.yToPitch ((float) getHeight());

        g.fillAll (c.keyWhite);

        const auto blackWidth = w * 0.62f;
        const bool allLabels = owner.keyLabels;
        const auto scaleKey = owner.shownKey;
        const bool locked = allLabels && scaleKey.has_value() && owner.isScaleLocked();
        const auto labelHeight = allLabels ? labelFontHeight (blackWidth - 2.0f * labelPadding) : 10.0f;

        for (int pitch = top; pitch >= bottom; --pitch)
        {
            const auto y = owner.pitchToY (pitch);
            const bool down = live.isNoteDown (pitch) || pitch == owner.auditioning;
            const bool black = isBlackKey (pitch);

            if (black)
            {
                g.setColour (down ? c.accent : c.keyBlack);
                g.fillRoundedRectangle (0.0f, y + 1.0f, blackWidth, (float) rowHeight - 2.0f, 3.0f);
            }
            else
            {
                if (down)
                {
                    g.setColour (c.accent.withAlpha (0.8f));
                    g.fillRect (0.0f, y, w, (float) rowHeight);
                }

                // A line between white keys that aren't separated by a black one.
                if (pitch % 12 == 0 || pitch % 12 == 5)
                {
                    g.setColour (c.keyLine);
                    g.fillRect (0.0f, y + rowHeight - 1.0f, w, 1.0f);
                }
            }

            // With a project key: a mark on the scale's notes, stronger on the tonic.
            if (const auto key = owner.shownKey; key.has_value() && music::isInScale (*key, pitch))
            {
                g.setColour (c.accent.withAlpha (music::scaleDegree (*key, pitch) == 0 ? 0.9f : 0.35f));
                g.fillRect (w - 4.0f, y + 1.0f, 3.0f, (float) rowHeight - 2.0f);
            }

            if (allLabels)
            {
                // Every key: dark text on white keys, light text on black keys (inside the
                // key), the Cs a little bolder to mark the octaves. With key lock on, the
                // notes outside the scale are dimmed.
                const auto label = music::keyLabel (pitch, locked ? scaleKey : std::nullopt, locked);
                const auto colour = down ? c.textOnAccent : black ? c.keyTextOnBlack : c.keyText;
                const auto area = black ? juce::Rectangle<float> (0.0f, y, blackWidth - labelPadding, (float) rowHeight)
                                        : juce::Rectangle<float> (0.0f, y, w - 4.0f - labelPadding, (float) rowHeight);

                g.setColour (label.dimmed && ! down ? colour.withMultipliedAlpha (0.4f) : colour);
                g.setFont (pitch % 12 == 0 ? fonts::monoMedium (labelHeight) : fonts::mono (labelHeight));
                g.drawText (label.text, area, juce::Justification::centredRight, false);
            }
            else if (pitch % 12 == 0)
            {
                g.setColour (down ? c.textOnAccent : c.keyText);
                g.setFont (fonts::mono (10.0f));
                g.drawText (music::noteName (pitch), juce::Rectangle<float> (0.0f, y, w - 4.0f, (float) rowHeight),
                            juce::Justification::centredRight, false);
            }
        }

        g.setColour (c.separator);
        g.fillRect (w - 1.0f, 0.0f, 1.0f, (float) getHeight());
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        menuClick = e.mods.isPopupMenu();

        if (menuClick)
        {
            showMenu();
            return;
        }

        owner.audition (owner.yToPitch (e.position.y));
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (menuClick)
            return;

        owner.audition (owner.yToPitch (e.position.y));
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (std::exchange (menuClick, false))
            return;

        owner.stopAudition();
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        owner.grid->mouseWheelMove (e.getEventRelativeTo (owner.grid.get()), wheel);
    }

private:
    PianoRoll& owner;
    bool menuClick = false;
    static constexpr float labelPadding = 4.0f;

    /** The label font: as tall as a row allows (rows are rowHeight high), shrunk if the widest
        label ("C#10") wouldn't fit across a black key, and never below 7 px. */
    static float labelFontHeight (float availableWidth)
    {
        auto height = juce::jlimit (7.0f, 12.0f, (float) rowHeight * 0.72f);
        const auto widest = juce::GlyphArrangement::getStringWidth (fonts::monoMedium (height), "C#10");

        if (widest > availableWidth && widest > 0.0f)
            height = juce::jmax (7.0f, height * availableWidth / widest);

        return height;
    }

    void showMenu()
    {
        if (owner.addKeyboardMenuItems == nullptr)
            return;

        juce::PopupMenu m;
        owner.addKeyboardMenuItems (m);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition()); // closes if this goes away
    }
};

//==============================================================================
/** Bar numbers above the grid. */
class PianoRoll::Ruler  : public juce::Component
{
public:
    explicit Ruler (PianoRoll& o) : owner (o) {}

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto& p = owner.project();
        g.fillAll (c.panel);

        const auto bar = p.getBeatsPerBar();
        const auto beat = p.getStepLength().inBeats() * p.getStepsPerBeat();
        const auto last = owner.xToBeat ((float) getWidth());
        const auto barWidth = bar * owner.pixelsPerBeat;
        const int labelEvery = barWidth >= 40.0 ? 1 : barWidth >= 20.0 ? 2 : barWidth >= 10.0 ? 4 : 8;

        for (int i = juce::jmax (0, (int) std::floor (owner.xToBeat (0.0f) / beat)); i * beat <= last; ++i)
        {
            const auto b = i * beat;
            const auto x = std::round (owner.beatToX (b));
            const auto barIndex = (int) std::floor (b / bar + 1.0e-6);
            const bool isBar = std::abs (std::remainder (b, bar)) < 1.0e-6;

            if (isBar)
            {
                g.setColour (c.textTertiary);
                g.fillRect (x, (float) getHeight() - 9.0f, 1.0f, 9.0f);

                if (barIndex % labelEvery == 0)
                {
                    g.setColour (b < p.getPatternLengthBeats() ? c.textPrimary : c.textSecondary);
                    g.setFont (fonts::medium (fonts::caption));
                    g.drawText (juce::String (barIndex + 1), juce::Rectangle<float> (x + 3.0f, 0.0f, 40.0f, (float) getHeight() - 2.0f),
                                juce::Justification::centredLeft, false);
                }
            }
            else if (beat * owner.pixelsPerBeat >= 8.0)
            {
                g.setColour (c.separator);
                g.fillRect (x, (float) getHeight() - 4.0f, 1.0f, 4.0f);
            }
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

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        owner.grid->mouseWheelMove (e.getEventRelativeTo (owner.grid.get()), wheel);
    }

private:
    PianoRoll& owner;
};

//==============================================================================
/** Velocity of each note as a stem; click or drag to set it (the selection's notes only,
    when there is a selection). */
class PianoRoll::VelocityLane  : public juce::Component
{
public:
    explicit VelocityLane (PianoRoll& o) : owner (o) {}

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        g.fillAll (c.panel);
        g.setColour (c.separator);
        g.fillRect (0, 0, getWidth(), 1);

        const auto area = getLocalBounds().toFloat().reduced (0.0f, 8.0f);

        if (auto* list = owner.notes())
        {
            const auto colour = owner.track() != nullptr ? owner.track()->getColour() : c.accent;

            for (auto* n : list->getNotes())
            {
                const auto x = owner.beatToX (n->getStartBeat().inBeats());

                if (x < -4.0f || x > (float) getWidth() + 4.0f)
                    continue;

                const auto top = area.getBottom() - area.getHeight() * (float) n->getVelocity() / 127.0f;
                const bool selected = owner.isSelected (*n);
                g.setColour (selected ? colour.interpolatedWith (juce::Colours::white, 0.35f) : colour);
                g.fillRect (x, top, 2.0f, area.getBottom() - top);
                g.fillEllipse (x - 3.0f, top - 3.0f, 8.0f, 8.0f);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        owner.project().beginUndoStep();
        setVelocityAt (e.position);
    }

    void mouseDrag (const juce::MouseEvent& e) override  { setVelocityAt (e.position); }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (wheel.deltaX != 0.0f || e.mods.isShiftDown() || e.mods.isCommandDown())
            owner.grid->mouseWheelMove (e.getEventRelativeTo (owner.grid.get()), wheel);
    }

private:
    PianoRoll& owner;

    void setVelocityAt (juce::Point<float> pos)
    {
        auto* list = owner.notes();

        if (list == nullptr)
            return;

        const auto area = getLocalBounds().toFloat().reduced (0.0f, 8.0f);
        const auto velocity = juce::jlimit (1, 127, juce::roundToInt (127.0f * (area.getBottom() - pos.y) / area.getHeight()));
        const bool onlySelected = owner.hasSelection();

        // Notes whose stem is under the mouse.
        juce::Array<juce::ValueTree> targets;

        for (auto* n : list->getNotes())
            if ((! onlySelected || owner.isSelected (*n))
                 && std::abs (owner.beatToX (n->getStartBeat().inBeats()) - pos.x) <= 5.0f)
                targets.add (n->state);

        if (targets.isEmpty())
            return;

        owner.edit ([&] (te::MidiList& l, juce::UndoManager& um)
        {
            for (auto& s : targets)
                if (auto* n = l.getNoteFor (s); n != nullptr && n->getVelocity() != velocity)
                    n->setVelocity (velocity, &um);
        });

        owner.lastVelocity = velocity;
        repaint();
        owner.grid->repaint();
    }
};

//==============================================================================
PianoRoll::PianoRoll (Session& s, AppActions& a) : session (s), actions (a)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    keys = std::make_unique<Keys> (*this);
    grid = std::make_unique<Grid> (*this);
    ruler = std::make_unique<Ruler> (*this);
    velocityLane = std::make_unique<VelocityLane> (*this);

    for (auto* c : std::initializer_list<juce::Component*> { keys.get(), grid.get(), ruler.get(), velocityLane.get() })
        addAndMakeVisible (c);

    for (auto* sb : { &hScroll, &vScroll })
    {
        sb->setAutoHide (false);
        sb->addListener (this);
        addAndMakeVisible (sb);
    }

    snapBox.addItem ("Bar", snapBar);
    snapBox.addItem ("Beat", snapBeat);
    snapBox.addItem ("1/2 beat", snapHalf);
    snapBox.addItem ("1/3 beat", snapThird);
    snapBox.addItem ("Step", snapStep);
    snapBox.addItem ("1/6 beat", snapSixth);
    snapBox.addItem ("1/8 beat", snapEighth);
    snapBox.addItem ("None", snapNone);
    snapBox.setSelectedId (session.engine().getSettings().getIntValue ("tune.pianoRoll.snap", snapStep), juce::dontSendNotification);
    snapBox.setTooltip ("Snap: where notes land when drawn, moved and resized");
    snapBox.setWantsKeyboardFocus (false);
    snapBox.onChange = [this]
    {
        session.engine().getSettings().setValue ("tune.pianoRoll.snap", snapBox.getSelectedId());
    };
    addAndMakeVisible (snapBox);

    // The chord tool's chord (shown while that tool is on). Remembered.
    chord = (music::Chord) juce::jlimit (0, (int) music::Chord::power,
                                         session.engine().getSettings().getIntValue ("tune.pianoRoll.chord", 0));
    chordBox.setTooltip ("Chord: what the chord tool stamps (in the project key when there is one)");
    chordBox.setWantsKeyboardFocus (false);
    chordBox.onChange = [this]
    {
        chord = (music::Chord) (chordBox.getSelectedId() - 1);
        session.engine().getSettings().setValue ("tune.pianoRoll.chord", (int) chord);
    };
    addChildComponent (chordBox);

    auto& settings = session.engine().getSettings();
    const auto savedTool = settings.getIntValue ("tune.pianoRoll.tool", (int) Tool::draw);
    tool = juce::isPositiveAndBelow (savedTool, 6) ? (Tool) savedTool : Tool::draw;
    ghostNotes = settings.getBoolValue ("tune.pianoRoll.ghostNotes", true);
    keyLabels = settings.getBoolValue ("tune.pianoRoll.keyLabels", false);

    const std::pair<IconButton*, Tool> tools[] = { { &drawButton, Tool::draw }, { &paintButton, Tool::paint },
                                                   { &eraseButton, Tool::erase }, { &selectButton, Tool::select },
                                                   { &sliceButton, Tool::slice }, { &chordButton, Tool::chord } };
    int shortcut = 1;

    for (auto [button, t] : tools)
    {
        button->setClickingTogglesState (false);
        button->setTooltip (toolName (t) + " tool (Alt+" + juce::String (shortcut++) + ")");
        button->onClick = [this, t = t] { setTool (t); };
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (button);
    }

    cutButton.setTooltip ("Cut the selected notes (Ctrl+X)");
    copyButton.setTooltip ("Copy the selected notes (Ctrl+C)");
    pasteButton.setTooltip ("Paste notes (Ctrl+V)");
    cutButton.onClick = [this] { cutSelected(); };
    copyButton.onClick = [this] { copySelected(); };
    pasteButton.onClick = [this] { paste(); };
    ghostButton.onClick = [this] { setGhostNotesShown (! ghostNotes); };
    fullScreenButton.onClick = [this] { if (onFullScreenClicked) onFullScreenClicked(); };

    for (auto* b : { &cutButton, &copyButton, &pasteButton, &ghostButton, &fullScreenButton })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    session.addListener (this);
    project().addListener (this);
    channelOrPatternChanged();
    projectTransportSettingsChanged();
    rebuildChordBox();
    updateToolButtons();
}

juce::String PianoRoll::toolName (Tool t)
{
    switch (t)
    {
        case Tool::draw:    return "Draw";
        case Tool::paint:   return "Paint";
        case Tool::erase:   return "Delete";
        case Tool::select:  return "Select";
        case Tool::slice:   return "Slice";
        case Tool::chord:   return "Chord";
    }

    return {};
}

void PianoRoll::setTool (Tool t)
{
    tool = t;
    session.engine().getSettings().setValue ("tune.pianoRoll.tool", (int) t);
    updateToolButtons();
}

void PianoRoll::setGhostNotesShown (bool shouldShow)
{
    ghostNotes = shouldShow;
    session.engine().getSettings().setValue ("tune.pianoRoll.ghostNotes", shouldShow);
    updateToolButtons();
    grid->repaint();
}

void PianoRoll::setKeyLabelsShown (bool shouldShow)
{
    if (keyLabels == shouldShow)
        return;

    keyLabels = shouldShow;
    session.engine().getSettings().setValue ("tune.pianoRoll.keyLabels", shouldShow);
    keys->repaint();
}

void PianoRoll::setFullScreenShown (bool isFullScreen)
{
    fullScreenButton.setIcon (isFullScreen ? "minimize-2" : "maximize-2");
    fullScreenButton.setTooltip (isFullScreen ? "Leave full screen (Ctrl+Shift+F)" : "Full screen piano roll (Ctrl+Shift+F)");
}

void PianoRoll::updateToolButtons()
{
    drawButton.setToggleState (tool == Tool::draw, juce::dontSendNotification);
    paintButton.setToggleState (tool == Tool::paint, juce::dontSendNotification);
    eraseButton.setToggleState (tool == Tool::erase, juce::dontSendNotification);
    selectButton.setToggleState (tool == Tool::select, juce::dontSendNotification);
    sliceButton.setToggleState (tool == Tool::slice, juce::dontSendNotification);
    chordButton.setToggleState (tool == Tool::chord, juce::dontSendNotification);

    if (chordBox.isVisible() != (tool == Tool::chord))
    {
        chordBox.setVisible (tool == Tool::chord);
        resized();
    }
    ghostButton.setToggleState (ghostNotes, juce::dontSendNotification);

    const bool editable = hasChannel();
    cutButton.setEnabled (editable && hasSelection());
    copyButton.setEnabled (editable && hasSelection());
    pasteButton.setEnabled (editable && canPaste());
    grid->updateCursor();
}

void PianoRoll::sliceNotes (double beat, int lowPitch, int highPitch)
{
    constexpr double minimum = 1.0e-4;

    auto crosses = [&] (const te::MidiNote& n)
    {
        return n.getNoteNumber() >= lowPitch && n.getNoteNumber() <= highPitch
                && n.getStartBeat().inBeats() < beat - minimum && n.getEndBeat().inBeats() > beat + minimum;
    };

    auto* list = notes();

    if (list == nullptr || std::none_of (list->getNotes().begin(), list->getNotes().end(),
                                         [&] (auto* n) { return crosses (*n); }))
        return;

    juce::Array<juce::ValueTree> pieces;

    edit ([&] (te::MidiList& l, juce::UndoManager& um)
    {
        juce::Array<te::MidiNote*> toSplit;

        for (auto* n : l.getNotes())
            if (crosses (*n))
                toSplit.add (n);

        for (auto* n : toSplit)
        {
            const auto start = n->getStartBeat().inBeats();
            const auto end = n->getEndBeat().inBeats();
            const auto pitch = n->getNoteNumber();
            const auto velocity = n->getVelocity();

            n->setStartAndLength (te::BeatPosition::fromBeats (start), te::BeatDuration::fromBeats (beat - start), &um);

            if (auto* right = l.addNote (pitch, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (end - beat),
                                         velocity, 0, &um))
                pieces.add (right->state);
        }
    });

    selection = pieces;
    repaintNotes();
}

PianoRoll::~PianoRoll()
{
    stopAudition();
    project().removeListener (this);
    session.removeListener (this);
}

std::vector<PianoRoll::NoteData>& PianoRoll::clipboard()
{
    static std::vector<NoteData> notes;
    return notes;
}

te::AudioTrack* PianoRoll::track() const
{
    return project().getSelectedChannel();
}

te::MidiList* PianoRoll::notes() const
{
    if (auto* t = track())
        if (auto* clip = project().getPatternClip (*t))
            return &clip->getSequence();

    return nullptr;
}

void PianoRoll::edit (const std::function<void (te::MidiList&, juce::UndoManager&)>& fn)
{
    if (auto* t = track())
        project().editPatternNotes (*t, fn);

    repaintNotes();
}

bool PianoRoll::hasChannel() const      { return track() != nullptr; }
bool PianoRoll::hasNotes() const        { auto* l = notes(); return l != nullptr && l->getNumNotes() > 0; }
bool PianoRoll::hasSelection() const    { return ! selection.isEmpty(); }
bool PianoRoll::canPaste()              { return ! clipboard().empty(); }

double PianoRoll::snapBeats() const
{
    auto& p = project();
    const auto step = p.getStepLength().inBeats();
    const auto beat = step * p.getStepsPerBeat();

    switch (snapBox.getSelectedId())
    {
        case snapBar:     return p.getBeatsPerBar();
        case snapBeat:    return beat;
        case snapHalf:    return beat / 2.0;
        case snapThird:   return beat / 3.0;
        case snapSixth:   return beat / 6.0;
        case snapEighth:  return beat / 8.0;
        case snapNone:    return 0.0;
        case snapStep:
        default:          return step;
    }
}

double PianoRoll::snapFloor (double beat) const
{
    const auto s = snapBeats();
    return s > 0.0 ? std::floor (beat / s + 1.0e-6) * s : beat;
}

double PianoRoll::snapRound (double beat) const
{
    const auto s = snapBeats();
    return s > 0.0 ? std::round (beat / s) * s : beat;
}

double PianoRoll::totalBeats() const
{
    auto& p = project();
    const auto visible = grid->getWidth() / pixelsPerBeat;
    return juce::jmax (p.getPatternLengthBeats() + p.getBeatsPerBar() * 4.0, viewBeat + visible);
}

juce::Rectangle<float> PianoRoll::noteBounds (const te::MidiNote& n) const
{
    const auto x = beatToX (n.getStartBeat().inBeats());
    const auto w = juce::jmax (4.0f, (float) (n.getLengthBeats().inBeats() * pixelsPerBeat));
    return { x, pitchToY (n.getNoteNumber()), w, (float) rowHeight };
}

bool PianoRoll::isSelected (const te::MidiNote& n) const
{
    return selection.contains (n.state);
}

void PianoRoll::pruneSelection()
{
    auto* list = notes();

    for (int i = selection.size(); --i >= 0;)
        if (list == nullptr || list->getNoteFor (selection.getReference (i)) == nullptr)
            selection.remove (i);
}

//==============================================================================
void PianoRoll::selectAll()
{
    selection.clear();

    if (auto* list = notes())
        for (auto* n : list->getNotes())
            selection.add (n->state);

    repaintNotes();
}

void PianoRoll::deleteSelected()
{
    if (selection.isEmpty())
        return;

    const auto doomed = selection;
    selection.clear();
    project().beginUndoStep();

    edit ([&] (te::MidiList& list, juce::UndoManager& um)
    {
        for (auto& s : doomed)
            if (auto* n = list.getNoteFor (s))
                list.removeNote (*n, &um);
    });
}

void PianoRoll::copySelected()
{
    auto* list = notes();

    if (list == nullptr || selection.isEmpty())
        return;

    auto& board = clipboard();
    board.clear();

    for (auto* n : list->getNotes())
        if (isSelected (*n))
            board.push_back ({ n->getNoteNumber(), n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getVelocity() });

    actions.flash (board.size() == 1 ? "Copied 1 note." : "Copied " + juce::String ((int) board.size()) + " notes.");
    updateToolButtons(); // Paste is available now
}

void PianoRoll::cutSelected()
{
    copySelected();
    deleteSelected();
}

void PianoRoll::addNotes (const std::vector<NoteData>& data, double offset)
{
    juce::Array<juce::ValueTree> added;

    edit ([&] (te::MidiList& list, juce::UndoManager& um)
    {
        for (auto& d : data)
            if (auto* n = list.addNote (d.pitch, te::BeatPosition::fromBeats (d.start + offset),
                                        te::BeatDuration::fromBeats (d.length), d.velocity, 0, &um))
                added.add (n->state);
    });

    selection = added;
    repaintNotes();
}

void PianoRoll::paste()
{
    if (! hasChannel() || clipboard().empty())
        return;

    project().beginUndoStep();
    addNotes (clipboard(), 0.0);
}

void PianoRoll::duplicate()
{
    auto* list = notes();

    if (list == nullptr || list->getNumNotes() == 0)
        return;

    std::vector<NoteData> data;
    double start = std::numeric_limits<double>::max(), end = 0.0;

    for (auto* n : list->getNotes())
    {
        if (selection.isEmpty() || isSelected (*n))
        {
            data.push_back ({ n->getNoteNumber(), n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getVelocity() });
            start = juce::jmin (start, n->getStartBeat().inBeats());
            end = juce::jmax (end, n->getEndBeat().inBeats());
        }
    }

    // Like FL: the copy goes into the next bar(s) after the selection, at the same place in
    // the bar, and becomes the selection, so pressing it again keeps going.
    const auto bar = project().getBeatsPerBar();
    const auto firstBar = selection.isEmpty() ? 0.0 : std::floor (start / bar + 1.0e-6) * bar;
    const auto span = std::ceil ((end - firstBar) / bar - 1.0e-6) * bar;

    project().beginUndoStep();
    addNotes (data, juce::jmax (bar, span));
}

void PianoRoll::quantize()
{
    auto* list = notes();

    if (list == nullptr || snapBeats() <= 0.0)
        return;

    project().beginUndoStep();
    const bool onlySelected = ! selection.isEmpty();

    edit ([&] (te::MidiList& l, juce::UndoManager& um)
    {
        const auto all = l.getNotes();

        for (auto* n : all)
        {
            if (onlySelected && ! isSelected (*n))
                continue;

            const auto start = te::BeatPosition::fromBeats (snapRound (n->getStartBeat().inBeats()));

            if (std::abs ((start - n->getStartBeat()).inBeats()) > 1.0e-9)
                n->setStartAndLength (start, n->getLengthBeats(), &um);
        }
    });

    actions.flash (onlySelected ? "Quantized the selected notes." : "Quantized all notes.");
}

void PianoRoll::transposeSelection (int semitones)
{
    int lowest = 127, highest = 0;

    if (auto* list = notes())
        for (auto* n : list->getNotes())
            if (isSelected (*n))
            {
                lowest = juce::jmin (lowest, n->getNoteNumber());
                highest = juce::jmax (highest, n->getNoteNumber());
            }

    semitones = juce::jlimit (-lowest, 127 - highest, semitones);

    if (semitones == 0)
        return;

    project().beginUndoStep();
    const auto targets = selection;

    edit ([&] (te::MidiList& list, juce::UndoManager& um)
    {
        for (auto& s : targets)
            if (auto* n = list.getNoteFor (s))
                n->setNoteNumber (n->getNoteNumber() + semitones, &um);
    });
}

void PianoRoll::stepSelectionInScale (int steps)
{
    const auto key = projectKey();

    if (! key.has_value())
        return transposeSelection (steps);

    project().beginUndoStep();
    const auto targets = selection;

    edit ([&] (te::MidiList& list, juce::UndoManager& um)
    {
        for (auto& s : targets)
            if (auto* n = list.getNoteFor (s))
                if (const auto p = music::scaleStep (*key, n->getNoteNumber(), steps); p != n->getNoteNumber())
                    n->setNoteNumber (p, &um);
    });
}

void PianoRoll::nudgeSelection (double beats)
{
    double earliest = std::numeric_limits<double>::max();

    if (auto* list = notes())
        for (auto* n : list->getNotes())
            if (isSelected (*n))
                earliest = juce::jmin (earliest, n->getStartBeat().inBeats());

    beats = juce::jmax (beats, -earliest);

    if (std::abs (beats) < 1.0e-9)
        return;

    project().beginUndoStep();
    const auto targets = selection;

    edit ([&] (te::MidiList& list, juce::UndoManager& um)
    {
        for (auto& s : targets)
            if (auto* n = list.getNoteFor (s))
                n->setStartAndLength (n->getStartBeat() + te::BeatDuration::fromBeats (beats), n->getLengthBeats(), &um);
    });
}

void PianoRoll::zoom (double factor)
{
    const auto centre = xToBeat ((float) grid->getWidth() * 0.5f);
    pixelsPerBeat = juce::jlimit (minPixelsPerBeat, maxPixelsPerBeat, pixelsPerBeat * factor);
    setViewBeat (centre - grid->getWidth() * 0.5 / pixelsPerBeat);
}

bool PianoRoll::keyPressed (const juce::KeyPress& key)
{
    if (selection.isEmpty())
        return false;

    const bool shift = key.getModifiers().isShiftDown();
    const auto nudge = snapBeats() > 0.0 ? snapBeats() : project().getStepLength().inBeats();

    if (key.getModifiers().isCommandDown() || key.getModifiers().isAltDown())
        return false;

    // Up/Down: a semitone, or with key lock a step of the scale; Shift: an octave.
    const bool inScale = ! shift && isScaleLocked();

    if (key.isKeyCode (juce::KeyPress::upKey))      { inScale ? stepSelectionInScale (1) : transposeSelection (shift ? 12 : 1); return true; }
    if (key.isKeyCode (juce::KeyPress::downKey))    { inScale ? stepSelectionInScale (-1) : transposeSelection (shift ? -12 : -1); return true; }
    if (key.isKeyCode (juce::KeyPress::rightKey))   { nudgeSelection (nudge); return true; }
    if (key.isKeyCode (juce::KeyPress::leftKey))    { nudgeSelection (-nudge); return true; }
    if (key.isKeyCode (juce::KeyPress::escapeKey))  { selection.clear(); repaintNotes(); return true; }

    return false;
}

//==============================================================================
void PianoRoll::audition (int note)
{
    if (note == auditioning)
        return;

    auto& live = session.liveInput();

    if (auditioning >= 0)
        live.noteOff (auditioning);

    auditioning = note;

    if (auditioning >= 0)
        live.noteOn (auditioning, (float) lastVelocity / 127.0f);

    keys->repaint();
}

void PianoRoll::stopAudition()
{
    if (auditioning >= 0)
    {
        session.liveInput().noteOff (auditioning);
        auditioning = -1;
        keys->repaint();
    }
}

//==============================================================================
void PianoRoll::setViewBeat (double beat)
{
    viewBeat = juce::jlimit (0.0, juce::jmax (0.0, totalBeats() - grid->getWidth() / pixelsPerBeat), beat);
    updateScrollBars();
    repaintNotes();
    ruler->repaint();
}

void PianoRoll::setViewY (int y)
{
    viewY = juce::jlimit (0, juce::jmax (0, 128 * rowHeight - grid->getHeight()), y);
    updateScrollBars();
    grid->repaint();
    keys->repaint();
}

void PianoRoll::centreOnNotes()
{
    int lowest = 127, highest = 0;

    if (auto* list = notes())
        for (auto* n : list->getNotes())
        {
            lowest = juce::jmin (lowest, n->getNoteNumber());
            highest = juce::jmax (highest, n->getNoteNumber());
        }

    const auto middle = lowest <= highest ? (lowest + highest) / 2 : Project::defaultStepNote;
    setViewY ((127 - middle) * rowHeight - grid->getHeight() / 2);
}

void PianoRoll::updateScrollBars()
{
    hScroll.setRangeLimits (0.0, totalBeats(), juce::dontSendNotification);
    hScroll.setCurrentRange (viewBeat, grid->getWidth() / pixelsPerBeat, juce::dontSendNotification);
    vScroll.setRangeLimits (0.0, 128.0 * rowHeight, juce::dontSendNotification);
    vScroll.setCurrentRange (viewY, grid->getHeight(), juce::dontSendNotification);
}

void PianoRoll::scrollBarMoved (juce::ScrollBar* bar, double newRangeStart)
{
    if (bar == &hScroll)    setViewBeat (newRangeStart);
    else                    setViewY (juce::roundToInt (newRangeStart));
}

void PianoRoll::repaintNotes()
{
    grid->repaint();
    velocityLane->repaint();
    updateToolButtons(); // cut/copy follow the selection
}

void PianoRoll::channelOrPatternChanged()
{
    stopAudition();
    selection.clear();
    auto* t = track();
    const auto id = t != nullptr ? t->itemID : te::EditItemID();
    const bool newChannel = id != shownChannel;
    shownChannel = id;
    lastLength = project().getStepLength().inBeats();

    if (newChannel)
        needsCentring = true;

    if (needsCentring && grid->getHeight() > 0)
    {
        centreOnNotes();
        needsCentring = false;
    }

    updateScrollBars();
    repaint();
}

void PianoRoll::sessionProjectAboutToChange()
{
    stopAudition();
    selection.clear();
    project().removeListener (this);
}

void PianoRoll::sessionProjectChanged()
{
    project().removeListener (this);
    project().addListener (this);
    shownChannel = {};
    channelOrPatternChanged();
    projectTransportSettingsChanged();
}

void PianoRoll::projectNotesChanged()
{
    pruneSelection();
    updateScrollBars();
    repaintNotes();
}

void PianoRoll::projectSelectionChanged()       { channelOrPatternChanged(); }
void PianoRoll::projectPatternsChanged()        { pruneSelection(); updateScrollBars(); repaint(); }
void PianoRoll::projectStructureChanged()       { repaint(); } // channel names and colours
void PianoRoll::projectTransportSettingsChanged()
{
    // The key and key lock live with the tempo in the project state.
    const auto key = projectKey();
    const bool hadKey = shownKey.has_value();
    shownKey = key;

    if (hadKey != key.has_value())
        rebuildChordBox();

    updateScrollBars();
    repaint();
}

std::optional<music::Key> PianoRoll::projectKey() const
{
    return music::parseKey (project().getKey());
}

bool PianoRoll::isScaleLocked() const
{
    return projectKey().has_value() && project().isScaleLocked();
}

int PianoRoll::fitPitch (int pitch) const
{
    const auto key = projectKey();
    return key.has_value() && project().isScaleLocked() ? music::snapToScale (*key, pitch) : pitch;
}

void PianoRoll::rebuildChordBox()
{
    // The in-key chords are offered only with a project key.
    chordBox.clear (juce::dontSendNotification);
    const bool hasKey = projectKey().has_value();

    for (int i = 0; i <= (int) music::Chord::power; ++i)
    {
        const auto c = (music::Chord) i;

        if (hasKey || (c != music::Chord::inKeyTriad && c != music::Chord::inKeySeventh))
            chordBox.addItem (music::chordName (c), i + 1);
    }

    // Without a key an in-key choice stamps a major triad or major 7th (music::chordNotes),
    // so the box shows that, and the choice comes back with a key.
    auto shown = chord;

    if (! hasKey)
        shown = chord == music::Chord::inKeyTriad ? music::Chord::major
              : chord == music::Chord::inKeySeventh ? music::Chord::major7 : chord;

    chordBox.setSelectedId ((int) shown + 1, juce::dontSendNotification);
}

void PianoRoll::updatePlayhead()
{
    const auto beat = project().getPatternPlayBeat();

    if (std::abs (beat - lastPlayBeat) < 1.0e-4)
        return;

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
void PianoRoll::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);

    auto header = headerArea.reduced (metrics::l, 0);
    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    g.drawText ("Piano Roll", header, juce::Justification::centredLeft, false);

    const auto titleWidth = (int) juce::GlyphArrangement::getStringWidth (fonts::semibold (fonts::title), "Piano Roll");
    auto detail = header.withTrimmedLeft (titleWidth + metrics::m).withRight (toolsArea.getX() - metrics::m);
    auto& p = project();
    const auto pattern = p.getCurrentPattern();

    if (auto* t = track())
    {
        auto r = detail.toFloat();
        g.setColour (t->getColour());
        g.fillEllipse (r.removeFromLeft (8.0f).withSizeKeepingCentre (8.0f, 8.0f));
        r.removeFromLeft (6.0f);
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        const auto text = t->getName() + juce::String::fromUTF8 ("  \xc2\xb7  ") + p.getPatternName (pattern);
        g.drawText (text, r, juce::Justification::centredLeft, true);
    }

    g.setColour (c.textSecondary);
    g.setFont (fonts::medium (9.5f));
    g.drawText ("VELOCITY", juce::Rectangle<int> (0, velocityLane->getY(), keysWidth - 6, velocityLane->getHeight()),
                juce::Justification::centredRight, false);

}

void PianoRoll::paintOverChildren (juce::Graphics& g)
{
    const auto& c = colours();

    if (! hasChannel())
    {
        auto area = grid->getBounds();
        g.setColour (c.window.withAlpha (0.8f));
        g.fillRect (area);
        g.setColour (c.textSecondary);
        g.setFont (fonts::regular (fonts::body));
        g.drawFittedText ("Select a channel in the channel rack to edit its notes here.", area.reduced (metrics::xl),
                          juce::Justification::centred, 2);
    }
}

void PianoRoll::resized()
{
    auto r = getLocalBounds();
    headerArea = r.removeFromTop (headerHeight);

    // Header, right to left: full screen, snap, ghost notes, clipboard, tools.
    {
        auto h = headerArea.reduced (metrics::l, 0);
        const int bw = 28, bh = 26;
        auto place = [&] (juce::Component& c, int w) { c.setBounds (h.removeFromRight (w).withSizeKeepingCentre (w, bh)); };

        place (fullScreenButton, bw);
        h.removeFromRight (metrics::s);
        place (snapBox, 110);
        h.removeFromRight (metrics::m);
        place (ghostButton, bw);
        h.removeFromRight (metrics::m);

        for (auto* b : { &pasteButton, &copyButton, &cutButton })
            place (*b, bw);

        h.removeFromRight (metrics::m);

        if (chordBox.isVisible())  // the chord tool's chord, left of the clipboard
        {
            place (chordBox, 118);
            h.removeFromRight (metrics::m);
        }

        const auto toolsRight = h.getRight();

        for (auto* b : { &chordButton, &sliceButton, &selectButton, &eraseButton, &paintButton, &drawButton })
            place (*b, bw);

        toolsArea = juce::Rectangle<int>::leftTopRightBottom (h.getRight(), headerArea.getY(), toolsRight, headerArea.getBottom());
    }

    hScroll.setBounds (r.removeFromBottom (scrollBarSize).withTrimmedLeft (keysWidth).withTrimmedRight (scrollBarSize));
    auto lane = r.removeFromBottom (velocityHeight);
    velocityLane->setBounds (lane.withTrimmedLeft (keysWidth).withTrimmedRight (scrollBarSize));

    auto rulerRow = r.removeFromTop (rulerHeight);
    ruler->setBounds (rulerRow.withTrimmedLeft (keysWidth).withTrimmedRight (scrollBarSize));

    vScroll.setBounds (r.removeFromRight (scrollBarSize));
    keys->setBounds (r.removeFromLeft (keysWidth));
    grid->setBounds (r);

    if (needsCentring && grid->getHeight() > 0)
    {
        centreOnNotes();
        needsCentring = false;
    }

    setViewY (viewY);
    setViewBeat (viewBeat);
}

} // namespace tune::ui
