#include "TestHelpers.h"
#include "engine/Music.h"

using namespace tune::music;
using Catch::Matchers::WithinAbs;

TEST_CASE ("Note names use FL octave numbering (MIDI 60 = C5)", "[music]")
{
    CHECK (noteName (60) == "C5");
    CHECK (noteName (61) == "C#5");
    CHECK (noteName (0) == "C0");
    CHECK (noteName (127) == "G10");
    CHECK (noteName (-1).isEmpty());
    CHECK (noteName (128).isEmpty());
}

TEST_CASE ("Computer keyboard maps two piano rows", "[music][keyboard]")
{
    SECTION ("bottom row starts at C, top row an octave higher")
    {
        CHECK (keyboardSemitone ('z') == 0);
        CHECK (keyboardSemitone ('s') == 1);
        CHECK (keyboardSemitone ('m') == 11);
        CHECK (keyboardSemitone (',') == 12);
        CHECK (keyboardSemitone ('q') == 12);
        CHECK (keyboardSemitone ('2') == 13);
        CHECK (keyboardSemitone ('p') == 28);
    }

    SECTION ("case doesn't matter and other keys are ignored")
    {
        CHECK (keyboardSemitone ('Z') == 0);
        CHECK (! keyboardSemitone ('a').has_value());
        CHECK (! keyboardSemitone (' ').has_value());
        CHECK (! keyboardSemitone ('1').has_value());
    }

    SECTION ("octave shift moves every key by 12 and stays inside MIDI range")
    {
        CHECK (keyboardNote ('z', 0) == 48);
        CHECK (keyboardNote ('q', 0) == 60);
        CHECK (keyboardNote ('z', 1) == 60);
        CHECK (keyboardNote ('z', -4) == 0);
        CHECK (keyboardNote ('p', 4) == 124);
        CHECK (! keyboardNote ('p', 5).has_value()); // base clamps at 120, so P would be 148
        CHECK (! keyboardNote ('a', 0).has_value());
    }
}

TEST_CASE ("Level formatting and conversion", "[music][mixing]")
{
    CHECK (formatDb (0.0f) == "0.0 dB");
    CHECK (formatDb (-0.04f) == "0.0 dB");
    CHECK (formatDb (3.46f) == "+3.5 dB");
    CHECK (formatDb (-12.0f) == "-12.0 dB");
    CHECK (formatDb (minusInfinityDb) == "-inf dB");

    CHECK_THAT (gainToDb (1.0f), WithinAbs (0.0, 1.0e-4));
    CHECK_THAT (gainToDb (0.5f), WithinAbs (-6.0206, 1.0e-3));
    CHECK_THAT (dbToGain (-6.0206f), WithinAbs (0.5, 1.0e-4));
    CHECK (dbToGain (minusInfinityDb) == 0.0f);
    CHECK (gainToDb (0.0f) == minusInfinityDb);
}

TEST_CASE ("Pan formatting", "[music][mixing]")
{
    CHECK (formatPan (0.0f) == "C");
    CHECK (formatPan (0.004f) == "C");
    CHECK (formatPan (-0.5f) == "L50");
    CHECK (formatPan (1.0f) == "R100");
}

TEST_CASE ("Meter scale and ballistics", "[music][meter]")
{
    CHECK (meterPosition (0.0f) == 1.0f);
    CHECK (meterPosition (6.0f) == 1.0f);
    CHECK (meterPosition (-60.0f) == 0.0f);
    CHECK (meterPosition (-100.0f) == 0.0f);
    CHECK_THAT (meterPosition (-30.0f), WithinAbs (0.5, 1.0e-6));

    // Attack is instant, release is 24 dB per second.
    CHECK (meterFalloff (-20.0f, -3.0f, 0.1f) == -3.0f);
    CHECK_THAT (meterFalloff (-3.0f, -60.0f, 0.5f), WithinAbs (-15.0, 1.0e-4));
    CHECK (meterFalloff (-3.0f, -10.0f, 10.0f) == -10.0f);
}

TEST_CASE ("Time display formatting", "[music][time]")
{
    CHECK (formatBarsBeatsTicks (0, 0.0) == "1:1:00");
    CHECK (formatBarsBeatsTicks (3, 2.5) == "4:3:48");
    CHECK (formatBarsBeatsTicks (0, 0.999) == "1:1:95");

    CHECK (formatMinutesSeconds (0.0) == "0:00.000");
    CHECK (formatMinutesSeconds (61.5) == "1:01.500");
    CHECK (formatMinutesSeconds (-1.0) == "0:00.000");

    CHECK_THAT (secondsPerBar (120.0, 4, 4), WithinAbs (2.0, 1.0e-9));
    CHECK_THAT (secondsPerBar (90.0, 3, 4), WithinAbs (2.0, 1.0e-9));
    CHECK_THAT (secondsPerBar (120.0, 6, 8), WithinAbs (1.5, 1.0e-9));
}

TEST_CASE ("Sample keys are read from file names", "[music][samples]")
{
    CHECK (keyFromFileName ("Loop_120_Am") == "Am");
    CHECK (keyFromFileName ("Pad F# minor") == "F#m");
    CHECK (keyFromFileName ("Bass_Cmaj_90") == "C");
    CHECK (keyFromFileName ("Chords - Ebmin") == "Ebm");
    CHECK (keyFromFileName ("Bass_C_120") == "C");
    CHECK (keyFromFileName ("Keys_G#m_140bpm") == "G#m");
    CHECK (keyFromFileName ("vox_dminor") == "Dm");
    CHECK (keyFromFileName ("vox d minor 95") == "Dm");
    CHECK (keyFromFileName ("Melody (Bb Major)") == "Bb");
    CHECK (keyFromFileName ("Kick A") == "");             // a bare letter without a tempo
    CHECK (keyFromFileName ("Snare 03") == "");
    CHECK (keyFromFileName ("Dry Bass Ebony") == "");
    CHECK (keyFromFileName ("Clap") == "");
}

TEST_CASE ("Every piano roll key gets a label, dimmed outside the scale only with key lock on", "[music][pianoroll]")
{
    // Every key has its name (MIDI 60 is C5, FL's naming), sharps included.
    CHECK (keyLabel (60, std::nullopt, false).text == "C5");
    CHECK (keyLabel (61, std::nullopt, false).text == "C#5");
    CHECK (keyLabel (62, std::nullopt, false).text == "D5");
    CHECK (keyLabel (0, std::nullopt, false).text == "C0");
    CHECK (keyLabel (127, std::nullopt, false).text == "G10");

    for (int pitch = 0; pitch < 128; ++pitch)
        CHECK (keyLabel (pitch, std::nullopt, false).text.isNotEmpty());

    const Key aMinor { 9, true };

    // Without the lock (or without a key) nothing is dimmed.
    for (int pitch = 0; pitch < 128; ++pitch)
    {
        CHECK_FALSE (keyLabel (pitch, aMinor, false).dimmed);
        CHECK_FALSE (keyLabel (pitch, std::nullopt, true).dimmed);
    }

    // With the lock on, A minor's notes stay plain and the rest are dimmed.
    for (int pitch = 0; pitch < 128; ++pitch)
        CHECK (keyLabel (pitch, aMinor, true).dimmed == ! isInScale (aMinor, pitch));

    CHECK_FALSE (keyLabel (57, aMinor, true).dimmed);   // A
    CHECK_FALSE (keyLabel (60, aMinor, true).dimmed);   // C
    CHECK (keyLabel (61, aMinor, true).dimmed);         // C#
    CHECK (keyLabel (66, aMinor, true).dimmed);         // F#
}
