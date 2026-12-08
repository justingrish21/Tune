#pragma once

#include "Project.h"

namespace tune::templates
{
/**
    Project templates: a project saved under a name into "<settings>/Templates/", offered
    when starting a new project (Project::createFromTemplate makes an untitled copy).
*/

/// "<settings>/Templates".
juce::File getFolder (TuneEngine&);

/// The templates in a folder, by name.
juce::Array<juce::File> list (const juce::File& folder);

/// Writes the project as a template named name (replacing one of that name). Frozen channels
/// are written unfrozen (their freeze files belong to the project). Returns the file, or an
/// empty File with error filled in.
juce::File save (Project&, const juce::File& folder, const juce::String& name, juce::String& error);

/// The name shown for a template file.
inline juce::String nameOf (const juce::File& f)     { return f.getFileNameWithoutExtension(); }

} // namespace tune::templates
