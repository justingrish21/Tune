#include "Fader.h"
#include "ReadoutBubble.h"
#include "ui/design/Theme.h"

namespace tune::ui
{
static constexpr float capLength = 10.0f;

Fader::Fader (bool isVertical) : vertical (isVertical)
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void Fader::refresh()
{
    if (getValue && ! dragging)
    {
        const auto v = getValue();

        if (v != shown)
        {
            shown = v;
            repaint();

            if (isMouseOver())
                updateReadout();
        }
    }
}

juce::Rectangle<float> Fader::trackArea() const
{
    auto r = getLocalBounds().toFloat();
    return vertical ? r.reduced (0.0f, capLength * 0.5f) : r.reduced (capLength * 0.5f, 0.0f);
}

float Fader::positionFor (juce::Point<float> p) const
{
    auto t = trackArea();
    return vertical ? 1.0f - (p.y - t.getY()) / t.getHeight()
                    : (p.x - t.getX()) / t.getWidth();
}

void Fader::apply (float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);

    if (v != shown)
    {
        shown = v;
        if (setValue)
            setValue (v);
        repaint();
    }

    updateReadout();
}

void Fader::updateReadout()
{
    if (format)
        ReadoutBubble::show (*this, format (shown));
}

void Fader::paint (juce::Graphics& g)
{
    const auto& c = colours();
    const auto t = trackArea();
    const bool hot = isMouseOver() || dragging;
    const float thickness = 4.0f;

    auto groove = vertical ? t.withSizeKeepingCentre (thickness, t.getHeight())
                           : t.withSizeKeepingCentre (t.getWidth(), thickness);
    g.setColour (c.sunken);
    g.fillRoundedRectangle (groove, thickness * 0.5f);

    auto filled = vertical ? groove.withTop (groove.getBottom() - groove.getHeight() * shown)
                           : groove.withWidth (groove.getWidth() * shown);
    g.setColour (hot ? c.accentHover : c.accent);
    g.fillRoundedRectangle (filled, thickness * 0.5f);

    // Cap
    const auto across = vertical ? (float) getWidth() : (float) getHeight();
    const auto capAcross = juce::jmin (across, 18.0f);
    juce::Rectangle<float> cap = vertical
        ? juce::Rectangle<float> (capAcross, capLength).withCentre ({ t.getCentreX(), t.getBottom() - t.getHeight() * shown })
        : juce::Rectangle<float> (capLength, capAcross).withCentre ({ t.getX() + t.getWidth() * shown, t.getCentreY() });

    g.setColour (c.shadow);
    g.fillRoundedRectangle (cap.translated (0.0f, 1.0f), 3.0f);
    g.setColour (hot ? juce::Colours::white : c.textPrimary.interpolatedWith (c.control, 0.15f));
    g.fillRoundedRectangle (cap, 3.0f);
}

void Fader::mouseEnter (const juce::MouseEvent&)  { repaint(); updateReadout(); }
void Fader::mouseExit (const juce::MouseEvent&)   { repaint(); if (! dragging) ReadoutBubble::hide (*this); }

void Fader::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;

    dragging = true;

    if (onEditStart)
        onEditStart();

    // Clicking the track jumps there (unless Shift is held for a fine drag from the current value).
    if (! e.mods.isShiftDown())
        apply (positionFor (e.position));

    dragStart = shown;
}

void Fader::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;

    const auto t = trackArea();
    const auto length = vertical ? t.getHeight() : t.getWidth();
    const auto delta = vertical ? -(float) e.getDistanceFromDragStartY() : (float) e.getDistanceFromDragStartX();
    apply (dragStart + delta / length * (e.mods.isShiftDown() ? 0.2f : 1.0f));
}

void Fader::mouseUp (const juce::MouseEvent&)
{
    dragging = false;

    if (! isMouseOver())
        ReadoutBubble::hide (*this);
}

void Fader::mouseDoubleClick (const juce::MouseEvent&)
{
    if (onEditStart)
        onEditStart();

    apply (defaultValue);
}

void Fader::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto now = juce::Time::getMillisecondCounter();

    if (now - lastWheelTime > 600 && onEditStart)
        onEditStart();

    lastWheelTime = now;
    const auto delta = (std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
    apply (shown + delta * (e.mods.isShiftDown() ? 0.02f : 0.08f));
}

} // namespace tune::ui
