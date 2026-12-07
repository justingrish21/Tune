#pragma once

#include "engine/LiveInput.h"

namespace tune
{
/**
    Plays the selected channel from the computer keyboard (two piano rows, see
    music::keyboardSemitone). Attach it as a KeyListener to the main window's content.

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

    bool update (bool allowNewNotes);
    static bool typingIntoTextField();
};

} // namespace tune
