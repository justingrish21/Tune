#pragma once

#include "TracktionIncludes.h"
#include "SampleLibrary.h"

namespace tune
{
class PluginCatalog;
class SamplePreview;
class SampleLibrary;
class SampleAnalyser;

/**
    Tracktion's UI hooks for an engine without windows: long tasks (freezing a track) run to
    the end on the calling thread instead of needing a progress window. The app's
    TuneUIBehaviour builds on it.
*/
class BasicUIBehaviour  : public te::UIBehaviour
{
public:
    void runTaskWithProgressBar (te::ThreadPoolJobWithProgress&) override;

    // Tracktion sends MIDI controller moves to the focused Edit's controller mappings, where
    // Tune's controller links take them (Project::handleControllerMove). The open project
    // sets this while it exists.
    te::Edit* getCurrentlyFocusedEdit() override    { return focusedEdit; }
    te::Edit* getLastFocusedEdit() override         { return focusedEdit; }

    te::Edit* focusedEdit = nullptr;
};

/**
    Owns the Tracktion Engine instance and Tune's engine-wide services.

    Message-thread object. Nothing here runs on the audio thread: Tracktion owns the
    audio graph and Tune only talks to it through Tracktion's thread-safe APIs.
*/
class TuneEngine  : private juce::ChangeListener,
                    private SampleLibrary::Listener
{
public:
    struct Options
    {
        /// Folder for settings, plugin list and autosaves. Defaults to the user's app data folder.
        juce::File settingsFolder;

        /// Open the system audio/MIDI devices. Tests turn this off.
        bool initialiseDevices = true;

        /// Scan plugins in a child process (the app). Tests scan nothing so turn it off.
        bool scanPluginsOutOfProcess = true;

        /// Supplies plugin editor windows. Null gives a BasicUIBehaviour (no windows).
        std::unique_ptr<te::UIBehaviour> uiBehaviour;
    };

    explicit TuneEngine (Options);
    ~TuneEngine() override;

    te::Engine& get() noexcept                  { return *engine; }
    PluginCatalog& getPluginCatalog() noexcept  { return *pluginCatalog; }
    /// Auditions files from the sample browser.
    SamplePreview& getSamplePreview() noexcept  { return *samplePreview; }
    SampleLibrary& getSampleLibrary() noexcept  { return *sampleLibrary; }
    /// Key, tempo and tags of the library's samples, worked out in the background and cached.
    SampleAnalyser& getSampleAnalyser() noexcept { return *sampleAnalyser; }

    /// Tune's own preferences live in the same file as Tracktion's settings, under "tune." keys.
    juce::PropertiesFile& getSettings();
    juce::File getSettingsFolder() const        { return settingsFolder; }

    /// The virtual MIDI input the computer keyboard plays through.
    te::MidiInputDevice* getComputerKeyboardDevice() const;
    /// Tracktion's virtual device that merges every enabled hardware MIDI input.
    te::MidiInputDevice* getAllHardwareMidiDevice() const;

    /// Fraction of the audio callback's time budget in use, 0..1. Safe to call from the UI.
    float getCpuUsage() const;

    static constexpr const char* computerKeyboardDeviceName = "Tune Computer Keyboard";

    /// Audio settings a first launch asks for (the device picks the nearest it supports).
    static constexpr double defaultSampleRate = 48000.0;
    static constexpr int defaultBufferSize = 128;

private:
    juce::File settingsFolder;
    struct Behaviour;
    Behaviour* behaviour = nullptr; // owned by the engine
    std::unique_ptr<te::Engine> engine;
    std::unique_ptr<PluginCatalog> pluginCatalog;
    std::unique_ptr<SamplePreview> samplePreview;
    std::unique_ptr<SampleLibrary> sampleLibrary;
    std::unique_ptr<SampleAnalyser> sampleAnalyser;

    void sampleIndexChanged() override;

    void setUpMidiDevices();
    void enableMidiDevices(); // again whenever Tracktion rescans: its devices appear after a scan
    void applyFirstRunAudioDefaults();
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    juce::AudioWorkgroup currentWorkgroup;

    JUCE_DECLARE_NON_COPYABLE (TuneEngine)
};

} // namespace tune
