#pragma once

#include "Session.h"
#include "AppActions.h"
#include "ComputerKeyboard.h"
#include "ui/shell/TransportBar.h"
#include "ui/shell/StatusBar.h"
#include "ui/shell/ChannelList.h"
#include "ui/shell/PianoRoll.h"
#include "ui/shell/Playlist.h"
#include "ui/shell/Workspace.h"
#include "ui/shell/Inspector.h"
#include "ui/shell/Mixer.h"
#include "ui/shell/BrowserPanel.h"
#include "ui/panels/PanelWindow.h"
#include "ui/design/Theme.h"
#include "ui/design/PanelChrome.h"
#include "ui/controls/ParameterMenu.h"
#include "ui/shell/CommandPalette.h"
#include "engine/AutoFreeze.h"
#include "engine/Templates.h"
#include "engine/EffectChains.h"

namespace tune
{
/**
    The main window's content: transport bar on top, browser on the left, the editors
    (playlist, channel rack, piano roll, mixer) in the middle, inspector on the right, status bar at the bottom.

    It is also where every command is described (name, shortcut, menu) and performed, and
    it carries out the AppActions the panels ask for.
*/
class MainComponent  : public juce::Component,
                       public juce::ApplicationCommandTarget,
                       public juce::MenuBarModel,
                       public juce::DragAndDropContainer,
                       public AppActions,
                       public ui::ParameterActions,
                       private Session::Listener,
                       private juce::FocusChangeListener,
                       private juce::Timer
{
public:
    MainComponent (Session&, juce::ApplicationCommandManager&, ComputerKeyboard&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    /// The window title for the current project ("Song — Edited").
    juce::String getWindowTitle() const;

    // ApplicationCommandTarget
    juce::ApplicationCommandTarget* getNextCommandTarget() override     { return juce::JUCEApplication::getInstance(); }
    void getAllCommands (juce::Array<juce::CommandID>&) override;
    void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform (const InvocationInfo&) override;

    // MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int menuItemID, int topLevelMenuIndex) override;

    // AppActions
    void addInstrument (const juce::PluginDescription&) override;
    void addEffect (const juce::PluginDescription&) override;
    void applyEffectChain (const juce::File&, te::PluginList* target = nullptr) override;
    juce::Array<juce::File> getEffectChains() override;
    void promptSaveEffectChain();
    /// A small "name it" prompt (templates, effect chains); onName gets the trimmed name.
    void askForName (const juce::String& title, const juce::String& message, const juce::String& suggested,
                     std::function<void (const juce::String&)> onName);
    void addSamplerChannel (const juce::File&) override;
    void setChannelSample (te::EditItemID, const juce::File&) override;
    void fitSampleToKey (te::AudioTrack&, const juce::File&);
    void showAddInstrumentMenu (juce::Component* target) override;
    void showAddEffectMenu (juce::Component* target) override;
    void showPluginManager() override;
    void startRenamingSelectedChannel() override;
    void showPianoRoll() override;
    void showChannelRack() override;
    void flash (const juce::String&) override;
    bool isAutoFrozen (const te::AudioTrack&) const override;
    void runCommand (int commandID) override    { commandManager.invokeDirectly (commandID, true); }

    // ParameterActions (right-click on a knob or fader)
    void addParameterMenuItems (juce::PopupMenu&, te::AutomatableParameter&) override;

private:
    Session& session;
    juce::ApplicationCommandManager& commandManager;
    ComputerKeyboard& keyboard;

    ui::TransportBar transport;
    ui::BrowserPanel browser;
    ui::Playlist playlist;
    ui::ChannelList channels;
    ui::PianoRoll pianoRoll;
    ui::Mixer mixer;
    ui::Workspace workspace;
    ui::Inspector inspector;
    juce::Viewport inspectorView;
    ui::PanelFrame browserFrame, inspectorFrame;   // round the floating panels' corners
    ui::StatusBar statusBar;
   #if ! JUCE_MAC
    juce::MenuBarComponent menuBar { this };
   #endif

    std::unique_ptr<ui::PanelWindow> audioSettingsWindow, pluginManagerWindow, exportWindow, aboutWindow, versionsWindow;
    void showVersions();
    juce::PopupMenu createTemplateMenu();   ///< one item per template (empty when there are none)
    void chooseNewProject();
    void promptSaveAsTemplate();
    std::unique_ptr<juce::AlertWindow> namePrompt;

    /// The editor the Edit menu works on: the one used last (playlist or piano roll).
    ui::EditorCommands* lastEditor = nullptr;
    ui::EditorCommands* editor() const;

    // Panel slide animation: 0 = hidden, 1 = shown.
    bool browserShown = true, inspectorShown = true;
    float browserAmount = 1.0f, inspectorAmount = 1.0f;
    juce::String lastTitle;

    void showAudioSettings();
    void showAbout();
    void setBrowserShown (bool);
    void setInspectorShown (bool);
    void toggleAppearance();
    void setAccent (ui::Accent);
    void selectAdjacentChannel (int delta);
    void showInstrumentWindow();
    void togglePane (juce::Component&);
    void toggleDetached (juce::Component&);
    void switchFullScreen (juce::Component& pane);
    void setFullScreenShown (juce::Component& pane, bool);
    bool isFullScreen (const juce::Component& pane) const;
    void routeChannelsToOwnInserts();
    juce::Component* fullScreenPane = nullptr;   // the pane filling the main window, if any
    struct { bool browser = false, inspector = false, windowFullScreen = false; } stateBeforeFullScreen;
    void showExport();
    void showCommandPalette();
    void showKeyMenu();
    void closeCommandPalette();
    std::unique_ptr<ui::CommandPalette> palette;

    // Auto-freeze, one per project; the watcher tells it when the user is busy.
    std::unique_ptr<AutoFreeze> autoFreeze;
    struct ActivityWatcher;
    std::unique_ptr<ActivityWatcher> activityWatcher;
    void createAutoFreeze();
    void updateWindowTitle();
    juce::String describeStateForCrashReport() const;

    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override;
    void globalFocusChanged (juce::Component*) override;
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE (MainComponent)
};

} // namespace tune
