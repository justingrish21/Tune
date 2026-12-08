#include "TestHelpers.h"
#include "engine/SamplerPlugin.h"
#include <tracktion_engine/testing/tracktion_EnginePlayer.h>

#include <catch2/catch_approx.hpp>

using namespace tune;

namespace
{
    // At the default 120 bpm a beat is half a second.
    int samplesAt (double seconds)   { return (int) (seconds * 44100.0); }

    juce::File sine (const juce::File& file, double seconds, float amplitude = 0.25f)
    {
        return test::writeWav (file, seconds, [amplitude] (int i)
        {
            return amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * i / test::wavRate);
        });
    }

    /// Short bursts (20 ms of sine) at each of the given seconds, silence between.
    juce::File hits (const juce::File& file, double seconds, std::vector<double> at)
    {
        return test::writeWav (file, seconds, [at] (int i)
        {
            const auto t = i / test::wavRate;
            for (auto h : at)
                if (t >= h && t < h + 0.02)
                    return 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * t);
            return 0.0f;
        });
    }
}

TEST_CASE ("Audio files go in the playlist on audio tracks of their own, undoably", "[audio][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto wav = sine (temp.folder.getChildFile ("Pad.wav"), 1.0);
    test::pumpMessages (100);

    p->beginUndoStep();
    juce::String error;
    auto* clip = p->addAudioClip (wav, 2, 4.0, error);
    INFO (error);
    REQUIRE (clip != nullptr);
    test::pumpMessages (100);

    CHECK (Project::getAudioClipLane (*clip) == 2);
    REQUIRE (p->getAudioTracks().size() == 1);
    CHECK (p->getAudioTracks()[0]->getName() == "Pad");
    CHECK (p->getChannels().isEmpty());                  // audio tracks aren't channels
    CHECK (p->getInserts().isEmpty());
    CHECK (p->getSongLengthBeats() == Catch::Approx (6.0));   // 4 beats in, one second (2 beats) long
    CHECK (p->getSongClips().contains (clip));

    // It plays where it was put, in song mode.
    p->setPlayMode (Project::PlayMode::song);
    auto b = test::render (*p);
    CHECK (test::peak (b, 0, samplesAt (1.9)) < 0.001f);
    CHECK (test::peak (b, samplesAt (2.1), samplesAt (2.9)) > 0.1f);

    p->beginUndoStep();
    p->moveAudioClip (*clip, 5, 0.0);
    CHECK (Project::getAudioClipLane (*clip) == 5);
    CHECK (clip->getPosition().getStart().inSeconds() == Catch::Approx (0.0));

    p->undo();
    test::pumpMessages (100);
    CHECK (Project::getAudioClipLane (*clip) == 2);
    CHECK (clip->getPosition().getStart().inSeconds() == Catch::Approx (2.0));

    p->undo();
    test::pumpMessages (100);
    CHECK (p->getAudioClips().isEmpty());
    CHECK (p->getAudioTracks().isEmpty());

    CHECK (p->addAudioClip (temp.folder.getChildFile ("Missing.wav"), 0, 0.0, error) == nullptr);
    CHECK (error.isNotEmpty());
}

TEST_CASE ("Trimming an audio clip keeps its audio in place", "[audio][render]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    p->setPlayMode (Project::PlayMode::song);
    // Hits at 0.25 s and 0.75 s.
    auto wav = hits (temp.folder.getChildFile ("Hits.wav"), 1.0, { 0.25, 0.75 });
    juce::String error;
    auto* clip = p->addAudioClip (wav, 0, 0.0, error);
    REQUIRE (clip != nullptr);
    CHECK_FALSE (Project::audioClipFollowsTempo (*clip));   // no tempo in the file: plays as recorded

    // Trim off the first hit (from beat 1 = 0.5 s): the second still plays at 0.75 s.
    p->trimAudioClip (*clip, 1.0, 2.0);
    CHECK (clip->getPosition().getStart().inSeconds() == Catch::Approx (0.5));
    CHECK (clip->getPosition().getOffset().inSeconds() == Catch::Approx (0.5));

    auto b = test::render (*p);
    CHECK (test::peak (b, 0, samplesAt (0.5)) < 0.001f);
    CHECK (test::peak (b, samplesAt (0.74), samplesAt (0.78)) > 0.1f);

    // Can't pull an edge past the file's ends.
    p->trimAudioClip (*clip, -4.0, 10.0);
    CHECK (clip->getPosition().getStart().inSeconds() == Catch::Approx (0.0));
    CHECK (clip->getPosition().getEnd().inSeconds() == Catch::Approx (1.0));
}

TEST_CASE ("Stretched and reversed audio clips play in time", "[audio][render]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    p->setPlayMode (Project::PlayMode::song);
    auto wav = hits (temp.folder.getChildFile ("Hits.wav"), 1.0, { 0.25 });
    juce::String error;
    auto* clip = p->addAudioClip (wav, 0, 0.0, error);
    REQUIRE (clip != nullptr);

    // Through the time-stretcher (its latency is made up for): the hit stays at 0.25 s.
    p->setAudioClipFollowsTempo (*clip, true);
    test::pumpMessages (200);
    auto stretched = test::render (*p);
    CHECK (test::peak (stretched, samplesAt (0.24), samplesAt (0.28)) > 0.1f);
    CHECK (test::peak (stretched, samplesAt (0.3), samplesAt (1.0)) < 0.05f);

    // Reversed, the hit (0.25 s to 0.27 s in) is heard from 0.73 s to 0.75 s.
    p->setAudioClipFollowsTempo (*clip, false);
    p->setAudioClipReversed (*clip, true);
    test::pumpMessages (500);
    auto reversed = test::render (*p);
    CHECK (test::peak (reversed, 0, samplesAt (0.7)) < 0.001f);
    CHECK (test::peak (reversed, samplesAt (0.72), samplesAt (0.76)) > 0.1f);
}

TEST_CASE ("Audio clip gain and fades shape what plays", "[audio][render]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    p->setPlayMode (Project::PlayMode::song);
    auto wav = sine (temp.folder.getChildFile ("Tone.wav"), 2.0);
    juce::String error;
    auto* clip = p->addAudioClip (wav, 0, 0.0, error);
    REQUIRE (clip != nullptr);

    auto reference = test::render (*p);
    const auto full = test::peak (reference, samplesAt (0.9), samplesAt (1.1));
    REQUIRE (full > 0.1f);

    p->setAudioClipGainDb (*clip, -6.0f);
    auto quieter = test::render (*p);
    CHECK (test::peak (quieter, samplesAt (0.9), samplesAt (1.1)) == Catch::Approx (full * 0.501f).margin (0.01));
    p->setAudioClipGainDb (*clip, 0.0f);

    // A one-beat (half second) fade in and out.
    p->setAudioClipFades (*clip, 1.0, 1.0);
    CHECK (clip->getFadeIn().inSeconds() == Catch::Approx (0.5));
    CHECK (clip->getFadeOut().inSeconds() == Catch::Approx (0.5));
    auto faded = test::render (*p);
    CHECK (test::peak (faded, 0, samplesAt (0.05)) < full * 0.2f);
    CHECK (test::peak (faded, samplesAt (0.9), samplesAt (1.1)) == Catch::Approx (full).margin (0.01));
    CHECK (test::peak (faded, samplesAt (1.95), samplesAt (2.0)) < full * 0.2f);

    // Fades can't add up to more than the clip.
    p->setAudioClipFades (*clip, 3.0, 3.0);
    CHECK ((clip->getFadeIn() + clip->getFadeOut()).inSeconds() <= 2.0 + 1.0e-6);
}

TEST_CASE ("Audio clip reverse, pitch and tempo-following settings stick and undo", "[audio][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto wav = sine (temp.folder.getChildFile ("Loop.wav"), 2.0);
    juce::String error;
    auto* clip = p->addAudioClip (wav, 0, 0.0, error);
    REQUIRE (clip != nullptr);
    test::pumpMessages (100);

    p->beginUndoStep();
    p->setAudioClipReversed (*clip, true);
    p->setAudioClipPitch (*clip, 7.0f);
    CHECK (clip->getIsReversed());
    CHECK (clip->getPitchChange() == Catch::Approx (7.0f));
    CHECK (clip->getTimeStretchMode() != te::TimeStretcher::disabled);
    CHECK (clip->getPosition().getLength().inSeconds() == Catch::Approx (2.0));   // pitch keeps the length

    p->setAudioClipPitch (*clip, 40.0f);
    CHECK (clip->getPitchChange() == Catch::Approx (24.0f));

    p->undo();
    CHECK_FALSE (clip->getIsReversed());
    CHECK (clip->getPitchChange() == Catch::Approx (0.0f));

    // Following the tempo: at 120 bpm the two-second file is 4 beats; at 60 bpm it stays 4
    // beats (4 seconds) instead of 2 beats.
    p->setAudioClipFollowsTempo (*clip, true);
    CHECK (Project::audioClipFollowsTempo (*clip));
    p->getEdit().tempoSequence.getTempo (0)->setBpm (60.0);
    test::pumpMessages (200);
    CHECK (clip->getPosition().getLength().inSeconds() == Catch::Approx (4.0).margin (0.05));
}

TEST_CASE ("Slicing a clip to a sampler plays each slice from its own key, in time with the tempo", "[audio][render][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    // Two seconds with a burst every half second (every beat at 120 bpm), each louder than
    // the last, so the render shows which slice played.
    const std::vector<double> at { 0.0, 0.5, 1.0, 1.5 };
    auto wav = test::writeWav (temp.folder.getChildFile ("Loop.wav"), 2.0, [&at] (int i)
    {
        const auto t = i / test::wavRate;
        for (size_t h = 0; h < at.size(); ++h)
            if (t >= at[h] && t < at[h] + 0.02)
                return 0.2f * (float) (h + 1) * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * t);
        return 0.0f;
    });

    juce::String error;
    auto* clip = p->addAudioClip (wav, 0, 0.0, error);
    REQUIRE (clip != nullptr);
    test::pumpMessages (100);

    p->beginUndoStep();
    auto* track = p->sliceAudioClipToSampler (*clip, { 1.0, 2.0, 3.0 }, error);
    INFO (error);
    REQUIRE (track != nullptr);
    test::pumpMessages (100);

    auto* sampler = dynamic_cast<SamplerPlugin*> (p->getInstrument (*track));
    REQUIRE (sampler != nullptr);
    CHECK (sampler->getSlices().size() == 4);
    CHECK (sampler->getSlices()[2] == Catch::Approx (0.5f).margin (0.001f));

    auto* pattern = p->getPatternClip (*track);
    REQUIRE (pattern != nullptr);
    auto& notes = pattern->getSequence().getNotes();
    REQUIRE (notes.size() == 4);

    for (int i = 0; i < 4; ++i)
    {
        CHECK (notes[i]->getNoteNumber() == 60 + i);
        CHECK (notes[i]->getStartBeat().inBeats() == Catch::Approx ((double) i));
        CHECK (notes[i]->getLengthBeats().inBeats() == Catch::Approx (1.0));
    }

    // One undo step; redo brings the slices back with the sampler.
    p->undo();
    test::pumpMessages (100);
    CHECK (p->getChannels().isEmpty());
    p->redo();
    test::pumpMessages (100);
    REQUIRE (p->getChannels().size() == 1);
    track = p->getChannels().getFirst();
    sampler = dynamic_cast<SamplerPlugin*> (p->getInstrument (*track));
    REQUIRE (sampler != nullptr);
    CHECK (sampler->getSlices().size() == 4);

    // Only the pattern plays now, at half the tempo: a slice a second, each its own burst
    // (slice 0 is silent after its burst instead of running on into the next one's).
    p->beginUndoStep();
    p->removeAudioClip (*p->getAudioClips().getFirst());
    p->getEdit().tempoSequence.getTempo (0)->setBpm (60.0);
    test::pumpMessages (200);

    auto b = test::render (*p);
    const auto first = test::peak (b, 0, samplesAt (0.05));
    REQUIRE (first > 0.01f);
    CHECK (test::peak (b, samplesAt (0.1), samplesAt (0.95)) < 0.001f);

    for (int i = 1; i < 4; ++i)
    {
        INFO ("slice " << i);
        const auto level = test::peak (b, samplesAt (i - 0.01), samplesAt (i + 0.05));
        CHECK (level / first == Catch::Approx ((double) (i + 1)).margin (0.15));
    }
}

TEST_CASE ("Hits in a reversed clip are found where they play", "[audio]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    // Bursts at 0, 0.5, 1, 1.25 and 1.5 s of a 2 s file play, reversed, from 0.48, 0.73,
    // 0.98, 1.48 and 1.98 s: beats 0.96, 1.46, 1.96, 2.96 and 3.96 at 120 bpm.
    auto wav = hits (temp.folder.getChildFile ("Drums.wav"), 2.0, { 0.0, 0.5, 1.0, 1.25, 1.5 });
    juce::String error;
    auto* clip = p->addAudioClip (wav, 0, 0.0, error);
    REQUIRE (clip != nullptr);

    p->setAudioClipReversed (*clip, true);
    test::pumpMessages (500);
    REQUIRE (clip->getAudioFile().getFile() != wav);

    const auto transients = p->findTransients (*clip);
    REQUIRE (transients.size() == 5);
    CHECK (transients[0] == Catch::Approx (0.96).margin (0.03));
    CHECK (transients[3] == Catch::Approx (2.96).margin (0.03));
    CHECK (transients[4] == Catch::Approx (3.96).margin (0.03));
}

TEST_CASE ("The slicer cuts audio clips on the beat grid or at hits, without moving the audio", "[audio][render][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    p->setPlayMode (Project::PlayMode::song);
    // Two seconds (4 beats) with hits on each beat and one off the beat.
    auto wav = hits (temp.folder.getChildFile ("Drums.wav"), 2.0, { 0.0, 0.5, 1.0, 1.25, 1.5 });
    juce::String error;
    auto* clip = p->addAudioClip (wav, 1, 0.0, error);
    REQUIRE (clip != nullptr);

    auto before = test::render (*p);
    test::pumpMessages (100);

    const auto grid = p->getGridSlicePoints (*clip, 1.0);
    CHECK (grid == juce::Array<double> { 1.0, 2.0, 3.0 });

    const auto transients = p->findTransients (*clip);
    REQUIRE (transients.size() == 4);   // the hit at 0 is the clip's start, not an onset
    CHECK (transients[0] == Catch::Approx (1.0).margin (0.02));
    CHECK (transients[2] == Catch::Approx (2.5).margin (0.02));

    p->beginUndoStep();
    auto pieces = p->sliceAudioClip (*clip, grid);
    REQUIRE (pieces.size() == 4);
    test::pumpMessages (100);
    CHECK (p->getAudioClips().size() == 4);

    for (int i = 0; i < pieces.size(); ++i)
    {
        CHECK (pieces[i]->getPosition().getStart().inSeconds() == Catch::Approx (i * 0.5));
        CHECK (pieces[i]->getPosition().getLength().inSeconds() == Catch::Approx (0.5));
        CHECK (Project::getAudioClipLane (*pieces[i]) == 1);
    }

    // Sounds the same.
    auto after = test::render (*p);
    CHECK (test::peak (after, samplesAt (1.24), samplesAt (1.28)) == Catch::Approx (test::peak (before, samplesAt (1.24), samplesAt (1.28))).margin (0.01));

    p->undo();
    test::pumpMessages (100);
    CHECK (p->getAudioClips().size() == 1);
}

namespace
{
    /// A project saved in a temp folder, with an engine fed by a fake one-input audio device.
    struct Recorder
    {
        Recorder() : player (std::make_unique<te::test_utilities::EnginePlayer> (test::engine().get(), deviceParams()))
        {
            for (auto* wi : test::engine().get().getDeviceManager().getWaveInputDevices())
                wi->setEnabled (true);

            project = Project::createNew (test::engine());
            REQUIRE (project->saveAs (temp.folder.getChildFile ("Song.tune")));
        }

        // Puts the engine back as the other tests expect it: no inputs, no fake device, and the
        // device rescans that follow done now rather than in a later test's project.
        ~Recorder()
        {
            project.reset();
            auto& dm = test::engine().get().getDeviceManager();

            for (auto* wi : dm.getWaveInputDevices())
                wi->setEnabled (false);

            player.reset();
            dm.dispatchPendingUpdates();
            test::pumpMessages (300);
        }

        static te::HostedAudioDeviceInterface::Parameters deviceParams()
        {
            te::HostedAudioDeviceInterface::Parameters params;
            params.sampleRate = 44100.0;
            params.blockSize = 512;
            params.inputChannels = 1;
            params.outputChannels = 2;
            params.inputNames = { "In" };
            params.outputNames = { "Out L", "Out R" };
            return params;
        }

        /// Plays `seconds` of a 0.5 sine into the input.
        void feed (double seconds)
        {
            juce::AudioBuffer<float> input (1, 512);

            for (int block = 0; block < (int) (seconds * 44100.0 / 512.0); ++block, ++blocksFed)
            {
                for (int i = 0; i < 512; ++i)
                    input.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * (blocksFed * 512 + i) / 44100.0));

                player->process (input);
                test::pumpMessages (1);
            }
        }

        std::unique_ptr<te::test_utilities::EnginePlayer> player;
        test::TempFolder temp;
        std::unique_ptr<Project> project;
        juce::int64 blocksFed = 0;
    };
}

TEST_CASE ("Recording an armed audio track makes a clip on its lane, and undo removes it", "[audio][recording][undo]")
{
    Recorder r;
    auto& p = r.project;
    REQUIRE (p->getRecordingInput() != nullptr);

    juce::String error;
    CHECK_FALSE (p->startRecording (error));   // nothing armed
    CHECK (error.isNotEmpty());

    auto* track = p->addAudioTrack ("Vocal", error);
    REQUIRE (track != nullptr);
    p->setArmedTrack (track);
    CHECK (p->getArmedTrack() == track);
    p->setRecordLane (3);
    test::pumpMessages (100);

    REQUIRE (p->startRecording (error));
    INFO (error);
    CHECK (p->isRecording());
    CHECK (p->getPlayMode() == Project::PlayMode::song);

    r.feed (1.0);
    p->stopRecording();
    test::pumpMessages (200);
    CHECK_FALSE (p->isRecording());

    auto clips = p->getAudioClips();
    REQUIRE (clips.size() == 1);
    CHECK (Project::getAudioClipLane (*clips[0]) == 3);
    CHECK (clips[0]->getTrack() == track);
    CHECK (clips[0]->getPosition().getLength().inSeconds() > 0.5);

    const auto recorded = clips[0]->getOriginalFile();
    CHECK (recorded.getParentDirectory() == r.temp.folder.getChildFile ("Song Recordings"));
    CHECK (recorded.getFileName().startsWith ("Vocal Take 1"));

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (recorded));
    REQUIRE (reader != nullptr);
    juce::AudioBuffer<float> audio ((int) reader->numChannels, (int) reader->lengthInSamples);
    reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
    CHECK (audio.getMagnitude (0, audio.getNumSamples()) > 0.3f);

    p->undo();
    test::pumpMessages (100);
    CHECK (p->getAudioClips().isEmpty());

    p->setArmedTrack (nullptr);
    CHECK (p->getArmedTrack() == nullptr);
}

TEST_CASE ("Punch records only inside the time selection", "[audio][recording]")
{
    Recorder r;
    auto& p = r.project;
    juce::String error;
    auto* track = p->addAudioTrack ("Guitar", error);
    REQUIRE (track != nullptr);
    p->setArmedTrack (track);
    p->setPunchEnabled (true);
    test::pumpMessages (100);

    CHECK_FALSE (p->startRecording (error));   // no selection to punch into
    CHECK (error.contains ("time selection"));

    // Beats 2 to 4: one second to two.
    p->setPlayMode (Project::PlayMode::song);
    p->setTimeSelection ({ 2.0, 4.0 });
    CHECK (p->getEdit().getTransport().getLoopRange().getStart().inSeconds() == Catch::Approx (1.0));
    CHECK (p->getEdit().getTransport().getLoopRange().getEnd().inSeconds() == Catch::Approx (2.0));

    REQUIRE (p->startRecording (error));
    CHECK_FALSE (p->getEdit().getTransport().looping.get());   // punch plays straight through
    r.feed (2.5);
    p->stop();
    test::pumpMessages (200);
    CHECK (p->getEdit().getTransport().looping.get() == p->isLoopEnabled());

    auto clips = p->getAudioClips();
    REQUIRE (clips.size() == 1);
    const auto range = clips[0]->getPosition().time;
    CHECK (range.getStart().inSeconds() == Catch::Approx (1.0).margin (0.05));
    CHECK (range.getEnd().inSeconds() == Catch::Approx (2.0).margin (0.05));
}

TEST_CASE ("Loop recording keeps each pass as a take", "[audio][recording][undo]")
{
    Recorder r;
    auto& p = r.project;
    juce::String error;
    auto* track = p->addAudioTrack ("Keys", error);
    REQUIRE (track != nullptr);
    p->setArmedTrack (track);
    p->setPlayMode (Project::PlayMode::song);
    p->setLoopEnabled (true);
    p->setTimeSelection ({ 0.0, 4.0 });   // two seconds
    test::pumpMessages (100);

    REQUIRE (p->startRecording (error));
    CHECK (p->getEdit().getTransport().looping.get());
    r.feed (4.5);                          // two passes and a bit
    p->stopRecording();
    test::pumpMessages (200);

    auto clips = p->getAudioClips();
    REQUIRE (clips.size() == 1);
    auto& clip = *clips[0];
    CHECK (p->getAudioClipTakeCount (clip) == 3);   // two passes and the half-second start of a third
    CHECK (p->getAudioClipTake (clip) == 0);
    CHECK (clip.getPosition().getStart().inSeconds() == Catch::Approx (0.0).margin (0.05));
    CHECK (clip.getPosition().getEnd().inSeconds() == Catch::Approx (2.0).margin (0.05));

    p->beginUndoStep();
    p->setAudioClipTake (clip, 1);
    CHECK (p->getAudioClipTake (clip) == 1);
    CHECK (clip.getOriginalFile().getFileName().contains ("take_2"));
    p->setAudioClipTake (clip, 99);       // out of range: no change
    CHECK (p->getAudioClipTake (clip) == 1);

    // The second pass is what plays now.
    p->setArmedTrack (nullptr);
    p->setTimeSelection ({});
    test::pumpMessages (200);
    auto b = test::render (*p);
    CHECK (test::peak (b, samplesAt (0.5), samplesAt (1.5)) > 0.1f);

    p->undo();
    test::pumpMessages (100);
    CHECK (p->getAudioClipTake (clip) == 0);
}
