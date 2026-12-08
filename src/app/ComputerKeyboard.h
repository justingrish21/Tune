#pragma once

#include "engine/LiveInput.h"

namespace tune
{
/**
    Plays the selected channel from the computer keyboard (two piano rows, see
    music::keyboardSemitone). Attach it as a KeyListener to the main window; PluginWindowKeys feeds it the keys
    typed into plugin windows.

    Key-up events aren't reliable across platforms, so like JUCE's MidiKeyboardComponent it
    polls which mapped keys are physically down whenever the key state changes.
    Keys typed into a text field are never played.
*/
class ComputerKeyboard  : public juce::KeyListener
{
public:
    ComputerKeyboard (LiveInput&, juce::PropertiesFile& settings);
    ~ComputerKeyboard() override;

    bool isEnabled() const noexcept         { return enabled; }
    void setEnabled (bool);

    int getOctaveShift() const noexcept     { return octaveShift; }
    void setOctaveShift (int);

    /// Lowest and highest notes the keys currently play, e.g. "C4 – E6".
    juce::String describeRange() const;

    /// Names of the notes being held right now ("C5 E5 G5"), empty if none.
    juce::String describeHeldNotes() const;

    /// Releases every held note (focus lost, window deactivated, channel changed).
    void releaseAll();

    /// A key pressed or released while a plugin window is in front (see PluginWindowKeys).
    /// Plays or releases it if it is one of the keyboard's keys; returns true if it was.
    bool handleKeyFromPluginWindow (juce::juce_wchar key, bool isDown);

    std::function<void()> onStateChanged;

    bool keyPressed (const juce::KeyPress&, juce::Component*) override;
    bool keyStateChanged (bool isKeyDown, juce::Component*) override;

private:
    LiveInput& live;
    juce::PropertiesFile& settings;
    bool enabled = true;
    int octaveShift = 0;

    struct HeldKey { juce::juce_wchar key; int note; };
    std::vector<HeldKey> held;
    std::vector<juce::juce_wchar> pluginWindowKeysDown; // JUCE never sees these keys

    bool update (bool allowNewNotes);
    bool isPhysicallyDown (juce::juce_wchar) const;
    static bool typingIntoTextField();
};

} // namespace tune
