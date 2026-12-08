#import <AppKit/AppKit.h>

#include "PluginWindowKeys.h"

namespace tune
{
struct PluginWindowKeys::Native
{
    explicit Native (PluginWindowKeys& o) : owner (o)
    {
        monitor = [[NSEvent addLocalMonitorForEventsMatchingMask: NSEventMaskKeyDown | NSEventMaskKeyUp
                                                         handler: ^NSEvent* (NSEvent* event)
                                                         {
                                                             return take (event) ? nil : event;
                                                         }] retain];
    }

    ~Native()
    {
        if (monitor != nil)
        {
            [NSEvent removeMonitor: monitor];
            [monitor release];
        }
    }

private:
    PluginWindowKeys& owner;
    id monitor = nil;
    std::array<juce::juce_wchar, 256> takenByKeyCode {}; // the key each held key code was offered as

    bool take (NSEvent* event)
    {
        const auto code = (size_t) (event.keyCode & 0xff);

        if (event.type == NSEventTypeKeyUp)
        {
            const auto key = std::exchange (takenByKeyCode[code], 0);
            return key != 0 && owner.handleKey (key, false);
        }

        if ((event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption)) != 0)
            return false;

        if (! isPluginWindow (event.window) || [[event.window firstResponder] isKindOfClass: [NSText class]])
            return false;

        NSString* chars = event.charactersIgnoringModifiers;

        if (chars.length != 1)
            return false;

        const auto key = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) [chars characterAtIndex: 0]);

        if (! owner.handleKey (key, true))
            return false;

        takenByKeyCode[code] = key;
        return true;
    }

    bool isPluginWindow (NSWindow* window) const
    {
        if (window == nil)
            return false;

        for (int i = juce::ComponentPeer::getNumPeers(); --i >= 0;)
            if (auto* peer = juce::ComponentPeer::getPeer (i))
                if ([(NSView*) peer->getNativeHandle() window] == window)
                    return owner.isPluginWindow (peer->getComponent());

        return false;
    }
};

PluginWindowKeys::PluginWindowKeys (KeyHandler h, WindowFilter f)
    : handleKey (std::move (h)), isPluginWindow (std::move (f)), native (std::make_unique<Native> (*this))
{
}

PluginWindowKeys::~PluginWindowKeys() = default;

void PluginWindowKeys::moveToFront() {}

} // namespace tune
