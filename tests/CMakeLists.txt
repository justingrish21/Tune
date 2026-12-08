add_executable(tune_tests
    TestMain.cpp
    TestHelpers.h
    MusicTests.cpp
    TimingTests.cpp
    ProjectTests.cpp
    AutosaveTests.cpp
    ChannelTests.cpp
    SamplerTests.cpp
    MixerTests.cpp
    EffectTests.cpp
    AudioTests.cpp
    ExternalPluginTests.cpp
    LiveInputTests.cpp
    ComputerKeyboardTests.cpp
    PatternTests.cpp
    PlaylistTests.cpp
    RackTests.cpp
    ScannerTests.cpp
    CrashLogTests.cpp
    ThemeTests.cpp
    AutomationTests.cpp
    ExportTests.cpp
    SmartBrowserTests.cpp
    VersionsTests.cpp
    TemplateTests.cpp
    EffectChainTests.cpp
    AutoFreezeTests.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/design/Theme.cpp
    TestPluginFormat.h
    ${PROJECT_SOURCE_DIR}/src/app/ComputerKeyboard.cpp
    PerformanceTests.cpp)

target_link_libraries(tune_tests PRIVATE tune_core tune_warnings Catch2::Catch2)
set_target_properties(tune_tests PROPERTIES FOLDER "Tune")

add_test(NAME tune_tests COMMAND tune_tests --reporter console --durations yes)
