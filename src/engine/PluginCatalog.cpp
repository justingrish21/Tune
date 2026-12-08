#include "PluginCatalog.h"
#include "BuiltInEffects.h"

namespace tune
{
namespace keys
{
    static constexpr const char* favourites    = "tune.pluginFavourites";
    static constexpr const char* disabled      = "tune.pluginDisabled";
    static constexpr const char* customFolders = "tune.pluginFolders";
}

static bool isScannableFormat (const juce::AudioPluginFormat& f)
{
    return f.getName() == "VST3" || f.getName() == "AudioUnit";
}

//==============================================================================
class PluginCatalog::ScanThread  : public juce::Thread
{
public:
    ScanThread (PluginCatalog& c, bool full)
        : juce::Thread ("Tune plugin scan"), catalog (c), fullRescan (full) {}

    ~ScanThread() override
    {
        cancel();
        stopThread (10000);
    }

    void cancel()
    {
        cancelled = true;
        signalThreadShouldExit();

        if (auto& abort = catalog.engine.getPluginManager().abortCurrentPluginScan)
            abort();
    }

    void run() override
    {
        auto& pm = catalog.engine.getPluginManager();
        auto& list = pm.knownPluginList;
        auto custom = catalog.getCustomFolders();

        juce::Array<juce::AudioPluginFormat*> formats;

        for (auto* f : pm.pluginFormatManager.getFormats())
            if (isScannableFormat (*f))
                formats.add (f);

        for (int i = 0; i < formats.size() && ! threadShouldExit(); ++i)
        {
            auto& format = *formats.getUnchecked (i);
            auto paths = format.getDefaultLocationsToSearch();

            if (format.getName() == "VST3")
                for (auto& folder : custom)
                    paths.addIfNotAlreadyThere (juce::File (folder));

            juce::PluginDirectoryScanner scanner (list, format, paths, true, catalog.deadMansPedal, false);
            juce::String name;

            for (;;)
            {
                if (threadShouldExit())
                    break;

                {
                    const juce::ScopedLock sl (statusLock);
                    currentFile = scanner.getNextPluginFileThatWillBeScanned();
                }

                progress = (static_cast<float> (i) + scanner.getProgress()) / static_cast<float> (formats.size());
                catalog.triggerAsyncUpdate();

                if (! scanner.scanNextFile (! fullRescan, name))
                    break;
            }

            // A cancelled scan reports its last file as failed, which would block it forever.
            if (cancelled)
                list.removeFromBlacklist (getFileBeingScanned());

            // Forget plugins whose files have been deleted.
            if (! cancelled)
                for (auto& desc : list.getTypesForFormat (format))
                    if (! format.doesPluginStillExist (desc))
                        list.removeType (desc);
        }

        progress = 1.0f;
        finished = true;
        catalog.triggerAsyncUpdate();
    }

    juce::String getFileBeingScanned() const
    {
        const juce::ScopedLock sl (statusLock);
        return currentFile;
    }

    PluginCatalog& catalog;
    const bool fullRescan;
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> finished { false }, cancelled { false };
    juce::CriticalSection statusLock;
    juce::String currentFile;
};

//==============================================================================
PluginCatalog::PluginCatalog (te::Engine& e, juce::PropertiesFile& s, juce::File pedal)
    : engine (e), settings (s), deadMansPedal (std::move (pedal))
{
    loadPrefs();
    engine.getPluginManager().knownPluginList.addChangeListener (this);
}

PluginCatalog::~PluginCatalog()
{
    scanThread.reset();
    cancelPendingUpdate();
    engine.getPluginManager().knownPluginList.removeChangeListener (this);
}

juce::Array<juce::PluginDescription> PluginCatalog::getPlugins() const
{
    juce::Array<juce::PluginDescription> result;

    for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
        if (d.pluginFormatName == "VST3" || d.pluginFormatName == "AudioUnit")
            result.add (d);

    // Tune's own effects, listed like installed ones.
    result.addArray (builtin::getEffects());

    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b)
    {
        return a.name.compareNatural (b.name, false) < 0;
    });

    return result;
}

juce::String PluginCatalog::idOf (const juce::PluginDescription& d)
{
    return d.createIdentifierString();
}

juce::String PluginCatalog::categoryOf (const juce::PluginDescription& d)
{
    if (d.isInstrument)
        return "Instrument";

    // VST3 categories look like "Fx|Reverb" or "Fx|EQ|Filter"; AU uses names like "Effect".
    auto parts = juce::StringArray::fromTokens (d.category, "|", "");
    parts.removeString ("Fx");
    parts.removeEmptyStrings();

    if (parts.isEmpty() || parts[0].equalsIgnoreCase ("Effect") || parts[0].equalsIgnoreCase ("Effects"))
        return "Effect";

    return parts[0];
}

juce::String PluginCatalog::formatLabelOf (const juce::PluginDescription& d)
{
    if (builtin::isBuiltIn (d))
        return "Built-in";

    return d.pluginFormatName == "AudioUnit" ? juce::String ("AU") : d.pluginFormatName;
}

//==============================================================================
bool PluginCatalog::isFavourite (const juce::String& id) const
{
    const juce::ScopedLock sl (prefsLock);
    return favourites.contains (id);
}

void PluginCatalog::setFavourite (const juce::String& id, bool shouldBe)
{
    {
        const juce::ScopedLock sl (prefsLock);

        if (shouldBe == favourites.contains (id))
            return;

        if (shouldBe) favourites.add (id);
        else          favourites.removeString (id);
    }

    savePrefs();
    notifyChanged();
}

bool PluginCatalog::isDisabled (const juce::String& id) const
{
    const juce::ScopedLock sl (prefsLock);
    return disabled.contains (id);
}

void PluginCatalog::setDisabled (const juce::String& id, bool shouldBe)
{
    {
        const juce::ScopedLock sl (prefsLock);

        if (shouldBe == disabled.contains (id))
            return;

        if (shouldBe) disabled.add (id);
        else          disabled.removeString (id);
    }

    savePrefs();
    notifyChanged();
}

//==============================================================================
juce::StringArray PluginCatalog::getDefaultFolders() const
{
    juce::StringArray result;

    for (auto* f : engine.getPluginManager().pluginFormatManager.getFormats())
        if (f->getName() == "VST3")
            for (int i = 0; i < f->getDefaultLocationsToSearch().getNumPaths(); ++i)
                result.add (f->getDefaultLocationsToSearch().getRawString (i));

    return result;
}

juce::StringArray PluginCatalog::getCustomFolders() const
{
    const juce::ScopedLock sl (prefsLock);
    return customFolders;
}

void PluginCatalog::addCustomFolder (const juce::File& folder)
{
    {
        const juce::ScopedLock sl (prefsLock);

        if (customFolders.contains (folder.getFullPathName()))
            return;

        customFolders.add (folder.getFullPathName());
    }

    savePrefs();
    notifyChanged();
}

void PluginCatalog::removeCustomFolder (const juce::String& folder)
{
    {
        const juce::ScopedLock sl (prefsLock);
        customFolders.removeString (folder);
    }

    savePrefs();
    notifyChanged();
}

//==============================================================================
void PluginCatalog::startScan (bool fullRescan)
{
    if (isScanning())
        return;

    scanThread = std::make_unique<ScanThread> (*this, fullRescan);
    scanThread->startThread (juce::Thread::Priority::background);
    triggerAsyncUpdate();
}

void PluginCatalog::cancelScan()
{
    if (scanThread != nullptr)
        scanThread->cancel();
}

bool PluginCatalog::isScanning() const
{
    return scanThread != nullptr && ! scanThread->finished;
}

float PluginCatalog::getScanProgress() const
{
    return scanThread != nullptr ? scanThread->progress.load() : 0.0f;
}

juce::String PluginCatalog::getFileBeingScanned() const
{
    return scanThread != nullptr ? scanThread->getFileBeingScanned() : juce::String();
}

juce::StringArray PluginCatalog::getBlockedFiles() const
{
    return engine.getPluginManager().knownPluginList.getBlacklistedFiles();
}

void PluginCatalog::unblockFile (const juce::String& file)
{
    engine.getPluginManager().knownPluginList.removeFromBlacklist (file);
}

//==============================================================================
static juce::StringArray readList (juce::PropertiesFile& s, const char* key)
{
    auto list = juce::StringArray::fromLines (s.getValue (key));
    list.removeEmptyStrings();
    return list;
}

void PluginCatalog::loadPrefs()
{
    const juce::ScopedLock sl (prefsLock);
    favourites    = readList (settings, keys::favourites);
    disabled      = readList (settings, keys::disabled);
    customFolders = readList (settings, keys::customFolders);
}

void PluginCatalog::savePrefs()
{
    const juce::ScopedLock sl (prefsLock);
    settings.setValue (keys::favourites, favourites.joinIntoString ("\n"));
    settings.setValue (keys::disabled, disabled.joinIntoString ("\n"));
    settings.setValue (keys::customFolders, customFolders.joinIntoString ("\n"));
}

void PluginCatalog::notifyChanged()
{
    listeners.call ([] (Listener& l) { l.pluginCatalogChanged(); });
}

void PluginCatalog::changeListenerCallback (juce::ChangeBroadcaster*)
{
    notifyChanged();
}

void PluginCatalog::handleAsyncUpdate()
{
    const bool done = scanThread != nullptr && scanThread->finished;

    listeners.call ([] (Listener& l) { l.pluginScanStateChanged(); });

    if (done)
    {
        scanThread.reset();
        listeners.call ([] (Listener& l) { l.pluginScanStateChanged(); });
        notifyChanged();
    }
}

} // namespace tune
