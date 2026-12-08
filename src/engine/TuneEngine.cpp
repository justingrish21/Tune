#include "TuneEngine.h"
#include "PluginCatalog.h"
#include "PluginScanner.h"
#include "SamplerPlugin.h"
#include "LimiterPlugin.h"
#include "StereoDelayPlugin.h"
#include "SamplePreview.h"
#include "SampleLibrary.h"
#include "SampleAnalysis.h"

namespace tune
{
namespace
{
    /// Keeps Tracktion's settings in a folder we choose (tests use a temporary one).
    struct TunePropertyStorage  : public te::PropertyStorage
    {
        TunePropertyStorage (juce::File folderToUse)
            : te::PropertyStorage ("Tune"), folder (std::move (folderToUse))
        {
            folder.createDirectory();
        }

        juce::File getAppPrefsFolder() override         { return folder; }
        juce::File getAppCacheFolder() override         { return folder.getChildFile ("Cache"); }
        juce::String getApplicationVersion() override   { return JUCE_APPLICATION_VERSION_STRING; }

        juce::File folder;
    };
}

//==============================================================================
struct TuneEngine::Behaviour  : public te::EngineBehaviour
{
    Behaviour (bool initDevices, bool outOfProcess)
        : initialiseDevices (initDevices), scanOutOfProcess (outOfProcess) {}

    bool autoInitialiseDeviceManager() override         { return initialiseDevices; }
    bool canScanPluginsOutOfProcess() override          { return scanOutOfProcess; }

    // Only open an output by default, so the Mac never asks for microphone access just
    // because Tune launched. Recording asks for an input in Audio & MIDI Settings.
    bool shouldOpenAudioInputByDefault() override       { return false; }

    // Tracktion allows 4 master plugins and 16 per track by default. The master holds
    // Project::maxEffectSlots effects plus its meter; a track also carries its instrument,
    // fader, meter, a send per insert, an aux return and a freeze point.
    te::EditLimits getEditLimits() override
    {
        te::EditLimits limits;
        limits.maxNumMasterPlugins = 16;
        limits.maxPluginsOnTrack = 64;
        return limits;
    }

    // Recordings go in "<project> Recordings" next to the project file (like bounces), or
    // Documents/Tune/Recordings for a project not saved yet: "<track> Take <n>.wav".
    juce::File getFileForNewAudioRecording (te::Track& track, const juce::String& extension) override
    {
        const auto editFile = track.edit.editFileRetriever != nullptr ? track.edit.editFileRetriever() : juce::File();
        const auto folder = editFile != juce::File()
                              ? editFile.getSiblingFile (editFile.getFileNameWithoutExtension() + " Recordings")
                              : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Tune/Recordings");
        const auto base = juce::File::createLegalFileName (track.getName());

        for (int take = 1;; ++take)
            if (auto f = folder.getChildFile (base + " Take " + juce::String (take) + extension); ! f.exists())
                return f;
    }

    // One audio worker per physical core. Hyper-threads share a core's execution units, and
    // workers spinning on both halves of a core slow each other down at small buffer sizes.
    int getNumberOfCPUsToUseForAudio() override         { return juce::jmax (1, juce::SystemStats::getNumPhysicalCpus()); }

    bool isPluginDisabled (const juce::String& pluginID) override
    {
        auto* c = catalog.load();
        return c != nullptr && c->isDisabled (pluginID);
    }

    void setPluginDisabled (const juce::String& pluginID, bool shouldBeDisabled) override
    {
        if (auto* c = catalog.load())
            c->setDisabled (pluginID, shouldBeDisabled);
    }

    const bool initialiseDevices, scanOutOfProcess;
    std::atomic<PluginCatalog*> catalog { nullptr };
};

//==============================================================================
static juce::File defaultSettingsFolder()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("Application Support").getChildFile ("Tune");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Tune");
   #endif
}

TuneEngine::TuneEngine (Options options)
{
    settingsFolder = options.settingsFolder != juce::File() ? options.settingsFolder : defaultSettingsFolder();
    settingsFolder.createDirectory();

    // Tracktion's audio worker threads join the audio device's workgroup (macOS 11+), so the
    // OS schedules them together with the device's own real-time thread. Must be set before
    // any playback context exists. No effect on Windows.
    te::EditPlaybackContext::enableAudioWorkgroup (true);

    const bool scanOutOfProcess = options.scanPluginsOutOfProcess;
    auto b = std::make_unique<Behaviour> (options.initialiseDevices, options.scanPluginsOutOfProcess);
    behaviour = b.get();

    engine = std::make_unique<te::Engine> (std::make_unique<TunePropertyStorage> (settingsFolder),
                                           options.uiBehaviour != nullptr ? std::move (options.uiBehaviour)
                                                                          : std::make_unique<BasicUIBehaviour>(),
                                           std::move (b));

    // Tune's own instruments.
    engine->getPluginManager().createBuiltInType<SamplerPlugin>();
    engine->getPluginManager().createBuiltInType<LimiterPlugin>();
    engine->getPluginManager().createBuiltInType<StereoDelayPlugin>();

    // Tune's own out-of-process scanner (timeouts, quiet helper exit) instead of Tracktion's.
    if (scanOutOfProcess)
        scanner::install (*engine);

    pluginCatalog = std::make_unique<PluginCatalog> (*engine, getSettings(),
                                                     settingsFolder.getChildFile ("PluginScanInProgress.txt"));
    behaviour->catalog = pluginCatalog.get();
    samplePreview = std::make_unique<SamplePreview> (*engine);
    sampleLibrary = std::make_unique<SampleLibrary> (getSettings());
    sampleAnalyser = std::make_unique<SampleAnalyser> (settingsFolder.getChildFile ("Cache").getChildFile ("SampleAnalysis.xml"));
    sampleLibrary->addListener (this);
    sampleIndexChanged();

    if (options.initialiseDevices)
    {
        applyFirstRunAudioDefaults();
        setUpMidiDevices();

        auto& dm = engine->getDeviceManager().deviceManager;
        currentWorkgroup = dm.getDeviceAudioWorkgroup();
        dm.addChangeListener (this);
    }
}

void TuneEngine::applyFirstRunAudioDefaults()
{
    auto& settings = getSettings();

    if (settings.getBoolValue ("tune.audioDefaultsApplied", false))
        return;

    settings.setValue ("tune.audioDefaultsApplied", true);

    auto& dm = engine->getDeviceManager().deviceManager;
    auto setup = dm.getAudioDeviceSetup();
    setup.sampleRate = defaultSampleRate;
    setup.bufferSize = defaultBufferSize;

    // The device picks the nearest it supports (Windows shared-mode WASAPI fixes its own size).
    [[maybe_unused]] auto error = dm.setAudioDeviceSetup (setup, true);
}

void TuneEngine::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &engine->getDeviceManager())
    {
        enableMidiDevices();
        return;
    }

    // Tracktion hands the device's workgroup to its worker threads only when a playback
    // context is created, and a device change keeps the old contexts. When the workgroup
    // changes (another device), rebuild the contexts so the workers join the new one.
    auto workgroup = engine->getDeviceManager().deviceManager.getDeviceAudioWorkgroup();

    if (workgroup == currentWorkgroup)
        return;

    currentWorkgroup = workgroup;
    te::TransportControl::restartAllTransports (*engine, true); // contexts are reallocated as the handles go
}

TuneEngine::~TuneEngine()
{
    if (engine != nullptr)
    {
        engine->getDeviceManager().deviceManager.removeChangeListener (this);
        engine->getDeviceManager().removeChangeListener (this);
    }

    sampleLibrary->removeListener (this);
    sampleAnalyser.reset();
    sampleLibrary.reset();
    samplePreview.reset();
    behaviour->catalog = nullptr;
    pluginCatalog.reset();
    engine.reset();
}

juce::PropertiesFile& TuneEngine::getSettings()
{
    return engine->getPropertyStorage().getPropertiesFile();
}

void TuneEngine::setUpMidiDevices()
{
    auto& dm = engine->getDeviceManager();

    if (getComputerKeyboardDevice() == nullptr)
        dm.createVirtualMidiDevice (computerKeyboardDeviceName);

    // Tracktion makes its MIDI devices on a timer after a rescan, so they don't exist yet:
    // enable them when its device list changes (and now, for any that already exist).
    dm.addChangeListener (this);
    enableMidiDevices();
}

void TuneEngine::enableMidiDevices()
{
    auto& dm = engine->getDeviceManager();
    const auto ins = dm.getMidiInDevices();

    if (ins.empty())
        return; // not scanned yet

    // First run: turn on every hardware MIDI input so a controller just works.
    auto& settings = getSettings();

    if (! settings.getBoolValue ("tune.midiInputsInitialised", false))
    {
        for (auto& in : ins)
            if (in->getDeviceType() == te::InputDevice::physicalMidiDevice && ! in->isEnabled())
                in->setEnabled (true);

        settings.setValue ("tune.midiInputsInitialised", true);
    }

    // Only on a change: enabling makes Tracktion rescan, which calls back here.
    for (auto* device : { getComputerKeyboardDevice(), getAllHardwareMidiDevice() })
    {
        if (device != nullptr)
        {
            if (! device->isEnabled())
                device->setEnabled (true);

            if (device->getMonitorMode() != te::InputDevice::MonitorMode::on)
                device->setMonitorMode (te::InputDevice::MonitorMode::on);
        }
    }
}

static te::MidiInputDevice* findVirtualDevice (te::Engine& engine, const juce::String& name)
{
    for (auto& in : engine.getDeviceManager().getMidiInDevices())
        if (in->getDeviceType() == te::InputDevice::virtualMidiDevice && in->getName() == name)
            return in.get();

    return nullptr;
}

te::MidiInputDevice* TuneEngine::getComputerKeyboardDevice() const
{
    return findVirtualDevice (*engine, computerKeyboardDeviceName);
}

te::MidiInputDevice* TuneEngine::getAllHardwareMidiDevice() const
{
    return findVirtualDevice (*engine, "All MIDI Ins");
}

float TuneEngine::getCpuUsage() const
{
    return engine->getDeviceManager().getCpuUsage();
}

void TuneEngine::sampleIndexChanged()
{
    // The analyser works through what the library found, skipping what its cache knows.
    sampleAnalyser->setFiles (sampleLibrary->getIndexedFiles());
}

} // namespace tune

//==============================================================================
void tune::BasicUIBehaviour::runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job)
{
    while (job.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)
    {}
}
