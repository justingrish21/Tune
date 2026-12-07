#include "ReadoutBubble.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
static constexpr const char* bubbleID = "tune.readoutBubble";

ReadoutBubble* ReadoutBubble::findOrCreate (juce::Component& control)
{
    auto* top = control.getTopLevelComponent();

    if (top == nullptr)
        return nullptr;

    for (auto* child : top->getChildren())
        if (child->getComponentID() == bubbleID)
            return static_cast<ReadoutBubble*> (child);

    auto* bubble = new ReadoutBubble();   // deleted along with the window (see Deleter)
    bubble->setComponentID (bubbleID);
    bubble->setInterceptsMouseClicks (false, false);
    bubble->setAlwaysOnTop (true);
    top->addChildComponent (bubble);

    // The window deletes the bubble when the window itself goes away.
    struct Deleter : public juce::ComponentListener
    {
        explicit Deleter (ReadoutBubble* b) : bubble (b) {}
        void componentBeingDeleted (juce::Component& c) override
        {
            c.removeComponentListener (this);
            if (bubble != nullptr)
                delete bubble.getComponent();
            delete this;
        }
        juce::Component::SafePointer<ReadoutBubble> bubble;
    };
    top->addComponentListener (new Deleter (bubble));

    return bubble;
}

void ReadoutBubble::show (juce::Component& control, const juce::String& newText)
{
    auto* bubble = findOrCreate (control);

    if (bubble == nullptr)
        return;

    auto* top = bubble->getParentComponent();
    bubble->owner = &control;
    bubble->text = newText;

    const auto font = fonts::medium (fonts::caption);
    const int w = juce::roundToInt (fonts::tabularWidth (newText, font)) + 16;
    const int h = 20;
    auto controlArea = top->getLocalArea (&control, control.getLocalBounds());

    auto r = juce::Rectangle<int> (w, h).withCentre ({ controlArea.getCentreX(), controlArea.getY() - h / 2 - 4 });

    if (r.getY() < 0)
        r.setY (controlArea.getBottom() + 4);

    bubble->setBounds (r.constrainedWithin (top->getLocalBounds()));
    bubble->setVisible (true);
    bubble->toFront (false);
    bubble->repaint();
}

void ReadoutBubble::hide (juce::Component& control)
{
    if (auto* top = control.getTopLevelComponent())
        for (auto* child : top->getChildren())
            if (child->getComponentID() == bubbleID)
                if (auto* b = static_cast<ReadoutBubble*> (child); b->owner == &control)
                    b->setVisible (false);
}

void ReadoutBubble::paint (juce::Graphics& g)
{
    const auto& c = colours();
    auto r = getLocalBounds().toFloat();

    g.setColour (c.raised);
    g.fillRoundedRectangle (r, metrics::radiusSmall);
    g.setColour (c.border);
    g.drawRoundedRectangle (r.reduced (0.5f), metrics::radiusSmall, 1.0f);

    g.setColour (c.textPrimary);
    fonts::drawTabular (g, text, fonts::medium (fonts::caption), r, juce::Justification::centred);
}

} // namespace tune::ui
