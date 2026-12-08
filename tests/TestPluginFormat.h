#pragma once

#include "engine/TracktionIncludes.h"

#include <csignal>

namespace tune::test
{
/**
    A fake plugin format for scanner tests. What "scanning" a file does depends on its name:
    "good:<name>" describes one plugin called <name>, "hang" never returns, "crash" crashes
    the process, "trap" raises SIGTRAP (a breakpoint on Windows). The test executable
    registers it in its scanner helper mode.
*/
class TestPluginFormat  : public juce::AudioPluginFormat
{
public:
    static constexpr const char* formatName = "TuneTest";

    juce::String getName() const override   { return formatName; }

    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& results, const juce::String& file) override
    {
        if (file == "hang")
            for (;;)
                juce::Thread::sleep (1000);

        if (file == "crash")
        {
            volatile int* nowhere = nullptr;
            *nowhere = 1;
        }

        if (file == "trap") // what a failed check in a plugin or WebKit raises
        {
           #if JUCE_WINDOWS
            __debugbreak();
           #else
            std::raise (SIGTRAP);
           #endif
        }

        if (file.startsWith ("good:"))
        {
            auto d = std::make_unique<juce::PluginDescription>();
            d->name = file.fromFirstOccurrenceOf ("good:", false, false);
            d->pluginFormatName = formatName;
            d->fileOrIdentifier = file;
            d->manufacturerName = "Tune Tests";
            d->category = "Synth";
            d->isInstrument = true;
            d->uniqueId = d->deprecatedUid = d->name.hashCode();
            results.add (d.release());
        }
    }

    bool fileMightContainThisPluginType (const juce::String&) override             { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& id) override    { return id; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override            { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override             { return true; }
    bool canScanForPlugins() const override                                         { return true; }
    bool isTrivialToScan() const override                                           { return false; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override                     { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }

    void createPluginInstance (const juce::PluginDescription&, double, int, PluginCreationCallback callback) override
    {
        callback (nullptr, "Test format has no plugins to load");
    }
};

} // namespace tune::test
