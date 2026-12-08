#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/**
    A menu of colour swatches (the project palette), with the current one ticked; picking
    one calls onPick with it. Every menu that sets a colour (channels, patterns, inserts)
    uses this one, so its items are always pickable.
*/
juce::PopupMenu makeColourMenu (juce::Colour current, std::function<void (juce::Colour)> onPick);

} // namespace tune::ui
