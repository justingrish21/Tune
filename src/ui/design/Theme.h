#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/** Every colour the UI uses. Components never hard-code colours; they read these. */
struct Palette
{
    juce::Colour window;          ///< Main window background (behind panels)
    juce::Colour panel;           ///< Sidebars and bars
    juce::Colour surface;         ///< Content areas, list rows
    juce::Colour raised;          ///< Cards, popovers, menus
    juce::Colour sunken;          ///< Wells: meters, text fields, knob tracks
    juce::Colour control;         ///< Button and field fill
    juce::Colour controlHover;
    juce::Colour controlPressed;
    juce::Colour separator;       ///< Hairlines between areas
    juce::Colour border;          ///< Outlines of controls
    juce::Colour textPrimary;
    juce::Colour textSecondary;
    juce::Colour textTertiary;
    juce::Colour textOnAccent;
    juce::Colour accent;
    juce::Colour accentHover;
    juce::Colour accentSubtle;    ///< Selection backgrounds
    juce::Colour success, warning, danger;
    juce::Colour meterLow, meterMid, meterHigh;
    juce::Colour shadow;
};

enum class Appearance { dark, light };

enum class Accent { blue, purple, pink, red, orange, yellow, green, graphite };

/**
    The active appearance and accent. Changing either rebuilds the palette and notifies
    listeners (the LookAndFeel and every open window repaint).
*/
class Theme  : public juce::ChangeBroadcaster
{
public:
    static Theme& get();

    const Palette& colours() const noexcept     { return palette; }
    Appearance getAppearance() const noexcept   { return appearance; }
    Accent getAccent() const noexcept           { return accent; }

    void setAppearance (Appearance);
    void setAccent (Accent);

    static juce::Colour accentColour (Accent, Appearance);
    static juce::String accentName (Accent);
    static constexpr Accent allAccents[] = { Accent::blue, Accent::purple, Accent::pink, Accent::red,
                                             Accent::orange, Accent::yellow, Accent::green, Accent::graphite };

private:
    Theme();
    void rebuild();

    Appearance appearance = Appearance::dark;
    Accent accent = Accent::blue;
    Palette palette;
};

inline const Palette& colours()     { return Theme::get().colours(); }

/** Spacing, sizes and radii on a 4 pt grid. */
namespace metrics
{
    inline constexpr int xs = 4, s = 8, m = 12, l = 16, xl = 24;
    inline constexpr float radiusSmall = 4.0f, radius = 6.0f, radiusLarge = 10.0f;
    inline constexpr int transportHeight = 56;
    inline constexpr int controlHeight = 28;
    inline constexpr int rowHeight = 48;
    inline constexpr int browserWidth = 264;
    inline constexpr int inspectorWidth = 300;
}

} // namespace tune::ui
