#include "Autosave.h"
#include "Project.h"

namespace tune
{
static juce::File markerIn (const juce::File& folder)   { return folder.getChildFile ("Session.json"); }

Autosave::Autosave (juce::File f, int intervalSeconds)
    : folder (std::move (f))
{
    folder.createDirectory();
    markerFile = markerIn (folder);
    autosaveFile = folder.getChildFile ("Autosave-" + juce::Uuid().toDashedString() + ".tune");
    startTimer (intervalSeconds * 1000);
}

Autosave::~Autosave()
{
    stopTimer();
    writer.removeAllJobs (false, 10000);
}

void Autosave::setProject (Project* p)
{
    writer.removeAllJobs (false, 10000);
    project = p;
    lastSavedCounter = project != nullptr ? project->getChangeCounter() : 0;
    autosaveFile.deleteFile();
    writeMarker();

    // A recovered project starts out unsaved, so save it straight away: if Tune crashes
    // again before the first timer tick the recovered work must not be lost.
    if (project != nullptr && project->hasUnsavedChanges())
        autosaveIfNeeded (false);
}

void Autosave::writeMarker()
{
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty ("autosave", autosaveFile.existsAsFile() ? autosaveFile.getFullPathName() : juce::String());
    o->setProperty ("project", project != nullptr ? project->getFile().getFullPathName() : juce::String());
    o->setProperty ("time", juce::Time::getCurrentTime().toISO8601 (true));

    markerFile.replaceWithText (juce::JSON::toString (juce::var (o.get())));
}

void Autosave::autosaveIfNeeded (bool wait)
{
    if (project == nullptr)
        return;

    const bool changedSinceAutosave = project->getChangeCounter() != lastSavedCounter
                                       || ! autosaveFile.existsAsFile();

    if (! project->hasUnsavedChanges() || ! changedSinceAutosave)
        return;

    lastSavedCounter = project->getChangeCounter();
    std::shared_ptr<juce::XmlElement> snapshot (project->createSnapshot().release());

    if (snapshot == nullptr)
        return;

    auto target = autosaveFile;
    auto done = std::make_shared<juce::WaitableEvent>();
    juce::WeakReference<Autosave> weak (this);

    writer.addJob ([snapshot, target, done, weak]
    {
        juce::TemporaryFile temp (target);

        if (snapshot->writeTo (temp.getFile()))
            temp.overwriteTargetFileWithTemporary();

        done->signal();

        // Point the session marker at the new autosave. The message thread owns the marker.
        juce::MessageManager::callAsync ([weak]
        {
            if (auto* self = weak.get())
                self->writeMarker();
        });
    });

    if (wait)
    {
        done->wait (30000);
        writeMarker();
    }
}

void Autosave::saveNowAndWait()
{
    autosaveIfNeeded (true);
}

void Autosave::timerCallback()
{
    autosaveIfNeeded (false);
}

void Autosave::endSessionCleanly()
{
    stopTimer();
    writer.removeAllJobs (false, 10000);
    autosaveFile.deleteFile();
    markerFile.deleteFile();
    project = nullptr;
}

std::optional<Autosave::Recovery> Autosave::findRecovery (const juce::File& folder)
{
    auto marker = markerIn (folder);

    if (! marker.existsAsFile())
        return std::nullopt;

    auto json = juce::JSON::parse (marker);
    auto autosavePath = json["autosave"].toString();
    auto projectPath = json["project"].toString();

    if (autosavePath.isEmpty() || ! juce::File (autosavePath).existsAsFile())
    {
        // The last session ended badly but had nothing unsaved.
        discardRecovery (folder);
        return std::nullopt;
    }

    Recovery r;
    r.autosaveFile = juce::File (autosavePath);
    r.originalFile = projectPath.isNotEmpty() ? juce::File (projectPath) : juce::File();
    r.savedAt = r.autosaveFile.getLastModificationTime();
    return r;
}

void Autosave::discardRecovery (const juce::File& folder)
{
    auto marker = markerIn (folder);
    auto json = juce::JSON::parse (marker);

    if (auto path = json["autosave"].toString(); path.isNotEmpty())
        juce::File (path).deleteFile();

    marker.deleteFile();
}

} // namespace tune
