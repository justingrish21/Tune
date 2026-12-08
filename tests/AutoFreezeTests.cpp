#include "TestHelpers.h"
#include "engine/AutoFreeze.h"

using namespace tune;

namespace
{
    te::AudioTrack& sineChannel (Project& p, const juce::File& file)
    {
        auto wav = test::writeWav (file, 1.0, [] (int i)
        {
            return 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 441.0 * i / test::wavRate);
        });

        juce::String error;
        auto* track = p.addSamplerChannel (wav, error);
        REQUIRE (track != nullptr);
        test::addNote (*track, 60, 1.0);
        return *track;
    }
}

TEST_CASE ("Auto-freeze freezes an idle heavy channel and unfreezes it when touched", "[freeze][autofreeze]")
{
    test::TempFolder temp;
    auto p = Project::createNew (test::engine());
    auto& heavy = sineChannel (*p, temp.folder.getChildFile ("Heavy.wav"));
    auto& light = sineChannel (*p, temp.folder.getChildFile ("Light.wav"));
    auto& selected = sineChannel (*p, temp.folder.getChildFile ("Selected.wav"));
    p->setSelectedChannel (&selected);
    test::settle (*p);

    double now = 1000.0;
    AutoFreeze autoFreeze (*p, false);
    autoFreeze.clock = [&] { return now; };
    autoFreeze.measureCpu = [&] (te::AudioTrack& t) { return &t == &light ? 0.01 : 0.5; };
    autoFreeze.setOptions ({ 60.0, 5.0, 0.1 });
    autoFreeze.userActivity();
    autoFreeze.setEnabled (true);

    juce::Array<te::AudioTrack*> frozen, thawed;
    autoFreeze.onChange = [&] (te::AudioTrack& t, bool isFrozen) { (isFrozen ? frozen : thawed).add (&t); };

    // Not idle long enough yet.
    now += 30.0;
    autoFreeze.check();
    CHECK (frozen.isEmpty());

    // The user is busy: nothing happens while they work.
    now += 40.0;
    autoFreeze.userActivity();
    autoFreeze.check();
    CHECK (frozen.isEmpty());

    // Quiet: the heavy idle channel freezes; the light one and the selected one don't.
    now += 10.0;
    autoFreeze.check();
    REQUIRE (frozen.size() == 1);
    CHECK (frozen[0] == &heavy);
    CHECK (p->isChannelFrozen (heavy));
    CHECK (autoFreeze.isAutoFrozen (heavy));
    CHECK_FALSE (p->isChannelFrozen (light));
    CHECK_FALSE (p->isChannelFrozen (selected));

    // Once frozen, later checks leave everything as it is (one per check, none left).
    now += 10.0;
    autoFreeze.check();
    CHECK (frozen.size() == 1);

    // Moving its fader isn't a touch...
    heavy.getVolumePlugin()->setVolumeDb (-6.0f);
    test::pumpMessages();
    CHECK (p->isChannelFrozen (heavy));

    // ...editing its notes is: it unfreezes at once.
    p->beginUndoStep();
    p->setStep (heavy, 4, true);
    test::pumpMessages();
    CHECK_FALSE (p->isChannelFrozen (heavy));
    CHECK (thawed.size() == 1);

    // It was just touched, so it stays unfrozen until it has been idle again.
    now += 10.0;
    autoFreeze.check();
    CHECK_FALSE (p->isChannelFrozen (heavy));

    now += 61.0;
    autoFreeze.check();
    CHECK (autoFreeze.isAutoFrozen (heavy));

    // Selecting it unfreezes it too.
    p->setSelectedChannel (&heavy);
    test::pumpMessages();
    CHECK_FALSE (p->isChannelFrozen (heavy));

    // A channel frozen by hand is left alone, and turning auto-freeze off thaws only its own.
    juce::String error;
    REQUIRE (p->freezeChannel (light, error));
    p->setSelectedChannel (&light);
    test::pumpMessages();
    CHECK (p->isChannelFrozen (light));
    autoFreeze.setEnabled (false);
    CHECK (p->isChannelFrozen (light));
    p->unfreezeChannel (light);
}
