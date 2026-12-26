#include "KeyUtils.h"

#include <algorithm>
#include <cstdio>
#include <iterator>

namespace pm {
namespace {

std::string Narrow(const wchar_t* text) {
    if (!text || !*text) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    return out;
}

bool IsMouseButton(UINT vk) {
    return vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_XBUTTON1 ||
           vk == VK_XBUTTON2;
}

bool IsKeyboardKey(UINT vk) {
    if (vk < 0x07 || vk > 0xFE) return false;
    switch (vk) {
    case VK_CANCEL:
    case VK_PACKET:
    case VK_PROCESSKEY:
    case VK_ATTN:
        return false;
    default:
        return true;
    }
}

} // namespace

UINT VirtualKeyScanCode(UINT vk) {
    switch (vk) {
    case VK_LSHIFT: return 0x2A;
    case VK_RSHIFT: return 0x36;
    case VK_LCONTROL: return 0x1D;
    case VK_RCONTROL: return 0xE01D;
    case VK_LMENU: return 0x38;
    case VK_RMENU: return 0xE038;
    default: return MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
    }
}

bool IsTriggerKeyBindable(UINT vk) {
    if (vk == 0) return false;
    if (IsMouseButton(vk)) return true;
    return IsKeyboardKey(vk) && vk != VK_ESCAPE;
}

bool IsHotkeyKey(UINT vk) {
    if (!IsKeyboardKey(vk)) return false;
    return true;
}

bool IsMouseBind(UINT vk) { return IsMouseButton(vk); }

bool IsTriggerKeyDown(UINT vk) {
    if (!IsTriggerKeyBindable(vk)) return false;
    return (GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0;
}

std::string VirtualKeyName(UINT virtualKey) {
    if (virtualKey == 0) return "Not set";
    switch (virtualKey) {
    case VK_LBUTTON: return "Left Click";
    case VK_RBUTTON: return "Right Click";
    case VK_MBUTTON: return "Middle Click";
    case VK_XBUTTON1: return "Mouse 4";
    case VK_XBUTTON2: return "Mouse 5";
    default: break;
    }

    switch (virtualKey) {
    case VK_LSHIFT: return "Left Shift";
    case VK_RSHIFT: return "Right Shift";
    case VK_LCONTROL: return "Left Ctrl";
    case VK_RCONTROL: return "Right Ctrl";
    case VK_LMENU: return "Left Alt";
    case VK_RMENU: return "Right Alt";
    default: break;
    }

    wchar_t name[64]{};
    const UINT scan = VirtualKeyScanCode(virtualKey);
    LONG lparam = static_cast<LONG>((scan & 0xFFu) << 16);
    if (scan & 0xE000u) lparam |= 1 << 24;
    if (scan != 0 && GetKeyNameTextW(lparam, name, static_cast<int>(std::size(name))) > 0) {
        const std::string text = Narrow(name);
        if (!text.empty()) return text;
    }

    char fallback[32]{};
    std::snprintf(fallback, sizeof(fallback), "Key 0x%02X", virtualKey);
    return fallback;
}

void KeyRecorder::Begin(HWND owner, bool keyboardOnly) {
    owner_ = owner;
    keyboardOnly_ = keyboardOnly;
    active_ = true;
    pending_ = 0;
    std::fill(std::begin(down_), std::end(down_), false);
    for (int vk = 0; vk < 256; ++vk) {
        down_[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
    }
}

void KeyRecorder::Cancel() {
    active_ = false;
    owner_ = nullptr;
    pending_ = 0;
}

void KeyRecorder::Push(UINT virtualKey) {
    if (!active_ || virtualKey == 0) return;
    if (virtualKey == VK_ESCAPE) {
        Cancel();
        return;
    }
    const bool allowed = keyboardOnly_ ? IsHotkeyKey(virtualKey) : IsTriggerKeyBindable(virtualKey);
    if (allowed && pending_ == 0) pending_ = virtualKey;
}

UINT KeyRecorder::Poll() {
    if (!active_) return 0;

    // A key or button received through a window message wins over polling.
    if (pending_ != 0) {
        const UINT captured = pending_;
        pending_ = 0;
        Cancel();
        return captured;
    }

    if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) && !down_[VK_ESCAPE]) {
        Cancel();
        return 0;
    }

    // Poll globally while recording. The user can click or press the game key
    // in another window without focusing the menu first.
    UINT captured = 0;
    for (int vk = 1; vk < 256; ++vk) {
        const bool isDown = (GetAsyncKeyState(vk) & 0x8000) != 0;
        const bool allowed = keyboardOnly_ ? IsHotkeyKey(static_cast<UINT>(vk))
                                           : IsTriggerKeyBindable(static_cast<UINT>(vk));
        if (isDown && !down_[vk] && allowed) {
            captured = static_cast<UINT>(vk);
        }
        down_[vk] = isDown;
    }

    if (captured != 0) Cancel();
    return captured;
}

} // namespace pm
