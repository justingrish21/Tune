#include "LiveInput.h"
#include "TuneEngine.h"
#include "Project.h"

namespace tune
{
LiveInput::LiveInput (TuneEngine& e) : engine (e) {}

LiveInput::~LiveInput()
{
    allNotesOff();
}

void LiveInput::routeTo (Project* project, te::AudioTrack* track)
{
    allNotesOff();

    if (project == nullptr)
    {
        lastEdit = nullptr;
        return;
    }

    auto& edit = project->getEdit();
    edit.getTransport().ensureContextAllocated();

    auto* keyboard = engine.getComputerKeyboardDevice();
    auto* hardware = engine.getAllHardwareMidiDevice();

    // Tracktion recreates its MIDI devices whenever it rescans them, and a recreated virtual
    // device can come back in "automatic" monitoring (audible only while armed), so the keys
    // reach the track but make no sound. Live play needs "on"; this is a no-op when it already is.
    bool changed = false;

    for (auto* device : { keyboard, hardware })
    {
        if (device != nullptr && device->getMonitorMode() != te::InputDevice::MonitorMode::on)
        {
            device->setMonitorMode (te::InputDevice::MonitorMode::on);
            changed = true;
        }
    }

    for (auto* instance : edit.getAllInputDevices())
    {
        auto* device = &instance->getInputDevice();

        if (device != keyboard && device != hardware)
            continue;

        for (auto target : instance->getTargets())
            if (track == nullptr || target != track->itemID)
            {
                [[maybe_unused]] auto r = instance->removeTarget (target, nullptr);
                changed = true;
            }

        if (track != nullptr && ! instance->getTargets().contains (track->itemID))
        {
            [[maybe_unused]] auto r = instance->setTarget (track->itemID, false, nullptr);
            changed = true;
        }
    }

    // Rebuild the playback graph so it includes the new live-input route (as Tracktion's
    // MIDI recording demo does); without this, keys can reach a channel that isn't listening.
    // Only when the route changed: rebuilding with big plugins loaded is costly, and this runs
    // on every structure change (mute, rename, selecting the same channel again).
    if (changed || &edit != lastEdit)
        edit.restartPlayback();

    lastEdit = &edit;
}

void LiveInput::send (const juce::MidiMessage& m)
{
    if (auto* keyboard = dynamic_cast<te::VirtualMidiInputDevice*> (engine.getComputerKeyboardDevice()))
        keyboard->handleIncomingMidiMessage (m, te::MPESourceID {});
}

void LiveInput::noteOn (int note, float velocity)
{
    if (! juce::isPositiveAndBelow (note, 128) || notesDown[(size_t) note])
        return;

    notesDown[(size_t) note] = true;
    cancelRepeats (note); // a late repeat of the previous note-off must not cut this note
    send (juce::MidiMessage::noteOn (1, note, juce::jlimit (0.01f, 1.0f, velocity)));
}

void LiveInput::noteOff (int note)
{
    if (! juce::isPositiveAndBelow (note, 128) || ! notesDown[(size_t) note])
        return;

    notesDown[(size_t) note] = false;
    send (juce::MidiMessage::noteOff (1, note));

    // Tracktion's MIDI input node discards messages that arrive while the audio graph isn't
    // processing for a while (a graph rebuild, a stalled audio thread). A lost note-on is a
    // missed note; a lost note-off hangs forever. So each note-off is repeated a little later;
    // a duplicate note-off does nothing to an instrument.
    const auto now = juce::Time::getMillisecondCounterHiRes();

    for (auto delayMs : repeatDelaysMs)
        repeats.push_back ({ note, now + delayMs });

    if (! isTimerRunning())
        startTimerHz (20);
}

void LiveInput::allNotesOff()
{
    for (int n = 0; n < 128; ++n)
        if (notesDown[(size_t) n])
            noteOff (n);
}

bool LiveInput::isNoteOffRepeatPending (int note) const
{
    return std::any_of (repeats.begin(), repeats.end(), [note] (const Repeat& r) { return r.note == note; });
}

void LiveInput::cancelRepeats (int note)
{
    std::erase_if (repeats, [note] (const Repeat& r) { return r.note == note; });
}

void LiveInput::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();

    for (auto it = repeats.begin(); it != repeats.end();)
    {
        if (it->dueMs <= now)
        {
            if (! notesDown[(size_t) it->note])
                send (juce::MidiMessage::noteOff (1, it->note));

            it = repeats.erase (it);
        }
        else
        {
            ++it;
        }
    }

    if (repeats.empty())
        stopTimer();
}

} // namespace tune
