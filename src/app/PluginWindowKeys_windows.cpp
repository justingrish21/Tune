#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "PluginWindowKeys.h"

namespace tune
{
struct PluginWindowKeys::Native
{
    explicit Native (PluginWindowKeys& o) : owner (o)
    {
        jassert (instance == nullptr);
        instance = this;
        install();
    }

    ~Native()
    {
        uninstall();
        instance = nullptr;
    }

    void install()
    {
        uninstall();
        hook = SetWindowsHookExW (WH_GETMESSAGE, getMessageHook, nullptr, GetCurrentThreadId());
        jassert (hook != nullptr);
    }

    void uninstall()
    {
        if (hook != nullptr)
            UnhookWindowsHookEx (std::exchange (hook, nullptr));
    }

private:
    PluginWindowKeys& owner;
    HHOOK hook = nullptr;
    std::array<juce::juce_wchar, 256> takenByVirtualKey {}; // the key each held VK was offered as

    static inline Native* instance = nullptr;

    // Called for every message the message thread takes off its queue, before it is
    // translated and dispatched. Turning a message into WM_NULL swallows it.
    static LRESULT CALLBACK getMessageHook (int code, WPARAM removal, LPARAM lParam)
    {
        if (code == HC_ACTION && removal == PM_REMOVE && instance != nullptr)
            if (auto* msg = reinterpret_cast<MSG*> (lParam); instance->take (*msg))
                msg->message = WM_NULL;

        return CallNextHookEx (nullptr, code, removal, lParam);
    }

    bool take (const MSG& m)
    {
        if (m.message != WM_KEYDOWN && m.message != WM_KEYUP)
            return false; // WM_SYSKEY* means Alt is down: a shortcut

        const auto vk = (size_t) (m.wParam & 0xff);

        if (m.message == WM_KEYUP)
        {
            const auto key = std::exchange (takenByVirtualKey[vk], 0);
            return key != 0 && owner.handleKey (key, false);
        }

        if (GetKeyState (VK_CONTROL) < 0 || GetKeyState (VK_MENU) < 0 || GetKeyState (VK_LWIN) < 0 || GetKeyState (VK_RWIN) < 0)
            return false;

        if (! isInPluginWindow (m.hwnd) || isTextField (m.hwnd))
            return false;

        // The unshifted character for this key in the current layout (high bit = dead key).
        const auto mapped = MapVirtualKeyW ((UINT) vk, MAPVK_VK_TO_CHAR);

        if (mapped == 0 || (mapped & 0x80000000u) != 0)
            return false;

        const auto key = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) mapped);

        if (! owner.handleKey (key, true))
            return false;

        takenByVirtualKey[vk] = key;
        return true;
    }

    bool isInPluginWindow (HWND target) const
    {
        const auto root = GetAncestor (target, GA_ROOT);

        for (int i = juce::ComponentPeer::getNumPeers(); --i >= 0;)
            if (auto* peer = juce::ComponentPeer::getPeer (i))
                if ((HWND) peer->getNativeHandle() == root)
                    return owner.isPluginWindow (peer->getComponent());

        return false;
    }

    static bool isTextField (HWND target)
    {
        wchar_t name[64] = {};
        GetClassNameW (target, name, (int) std::size (name));

        const juce::String className (name);
        return className.equalsIgnoreCase ("Edit") || className.startsWithIgnoreCase ("RichEdit");
    }
};

PluginWindowKeys::PluginWindowKeys (KeyHandler h, WindowFilter f)
    : handleKey (std::move (h)), isPluginWindow (std::move (f)), native (std::make_unique<Native> (*this))
{
}

PluginWindowKeys::~PluginWindowKeys() = default;

void PluginWindowKeys::moveToFront()
{
    native->install();
}

} // namespace tune
