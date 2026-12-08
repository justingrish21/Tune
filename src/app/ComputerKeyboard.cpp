#include "ComputerKeyboard.h"
#include "engine/Music.h"

namespace tune
{
static constexpr const char* mappedKeys = "zsxdcvgbhnjm,l.;/q2w3er5t6y7ui9o0p";
static constexpr float velocity = 100.0f / 127.0f;

ComputerKeyboard::ComputerKeyboard (LiveInput& l, juce::PropertiesFile& s)
    : live (l), settings (s)
{
    enabled = settings.getBoolValue ("tune.typingKeyboard", true);
    octaveShift = juce::jlimit (music::minKeyboardOctaveShift, music::maxKeyboardOctaveShift,
                                settings.getIntValue ("tune.typingKeyboardOctave", 0));
}

ComputerKeyboard::~ComputerKeyboard()
{
    releaseAll();
}

void ComputerKeyboard::setEnabled (bool e)
{
    if (e == enabled)
        return;

    releaseAll();
    enabled = e;
    settings.setValue ("tune.typingKeyboard", enabled);

    if (onStateChanged)
        onStateChanged();
}

void ComputerKeyboard::setOctaveShift (int shift)
{
    shift = juce::jlimit (music::minKeyboardOctaveShift, music::maxKeyboardOctaveShift, shift);

    if (shift == octaveShift)
        return;

    releaseAll();
    octaveShift = shift;
    settings.setValue ("tune.typingKeyboardOctave", octaveShift);

    if (onStateChanged)
        onStateChanged();
}

juce::String ComputerKeyboard::describeRange() const
{
    const auto low = music::keyboardBaseNote (octaveShift);
    const auto high = juce::jmin (127, low + 28);
    return music::noteName (low) + juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x93 ")) + music::noteName (high);
}

juce::String ComputerKeyboard::describeHeldNotes() const
{
    juce::StringArray names;

    for (auto& h : held)
        names.add (music::noteName (h.note));

    return names.joinIntoString (" ");
}

void ComputerKeyboard::releaseAll()
{
    for (auto& h : held)
        live.noteOff (h.note);

    held.clear();
    pluginWindowKeysDown.clear();
}

bool ComputerKeyboard::typingIntoTextField()
{
    return dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr;
}

bool ComputerKeyboard::update (bool allowNewNotes)
{
    bool anyMappedKeyDown = false;

    // Releases first, so a key that is let go stops even while new keys are refused.
    for (auto it = held.begin(); it != held.end();)
    {
        if (! isPhysicallyDown (it->key))
        {
            live.noteOff (it->note);
            it = held.erase (it);
        }
        else
        {
            anyMappedKeyDown = true;
            ++it;
        }
    }

    if (! allowNewNotes)
        return false;

    for (auto p = juce::CharPointer_ASCII (mappedKeys); ! p.isEmpty(); ++p)
    {
        const auto key = *p;

        if (! isPhysicallyDown (key))
            continue;

        anyMappedKeyDown = true;

        if (std::any_of (held.begin(), held.end(), [key] (const HeldKey& h) { return h.key == key; }))
            continue;

        if (auto note = music::keyboardNote (key, octaveShift))
        {
            held.push_back ({ key, *note });
            live.noteOn (*note, velocity);
        }
    }

    return anyMappedKeyDown;
}

bool ComputerKeyboard::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    if (! enabled || typingIntoTextField())
        return false;

    const auto mods = key.getModifiers();

    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
        return false;

    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (! music::keyboardSemitone (c).has_value())
        return false;

    update (true);
    return true; // consumed, even on auto-repeat, so it doesn't beep or reach other handlers
}

bool ComputerKeyboard::keyStateChanged (bool isKeyDown, juce::Component*)
{
    if (! enabled)
        return false;

    const auto mods = juce::ModifierKeys::getCurrentModifiers();
    const bool allowNew = isKeyDown && ! typingIntoTextField()
                          && ! (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown());

    return update (allowNew) && allowNew;
}

bool ComputerKeyboard::isPhysicallyDown (juce::juce_wchar key) const
{
    return juce::KeyPress::isKeyCurrentlyDown (key)
        || std::find (pluginWindowKeysDown.begin(), pluginWindowKeysDown.end(), key) != pluginWindowKeysDown.end();
}

bool ComputerKeyboard::handleKeyFromPluginWindow (juce::juce_wchar key, bool isDown)
{
    key = juce::CharacterFunctions::toLowerCase (key);

    if (! music::keyboardSemitone (key).has_value())
        return false;

    const auto found = std::find (pluginWindowKeysDown.begin(), pluginWindowKeysDown.end(), key);

    if (isDown)
    {
        if (! enabled)
            return false;

        if (found == pluginWindowKeysDown.end())
            pluginWindowKeysDown.push_back (key);
    }
    else
    {
        if (found == pluginWindowKeysDown.end())
            return false; // pressed before a releaseAll(), or never taken: not ours any more

        pluginWindowKeysDown.erase (found);
    }

    update (isDown);
    return true;
}

} // namespace tune
