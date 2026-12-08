#include "AboutPanel.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"
#include "ui/design/Icons.h"

namespace tune::ui
{
AboutPanel::AboutPanel()
    : icon (icons::createAppIcon())
{
    setSize (360, 290);
}

void AboutPanel::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.window);

    auto r = getLocalBounds().reduced (24, 20);

    if (icon != nullptr)
        icon->drawWithin (g, r.removeFromTop (128).toFloat(), juce::RectanglePlacement::centred, 1.0f);

    r.removeFromTop (12);
    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::display));
    g.drawText ("Tune", r.removeFromTop (28), juce::Justification::centred, false);

    g.setColour (c.textSecondary);
    g.setFont (fonts::regular (fonts::body));
    g.drawText ("Version " + juce::JUCEApplication::getInstance()->getApplicationVersion(),
                r.removeFromTop (20), juce::Justification::centred, false);

    r.removeFromTop (16);
    g.setFont (fonts::regular (fonts::caption));
    g.drawFittedText ("Made with JUCE and Tracktion Engine.\nIcons from Lucide (ISC license). Font: Inter (OFL).",
                      r.removeFromTop (36), juce::Justification::centred, 2);
}

} // namespace tune::ui
