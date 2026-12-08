#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/**
    A number you can drag (up/down), scroll, or double-click to type: BPM, loop length,
    time signature. Shift makes dragging fine-grained. Up/Down arrow keys step it when focused.
*/
class ValueField  : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    ValueField();
    ~ValueField() override;

    /// Continuous range with a step (e.g. BPM 20..300, step 1, fine step 0.01).
    void setRange (double min, double max, double step, double fineStep);
    /// Discrete choices instead of a range (e.g. time signature denominators 2, 4, 8, 16).
    void setChoices (std::vector<double>);

    std::function<double()> getValue;
    std::function<void (double)> setValue;
    std::function<juce::String (double)> format = [] (double v) { return juce::String (v); };
    /// Called once at the start of every drag, scroll burst or typed edit (begin an undo step here).
    std::function<void()> onEditStart;

    /// Minimum width that fits the widest value.
    void setTextWidthHint (const juce::String& widest)  { widestText = widest; }
    int getIdealWidth() const;

    void setFontHeight (float h)    { fontHeight = h; repaint(); }
    /// Inside a readout block: no well of its own, only a hover tint.
    void setFlat (bool shouldBeFlat) { flat = shouldBeFlat; repaint(); }

    /// Re-reads the value (call when the model changes).
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override     { repaint(); }
    void focusLost (FocusChangeType) override       { repaint(); }

private:
    double minValue = 0, maxValue = 1, step = 1, fineStep = 0.1;
    std::vector<double> choices;
    double dragStartValue = 0, shownValue = 0;
    int dragStartY = 0;
    bool dragging = false;
    juce::uint32 lastWheelTime = 0;
    float fontHeight = 15.0f;
    bool flat = false;
    juce::String widestText = "000.00";
    std::unique_ptr<juce::TextEditor> editor;

    double constrain (double) const;
    double stepBy (double value, int steps, bool fine) const;
    void apply (double);
    void startTyping();
    void finishTyping (bool commit);
};

} // namespace tune::ui
