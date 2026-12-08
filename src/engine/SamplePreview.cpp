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

    startTimerHz (20);

    if (onStateChanged)
        onStateChanged();
}

void SamplePreview::stop()
{
    stopTimer();

    if (edit != nullptr && edit->getTransport().isPlaying())
    {
        edit->getTransport().stop (false, true);

        if (onStateChanged)
            onStateChanged();
    }
}

bool SamplePreview::isPlaying() const
{
    return edit != nullptr && edit->getTransport().isPlaying();
}

void SamplePreview::timerCallback()
{
    // Played to the end (with a moment for the tail).
    if (edit == nullptr || edit->getTransport().getPosition().inSeconds() > length + 0.1)
        stop();
}

} // namespace tune
