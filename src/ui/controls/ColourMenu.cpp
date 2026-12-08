#include "ColourMenu.h"
#include "engine/Project.h"

namespace tune::ui
{
juce::PopupMenu makeColourMenu (juce::Colour current, std::function<void (juce::Colour)> onPick)
{
    juce::PopupMenu menu;

    for (auto col : Project::getChannelPalette())
    {
        // Item (String) gives the item a non-zero ID: JUCE never triggers an item with ID 0.
        juce::PopupMenu::Item item ("     ");
        item.isTicked = current == col;
        item.action = [onPick, col] { onPick (col); };

        auto swatch = std::make_unique<juce::DrawablePath>();
        juce::Path path;
        path.addRoundedRectangle (0.0f, 0.0f, 14.0f, 14.0f, 3.0f);
        swatch->setPath (path);
        swatch->setFill (col);
        item.image = std::move (swatch);
        menu.addItem (std::move (item));
    }

    return menu;
}

} // namespace tune::ui
