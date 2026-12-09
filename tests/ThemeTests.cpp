#include "TestHelpers.h"
#include "engine/Project.h"
#include "ui/design/Theme.h"

using tune::ui::Theme;
using tune::ui::Appearance;

namespace
{
    /// Sets an appearance for one test and puts the old one back.
    struct ScopedAppearance
    {
        explicit ScopedAppearance (Appearance a) : old (Theme::get().getAppearance())  { Theme::get().setAppearance (a); }
        ~ScopedAppearance()  { Theme::get().setAppearance (old); }
        Appearance old;
    };
}

TEST_CASE ("Daylight's light palette uses the design tokens", "[theme]")
{
    ScopedAppearance scoped (Appearance::light);
    const auto& c = Theme::get().colours();

    CHECK (c.window == juce::Colour (0xffe9e9ee));
    CHECK (c.bar == juce::Colour (0xfff7f7f9));
    CHECK (c.panel == juce::Colour (0xffffffff));
    CHECK (c.sunken == juce::Colour (0xfff2f2f5));
    CHECK (c.track == juce::Colour (0xffe3e3e8));
    CHECK (c.textPrimary == juce::Colour (0xff1d1d1f));
    CHECK (c.textSecondary == juce::Colour (0xff68686e));   // the spec's #6A6A70, two steps darker for 4.5:1 on #E9E9EE
    CHECK (c.stepOff == juce::Colour (0xffededf1));
    CHECK (c.stepOffAlt == juce::Colour (0xffe2e2e8));
    CHECK (c.record == juce::Colour (0xffff453a));
    CHECK (c.meterLow == juce::Colour (0xff34c759));
    CHECK (Theme::accentColour (tune::ui::Accent::blue, Appearance::light) == juce::Colour (0xff0a6cff));
    CHECK (Theme::accentColour (tune::ui::Accent::blue, Appearance::dark) == juce::Colour (0xff0a6cff));
}

TEST_CASE ("Text reaches 4.5:1 contrast on every background, in both themes", "[theme]")
{
    for (auto appearance : { Appearance::light, Appearance::dark })
    {
        ScopedAppearance scoped (appearance);
        const auto& c = Theme::get().colours();

        for (auto background : { c.window, c.bar, c.panel, c.surface, c.raised, c.sunken, c.control, c.controlHover })
        {
            INFO ("appearance " << (appearance == Appearance::dark ? "dark" : "light")
                  << ", background " << background.toDisplayString (false));
            CHECK (Theme::contrast (c.textPrimary, background) >= 4.5f);
            CHECK (Theme::contrast (c.textSecondary, background) >= 4.5f);
        }

        // The selected row's blue tint, over a panel.
        const auto tinted = c.panel.overlaidWith (c.accentSubtle);
        CHECK (Theme::contrast (c.textPrimary, tinted) >= 4.5f);
        CHECK (Theme::contrast (c.textSecondary, tinted) >= 4.5f);

        // The focused list selection (browsers) is the same tint a little stronger.
        const auto focusedTint = c.panel.overlaidWith (c.accentSubtle.withMultipliedAlpha (1.4f));
        CHECK (Theme::contrast (c.textPrimary, focusedTint) >= 4.5f);
        CHECK (Theme::contrast (c.textSecondary, focusedTint) >= 4.5f);

        // Piano roll key labels: dark text on white keys, light text on black keys.
        CHECK (Theme::contrast (c.keyText, c.keyWhite) >= 4.5f);
        CHECK (Theme::contrast (c.keyTextOnBlack, c.keyBlack) >= 4.5f);

        // White on the accent (Play, primary buttons) in every accent colour.
        for (auto accent : Theme::allAccents)
        {
            const auto a = Theme::accentColour (accent, appearance);
            const auto onAccent = Theme::contrast (juce::Colours::white, a) >= 4.5f ? juce::Colours::white : juce::Colour (0xff1d1d1f);
            INFO ("accent " << Theme::accentName (accent));
            CHECK (Theme::contrast (onAccent, a) >= 4.5f);
        }
    }
}

TEST_CASE ("Clip name strips keep white text readable on every channel colour", "[theme]")
{
    for (auto colour : tune::Project::getChannelPalette())
    {
        const auto strip = Theme::readableFill (colour, juce::Colours::white);
        INFO ("channel colour " << colour.toDisplayString (false) << " -> strip " << strip.toDisplayString (false));
        CHECK (Theme::contrast (juce::Colours::white, strip) >= 4.5f);
        // Only as much darker as it takes: the hue is still recognisably the channel's.
        CHECK (std::abs (strip.getHue() - colour.getHue()) < 0.02f);
    }
}
