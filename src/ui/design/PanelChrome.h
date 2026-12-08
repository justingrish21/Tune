#pragma once

#include "Theme.h"

namespace tune::ui
{
/**
    Daylight's floating panels. A panel is any component (a pane, the browser, the
    inspector) that fills its bounds with colours().panel; its parent paints the shadow
    under it (drawPanelShadow) and keeps a PanelFrame on top of it, which rounds the
    corners off (filling them with the window colour) and draws the hairline border.

    Shadows are rendered once per size into an image and reused, so resizing costs one
    render and every other repaint a blit. Nothing here blurs live.
*/
namespace chrome
{
    /// The panel's soft two-layer shadow (0 1 2 / 0 8 24), drawn around bounds.
    void drawPanelShadow (juce::Graphics&, juce::Rectangle<int> panelBounds);

    /// A recessed readout or well (#F2F2F5, 10 px radius).
    void fillWell (juce::Graphics&, juce::Rectangle<float>, float radius = metrics::wellRadius);

    /// A pill (fully rounded) with a fill and, when border isn't transparent, a hairline.
    void fillPill (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill, juce::Colour border);

    /// A small soft shadow under a pill or round control (the segmented control's
    /// selected pill, a fader cap, a transport button).
    void drawSmallShadow (juce::Graphics&, juce::Rectangle<float>, float cornerRadius);

    /**
        A segmented control's well and selected pill (the labels are the caller's). The pill sits at
        selectedPosition, a segment index that may be fractional while it slides (negative: none).
        Returns the bounds of each segment.
    */
    juce::Array<juce::Rectangle<float>> drawSegmented (juce::Graphics&, juce::Rectangle<float>,
                                                       int numSegments, float selectedPosition);

    /// A pane header's title, with an optional count or detail after it (numbers in mono).
    /// Returns the width used.
    int drawPaneTitle (juce::Graphics&, juce::Rectangle<int> header, const juce::String& title,
                       const juce::String& detail = {});
    int paneTitleWidth (const juce::String& title, const juce::String& detail = {});
}

/**
    Sits on top of a panel, the same size, and paints only its rounded corners (in the
    window colour) and border. It takes no mouse clicks. Repaints that don't touch the
    edges return at once, so a meter inside the panel costs nothing extra.
*/
class PanelFrame  : public juce::Component
{
public:
    PanelFrame();

    /// Follows the panel's bounds and visibility (call after laying the panel out).
    void track (juce::Component& panel);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Path outside;   // the corners: bounds minus the rounded panel
};

} // namespace tune::ui
