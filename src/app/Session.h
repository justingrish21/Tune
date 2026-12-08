#pragma once

#include "engine/Project.h"
#include "engine/Autosave.h"
#include "engine/LiveInput.h"
#include "engine/TuneEngine.h"
#include "engine/Versions.h"

namespace tune
{
/**
    The open project and everything that happens to it as a whole: new, open, save,
    the "save changes?" prompt, autosave and crash recovery. Also keeps the live MIDI
    inputs pointed at the selected channel.

    There is always a project open (an untitled one if nothing else).
*/
class Session  : private Project::Listener
{
public:
    Session (TuneEngine&, LiveInput&);
    ~Session() override;

    Project& project()                  { return *current; }
    TuneEngine& engine()                { return tuneEngine; }
    LiveInput& liveInput()              { return live; }

    /// Call once the main window is showing: offers to restore unsaved work from a crash,
    /// then opens fileToOpen (a project double-clicked in Explorer/Finder) or, if there is
    /// none, the most recent project.
    void start (const juce::File& fileToOpen);

    /// A new untitled project: empty, or a copy of a template (Templates.h).
    void newProject (const juce::File& templateFile = {});
    void openProject();
    void openFile (const juce::File&);
    void save (std::function<void (bool saved)> done = {});
    void saveAs (std::function<void (bool saved)> done = {});

    /// If the project has unsaved changes, asks Save / Don't Save / Cancel.
    /// proceed is called with true unless the user cancelled (or saving failed).
    void askToSaveChanges (std::function<void (bool proceed)> proceed);

    /// Autosaves straight away (before risky moments such as opening a new plugin's window).
    void autosaveNow()                  { autosave.saveNowAndWait(); }

    /// A clean quit: no recovery prompt next time.
    void endCleanly();

    juce::RecentlyOpenedFilesList& getRecentFiles()     { return recentFiles; }

    /// The project's version history (Versions.h): a snapshot on every save and every few
    /// minutes while it changes.
    Versions& getVersions()                             { return versions; }
    /// Replaces the work with a version (the project keeps its file and shows as edited).
    /// The work before is kept as a version first ("Before restore"), so it can come back.
    bool restoreVersion (const juce::File& versionFile);

    /// A/B: hear a version against the current work. beginCompare puts the current work
    /// aside (A) and opens the version (B); showCompared switches between them; endCompare
    /// keeps one. Changes made while comparing aren't kept; opening, saving or a new
    /// project ends the comparison (keeping what is showing).
    bool beginCompare (const juce::File& versionFile);
    bool isComparing() const                            { return compareA != juce::File(); }
    bool isShowingB() const                             { return showingB; }
    bool showCompared (bool showB);
    void endCompare (bool keepB);

    struct Listener
    {
        virtual ~Listener() = default;
        /// The current project is about to be replaced: drop every pointer into it.
        virtual void sessionProjectAboutToChange() {}
        /// A different project is now open.
        virtual void sessionProjectChanged() {}
    };

    void addListener (Listener* l)      { listeners.add (l); }
    void removeListener (Listener* l)   { listeners.remove (l); }

    /// Shows a themed alert. Kept here so every part of the UI reports problems the same way.
    void showError (const juce::String& title, const juce::String& message);

private:
    TuneEngine& tuneEngine;
    LiveInput& live;
    std::unique_ptr<Project> current;
    Autosave autosave;
    Versions versions;
    juce::File compareA, compareB;
    bool showingB = false, swappingVersions = false;
    bool loadVersion (const juce::File&);
    void dropComparison();
    juce::RecentlyOpenedFilesList recentFiles;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ScopedMessageBox promptBox, errorBox; // separate, so an error can show from inside a prompt callback
    juce::ListenerList<Listener> listeners;

    juce::File autosaveFolder() const;
    void setProject (std::unique_ptr<Project>);
    void loadFile (const juce::File&);
    void offerRecovery (const Autosave::Recovery&, const juce::File& fileToOpenOtherwise);
    juce::File lastProjectToReopen();
    void openAfterFirstPaint (const juce::File&);
    void addToRecent (const juce::File&);
    void routeLiveInput();
    juce::File defaultFolder() const;

    void projectStructureChanged() override     { routeLiveInput(); }
    void projectSelectionChanged() override     { routeLiveInput(); }

    JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
    JUCE_DECLARE_NON_COPYABLE (Session)
};

} // namespace tune
