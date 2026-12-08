#include "Project.h"
#include "ProjectIDs.h"
#include "SamplerPlugin.h"
#include "TuneEngine.h"

namespace tune
{
//==============================================================================
bool Project::isAudioTrack (const te::Track& t)
{
    return t.state.getProperty (ids::tuneAudio, false);
}

juce::Array<te::AudioTrack*> Project::getAudioTracks() const
{
    juce::Array<te::AudioTrack*> result;

    for (auto* t : te::getAudioTracks (*edit))
        if (isAudioTrack (*t))
            result.add (t);

    return result;
}

te::AudioTrack* Project::addAudioTrack (const juce::String& name, juce::String& error)
{
    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);

    if (track == nullptr)
    {
        error = "This project can't hold any more tracks.";
        return nullptr;
    }

    auto* um = &edit->getUndoManager();
    track->state.setProperty (ids::tuneAudio, true, um);
    track->setName (name.isNotEmpty() ? name : juce::String ("Audio"));

    const auto palette = getChannelPalette();
    track->setColour (palette[getAudioTracks().size() % palette.size()]);
    structureDirty = playlistDirty = true;
    triggerAsyncUpdate();
    return track.get();
}

juce::Array<te::WaveAudioClip*> Project::getAudioClips() const
{
    juce::Array<te::WaveAudioClip*> result;

    for (auto* track : getAudioTracks())
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                result.add (wave);

    return result;
}

int Project::getAudioClipLane (const te::Clip& clip)
{
    return juce::jlimit (0, maxLanes - 1, (int) clip.state.getProperty (ids::tuneLane, 0));
}

//==============================================================================
// Tracktion would render a stretched (or pitched) clip to a proxy file first, and its proxy
// renderer leaves the stretcher's latency in: the audio came out about 0.1 s late. Stretching
// in real time primes the stretcher and lines the audio up. Part of the clip's state, so
// slices, copies and saved projects keep it.
static void useRealTimeStretch (te::WaveAudioClip& clip)
{
    clip.setUsesProxy (false);
}

//==============================================================================
static te::TimePosition beatsToTime (te::Edit& edit, double beats)
{
    return edit.tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, beats)));
}

te::WaveAudioClip* Project::addAudioClip (const juce::File& audioFile, int lane, double startBeats,
                                          juce::String& error, te::AudioTrack* onto)
{
    te::AudioFile audio (edit->engine, audioFile);

    if (! audio.isValid() || audio.getLength() <= 0.0)
    {
        error = audioFile.getFileName() + " isn't an audio audioFile Tune can read.";
        return nullptr;
    }

    auto* track = onto;

    if (track == nullptr)
        track = addAudioTrack (audioFile.getFileNameWithoutExtension(), error);

    if (track == nullptr)
        return nullptr;

    const auto start = beatsToTime (*edit, startBeats);
    const te::TimeRange range (start, te::TimeDuration::fromSeconds (audio.getLength()));
    auto clip = track->insertWaveClip (audioFile.getFileNameWithoutExtension(), audioFile, { range, te::TimeDuration() }, false);

    if (clip == nullptr)
    {
        error = "Couldn't add " + audioFile.getFileName() + ".";
        return nullptr;
    }

    clip->state.setProperty (ids::tuneLane, juce::jlimit (0, maxLanes - 1, lane), &edit->getUndoManager());
    useRealTimeStretch (*clip);

    // Loops with tempo metadata play at the project's tempo, like the sample browser's preview.
    if (audio.getInfo().loopInfo.isLoopable())   // the file's own metadata (the clip's loop info guesses a tempo)
        setAudioClipFollowsTempo (*clip, true);

    playlistDirty = true;
    triggerAsyncUpdate();
    return clip.get();
}

void Project::moveAudioClip (te::WaveAudioClip& clip, int lane, double startBeats)
{
    lane = juce::jlimit (0, maxLanes - 1, lane);

    if (getAudioClipLane (clip) != lane)
        clip.state.setProperty (ids::tuneLane, lane, &edit->getUndoManager());

    clip.setStart (beatsToTime (*edit, startBeats), false, true);
    playlistDirty = true;
    triggerAsyncUpdate();
}

void Project::trimAudioClip (te::WaveAudioClip& clip, double startBeats, double endBeats)
{
    // The audio stays put in time: only the stretch heard changes, within the file's length.
    const auto pos = clip.getPosition();
    const auto audioStart = pos.getStart() - pos.getOffset();
    const auto audioEnd = audioStart + clip.getMaximumLength();
    const auto minLength = te::TimeDuration::fromSeconds (0.01);

    auto newStart = juce::jlimit (audioStart, pos.getEnd() - minLength, beatsToTime (*edit, startBeats));
    auto newEnd = juce::jlimit (newStart + minLength, audioEnd, beatsToTime (*edit, endBeats));

    if (newStart != pos.getStart())
        clip.setStart (newStart, true, false);

    if (newEnd != clip.getPosition().getEnd())
        clip.setEnd (newEnd, true);

    // Fades never run past the clip.
    setAudioClipFades (clip, edit->tempoSequence.toBeats (pos.getStart() + clip.getFadeIn()).inBeats()
                                 - edit->tempoSequence.toBeats (pos.getStart()).inBeats(),
                       edit->tempoSequence.toBeats (pos.getEnd()).inBeats()
                                 - edit->tempoSequence.toBeats (pos.getEnd() - clip.getFadeOut()).inBeats());
    playlistDirty = true;
    triggerAsyncUpdate();
}

void Project::removeAudioClip (te::WaveAudioClip& clip)
{
    clip.removeFromParent();
    playlistDirty = true;
    triggerAsyncUpdate();
}

te::WaveAudioClip* Project::duplicateAudioClip (te::WaveAudioClip& clip, int lane, double startBeats)
{
    auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack());

    if (track == nullptr)
        return nullptr;

    auto copy = clip.state.createCopy();
    te::EditItemID::remapIDs (copy, nullptr, *edit);

    auto* added = dynamic_cast<te::WaveAudioClip*> (track->insertClipWithState (copy));

    if (added != nullptr)
        moveAudioClip (*added, lane, startBeats);

    return added;
}

//==============================================================================
void Project::setAudioClipGainDb (te::WaveAudioClip& clip, float db)
{
    clip.setGainDB (juce::jlimit (-60.0f, 24.0f, db));
}

void Project::setAudioClipFades (te::WaveAudioClip& clip, double fadeInBeats, double fadeOutBeats)
{
    const auto pos = clip.getPosition();
    const auto startBeat = edit->tempoSequence.toBeats (pos.getStart()).inBeats();
    const auto endBeat = edit->tempoSequence.toBeats (pos.getEnd()).inBeats();
    const auto lengthBeats = endBeat - startBeat;

    fadeInBeats = juce::jlimit (0.0, lengthBeats, fadeInBeats);
    fadeOutBeats = juce::jlimit (0.0, lengthBeats - fadeInBeats, fadeOutBeats);

    const auto fadeIn = beatsToTime (*edit, startBeat + fadeInBeats) - pos.getStart();
    const auto fadeOut = pos.getEnd() - beatsToTime (*edit, endBeat - fadeOutBeats);

    if (fadeIn != clip.getFadeIn())
        clip.setFadeIn (fadeIn);

    if (fadeOut != clip.getFadeOut())
        clip.setFadeOut (fadeOut);
}

void Project::setAudioClipReversed (te::WaveAudioClip& clip, bool reversed)
{
    if (clip.getIsReversed() != reversed)
        clip.setIsReversed (reversed);
}

void Project::setAudioClipPitch (te::WaveAudioClip& clip, float semitones)
{
    semitones = juce::jlimit (-24.0f, 24.0f, semitones);

    if (semitones != 0.0f && clip.getTimeStretchMode() == te::TimeStretcher::disabled)
        clip.setTimeStretchMode (te::TimeStretcher::defaultMode);

    clip.setPitchChange (semitones);
}

bool Project::audioClipFollowsTempo (const te::WaveAudioClip& clip)
{
    return clip.getAutoTempo();
}

void Project::setAudioClipFollowsTempo (te::WaveAudioClip& clip, bool follow)
{
    if (clip.getAutoTempo() == follow)
        return;

    if (follow)
    {
        // A file without tempo metadata is taken to be at the tempo it plays at now.
        auto& loop = clip.getLoopInfo();
        const auto info = clip.getAudioFile().getInfo();

        if (loop.getBpm (info) <= 0.0 || loop.getNumBeats() <= 0.0)
        {
            const auto bpm = edit->tempoSequence.getBpmAt (clip.getPosition().getStart());
            loop.setBpm (bpm, info);
        }

        if (clip.getTimeStretchMode() == te::TimeStretcher::disabled)
            clip.setTimeStretchMode (te::TimeStretcher::defaultMode);
    }

    clip.setAutoTempo (follow);
    playlistDirty = true;
    triggerAsyncUpdate();
}

//==============================================================================
juce::Array<te::WaveAudioClip*> Project::sliceAudioClip (te::WaveAudioClip& clip, juce::Array<double> atBeats)
{
    juce::Array<te::WaveAudioClip*> pieces;
    pieces.add (&clip);

    auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack());

    if (track == nullptr)
        return pieces;

    atBeats.sort();
    auto* current = &clip;

    for (auto beat : atBeats)
    {
        const auto t = beatsToTime (*edit, beat);
        const auto pos = current->getPosition();

        // A slice needs some length on both sides.
        if (t <= pos.getStart() + te::TimeDuration::fromSeconds (0.005) || t >= pos.getEnd() - te::TimeDuration::fromSeconds (0.005))
            continue;

        if (auto* right = dynamic_cast<te::WaveAudioClip*> (track->splitClip (*current, t)))
        {
            // No fade across the cut: a fade-out stays on the last piece, a fade-in on the first.
            current->setFadeOut (te::TimeDuration());
            right->setFadeIn (te::TimeDuration());
            pieces.add (right);
            current = right;
        }
    }

    playlistDirty = true;
    triggerAsyncUpdate();
    return pieces;
}

te::AudioTrack* Project::sliceAudioClipToSampler (te::WaveAudioClip& clip, juce::Array<double> atBeats, juce::String& error)
{
    const auto source = clip.getAudioFile().getFile();   // the reversed render for a reversed clip
    const auto fileSeconds = te::AudioFile (edit->engine, source).getLength();

    if (fileSeconds <= 0.0)
    {
        error = "The clip's audio isn't ready yet.";
        return nullptr;
    }

    // The slice boundaries in song beats: the clip's start, the cuts inside it, its end.
    const auto pos = clip.getPosition();
    const auto startBeat = edit->tempoSequence.toBeats (pos.getStart()).inBeats();
    const auto endBeat = edit->tempoSequence.toBeats (pos.getEnd()).inBeats();
    juce::Array<double> bounds { startBeat };
    atBeats.sort();

    // A slice is at least a 64th note: a hit just after the clip's start (sound that starts a
    // few milliseconds in) would otherwise leave a sliver of silence on the first key.
    constexpr double minSliceBeats = 1.0 / 16.0;

    for (auto b : atBeats)
        if (b >= bounds.getLast() + minSliceBeats && b <= endBeat - minSliceBeats && bounds.size() < SamplerPlugin::maxSlices)
            bounds.add (b);

    bounds.add (endBeat);

    // Where each boundary is in the file.
    const auto speed = clip.getSpeedRatio();
    auto fractionAt = [&] (double beat)
    {
        const auto t = beatsToTime (*edit, beat);
        const auto sourceSeconds = (pos.getOffset().inSeconds() + (t - pos.getStart()).inSeconds()) * speed;
        return (float) juce::jlimit (0.0, 1.0, sourceSeconds / fileSeconds);
    };

    auto* track = addSamplerChannel (source, error);

    if (track == nullptr)
        return nullptr;

    renameChannel (*track, uniqueChannelName (clip.getName() + " Slices"));
    auto* sampler = dynamic_cast<SamplerPlugin*> (getInstrument (*track));
    jassert (sampler != nullptr);

    juce::Array<float> starts;
    for (int i = 0; i + 1 < bounds.size(); ++i)
        starts.add (fractionAt (bounds[i]));

    sampler->startParam->setParameter (starts.getFirst(), juce::sendNotification);
    sampler->endParam->setParameter (fractionAt (endBeat), juce::sendNotification);
    sampler->tuneParam->setParameter ((float) juce::roundToInt (clip.getPitchChange()), juce::sendNotification);
    sampler->setSlices (starts);

    // One note a slice, where it played: the pattern plays the loop back, and moving the
    // notes rearranges it.
    const int root = juce::roundToInt (sampler->rootParam->getCurrentValue());

    editPatternNotes (*track, [&] (te::MidiList& notes, juce::UndoManager& um)
    {
        for (int i = 0; i + 1 < bounds.size(); ++i)
            notes.addNote (root + i, te::BeatPosition::fromBeats (bounds[i] - startBeat),
                           te::BeatDuration::fromBeats (bounds[i + 1] - bounds[i]), 100, 0, &um);
    });

    return track;
}

juce::Array<double> Project::getGridSlicePoints (te::WaveAudioClip& clip, double stepBeats) const
{
    juce::Array<double> result;
    stepBeats = juce::jmax (0.0625, stepBeats);

    const auto pos = clip.getPosition();
    const auto startBeat = edit->tempoSequence.toBeats (pos.getStart()).inBeats();
    const auto endBeat = edit->tempoSequence.toBeats (pos.getEnd()).inBeats();

    for (auto b = std::ceil (startBeat / stepBeats + 1.0e-6) * stepBeats; b < endBeat - 1.0e-6; b += stepBeats)
        result.add (b);

    return result;
}

juce::Array<double> Project::findTransients (te::WaveAudioClip& clip, float sensitivity) const
{
    // Energy onsets: short-window RMS against the recent average; a hit is a jump well above
    // it, at least 60 ms after the last one. Good enough for drums and plucks.
    juce::Array<double> result;
    auto source = clip.getAudioFile().getFile();   // the reversed render for a reversed clip
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr || reader->sampleRate <= 0.0)
        return result;

    const auto pos = clip.getPosition();
    const auto sourceStart = pos.getOffset().inSeconds() * clip.getSpeedRatio();
    const auto sourceEnd = sourceStart + pos.getLength().inSeconds() * clip.getSpeedRatio();
    const int hop = 256;
    const auto firstSample = (juce::int64) (sourceStart * reader->sampleRate);
    const auto numSamples = juce::jmin ((juce::int64) reader->lengthInSamples - firstSample,
                                        (juce::int64) ((sourceEnd - sourceStart) * reader->sampleRate));

    if (numSamples <= hop * 4)
        return result;

    juce::AudioBuffer<float> audio ((int) juce::jmax (1u, reader->numChannels), (int) numSamples);
    reader->read (&audio, 0, (int) numSamples, firstSample, true, true);

    const auto ratio = 1.5f + 4.0f * (1.0f - juce::jlimit (0.0f, 1.0f, sensitivity));
    const int minGapHops = (int) (0.06 * reader->sampleRate / hop);
    auto energyAt = [&audio] (int h)
    {
        float e = 0.0f;
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            e += audio.getRMSLevel (ch, h * hop, hop);
        return e / (float) audio.getNumChannels();
    };

    // Sound already playing where the clip starts is the clip's start, not an onset: it
    // counts as the last hit, so its first few milliseconds aren't taken for one.
    float average = energyAt (0);
    int lastHit = average > 0.01f ? 0 : -minGapHops;

    for (int h = 1; (h + 1) * hop <= audio.getNumSamples(); ++h)
    {
        const auto energy = energyAt (h);

        if (energy > 0.01f && energy > average * ratio && h - lastHit >= minGapHops)
        {
            lastHit = h;
            const auto sourceSeconds = sourceStart + h * hop / reader->sampleRate;
            const auto clipSeconds = (sourceSeconds - sourceStart) / clip.getSpeedRatio();
            const auto t = pos.getStart() + te::TimeDuration::fromSeconds (clipSeconds);
            result.add (edit->tempoSequence.toBeats (t).inBeats());
        }

        average = average * 0.8f + energy * 0.2f;
    }

    return result;
}

//==============================================================================
te::AudioTrack* Project::getArmedTrack() const
{
    if (! armedTrackID.isValid())
        return nullptr;

    auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit, armedTrackID));
    return t != nullptr && isAudioTrack (*t) ? t : nullptr;
}

void Project::setArmedTrack (te::AudioTrack* track)
{
    const auto newID = track != nullptr && isAudioTrack (*track) ? track->itemID : te::EditItemID();

    if (newID == armedTrackID)
        return;

    armedTrackID = newID;
    applyRecordTarget();
    structureDirty = true;
    triggerAsyncUpdate();
}

void Project::setMonitoringInput (bool shouldMonitor)
{
    monitorInput = shouldMonitor;
    applyRecordTarget();
}

bool Project::isPunchEnabled() const
{
    return edit->recordingPunchInOut;
}

void Project::setPunchEnabled (bool punch)
{
    edit->recordingPunchInOut = punch;
    transportDirty = true;
    triggerAsyncUpdate();
}

juce::Range<double> Project::getTimeSelection() const
{
    const double start = tuneState.getProperty (ids::selectionStart, 0.0);
    const double end = tuneState.getProperty (ids::selectionEnd, 0.0);
    return { juce::jmax (0.0, start), juce::jmax (0.0, end) };
}

void Project::setTimeSelection (juce::Range<double> beats)
{
    beats = { juce::jmax (0.0, beats.getStart()), juce::jmax (0.0, beats.getEnd()) };
    tuneState.setProperty (ids::selectionStart, beats.getStart(), nullptr);
    tuneState.setProperty (ids::selectionEnd, beats.getEnd(), nullptr);
    syncTimeline();
    transportDirty = true;
    triggerAsyncUpdate();
}

te::WaveInputDevice* Project::getRecordingInput() const
{
    for (auto* device : edit->engine.getDeviceManager().getWaveInputDevices())
        if (device->isEnabled() && ! device->isTrackDevice())
            return device;

    return nullptr;
}

void Project::applyRecordTarget()
{
    auto* input = getRecordingInput();
    auto* armed = getArmedTrack();

    for (auto* instance : edit->getAllInputDevices())
    {
        if (&instance->owner != input)
            continue;

        // Only the armed track is a target of the audio input.
        for (auto targetID : instance->getTargets())
            if (armed == nullptr || targetID != armed->itemID)
                (void) instance->removeTarget (targetID, nullptr);

        if (armed != nullptr)
        {
            if (auto result = instance->setTarget (armed->itemID, false, nullptr, 0))
                instance->setRecordingEnabled (armed->itemID, true);
        }
    }

    if (input != nullptr)
        input->setMonitorMode (monitorInput ? te::InputDevice::MonitorMode::automatic
                                            : te::InputDevice::MonitorMode::off);
}

bool Project::startRecording (juce::String& error)
{
    auto* armed = getArmedTrack();

    if (armed == nullptr)
    {
        error = "Arm an audio track to record into first.";
        return false;
    }

    if (getRecordingInput() == nullptr)
    {
        error = "There's no audio input. Choose one in Audio & MIDI Settings (F10).";
        return false;
    }

    const auto selection = getTimeSelection();

    if (isPunchEnabled() && selection.isEmpty())
    {
        error = "Punch records inside the time selection: drag one in the playlist's ruler first (or turn punch off).";
        return false;
    }

    // Recording lands on the song timeline.
    if (playMode != PlayMode::song)
        setPlayMode (PlayMode::song);

    // Tracktion records either looping (a take a pass) or punching, not both, and won't loop
    // record under 2 seconds: so punch plays straight through, and so does a short loop.
    auto& transport = edit->getTransport();
    transport.looping = ! isPunchEnabled() && isLoopEnabled()
                         && transport.getLoopRange().getLength().inSeconds() >= 2.0;

    // Punch starts a bar before the selection unless the playhead already is before it.
    if (isPunchEnabled())
    {
        const auto punchIn = transport.getLoopRange().getStart();

        if (transport.getPosition() >= punchIn)
            transport.setPosition (juce::jmax (te::TimePosition(),
                                               edit->tempoSequence.toTime (te::BeatPosition::fromBeats (selection.getStart() - getBeatsPerBar()))));
    }

    applyRecordTarget();
    transport.ensureContextAllocated();
    beginUndoStep();
    transport.record (false);

    if (! transport.isRecording())
    {
        transport.looping = isLoopEnabled();
        error = "Recording didn't start: check the audio input in Audio & MIDI Settings (F10).";
        return false;
    }

    transportDirty = true;
    triggerAsyncUpdate();
    return true;
}

bool Project::isRecording() const
{
    return edit->getTransport().isRecording();
}

void Project::stopRecording()
{
    if (! isRecording())
        return;

    if (midiTake != nullptr)
    {
        stopMidiRecording();
        return;
    }

    // Tracktion re-sorts the new clip asynchronously, through the undo manager: keep that in the
    // recording's undo step rather than letting the 350 ms transaction timer split it off.
    auto holdTransaction = std::make_shared<te::Edit::UndoTransactionInhibitor> (*edit);
    juce::Timer::callAfterDelay (500, [holdTransaction] {});

    edit->getTransport().stop (false, false);
    edit->getTransport().looping = isLoopEnabled();   // as startRecording found it
    markRecordedClips();
}

void Project::markRecordedClips()
{
    // New clips have no lane yet: they go on the record lane, in the recording's undo step.
    if (auto* armed = getArmedTrack())
        for (auto* clip : armed->getClips())
            if (! clip->state.hasProperty (ids::tuneLane))
            {
                clip->state.setProperty (ids::tuneLane, recordLane, &edit->getUndoManager());

                if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                    useRealTimeStretch (*wave);
            }

    playlistDirty = transportDirty = true;
    triggerAsyncUpdate();
}

// Loop recording leaves a TAKES list of files on the clip (the first is the whole recording,
// which the clip's length trims to the first pass). Tracktion's own take switching looks the
// takes up as Tracktion project items, which Tune doesn't use, and drops the ones it can't
// find; so Tune switches by pointing the clip at the take's file (undoable: it's the clip's
// `source`).
static juce::Array<juce::File> getTakeFiles (te::WaveAudioClip& clip)
{
    juce::Array<juce::File> files;

    for (auto take : clip.state.getChildWithName (te::IDs::TAKES))
        if (auto f = te::SourceFileReference::findFileFromString (clip.edit, take[te::IDs::source].toString()); f != juce::File())
            files.addIfNotAlreadyThere (f);

    return files;
}

int Project::getAudioClipTakeCount (te::WaveAudioClip& clip) const
{
    return juce::jmax (1, getTakeFiles (clip).size());
}

int Project::getAudioClipTake (te::WaveAudioClip& clip) const
{
    return juce::jmax (0, getTakeFiles (clip).indexOf (clip.getSourceFileReference().getFile()));
}

void Project::setAudioClipTake (te::WaveAudioClip& clip, int take)
{
    const auto files = getTakeFiles (clip);

    if (juce::isPositiveAndBelow (take, files.size()) && files[take] != clip.getSourceFileReference().getFile())
        clip.getSourceFileReference().setToFile (files[take], te::SourceFileReference::PathStyle::chooseBest, false);
}

//==============================================================================
// Recording notes into the current pattern.

Project::MidiRecordMode Project::getMidiRecordMode() const
{
    return tuneEngine.getSettings().getValue ("tune.record.mode") == "replace" ? MidiRecordMode::replace
                                                                                : MidiRecordMode::overdub;
}

void Project::setMidiRecordMode (MidiRecordMode mode)
{
    tuneEngine.getSettings().setValue ("tune.record.mode", mode == MidiRecordMode::replace ? "replace" : "overdub");
}

bool Project::isQuantizeOnRecord() const            { return tuneEngine.getSettings().getBoolValue ("tune.record.quantize", false); }
void Project::setQuantizeOnRecord (bool on)         { tuneEngine.getSettings().setValue ("tune.record.quantize", on); }
int Project::getCountInBars() const                 { return juce::jlimit (0, 2, tuneEngine.getSettings().getIntValue ("tune.record.countIn", 1)); }
void Project::setCountInBars (int bars)             { tuneEngine.getSettings().setValue ("tune.record.countIn", juce::jlimit (0, 2, bars)); }

te::AudioTrack* Project::getMidiRecordingChannel() const
{
    return midiTake != nullptr ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit, midiTake->track)) : nullptr;
}

void Project::beginMidiTake (te::AudioTrack& track)
{
    midiTake = std::make_unique<MidiTake>();
    midiTake->track = track.itemID;
    midiTake->pattern = getCurrentPattern();

    // The pattern's clip must be there for Tracktion to merge the passes into.
    if (auto* clip = getOrCreatePatternClip (track, midiTake->pattern))
        for (auto* n : clip->getSequence().getNotes())
            midiTake->oldNotes.add (n->state);
}

void Project::endMidiTake()
{
    if (midiTake == nullptr)
        return;

    const auto take = std::move (midiTake);
    auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit, take->track));
    auto* clip = track != nullptr ? getPatternClip (*track, take->pattern) : nullptr;

    if (clip == nullptr)
        return;

    auto& sequence = clip->getSequence();
    auto* um = &edit->getUndoManager();
    juce::Array<te::MidiNote*> added, old;

    for (auto* n : sequence.getNotes())
        (take->oldNotes.contains (n->state) ? old : added).add (n);

    if (added.isEmpty())
        return;

    if (isQuantizeOnRecord())
    {
        const auto step = getStepLength().inBeats();
        const auto last = getBeatsPerBar() * getPatternBars (take->pattern) - step;

        for (auto* n : added)
        {
            const auto start = juce::jlimit (0.0, juce::jmax (0.0, last), std::round (n->getStartBeat().inBeats() / step) * step);
            n->setStartAndLength (te::BeatPosition::fromBeats (start), n->getLengthBeats(), um);
        }
    }

    if (getMidiRecordMode() == MidiRecordMode::replace)
        for (auto* n : old)
            sequence.removeNote (*n, um);

    propagatePatternNotes (*track, take->pattern);
    notesDirty = true;
    triggerAsyncUpdate();
}

void Project::setMidiInputsRecording (te::AudioTrack* channel)
{
    // The live MIDI inputs (typing keyboard, controllers) record into the channel; nothing else
    // records. Null puts the audio input's recording target back.
    auto* keyboard = tuneEngine.getComputerKeyboardDevice();
    auto* hardware = tuneEngine.getAllHardwareMidiDevice();

    for (auto* instance : edit->getAllInputDevices())
    {
        auto* device = &instance->owner;
        const bool midi = device == keyboard || device == hardware;

        if (midi && channel != nullptr && ! instance->getTargets().contains (channel->itemID))
            [[maybe_unused]] auto r = instance->setTarget (channel->itemID, false, nullptr);

        for (auto target : instance->getTargets())
            instance->setRecordingEnabled (target, channel != nullptr && midi && target == channel->itemID);
    }

    for (auto* device : { keyboard, hardware })
    {
        if (device != nullptr)
        {
            device->mergeRecordings = true;        // fold the loop passes into the pattern's clip
            device->replaceExistingClips = false;  // (replace is Tune's, on the notes)
            device->quantisation.setType ({});     // (and so is quantize)
        }
    }

    if (channel == nullptr)
        applyRecordTarget();
}

bool Project::startMidiRecording (juce::String& error)
{
    if (isRecording())
    {
        error = "Already recording.";
        return false;
    }

    auto* channel = getSelectedChannel();

    if (channel == nullptr || getInstrument (*channel) == nullptr)
    {
        error = "Select a channel with an instrument to record its notes.";
        return false;
    }

    if (tuneEngine.getComputerKeyboardDevice() == nullptr && tuneEngine.getAllHardwareMidiDevice() == nullptr)
    {
        error = "There's no MIDI input to record from.";
        return false;
    }

    // Notes go into the pattern: record in pattern mode, from the pattern's start.
    if (playMode != PlayMode::pattern)
        setPlayMode (PlayMode::pattern);

    auto& transport = edit->getTransport();
    transport.stop (false, false);
    transport.looping = true;
    transport.setPosition (getPatternTimeRange (getCurrentPattern()).getStart());

    const auto bars = getCountInBars();
    edit->setCountInMode (bars == 2 ? te::Edit::CountIn::twoBar
                          : bars == 1 ? te::Edit::CountIn::oneBar
                                      : te::Edit::CountIn::none);

    beginUndoStep();
    beginMidiTake (*channel);
    setMidiInputsRecording (channel);
    transport.ensureContextAllocated();
    transport.record (false);

    if (! transport.isRecording())
    {
        midiTake.reset();
        edit->setCountInMode (te::Edit::CountIn::none);
        setMidiInputsRecording (nullptr);
        error = "Recording didn't start: check the audio device in Audio & MIDI Settings (F10).";
        return false;
    }

    transportDirty = true;
    triggerAsyncUpdate();
    return true;
}

void Project::stopMidiRecording()
{
    // Tracktion merges the take through the undo manager as the transport stops; keep that and
    // the tidying in one undo step (as audio recording does).
    auto holdTransaction = std::make_shared<te::Edit::UndoTransactionInhibitor> (*edit);
    juce::Timer::callAfterDelay (500, [holdTransaction] {});

    edit->getTransport().stop (false, false);
    edit->setCountInMode (te::Edit::CountIn::none);
    endMidiTake();
    setMidiInputsRecording (nullptr);
    transportDirty = true;
    triggerAsyncUpdate();
}

} // namespace tune
