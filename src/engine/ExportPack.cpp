#include "ExportPack.h"

#include <lame.h>

namespace tune
{
ExportPack::ExportPack (Project& p, Options o) : project (p), options (std::move (o))
{
    plan();
}

ExportPack::~ExportPack()
{
    cancel = true;
    render.reset(); // cancels a render in progress

    if (encoder.joinable())
        encoder.join();

    for (auto& job : jobs)
        if (job.temporary)
            job.file.deleteFile();
}

void ExportPack::plan()
{
    auto base = project.getExportBaseName();

    if (! options.wholeSong)
        base << " - " << project.getPatternName (project.getCurrentPattern());

    base = juce::File::createLegalFileName (base);
    const auto rate = options.sampleRate;
    const auto mp3Rate = rate == 44100.0 || rate == 48000.0 ? rate : (rate == 88200.0 ? 44100.0 : 48000.0);
    const auto mix = options.folder.getChildFile (base + ".wav");

    if (options.wav)
        jobs.push_back ({ Job::Kind::render, mix, {}, {}, rate, options.bitDepth, false, "the mix" });

    if (options.mp3)
    {
        auto source = mix;

        if (! options.wav || mp3Rate != rate)
        {
            source = juce::File::createTempFile (".wav");
            jobs.push_back ({ Job::Kind::render, source, {}, {}, mp3Rate, 32, true, "the mix for the MP3" });
        }

        jobs.push_back ({ Job::Kind::mp3, options.folder.getChildFile (base + ".mp3"), source, {}, mp3Rate, 0, false, "the MP3" });
    }

    if (options.stems)
    {
        const auto folder = options.folder.getChildFile (base + " Stems");

        for (auto& stem : project.getStems (options.wholeSong))
            jobs.push_back ({ Job::Kind::render,
                              folder.getChildFile (juce::File::createLegalFileName (base + " - " + stem.name) + ".wav"),
                              {}, stem.tracks, rate, options.bitDepth, false, stem.name });
    }
}

juce::Array<juce::File> ExportPack::getTargets() const
{
    juce::Array<juce::File> files;

    for (auto& job : jobs)
        if (! job.temporary)
            files.add (job.file);

    return files;
}

bool ExportPack::start (juce::String& error)
{
    if (running)
        return true;

    if (jobs.empty())
    {
        error = options.stems && ! options.wav && ! options.mp3 ? "Nothing is routed anywhere, so there are no stems."
                                                                : "Choose WAV, MP3 or stems to export.";
        return false;
    }

    if (! options.folder.createDirectory())
    {
        error = "Can't write to " + options.folder.getFullPathName() + ".";
        return false;
    }

    running = true;
    current = 0;
    runNext(); // a failure from here on reaches onFinished
    return true;
}

void ExportPack::runNext()
{
    if (current >= jobs.size())
    {
        finish ({});
        return;
    }

    auto& job = jobs[current];
    juce::WeakReference<ExportPack> weak (this);

    if (job.kind == Job::Kind::render)
    {
        Project::ExportOptions o;
        o.file = job.file;
        o.wholeSong = options.wholeSong;
        o.sampleRate = job.sampleRate;
        o.bitDepth = job.bitDepth;
        o.stemTracks = job.stemTracks;

        juce::String error;
        render = project.exportAudio (o, [weak] (const juce::String& e)
        {
            if (auto* self = weak.get())
                self->jobDone (e);
        }, error);

        if (render == nullptr)
            finish (error);

        return;
    }

    // MP3: encode on a thread of our own, then come back to the message thread.
    if (encoder.joinable())
        encoder.join();

    encodeProgress = 0.0f;
    encoder = std::thread ([this, weak, source = job.source, file = job.file, kbps = options.mp3Kbps]
    {
        juce::String error;
        encodeMp3 (source, file, kbps, cancel, encodeProgress, error);

        juce::MessageManager::callAsync ([weak, error]
        {
            if (auto* self = weak.get())
                self->jobDone (error);
        });
    });
}

void ExportPack::jobDone (const juce::String& error)
{
    render.reset();

    if (error.isNotEmpty())
    {
        finish (error);
        return;
    }

    auto& job = jobs[current];

    if (! job.temporary)
        written.add (job.file);

    ++current;
    runNext();
}

void ExportPack::finish (const juce::String& error)
{
    running = false;

    for (auto& job : jobs)
        if (job.temporary)
            job.file.deleteFile();

    if (onFinished)
        onFinished (error);
}

double ExportPack::getProgress() const
{
    if (jobs.empty())
        return 0.0;

    if (current >= jobs.size())
        return 1.0;

    double within = 0.0;

    if (jobs[current].kind == Job::Kind::mp3)
        within = encodeProgress.load();
    else if (render != nullptr)
        within = render->getProgress();

    return juce::jlimit (0.0, 1.0, ((double) current + within) / (double) jobs.size());
}

juce::String ExportPack::getStatus() const
{
    if (current >= jobs.size())
        return {};

    auto& job = jobs[current];

    if (job.kind == Job::Kind::mp3)
        return "Encoding " + job.file.getFileName() + "...";

    if (! job.stemTracks.isEmpty())
    {
        int stem = 0, stems = 0;

        for (size_t i = 0; i < jobs.size(); ++i)
            if (! jobs[i].stemTracks.isEmpty())
            {
                ++stems;
                stem += i <= current ? 1 : 0;
            }

        return "Rendering stem " + juce::String (stem) + " of " + juce::String (stems) + " (" + job.label + ")...";
    }

    return "Rendering " + job.label + "...";
}

//==============================================================================
bool ExportPack::encodeMp3 (const juce::File& source, const juce::File& mp3, int kbps,
                            const std::atomic<bool>& cancel, std::atomic<float>& progress,
                            juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr)
    {
        error = "Couldn't read " + source.getFileName() + ".";
        return false;
    }

    const auto rate = (int) reader->sampleRate;

    if (rate != 44100 && rate != 48000 && rate != 32000)
    {
        error = "An MP3 needs 32, 44.1 or 48 kHz.";
        return false;
    }

    const auto channels = juce::jlimit (1, 2, (int) reader->numChannels);
    mp3.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream> (mp3);
    auto& out = *stream;

    if (! out.openedOk())
    {
        error = "Can't write " + mp3.getFullPathName() + ".";
        return false;
    }

    auto* lame = lame_init();

    if (lame == nullptr)
    {
        error = "Couldn't start the MP3 encoder.";
        return false;
    }

    lame_set_in_samplerate (lame, rate);
    lame_set_out_samplerate (lame, rate);
    lame_set_num_channels (lame, channels);
    lame_set_mode (lame, channels == 1 ? MONO : JOINT_STEREO);
    lame_set_VBR (lame, vbr_off);
    lame_set_brate (lame, kbps);
    lame_set_quality (lame, 2); // near-best; the default (5) is meant for speed
    lame_set_bWriteVbrTag (lame, 1);

    if (lame_init_params (lame) < 0)
    {
        lame_close (lame);
        error = "The MP3 encoder refused " + juce::String (kbps) + " kbps at " + juce::String (rate) + " Hz.";
        return false;
    }

    constexpr int block = 4096;
    juce::AudioBuffer<float> buffer (2, block);
    juce::HeapBlock<unsigned char> mp3Buffer ((size_t) (block * 5 / 4 + 7200));
    const auto length = reader->lengthInSamples;
    bool ok = true;

    for (juce::int64 pos = 0; pos < length && ok; pos += block)
    {
        if (cancel)
        {
            error = "Cancelled.";
            ok = false;
            break;
        }

        const auto n = (int) juce::jmin ((juce::int64) block, length - pos);
        reader->read (&buffer, 0, n, pos, true, channels > 1);

        const int bytes = lame_encode_buffer_ieee_float (lame, buffer.getReadPointer (0),
                                                         channels > 1 ? buffer.getReadPointer (1) : nullptr,
                                                         n, mp3Buffer, block * 5 / 4 + 7200);

        if (bytes < 0 || ! out.write (mp3Buffer, (size_t) bytes))
        {
            error = "MP3 encoding failed.";
            ok = false;
        }

        progress = (float) ((double) (pos + n) / (double) juce::jmax ((juce::int64) 1, length));
    }

    if (ok)
    {
        const int bytes = lame_encode_flush (lame, mp3Buffer, block * 5 / 4 + 7200);

        if (bytes < 0 || ! out.write (mp3Buffer, (size_t) bytes))
        {
            error = "MP3 encoding failed.";
            ok = false;
        }
    }

    if (ok)
    {
        // The header frame at the start (the "Info" tag: length, delay and padding for
        // gapless playback) is only known at the end.
        unsigned char tag[2880];
        const auto tagSize = lame_get_lametag_frame (lame, tag, sizeof (tag));
        out.flush();

        if (tagSize > 0 && tagSize <= sizeof (tag) && out.setPosition (0))
            out.write (tag, tagSize);
    }

    lame_close (lame);
    stream.reset(); // closed before a failed file is deleted

    if (! ok)
        mp3.deleteFile();

    return ok;
}

} // namespace tune
