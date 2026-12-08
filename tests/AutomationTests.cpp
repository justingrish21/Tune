#include "TestHelpers.h"
#include "engine/SamplerPlugin.h"

#include <catch2/catch_approx.hpp>

using namespace tune;
using Catch::Matchers::WithinAbs;

namespace
{
    /// A sampler channel playing a 0.25 sine from 0 for `seconds` (a plain clip, not a pattern,
    /// so it sounds in pattern and song mode alike).
    te::AudioTrack& sineChannel (Project& p, const juce::File& folder, double seconds)
    {
        auto wav = test::writeWav (folder.getChildFile ("Sine.wav"), seconds, [] (int i)
        {
            return 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * i / test::wavRate);
        });

        juce::String error;
        auto* track = p.addSamplerChannel (wav, error);
        REQUIRE (track != nullptr);
        test::addNote (*track, 60, seconds);
        return *track;
    }

    te::AudioTrack& automate (Project& p, te::AutomatableParameter& param, double startBeats = 0.0)
    {
        juce::String error;
        p.beginUndoStep();
        auto* track = p.createAutomation (param, 0, startBeats, error);
        INFO (error);
        REQUIRE (track != nullptr);
        test::settle (p);
        return *track;
    }

    juce::Array<Project::AutomationPoint> pts (std::initializer_list<Project::AutomationPoint> list)
    {
        return juce::Array<Project::AutomationPoint> (list.begin(), (int) list.size());
    }

    /// Loud for the first half of each clip, silent for the second.
    juce::Array<Project::AutomationPoint> loudThenSilent (float loud)
    {
        return pts ({ { 0.0, loud, 0.0f }, { 2.0, loud, 0.0f }, { 2.0, 0.0f, 0.0f }, { 4.0, 0.0f, 0.0f } });
    }

    juce::Array<te::Clip*> patternCopies (Project& p, te::AudioTrack& track)
    {
        juce::Array<te::Clip*> copies;

        for (auto* c : track.getClips())
            if (! Project::isAutomationClip (*c))
                copies.add (c);

        return copies;
    }

    constexpr int samplesPerBeat = 22050; // 120 bpm at 44.1 kHz
}

TEST_CASE ("Creating automation makes a channel, a song clip and a copy per pattern", "[automation]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder, 2.0);
    test::settle (*p);

    const auto channels = p->getChannels().size();
    auto* vol = channel.getVolumePlugin()->volParam.get();
    auto& auto1 = automate (*p, *vol);

    CHECK (Project::isAutomationTrack (auto1));
    CHECK (p->getChannels().size() == channels); // not an instrument channel
    CHECK (p->getAutomationTracks().size() == 1);
    CHECK (p->getAutomationParameter (auto1) == vol);
    CHECK (auto1.getName() == channel.getName() + " " + vol->getParameterName());
    CHECK (p->getAutomationLength (auto1) == 4.0);

    // Flat at the control's current value.
    const auto now = vol->valueRange.convertTo0to1 (vol->getCurrentBaseValue());
    const auto points = p->getAutomationPoints (auto1);
    REQUIRE (points.size() == 2);
    CHECK (points[0].beat == 0.0);
    CHECK (points[1].beat == 4.0);
    CHECK_THAT (points[0].value, WithinAbs (now, 1.0e-6));
    CHECK_THAT (p->getAutomationValueAt (auto1, 2.0), WithinAbs (now, 1.0e-5));

    REQUIRE (p->getAutomationClips().size() == 1);
    CHECK (p->getSongClips().contains (p->getAutomationClips()[0]));
    CHECK (patternCopies (*p, auto1).size() == 1);
    CHECK (p->getPatternClips (p->getCurrentPattern()).contains (patternCopies (*p, auto1)[0]));

    // A new pattern gets a copy; deleting it takes the copy away; undo brings it back.
    p->beginUndoStep();
    const auto second = p->addPattern();
    test::settle (*p);
    CHECK (patternCopies (*p, auto1).size() == 2);
    CHECK (p->getPatternClips (second).size() == 1);

    p->beginUndoStep();
    p->deletePattern (second);
    test::settle (*p);
    CHECK (patternCopies (*p, auto1).size() == 1);

    p->undo();
    test::settle (*p);
    CHECK (patternCopies (*p, auto1).size() == 2);

    // Undoing the creation takes the channel away, redo brings it back with its points.
    p->undo();
    test::settle (*p);
    p->undo();
    test::settle (*p);
    CHECK (p->getAutomationTracks().isEmpty());
    CHECK (p->getAutomationClips().isEmpty());

    p->redo();
    test::settle (*p);
    REQUIRE (p->getAutomationTracks().size() == 1);
    CHECK (p->getAutomationPoints (*p->getAutomationTracks()[0]) == points);
    CHECK (p->getAutomationClips().size() == 1);
}

TEST_CASE ("An automation clip drives a channel's volume in song and pattern mode", "[automation]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder, 6.0); // 12 beats
    test::settle (*p);

    auto* vol = channel.getVolumePlugin()->volParam.get();
    const auto full = vol->valueRange.convertTo0to1 (vol->getCurrentBaseValue());
    auto& lane = automate (*p, *vol);

    p->beginUndoStep();
    p->setAutomationPoints (lane, loudThenSilent (full));
    test::settle (*p);

    // The song clip is beats 0-4, so the song is bar 1 and the pattern's slot is bar 3 (beats 8-12,
    // after a bar's gap): both play the curve, loud then silent.
    REQUIRE (p->getAutomationClips().size() == 1);
    REQUIRE (patternCopies (*p, lane).size() == 1);
    CHECK_THAT (patternCopies (*p, lane)[0]->getPosition().getStart().inSeconds(), WithinAbs (4.0, 1.0e-6));

    auto b = test::render (*p);
    CHECK (test::peak (b, 2000, 2 * samplesPerBeat - 2000) > 0.1f);                     // song, loud
    CHECK (test::peak (b, 2 * samplesPerBeat + 4000, 4 * samplesPerBeat - 500) < 0.001f); // song, silent
    CHECK (test::peak (b, 8 * samplesPerBeat + 2000, 10 * samplesPerBeat - 2000) > 0.1f); // pattern, loud
    CHECK (test::peak (b, 10 * samplesPerBeat + 4000, 12 * samplesPerBeat - 500) < 0.001f); // pattern, silent
    CHECK (test::peak (b, 4 * samplesPerBeat + 2000, 8 * samplesPerBeat - 2000) > 0.1f);  // the gap: no curve, the knob

    // Undo puts the flat line back: loud all through.
    p->undo();
    test::settle (*p);
    CHECK_THAT (p->getAutomationValueAt (lane, 3.0), WithinAbs (full, 1.0e-5));
    b = test::render (*p);
    CHECK (test::peak (b, 2 * samplesPerBeat + 4000, 4 * samplesPerBeat - 500) > 0.1f);

    p->redo();
    test::settle (*p);
    CHECK_THAT (p->getAutomationValueAt (lane, 3.0), WithinAbs (0.0, 1.0e-5));
}

TEST_CASE ("Automation clips move, and points and length are kept tidy", "[automation]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder, 2.0);
    test::settle (*p);

    auto& lane = automate (*p, *channel.getVolumePlugin()->panParam, 8.0);
    auto* clip = p->getAutomationClips()[0];
    CHECK (p->getAutomationClipStart (*clip) == 8.0);
    CHECK_THAT (clip->getPosition().getStart().inSeconds(), WithinAbs (4.0, 1.0e-6));

    // Out-of-range points are clamped and sorted.
    p->beginUndoStep();
    p->setAutomationPoints (lane, pts ({ { 3.0, 2.0f, 0.0f }, { -1.0, 0.5f, 5.0f }, { 9.0, 0.25f, 0.0f } }));
    const auto points = p->getAutomationPoints (lane);
    REQUIRE (points.size() == 3);
    CHECK (points[0].beat == 0.0);
    CHECK (points[0].curve == 1.0f);
    CHECK (points[1].value == 1.0f);
    CHECK (points[2].beat == 4.0);

    // Moving is undoable; the position follows.
    p->beginUndoStep();
    p->moveAutomationClip (*clip, 3, 2.0);
    test::settle (*p);
    CHECK (p->getAudioClipLane (*clip) == 3);
    CHECK_THAT (clip->getPosition().getStart().inSeconds(), WithinAbs (1.0, 1.0e-6));

    p->undo();
    test::settle (*p);
    clip = p->getAutomationClips()[0];
    CHECK (p->getAutomationClipStart (*clip) == 8.0);
    CHECK_THAT (clip->getPosition().getStart().inSeconds(), WithinAbs (4.0, 1.0e-6));

    // Shortening drops the points past the end and keeps the value there.
    p->beginUndoStep();
    p->setAutomationLength (lane, 2.0);
    test::settle (*p);
    CHECK (p->getAutomationLength (lane) == 2.0);
    CHECK (p->getAutomationPoints (lane).getLast().beat == 2.0);
    CHECK_THAT (clip->getPosition().getLength().inSeconds(), WithinAbs (1.0, 1.0e-6));

    // Removing a clip leaves the channel and its pattern copies.
    p->beginUndoStep();
    p->removeAutomationClip (*clip);
    test::settle (*p);
    CHECK (p->getAutomationClips().isEmpty());
    CHECK (p->getAutomationTracks().size() == 1);
}

TEST_CASE ("The master volume can be automated", "[automation]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    sineChannel (*p, temp.folder, 2.0);
    test::settle (*p);

    auto* vol = p->getEdit().getMasterVolumePlugin()->volParam.get();
    const auto full = vol->valueRange.convertTo0to1 (vol->getCurrentBaseValue());
    auto& lane = automate (*p, *vol);
    CHECK (lane.getName() == "Master " + vol->getParameterName());
    CHECK (p->getAutomationParameter (lane) == vol);

    p->beginUndoStep();
    p->setAutomationPoints (lane, pts ({ { 0.0, 0.0f, 0.0f }, { 2.0, 0.0f, 0.0f }, { 2.0, full, 0.0f }, { 4.0, full, 0.0f } }));
    test::settle (*p);

    auto b = test::render (*p);
    CHECK (test::peak (b, 2000, 2 * samplesPerBeat - 2000) < 0.001f);
    CHECK (test::peak (b, 2 * samplesPerBeat + 2000, 4 * samplesPerBeat - 2000) > 0.05f);
}

TEST_CASE ("Automation is saved with the project", "[automation][file]")
{
    test::TempFolder temp;
    const auto file = temp.folder.getChildFile ("Auto.tune");
    juce::Array<Project::AutomationPoint> points;
    juce::String name;

    {
        auto p = Project::createNew (test::engine());
        auto& channel = sineChannel (*p, temp.folder, 2.0);
        test::settle (*p);
        auto& lane = automate (*p, *channel.getVolumePlugin()->volParam);
        p->setAutomationPoints (lane, loudThenSilent (0.7f));
        points = p->getAutomationPoints (lane);
        name = lane.getName();
        test::settle (*p);
        REQUIRE (p->saveAs (file));
    }

    juce::String error;
    auto loaded = Project::load (test::engine(), file, error);
    INFO (error);
    REQUIRE (loaded != nullptr);
    test::settle (*loaded);

    REQUIRE (loaded->getAutomationTracks().size() == 1);
    auto& lane = *loaded->getAutomationTracks()[0];
    CHECK (lane.getName() == name);
    CHECK (loaded->getAutomationPoints (lane) == points);
    REQUIRE (loaded->getAutomationParameter (lane) != nullptr);
    CHECK (loaded->getAutomationParameter (lane) == loaded->getChannels()[0]->getVolumePlugin()->volParam.get());
    CHECK (loaded->getAutomationClips().size() == 1);
    CHECK_THAT (loaded->getAutomationValueAt (lane, 3.0), WithinAbs (0.0, 1.0e-5));
}

TEST_CASE ("Muting an automation channel hands the control back to its knob", "[automation]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder, 2.0);
    test::settle (*p);

    auto* vol = channel.getVolumePlugin()->volParam.get();
    const auto full = vol->valueRange.convertTo0to1 (vol->getCurrentBaseValue());
    auto& lane = automate (*p, *vol);
    p->beginUndoStep();
    p->setAutomationPoints (lane, loudThenSilent (full));
    test::settle (*p);

    auto silentHalf = [&]
    {
        auto b = test::render (*p);
        return test::peak (b, 2 * samplesPerBeat + 4000, 4 * samplesPerBeat - 500);
    };

    CHECK (silentHalf() < 0.001f);

    p->beginUndoStep();
    p->setAutomationMuted (lane, true);
    test::settle (*p);
    CHECK (lane.isMuted (false));
    CHECK (p->getAutomationPoints (lane).size() == 4); // the points are kept
    CHECK (silentHalf() > 0.1f);

    // Points edited while muted stay silent until unmuted.
    p->beginUndoStep();
    p->setAutomationPoints (lane, pts ({ { 0.0, 0.0f, 0.0f }, { 4.0, 0.0f, 0.0f } }));
    test::settle (*p);
    CHECK (silentHalf() > 0.1f);

    p->undo();
    test::settle (*p);
    p->undo();
    test::settle (*p);
    CHECK (! lane.isMuted (false));
    CHECK (silentHalf() < 0.001f);
}

TEST_CASE ("A knob linked to a MIDI controller follows it, per project or in every project", "[automation][link]")
{
    test::TempFolder temp;
    auto& settings = test::engine().getSettings();
    const auto savedLinks = settings.getValue ("tune.controllerLinks");
    settings.removeValue ("tune.controllerLinks");

    auto p = Project::createNew (test::engine());
    auto& one = sineChannel (*p, temp.folder, 1.0);
    auto& two = sineChannel (*p, temp.folder, 1.0);
    test::settle (*p);

    auto& pcm = p->getEdit().getParameterControlMappings();
    auto* vol1 = one.getVolumePlugin()->volParam.get();
    auto* vol2 = two.getVolumePlugin()->volParam.get();
    auto* pan1 = one.getVolumePlugin()->panParam.get();
    auto normalised = [] (te::AutomatableParameter* a) { return a->valueRange.convertTo0to1 (a->getCurrentValue()); };
    constexpr int cc7 = 0x10007, cc10 = 0x1000a; // Tracktion's numbers for CC 7 and CC 10

    // Nothing linked: a controller move moves nothing.
    const auto before = normalised (vol1);
    pcm.sendChange (cc7, 0.3f, 1);
    CHECK (normalised (vol1) == Catch::Approx (before));

    // Link the first channel's volume to the next controller moved.
    juce::String told;
    p->onControllerLinked = [&] (const juce::String& s) { told = s; };
    p->beginUndoStep();
    p->startLinkingController (*vol1, false);
    CHECK (p->getParameterBeingLinked() == vol1);
    pcm.sendChange (cc7, 0.3f, 1);
    test::settle (*p);
    CHECK (p->getParameterBeingLinked() == nullptr);
    CHECK (told.contains ("CC 7"));
    REQUIRE (p->getControllerLink (*vol1).has_value());
    CHECK (p->getControllerLink (*vol1)->controller == cc7);
    CHECK (! p->getControllerLink (*vol1)->allProjects);
    CHECK (normalised (vol1) == Catch::Approx (0.3f).margin (0.01));

    // Undo takes the link back and redo restores it. Checked straight away: later moves of
    // the knob are undo steps of their own once Tracktion's 350 ms transaction timer fires,
    // which on a slow machine can come between any two lines below.
    p->undo();
    test::settle (*p);
    CHECK (! p->getControllerLink (*vol1).has_value());
    p->redo();
    test::settle (*p);
    REQUIRE (p->getControllerLink (*vol1).has_value());

    pcm.sendChange (cc7, 0.6f, 1);
    CHECK (normalised (vol1) == Catch::Approx (0.6f).margin (0.01));
    pcm.sendChange (cc7, 0.1f, 2); // another MIDI channel: not this link
    CHECK (normalised (vol1) == Catch::Approx (0.6f).margin (0.01));
    CHECK (normalised (vol2) != Catch::Approx (0.1f).margin (0.01));

    // The link is saved with the project.
    const auto file = temp.folder.getChildFile ("Linked.tune");
    juce::String error;
    REQUIRE (p->saveAs (file));
    {
        auto reloaded = Project::load (test::engine(), file, error);
        REQUIRE (reloaded != nullptr);
        test::settle (*reloaded);
        auto* reloadedVol = reloaded->getChannels().getFirst()->getVolumePlugin()->volParam.get();
        CHECK (reloaded->getControllerLink (*reloadedVol).has_value());
        reloaded->getEdit().getParameterControlMappings().sendChange (cc7, 0.2f, 1);
        CHECK (normalised (reloadedVol) == Catch::Approx (0.2f).margin (0.01));
    }

    // Cancelling leaves nothing linked.
    p->startLinkingController (*pan1, false);
    p->cancelLinkingController();
    pcm.sendChange (cc10, 0.9f, 1);
    CHECK (! p->getControllerLink (*pan1).has_value());

    // A link for every project names the role: the selected channel's volume.
    CHECK (p->canLinkForAllProjects (*vol1));
    p->startLinkingController (*vol1, true);
    pcm.sendChange (cc7, 0.5f, 1);
    REQUIRE (p->getControllerLink (*vol2).has_value()); // same role, so it shows on every channel
    CHECK (p->getControllerLink (*vol2)->allProjects);

    p->setSelectedChannel (&two);
    pcm.sendChange (cc7, 0.15f, 1);
    CHECK (normalised (vol2) == Catch::Approx (0.15f).margin (0.01));
    CHECK (normalised (vol1) == Catch::Approx (0.5f).margin (0.01));

    // ... and works in another project too.
    {
        auto other = Project::createNew (test::engine());
        auto& three = sineChannel (*other, temp.folder, 1.0);
        test::settle (*other);
        other->setSelectedChannel (&three);
        auto* vol3 = three.getVolumePlugin()->volParam.get();
        other->getEdit().getParameterControlMappings().sendChange (cc7, 0.7f, 1);
        CHECK (normalised (vol3) == Catch::Approx (0.7f).margin (0.01));
    }

    p->unlinkController (*vol2);
    CHECK (! p->getControllerLink (*vol1).has_value());

    if (savedLinks.isEmpty())
        settings.removeValue ("tune.controllerLinks");
    else
        settings.setValue ("tune.controllerLinks", savedLinks);
}
