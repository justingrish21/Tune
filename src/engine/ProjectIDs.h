#pragma once

#include "TracktionIncludes.h"

/** Names of Tune's own state inside a project (the TUNE tree in the Edit). Internal to
    the Project implementation. */
namespace tune::ids
{
    inline const juce::Identifier TUNE ("TUNE");
    inline const juce::Identifier version ("version");
    inline const juce::Identifier songLoop ("songLoop");
    inline const juce::Identifier loopBars ("loopBars");          // version 1: the one pattern's length

    inline const juce::Identifier PATTERNS ("PATTERNS");
    inline const juce::Identifier PATTERN ("PATTERN");
    inline const juce::Identifier current ("current");
    inline const juce::Identifier nextId ("nextId");
    inline const juce::Identifier id ("id");
    inline const juce::Identifier name ("name");
    inline const juce::Identifier colour ("colour");
    inline const juce::Identifier bars ("bars");

    /// On a channel's MIDI clip: the id of the pattern it holds notes for. (Version 1 wrote
    /// true here for its single pattern, which reads back as id 1.)
    inline const juce::Identifier tunePattern ("tunePattern");

    inline const juce::Identifier PLAYLIST ("PLAYLIST");
    inline const juce::Identifier PLACEMENT ("PLACEMENT");
    inline const juce::Identifier playMode ("playMode");     // on PLAYLIST: "song" or "pattern"
    inline const juce::Identifier pattern ("pattern");
    inline const juce::Identifier lane ("lane");
    inline const juce::Identifier start ("start");           // beats
    inline const juce::Identifier length ("length");         // beats; absent: the pattern's length

    /// On a channel's MIDI clip: the id of the placement it plays the pattern for (a copy of
    /// the pattern clip, refilled whenever the pattern's notes change).
    inline const juce::Identifier tunePlacement ("tunePlacement");

    /// On an insert's track (a mixer insert, not a channel): true.
    inline const juce::Identifier tuneInsert ("tuneInsert");
    /// On an insert's track: the aux bus (0..) its sends from other inserts arrive on.
    inline const juce::Identifier tuneBus ("tuneBus");

    /// On an audio track (holds the playlist's audio clips, recorded or imported): true.
    inline const juce::Identifier tuneAudio ("tuneAudio");
    /// On an audio clip: the playlist lane it's drawn on.
    inline const juce::Identifier tuneLane ("tuneLane");
    /// On TUNE: the punch range, in song beats.
    inline const juce::Identifier selectionStart ("selectionStart");
    inline const juce::Identifier selectionEnd ("selectionEnd");

    // Channel groups (FL's channel rack filter groups): TUNE/GROUPS/GROUP (id, name; nextId on
    // GROUPS), a track's group is its tuneGroup (0 or absent: none). The group the rack shows
    // is saved as shownGroup on TUNE at save time (choosing it isn't an edit).
    inline const juce::Identifier GROUPS ("GROUPS");
    inline const juce::Identifier GROUP ("GROUP");
    inline const juce::Identifier tuneGroup ("tuneGroup");
    inline const juce::Identifier shownGroup ("shownGroup");
}
