#pragma once

#include "app/Session.h"
#include "ui/controls/SegmentedControl.h"

namespace tune::ui
{
/**
    The project's version history (Versions.h): newest first, each with its time and note.
    Select one to Compare it with the current work (A/B, switching between the two) or
    Restore it. "Save Version" takes a snapshot now with a note of your own.
*/
class VersionsPanel  : public juce::Component,
                       private juce::ListBoxModel,
                       private Session::Listener,
                       private juce::Timer
{
public:
    explicit VersionsPanel (Session&);
    ~VersionsPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    Session& session;
    juce::Array<Versions::Version> versions;
    juce::ListBox list { {}, this };
    juce::TextEditor noteEditor;
    juce::TextButton saveButton { "Save Version" }, compareButton { "Compare" }, restoreButton { "Restore" },
                     keepAButton { "Keep Current" }, keepBButton { "Keep Version" };
    SegmentedControl abSwitch { { "A  Current", "B  Version" } };
    juce::Time comparedTime;
    juce::Rectangle<int> titleArea, bannerArea;

    void refresh();
    void updateButtons();
    const Versions::Version* selectedVersion() const;
    static juce::String describeTime (juce::Time);

    int getNumRows() override                   { return versions.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int) override     { updateButtons(); }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;

    void sessionProjectChanged() override       { refresh(); }
    void timerCallback() override               { list.repaint(); }   // "3 min ago" moves on

    JUCE_DECLARE_NON_COPYABLE (VersionsPanel)
};

} // namespace tune::ui
