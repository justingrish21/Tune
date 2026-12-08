#include "LevelMeter.h"
#include "engine/Music.h"
#include "ui/design/Theme.h"

namespace tune::ui
{
static constexpr double peakHoldSeconds = 1.5;

LevelMeter::LevelMeter (bool isVertical, bool isSingleBar) : vertical (isVertical), singleBar (isSingleBar)
{
    setInterceptsMouseClicks (false, false);
    setOpaque (false);
}

LevelMeter::~LevelMeter()
{
    setSource (nullptr);
}

void LevelMeter::setSource (te::LevelMeasurer* m, te::Plugin::Ptr keepAlive)
{
    if (m == measurer)
        return;

    if (measurer != nullptr)
        measurer->removeClient (client);

    measurer = m;
    owner = std::move (keepAlive);
    levelDb = peakDb = { -100.0f, -100.0f };

    if (measurer != nullptr)
    {
        client.reset();
        measurer->addClient (client);
        lastTick = juce::Time::getMillisecondCounterHiRes();
    }

    repaint();
}

void LevelMeter::tick()
{
    if (measurer == nullptr)
        return;

    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto elapsed = (float) ((now - lastTick) * 0.001);
    lastTick = now;
    bool changed = false;

    // Mono sources feed channel 0 only; mirror it.
    std::array<float, 2> readings;
    readings[0] = client.getAndClearAudioLevel (0).dB;
    readings[1] = client.getNumChannelsUsed() > 1 ? client.getAndClearAudioLevel (1).dB : readings[0];

    if (postGainDb != nullptr)
    {
        const auto gain = postGainDb();
        for (auto& r : readings)
            r = gain <= -96.0f ? -100.0f : juce::jmax (-100.0f, r + gain);
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto reading = readings[(size_t) ch];
        const auto newLevel = music::meterFalloff (levelDb[(size_t) ch], reading, elapsed);

        if (std::abs (newLevel - levelDb[(size_t) ch]) > 0.05f)
            changed = true;

        levelDb[(size_t) ch] = newLevel;

        if (newLevel >= peakDb[(size_t) ch])
        {
            peakDb[(size_t) ch] = newLevel;
            peakTime[(size_t) ch] = now;
        }
        else if (now - peakTime[(size_t) ch] > peakHoldSeconds * 1000.0)
        {
            const auto fallen = music::meterFalloff (peakDb[(size_t) ch], newLevel, elapsed, 48.0f);
            changed = changed || std::abs (fallen - peakDb[(size_t) ch]) > 0.05f;
            peakDb[(size_t) ch] = fallen;
        }
    }

    if (changed)
        repaint();
}

void LevelMeter::drawBar (juce::Graphics& g, juce::Rectangle<float> r, float db, float peak)
{
    const auto& c = colours();
    // Daylight: a rounded #E3E3E8 track, green meter.
    const auto radius = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
    g.setColour (c.track);
    g.fillRoundedRectangle (r, radius);

    const auto pos = music::meterPosition (db);
    const auto peakPos = music::meterPosition (peak);
    const auto colourFor = [&c] (float d) { return d > -0.1f ? c.meterHigh : d > -12.0f ? c.meterMid : c.meterLow; };

    if (pos > 0.0f)
    {
        // Green up to -12 dB, yellow to 0 dB, red at the top: the gradient is fixed to the
        // meter's scale, so the colour at a given height always means the same level.
        const auto low = vertical ? r.getBottomLeft() : r.getTopLeft();
        const auto high = vertical ? r.getTopLeft() : r.getTopRight();
        juce::ColourGradient grad (c.meterLow, low, c.meterHigh, high, false);
        grad.addColour (music::meterPosition (-12.0f), c.meterLow);
        grad.addColour (music::meterPosition (-6.0f), c.meterMid);
        grad.addColour (0.98, c.meterMid);
        g.setGradientFill (grad);

        auto lit = vertical ? r.withTop (r.getBottom() - r.getHeight() * pos) : r.withWidth (r.getWidth() * pos);
        g.fillRoundedRectangle (lit, radius);
    }

    if (peakPos > 0.0f)
    {
        g.setColour (colourFor (peak));
        if (vertical)
            g.fillRect (r.getX(), r.getBottom() - r.getHeight() * peakPos, r.getWidth(), 1.5f);
        else
            g.fillRect (r.getX() + r.getWidth() * peakPos - 1.5f, r.getY(), 1.5f, r.getHeight());
    }
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const float gap = 2.0f;

    if (singleBar)
    {
        drawBar (g, r, juce::jmax (levelDb[0], levelDb[1]), juce::jmax (peakDb[0], peakDb[1]));
        return;
    }

    if (vertical)
    {
        const auto w = (r.getWidth() - gap) * 0.5f;
        drawBar (g, r.removeFromLeft (w), levelDb[0], peakDb[0]);
        r.removeFromLeft (gap);
        drawBar (g, r, levelDb[1], peakDb[1]);
    }
    else
    {
        const auto h = (r.getHeight() - gap) * 0.5f;
        drawBar (g, r.removeFromTop (h), levelDb[0], peakDb[0]);
        r.removeFromTop (gap);
        drawBar (g, r, levelDb[1], peakDb[1]);
    }
}

} // namespace tune::ui
