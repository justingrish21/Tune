#include "ValueField.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
ValueField::ValueField()
{
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (false); // focus only when tabbed to or typing
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

ValueField::~ValueField() = default;

void ValueField::setRange (double mn, double mx, double st, double fine)
{
    minValue = mn; maxValue = mx; step = st; fineStep = fine;
    choices.clear();
}

void ValueField::setChoices (std::vector<double> c)
{
    choices = std::move (c);
    jassert (! choices.empty());
    minValue = choices.front();
    maxValue = choices.back();
}

int ValueField::getIdealWidth() const
{
    return juce::roundToInt (fonts::tabularWidth (widestText, fonts::monoMedium (fontHeight))) + 2 * metrics::s;
}

void ValueField::refresh()
{
    if (getValue && ! dragging)
    {
        const auto v = getValue();

        if (v != shownValue)
        {
            shownValue = v;
            repaint();
        }
    }
}

double ValueField::constrain (double v) const
{
    if (! choices.empty())
    {
        auto best = choices.front();
        for (auto c : choices)
            if (std::abs (c - v) < std::abs (best - v))
                best = c;
        return best;
    }

    return juce::jlimit (minValue, maxValue, v);
}

double ValueField::stepBy (double value, int steps, bool fine) const
{
    if (! choices.empty())
    {
        auto it = std::find (choices.begin(), choices.end(), constrain (value));
        auto index = juce::jlimit (0, (int) choices.size() - 1, (int) std::distance (choices.begin(), it) + steps);
        return choices[(size_t) index];
    }

    const auto s = fine ? fineStep : step;
    return constrain (std::round ((value + steps * s) / s) * s);
}

void ValueField::apply (double v)
{
    v = constrain (v);

    if (v != shownValue && setValue)
    {
        shownValue = v;
        setValue (v);
        repaint();
    }
}

void ValueField::paint (juce::Graphics& g)
{
    const auto& c = colours();
    auto r = getLocalBounds().toFloat();
    const bool hot = isMouseOver() || dragging;

    // In a readout block (flat) only hovering shows the field; on its own it's a pill-shaped well.
    const auto radius = flat ? 6.0f : r.getHeight() * 0.5f;   // a pill on its own

    if (! flat || hot)
    {
        g.setColour (hot ? (flat ? c.textPrimary.withAlpha (0.06f) : c.controlHover) : c.sunken);
        g.fillRoundedRectangle (r, radius);
    }

    if (hasKeyboardFocus (false))
    {
        g.setColour (c.accent);
        g.drawRoundedRectangle (r.reduced (1.0f), radius, 1.5f);
    }

    if (editor == nullptr)
    {
        g.setColour (c.textPrimary);
        fonts::drawTabular (g, format (shownValue), fonts::monoMedium (fontHeight), r, juce::Justification::centred);
    }
}

void ValueField::resized()
{
    if (editor != nullptr)
        editor->setBounds (getLocalBounds());
}

void ValueField::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;

    shownValue = getValue ? getValue() : shownValue;
    dragStartValue = shownValue;
    dragStartY = e.getScreenY();
    dragging = true;

    if (onEditStart)
        onEditStart();
}

void ValueField::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;

    const bool fine = e.mods.isShiftDown();
    const int pixelsPerStep = choices.empty() ? (fine ? 6 : 3) : 12;
    const int steps = (dragStartY - e.getScreenY()) / pixelsPerStep;
    apply (stepBy (dragStartValue, steps, fine));
}

void ValueField::mouseUp (const juce::MouseEvent&)
{
    dragging = false;
    refresh();
}

void ValueField::mouseDoubleClick (const juce::MouseEvent&)
{
    if (choices.empty())
        startTyping();
}

void ValueField::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto now = juce::Time::getMillisecondCounter();

    if (now - lastWheelTime > 600 && onEditStart)
        onEditStart();

    lastWheelTime = now;

    const auto delta = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX;
    if (delta != 0.0f)
        apply (stepBy (getValue ? getValue() : shownValue, (delta > 0 ? 1 : -1) * (w.isReversed ? -1 : 1),
                       e.mods.isShiftDown()));
}

bool ValueField::keyPressed (const juce::KeyPress& key)
{
    const bool fine = key.getModifiers().isShiftDown();

    if (key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey))
    {
        if (onEditStart)
            onEditStart();

        apply (stepBy (getValue ? getValue() : shownValue, key.isKeyCode (juce::KeyPress::upKey) ? 1 : -1, fine));
        return true;
    }

    if (key.isKeyCode (juce::KeyPress::returnKey) && choices.empty())
    {
        startTyping();
        return true;
    }

    return false;
}

void ValueField::startTyping()
{
    editor = std::make_unique<juce::TextEditor>();
    editor->setFont (fonts::monoMedium (fontHeight));
    editor->setJustification (juce::Justification::centred);
    editor->setIndents (2, 0);
    editor->setText (format (getValue ? getValue() : shownValue).retainCharacters ("0123456789.-"), false);
    editor->selectAll();
    editor->onReturnKey = [this] { finishTyping (true); };
    editor->onEscapeKey = [this] { finishTyping (false); };
    editor->onFocusLost = [this] { finishTyping (true); };
    addAndMakeVisible (*editor);
    resized();
    editor->grabKeyboardFocus();
    repaint();
}

void ValueField::finishTyping (bool commit)
{
    if (editor == nullptr)
        return;

    auto text = editor->getText().trim();
    // Removing the editor can re-enter through onFocusLost; take ownership first.
    auto old = std::move (editor);
    old->onFocusLost = nullptr;

    if (commit && text.containsAnyOf ("0123456789"))
    {
        if (onEditStart)
            onEditStart();
        apply (text.getDoubleValue());
    }

    // We may be inside one of the editor's own callbacks, so detach it now and delete it later.
    const bool hadFocus = old->hasKeyboardFocus (true);
    removeChildComponent (old.get());

    // Keep the keyboard here after Return/Escape so shortcuts keep working.
    if (hadFocus)
        grabKeyboardFocus();

    juce::MessageManager::callAsync ([old = std::shared_ptr<juce::TextEditor> (std::move (old))] {});
    repaint();
}

} // namespace tune::ui
