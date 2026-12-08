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
    juce::Array<te::AudioTrack*> result;

    for (auto* c : getChannels())
        if (getChannelInsert (*c) == &insert)
            result.add (c);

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

} // namespace tune
