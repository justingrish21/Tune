#include "Fonts.h"
#include "TuneBinaryData.h"

namespace tune::ui::fonts
{
namespace
{
    juce::Typeface::Ptr load (const char* originalFilename)
    {
        for (int i = 0; i < TuneBinaryData::namedResourceListSize; ++i)
        {
            if (juce::String (TuneBinaryData::originalFilenames[i]) == originalFilename)
            {
                int size = 0;
                if (auto* data = TuneBinaryData::getNamedResource (TuneBinaryData::namedResourceList[i], size))
                    return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
            }
        }

        jassertfalse; // font missing from the binary data
        return {};
    }

    juce::Font make (juce::Typeface::Ptr t, float height)
    {
        return t != nullptr ? juce::Font (juce::FontOptions (t).withHeight (height))
                            : juce::Font (juce::FontOptions (height));
    }

    float digitWidth (const juce::Font& font)
    {
        return juce::GlyphArrangement::getStringWidth (font, "0");
    }
}

juce::Typeface::Ptr regularTypeface()   { static auto t = load ("Inter-Regular.ttf");  return t; }
juce::Typeface::Ptr mediumTypeface()    { static auto t = load ("Inter-Medium.ttf");   return t; }
juce::Typeface::Ptr semiboldTypeface()  { static auto t = load ("Inter-SemiBold.ttf"); return t; }

juce::Typeface::Ptr monoTypeface()       { static auto t = load ("JetBrainsMono-Regular.ttf"); return t; }
juce::Typeface::Ptr monoMediumTypeface() { static auto t = load ("JetBrainsMono-Medium.ttf");  return t; }

juce::Font regular (float h)    { return make (regularTypeface(), h); }
juce::Font medium (float h)     { return make (mediumTypeface(), h); }
juce::Font semibold (float h)   { return make (semiboldTypeface(), h); }
juce::Font mono (float h)       { return make (monoTypeface(), h); }
juce::Font monoMedium (float h) { return make (monoMediumTypeface(), h); }

float tabularWidth (const juce::String& text, const juce::Font& font)
{
    const auto cell = digitWidth (font);
    float w = 0.0f;

    for (auto c : text)
        w += juce::CharacterFunctions::isDigit (c) ? cell
                                                   : juce::GlyphArrangement::getStringWidth (font, juce::String::charToString (c));
    return w;
}

void drawTabular (juce::Graphics& g, const juce::String& text, const juce::Font& font,
                  juce::Rectangle<float> area, juce::Justification just)
{
    const auto cell = digitWidth (font);
    const auto total = tabularWidth (text, font);

    float x = area.getX();
    if (just.testFlags (juce::Justification::horizontallyCentred))  x = area.getCentreX() - total * 0.5f;
    else if (just.testFlags (juce::Justification::right))           x = area.getRight() - total;

    g.setFont (font);

    // drawSingleLineText never drops a glyph that is a fraction wider than its cell
    // (drawText curtails it), so position each glyph by hand.
    const auto baseline = area.getCentreY() + (font.getAscent() - font.getDescent()) * 0.5f;

    for (auto c : text)
    {
        const auto s = juce::String::charToString (c);
        const auto glyphW = juce::GlyphArrangement::getStringWidth (font, s);
        const auto w = juce::CharacterFunctions::isDigit (c) ? cell : glyphW;
        g.drawSingleLineText (s, juce::roundToInt (x + (w - glyphW) * 0.5f), juce::roundToInt (baseline));
        x += w;
    }
}

} // namespace tune::ui::fonts
