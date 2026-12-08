#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui::icons
{
/**
    Draws one of the bundled Lucide icons (resources/icons, ISC license), e.g. "play".
    Icons are parsed once and cached per colour, so painting them is cheap.
*/
void draw (juce::Graphics&, const juce::String& name, juce::Rectangle<float> area, juce::Colour);

bool exists (const juce::String& name);

/// Tune's app icon (resources/AppIcon.svg), for the About window.
std::unique_ptr<juce::Drawable> createAppIcon();

} // namespace tune::ui::icons
