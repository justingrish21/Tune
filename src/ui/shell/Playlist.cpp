#include "Playlist.h"
#include <set>
#include "SampleBrowser.h"
#include "app/CommandIDs.h"
#include "engine/SampleLibrary.h"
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
    constexpr int laneHeaderWidth = 72;
    constexpr int scrollBarSize = 10;
    constexpr double minPixelsPerBeat = 2.0, maxPixelsPerBeat = 240.0;
    constexpr float resizeEdge = 6.0f;
    constexpr float titleHeight = 16.0f;
    constexpr float fadeHandleRadius = 4.0f;

    enum SnapId { snapBar = 1, snapBeat, snapStep, snapNone };

    te::WaveAudioClip* findAudioClip (Project& p, te::EditItemID id)
    {
        for (auto* c : p.getAudioClips())
            if (c->itemID == id)
                return c;

        return nullptr;
    }

    te::Clip* findAutomationClip (Project& p, te::EditItemID id)
    {
        for (auto* c : p.getAutomationClips())
            if (c->itemID == id)
                return c;

        return nullptr;
    }

    /// An audio or automation clip: what audioSelection holds.
    te::Clip* findSongClip (Project& p, te::EditItemID id)
    {
        if (auto* c = findAudioClip (p, id))
            return c;

        return findAutomationClip (p, id);
    }

    te::AudioTrack& automationTrackOf (te::Clip& c)    { return *dynamic_cast<te::AudioTrack*> (c.getTrack()); }

    juce::String dot()   { return juce::String::fromUTF8 ("  \xc2\xb7  "); }

    /// The name strip's fill: the clip colour, darkened just enough for white text (cached).
    juce::Colour stripColour (juce::Colour colour)
    {
        static std::map<juce::uint32, juce::Colour> cache;
        auto [it, added] = cache.try_emplace (colour.getARGB());

        if (added)
            it->second = Theme::readableFill (colour, juce::Colours::white);

        return it->second;
    }

    float clipRadius (juce::Rectangle<float> body)
    {
        return juce::jmin ((float) metrics::clipRadius, body.getHeight() * 0.5f, body.getWidth() * 0.5f);
    }

    /** Daylight's clip: a body tinted with the colour and a solid name strip in it, 10 px
        corners. Returns the strip. */
    juce::Rectangle<float> drawClipBody (juce::Graphics& g, juce::Rectangle<float> body, juce::Colour colour, bool selected)
    {
        const auto& c = colours();
        const auto radius = clipRadius (body);
        g.setColour (c.panel.interpolatedWith (colour, selected ? 0.30f : 0.16f));
        g.fillRoundedRectangle (body, radius);

        const auto title = body.withHeight (juce::jmin (titleHeight, body.getHeight()));
        juce::Path strip;
        strip.addRoundedRectangle (title.getX(), title.getY(), title.getWidth(), title.getHeight(), radius, radius,
                                   true, true, false, false);
        g.setColour (stripColour (colour));
        g.fillPath (strip);
        return title;
    }

    /// The clip's edge: a hairline of its colour, or the accent when selected.
    void drawClipOutline (juce::Graphics& g, juce::Rectangle<float> body, juce::Colour colour, bool selected)
    {
        g.setColour (selected ? colours().accent : colour.withAlpha (0.55f));
        g.drawRoundedRectangle (body.reduced (selected ? 0.75f : 0.5f), clipRadius (body), selected ? 1.5f : 1.0f);
    }
}

//==============================================================================
/** The lanes, with the clips placed on them, bar lines, the song end and the playhead. */
class Playlist::Grid  : public juce::Component
{
public:
    explicit Grid (Playlist& o) : owner (o) {}

    void clearThumbnails()   { thumbnails.clear(); }

    /// Drops thumbnails of files no clip plays any more.
    void pruneThumbnails()
    {
        std::set<juce::String> inUse;

        for (auto* c : owner.project().getAudioClips())
            inUse.insert (c->getAudioFile().getFile().getFullPathName());

        for (auto it = thumbnails.begin(); it != thumbnails.end();)
            it = inUse.count (it->first) == 0 ? thumbnails.erase (it) : std::next (it);
    }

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

                g.setColour (barIndex % (barEvery * 4) == 0 ? c.border : c.separator);
            }
            else
            {
                if (! drawBeats)
                    continue;

                g.setColour (c.separator.withAlpha (0.35f));
            }

            g.fillRect (x, 0.0f, 1.0f, (float) getHeight());
        }

        // The time selection.
        if (const auto sel = p.getTimeSelection(); ! sel.isEmpty())
        {
            const auto x1 = owner.beatToX (sel.getStart()), x2 = owner.beatToX (sel.getEnd());
            g.setColour (c.accent.withAlpha (0.08f));
            g.fillRect (x1, 0.0f, x2 - x1, (float) getHeight());
            g.setColour (c.accent.withAlpha (0.5f));
            g.fillRect (x1, 0.0f, 1.0f, (float) getHeight());
            g.fillRect (x2 - 1.0f, 0.0f, 1.0f, (float) getHeight());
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

        // Clips: patterns, then audio on top.
        for (auto& placement : p.getPlacements())
        {
            const auto r = owner.clipBounds (placement);

            if (g.clipRegionIntersects (r.getSmallestIntegerContainer().expanded (1)))
                drawClip (g, placement, r);
        }

        for (auto* audio : p.getAudioClips())
        {
            const auto r = owner.clipBounds (*audio);

            if (g.clipRegionIntersects (r.getSmallestIntegerContainer().expanded (1)))
                drawAudioClip (g, *audio, r);
        }

        for (auto* automation : p.getAutomationClips())
        {
            const auto r = owner.clipBounds (*automation);

            if (g.clipRegionIntersects (r.getSmallestIntegerContainer().expanded (1)))
                drawAutomationClip (g, *automation, r);
        }

        // What's being recorded, as it comes in.
        if (p.isRecording() && owner.lastPlayBeat >= 0.0)
        {
            auto from = owner.recordStartBeat;

            if (owner.lastPlayBeat < from)  // looped back
                from = owner.timeToBeat (p.getEdit().getTransport().getLoopRange().getStart());

            const auto r = juce::Rectangle<float> (owner.beatToX (from), owner.laneToY (p.getRecordLane()),
                                                   (float) ((owner.lastPlayBeat - from) * owner.pixelsPerBeat), (float) laneHeight)
                               .reduced (0.5f, 1.5f);
            g.setColour (c.danger.withAlpha (0.3f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (c.danger);
            g.drawRoundedRectangle (r, 3.0f, 1.0f);
        }

        // Where a dragged file would land.
        if (owner.dropping)
        {
            const auto r = juce::Rectangle<float> (owner.beatToX (owner.dropBeat), owner.laneToY (owner.dropLane),
                                                   (float) (p.getBeatsPerBar() * owner.pixelsPerBeat), (float) laneHeight)
                               .reduced (0.5f, 1.5f);
            g.setColour (c.accent.withAlpha (0.25f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (c.accent);
            g.drawRoundedRectangle (r, 3.0f, 1.5f);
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
            g.setColour (p.isRecording() ? c.danger : c.accent);
            g.fillRect (owner.beatToX (owner.lastPlayBeat) - 1.0f, 0.0f, 2.0f, (float) getHeight());   // the 2 px playhead
        }
    }

    void drawClip (juce::Graphics& g, const Project::Placement& placement, juce::Rectangle<float> r)
    {
        auto& p = owner.project();
        const auto colour = p.getPatternColour (placement.pattern);
        const bool selected = owner.isSelected (placement.id);
        const bool current = placement.pattern == p.getCurrentPattern();
        const auto body = r.reduced (1.0f, 2.0f);

        // Tinted body, and the name strip with the pattern's name in white.
        const auto title = drawClipBody (g, body, colour, selected);

        if (body.getWidth() > 18.0f)
        {
            g.setColour (juce::Colours::white);
            g.setFont (fonts::semibold (10.5f));
            g.drawText (p.getPatternName (placement.pattern), title.reduced (6.0f, 0.0f), juce::Justification::centredLeft, true);
        }

        // The pattern's notes (every channel), repeated across the clip.
        auto notesArea = body.withTrimmedTop (titleHeight + 1.0f).reduced (2.0f, 3.0f);
        drawNotes (g, placement, notesArea);

        // Where the pattern repeats.
        const auto patternBeats = p.getBeatsPerBar() * p.getPatternBars (placement.pattern);
        g.setColour (colour.withAlpha (0.6f));

        for (double b = patternBeats; b < placement.length - 1.0e-6; b += patternBeats)
        {
            const auto x = owner.beatToX (placement.start + b);
            g.fillRect (x, body.getY() + titleHeight + 1.0f, 1.0f, body.getHeight() - titleHeight - 1.0f);
        }

        drawClipOutline (g, body, current ? colour.darker (0.2f) : colour, selected);
    }

    //==============================================================================
    /** What a pattern clip shows (FL's clip previews), worked out once per pattern and kept
        until notes, patterns, channels or the time signature change. Channels playing a
        single pitch (drums, steps) get a row each with their hits; the other notes share a
        mini piano roll over their pitch range. */
    struct PatternPreview
    {
        struct Note { double start, length; int row; juce::Colour colour; };   // the channel's colour
        double patternBeats = 0.0, stepBeats = 0.25;
        std::vector<Note> melodic, hits;
        int lowest = 0, highest = 0, numHitRows = 0;
    };

    void clearPreviews()   { previews.clear(); }
    void lookAndFeelChanged() override   { clearPreviews(); }   // note colours follow the appearance

    const PatternPreview& previewFor (int pattern)
    {
        auto it = previews.find (pattern);

        if (it != previews.end())
            return it->second;

        auto& p = owner.project();
        PatternPreview preview;
        preview.patternBeats = p.getBeatsPerBar() * p.getPatternBars (pattern);
        preview.stepBeats = p.getStepLength().inBeats();
        preview.lowest = 127;
        preview.highest = 0;

        for (auto* track : p.getChannels())
        {
            auto* clip = p.getPatternClip (*track, pattern);

            if (clip == nullptr)
                continue;

            const auto& notes = clip->getSequence().getNotes();

            if (notes.isEmpty())
                continue;

            bool onePitch = true;
            for (auto* n : notes)
                onePitch = onePitch && n->getNoteNumber() == notes.getFirst()->getNoteNumber();

            const auto row = onePitch ? preview.numHitRows++ : 0;
            // Each channel's notes in its own colour, lifted off the clip's tint (lighter in
            // dark mode, darker in light).
            const auto noteColour = track->getColour().interpolatedWith (colours().textPrimary, 0.3f);

            for (auto* n : notes)
            {
                const auto start = n->getStartBeat().inBeats();

                if (start >= preview.patternBeats)
                    continue;

                if (onePitch)
                {
                    preview.hits.push_back ({ start, n->getLengthBeats().inBeats(), row, noteColour });
                }
                else
                {
                    preview.melodic.push_back ({ start, n->getLengthBeats().inBeats(), n->getNoteNumber(), noteColour });
                    preview.lowest = juce::jmin (preview.lowest, n->getNoteNumber());
                    preview.highest = juce::jmax (preview.highest, n->getNoteNumber());
                }
            }
        }

        return previews.emplace (pattern, std::move (preview)).first->second;
    }

    void drawNotes (juce::Graphics& g, const Project::Placement& placement, juce::Rectangle<float> area)
    {
        if (area.getHeight() < 4.0f || area.getWidth() < 2.0f)
            return;

        const auto& preview = previewFor (placement.pattern);

        if ((preview.melodic.empty() && preview.hits.empty()) || preview.patternBeats <= 0.0)
            return;

        // Hit rows at the bottom (all of the area if there are no other notes), the mini
        // piano roll above them; both scaled to the clip's height.
        auto hitArea = area;
        auto noteArea = area;

        if (! preview.melodic.empty() && preview.numHitRows > 0)
        {
            hitArea = area.withTrimmedTop (area.getHeight() * 0.55f);
            noteArea = area.withBottom (hitArea.getY() - 1.0f);
        }

        const juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (area.getSmallestIntegerContainer());
        const auto visible = g.getClipBounds().toFloat();

        const auto stepPixels = (float) (preview.stepBeats * owner.pixelsPerBeat);
        const auto hitWidth = juce::jmax (1.0f, juce::jmin (stepPixels * 0.6f, stepPixels - 1.0f));
        const auto hitRowH = preview.numHitRows > 0 ? hitArea.getHeight() / (float) preview.numHitRows : 0.0f;
        const auto hitGap = hitRowH >= 4.0f ? 1.0f : 0.0f;

        const auto pitches = (float) (preview.highest - preview.lowest + 1);
        const auto noteRowH = preview.melodic.empty() ? 0.0f : juce::jmin (noteArea.getHeight() / pitches, noteArea.getHeight() * 0.5f);
        const auto noteTop = noteArea.getCentreY() - noteRowH * pitches * 0.5f;
        const auto noteGap = noteRowH >= 4.0f ? 1.0f : 0.0f;

        juce::Colour current;
        auto use = [&] (juce::Colour col) { if (col != current) g.setColour (current = col); };

        for (double offset = 0.0; offset < placement.length - 1.0e-6; offset += preview.patternBeats)
        {
            // Only the repeats that show.
            const auto repeatX = owner.beatToX (placement.start + offset);

            if (repeatX > visible.getRight())
                break;

            if (owner.beatToX (placement.start + offset + preview.patternBeats) < visible.getX())
                continue;

            const auto remaining = placement.length - offset;

            for (auto& n : preview.hits)
            {
                if (n.start >= remaining)
                    continue;

                const auto x = owner.beatToX (placement.start + offset + n.start);
                use (n.colour);
                g.fillRect (x, hitArea.getY() + (float) n.row * hitRowH, hitWidth, juce::jmax (1.0f, hitRowH - hitGap));
            }

            for (auto& n : preview.melodic)
            {
                if (n.start >= remaining)
                    continue;

                const auto x = owner.beatToX (placement.start + offset + n.start);
                const auto len = juce::jmin (n.length, remaining - n.start);
                const auto y = noteTop + (float) (preview.highest - n.row) * noteRowH;
                use (n.colour);
                g.fillRect (x, y, juce::jmax (1.0f, (float) (len * owner.pixelsPerBeat) - 1.0f), juce::jmax (1.0f, noteRowH - noteGap));
            }
        }
    }

    //==============================================================================
    /// How many seconds of its file a second of the clip plays.
    static double sourceSpeed (te::WaveAudioClip& clip)
    {
        if (clip.getAutoTempo())
        {
            const auto fileBpm = clip.getLoopInfo().getBpm (clip.getAudioFile().getInfo());
            const auto bpm = clip.edit.tempoSequence.getBpmAt (clip.getPosition().getStart());
            return fileBpm > 0.0 ? bpm / fileBpm : 1.0;
        }

        return clip.getSpeedRatio();
    }

    te::SmartThumbnail* thumbnailFor (te::WaveAudioClip& clip)
    {
        const auto file = clip.getAudioFile();   // the reversed render for a reversed clip

        if (file.isNull())
            return nullptr;

        auto& slot = thumbnails[file.getFile().getFullPathName()];

        if (slot == nullptr)
            slot = std::make_unique<te::SmartThumbnail> (clip.edit.engine, file, *this, &clip.edit);

        return slot.get();
    }

    float beatOfTime (te::TimePosition t) const     { return owner.beatToX (owner.timeToBeat (t)); }

    // The fade handles sit at the end of each fade, kept just inside the clip (so they show,
    // and can be grabbed, with no fade).
    juce::Point<float> fadeInHandle (te::WaveAudioClip& clip, juce::Rectangle<float> body) const
    {
        const auto x = juce::jlimit (body.getX() + fadeHandleRadius + 1.0f, juce::jmax (body.getX() + fadeHandleRadius + 1.0f, body.getRight() - fadeHandleRadius - 1.0f),
                                     beatOfTime (clip.getPosition().getStart() + clip.getFadeIn()));
        return { x, body.getY() + titleHeight + fadeHandleRadius + 1.0f };
    }

    juce::Point<float> fadeOutHandle (te::WaveAudioClip& clip, juce::Rectangle<float> body) const
    {
        const auto x = juce::jlimit (body.getX() + fadeHandleRadius + 1.0f, juce::jmax (body.getX() + fadeHandleRadius + 1.0f, body.getRight() - fadeHandleRadius - 1.0f),
                                     beatOfTime (clip.getPosition().getEnd() - clip.getFadeOut()));
        return { x, body.getY() + titleHeight + fadeHandleRadius + 1.0f };
    }

    static juce::String describe (te::WaveAudioClip& clip)
    {
        juce::String s = clip.getName();

        if (std::abs (clip.getGainDB()) > 0.05f)    s << dot() << music::formatDb (clip.getGainDB());
        if (std::abs (clip.getPitchChange()) > 0.01f)
            s << dot() << (clip.getPitchChange() > 0.0f ? "+" : "") << juce::String (clip.getPitchChange(), 0) << " st";
        if (clip.getIsReversed())                   s << dot() << "reversed";
        if (Project::audioClipFollowsTempo (clip))  s << dot() << "follows tempo";

        return s;
    }

    void drawAudioClip (juce::Graphics& g, te::WaveAudioClip& clip, juce::Rectangle<float> r)
    {
        auto& p = owner.project();
        const auto colour = clip.getTrack() != nullptr ? clip.getTrack()->getColour() : colours().accent;
        const bool selected = owner.isSelected (clip);
        const auto body = r.reduced (1.0f, 2.0f);

        // Name strip: the menu arrow, then the name and what's been done to the sound.
        const auto title = drawClipBody (g, body, colour, selected);

        if (body.getWidth() > 18.0f)
        {
            const auto ink = juce::Colours::white;
            icons::draw (g, "chevron-down", title.withWidth (titleHeight).reduced (3.0f).translated (3.0f, 0.0f), ink);
            g.setColour (ink);
            g.setFont (fonts::semibold (10.5f));
            auto text = describe (clip);

            if (const auto takes = p.getAudioClipTakeCount (clip); takes > 1)
                text << dot() << "take " << (p.getAudioClipTake (clip) + 1) << "/" << takes;

            g.drawText (text, title.withTrimmedLeft (titleHeight + 3.0f).reduced (2.0f, 0.0f), juce::Justification::centredLeft, true);
        }

        // The waveform, at the clip's gain, only where it's visible.
        const auto wave = body.withTrimmedTop (titleHeight + 1.0f).reduced (1.0f, 2.0f);
        const auto visible = wave.getIntersection (g.getClipBounds().toFloat());

        if (! visible.isEmpty())
        {
            if (auto* thumb = thumbnailFor (clip))
            {
                const auto pos = clip.getPosition();
                const auto speed = sourceSpeed (clip);
                const auto clipStart = pos.getStart().inSeconds();
                const auto clipLength = juce::jmax (1.0e-6, pos.getLength().inSeconds());
                const auto secondsAt = [&] (float x)
                {
                    const auto t = clipStart + clipLength * (x - wave.getX()) / wave.getWidth();
                    return (pos.getOffset().inSeconds() + (t - clipStart)) * speed;
                };

                // Towards the text colour, so it reads on the tinted body in either appearance.
                g.setColour (colour.interpolatedWith (colours().textPrimary, 0.55f).withAlpha (0.9f));
                thumb->drawChannels (g, visible.toNearestInt(),
                                     { te::TimePosition::fromSeconds (secondsAt (visible.getX())),
                                       te::TimePosition::fromSeconds (secondsAt (visible.getRight())) },
                                     juce::Decibels::decibelsToGain (clip.getGainDB()));
            }
        }

        // Fades: the faded-out corners shaded, a line along each fade, and handles.
        const auto fadeTop = wave.getY(), fadeBottom = wave.getBottom();
        const auto inX = beatOfTime (clip.getPosition().getStart() + clip.getFadeIn());
        const auto outX = beatOfTime (clip.getPosition().getEnd() - clip.getFadeOut());
        juce::Path shade;

        if (inX > wave.getX() + 0.5f)
        {
            shade.addTriangle (wave.getX(), fadeTop, wave.getX(), fadeBottom, inX, fadeTop);
            g.setColour (colours().textPrimary.withAlpha (0.8f));
            g.drawLine (wave.getX(), fadeBottom, inX, fadeTop, 1.0f);
        }

        if (outX < wave.getRight() - 0.5f)
        {
            shade.addTriangle (wave.getRight(), fadeTop, wave.getRight(), fadeBottom, outX, fadeTop);
            g.setColour (colours().textPrimary.withAlpha (0.8f));
            g.drawLine (outX, fadeTop, wave.getRight(), fadeBottom, 1.0f);
        }

        g.setColour (colours().window.withAlpha (0.45f));
        g.fillPath (shade);

        if (selected || isMouseOverClip (clip))
        {
            for (auto h : { fadeInHandle (clip, body), fadeOutHandle (clip, body) })
            {
                if (body.contains (h))
                {
                    const auto dot = juce::Rectangle<float> (fadeHandleRadius * 2.0f, fadeHandleRadius * 2.0f).withCentre (h);
                    g.setColour (juce::Colours::white);
                    g.fillEllipse (dot);
                    g.setColour (colour.darker (0.5f));
                    g.drawEllipse (dot, 1.0f);
                }
            }
        }

        drawClipOutline (g, body, colour, selected);
    }

    //==============================================================================
    /** An automation clip: the name strip, then the curve over the body (filled below), its
        points, and a bend handle in the middle of each sloping segment. */
    static juce::Rectangle<float> curveArea (juce::Rectangle<float> r)
    {
        return r.reduced (1.0f, 2.0f).withTrimmedTop (titleHeight + 1.0f).reduced (0.0f, 4.0f);
    }

    static float valueToY (juce::Rectangle<float> area, float v)   { return area.getBottom() - v * area.getHeight(); }
    static float yToValue (juce::Rectangle<float> area, float y)
    {
        return juce::jlimit (0.0f, 1.0f, (area.getBottom() - y) / juce::jmax (1.0f, area.getHeight()));
    }

    juce::Point<float> pointPosition (double clipStart, juce::Rectangle<float> area, const Project::AutomationPoint& pt) const
    {
        return { owner.beatToX (clipStart + pt.beat), valueToY (area, pt.value) };
    }

    /// The handle in the middle of segment i (from point i to i+1), if it can bend.
    std::optional<juce::Point<float>> bendHandle (te::AudioTrack& track, double clipStart, juce::Rectangle<float> area,
                                                  const juce::Array<Project::AutomationPoint>& points, int i) const
    {
        if (i < 0 || i + 1 >= points.size())
            return {};

        const auto& a = points.getReference (i);
        const auto& b = points.getReference (i + 1);

        if ((b.beat - a.beat) * owner.pixelsPerBeat < 16.0 || std::abs (a.value - b.value) < 0.01f)
            return {};

        const auto mid = (a.beat + b.beat) * 0.5;
        const auto v = owner.project().getAutomationShape (track, mid, mid, 1);
        return juce::Point<float> (owner.beatToX (clipStart + mid), valueToY (area, v.isEmpty() ? a.value : v.getFirst()));
    }

    void drawAutomationClip (juce::Graphics& g, te::Clip& clip, juce::Rectangle<float> r)
    {
        auto& p = owner.project();
        auto& track = automationTrackOf (clip);
        const auto colour = track.getColour();
        const bool selected = owner.isSelected (clip);
        const bool muted = track.isMuted (false);
        const auto body = r.reduced (1.0f, 2.0f);
        const auto title = drawClipBody (g, body, colour, selected);

        if (body.getWidth() > 18.0f)
        {
            g.setColour (juce::Colours::white);
            g.setFont (fonts::semibold (10.5f));
            g.drawText (track.getName() + (muted ? dot() + "muted" : juce::String()),
                        title.reduced (6.0f, 0.0f), juce::Justification::centredLeft, true);
        }

        // The curve, sampled every 2 px across the visible part, as Tracktion plays it.
        const auto area = curveArea (r);
        const auto start = p.getAutomationClipStart (clip);
        const auto length = p.getAutomationLength (track);
        const auto visible = r.getIntersection (g.getClipBounds().toFloat());

        if (! visible.isEmpty() && area.getHeight() > 2.0f)
        {
            const auto x1 = visible.getX(), x2 = visible.getRight();
            const auto b1 = juce::jlimit (0.0, length, owner.xToBeat (x1) - start);
            const auto b2 = juce::jlimit (0.0, length, owner.xToBeat (x2) - start);
            const int n = juce::jmax (2, (int) ((x2 - x1) / 2.0f) + 1);
            const auto values = p.getAutomationShape (track, b1, b2, n);

            if (values.size() == n)
            {
                juce::Path line;

                for (int i = 0; i < n; ++i)
                {
                    const auto x = owner.beatToX (start + b1 + (b2 - b1) * i / (n - 1));
                    const auto y = valueToY (area, values.getUnchecked (i));

                    if (i == 0) line.startNewSubPath (x, y);
                    else        line.lineTo (x, y);
                }

                const auto ink = muted ? colours().textTertiary : colour.interpolatedWith (colours().textPrimary, 0.35f);
                auto fill = line;
                fill.lineTo (line.getCurrentPosition().x, area.getBottom());
                fill.lineTo (owner.beatToX (start + b1), area.getBottom());
                fill.closeSubPath();
                g.setColour (ink.withAlpha (0.18f));
                g.fillPath (fill);
                g.setColour (ink);
                g.strokePath (line, juce::PathStrokeType (1.5f));
            }
        }

        // Points and bend handles, once there's room for them.
        if (body.getWidth() > 24.0f && area.getHeight() > 8.0f)
        {
            const auto points = p.getAutomationPoints (track);
            const bool editing = selected || hoverClip == clip.itemID;

            for (int i = 0; i < points.size(); ++i)
            {
                const auto pt = pointPosition (start, area, points.getReference (i));
                const auto dot = juce::Rectangle<float> (7.0f, 7.0f).withCentre (pt);
                g.setColour (juce::Colours::white);
                g.fillEllipse (dot);
                g.setColour (colour.darker (0.5f));
                g.drawEllipse (dot, 1.2f);

                if (editing)
                {
                    if (auto h = bendHandle (track, start, area, points, i))
                    {
                        g.setColour (colour.darker (0.3f).withAlpha (0.9f));
                        g.drawEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (*h), 1.2f);
                    }
                }
            }

            // The dragged point's value, in the parameter's own units.
            if (dragMode == DragMode::point && autoDragClip == clip.itemID && juce::isPositiveAndBelow (dragPoint, points.size()))
            {
                if (auto* param = p.getAutomationParameter (track))
                {
                    const auto& pt = points.getReference (dragPoint);
                    const auto text = param->valueToString (param->valueRange.convertFrom0to1 (pt.value)) + " " + param->getLabel();
                    const auto pos = pointPosition (start, area, pt);
                    g.setFont (fonts::monoMedium (10.5f));
                    const auto box = juce::Rectangle<float> (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text.trim()) + 10.0f, 16.0f)
                                         .withCentre (pos.translated (0.0f, pos.y - 20.0f < body.getY() ? 18.0f : -18.0f));
                    g.setColour (colours().panel);
                    g.fillRoundedRectangle (box, 4.0f);
                    g.setColour (colours().border);
                    g.drawRoundedRectangle (box, 4.0f, 1.0f);
                    g.setColour (colours().textPrimary);
                    g.drawText (text.trim(), box, juce::Justification::centred, false);
                }
            }
        }

        drawClipOutline (g, body, colour, selected);
    }

    bool isMouseOverClip (te::Clip& clip) const
    {
        return hoverClip == clip.itemID;
    }

    //==============================================================================
    void mouseMove (const juce::MouseEvent& e) override
    {
        if (auto* automation = automationAt (e.position))
        {
            setHover (automation->itemID);
            const auto hit = automationHit (*automation, e.position);
            setMouseCursor (hit.kind == AutoHit::edge ? juce::MouseCursor::LeftRightResizeCursor
                            : hit.kind == AutoHit::bend ? juce::MouseCursor::UpDownResizeCursor
                            : hit.kind == AutoHit::point ? juce::MouseCursor::PointingHandCursor
                            : hit.kind == AutoHit::curve ? juce::MouseCursor::CrosshairCursor
                                                          : juce::MouseCursor::DraggingHandCursor);
            return;
        }

        if (auto* audio = audioAt (e.position))
        {
            setHover (audio->itemID);
            const auto zone = audioZone (*audio, e.position);
            setMouseCursor (zone == AudioZone::fadeIn || zone == AudioZone::fadeOut || zone == AudioZone::trimStart
                              || zone == AudioZone::trimEnd ? juce::MouseCursor::LeftRightResizeCursor
                            : zone == AudioZone::menu ? juce::MouseCursor::PointingHandCursor
                                                      : juce::MouseCursor::DraggingHandCursor);
            return;
        }

        setHover ({});
        const auto hit = clipAt (e.position);
        setMouseCursor (hit.id != 0 && isOnRightEdge (hit, e.position.x) ? juce::MouseCursor::LeftRightResizeCursor
                        : hit.id != 0 ? juce::MouseCursor::DraggingHandCursor
                                      : juce::MouseCursor::NormalCursor);
    }

    void mouseExit (const juce::MouseEvent&) override  { setHover ({}); }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        // FL's double-clicks: a pattern clip opens its pattern, an audio clip its settings.
        // Double-clicking empty space just places the current pattern (the first click did),
        // without opening the clip it placed.
        if (e.mods.isPopupMenu() || e.mods.isCommandDown() || e.mods.isShiftDown())
            return;

        if (automationAt (e.position) != nullptr)
            return;

        if (auto* audio = audioAt (e.position))
        {
            if (audioZone (*audio, e.position) != AudioZone::menu)   // the arrow opened it already
            {
                dragMode = DragMode::none;
                owner.openAudioClip (*audio, e.getScreenPosition());
            }
            return;
        }

        const auto hit = clipAt (e.position);

        if (hit.id != 0 && hit.id != placedByClick)
        {
            dragMode = DragMode::none;
            owner.openPattern (hit.pattern);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        owner.grabKeyboardFocus();
        auto& p = owner.project();
        p.beginUndoStep();

        if (e.getNumberOfClicks() < 2)
            placedByClick = 0;

        if (e.mods.isPopupMenu())
        {
            dragMode = DragMode::erase;
            eraseAt (e.position);
            return;
        }

        auto* automation = automationAt (e.position);
        auto* audio = automation == nullptr ? audioAt (e.position) : nullptr;
        const auto hit = audio == nullptr && automation == nullptr ? clipAt (e.position) : Project::Placement();

        if (e.mods.isCommandDown() || (hit.id == 0 && audio == nullptr && automation == nullptr && e.mods.isShiftDown()))
        {
            dragMode = DragMode::select;
            bandStart = bandEnd = e.position;
            selectionBefore = e.mods.isShiftDown() ? owner.selection : juce::Array<int>();
            audioSelectionBefore = e.mods.isShiftDown() ? owner.audioSelection : juce::Array<te::EditItemID>();
            return;
        }

        if (automation != nullptr)
        {
            automationMouseDown (*automation, e);
            return;
        }

        if (audio != nullptr)
        {
            const auto zone = audioZone (*audio, e.position);

            if (e.mods.isShiftDown())
            {
                if (owner.isSelected (*audio))  owner.audioSelection.removeFirstMatchingValue (audio->itemID);
                else                            owner.audioSelection.add (audio->itemID);

                repaint();
                dragMode = DragMode::none;
                return;
            }

            if (! owner.isSelected (*audio))
            {
                owner.selection.clear();
                owner.audioSelection = { audio->itemID };
            }

            repaint();

            if (zone == AudioZone::menu)
            {
                dragMode = DragMode::none;
                owner.showAudioClipMenu (*audio, e.getScreenPosition());
                return;
            }

            audioDragClip = audio->itemID;
            audioAnchorStart = owner.timeToBeat (audio->getPosition().getStart());
            audioAnchorEnd = owner.timeToBeat (audio->getPosition().getEnd());
            anchorBeat = owner.xToBeat (e.position.x);

            switch (zone)
            {
                case AudioZone::trimStart:  dragMode = DragMode::trimStart; return;
                case AudioZone::trimEnd:    dragMode = DragMode::trimEnd; return;
                case AudioZone::fadeIn:     dragMode = DragMode::fadeIn; return;
                case AudioZone::fadeOut:    dragMode = DragMode::fadeOut; return;
                case AudioZone::menu:
                case AudioZone::body:       break;
            }

            dragMode = DragMode::move;
            startDrag (audioAnchorStart, Project::getAudioClipLane (*audio), e.position);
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
            {
                owner.selection = { hit.id };
                owner.audioSelection.clear();
            }

            p.setCurrentPattern (hit.pattern);
            dragMode = isOnRightEdge (hit, e.position.x) ? DragMode::resize : DragMode::move;
            startDrag (hit.start, hit.lane, e.position);
            anchorEnd = hit.start + hit.length;
            repaint();
            return;
        }

        // Empty space: place the current pattern, and keep dragging it.
        const auto start = juce::jmax (0.0, owner.snapFloor (owner.xToBeat (e.position.x)));
        const auto id = p.addPlacement (p.getCurrentPattern(), owner.yToLane (e.position.y), start);

        if (id != 0)
        {
            placedByClick = id;
            owner.selection = { id };
            owner.audioSelection.clear();
            dragMode = DragMode::move;
            const auto placement = p.getPlacement (id);
            startDrag (placement.start, placement.lane, e.position);
        }

        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        switch (dragMode)
        {
            case DragMode::move:        dragClips (e.position, false); break;
            case DragMode::resize:      dragClips (e.position, true); break;
            case DragMode::erase:       eraseAt (e.position); break;
            case DragMode::trimStart:
            case DragMode::trimEnd:     trimAudio (e.position.x); break;
            case DragMode::fadeIn:
            case DragMode::fadeOut:     fadeAudio (e.position.x); break;
            case DragMode::point:       dragPointTo (e.position); break;
            case DragMode::bend:        bendTo (e.position); break;
            case DragMode::autoLength:  resizeAutomation (e.position.x); break;
            case DragMode::select:
            {
                bandEnd = e.position;
                const auto band = juce::Rectangle<float> (bandStart, bandEnd);
                auto newSelection = selectionBefore;
                auto newAudioSelection = audioSelectionBefore;

                for (auto& placement : owner.project().getPlacements())
                    if (band.intersects (owner.clipBounds (placement)))
                        newSelection.addIfNotAlreadyThere (placement.id);

                for (auto* audio : owner.project().getAudioClips())
                    if (band.intersects (owner.clipBounds (*audio)))
                        newAudioSelection.addIfNotAlreadyThere (audio->itemID);

                for (auto* automation : owner.project().getAutomationClips())
                    if (band.intersects (owner.clipBounds (*automation)))
                        newAudioSelection.addIfNotAlreadyThere (automation->itemID);

                owner.selection = newSelection;
                owner.audioSelection = newAudioSelection;
                repaint();
                break;
            }
            case DragMode::none:
                break;
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragMode == DragMode::select || dragMode == DragMode::point)
            repaint();   // the band, or the dragged point's value label

        dragMode = DragMode::none;
        originals.clear();
        audioOriginals.clear();
        autoOriginals.clear();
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
    enum class DragMode { none, move, resize, select, erase, trimStart, trimEnd, fadeIn, fadeOut, point, bend, autoLength };
    enum class AudioZone { body, menu, trimStart, trimEnd, fadeIn, fadeOut };

    struct AudioOriginal { te::EditItemID id; int lane; double start; };

    Playlist& owner;
    DragMode dragMode = DragMode::none;
    std::vector<Project::Placement> originals;
    std::vector<AudioOriginal> audioOriginals;
    std::vector<AudioOriginal> autoOriginals;      // automation clips: lane and start (beats)
    te::EditItemID autoDragClip;
    int dragPoint = -1;
    double anchorBeat = 0.0, anchorStart = 0.0, anchorEnd = 0.0;
    int anchorLane = 0;
    te::EditItemID audioDragClip, hoverClip;
    double audioAnchorStart = 0.0, audioAnchorEnd = 0.0;
    juce::Point<float> bandStart, bandEnd;
    juce::Array<int> selectionBefore;
    juce::Array<te::EditItemID> audioSelectionBefore;
    std::map<juce::String, std::unique_ptr<te::SmartThumbnail>> thumbnails;
    std::map<int, PatternPreview> previews;   // by pattern id
    int placedByClick = 0;                    // the clip the first click of a double-click placed

    void setHover (te::EditItemID id)
    {
        if (id == hoverClip)
            return;

        auto& p = owner.project();

        for (auto old : { hoverClip, id })
            if (auto* c = findSongClip (p, old))
                repaint (owner.clipBounds (*c).getSmallestIntegerContainer().expanded (2));

        hoverClip = id;
    }

    Project::Placement clipAt (juce::Point<float> pos) const
    {
        const auto all = owner.project().getPlacements();

        for (int i = all.size(); --i >= 0;)  // the last drawn is on top
            if (owner.clipBounds (all.getReference (i)).contains (pos))
                return all[i];

        return {};
    }

    te::WaveAudioClip* audioAt (juce::Point<float> pos) const
    {
        const auto all = owner.project().getAudioClips();

        for (int i = all.size(); --i >= 0;)
            if (owner.clipBounds (*all[i]).contains (pos))
                return all[i];

        return nullptr;
    }

    //==============================================================================
    te::Clip* automationAt (juce::Point<float> pos) const
    {
        const auto all = owner.project().getAutomationClips();

        for (int i = all.size(); --i >= 0;)
            if (owner.clipBounds (*all[i]).contains (pos))
                return all[i];

        return nullptr;
    }

    struct AutoHit
    {
        enum Kind { none, title, curve, point, bend, edge } kind = none;
        int index = -1;
    };

    /// What's under the mouse in an automation clip: its right edge (length), a point, a bend
    /// handle, the name strip (move the clip) or the curve area (add a point).
    AutoHit automationHit (te::Clip& clip, juce::Point<float> pos) const
    {
        auto& p = owner.project();
        auto& track = automationTrackOf (clip);
        const auto r = owner.clipBounds (clip);
        const auto area = curveArea (r);

        if (r.getWidth() > resizeEdge * 3.0f && pos.x >= r.getRight() - resizeEdge)
            return { AutoHit::edge };

        const auto start = p.getAutomationClipStart (clip);
        const auto points = p.getAutomationPoints (track);
        constexpr float grab = 6.0f;
        AutoHit best;
        float bestDistance = grab;

        for (int i = 0; i < points.size(); ++i)
        {
            const auto d = pointPosition (start, area, points.getReference (i)).getDistanceFrom (pos);

            if (d <= bestDistance)
            {
                best = { AutoHit::point, i };
                bestDistance = d;
            }
        }

        if (best.kind != AutoHit::none)
            return best;

        for (int i = 0; i + 1 < points.size(); ++i)
            if (auto h = bendHandle (track, start, area, points, i); h && h->getDistanceFrom (pos) <= grab)
                return { AutoHit::bend, i };

        return { pos.y < area.getY() - 2.0f ? AutoHit::title : AutoHit::curve };
    }

    double snapToStep (double beat) const
    {
        const auto step = owner.project().getStepLength().inBeats();
        return step > 0.0 ? std::round (beat / step) * step : beat;
    }

    void automationMouseDown (te::Clip& clip, const juce::MouseEvent& e)
    {
        auto& p = owner.project();
        auto& track = automationTrackOf (clip);

        if (e.mods.isShiftDown())
        {
            if (owner.isSelected (clip))  owner.audioSelection.removeFirstMatchingValue (clip.itemID);
            else                          owner.audioSelection.add (clip.itemID);

            repaint();
            dragMode = DragMode::none;
            return;
        }

        if (! owner.isSelected (clip))
        {
            owner.selection.clear();
            owner.audioSelection = { clip.itemID };
        }

        repaint();
        autoDragClip = clip.itemID;
        const auto hit = automationHit (clip, e.position);

        switch (hit.kind)
        {
            case AutoHit::edge:
                dragMode = DragMode::autoLength;
                return;

            case AutoHit::point:
                dragMode = DragMode::point;
                dragPoint = hit.index;
                return;

            case AutoHit::bend:
                dragMode = DragMode::bend;
                dragPoint = hit.index;
                return;

            case AutoHit::curve:
            {
                // A new point where the click is (on a step), then drag it.
                auto points = p.getAutomationPoints (track);
                const auto area = curveArea (owner.clipBounds (clip));
                const auto beat = juce::jlimit (0.0, p.getAutomationLength (track),
                                                snapToStep (owner.xToBeat (e.position.x) - p.getAutomationClipStart (clip)));
                int index = 0;

                while (index < points.size() && points.getReference (index).beat <= beat)
                    ++index;

                points.insert (index, { beat, yToValue (area, e.position.y), 0.0f });
                p.setAutomationPoints (track, points);
                dragMode = DragMode::point;
                dragPoint = index;
                return;
            }

            case AutoHit::title:
            case AutoHit::none:
                break;
        }

        dragMode = DragMode::move;
        startDrag (p.getAutomationClipStart (clip), Project::getAudioClipLane (clip), e.position);
    }

    void dragPointTo (juce::Point<float> pos)
    {
        auto& p = owner.project();
        auto* clip = findAutomationClip (p, autoDragClip);

        if (clip == nullptr)
            return;

        auto& track = automationTrackOf (*clip);
        auto points = p.getAutomationPoints (track);

        if (! juce::isPositiveAndBelow (dragPoint, points.size()))
            return;

        // Between its neighbours, so the order (and the undo step's shape) stays.
        const auto lo = dragPoint > 0 ? points.getReference (dragPoint - 1).beat : 0.0;
        const auto hi = dragPoint + 1 < points.size() ? points.getReference (dragPoint + 1).beat : p.getAutomationLength (track);
        auto& pt = points.getReference (dragPoint);
        pt.beat = juce::jlimit (lo, hi, snapToStep (owner.xToBeat (pos.x) - p.getAutomationClipStart (*clip)));
        pt.value = yToValue (curveArea (owner.clipBounds (*clip)), pos.y);
        p.setAutomationPoints (track, points);
        repaint (owner.clipBounds (*clip).getSmallestIntegerContainer().expanded (2, 24));
    }

    /// Bends segment dragPoint so its middle passes the mouse's height.
    void bendTo (juce::Point<float> pos)
    {
        auto& p = owner.project();
        auto* clip = findAutomationClip (p, autoDragClip);

        if (clip == nullptr)
            return;

        auto& track = automationTrackOf (*clip);
        auto points = p.getAutomationPoints (track);

        if (dragPoint < 0 || dragPoint + 1 >= points.size())
            return;

        const auto a = points[dragPoint], b = points[dragPoint + 1];
        const auto target = yToValue (curveArea (owner.clipBounds (*clip)), pos.y);
        const auto mid = (a.beat + b.beat) * 0.5;

        // The middle's value with a given bend, by Tracktion's maths: monotonic in the bend,
        // so a bisection finds the bend that puts it under the mouse.
        auto middleWith = [&] (float bend)
        {
            te::AutomationCurve curve (p.getEdit(), te::AutomationCurve::TimeBase::beats);
            curve.addPoint (te::BeatPosition::fromBeats (a.beat), a.value, bend, nullptr);
            curve.addPoint (te::BeatPosition::fromBeats (b.beat), b.value, 0.0f, nullptr);
            return curve.getValueAt (te::EditPosition (te::BeatPosition::fromBeats (mid)), a.value);
        };

        float lo = -1.0f, hi = 1.0f;
        const bool rising = middleWith (hi) > middleWith (lo);

        for (int i = 0; i < 24; ++i)
        {
            const auto m = (lo + hi) * 0.5f;

            if ((middleWith (m) < target) == rising)  lo = m;
            else                                      hi = m;
        }

        points.getReference (dragPoint).curve = (lo + hi) * 0.5f;
        p.setAutomationPoints (track, points);
    }

    void resizeAutomation (float x)
    {
        auto& p = owner.project();

        if (auto* clip = findAutomationClip (p, autoDragClip))
            p.setAutomationLength (automationTrackOf (*clip), owner.snapRound (owner.xToBeat (x)) - p.getAutomationClipStart (*clip));
    }

    AudioZone audioZone (te::WaveAudioClip& clip, juce::Point<float> pos) const
    {
        const auto r = owner.clipBounds (clip);
        const auto body = r.reduced (0.5f, 1.5f);
        const auto grab = fadeHandleRadius + 3.0f;

        if (fadeInHandle (clip, body).getDistanceFrom (pos) <= grab)    return AudioZone::fadeIn;
        if (fadeOutHandle (clip, body).getDistanceFrom (pos) <= grab)   return AudioZone::fadeOut;

        if (pos.y < body.getY() + titleHeight && pos.x < body.getX() + titleHeight)
            return AudioZone::menu;

        if (r.getWidth() > resizeEdge * 3.0f)
        {
            if (pos.x <= r.getX() + resizeEdge)         return AudioZone::trimStart;
            if (pos.x >= r.getRight() - resizeEdge)     return AudioZone::trimEnd;
        }

        return AudioZone::body;
    }

    bool isOnRightEdge (const Project::Placement& placement, float x) const
    {
        const auto r = owner.clipBounds (placement);
        return r.getWidth() > resizeEdge * 2.0f && x >= r.getRight() - resizeEdge;
    }

    void startDrag (double startBeat, int lane, juce::Point<float> pos)
    {
        originals.clear();
        audioOriginals.clear();
        auto& p = owner.project();

        for (auto& placement : p.getPlacements())
            if (owner.isSelected (placement.id))
                originals.push_back (placement);

        for (auto* audio : p.getAudioClips())
            if (owner.isSelected (*audio))
                audioOriginals.push_back ({ audio->itemID, Project::getAudioClipLane (*audio),
                                            owner.timeToBeat (audio->getPosition().getStart()) });

        autoOriginals.clear();

        for (auto* automation : p.getAutomationClips())
            if (owner.isSelected (*automation))
                autoOriginals.push_back ({ automation->itemID, Project::getAudioClipLane (*automation), p.getAutomationClipStart (*automation) });

        anchorBeat = owner.xToBeat (pos.x);
        anchorLane = lane;
        anchorStart = startBeat;
        anchorEnd = startBeat;
    }

    void dragClips (juce::Point<float> pos, bool resizing)
    {
        if (originals.empty() && audioOriginals.empty() && autoOriginals.empty())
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

        for (auto& o : audioOriginals)
        {
            earliest = juce::jmin (earliest, o.start);
            lowest = juce::jmin (lowest, o.lane);
            highest = juce::jmax (highest, o.lane);
        }

        for (auto& o : autoOriginals)
        {
            earliest = juce::jmin (earliest, o.start);
            lowest = juce::jmin (lowest, o.lane);
            highest = juce::jmax (highest, o.lane);
        }

        change = juce::jmax (change, -earliest);
        lanes = juce::jlimit (-lowest, Project::maxLanes - 1 - highest, lanes);

        for (auto& o : originals)
            p.movePlacement (o.id, o.lane + lanes, o.start + change);

        for (auto& o : audioOriginals)
            if (auto* clip = findAudioClip (p, o.id))
                p.moveAudioClip (*clip, o.lane + lanes, o.start + change);

        for (auto& o : autoOriginals)
            if (auto* clip = findAutomationClip (p, o.id))
                p.moveAutomationClip (*clip, o.lane + lanes, o.start + change);
    }

    void trimAudio (float x)
    {
        auto& p = owner.project();
        auto* clip = findAudioClip (p, audioDragClip);

        if (clip == nullptr)
            return;

        const auto beat = owner.snapRound (owner.xToBeat (x));

        if (dragMode == DragMode::trimStart)
            p.trimAudioClip (*clip, beat, audioAnchorEnd);
        else
            p.trimAudioClip (*clip, owner.timeToBeat (clip->getPosition().getStart()), beat);
    }

    void fadeAudio (float x)
    {
        auto& p = owner.project();
        auto* clip = findAudioClip (p, audioDragClip);

        if (clip == nullptr)
            return;

        const auto pos = clip->getPosition();
        const auto startBeat = owner.timeToBeat (pos.getStart()), endBeat = owner.timeToBeat (pos.getEnd());
        const auto fadeInBeats = owner.timeToBeat (pos.getStart() + clip->getFadeIn()) - startBeat;
        const auto fadeOutBeats = endBeat - owner.timeToBeat (pos.getEnd() - clip->getFadeOut());
        const auto beat = juce::jlimit (startBeat, endBeat, owner.xToBeat (x));

        if (dragMode == DragMode::fadeIn)
            p.setAudioClipFades (*clip, beat - startBeat, fadeOutBeats);
        else
            p.setAudioClipFades (*clip, fadeInBeats, endBeat - beat);
    }

    void eraseAt (juce::Point<float> pos)
    {
        auto& p = owner.project();

        if (auto* automation = automationAt (pos))
        {
            // A point: just the point (and stop there); elsewhere the clip.
            if (const auto hit = automationHit (*automation, pos); hit.kind == AutoHit::point)
            {
                auto& track = automationTrackOf (*automation);
                auto points = p.getAutomationPoints (track);

                if (points.size() > 1)
                {
                    points.remove (hit.index);
                    p.setAutomationPoints (track, points);
                }

                dragMode = DragMode::none;
            }
            else
            {
                owner.audioSelection.removeFirstMatchingValue (automation->itemID);
                p.removeAutomationClip (*automation);
            }

            repaint();
        }
        else if (auto* audio = audioAt (pos))
        {
            owner.audioSelection.removeFirstMatchingValue (audio->itemID);
            p.removeAudioClip (*audio);
            repaint();
        }
        else if (const auto hit = clipAt (pos); hit.id != 0)
        {
            owner.selection.removeFirstMatchingValue (hit.id);
            p.removePlacement (hit.id);
            repaint();
        }
    }
};

//==============================================================================
/** Bar numbers above the lanes, and the time selection. Click to move the song position,
    drag to select a stretch of time, double-click to remove the selection. */
class Playlist::Ruler  : public juce::Component,
                         public juce::SettableTooltipClient
{
public:
    explicit Ruler (Playlist& o) : owner (o)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Click to play the song from here; drag to select time (the song loops over it, and punch records into it)");
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours();
        auto& p = owner.project();
        g.fillAll (c.panel);

        if (const auto sel = p.getTimeSelection(); ! sel.isEmpty())
        {
            const auto x1 = owner.beatToX (sel.getStart()), x2 = owner.beatToX (sel.getEnd());
            g.setColour (c.accent.withAlpha (p.isPunchEnabled() ? 0.55f : 0.35f));
            g.fillRoundedRectangle (juce::Rectangle<float> (x1, 2.0f, x2 - x1, (float) getHeight() - 4.0f), 3.0f);
        }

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
            g.setColour (i * bar < songEnd ? c.textPrimary : c.textSecondary);
            g.setFont (fonts::medium (fonts::caption));
            g.drawText (juce::String (i + 1), juce::Rectangle<float> (x + 3.0f, 0.0f, 40.0f, (float) getHeight() - 2.0f),
                        juce::Justification::centredLeft, false);
        }

        if (owner.lastPlayBeat >= 0.0)
        {
            const auto x = owner.beatToX (owner.lastPlayBeat);
            juce::Path head;
            head.addTriangle (x - 5.0f, 0.0f, x + 5.0f, 0.0f, x, 7.0f);
            g.setColour (p.isRecording() ? c.danger : c.accent);
            g.fillPath (head);
        }

        g.setColour (c.separator);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        selecting = false;
        downBeat = owner.snapRound (juce::jmax (0.0, owner.xToBeat (e.position.x)));
        setPosition (e.position.x);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! selecting && e.getDistanceFromDragStart() < 4)
            return;

        selecting = true;
        const auto beat = owner.snapRound (juce::jmax (0.0, owner.xToBeat (e.position.x)));
        owner.project().setTimeSelection ({ juce::jmin (downBeat, beat), juce::jmax (downBeat, beat) });
        owner.grid->repaint();
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        owner.project().setTimeSelection ({});
        owner.grid->repaint();
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        owner.grid->mouseWheelMove (e.getEventRelativeTo (owner.grid.get()), wheel);
    }

private:
    Playlist& owner;
    bool selecting = false;
    double downBeat = 0.0;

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
        auto& p = owner.project();
        const bool armed = p.getArmedTrack() != nullptr;

        for (int lane = owner.yToLane ((float) clip.getY()); lane <= owner.yToLane ((float) clip.getBottom()); ++lane)
        {
            const auto y = owner.laneToY (lane);
            auto r = juce::Rectangle<float> (metrics::m, y, (float) getWidth() - metrics::m, (float) laneHeight);

            // The lane recording lands on, while a track is armed.
            if (armed && lane == p.getRecordLane())
            {
                g.setColour (c.danger);
                g.fillEllipse (r.removeFromRight (14.0f).withSizeKeepingCentre (7.0f, 7.0f));
            }

            g.setColour (c.textSecondary);
            g.setFont (fonts::medium (fonts::caption));
            g.drawText ("Track " + juce::String (lane + 1), r, juce::Justification::centredLeft, false);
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

    fullScreenButton.onClick = [this] { if (onFullScreenClicked) onFullScreenClicked(); };
    addAndMakeVisible (fullScreenButton);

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
    return ! project().getPlacements().isEmpty() || ! project().getAudioClips().isEmpty();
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

double Playlist::timeToBeat (te::TimePosition t) const
{
    return project().getEdit().tempoSequence.toBeats (t).inBeats();
}

juce::Rectangle<float> Playlist::clipBounds (const Project::Placement& placement) const
{
    const auto x = beatToX (placement.start);
    const auto w = juce::jmax (4.0f, (float) (placement.length * pixelsPerBeat));
    return { x, laneToY (placement.lane), w, (float) laneHeight };
}

juce::Rectangle<float> Playlist::clipBounds (te::Clip& clip) const
{
    const auto pos = clip.getPosition();
    const auto x = beatToX (timeToBeat (pos.getStart()));
    const auto w = juce::jmax (4.0f, beatToX (timeToBeat (pos.getEnd())) - x);
    return { x, laneToY (Project::getAudioClipLane (clip)), w, (float) laneHeight };
}

void Playlist::pruneSelection()
{
    auto& p = project();

    for (int i = selection.size(); --i >= 0;)
        if (p.getPlacement (selection.getUnchecked (i)).id == 0)
            selection.remove (i);

    for (int i = audioSelection.size(); --i >= 0;)
        if (findSongClip (p, audioSelection.getUnchecked (i)) == nullptr)
            audioSelection.remove (i);
}

juce::Array<te::WaveAudioClip*> Playlist::getSelectedAudioClips() const
{
    juce::Array<te::WaveAudioClip*> result;

    for (auto* c : project().getAudioClips())
        if (isSelected (*c))
            result.add (c);

    std::sort (result.begin(), result.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
    return result;
}

//==============================================================================
void Playlist::selectAll()
{
    clearSelection();

    for (auto& placement : project().getPlacements())
        selection.add (placement.id);

    for (auto* c : project().getAudioClips())
        audioSelection.add (c->itemID);

    for (auto* c : project().getAutomationClips())
        audioSelection.add (c->itemID);

    grid->repaint();
}

void Playlist::deleteSelected()
{
    if (! hasSelection())
        return;

    const auto doomed = selection;
    const auto doomedAudio = audioSelection;
    clearSelection();
    auto& p = project();
    p.beginUndoStep();

    for (auto id : doomed)
        p.removePlacement (id);

    for (auto id : doomedAudio)
        if (auto* c = findSongClip (p, id))
        {
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (c))
                p.removeAudioClip (*wave);
            else
                p.removeAutomationClip (*c);
        }

    grid->repaint();
}

void Playlist::copySelected()
{
    if (! hasSelection())
        return;

    auto& board = clipboard();
    board.clear();

    for (auto& placement : project().getPlacements())
        if (isSelected (placement.id))
            board.push_back ({ placement.pattern, placement.lane, placement.start, placement.length, {} });

    for (auto* c : getSelectedAudioClips())
        board.push_back ({ 0, Project::getAudioClipLane (*c), timeToBeat (c->getPosition().getStart()), 0.0, c->itemID });

    for (auto* c : project().getAutomationClips())
        if (isSelected (*c))
            board.push_back ({ 0, Project::getAudioClipLane (*c), project().getAutomationClipStart (*c), 0.0, {}, c->getTrack()->itemID });

    actions.flash (board.size() == 1 ? "Copied 1 clip." : "Copied " + juce::String ((int) board.size()) + " clips.");
}

void Playlist::cutSelected()
{
    // Audio clips are copied by reference to the clip: keep them until pasted.
    copySelected();

    if (getSelectedAudioClips().isEmpty())
    {
        deleteSelected();
        return;
    }

    actions.flash ("Audio clips are copied, not cut: paste them, then delete the originals.");
}

void Playlist::addClips (const std::vector<ClipData>& data, double offset)
{
    auto& p = project();
    juce::Array<int> added;
    juce::Array<te::EditItemID> addedAudio;
    int missing = 0;

    for (auto& d : data)
    {
        if (d.automationTrack.isValid())
        {
            if (auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (p.getEdit(), d.automationTrack)))
            {
                if (auto* copy = p.addAutomationClip (*track, d.lane, d.start + offset))
                    addedAudio.add (copy->itemID);
            }
            else
            {
                ++missing;
            }

            continue;
        }

        if (d.audio.isValid())
        {
            if (auto* source = findAudioClip (p, d.audio))
            {
                if (auto* copy = p.duplicateAudioClip (*source, d.lane, d.start + offset))
                    addedAudio.add (copy->itemID);
            }
            else
            {
                ++missing;
            }

            continue;
        }

        if (const auto id = p.addPlacement (d.pattern, d.lane, d.start + offset); id != 0)
        {
            if (std::abs (p.getPlacement (id).length - d.length) > 1.0e-9)
                p.setPlacementLength (id, d.length);

            added.add (id);
        }
    }

    selection = added;
    audioSelection = addedAudio;

    if (missing > 0)
        actions.flash (missing == 1 ? "a copied audio or automation clip has been deleted since." : juce::String (missing) + " copied audio or automation clips have been deleted since.");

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
    const bool all = ! hasSelection();

    for (auto& placement : project().getPlacements())
    {
        if (all || isSelected (placement.id))
        {
            data.push_back ({ placement.pattern, placement.lane, placement.start, placement.length, {} });
            start = juce::jmin (start, placement.start);
            end = juce::jmax (end, placement.start + placement.length);
        }
    }

    for (auto* c : project().getAudioClips())
    {
        if (all || isSelected (*c))
        {
            const auto s = timeToBeat (c->getPosition().getStart());
            data.push_back ({ 0, Project::getAudioClipLane (*c), s, 0.0, c->itemID });
            start = juce::jmin (start, s);
            end = juce::jmax (end, timeToBeat (c->getPosition().getEnd()));
        }
    }

    for (auto* c : project().getAutomationClips())
    {
        if (all || isSelected (*c))
        {
            const auto s = project().getAutomationClipStart (*c);
            data.push_back ({ 0, Project::getAudioClipLane (*c), s, 0.0, {}, c->getTrack()->itemID });
            start = juce::jmin (start, s);
            end = juce::jmax (end, s + project().getAutomationLength (*dynamic_cast<te::AudioTrack*> (c->getTrack())));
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
    const bool onlySelected = hasSelection();

    for (auto& placement : p.getPlacements())
        if (! onlySelected || isSelected (placement.id))
            p.movePlacement (placement.id, placement.lane, snapRound (placement.start));

    for (auto* c : p.getAudioClips())
        if (! onlySelected || isSelected (*c))
            p.moveAudioClip (*c, Project::getAudioClipLane (*c), snapRound (timeToBeat (c->getPosition().getStart())));

    for (auto* c : p.getAutomationClips())
        if (! onlySelected || isSelected (*c))
            p.moveAutomationClip (*c, Project::getAudioClipLane (*c), snapRound (p.getAutomationClipStart (*c)));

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
    if (key.isKeyCode (juce::KeyPress::escapeKey))
    {
        // Escape lets go of the selected clips, then of the time selection.
        if (hasSelection())
        {
            clearSelection();
            grid->repaint();
            return true;
        }

        if (! project().getTimeSelection().isEmpty())
        {
            project().setTimeSelection ({});
            repaintAll();
            return true;
        }
    }

    return false;
}

//==============================================================================
void Playlist::reverseSelectedAudio()
{
    const auto clips = getSelectedAudioClips();

    if (clips.isEmpty())
        return;

    auto& p = project();
    p.beginUndoStep();
    const bool reverse = ! clips.getFirst()->getIsReversed();

    for (auto* c : clips)
        p.setAudioClipReversed (*c, reverse);

    grid->repaint();
}

void Playlist::toggleFollowTempoOfSelectedAudio()
{
    const auto clips = getSelectedAudioClips();

    if (clips.isEmpty())
        return;

    auto& p = project();
    p.beginUndoStep();
    const bool follow = ! Project::audioClipFollowsTempo (*clips.getFirst());

    for (auto* c : clips)
        p.setAudioClipFollowsTempo (*c, follow);

    actions.flash (follow ? "The audio follows the project tempo now." : "The audio plays at its own speed now.");
    grid->repaint();
}

void Playlist::sliceSelectedAudio (bool atHits)
{
    const auto clips = getSelectedAudioClips();

    if (clips.isEmpty())
        return;

    auto& p = project();
    p.beginUndoStep();
    const auto step = snapBeats() > 0.0 ? snapBeats() : 1.0;
    juce::Array<te::EditItemID> pieces;
    int cuts = 0;

    for (auto* c : clips)
    {
        const auto points = atHits ? p.findTransients (*c) : p.getGridSlicePoints (*c, step);
        cuts += points.size();

        for (auto* piece : p.sliceAudioClip (*c, points))
            pieces.add (piece->itemID);
    }

    selection.clear();
    audioSelection = pieces;

    if (cuts == 0)
        actions.flash (atHits ? "No hits found to slice at." : "Nothing to slice: the clips are shorter than the grid.");
    else
        actions.flash ("Sliced into " + juce::String (pieces.size()) + " pieces.");

    grid->repaint();
}

void Playlist::sliceSelectedAudioToSampler()
{
    const auto clips = getSelectedAudioClips();

    if (clips.isEmpty())
        return;

    // The first selected clip, at its hits (or on the grid when it has none).
    auto& p = project();
    auto* clip = clips.getFirst();
    auto points = p.findTransients (*clip);

    if (points.isEmpty())
        points = p.getGridSlicePoints (*clip, snapBeats() > 0.0 ? snapBeats() : 1.0);

    p.beginUndoStep();
    juce::String error;

    const auto name = clip->getName();

    if (auto* track = p.sliceAudioClipToSampler (*clip, points, error))
    {
        auto* notes = p.getPatternClip (*track);
        const int slices = notes != nullptr ? notes->getSequence().getNumNotes() : 0;
        actions.flash ("Chopped " + name + " into " + juce::String (slices) + " slices on " + track->getName()
                       + ": play them from C5 up, or move the notes in the piano roll.");
    }
    else
        actions.flash (error);
}

void Playlist::transposeSelectedAudio (float semitones)
{
    const auto clips = getSelectedAudioClips();

    if (clips.isEmpty())
        return;

    auto& p = project();
    p.beginUndoStep();

    for (auto* c : clips)
        p.setAudioClipPitch (*c, c->getPitchChange() + semitones);

    const auto now = clips.getFirst()->getPitchChange();
    actions.flash ("Pitch " + juce::String (now > 0.0f ? "+" : "") + juce::String (now, 0) + " semitones.");
    grid->repaint();
}

void Playlist::changeGainOfSelectedAudio (float db)
{
    const auto clips = getSelectedAudioClips();

    if (clips.isEmpty())
        return;

    auto& p = project();
    p.beginUndoStep();

    for (auto* c : clips)
        p.setAudioClipGainDb (*c, c->getGainDB() + db);

    actions.flash ("Gain " + music::formatDb (clips.getFirst()->getGainDB()) + ".");
    grid->repaint();
}

void Playlist::changeTakeOfSelectedAudio (int delta)
{
    auto& p = project();
    bool any = false;

    for (auto* c : getSelectedAudioClips())
    {
        const auto takes = p.getAudioClipTakeCount (*c);

        if (takes < 2)
            continue;

        if (! any)
            p.beginUndoStep();

        any = true;
        p.setAudioClipTake (*c, (p.getAudioClipTake (*c) + delta + takes) % takes);
    }

    if (! any)
        actions.flash ("The selected audio has no other takes (loop recording makes them).");

    grid->repaint();
}

void Playlist::showAudioClipMenu (te::WaveAudioClip& clip, juce::Point<int> screenPos)
{
    // The commands act on the selection, which is this clip (selected on the click).
    auto& p = project();
    auto& acts = actions;
    juce::PopupMenu m;

    juce::String header = clip.getName();
    header << dot() << music::formatDb (clip.getGainDB());
    if (std::abs (clip.getPitchChange()) > 0.01f)
        header << dot() << (clip.getPitchChange() > 0.0f ? "+" : "") << juce::String (clip.getPitchChange(), 0) << " semitones";
    m.addSectionHeader (header);

    const auto runner = [&acts] (int id) { return [&acts, id] { acts.runCommand (id); }; };
    m.addItem ("Reverse", true, clip.getIsReversed(), runner (commands::reverseAudio));
    m.addItem ("Follow the Project Tempo", true, Project::audioClipFollowsTempo (clip), runner (commands::followTempo));
    m.addSeparator();
    m.addItem ("Pitch Up a Semitone", runner (commands::pitchAudioUp));
    m.addItem ("Pitch Down a Semitone", runner (commands::pitchAudioDown));
    m.addItem ("Gain Up 1 dB", runner (commands::gainAudioUp));
    m.addItem ("Gain Down 1 dB", runner (commands::gainAudioDown));

    if (const auto takes = p.getAudioClipTakeCount (clip); takes > 1)
    {
        juce::PopupMenu takeMenu;
        juce::WeakReference<Project> proj (&p);
        const auto id = clip.itemID;
        const auto current = p.getAudioClipTake (clip);

        for (int i = 0; i < takes; ++i)
            takeMenu.addItem ("Take " + juce::String (i + 1), true, i == current, [proj, id, i]
            {
                if (proj != nullptr)
                    if (auto* c = findAudioClip (*proj, id))
                    {
                        proj->beginUndoStep();
                        proj->setAudioClipTake (*c, i);
                    }
            });

        m.addSeparator();
        m.addSubMenu ("Takes", takeMenu);
    }

    m.addSeparator();
    m.addItem ("Slice on the Grid", runner (commands::sliceAudioOnGrid));
    m.addItem ("Slice at Hits", runner (commands::sliceAudioAtHits));
    m.addItem ("Slice to a Sampler Channel", runner (commands::sliceAudioToSampler));
    m.addSeparator();
    m.addItem ("Delete", runner (commands::deleteNotes));

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (grid.get())
                                               .withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }));
}

int Playlist::findFreeLaneAtPlayPosition() const
{
    auto& p = project();
    const auto beat = juce::jmax (0.0, p.getSongPlayBeat());
    const auto range = juce::Range<double> (beat, beat + p.getBeatsPerBar());

    for (int lane = 0; lane < Project::maxLanes; ++lane)
    {
        bool taken = false;

        for (auto& placement : p.getPlacements())
            taken = taken || (placement.lane == lane && range.intersects ({ placement.start, placement.start + placement.length }));

        for (auto* c : p.getAudioClips())
            taken = taken || (Project::getAudioClipLane (*c) == lane
                               && range.intersects ({ timeToBeat (c->getPosition().getStart()), timeToBeat (c->getPosition().getEnd()) }));

        if (! taken)
            return lane;
    }

    return 0;
}

//==============================================================================
bool Playlist::isInterestedInDragSource (const SourceDetails& d)
{
    return sampleFromDragDescription (d.description) != juce::File();
}

void Playlist::itemDragMove (const SourceDetails& d)    { setDropPosition (d.localPosition.toInt()); }
void Playlist::itemDragExit (const SourceDetails&)      { dropping = false; grid->repaint(); }

void Playlist::itemDropped (const SourceDetails& d)
{
    dropFiles ({ sampleFromDragDescription (d.description) }, d.localPosition.toInt());
}

bool Playlist::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (SampleLibrary::isAudioFile (juce::File (f)))
            return true;

    return false;
}

void Playlist::fileDragMove (const juce::StringArray&, int x, int y)   { setDropPosition ({ x, y }); }
void Playlist::fileDragExit (const juce::StringArray&)                 { dropping = false; grid->repaint(); }

void Playlist::filesDropped (const juce::StringArray& paths, int x, int y)
{
    juce::Array<juce::File> files;

    for (auto& path : paths)
        if (SampleLibrary::isAudioFile (juce::File (path)))
            files.add (juce::File (path));

    dropFiles (files, { x, y });
}

void Playlist::setDropPosition (juce::Point<int> positionInThis)
{
    const auto pos = grid->getLocalPoint (this, positionInThis).toFloat();
    dropping = grid->getLocalBounds().toFloat().contains (pos);
    dropLane = yToLane (pos.y);
    dropBeat = juce::jmax (0.0, snapFloor (xToBeat (pos.x)));
    grid->repaint();
}

void Playlist::dropFiles (const juce::Array<juce::File>& files, juce::Point<int> positionInThis)
{
    setDropPosition (positionInThis);
    dropping = false;
    grid->repaint();
    addFiles (files, dropLane, dropBeat);
}

void Playlist::addFiles (const juce::Array<juce::File>& files, int lane, double beat)
{
    if (files.isEmpty())
        return;

    // One file a lane, from the given lane down.
    auto& p = project();
    p.beginUndoStep();
    clearSelection();
    juce::String error;

    for (int i = 0; i < files.size(); ++i)
    {
        if (auto* clip = p.addAudioClip (files[i], juce::jmin (Project::maxLanes - 1, lane + i), beat, error))
            audioSelection.add (clip->itemID);
        else
            actions.flash (error);
    }

    grabKeyboardFocus();
    repaintAll();
}

void Playlist::importAudio()
{
    auto folder = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    if (! folder.isDirectory())
        folder = juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    chooser = std::make_unique<juce::FileChooser> ("Import Audio", folder, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe = juce::Component::SafePointer<Playlist> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr)
                                  return;

                              juce::Array<juce::File> files;
                              for (auto& r : fc.getResults())
                                  if (r.existsAsFile())
                                      files.add (r);

                              // At the play position (on the grid), on the first lane free there.
                              const auto beat = safe->snapFloor (juce::jmax (0.0, safe->project().getSongPlayBeat()));
                              safe->addFiles (files, safe->findFreeLaneAtPlayPosition(), beat);
                          });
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
    clearSelection();
    grid->clearThumbnails();
    project().removeListener (this);
}

void Playlist::sessionProjectChanged()
{
    project().removeListener (this);
    project().addListener (this);
    clearSelection();
    viewBeat = 0.0;
    viewY = 0;
    repaintAll();
}

void Playlist::projectPlaylistChanged()             { pruneSelection(); grid->pruneThumbnails(); repaintAll(); }
void Playlist::projectPatternsChanged()             { grid->clearPreviews(); repaintAll(); }
void Playlist::projectNotesChanged()                { grid->clearPreviews(); grid->repaint(); }
void Playlist::projectStructureChanged()            { grid->clearPreviews(); grid->repaint(); }
void Playlist::projectTransportSettingsChanged()    { grid->clearPreviews(); repaintAll(); }

void Playlist::openPattern (int pattern)
{
    auto& p = project();
    p.setCurrentPattern (pattern);
    juce::Array<te::AudioTrack*> withNotes;

    for (auto* t : p.getChannels())
        if (auto* clip = p.getPatternClip (*t, pattern))
            if (! clip->getSequence().getNotes().isEmpty())
                withNotes.add (t);

    if (withNotes.size() == 1)
    {
        p.setSelectedChannel (withNotes.getFirst());
        actions.showPianoRoll();
    }
    else
    {
        actions.showChannelRack();
    }
}

void Playlist::openAudioClip (te::WaveAudioClip& clip, juce::Point<int> screenPos)
{
    if (auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack()))
        project().setSelectedAudioTrack (track);   // the inspector shows its effects

    showAudioClipMenu (clip, screenPos);
}

void Playlist::setFullScreenShown (bool isFullScreen)
{
    fullScreenButton.setIcon (isFullScreen ? "minimize-2" : "maximize-2");
    fullScreenButton.setTooltip (isFullScreen ? "Leave full screen (Ctrl+Shift+F5)" : "Full screen playlist (Ctrl+Shift+F5)");
}

void Playlist::updatePlayhead()
{
    auto& p = project();
    const auto beat = p.getSongPlayBeat();
    const bool recording = p.isRecording();

    if (recording != wasRecording)
    {
        wasRecording = recording;
        recordStartBeat = beat;
        laneHeaders->repaint();
        grid->repaint();
    }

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

    // While recording, the band growing on the record lane.
    if (recording)
        grid->repaint (juce::Rectangle<float> (0.0f, laneToY (p.getRecordLane()), (float) grid->getWidth(), (float) laneHeight)
                           .getSmallestIntegerContainer());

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
    g.fillAll (c.panel);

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

    if (! hasItems())
        text = "Click to place " + p.getPatternName (p.getCurrentPattern()) + ", or drop audio files here.";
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
    auto headerRow = headerArea.reduced (metrics::l, 0);
    fullScreenButton.setBounds (headerRow.removeFromRight (28).withSizeKeepingCentre (28, 26));
    headerRow.removeFromRight (metrics::s);
    snapBox.setBounds (headerRow.removeFromRight (100).withSizeKeepingCentre (100, 26));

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
