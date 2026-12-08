#include "SearchField.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"

namespace tune::ui
{
SearchField::SearchField (const juce::String& placeholder)
{
    editor.setTextToShowWhenEmpty (placeholder, colours().textTertiary);
    editor.setFont (fonts::regular (fonts::body));
    editor.setIndents (0, 0);
    editor.setBorder ({});
    editor.setSelectAllWhenFocused (false);
    editor.onTextChange = [this]
    {
        clearButton.setVisible (editor.getText().isNotEmpty());
        if (onChange) onChange();
    };
    editor.onEscapeKey = [this]
    {
        setText ({});
        if (onEscape) onEscape();
    };
    addAndMakeVisible (editor);

    clearButton.onClick = [this] { setText ({}); editor.grabKeyboardFocus(); };
    addChildComponent (clearButton);

    updateColours();
}

bool SearchField::Editor::keyPressed (const juce::KeyPress& key)
{
    if ((key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)
         || key.isKeyCode (juce::KeyPress::returnKey))
        && owner.onNavigationKey && owner.onNavigationKey (key))
        return true;

    return juce::TextEditor::keyPressed (key);
}

void SearchField::setText (const juce::String& t)
{
    editor.setText (t, true);
}

void SearchField::updateColours()
{
    const auto& c = colours();
    editor.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    editor.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    editor.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    editor.setColour (juce::TextEditor::textColourId, c.textPrimary);
    editor.setTextToShowWhenEmpty (editor.getTextToShowWhenEmpty(), c.textTertiary);
}

void SearchField::lookAndFeelChanged()
{
    updateColours();
    repaint();
}

void SearchField::paint (juce::Graphics& g)
{
    const auto& c = colours();
    auto r = getLocalBounds().toFloat();

    // A pill-shaped well; the focus ring is the accent.
    const auto radius = r.getHeight() * 0.5f;
    g.setColour (c.sunken);
    g.fillRoundedRectangle (r, radius);

    if (editor.hasKeyboardFocus (true))
    {
        g.setColour (c.accent);
        g.drawRoundedRectangle (r.reduced (1.0f), radius - 1.0f, 2.0f);
    }

    icons::draw (g, "search", r.removeFromLeft (r.getHeight()).reduced (r.getHeight() * 0.28f), c.textTertiary);
}

void SearchField::resized()
{
    auto r = getLocalBounds();
    r.removeFromLeft (getHeight());
    clearButton.setBounds (r.removeFromRight (getHeight()).reduced (4));
    editor.setBounds (r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), 20)));
}

} // namespace tune::ui
