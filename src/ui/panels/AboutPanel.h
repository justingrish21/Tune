#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune::ui
{
/** The About Tune window's content: the app icon, name, version and credits. */
class AboutPanel  : public juce::Component
{
public:
    AboutPanel();

    void paint (juce::Graphics&) override;

private:
    std::unique_ptr<juce::Drawable> icon;
};

} // namespace tune::ui
