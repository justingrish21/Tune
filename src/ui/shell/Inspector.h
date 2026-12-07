#pragma once

#include "app/Session.h"
#include "app/AppActions.h"
#include "ui/controls/IconButton.h"

namespace tune::ui
{
/**
    The inspector panel: the selected channel's instrument and its effect chain (up to ten
    slots). Open plugin windows, bypass, reorder (drag the handle), remove, add effects.
    Shows the chain's latency, which Tracktion compensates automatically.
*/
class Inspector  : public juce::Component,
                   private Session::Listener,
                   private Project::Listener,
                   private juce::Timer
{
public:
    Inspector (Session&, AppActions&);
    ~Inspector() override;

    /// Height that fits everything; the inspector sits in a viewport so a long chain scrolls.
    int getContentHeight() const;
    /// Resizes to fit the viewport it sits in (or its content, if taller).
    void fitToViewport();

    void paint (juce::Graphics&) override;
    void resized() override;

    class Slot;

private:
    Session& session;
    AppActions& actions;
    te::AudioTrack::Ptr track;
    std::unique_ptr<Slot> instrumentSlot;
    juce::OwnedArray<Slot> effectSlots;
    IconButton addEffectButton { "plus", "Add an effect to this channel" };
    juce::Rectangle<int> headerArea, instrumentHeading, effectsHeading, latencyArea;
    juce::String latencyText;
    int dropIndicatorY = -1;

    void attach();
    void rebuild();
    void updateLatency();

    // Drag-to-reorder, driven by the slots' handles.
    void dragSlot (Slot&, int yInInspector);
    void dropSlot (Slot&, int yInInspector);
    int dropIndexFor (int y) const;

    void sessionProjectAboutToChange() override;
    void sessionProjectChanged() override;
    void projectStructureChanged() override     { rebuild(); }
    void projectSelectionChanged() override     { rebuild(); }
    void timerCallback() override;
};

} // namespace tune::ui
