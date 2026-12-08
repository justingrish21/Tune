#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tune
{
/**
    Lets the typing keyboard play while a plugin window is in front, as in FL Studio.

    A plugin's editor is its own native view, so the keys typed into it never reach JUCE's
    key handling. This catches key events for the whole app before they are delivered
    (macOS: a local NSEvent monitor; Windows: a WH_GETMESSAGE hook on the message thread).
    Keys typed into a window `isPluginWindow` accepts are offered to `handleKey`; when it
    returns true the event is swallowed, so the plugin doesn't see that key.

    Not offered: keys with Cmd/Ctrl/Alt held (shortcuts), and keys typed into a native text
    field (an NSText first responder, a Win32 Edit/RichEdit control). The release of a key
    that was taken is always offered, whichever window has focus by then, so no note hangs.
*/
class PluginWindowKeys
{
public:
    using KeyHandler = std::function<bool (juce::juce_wchar key, bool isDown)>;
    using WindowFilter = std::function<bool (juce::Component& topLevelWindow)>;

    PluginWindowKeys (KeyHandler handleKey, WindowFilter isPluginWindow);
    ~PluginWindowKeys();

    /// Makes sure Tune sees keys before the plugins do. On Windows, a JUCE-based plugin installs
    /// its own key hook when its editor opens; hooks run newest first, and JUCE's doesn't pass
    /// on the keys its editor uses, so Tune re-installs its hook whenever a plugin window is
    /// activated. (Nothing to do on macOS.)
    void moveToFront();

private:
    KeyHandler handleKey;
    WindowFilter isPluginWindow;

    struct Native;
    std::unique_ptr<Native> native;

    JUCE_DECLARE_NON_COPYABLE (PluginWindowKeys)
};

} // namespace tune
