#pragma once

#include <juce_core/juce_core.h>

#include <cmath>
#include <optional>

/**
    Pure music/mixing math with no engine dependencies, so it can be unit tested directly.
*/
namespace tune::music
{
//==============================================================================
// Notes

/// Note name using Tune's (and FL Studio's) octave numbering, where MIDI note 60 is C5.
inline juce::String noteName (int midiNote)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    if (midiNote < 0 || midiNote > 127)
        return {};

    return juce::String (names[midiNote % 12]) + juce::String (midiNote / 12);
}

/**
    The computer-keyboard piano layout.

    Two rows like a piano: the bottom letter row (Z S X D C V G B H N J M , L . ; /)
    starts one octave below the top row (Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P).
    Returns the semitone offset from the bottom row's C, or nullopt for other keys.
*/
inline std::optional<int> keyboardSemitone (juce::juce_wchar key)
{
    key = juce::CharacterFunctions::toLowerCase (key);

    static const juce::String lower = "zsxdcvgbhnjm,l.;/";
    static const juce::String upper = "q2w3er5t6y7ui9o0p";

    if (auto i = lower.indexOfChar (key); i >= 0)
        return i;

    if (auto i = upper.indexOfChar (key); i >= 0)
        return 12 + i;

    return std::nullopt;
}

/// The note the bottom-row 'Z' key plays for a given octave shift (0 = C4 in FL naming, MIDI 48).
inline int keyboardBaseNote (int octaveShift)
{
    return juce::jlimit (0, 120, 48 + 12 * octaveShift);
}

inline constexpr int minKeyboardOctaveShift = -4;
inline constexpr int maxKeyboardOctaveShift = 4;

/// Note for a key at the given octave shift, or nullopt if unmapped or outside 0..127.
inline std::optional<int> keyboardNote (juce::juce_wchar key, int octaveShift)
{
    if (auto semis = keyboardSemitone (key))
    {
        auto note = keyboardBaseNote (octaveShift) + *semis;

        if (note >= 0 && note <= 127)
            return note;
    }

    return std::nullopt;
}

//==============================================================================
// Levels

inline constexpr float minusInfinityDb = -100.0f;

inline float gainToDb (float gain)  { return juce::Decibels::gainToDecibels (gain, minusInfinityDb); }
inline float dbToGain (float db)    { return juce::Decibels::decibelsToGain (db, minusInfinityDb); }

/// "-inf", "0.0 dB", "+3.5 dB", "-12.0 dB"
inline juce::String formatDb (float db)
{
    if (db <= minusInfinityDb + 0.01f)
        return "-inf dB";

    auto rounded = std::round (db * 10.0f) / 10.0f;

    if (rounded == 0.0f)
        return "0.0 dB";

    return (rounded > 0.0f ? "+" : "") + juce::String (rounded, 1) + " dB";
}

/// Pan -1..1 as "C", "L50", "R100"
inline juce::String formatPan (float pan)
{
    auto amount = juce::roundToInt (std::abs (pan) * 100.0f);

    if (amount == 0)
        return "C";

    return (pan < 0.0f ? "L" : "R") + juce::String (amount);
}

/// Linear-in-dB meter position 0..1 over the range [floorDb, 0 dB], with headroom above 0 clamped.
inline float meterPosition (float db, float floorDb = -60.0f)
{
    return juce::jlimit (0.0f, 1.0f, (db - floorDb) / -floorDb);
}

/// Peak meter ballistics: instant attack, fixed-rate release in dB per second.
inline float meterFalloff (float previousDb, float newDb, float secondsElapsed, float releaseDbPerSecond = 24.0f)
{
    if (newDb >= previousDb)
        return newDb;

    return std::max (newDb, previousDb - releaseDbPerSecond * secondsElapsed);
}

//==============================================================================
// Time

/// Bar:beat:tick display (all 1-based except ticks), using FL's 96 ticks per beat.
inline juce::String formatBarsBeatsTicks (int zeroBasedBar, double beatsIntoBar)
{
    auto wholeBeats = static_cast<int> (std::floor (beatsIntoBar + 1.0e-9));
    auto ticks = static_cast<int> (std::floor ((beatsIntoBar - wholeBeats) * 96.0 + 1.0e-6));

    return juce::String (zeroBasedBar + 1) + ":" + juce::String (wholeBeats + 1) + ":"
             + juce::String (ticks).paddedLeft ('0', 2);
}

/// m:ss.mmm
inline juce::String formatMinutesSeconds (double seconds)
{
    seconds = std::max (0.0, seconds);
    auto totalMs = static_cast<juce::int64> (std::floor (seconds * 1000.0 + 1.0e-6));
    auto minutes = totalMs / 60000;
    auto secs = (totalMs / 1000) % 60;
    auto ms = totalMs % 1000;

    return juce::String (minutes) + ":" + juce::String (secs).paddedLeft ('0', 2)
             + "." + juce::String (ms).paddedLeft ('0', 3);
}

/// Seconds per bar for a constant tempo and time signature.
inline double secondsPerBar (double bpm, int numerator, int denominator)
{
    // BPM counts quarter notes; a bar holds numerator notes of length 4/denominator quarters.
    return 60.0 / bpm * numerator * (4.0 / denominator);
}

/**
    The musical key a sample's file name states, as sample packs write it ("Loop_120_Am",
    "Pad F# minor", "Bass_Cmaj_90", "Chords - Ebmin"), normalised to "Am", "F#m", "C", "Ebm".
    A bare capital letter (Bass_C_120) counts only when the name also has a tempo-like
    number, so "Kick A" isn't read as A. Empty when the name doesn't say.
*/
inline juce::String keyFromFileName (const juce::String& name)
{
    juce::StringArray tokens;
    tokens.addTokens (name.replaceCharacters ("_-.()[]{},+", "           "), " ", {});
    tokens.removeEmptyStrings();

    bool hasTempo = false;
    for (auto& t : tokens)
    {
        const auto digits = t.retainCharacters ("0123456789");
        hasTempo = hasTempo || (digits.length() == t.length() - (t.endsWithIgnoreCase ("bpm") ? 3 : 0)
                                && digits.getIntValue() >= 50 && digits.getIntValue() <= 220);
    }

    for (int i = 0; i < tokens.size(); ++i)
    {
        auto t = tokens[i];
        const auto letter = t[0];

        if (juce::String ("ABCDEFGabcdefg").indexOfChar (letter) < 0)
            continue;

        int pos = 1;
        juce::String accidental;

        if (t[pos] == '#' || t[pos] == 'b')
        {
            // "b" after the letter is a flat only if something key-like follows or it ends there.
            accidental = juce::String::charToString (t[pos]);
            ++pos;
        }

        const auto rest = t.substring (pos);
        const auto restLower = rest.toLowerCase();
        const auto next = tokens[i + 1].toLowerCase();
        bool minor = false, explicitQuality = false;

        if (rest.isEmpty())
        {
            if (next == "minor" || next == "min")         { minor = true; explicitQuality = true; }
            else if (next == "major" || next == "maj")    { explicitQuality = true; }
        }
        else if (rest == "m" || restLower == "min" || restLower == "minor")   { minor = true; explicitQuality = true; }
        else if (restLower == "maj" || restLower == "major" || rest == "M")   { explicitQuality = true; }
        else
        {
            continue;   // a word that starts with a note letter ("Bass", "Dry", "Ebony")
        }

        const bool upper = juce::CharacterFunctions::isUpperCase (letter);

        // A lower-case letter needs an accidental or a stated quality; a bare capital, a tempo.
        if (! upper && ! explicitQuality && accidental.isEmpty())
            continue;

        if (upper && ! explicitQuality && accidental.isEmpty() && ! hasTempo)
            continue;

        if (! upper && ! explicitQuality)
            continue;

        return juce::String::charToString (juce::CharacterFunctions::toUpperCase (letter)) + accidental + (minor ? "m" : "");
    }

    return {};
}

} // namespace tune::music
