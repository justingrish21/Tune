#pragma once

#include <juce_core/juce_core.h>

namespace tune::ui
{
/**
    The Edit menu's commands (select all, cut, copy, paste, duplicate, quantize, delete) and
    zoom, as an editor carries them out. The main window sends them to the editor last
    used (the playlist or the piano roll).
*/
struct EditorCommands
{
    virtual ~EditorCommands() = default;

    /// False when the editor has nothing to work on (the piano roll without a channel).
    virtual bool canEdit() const = 0;
    virtual bool hasItems() const = 0;
    virtual bool hasSelection() const = 0;
    virtual bool canPasteItems() const = 0;

    virtual void selectAll() = 0;
    virtual void deleteSelected() = 0;
    virtual void copySelected() = 0;
    virtual void cutSelected() = 0;
    virtual void paste() = 0;
    virtual void duplicate() = 0;
    virtual void quantize() = 0;
    virtual void zoom (double factor) = 0;

    /// What the editor holds, for menu text: "Notes", "Clips".
    virtual juce::String getItemName() const = 0;
};

} // namespace tune::ui
