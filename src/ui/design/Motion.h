#pragma once

#include "Theme.h"

namespace tune::ui
{
/**
    A value that eases to its target (Daylight motion: 120-180 ms, ease-out). It ticks at
    60 Hz only while moving, so an idle control costs nothing. onChange is called on every
    step (repaint or re-layout there).

    Use it for hovers, panels, segmented controls and full screen; never for anything that
    follows playback.
*/
class Tween  : private juce::Timer
{
public:
    explicit Tween (float initial = 0.0f, double durationSeconds = motion::normalSeconds)
        : from (initial), to (initial), value (initial), duration (durationSeconds) {}

    float get() const noexcept      { return value; }
    float getTarget() const noexcept { return to; }

    /// Eases from where it is now to target.
    void animateTo (float target)
    {
        if (juce::approximatelyEqual (target, to))
            return;

        from = value;
        to = target;
        start = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }

    /// Jumps straight there (first layout, or when animation would be noise).
    void setImmediately (float target)
    {
        stopTimer();
        from = to = value = target;

        if (onChange)
            onChange();
    }

    std::function<void()> onChange;

private:
    float from, to, value;
    double duration, start = 0.0;

    void timerCallback() override
    {
        const auto t = (float) juce::jlimit (0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - start) / (duration * 1000.0));
        value = from + (to - from) * motion::easeOut (t);

        if (t >= 1.0f)
        {
            value = to;
            stopTimer();
        }

        if (onChange)
            onChange();
    }
};

} // namespace tune::ui
