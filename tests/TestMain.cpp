#include <catch2/catch_session.hpp>
#include "TestHelpers.h"
#include "TestPluginFormat.h"
#include "engine/PluginScanner.h"

namespace tune::test
{
[[noreturn]] void crashOnPurpose (const juce::File& folder); // CrashLogTests.cpp
}

namespace tune::test
{
static TuneEngine* sharedEngine = nullptr;

TuneEngine& engine()
{
    jassert (sharedEngine != nullptr);
    return *sharedEngine;
}
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    // The crash log test starts this executable to crash it.
    for (int i = 1; i < argc; ++i)
        if (juce::String (argv[i]).startsWith ("--tune-crash-test="))
            tune::test::crashOnPurpose (juce::File (juce::String (argv[i]).fromFirstOccurrenceOf ("=", false, false)));

    // The scanner tests start this executable as their plugin scanner helper.
    if (tune::scanner::startHelperIfRequested (juce::StringArray (argv + 1, argc - 1).joinIntoString (" "),
                                               [] (auto& formats) { formats.addFormat (std::make_unique<tune::test::TestPluginFormat>()); }))
    {
       #if JUCE_MAC
        // In this console executable [NSApp run] (runDispatchLoop) returns at once on the
        // Mac, so pump the run loop directly. The helper ends with _Exit when let go.
        while (juce::MessageManager::getInstance()->runDispatchLoopUntil (1000))
        {
        }
       #else
        juce::MessageManager::getInstance()->runDispatchLoop();
       #endif

        // The helper normally ends with _Exit when the scanner lets it go; note it if not.
        if (auto log = juce::SystemStats::getEnvironmentVariable ("TUNE_SCAN_HELPER_LOG", {}); log.isNotEmpty())
            juce::File (log).appendText ("test helper: dispatch loop ended\n");

        return 0;
    }

    tune::test::TempFolder settings;

    tune::TuneEngine::Options options;
    options.settingsFolder = settings.folder;
    options.initialiseDevices = false;
    options.scanPluginsOutOfProcess = false;

    auto engine = std::make_unique<tune::TuneEngine> (std::move (options));
    tune::test::sharedEngine = engine.get();

    const int result = Catch::Session().run (argc, argv);

    tune::test::sharedEngine = nullptr;
    engine.reset();
    return result;
}
