#include "PluginWindow.h"
#include "app/CrashReporter.h"
#include "engine/SamplerPlugin.h"
#include "engine/BuiltInEffects.h"
#include "EffectEditor.h"

namespace tune::ui
{
namespace
{
    /// Floating window holding a plugin's own editor. Created and owned by Tracktion.
    class PluginWindow  : public juce::DocumentWindow,
                          private juce::Timer
    {
    public:
        PluginWindow (te::Plugin& p, TuneUIBehaviour& b)
            : juce::DocumentWindow (TuneUIBehaviour::windowTitleFor (p), juce::Colours::black,
                                    juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton, true),
              plugin (p), behaviour (b)
        {
            setUsingNativeTitleBar (true);
            getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
            setResizeLimits (100, 50, 4000, 4000);
            recreateEditor();

            setBoundsConstrained (getLocalBounds() + plugin.windowState->choosePositionForPluginWindow());
            updateStoredBounds = true;

            // Float above Tune's main window while Tune is the active app, but not above other apps.
            startTimerHz (4);
        }

        ~PluginWindow() override
        {
            updateStoredBounds = false;
            plugin.edit.flushPluginStateIfNeeded (plugin);
            setEditor (nullptr);
        }

        te::Plugin::EditorComponent* getEditor() const  { return editor.get(); }

        void show()
        {
            setVisible (true);
            toFront (true);
            setBoundsConstrained (getBounds());
        }

        void recreateEditor()
        {
            setEditor (nullptr);

            // Some plugins throw out of their own editor code. That leaves the plugin without
            // a window but shouldn't take the whole app (and the user's project) down with it.
            try
            {
                auto editor = plugin.createEditor();

                if (editor == nullptr)
                    editor = createEffectEditor (plugin);   // the built-in effects

                setEditor (std::move (editor));
            }
            catch (const std::exception& e)
            {
                editorError = juce::String::fromUTF8 (e.what());
            }
            catch (...)
            {
                editorError = "unknown error";
            }
        }

        juce::String editorError;

        void recreateEditorAsync()
        {
            setEditor (nullptr);
            juce::Component::SafePointer<PluginWindow> safe (this);
            juce::Timer::callAfterDelay (50, [safe] { if (safe != nullptr) safe->recreateEditor(); });
        }

    private:
        te::Plugin& plugin;
        TuneUIBehaviour& behaviour;
        std::unique_ptr<te::Plugin::EditorComponent> editor;
        bool updateStoredBounds = false;

        void setEditor (std::unique_ptr<te::Plugin::EditorComponent> newEditor)
        {
            JUCE_AUTORELEASEPOOL
            {
                setConstrainer (nullptr);
                editor.reset();

                if (newEditor != nullptr)
                {
                    editor = std::move (newEditor);
                    setContentNonOwned (editor.get(), true);
                }

                setResizable (editor == nullptr || editor->allowWindowResizing(), false);

                if (editor != nullptr && editor->allowWindowResizing())
                    setConstrainer (editor->getBoundsConstrainer());
            }
        }

        void moved() override
        {
            if (updateStoredBounds)
            {
                plugin.windowState->lastWindowBounds = getBounds();
                plugin.edit.pluginChanged (plugin);
            }
        }

        void closeButtonPressed() override  { plugin.windowState->closeWindowExplicitly(); }

        bool keyPressed (const juce::KeyPress& key) override
        {
            return behaviour.onUnusedKey != nullptr && behaviour.onUnusedKey (key);
        }

        void activeWindowStatusChanged() override
        {
            if (behaviour.onActiveWindowChanged != nullptr)
                behaviour.onActiveWindowChanged (isActiveWindow());
        }

        float getDesktopScaleFactor() const override  { return 1.0f; }

        void timerCallback() override
        {
            const bool front = juce::Process::isForegroundProcess();

            if (isAlwaysOnTop() != front)
                setAlwaysOnTop (front);
        }

        JUCE_DECLARE_NON_COPYABLE (PluginWindow)
    };
}

std::unique_ptr<juce::Component> TuneUIBehaviour::createPluginWindow (te::PluginWindowState& pws)
{
    auto* ws = dynamic_cast<te::Plugin::WindowState*> (&pws);

    if (ws == nullptr)
        return {};

    auto& plugin = ws->plugin;

    if (auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin))
        if (external->getAudioPluginInstance() == nullptr)
            return {};

    crash::noteAction ("Opening the window of " + plugin.getName());

    std::unique_ptr<PluginWindow> w;

    {
        // Swallow clicks elsewhere while a slow plugin builds its editor.
        struct Blocker : public juce::Component { void inputAttemptWhenModal() override {} };
        Blocker blocker;
        blocker.enterModalState (false);
        w = std::make_unique<PluginWindow> (plugin, *this);
    }

    if (w->getEditor() == nullptr)
    {
        if (w->editorError.isNotEmpty())
            showWarningAlert (plugin.getName() + " couldn't open its window",
                              "The plugin reported an error while building its window ("
                                + w->editorError + "). It's still loaded and will still play; "
                                "try opening its window again, or update the plugin.");
        return {};
    }

    w->show();
    return w;
}

void TuneUIBehaviour::recreatePluginWindowContentAsync (te::Plugin& p)
{
    if (auto* w = dynamic_cast<PluginWindow*> (p.windowState->pluginWindow.get()))
        return w->recreateEditorAsync();

    te::UIBehaviour::recreatePluginWindowContentAsync (p);
}

void TuneUIBehaviour::runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job)
{
    juce::MouseCursor::showWaitCursor();
    BasicUIBehaviour::runTaskWithProgressBar (job);
    juce::MouseCursor::hideWaitCursor();
}

void TuneUIBehaviour::showWarningAlert (const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::NoIcon,
                                                                          title, message, "OK"), nullptr);
}

bool TuneUIBehaviour::isPluginWindow (const juce::Component& c)
{
    return dynamic_cast<const PluginWindow*> (&c) != nullptr;
}

juce::String TuneUIBehaviour::windowTitleFor (te::Plugin& p)
{
    if (auto* track = p.getOwnerTrack())
        return track->getName() + juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x94 ")) + builtin::nameOf (p);

    // On the master.
    return "Master" + juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x94 ")) + builtin::nameOf (p);
}

bool TuneUIBehaviour::hasEditor (te::Plugin& p)
{
    if (auto* external = dynamic_cast<te::ExternalPlugin*> (&p))
        return external->getAudioPluginInstance() != nullptr;

    // Tune's sampler and the built-in effects have windows of Tune's; other Tracktion plugins
    // aren't offered.
    return dynamic_cast<SamplerPlugin*> (&p) != nullptr || builtin::isBuiltIn (p);
}

bool TuneUIBehaviour::showEditor (te::Plugin& p)
{
    if (! hasEditor (p) || p.windowState == nullptr)
        return false;

    if (auto* w = p.windowState->pluginWindow.get(); w != nullptr && w->isShowing())
    {
        w->toFront (true);
        return true;
    }

    p.windowState->showWindowExplicitly();
    return p.windowState->isWindowShowing();
}

bool TuneUIBehaviour::isEditorOpen (te::Plugin& p)
{
    return p.windowState != nullptr && p.windowState->isWindowShowing();
}

void TuneUIBehaviour::closeEditor (te::Plugin& p)
{
    if (p.windowState != nullptr)
        p.windowState->closeWindowExplicitly();
}

} // namespace tune::ui
