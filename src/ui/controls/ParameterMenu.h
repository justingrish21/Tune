#pragma once

#include "engine/TracktionIncludes.h"

namespace tune::ui
{
/**
    The right-click menu of a knob or fader: what can be done with the parameter it moves
    ("Create Automation Clip", "Link to Controller..."). The controls only know their
    owner's lambdas, so owners that have a parameter set onPopupMenu to call
    showParameterMenu; the items come from whoever is the ParameterActions (MainComponent),
    which also works for knobs in plugin and effect windows outside the main window.
*/
struct ParameterActions
{
    virtual ~ParameterActions() = default;

    /// Adds the items for a parameter to a menu about to be shown.
    virtual void addParameterMenuItems (juce::PopupMenu&, te::AutomatableParameter&) = 0;

    static void set (ParameterActions*);
    static ParameterActions* get();
};

/// Shows a parameter's menu at the mouse, attached to target (it closes if target goes).
void showParameterMenu (juce::Component& target, te::AutomatableParameter&);

} // namespace tune::ui
