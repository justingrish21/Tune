# ------------------------------------------------------------------------------
# The Tune app. Included from src/CMakeLists.txt.
# ------------------------------------------------------------------------------
set(TUNE_RESOURCE_DIR "${PROJECT_SOURCE_DIR}/resources")

file(GLOB TUNE_FONT_FILES CONFIGURE_DEPENDS "${TUNE_RESOURCE_DIR}/fonts/*.ttf")
file(GLOB TUNE_ICON_FILES CONFIGURE_DEPENDS "${TUNE_RESOURCE_DIR}/icons/*.svg")

juce_add_binary_data(tune_resources
    HEADER_NAME TuneBinaryData.h
    NAMESPACE TuneBinaryData
    SOURCES ${TUNE_FONT_FILES} ${TUNE_ICON_FILES} "${TUNE_RESOURCE_DIR}/AppIcon.svg")
set_target_properties(tune_resources PROPERTIES FOLDER "Tune")

juce_add_gui_app(Tune
    PRODUCT_NAME "Tune"
    COMPANY_NAME "Tune"
    BUNDLE_ID "com.justingrish.tune"
    VERSION "${PROJECT_VERSION}"
    # The build makes the Mac .icns and the Windows .ico from this.
    ICON_BIG "${TUNE_RESOURCE_DIR}/AppIcon.svg"
    # Recording arrives in phase 6; the usage text has to be in Info.plist before macOS
    # will let any app open an audio input.
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Tune uses audio inputs to record and monitor audio."
    DOCUMENT_EXTENSIONS tune)

target_sources(Tune PRIVATE
    app/Main.cpp
    app/CommandIDs.h
    app/AppActions.h
    app/Session.h                   app/Session.cpp
    app/CrashReporter.h             app/CrashReporter.cpp
    app/MainComponent.h             app/MainComponent.cpp
    app/ComputerKeyboard.h          app/ComputerKeyboard.cpp
    app/PluginWindowKeys.h

    ui/design/Theme.h               ui/design/Theme.cpp
    ui/design/Fonts.h               ui/design/Fonts.cpp
    ui/design/Icons.h               ui/design/Icons.cpp
    ui/design/TuneLookAndFeel.h     ui/design/TuneLookAndFeel.cpp
    ui/design/PanelChrome.h         ui/design/PanelChrome.cpp
    ui/design/Motion.h

    ui/controls/IconButton.h        ui/controls/IconButton.cpp
    ui/controls/ValueField.h        ui/controls/ValueField.cpp
    ui/controls/Knob.h              ui/controls/Knob.cpp
    ui/controls/Fader.h             ui/controls/Fader.cpp
    ui/controls/LevelMeter.h        ui/controls/LevelMeter.cpp
    ui/controls/ReadoutBubble.h     ui/controls/ReadoutBubble.cpp
    ui/controls/SearchField.h       ui/controls/SearchField.cpp
    ui/controls/ColourMenu.h        ui/controls/ColourMenu.cpp
    ui/controls/SegmentedControl.h  ui/controls/SegmentedControl.cpp
    ui/controls/ParameterMenu.h  ui/controls/ParameterMenu.cpp

    ui/shell/TransportBar.h         ui/shell/TransportBar.cpp
    ui/shell/CommandPalette.h       ui/shell/CommandPalette.cpp
    ui/shell/StatusBar.h            ui/shell/StatusBar.cpp
    ui/shell/ChannelList.h          ui/shell/ChannelList.cpp
    ui/shell/PatternSelector.h      ui/shell/PatternSelector.cpp
    ui/shell/PianoRoll.h            ui/shell/PianoRoll.cpp
    ui/shell/Playlist.h             ui/shell/Playlist.cpp
    ui/shell/EditorCommands.h
    ui/shell/Workspace.h            ui/shell/Workspace.cpp
    ui/shell/Inspector.h            ui/shell/Inspector.cpp
    ui/shell/Mixer.h                ui/shell/Mixer.cpp
    ui/shell/PluginBrowser.h        ui/shell/PluginBrowser.cpp
    ui/shell/SampleBrowser.h        ui/shell/SampleBrowser.cpp
    ui/shell/BrowserPanel.h         ui/shell/BrowserPanel.cpp

    ui/panels/AudioSettings.h       ui/panels/AudioSettings.cpp
    ui/panels/PluginManager.h       ui/panels/PluginManager.cpp
    ui/panels/PluginWindow.h        ui/panels/PluginWindow.cpp
    ui/panels/PanelWindow.h         ui/panels/PanelWindow.cpp
    ui/panels/AboutPanel.h          ui/panels/AboutPanel.cpp
    ui/panels/SamplerEditor.h       ui/panels/SamplerEditor.cpp
    ui/panels/EffectEditor.h        ui/panels/EffectEditor.cpp
    ui/panels/ExportPanel.h         ui/panels/ExportPanel.cpp
    ui/panels/VersionsPanel.h       ui/panels/VersionsPanel.cpp)

# Catching keys before plugin editors get them is platform code.
if(APPLE)
    target_sources(Tune PRIVATE app/PluginWindowKeys_mac.mm)
elseif(WIN32)
    target_sources(Tune PRIVATE app/PluginWindowKeys_windows.cpp)
endif()

target_include_directories(Tune PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

target_compile_definitions(Tune PRIVATE
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=0)

target_link_libraries(Tune PRIVATE tune_core tune_resources tune_warnings)

set_target_properties(Tune PROPERTIES FOLDER "Tune")

if(MSVC)
    # Windows: a GUI app without a console window.
    set_target_properties(Tune PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
