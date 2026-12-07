#pragma once

#include "engine/TuneEngine.h"
#include "ui/controls/IconButton.h"

namespace tune::ui
{
/**
    Audio & MIDI Settings: output device, sample rate and buffer size (JUCE's device
    selector), the resulting latency, and which MIDI inputs play the selected channel.
    Audio inputs appear with recording in phase 6.
*/
class AudioSettings  : public juce::Component,
                       private juce::ChangeListener,
                       private juce::Timer
{
public:
    explicit AudioSettings (TuneEngine&);
    ~AudioSettings() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    TuneEngine& engine;
    juce::AudioDeviceSelectorComponent selector;
    juce::Label latencyLabel;
    juce::OwnedArray<juce::ToggleButton> midiToggles;
    juce::StringArray midiIDs;
    juce::Label midiHeader, midiNote, audioHeader;
    juce::Viewport viewport;
    juce::Component content;

    void rebuildMidiList();
    void updateLatency();
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void layoutContent();
};

} // namespace tune::ui
