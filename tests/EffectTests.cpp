#include "TestHelpers.h"
#include "engine/BuiltInEffects.h"
#include "engine/LimiterPlugin.h"
#include "engine/StereoDelayPlugin.h"

#include <catch2/catch_approx.hpp>

using namespace tune;

namespace
{
    juce::PluginDescription effect (const juce::String& type)
    {
        for (auto& d : builtin::getEffects())
            if (d.fileOrIdentifier == type)
                return d;

        FAIL_CHECK ("no built-in effect " << type);
        return {};
    }

    /// A sampler channel playing a 441 Hz sine (seconds long) from a one-second note.
    te::AudioTrack& sineChannel (Project& p, const juce::File& file, float amplitude, double seconds = 1.0)
    {
        auto wav = test::writeWav (file, seconds, [amplitude] (int i)
        {
            return amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * i / test::wavRate);
        });

        juce::String error;
        auto* track = p.addSamplerChannel (wav, error);
        REQUIRE (track != nullptr);
        test::addNote (*track, 60, 1.0);
        return *track;
    }

    template <typename PluginType>
    PluginType& add (Project& p, te::PluginList& list, const char* type)
    {
        juce::String error;
        auto* plugin = dynamic_cast<PluginType*> (p.addEffect (list, effect (type), error));
        INFO (error);
        REQUIRE (plugin != nullptr);
        return *plugin;
    }

    int samplesAt (double seconds)   { return (int) (seconds * 44100.0); }
}

TEST_CASE ("Tune's effects are listed with the plugins and go on channels and the master", "[effects]")
{
    auto& catalog = test::engine().getPluginCatalog();
    const auto builtIns = builtin::getEffects();
    REQUIRE (builtIns.size() == 6);

    for (auto& d : builtIns)
    {
        CHECK (builtin::isBuiltIn (d));
        CHECK (catalog.getPlugins().contains (d));
        CHECK (PluginCatalog::formatLabelOf (d) == "Built-in");
    }

    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& channel = sineChannel (*p, temp.folder.getChildFile ("Sine.wav"), 0.25f);
    juce::String error;

    for (auto& d : builtIns)
    {
        auto* plugin = p->addEffect (channel, d, error);
        INFO (d.name << ": " << error);
        REQUIRE (plugin != nullptr);
        CHECK (builtin::isBuiltIn (*plugin));
        CHECK (builtin::nameOf (*plugin) == d.name);
        CHECK (builtin::vendorOf (*plugin) == "Tune");
    }

    CHECK (p->getEffects (channel).size() == 6);
    CHECK (p->addEffect (p->getEdit().getMasterPluginList(), builtIns[0], error) != nullptr);

    // Everything plays (and nothing explodes) with all six in a row.
    auto b = test::render (*p);
    const auto level = test::peak (b, 0, b.getNumSamples());
    CHECK (level > 0.01f);
    CHECK (std::isfinite (level));
}

TEST_CASE ("The limiter keeps peaks under its ceiling and leaves quiet audio alone", "[effects][render]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    sineChannel (*p, temp.folder.getChildFile ("Sine.wav"), 0.25f);

    // The master's pan law (after its effects) scales everything: measure it first.
    auto reference = test::render (*p);
    const auto dry = test::peak (reference, samplesAt (0.2), samplesAt (0.8));
    const auto panLaw = dry / 0.25f;
    REQUIRE (dry > 0.1f);

    auto& limiter = add<LimiterPlugin> (*p, p->getEdit().getMasterPluginList(), LimiterPlugin::xmlTypeName);

    // Under the ceiling: untouched.
    limiter.ceilingParam->setParameter (0.0f, juce::sendNotification);
    limiter.inputParam->setParameter (0.0f, juce::sendNotification);
    auto quiet = test::render (*p);
    CHECK (test::peak (quiet, samplesAt (0.2), samplesAt (0.8)) == Catch::Approx (dry).margin (0.01));

    // 18 dB hotter than a -6 dB ceiling: held at the ceiling.
    limiter.ceilingParam->setParameter (-6.0f, juce::sendNotification);
    limiter.inputParam->setParameter (24.0f, juce::sendNotification);
    auto loud = test::render (*p);
    const auto ceiling = juce::Decibels::decibelsToGain (-6.0f);
    CHECK (test::peak (loud, 0, loud.getNumSamples()) <= ceiling * panLaw + 0.001f);
    CHECK (test::peak (loud, samplesAt (0.2), samplesAt (0.8)) > ceiling * panLaw * 0.9f);
    CHECK (limiter.getLatencySeconds() > 0.0);
}

TEST_CASE ("The delay repeats a sound after its time", "[effects][render]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    // A 20 ms burst at the start.
    auto& channel = sineChannel (*p, temp.folder.getChildFile ("Burst.wav"), 0.5f, 0.02);
    auto& delay = add<StereoDelayPlugin> (*p, channel.pluginList, StereoDelayPlugin::xmlTypeName);
    delay.timeParam->setParameter (250.0f, juce::sendNotification);
    delay.feedbackParam->setParameter (0.0f, juce::sendNotification);
    delay.mixParam->setParameter (0.5f, juce::sendNotification);

    auto b = test::render (*p);
    CHECK (test::peak (b, 0, samplesAt (0.03)) > 0.1f);                        // the burst, half dry
    CHECK (test::peak (b, samplesAt (0.08), samplesAt (0.23)) < 0.01f);        // silence
    CHECK (test::peak (b, samplesAt (0.245), samplesAt (0.28)) > 0.1f);        // the echo
    CHECK (test::peak (b, samplesAt (0.32), samplesAt (0.85)) < 0.01f);        // no feedback: once
}

TEST_CASE ("A compressor ducks one channel under another through its sidechain, undoably", "[effects][render][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& pad = sineChannel (*p, temp.folder.getChildFile ("Pad.wav"), 0.05f);    // under the threshold
    auto& kick = sineChannel (*p, temp.folder.getChildFile ("Kick.wav"), 0.5f);
    test::pumpMessages (100);

    // The pad on the left, the kick on the right: the left channel is the pad alone.
    p->setChannelPan (pad, -1.0f);
    p->setChannelPan (kick, 1.0f);
    auto& comp = add<te::CompressorPlugin> (*p, pad.pluginList, te::CompressorPlugin::xmlTypeName);
    comp.thresholdGain.setParameter (juce::Decibels::decibelsToGain (-20.0f), juce::sendNotification);
    comp.ratio.setParameter (0.0f, juce::sendNotification);   // infinite
    comp.attackMs.setParameter (0.3f, juce::sendNotification);

    auto left = [&p]
    {
        auto b = test::render (*p);
        return test::peak (b, samplesAt (0.3), samplesAt (0.8), 0);
    };

    const auto alone = left();
    REQUIRE (alone > 0.03f);

    p->beginUndoStep();
    builtin::setSidechainSource (comp, &kick);
    CHECK (builtin::getSidechainSource (comp) == &kick);
    CHECK (comp.useSidechainTrigger.get());

    const auto ducked = left();
    CHECK (ducked < alone * 0.5f);

    p->undo();
    CHECK (builtin::getSidechainSource (comp) == nullptr);
    CHECK (left() == Catch::Approx (alone).margin (0.02));

    // A plugin can't listen to its own channel.
    builtin::setSidechainSource (comp, &pad);
    CHECK (builtin::getSidechainSource (comp) == nullptr);
}

TEST_CASE ("Effect settings and mixer faders undo", "[effects][mixer][undo]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    sineChannel (*p, temp.folder.getChildFile ("Sine.wav"), 0.25f);
    juce::String error;
    auto* insert = p->addInsert (error);
    REQUIRE (insert != nullptr);
    test::pumpMessages (500);

    auto& eq = add<te::EqualiserPlugin> (*p, insert->pluginList, te::EqualiserPlugin::xmlTypeName);
    test::pumpMessages (500);

    p->beginUndoStep();
    eq.midGain1->setParameter (12.0f, juce::sendNotification);
    test::pumpMessages (500);
    CHECK (eq.midGain1->getCurrentValue() == Catch::Approx (12.0f));

    p->undo();
    test::pumpMessages (500);
    CHECK (eq.midGain1->getCurrentValue() == Catch::Approx (0.0f));
    CHECK (p->getEffects (*insert).size() == 1);

    p->beginUndoStep();
    p->setChannelVolumeDb (*insert, -15.0f);
    test::pumpMessages (500);
    p->undo();
    test::pumpMessages (500);
    CHECK (p->getChannelVolumeDb (*insert) == Catch::Approx (0.0f).margin (0.01));
    // ...and so does what plays: the parameter, not just the saved value.
    CHECK (insert->getVolumePlugin()->volParam->getCurrentValue()
             == Catch::Approx (te::decibelsToVolumeFaderPosition (0.0f)).margin (0.001));

    p->redo();
    CHECK (eq.midGain1->getCurrentValue() == Catch::Approx (0.0f));   // the fader came back, not the EQ
    CHECK (insert->getVolumePlugin()->volParam->getCurrentValue()
             == Catch::Approx (te::decibelsToVolumeFaderPosition (-15.0f)).margin (0.001));
}
