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
        case Accent::blue:      return juce::Colour (dark ? 0xff0a84ff : 0xff007aff);
        case Accent::purple:    return juce::Colour (dark ? 0xffbf5af2 : 0xffaf52de);
        case Accent::pink:      return juce::Colour (dark ? 0xffff375f : 0xffff2d55);
        case Accent::red:       return juce::Colour (dark ? 0xffff453a : 0xffff3b30);
        case Accent::orange:    return juce::Colour (dark ? 0xffff9f0a : 0xffff9500);
        case Accent::yellow:    return juce::Colour (dark ? 0xffffd60a : 0xffffcc00);
        case Accent::green:     return juce::Colour (dark ? 0xff30d158 : 0xff34c759);
        case Accent::graphite:  return juce::Colour (dark ? 0xff98989d : 0xff8e8e93);
    }

    return juce::Colour (0xff0a84ff);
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

void Theme::rebuild()
{
    auto& p = palette;
    const auto a = accentColour (accent, appearance);

    if (appearance == Appearance::dark)
    {
        p.window         = juce::Colour (0xff151517);
        p.panel          = juce::Colour (0xff1d1d20);
        p.surface        = juce::Colour (0xff232327);
        p.raised         = juce::Colour (0xff2c2c31);
        p.sunken         = juce::Colour (0xff111113);
        p.control        = juce::Colour (0xff36363c);
        p.controlHover   = juce::Colour (0xff414148);
        p.controlPressed = juce::Colour (0xff4c4c54);
        p.separator      = juce::Colours::white.withAlpha (0.07f);
        p.border         = juce::Colours::white.withAlpha (0.10f);
        p.textPrimary    = juce::Colour (0xfff2f2f5);
        p.textSecondary  = juce::Colour (0xffa3a3ab);
        p.textTertiary   = juce::Colour (0xff6c6c74);
        p.shadow         = juce::Colours::black.withAlpha (0.45f);
        p.success        = juce::Colour (0xff30d158);
        p.warning        = juce::Colour (0xffffd60a);
        p.danger         = juce::Colour (0xffff453a);
        p.accentSubtle   = a.withAlpha (0.22f);
        p.accentHover    = a.brighter (0.15f);
    }
    else
    {
        p.window         = juce::Colour (0xffe6e6e9);
        p.panel          = juce::Colour (0xfff2f2f4);
        p.surface        = juce::Colour (0xfffbfbfc);
        p.raised         = juce::Colour (0xffffffff);
        p.sunken         = juce::Colour (0xffdedee2);
        p.control        = juce::Colour (0xffe4e4e8);
        p.controlHover   = juce::Colour (0xffd9d9de);
        p.controlPressed = juce::Colour (0xffcdcdd3);
        p.separator      = juce::Colours::black.withAlpha (0.08f);
        p.border         = juce::Colours::black.withAlpha (0.12f);
        p.textPrimary    = juce::Colour (0xff1d1d1f);
        p.textSecondary  = juce::Colour (0xff6e6e73);
        p.textTertiary   = juce::Colour (0xffa1a1a6);
        p.shadow         = juce::Colours::black.withAlpha (0.18f);
        p.success        = juce::Colour (0xff34c759);
        p.warning        = juce::Colour (0xffff9f0a);
        p.danger         = juce::Colour (0xffff3b30);
        p.accentSubtle   = a.withAlpha (0.16f);
        p.accentHover    = a.darker (0.12f);
    }

    p.accent      = a;
    p.textOnAccent = a.getPerceivedBrightness() > 0.7f ? juce::Colour (0xff1d1d1f) : juce::Colours::white;
    p.meterLow    = p.success;
    p.meterMid    = juce::Colour (0xffffd60a);
    p.meterHigh   = p.danger;

    sendChangeMessage();
}

} // namespace tune::ui
