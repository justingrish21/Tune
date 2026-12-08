#pragma once

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <atomic>
#include <thread>

#include "engine/TuneEngine.h"
#include "engine/Project.h"
#include "engine/PluginCatalog.h"

namespace tune::test
{
/// The engine shared by all tests (created in TestMain with a throwaway settings folder,
/// no audio devices and in-process plugin handling).
TuneEngine& engine();

/// A fresh folder under the system temp directory, deleted when this object goes away.
struct TempFolder
{
    TempFolder() : folder (juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("TuneTests").getChildFile (juce::Uuid().toDashedString()))
    {
        folder.createDirectory();
    }

    ~TempFolder()   { folder.deleteRecursively(); }

    juce::File folder;
};

/// Lets queued async callbacks (listeners, AsyncUpdaters) run.
inline void pumpMessages (int milliseconds = 50)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
}

/// Pumps messages until the project has stopped changing (no change for 300 ms; at most 10 s):
/// Tracktion finishes some edits asynchronously (sorting a new track into place, through the
/// undo manager), and on a slow machine a fixed pump can end before they land.
inline void settle (Project& p)
{
    auto last = p.getChangeCounter();

    for (int quiet = 0, total = 0; quiet < 12 && total < 400; ++total)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (25);
        const auto now = p.getChangeCounter();
        quiet = now == last ? quiet + 1 : 0;
        last = now;
    }
}

/// The sample rate writeWav writes at.
inline constexpr double wavRate = 44100.0;

/// Writes a mono 24-bit WAV: fn gives each sample.
inline juce::File writeWav (const juce::File& file, double seconds, const std::function<float (int)>& fn)
{
    const int n = (int) (seconds * wavRate);
    juce::AudioBuffer<float> buffer (1, n);

    for (int i = 0; i < n; ++i)
        buffer.setSample (0, i, fn (i));

    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
    REQUIRE (out != nullptr);
    auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (wavRate)
                                                                           .withNumChannels (1)
                                                                           .withBitsPerSample (24));
    REQUIRE (writer != nullptr);
    writer->writeFromAudioSampleBuffer (buffer, 0, n);
    return file;
}

/// A clip from the start holding one note `seconds` long (at 120 bpm).
inline void addNote (te::AudioTrack& track, int note, double seconds)
{
    auto clip = track.insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (seconds) }, nullptr);
    REQUIRE (clip != nullptr);
    // 120 bpm: two beats a second.
    clip->getSequence().addNote (note, te::BeatPosition(), te::BeatDuration::fromBeats (seconds * 2.0 - 0.25),
                                 127, 0, nullptr);
}

/// Renders the whole Edit offline, as export does (master plugins on, mutes respected), and reads it
/// back. (Renderer::renderToFile (Edit&, File) unmutes every track while it renders.)
inline juce::AudioBuffer<float> render (Project& p)
{
    juce::TemporaryFile wav (".wav");
    auto& edit = p.getEdit();

    te::Renderer::Parameters params (edit);
    params.destFile = wav.getFile();
    params.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
    params.bitDepth = 24;
    params.sampleRateForAudio = 44100.0;
    params.blockSizeForAudio = 512;
    params.time = { te::TimePosition(), edit.getLength() };
    params.usePlugins = true;
    params.useMasterPlugins = true;
    params.tracksToDo = te::toBitSet (te::getAllTracks (edit));
    {
        // Synchronously, on this thread (renderToFile (String, Parameters) needs a progress-bar UI).
        const te::Edit::ScopedRenderStatus srs (edit, true);
        te::TransportControl::stopAllTransports (edit.engine, false, true);
        auto task = te::render_utils::createRenderTask (params, {}, nullptr, nullptr);
        REQUIRE (task != nullptr);

        // On a thread of its own while this one keeps the message loop going: audio clips
        // wait for file reading that reports back on the message thread.
        std::atomic<bool> done { false };
        std::thread renderer ([&] { while (task->runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain) {} done = true; });

        for (int waited = 0; ! done && waited < 60000; waited += 5)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        if (! done)
            task->signalJobShouldExit();

        renderer.join();
        REQUIRE (done);
    }

    REQUIRE (wav.getFile().existsAsFile());

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav.getFile()));
    REQUIRE (reader != nullptr);

    juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
    reader->read (&buffer, 0, (int) reader->lengthInSamples, 0, true, true);
    return buffer;
}

/// The loudest sample of a channel between two sample positions.
inline float peak (const juce::AudioBuffer<float>& b, int from, int to, int channel = 0)
{
    to = juce::jmin (to, b.getNumSamples());
    return to > from && channel < b.getNumChannels() ? b.getMagnitude (channel, from, to - from) : 0.0f;
}

/// Description of one of Tracktion's built-in plugins, so tests don't need any VST3s installed.
template <typename PluginType>
juce::PluginDescription builtIn (bool isSynth)
{
    auto d = te::PluginManager::createBuiltInPluginDescription<PluginType> (isSynth);
    d.isInstrument = isSynth;
    return d;
}

} // namespace tune::test
