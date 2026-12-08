# tune_deps: JUCE + Tracktion Engine compiled exactly once into a static library.
#
# JUCE modules are INTERFACE targets whose sources compile into every target that links
# them. Linking them into one static library and re-exporting its include dirs and
# definitions (the pattern from JUCE's CMake API docs) lets the app, the engine library
# and the tests share a single compiled copy.

add_library(tune_deps STATIC)

target_link_libraries(tune_deps
    PRIVATE
        tracktion::tracktion_core
        tracktion::tracktion_graph
        tracktion::tracktion_engine
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_extra
        juce::juce_osc
    PUBLIC
        juce::juce_recommended_config_flags)

target_compile_definitions(tune_deps
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_PLUGINHOST_VST3=1
        # Time-stretching (tempo-matched previews, audio clips): Signalsmith Stretch, MIT.
        TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
        JUCE_PLUGINHOST_AU=$<BOOL:${APPLE}>
        JUCE_PLUGINHOST_LADSPA=0
        JUCE_PLUGINHOST_LV2=0
        JUCE_ASIO=$<BOOL:${TUNE_ASIO_INCLUDE_DIR}>
        JUCE_SILENCE_XCODE_15_LINKER_WARNING=1
        JUCE_APPLICATION_NAME_STRING="Tune"
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")

if(TUNE_ASIO_INCLUDE_DIR)
    target_include_directories(tune_deps PRIVATE "${TUNE_ASIO_INCLUDE_DIR}")
endif()

if(APPLE)
    target_link_libraries(tune_deps PUBLIC "-framework AudioUnit" "-framework CoreAudioKit")
    target_compile_options(tune_deps PUBLIC "-fno-aligned-allocation")
endif()

if(MSVC)
    target_compile_options(tune_deps PRIVATE /bigobj /MP)
endif()

target_compile_definitions(tune_deps INTERFACE $<TARGET_PROPERTY:tune_deps,COMPILE_DEFINITIONS>)
target_include_directories(tune_deps INTERFACE $<TARGET_PROPERTY:tune_deps,INCLUDE_DIRECTORIES>)

set_target_properties(tune_deps PROPERTIES
    POSITION_INDEPENDENT_CODE TRUE
    VISIBILITY_INLINES_HIDDEN TRUE
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    FOLDER "Dependencies")

# Warning flags applied to Tune's own code only.
add_library(tune_warnings INTERFACE)
if(MSVC)
    target_compile_options(tune_warnings INTERFACE /W4 /permissive- /wd4100 /wd4505)
else()
    target_compile_options(tune_warnings INTERFACE -Wall -Wextra -Wshadow -Wno-unused-parameter)
endif()
