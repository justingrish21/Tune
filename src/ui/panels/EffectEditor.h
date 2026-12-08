#pragma once

#include "engine/TracktionIncludes.h"

namespace tune::ui
{
/**
    The windows of Tune's built-in effects (see builtin::getEffects): a header, a graph where
    the effect has something to show (the EQ's curve with draggable bands, the compressor's
    transfer curve, the filter's response, the limiter's gain reduction), and labelled knobs.
    Edits are undoable; the window follows changes made elsewhere (undo, automation).

    Returns null for any other plugin.
*/
std::unique_ptr<te::Plugin::EditorComponent> createEffectEditor (te::Plugin&);

} // namespace tune::ui
