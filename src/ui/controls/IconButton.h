#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/**
    A borderless button showing a Lucide icon and optionally a text label.
    As a toggle it lights up in the accent colour when on.
*/
class IconButton  : public juce::Button
{
public:
    enum class Style
    {
        plain,      ///< Icon only; background appears on hover
        filled,     ///< Control-coloured background, like a toolbar button
        accent      ///< Accent background (primary action / "on" state)
    };

    IconButton (const juce::String& iconName, const juce::String& tooltip, Style = Style::plain);

    void setIcon (const juce::String& iconName);
    void setLabel (const juce::String&);
    void setStyle (Style);

    /// Colour for the icon when the toggle is on (defaults to the accent).
    void setOnColour (std::optional<juce::Colour> c)   { onColour = c; repaint(); }

    /// Width that fits the icon and label at the given height.
    int getIdealWidth (int height) const;

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::String icon, label;
    Style style;
    std::optional<juce::Colour> onColour;
};

} // namespace tune::ui
