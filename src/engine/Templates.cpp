#include "Templates.h"
#include "TuneEngine.h"

namespace tune::templates
{
juce::File getFolder (TuneEngine& engine)
{
    return engine.getSettingsFolder().getChildFile ("Templates");
}

juce::Array<juce::File> list (const juce::File& folder)
{
    auto files = folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + Project::fileExtension);

    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
    return files;
}

juce::File save (Project& project, const juce::File& folder, const juce::String& name, juce::String& error)
{
    const auto legalName = juce::File::createLegalFileName (name.trim());

    if (legalName.isEmpty())
    {
        error = "The template needs a name.";
        return {};
    }

    auto xml = project.createSnapshot();

    if (xml == nullptr)
    {
        error = "The project couldn't be written.";
        return {};
    }

    // A freeze file belongs to the project it was made in, so templates hold live channels.
    std::function<void (juce::XmlElement&)> unfreeze = [&] (juce::XmlElement& e)
    {
        e.removeAttribute (te::IDs::frozenIndividually.toString());
        e.removeAttribute (te::IDs::frozen.toString());

        for (auto* child : e.getChildIterator())
            unfreeze (*child);
    };
    unfreeze (*xml);

    const auto file = folder.getChildFile (legalName + Project::fileExtension);

    if (! folder.createDirectory() || ! xml->writeTo (file))
    {
        error = "\"" + file.getFullPathName() + "\" couldn't be written.";
        return {};
    }

    return file;
}

} // namespace tune::templates
