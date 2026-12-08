#include "SamplePreview.h"

namespace tune
{
SamplePreview::SamplePreview (te::Engine& e) : engine (e)
{
}

SamplePreview::~SamplePreview()
{
    stopTimer();

    if (edit != nullptr)
        edit->getTransport().stop (false, true);
}

void SamplePreview::play (const juce::File& f, const te::Edit* matchTempoOf)
{
    stop();

    // The same Edit is reused from one file to the next (making one is not free).
    edit = te::Edit::createEditForPreviewingFile (engine, f, matchTempoOf, true, false, nullptr,
                                                  {}, {}, false, std::move (edit));

    if (edit == nullptr)
        return;

    file = f;
    length = edit->getLength().inSeconds();

    auto& transport = edit->getTransport();
    transport.looping = false;
    transport.setPosition (te::TimePosition());
    transport.ensureContextAllocated();
    transport.play (false);
    playing = true;
    startedAt = juce::Time::getMillisecondCounterHiRes();

    startTimerHz (20);

    if (onStateChanged)
        onStateChanged();
}

void SamplePreview::stop()
{
    stopTimer();

    if (edit != nullptr && edit->getTransport().isPlaying())
        edit->getTransport().stop (false, true);

    if (std::exchange (playing, false) && onStateChanged)
        onStateChanged();
}

bool SamplePreview::isPlaying() const
{
    return playing;
}

double SamplePreview::getProgress() const
{
    if (! playing || length <= 0.0)
        return 0.0;

    return juce::jlimit (0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - startedAt) / 1000.0 / length);
}

void SamplePreview::timerCallback()
{
    // Played to the end (with a moment for the tail), or stopped by itself. Timed by the clock,
    // not the transport position, which stands still if the playback graph is rebuilt.
    const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - startedAt) / 1000.0;

    if (edit == nullptr || elapsed > length + 0.2 || (elapsed > 0.5 && ! edit->getTransport().isPlaying()))
        stop();
}

} // namespace tune
