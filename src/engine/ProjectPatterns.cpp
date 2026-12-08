#include "Project.h"
#include "ProjectIDs.h"

namespace tune
{
//==============================================================================
void Project::initialisePatterns()
{
    patternsState = tuneState.getChildWithName (ids::PATTERNS);

    if (! patternsState.isValid())
    {
        patternsState = juce::ValueTree (ids::PATTERNS);
        tuneState.appendChild (patternsState, nullptr);
    }

    if (patternsState.getNumChildren() == 0)
    {
        // A new project, or one from version 1, which had a single pattern as long as its
        // loop. Its clips are marked tunePattern="1", so they belong to this pattern.
        juce::ValueTree p (ids::PATTERN);
        p.setProperty (ids::id, 1, nullptr);
        p.setProperty (ids::name, "Pattern 1", nullptr);
        p.setProperty (ids::colour, getChannelPalette()[0].toString(), nullptr);
        p.setProperty (ids::bars, juce::jlimit (1, maxPatternBars, (int) tuneState.getProperty (ids::loopBars, defaultPatternBars)), nullptr);
        patternsState.appendChild (p, nullptr);
    }

    tuneState.removeProperty (ids::loopBars, nullptr);

    int highestId = 0;
    for (auto p : patternsState)
        highestId = juce::jmax (highestId, (int) p[ids::id]);

    if ((int) patternsState[ids::nextId] <= highestId)
        patternsState.setProperty (ids::nextId, highestId + 1, nullptr);

    currentPatternId = patternsState[ids::current];
    currentPatternIndex = 0;
    currentPatternId = getCurrentPattern();
}

juce::ValueTree Project::findPattern (int id) const
{
    return patternsState.getChildWithProperty (ids::id, id);
}

juce::Array<int> Project::getPatternIds() const
{
    juce::Array<int> result;

    for (auto p : patternsState)
        result.add (p[ids::id]);

    return result;
}

int Project::getNumPatterns() const
{
    return patternsState.getNumChildren();
}

int Project::getCurrentPattern() const
{
    if (findPattern (currentPatternId).isValid())
        return currentPatternId;

    // It was removed (perhaps by an undo): the one now in its place in the list.
    const auto n = patternsState.getNumChildren();
    return n > 0 ? (int) patternsState.getChild (juce::jlimit (0, n - 1, currentPatternIndex))[ids::id] : 0;
}

void Project::setCurrentPattern (int id)
{
    if (id == getCurrentPattern() || ! findPattern (id).isValid())
        return;

    currentPatternId = id;
    syncTimeline();
    patternsDirty = notesDirty = transportDirty = true;
    triggerAsyncUpdate();
}

void Project::selectAdjacentPattern (int delta)
{
    const auto n = getNumPatterns();

    if (n > 1)
    {
        const auto index = patternsState.indexOf (findPattern (getCurrentPattern()));
        setCurrentPattern (patternsState.getChild (((index + delta) % n + n) % n)[ids::id]);
    }
}

juce::String Project::getPatternName (int id) const
{
    return findPattern (id)[ids::name].toString();
}

void Project::renamePattern (int id, const juce::String& newName)
{
    auto p = findPattern (id);
    const auto trimmed = newName.trim();

    if (p.isValid() && trimmed.isNotEmpty() && trimmed != p[ids::name].toString())
        p.setProperty (ids::name, trimmed, &edit->getUndoManager());
}

juce::Colour Project::getPatternColour (int id) const
{
    const auto text = findPattern (id)[ids::colour].toString();
    return text.isNotEmpty() ? juce::Colour::fromString (text) : getChannelPalette()[0];
}

void Project::setPatternColour (int id, juce::Colour c)
{
    if (auto p = findPattern (id); p.isValid() && c != getPatternColour (id))
        p.setProperty (ids::colour, c.toString(), &edit->getUndoManager());
}

int Project::getPatternBars (int id) const
{
    return juce::jlimit (1, maxPatternBars, (int) findPattern (id).getProperty (ids::bars, defaultPatternBars));
}

void Project::setPatternBars (int id, int bars)
{
    bars = juce::jlimit (1, maxPatternBars, bars);

    if (auto p = findPattern (id); p.isValid() && bars != getPatternBars (id))
        p.setProperty (ids::bars, bars, &edit->getUndoManager());
}

juce::String Project::makeUniquePatternName() const
{
    juce::StringArray names;
    for (auto p : patternsState)
        names.add (p[ids::name].toString());

    for (int n = 1;; ++n)
        if (auto name = "Pattern " + juce::String (n); ! names.contains (name))
            return name;
}

int Project::addPattern()
{
    auto* um = &edit->getUndoManager();
    const int id = patternsState[ids::nextId];
    patternsState.setProperty (ids::nextId, id + 1, um);

    juce::ValueTree p (ids::PATTERN);
    p.setProperty (ids::id, id, nullptr);
    p.setProperty (ids::name, makeUniquePatternName(), nullptr);
    p.setProperty (ids::colour, getChannelPalette()[(id - 1) % getChannelPalette().size()].toString(), nullptr);
    p.setProperty (ids::bars, defaultPatternBars, nullptr);
    patternsState.appendChild (p, um);
    syncAutomationPatternCopies();

    setCurrentPattern (id);
    return id;
}

int Project::clonePattern (int sourceId)
{
    auto source = findPattern (sourceId);

    if (! source.isValid())
        return 0;

    auto* um = &edit->getUndoManager();
    const int id = patternsState[ids::nextId];
    patternsState.setProperty (ids::nextId, id + 1, um);

    juce::StringArray names;
    for (auto p : patternsState)
        names.add (p[ids::name].toString());

    juce::String name;
    for (int n = 2; name.isEmpty() || names.contains (name); ++n)
        name = source[ids::name].toString() + " #" + juce::String (n);

    auto p = source.createCopy();
    p.setProperty (ids::id, id, nullptr);
    p.setProperty (ids::name, name, nullptr);
    patternsState.addChild (p, patternsState.indexOf (source) + 1, um);

    for (auto* track : getChannels())
        if (auto* from = getPatternClip (*track, sourceId))
            if (auto* to = getOrCreatePatternClip (*track, id))
                to->getSequence().copyFrom (from->getSequence(), um);

    syncAutomationPatternCopies();
    setCurrentPattern (id);
    return id;
}

void Project::deletePattern (int id)
{
    auto p = findPattern (id);

    if (! p.isValid() || ! canDeletePattern())
        return;

    auto* um = &edit->getUndoManager();

    for (int i = playlistState.getNumChildren(); --i >= 0;)
        if (auto placement = playlistState.getChild (i); (int) placement[ids::pattern] == id)
            removePlacement (placement[ids::id]);

    for (auto* track : getChannels())
        if (auto* clip = getPatternClip (*track, id))
        {
            auto state = clip->state;
            state.getParent().removeChild (state, um);
        }

    // Like FL, the next pattern down the list becomes current (or the one above, at the end).
    const auto index = patternsState.indexOf (p);

    if (id == getCurrentPattern())
    {
        const auto next = index + 1 < patternsState.getNumChildren() ? index + 1 : index - 1;
        currentPatternId = patternsState.getChild (next)[ids::id];
        currentPatternIndex = juce::jmin (index, patternsState.getNumChildren() - 2);
    }

    patternsState.removeChild (p, um);
    syncAutomationPatternCopies();
}

//==============================================================================
int Project::getPatternStartBar (int id) const
{
    // The song (the playlist) comes first; pattern slots follow it.
    int bar = getPatternAreaStartBar();

    for (auto p : patternsState)
    {
        if ((int) p[ids::id] == id)
            break;

        bar += getPatternBars (p[ids::id]);
    }

    return bar;
}

te::TimeRange Project::getPatternTimeRange (int id) const
{
    const auto startBar = getPatternStartBar (id);
    auto& tempo = edit->tempoSequence;
    return { tempo.toTime (te::tempo::BarsAndBeats { startBar, {} }),
             tempo.toTime (te::tempo::BarsAndBeats { startBar + getPatternBars (id), {} }) };
}

static void setIfDifferent (juce::ValueTree& v, const juce::Identifier& property, double value)
{
    if (std::abs ((double) v.getProperty (property) - value) > 1.0e-9)
        v.setProperty (property, value, nullptr);
}

void Project::syncTimeline()
{
    if (! patternsState.isValid())
        return;

    // Derived positions: never undoable, and not an edit in their own right.
    const juce::ScopedValueSetter<bool> svs (ignoreTreeChanges, true);

    currentPatternId = getCurrentPattern();
    currentPatternIndex = juce::jmax (0, patternsState.indexOf (findPattern (currentPatternId)));

    std::unordered_map<int, te::TimeRange> slots;
    {
        auto& tempo = edit->tempoSequence;
        int bar = getPatternAreaStartBar();

        for (auto p : patternsState)
        {
            const int id = p[ids::id];
            const auto start = tempo.toTime (te::tempo::BarsAndBeats { bar, {} });
            bar += getPatternBars (id);
            slots[id] = { start, tempo.toTime (te::tempo::BarsAndBeats { bar, {} }) };
        }
    }

    // Work on the trees, not Tracktion's objects: during an undo, Tracktion may not have
    // caught up with a track or clip that has just come back.
    for (auto track : edit->state)
    {
        if (! track.hasType (te::IDs::TRACK))
            continue;

        for (auto clip : track)
        {
            if (! clip.hasType (te::IDs::MIDICLIP))
                continue;

            if (clip.hasProperty (ids::tuneAutoClip) || clip.hasProperty (ids::tuneAutoPattern))
            {
                // Automation: a song clip at its start, as long as the curve; a pattern copy at
                // its pattern's slot, cut to the pattern.
                auto& tempo = edit->tempoSequence;
                const auto curveLength = te::BeatDuration::fromBeats (juce::jmax (0.0625, (double) track.getProperty (ids::tuneAutoLength, getBeatsPerBar())));
                te::TimeRange range;

                if (clip.hasProperty (ids::tuneAutoClip))
                {
                    const auto start = te::BeatPosition::fromBeats (juce::jmax (0.0, (double) clip[ids::tuneAutoStart]));
                    range = { tempo.toTime (start), tempo.toTime (start + curveLength) };
                }
                else if (auto slot = slots.find ((int) clip[ids::tuneAutoPattern]); slot != slots.end())
                {
                    const auto end = tempo.toTime (tempo.toBeats (slot->second.getStart()) + curveLength);
                    range = { slot->second.getStart(), juce::jmin (end, slot->second.getEnd()) };
                }
                else
                {
                    continue;
                }

                setIfDifferent (clip, te::IDs::start, range.getStart().inSeconds());
                setIfDifferent (clip, te::IDs::length, range.getLength().inSeconds());
                setIfDifferent (clip, te::IDs::offset, 0.0);
                continue;
            }

            if (clip.hasProperty (ids::tunePlacement))
            {
                // A placement's copy: at the placement, repeating its pattern.
                if (auto placement = findPlacement (clip[ids::tunePlacement]); placement.isValid())
                {
                    auto& tempo = edit->tempoSequence;
                    const auto start = te::BeatPosition::fromBeats ((double) placement[ids::start]);
                    const auto startTime = tempo.toTime (start);
                    const auto endTime = tempo.toTime (start + te::BeatDuration::fromBeats (getPlacementLength (placement)));
                    setIfDifferent (clip, te::IDs::start, startTime.inSeconds());
                    setIfDifferent (clip, te::IDs::length, (endTime - startTime).inSeconds());
                    setIfDifferent (clip, te::IDs::offset, 0.0);
                    setIfDifferent (clip, te::IDs::loopStartBeats, 0.0);
                    setIfDifferent (clip, te::IDs::loopLengthBeats, getBeatsPerBar() * getPatternBars (placement[ids::pattern]));
                }

                continue;
            }

            if (! clip.hasProperty (ids::tunePattern))
                continue;

            if (auto slot = slots.find ((int) clip[ids::tunePattern]); slot != slots.end())
            {
                setIfDifferent (clip, te::IDs::start, slot->second.getStart().inSeconds());
                setIfDifferent (clip, te::IDs::length, slot->second.getLength().inSeconds());
                setIfDifferent (clip, te::IDs::offset, 0.0);
            }
        }
    }

    // The loop is the current pattern, or the song (its time selection when there is one, as in
    // FL; Tracktion also punches in and out at the loop's ends); the playhead keeps its place in it.
    auto& transport = edit->getTransport();
    auto newRange = playMode == PlayMode::song ? getSongTimeRange() : slots[currentPatternId];

    if (const auto selection = getTimeSelection(); playMode == PlayMode::song && ! selection.isEmpty())
        newRange = { edit->tempoSequence.toTime (te::BeatPosition::fromBeats (selection.getStart())),
                     edit->tempoSequence.toTime (te::BeatPosition::fromBeats (selection.getEnd())) };
    const auto oldRange = transport.getLoopRange();

    if (std::abs ((oldRange.getStart() - newRange.getStart()).inSeconds()) > 1.0e-9
         || std::abs ((oldRange.getEnd() - newRange.getEnd()).inSeconds()) > 1.0e-9)
    {
        const auto pos = transport.getPosition();
        auto newPos = newRange.getStart();

        if (pos >= oldRange.getStart() && pos < oldRange.getEnd() && newRange.getLength().inSeconds() > 0.0)
            newPos = newPos + te::TimeDuration::fromSeconds (std::fmod ((pos - oldRange.getStart()).inSeconds(),
                                                                        newRange.getLength().inSeconds()));

        transport.setLoopRange (newRange);
        transport.setPosition (newPos);
    }
}

//==============================================================================
int Project::getStepsPerBar() const
{
    return juce::jmax (1, getTimeSigNumerator() * 16 / getTimeSigDenominator());
}

int Project::getStepsPerBeat() const
{
    return juce::jmax (1, 16 / getTimeSigDenominator());
}

double Project::getBeatsPerBar() const
{
    return (edit->tempoSequence.toBeats (te::tempo::BarsAndBeats { 1, {} }) - te::BeatPosition()).inBeats();
}

te::BeatDuration Project::getStepLength() const
{
    return te::BeatDuration::fromBeats (getBeatsPerBar() / getStepsPerBar());
}

te::MidiClip* Project::getPatternClip (te::AudioTrack& track, int patternId) const
{
    for (auto* clip : track.getClips())
        if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
            if (midi->state.hasProperty (ids::tunePattern) && (int) midi->state[ids::tunePattern] == patternId)
                return midi;

    return nullptr;
}

te::MidiClip* Project::getOrCreatePatternClip (te::AudioTrack& track, int patternId)
{
    if (auto* existing = getPatternClip (track, patternId))
        return existing;

    if (! findPattern (patternId).isValid())
        return nullptr;

    auto clip = track.insertMIDIClip (getPatternName (patternId), getPatternTimeRange (patternId), nullptr);

    if (clip == nullptr)
        return nullptr;

    clip->state.setProperty (ids::tunePattern, patternId, &edit->getUndoManager());
    return clip.get();
}

static bool startsOnStep (const te::MidiNote& n, te::BeatPosition stepStart)
{
    return std::abs ((n.getStartBeat() - stepStart).inBeats()) < 1.0e-4;
}

bool Project::isStepOn (te::AudioTrack& track, int step) const
{
    auto* clip = getPatternClip (track);

    if (clip == nullptr)
        return false;

    const auto start = te::BeatPosition::fromBeats (step * getStepLength().inBeats());

    for (auto* n : clip->getSequence().getNotes())
        if (startsOnStep (*n, start))
            return true;

    return false;
}

void Project::setStep (te::AudioTrack& track, int step, bool on)
{
    if (! juce::isPositiveAndBelow (step, getPatternSteps()) || on == isStepOn (track, step))
        return;

    auto* um = &edit->getUndoManager();
    const auto start = te::BeatPosition::fromBeats (step * getStepLength().inBeats());

    if (on)
    {
        if (auto* clip = getOrCreatePatternClip (track, getCurrentPattern()))
            clip->getSequence().addNote (defaultStepNote, start, getStepLength(), defaultStepVelocity, 0, um);

        propagatePatternNotes (track, getCurrentPattern());
        return;
    }

    if (auto* clip = getPatternClip (track))
    {
        auto& sequence = clip->getSequence();
        const auto notes = sequence.getNotes(); // a copy: removing changes the list

        for (auto* n : notes)
            if (startsOnStep (*n, start))
                sequence.removeNote (*n, um);

        propagatePatternNotes (track, getCurrentPattern());
    }
}

void Project::fillSteps (te::AudioTrack& track, int every)
{
    const auto id = getCurrentPattern();
    auto* clip = every > 0 ? getOrCreatePatternClip (track, id) : getPatternClip (track);

    if (clip == nullptr)
        return;

    auto* um = &edit->getUndoManager();
    auto& sequence = clip->getSequence();
    sequence.removeAllNotes (um);

    if (every > 0)
        for (int step = 0; step < getPatternSteps(); step += every)
            sequence.addNote (defaultStepNote, te::BeatPosition::fromBeats (step * getStepLength().inBeats()),
                              getStepLength(), defaultStepVelocity, 0, um);

    propagatePatternNotes (track, id);
}

void Project::editPatternNotes (te::AudioTrack& track, const std::function<void (te::MidiList&, juce::UndoManager&)>& fn)
{
    const auto id = getCurrentPattern();
    auto* clip = getOrCreatePatternClip (track, id);

    if (clip == nullptr)
        return;

    auto& sequence = clip->getSequence();
    fn (sequence, edit->getUndoManager());
    propagatePatternNotes (track, id);

    double end = 0.0;
    for (auto* n : sequence.getNotes())
        end = juce::jmax (end, n->getEndBeat().inBeats());

    const auto barsNeeded = (int) std::ceil (end / getBeatsPerBar() - 1.0e-6);

    if (barsNeeded > getPatternBars (id))
        setPatternBars (id, barsNeeded);
}

double Project::getPatternPlayBeat() const
{
    if (! isPlaying())
        return -1.0;

    auto& tempo = edit->tempoSequence;

    if (playMode == PlayMode::song)
    {
        // Where the song is in the current pattern, if a placement of it is playing.
        const auto songBeat = tempo.toBeats (edit->getTransport().getPosition()).inBeats();
        const auto patternBeats = getPatternLengthBeats();

        for (auto p : playlistState)
        {
            if ((int) p[ids::pattern] != currentPatternId)
                continue;

            const auto offset = songBeat - (double) p[ids::start];

            if (offset >= 0.0 && offset < getPlacementLength (p))
                return std::fmod (offset, patternBeats);
        }

        return -1.0;
    }

    const auto start = tempo.toBeats (getPatternTimeRange (getCurrentPattern()).getStart());
    const auto beat = (tempo.toBeats (edit->getTransport().getPosition()) - start).inBeats();
    return juce::jlimit (0.0, getPatternLengthBeats(), beat);
}

int Project::getPlayingStep() const
{
    const auto beat = getPatternPlayBeat();

    if (beat < 0.0)
        return -1;

    const auto step = (int) std::floor (beat / getStepLength().inBeats() + 1.0e-6);
    return juce::isPositiveAndBelow (step, getPatternSteps()) ? step : -1;
}

} // namespace tune
