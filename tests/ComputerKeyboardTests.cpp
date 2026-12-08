#include "TestHelpers.h"
#include "app/ComputerKeyboard.h"
#include "engine/Music.h"

using namespace tune;

namespace
{
    /// A settings file of its own, so the test never changes the real typing-keyboard settings.
    struct ScratchSettings
    {
        juce::TemporaryFile file { ".settings" };
        juce::PropertiesFile settings { file.getFile(), {} };
    };
}

TEST_CASE ("Keys typed into a plugin window play the typing keyboard", "[keyboard]")
{
    ScratchSettings scratch;
    LiveInput live (test::engine());
    ComputerKeyboard keyboard (live, scratch.settings);
    keyboard.setEnabled (true);

    const int z = *music::keyboardNote ('z', keyboard.getOctaveShift());
    const int q = *music::keyboardNote ('q', keyboard.getOctaveShift());

    SECTION ("a mapped key plays while held and stops on release")
    {
        CHECK (keyboard.handleKeyFromPluginWindow ('z', true));
        CHECK (live.isNoteDown (z));

        CHECK (keyboard.handleKeyFromPluginWindow ('z', true)); // auto-repeat: still taken, no retrigger
        CHECK (live.isNoteDown (z));

        CHECK (keyboard.handleKeyFromPluginWindow ('z', false));
        CHECK_FALSE (live.isNoteDown (z));
    }

    SECTION ("chords, and upper-case keys count as the same key")
    {
        CHECK (keyboard.handleKeyFromPluginWindow ('Z', true));
        CHECK (keyboard.handleKeyFromPluginWindow ('q', true));
        CHECK (live.isNoteDown (z));
        CHECK (live.isNoteDown (q));
        CHECK (keyboard.describeHeldNotes().isNotEmpty());

        CHECK (keyboard.handleKeyFromPluginWindow ('z', false));
        CHECK_FALSE (live.isNoteDown (z));
        CHECK (live.isNoteDown (q));
        CHECK (keyboard.handleKeyFromPluginWindow ('q', false));
    }

    SECTION ("keys that aren't on the piano are left to the plugin")
    {
        CHECK_FALSE (keyboard.handleKeyFromPluginWindow ('k', true));
        CHECK_FALSE (keyboard.handleKeyFromPluginWindow (' ', true));
        CHECK_FALSE (keyboard.handleKeyFromPluginWindow ('k', false));
    }

    SECTION ("with the typing keyboard off, the plugin gets every key")
    {
        keyboard.setEnabled (false);
        CHECK_FALSE (keyboard.handleKeyFromPluginWindow ('z', true));
        CHECK_FALSE (live.isNoteDown (z));
    }

    SECTION ("turning it off while a key is held lets the note go, and the release isn't taken")
    {
        CHECK (keyboard.handleKeyFromPluginWindow ('z', true));
        keyboard.setEnabled (false);
        CHECK_FALSE (live.isNoteDown (z));
        CHECK_FALSE (keyboard.handleKeyFromPluginWindow ('z', false));
    }

    SECTION ("leaving the window releases everything")
    {
        CHECK (keyboard.handleKeyFromPluginWindow ('z', true));
        keyboard.releaseAll();
        CHECK_FALSE (live.isNoteDown (z));
        CHECK (keyboard.describeHeldNotes().isEmpty());
    }
}
