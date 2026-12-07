#pragma once

#include "app/Session.h"
#include "app/ComputerKeyboard.h"

namespace tune::ui
{
/**
    The strip along the bottom: project save state, plugin scan progress, the audio device,
    and what the computer keyboard is playing (click it to turn the typing keyboard on or off).
*/
class StatusBar  : public juce::Component,
                   public juce::TooltipClient,
                   private juce::Timer
{
public:
    StatusBar (Session&, ComputerKeyboard&);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    /// Shows a short message on the left for a few seconds ("Saved", "Can't add effect...").
    void flash (const juce::String& message);

private:
    Session& session;
    ComputerKeyboard& keyboard;
    juce::String projectText, deviceText, keyboardText, scanText, flashText;
    juce::uint32 flashUntil = 0;
    bool edited = false;
    juce::Rectangle<int> keyboardArea;

    void timerCallback() override;
    void update();
};

} // namespace tune::ui
