#include "TestHelpers.h"
#include "engine/SamplerPlugin.h"

#include <catch2/catch_approx.hpp>

using namespace tune;

namespace
{
    /// A sampler channel playing a 441 Hz sine for a second.
    te::AudioTrack& sineChannel (Project& p, const juce::File& folder)
    {
        auto wav = test::writeWav (folder.getChildFile ("Sine.wav"), 1.0, [] (int i)
        {
            return 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * i / test::wavRate);
        });

        juce::String error;
        auto* track = p.addSamplerChannel (wav, error);
        REQUIRE (track != nullptr);
        test::addNote (*track, 60, 1.0);
        return *track;
    }

    float loudness (Project& p)
    {
        auto b = test::render (p);
        return test::peak (b, 0, b.getNumSamples());
    }

    te::AudioTrack& newInsert (Project& p)
    {
        juce::String error;
        auto* insert = p.addInsert (error);
        INFO (error);
        REQUIRE (insert != nullptr);
        return *insert;
    }
}

TEST_CASE ("Inserts are mixer tracks, not channels, and channels play into them undoably", "[mixer][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder);
    test::pumpMessages (100);

    p->beginUndoStep();
    auto& insert1 = newInsert (*p);
    auto& insert2 = newInsert (*p);
    test::pumpMessages (100);

    CHECK (insert1.getName() == "Insert 1");
    CHECK (insert2.getName() == "Insert 2");
    CHECK (Project::isInsert (insert1));
    CHECK_FALSE (Project::isInsert (channel));
    CHECK (p->getChannels().size() == 1);
    CHECK (p->getInserts().size() == 2);
    CHECK (p->getChannelInsert (channel) == nullptr);   // the master

    p->beginUndoStep();
    p->setChannelInsert (channel, &insert2);
    CHECK (p->getChannelInsert (channel) == &insert2);
    CHECK (p->getChannelsRoutedTo (insert2).contains (&channel));
    CHECK (p->getChannelsRoutedTo (insert1).isEmpty());

    p->undo();
    CHECK (p->getChannelInsert (channel) == nullptr);
    p->redo();
    CHECK (p->getChannelInsert (channel) == &insert2);

    // Removing an insert sends its channels back to the master.
    p->beginUndoStep();
    p->removeInsert (insert2);
    test::pumpMessages (100);
    CHECK (p->getInserts().size() == 1);
    CHECK (p->getChannelInsert (channel) == nullptr);

    // The mixer has a limit.
    juce::String error;
    while (p->getInserts().size() < Project::maxInserts)
        REQUIRE (p->addInsert (error) != nullptr);

    CHECK (p->addInsert (error) == nullptr);
    CHECK (error.isNotEmpty());
}

TEST_CASE ("A channel's sound goes through its insert's fader and mute, then the master", "[mixer][render]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder);
    auto& insert = newInsert (*p);
    test::pumpMessages (100);

    const auto direct = loudness (*p);
    REQUIRE (direct > 0.1f);

    p->setChannelInsert (channel, &insert);
    CHECK (loudness (*p) == Catch::Approx (direct).margin (0.02));

    p->setChannelVolumeDb (insert, -100.0f);   // the insert's fader all the way down
    CHECK (loudness (*p) < 0.001f);

    p->setChannelVolumeDb (insert, 0.0f);
    insert.setMute (true);
    CHECK (loudness (*p) < 0.001f);
    insert.setMute (false);

    // Back to the master: the insert's fader no longer matters.
    p->setChannelVolumeDb (insert, -100.0f);
    p->setChannelInsert (channel, nullptr);
    CHECK (loudness (*p) > 0.1f);

    p->setMasterVolumeDb (-100.0f);
    CHECK (loudness (*p) < 0.001f);
    p->setMasterVolumeDb (0.0f);
    CHECK (p->getMasterVolumeDb() == Catch::Approx (0.0f).margin (0.01));
}

TEST_CASE ("An insert sends to another insert, post-fader, without loops", "[mixer][render][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder);
    auto& a = newInsert (*p);
    auto& b = newInsert (*p);
    auto& c = newInsert (*p);
    p->setChannelInsert (channel, &a);
    test::pumpMessages (100);

    const auto aAlone = loudness (*p);
    REQUIRE (aAlone > 0.1f);

    CHECK_FALSE (p->canSend (a, a));
    CHECK (p->canSend (a, b));

    p->beginUndoStep();
    p->addSend (a, b);
    CHECK (p->getSendTargets (a) == juce::Array<te::AudioTrack*> { &b });
    CHECK (p->getSendLevelDb (a, b) == Catch::Approx (0.0f).margin (0.01));
    CHECK_FALSE (p->canSend (b, a));          // would loop
    p->addSend (b, c);
    CHECK_FALSE (p->canSend (c, a));          // a -> b -> c -> a would loop too
    CHECK (p->getEffects (b).isEmpty());      // the aux return and send aren't effects

    // A's sound reaches the master directly and through B: twice as loud, in phase.
    p->setChannelVolumeDb (c, -100.0f);
    CHECK (loudness (*p) == Catch::Approx (aAlone * 2.0f).margin (0.03));

    // Post-fader: A's fader turns the send down too.
    p->setChannelVolumeDb (a, -100.0f);
    CHECK (loudness (*p) < 0.001f);
    p->setChannelVolumeDb (a, 0.0f);

    p->setSendLevelDb (a, b, -100.0f);
    CHECK (loudness (*p) == Catch::Approx (aAlone).margin (0.02));

    p->beginUndoStep();
    p->removeSend (a, b);
    CHECK (p->getSendTargets (a).isEmpty());
    CHECK (p->getSendLevelDb (a, b) < -99.0f);
    p->undo();
    CHECK (p->getSendTargets (a).size() == 1);
}

TEST_CASE ("The master has effects, a fader and a pan, kept apart from its meter", "[mixer]")
{
    auto p = Project::createNew (test::engine());
    auto& master = p->getEdit().getMasterPluginList();
    juce::String error;

    CHECK (p->getEffects (master).isEmpty());
    REQUIRE (p->addEffect (master, test::builtIn<te::ReverbPlugin> (false), error) != nullptr);
    REQUIRE (p->addEffect (master, test::builtIn<te::DelayPlugin> (false), error) != nullptr);

    auto effects = p->getEffects (master);
    REQUIRE (effects.size() == 2);
    CHECK (dynamic_cast<te::ReverbPlugin*> (effects[0]) != nullptr);

    p->moveEffect (master, 1, 0);
    CHECK (dynamic_cast<te::DelayPlugin*> (p->getEffects (master)[0]) != nullptr);
    CHECK (p->getMasterMeter() != nullptr);

    p->setMasterPan (-0.5f);
    CHECK (p->getMasterPan() == Catch::Approx (-0.5f));
}

TEST_CASE ("Inserts, routing and sends are saved with the project", "[mixer][file]")
{
    test::TempFolder temp;
    auto file = temp.folder.getChildFile ("Mix.tune");

    {
        auto p = Project::createNew (test::engine());
        auto& channel = sineChannel (*p, temp.folder);
        auto& a = newInsert (*p);
        auto& b = newInsert (*p);
        a.setName ("Drums");
        p->setChannelInsert (channel, &a);
        p->addSend (a, b);
        p->setSendLevelDb (a, b, -6.0f);
        p->setChannelVolumeDb (b, -3.0f);
        test::pumpMessages (100);
        REQUIRE (p->saveAs (file));
    }

    juce::String error;
    auto p = Project::load (test::engine(), file, error);
    INFO (error);
    REQUIRE (p != nullptr);

    auto inserts = p->getInserts();
    REQUIRE (inserts.size() == 2);
    REQUIRE (p->getChannels().size() == 1);
    CHECK (inserts[0]->getName() == "Drums");
    CHECK (p->getChannelInsert (*p->getChannels()[0]) == inserts[0]);
    CHECK (p->getSendTargets (*inserts[0]) == juce::Array<te::AudioTrack*> { inserts[1] });
    CHECK (p->getSendLevelDb (*inserts[0], *inserts[1]) == Catch::Approx (-6.0f).margin (0.05));
    CHECK (p->getChannelVolumeDb (*inserts[1]) == Catch::Approx (-3.0f).margin (0.05));
}

TEST_CASE ("The inspector edits the selected mixer track's effects, or else the selected channel's", "[mixer]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder);
    auto& insert = newInsert (*p);
    p->setSelectedChannel (&channel);

    CHECK_FALSE (p->isMixerTrackSelected());
    CHECK (p->getSelectedEffectList() == &channel.pluginList);
    CHECK (p->getSelectedEffectListName() == channel.getName());

    p->setSelectedMixerTrack (&insert);
    CHECK (p->isMixerTrackSelected());
    CHECK (p->getSelectedMixerTrack() == &insert);
    CHECK (p->getSelectedEffectList() == &insert.pluginList);
    CHECK (p->getSelectedChannel() == &channel);   // live MIDI still plays the channel

    p->setSelectedMixerTrack (nullptr);
    CHECK (p->isMixerTrackSelected());
    CHECK (p->getSelectedEffectList() == &p->getEdit().getMasterPluginList());
    CHECK (p->getSelectedEffectListName() == "Master");

    // Picking the same channel again goes back to it.
    p->setSelectedChannel (&channel);
    CHECK_FALSE (p->isMixerTrackSelected());

    // A deleted insert is no longer selected.
    p->setSelectedMixerTrack (&insert);
    p->removeInsert (insert);
    test::pumpMessages (100);
    CHECK_FALSE (p->isMixerTrackSelected());
    CHECK (p->getSelectedEffectList() == &channel.pluginList);
}

TEST_CASE ("Freezing renders a channel to audio, even one playing into an insert", "[mixer][freeze]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder);
    auto& insert = newInsert (*p);
    p->setChannelInsert (channel, &insert);
    test::pumpMessages (100);

    juce::String error;
    REQUIRE (p->freezeChannel (channel, error));
    INFO (error);
    CHECK (p->isChannelFrozen (channel));
    CHECK (p->getChannelInsert (channel) == &insert);      // routing is back
    CHECK (p->getEffects (channel).isEmpty());             // the freeze point isn't an effect

    // The frozen audio has the channel's sound in it.
    auto freezeFile = te::TemporaryFileManager::getFreezeFileForTrack (channel);
    REQUIRE (freezeFile.existsAsFile());
    // Freeze files are in Tracktion's own float format.
    auto* format = test::engine().get().getAudioFileFormatManager().getFrozenFileFormat();
    std::unique_ptr<juce::AudioFormatReader> reader (format->createReaderFor (freezeFile.createInputStream().release(), true));
    REQUIRE (reader != nullptr);
    juce::AudioBuffer<float> audio ((int) reader->numChannels, (int) reader->lengthInSamples);
    reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
    CHECK (test::peak (audio, 0, audio.getNumSamples()) > 0.1f);

    p->unfreezeChannel (channel);
    CHECK_FALSE (p->isChannelFrozen (channel));
}

TEST_CASE ("Bouncing a channel's pattern makes a sampler channel that sounds the same", "[mixer][freeze][render][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    juce::String error;

    // A one-bar pattern with one step on.
    auto wav = test::writeWav (temp.folder.getChildFile ("Sine.wav"), 0.4, [] (int i)
    {
        return 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * i / test::wavRate);
    });
    auto* channel = p->addSamplerChannel (wav, error);
    REQUIRE (channel != nullptr);
    p->setLoopBars (1);
    p->setStep (*channel, 0, true);
    auto& insert = newInsert (*p);
    p->setChannelInsert (*channel, &insert);
    test::pumpMessages (100);

    const auto reference = test::render (*p);
    const auto original = test::peak (reference, 0, (int) (0.3 * 44100));
    REQUIRE (original > 0.05f);

    CHECK (p->bounceChannel (insert, temp.folder, error) == nullptr);   // no notes there
    CHECK (error.isNotEmpty());

    p->beginUndoStep();
    auto* bounced = p->bounceChannel (*channel, temp.folder.getChildFile ("Bounces"), error);
    INFO (error);
    REQUIRE (bounced != nullptr);
    test::pumpMessages (100);

    CHECK (p->getChannels().size() == 2);
    CHECK (channel->isMuted (false));
    CHECK (p->getChannelInsert (*bounced) == &insert);
    CHECK (p->getSelectedChannel() == bounced);
    CHECK (temp.folder.getChildFile ("Bounces").getNumberOfChildFiles (juce::File::findFiles, "*.wav") == 1);

    // With the original muted, the bounce alone plays the same sound.
    auto b = test::render (*p);
    CHECK (test::peak (b, 0, (int) (0.3 * 44100)) == Catch::Approx (original).margin (0.01));

    p->undo();
    test::pumpMessages (100);
    CHECK (p->getChannels().size() == 1);
    CHECK_FALSE (channel->isMuted (false));   // the original plays again
}

