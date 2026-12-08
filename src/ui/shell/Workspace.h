#pragma once

#include "engine/TracktionIncludes.h"
#include "ui/design/PanelChrome.h"
#include <list>

namespace tune::ui
{
/**
    The middle of the main window: the editors (playlist, channel rack, piano roll) stacked
    top to bottom, each shown or hidden by its command, with dividers to drag between them.
    An editor can be detached into a window of its own (closing the window puts it back).
    Which are shown and detached, their sizes and the windows' places are remembered.
*/
class Workspace  : public juce::Component
{
public:
    explicit Workspace (juce::PropertiesFile&);
    ~Workspace() override;

    /// Adds an editor; key names its settings ("tune.pane.<key>.*"). Call in display order.
    void addPane (juce::Component&, const juce::String& key, const juce::String& title,
                  bool shownByDefault, double defaultWeight, int minHeight = 0);
    /// Opens the windows of editors that were detached last time (call once, after addPane).
    void restoreDetached();

    bool isShown (const juce::Component&) const;
    void setShown (juce::Component&, bool);

    bool isDetached (const juce::Component&) const;
    void setDetached (juce::Component&, bool);
    /// Shows only this editor (null: all of them again). Not remembered.
    void setMaximised (juce::Component*);
    juce::Component* getMaximised() const noexcept { return maximised; }

    /// The detached editor's window, or null.
    juce::DocumentWindow* getWindow (const juce::Component&) const;

    /// Set up a new editor window (key listeners); its content passes commands to the target.
    std::function<void (juce::DocumentWindow&)> onWindowCreated;
    /// Called when an editor window stops being the active window.
    std::function<void()> onWindowDeactivated;
    juce::ApplicationCommandTarget* commandTarget = nullptr;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Pane
    {
        juce::Component* component;
        juce::String key, title;
        bool shown;
        double weight;
        int minHeight = 0;   // kept when there's room for every pane's minimum
        bool detached = false;
        std::unique_ptr<juce::DocumentWindow> window;
        std::unique_ptr<PanelFrame> frame;   // rounds the panel's corners while it's in here
    };


    class Divider;
    class EditorWindow;

    juce::PropertiesFile& settings;
    juce::Component* maximised = nullptr;
    std::list<Pane> panes;  // stable addresses: dividers point at them
    void openWindow (Pane&);
    void closeWindow (Pane&);
    juce::OwnedArray<Divider> dividers;

    Pane* find (const juce::Component&);
    std::vector<Pane*> shownPanes();
    void save();
    void layout();
};

} // namespace tune::ui
