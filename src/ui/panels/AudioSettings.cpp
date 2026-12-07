#include "AudioSettings.h"
#include "ui/design/Theme.h"
#include "ui/design/Fonts.h"

namespace tune::ui
{
static void styleHeader (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setFont (fonts::semibold (fonts::title));
    l.setColour (juce::Label::textColourId, colours().textPrimary);
}

AudioSettings::AudioSettings (TuneEngine& e)
    : engine (e),
      selector (e.get().getDeviceManager().deviceManager,
                0, 0,       // audio inputs: none until recording (phase 6)
                1, 2,       // a stereo output pair
                false, false, false, false)
{
    styleHeader (audioHeader, "Audio Output");
    styleHeader (midiHeader, "MIDI Inputs");

    midiNote.setText ("Enabled inputs play the selected channel. The computer keyboard always does.",
                      juce::dontSendNotification);
    midiNote.setFont (fonts::regular (fonts::body));
    midiNote.setColour (juce::Label::textColourId, colours().textSecondary);

    latencyLabel.setFont (fonts::regular (fonts::body));
    latencyLabel.setJustificationType (juce::Justification::topLeft);
    latencyLabel.setBorderSize ({});
    latencyLabel.setColour (juce::Label::textColourId, colours().textSecondary);

    for (auto* c : { (juce::Component*) &audioHeader, (juce::Component*) &selector, (juce::Component*) &latencyLabel,
                     (juce::Component*) &midiHeader, (juce::Component*) &midiNote })
        content.addAndMakeVisible (c);

    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    engine.get().getDeviceManager().deviceManager.addChangeListener (this);
    engine.get().getDeviceManager().addChangeListener (this);

    rebuildMidiList();
    updateLatency();
    startTimer (2000); // MIDI devices can be plugged in while the window is open
}

AudioSettings::~AudioSettings()
{
    engine.get().getDeviceManager().removeChangeListener (this);
    engine.get().getDeviceManager().deviceManager.removeChangeListener (this);
}

void AudioSettings::changeListenerCallback (juce::ChangeBroadcaster*)
{
    updateLatency();
    rebuildMidiList();
}

void AudioSettings::timerCallback()
{
    engine.get().getDeviceManager().rescanMidiDeviceList();
}

void AudioSettings::updateLatency()
{
    auto& dm = engine.get().getDeviceManager().deviceManager;
    auto* device = dm.getCurrentAudioDevice();

    if (device == nullptr)
    {
        latencyLabel.setText ("No audio device is open. Choose an output above.", juce::dontSendNotification);
        return;
    }

    const auto rate = device->getCurrentSampleRate();
    const auto block = device->getCurrentBufferSizeSamples();
    const auto toMs = [rate] (int samples) { return rate > 0.0 ? 1000.0 * samples / rate : 0.0; };
    const auto dot = juce::String::fromUTF8 ("  \xc2\xb7  ");

    // The drivers' own figures: JUCE's device latencies already include the buffer, plus
    // the hardware, safety-offset and converter latency the driver reports.
    const auto output = device->getOutputLatencyInSamples();
    const bool hasInput = device->getActiveInputChannels().countNumberOfSetBits() > 0;
    const auto input = hasInput ? device->getInputLatencyInSamples() : 0;

    auto latency = "Output latency " + juce::String (toMs (output), 1) + " ms" + dot;
    latency += hasInput ? "round trip " + juce::String (toMs (input + output), 1) + " ms"
                        : juce::String ("round trip appears once an audio input is open (with recording)");

    latencyLabel.setText (device->getName() + dot
                            + juce::String (rate / 1000.0, rate == std::floor (rate / 1000.0) * 1000.0 ? 0 : 1) + " kHz" + dot
                            + juce::String (block) + " samples (" + juce::String (toMs (block), 2) + " ms)\n"
                            + latency,
                          juce::dontSendNotification);
}

void AudioSettings::rebuildMidiList()
{
    juce::StringArray ids;
    std::vector<std::shared_ptr<te::MidiInputDevice>> physical;

    for (auto& in : engine.get().getDeviceManager().getMidiInDevices())
        if (in->getDeviceType() == te::InputDevice::physicalMidiDevice)
        {
            physical.push_back (in);
            ids.add (in->getDeviceID());
        }

    if (ids == midiIDs && midiToggles.size() == (int) physical.size())
    {
        for (size_t i = 0; i < physical.size(); ++i)
            midiToggles[(int) i]->setToggleState (physical[i]->isEnabled(), juce::dontSendNotification);
        return;
    }

    midiIDs = ids;
    midiToggles.clear();

    for (auto& in : physical)
    {
        auto* t = midiToggles.add (new juce::ToggleButton (in->getName()));
        t->setToggleState (in->isEnabled(), juce::dontSendNotification);
        auto id = in->getDeviceID();
        t->onClick = [this, t, id]
        {
            if (auto device = engine.get().getDeviceManager().findMidiInputDeviceForID (id))
            {
                device->setEnabled (t->getToggleState());
                engine.get().getDeviceManager().dispatchPendingUpdates();
            }
        };
        content.addAndMakeVisible (t);
    }

    if (physical.empty())
        midiNote.setText ("No MIDI keyboards are connected. Plug one in and it appears here. "
                          "The computer keyboard plays the selected channel meanwhile.",
                          juce::dontSendNotification);
    else
        midiNote.setText ("Enabled inputs play the selected channel. The computer keyboard always does.",
                          juce::dontSendNotification);

    layoutContent();
}

void AudioSettings::paint (juce::Graphics& g)
{
    g.fillAll (colours().window);
}

void AudioSettings::layoutContent()
{
    const int w = juce::jmax (300, viewport.getMaximumVisibleWidth());
    const int pad = metrics::xl;
    int y = pad;

    audioHeader.setBounds (pad, y, w - 2 * pad, 24);              y += 32;
    const int selectorHeight = 240;
    selector.setBounds (0, y, w - pad, selectorHeight);            y += selectorHeight + metrics::s;
    latencyLabel.setBounds (pad, y, w - 2 * pad, 40);              y += 40 + metrics::xl;

    midiHeader.setBounds (pad, y, w - 2 * pad, 24);                y += 28;
    midiNote.setBounds (pad, y, w - 2 * pad, 36);                  y += 40;

    for (auto* t : midiToggles)
    {
        t->setBounds (pad, y, w - 2 * pad, 26);
        y += 28;
    }

    content.setSize (w, y + pad);
}

void AudioSettings::resized()
{
    viewport.setBounds (getLocalBounds());
    layoutContent();
}

} // namespace tune::ui
