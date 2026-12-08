#pragma once

#include "TracktionIncludes.h"

namespace tune
{
/**
    The sample browser's model: the folders the user added (remembered in settings),
    favourite samples, and a search index of every audio file in those folders.

    The index is built on a background thread whenever the folders change (or on
    reindex()); search() runs on the message thread against the finished index.
*/
class SampleLibrary  : private juce::AsyncUpdater
{
public:
    explicit SampleLibrary (juce::PropertiesFile& settings);
    ~SampleLibrary() override;

    //==============================================================================
    juce::Array<juce::File> getFolders() const       { return folders; }
    /// Adds a folder (ignored if it is already there or doesn't exist). Returns true if added.
    bool addFolder (const juce::File&);
    void removeFolder (const juce::File&);

    bool isFavourite (const juce::File&) const;
    void setFavourite (const juce::File&, bool);
    juce::Array<juce::File> getFavourites() const     { return favourites; }

    /// True for files the sampler can load (by extension).
    static bool isAudioFile (const juce::File&);

    //==============================================================================
    /// Rebuilds the search index in the background.
    void reindex();
    bool isIndexing() const;
    int getNumIndexedFiles() const                    { return (int) index.size(); }
    /// How many samples the index has in a folder and its subfolders (counted once per index).
    int getFileCount (const juce::File& folder) const;
    /// Waits for indexing to finish (tests). Returns false on timeout.
    bool waitForIndex (int timeoutMs);

    /// Files whose path inside their folder contains every word of the query, best
    /// matches (name starts with the query) first.
    juce::Array<juce::File> search (const juce::String& query, int maxResults = 500) const;
    /// Every file in the index (an empty query lists them all, in index order).
    juce::Array<juce::File> getIndexedFiles() const;

    /// The most files the index holds.
    static constexpr int maxIndexedFiles = 200000;

    //==============================================================================
    struct Listener
    {
        virtual ~Listener() = default;
        /// Folders or favourites changed.
        virtual void sampleLibraryChanged() {}
        /// The search index was rebuilt.
        virtual void sampleIndexChanged() {}
    };

    void addListener (Listener* l)        { listeners.add (l); }
    void removeListener (Listener* l)     { listeners.remove (l); }

private:
    struct Entry
    {
        juce::File file;
        juce::String searchText;   // lower-case path inside its folder
    };

    class Indexer;

    juce::PropertiesFile& settings;
    juce::Array<juce::File> folders, favourites;
    std::vector<Entry> index;
    mutable std::map<juce::String, int> folderCounts;   // cleared when the index changes
    juce::ListenerList<Listener> listeners;

    std::unique_ptr<Indexer> indexer;
    mutable juce::CriticalSection pendingLock;   // message thread <-> indexer thread only
    std::unique_ptr<std::vector<Entry>> pending;

    void save();
    void handleAsyncUpdate() override;

    JUCE_DECLARE_NON_COPYABLE (SampleLibrary)
};

} // namespace tune
