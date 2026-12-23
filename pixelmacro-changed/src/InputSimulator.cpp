#include "InputSimulator.h"

#include <windows.h>

namespace pm {
namespace {

std::string LastErrorText(const char* what) {
    return std::string(what) + " (Windows error " + std::to_string(GetLastError()) + ").";
}

} // namespace

MacroPattern DetectTriggerPattern(UINT autoShootKey, UINT autoWallKey) {
    if (autoWallKey != 0 && IsTriggerKeyDown(autoWallKey)) return MacroPattern::Combo;
    if (autoShootKey != 0 && IsTriggerKeyDown(autoShootKey)) return MacroPattern::Click;
    return MacroPattern::None;
}

bool SendVirtualKey(UINT virtualKey, bool down, std::string& error) {
    error.clear();
    if (virtualKey == 0 || virtualKey > 0xFF) {
        error = "The required keybind is not set.";
        return false;
    }

    INPUT input{};
    if (virtualKey == VK_LBUTTON || virtualKey == VK_RBUTTON || virtualKey == VK_MBUTTON ||
        virtualKey == VK_XBUTTON1 || virtualKey == VK_XBUTTON2) {
        input.type = INPUT_MOUSE;
        if (virtualKey == VK_LBUTTON)
            input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        else if (virtualKey == VK_RBUTTON)
            input.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
        else if (virtualKey == VK_MBUTTON)
            input.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
        else {
            input.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
            input.mi.mouseData = virtualKey == VK_XBUTTON2 ? XBUTTON2 : XBUTTON1;
        }
    } else {
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = static_cast<WORD>(virtualKey);
        input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    }

    if (SendInput(1, &input, sizeof(INPUT)) != 1) {
        error = LastErrorText("SendInput was rejected; the foreground window may be elevated (UIPI)");
        return false;
    }
    return true;
}

bool TapVirtualKey(UINT virtualKey, std::string& error) {
    if (!SendVirtualKey(virtualKey, true, error)) return false;
    Sleep(12); // same hold time as the old working build
    return SendVirtualKey(virtualKey, false, error);
}

bool FireMacro(MacroPattern pattern, UINT shootKey, UINT wallKey, int wallDelayMs, bool pumpAfterKill,
               int pumpDelayMs, UINT pumpKey, std::string& error) {
    error.clear();
    if (pattern == MacroPattern::None) {
        error = "No trigger key is held.";
        return false;
    }
    if (shootKey == 0) {
        error = "The Shoot keybind is not set.";
        return false;
    }
    if (pattern == MacroPattern::Combo && wallKey == 0) {
        error = "The Wall keybind is not set.";
        return false;
    }

    // Click a shot of the user's Shoot keybind first (down, 10 ms, up).
    // Combo uses the same shot and then taps the Wall keybind after the
    // user's delay. Shoot is never held across the Wall tap.
    if (!SendVirtualKey(shootKey, true, error)) return false;
    Sleep(10);
    if (!SendVirtualKey(shootKey, false, error)) return false;

    if (pattern == MacroPattern::Combo) {
        const int delay = wallDelayMs < 0 ? 0 : (wallDelayMs > 100 ? 100 : wallDelayMs);
        if (delay > 0) Sleep(static_cast<DWORD>(delay));
        if (!TapVirtualKey(wallKey, error)) return false;
    }

    if (pumpAfterKill && pumpKey != 0) {
        const int delay = pumpDelayMs < 0 ? 0 : pumpDelayMs;
        if (delay > 0) Sleep(static_cast<DWORD>(delay));
        if (!TapVirtualKey(pumpKey, error)) return false;
    }
    return true;
}

} // namespace pm
