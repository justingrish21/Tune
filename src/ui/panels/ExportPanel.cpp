#include "ExportPanel.h"
#include "engine/Music.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
namespace
{
    enum RangeId { rangeSong = 1, rangePattern };
    constexpr int labelWidth = 96;
    constexpr int noKey = 1;

    int keyId (music::Key k)                { return 2 + k.tonic * 2 + (k.minor ? 1 : 0); }
    music::Key keyForId (int id)            { return { (id - 2) / 2, (id - 2) % 2 == 1 }; }
}

ExportPanel::ExportPanel (Session& s) : session (s)
{
    auto& settings = session.engine().getSettings();

    for (auto [rate, name] : { std::pair<int, const char*> { 44100, "44.1 kHz" }, { 48000, "48 kHz" },
                               { 88200, "88.2 kHz" }, { 96000, "96 kHz" } })
        rateBox.addItem (name, rate);

    rateBox.setSelectedId (settings.getIntValue ("tune.export.sampleRate", 48000), juce::dontSendNotification);
    if (rateBox.getSelectedId() == 0)
        rateBox.setSelectedId (48000, juce::dontSendNotification);

    depthBox.addItem ("16-bit", 16);
    depthBox.addItem ("24-bit", 24);
    depthBox.addItem ("32-bit float", 32);
    depthBox.setSelectedId (settings.getIntValue ("tune.export.bitDepth", 24), juce::dontSendNotification);
    if (depthBox.getSelectedId() == 0)
        depthBox.setSelectedId (24, juce::dontSendNotification);

    for (auto kbps : { 320, 256, 192, 128 })
        bitrateBox.addItem (juce::String (kbps) + " kbps", kbps);

    bitrateBox.setSelectedId (settings.getIntValue ("tune.export.mp3Kbps", 320), juce::dontSendNotification);
    if (bitrateBox.getSelectedId() == 0)
        bitrateBox.setSelectedId (320, juce::dontSendNotification);

    keyBox.addItem ("None", noKey);
    for (int tonic = 0; tonic < 12; ++tonic)
        for (bool minor : { false, true })
            keyBox.addItem (music::keyName ({ tonic, minor }) + (minor ? " (minor)" : " (major)"), keyId ({ tonic, minor }));

    wavToggle.setToggleState (settings.getBoolValue ("tune.export.wav", true), juce::dontSendNotification);
    mp3Toggle.setToggleState (settings.getBoolValue ("tune.export.mp3", false), juce::dontSendNotification);
    stemsToggle.setToggleState (settings.getBoolValue ("tune.export.stems", false), juce::dontSendNotification);

    auto remember = [this]
    {
        auto& st = session.engine().getSettings();
        st.setValue ("tune.export.sampleRate", rateBox.getSelectedId());
        st.setValue ("tune.export.bitDepth", depthBox.getSelectedId());
        st.setValue ("tune.export.mp3Kbps", bitrateBox.getSelectedId());
        st.setValue ("tune.export.wav", wavToggle.getToggleState());
        st.setValue ("tune.export.mp3", mp3Toggle.getToggleState());
        st.setValue ("tune.export.stems", stemsToggle.getToggleState());
        refresh();
    };

    for (auto* box : { &rateBox, &depthBox, &bitrateBox, &keyBox, &rangeBox })
        box->onChange = remember;

    for (auto* toggle : { &wavToggle, &mp3Toggle, &stemsToggle })
        toggle->onClick = remember;

    folderButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Export Folder", folder);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (const auto f = fc.getResult(); f.isDirectory())
                                  {
                                      folder = f;
                                      session.engine().getSettings().setValue ("tune.export.folder", f.getFullPathName());
                                      refresh();
                                  }
                              });
    };

    exportButton.getProperties().set ("primary", true);
    exportButton.onClick = [this]
    {
        if (pack != nullptr)
        {
            pack.reset(); // cancels
            finished ("Cancelled.");
        }
        else
        {
            startExport();
        }
    };

    revealButton.onClick = [this] { lastFile.revealToUser(); };

    for (auto* c : std::initializer_list<juce::Component*> { &rangeBox, &keyBox, &wavToggle, &mp3Toggle, &bitrateBox, &stemsToggle,
                                                            &rateBox, &depthBox, &folderButton, &exportButton, &revealButton })
        addAndMakeVisible (c);
    revealButton.setVisible (false); // until something has been exported

    addChildComponent (progressBar);
    session.addListener (this);

    folder = juce::File (settings.getValue ("tune.export.folder"));
    refresh();

    // The key: the project's, else the one its notes suggest.
    auto& p = session.project();
    const auto key = music::parseKey (p.getKey().isNotEmpty() ? p.getKey() : p.detectKey());
    keyBox.setSelectedId (key.has_value() ? keyId (*key) : noKey, juce::dontSendNotification);

    setSize (480, 470);
}

ExportPanel::~ExportPanel()
{
    session.removeListener (this);
    pack.reset();
}

void ExportPanel::refresh()
{
    auto& p = session.project();
    const auto selected = rangeBox.getSelectedId();
    rangeBox.clear (juce::dontSendNotification);
    rangeBox.addItem ("Song", rangeSong);
    rangeBox.addItem ("Current pattern (" + p.getPatternName (p.getCurrentPattern()) + ")", rangePattern);
    rangeBox.setSelectedId (selected != 0 ? selected
                                          : (p.getPlacements().isEmpty() ? rangePattern : rangeSong),
                            juce::dontSendNotification);

    if (! folder.isDirectory())
        folder = p.getFile() != juce::File() ? p.getFile().getParentDirectory()
                                             : juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    bitrateBox.setEnabled (pack == nullptr && mp3Toggle.getToggleState());
    depthBox.setEnabled (pack == nullptr && (wavToggle.getToggleState() || stemsToggle.getToggleState()));
    repaint();
}

juce::String ExportPanel::chosenKey() const
{
    const auto id = keyBox.getSelectedId();
    return id > noKey ? music::keyName (keyForId (id)) : juce::String();
}

ExportPack::Options ExportPanel::currentOptions() const
{
    ExportPack::Options o;
    o.folder = folder;
    o.wholeSong = rangeBox.getSelectedId() != rangePattern;
    o.sampleRate = rateBox.getSelectedId();
    o.bitDepth = depthBox.getSelectedId();
    o.wav = wavToggle.getToggleState();
    o.mp3 = mp3Toggle.getToggleState();
    o.stems = stemsToggle.getToggleState();
    o.mp3Kbps = bitrateBox.getSelectedId();
    return o;
}

void ExportPanel::startExport()
{
    if (pack != nullptr)
        return;

    refresh();
    auto& p = session.project();

    // The key named in the files is the project's.
    if (chosenKey() != p.getKey())
    {
        p.beginUndoStep();
        p.setKey (chosenKey());
    }

    auto candidate = std::make_unique<ExportPack> (p, currentOptions());
    int existing = 0;

    for (auto& f : candidate->getTargets())
        existing += f.exists() ? 1 : 0;

    if (existing == 0)
    {
        exportNow();
        return;
    }

    juce::Component::SafePointer<ExportPanel> safeThis (this);
    const auto options = juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::NoIcon)
                             .withTitle ("Replace " + juce::String (existing) + (existing == 1 ? " file?" : " files?"))
                             .withMessage ("Some of the files this export writes are already in "
                                           + folder.getFullPathName() + ".")
                             .withButton ("Replace", 1)
                             .withButton ("Cancel", 0)
                             .withAssociatedComponent (this);
    juce::AlertWindow::showAsync (options, [safeThis] (int result)
    {
        if (safeThis != nullptr && result == 1)
            safeThis->exportNow();
    });
}

void ExportPanel::exportNow()
{
    juce::String error;
    pack = std::make_unique<ExportPack> (session.project(), currentOptions());
    const auto targets = pack->getTargets();
    lastFile = targets.isEmpty() ? juce::File() : targets.getFirst();

    juce::Component::SafePointer<ExportPanel> safeThis (this);
    pack->onFinished = [safeThis] (const juce::String& e)
    {
        if (safeThis != nullptr)
            juce::MessageManager::callAsync ([safeThis, e] { if (safeThis != nullptr) safeThis->finished (e); });
    };

    if (! pack->start (error))
    {
        pack.reset();
        setStatus (error);
        return;
    }

    if (pack == nullptr)
        return;

    progress = 0.0;
    setBusy (true);
    setStatus (pack->getStatus());
    startTimerHz (15);
}

void ExportPanel::setBusy (bool busy)
{
    progressBar.setVisible (busy);
    revealButton.setVisible (false);
    exportButton.setButtonText (busy ? "Cancel" : "Export");
    exportButton.getProperties().set ("primary", ! busy);

    for (auto* c : std::initializer_list<juce::Component*> { &rangeBox, &keyBox, &rateBox, &depthBox, &bitrateBox,
                                                            &wavToggle, &mp3Toggle, &stemsToggle, &folderButton })
        c->setEnabled (! busy);

    refresh();
}

void ExportPanel::finished (const juce::String& error)
{
    stopTimer();
    const auto count = pack != nullptr ? pack->getFiles().size() : 0;
    pack.reset();
    setBusy (false);

    if (error.isEmpty())
    {
        setStatus ("Exported " + (count == 1 ? lastFile.getFileName() : juce::String (count) + " files") + ".");
        revealButton.setVisible (lastFile != juce::File());
    }
    else
    {
        setStatus (error == "Cancelled." ? error : "Export failed: " + error);
    }

    resized();
    repaint();
}

void ExportPanel::setStatus (const juce::String& s)
{
    status = s;
    repaint (statusArea);
}

void ExportPanel::sessionProjectAboutToChange()
{
    if (pack != nullptr)
    {
        pack.reset();
        finished ("Cancelled.");
    }
}

void ExportPanel::timerCallback()
{
    if (pack != nullptr)
    {
        progress = pack->getProgress();

        if (const auto s = pack->getStatus(); s.isNotEmpty() && s != status)
            setStatus (s);
    }
}

void ExportPanel::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.panel);

    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    g.drawText ("Export", titleArea, juce::Justification::centredLeft, false);

    g.setColour (c.textSecondary);
    g.setFont (fonts::regular (fonts::body));
    g.drawText ("Range", rangeLabel, juce::Justification::centredLeft, false);
    g.drawText ("Key", keyLabel, juce::Justification::centredLeft, false);
    g.drawText ("Formats", formatLabel, juce::Justification::centredLeft, false);
    g.drawText ("Sample rate", rateLabel, juce::Justification::centredLeft, false);
    g.drawText ("Bit depth", depthLabel, juce::Justification::centredLeft, false);
    g.drawText ("Folder", folderLabel, juce::Justification::centredLeft, false);

    g.setColour (c.textPrimary);
    g.drawFittedText (folder.getFullPathName(), folderArea, juce::Justification::centredLeft, 1, 0.8f);

    // What the files will be called.
    auto& p = session.project();
    auto name = p.getName() + " - " + music::formatBpm (p.getBpm()) + " BPM";
    if (const auto key = chosenKey(); key.isNotEmpty())
        name << " - " << key;
    if (rangeBox.getSelectedId() == rangePattern)
        name << " - " << p.getPatternName (p.getCurrentPattern());

    g.setColour (c.textSecondary);
    g.setFont (fonts::mono (fonts::body));
    g.drawFittedText (juce::File::createLegalFileName (name) + (wavToggle.getToggleState() ? ".wav" : mp3Toggle.getToggleState() ? ".mp3" : ""),
                      nameArea, juce::Justification::centredLeft, 1, 0.8f);

    g.setFont (fonts::regular (fonts::body));
    g.setColour (status.startsWith ("Export failed") ? c.danger : c.textSecondary);
    g.drawFittedText (status, statusArea, juce::Justification::centredLeft, 2);
}

void ExportPanel::resized()
{
    auto r = getLocalBounds().reduced (metrics::xl, metrics::l);
    titleArea = r.removeFromTop (28);
    r.removeFromTop (metrics::m);

    auto line = [&] (juce::Rectangle<int>& label)
    {
        auto l = r.removeFromTop (metrics::controlHeight);
        label = l.removeFromLeft (labelWidth);
        r.removeFromTop (metrics::s);
        return l;
    };

    rangeBox.setBounds (line (rangeLabel));
    keyBox.setBounds (line (keyLabel).removeFromLeft (160));

    auto formats = line (formatLabel);
    wavToggle.setBounds (formats.removeFromLeft (70));
    mp3Toggle.setBounds (formats.removeFromLeft (70));
    bitrateBox.setBounds (formats.removeFromLeft (110));

    juce::Rectangle<int> unused;
    auto stemsLine = line (unused);
    stemsToggle.setBounds (stemsLine);

    rateBox.setBounds (line (rateLabel).removeFromLeft (160));
    depthBox.setBounds (line (depthLabel).removeFromLeft (160));

    auto folderLine = line (folderLabel);
    folderButton.setBounds (folderLine.removeFromRight (100));
    folderLine.removeFromRight (metrics::s);
    folderArea = folderLine;

    nameArea = r.removeFromTop (20);

    auto buttons = r.removeFromBottom (metrics::controlHeight);
    exportButton.setBounds (buttons.removeFromRight (110));
    buttons.removeFromRight (metrics::s);
    revealButton.setBounds (buttons.removeFromRight (130));

    r.removeFromBottom (metrics::m);
    progressBar.setBounds (r.removeFromBottom (8));
    r.removeFromBottom (metrics::xs);
    statusArea = r.removeFromBottom (36);
}

} // namespace tune::ui
