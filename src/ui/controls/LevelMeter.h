#pragma once

#include "engine/TracktionIncludes.h"

namespace tune::ui
{
/**
    Stereo peak meter fed by a Tracktion LevelMeasurer. The audio thread writes levels into
    the measurer's client; this component polls it once per display refresh (only while it is
    on screen), so nothing here touches the audio thread. Instant attack, 24 dB/s release,
    1.5 s peak hold.
*/
class LevelMeter  : public juce::Component
{
public:
    /// singleBar: one thin bar showing the louder side (the channel rack rows).
    explicit LevelMeter (bool vertical = false, bool singleBar = false);
    ~LevelMeter() override;

    /// keepAlive holds the plugin that owns the measurer so it can't disappear underneath us.
    void setSource (te::LevelMeasurer*, te::Plugin::Ptr keepAlive = {});

    /// Gain applied after the measuring point, in dB, polled each frame: shows the level after
    /// it. (The master meter sits before Tracktion's master fader.)
    std::function<float()> postGainDb;

    void paint (juce::Graphics&) override;

private:
    const bool vertical, singleBar;
    te::LevelMeasurer* measurer = nullptr;
    te::Plugin::Ptr owner;
    te::LevelMeasurer::Client client;

    std::array<float, 2> levelDb { -100.0f, -100.0f }, peakDb { -100.0f, -100.0f };
    std::array<double, 2> peakTime {};
    double lastTick = 0.0;

    void tick();

    // Every meter and the playhead update in the same display frame, so their repaints coalesce.
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
    void drawBar (juce::Graphics&, juce::Rectangle<float>, float db, float peak);
};

} // namespace tune::ui
