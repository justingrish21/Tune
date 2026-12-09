#include "MainComponent.h"
#include "CommandIDs.h"
#include "CrashReporter.h"
#include "engine/Music.h"
#include "engine/SampleAnalysis.h"
#include "engine/BuiltInEffects.h"
#include "ui/design/Theme.h"
#include "ui/panels/AudioSettings.h"
#include "ui/panels/PluginManager.h"
#include "ui/panels/PluginWindow.h"
#include "ui/panels/ExportPanel.h"
#include "ui/panels/VersionsPanel.h"
#include "ui/panels/AboutPanel.h"
#include "ui/panels/SamplerEditor.h"

namespace tune
{
namespace
{
    constexpr int recentFilesBaseID = 8000;
    constexpr int accentBaseID = 9000;
    [[maybe_unused]] constexpr int menuBarHeight = 26; // Windows only: the Mac uses the system menu bar

    const juce::String emDash = juce::String::fromUTF8 (" \xe2\x80\x94 ");

    /// The track selected in the channel rack: an audio track, or else the selected channel.
    te::AudioTrack* selectedRackTrack (Project& p)
    {
        if (auto* audio = p.getSelectedAudioTrack())
            return audio;

        return p.getSelectedChannel();
    }
}

MainComponent::MainComponent (Session& s, juce::ApplicationCommandManager& cm, ComputerKeyboard& k)
    : session (s), commandManager (cm), keyboard (k),
      transport (s, cm),
      browser (s, *this),
      playlist (s, *this),
      channels (s, *this),
      pianoRoll (s, *this),
      mixer (s, *this),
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
    workspace.addPane (playlist, "playlist", "Playlist", true, 1.4);
    workspace.addPane (channels, "rack", "Channel Rack", true, 1.0);
    workspace.addPane (pianoRoll, "pianoRoll", "Piano Roll", true, 1.4);
    workspace.addPane (mixer, "mixer", "Mixer", false, 1.2, ui::Mixer::minimumHeight);
    workspace.commandTarget = this;
    workspace.onWindowCreated = [this] (juce::DocumentWindow& w)
    {
        // Shortcuts and the typing keyboard work in detached editors too.
        w.addKeyListener (commandManager.getKeyMappings());
        w.addKeyListener (&keyboard);
    };
    workspace.onWindowDeactivated = [this] { keyboard.releaseAll(); };
    addAndMakeVisible (workspace);
    inspectorView.setViewedComponent (&inspector, false);
    inspectorView.setScrollBarsShown (true, false);
    addAndMakeVisible (inspectorView);
    addChildComponent (browserFrame);
    addChildComponent (inspectorFrame);
    addAndMakeVisible (statusBar);
   #if ! JUCE_MAC
    addAndMakeVisible (menuBar);
   #endif

    browser.onFinishedSearching = [this] { grabKeyboardFocus(); };
    pianoRoll.onFullScreenClicked = [this] { switchFullScreen (pianoRoll); };
    pianoRoll.addKeyboardMenuItems = [this] (juce::PopupMenu& m) { m.addCommandItem (&commandManager, commands::toggleKeyLabels); };
    playlist.onFullScreenClicked = [this] { switchFullScreen (playlist); };
    channels.onFullScreenClicked = [this] { switchFullScreen (channels); };
    mixer.onFullScreenClicked = [this] { switchFullScreen (mixer); };

    // The sampler's window loads files through the project (so the channel is renamed too).
    SamplerPlugin::editorFactory = [this] (SamplerPlugin& s) -> std::unique_ptr<te::Plugin::EditorComponent>
    {
        const auto trackID = s.getOwnerTrack() != nullptr ? s.getOwnerTrack()->itemID : te::EditItemID();
        return std::make_unique<ui::SamplerEditor> (s, [this, trackID] (const juce::File& f) { setChannelSample (trackID, f); });
    };
    keyboard.onStateChanged = [this] { commandManager.commandStatusChanged(); };

    commandManager.registerAllCommandsForTarget (this);
    transport.updateTooltips();
    transport.setPanelStates (browserShown, inspectorShown);

    session.addListener (this);
    createAutoFreeze();
    startTimerHz (4);

    crash::setStateProvider ([this] { return describeStateForCrashReport(); });
    ui::ParameterActions::set (this);
    juce::Desktop::getInstance().addFocusChangeListener (this);

    // Detached editors reopen once the main window is up.
    juce::Component::SafePointer<MainComponent> safeThis (this);
    juce::MessageManager::callAsync ([safeThis] { if (safeThis != nullptr) safeThis->workspace.restoreDetached(); });

    // First launch: look for plugins straight away so the browser isn't empty.
    auto& catalog = session.engine().getPluginCatalog();
    if (! settings.getBoolValue ("tune.firstScanDone", false))
    {
        settings.setValue ("tune.firstScanDone", true);
        catalog.startScan (false);
    }
}

juce::String MainComponent::describeStateForCrashReport() const
{
    auto& p = session.project();
    juce::String s;
    s << "  Project: " << p.getName() << (p.getFile() != juce::File() ? " (" + p.getFile().getFileName() + ")" : juce::String())
      << "\n  " << (p.isPlaying() ? "Playing" : "Stopped") << ", "
      << (p.getPlayMode() == Project::PlayMode::song ? "song mode" : "pattern mode")
      << ", pattern " << p.getCurrentPattern() << " \"" << p.getPatternName (p.getCurrentPattern()) << "\"\n";

    for (auto* ch : p.getChannels())
    {
        s << "  Channel \"" << ch->getName() << "\": ";

        if (auto* inst = p.getInstrument (*ch))
            s << inst->getName() << " (" << inst->getVendor() << ")";
        else
            s << "(no instrument)";

        for (auto* fx : p.getEffects (*ch))
            s << ", " << fx->getName();

        s << "\n";
    }

    return s;
}

MainComponent::~MainComponent()
{
    ui::ParameterActions::set (nullptr);
    crash::setStateProvider (nullptr);
    SamplerPlugin::editorFactory = nullptr;
    juce::Desktop::getInstance().removeFocusChangeListener (this);
    exportWindow.reset();
    session.removeListener (this);
    activityWatcher.reset();
    autoFreeze.reset();
    audioSettingsWindow.reset();
    aboutWindow.reset();
    versionsWindow.reset();
    namePrompt.reset();
    pluginManagerWindow.reset();
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (ui::colours().window);

    // The browser and inspector float like the panes (whose shadows the workspace draws).
    if (browser.isVisible())
        ui::chrome::drawPanelShadow (g, browser.getBounds());

    if (inspectorView.isVisible())
        ui::chrome::drawPanelShadow (g, inspectorView.getBounds());
}

void MainComponent::paintOverChildren (juce::Graphics&)
{
}

void MainComponent::resized()
{
    auto r = getLocalBounds();

    if (palette != nullptr)
        palette->setBounds (r);

   #if ! JUCE_MAC
    menuBar.setBounds (r.removeFromTop (menuBarHeight));
   #endif

    transport.setBounds (r.removeFromTop (ui::metrics::transportHeight));
    statusBar.setBounds (r.removeFromBottom (ui::metrics::statusHeight));

    // Panels slide in from the edges (ease-out); their width stays fixed while they move.
    // Each takes its width plus the gap on its outer side; the workspace adds the inner gap.
    const int gap = ui::metrics::panelGap;
    const int bw = juce::roundToInt ((ui::metrics::browserWidth + gap) * ui::motion::easeOut (browserAmount));
    const int iw = juce::roundToInt ((ui::metrics::inspectorWidth + gap) * ui::motion::easeOut (inspectorAmount));

    browser.setBounds (r.getX() + bw - ui::metrics::browserWidth, r.getY() + gap,
                       ui::metrics::browserWidth, r.getHeight() - 2 * gap);
    browser.setVisible (bw > gap);
    r.removeFromLeft (bw);

    inspectorView.setBounds (r.getRight() - iw, r.getY() + gap, ui::metrics::inspectorWidth, r.getHeight() - 2 * gap);
    inspectorView.setVisible (iw > gap);
    inspector.fitToViewport();
    r.removeFromRight (iw);

    workspace.setBounds (r);
    browserFrame.track (browser);
    inspectorFrame.track (inspectorView);
    repaint();   // the panels' shadows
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

void MainComponent::sessionProjectAboutToChange()
{
    autoFreeze.reset();
}

void MainComponent::sessionProjectChanged()
{
    createAutoFreeze();
    updateWindowTitle();
    commandManager.commandStatusChanged();
}

//==============================================================================
/** Any mouse or key event in Tune: the user is busy, so auto-freeze waits. */
struct MainComponent::ActivityWatcher  : public juce::MouseListener,
                                         public juce::KeyListener
{
    explicit ActivityWatcher (MainComponent& o) : owner (o)
    {
        juce::Desktop::getInstance().addGlobalMouseListener (this);
        owner.addKeyListener (this);
    }

    ~ActivityWatcher() override
    {
        owner.removeKeyListener (this);
        juce::Desktop::getInstance().removeGlobalMouseListener (this);
    }

    void poke()                                                         { if (owner.autoFreeze != nullptr) owner.autoFreeze->userActivity(); }
    void mouseMove (const juce::MouseEvent&) override                   { poke(); }
    void mouseDown (const juce::MouseEvent&) override                   { poke(); }
    void mouseDrag (const juce::MouseEvent&) override                   { poke(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override { poke(); }
    bool keyPressed (const juce::KeyPress&, juce::Component*) override  { poke(); return false; }

    MainComponent& owner;
};

void MainComponent::createAutoFreeze()
{
    autoFreeze = std::make_unique<AutoFreeze> (session.project());
    autoFreeze->onChange = [this] (te::AudioTrack& track, bool frozen)
    {
        flash (frozen ? "Froze " + track.getName() + " to save CPU. It unfreezes when you touch it."
                      : "Unfroze " + track.getName() + ".");
        commandManager.commandStatusChanged();
    };
    autoFreeze->setEnabled (session.engine().getSettings().getBoolValue ("tune.autoFreeze", true));

    if (activityWatcher == nullptr)
        activityWatcher = std::make_unique<ActivityWatcher> (*this);
}

bool MainComponent::isAutoFrozen (const te::AudioTrack& track) const
{
    return autoFreeze != nullptr && autoFreeze->isAutoFrozen (track);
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
    session.engine().getSettings().setValue ("tune.daylight.appearance", next == ui::Appearance::dark ? "dark" : "light");
}

void MainComponent::setAccent (ui::Accent a)
{
    ui::Theme::get().setAccent (a);
    session.engine().getSettings().setValue ("tune.accent", ui::Theme::accentName (a).toLowerCase());
}

void MainComponent::selectAdjacentChannel (int delta)
{
    auto& p = session.project();
    juce::Array<te::AudioTrack*> list;

    for (auto* t : p.getChannels())   // the channels the rack shows (its group)
        if (p.isShownInRack (*t))
            list.add (t);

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

void MainComponent::addSamplerChannel (const juce::File& file)
{
    auto& p = session.project();
    p.beginUndoStep();
    juce::String error;

    if (auto* track = p.addSamplerChannel (file, error))
        fitSampleToKey (*track, file);
    else
        flash (error);
}

void MainComponent::fitSampleToKey (te::AudioTrack& track, const juce::File& file)
{
    // Key lock: a tonal sample goes into the project key (drums are left alone). The analysis
    // is cached by the browser; a file it hasn't met yet is analysed now.
    auto& p = session.project();

    if (! p.isScaleLocked() || p.getKey().isEmpty())
        return;

    const auto info = session.engine().getSampleAnalyser().getOrAnalyse (file);

    if (! info.has_value() || info->key.isEmpty())
        return;

    for (auto drum : { "kick", "snare", "clap", "hat", "perc" })
        if (info->tags.contains (drum))
            return;

    const bool oneShot = ! info->tags.contains ("loop") && info->bpm <= 0.0;

    if (const auto shift = p.fitSamplerToKey (track, info->key, oneShot); shift != 0)
        flash ("Pitched " + file.getFileNameWithoutExtension() + (shift > 0 ? " up " : " down ")
               + juce::String (std::abs (shift)) + (std::abs (shift) == 1 ? " semitone" : " semitones")
               + " from " + info->key + " to fit " + p.getKey() + ".");
}

void MainComponent::setChannelSample (te::EditItemID trackID, const juce::File& file)
{
    auto& p = session.project();

    if (auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (p.getEdit(), trackID)))
    {
        p.beginUndoStep();
        juce::String error;

        if (p.setChannelSample (*track, file, error))
            fitSampleToKey (*track, file);
        else
            flash (error);
    }
}

void MainComponent::showAbout()
{
    if (aboutWindow != nullptr)
    {
        aboutWindow->toFront (true);
        return;
    }

    aboutWindow = std::make_unique<ui::PanelWindow> ("About Tune", std::make_unique<ui::AboutPanel>(),
                                                     session.engine().getSettings(), "tune.window.about",
                                                     juce::Point<int> (360, 290));
    aboutWindow->onClose = [this] { aboutWindow.reset(); };
}

void MainComponent::showVersions()
{
    if (versionsWindow != nullptr)
    {
        versionsWindow->toFront (true);
        return;
    }

    versionsWindow = std::make_unique<ui::PanelWindow> ("Versions", std::make_unique<ui::VersionsPanel> (session),
                                                        session.engine().getSettings(), "tune.window.versions",
                                                        juce::Point<int> (420, 520));
    versionsWindow->onClose = [this] { versionsWindow.reset(); };
}

juce::PopupMenu MainComponent::createTemplateMenu()
{
    juce::PopupMenu m;

    for (auto& file : templates::list (templates::getFolder (session.engine())))
        m.addItem (juce::PopupMenu::Item (templates::nameOf (file))
                     .setAction ([this, file] { session.newProject (file); }));

    if (m.getNumItems() > 0)
    {
        m.addSeparator();
        m.addItem (juce::PopupMenu::Item ("Show Templates Folder")
                     .setAction ([this] { templates::getFolder (session.engine()).revealToUser(); }));
    }

    return m;
}

void MainComponent::chooseNewProject()
{
    auto fromTemplate = createTemplateMenu();

    if (fromTemplate.getNumItems() == 0)
    {
        session.newProject();
        return;
    }

    // With templates, New asks where to start (arrow keys and Return work in the menu).
    juce::PopupMenu m;
    m.addSectionHeader ("New Project");
    m.addItem (juce::PopupMenu::Item ("Empty Project").setAction ([this] { session.newProject(); }));
    m.addSeparator();
    m.addSectionHeader ("From a Template");

    for (juce::PopupMenu::MenuItemIterator it (fromTemplate); it.next();)
        m.addItem (it.getItem());

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&transport)
                                               .withTargetScreenArea (transport.getScreenBounds().removeFromLeft (220))
                                               .withPreferredPopupDirection (juce::PopupMenu::Options::PopupDirection::downwards));
}

void MainComponent::askForName (const juce::String& title, const juce::String& message, const juce::String& suggested,
                                std::function<void (const juce::String&)> onName)
{
    namePrompt = std::make_unique<juce::AlertWindow> (title, message, juce::MessageBoxIconType::NoIcon, this);
    namePrompt->addTextEditor ("name", suggested, "Name");
    namePrompt->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    namePrompt->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    namePrompt->enterModalState (true, juce::ModalCallbackFunction::create ([this, onName] (int result)
    {
        auto window = std::move (namePrompt);

        if (result == 1 && window != nullptr && onName != nullptr)
            onName (window->getTextEditorContents ("name").trim());
    }), false);

    // Type the name straight away (the typing keyboard would take the letters otherwise).
    if (auto* editor = namePrompt->getTextEditor ("name"))
    {
        editor->grabKeyboardFocus();
        editor->selectAll();
    }
}

void MainComponent::promptSaveAsTemplate()
{
    const auto suggested = session.project().getFile() != juce::File() ? session.project().getName() : juce::String ("My Template");

    askForName ("Save as Template", "New projects can start from it: File > New Project.", suggested, [this] (const juce::String& name)
    {
        const auto folder = templates::getFolder (session.engine());
        const bool replacing = folder.getChildFile (juce::File::createLegalFileName (name) + Project::fileExtension).existsAsFile();

        juce::String error;
        const auto file = templates::save (session.project(), folder, name, error);

        if (file == juce::File())
        {
            session.showError ("Couldn't save the template", error);
            return;
        }

        flash ((replacing ? "Replaced the template \"" : "Saved the template \"") + templates::nameOf (file)
                 + "\". New Project offers it.");
        commandManager.commandStatusChanged();   // "New Project..." now asks
    });
}

//==============================================================================
juce::Array<juce::File> MainComponent::getEffectChains()
{
    return chains::list (chains::getFolder (session.engine()));
}

void MainComponent::promptSaveEffectChain()
{
    auto& p = session.project();
    auto* list = p.getSelectedEffectList();

    if (list == nullptr || p.getEffects (*list).isEmpty())
    {
        flash ("Select a mixer track or channel with effects to save its chain.");
        return;
    }

    const auto names = [&]
    {
        juce::StringArray result;
        for (auto* effect : p.getEffects (*list))
            result.add (builtin::nameOf (*effect));
        return result;
    }();

    askForName ("Save Effect Chain",
                names.joinIntoString (", ") + ". Drag it from the browser onto any mixer strip.",
                p.getSelectedEffectListName() + " Chain",
                [this] (const juce::String& name)
    {
        auto& project = session.project();
        auto* effectList = project.getSelectedEffectList();   // looked up again: the prompt was modal, not blocking

        if (effectList == nullptr)
            return;

        const auto folder = chains::getFolder (session.engine());
        const bool replacing = folder.getChildFile (juce::File::createLegalFileName (name) + chains::fileExtension).existsAsFile();

        juce::String error;
        const auto file = chains::save (project, *effectList, folder, name, error);

        if (file == juce::File())
        {
            session.showError ("Couldn't save the effect chain", error);
            return;
        }

        browser.getPluginBrowser().refreshChains();
        flash ((replacing ? "Replaced the effect chain \"" : "Saved the effect chain \"") + chains::nameOf (file)
                 + "\". It's in the browser under Plugins.");
    });
}

void MainComponent::applyEffectChain (const juce::File& chainFile, te::PluginList* target)
{
    auto& p = session.project();
    auto* list = target != nullptr ? target : p.getSelectedEffectList();

    if (list == nullptr)
    {
        flash ("Select a mixer track or channel to add \"" + chains::nameOf (chainFile) + "\" to.");
        return;
    }

    const auto targetName = list->getOwnerTrack() != nullptr ? list->getOwnerTrack()->getName() : juce::String ("the master");
    juce::String error;
    juce::MouseCursor::showWaitCursor();
    p.beginUndoStep();
    const auto added = p.applyEffectChain (*list, chainFile, error);
    juce::MouseCursor::hideWaitCursor();

    if (added == 0)
    {
        session.showError ("Couldn't add \"" + chains::nameOf (chainFile) + "\"", error);
        return;
    }

    session.autosaveNow();   // a plugin just loaded: keep the work safe, as addEffect does
    flash ("Added \"" + chains::nameOf (chainFile) + "\" (" + juce::String (added) + (added == 1 ? " effect" : " effects")
             + ") to " + targetName + ".");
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
    auto* list = p.getSelectedEffectList();   // the selected mixer track's, else the channel's

    if (list == nullptr)
    {
        flash (p.getChannels().isEmpty() ? "Add an instrument first, or select a mixer track, to add effects."
                                         : "Select a channel or a mixer track to add " + desc.name + " to.");
        return;
    }

    const auto targetName = p.getSelectedEffectListName();
    juce::String error;
    juce::MouseCursor::showWaitCursor();
    p.beginUndoStep();
    auto* effect = p.addEffect (*list, desc, error);
    juce::MouseCursor::hideWaitCursor();

    if (effect == nullptr)
    {
        session.showError ("Couldn't add " + desc.name, error);
        return;
    }

    flash ("Added " + desc.name + " to " + targetName + ".");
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
    if (session.project().getSelectedEffectList() == nullptr)
    {
        flash ("Select a channel or a mixer track first.");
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
    // Another pane full screen: the piano roll takes its place (toggle it to get the layout back).
    if (fullScreenPane != nullptr && fullScreenPane != &pianoRoll && ! workspace.isDetached (pianoRoll))
        switchFullScreen (pianoRoll);

    workspace.setShown (pianoRoll, true);
    lastEditor = &pianoRoll;

    if (auto* w = workspace.getWindow (pianoRoll))
        w->toFront (true);

    pianoRoll.grabKeyboardFocus();
    commandManager.commandStatusChanged();
}

void MainComponent::showChannelRack()
{
    if (fullScreenPane != nullptr && fullScreenPane != &channels && ! workspace.isDetached (channels))
        switchFullScreen (channels);

    workspace.setShown (channels, true);

    if (auto* w = workspace.getWindow (channels))
        w->toFront (true);

    channels.grabKeyboardFocus();
    commandManager.commandStatusChanged();
}

void MainComponent::togglePane (juce::Component& pane)
{
    // Showing or hiding a pane brings the others back first.
    if (fullScreenPane != nullptr)
        switchFullScreen (*fullScreenPane);

    const bool show = ! workspace.isShown (pane);
    workspace.setShown (pane, show);

    if (show)
        pane.grabKeyboardFocus();
    else if (pane.hasKeyboardFocus (true))
        grabKeyboardFocus();
}

void MainComponent::setFullScreenShown (juce::Component& pane, bool isFullScreen)
{
    if (&pane == &pianoRoll)     pianoRoll.setFullScreenShown (isFullScreen);
    else if (&pane == &playlist) playlist.setFullScreenShown (isFullScreen);
    else if (&pane == &channels) channels.setFullScreenShown (isFullScreen);
    else if (&pane == &mixer)    mixer.setFullScreenShown (isFullScreen);
}

bool MainComponent::isFullScreen (const juce::Component& pane) const
{
    if (auto* w = workspace.getWindow (pane))
        return w->isFullScreen();

    return fullScreenPane == &pane;
}

void MainComponent::switchFullScreen (juce::Component& pane)
{
    // Detached: its own window fills the screen.
    if (auto* w = workspace.getWindow (pane))
    {
        w->setFullScreen (! w->isFullScreen());
        setFullScreenShown (pane, w->isFullScreen());
        commandManager.commandStatusChanged();
        return;
    }

    auto* window = findParentComponentOfClass<juce::DocumentWindow>();

    if (fullScreenPane == nullptr)
    {
        // Only this pane (and the transport, to keep playing): the side panels and the
        // other panes step aside, and the window fills the screen.
        stateBeforeFullScreen = { browserShown, inspectorShown, window != nullptr && window->isFullScreen() };
        fullScreenPane = &pane;
        workspace.setShown (pane, true);
        workspace.setMaximised (&pane);
        setBrowserShown (false);
        setInspectorShown (false);

        if (window != nullptr)
            window->setFullScreen (true);

        pane.grabKeyboardFocus();
        setFullScreenShown (pane, true);
    }
    else if (fullScreenPane != &pane)
    {
        // Another pane is full screen: this one takes its place.
        setFullScreenShown (*fullScreenPane, false);
        fullScreenPane = &pane;
        workspace.setShown (pane, true);
        workspace.setMaximised (&pane);
        pane.grabKeyboardFocus();
        setFullScreenShown (pane, true);
    }
    else
    {
        // Back to the layout from before.
        fullScreenPane = nullptr;
        workspace.setMaximised (nullptr);
        setBrowserShown (stateBeforeFullScreen.browser);
        setInspectorShown (stateBeforeFullScreen.inspector);

        if (window != nullptr && ! stateBeforeFullScreen.windowFullScreen)
            window->setFullScreen (false);

        setFullScreenShown (pane, false);
    }

    commandManager.commandStatusChanged();
}

void MainComponent::toggleDetached (juce::Component& pane)
{
    // Leaving full screen first: a detached pane has its own window.
    if (fullScreenPane == &pane)
        switchFullScreen (pane);

    workspace.setDetached (pane, ! workspace.isDetached (pane));
    setFullScreenShown (pane, false);
    commandManager.commandStatusChanged();
}

void MainComponent::routeChannelsToOwnInserts()
{
    // FL's "route to free mixer tracks": the selected channels when more than one is
    // selected, otherwise every channel in the rack (audio tracks included).
    auto& p = session.project();
    auto chosen = p.getSelectedChannels();

    if (chosen.size() < 2)
    {
        chosen = p.getChannels();
        chosen.addArray (p.getAudioTracks());
    }

    if (chosen.isEmpty())
        return;

    juce::String error;
    p.beginUndoStep();
    const auto routed = p.routeChannelsToOwnInserts (chosen, error);

    if (routed > 0)
        workspace.setShown (mixer, true);

    if (error.isNotEmpty())
        flash ((routed > 0 ? "Routed " + juce::String (routed) + ", then the mixer was full: " : juce::String()) + error);
    else if (routed == 0)
        flash ("Each of those channels already has an insert of its own.");
    else
        flash (juce::String (routed) + (routed == 1 ? " channel now plays" : " channels now play") + " into an insert of its own.");
}

ui::EditorCommands* MainComponent::editor() const
{
    auto usable = [this] (ui::EditorCommands* e)
    {
        auto* c = dynamic_cast<juce::Component*> (e);
        return e != nullptr && c != nullptr && workspace.isShown (*c) && e->canEdit();
    };

    if (usable (lastEditor))
        return lastEditor;

    for (auto* e : { static_cast<ui::EditorCommands*> (const_cast<ui::PianoRoll*> (&pianoRoll)),
                     static_cast<ui::EditorCommands*> (const_cast<ui::Playlist*> (&playlist)) })
        if (usable (e))
            return e;

    return nullptr;
}

void MainComponent::globalFocusChanged (juce::Component* focused)
{
    for (auto* c = focused; c != nullptr; c = c->getParentComponent())
    {
        if (c == &playlist || c == &pianoRoll)
        {
            auto* e = c == &playlist ? static_cast<ui::EditorCommands*> (&playlist) : static_cast<ui::EditorCommands*> (&pianoRoll);

            if (e != lastEditor)
            {
                lastEditor = e;
                commandManager.commandStatusChanged();
            }

            return;
        }
    }
}

void MainComponent::showExport()
{
    if (exportWindow != nullptr)
    {
        exportWindow->toFront (true);
        return;
    }

    exportWindow = std::make_unique<ui::PanelWindow> ("Export", std::make_unique<ui::ExportPanel> (session),
                                                      session.engine().getSettings(), "tune.window.exportPack",
                                                      juce::Point<int> (480, 470));
    exportWindow->setResizeLimits (440, 440, 900, 700);
    exportWindow->onClose = [this] { exportWindow.reset(); };
}

void MainComponent::showKeyMenu()
{
    auto& p = session.project();
    const auto current = p.getKey();

    auto setKey = [this] (const juce::String& key)
    {
        auto& project = session.project();
        project.beginUndoStep();
        project.setKey (key);
        flash (key.isEmpty() ? juce::String ("No project key.") : "Project key: " + key + ".");
    };

    juce::PopupMenu m;
    m.addSectionHeader ("Project Key");
    m.addItem (juce::PopupMenu::Item ("No Key").setTicked (current.isEmpty()).setAction ([setKey] { setKey ({}); }));

    if (const auto detected = p.detectKey(); detected.isNotEmpty())
        m.addItem (juce::PopupMenu::Item ("Detect From Notes (" + detected + ")").setAction ([setKey, detected] { setKey (detected); }));

    m.addSeparator();

    for (bool minor : { false, true })
    {
        juce::PopupMenu keys;

        for (int tonic = 0; tonic < 12; ++tonic)
        {
            const auto name = music::keyName ({ tonic, minor });
            keys.addItem (juce::PopupMenu::Item (name).setTicked (name == current).setAction ([setKey, name] { setKey (name); }));
        }

        const bool holdsCurrent = current.isNotEmpty() && current.endsWithChar ('m') == minor;
        m.addSubMenu (minor ? "Minor" : "Major", keys, true, nullptr, holdsCurrent);
    }

    m.addSeparator();
    m.addCommandItem (&commandManager, commands::toggleScaleLock);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&transport.getKeyField()));
}

void MainComponent::showCommandPalette()
{
    if (palette != nullptr)
    {
        palette->focus();
        return;
    }

    using Item = ui::CommandPalette::Item;
    std::vector<Item> items;
    auto& p = session.project();

    // Commands, with their shortcuts; disabled ones (nothing to act on) are left out.
    juce::Array<juce::CommandID> ids;
    getAllCommands (ids);

    for (auto id : ids)
    {
        if (id == commands::showCommandPalette)
            continue;

        juce::ApplicationCommandInfo info (id);
        getCommandInfo (id, info);

        if ((info.flags & juce::ApplicationCommandInfo::isDisabled) != 0 || info.shortName.isEmpty())
            continue;

        const auto keys = commandManager.getKeyMappings()->getKeyPressesAssignedToCommand (id);
        items.push_back ({ "Command", info.shortName.trimCharactersAtEnd ("."),
                           keys.isEmpty() ? juce::String() : keys.getFirst().getTextDescriptionWithIcons(),
                           "cmd:" + juce::String (id),
                           [this, id] { commandManager.invokeDirectly (id, true); } });
    }

    // Plugins: an instrument adds a channel, an effect goes on the selected channel or insert.
    auto& catalog = session.engine().getPluginCatalog();

    for (auto& desc : catalog.getPlugins())
    {
        if (catalog.isDisabled (PluginCatalog::idOf (desc)))
            continue;

        const auto instrument = desc.isInstrument;
        items.push_back ({ instrument ? "Instrument" : "Effect", desc.name,
                           PluginCatalog::formatLabelOf (desc) + (desc.manufacturerName.isNotEmpty() ? juce::String::fromUTF8 (" \xc2\xb7 ") + desc.manufacturerName : juce::String()),
                           "plugin:" + PluginCatalog::idOf (desc),
                           [this, desc, instrument] { if (instrument) addInstrument (desc); else addEffect (desc); } });
    }

    // Channels, patterns and inserts: choosing one selects it. Looked up again by ID when run.
    auto trackAction = [this] (te::EditItemID trackID, bool isInsert)
    {
        return [this, trackID, isInsert]
        {
            auto& project = session.project();

            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (project.getEdit(), trackID)))
            {
                if (isInsert)
                {
                    project.setSelectedMixerTrack (t);
                    flash ("Selected " + t->getName() + " in the mixer.");
                }
                else
                {
                    project.setSelectedChannel (t);
                    flash ("Selected " + t->getName() + ".");
                }
            }
        };
    };

    for (auto* t : p.getChannels())
        items.push_back ({ "Channel", t->getName(), {}, "channel:" + t->itemID.toString(), trackAction (t->itemID, false) });

    for (auto* insert : p.getInserts())
        items.push_back ({ "Insert", insert->getName(), {}, "insert:" + insert->itemID.toString(), trackAction (insert->itemID, true) });

    for (auto id : p.getPatternIds())
        items.push_back ({ "Pattern", p.getPatternName (id), {}, "pattern:" + juce::String (id),
                           [this, id] { session.project().setCurrentPattern (id); } });

    auto& settings = session.engine().getSettings();
    juce::StringArray recent;
    recent.addLines (settings.getValue ("tune.palette.recent"));
    recent.removeEmptyStrings();

    palette = std::make_unique<ui::CommandPalette> (std::move (items), recent);

    // Samples are searched in the library's index as you type.
    palette->searchMore = [this] (const juce::String& query)
    {
        std::vector<Item> found;

        for (auto& file : session.engine().getSampleLibrary().search (query, 30))
            found.push_back ({ "Sample", file.getFileName(), file.getParentDirectory().getFileName(),
                               "sample:" + file.getFullPathName(), [this, file] { addSamplerChannel (file); } });

        return found;
    };

    palette->onChosen = [this] (const Item& item)
    {
        auto& st = session.engine().getSettings();
        juce::StringArray keys;
        keys.addLines (st.getValue ("tune.palette.recent"));
        keys.removeEmptyStrings();
        keys.removeString (item.key);
        keys.insert (0, item.key);

        while (keys.size() > 30)
            keys.remove (keys.size() - 1);

        st.setValue ("tune.palette.recent", keys.joinIntoString ("\n"));

        // Close first (the action may open a window or move focus), then run it.
        auto run = item.run;
        closeCommandPalette();

        if (run)
            run();
    };

    palette->onDismiss = [this] { closeCommandPalette(); };

    addAndMakeVisible (*palette);
    palette->setBounds (getLocalBounds());
    palette->focus();
}

void MainComponent::closeCommandPalette()
{
    if (palette == nullptr)
        return;

    // Called from the palette's own callbacks: hide it now, delete it after they return.
    auto* closing = palette.release();
    removeChildComponent (closing);
    juce::MessageManager::callAsync ([closing] { delete closing; });
}

void MainComponent::flash (const juce::String& message)
{
    statusBar.flash (message);
}

void MainComponent::addParameterMenuItems (juce::PopupMenu& m, te::AutomatableParameter& param)
{
    auto* plugin = param.getPlugin();

    if (plugin == nullptr)
        return;

    // Looked up again when chosen: the menu is async and the plugin may have gone.
    const auto pluginID = plugin->itemID;
    const auto paramID = param.paramID;
    juce::Component::SafePointer<MainComponent> safeThis (this);

    m.addItem (juce::PopupMenu::Item ("Create Automation Clip").setAction ([safeThis, pluginID, paramID]
    {
        if (safeThis == nullptr)
            return;

        auto& p = safeThis->session.project();
        auto* target = p.findParameter (pluginID, paramID);

        if (target == nullptr)
            return;

        // At the song position in song mode, else at the start, on the first empty lane.
        const auto start = juce::jmax (0.0, p.getSongPlayBeat());
        const auto snapped = std::floor (start / p.getBeatsPerBar()) * p.getBeatsPerBar();
        juce::String error;
        p.beginUndoStep();

        if (p.createAutomation (*target, p.getFirstEmptyLane(), snapped, error) == nullptr)
        {
            safeThis->flash (error);
            return;
        }

        safeThis->workspace.setShown (safeThis->playlist, true);
        safeThis->flash ("Automation clip for " + p.describeParameter (*target));
    }));

    // MIDI learn: the next controller moved is linked to this parameter.
    auto& p = session.project();
    m.addSeparator();

    if (p.getParameterBeingLinked() == &param)
    {
        m.addItem (juce::PopupMenu::Item ("Cancel Linking").setAction ([safeThis]
        {
            if (safeThis != nullptr)
            {
                safeThis->session.project().cancelLinkingController();
                safeThis->flash ("Linking cancelled.");
            }
        }));
    }
    else
    {
        auto link = [safeThis, pluginID, paramID] (bool allProjects)
        {
            if (safeThis == nullptr)
                return;

            auto& proj = safeThis->session.project();

            if (auto* target = proj.findParameter (pluginID, paramID))
            {
                proj.onControllerLinked = [safeThis] (const juce::String& message)
                {
                    if (safeThis != nullptr)
                        safeThis->flash (message);
                };

                proj.beginUndoStep();
                proj.startLinkingController (*target, allProjects);
                safeThis->flash ("Move a knob or fader on your MIDI controller to link it to "
                                 + proj.describeParameter (*target) + (allProjects ? " (every project)." : "."));
            }
        };

        m.addItem (juce::PopupMenu::Item ("Link to Controller...").setAction ([link] { link (false); }));

        if (p.canLinkForAllProjects (param))
            m.addItem (juce::PopupMenu::Item ("Link to Controller (All Projects)...").setAction ([link] { link (true); }));
    }

    if (auto existing = p.getControllerLink (param))
    {
        const auto cc = existing->controller >= 0x10000 && existing->controller < 0x10080
                          ? "CC " + juce::String (existing->controller - 0x10000)
                          : "controller " + juce::String (existing->controller);

        m.addItem (juce::PopupMenu::Item ("Unlink Controller (" + cc + (existing->allProjects ? ", all projects)" : ")"))
                     .setAction ([safeThis, pluginID, paramID]
        {
            if (safeThis == nullptr)
                return;

            auto& proj = safeThis->session.project();

            if (auto* target = proj.findParameter (pluginID, paramID))
            {
                proj.beginUndoStep();
                proj.unlinkController (*target);
                safeThis->flash ("Unlinked " + proj.describeParameter (*target) + ".");
            }
        }));
    }
}

//==============================================================================
// Commands

void MainComponent::getAllCommands (juce::Array<juce::CommandID>& ids)
{
    using namespace commands;
    ids.addArray ({ newProject, openProject, saveProject, saveProjectAs, exportAudio,
                    undo, redo,
                    playStop, toggleLoop, toggleSongMode, toggleMetronome,
                    commands::addInstrument, deleteChannel, cloneChannel, renameChannel, selectNextChannel, selectPreviousChannel,
                    commands::showInstrumentWindow, toggleMute, toggleSolo,
                    fillEach2Steps, fillEach4Steps, fillEach8Steps, clearSteps, moveChannelUp, moveChannelDown,
                    groupSelectedChannels, showNextChannelGroup, routeSelectedChannels, routeEachChannel,
                    commands::addInsert, deleteInsert, routeToNewInsert, commands::freezeChannel, commands::bounceChannel,
                    toggleRecord, togglePunch, toggleInputMonitoring, cycleCountIn, toggleRecordMode, toggleQuantizeOnRecord,
                    addAudioTrack, importAudio,
                    reverseAudio, followTempo, sliceAudioOnGrid, sliceAudioAtHits, sliceAudioToSampler,
                    pitchAudioUp, pitchAudioDown, gainAudioUp, gainAudioDown, nextTake, previousTake,
                    newPattern, clonePattern, renamePattern, deletePattern, nextPattern, previousPattern,
                    selectAllNotes, cutNotes, copyNotes, pasteNotes, duplicateNotes, quantizeNotes, deleteNotes,
                    togglePlaylist, toggleChannelRack, togglePianoRoll, toggleMixer, detachPlaylist, detachChannelRack, detachPianoRoll, detachMixer,
                    togglePlaylistFullScreen, toggleChannelRackFullScreen, togglePianoRollFullScreen, toggleMixerFullScreen,
                    pianoRollDraw, pianoRollPaint, pianoRollErase, pianoRollSelect,
                    pianoRollSlice, toggleGhostNotes, toggleKeyLabels,
                    zoomIn, zoomOut,
                    toggleBrowser, toggleInspector, findPlugin, findSample, addSampleFolder, commands::toggleAppearance,
                    commands::showAudioSettings, commands::showPluginManager, scanForPlugins, commands::showAbout,
                    toggleTypingKeyboard, octaveDown, octaveUp, commands::showCommandPalette,
                    commands::showKeyMenu, toggleScaleLock, pianoRollChord, toggleAutoFreeze, commands::showVersions,
                    commands::saveAsTemplate, commands::saveEffectChain });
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
    const bool mixerFocus = p.isMixerTrackSelected();
    auto* mixerInsert = p.getSelectedMixerTrack();
    auto* rackTrack = selectedRackTrack (p);
    auto* ed = editor();
    const auto items = ed != nullptr ? ed->getItemName() : juce::String ("Notes");

    switch (id)
    {
        case newProject:
            info.setInfo (templates::list (templates::getFolder (session.engine())).isEmpty() ? "New Project" : "New Project...",
                          "Start a new project, empty or from one of your templates", "File", 0);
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
        case exportAudio:
            info.setInfo ("Export...", "Export the song or the current pattern as WAV, MP3 and stems", "File", 0);
            info.addDefaultKeypress ('r', cmd);
            break;
        case commands::saveEffectChain:
        {
            auto* list = session.project().getSelectedEffectList();
            info.setInfo ("Save Effect Chain...", "Save the selected mixer track's effects (with their settings) as a chain for the browser", "Mixer", 0);
            info.addDefaultKeypress ('e', cmd | alt | shift);
            info.setActive (list != nullptr && ! session.project().getEffects (*list).isEmpty());
            break;
        }
        case commands::saveAsTemplate:
            info.setInfo ("Save as Template...", "Keep this project as a template that new projects can start from", "File", 0);
            info.addDefaultKeypress ('s', cmd | alt | shift);
            break;
        case commands::showVersions:
            info.setInfo ("Versions...", "The project's version history: compare (A/B) or restore an earlier version", "File", 0);
            info.addDefaultKeypress ('h', cmd | alt);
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
            info.setActive (p.getPlayMode() == Project::PlayMode::song);
            break;
        case toggleSongMode:
            info.setInfo ("Song Mode", "Play the playlist instead of the current pattern", "Transport", 0);
            info.addDefaultKeypress ('l', alt);
            info.setTicked (p.getPlayMode() == Project::PlayMode::song);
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
        case cloneChannel:
            info.setInfo ("Clone Channel", "Copy the selected channel, with its instrument's settings and its effects", "Channel", 0);
            info.addDefaultKeypress ('c', alt);
            info.setActive (hasChannel);
            break;
        case renameChannel:
            // F2 renames what's selected: an insert picked in the mixer, otherwise the channel.
            info.setInfo (mixerInsert != nullptr ? "Rename Insert" : "Rename Channel",
                          "Rename the selected channel or insert", "Channel", 0);
            info.addDefaultKeypress (KP::F2Key, 0);
            info.setActive (mixerInsert != nullptr || (hasChannel && ! mixerFocus));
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
        case toggleSolo:
        {
            // The selected insert when the mixer has the selection (the master has neither).
            auto* target = mixerFocus ? mixerInsert : rackTrack;
            const bool mute = id == toggleMute;
            info.setInfo (mute ? "Mute" : "Solo", mute ? "Mute the selected channel or insert" : "Solo the selected channel or insert",
                          "Channel", 0);
            info.addDefaultKeypress (mute ? 'm' : 's', alt);
            info.setActive (target != nullptr);
            info.setTicked (target != nullptr && (mute ? target->isMuted (false) : target->isSolo (false)));
            break;
        }

        case fillEach2Steps:
        case fillEach4Steps:
        case fillEach8Steps:
        {
            const int every = id == fillEach2Steps ? 2 : (id == fillEach4Steps ? 4 : 8);
            info.setInfo ("Fill Each " + juce::String (every) + " Steps",
                          "Put a note on every " + juce::String (every) + "th step of the selected channels in this pattern (replacing their notes)",
                          "Channel", 0);
            info.addDefaultKeypress ('0' + every, cmd | alt);
            info.setActive (hasChannel);
            break;
        }
        case clearSteps:
            info.setInfo ("Clear Steps", "Remove the selected channels' notes from this pattern", "Channel", 0);
            info.addDefaultKeypress (KP::backspaceKey, cmd | alt);
            info.setActive (hasChannel);
            break;
        case moveChannelUp:
        case moveChannelDown:
        {
            const bool up = id == moveChannelUp;
            const auto all = p.getChannels();
            const auto chosen = p.getSelectedChannels();
            info.setInfo (up ? "Move Channel Up" : "Move Channel Down",
                          up ? "Move the selected channels up the channel rack" : "Move the selected channels down the channel rack", "Channel", 0);
            info.addDefaultKeypress (up ? KP::upKey : KP::downKey, alt);
            info.setActive (! chosen.isEmpty() && ! all.isEmpty() && ! chosen.contains (up ? all.getFirst() : all.getLast()));
            break;
        }
        case groupSelectedChannels:
            info.setInfo ("Group Selected Channels", "Put the selected channels in a new channel group and show it", "Channel", 0);
            info.addDefaultKeypress ('g', cmd | shift);
            info.setActive (hasChannel);
            break;
        case showNextChannelGroup:
            info.setInfo ("Show Next Channel Group", "Show the next channel group in the channel rack (then all channels again)", "Channel", 0);
            info.addDefaultKeypress ('g', cmd | alt);
            info.setActive (! p.getChannelGroups().isEmpty());
            break;

        case commands::addInsert:
            info.setInfo ("Add Insert", "Add a mixer insert", "Mixer", 0);
            info.addDefaultKeypress ('i', cmd | shift);
            info.setActive (p.getInserts().size() < Project::maxInserts);
            break;
        case deleteInsert:
            info.setInfo ("Delete Insert", "Delete the insert selected in the mixer (its channels go to the master)", "Mixer", 0);
            info.addDefaultKeypress (KP::deleteKey, alt);
            info.addDefaultKeypress (KP::backspaceKey, alt);
            info.setActive (mixerInsert != nullptr);
            break;
        case routeToNewInsert:
            info.setInfo ("Route Channel to New Insert", "Give the selected channel an insert of its own", "Mixer", 0);
            info.addDefaultKeypress ('l', cmd | shift);
            info.setActive (rackTrack != nullptr && p.getInserts().size() < Project::maxInserts);
            break;
        case routeSelectedChannels:
        {
            auto* target = p.getMixerCursor();
            info.setInfo ("Route Selected Channels to " + (target != nullptr ? target->getName() : juce::String ("Master")),
                          "Play the channels selected in the rack into the insert selected in the mixer", "Mixer", 0);
            info.addDefaultKeypress ('l', cmd | alt);
            info.setActive (hasChannel);
            break;
        }
        case routeEachChannel:
            info.setInfo (p.getSelectedChannels().size() > 1 ? "Route Selected Channels to Their Own Inserts" : "Route Every Channel to Its Own Insert",
                          "Give each channel (the selected ones, if more than one is selected) an insert of its own, named and coloured after it",
                          "Mixer", 0);
            info.addDefaultKeypress ('l', alt | shift);
            info.setActive (! p.getChannels().isEmpty());
            break;
        case commands::freezeChannel:
            info.setInfo ("Freeze Channel", "Render the selected channel to audio to free its plugins' CPU, or unfreeze it", "Channel", 0);
            info.addDefaultKeypress ('f', alt | shift);
            info.setActive (hasChannel);
            info.setTicked (hasChannel && p.isChannelFrozen (*selected));
            break;
        case toggleAutoFreeze:
            info.setInfo ("Auto-Freeze Idle Channels",
                          "Freeze heavy channels nobody has touched for a while (while stopped and you're away), and unfreeze them when touched",
                          "Channel", 0);
            info.addDefaultKeypress ('f', cmd | alt | shift);
            info.setTicked (autoFreeze != nullptr && autoFreeze->isEnabled());
            break;
        case commands::bounceChannel:
            info.setInfo ("Bounce Pattern to Sampler", "Render the selected channel's notes in this pattern to a sample on a new channel", "Channel", 0);
            info.addDefaultKeypress ('b', alt | shift);
            info.setActive (hasChannel);
            break;

        case toggleRecord:
            info.setInfo ("Record", "With an audio track armed, record the audio input into it from the play position; otherwise record notes into the selected channel's pattern", "Transport", 0);
            info.addDefaultKeypress ('r', alt);
            info.setTicked (p.isRecording());
            break;
        case togglePunch:
            info.setInfo ("Punch In/Out", "Record only inside the playlist's time selection", "Audio", 0);
            info.addDefaultKeypress ('p', alt);
            info.setTicked (p.isPunchEnabled());
            info.setActive (! p.isRecording());
            break;
        case toggleInputMonitoring:
            info.setInfo ("Monitor Input", "Hear the audio input through the armed track while it's armed", "Audio", 0);
            info.addDefaultKeypress ('i', alt);
            info.setTicked (p.isMonitoringInput());
            break;
        case cycleCountIn:
        {
            const auto bars = p.getCountInBars();
            info.setInfo (bars == 0 ? "Count-In: Off" : bars == 1 ? "Count-In: 1 Bar" : "Count-In: 2 Bars",
                          "Bars of metronome clicks before recording notes starts (off, 1, 2)", "Transport", 0);
            info.addDefaultKeypress ('c', cmd | alt);
            info.setTicked (bars > 0);
            info.setActive (! p.isRecording());
            break;
        }
        case toggleRecordMode:
            info.setInfo ("Replace Notes When Recording", "Recording notes replaces the pattern's notes (when off, it adds to them: overdub)", "Transport", 0);
            info.addDefaultKeypress ('o', cmd | alt);
            info.setTicked (p.getMidiRecordMode() == Project::MidiRecordMode::replace);
            break;
        case toggleQuantizeOnRecord:
            info.setInfo ("Quantize When Recording", "Move recorded notes to the nearest step", "Transport", 0);
            info.addDefaultKeypress ('q', cmd | alt);
            info.setTicked (p.isQuantizeOnRecord());
            break;
        case addAudioTrack:
            info.setInfo ("Add Audio Track", "Add an empty audio track, armed for recording", "Audio", 0);
            info.addDefaultKeypress ('t', cmd | shift);
            info.setActive (! p.isRecording());
            break;
        case importAudio:
            info.setInfo ("Import Audio...", "Place audio files in the playlist at the play position", "Audio", 0);
            info.addDefaultKeypress ('e', cmd | shift);
            info.setActive (! p.isRecording());
            break;
        case reverseAudio:
        case followTempo:
        case sliceAudioOnGrid:
        case sliceAudioAtHits:
        case sliceAudioToSampler:
        case pitchAudioUp:
        case pitchAudioDown:
        case gainAudioUp:
        case gainAudioDown:
        case nextTake:
        case previousTake:
        {
            const auto clips = playlist.getSelectedAudioClips();
            const bool any = ! clips.isEmpty() && ! p.isRecording();

            switch (id)
            {
                case reverseAudio:
                    info.setInfo ("Reverse", "Play the selected audio clips backwards", "Audio", 0);
                    info.addDefaultKeypress ('r', alt | shift);
                    info.setTicked (any && clips.getFirst()->getIsReversed());
                    break;
                case followTempo:
                    info.setInfo ("Follow Tempo", "Stretch the selected audio clips with the project tempo", "Audio", 0);
                    info.addDefaultKeypress ('t', alt | shift);
                    info.setTicked (any && Project::audioClipFollowsTempo (*clips.getFirst()));
                    break;
                case sliceAudioOnGrid:
                    info.setInfo ("Slice on Grid", "Cut the selected audio clips at every snap line", "Audio", 0);
                    info.addDefaultKeypress ('g', alt | shift);
                    break;
                case sliceAudioAtHits:
                    info.setInfo ("Slice at Hits", "Cut the selected audio clips at every hit (transient)", "Audio", 0);
                    info.addDefaultKeypress ('h', alt | shift);
                    break;
                case sliceAudioToSampler:
                    info.setInfo ("Slice to Sampler Channel", "Chop the selected audio clip at its hits into a new sampler channel, a slice a key from C5, with a pattern that plays it back", "Audio", 0);
                    info.addDefaultKeypress ('s', alt | shift);
                    break;
                case pitchAudioUp:
                    info.setInfo ("Pitch Up", "Raise the selected audio clips a semitone", "Audio", 0);
                    info.addDefaultKeypress (KP::upKey, alt | shift);
                    break;
                case pitchAudioDown:
                    info.setInfo ("Pitch Down", "Lower the selected audio clips a semitone", "Audio", 0);
                    info.addDefaultKeypress (KP::downKey, alt | shift);
                    break;
                case gainAudioUp:
                    info.setInfo ("Gain Up", "Make the selected audio clips 1 dB louder", "Audio", 0);
                    info.addDefaultKeypress (KP::pageUpKey, alt | shift);
                    break;
                case gainAudioDown:
                    info.setInfo ("Gain Down", "Make the selected audio clips 1 dB quieter", "Audio", 0);
                    info.addDefaultKeypress (KP::pageDownKey, alt | shift);
                    break;
                case nextTake:
                case previousTake:
                {
                    const bool next = id == nextTake;
                    info.setInfo (next ? "Next Take" : "Previous Take",
                                  next ? "Play the next take of the selected audio clips" : "Play the previous take of the selected audio clips",
                                  "Audio", 0);
                    info.addDefaultKeypress (next ? KP::rightKey : KP::leftKey, alt | shift);

                    bool hasTakes = false;
                    for (auto* c : clips)
                        hasTakes = hasTakes || p.getAudioClipTakeCount (*c) > 1;

                    info.setActive (any && hasTakes);
                    return;
                }
                default: break;
            }

            info.setActive (any);
            break;
        }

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
            info.addDefaultKeypress (KP::pageDownKey, alt);
            info.setActive (p.getNumPatterns() > 1);
            break;
        case previousPattern:
            info.setInfo ("Previous Pattern", "Switch to the previous pattern in the list", "Pattern", 0);
            info.addDefaultKeypress (KP::numberPadSubtract, 0);
            info.addDefaultKeypress (KP::pageUpKey, alt);
            info.setActive (p.getNumPatterns() > 1);
            break;

        case selectAllNotes:
            info.setInfo ("Select All", "Select every item in the playlist or piano roll", "Edit", 0);
            info.addDefaultKeypress ('a', cmd);
            info.setActive (ed != nullptr && ed->hasItems());
            break;
        case cutNotes:
            info.setInfo ("Cut", "Cut the selected " + items.toLowerCase(), "Edit", 0);
            info.addDefaultKeypress ('x', cmd);
            info.setActive (ed != nullptr && ed->hasSelection());
            break;
        case copyNotes:
            info.setInfo ("Copy", "Copy the selected " + items.toLowerCase(), "Edit", 0);
            info.addDefaultKeypress ('c', cmd);
            info.setActive (ed != nullptr && ed->hasSelection());
            break;
        case pasteNotes:
            info.setInfo ("Paste", "Paste " + items.toLowerCase() + " where they were copied from", "Edit", 0);
            info.addDefaultKeypress ('v', cmd);
            info.setActive (ed != nullptr && ed->canPasteItems());
            break;
        case duplicateNotes:
            info.setInfo ("Duplicate", "Copy the selected " + items.toLowerCase() + " (or all) to just after themselves", "Edit", 0);
            info.addDefaultKeypress ('b', cmd);
            info.setActive (ed != nullptr && ed->hasItems());
            break;
        case quantizeNotes:
            info.setInfo ("Quantize", "Move the starts of the selected " + items.toLowerCase() + " (or all) to the snap", "Edit", 0);
            info.addDefaultKeypress ('q', juce::ModifierKeys::ctrlModifier);
            info.setActive (ed != nullptr && ed->hasItems());
            break;
        case deleteNotes:
            info.setInfo ("Delete " + items, "Delete the selected " + items.toLowerCase(), "Edit", 0);
            info.addDefaultKeypress (KP::deleteKey, 0);
            info.addDefaultKeypress (KP::backspaceKey, 0);
            info.setActive (ed != nullptr && ed->hasSelection());
            break;

        case togglePlaylist:
            info.setInfo ("Playlist", "Show or hide the playlist", "View", 0);
            info.addDefaultKeypress (KP::F5Key, 0);
            info.setTicked (workspace.isShown (playlist));
            break;
        case detachPlaylist:
            info.setInfo ("Detach Playlist", "Put the playlist in a window of its own", "View", 0);
            info.addDefaultKeypress (KP::F5Key, shift);
            info.setTicked (workspace.isDetached (playlist));
            break;
        case detachChannelRack:
            info.setInfo ("Detach Channel Rack", "Put the channel rack in a window of its own", "View", 0);
            info.addDefaultKeypress (KP::F6Key, shift);
            info.setTicked (workspace.isDetached (channels));
            break;
        case detachPianoRoll:
            info.setInfo ("Detach Piano Roll", "Put the piano roll in a window of its own", "View", 0);
            info.addDefaultKeypress (KP::F7Key, shift);
            info.setTicked (workspace.isDetached (pianoRoll));
            break;
        case detachMixer:
            info.setInfo ("Detach Mixer", "Put the mixer in a window of its own", "View", 0);
            info.addDefaultKeypress (KP::F9Key, shift);
            info.setTicked (workspace.isDetached (mixer));
            break;
        case togglePianoRollFullScreen:
        case togglePlaylistFullScreen:
        case toggleChannelRackFullScreen:
        case toggleMixerFullScreen:
        {
            juce::Component* pane = &pianoRoll;
            juce::String name = "Piano Roll";
            int fkey = KP::F7Key;

            if (id == togglePlaylistFullScreen)         { pane = &playlist; name = "Playlist";     fkey = KP::F5Key; }
            else if (id == toggleChannelRackFullScreen) { pane = &channels; name = "Channel Rack"; fkey = KP::F6Key; }
            else if (id == toggleMixerFullScreen)       { pane = &mixer;    name = "Mixer";        fkey = KP::F9Key; }

            info.setInfo ("Full Screen " + name, "Make the " + name.toLowerCase() + " fill the screen, or put the layout back", "View", 0);
            info.addDefaultKeypress (fkey, cmd | shift);

            if (id == togglePianoRollFullScreen)
                info.addDefaultKeypress ('f', cmd | shift);

            info.setTicked (isFullScreen (*pane));
            break;
        }
        case pianoRollDraw:
        case pianoRollPaint:
        case pianoRollErase:
        case pianoRollSelect:
        case pianoRollSlice:
        {
            const auto tool = (ui::PianoRoll::Tool) (id - pianoRollDraw);
            info.setInfo (ui::PianoRoll::toolName (tool) + " Tool", "Piano roll tool: " + ui::PianoRoll::toolName (tool).toLowerCase(), "Piano Roll", 0);
            info.addDefaultKeypress ('1' + (id - pianoRollDraw), alt);
            info.setTicked (pianoRoll.getTool() == tool);
            break;
        }
        case pianoRollChord:
            info.setInfo ("Chord Tool", "Piano roll tool: click to stamp a chord (in the project key when there is one)", "Piano Roll", 0);
            info.addDefaultKeypress ('6', alt);
            info.setTicked (pianoRoll.getTool() == ui::PianoRoll::Tool::chord);
            break;
        case commands::showKeyMenu:
            info.setInfo ("Project Key...", "Choose the project key, or detect it from the notes", "Pattern", 0);
            info.addDefaultKeypress ('k', cmd | shift);
            break;
        case toggleScaleLock:
            info.setInfo ("Key Lock", "Keep piano roll notes in the project key's scale, and pitch samples dropped on a sampler into the key",
                          "Pattern", 0);
            info.addDefaultKeypress ('k', cmd | alt);
            info.setActive (session.project().getKey().isNotEmpty());
            info.setTicked (session.project().getKey().isNotEmpty() && session.project().isScaleLocked());
            break;
        case toggleGhostNotes:
            info.setInfo ("Ghost Notes", "Show the other channels' notes in the piano roll, faded", "Piano Roll", 0);
            info.addDefaultKeypress ('g', alt);
            info.setTicked (pianoRoll.areGhostNotesShown());
            break;
        case toggleKeyLabels:
            info.setInfo ("Show All Key Labels", "Show every key's note name on the piano roll keyboard, not just the Cs",
                          "Piano Roll", 0);
            info.addDefaultKeypress ('n', alt);
            info.setTicked (pianoRoll.areKeyLabelsShown());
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
        case toggleMixer:
            info.setInfo ("Mixer", "Show or hide the mixer", "View", 0);
            info.addDefaultKeypress (KP::F9Key, 0);
            info.setTicked (workspace.isShown (mixer));
            break;
        case zoomIn:
            info.setInfo ("Zoom In", "Zoom the playlist or piano roll in", "View", 0);
            info.addDefaultKeypress ('=', cmd);
            info.setActive (ed != nullptr);
            break;
        case zoomOut:
            info.setInfo ("Zoom Out", "Zoom the playlist or piano roll out", "View", 0);
            info.addDefaultKeypress ('-', cmd);
            info.setActive (ed != nullptr);
            break;

        case toggleBrowser:
            info.setInfo ("Browser", "Show or hide the plugin and sample browser", "View", 0);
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
        case commands::showCommandPalette:
            info.setInfo ("Command Palette...", "Search commands, plugins, samples, channels, patterns and inserts", "View", 0);
            info.addDefaultKeypress ('k', cmd);
            break;
        case findSample:
            info.setInfo ("Find Sample", "Search the sample browser", "View", 0);
            info.addDefaultKeypress ('f', cmd | alt);
            break;
        case addSampleFolder:
            info.setInfo ("Add Sample Folder...", "Add a folder of samples to the browser", "View", 0);
            info.addDefaultKeypress ('o', cmd | shift);
            break;
        case commands::toggleAppearance:
            info.setInfo (ui::Theme::get().getAppearance() == ui::Appearance::dark ? "Light Appearance" : "Dark Appearance",
                          "Switch between dark and light", "View", 0);
            info.addDefaultKeypress ('d', cmd | shift);
            break;

        case commands::showAbout:
            info.setInfo ("About Tune", "Show Tune's version and credits", "Options", 0);
            info.addDefaultKeypress (KP::F1Key, 0);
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
    crash::noteAction (commandManager.getNameOfCommand (info.commandID));

    if (autoFreeze != nullptr)
        autoFreeze->userActivity();   // a shortcut is the user at work too

    using namespace commands;
    auto& p = session.project();
    auto* ed = editor();

    switch (info.commandID)
    {
        case newProject:            chooseNewProject(); break;
        case commands::saveAsTemplate: promptSaveAsTemplate(); break;
        case commands::saveEffectChain: promptSaveEffectChain(); break;
        case openProject:           session.openProject(); break;
        case saveProject:           session.save ([this] (bool ok) { if (ok) flash ("Saved " + session.project().getName() + "."); }); break;
        case saveProjectAs:         session.saveAs ([this] (bool ok) { if (ok) flash ("Saved " + session.project().getName() + "."); }); break;
        case exportAudio:           showExport(); break;
        case commands::showVersions: showVersions(); break;
        case commands::showCommandPalette: showCommandPalette(); break;

        case undo:                  p.undo(); break;
        case redo:                  p.redo(); break;

        case playStop:
            if (! p.isPlaying() && ! p.canPlay())
                flash ("The playlist is empty. Place a pattern in it, or switch to pattern mode (Alt+L).");
            else
                p.togglePlay();
            break;
        case toggleLoop:            p.setLoopEnabled (! p.isLoopEnabled()); break;
        case toggleSongMode:
            p.setPlayMode (p.getPlayMode() == Project::PlayMode::song ? Project::PlayMode::pattern : Project::PlayMode::song);
            flash (p.getPlayMode() == Project::PlayMode::song ? "Song mode: play runs the playlist." : "Pattern mode: play loops the current pattern.");
            break;
        case toggleMetronome:       p.setMetronomeEnabled (! p.isMetronomeEnabled()); break;

        case commands::addInstrument:         showAddInstrumentMenu (nullptr); break;
        case deleteChannel:
            if (auto* t = p.getSelectedChannel())
            {
                p.beginUndoStep();
                p.removeChannel (*t);
            }
            break;
        case cloneChannel:
            if (auto* t = p.getSelectedChannel())
            {
                p.beginUndoStep();

                if (auto* clone = p.cloneChannel (*t))
                    flash ("Cloned to " + clone->getName() + ".");
                else
                    flash ("This project can't hold any more channels.");
            }
            break;
        case renameChannel:
            if (p.getSelectedMixerTrack() != nullptr)
            {
                if (! workspace.isShown (mixer))
                    workspace.setShown (mixer, true);
                mixer.startRenamingSelected();
            }
            else
            {
                startRenamingSelectedChannel();
            }
            break;
        case selectNextChannel:     selectAdjacentChannel (1); break;
        case selectPreviousChannel: selectAdjacentChannel (-1); break;
        case commands::showInstrumentWindow:  showInstrumentWindow(); break;
        case toggleMute:
        case toggleSolo:
            if (auto* t = p.isMixerTrackSelected() ? p.getSelectedMixerTrack() : selectedRackTrack (p))
            {
                if (info.commandID == toggleMute) t->setMute (! t->isMuted (false));
                else                              t->setSolo (! t->isSolo (false));
            }
            break;

        case fillEach2Steps:
        case fillEach4Steps:
        case fillEach8Steps:
        case clearSteps:
        {
            const int every = info.commandID == fillEach2Steps ? 2 : info.commandID == fillEach4Steps ? 4 : info.commandID == fillEach8Steps ? 8 : 0;
            const auto chosen = p.getSelectedChannels();

            if (! chosen.isEmpty())
            {
                p.beginUndoStep();

                for (auto* t : chosen)
                    p.fillSteps (*t, every);
            }
            break;
        }
        case moveChannelUp:
        case moveChannelDown:
            p.beginUndoStep();
            p.moveChannels (p.getSelectedChannels(), info.commandID == moveChannelUp ? -1 : 1);
            break;
        case groupSelectedChannels:
            if (! p.getSelectedChannels().isEmpty())
            {
                p.beginUndoStep();
                const auto group = p.addChannelGroup ({});

                for (auto* t : p.getSelectedChannels())
                    p.setChannelGroup (*t, group);

                p.setShownChannelGroup (group);
                workspace.setShown (channels, true);
                channels.startRenamingGroup();
            }
            break;
        case showNextChannelGroup:
        {
            const auto groups = p.getChannelGroups();
            const auto next = groups.indexOf (p.getShownChannelGroup()) + 1;   // All (0) is "before" the first
            p.setShownChannelGroup (next < groups.size() ? groups[next] : 0);
            flash ("Channel rack: " + (p.getShownChannelGroup() != 0 ? p.getChannelGroupName (p.getShownChannelGroup()) : juce::String ("all channels")) + ".");
            break;
        }

        case commands::addInsert:
        {
            juce::String error;
            p.beginUndoStep();

            if (auto* insert = p.addInsert (error))
            {
                p.setSelectedMixerTrack (insert);
                workspace.setShown (mixer, true);
                flash ("Added " + insert->getName() + ".");
            }
            else
            {
                flash (error);
            }
            break;
        }
        case deleteInsert:
            if (auto* insert = p.getSelectedMixerTrack())
            {
                const auto name = insert->getName();
                p.beginUndoStep();
                p.removeInsert (*insert);
                flash ("Deleted " + name + ". Undo brings it back.");
            }
            break;
        case routeToNewInsert:
            if (auto* t = selectedRackTrack (p))
                if (ui::routeChannelToNewInsert (session, *this, *t))
                    workspace.setShown (mixer, true);
            break;
        case routeSelectedChannels:
        {
            const auto chosen = p.getSelectedChannels();
            auto* target = p.getMixerCursor();

            if (! chosen.isEmpty())
            {
                p.beginUndoStep();

                for (auto* t : chosen)
                    p.setChannelInsert (*t, target);

                flash ((chosen.size() == 1 ? chosen.getFirst()->getName() : juce::String (chosen.size()) + " channels")
                       + " now play" + (chosen.size() == 1 ? "s" : "") + " into " + (target != nullptr ? target->getName() : juce::String ("the master")) + ".");
            }
            break;
        }
        case routeEachChannel:      routeChannelsToOwnInserts(); break;
        case commands::freezeChannel:
            if (auto* t = p.getSelectedChannel())
            {
                if (p.isChannelFrozen (*t))
                {
                    p.unfreezeChannel (*t);
                    flash ("Unfroze " + t->getName() + ".");
                }
                else
                {
                    juce::String error;

                    if (p.freezeChannel (*t, error))   // renders now (with a wait cursor)
                        flash ("Froze " + t->getName() + ": its plugins rest until you unfreeze it.");
                    else
                        session.showError ("Couldn't freeze " + t->getName(), error);
                }
            }
            break;
        case commands::bounceChannel:
            if (auto* t = p.getSelectedChannel())
            {
                // Next to the project file, or in Documents/Tune for a project not saved yet.
                const auto folder = p.getFile() != juce::File()
                                      ? p.getFile().getSiblingFile (p.getName() + " Bounces")
                                      : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Tune").getChildFile ("Bounces");
                juce::String error;
                juce::MouseCursor::showWaitCursor();
                p.beginUndoStep();
                auto* bounced = p.bounceChannel (*t, folder, error);
                juce::MouseCursor::hideWaitCursor();

                if (bounced != nullptr)
                    flash ("Bounced to " + bounced->getName() + " (the original is muted).");
                else
                    session.showError ("Couldn't bounce " + t->getName(), error);
            }
            break;

        case toggleRecord:
            if (p.isRecording())
            {
                auto* notesInto = p.getMidiRecordingChannel();
                p.stopRecording();
                flash (notesInto != nullptr ? "Recorded notes into " + notesInto->getName() + "."
                                            : "Recorded into " + (p.getArmedTrack() != nullptr ? p.getArmedTrack()->getName() : juce::String ("the playlist")) + ".");
            }
            else
            {
                juce::String error;

                // FL's record: notes into the selected channel's pattern, unless an audio track
                // is armed (then its audio input). With neither, a new audio track is armed.
                if (p.getArmedTrack() == nullptr && p.getSelectedChannel() != nullptr && p.getInstrument (*p.getSelectedChannel()) != nullptr)
                {
                    if (p.startMidiRecording (error))
                    {
                        const auto bars = p.getCountInBars();
                        flash ("Recording notes into " + p.getSelectedChannel()->getName() + ", "
                               + p.getPatternName (p.getCurrentPattern())
                               + (p.getMidiRecordMode() == Project::MidiRecordMode::replace ? " (replace" : " (overdub")
                               + (p.isQuantizeOnRecord() ? ", quantized" : "")
                               + (bars > 0 ? ", " + juce::String (bars) + (bars == 1 ? " bar" : " bars") + " count-in)." : ")."));
                    }
                    else
                    {
                        session.showError ("Couldn't record", error);
                    }

                    break;
                }

                // Nothing armed: record into a new audio track (FL arms one for you too).
                if (p.getArmedTrack() == nullptr)
                {
                    p.beginUndoStep();

                    if (auto* track = p.addAudioTrack ("Audio " + juce::String (p.getAudioTracks().size() + 1), error))
                        p.setArmedTrack (track);
                    else
                    {
                        flash (error);
                        break;
                    }
                }

                p.setRecordLane (playlist.findFreeLaneAtPlayPosition());

                if (p.startRecording (error))
                    flash ("Recording into " + p.getArmedTrack()->getName() + (p.isPunchEnabled() ? " (punch: the time selection only)." : "."));
                else
                    session.showError ("Couldn't record", error);
            }
            break;
        case cycleCountIn:
        {
            p.setCountInBars ((p.getCountInBars() + 1) % 3);
            const auto bars = p.getCountInBars();
            flash (bars == 0 ? "No count-in." : "Count-in: " + juce::String (bars) + (bars == 1 ? " bar." : " bars."));
            commandManager.commandStatusChanged();
            break;
        }
        case toggleRecordMode:
            p.setMidiRecordMode (p.getMidiRecordMode() == Project::MidiRecordMode::replace ? Project::MidiRecordMode::overdub
                                                                                            : Project::MidiRecordMode::replace);
            flash (p.getMidiRecordMode() == Project::MidiRecordMode::replace ? "Recording notes replaces the pattern's notes."
                                                                              : "Recording notes adds to the pattern (overdub).");
            commandManager.commandStatusChanged();
            break;
        case toggleQuantizeOnRecord:
            p.setQuantizeOnRecord (! p.isQuantizeOnRecord());
            flash (p.isQuantizeOnRecord() ? "Recorded notes snap to steps." : "Recorded notes keep their timing.");
            commandManager.commandStatusChanged();
            break;
        case togglePunch:
            p.setPunchEnabled (! p.isPunchEnabled());
            flash (p.isPunchEnabled() ? "Punch on: recording happens inside the time selection only."
                                      : "Punch off.");
            break;
        case toggleInputMonitoring:
            p.setMonitoringInput (! p.isMonitoringInput());
            flash (p.isMonitoringInput() ? "Monitoring: you hear the input through the armed track."
                                         : "Monitoring off.");
            break;
        case addAudioTrack:
        {
            juce::String error;
            p.beginUndoStep();

            if (auto* track = p.addAudioTrack ("Audio " + juce::String (p.getAudioTracks().size() + 1), error))
            {
                p.setArmedTrack (track);
                p.setSelectedAudioTrack (track);
                flash ("Added " + track->getName() + ", armed: Record (Alt+R) records into it.");
            }
            else
            {
                flash (error);
            }
            break;
        }
        case importAudio:           playlist.importAudio(); break;
        case reverseAudio:          playlist.reverseSelectedAudio(); break;
        case followTempo:           playlist.toggleFollowTempoOfSelectedAudio(); break;
        case sliceAudioOnGrid:      playlist.sliceSelectedAudio (false); break;
        case sliceAudioAtHits:      playlist.sliceSelectedAudio (true); break;
        case sliceAudioToSampler:   playlist.sliceSelectedAudioToSampler(); break;
        case pitchAudioUp:          playlist.transposeSelectedAudio (1.0f); break;
        case pitchAudioDown:        playlist.transposeSelectedAudio (-1.0f); break;
        case gainAudioUp:           playlist.changeGainOfSelectedAudio (1.0f); break;
        case gainAudioDown:         playlist.changeGainOfSelectedAudio (-1.0f); break;
        case nextTake:              playlist.changeTakeOfSelectedAudio (1); break;
        case previousTake:          playlist.changeTakeOfSelectedAudio (-1); break;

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

        case selectAllNotes:        if (ed != nullptr) ed->selectAll(); break;
        case cutNotes:              if (ed != nullptr) ed->cutSelected(); break;
        case copyNotes:             if (ed != nullptr) ed->copySelected(); break;
        case pasteNotes:            if (ed != nullptr) ed->paste(); break;
        case duplicateNotes:        if (ed != nullptr) ed->duplicate(); break;
        case quantizeNotes:         if (ed != nullptr) ed->quantize(); break;
        case deleteNotes:           if (ed != nullptr) ed->deleteSelected(); break;

        case togglePlaylist:        togglePane (playlist); break;
        case toggleChannelRack:     togglePane (channels); break;
        case togglePianoRoll:       togglePane (pianoRoll); break;
        case toggleMixer:           togglePane (mixer); break;
        case detachPlaylist:        toggleDetached (playlist); break;
        case detachChannelRack:     toggleDetached (channels); break;
        case detachPianoRoll:       toggleDetached (pianoRoll); break;
        case detachMixer:           toggleDetached (mixer); break;
        case togglePianoRollFullScreen:   switchFullScreen (pianoRoll); break;
        case togglePlaylistFullScreen:    switchFullScreen (playlist); break;
        case toggleChannelRackFullScreen: switchFullScreen (channels); break;
        case toggleMixerFullScreen:       switchFullScreen (mixer); break;
        case pianoRollDraw:
        case pianoRollPaint:
        case pianoRollErase:
        case pianoRollSelect:
        case pianoRollSlice:        pianoRoll.setTool ((ui::PianoRoll::Tool) (info.commandID - pianoRollDraw)); break;
        case pianoRollChord:        pianoRoll.setTool (ui::PianoRoll::Tool::chord); break;
        case toggleAutoFreeze:
        {
            const bool on = ! session.engine().getSettings().getBoolValue ("tune.autoFreeze", true);
            session.engine().getSettings().setValue ("tune.autoFreeze", on);

            if (autoFreeze != nullptr)
                autoFreeze->setEnabled (on);

            flash (on ? "Auto-freeze on: heavy channels you leave alone are frozen while Tune is idle."
                      : "Auto-freeze off.");
            break;
        }
        case commands::showKeyMenu: showKeyMenu(); break;
        case toggleScaleLock:
        {
            auto& project = session.project();
            project.beginUndoStep();
            project.setScaleLocked (! project.isScaleLocked());
            flash (project.isScaleLocked() ? "Key lock on: notes stay in " + project.getKey() + ", and samples are pitched into it."
                                     : juce::String ("Key lock off."));
            break;
        }
        case toggleGhostNotes:      pianoRoll.setGhostNotesShown (! pianoRoll.areGhostNotesShown()); break;
        case toggleKeyLabels:       pianoRoll.setKeyLabelsShown (! pianoRoll.areKeyLabelsShown()); break;
        case zoomIn:                if (ed != nullptr) ed->zoom (1.25); break;
        case zoomOut:               if (ed != nullptr) ed->zoom (0.8); break;

        case toggleBrowser:         setBrowserShown (! browserShown); break;
        case toggleInspector:       setInspectorShown (! inspectorShown); break;
        case findPlugin:
            if (! browserShown)
                setBrowserShown (true);
            browser.focusPluginSearch();
            break;
        case findSample:
            if (! browserShown)
                setBrowserShown (true);
            browser.focusSampleSearch();
            break;
        case addSampleFolder:
            if (! browserShown)
                setBrowserShown (true);
            browser.addSampleFolder();
            break;
        case commands::toggleAppearance:      toggleAppearance(); break;

        case commands::showAudioSettings:     showAudioSettings(); break;
        case commands::showAbout:             showAbout(); break;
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
    return { "File", "Edit", "Transport", "Channel", "Pattern", "Audio", "Mixer", "View", "Options" };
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

            if (auto fromTemplate = createTemplateMenu(); fromTemplate.getNumItems() > 0)
                m.addSubMenu ("New From Template", fromTemplate);

            m.addCommandItem (&commandManager, openProject);

            juce::PopupMenu recent;
            session.getRecentFiles().createPopupMenuItems (recent, recentFilesBaseID, true, true);
            m.addSubMenu ("Open Recent", recent, recent.getNumItems() > 0);

            m.addSeparator();
            m.addCommandItem (&commandManager, saveProject);
            m.addCommandItem (&commandManager, saveProjectAs);
            m.addCommandItem (&commandManager, commands::showVersions);
            m.addCommandItem (&commandManager, commands::saveAsTemplate);
            m.addSeparator();
            m.addCommandItem (&commandManager, exportAudio);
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
            m.addCommandItem (&commandManager, toggleRecord);
            m.addCommandItem (&commandManager, cycleCountIn);
            m.addCommandItem (&commandManager, toggleRecordMode);
            m.addCommandItem (&commandManager, toggleQuantizeOnRecord);
            m.addSeparator();
            m.addCommandItem (&commandManager, toggleSongMode);
            m.addCommandItem (&commandManager, toggleLoop);
            m.addCommandItem (&commandManager, toggleMetronome);
            break;
        case 3:
            m.addCommandItem (&commandManager, commands::addInstrument);
            m.addCommandItem (&commandManager, commands::showInstrumentWindow);
            m.addSeparator();
            m.addCommandItem (&commandManager, cloneChannel);
            m.addCommandItem (&commandManager, renameChannel);
            m.addCommandItem (&commandManager, toggleMute);
            m.addCommandItem (&commandManager, toggleSolo);
            m.addSeparator();
            m.addCommandItem (&commandManager, commands::freezeChannel);
            m.addCommandItem (&commandManager, commands::bounceChannel);
            m.addCommandItem (&commandManager, toggleAutoFreeze);
            m.addSeparator();
            m.addCommandItem (&commandManager, fillEach2Steps);
            m.addCommandItem (&commandManager, fillEach4Steps);
            m.addCommandItem (&commandManager, fillEach8Steps);
            m.addCommandItem (&commandManager, clearSteps);
            m.addSeparator();
            m.addCommandItem (&commandManager, selectPreviousChannel);
            m.addCommandItem (&commandManager, selectNextChannel);
            m.addCommandItem (&commandManager, moveChannelUp);
            m.addCommandItem (&commandManager, moveChannelDown);
            m.addSeparator();
            m.addCommandItem (&commandManager, groupSelectedChannels);
            m.addCommandItem (&commandManager, showNextChannelGroup);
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
            m.addCommandItem (&commandManager, commands::showKeyMenu);
            m.addCommandItem (&commandManager, toggleScaleLock);
            m.addSeparator();
            m.addCommandItem (&commandManager, deletePattern);
            break;
        case 5:
            m.addCommandItem (&commandManager, toggleRecord);
            m.addCommandItem (&commandManager, togglePunch);
            m.addCommandItem (&commandManager, toggleInputMonitoring);
            m.addSeparator();
            m.addCommandItem (&commandManager, addAudioTrack);
            m.addCommandItem (&commandManager, importAudio);
            m.addSeparator();
            m.addCommandItem (&commandManager, reverseAudio);
            m.addCommandItem (&commandManager, followTempo);
            m.addCommandItem (&commandManager, pitchAudioUp);
            m.addCommandItem (&commandManager, pitchAudioDown);
            m.addCommandItem (&commandManager, gainAudioUp);
            m.addCommandItem (&commandManager, gainAudioDown);
            m.addSeparator();
            m.addCommandItem (&commandManager, previousTake);
            m.addCommandItem (&commandManager, nextTake);
            m.addSeparator();
            m.addCommandItem (&commandManager, sliceAudioOnGrid);
            m.addCommandItem (&commandManager, sliceAudioAtHits);
            m.addCommandItem (&commandManager, sliceAudioToSampler);
            break;
        case 6:
            m.addCommandItem (&commandManager, toggleMixer);
            m.addSeparator();
            m.addCommandItem (&commandManager, commands::addInsert);
            m.addCommandItem (&commandManager, routeToNewInsert);
            m.addCommandItem (&commandManager, routeSelectedChannels);
            m.addCommandItem (&commandManager, routeEachChannel);
            m.addSeparator();
            m.addCommandItem (&commandManager, commands::saveEffectChain);
            m.addSeparator();
            m.addCommandItem (&commandManager, deleteInsert);
            break;
        case 7:
        {
            m.addCommandItem (&commandManager, togglePlaylist);
            m.addCommandItem (&commandManager, toggleChannelRack);
            m.addCommandItem (&commandManager, togglePianoRoll);
            m.addCommandItem (&commandManager, toggleMixer);
            m.addSeparator();
            m.addCommandItem (&commandManager, detachPlaylist);
            m.addCommandItem (&commandManager, detachChannelRack);
            m.addCommandItem (&commandManager, detachPianoRoll);
            m.addCommandItem (&commandManager, detachMixer);
            m.addSeparator();
            m.addCommandItem (&commandManager, togglePlaylistFullScreen);
            m.addCommandItem (&commandManager, toggleChannelRackFullScreen);
            m.addCommandItem (&commandManager, togglePianoRollFullScreen);
            m.addCommandItem (&commandManager, toggleMixerFullScreen);
            m.addSeparator();
            {
                juce::PopupMenu tools;
                for (auto t : { pianoRollDraw, pianoRollPaint, pianoRollErase, pianoRollSelect, pianoRollSlice, pianoRollChord })
                    tools.addCommandItem (&commandManager, t);
                tools.addSeparator();
                tools.addCommandItem (&commandManager, toggleGhostNotes);
                tools.addCommandItem (&commandManager, toggleKeyLabels);
                m.addSubMenu ("Piano Roll", tools);
            }
            m.addSeparator();
            m.addCommandItem (&commandManager, zoomIn);
            m.addCommandItem (&commandManager, zoomOut);
            m.addSeparator();
            m.addCommandItem (&commandManager, toggleBrowser);
            m.addCommandItem (&commandManager, toggleInspector);
            m.addCommandItem (&commandManager, findPlugin);
            m.addCommandItem (&commandManager, findSample);
            m.addCommandItem (&commandManager, commands::showCommandPalette);
            m.addCommandItem (&commandManager, addSampleFolder);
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
        case 8:
            m.addCommandItem (&commandManager, commands::showAudioSettings);
            m.addCommandItem (&commandManager, commands::showPluginManager);
            m.addCommandItem (&commandManager, scanForPlugins);
            m.addSeparator();
            m.addCommandItem (&commandManager, toggleTypingKeyboard);
            m.addCommandItem (&commandManager, octaveDown);
            m.addCommandItem (&commandManager, octaveUp);
           #if ! JUCE_MAC
            m.addSeparator();
            m.addCommandItem (&commandManager, commands::showAbout); // in the app menu on the Mac
           #endif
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
