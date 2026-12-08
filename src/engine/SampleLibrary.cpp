#include "SampleLibrary.h"
#include "SamplerPlugin.h"

namespace tune
{
namespace keys
{
    static constexpr const char* folders    = "tune.samples.folders";
    static constexpr const char* favourites = "tune.samples.favourites";
}

static juce::Array<juce::File> readFiles (juce::PropertiesFile& s, const char* key)
{
    juce::Array<juce::File> files;

    for (auto& path : juce::StringArray::fromLines (s.getValue (key)))
        if (juce::File::isAbsolutePath (path.trim()))
            files.addIfNotAlreadyThere (juce::File (path.trim()));

    return files;
}

static juce::String joinPaths (const juce::Array<juce::File>& files)
{
    juce::StringArray paths;
    for (auto& f : files)
        paths.add (f.getFullPathName());
    return paths.joinIntoString ("\n");
}

//==============================================================================
class SampleLibrary::Indexer  : public juce::Thread
{
public:
    Indexer (SampleLibrary& o, juce::Array<juce::File> roots)
        : juce::Thread ("Tune sample index"), owner (o), folders (std::move (roots))
    {
        startThread (juce::Thread::Priority::low);
    }

    ~Indexer() override   { stopThread (10000); }

    void run() override
    {
        auto result = std::make_unique<std::vector<Entry>>();
        const auto wildcard = SamplerPlugin::getWildcard();

        for (auto& root : folders)
        {
            for (const auto& item : juce::RangedDirectoryIterator (root, true, wildcard, juce::File::findFiles))
            {
                if (threadShouldExit())
                    return;

                if ((int) result->size() >= maxIndexedFiles)
                    break;

                const auto& f = item.getFile();
                result->push_back ({ f, f.getRelativePathFrom (root).toLowerCase() });
            }
        }

        {
            const juce::ScopedLock sl (owner.pendingLock);
            owner.pending = std::move (result);
        }

        owner.triggerAsyncUpdate();
    }

private:
    SampleLibrary& owner;
    juce::Array<juce::File> folders;
};

//==============================================================================
SampleLibrary::SampleLibrary (juce::PropertiesFile& s) : settings (s)
{
    folders = readFiles (settings, keys::folders);
    favourites = readFiles (settings, keys::favourites);
    reindex();
}

SampleLibrary::~SampleLibrary()
{
    indexer.reset();
    cancelPendingUpdate();
}

void SampleLibrary::save()
{
    settings.setValue (keys::folders, joinPaths (folders));
    settings.setValue (keys::favourites, joinPaths (favourites));
    settings.saveIfNeeded();
}

bool SampleLibrary::addFolder (const juce::File& folder)
{
    if (! folder.isDirectory() || folders.contains (folder))
        return false;

    folders.add (folder);
    save();
    listeners.call ([] (Listener& l) { l.sampleLibraryChanged(); });
    reindex();
    return true;
}

void SampleLibrary::removeFolder (const juce::File& folder)
{
    if (! folders.contains (folder))
        return;

    folders.removeAllInstancesOf (folder);
    save();
    listeners.call ([] (Listener& l) { l.sampleLibraryChanged(); });
    reindex();
}

bool SampleLibrary::isFavourite (const juce::File& f) const
{
    return favourites.contains (f);
}

void SampleLibrary::setFavourite (const juce::File& f, bool shouldBe)
{
    if (shouldBe == isFavourite (f))
        return;

    if (shouldBe)   favourites.add (f);
    else            favourites.removeAllInstancesOf (f);

    save();
    listeners.call ([] (Listener& l) { l.sampleLibraryChanged(); });
}

bool SampleLibrary::isAudioFile (const juce::File& f)
{
    return SamplerPlugin::canLoad (f);
}

//==============================================================================
void SampleLibrary::reindex()
{
    indexer.reset();   // stops a run in progress
    indexer = std::make_unique<Indexer> (*this, folders);
}

bool SampleLibrary::isIndexing() const
{
    if (indexer != nullptr && indexer->isThreadRunning())
        return true;

    const juce::ScopedLock sl (pendingLock);
    return pending != nullptr;
}

bool SampleLibrary::waitForIndex (int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;

    while (isIndexing())
    {
        if (juce::Time::getMillisecondCounter() > end)
            return false;

        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        else
            juce::Thread::sleep (10);

        handleUpdateNowIfNeeded();
    }

    return true;
}

void SampleLibrary::handleAsyncUpdate()
{
    std::unique_ptr<std::vector<Entry>> result;

    {
        const juce::ScopedLock sl (pendingLock);
        result = std::move (pending);
    }

    if (result == nullptr)
        return;

    index = std::move (*result);
    folderCounts.clear();
    listeners.call ([] (Listener& l) { l.sampleIndexChanged(); });
}

int SampleLibrary::getFileCount (const juce::File& folder) const
{
    const auto key = folder.getFullPathName();

    if (auto it = folderCounts.find (key); it != folderCounts.end())
        return it->second;

    const auto prefix = key.endsWithChar (juce::File::getSeparatorChar()) ? key : key + juce::File::getSeparatorString();
    int count = 0;

    for (auto& e : index)
        if (e.file.getFullPathName().startsWithIgnoreCase (prefix))
            ++count;

    folderCounts[key] = count;
    return count;
}

juce::Array<juce::File> SampleLibrary::getIndexedFiles() const
{
    juce::Array<juce::File> files;
    files.ensureStorageAllocated ((int) index.size());

    for (auto& e : index)
        files.add (e.file);

    return files;
}

juce::Array<juce::File> SampleLibrary::search (const juce::String& query, int maxResults) const
{
    juce::Array<juce::File> starts, contains;
    auto words = juce::StringArray::fromTokens (query.toLowerCase(), " ", "\"");
    words.removeEmptyStrings();
    const auto whole = query.trim().toLowerCase();

    if (words.isEmpty())
        return {};

    for (auto& e : index)
    {
        bool all = true;
        for (auto& w : words)
            if (w.isNotEmpty() && ! e.searchText.contains (w))
                { all = false; break; }

        if (! all)
            continue;

        if (e.file.getFileName().toLowerCase().startsWith (whole))
            starts.add (e.file);
        else
            contains.add (e.file);

        if (starts.size() >= maxResults)
            break;
    }

    starts.addArray (contains, 0, juce::jmax (0, maxResults - starts.size()));
    return starts;
}

} // namespace tune
