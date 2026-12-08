# ------------------------------------------------------------------------------
# tune_core: engine-side code (no UI). Linked by the app and the tests.
# ------------------------------------------------------------------------------
add_library(tune_core STATIC
    engine/TracktionIncludes.h
    engine/Music.h
    engine/TuneEngine.h         engine/TuneEngine.cpp
    engine/PluginCatalog.h      engine/PluginCatalog.cpp
    engine/PluginScanner.h      engine/PluginScanner.cpp
    engine/SamplerPlugin.h      engine/SamplerPlugin.cpp
    engine/LimiterPlugin.h      engine/LimiterPlugin.cpp
    engine/StereoDelayPlugin.h  engine/StereoDelayPlugin.cpp
    engine/BuiltInEffects.h     engine/BuiltInEffects.cpp
    engine/SamplePreview.h      engine/SamplePreview.cpp
    engine/SampleLibrary.h      engine/SampleLibrary.cpp
    engine/ProcessUtils.h       engine/ProcessUtils.cpp
    engine/CrashLog.h           engine/CrashLog.cpp
    engine/Project.h            engine/Project.cpp
    engine/ProjectIDs.h         engine/ProjectPatterns.cpp engine/ProjectPlaylist.cpp
    engine/ProjectMixer.cpp
    engine/ProjectAudio.cpp
    engine/ProjectAutomation.cpp
    engine/ExportPack.h         engine/ExportPack.cpp
    engine/SampleAnalysis.h     engine/SampleAnalysis.cpp
    engine/Versions.h           engine/Versions.cpp
    engine/Templates.h          engine/Templates.cpp
    engine/EffectChains.h       engine/EffectChains.cpp
    engine/AutoFreeze.h         engine/AutoFreeze.cpp
    engine/Autosave.h           engine/Autosave.cpp
    engine/LiveInput.h          engine/LiveInput.cpp)

target_include_directories(tune_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tune_core PUBLIC tune_deps PRIVATE tune_warnings tune_lame)
set_target_properties(tune_core PROPERTIES FOLDER "Tune")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app/Main.cpp")
    include(App.cmake)
endif()
