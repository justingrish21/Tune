#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/**
    The small value readout that appears above a knob or fader while it is hovered or
    dragged. One bubble per window; controls call show() and hide().
*/
class ReadoutBubble  : public juce::Component
{
public:
    static void show (juce::Component& control, const juce::String& text);
    static void hide (juce::Component& control);

    void paint (juce::Graphics&) override;

private:
    juce::String text;
    juce::Component::SafePointer<juce::Component> owner;

    static ReadoutBubble* findOrCreate (juce::Component& control);
};

} // namespace tune::ui
