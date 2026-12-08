#pragma once

#include "app/Session.h"

namespace tune::ui
{
/**
    The pattern selector in the transport bar: the current pattern's colour and name.
    Click it for the list of patterns and the pattern commands (new, clone, rename, colour,
    delete); scroll over it to step through the patterns.
*/
class PatternSelector  : public juce::Component,
                         public juce::SettableTooltipClient,
                         private Session::Listener,
                         private Project::Listener
{
public:
    PatternSelector (Session&, juce::ApplicationCommandManager&);
    ~PatternSelector() override;

    /// Edits the current pattern's name in place (Shift+F2).
    void startRenaming();
    /// The menu of patterns and pattern commands, as shown by a click.
    void showMenu();

    int getIdealWidth() const   { return 168; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    /// The colours offered for patterns, as a menu of swatches that sets the current pattern's colour.
    static juce::PopupMenu makeColourMenu (Project&);

private:
    Session& session;
    juce::ApplicationCommandManager& commands;
    std::unique_ptr<juce::TextEditor> editor;
    float wheelAccumulator = 0.0f;

    void finishRenaming (bool apply);
    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override;
    void projectPatternsChanged() override      { repaint(); }
};

} // namespace tune::ui
