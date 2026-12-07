#include <catch2/catch_session.hpp>
#include "TestHelpers.h"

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
