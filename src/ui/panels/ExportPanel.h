#pragma once

#include "app/Session.h"

namespace tune::ui
{
/**
    Export WAV: the song or the current pattern, at a chosen sample rate and bit depth.
    Export asks where to save, then renders in the background with a progress bar;
    closing the window cancels a render in progress.
*/
class ExportPanel  : public juce::Component,
                     private Session::Listener,
                     private juce::Timer
{
public:
    explicit ExportPanel (Session&);
    ~ExportPanel() override;

    /// Starts exporting straight away (asks for the file first).
    void startExport();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    Session& session;

    juce::ComboBox rangeBox, rateBox, depthBox;
    juce::TextButton exportButton { "Export..." }, revealButton { "Show in Folder" };
    double progress = 0.0;
    juce::ProgressBar progressBar { progress };
    juce::String status;
    juce::File lastFile;
    int generation = 0;  // which render the callbacks belong to
    std::shared_ptr<te::EditRenderer::Handle> render;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> titleArea, rangeLabel, rateLabel, depthLabel, statusArea;

    void refreshRanges();
    void exportTo (const juce::File&);
    void finished (const juce::String& error);
    void setStatus (const juce::String&);

    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override       { refreshRanges(); }
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE (ExportPanel)
};

} // namespace tune::ui
