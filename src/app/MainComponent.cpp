#include "MainComponent.h"
#include "CommandIDs.h"
#include "engine/Music.h"
#include "ui/design/Theme.h"
#include "ui/panels/AudioSettings.h"
#include "ui/panels/PluginManager.h"
#include "ui/panels/PluginWindow.h"

namespace tune
{
namespace
{
    constexpr int recentFilesBaseID = 8000;
    constexpr int accentBaseID = 9000;
    [[maybe_unused]] constexpr int menuBarHeight = 26; // Windows only: the Mac uses the system menu bar

    const juce::String emDash = juce::String::fromUTF8 (" \xe2\x80\x94 ");
}

MainComponent::MainComponent (Session& s, juce::ApplicationCommandManager& cm, ComputerKeyboard& k)
    : session (s), commandManager (cm), keyboard (k),
      transport (s, cm),
      browser (s.engine().getPluginCatalog(), *this),
      channels (s, *this),
      pianoRoll (s, *this),
      workspace (s.engine().getSettings()),
      inspector (s, *this),
      statusBar (s, k)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    auto& settings = session.engine().getSettings();
    browserShown = settings.getBoolValue ("tune.showBrowser", true);
    inspectorShown = settings.getBoolValue ("tune.showInspector", true);
    browserAmount = browserShown ? 1.0f : 0.0f;
    inspectorAmount = inspectorShown ? 1.0f : 0.0f;

    addAndMakeVisible (transport);
    addAndMakeVisible (browser);
    workspace.addPane (channels, "rack", true, 1.0);
    workspace.addPane (pianoRoll, "pianoRoll", true, 1.4);
    addAndMakeVisible (workspace);
    inspectorView.setViewedComponent (&inspector, false);
    inspectorView.setScrollBarsShown (true, false);
    addAndMakeVisible (inspectorView);
    addAndMakeVisible (statusBar);
   #if ! JUCE_MAC
    addAndMakeVisible (menuBar);
   #endif

    browser.onFinishedSearching = [this] { grabKeyboardFocus(); };
    keyboard.onStateChanged = [this] { commandManager.commandStatusChanged(); };

    commandManager.registerAllCommandsForTarget (this);
    transport.updateTooltips();
    transport.setPanelStates (browserShown, inspectorShown);

    session.addListener (this);
    startTimerHz (4);

    // First launch: look for plugins straight away so the browser isn't empty.
    auto& catalog = session.engine().getPluginCatalog();
    if (! settings.getBoolValue ("tune.firstScanDone", false))
    {
        settings.setValue ("tune.firstScanDone", true);
        catalog.startScan (false);
    }
}

MainComponent::~MainComponent()
{
    session.removeListener (this);
    audioSettingsWindow.reset();
    pluginManagerWindow.reset();
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (ui::colours().window);
}

void MainComponent::paintOverChildren (juce::Graphics& g)
{
    g.setColour (ui::colours().separator);

    if (browserAmount > 0.0f)
        g.fillRect (browser.getRight(), browser.getY(), 1, browser.getHeight());

    if (inspectorAmount > 0.0f)
        g.fillRect (inspectorView.getX() - 1, inspectorView.getY(), 1, inspectorView.getHeight());
}

void MainComponent::resized()
{
    auto r = getLocalBounds();

   #if ! JUCE_MAC
    menuBar.setBounds (r.removeFromTop (menuBarHeight));
   #endif

    transport.setBounds (r.removeFromTop (ui::metrics::transportHeight));
    statusBar.setBounds (r.removeFromBottom (26));

    // Panels slide in from the edges; their width stays fixed while they move.
    const auto ease = [] (float t) { return 1.0f - std::pow (1.0f - t, 3.0f); };
    const int bw = juce::roundToInt (ui::metrics::browserWidth * ease (browserAmount));
    const int iw = juce::roundToInt (ui::metrics::inspectorWidth * ease (inspectorAmount));

    browser.setBounds (r.getX() - (ui::metrics::browserWidth - bw), r.getY(), ui::metrics::browserWidth, r.getHeight());
    browser.setVisible (bw > 0);
    r.removeFromLeft (bw);

    inspectorView.setBounds (r.getRight() - iw, r.getY(), ui::metrics::inspectorWidth, r.getHeight());
    inspectorView.setVisible (iw > 0);
    inspector.fitToViewport();
    r.removeFromRight (iw);

    workspace.setBounds (r);
}

juce::String MainComponent::getWindowTitle() const
{
    auto& p = session.project();
    return p.getName() + (p.hasUnsavedChanges() ? emDash + "Edited" : juce::String());
}

void MainComponent::updateWindowTitle()
{
    const auto title = getWindowTitle();

    if (title != lastTitle)
    {
        lastTitle = title;

        if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
            window->setName (title);
    }
}

void MainComponent::sessionProjectChanged()
{
    updateWindowTitle();
    commandManager.commandStatusChanged();
}

void MainComponent::timerCallback()
{
    // Slide panels towards their targets.
    bool animating = false;
    const float step = 1.0f / (0.18f * 60.0f); // ~180 ms at 60 Hz

    for (auto [amount, shown] : { std::pair<float*, bool> { &browserAmount, browserShown },
                                  std::pair<float*, bool> { &inspectorAmount, inspectorShown } })
    {
        const float target = shown ? 1.0f : 0.0f;

        if (*amount != target)
        {
            *amount = shown ? juce::jmin (1.0f, *amount + step) : juce::jmax (0.0f, *amount - step);
            animating = true;
        }
    }

    if (animating)
    {
        resized();
        repaint();
        startTimerHz (60);
        return;
    }

    startTimerHz (4);
    updateWindowTitle();
}

//==============================================================================
void MainComponent::setBrowserShown (bool shown)
{
    browserShown = shown;
    session.engine().getSettings().setValue ("tune.showBrowser", shown);
    transport.setPanelStates (browserShown, inspectorShown);
    startTimerHz (60);
}

void MainComponent::setInspectorShown (bool shown)
{
    inspectorShown = shown;
    session.engine().getSettings().setValue ("tune.showInspector", shown);
    transport.setPanelStates (browserShown, inspectorShown);
    startTimerHz (60);
}

void MainComponent::toggleAppearance()
{
    auto& theme = ui::Theme::get();
    const auto next = theme.getAppearance() == ui::Appearance::dark ? ui::Appearance::light : ui::Appearance::dark;
    theme.setAppearance (next);
    session.engine().getSettings().setValue ("tune.appearance", next == ui::Appearance::dark ? "dark" : "light");
}

void MainComponent::setAccent (ui::Accent a)
{
    ui::Theme::get().setAccent (a);
    session.engine().getSettings().setValue ("tune.accent", ui::Theme::accentName (a).toLowerCase());
}

void MainComponent::selectAdjacentChannel (int delta)
{
    auto& p = session.project();
    const auto list = p.getChannels();

    if (list.isEmpty())
        return;

    const auto current = list.indexOf (p.getSelectedChannel());
    const auto next = current < 0 ? 0 : juce::jlimit (0, list.size() - 1, current + delta);
    p.setSelectedChannel (list[next]);
}

void MainComponent::showInstrumentWindow()
{
    auto& p = session.project();

    if (auto* track = p.getSelectedChannel())
        if (auto* instrument = p.getInstrument (*track))
            if (! ui::TuneUIBehaviour::showEditor (*instrument))
                flash (instrument->getName() + " didn't load, so it has no window.");
}

void MainComponent::showAudioSettings()
{
    if (audioSettingsWindow != nullptr)
    {
        audioSettingsWindow->toFront (true);
        return;
    }

    audioSettingsWindow = std::make_unique<ui::PanelWindow> ("Audio & MIDI Settings",
                                                             std::make_unique<ui::AudioSettings> (session.engine()),
                                                             session.engine().getSettings(), "tune.window.audioSettings",
                                                             juce::Point<int> (560, 600));
    audioSettingsWindow->onClose = [this] { audioSettingsWindow.reset(); };
}

//==============================================================================
// AppActions

void MainComponent::addInstrument (const juce::PluginDescription& desc)
{
    auto& p = session.project();
    juce::String error;

    juce::MouseCursor::showWaitCursor();
    p.beginUndoStep();
    auto* track = p.addInstrumentChannel (desc, error);
    juce::MouseCursor::hideWaitCursor();

    if (track == nullptr)
    {
        session.showError ("Couldn't add " + desc.name, error);
        return;
    }

    flash ("Added " + track->getName() + ". Play it with the computer keyboard or a MIDI keyboard.");

    // Some plugins crash while building their window: make sure the new channel survives that.
    session.autosaveNow();

    if (auto* instrument = p.getInstrument (*track))
        ui::TuneUIBehaviour::showEditor (*instrument);
}

void MainComponent::addEffect (const juce::PluginDescription& desc)
{
    auto& p = session.project();
    auto* track = p.getSelectedChannel();

    if (track == nullptr)
    {
        flash (p.getChannels().isEmpty() ? "Add an instrument first, then add effects to its channel."
                                         : "Select a channel to add " + desc.name + " to.");
        return;
    }

    juce::String error;
    juce::MouseCursor::showWaitCursor();
    p.beginUndoStep();
    auto* effect = p.addEffect (*track, desc, error);
    juce::MouseCursor::hideWaitCursor();

    if (effect == nullptr)
    {
        session.showError ("Couldn't add " + desc.name, error);
        return;
    }

    flash ("Added " + desc.name + " to " + track->getName() + ".");
    session.autosaveNow();
    ui::TuneUIBehaviour::showEditor (*effect);
}

void MainComponent::showAddInstrumentMenu (juce::Component* target)
{
    auto menu = ui::makePluginMenu (session.engine().getPluginCatalog(), true,
                                    [this] (const juce::PluginDescription& d) { addInstrument (d); },
                                    [this] { showPluginManager(); });

    menu.showMenuAsync (target != nullptr ? juce::PopupMenu::Options().withTargetComponent (target)
                                          : juce::PopupMenu::Options().withTargetComponent (&channels));
}

void MainComponent::showAddEffectMenu (juce::Component* target)
{
    if (session.project().getSelectedChannel() == nullptr)
    {
        flash ("Select a channel first.");
        return;
    }

    auto menu = ui::makePluginMenu (session.engine().getPluginCatalog(), false,
                                    [this] (const juce::PluginDescription& d) { addEffect (d); },
                                    [this] { showPluginManager(); });

    menu.showMenuAsync (target != nullptr ? juce::PopupMenu::Options().withTargetComponent (target)
                                          : juce::PopupMenu::Options().withTargetComponent (&inspectorView));
}

void MainComponent::showPluginManager()
{
    if (pluginManagerWindow != nullptr)
    {
        pluginManagerWindow->toFront (true);
        return;
    }

    pluginManagerWindow = std::make_unique<ui::PanelWindow> ("Plugin Manager",
                                                             std::make_unique<ui::PluginManager> (session.engine().getPluginCatalog()),
                                                             session.engine().getSettings(), "tune.window.pluginManager",
                                                             juce::Point<int> (860, 600));
    pluginManagerWindow->onClose = [this] { pluginManagerWindow.reset(); };
}

void MainComponent::startRenamingSelectedChannel()
{
    channels.startRenamingSelected();
}

void MainComponent::showPianoRoll()
{
    workspace.setShown (pianoRoll, true);
    pianoRoll.grabKeyboardFocus();
    commandManager.commandStatusChanged();
}

void MainComponent::togglePane (juce::Component& pane)
{
    const bool show = ! workspace.isShown (pane);
    workspace.setShown (pane, show);

    if (show)
        pane.grabKeyboardFocus();
    else if (pane.hasKeyboardFocus (true))
        grabKeyboardFocus();
}

bool MainComponent::pianoRollIsActive() const
{
    return workspace.isShown (pianoRoll) && pianoRoll.hasChannel();
}

void MainComponent::flash (const juce::String& message)
{
    statusBar.flash (message);
}

//==============================================================================
// Commands

void MainComponent::getAllCommands (juce::Array<juce::CommandID>& ids)
{
    using namespace commands;
    ids.addArray ({ newProject, openProject, saveProject, saveProjectAs,
                    undo, redo,
                    playStop, toggleLoop, toggleMetronome,
                    commands::addInstrument, deleteChannel, renameChannel, selectNextChannel, selectPreviousChannel,
                    commands::showInstrumentWindow, toggleMute, toggleSolo,
                    newPattern, clonePattern, renamePattern, deletePattern, nextPattern, previousPattern,
                    selectAllNotes, cutNotes, copyNotes, pasteNotes, duplicateNotes, quantizeNotes, deleteNotes,
                    toggleChannelRack, togglePianoRoll, zoomIn, zoomOut,
                    toggleBrowser, toggleInspector, findPlugin, commands::toggleAppearance,
                    commands::showAudioSettings, commands::showPluginManager, scanForPlugins,
                    toggleTypingKeyboard, octaveDown, octaveUp });
}

void MainComponent::getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    using namespace commands;
    using KP = juce::KeyPress;
    const auto cmd = juce::ModifierKeys::commandModifier;
    const auto shift = juce::ModifierKeys::shiftModifier;
    const auto alt = juce::ModifierKeys::altModifier;

    auto& p = session.project();
    auto* selected = p.getSelectedChannel();
    const bool hasChannel = selected != nullptr;

    switch (id)
    {
        case newProject:
            info.setInfo ("New Project", "Start a new, empty project", "File", 0);
            info.addDefaultKeypress ('n', cmd);
            break;
        case openProject:
            info.setInfo ("Open...", "Open a project", "File", 0);
            info.addDefaultKeypress ('o', cmd);
            break;
        case saveProject:
            info.setInfo ("Save", "Save the project", "File", 0);
            info.addDefaultKeypress ('s', cmd);
            break;
        case saveProjectAs:
            info.setInfo ("Save As...", "Save the project under a new name", "File", 0);
            info.addDefaultKeypress ('s', cmd | shift);
            break;

        case undo:
            info.setInfo ("Undo", "Undo the last change", "Edit", 0);
            info.addDefaultKeypress ('z', cmd);
            info.setActive (p.canUndo());
            break;
        case redo:
            info.setInfo ("Redo", "Redo the last undone change", "Edit", 0);
            info.addDefaultKeypress ('y', cmd);
            info.addDefaultKeypress ('z', cmd | shift);
            info.setActive (p.canRedo());
            break;

        case playStop:
            info.setInfo (p.isPlaying() ? "Stop" : "Play", "Start or stop playback", "Transport", 0);
            info.addDefaultKeypress (KP::spaceKey, 0);
            break;
        case toggleLoop:
            info.setInfo ("Loop Song", "Loop the song when playing the playlist (patterns always loop)", "Transport", 0);
            info.addDefaultKeypress ('l', cmd);
            info.setTicked (p.isLoopEnabled());
            info.setActive (false); // the playlist (song mode) arrives in phase 4
            break;
        case toggleMetronome:
            info.setInfo ("Metronome", "Click on every beat while playing", "Transport", 0);
            info.addDefaultKeypress ('m', cmd);
            info.setTicked (p.isMetronomeEnabled());
            break;

        case commands::addInstrument:
            info.setInfo ("Add Instrument...", "Add a channel playing an instrument plugin", "Channel", 0);
            info.addDefaultKeypress ('a', cmd | shift);
            break;
        case deleteChannel:
            info.setInfo ("Delete Channel", "Delete the selected channel", "Channel", 0);
            info.addDefaultKeypress (KP::deleteKey, cmd);
            info.addDefaultKeypress (KP::backspaceKey, cmd);
            info.setActive (hasChannel);
            break;
        case renameChannel:
            info.setInfo ("Rename Channel", "Rename the selected channel", "Channel", 0);
            info.addDefaultKeypress (KP::F2Key, 0);
            info.setActive (hasChannel);
            break;
        case selectNextChannel:
            info.setInfo ("Select Next Channel", "Select the channel below", "Channel", 0);
            info.addDefaultKeypress (KP::downKey, 0);
            break;
        case selectPreviousChannel:
            info.setInfo ("Select Previous Channel", "Select the channel above", "Channel", 0);
            info.addDefaultKeypress (KP::upKey, 0);
            break;
        case commands::showInstrumentWindow:
            info.setInfo ("Show Instrument Window", "Open the selected channel's instrument window", "Channel", 0);
            info.addDefaultKeypress (KP::returnKey, 0);
            info.setActive (hasChannel);
            break;
        case toggleMute:
            info.setInfo ("Mute", "Mute the selected channel", "Channel", 0);
            info.addDefaultKeypress ('m', alt);
            info.setActive (hasChannel);
            info.setTicked (hasChannel && selected->isMuted (false));
            break;
        case toggleSolo:
            info.setInfo ("Solo", "Solo the selected channel", "Channel", 0);
            info.addDefaultKeypress ('s', alt);
            info.setActive (hasChannel);
            info.setTicked (hasChannel && selected->isSolo (false));
            break;

        case newPattern:
            info.setInfo ("New Pattern", "Add an empty pattern and switch to it", "Pattern", 0);
            info.addDefaultKeypress (KP::F4Key, 0);
            break;
        case clonePattern:
            info.setInfo ("Clone Pattern", "Copy the current pattern to a new one", "Pattern", 0);
            info.addDefaultKeypress ('c', cmd | shift);
            break;
        case renamePattern:
            info.setInfo ("Rename Pattern", "Rename the current pattern", "Pattern", 0);
            info.addDefaultKeypress (KP::F2Key, shift);
            break;
        case deletePattern:
            info.setInfo ("Delete Pattern", "Delete the current pattern and its notes", "Pattern", 0);
            info.addDefaultKeypress (KP::deleteKey, cmd | shift);
            info.addDefaultKeypress (KP::backspaceKey, cmd | shift);
            info.setActive (p.canDeletePattern());
            break;
        case nextPattern:
            info.setInfo ("Next Pattern", "Switch to the next pattern in the list", "Pattern", 0);
            info.addDefaultKeypress (KP::numberPadAdd, 0);
            info.addDefaultKeypress (KP::downKey, alt);
            info.setActive (p.getNumPatterns() > 1);
            break;
        case previousPattern:
            info.setInfo ("Previous Pattern", "Switch to the previous pattern in the list", "Pattern", 0);
            info.addDefaultKeypress (KP::numberPadSubtract, 0);
            info.addDefaultKeypress (KP::upKey, alt);
            info.setActive (p.getNumPatterns() > 1);
            break;

        case selectAllNotes:
            info.setInfo ("Select All Notes", "Select every note in the piano roll", "Edit", 0);
            info.addDefaultKeypress ('a', cmd);
            info.setActive (pianoRollIsActive() && pianoRoll.hasNotes());
            break;
        case cutNotes:
            info.setInfo ("Cut", "Cut the selected notes", "Edit", 0);
            info.addDefaultKeypress ('x', cmd);
            info.setActive (pianoRollIsActive() && pianoRoll.hasSelection());
            break;
        case copyNotes:
            info.setInfo ("Copy", "Copy the selected notes", "Edit", 0);
            info.addDefaultKeypress ('c', cmd);
            info.setActive (pianoRollIsActive() && pianoRoll.hasSelection());
            break;
        case pasteNotes:
            info.setInfo ("Paste", "Paste notes where they were copied from", "Edit", 0);
            info.addDefaultKeypress ('v', cmd);
            info.setActive (pianoRollIsActive() && ui::PianoRoll::canPaste());
            break;
        case duplicateNotes:
            info.setInfo ("Duplicate", "Copy the selected notes (or all) to just after themselves", "Edit", 0);
            info.addDefaultKeypress ('b', cmd);
            info.setActive (pianoRollIsActive() && pianoRoll.hasNotes());
            break;
        case quantizeNotes:
            info.setInfo ("Quantize", "Move note starts (the selected, or all) to the snap", "Edit", 0);
            info.addDefaultKeypress ('q', juce::ModifierKeys::ctrlModifier);
            info.setActive (pianoRollIsActive() && pianoRoll.hasNotes());
            break;
        case deleteNotes:
            info.setInfo ("Delete Notes", "Delete the selected notes", "Edit", 0);
            info.addDefaultKeypress (KP::deleteKey, 0);
            info.addDefaultKeypress (KP::backspaceKey, 0);
            info.setActive (pianoRollIsActive() && pianoRoll.hasSelection());
            break;

        case toggleChannelRack:
            info.setInfo ("Channel Rack", "Show or hide the channel rack", "View", 0);
            info.addDefaultKeypress (KP::F6Key, 0);
            info.setTicked (workspace.isShown (channels));
            break;
        case togglePianoRoll:
            info.setInfo ("Piano Roll", "Show or hide the piano roll", "View", 0);
            info.addDefaultKeypress (KP::F7Key, 0);
            info.setTicked (workspace.isShown (pianoRoll));
            break;
        case zoomIn:
            info.setInfo ("Zoom In", "Zoom the piano roll in", "View", 0);
            info.addDefaultKeypress ('=', cmd);
            info.setActive (workspace.isShown (pianoRoll));
            break;
        case zoomOut:
            info.setInfo ("Zoom Out", "Zoom the piano roll out", "View", 0);
            info.addDefaultKeypress ('-', cmd);
            info.setActive (workspace.isShown (pianoRoll));
            break;

        case toggleBrowser:
            info.setInfo ("Browser", "Show or hide the plugin browser", "View", 0);
            info.addDefaultKeypress (KP::F8Key, alt);
            info.addDefaultKeypress ('b', cmd | alt);
            info.setTicked (browserShown);
            break;
        case toggleInspector:
            info.setInfo ("Inspector", "Show or hide the channel inspector", "View", 0);
            info.addDefaultKeypress ('i', cmd | alt);
            info.setTicked (inspectorShown);
            break;
        case findPlugin:
            info.setInfo ("Find Plugin", "Search the plugin browser", "View", 0);
            info.addDefaultKeypress ('f', cmd);
            break;
        case commands::toggleAppearance:
            info.setInfo (ui::Theme::get().getAppearance() == ui::Appearance::dark ? "Light Appearance" : "Dark Appearance",
                          "Switch between dark and light", "View", 0);
            info.addDefaultKeypress ('d', cmd | shift);
            break;

        case commands::showAudioSettings:
            info.setInfo ("Audio & MIDI Settings...", "Choose the audio device and MIDI inputs", "Options", 0);
            info.addDefaultKeypress (KP::F10Key, 0);
            info.addDefaultKeypress (',', cmd);
            break;
        case commands::showPluginManager:
            info.setInfo ("Plugin Manager...", "Scan, enable and organise plugins", "Options", 0);
            info.addDefaultKeypress ('p', cmd | shift);
            break;
        case scanForPlugins:
            info.setInfo ("Scan for New Plugins", "Look for plugins installed since the last scan", "Options", 0);
            info.addDefaultKeypress ('r', cmd | shift);
            info.setActive (! session.engine().getPluginCatalog().isScanning());
            break;
        case toggleTypingKeyboard:
            info.setInfo ("Typing Keyboard", "Play the selected channel from the computer keyboard", "Options", 0);
            info.addDefaultKeypress ('t', cmd);
            info.setTicked (keyboard.isEnabled());
            break;
        case octaveDown:
            info.setInfo ("Keyboard Octave Down", "Move the typing keyboard down an octave", "Options", 0);
            info.addDefaultKeypress ('-', 0);
            info.setActive (keyboard.isEnabled() && keyboard.getOctaveShift() > music::minKeyboardOctaveShift);
            break;
        case octaveUp:
            info.setInfo ("Keyboard Octave Up", "Move the typing keyboard up an octave", "Options", 0);
            info.addDefaultKeypress ('=', 0);
            info.setActive (keyboard.isEnabled() && keyboard.getOctaveShift() < music::maxKeyboardOctaveShift);
            break;

        default:
            break;
    }
}

bool MainComponent::perform (const InvocationInfo& info)
{
    using namespace commands;
    auto& p = session.project();

    switch (info.commandID)
    {
        case newProject:            session.newProject(); break;
        case openProject:           session.openProject(); break;
        case saveProject:           session.save ([this] (bool ok) { if (ok) flash ("Saved " + session.project().getName() + "."); }); break;
        case saveProjectAs:         session.saveAs ([this] (bool ok) { if (ok) flash ("Saved " + session.project().getName() + "."); }); break;

        case undo:                  p.undo(); break;
        case redo:                  p.redo(); break;

        case playStop:              p.togglePlay(); break;
        case toggleLoop:            p.setLoopEnabled (! p.isLoopEnabled()); break;
        case toggleMetronome:       p.setMetronomeEnabled (! p.isMetronomeEnabled()); break;

        case commands::addInstrument:         showAddInstrumentMenu (nullptr); break;
        case deleteChannel:
            if (auto* t = p.getSelectedChannel())
            {
                p.beginUndoStep();
                p.removeChannel (*t);
            }
            break;
        case renameChannel:         startRenamingSelectedChannel(); break;
        case selectNextChannel:     selectAdjacentChannel (1); break;
        case selectPreviousChannel: selectAdjacentChannel (-1); break;
        case commands::showInstrumentWindow:  showInstrumentWindow(); break;
        case toggleMute:            if (auto* t = p.getSelectedChannel()) t->setMute (! t->isMuted (false)); break;
        case toggleSolo:            if (auto* t = p.getSelectedChannel()) t->setSolo (! t->isSolo (false)); break;

        case newPattern:            p.beginUndoStep(); p.addPattern(); flash ("Added " + p.getPatternName (p.getCurrentPattern()) + "."); break;
        case clonePattern:          p.beginUndoStep(); p.clonePattern (p.getCurrentPattern()); flash ("Cloned to " + p.getPatternName (p.getCurrentPattern()) + "."); break;
        case renamePattern:         transport.getPatternSelector().startRenaming(); break;
        case deletePattern:
        {
            const auto name = p.getPatternName (p.getCurrentPattern());
            p.beginUndoStep();
            p.deletePattern (p.getCurrentPattern());
            flash ("Deleted " + name + ". Undo brings it back.");
            break;
        }
        case nextPattern:           p.selectAdjacentPattern (1); break;
        case previousPattern:       p.selectAdjacentPattern (-1); break;

        case selectAllNotes:        pianoRoll.selectAll(); break;
        case cutNotes:              pianoRoll.cutSelected(); break;
        case copyNotes:             pianoRoll.copySelected(); break;
        case pasteNotes:            pianoRoll.paste(); break;
        case duplicateNotes:        pianoRoll.duplicate(); break;
        case quantizeNotes:         pianoRoll.quantize(); break;
        case deleteNotes:           pianoRoll.deleteSelected(); break;

        case toggleChannelRack:     togglePane (channels); break;
        case togglePianoRoll:       togglePane (pianoRoll); break;
        case zoomIn:                pianoRoll.zoom (1.25); break;
        case zoomOut:               pianoRoll.zoom (0.8); break;

        case toggleBrowser:         setBrowserShown (! browserShown); break;
        case toggleInspector:       setInspectorShown (! inspectorShown); break;
        case findPlugin:
            if (! browserShown)
                setBrowserShown (true);
            browser.focusSearch();
            break;
        case commands::toggleAppearance:      toggleAppearance(); break;

        case commands::showAudioSettings:     showAudioSettings(); break;
        case commands::showPluginManager:     showPluginManager(); break;
        case scanForPlugins:
            session.engine().getPluginCatalog().startScan (false);
            flash ("Scanning for new plugins...");
            break;
        case toggleTypingKeyboard:
            keyboard.setEnabled (! keyboard.isEnabled());
            flash (keyboard.isEnabled() ? "Typing keyboard on." : "Typing keyboard off.");
            break;
        case octaveDown:            keyboard.setOctaveShift (keyboard.getOctaveShift() - 1); flash ("Keyboard plays " + keyboard.describeRange()); break;
        case octaveUp:              keyboard.setOctaveShift (keyboard.getOctaveShift() + 1); flash ("Keyboard plays " + keyboard.describeRange()); break;

        default:
            return false;
    }

    commandManager.commandStatusChanged();
    return true;
}

//==============================================================================
// Menus

juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", "Edit", "Transport", "Channel", "Pattern", "View", "Options" };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    using namespace commands;
    juce::PopupMenu m;

    switch (index)
    {
        case 0:
        {
            m.addCommandItem (&commandManager, newProject);
            m.addCommandItem (&commandManager, openProject);

            juce::PopupMenu recent;
            session.getRecentFiles().createPopupMenuItems (recent, recentFilesBaseID, true, true);
            m.addSubMenu ("Open Recent", recent, recent.getNumItems() > 0);

            m.addSeparator();
            m.addCommandItem (&commandManager, saveProject);
            m.addCommandItem (&commandManager, saveProjectAs);
           #if ! JUCE_MAC
            m.addSeparator();
            m.addCommandItem (&commandManager, juce::StandardApplicationCommandIDs::quit);
           #endif
            break;
        }
        case 1:
            m.addCommandItem (&commandManager, undo);
            m.addCommandItem (&commandManager, redo);
            m.addSeparator();
            m.addCommandItem (&commandManager, cutNotes);
            m.addCommandItem (&commandManager, copyNotes);
            m.addCommandItem (&commandManager, pasteNotes);
            m.addCommandItem (&commandManager, duplicateNotes);
            m.addCommandItem (&commandManager, deleteNotes);
            m.addSeparator();
            m.addCommandItem (&commandManager, selectAllNotes);
            m.addCommandItem (&commandManager, quantizeNotes);
            break;
        case 2:
            m.addCommandItem (&commandManager, playStop);
            m.addSeparator();
            m.addCommandItem (&commandManager, toggleLoop);
            m.addCommandItem (&commandManager, toggleMetronome);
            break;
        case 3:
            m.addCommandItem (&commandManager, commands::addInstrument);
            m.addCommandItem (&commandManager, commands::showInstrumentWindow);
            m.addSeparator();
            m.addCommandItem (&commandManager, renameChannel);
            m.addCommandItem (&commandManager, toggleMute);
            m.addCommandItem (&commandManager, toggleSolo);
            m.addSeparator();
            m.addCommandItem (&commandManager, selectPreviousChannel);
            m.addCommandItem (&commandManager, selectNextChannel);
            m.addSeparator();
            m.addCommandItem (&commandManager, deleteChannel);
            break;
        case 4:
            m.addCommandItem (&commandManager, newPattern);
            m.addCommandItem (&commandManager, clonePattern);
            m.addCommandItem (&commandManager, renamePattern);
            m.addSubMenu ("Colour", ui::PatternSelector::makeColourMenu (session.project()));
            m.addSeparator();
            m.addCommandItem (&commandManager, previousPattern);
            m.addCommandItem (&commandManager, nextPattern);
            m.addSeparator();
            m.addCommandItem (&commandManager, deletePattern);
            break;
        case 5:
        {
            m.addCommandItem (&commandManager, toggleChannelRack);
            m.addCommandItem (&commandManager, togglePianoRoll);
            m.addSeparator();
            m.addCommandItem (&commandManager, zoomIn);
            m.addCommandItem (&commandManager, zoomOut);
            m.addSeparator();
            m.addCommandItem (&commandManager, toggleBrowser);
            m.addCommandItem (&commandManager, toggleInspector);
            m.addCommandItem (&commandManager, findPlugin);
            m.addSeparator();
            m.addCommandItem (&commandManager, commands::toggleAppearance);

            juce::PopupMenu accents;
            for (int i = 0; i < (int) std::size (ui::Theme::allAccents); ++i)
            {
                const auto a = ui::Theme::allAccents[i];
                accents.addItem (accentBaseID + i, ui::Theme::accentName (a), true, ui::Theme::get().getAccent() == a);
            }
            m.addSubMenu ("Accent Colour", accents);
            break;
        }
        case 6:
            m.addCommandItem (&commandManager, commands::showAudioSettings);
            m.addCommandItem (&commandManager, commands::showPluginManager);
            m.addCommandItem (&commandManager, scanForPlugins);
            m.addSeparator();
            m.addCommandItem (&commandManager, toggleTypingKeyboard);
            m.addCommandItem (&commandManager, octaveDown);
            m.addCommandItem (&commandManager, octaveUp);
            break;
        default:
            break;
    }

    return m;
}

void MainComponent::menuItemSelected (int menuItemID, int)
{
    if (menuItemID >= recentFilesBaseID && menuItemID < recentFilesBaseID + 100)
        session.openFile (session.getRecentFiles().getFile (menuItemID - recentFilesBaseID));
    else if (menuItemID >= accentBaseID && menuItemID < accentBaseID + (int) std::size (ui::Theme::allAccents))
        setAccent (ui::Theme::allAccents[menuItemID - accentBaseID]);
}

} // namespace tune
