#include "TuneEngine.h"
#include "PluginCatalog.h"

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

    // Recording arrives in phase 6. Until then only open an output, so the Mac never
    // asks for microphone access just because Tune launched.
    bool shouldOpenAudioInputByDefault() override       { return false; }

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

    auto b = std::make_unique<Behaviour> (options.initialiseDevices, options.scanPluginsOutOfProcess);
    behaviour = b.get();

    engine = std::make_unique<te::Engine> (std::make_unique<TunePropertyStorage> (settingsFolder),
                                           std::move (options.uiBehaviour),
                                           std::move (b));

    pluginCatalog = std::make_unique<PluginCatalog> (*engine, getSettings(),
                                                     settingsFolder.getChildFile ("PluginScanInProgress.txt"));
    behaviour->catalog = pluginCatalog.get();

    if (options.initialiseDevices)
        setUpMidiDevices();
}

TuneEngine::~TuneEngine()
{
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

    dm.dispatchPendingUpdates();

    // First run: turn on every hardware MIDI input so a controller just works.
    auto& settings = getSettings();

    if (! settings.getBoolValue ("tune.midiInputsInitialised", false))
    {
        for (auto& in : dm.getMidiInDevices())
            if (in->getDeviceType() == te::InputDevice::physicalMidiDevice)
                in->setEnabled (true);

        settings.setValue ("tune.midiInputsInitialised", true);
    }

    for (auto* device : { getComputerKeyboardDevice(), getAllHardwareMidiDevice() })
    {
        if (device != nullptr)
        {
            device->setEnabled (true);
            device->setMonitorMode (te::InputDevice::MonitorMode::on);
        }
    }

    dm.dispatchPendingUpdates();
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

} // namespace tune
