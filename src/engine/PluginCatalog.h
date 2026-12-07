#pragma once

#include "TracktionIncludes.h"

namespace tune
{
/**
    Tune's view of the installed plugins: Tracktion's KnownPluginList plus Tune's own
    per-plugin preferences (favourites, disabled) and custom VST3 folders.

    Scanning runs on a background thread. Each plugin file is examined in a child
    process (Tracktion's out-of-process scanner), so a plugin that crashes while being
    scanned only kills the helper process; the file is then put on the blocked list.
*/
class PluginCatalog  : private juce::ChangeListener,
                       private juce::AsyncUpdater
{
public:
    PluginCatalog (te::Engine&, juce::PropertiesFile& settings, juce::File deadMansPedalFile);
    ~PluginCatalog() override;

    //==============================================================================
    /// Every scanned VST3/AU plugin, sorted by name.
    juce::Array<juce::PluginDescription> getPlugins() const;

    /// Stable key used for preferences (matches Tracktion's plugin identifier string).
    static juce::String idOf (const juce::PluginDescription&);
    /// "Instrument", or a short effect category such as "Reverb", "EQ" or "Effect".
    static juce::String categoryOf (const juce::PluginDescription&);
    static juce::String formatLabelOf (const juce::PluginDescription&);

    bool isFavourite (const juce::String& pluginID) const;
    void setFavourite (const juce::String& pluginID, bool);

    /// Thread safe: Tracktion asks this whenever it is about to load a plugin.
    bool isDisabled (const juce::String& pluginID) const;
    void setDisabled (const juce::String& pluginID, bool);

    //==============================================================================
    juce::StringArray getDefaultFolders() const;
    juce::StringArray getCustomFolders() const;
    void addCustomFolder (const juce::File&);
    void removeCustomFolder (const juce::String&);

    //==============================================================================
    /// Scans new and changed plugin files, or every file when fullRescan is true.
    void startScan (bool fullRescan);
    void cancelScan();
    bool isScanning() const;
    float getScanProgress() const;
    juce::String getFileBeingScanned() const;

    /// Files that crashed or hung the scanner. They are skipped until retried.
    juce::StringArray getBlockedFiles() const;
    void unblockFile (const juce::String&);

    //==============================================================================
    struct Listener
    {
        virtual ~Listener() = default;
        /// The plugin list or a preference changed.
        virtual void pluginCatalogChanged() = 0;
        /// A scan started, progressed or finished.
        virtual void pluginScanStateChanged() {}
    };

    void addListener (Listener* l)      { listeners.add (l); }
    void removeListener (Listener* l)   { listeners.remove (l); }

private:
    te::Engine& engine;
    juce::PropertiesFile& settings;
    juce::File deadMansPedal;

    mutable juce::CriticalSection prefsLock;
    juce::StringArray favourites, disabled, customFolders;

    class ScanThread;
    std::unique_ptr<ScanThread> scanThread;
    juce::ListenerList<Listener> listeners;

    void loadPrefs();
    void savePrefs();
    void notifyChanged();
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void handleAsyncUpdate() override;

    JUCE_DECLARE_NON_COPYABLE (PluginCatalog)
};

} // namespace tune
