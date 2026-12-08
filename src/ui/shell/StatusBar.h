#pragma once

#include "app/Session.h"
#include "app/ComputerKeyboard.h"

namespace tune::ui
{
/**
    The strip along the bottom: what's playing and what the computer keyboard plays (click it
    to turn the typing keyboard on or off) on the left; plugin scan progress and the audio
    device's sample rate, buffer and latency on the right.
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
    juce::String playingText, deviceText, deviceName, keyboardText, scanText, flashText;
    juce::uint32 flashUntil = 0;
    int playState = 0;   // stopped, playing, recording
    juce::Rectangle<int> keyboardArea, deviceArea;

    void timerCallback() override;
    void update();
};

} // namespace tune::ui
