#include "Project.h"
#include "ProjectIDs.h"

// The mixer half of Project: inserts, channel routing, sends and the master.

namespace tune
{
bool Project::isInsert (const te::Track& t)
{
    return t.state.getProperty (ids::tuneInsert, false);
}

juce::Array<te::AudioTrack*> Project::getInserts() const
{
    juce::Array<te::AudioTrack*> inserts;

    for (auto* t : te::getAudioTracks (*edit))
        if (isInsert (*t))
            inserts.add (t);

    return inserts;
}

int Project::getInsertBus (te::AudioTrack& insert) const
{
    return insert.state.getProperty (ids::tuneBus, -1);
}

te::AudioTrack* Project::addInsert (juce::String& error)
{
    const auto inserts = getInserts();

    if (inserts.size() >= maxInserts)
    {
        error = "The mixer holds up to " + juce::String (maxInserts) + " inserts.";
        return nullptr;
    }

    // Each insert has its own aux bus for the sends it receives: the lowest one free.
    juce::BigInteger usedBuses;
    for (auto* t : inserts)
        if (getInsertBus (*t) >= 0)
            usedBuses.setBit (getInsertBus (*t));

    int bus = 0;
    while (usedBuses[bus])
        ++bus;

    juce::StringArray names;
    for (auto* t : inserts)
        names.add (t->getName());

    int number = inserts.size() + 1;
    while (names.contains ("Insert " + juce::String (number)))
        ++number;

    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);

    if (track == nullptr)
    {
        error = "This project can't hold any more tracks.";
        return nullptr;
    }

    auto* um = &edit->getUndoManager();
    track->state.setProperty (ids::tuneInsert, true, um);
    track->state.setProperty (ids::tuneBus, bus, um);
    track->setName ("Insert " + juce::String (number));
    track->setColour (juce::Colour (0xff8e8e93));
    return track.get();
}

void Project::removeInsert (te::AudioTrack& insert)
{
    if (! isInsert (insert))
        return;

    for (auto* channel : getChannelsRoutedTo (insert))
        setChannelInsert (*channel, nullptr);

    for (auto* other : getInserts())
        if (other != &insert)
            removeSend (*other, insert);

    edit->deleteTrack (&insert);
}

//==============================================================================
te::AudioTrack* Project::getChannelInsert (te::AudioTrack& channel) const
{
    auto* dest = channel.getOutput().getDestinationTrack();
    return dest != nullptr && isInsert (*dest) ? dest : nullptr;
}

void Project::setChannelInsert (te::AudioTrack& channel, te::AudioTrack* insert)
{
    if (insert != nullptr && ! isInsert (*insert))
        return;

    if (getChannelInsert (channel) == insert)
        return;

    if (insert != nullptr)
        channel.getOutput().setOutputToTrack (insert);
    else
        channel.getOutput().setOutputToDefaultDevice (false);
}

juce::Array<te::AudioTrack*> Project::getChannelsRoutedTo (te::AudioTrack& insert) const
{
    // Instrument channels and audio tracks (the rack's audio clip channels) alike.
    juce::Array<te::AudioTrack*> result;

    for (auto* c : getChannels())
        if (getChannelInsert (*c) == &insert)
            result.add (c);

    for (auto* a : getAudioTracks())
        if (getChannelInsert (*a) == &insert)
            result.add (a);

    return result;
}

//==============================================================================
te::AuxSendPlugin* Project::findSend (te::AudioTrack& from, te::AudioTrack& to) const
{
    const auto bus = getInsertBus (to);

    if (bus < 0)
        return nullptr;

    for (auto* p : from.pluginList)
        if (auto* send = dynamic_cast<te::AuxSendPlugin*> (p))
            if (send->busNumber.get() == bus)
                return send;

    return nullptr;
}

juce::Array<te::AudioTrack*> Project::getSendTargets (te::AudioTrack& from) const
{
    juce::Array<te::AudioTrack*> targets;

    for (auto* to : getInserts())
        if (to != &from && findSend (from, *to) != nullptr)
            targets.add (to);

    return targets;
}

bool Project::canSend (te::AudioTrack& from, te::AudioTrack& to) const
{
    if (&from == &to || ! isInsert (from) || ! isInsert (to) || getInsertBus (to) < 0)
        return false;

    // No loops: `to` mustn't already reach `from` through its own sends.
    juce::Array<te::AudioTrack*> toVisit { &to }, visited;

    while (! toVisit.isEmpty())
    {
        auto* t = toVisit.removeAndReturn (toVisit.size() - 1);

        if (t == &from)
            return false;

        if (visited.contains (t))
            continue;

        visited.add (t);
        toVisit.addArray (getSendTargets (*t));
    }

    return true;
}

void Project::addSend (te::AudioTrack& from, te::AudioTrack& to)
{
    if (! canSend (from, to) || findSend (from, to) != nullptr)
        return;

    const auto bus = getInsertBus (to);
    auto& cache = edit->getPluginCache();

    // The receiving insert plays its bus from an aux return at the top of its chain.
    bool hasReturn = false;
    for (auto* p : to.pluginList)
        if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (p))
            hasReturn = hasReturn || r->busNumber.get() == bus;

    if (! hasReturn)
    {
        auto plugin = cache.createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {});

        if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (plugin.get()))
        {
            r->busNumber = bus;
            to.pluginList.insertPlugin (plugin, 0, nullptr);
        }
    }

    // Sends go at the end of the chain: after the fader (post-fader, FL's default).
    auto plugin = cache.createNewPlugin (te::AuxSendPlugin::xmlTypeName, {});

    if (auto* send = dynamic_cast<te::AuxSendPlugin*> (plugin.get()))
    {
        send->busNumber = bus;
        send->gainLevel = te::decibelsToVolumeFaderPosition (0.0f);
        from.pluginList.insertPlugin (plugin, -1, nullptr);
        send->gain->updateFromAttachedValue();
    }
}

void Project::removeSend (te::AudioTrack& from, te::AudioTrack& to)
{
    auto* send = findSend (from, to);

    if (send == nullptr)
        return;

    send->deleteFromParent();

    // Nothing else sends to it: its return goes too.
    for (auto* other : getInserts())
        if (findSend (*other, to) != nullptr)
            return;

    for (auto* p : to.pluginList.getPlugins())
        if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (p))
            if (r->busNumber.get() == getInsertBus (to))
                r->deleteFromParent();
}

float Project::getSendLevelDb (te::AudioTrack& from, te::AudioTrack& to) const
{
    if (auto* send = findSend (from, to))
        return te::volumeFaderPositionToDB (send->gainLevel.get());

    return -100.0f;
}

void Project::setSendLevelDb (te::AudioTrack& from, te::AudioTrack& to, float db)
{
    if (auto* send = findSend (from, to))
    {
        send->gainLevel = juce::jlimit (0.0f, 1.0f, te::decibelsToVolumeFaderPosition (db));
        send->gain->updateFromAttachedValue();
    }
}

//==============================================================================
float Project::getMasterVolumeDb() const
{
    auto vp = edit->getMasterVolumePlugin();
    return vp != nullptr ? te::volumeFaderPositionToDB (vp->volume.get()) : 0.0f;
}

void Project::setMasterVolumeDb (float db)
{
    if (auto vp = edit->getMasterVolumePlugin())
    {
        vp->volume = juce::jlimit (0.0f, 1.0f, te::decibelsToVolumeFaderPosition (db));
        vp->volParam->updateFromAttachedValue();
    }
}

float Project::getMasterPan() const
{
    auto vp = edit->getMasterVolumePlugin();
    return vp != nullptr ? vp->pan.get() : 0.0f;
}

void Project::setMasterPan (float pan)
{
    if (auto vp = edit->getMasterVolumePlugin())
    {
        vp->pan = juce::jlimit (-1.0f, 1.0f, pan);
        vp->panParam->updateFromAttachedValue();
    }
}

//==============================================================================
bool Project::isMixerTrackSelected() const
{
    if (! mixerSelected)
        return false;

    // An insert that has gone (deleted, undone) is no longer a selection.
    return ! selectedMixerTrackID.isValid() || getSelectedMixerTrack() != nullptr;
}

te::AudioTrack* Project::getSelectedMixerTrack() const
{
    if (! mixerSelected || ! selectedMixerTrackID.isValid())
        return nullptr;

    for (auto* t : getInserts())
        if (t->itemID == selectedMixerTrackID)
            return t;

    return nullptr;
}

void Project::setSelectedMixerTrack (te::AudioTrack* insert)
{
    if (insert != nullptr && ! isInsert (*insert))
        return;

    const auto newID = insert != nullptr ? insert->itemID : te::EditItemID();

    if (! mixerSelected || newID != selectedMixerTrackID || selectedAudioTrackID.isValid())
    {
        mixerSelected = true;
        selectedMixerTrackID = newID;
        selectedAudioTrackID = {};
        selectionDirty = true;
        triggerAsyncUpdate();
    }
}

te::PluginList& Project::getMixerPluginList (te::AudioTrack* insert) const
{
    return insert != nullptr ? insert->pluginList : edit->getMasterPluginList();
}

te::AudioTrack* Project::getSelectedAudioTrack() const
{
    if (! selectedAudioTrackID.isValid())
        return nullptr;

    for (auto* t : getAudioTracks())
        if (t->itemID == selectedAudioTrackID)
            return t;

    return nullptr;
}

void Project::setSelectedAudioTrack (te::AudioTrack* track)
{
    if (track == nullptr || ! isAudioTrack (*track) || track->itemID == selectedAudioTrackID)
        return;

    selectedAudioTrackID = track->itemID;
    mixerSelected = false;
    selectionDirty = true;
    triggerAsyncUpdate();
}

te::PluginList* Project::getSelectedEffectList() const
{
    if (isMixerTrackSelected())
        return &getMixerPluginList (getSelectedMixerTrack());

    if (auto* audio = getSelectedAudioTrack())
        return &audio->pluginList;

    if (auto* channel = getSelectedChannel())
        return &channel->pluginList;

    return nullptr;
}

juce::String Project::getSelectedEffectListName() const
{
    if (isMixerTrackSelected())
        return getSelectedMixerTrack() != nullptr ? getSelectedMixerTrack()->getName() : juce::String ("Master");

    if (auto* audio = getSelectedAudioTrack())
        return audio->getName();

    auto* channel = getSelectedChannel();
    return channel != nullptr ? channel->getName() : juce::String();
}

//==============================================================================
namespace
{
    /** Tracktion freezes and renders only tracks that play straight out: this points a channel
        at the master for a moment, outside the undo history, and back again. */
    struct ScopedOutputToMaster
    {
        explicit ScopedOutputToMaster (te::AudioTrack& t)
            : device (t.state.getChildWithName (te::IDs::OUTPUTDEVICES).getChildWithName (te::IDs::DEVICE))
        {
            if (t.getOutput().getDestinationTrack() != nullptr && device.isValid())
            {
                saved = device.getProperty (te::IDs::name);
                device.setProperty (te::IDs::name, te::DeviceManager::getDefaultAudioOutDeviceName (false), nullptr);
            }
        }

        ~ScopedOutputToMaster()
        {
            if (! saved.isVoid())
                device.setProperty (te::IDs::name, saved, nullptr);
        }

        juce::ValueTree device;
        juce::var saved;
    };
}

bool Project::isChannelFrozen (te::AudioTrack& channel) const
{
    return channel.isFrozen (te::Track::individualFreeze);
}

bool Project::freezeChannel (te::AudioTrack& channel, juce::String& error)
{
    if (isChannelFrozen (channel))
        return true;

    if (getInstrument (channel) == nullptr && getEffects (channel).isEmpty())
    {
        error = channel.getName() + " has nothing to freeze.";
        return false;
    }

    juce::Result result = juce::Result::ok();
    {
        const ScopedOutputToMaster toMaster (channel);
        result = channel.setFrozen (true, te::Track::individualFreeze);   // renders now
    }

    if (result.failed() || ! isChannelFrozen (channel))
    {
        error = result.failed() ? result.getErrorMessage() : channel.getName() + " has nothing to freeze.";
        return false;
    }

    structureDirty = true;
    triggerAsyncUpdate();
    return true;
}

void Project::unfreezeChannel (te::AudioTrack& channel)
{
    if (! isChannelFrozen (channel))
        return;

    (void) channel.setFrozen (false, te::Track::individualFreeze);   // unfreezing can't fail
    structureDirty = true;
    triggerAsyncUpdate();
}

te::AudioTrack* Project::bounceChannel (te::AudioTrack& channel, const juce::File& folder, juce::String& error)
{
    const auto pattern = getCurrentPattern();
    auto* clip = getPatternClip (channel, pattern);

    if (clip == nullptr || clip->getSequence().getNumNotes() == 0)
    {
        error = channel.getName() + " has no notes in " + getPatternName (pattern) + ".";
        return nullptr;
    }

    if (! folder.createDirectory())
    {
        error = "Couldn't make the folder " + folder.getFullPathName() + ".";
        return nullptr;
    }

    // Keep the bounce one undo step. The render blocks the message thread, so Tracktion's
    // 350 ms undo timer is overdue when it returns and would close the transaction before
    // Tracktion re-sorts the new track's clips (asynchronously, through the undo manager).
    // An undo would then take back only the re-sort. The inhibitor is safe to outlive the Edit.
    auto holdTransaction = std::make_shared<te::Edit::UndoTransactionInhibitor> (*edit);
    juce::Timer::callAfterDelay (500, [holdTransaction] {});

    auto wavFile = folder.getNonexistentChildFile (juce::File::createLegalFileName (channel.getName() + " (" + getPatternName (pattern) + ")"),
                                                ".wav", false);

    // The pattern once through, as it sounds now (effects, fader and pan; not the insert).
    te::Renderer::Parameters params (*edit);
    params.destFile = wavFile;
    params.audioFormat = edit->engine.getAudioFileFormatManager().getWavFormat();
    params.bitDepth = 24;
    params.sampleRateForAudio = juce::jmax (44100.0, edit->engine.getDeviceManager().getSampleRate());
    params.blockSizeForAudio = 512;
    params.time = getPatternTimeRange (pattern);
    params.usePlugins = true;
    params.useMasterPlugins = false;
    params.tracksToDo.setBit (channel.getIndexInEditTrackList());
    params.allowedClips.add (clip);

    {
        const ScopedOutputToMaster toMaster (channel);
        const te::Edit::ScopedRenderStatus srs (*edit, true);
        te::TransportControl::stopAllTransports (edit->engine, false, true);

        if (auto task = te::render_utils::createRenderTask (params, {}, nullptr, nullptr))
            while (task->runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)
            {}
    }

    if (! wavFile.existsAsFile())
    {
        error = "Couldn't render " + channel.getName() + ".";
        return nullptr;
    }

    auto* bounced = addSamplerChannel (wavFile, error);

    if (bounced == nullptr)
        return nullptr;

    // One note, the pattern's length, at the sampler's root key: plays the audio as rendered.
    const auto length = getPatternLengthBeats();
    editPatternNotes (*bounced, [length] (te::MidiList& notes, juce::UndoManager& um)
    {
        notes.addNote (60, te::BeatPosition(), te::BeatDuration::fromBeats (length), 127, 0, &um);
    });

    setChannelInsert (*bounced, getChannelInsert (channel));
    // Through the undo manager (Track::setMute isn't), so undoing the bounce unmutes the original.
    channel.state.setProperty (te::IDs::mute, true, &edit->getUndoManager());
    setSelectedChannel (bounced);
    return bounced;
}

} // namespace tune

namespace tune
{
te::AudioTrack* Project::getMixerCursor() const
{
    for (auto* t : getInserts())
        if (t->itemID == selectedMixerTrackID)
            return t;

    return nullptr;
}

int Project::routeChannelsToOwnInserts (const juce::Array<te::AudioTrack*>& channels, juce::String& error)
{
    // Inserts nothing plays into and with no effects are free: used first, in order.
    juce::Array<te::AudioTrack*> free;

    for (auto* insert : getInserts())
        if (getChannelsRoutedTo (*insert).isEmpty() && getEffects (*insert).isEmpty())
            free.add (insert);

    int routed = 0;

    for (auto* channel : channels)
    {
        if (isInsert (*channel))
            continue;

        // Already alone on an insert: that one is its own.
        if (auto* current = getChannelInsert (*channel))
            if (getChannelsRoutedTo (*current).size() == 1)
                continue;

        te::AudioTrack* insert = nullptr;

        if (! free.isEmpty())
            insert = free.removeAndReturn (0);
        else if ((insert = addInsert (error)) == nullptr)
            break;

        renameChannel (*insert, channel->getName());
        insert->setColour (channel->getColour());
        setChannelInsert (*channel, insert);
        ++routed;
    }

    return routed;
}
} // namespace tune
