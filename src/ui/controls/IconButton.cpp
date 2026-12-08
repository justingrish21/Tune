#include "IconButton.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"
#include "ui/design/PanelChrome.h"

namespace tune::ui
{
IconButton::IconButton (const juce::String& iconName, const juce::String& tooltip, Style s)
    : juce::Button (tooltip), icon (iconName), style (s)
{
    setTooltip (tooltip);
    // Keyboard focus stays with the main window so shortcuts and the computer keyboard keep working.
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void IconButton::setIcon (const juce::String& name)     { if (name != icon)  { icon = name;  repaint(); } }
void IconButton::setLabel (const juce::String& newLabel) { if (newLabel != label) { label = newLabel; repaint(); } }
void IconButton::setStyle (Style s)                     { if (s != style)    { style = s;    repaint(); } }

int IconButton::getIdealWidth (int height) const
{
    if (label.isEmpty())
        return height;

    // Mirrors the layout in paintButton, plus a little slack so the label never gets an ellipsis.
    const auto iconSize = juce::jlimit (12.0f, 20.0f, (float) height * 0.55f);
    const auto labelWidth = juce::GlyphArrangement::getStringWidth (fonts::medium (fonts::body), label);
    return (int) std::ceil (2.0f * (float) metrics::s + labelWidth + 4.0f
                              + (icon.isEmpty() ? 0.0f : iconSize + (float) metrics::s * 0.75f));
}

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& c = colours();
    auto r = getLocalBounds().toFloat();
    const bool on = getToggleState();
    const bool enabled = isEnabled();

    juce::Colour fill = juce::Colours::transparentBlack;
    juce::Colour fg = highlighted ? c.textPrimary : c.textSecondary;

    switch (style)
    {
        case Style::plain:
            if (down)               fill = c.controlPressed;
            else if (highlighted)   fill = c.controlHover;
            if (on)                 fg = onColour.value_or (c.accent);
            break;

        case Style::filled:
            fill = down ? c.controlPressed : highlighted ? c.controlHover : c.control;
            fg = on ? onColour.value_or (c.accent) : c.textPrimary;
            break;

        case Style::accent:
        case Style::roundAccent:
            fill = down ? c.accent.darker (0.15f) : highlighted ? c.accentHover : c.accent;
            fg = c.textOnAccent;
            break;

        case Style::round:
            fill = down ? c.controlPressed : highlighted ? c.controlHover : c.control;
            fg = on ? onColour.value_or (c.accent) : c.textPrimary;
            break;
    }

    if (iconColour.has_value() && style != Style::accent && style != Style::roundAccent)
        fg = *iconColour;

    if (! enabled)
    {
        fill = fill.withMultipliedAlpha (0.5f);
        fg = c.textTertiary;
    }

    if (style == Style::round || style == Style::roundAccent)
    {
        // Transport buttons: circles with a small shadow (and a hairline on the white ones).
        const auto circle = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()),
                                                     juce::jmin (r.getWidth(), r.getHeight())).reduced (1.5f);
        chrome::drawSmallShadow (g, circle, circle.getHeight() * 0.5f);
        g.setColour (fill);
        g.fillEllipse (circle);

        if (style == Style::round)
        {
            g.setColour (c.border);
            g.drawEllipse (circle.reduced (0.5f), 1.0f);
        }

        // On (playing, recording): a ring in the accent colour.
        if (on && style == Style::round)
        {
            g.setColour (onColour.value_or (c.accent));
            g.drawEllipse (circle.reduced (0.75f), 1.5f);
        }

        if (icon.isNotEmpty())
        {
            const auto iconSize = juce::jlimit (12.0f, 18.0f, circle.getHeight() * 0.42f);
            icons::draw (g, icon, circle.withSizeKeepingCentre (iconSize, iconSize), fg);
        }

        return;
    }

    if (! fill.isTransparent())
    {
        g.setColour (fill);
        // Labelled buttons are pills; icon-only ones rounded squares.
        g.fillRoundedRectangle (r, label.isEmpty() ? metrics::radius : r.getHeight() * 0.5f);
    }

    const auto iconSize = juce::jlimit (12.0f, 20.0f, r.getHeight() * 0.55f);

    if (label.isEmpty())
    {
        if (icon.isNotEmpty())
            icons::draw (g, icon, r.withSizeKeepingCentre (iconSize, iconSize), fg);
        return;
    }

    auto content = r.reduced ((float) metrics::s, 0.0f);

    if (icon.isNotEmpty())
    {
        icons::draw (g, icon, content.removeFromLeft (iconSize).withSizeKeepingCentre (iconSize, iconSize), fg);
        content.removeFromLeft ((float) metrics::s * 0.75f);
    }

    g.setColour (fg);
    g.setFont (fonts::medium (fonts::body));
    g.drawText (label, content, juce::Justification::centredLeft, true);
}

} // namespace tune::ui
