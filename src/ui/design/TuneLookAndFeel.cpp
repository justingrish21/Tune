#include "TuneLookAndFeel.h"
#include "Fonts.h"
#include "Icons.h"

namespace tune::ui
{
TuneLookAndFeel::TuneLookAndFeel()
{
    if (auto t = fonts::regularTypeface())
        setDefaultSansSerifTypeface (t);

    applyTheme();
    Theme::get().addChangeListener (this);
}

TuneLookAndFeel::~TuneLookAndFeel()
{
    Theme::get().removeChangeListener (this);
}

void TuneLookAndFeel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    applyTheme();

    for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
        if (auto* c = juce::Desktop::getInstance().getComponent (i))
            c->sendLookAndFeelChange();
}

void TuneLookAndFeel::applyTheme()
{
    const auto& c = ui::colours();

    setColourScheme ({ c.window, c.panel, c.raised, c.border, c.textPrimary,
                       c.control, c.textOnAccent, c.accent, c.textPrimary });

    using namespace juce;
    setColour (ResizableWindow::backgroundColourId, c.window);
    setColour (DocumentWindow::textColourId, c.textPrimary);

    setColour (TextButton::buttonColourId, c.control);
    setColour (TextButton::buttonOnColourId, c.accent);
    setColour (TextButton::textColourOffId, c.textPrimary);
    setColour (TextButton::textColourOnId, c.textOnAccent);
    setColour (ToggleButton::textColourId, c.textPrimary);
    setColour (ToggleButton::tickColourId, c.textOnAccent);
    setColour (ToggleButton::tickDisabledColourId, c.textTertiary);

    setColour (Label::textColourId, c.textPrimary);
    setColour (Label::textWhenEditingColourId, c.textPrimary);
    setColour (Label::backgroundWhenEditingColourId, c.sunken);
    setColour (Label::outlineWhenEditingColourId, c.accent);

    setColour (TextEditor::backgroundColourId, c.sunken);
    setColour (TextEditor::textColourId, c.textPrimary);
    setColour (TextEditor::highlightColourId, c.accentSubtle);
    setColour (TextEditor::highlightedTextColourId, c.textPrimary);
    setColour (TextEditor::outlineColourId, c.border);   // the default: drawn as no outline (a well)
    setColour (TextEditor::focusedOutlineColourId, c.accent);
    setColour (CaretComponent::caretColourId, c.accent);

    setColour (ComboBox::backgroundColourId, c.control);
    setColour (ComboBox::textColourId, c.textPrimary);
    setColour (ComboBox::outlineColourId, c.border);
    setColour (ComboBox::arrowColourId, c.textSecondary);
    setColour (ComboBox::focusedOutlineColourId, c.accent);

    setColour (PopupMenu::backgroundColourId, c.raised);
    setColour (PopupMenu::textColourId, c.textPrimary);
    setColour (PopupMenu::headerTextColourId, c.textSecondary);
    setColour (PopupMenu::highlightedBackgroundColourId, c.accent);
    setColour (PopupMenu::highlightedTextColourId, c.textOnAccent);

    setColour (ListBox::backgroundColourId, c.surface);
    setColour (ListBox::outlineColourId, c.separator);
    setColour (ListBox::textColourId, c.textPrimary);

    setColour (ScrollBar::thumbColourId, c.textTertiary);
    setColour (ScrollBar::trackColourId, juce::Colours::transparentBlack);

    setColour (TableHeaderComponent::backgroundColourId, c.panel);
    setColour (TableHeaderComponent::textColourId, c.textSecondary);
    setColour (TableHeaderComponent::outlineColourId, c.separator);
    setColour (TableHeaderComponent::highlightColourId, c.controlHover);

    setColour (TooltipWindow::backgroundColourId, c.raised);
    setColour (TooltipWindow::textColourId, c.textPrimary);
    setColour (TooltipWindow::outlineColourId, c.border);

    setColour (AlertWindow::backgroundColourId, c.raised);
    setColour (AlertWindow::textColourId, c.textPrimary);
    setColour (AlertWindow::outlineColourId, c.border);

    setColour (ProgressBar::backgroundColourId, c.sunken);
    setColour (ProgressBar::foregroundColourId, c.accent);

    setColour (Slider::backgroundColourId, c.sunken);
    setColour (Slider::trackColourId, c.accent);
    setColour (Slider::thumbColourId, c.textPrimary);
    setColour (Slider::textBoxTextColourId, c.textPrimary);
    setColour (Slider::textBoxBackgroundColourId, c.sunken);
    setColour (Slider::textBoxOutlineColourId, c.border);

    setColour (GroupComponent::outlineColourId, c.separator);
    setColour (GroupComponent::textColourId, c.textSecondary);

    setColour (DirectoryContentsDisplayComponent::highlightColourId, c.accentSubtle);
    setColour (DirectoryContentsDisplayComponent::textColourId, c.textPrimary);
    setColour (FileChooserDialogBox::titleTextColourId, c.textPrimary);
}

juce::Typeface::Ptr TuneLookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    // Every sans-serif request is answered with Inter, in the closest weight.
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
    {
        const auto style = f.getTypefaceStyle().toLowerCase();

        if (style.contains ("bold") || style.contains ("semi"))
            if (auto t = fonts::semiboldTypeface())
                return t;

        if (style.contains ("medium"))
            if (auto t = fonts::mediumTypeface())
                return t;

        if (auto t = fonts::regularTypeface())
            return t;
    }

    return LookAndFeel_V4::getTypefaceForFont (f);
}

//==============================================================================
void TuneLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                            bool highlighted, bool down)
{
    // Daylight: every button is a pill; plain ones white with a hairline, primary ones blue.
    const auto& c = ui::colours();
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const auto radius = r.getHeight() * 0.5f;
    const bool on = b.getToggleState() || b.getProperties()["primary"];

    auto fill = on ? (down ? c.accent.darker (0.1f) : highlighted ? c.accentHover : c.accent)
                   : (down ? c.controlPressed : highlighted ? c.controlHover : c.control);

    if (! b.isEnabled())
        fill = fill.withMultipliedAlpha (0.5f);

    g.setColour (fill);
    g.fillRoundedRectangle (r, radius);

    if (! on)
    {
        g.setColour (c.border);
        g.drawRoundedRectangle (r, radius, 1.0f);
    }

    if (b.hasKeyboardFocus (false) && b.getWantsKeyboardFocus())
    {
        g.setColour (c.accent.withAlpha (0.6f));
        g.drawRoundedRectangle (r.expanded (0.5f), radius + 1.0f, 2.0f);
    }
}

juce::Font TuneLookAndFeel::getTextButtonFont (juce::TextButton&, int)
{
    return fonts::medium (fonts::body);
}

void TuneLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const auto& c = ui::colours();
    const bool on = b.getToggleState() || b.getProperties()["primary"];
    auto colour = on ? c.textOnAccent : c.textPrimary;

    if (! b.isEnabled())
        colour = colour.withMultipliedAlpha (0.45f);

    g.setColour (colour);
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (metrics::s, 0),
                      juce::Justification::centred, 1);
}

void TuneLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down)
{
    const float box = 16.0f;
    const auto y = ((float) b.getHeight() - box) * 0.5f;
    drawTickBox (g, b, 0.0f, y, box, box, b.getToggleState(), b.isEnabled(), highlighted, down);

    g.setColour (ui::colours().textPrimary.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.setFont (fonts::regular (fonts::body));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft ((int) box + metrics::s),
                      juce::Justification::centredLeft, 1);
}

void TuneLookAndFeel::drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h,
                                   bool ticked, bool enabled, bool highlighted, bool)
{
    const auto& c = ui::colours();
    juce::Rectangle<float> r (x, y, w, h);
    r = r.reduced (0.5f);

    g.setColour (ticked ? (highlighted ? c.accentHover : c.accent) : (highlighted ? c.controlHover : c.control));
    g.fillRoundedRectangle (r, metrics::radiusSmall);

    if (! ticked)
    {
        g.setColour (c.border);
        g.drawRoundedRectangle (r, metrics::radiusSmall, 1.0f);
    }
    else
    {
        icons::draw (g, "check", r.reduced (2.0f), c.textOnAccent);
    }

    if (! enabled)
    {
        g.setColour (c.window.withAlpha (0.5f));
        g.fillRoundedRectangle (r, metrics::radiusSmall);
    }
}

//==============================================================================
juce::Font TuneLookAndFeel::getLabelFont (juce::Label& l)
{
    return l.getFont();
}

void TuneLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<float> ((float) w, (float) h), fieldRadius (e));
}

float TuneLookAndFeel::fieldRadius (const juce::TextEditor& e)
{
    // Single-line fields are pills; multi-line ones recessed wells.
    return e.isMultiLine() ? metrics::wellRadius : (float) e.getHeight() * 0.5f;
}

void TuneLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    if (! e.isEnabled())
        return;

    auto r = juce::Rectangle<float> ((float) w, (float) h).reduced (0.5f);
    const auto radius = fieldRadius (e);

    if (e.hasKeyboardFocus (true) && ! e.isReadOnly())
    {
        g.setColour (e.findColour (juce::TextEditor::focusedOutlineColourId));
        g.drawRoundedRectangle (r.reduced (0.5f), radius - 1.0f, 2.0f);
    }
    else
    {
        // Wells have no outline in Daylight; a field that asks for one gets a hairline.
        const auto outline = e.findColour (juce::TextEditor::outlineColourId);

        if (! outline.isTransparent() && outline != ui::colours().border)
        {
            g.setColour (outline);
            g.drawRoundedRectangle (r, radius, 1.0f);
        }
    }
}

//==============================================================================
void TuneLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto& c = ui::colours();
    auto r = juce::Rectangle<float> ((float) w, (float) h).reduced (0.5f);
    const auto radius = r.getHeight() * 0.5f;   // a pill

    g.setColour (box.isMouseOver (true) ? c.controlHover : c.control);
    g.fillRoundedRectangle (r, radius);
    g.setColour (box.hasKeyboardFocus (true) ? c.accent : c.border);
    g.drawRoundedRectangle (r, radius, 1.0f);

    // A compact box (several side by side in a narrow panel) gives its text more of the room.
    const bool compact = box.getProperties()["compact"];
    const auto arrow = compact ? (float) h * 0.75f : (float) h;
    icons::draw (g, "chevron-down", r.removeFromRight (arrow).withTrimmedRight (compact ? 4.0f : 0.0f)
                                      .withSizeKeepingCentre ((float) h * 0.4f, (float) h * 0.4f),
                 c.textSecondary.withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.45f));
}

juce::Font TuneLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return fonts::regular (box.getProperties()["compact"] ? fonts::caption : fonts::body);
}

void TuneLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    const bool compact = box.getProperties()["compact"];
    const auto left = compact ? metrics::s + 2 : metrics::m;
    const auto arrow = compact ? box.getHeight() * 3 / 4 : box.getHeight();
    label.setBounds (left, 1, box.getWidth() - arrow - left, box.getHeight() - 2);
    if (compact)
        label.setBorderSize ({ 1, 2, 1, 2 });
    label.setFont (getComboBoxFont (box));
}

void TuneLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    const auto& c = ui::colours();
    g.fillAll (c.raised);
    g.setColour (c.border);
    g.drawRect (0, 0, w, h);
}

void TuneLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                                         bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                         const juce::String& text, const juce::String& shortcutKeyText,
                                         const juce::Drawable* icon, const juce::Colour* textColour)
{
    const auto& c = ui::colours();

    if (isSeparator)
    {
        g.setColour (c.separator);
        g.fillRect (area.reduced (metrics::s, 0).withSizeKeepingCentre (area.getWidth() - 2 * metrics::s, 1));
        return;
    }

    auto r = area.reduced (4, 0);

    if (isHighlighted && isActive)
    {
        g.setColour (c.accent);
        g.fillRoundedRectangle (r.toFloat(), metrics::radiusSmall);
    }

    auto textCol = isHighlighted && isActive ? c.textOnAccent
                 : textColour != nullptr     ? *textColour
                                             : c.textPrimary;
    if (! isActive)
        textCol = c.textTertiary;

    r.removeFromLeft (metrics::s);
    auto tickArea = r.removeFromLeft (18).toFloat();

    if (isTicked)
        icons::draw (g, "check", tickArea.withSizeKeepingCentre (13.0f, 13.0f), textCol);
    else if (icon != nullptr)
        icon->drawWithin (g, tickArea.withSizeKeepingCentre (14.0f, 14.0f), juce::RectanglePlacement::centred, 1.0f);

    r.removeFromRight (metrics::s);

    if (hasSubMenu)
        icons::draw (g, "chevron-right", r.removeFromRight (14).toFloat().withSizeKeepingCentre (12.0f, 12.0f), textCol);

    g.setFont (getPopupMenuFont());

    if (shortcutKeyText.isNotEmpty())
    {
        g.setColour (isHighlighted && isActive ? textCol.withAlpha (0.8f) : c.textSecondary);
        g.drawText (shortcutKeyText, r, juce::Justification::centredRight, true);
    }

    g.setColour (textCol);
    g.drawFittedText (text, r, juce::Justification::centredLeft, 1);
}

juce::Font TuneLookAndFeel::getPopupMenuFont()
{
    return fonts::regular (fonts::body);
}

void TuneLookAndFeel::drawMenuBarBackground (juce::Graphics& g, int w, int h, bool, juce::MenuBarComponent&)
{
    const auto& c = ui::colours();
    g.fillAll (c.bar);
    g.setColour (c.separator);
    g.fillRect (0, h - 1, w, 1);
}

void TuneLookAndFeel::drawMenuBarItem (juce::Graphics& g, int w, int h, int, const juce::String& text,
                                       bool isMouseOverItem, bool isMenuOpen, bool, juce::MenuBarComponent& bar)
{
    const auto& c = ui::colours();
    auto r = juce::Rectangle<float> ((float) w, (float) h).reduced (1.0f, 3.0f);

    if (isMenuOpen || isMouseOverItem)
    {
        g.setColour (isMenuOpen ? c.controlPressed : c.controlHover);
        g.fillRoundedRectangle (r, metrics::radiusSmall);
    }

    g.setColour (bar.isEnabled() ? c.textPrimary : c.textTertiary);
    g.setFont (fonts::regular (fonts::body));
    g.drawText (text, r, juce::Justification::centred, false);
}

juce::Font TuneLookAndFeel::getMenuBarFont (juce::MenuBarComponent&, int, const juce::String&)
{
    return fonts::regular (fonts::body);
}

int TuneLookAndFeel::getMenuBarItemWidth (juce::MenuBarComponent& bar, int index, const juce::String& text)
{
    return juce::roundToInt (juce::GlyphArrangement::getStringWidth (getMenuBarFont (bar, index, text), text)) + 20;
}

//==============================================================================
void TuneLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical,
                                     int thumbStart, int thumbSize, bool mouseOver, bool mouseDown)
{
    const auto& c = ui::colours();
    juce::Rectangle<float> thumb;

    if (vertical)
        thumb = { (float) x, (float) thumbStart, (float) w, (float) thumbSize };
    else
        thumb = { (float) thumbStart, (float) y, (float) thumbSize, (float) h };

    const float thickness = mouseOver || mouseDown ? 7.0f : 5.0f;
    thumb = vertical ? thumb.withSizeKeepingCentre (thickness, thumb.getHeight() - 4.0f)
                     : thumb.withSizeKeepingCentre (thumb.getWidth() - 4.0f, thickness);

    g.setColour (c.textTertiary.withAlpha (mouseDown ? 0.9f : mouseOver ? 0.75f : 0.5f));
    g.fillRoundedRectangle (thumb, thickness * 0.5f);
}

void TuneLookAndFeel::drawProgressBar (juce::Graphics& g, juce::ProgressBar&, int w, int h, double progress, const juce::String&)
{
    const auto& c = ui::colours();
    auto r = juce::Rectangle<float> ((float) w, (float) h).withSizeKeepingCentre ((float) w, 4.0f);

    g.setColour (c.sunken);
    g.fillRoundedRectangle (r, 2.0f);

    if (progress >= 0.0 && progress <= 1.0)
    {
        g.setColour (c.accent);
        g.fillRoundedRectangle (r.withWidth (r.getWidth() * (float) progress), 2.0f);
    }
    else
    {
        // Indeterminate: a sliding segment.
        const auto t = (float) (juce::Time::getMillisecondCounter() % 1200) / 1200.0f;
        const auto segW = r.getWidth() * 0.3f;
        g.setColour (c.accent);
        g.fillRoundedRectangle (r.withX (r.getX() - segW + t * (r.getWidth() + segW)).withWidth (segW)
                                 .getIntersection (r), 2.0f);
    }
}

void TuneLookAndFeel::drawTableHeaderBackground (juce::Graphics& g, juce::TableHeaderComponent& header)
{
    const auto& c = ui::colours();
    g.fillAll (c.surface);
    g.setColour (c.separator);
    g.fillRect (0, header.getHeight() - 1, header.getWidth(), 1);
}

void TuneLookAndFeel::drawTableHeaderColumn (juce::Graphics& g, juce::TableHeaderComponent&, const juce::String& name,
                                             int, int w, int h, bool isMouseOver, bool, int columnFlags)
{
    const auto& c = ui::colours();
    auto r = juce::Rectangle<int> (w, h).reduced (metrics::s, 0);

    g.setColour (isMouseOver ? c.textPrimary : c.textSecondary);
    g.setFont (fonts::medium (fonts::caption));

    const bool sorted = (columnFlags & (juce::TableHeaderComponent::sortedForwards | juce::TableHeaderComponent::sortedBackwards)) != 0;

    if (sorted)
    {
        auto arrow = r.removeFromRight (12).toFloat().withSizeKeepingCentre (10.0f, 10.0f);
        const bool forwards = (columnFlags & juce::TableHeaderComponent::sortedForwards) != 0;
        juce::Path p;
        p.addTriangle (arrow.getX(), forwards ? arrow.getY() + 7.0f : arrow.getY() + 3.0f,
                       arrow.getRight(), forwards ? arrow.getY() + 7.0f : arrow.getY() + 3.0f,
                       arrow.getCentreX(), forwards ? arrow.getY() + 3.0f : arrow.getY() + 7.0f);
        g.fillPath (p);
    }

    g.drawFittedText (name.toUpperCase(), r, juce::Justification::centredLeft, 1);
}

void TuneLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    const auto& c = ui::colours();
    auto r = juce::Rectangle<float> ((float) w, (float) h);

    g.setColour (c.raised);
    g.fillRoundedRectangle (r, metrics::wellRadius);
    g.setColour (c.border);
    g.drawRoundedRectangle (r.reduced (0.5f), metrics::wellRadius, 1.0f);

    g.setColour (c.textPrimary);
    g.setFont (fonts::regular (12.0f));
    g.drawFittedText (text, r.toNearestInt().reduced (metrics::s, 2), juce::Justification::centredLeft, 4);
}

juce::Rectangle<int> TuneLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> screenPos,
                                                        juce::Rectangle<int> parentArea)
{
    const auto font = fonts::regular (12.0f);
    const int w = juce::jmin (320, juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, text)) + 2 * metrics::s + 2);
    const int lines = juce::jmax (1, (int) std::ceil (juce::GlyphArrangement::getStringWidth (font, text) / 300.0f));
    const int h = lines * 16 + 8;

    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6)  : screenPos.y + 6,
                                 w, h).constrainedWithin (parentArea);
}

void TuneLookAndFeel::drawCornerResizer (juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging)
{
    g.setColour (ui::colours().textTertiary.withAlpha (isMouseOver || isMouseDragging ? 0.9f : 0.5f));

    for (float i = 0.3f; i < 1.0f; i += 0.3f)
        g.drawLine ((float) w * i, (float) h, (float) w, (float) h * i, 1.0f);
}

juce::Font TuneLookAndFeel::getAlertWindowTitleFont()     { return fonts::semibold (fonts::title); }
juce::Font TuneLookAndFeel::getAlertWindowMessageFont()   { return fonts::regular (fonts::body); }
juce::Font TuneLookAndFeel::getAlertWindowFont()          { return fonts::regular (fonts::body); }

} // namespace tune::ui
