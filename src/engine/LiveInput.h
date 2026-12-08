#pragma once

#include "TracktionIncludes.h"

namespace tune
{
class TuneEngine;
class Project;

/**
    Routes live MIDI to the selected channel so its instrument can be played straight away:
    the computer keyboard (through a Tracktion virtual MIDI device) and every enabled
    hardware MIDI input (through Tracktion's "All MIDI Ins" device).

    Every note-off is sent again 250 ms and 1 s later (unless the key is pressed again), as
    Tracktion drops live MIDI that arrives while its graph isn't processing.

    Message thread only. Notes are handed to Tracktion's MIDI input devices, which deliver
    them to the audio thread themselves.
*/
class LiveInput  : private juce::Timer
{
public:
    explicit LiveInput (TuneEngine&);
    ~LiveInput() override;

    /// Points the live inputs at a channel of the given project (or nowhere).
    void routeTo (Project*, te::AudioTrack*);

    void noteOn (int midiNote, float velocity);
    void noteOff (int midiNote);
    void allNotesOff();

    bool isNoteDown (int midiNote) const    { return juce::isPositiveAndBelow (midiNote, 128) && notesDown[(size_t) midiNote]; }

    /// True while a note-off for this note is still due to be repeated (see noteOff).
    bool isNoteOffRepeatPending (int midiNote) const;

    static constexpr std::array<double, 2> repeatDelaysMs { 250.0, 1000.0 };

private:
    TuneEngine& engine;
    std::array<bool, 128> notesDown {};
    const te::Edit* lastEdit = nullptr; // the edit last routed to (only compared, never used)

    struct Repeat { int note; double dueMs; };
    std::vector<Repeat> repeats;

    void send (const juce::MidiMessage&);
    void cancelRepeats (int midiNote);
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE (LiveInput)
};

} // namespace tune
