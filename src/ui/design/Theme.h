#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/** Every colour the UI uses. Components never hard-code colours; they read these. */
struct Palette
{
    juce::Colour window;          ///< Main window background (behind the floating panels)
    juce::Colour bar;             ///< The top bar and the status bar
    juce::Colour panel;           ///< Floating panels (the panes, browser, inspector)
    juce::Colour surface;         ///< Content areas, list rows (inside panels)
    juce::Colour raised;          ///< Popovers, menus, transport buttons
    juce::Colour sunken;          ///< Recessed readouts and wells: fields, effect lists
    juce::Colour track;           ///< Meter and fader tracks, knob arcs' background
    juce::Colour control;         ///< Button and field fill
    juce::Colour controlHover;
    juce::Colour controlPressed;
    juce::Colour separator;       ///< Divider lines
    juce::Colour border;          ///< Outlines of controls
    juce::Colour panelBorder;     ///< The hairline around floating panels
    juce::Colour textPrimary;
    juce::Colour textSecondary;
    juce::Colour textTertiary;    ///< Placeholders and disabled text only
    juce::Colour textOnAccent;
    juce::Colour accent;
    juce::Colour accentHover;
    juce::Colour accentSubtle;    ///< Selection tint
    juce::Colour stepOff, stepOffAlt;   ///< Unlit steps, alternating per beat
    juce::Colour record;
    juce::Colour keyWhite, keyBlack, keyLine, keyText, keyTextOnBlack;   ///< The piano roll's keyboard
    juce::Colour success, warning, danger;
    juce::Colour meterLow, meterMid, meterHigh;
    juce::Colour shadow;          ///< Base colour of panel and control shadows
};

enum class Appearance { dark, light };

enum class Accent { blue, purple, pink, red, orange, yellow, green, graphite };

/**
    The active appearance and accent. Changing either rebuilds the palette and notifies
    listeners (the LookAndFeel and every open window repaint).

    The look is "Daylight": white floating panels on a light grey window, pill-shaped
    controls, one blue accent. Dark mode is the same layout in dark neutral greys.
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

    /// WCAG contrast ratio of two opaque colours (1 to 21).
    static float contrast (juce::Colour, juce::Colour);
    /// The fill, darkened (or lightened) just enough for text on it to reach the ratio: the
    /// clip name strips, which wear the channel colour with white text.
    static juce::Colour readableFill (juce::Colour fill, juce::Colour text, float ratio = 4.5f);

private:
    Theme();
    void rebuild();

    Appearance appearance = Appearance::light;
    Accent accent = Accent::blue;
    Palette palette;
};

inline const Palette& colours()     { return Theme::get().colours(); }

/** Spacing, sizes and radii on a 4 pt grid. */
namespace metrics
{
    inline constexpr int xs = 4, s = 8, m = 12, l = 16, xl = 24;
    inline constexpr float radiusSmall = 4.0f, radius = 6.0f, radiusLarge = 10.0f;
    inline constexpr float panelRadius = 16.0f;    ///< Floating panels
    inline constexpr float wellRadius = 10.0f;     ///< Recessed readouts and wells
    inline constexpr float stepRadius = 6.0f;      ///< Channel rack steps
    inline constexpr float clipRadius = 10.0f;     ///< Playlist clips
    inline constexpr int panelGap = 10;            ///< Between floating panels and the window edge
    inline constexpr int paneHeaderHeight = 40;    ///< Title, tools, full-screen button
    inline constexpr int transportHeight = 60;
    inline constexpr int statusHeight = 28;
    inline constexpr int controlHeight = 28;
    inline constexpr int rowHeight = 48;
    inline constexpr int browserWidth = 264;
    inline constexpr int inspectorWidth = 300;
}

/** Motion: hovers, panels showing and hiding, full screen. Never while playing. */
namespace motion
{
    inline constexpr double fastSeconds = 0.12, normalSeconds = 0.18;
    /// Ease-out (cubic) of t in [0, 1].
    inline float easeOut (float t)   { t = juce::jlimit (0.0f, 1.0f, t); return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }
}

} // namespace tune::ui
