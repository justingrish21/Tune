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

    Message thread only. Notes are handed to Tracktion's MIDI input devices, which deliver
    them to the audio thread themselves.
*/
class LiveInput
{
public:
    explicit LiveInput (TuneEngine&);
    ~LiveInput();

    /// Points the live inputs at a channel of the given project (or nowhere).
    void routeTo (Project*, te::AudioTrack*);

    void noteOn (int midiNote, float velocity);
    void noteOff (int midiNote);
    void allNotesOff();

    bool isNoteDown (int midiNote) const    { return juce::isPositiveAndBelow (midiNote, 128) && notesDown[(size_t) midiNote]; }

private:
    TuneEngine& engine;
    std::array<bool, 128> notesDown {};

    void send (const juce::MidiMessage&);

    JUCE_DECLARE_NON_COPYABLE (LiveInput)
};

} // namespace tune
