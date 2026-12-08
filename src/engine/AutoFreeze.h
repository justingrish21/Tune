#pragma once

#include "Project.h"

#include <set>
#include <map>

namespace tune
{
/**
    Auto-freeze (v0.11): a heavy channel nobody has touched for a while is frozen to save CPU,
    and unfrozen the moment it is touched again.

    Heavy: its instrument and effects together used at least `cpuThreshold` of the audio block
    while playing (Tracktion measures each plugin; the highest reading counts). Idle: no change
    to its notes, instrument or effects for `idleSeconds`, not selected, no plugin window open.
    Freezing renders on the message thread, so it happens only while the transport is stopped
    and the user has been quiet (no mouse or key anywhere in Tune) for `quietSeconds`, one
    channel per check.

    Touched: a change to the channel's notes, instrument or effects (not its fader, pan or
    sends), selecting it, or opening one of its plugin windows unfreezes it at once. Channels
    frozen by hand are left alone. Which channels were auto-frozen isn't saved: in a reopened
    project they count as frozen by hand.
*/
class AutoFreeze  : private juce::ValueTree::Listener,
                    private Project::Listener,
                    private juce::Timer,
                    private juce::AsyncUpdater
{
public:
    /// Without the timer, check() runs only when called (tests).
    explicit AutoFreeze (Project&, bool runTimer = true);
    ~AutoFreeze() override;

    struct Options
    {
        double idleSeconds = 90.0;
        double quietSeconds = 8.0;
        double cpuThreshold = 0.04;   // of the block's time
    };

    void setEnabled (bool);
    bool isEnabled() const noexcept                 { return enabled; }
    void setOptions (const Options& o)              { options = o; }

    bool isAutoFrozen (const te::AudioTrack&) const;

    /// The user did something (a mouse or key event anywhere in Tune).
    void userActivity();

    /// Measures and, when the time is right, freezes one channel or unfreezes touched ones.
    /// A timer calls it every second; tests call it directly.
    void check();

    /// Called after a channel is auto-frozen (true) or auto-unfrozen (false).
    std::function<void (te::AudioTrack&, bool frozen)> onChange;

    /// Seconds on a steady clock, and a channel's CPU (0-1 of a block). Tests replace them.
    std::function<double()> clock;
    std::function<double (te::AudioTrack&)> measureCpu;

private:
    Project& project;
    Options options;
    const bool timed;
    bool enabled = false, busy = false;
    double startTime = -1.0, lastActivity = 0.0;
    std::map<juce::uint64, double> lastTouched, peakCpu;
    std::set<juce::uint64> autoFrozen, toUnfreeze;

    double lastTouchedTime (te::EditItemID) const;
    void touch (te::EditItemID, bool unfreeze);
    bool hasWindowShowing (te::AudioTrack&) const;
    void unfreeze (te::AudioTrack&);

    void treeChanged (juce::ValueTree start);
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;

    void projectSelectionChanged() override;
    void timerCallback() override       { check(); }
    void handleAsyncUpdate() override;

    JUCE_DECLARE_NON_COPYABLE (AutoFreeze)
};

} // namespace tune
