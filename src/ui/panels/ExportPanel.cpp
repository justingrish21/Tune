#include "ExportPanel.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
namespace
{
    enum RangeId { rangeSong = 1, rangePattern };
    constexpr int labelWidth = 96;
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

    rateBox.onChange = [this] { session.engine().getSettings().setValue ("tune.export.sampleRate", rateBox.getSelectedId()); };
    depthBox.onChange = [this] { session.engine().getSettings().setValue ("tune.export.bitDepth", depthBox.getSelectedId()); };

    refreshRanges();

    exportButton.getProperties().set ("primary", true);
    exportButton.onClick = [this]
    {
        if (render != nullptr)
        {
            render.reset(); // cancels
            finished ("Cancelled.");
        }
        else
        {
            startExport();
        }
    };

    revealButton.onClick = [this] { lastFile.revealToUser(); };

    for (auto* c : std::initializer_list<juce::Component*> { &rangeBox, &rateBox, &depthBox, &exportButton, &revealButton })
        addAndMakeVisible (c);
    revealButton.setVisible (false); // until something has been exported

    addChildComponent (progressBar);
    session.addListener (this);
    setSize (460, 300);
}

ExportPanel::~ExportPanel()
{
    session.removeListener (this);
    render.reset();
}

void ExportPanel::refreshRanges()
{
    auto& p = session.project();
    const auto selected = rangeBox.getSelectedId();
    rangeBox.clear (juce::dontSendNotification);
    rangeBox.addItem ("Song", rangeSong);
    rangeBox.addItem ("Current pattern (" + p.getPatternName (p.getCurrentPattern()) + ")", rangePattern);
    rangeBox.setSelectedId (selected != 0 ? selected
                                          : (p.getPlacements().isEmpty() ? rangePattern : rangeSong),
                            juce::dontSendNotification);
}

void ExportPanel::startExport()
{
    if (render != nullptr)
        return;

    refreshRanges();
    auto& p = session.project();
    auto& settings = session.engine().getSettings();
    auto folder = juce::File (settings.getValue ("tune.export.folder"));

    if (! folder.isDirectory())
        folder = p.getFile() != juce::File() ? p.getFile().getParentDirectory()
                                             : juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    auto name = p.getName();
    if (rangeBox.getSelectedId() == rangePattern)
        name << " - " << p.getPatternName (p.getCurrentPattern());

    chooser = std::make_unique<juce::FileChooser> ("Export WAV", folder.getChildFile (juce::File::createLegalFileName (name) + ".wav"), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                           | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();

                              if (f != juce::File())
                                  exportTo (f.withFileExtension (".wav"));
                          });
}

void ExportPanel::exportTo (const juce::File& file)
{
    auto& p = session.project();
    session.engine().getSettings().setValue ("tune.export.folder", file.getParentDirectory().getFullPathName());

    Project::ExportOptions options;
    options.file = file;
    options.wholeSong = rangeBox.getSelectedId() != rangePattern;
    options.sampleRate = rateBox.getSelectedId();
    options.bitDepth = depthBox.getSelectedId();

    juce::String error;
    juce::Component::SafePointer<ExportPanel> safeThis (this);
    const auto thisRender = ++generation;
    render = p.exportAudio (options, [safeThis, thisRender] (const juce::String& e)
    {
        if (safeThis != nullptr && safeThis->generation == thisRender)
            safeThis->finished (e);
    }, error);

    if (render == nullptr)
    {
        setStatus (error);
        return;
    }

    lastFile = file;
    progress = 0.0;
    progressBar.setVisible (true);
    revealButton.setVisible (false);
    exportButton.setButtonText ("Cancel");
    exportButton.getProperties().set ("primary", false);
    for (auto* b : { &rangeBox, &rateBox, &depthBox })
        b->setEnabled (false);

    setStatus ("Exporting " + file.getFileName() + "...");
    startTimerHz (15);
}

void ExportPanel::finished (const juce::String& error)
{
    ++generation; // anything still to come from this render is ignored
    stopTimer();
    render.reset();
    progressBar.setVisible (false);
    exportButton.setButtonText ("Export...");
    exportButton.getProperties().set ("primary", true);
    for (auto* b : { &rangeBox, &rateBox, &depthBox })
        b->setEnabled (true);

    if (error.isEmpty())
    {
        setStatus ("Exported " + lastFile.getFileName() + ".");
        revealButton.setVisible (true);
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
    if (render != nullptr)
    {
        render.reset();
        finished ("Cancelled.");
    }
}

void ExportPanel::timerCallback()
{
    if (render != nullptr)
        progress = juce::jlimit (0.0, 1.0, (double) render->getProgress());
}

void ExportPanel::paint (juce::Graphics& g)
{
    const auto& c = colours();
    g.fillAll (c.window);

    g.setColour (c.textPrimary);
    g.setFont (fonts::semibold (fonts::title));
    g.drawText ("Export WAV", titleArea, juce::Justification::centredLeft, false);

    g.setColour (c.textSecondary);
    g.setFont (fonts::regular (fonts::body));
    g.drawText ("Range", rangeLabel, juce::Justification::centredLeft, false);
    g.drawText ("Sample rate", rateLabel, juce::Justification::centredLeft, false);
    g.drawText ("Bit depth", depthLabel, juce::Justification::centredLeft, false);

    g.setColour (status.startsWith ("Export failed") ? c.danger : c.textSecondary);
    g.drawFittedText (status, statusArea, juce::Justification::centredLeft, 2);
}

void ExportPanel::resized()
{
    auto r = getLocalBounds().reduced (metrics::xl, metrics::l);
    titleArea = r.removeFromTop (28);
    r.removeFromTop (metrics::m);

    auto row = [&] (juce::ComboBox& box, juce::Rectangle<int>& label)
    {
        auto line = r.removeFromTop (metrics::controlHeight);
        label = line.removeFromLeft (labelWidth);
        box.setBounds (line);
        r.removeFromTop (metrics::s);
    };

    row (rangeBox, rangeLabel);
    row (rateBox, rateLabel);
    row (depthBox, depthLabel);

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
