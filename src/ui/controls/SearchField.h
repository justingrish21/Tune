#pragma once

#include "IconButton.h"

namespace tune::ui
{
/** A rounded search box with a magnifier icon and a clear button. */
class SearchField  : public juce::Component
{
public:
    explicit SearchField (const juce::String& placeholder);

    juce::String getText() const        { return editor.getText(); }
    void setText (const juce::String&);
    void focus()                        { editor.grabKeyboardFocus(); editor.selectAll(); }

    std::function<void()> onChange;
    /// Escape pressed (the text has been cleared). Use it to hand focus back.
    std::function<void()> onEscape;
    /// Up/Down/Return while typing, so a list below can be driven from the field.
    std::function<bool (const juce::KeyPress&)> onNavigationKey;

    void paint (juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void focusOfChildComponentChanged (FocusChangeType) override  { repaint(); }

private:
    struct Editor  : public juce::TextEditor
    {
        SearchField& owner;
        explicit Editor (SearchField& o) : owner (o) {}
        bool keyPressed (const juce::KeyPress&) override;
    };

    Editor editor { *this };
    IconButton clearButton { "x", "Clear search" };
    void updateColours();
};

} // namespace tune::ui
