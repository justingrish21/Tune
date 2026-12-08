#include "Project.h"
#include "ProjectIDs.h"
#include "Music.h"

namespace tune
{
//==============================================================================
void Project::initialisePlaylist()
{
    playlistState = tuneState.getChildWithName (ids::PLAYLIST);

    if (! playlistState.isValid())
    {
        playlistState = juce::ValueTree (ids::PLAYLIST);
        tuneState.appendChild (playlistState, nullptr);
    }

    // Placements of patterns that no longer exist would play nothing; drop them.
    for (int i = playlistState.getNumChildren(); --i >= 0;)
        if (! findPattern (playlistState.getChild (i)[ids::pattern]).isValid())
            playlistState.removeChild (i, nullptr);

    int highestId = 0;
    for (auto p : playlistState)
        highestId = juce::jmax (highestId, (int) p[ids::id]);

    if ((int) playlistState[ids::nextId] <= highestId)
        playlistState.setProperty (ids::nextId, highestId + 1, nullptr);

    playMode = playlistState[ids::playMode].toString() == "song" ? PlayMode::song : PlayMode::pattern;
}

juce::ValueTree Project::findPlacement (int id) const
{
    return playlistState.getChildWithProperty (ids::id, id);
}

double Project::getPlacementLength (const juce::ValueTree& p) const
{
    if (p.hasProperty (ids::length))
        return juce::jmax (getStepLength().inBeats(), (double) p[ids::length]);

    return getBeatsPerBar() * getPatternBars (p[ids::pattern]);
}

juce::Array<Project::Placement> Project::getPlacements() const
{
    juce::Array<Placement> result;

    for (auto p : playlistState)
        result.add ({ p[ids::id], p[ids::pattern], p[ids::lane], p[ids::start], getPlacementLength (p) });

    return result;
}

Project::Placement Project::getPlacement (int id) const
{
    if (auto p = findPlacement (id); p.isValid())
        return { id, p[ids::pattern], p[ids::lane], p[ids::start], getPlacementLength (p) };

    return {};
}

//==============================================================================
void Project::setPlayMode (PlayMode newMode)
{
    if (newMode == playMode)
        return;

    playMode = newMode;
    auto& transport = edit->getTransport();
    transport.looping = playMode == PlayMode::pattern || isLoopEnabled();
    syncTimeline();
    transport.setPosition (playMode == PlayMode::song ? edit->tempoSequence.toTime (te::BeatPosition::fromBeats (songStartBeat))
                                                      : getPlayRange().getStart());

    if (playMode == PlayMode::song && isPlaying())
        songEndWatcher.startTimerHz (60);

    playlistDirty = transportDirty = notesDirty = true;
    triggerAsyncUpdate();
}

int Project::addPlacement (int patternId, int lane, double startBeats)
{
    if (! findPattern (patternId).isValid())
        return 0;

    auto* um = &edit->getUndoManager();
    const int id = juce::jmax (1, (int) playlistState[ids::nextId]);
    playlistState.setProperty (ids::nextId, id + 1, um);

    juce::ValueTree p (ids::PLACEMENT);
    p.setProperty (ids::id, id, nullptr);
    p.setProperty (ids::pattern, patternId, nullptr);
    p.setProperty (ids::lane, juce::jlimit (0, maxLanes - 1, lane), nullptr);
    p.setProperty (ids::start, juce::jmax (0.0, startBeats), nullptr);
    playlistState.appendChild (p, um);

    for (auto* track : getChannels())
        if (getPatternClip (*track, patternId) != nullptr)
            fillPlacement (*track, p);

    return id;
}

void Project::movePlacement (int id, int lane, double startBeats)
{
    auto p = findPlacement (id);

    if (! p.isValid())
        return;

    auto* um = &edit->getUndoManager();
    lane = juce::jlimit (0, maxLanes - 1, lane);
    startBeats = juce::jmax (0.0, startBeats);

    if ((int) p[ids::lane] != lane)
        p.setProperty (ids::lane, lane, um);

    if (std::abs ((double) p[ids::start] - startBeats) > 1.0e-9)
        p.setProperty (ids::start, startBeats, um);
}

void Project::setPlacementLength (int id, double lengthBeats)
{
    auto p = findPlacement (id);
    lengthBeats = juce::jmax (getStepLength().inBeats(), lengthBeats);

    if (p.isValid() && std::abs (getPlacementLength (p) - lengthBeats) > 1.0e-9)
        p.setProperty (ids::length, lengthBeats, &edit->getUndoManager());
}

void Project::removePlacement (int id)
{
    auto p = findPlacement (id);

    if (! p.isValid())
        return;

    removePlacementClips (id);
    playlistState.removeChild (p, &edit->getUndoManager());
}

//==============================================================================
te::MidiClip* Project::findPlacementClip (te::AudioTrack& track, int placementId) const
{
    for (auto* clip : track.getClips())
        if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
            if (midi->state.hasProperty (ids::tunePlacement) && (int) midi->state[ids::tunePlacement] == placementId)
                return midi;

    return nullptr;
}

void Project::fillPlacement (te::AudioTrack& track, const juce::ValueTree& placement)
{
    const int patternId = placement[ids::pattern];
    auto* source = getPatternClip (track, patternId);

    if (source == nullptr)
        return;

    auto* um = &edit->getUndoManager();
    auto* copy = findPlacementClip (track, placement[ids::id]);

    if (copy == nullptr)
    {
        // Placed roughly here; syncTimeline puts it exactly in place and sets its loop.
        auto& tempo = edit->tempoSequence;
        const auto start = te::BeatPosition::fromBeats ((double) placement[ids::start]);
        const auto end = start + te::BeatDuration::fromBeats (getPlacementLength (placement));
        auto clip = track.insertMIDIClip (getPatternName (patternId), { tempo.toTime (start), tempo.toTime (end) }, nullptr);

        if (clip == nullptr)
            return;

        clip->state.setProperty (ids::tunePlacement, (int) placement[ids::id], um);
        copy = clip.get();
    }

    copy->getSequence().copyFrom (source->getSequence(), um);
}

void Project::propagatePatternNotes (te::AudioTrack& track, int patternId)
{
    auto* source = getPatternClip (track, patternId);

    if (source == nullptr)
        return;

    auto* um = &edit->getUndoManager();
    const auto from = source->getSequence().state;

    for (auto placement : playlistState)
    {
        if ((int) placement[ids::pattern] != patternId)
            continue;

        auto* copy = findPlacementClip (track, placement[ids::id]);

        if (copy == nullptr)
        {
            fillPlacement (track, placement);
            continue;
        }

        // Same events in the same order (a note dragged or resized): copy only the changed
        // properties, so a drag stays one small undo step. Anything else: copy it all.
        auto to = copy->getSequence().state;
        bool sameShape = from.getNumChildren() == to.getNumChildren();

        for (int i = 0; sameShape && i < from.getNumChildren(); ++i)
            sameShape = from.getChild (i).getType() == to.getChild (i).getType();

        if (! sameShape)
        {
            copy->getSequence().copyFrom (source->getSequence(), um);
            continue;
        }

        for (int i = 0; i < from.getNumChildren(); ++i)
        {
            const auto f = from.getChild (i);
            auto t = to.getChild (i);

            for (int j = 0; j < f.getNumProperties(); ++j)
                if (const auto name = f.getPropertyName (j); t[name] != f[name])
                    t.setProperty (name, f[name], um);
        }
    }
}

void Project::removePlacementClips (int placementId)
{
    auto* um = &edit->getUndoManager();

    for (auto* track : getChannels())
        if (auto* clip = findPlacementClip (*track, placementId))
        {
            auto state = clip->state;
            state.getParent().removeChild (state, um);
        }
}

//==============================================================================
double Project::getSongLengthBeats() const
{
    double end = 0.0;

    for (auto p : playlistState)
        end = juce::jmax (end, (double) p[ids::start] + getPlacementLength (p));

    for (auto* clip : getAudioClips())
        end = juce::jmax (end, edit->tempoSequence.toBeats (clip->getPosition().getEnd()).inBeats());

    for (auto* track : getAutomationTracks())
        for (auto* clip : track->getClips())
            if (isAutomationClip (*clip))
                end = juce::jmax (end, getAutomationClipStart (*clip) + getAutomationLength (*track));

    return end;
}

static int barsToHold (double beats, double beatsPerBar)
{
    return juce::jmax (1, (int) std::ceil (beats / beatsPerBar - 1.0e-6));
}

te::TimeRange Project::getSongTimeRange() const
{
    // The song ends at the end of the bar its last placement ends in, like FL's.
    const auto bars = barsToHold (getSongLengthBeats(), getBeatsPerBar());
    return { te::TimePosition(), edit->tempoSequence.toTime (te::tempo::BarsAndBeats { bars, {} }) };
}

int Project::getPatternAreaStartBar() const
{
    // Pattern slots come after the song, with a bar's gap so a song that stops at its end
    // doesn't sound the first pattern while the transport stops. This must depend only on
    // undoable state: Tracktion re-sorts moved clips through the undo manager, so moving
    // clips for anything else (like the play mode) would leave a stray undo step.
    // An empty song (no placements, audio or automation clips) has the first slot at 0.
    const auto songBeats = getSongLengthBeats();

    if (songBeats <= 0.0)
        return 0;

    return barsToHold (songBeats, getBeatsPerBar()) + 1;
}

te::TimeRange Project::getPlayRange() const
{
    return playMode == PlayMode::song ? getSongTimeRange() : getPatternTimeRange (getCurrentPattern());
}

double Project::getSongPlayBeat() const
{
    if (playMode != PlayMode::song)
        return -1.0;

    return juce::jmax (0.0, edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats());
}

void Project::setSongPosition (double beats)
{
    auto& tempo = edit->tempoSequence;
    const auto songEnd = tempo.toBeats (getSongTimeRange().getEnd()).inBeats();
    songStartBeat = juce::jlimit (0.0, songEnd, beats);

    if (playMode != PlayMode::song)
        setPlayMode (PlayMode::song); // moves the play position to songStartBeat
    else
        edit->getTransport().setPosition (tempo.toTime (te::BeatPosition::fromBeats (songStartBeat)));

    transportDirty = true;
    triggerAsyncUpdate();
}

void Project::SongEndWatcher::timerCallback()
{
    auto& p = project;
    auto& transport = p.edit->getTransport();

    if (! transport.isPlaying() || p.playMode != PlayMode::song)
    {
        stopTimer();
        return;
    }

    if (! transport.looping && transport.getPosition() >= p.getSongTimeRange().getEnd())
        p.stop();
}

//==============================================================================
juce::Array<te::Clip*> Project::getSongClips() const
{
    juce::Array<te::Clip*> result;

    for (auto* track : getChannels())
        for (auto* clip : track->getClips())
            if (clip->state.hasProperty (ids::tunePlacement) && findPlacement (clip->state[ids::tunePlacement]).isValid())
                result.add (clip);

    for (auto* clip : getAudioClips())
        result.add (clip);

    for (auto* clip : getAutomationClips())
        result.add (clip);

    return result;
}

juce::Array<te::Clip*> Project::getPatternClips (int patternId) const
{
    juce::Array<te::Clip*> result;

    for (auto* track : getChannels())
        if (auto* clip = getPatternClip (*track, patternId))
            result.add (clip);

    for (auto* track : getAutomationTracks())
        for (auto* clip : track->getClips())
            if ((int) clip->state.getProperty (ids::tuneAutoPattern, 0) == patternId)
                result.add (clip);

    return result;
}

} // namespace tune

namespace tune
{
//==============================================================================
std::shared_ptr<te::EditRenderer::Handle> Project::exportAudio (const ExportOptions& options,
                                                               std::function<void (const juce::String&)> onFinished,
                                                               juce::String& error)
{
    const auto clips = options.wholeSong ? getSongClips() : getPatternClips (getCurrentPattern());

    if (clips.isEmpty())
    {
        error = options.wholeSong ? "The song is empty. Place patterns with notes in the playlist first."
                                  : "This pattern has no notes to export.";
        return {};
    }

    if (! options.file.getParentDirectory().createDirectory()
         || (options.file.existsAsFile() && ! options.file.hasWriteAccess()))
    {
        error = "Can't write to " + options.file.getFullPathName() + ".";
        return {};
    }

    // Tracktion's writer opens the file without truncating it, so exporting over an older,
    // longer file would leave its tail (or all of it) in place.
    if (options.file.existsAsFile() && ! options.file.deleteFile())
    {
        error = "Can't replace " + options.file.getFullPathName() + ".";
        return {};
    }

    stop();

    // Lives as long as the program: the render thread uses it after this returns.
    static juce::WavAudioFormat wav;

    te::Renderer::Parameters params (*edit);
    params.destFile = options.file;
    params.audioFormat = &wav;
    params.bitDepth = options.bitDepth == 16 || options.bitDepth == 32 ? options.bitDepth : 24;
    params.sampleRateForAudio = options.sampleRate;
    params.blockSizeForAudio = 512;
    params.time = options.wholeSong ? getSongTimeRange() : getPatternTimeRange (getCurrentPattern());
    params.endAllowance = te::TimeDuration::fromSeconds (2.0);
    params.allowedClips = clips;
    params.useMasterPlugins = options.stemTracks.isEmpty();

    if (! options.stemTracks.isEmpty())
        params.tracksToDo = te::toBitSet (options.stemTracks);
    params.canRenderInMono = false;
    params.ditheringEnabled = params.bitDepth == 16;

    // The callback comes from the render thread; hand the result to the message thread.
    return te::EditRenderer::render (params, [onFinished] (tl::expected<juce::File, std::string> result)
    {
        const auto message = result.has_value() ? juce::String() : juce::String (result.error());
        juce::MessageManager::callAsync ([onFinished, message] { onFinished (message); });
    });
}

juce::Array<Project::Stem> Project::getStems (bool wholeSong) const
{
    // Only tracks with something to play in the range: Tracktion fails a render that has
    // no clips at all, and an empty stem is no use anyway.
    juce::Array<te::Track*> playing;

    for (auto* clip : wholeSong ? getSongClips() : getPatternClips (getCurrentPattern()))
        if (auto* track = clip->getTrack())
            if (auto* midi = dynamic_cast<te::MidiClip*> (clip); midi == nullptr || ! midi->getSequence().isEmpty())
                playing.addIfNotAlreadyThere (track);

    juce::Array<Stem> stems;

    for (auto* insert : getInserts())
    {
        const auto routed = getChannelsRoutedTo (*insert);

        if (std::any_of (routed.begin(), routed.end(), [&] (auto* t) { return playing.contains (t); }))
        {
            Stem s { insert->getName(), {} };
            s.tracks.add (insert);
            stems.add (s);
        }
    }

    Stem master { "Master", {} };
    auto sources = getChannels();
    sources.addArray (getAudioTracks());

    for (auto* t : sources)
        if (getChannelInsert (*t) == nullptr && playing.contains (t))
            master.tracks.add (t);

    if (! master.tracks.isEmpty())
        stems.add (master);

    return stems;
}

juce::String Project::getExportBaseName() const
{
    auto name = getName() + " - " + music::formatBpm (getBpm()) + " BPM";

    if (const auto key = getKey(); key.isNotEmpty())
        name << " - " << key;

    return name;
}

} // namespace tune
