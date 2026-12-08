#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/**
    A slim fader, horizontal or vertical. Drag the cap or click the track (Shift for fine),
    scroll, or double-click to reset. Shows its value in a readout bubble while hovered or dragged.
    Values are normalised 0..1 positions; the owner maps them to dB.
*/
class Fader  : public juce::Component,
               public juce::SettableTooltipClient
{
public:
    explicit Fader (bool vertical = false);

    std::function<float()> getValue;                ///< 0..1 position
    std::function<void (float)> setValue;
    std::function<juce::String (float)> format;
    std::function<void()> onEditStart;
    /// Right-click: the menu for the parameter it moves (automation, MIDI learn). See ParameterMenu.h.
    std::function<void()> onPopupMenu;

    float defaultValue = 0.75f;

    void refresh();

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    const bool vertical;
    float shown = 0.75f, dragStart = 0.0f;
    bool dragging = false;
    juce::uint32 lastWheelTime = 0;

    juce::Rectangle<float> trackArea() const;
    float positionFor (juce::Point<float>) const;
    void apply (float);
    void updateReadout();
};

} // namespace tune::ui
