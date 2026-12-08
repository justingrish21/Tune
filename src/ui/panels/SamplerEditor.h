#pragma once

#include "engine/SamplerPlugin.h"
#include "ui/controls/Knob.h"

namespace tune::ui
{
/**
    The window of Tune's sampler: the waveform (drag the start and end markers; drop an
    audio file on it, or click Load, to change the sample), Reverse, and knobs for the
    sample (root key, pitch, fine, volume), the envelope (ADSR) and the low-pass filter.
*/
class SamplerEditor  : public te::Plugin::EditorComponent,
                       public juce::FileDragAndDropTarget,
                       public juce::DragAndDropTarget,
                       private juce::Timer
{
public:
    /// loadFile changes the sample (through the project, so the channel is renamed too).
    SamplerEditor (SamplerPlugin&, std::function<void (const juce::File&)> loadFile);
    ~SamplerEditor() override;

    bool allowWindowResizing() override                         { return false; }
    juce::ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    struct LabelledKnob
    {
        Knob knob;
        juce::String label;
        te::AutomatableParameter::Ptr param;
    };

    SamplerPlugin& sampler;
    std::function<void (const juce::File&)> loadFile;
    std::vector<std::unique_ptr<LabelledKnob>> knobs;
    juce::TextButton loadButton { "Load..." }, reverseButton { "Reverse" };
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> waveArea, sampleGroup, envelopeGroup, filterGroup;
    const SamplerPlugin::Sample* drawnSample = nullptr;
    std::vector<std::pair<float, float>> peaks;   // min/max per waveform column
    enum class Marker { none, start, end } dragging = Marker::none, hovering = Marker::none;
    bool dropHighlight = false;

    LabelledKnob& addKnob (te::AutomatableParameter::Ptr, const juce::String& label, bool bipolar = false);
    void layoutGroup (juce::Rectangle<int> area, int firstKnob, int count);
    void updatePeaks();
    float markerX (float fraction) const;
    Marker markerAt (juce::Point<float>) const;
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerEditor)
};

} // namespace tune::ui
