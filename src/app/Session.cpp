#include "Session.h"

namespace tune
{
static constexpr const char* recentFilesKey = "tune.recentFiles";
static constexpr const char* lastFolderKey = "tune.lastProjectFolder";
static constexpr const char* reopeningKey = "tune.reopeningProject";

Session::Session (TuneEngine& e, LiveInput& l)
    : tuneEngine (e), live (l), autosave (e.getSettingsFolder().getChildFile ("Autosave")),
      versions (e.getSettingsFolder().getChildFile ("Versions"))
{
    recentFiles.setMaxNumberOfItems (10);
    recentFiles.restoreFromString (tuneEngine.getSettings().getValue (recentFilesKey));
    recentFiles.removeNonExistentFiles();

    // Start with an empty project. Autosave isn't pointed at it until start() has dealt with
    // any recovery, so a crash while the recovery prompt is up can't lose the old autosave.
    current = Project::createNew (tuneEngine);
    current->addListener (this);
}

Session::~Session()
{
    live.routeTo (nullptr, nullptr);
    versions.setProject (nullptr);
    dropComparison();

    if (current != nullptr)
        current->removeListener (this);
}

//==============================================================================
bool Session::loadVersion (const juce::File& versionFile)
{
    // A version loads like crash recovery: same file, marked as unsaved.
    juce::String error;
    auto loaded = Project::loadRecovered (tuneEngine, versionFile, current->getFile(), error);

    if (loaded == nullptr)
    {
        showError ("Couldn't open that version", error);
        return false;
    }

    const juce::ScopedValueSetter<bool> swapping (swappingVersions, true);
    setProject (std::move (loaded));
    return true;
}

bool Session::restoreVersion (const juce::File& versionFile)
{
    if (isComparing())
        endCompare (true);

    versions.snapshot ("Before restore");

    return loadVersion (versionFile);
}

bool Session::beginCompare (const juce::File& versionFile)
{
    if (isComparing())
        endCompare (false);

    // A is the work as it is now, kept aside in a file of its own.
    auto xml = current->createSnapshot();
    const auto stash = tuneEngine.getSettingsFolder().getChildFile ("Versions").getChildFile ("Compare A.tune");

    if (xml == nullptr || ! stash.getParentDirectory().createDirectory() || ! xml->writeTo (stash))
    {
        showError ("Couldn't compare", "The current work couldn't be put aside in " + stash.getFullPathName() + ".");
        return false;
    }

    compareA = stash;
    compareB = versionFile;

    if (! loadVersion (versionFile))
    {
        dropComparison();
        return false;
    }

    showingB = true;
    listeners.call ([] (Listener& l) { l.sessionProjectChanged(); });   // the panel shows the comparison
    return true;
}

bool Session::showCompared (bool showB)
{
    if (! isComparing() || showB == showingB)
        return isComparing();

    if (! loadVersion (showB ? compareB : compareA))
        return false;

    showingB = showB;
    listeners.call ([] (Listener& l) { l.sessionProjectChanged(); });
    return true;
}

void Session::endCompare (bool keepB)
{
    if (! isComparing())
        return;

    if (keepB != showingB)
        showCompared (keepB);

    dropComparison();
    listeners.call ([] (Listener& l) { l.sessionProjectChanged(); });
}

void Session::dropComparison()
{
    if (compareA != juce::File())
        compareA.deleteFile();

    compareA = juce::File();
    compareB = juce::File();
    showingB = false;
}

juce::File Session::autosaveFolder() const
{
    return tuneEngine.getSettingsFolder().getChildFile ("Autosave");
}

juce::File Session::defaultFolder() const
{
    juce::File last (tuneEngine.getSettings().getValue (lastFolderKey));

    if (last.isDirectory())
        return last;

    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
}

void Session::start (const juce::File& fileToOpen)
{
    const auto file = fileToOpen.existsAsFile() ? fileToOpen : lastProjectToReopen();

    if (auto recovery = Autosave::findRecovery (autosaveFolder()))
    {
        offerRecovery (*recovery, file);
        return;
    }

    autosave.setProject (current.get());
    versions.setProject (current.get());
    routeLiveInput();
    openAfterFirstPaint (file);
}

juce::File Session::lastProjectToReopen()
{
    auto& settings = tuneEngine.getSettings();

    // If Tune died while reopening the last project last time (a plugin in it crashed), don't
    // reopen it again, or it would crash on every launch.
    if (settings.containsKey (reopeningKey))
    {
        settings.removeValue (reopeningKey);
        settings.saveIfNeeded();
        return {};
    }

    return recentFiles.getNumFiles() > 0 ? recentFiles.getFile (0) : juce::File();
}

void Session::openAfterFirstPaint (const juce::File& file)
{
    if (! file.existsAsFile())
        return;

    // Let the window draw first so Tune appears at once, then load (plugins take the time).
    juce::WeakReference<Session> weak (this);

    juce::MessageManager::callAsync ([weak, file]
    {
        auto* self = weak.get();
        if (self == nullptr)
            return;

        auto& settings = self->tuneEngine.getSettings();
        settings.setValue (reopeningKey, file.getFullPathName());
        settings.saveIfNeeded(); // on disk before any plugin gets a chance to crash

        self->loadFile (file);

        settings.removeValue (reopeningKey);
        settings.saveIfNeeded();
    });
}

void Session::offerRecovery (const Autosave::Recovery& recovery, const juce::File& fileToOpenOtherwise)
{
    const auto name = recovery.originalFile != juce::File() ? "\"" + recovery.originalFile.getFileNameWithoutExtension() + "\""
                                                            : juce::String ("an untitled project");

    auto options = juce::MessageBoxOptions()
                       .withIconType (juce::MessageBoxIconType::NoIcon)
                       .withTitle ("Restore unsaved work?")
                       .withMessage ("Tune didn't quit normally last time. Changes to " + name + " were autosaved at "
                                       + recovery.savedAt.toString (false, true, false) + " on "
                                       + recovery.savedAt.toString (true, false) + ".\n\n"
                                       "Restore them, or discard them and start fresh?")
                       .withButton ("Restore", 1)
                       .withButton ("Discard", 0);

    juce::WeakReference<Session> weak (this);

    promptBox = juce::AlertWindow::showScopedAsync (options, [weak, recovery, fileToOpenOtherwise] (int result)
    {
        auto* self = weak.get();
        if (self == nullptr)
            return;

        if (result == 1)
        {
            juce::String error;
            auto restored = Project::loadRecovered (self->tuneEngine, recovery.autosaveFile, recovery.originalFile, error);

            if (restored != nullptr)
            {
                Autosave::discardRecovery (self->autosaveFolder());
                self->setProject (std::move (restored));  // autosaves the restored work straight away
                return;
            }

            self->showError ("Couldn't restore the autosave", error);
        }

        Autosave::discardRecovery (self->autosaveFolder());
        self->autosave.setProject (self->current.get());
        self->versions.setProject (self->current.get());
        self->routeLiveInput();

        self->openAfterFirstPaint (fileToOpenOtherwise);
    });
}

//==============================================================================
void Session::setProject (std::unique_ptr<Project> p)
{
    jassert (p != nullptr);

    listeners.call ([] (Listener& l) { l.sessionProjectAboutToChange(); });

    live.routeTo (nullptr, nullptr);
    autosave.setProject (nullptr);
    versions.setProject (nullptr);

    if (! swappingVersions)
        dropComparison();   // another project: the comparison is over

    if (current != nullptr)
    {
        current->removeListener (this);

        for (auto* plugin : te::getAllPlugins (current->getEdit(), false))
            if (plugin->windowState != nullptr)
                plugin->windowState->hideWindowForShutdown();
    }

    current = std::move (p);
    current->addListener (this);

    autosave.setProject (current.get());
    versions.setProject (current.get());
    routeLiveInput();

    listeners.call ([] (Listener& l) { l.sessionProjectChanged(); });
}

void Session::routeLiveInput()
{
    live.routeTo (current.get(), current != nullptr ? current->getSelectedChannel() : nullptr);
}

void Session::addToRecent (const juce::File& f)
{
    recentFiles.addFile (f);
    tuneEngine.getSettings().setValue (recentFilesKey, recentFiles.toString());
    tuneEngine.getSettings().setValue (lastFolderKey, f.getParentDirectory().getFullPathName());
}

//==============================================================================
void Session::newProject (const juce::File& templateFile)
{
    askToSaveChanges ([this, templateFile] (bool proceed)
    {
        if (! proceed)
            return;

        if (templateFile == juce::File())
        {
            setProject (Project::createNew (tuneEngine));
            return;
        }

        juce::String error;

        if (auto made = Project::createFromTemplate (tuneEngine, templateFile, error))
            setProject (std::move (made));
        else
            showError ("Couldn't start from that template", error);
    });
}

void Session::openProject()
{
    askToSaveChanges ([this] (bool proceed)
    {
        if (! proceed)
            return;

        chooser = std::make_unique<juce::FileChooser> ("Open Project", defaultFolder(),
                                                       juce::String ("*") + Project::fileExtension);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (auto f = fc.getResult(); f.existsAsFile())
                                      loadFile (f);
                              });
    });
}

void Session::openFile (const juce::File& f)
{
    if (f == current->getFile())
        return;

    askToSaveChanges ([this, f] (bool proceed)
    {
        if (proceed)
            loadFile (f);
    });
}

void Session::loadFile (const juce::File& f)
{
    juce::MouseCursor::showWaitCursor();
    juce::String error;
    auto loaded = Project::load (tuneEngine, f, error);
    juce::MouseCursor::hideWaitCursor();

    if (loaded == nullptr)
    {
        recentFiles.removeFile (f);
        tuneEngine.getSettings().setValue (recentFilesKey, recentFiles.toString());
        showError ("Couldn't open the project", error);
        return;
    }

    addToRecent (f);
    setProject (std::move (loaded));
}

void Session::save (std::function<void (bool)> done)
{
    if (current->getFile() == juce::File())
    {
        saveAs (std::move (done));
        return;
    }

    const bool ok = current->save();

    if (ok)
    {
        addToRecent (current->getFile());
        autosave.setProject (current.get()); // nothing unsaved now: drops the old autosave
        versions.snapshot ("Saved");

        if (isComparing())
        {
            dropComparison();   // saving keeps what is showing
            listeners.call ([] (Listener& l) { l.sessionProjectChanged(); });
        }
    }
    else
    {
        showError ("Couldn't save the project",
                   "\"" + current->getFile().getFullPathName() + "\" couldn't be written. "
                   "Check that the drive has space and the folder isn't read-only, or use Save As.");
    }

    if (done)
        done (ok);
}

void Session::saveAs (std::function<void (bool)> done)
{
    auto suggested = current->getFile() != juce::File()
                       ? current->getFile()
                       : defaultFolder().getChildFile ("Untitled" + juce::String (Project::fileExtension));

    chooser = std::make_unique<juce::FileChooser> ("Save Project", suggested, juce::String ("*") + Project::fileExtension);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, done] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();

                              if (f == juce::File())
                              {
                                  if (done) done (false);
                                  return;
                              }

                              const bool ok = current->saveAs (f);

                              if (ok)
                              {
                                  addToRecent (current->getFile());
                                  autosave.setProject (current.get());
                                  dropComparison();
                                  versions.snapshot ("Saved");
                                  listeners.call ([] (Listener& l) { l.sessionProjectChanged(); }); // name changed
                              }
                              else
                              {
                                  showError ("Couldn't save the project",
                                             "\"" + f.getFullPathName() + "\" couldn't be written.");
                              }

                              if (done) done (ok);
                          });
}

void Session::askToSaveChanges (std::function<void (bool)> proceed)
{
    if (! current->hasUnsavedChanges())
    {
        proceed (true);
        return;
    }

    auto options = juce::MessageBoxOptions()
                     .withIconType (juce::MessageBoxIconType::NoIcon)
                     .withTitle ("Save changes to \"" + current->getName() + "\"?")
                     .withMessage ("Your changes will be lost if you don't save them.")
                     .withButton ("Save", 1)
                     .withButton ("Don't Save", 2)
                     .withButton ("Cancel", 0);

    juce::WeakReference<Session> weak (this);

    promptBox = juce::AlertWindow::showScopedAsync (options, [weak, proceed] (int result)
    {
        auto* self = weak.get();
        if (self == nullptr)
            return;

        if (result == 1)
            self->save ([proceed] (bool saved) { proceed (saved); });
        else
            proceed (result == 2);
    });
}

void Session::endCleanly()
{
    live.allNotesOff();
    live.routeTo (nullptr, nullptr);
    autosave.endSessionCleanly();
}

void Session::showError (const juce::String& title, const juce::String& message)
{
    errorBox = juce::AlertWindow::showScopedAsync (
        juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::NoIcon, title, message, "OK"), nullptr);
}

} // namespace tune
