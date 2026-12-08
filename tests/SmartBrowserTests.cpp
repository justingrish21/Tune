#include "TestHelpers.h"
#include <catch2/catch_approx.hpp>
#include "app/FuzzyMatch.h"
#include "engine/SampleAnalysis.h"
#include "engine/SamplePreview.h"
#include "engine/TuneEngine.h"
#include "engine/SamplerPlugin.h"
#include "engine/Music.h"

using namespace tune;

namespace
{
    constexpr double rate = 44100.0;

    juce::AudioBuffer<float> make (double seconds, const std::function<float (int)>& fn)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, fn (i));
        return b;
    }

    float sine (double hz, int i)    { return (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate); }

    /// A decaying hit every beat at bpm, for seconds: a kick-like 60 Hz thump.
    juce::AudioBuffer<float> drumLoop (double bpm, double seconds)
    {
        const auto beat = (int) (rate * 60.0 / bpm);
        return make (seconds, [beat] (int i)
        {
            const auto t = (i % beat) / rate;
            return 0.8f * (float) std::exp (-t * 30.0) * sine (60.0, i % beat);
        });
    }
}

TEST_CASE ("Fuzzy matching finds letters in order and ranks word starts first", "[palette]")
{
    CHECK (fuzzy::score ("rec", "Record") > 0);
    CHECK (fuzzy::score ("rcd", "Record") > 0);
    CHECK (fuzzy::score ("xyz", "Record") < 0);
    CHECK (fuzzy::score ("", "Anything") == 0);

    // Each word must match.
    CHECK (fuzzy::score ("add ins", "Add Instrument") > 0);
    CHECK (fuzzy::score ("add zzz", "Add Instrument") < 0);

    // A word start beats letters buried in a word; a substring beats scattered letters.
    CHECK (fuzzy::score ("pr", "Piano Roll") > fuzzy::score ("pr", "Snapper"));
    CHECK (fuzzy::score ("mix", "Mixer") > fuzzy::score ("mix", "Maximize"));
    CHECK (fuzzy::score ("ar", "Add Reverb") > fuzzy::score ("ar", "Guitar"));
}

TEST_CASE ("Sample names give tags and tempos", "[samples][analysis]")
{
    CHECK (analysis::tagsFromName ("Kick_01.wav") == juce::StringArray { "kick" });
    CHECK (analysis::tagsFromName ("OpenHat02.wav") == juce::StringArray { "hat" });
    CHECK (analysis::tagsFromName ("808 Long C.wav") == juce::StringArray { "808" });
    CHECK (analysis::tagsFromName ("Drum Loop 120.wav") == juce::StringArray { "loop" });
    CHECK (analysis::tagsFromName ("Pad Warm.wav").isEmpty());
    CHECK (analysis::bpmFromName ("Drum Loop 120.wav") == 120.0);
    CHECK (analysis::bpmFromName ("Groove_92bpm_Am.wav") == 92.0);
    CHECK (analysis::bpmFromName ("Kick_01.wav") == 0.0);
}

TEST_CASE ("Analysis finds a loop's tempo and a chord's key, and tags one-shots by sound", "[samples][analysis]")
{
    // A two-bar drum loop at 128 BPM, named without a tempo.
    const auto loop = drumLoop (128.0, 8 * 60.0 / 128.0);
    const auto loopInfo = analysis::analyse (loop, rate, "Beat.wav");
    CHECK (loopInfo.tags.contains ("loop"));
    CHECK (loopInfo.bpm == Catch::Approx (128.0).margin (0.6));

    // An A minor chord, held: tonal, A minor (or its relative major at worst: check Am).
    const auto chord = make (3.0, [] (int i) { return 0.2f * (sine (220.0, i) + sine (261.63, i) + sine (329.63, i) + sine (440.0, i)); });
    CHECK (analysis::detectKey (chord, rate, false) == "Am");

    // White noise has no key.
    juce::Random random (1);
    const auto noise = make (1.0, [&] (int) { return random.nextFloat() * 0.5f - 0.25f; });
    CHECK (analysis::detectKey (noise, rate, false).isEmpty());

    // One-shots: a short low thump is a kick, a short bright noise burst a hat.
    const auto kick = make (0.4, [] (int i) { return 0.9f * (float) std::exp (-i / rate * 12.0) * sine (55.0, i); });
    CHECK (analysis::analyse (kick, rate, "One.wav").tags == juce::StringArray { "kick" });

    juce::AudioBuffer<float> hat (1, (int) (0.15 * rate));
    {
        // High-passed noise: first difference of white noise, decaying fast.
        float last = 0.0f;
        for (int i = 0; i < hat.getNumSamples(); ++i)
        {
            const auto n = random.nextFloat() * 2.0f - 1.0f;
            hat.setSample (0, i, 0.5f * (n - last) * (float) std::exp (-i / rate * 40.0));
            last = n;
        }
    }
    CHECK (analysis::analyse (hat, rate, "Two.wav").tags == juce::StringArray { "hat" });

    // The name wins over the sound.
    CHECK (analysis::analyse (kick, rate, "Snare 3.wav").tags == juce::StringArray { "snare" });

    // Kicks are closer to kicks than to hats.
    const auto kick2 = make (0.5, [] (int i) { return 0.8f * (float) std::exp (-i / rate * 10.0) * sine (50.0, i); });
    const auto a = analysis::analyse (kick, rate, "A.wav");
    const auto b = analysis::analyse (kick2, rate, "B.wav");
    const auto c = analysis::analyse (hat, rate, "C.wav");
    CHECK (analysis::distance (a, b) < analysis::distance (a, c));
}

TEST_CASE ("The analyser works through the library in the background and caches it", "[samples][analysis]")
{
    test::TempFolder temp;
    const auto kick = test::writeWav (temp.folder.getChildFile ("Kick.wav"), 0.4, [] (int i)
    {
        return 0.9f * (float) std::exp (-i / test::wavRate * 12.0) * (float) std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / test::wavRate);
    });
    const auto loop = test::writeWav (temp.folder.getChildFile ("Groove 100.wav"), 4.8, [] (int i)
    {
        const auto beat = (int) (test::wavRate * 0.6);
        return 0.8f * (float) std::exp (-(i % beat) / test::wavRate * 30.0) * (float) std::sin (juce::MathConstants<double>::twoPi * 60.0 * (i % beat) / test::wavRate);
    });

    const auto cacheFile = temp.folder.getChildFile ("Cache").getChildFile ("Analysis.xml");
    {
        SampleAnalyser analyser (cacheFile);
        analyser.setFiles ({ kick, loop });
        REQUIRE (analyser.waitUntilIdle (30000));
        REQUIRE (analyser.get (kick).has_value());
        CHECK (analyser.get (kick)->tags.contains ("kick"));
        REQUIRE (analyser.get (loop).has_value());
        CHECK (analyser.get (loop)->bpm == 100.0); // the name's
    }

    // A new analyser reads the cache and has nothing to do.
    CHECK (cacheFile.existsAsFile());
    SampleAnalyser again (cacheFile);
    CHECK (again.get (kick).has_value());
    again.setFiles ({ kick, loop });
    CHECK (again.getNumPending() == 0);
}

TEST_CASE ("Samples shift the short way into the project's key", "[samples][key]")
{
    const auto key = [] (const char* k) { return *music::parseKey (k); };
    CHECK (music::semitonesToKey (key ("C"), key ("D")) == 2);
    CHECK (music::semitonesToKey (key ("C"), key ("Bb")) == -2);
    CHECK (music::semitonesToKey (key ("Am"), key ("C")) == 0);     // relative keys
    CHECK (music::semitonesToKey (key ("Am"), key ("Em")) == -5);   // C to G, down a fourth
    CHECK (music::semitonesToKey (key ("F#"), key ("C")) == -6);
    CHECK (music::semitonesToKey (key ("G"), key ("G")) == 0);
}

TEST_CASE ("A synced preview plays a loop at the project tempo", "[samples][preview]")
{
    test::TempFolder temp;
    // Four beats at 100 BPM: 2.4 s.
    const auto loop = test::writeWav (temp.folder.getChildFile ("Groove.wav"), 2.4, [] (int i)
    {
        const auto beat = (int) (test::wavRate * 0.6);
        return 0.5f * (float) std::exp (-(i % beat) / test::wavRate * 30.0) * (float) std::sin (juce::MathConstants<double>::twoPi * 80.0 * (i % beat) / test::wavRate);
    });

    auto p = Project::createNew (test::engine());
    p->setBpm (120.0);
    auto& preview = test::engine().getSamplePreview();

    preview.play (loop, &p->getEdit());
    CHECK (preview.getLengthSeconds() == Catch::Approx (2.4).margin (0.05));

    preview.play (loop, &p->getEdit(), { 100.0, 0 });
    CHECK (preview.getLengthSeconds() == Catch::Approx (2.0).margin (0.05));

    // A pitch shift alone keeps the length.
    preview.play (loop, &p->getEdit(), { 0.0, 3 });
    CHECK (preview.getLengthSeconds() == Catch::Approx (2.4).margin (0.05));

    preview.stop();
}

TEST_CASE ("Scales: degrees, snapping and stepping", "[key]")
{
    const auto key = [] (const char* k) { return *music::parseKey (k); };
    const auto c = key ("C"), am = key ("Am"), d = key ("D");

    CHECK (music::isInScale (c, 60));           // C
    CHECK_FALSE (music::isInScale (c, 61));     // C#
    CHECK (music::isInScale (am, 67));          // G is in A natural minor
    CHECK_FALSE (music::isInScale (am, 68));    // G# isn't
    CHECK (music::isInScale (d, 66));           // F#
    CHECK_FALSE (music::isInScale (d, 65));     // F

    CHECK (music::scaleDegree (am, 57) == 0);   // A, the tonic
    CHECK (music::scaleDegree (am, 60) == 2);   // C, the third

    CHECK (music::snapToScale (c, 61) == 60);   // C# goes down to C
    CHECK (music::snapToScale (c, 64) == 64);
    CHECK (music::snapToScale (d, 65) == 64);   // F goes down to E in D major
    CHECK (music::snapToScale (c, 0) == 0);
    CHECK (music::snapToScale (d, 0) == 1);     // C in D major: nothing below 0, so up to C#

    CHECK (music::scaleStep (c, 60, 1) == 62);
    CHECK (music::scaleStep (c, 64, 1) == 65);  // E to F
    CHECK (music::scaleStep (c, 60, -1) == 59);
    CHECK (music::scaleStep (c, 61, 2) == 64);  // C# snaps to C, then two steps
    CHECK (music::scaleStep (c, 127, 3) == 127);

    CHECK (music::semitonesToTonic (key ("F"), am) == 4);
    CHECK (music::semitonesToTonic (key ("B"), c) == 1);
    CHECK (music::semitonesToTonic (key ("Gm"), key ("C")) == 5);
}

TEST_CASE ("Chords stack in the key or by their shape", "[key]")
{
    const auto am = *music::parseKey ("Am");
    using V = std::vector<int>;

    CHECK (music::chordNotes (music::Chord::inKeyTriad, 57, am) == V { 57, 60, 64 });          // A minor
    CHECK (music::chordNotes (music::Chord::inKeyTriad, 60, am) == V { 60, 64, 67 });          // C major
    CHECK (music::chordNotes (music::Chord::inKeyTriad, 59, am) == V { 59, 62, 65 });          // B diminished
    CHECK (music::chordNotes (music::Chord::inKeySeventh, 62, am) == V { 62, 65, 69, 72 });    // Dm7
    CHECK (music::chordNotes (music::Chord::inKeyTriad, 61, am) == V { 60, 64, 67 });          // C# snaps to C
    CHECK (music::chordNotes (music::Chord::inKeyTriad, 60, std::nullopt) == V { 60, 64, 67 }); // no key: major
    CHECK (music::chordNotes (music::Chord::minor7, 60, std::nullopt) == V { 60, 63, 67, 70 });
    CHECK (music::chordNotes (music::Chord::power, 120, std::nullopt) == V { 120, 127 });     // the octave is off the top
}

TEST_CASE ("Key lock is undoable and a sampler is pitched into the key", "[key]")
{
    test::TempFolder temp;
    const auto wav = test::writeWav (temp.folder.getChildFile ("Bass F.wav"), 0.5, [] (int i)
    {
        return 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 87.3 * i / test::wavRate);
    });

    auto p = Project::createNew (test::engine());
    juce::String error;
    p->beginUndoStep();
    auto* track = p->addSamplerChannel (wav, error);
    REQUIRE (track != nullptr);

    // No key: nothing to fit.
    CHECK (p->fitSamplerToKey (*track, "F", true) == 0);

    p->beginUndoStep();
    p->setKey ("Am");
    p->beginUndoStep();
    p->setScaleLocked (true);
    CHECK (p->isScaleLocked());

    p->beginUndoStep();
    CHECK (p->fitSamplerToKey (*track, "F", true) == 4);    // a one-shot onto A
    auto* sampler = dynamic_cast<SamplerPlugin*> (p->getInstrument (*track));
    REQUIRE (sampler != nullptr);
    CHECK (sampler->tuneParam->getCurrentValue() == Catch::Approx (4.0f));

    CHECK (p->fitSamplerToKey (*track, "Dm", false) == -5); // a loop in Dm: F to C, the short way
    CHECK (sampler->tuneParam->getCurrentValue() == Catch::Approx (-5.0f));

    p->undo();   // takes back the last fit step (both fits are one step)
    CHECK (sampler->tuneParam->getCurrentValue() == Catch::Approx (0.0f));
    p->undo();
    CHECK_FALSE (p->isScaleLocked());
    CHECK (p->getKey() == "Am");
}
