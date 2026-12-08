#include "MainComponent.h"
#include "PluginWindowKeys.h"
#include "ui/design/Theme.h"
#include "ui/design/TuneLookAndFeel.h"
#include "ui/panels/PluginWindow.h"

#include <csignal>
#include <exception>

namespace tune
{
namespace
{
    /// Where the last crash's stack trace goes (set once the settings folder is known).
    juce::File crashLogFile;

    void writeCrashLog (const juce::String& what)
    {
        // Not async-signal-safe, but the process is going down anyway and a stack trace
        // is worth the risk.
        if (crashLogFile != juce::File())
            crashLogFile.replaceWithText (juce::Time::getCurrentTime().toString (true, true) + "  Tune "
                                          + JUCE_APPLICATION_VERSION_STRING + "\n" + what + "\n\n"
                                          + juce::SystemStats::getStackBacktrace());
    }

    void installCrashLogging (const juce::File& folder)
    {
        crashLogFile = folder.getChildFile ("Crash.log");
        juce::SystemStats::setApplicationCrashHandler ([] (void* info)
        {
            juce::String what ("Crashed");
           #if JUCE_WINDOWS
            // info is an EXCEPTION_POINTERS*; its first member points at the EXCEPTION_RECORD, whose
            // first member is the exception code (avoids pulling <windows.h> in here).
            if (auto** record = static_cast<juce::uint32**> (info); record != nullptr && *record != nullptr)
                what << ": exception 0x" << juce::String::toHexString ((juce::int64) **record);
           #else
            juce::ignoreUnused (info);
           #endif
            writeCrashLog (what);
        });
        std::signal (SIGABRT, [] (int) { writeCrashLog ("abort() was called"); });
        std::set_terminate ([] { writeCrashLog ("std::terminate (unhandled exception)"); std::abort(); });
    }

    ui::Accent accentFromName (const juce::String& name)
    {
        for (auto a : ui::Theme::allAccents)
            if (ui::Theme::accentName (a).equalsIgnoreCase (name))
                return a;

        return ui::Accent::blue;
    }
}

//==============================================================================
class MainWindow  : public juce::DocumentWindow
{
public:
    MainWindow (Session& s, juce::ApplicationCommandManager& cm, ComputerKeyboard& k)
        : juce::DocumentWindow ("Tune", ui::colours().window, juce::DocumentWindow::allButtons),
          session (s), keyboard (k), commandManager (cm)
    {
        setUsingNativeTitleBar (true);
        setResizable (true, false);
        setResizeLimits (900, 560, 10000, 10000);

        content = new MainComponent (s, cm, k);
        setContentOwned (content, false);

       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (content);
       #endif

        // Shortcuts and the typing keyboard work wherever focus is in the window.
        addKeyListener (cm.getKeyMappings());
        addKeyListener (&keyboard);

        auto& settings = session.engine().getSettings();
        const auto state = settings.getValue ("tune.windowState");

        const auto fitsOnScreen = [this]
        {
            auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
            return display != nullptr && display->userBounds.getSmallestIntegerContainer().contains (getScreenBounds());
        };

        if (state.isEmpty() || ! restoreWindowStateFromString (state) || ! fitsOnScreen())
        {
            // 1280 x 800, or smaller on small screens, always clear of the taskbar/menu bar.
            auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.getSmallestIntegerContainer().reduced (24);
            centreWithSize (juce::jmin (1280, area.getWidth()), juce::jmin (800, area.getHeight()));
        }

        setName (content->getWindowTitle());
        setVisible (true);
        content->grabKeyboardFocus();
    }

    ~MainWindow() override
    {
        session.engine().getSettings().setValue ("tune.windowState", getWindowStateAsString());
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #endif
        removeKeyListener (&keyboard);
        clearContentComponent();
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

    /// Performs the command a shortcut key is mapped to, as if it had been pressed in this
    /// window (used for keys pressed while a plugin window is in front).
    bool performShortcut (const juce::KeyPress& key)
    {
        const auto id = commandManager.getKeyMappings()->findCommandForKeyPress (key);

        if (id == 0)
            return false;

        juce::ApplicationCommandTarget::InvocationInfo info (id);
        info.invocationMethod = juce::ApplicationCommandTarget::InvocationInfo::fromKeyPress;
        info.keyPress = key;
        info.isKeyDown = true;
        return content->invoke (info, false);
    }

    void activeWindowStatusChanged() override
    {
        // A key released while another window has focus never reaches us: let go of everything.
        if (! isActiveWindow())
            keyboard.releaseAll();
    }

    void lookAndFeelChanged() override
    {
        juce::DocumentWindow::lookAndFeelChanged();
        setBackgroundColour (ui::colours().window);
    }

private:
    Session& session;
    ComputerKeyboard& keyboard;
    juce::ApplicationCommandManager& commandManager;
    MainComponent* content = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

//==============================================================================
class TuneApplication  : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }

    // The out-of-process plugin scanner is another copy of this app.
    bool moreThanOneInstanceAllowed() override             { return true; }

    void initialise (const juce::String& commandLine) override
    {
        if (te::PluginManager::startChildProcessPluginScan (commandLine))
            return; // this process is a plugin scanner; it quits itself when done

        lookAndFeel = std::make_unique<ui::TuneLookAndFeel>();
        juce::LookAndFeel::setDefaultLookAndFeel (lookAndFeel.get());

        TuneEngine::Options options;
        auto behaviour = std::make_unique<ui::TuneUIBehaviour>();
        uiBehaviour = behaviour.get();
        options.uiBehaviour = std::move (behaviour);
        engine = std::make_unique<TuneEngine> (std::move (options));
        installCrashLogging (engine->getSettingsFolder());

        auto& settings = engine->getSettings();
        ui::Theme::get().setAccent (accentFromName (settings.getValue ("tune.accent", "blue")));
        ui::Theme::get().setAppearance (settings.getValue ("tune.appearance", "dark") == "light" ? ui::Appearance::light
                                                                                                  : ui::Appearance::dark);

        liveInput = std::make_unique<LiveInput> (*engine);
        session = std::make_unique<Session> (*engine, *liveInput);
        commandManager = std::make_unique<juce::ApplicationCommandManager>();
        commandManager->registerAllCommandsForTarget (this);
        keyboard = std::make_unique<ComputerKeyboard> (*liveInput, settings);

        mainWindow = std::make_unique<MainWindow> (*session, *commandManager, *keyboard);

        // Plugin windows: the typing keyboard still plays, and shortcuts still work.
        uiBehaviour->onUnusedKey = [this] (const juce::KeyPress& key) { return mainWindow->performShortcut (key); };
        uiBehaviour->onActiveWindowChanged = [this] (bool isActive)
        {
            if (! isActive)
                keyboard->releaseAll();             // key-ups after this never reach Tune
            else if (pluginWindowKeys != nullptr)
                pluginWindowKeys->moveToFront();    // ahead of any key hook the plugin installed
        };
        pluginWindowKeys = std::make_unique<PluginWindowKeys> (
            [this] (juce::juce_wchar key, bool isDown) { return keyboard->handleKeyFromPluginWindow (key, isDown); },
            [] (juce::Component& window) { return ui::TuneUIBehaviour::isPluginWindow (window); });

        session->start (fileFromCommandLine (commandLine));
    }

    void shutdown() override
    {
        pluginWindowKeys.reset();

        if (uiBehaviour != nullptr)
        {
            uiBehaviour->onUnusedKey = nullptr;
            uiBehaviour->onActiveWindowChanged = nullptr;
        }

        mainWindow.reset();
        keyboard.reset();
        commandManager.reset();
        session.reset();
        liveInput.reset();
        engine.reset();

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        lookAndFeel.reset();
    }

    void systemRequestedQuit() override
    {
        if (session == nullptr)
        {
            quit();
            return;
        }

        if (quitting)
            return;

        quitting = true;
        session->askToSaveChanges ([this] (bool proceed)
        {
            quitting = false;

            if (proceed)
            {
                session->endCleanly();
                quit();
            }
        });
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (session == nullptr)
            return;

        if (auto file = fileFromCommandLine (commandLine); file.existsAsFile())
            session->openFile (file);
    }

private:
    std::unique_ptr<ui::TuneLookAndFeel> lookAndFeel;
    std::unique_ptr<TuneEngine> engine;
    std::unique_ptr<LiveInput> liveInput;
    std::unique_ptr<Session> session;
    std::unique_ptr<juce::ApplicationCommandManager> commandManager;
    std::unique_ptr<ComputerKeyboard> keyboard;
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<PluginWindowKeys> pluginWindowKeys;
    ui::TuneUIBehaviour* uiBehaviour = nullptr; // owned by the engine
    bool quitting = false;

    static juce::File fileFromCommandLine (const juce::String& commandLine)
    {
        for (auto& arg : juce::StringArray::fromTokens (commandLine, true))
        {
            auto path = arg.unquoted();

            if (juce::File::isAbsolutePath (path))
                if (juce::File f (path); f.hasFileExtension (".tune"))
                    return f;
        }

        return {};
    }
};

} // namespace tune

START_JUCE_APPLICATION (tune::TuneApplication)
