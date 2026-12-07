#pragma once

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "engine/TuneEngine.h"
#include "engine/Project.h"
#include "engine/PluginCatalog.h"

namespace tune::test
{
/// The engine shared by all tests (created in TestMain with a throwaway settings folder,
/// no audio devices and in-process plugin handling).
TuneEngine& engine();

/// A fresh folder under the system temp directory, deleted when this object goes away.
struct TempFolder
{
    TempFolder() : folder (juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("TuneTests").getChildFile (juce::Uuid().toDashedString()))
    {
        folder.createDirectory();
    }

    ~TempFolder()   { folder.deleteRecursively(); }

    juce::File folder;
};

/// Lets queued async callbacks (listeners, AsyncUpdaters) run.
inline void pumpMessages (int milliseconds = 50)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
}

/// Description of one of Tracktion's built-in plugins, so tests don't need any VST3s installed.
template <typename PluginType>
juce::PluginDescription builtIn (bool isSynth)
{
    auto d = te::PluginManager::createBuiltInPluginDescription<PluginType> (isSynth);
    d.isInstrument = isSynth;
    return d;
}

} // namespace tune::test
