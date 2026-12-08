#include "TestHelpers.h"

using namespace tune;

namespace
{
    juce::PluginDescription synth()     { return test::builtIn<te::FourOscPlugin> (true); }
    juce::PluginDescription reverb()    { return test::builtIn<te::ReverbPlugin> (false); }
    juce::PluginDescription delay()     { return test::builtIn<te::DelayPlugin> (false); }

    te::AudioTrack& addSynthChannel (Project& p)
    {
        juce::String error;
        auto* t = p.addInstrumentChannel (synth(), error);
        INFO (error);
        REQUIRE (t != nullptr);
        return *t;
    }

    float renderPeak (Project& p, double seconds)
    {
        auto& edit = p.getEdit();
        juce::TemporaryFile wav (".wav");
        REQUIRE (te::Renderer::renderToFile (edit, wav.getFile(), false));

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wav.getFile()));
        REQUIRE (reader != nullptr);

        auto numSamples = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (seconds * reader->sampleRate));
        juce::AudioBuffer<float> buffer ((int) reader->numChannels, std::max (1, numSamples));
        buffer.clear();
        reader->read (&buffer, 0, numSamples, 0, true, true);
        return numSamples > 0 ? buffer.getMagnitude (0, numSamples) : 0.0f;
    }

    void addNote (te::AudioTrack& track, double seconds)
    {
        auto clip = track.insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (seconds) }, nullptr);
        REQUIRE (clip != nullptr);
        clip->getSequence().addNote (60, te::BeatPosition(), te::BeatDuration::fromBeats (1.5), 110, 0, nullptr);
    }
}

TEST_CASE ("Adding an instrument creates a selected, named channel", "[channels]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);

    CHECK (p->getChannels().size() == 1);
    CHECK (p->getSelectedChannel() == &track);
    CHECK (p->getInstrument (track) != nullptr);
    CHECK (p->getEffects (track).isEmpty());
    CHECK (track.getVolumePlugin() != nullptr);
    CHECK (track.getLevelMeterPlugin() != nullptr);

    auto& second = addSynthChannel (*p);
    CHECK (second.getName() == track.getName() + " 2");
    CHECK (p->getSelectedChannel() == &second);
}

TEST_CASE ("Effects go between the instrument and the channel fader", "[channels][effects]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);
    juce::String error;

    auto* rev = p->addEffect (track, reverb(), error);
    auto* del = p->addEffect (track, delay(), error);
    REQUIRE (rev != nullptr);
    REQUIRE (del != nullptr);

    auto effects = p->getEffects (track);
    REQUIRE (effects.size() == 2);
    CHECK (effects[0] == rev);
    CHECK (effects[1] == del);

    // Order on the track: instrument, effects..., volume/pan, meter.
    auto plugins = track.pluginList.getPlugins();
    CHECK (plugins.indexOf (p->getInstrument (track)) == 0);
    CHECK (plugins.indexOf (rev) == 1);
    CHECK (plugins.indexOf (del) == 2);
    CHECK (dynamic_cast<te::VolumeAndPanPlugin*> (plugins[3].get()) != nullptr);

    p->beginUndoStep();
    p->moveEffect (track, 1, 0);
    effects = p->getEffects (track);
    CHECK (effects[0] == del);
    CHECK (effects[1] == rev);

    p->undo();
    CHECK (p->getEffects (track)[0] == rev);
}

TEST_CASE ("A channel holds at most ten effects", "[channels][effects]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);
    juce::String error;

    for (int i = 0; i < Project::maxEffectSlots; ++i)
        REQUIRE (p->addEffect (track, delay(), error) != nullptr);

    CHECK (p->addEffect (track, delay(), error) == nullptr);
    CHECK (error.contains ("10"));
    CHECK (p->getEffects (track).size() == Project::maxEffectSlots);
}

TEST_CASE ("Channel and plugin edits undo and redo", "[channels][undo]")
{
    auto p = Project::createNew (test::engine());

    p->beginUndoStep();
    auto& track = addSynthChannel (*p);
    const auto id = track.itemID;

    juce::String error;
    p->beginUndoStep();
    auto* rev = p->addEffect (track, reverb(), error);
    REQUIRE (rev != nullptr);

    p->beginUndoStep();
    p->removePlugin (*rev);
    CHECK (p->getEffects (track).isEmpty());

    p->undo();
    CHECK (p->getEffects (track).size() == 1);

    p->beginUndoStep();
    p->setChannelVolumeDb (track, -12.0f);
    p->setChannelPan (track, 0.25f);
    p->beginUndoStep();
    p->renameChannel (track, "Lead");

    CHECK_THAT (p->getChannelVolumeDb (track), Catch::Matchers::WithinAbs (-12.0, 0.01));
    p->undo();
    CHECK (track.getName() != "Lead");
    p->undo();
    CHECK_THAT (p->getChannelVolumeDb (track), Catch::Matchers::WithinAbs (0.0, 0.01));
    CHECK (p->getChannelPan (track) == 0.0f);
    p->redo();
    CHECK_THAT (p->getChannelVolumeDb (track), Catch::Matchers::WithinAbs (-12.0, 0.01));

    p->beginUndoStep();
    p->removeChannel (track);
    CHECK (p->getChannels().isEmpty());

    p->undo();
    REQUIRE (p->getChannels().size() == 1);
    CHECK (p->getChannels()[0]->itemID == id);
    CHECK (p->getEffects (*p->getChannels()[0]).size() == 1);
}

TEST_CASE ("Channels and their plugins are saved in the project", "[channels][file]")
{
    test::TempFolder temp;
    auto file = temp.folder.getChildFile ("Channels.tune");

    {
        auto p = Project::createNew (test::engine());
        auto& track = addSynthChannel (*p);
        juce::String error;
        REQUIRE (p->addEffect (track, delay(), error) != nullptr);
        p->renameChannel (track, "Bass");
        p->setChannelVolumeDb (track, -6.0f);
        p->setChannelPan (track, -0.5f);
        track.setSolo (true);
        REQUIRE (p->saveAs (file));
    }

    juce::String error;
    auto p = Project::load (test::engine(), file, error);
    REQUIRE (p != nullptr);
    REQUIRE (p->getChannels().size() == 1);

    auto& track = *p->getChannels()[0];
    CHECK (track.getName() == "Bass");
    CHECK (dynamic_cast<te::FourOscPlugin*> (p->getInstrument (track)) != nullptr);
    CHECK (p->getEffects (track).size() == 1);
    CHECK_THAT (p->getChannelVolumeDb (track), Catch::Matchers::WithinAbs (-6.0, 0.01));
    CHECK_THAT (p->getChannelPan (track), Catch::Matchers::WithinAbs (-0.5, 0.001));
    CHECK (track.isSolo (false));
    CHECK (p->getSelectedChannel() == &track);
}

TEST_CASE ("Plugins turned off in the Plugin Manager can't be added", "[channels][plugins]")
{
    auto& catalog = test::engine().getPluginCatalog();
    auto p = Project::createNew (test::engine());
    const auto id = PluginCatalog::idOf (synth());

    catalog.setDisabled (id, true);
    juce::String error;
    CHECK (p->addInstrumentChannel (synth(), error) == nullptr);
    CHECK (error.contains ("turned off"));

    catalog.setDisabled (id, false);
    CHECK (p->addInstrumentChannel (synth(), error) != nullptr);
}

TEST_CASE ("An instrument channel makes sound", "[channels][render]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);

    // No notes: silence.
    track.insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (1.0) }, nullptr);
    CHECK (renderPeak (*p, 1.0) < 1.0e-4f);

    addNote (track, 1.0);
    CHECK (renderPeak (*p, 1.0) > 0.01f);
}

TEST_CASE ("Mute and solo are saved but not undoable", "[channels]")
{
    test::TempFolder temp;
    auto file = temp.folder.getChildFile ("Mute.tune");

    {
        auto p = Project::createNew (test::engine());
        auto& track = addSynthChannel (*p);
        p->getEdit().getUndoManager().clearUndoHistory();

        p->beginUndoStep();
        track.setMute (true);
        CHECK (track.isMuted (false));
        CHECK_FALSE (p->canUndo());
        CHECK (p->hasUnsavedChanges());
        REQUIRE (p->saveAs (file));
    }

    juce::String error;
    auto p = Project::load (test::engine(), file, error);
    REQUIRE (p != nullptr);
    CHECK (p->getChannels()[0]->isMuted (false));
}

TEST_CASE ("Channel volume scales the rendered output", "[channels][render][mixing]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);
    addNote (track, 1.0);

    const auto full = renderPeak (*p, 1.0);
    p->setChannelVolumeDb (track, -12.0f);
    const auto quiet = renderPeak (*p, 1.0);

    REQUIRE (full > 0.01f);
    CHECK_THAT (juce::Decibels::gainToDecibels (quiet / full), Catch::Matchers::WithinAbs (-12.0, 0.5));
}

TEST_CASE ("Cloning a channel copies its instrument, effects and settings but not its notes", "[channels]")
{
    auto p = Project::createNew (test::engine());
    auto& track = addSynthChannel (*p);
    auto& other = addSynthChannel (*p);
    p->renameChannel (other, "Bass");
    juce::String error;

    auto* rev = p->addEffect (track, reverb(), error);
    REQUIRE (rev != nullptr);
    auto* revParam = rev->getAutomatableParameter (0).get();
    REQUIRE (revParam != nullptr);
    revParam->setParameter (0.123f, juce::sendNotificationSync);

    p->beginUndoStep();
    p->setChannelVolumeDb (track, -9.0f);
    p->setChannelPan (track, 0.4f);
    p->setChannelColour (track, juce::Colours::orange);
    p->setSelectedChannel (&track);
    p->setStep (track, 0, true);

    p->beginUndoStep();
    auto* clone = p->cloneChannel (track);
    REQUIRE (clone != nullptr);

    auto channels = p->getChannels();
    REQUIRE (channels.size() == 3);
    CHECK (channels[1] == clone);           // just below the original
    CHECK (channels[2] == &other);
    CHECK (p->getSelectedChannel() == clone);
    CHECK (clone->getName() == track.getName() + " 2");
    CHECK (clone->itemID != track.itemID);
    CHECK (clone->getColour() == juce::Colours::orange);
    CHECK_THAT (p->getChannelVolumeDb (*clone), Catch::Matchers::WithinAbs (-9.0, 0.01));
    CHECK_THAT (p->getChannelPan (*clone), Catch::Matchers::WithinAbs (0.4, 0.001));

    REQUIRE (p->getInstrument (*clone) != nullptr);
    CHECK (p->getInstrument (*clone) != p->getInstrument (track));
    auto effects = p->getEffects (*clone);
    REQUIRE (effects.size() == 1);
    CHECK (effects[0] != rev);
    CHECK_THAT (effects[0]->getAutomatableParameter (0)->getCurrentValue(), Catch::Matchers::WithinAbs (0.123, 0.001));

    CHECK (p->isStepOn (track, 0));
    CHECK_FALSE (p->isStepOn (*clone, 0));
    CHECK (clone->getClips().isEmpty());

    // Cloning the clone counts on: "Name 3", not "Name 2 2".
    p->beginUndoStep();
    auto* third = p->cloneChannel (*clone);
    REQUIRE (third != nullptr);
    CHECK (third->getName() == track.getName() + " 3");

    p->undo();
    p->undo();
    CHECK (p->getChannels().size() == 2);
}
