#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/**
    A minimal rotary knob. Drag up/down (Shift for fine), scroll, or double-click to reset.
    Shows its value in a readout bubble while hovered or dragged.
    Values are normalised 0..1; the owner converts to and from real units.
*/
class Knob  : public juce::Component,
              public juce::SettableTooltipClient
{
public:
    Knob();

    std::function<float()> getValue;                ///< 0..1
    std::function<void (float)> setValue;           ///< 0..1
    std::function<juce::String (float)> format;     ///< Readout text for a 0..1 value
    std::function<void()> onEditStart;              ///< Start of a drag/scroll/reset: begin an undo step
    /// Right-click: the menu for the parameter it moves (automation, MIDI learn). See ParameterMenu.h.
    std::function<void()> onPopupMenu;

    float defaultValue = 0.5f;
    /// Draw the value arc from the centre (pan) instead of from the start (gain).
    bool bipolar = false;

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
    float shown = 0.5f, dragStart = 0.0f;
    bool dragging = false;
    juce::uint32 lastWheelTime = 0;

    void apply (float);
    void updateReadout();
};

} // namespace tune::ui
