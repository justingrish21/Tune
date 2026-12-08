#include "PanelChrome.h"
#include "Fonts.h"
#include <map>

namespace tune::ui
{
namespace chrome
{
namespace
{
    constexpr int shadowMargin = 32;   // the large layer: 24 px blur, 8 px down

    struct ShadowKey
    {
        int w, h;
        bool dark;
        bool operator< (const ShadowKey& o) const   { return std::tie (w, h, dark) < std::tie (o.w, o.h, o.dark); }
    };

    juce::Image renderShadow (int w, int h, bool dark)
    {
        juce::Image img (juce::Image::ARGB, w + 2 * shadowMargin, h + 2 * shadowMargin, true);
        juce::Graphics g (img);

        juce::Path panel;
        panel.addRoundedRectangle (juce::Rectangle<float> ((float) shadowMargin, (float) shadowMargin, (float) w, (float) h),
                                   metrics::panelRadius);

        // 0 8px 24px rgba(0,0,0,0.05), then 0 1px 2px rgba(0,0,0,0.04). Dark mode needs more to show.
        const auto base = colours().shadow;
        juce::DropShadow (base.withAlpha (dark ? 0.30f : 0.05f), 24, { 0, 8 }).drawForPath (g, panel);
        juce::DropShadow (base.withAlpha (dark ? 0.25f : 0.04f), 2, { 0, 1 }).drawForPath (g, panel);
        return img;
    }
}

void drawPanelShadow (juce::Graphics& g, juce::Rectangle<int> b)
{
    if (b.isEmpty())
        return;

    static std::map<ShadowKey, juce::Image> cache;
    const ShadowKey key { b.getWidth(), b.getHeight(), Theme::get().getAppearance() == Appearance::dark };

    auto it = cache.find (key);

    if (it == cache.end())
    {
        if (cache.size() > 24)   // a resize drag makes many sizes: keep only recent ones
            cache.clear();

        it = cache.emplace (key, renderShadow (key.w, key.h, key.dark)).first;
    }

    g.drawImageAt (it->second, b.getX() - shadowMargin, b.getY() - shadowMargin);
}

void fillWell (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (colours().sunken);
    g.fillRoundedRectangle (r, radius);
}

void fillPill (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, juce::Colour border)
{
    const auto radius = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
    g.setColour (fill);
    g.fillRoundedRectangle (r, radius);

    if (! border.isTransparent())
    {
        g.setColour (border);
        g.drawRoundedRectangle (r.reduced (0.5f), radius - 0.5f, 1.0f);
    }
}

void drawSmallShadow (juce::Graphics& g, juce::Rectangle<float> r, float cornerRadius)
{
    // Two offset translucent copies: a cheap stand-in for a 1-3 px blur at this size.
    const auto base = colours().shadow;
    const bool dark = Theme::get().getAppearance() == Appearance::dark;
    g.setColour (base.withAlpha (dark ? 0.30f : 0.06f));
    g.fillRoundedRectangle (r.translated (0.0f, 1.0f).expanded (0.5f), cornerRadius + 0.5f);
    g.setColour (base.withAlpha (dark ? 0.18f : 0.04f));
    g.fillRoundedRectangle (r.translated (0.0f, 2.0f).expanded (1.0f), cornerRadius + 1.0f);
}

juce::Array<juce::Rectangle<float>> drawSegmented (juce::Graphics& g, juce::Rectangle<float> r,
                                                   int numSegments, float selectedPosition)
{
    const auto& c = colours();
    juce::Array<juce::Rectangle<float>> segments;

    if (numSegments <= 0)
        return segments;

    // The well: the window grey (#E9E9EE in light), fully rounded.
    const auto radius = r.getHeight() * 0.5f;
    g.setColour (Theme::get().getAppearance() == Appearance::dark ? c.sunken : c.window);
    g.fillRoundedRectangle (r, radius);

    auto inner = r.reduced (2.0f);
    const auto w = inner.getWidth() / (float) numSegments;

    for (int i = 0; i < numSegments; ++i)
        segments.add ({ inner.getX() + w * (float) i, inner.getY(), w, inner.getHeight() });

    if (selectedPosition >= 0.0f)
    {
        // The selected pill slides between segments while it animates.
        auto pill = segments[0].translated (w * juce::jmin (selectedPosition, (float) numSegments - 1.0f), 0.0f);
        const auto pr = pill.getHeight() * 0.5f;
        drawSmallShadow (g, pill, pr);
        g.setColour ((Theme::get().getAppearance() == Appearance::dark ? c.controlHover : c.raised));
        g.fillRoundedRectangle (pill, pr);
    }

    return segments;
}

int paneTitleWidth (const juce::String& title, const juce::String& detail)
{
    auto w = juce::GlyphArrangement::getStringWidth (fonts::semibold (fonts::title), title);

    if (detail.isNotEmpty())
        w += (float) metrics::s + juce::GlyphArrangement::getStringWidth (detail.containsOnly ("0123456789")
                                                                              ? fonts::mono (fonts::body) : fonts::regular (fonts::body), detail);
    return (int) std::ceil (w);
}

int drawPaneTitle (juce::Graphics& g, juce::Rectangle<int> header, const juce::String& title, const juce::String& detail)
{
    const auto& c = colours();
    const auto titleFont = fonts::semibold (fonts::title);
    const auto titleW = (int) std::ceil (juce::GlyphArrangement::getStringWidth (titleFont, title));
    g.setColour (c.textPrimary);
    g.setFont (titleFont);
    g.drawText (title, header, juce::Justification::centredLeft, true);

    if (detail.isNotEmpty())
    {
        g.setColour (c.textSecondary);
        g.setFont (detail.containsOnly ("0123456789") ? fonts::mono (fonts::body) : fonts::regular (fonts::body));
        g.drawText (detail, header.withTrimmedLeft (titleW + metrics::s), juce::Justification::centredLeft, true);
    }

    return paneTitleWidth (title, detail);
}
} // namespace chrome

//==============================================================================
PanelFrame::PanelFrame()
{
    setInterceptsMouseClicks (false, false);
    setOpaque (false);
}

void PanelFrame::track (juce::Component& panel)
{
    setBounds (panel.getBounds());
    setVisible (panel.isVisible() && panel.getParentComponent() == getParentComponent());
    toFront (false);
}

void PanelFrame::resized()
{
    outside.clear();
    outside.setUsingNonZeroWinding (false);
    outside.addRectangle (getLocalBounds().toFloat());
    outside.addRoundedRectangle (getLocalBounds().toFloat(), metrics::panelRadius);
}

void PanelFrame::paint (juce::Graphics& g)
{
    // Only the edges change anything: skip repaints from inside the panel (meters, the playhead).
    const auto inner = getLocalBounds().reduced ((int) metrics::panelRadius + 1);

    if (inner.contains (g.getClipBounds()))
        return;

    const auto& c = colours();
    g.setColour (c.window);
    g.fillPath (outside);

    g.setColour (c.panelBorder);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), metrics::panelRadius - 0.5f, 1.0f);
}

} // namespace tune::ui
