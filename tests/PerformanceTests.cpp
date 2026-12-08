#include "TestHelpers.h"

using namespace tune;

/*
    Speed regression test. Hidden from the default run (Debug builds are far too slow to say
    anything); CI runs it on the Release builds with:

        tune_tests "[perf]"

    It builds a project of Tracktion's built-in synth and effects (CI has no third-party
    plugins), renders it offline in 128-sample blocks at 48 kHz, and reports the average
    processing time per block against the real-time budget for that block (2.67 ms).
    The render is done twice, short and long, and only the difference is counted, so setting
    up the graph and preparing the plugins doesn't count towards the per-block time.
*/

namespace
{
    constexpr int numChannels = 8;
    constexpr int renderBlockSize = 128;
    constexpr double renderSampleRate = 48000.0;

    std::unique_ptr<Project> buildBenchmarkProject (double seconds)
    {
        auto p = Project::createNew (test::engine());
        juce::String error;

        const auto effects = { test::builtIn<te::EqualiserPlugin> (false),
                               test::builtIn<te::CompressorPlugin> (false),
                               test::builtIn<te::DelayPlugin> (false),
                               test::builtIn<te::ReverbPlugin> (false) };

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* track = p->addInstrumentChannel (test::builtIn<te::FourOscPlugin> (true), error);
            REQUIRE (track != nullptr);

            for (auto& e : effects)
                REQUIRE (p->addEffect (*track, e, error) != nullptr);

            // A four-note chord on every beat, a different chord per channel.
            auto clip = track->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (seconds) }, nullptr);
            REQUIRE (clip != nullptr);

            const auto beats = (int) std::ceil (seconds * 2.0); // 120 bpm
            const int root = 36 + ch * 3;

            for (int b = 0; b < beats; ++b)
                for (int interval : { 0, 4, 7, 11 })
                    clip->getSequence().addNote (root + interval, te::BeatPosition::fromBeats (b),
                                                 te::BeatDuration::fromBeats (0.9), 100, 0, nullptr);
        }

        return p;
    }

    /// Wall-clock seconds to render the first `seconds` of the project.
    double timeRender (Project& p, double seconds)
    {
        juce::TemporaryFile wav (".wav");
        juce::WavAudioFormat format;

        te::Renderer::Parameters params (p.getEdit());
        params.tracksToDo = te::toBitSet (te::getAllTracks (p.getEdit()));
        params.destFile = wav.getFile();
        params.audioFormat = &format;
        params.bitDepth = 24;
        params.blockSizeForAudio = renderBlockSize;
        params.sampleRateForAudio = renderSampleRate;
        params.time = { te::TimePosition(), te::TimePosition::fromSeconds (seconds) };

        // Drive the render on this thread, as Renderer::renderToFile (edit, file, false) does.
        const te::Edit::ScopedRenderStatus renderStatus (p.getEdit(), true);
        te::TransportControl::stopAllTransports (p.getEdit().engine, false, true);

        const auto start = juce::Time::getMillisecondCounterHiRes();

        {
            te::Renderer::RenderTask task ("Benchmark", params, nullptr, nullptr);

            while (task.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)
            {}
        }

        const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - start) * 0.001;

        REQUIRE (wav.getFile().getSize() > 0);
        return elapsed;
    }
}

TEST_CASE ("Rendering stays well within the real-time budget", "[.perf]")
{
    constexpr double shortSeconds = 2.0, longSeconds = 22.0;

    auto p = buildBenchmarkProject (longSeconds);

    timeRender (*p, shortSeconds); // warm-up: first-use allocations, caches

    // The best of three: a shared CI machine can stall a run for seconds (the same Mac runner
    // measured 15% and 74% on one commit). Interference only ever adds time, so the fastest run
    // is the truest; a real regression slows every run.
    double best = std::numeric_limits<double>::max();

    for (int run = 0; run < 3; ++run)
    {
        const auto shortTime = timeRender (*p, shortSeconds);
        const auto longTime = timeRender (*p, longSeconds);
        best = juce::jmin (best, juce::jmax (0.0, longTime - shortTime));
    }

    const auto blocks = (longSeconds - shortSeconds) * renderSampleRate / renderBlockSize;
    const auto msPerBlock = best * 1000.0 / blocks;
    const auto budgetMs = 1000.0 * renderBlockSize / renderSampleRate;
    const auto percentOfBudget = 100.0 * msPerBlock / budgetMs;

    const auto summary = juce::String (numChannels) + " synths + " + juce::String (numChannels * 4)
                       + " effects, " + juce::String (renderBlockSize) + " samples @ 48 kHz: "
                       + juce::String (msPerBlock * 1000.0, 1) + " us per block = "
                       + juce::String (percentOfBudget, 1) + "% of the "
                       + juce::String (budgetMs, 2) + " ms real-time budget ("
                       + juce::SystemStats::getCpuModel().trim() + ")";

    WARN (summary);

    // GitHub Actions shows this in the run's summary page.
    const auto stepSummary = juce::SystemStats::getEnvironmentVariable ("GITHUB_STEP_SUMMARY", {});

    if (stepSummary.isNotEmpty())
        juce::File (stepSummary).appendText ("**Render performance** (" + juce::SystemStats::getOperatingSystemName()
                                             + "): " + summary + "\n\n");

    // Generous on purpose: CI machines are shared and noisy. A real regression (something
    // allocating or locking per block, a lost optimisation flag) blows well past this.
    CHECK (percentOfBudget < 50.0);
}
