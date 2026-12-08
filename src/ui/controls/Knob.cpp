#include "Knob.h"
#include "ReadoutBubble.h"
#include "ui/design/Theme.h"
#include "ui/design/PanelChrome.h"

namespace tune::ui
{
static constexpr float startAngle = juce::MathConstants<float>::pi * 1.25f;
static constexpr float endAngle   = juce::MathConstants<float>::pi * 2.75f;

Knob::Knob()
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

void Knob::refresh()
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

void Knob::apply (float v)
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

void Knob::updateReadout()
{
    if (format)
        ReadoutBubble::show (*this, format (shown));
}

void Knob::paint (juce::Graphics& g)
{
    const auto& c = colours();
    const auto size = (float) juce::jmin (getWidth(), getHeight());
    auto r = getLocalBounds().toFloat().withSizeKeepingCentre (size, size).reduced (1.5f);
    const auto centre = r.getCentre();
    const auto radius = r.getWidth() * 0.5f;
    const auto angle = startAngle + shown * (endAngle - startAngle);
    const bool hot = isMouseOver() || dragging;

    // Track
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, radius - 1.5f, radius - 1.5f, 0.0f, startAngle, endAngle, true);
    g.setColour (c.track);
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Value arc
    const auto from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs (angle - from) > 0.01f)
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius - 1.5f, radius - 1.5f, 0.0f,
                           juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (hot ? c.accentHover : c.accent);
        g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Body (white, hairline, a small shadow) and pointer
    auto body = r.reduced (radius * 0.32f);
    chrome::drawSmallShadow (g, body, body.getWidth() * 0.5f);
    g.setColour (hot ? c.controlHover : c.control);
    g.fillEllipse (body);
    g.setColour (c.border);
    g.drawEllipse (body.reduced (0.5f), 1.0f);

    const auto pointer = juce::Point<float> (centre.x + std::sin (angle) * body.getWidth() * 0.36f,
                                             centre.y - std::cos (angle) * body.getWidth() * 0.36f);
    g.setColour (c.textPrimary);
    g.drawLine ({ centre.getPointOnCircumference (body.getWidth() * 0.08f, angle), pointer }, 1.5f);
}

void Knob::mouseEnter (const juce::MouseEvent&)   { repaint(); updateReadout(); }
void Knob::mouseExit (const juce::MouseEvent&)    { repaint(); if (! dragging) ReadoutBubble::hide (*this); }

void Knob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (onPopupMenu)
            onPopupMenu();

        return;
    }

    dragging = true;
    dragStart = shown = getValue ? getValue() : shown;

    if (onEditStart)
        onEditStart();

    e.source.enableUnboundedMouseMovement (true);
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;

    const auto pixelsForFullRange = e.mods.isShiftDown() ? 800.0f : 200.0f;
    apply (dragStart - (float) e.getDistanceFromDragStartY() / pixelsForFullRange);
}

void Knob::mouseUp (const juce::MouseEvent& e)
{
    dragging = false;
    e.source.enableUnboundedMouseMovement (false);

    if (! isMouseOver())
        ReadoutBubble::hide (*this);
}

void Knob::mouseDoubleClick (const juce::MouseEvent&)
{
    if (onEditStart)
        onEditStart();

    apply (defaultValue);
}

void Knob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto now = juce::Time::getMillisecondCounter();

    if (now - lastWheelTime > 600 && onEditStart)
        onEditStart();

    lastWheelTime = now;
    const auto delta = (std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
    apply (shown + delta * (e.mods.isShiftDown() ? 0.05f : 0.2f));
}

} // namespace tune::ui
