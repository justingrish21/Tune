#include "Versions.h"

namespace tune
{
namespace
{
    constexpr const char* indexName = "Versions.xml";
}

Versions::Versions (juce::File rootFolder) : root (std::move (rootFolder)) {}

Versions::~Versions()
{
    stopTimer();
}

void Versions::setProject (Project* p)
{
    project = p;
    lastSnapshotChange = p != nullptr ? p->getChangeCounter() : 0;
    lastSnapshotTime = juce::Time::getCurrentTime();

    if (p != nullptr)
        startTimer (30 * 1000);
    else
        stopTimer();

    if (onChanged)
        onChanged();
}

juce::File Versions::getFolder() const
{
    if (project == nullptr)
        return {};

    const auto file = project->getFile();

    if (file == juce::File())
        return root.getChildFile ("Untitled");

    // The name for people, a hash of the path so two "Song.tune"s don't share a history.
    const auto hash = juce::String::toHexString (file.getFullPathName().hashCode64()).paddedLeft ('0', 16).substring (0, 8);
    return root.getChildFile (juce::File::createLegalFileName (file.getFileNameWithoutExtension()) + " " + hash);
}

bool Versions::snapshot (const juce::String& note)
{
    if (project == nullptr)
        return false;

    auto xml = project->createSnapshot();

    if (xml == nullptr)
        return false;

    const auto folder = getFolder();

    if (! folder.createDirectory())
        return false;

    const auto now = juce::Time::getCurrentTime();
    auto file = folder.getChildFile (now.formatted ("%Y-%m-%d %H-%M-%S") + ".tune");

    for (int i = 2; file.exists(); ++i)
        file = folder.getChildFile (now.formatted ("%Y-%m-%d %H-%M-%S") + " " + juce::String (i) + ".tune");

    if (! xml->writeTo (file))
        return false;

    // The index: file name, time, note.
    const auto indexFile = folder.getChildFile (indexName);
    auto index = juce::parseXML (indexFile);

    if (index == nullptr || ! index->hasTagName ("VERSIONS"))
        index = std::make_unique<juce::XmlElement> ("VERSIONS");

    auto* entry = index->createNewChildElement ("VERSION");
    entry->setAttribute ("file", file.getFileName());
    entry->setAttribute ("time", juce::String (now.toMilliseconds()));
    entry->setAttribute ("note", note);
    index->writeTo (indexFile);

    lastSnapshotChange = project->getChangeCounter();
    lastSnapshotTime = now;
    prune();

    if (onChanged)
        onChanged();

    return true;
}

juce::Array<Versions::Version> Versions::getVersions() const
{
    juce::Array<Version> result;
    const auto folder = getFolder();

    if (auto index = juce::parseXML (folder.getChildFile (indexName)))
        for (auto* e : index->getChildWithTagNameIterator ("VERSION"))
        {
            const auto file = folder.getChildFile (e->getStringAttribute ("file"));

            if (file.existsAsFile())
                result.insert (0, { file, juce::Time (e->getStringAttribute ("time").getLargeIntValue()), e->getStringAttribute ("note") });
        }

    return result;
}

void Versions::prune()
{
    const auto folder = getFolder();
    const auto indexFile = folder.getChildFile (indexName);
    auto index = juce::parseXML (indexFile);

    if (index == nullptr)
        return;

    // Oldest first in the index: drop from the front until 50 are left.
    juce::Array<juce::XmlElement*> entries;
    for (auto* e : index->getChildWithTagNameIterator ("VERSION"))
        entries.add (e);

    const auto excess = entries.size() - maxVersions;

    for (int i = 0; i < excess; ++i)
    {
        folder.getChildFile (entries[i]->getStringAttribute ("file")).deleteFile();
        index->removeChildElement (entries[i], true);
    }

    if (excess > 0)
        index->writeTo (indexFile);
}

bool Versions::maybeAutoSnapshot (juce::Time now)
{
    // Every few minutes when something changed, but never while playing: writing the
    // snapshot happens on the message thread, so it waits for the transport to stop.
    if (project == nullptr || project->isPlaying() || project->getChangeCounter() == lastSnapshotChange)
        return false;

    if (now - lastSnapshotTime < juce::RelativeTime::minutes (autoSnapshotMinutes))
        return false;

    return snapshot ("Auto");
}

void Versions::timerCallback()
{
    maybeAutoSnapshot (juce::Time::getCurrentTime());
}

} // namespace tune
