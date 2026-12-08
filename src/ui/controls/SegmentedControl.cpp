#include "SegmentedControl.h"
#include "ui/design/Fonts.h"
#include "ui/design/PanelChrome.h"

namespace tune::ui
{
SegmentedControl::SegmentedControl (juce::StringArray l) : labels (std::move (l))
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    position.onChange = [this] { repaint(); };
}

void SegmentedControl::setSelected (int index, bool animate)
{
    index = juce::jlimit (0, juce::jmax (0, labels.size() - 1), index);

    if (index == selected && juce::approximatelyEqual (position.getTarget(), (float) index))
        return;

    selected = index;

    if (animate && isShowing())
        position.animateTo ((float) index);
    else
        position.setImmediately ((float) index);
}

int SegmentedControl::getIdealWidth (int height) const
{
    float widest = 0.0f;

    for (auto& l : labels)
        widest = juce::jmax (widest, juce::GlyphArrangement::getStringWidth (fonts::medium (fonts::body), l));

    return juce::roundToInt ((widest + (float) height * 0.9f) * (float) labels.size()) + 4;
}

int SegmentedControl::segmentAt (float x) const
{
    if (labels.isEmpty() || getWidth() <= 4)
        return -1;

    return juce::jlimit (0, labels.size() - 1, (int) ((x - 2.0f) / ((float) (getWidth() - 4) / (float) labels.size())));
}

void SegmentedControl::paint (juce::Graphics& g)
{
    const auto& c = colours();
    const auto segments = chrome::drawSegmented (g, getLocalBounds().toFloat(), labels.size(), position.get());
    const int hovered = isMouseOver() ? segmentAt ((float) getMouseXYRelative().x) : -1;

    g.setFont (fonts::medium (fonts::body));

    for (int i = 0; i < labels.size(); ++i)
    {
        // The label under the pill darkens as the pill arrives.
        const auto nearness = juce::jlimit (0.0f, 1.0f, 1.0f - std::abs (position.get() - (float) i));
        g.setColour (c.textSecondary.interpolatedWith (c.textPrimary, juce::jmax (nearness, i == hovered ? 0.6f : 0.0f)));
        g.drawText (labels[i], segments[i], juce::Justification::centred, false);
    }
}

void SegmentedControl::mouseDown (const juce::MouseEvent& e)
{
    const auto i = segmentAt (e.position.x);

    if (i >= 0 && i != selected && onSelect)
        onSelect (i);
}

} // namespace tune::ui
