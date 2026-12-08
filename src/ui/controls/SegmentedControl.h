#pragma once

#include "ui/design/Motion.h"

namespace tune::ui
{
/**
    Daylight's segmented control: a grey well with the selected segment as a white pill
    that slides over (180 ms, ease-out). Clicking a segment calls onSelect; the owner
    decides and calls setSelected (so a command can refuse).
*/
class SegmentedControl  : public juce::Component,
                          public juce::SettableTooltipClient
{
public:
    explicit SegmentedControl (juce::StringArray labels);

    void setSelected (int index, bool animate = true);
    int getSelected() const noexcept    { return selected; }

    /// Width that fits every label at the given height.
    int getIdealWidth (int height) const;

    std::function<void (int)> onSelect;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override   { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

private:
    juce::StringArray labels;
    int selected = 0;
    Tween position;

    int segmentAt (float x) const;
};

} // namespace tune::ui
