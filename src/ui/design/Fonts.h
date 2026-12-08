#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui::fonts
{
/** Inter for the UI, JetBrains Mono for numbers; both bundled (SIL Open Font License). */
juce::Typeface::Ptr regularTypeface();
juce::Typeface::Ptr mediumTypeface();
juce::Typeface::Ptr semiboldTypeface();
juce::Typeface::Ptr monoTypeface();
juce::Typeface::Ptr monoMediumTypeface();

juce::Font regular (float height);
juce::Font medium (float height);
juce::Font semibold (float height);

/** JetBrains Mono, for every number: positions, BPM, route numbers, dB, CPU, keys. */
juce::Font mono (float height);
juce::Font monoMedium (float height);

/** Type scale (heights in px). */
inline constexpr float caption = 11.0f;
inline constexpr float body = 13.0f;
inline constexpr float title = 15.0f;
inline constexpr float display = 20.0f;

/**
    Draws text with every digit in a cell of the same width, so changing numbers
    (play position, BPM, CPU) don't jitter. JetBrains Mono's digits already are; this keeps
    Inter text with numbers steady too.
*/
void drawTabular (juce::Graphics&, const juce::String& text, const juce::Font&,
                  juce::Rectangle<float> area, juce::Justification);

/** Width drawTabular will use for the text. */
float tabularWidth (const juce::String& text, const juce::Font&);

} // namespace tune::ui::fonts
