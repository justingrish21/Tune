#pragma once

#include "app/Session.h"
#include "engine/ExportPack.h"

namespace tune::ui
{
/**
    Export: the song or the current pattern as WAV, MP3 and stems (a WAV per insert) in one
    go, into a folder that is remembered, with the project name, tempo and key in the file
    names. The key is the project's (setting it here sets it for the project); with none set,
    the one the notes suggest is offered. Every choice is remembered. Renders in the
    background with a progress bar; closing the window cancels.
*/
class ExportPanel  : public juce::Component,
                     private Session::Listener,
                     private juce::Timer
{
public:
    explicit ExportPanel (Session&);
    ~ExportPanel() override;

    /// Starts exporting straight away (into the remembered folder).
    void startExport();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    Session& session;

    juce::ComboBox rangeBox, keyBox, rateBox, depthBox, bitrateBox;
    juce::ToggleButton wavToggle { "WAV" }, mp3Toggle { "MP3" }, stemsToggle { "Stems (a WAV per insert)" };
    juce::TextButton folderButton { "Choose..." }, exportButton { "Export" }, revealButton { "Show in Folder" };
    double progress = 0.0;
    juce::ProgressBar progressBar { progress };
    juce::String status;
    juce::File folder, lastFile;
    std::unique_ptr<ExportPack> pack;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> titleArea, rangeLabel, keyLabel, formatLabel, rateLabel, depthLabel, folderLabel,
                         folderArea, nameArea, statusArea;

    void refresh();
    juce::String chosenKey() const;
    ExportPack::Options currentOptions() const;
    void exportNow();
    void finished (const juce::String& error);
    void setStatus (const juce::String&);
    void setBusy (bool);

    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override       { refresh(); }
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE (ExportPanel)
};

} // namespace tune::ui
