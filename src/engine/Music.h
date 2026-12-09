#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cmath>
#include <optional>
#include <vector>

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

//==============================================================================
// Keys: written as the sample browser shows them, "C", "F#m", "Bbm" (tonic, then "m" for
// minor). Sharps, except Eb, Ab and Bb.

struct Key
{
    int tonic = 0;          // pitch class, 0 = C
    bool minor = false;

    bool operator== (const Key& o) const   { return tonic == o.tonic && minor == o.minor; }
};

inline juce::String keyName (Key k)
{
    static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return juce::String (names[((k.tonic % 12) + 12) % 12]) + (k.minor ? "m" : "");
}

/// Reads "C", "F#m", "Dbm", "A minor", "Eb major". Empty for anything else.
inline std::optional<Key> parseKey (const juce::String& text)
{
    const auto t = text.trim();

    if (t.isEmpty())
        return std::nullopt;

    const auto letters = juce::String ("C D EF G A B");
    const auto letter = juce::CharacterFunctions::toUpperCase (t[0]);
    const auto index = letters.indexOfChar (letter);

    if (index < 0 || letter == ' ')
        return std::nullopt;

    Key k { index, false };
    auto rest = t.substring (1);

    if (rest.startsWithChar ('#'))       { k.tonic += 1; rest = rest.substring (1); }
    else if (rest.startsWithChar ('b'))  { k.tonic += 11; rest = rest.substring (1); }

    k.tonic %= 12;
    rest = rest.trim().toLowerCase();

    if (rest == "m" || rest == "min" || rest == "minor")
        k.minor = true;
    else if (! (rest.isEmpty() || rest == "maj" || rest == "major"))
        return std::nullopt;

    return k;
}

/// The pitch shift that moves a sound in one key into another, the short way round (-6..+5
/// semitones). Major and minor compare through the relative major, so Am needs no shift to C.
inline int semitonesToKey (Key from, Key to)
{
    const auto relativeMajor = [] (Key k) { return k.minor ? (k.tonic + 3) % 12 : k.tonic; };
    const auto d = ((relativeMajor (to) - relativeMajor (from)) % 12 + 12) % 12;
    return d > 5 ? d - 12 : d;
}

/// The pitch shift that puts a one-shot's note (its "key" is the note it plays) on a key's
/// tonic, the short way round (-6..+5): an F bass in A minor goes up 4.
inline int semitonesToTonic (Key from, Key to)
{
    const auto d = ((to.tonic - from.tonic) % 12 + 12) % 12;
    return d > 5 ? d - 12 : d;
}

//==============================================================================
// Scales: major, and natural minor for minor keys.

inline const std::array<int, 7>& scaleIntervals (bool minor)
{
    static constexpr std::array<int, 7> majorScale { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr std::array<int, 7> minorScale { 0, 2, 3, 5, 7, 8, 10 };
    return minor ? minorScale : majorScale;
}

/// Where a pitch falls in a key's scale: its degree (0-6), or -1 for a note outside it.
inline int scaleDegree (Key k, int pitch)
{
    const auto pc = ((pitch - k.tonic) % 12 + 12) % 12;
    const auto& s = scaleIntervals (k.minor);

    for (int i = 0; i < 7; ++i)
        if (s[(size_t) i] == pc)
            return i;

    return -1;
}

inline bool isInScale (Key k, int pitch)   { return scaleDegree (k, pitch) >= 0; }

/// The nearest note of the scale (a note a semitone between two goes down), kept in 0..127.
inline int snapToScale (Key k, int pitch)
{
    pitch = juce::jlimit (0, 127, pitch);

    for (int d : { 0, -1, 1, -2, 2 })
        if (const auto p = pitch + d; p >= 0 && p <= 127 && isInScale (k, p))
            return p;

    return pitch;
}

/// Moves a pitch a number of scale steps (a note outside the scale snaps first).
inline int scaleStep (Key k, int pitch, int steps)
{
    auto p = snapToScale (k, pitch);

    for (int i = 0; i < std::abs (steps); ++i)
    {
        const auto dir = steps > 0 ? 1 : -1;
        auto next = p + dir;

        while (next >= 0 && next <= 127 && ! isInScale (k, next))
            next += dir;

        if (next < 0 || next > 127)
            break;

        p = next;
    }

    return p;
}

//==============================================================================
// Chords for the piano roll's chord stamp.

enum class Chord { inKeyTriad, inKeySeventh, major, minor, seventh, major7, minor7, sus2, sus4, diminished, augmented, power };

inline juce::String chordName (Chord c)
{
    switch (c)
    {
        case Chord::inKeyTriad:     return "Triad in key";
        case Chord::inKeySeventh:   return "7th in key";
        case Chord::major:          return "Major";
        case Chord::minor:          return "Minor";
        case Chord::seventh:        return "7";
        case Chord::major7:         return "Maj7";
        case Chord::minor7:         return "m7";
        case Chord::sus2:           return "Sus2";
        case Chord::sus4:           return "Sus4";
        case Chord::diminished:     return "Dim";
        case Chord::augmented:      return "Aug";
        case Chord::power:          return "Power";
    }

    return {};
}

/// The notes of a chord on a root, lowest first, those in 0..127. The in-key chords stack
/// thirds of the key's scale on the root (snapped into the scale first), so they need a key:
/// without one they are a major triad and a major 7th.
inline std::vector<int> chordNotes (Chord c, int root, std::optional<Key> key)
{
    std::vector<int> intervals;

    if ((c == Chord::inKeyTriad || c == Chord::inKeySeventh) && key.has_value())
    {
        root = snapToScale (*key, root);
        std::vector<int> notes;

        for (int i = 0; i < (c == Chord::inKeySeventh ? 4 : 3); ++i)
            if (const auto p = scaleStep (*key, root, 2 * i); i == 0 || p != notes.back())
                notes.push_back (p);

        return notes;
    }

    switch (c)
    {
        case Chord::inKeyTriad:
        case Chord::major:          intervals = { 0, 4, 7 }; break;
        case Chord::minor:          intervals = { 0, 3, 7 }; break;
        case Chord::seventh:        intervals = { 0, 4, 7, 10 }; break;
        case Chord::inKeySeventh:
        case Chord::major7:         intervals = { 0, 4, 7, 11 }; break;
        case Chord::minor7:         intervals = { 0, 3, 7, 10 }; break;
        case Chord::sus2:           intervals = { 0, 2, 7 }; break;
        case Chord::sus4:           intervals = { 0, 5, 7 }; break;
        case Chord::diminished:     intervals = { 0, 3, 6 }; break;
        case Chord::augmented:      intervals = { 0, 4, 8 }; break;
        case Chord::power:          intervals = { 0, 7, 12 }; break;
    }

    std::vector<int> notes;

    for (auto i : intervals)
        if (root + i >= 0 && root + i <= 127)
            notes.push_back (root + i);

    return notes;
}

/// The key a pitch-class profile (how long each of C..B sounds) fits best: Krumhansl and
/// Kessler's key profiles, by correlation. Empty when there is nothing to go on.
inline std::optional<Key> estimateKey (const std::array<double, 12>& weights)
{
    static constexpr double major[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static constexpr double minor[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    double total = 0.0;
    int pitchClasses = 0;

    for (auto w : weights)
    {
        total += w;
        pitchClasses += w > 0.0 ? 1 : 0;
    }

    if (total <= 0.0 || pitchClasses < 2)
        return std::nullopt;

    auto correlation = [&] (const double* profile, int tonic)
    {
        double meanW = total / 12.0, meanP = 0.0;
        for (int i = 0; i < 12; ++i) meanP += profile[i] / 12.0;

        double num = 0.0, dw = 0.0, dp = 0.0;

        for (int i = 0; i < 12; ++i)
        {
            const auto w = weights[(size_t) ((i + tonic) % 12)] - meanW;
            const auto p = profile[i] - meanP;
            num += w * p;
            dw += w * w;
            dp += p * p;
        }

        return dw > 0.0 && dp > 0.0 ? num / std::sqrt (dw * dp) : -1.0;
    };

    Key best;
    double bestScore = -2.0;

    for (int tonic = 0; tonic < 12; ++tonic)
        for (bool isMinor : { false, true })
            if (const auto s = correlation (isMinor ? minor : major, tonic); s > bestScore)
            {
                bestScore = s;
                best = { tonic, isMinor };
            }

    return best;
}

/// The tempo for a file name: "120" or "92.5".
inline juce::String formatBpm (double bpm)
{
    const auto rounded = std::round (bpm * 10.0) / 10.0;
    return std::abs (rounded - std::round (rounded)) < 0.001 ? juce::String ((int) std::round (rounded))
                                                             : juce::String (rounded, 1);
}

/** How the piano roll keyboard labels a key with "Show All Key Labels" on: its note name
    (C5, C#5...) and whether the label is dimmed. Labels are dimmed only while key lock is on,
    for the notes outside the scale; without a key or the lock every label is plain. */
struct KeyLabel
{
    juce::String text;
    bool dimmed = false;
};

inline KeyLabel keyLabel (int midiNote, std::optional<Key> key, bool scaleLocked)
{
    return { noteName (midiNote), scaleLocked && key.has_value() && ! isInScale (*key, midiNote) };
}

} // namespace tune::music
