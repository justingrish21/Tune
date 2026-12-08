#include "AutoFreeze.h"

namespace tune
{
AutoFreeze::AutoFreeze (Project& p, bool runTimer) : project (p), timed (runTimer)
{
    clock = [] { return juce::Time::getMillisecondCounterHiRes() / 1000.0; };

    measureCpu = [this] (te::AudioTrack& track)
    {
        double total = 0.0;

        if (auto* instrument = project.getInstrument (track))
            total += instrument->getCpuUsage();

        for (auto* effect : project.getEffects (track))
            total += effect->getCpuUsage();

        return total;
    };

    project.getEdit().state.addListener (this);
    project.addListener (this);
}

AutoFreeze::~AutoFreeze()
{
    stopTimer();
    cancelPendingUpdate();
    project.removeListener (this);
    project.getEdit().state.removeListener (this);
}

void AutoFreeze::setEnabled (bool shouldBeEnabled)
{
    enabled = shouldBeEnabled;

    // Idle times count from when it was first turned on (the project just opened).
    if (startTime < 0.0)
        startTime = lastActivity = juce::jmax (lastActivity, clock());

    // Measuring goes on while it's off too, so turning it on knows which channels are heavy.
    if (timed && ! isTimerRunning())
        startTimer (1000);

    if (! enabled)
        for (auto* track : project.getChannels())
            if (isAutoFrozen (*track))
                unfreeze (*track);
}

bool AutoFreeze::isAutoFrozen (const te::AudioTrack& track) const
{
    return autoFrozen.count (track.itemID.getRawID()) > 0
            && project.isChannelFrozen (const_cast<te::AudioTrack&> (track));
}

void AutoFreeze::userActivity()
{
    lastActivity = clock();
}

double AutoFreeze::lastTouchedTime (te::EditItemID id) const
{
    const auto it = lastTouched.find (id.getRawID());
    return it != lastTouched.end() ? it->second : startTime;
}

void AutoFreeze::touch (te::EditItemID id, bool unfreezeIt)
{
    lastTouched[id.getRawID()] = clock();

    if (unfreezeIt && autoFrozen.count (id.getRawID()) > 0)
    {
        toUnfreeze.insert (id.getRawID());
        triggerAsyncUpdate();   // not from inside a ValueTree callback
    }
}

bool AutoFreeze::hasWindowShowing (te::AudioTrack& track) const
{
    auto showing = [] (te::Plugin* p) { return p != nullptr && p->windowState != nullptr && p->windowState->isWindowShowing(); };

    if (showing (project.getInstrument (track)))
        return true;

    for (auto* effect : project.getEffects (track))
        if (showing (effect))
            return true;

    return false;
}

void AutoFreeze::unfreeze (te::AudioTrack& track)
{
    autoFrozen.erase (track.itemID.getRawID());

    if (! project.isChannelFrozen (track))
        return;

    {
        const juce::ScopedValueSetter<bool> ignoring (busy, true);
        project.unfreezeChannel (track);
    }

    touch (track.itemID, false);

    if (onChange)
        onChange (track, false);
}

void AutoFreeze::check()
{
    const auto now = clock();
    const bool playing = project.isPlaying();

    for (auto* track : project.getChannels())
    {
        const auto id = track->itemID.getRawID();

        // The heaviest it has been (it reads highest while playing; a frozen channel's plugins rest).
        if (! project.isChannelFrozen (*track))
            peakCpu[id] = juce::jmax (peakCpu[id], measureCpu (*track));

        // An open plugin window means it's in use.
        if (hasWindowShowing (*track))
        {
            touch (track->itemID, false);

            if (isAutoFrozen (*track))
                unfreeze (*track);
        }
    }

    if (! enabled || playing || project.isRecording() || now - lastActivity < options.quietSeconds)
        return;

    for (auto* track : project.getChannels())
    {
        const auto id = track->itemID.getRawID();

        if (project.isChannelFrozen (*track) || project.getInstrument (*track) == nullptr
             || project.isChannelSelected (*track) || now - lastTouchedTime (track->itemID) < options.idleSeconds)
            continue;

        if (const auto it = peakCpu.find (id); it == peakCpu.end() || it->second < options.cpuThreshold)
            continue;

        juce::String error;
        bool frozen = false;
        {
            const juce::ScopedValueSetter<bool> ignoring (busy, true);
            frozen = project.freezeChannel (*track, error);
        }

        if (frozen)
        {
            autoFrozen.insert (id);

            if (onChange)
                onChange (*track, true);
        }
        else
        {
            peakCpu.erase (id);   // nothing to freeze: don't try again until it plays again
        }

        return;   // one per check, so Tune answers in between
    }
}

void AutoFreeze::handleAsyncUpdate()
{
    const auto ids = std::exchange (toUnfreeze, {});

    for (auto* track : project.getChannels())
        if (ids.count (track->itemID.getRawID()) > 0 && isAutoFrozen (*track))
            unfreeze (*track);
}

//==============================================================================
void AutoFreeze::treeChanged (juce::ValueTree t)
{
    if (busy)
        return;

    // A change counts when it is in a clip or in a plugin that isn't part of the mixing
    // (fader, pan, meter, sends).
    bool counts = false;

    for (; t.isValid(); t = t.getParent())
    {
        if (t.hasType (te::IDs::MIDICLIP) || t.hasType (te::IDs::AUDIOCLIP))
        {
            counts = true;
        }
        else if (t.hasType (te::IDs::PLUGIN))
        {
            const auto type = t[te::IDs::type].toString();
            counts = type != te::VolumeAndPanPlugin::xmlTypeName && type != te::LevelMeterPlugin::xmlTypeName
                      && type != te::AuxSendPlugin::xmlTypeName;
        }
        else if (t.hasType (te::IDs::TRACK))
        {
            if (counts)
                touch (te::EditItemID::fromVar (t[te::IDs::id]), true);

            return;
        }
    }
}

void AutoFreeze::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier&)
{
    treeChanged (tree);
}

void AutoFreeze::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    treeChanged (child);
}

void AutoFreeze::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)
{
    if (busy)
        return;

    // The removed child has no parent any more: count it by its own type, then its old parent.
    if (child.hasType (te::IDs::MIDICLIP) || child.hasType (te::IDs::PLUGIN) || child.hasType (te::IDs::NOTE))
    {
        for (auto t = parent; t.isValid(); t = t.getParent())
            if (t.hasType (te::IDs::TRACK))
                return touch (te::EditItemID::fromVar (t[te::IDs::id]), true);
    }

    treeChanged (parent);
}

void AutoFreeze::projectSelectionChanged()
{
    for (auto* track : project.getSelectedChannels())
        touch (track->itemID, true);
}

} // namespace tune
