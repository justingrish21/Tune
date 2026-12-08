#include "ParameterMenu.h"

namespace tune::ui
{
static ParameterActions* currentActions = nullptr;

void ParameterActions::set (ParameterActions* a)    { currentActions = a; }
ParameterActions* ParameterActions::get()           { return currentActions; }

void showParameterMenu (juce::Component& target, te::AutomatableParameter& param)
{
    auto* actions = ParameterActions::get();

    if (actions == nullptr)
        return;

    juce::PopupMenu m;
    actions->addParameterMenuItems (m, param);

    if (m.getNumItems() > 0)
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target).withMousePosition());
}

} // namespace tune::ui
