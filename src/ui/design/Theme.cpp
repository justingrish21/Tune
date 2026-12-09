#include "Theme.h"

namespace tune::ui
{
Theme& Theme::get()
{
    static Theme instance;
    return instance;
}

Theme::Theme()
{
    rebuild();
}

void Theme::setAppearance (Appearance a)
{
    if (a != appearance)
    {
        appearance = a;
        rebuild();
    }
}

void Theme::setAccent (Accent a)
{
    if (a != accent)
    {
        accent = a;
        rebuild();
    }
}

juce::Colour Theme::accentColour (Accent a, Appearance ap)
{
    const bool dark = ap == Appearance::dark;

    switch (a)
    {
        case Accent::blue:      return juce::Colour (0xff0a6cff);   // Daylight: the same blue in both
        case Accent::purple:    return juce::Colour (dark ? 0xff9d7bff : 0xff7a4dff);
        case Accent::pink:      return juce::Colour (dark ? 0xffff5c8a : 0xffd6336c);
        case Accent::red:       return juce::Colour (dark ? 0xffff6259 : 0xffd92d20);
        case Accent::orange:    return juce::Colour (dark ? 0xffff8a3d : 0xffc4500a);
        case Accent::yellow:    return juce::Colour (dark ? 0xffffcc33 : 0xff8a6800);
        case Accent::green:     return juce::Colour (dark ? 0xff3ccf86 : 0xff0b7f53);
        case Accent::graphite:  return juce::Colour (dark ? 0xffa1a1a8 : 0xff5d5d63);
    }

    return juce::Colour (0xff0a6cff);
}

juce::String Theme::accentName (Accent a)
{
    switch (a)
    {
        case Accent::blue:      return "Blue";
        case Accent::purple:    return "Purple";
        case Accent::pink:      return "Pink";
        case Accent::red:       return "Red";
        case Accent::orange:    return "Orange";
        case Accent::yellow:    return "Yellow";
        case Accent::green:     return "Green";
        case Accent::graphite:  return "Graphite";
    }

    return {};
}

float Theme::contrast (juce::Colour a, juce::Colour b)
{
    auto luminance = [] (juce::Colour c)
    {
        auto channel = [] (juce::uint8 v)
        {
            const auto s = v / 255.0f;
            return s <= 0.03928f ? s / 12.92f : std::pow ((s + 0.055f) / 1.055f, 2.4f);
        };

        return 0.2126f * channel (c.getRed()) + 0.7152f * channel (c.getGreen()) + 0.0722f * channel (c.getBlue());
    };

    const auto la = luminance (a), lb = luminance (b);
    return (juce::jmax (la, lb) + 0.05f) / (juce::jmin (la, lb) + 0.05f);
}

juce::Colour Theme::readableFill (juce::Colour fill, juce::Colour text, float ratio)
{
    // Darken (for light text) or lighten (for dark text) in small steps until it reads.
    const bool lightText = text.getPerceivedBrightness() > fill.getPerceivedBrightness();

    for (int i = 0; i < 40 && contrast (fill, text) < ratio; ++i)
        fill = lightText ? fill.darker (0.04f) : fill.brighter (0.04f);

    return fill;
}

void Theme::rebuild()
{
    auto& p = palette;
    const auto a = accentColour (accent, appearance);

    if (appearance == Appearance::dark)
    {
        // Daylight, after dark: the same shapes in neutral greys.
        p.window         = juce::Colour (0xff17171a);
        p.bar            = juce::Colour (0xff1f1f23);
        p.panel          = juce::Colour (0xff26262b);
        p.surface        = juce::Colour (0xff26262b);
        p.raised         = juce::Colour (0xff303036);
        p.sunken         = juce::Colour (0xff1d1d21);
        p.track          = juce::Colour (0xff38383e);
        p.control        = juce::Colour (0xff303036);
        p.controlHover   = juce::Colour (0xff3a3a41);
        p.controlPressed = juce::Colour (0xff44444c);
        p.separator      = juce::Colours::white.withAlpha (0.08f);
        p.border         = juce::Colours::white.withAlpha (0.10f);
        p.panelBorder    = juce::Colours::white.withAlpha (0.07f);
        p.textPrimary    = juce::Colour (0xfff2f2f5);
        p.textSecondary  = juce::Colour (0xffa4a4ab);
        p.textTertiary   = juce::Colour (0xff75757d);
        p.stepOff        = juce::Colour (0xff333339);
        p.stepOffAlt     = juce::Colour (0xff3c3c43);
        p.keyWhite       = juce::Colour (0xffd9d9de);
        p.keyBlack       = juce::Colour (0xff121214);
        p.keyLine        = juce::Colour (0xffa8a8ae);
        p.keyText        = juce::Colour (0xff4a4a50);
        p.keyTextOnBlack = juce::Colour (0xffd9d9de);
        p.record         = juce::Colour (0xffff453a);
        p.shadow         = juce::Colours::black;
        p.success        = juce::Colour (0xff34c759);
        p.warning        = juce::Colour (0xffffd60a);
        p.danger         = juce::Colour (0xffff453a);
        p.accentSubtle   = a.withAlpha (0.20f);
        p.accentHover    = a.brighter (0.12f);
    }
    else
    {
        p.window         = juce::Colour (0xffe9e9ee);
        p.bar            = juce::Colour (0xfff7f7f9);
        p.panel          = juce::Colour (0xffffffff);
        p.surface        = juce::Colour (0xffffffff);
        p.raised         = juce::Colour (0xffffffff);
        p.sunken         = juce::Colour (0xfff2f2f5);
        p.track          = juce::Colour (0xffe3e3e8);
        p.control        = juce::Colour (0xffffffff);
        p.controlHover   = juce::Colour (0xfff2f2f5);
        p.controlPressed = juce::Colour (0xffe9e9ee);
        p.separator      = juce::Colours::black.withAlpha (0.07f);
        p.border         = juce::Colours::black.withAlpha (0.10f);
        p.panelBorder    = juce::Colours::black.withAlpha (0.06f);
        p.textPrimary    = juce::Colour (0xff1d1d1f);
        p.textSecondary  = juce::Colour (0xff68686e);   // #6A6A70 by a hair: 4.5:1 on the #E9E9EE wells too
        p.textTertiary   = juce::Colour (0xff98989e);
        p.stepOff        = juce::Colour (0xffededf1);
        p.stepOffAlt     = juce::Colour (0xffe2e2e8);
        p.keyWhite       = juce::Colour (0xffffffff);
        p.keyBlack       = juce::Colour (0xff2a2a2e);
        p.keyLine        = juce::Colour (0xffd4d4da);
        p.keyText        = juce::Colour (0xff68686e);
        p.keyTextOnBlack = juce::Colour (0xfff2f2f5);
        p.record         = juce::Colour (0xffff453a);
        p.shadow         = juce::Colours::black;
        p.success        = juce::Colour (0xff34c759);
        p.warning        = juce::Colour (0xffff9f0a);
        p.danger         = juce::Colour (0xffd92d20);
        p.accentSubtle   = a.withAlpha (0.09f);
        p.accentHover    = a.darker (0.12f);
    }

    p.accent       = a;
    p.textOnAccent = contrast (juce::Colours::white, a) >= 4.5f ? juce::Colours::white : juce::Colour (0xff1d1d1f);
    p.meterLow     = juce::Colour (0xff34c759);
    p.meterMid     = juce::Colour (0xffffcc00);
    p.meterHigh    = juce::Colour (0xffff453a);

    sendChangeMessage();
}

} // namespace tune::ui
