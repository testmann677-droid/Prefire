#include "InputSimulator.h"

#include "ViGEmOut.h"

#include <windows.h>

namespace pm {
namespace {

std::string LastErrorText(const char* what) {
    return std::string(what) + " (Windows error " + std::to_string(GetLastError()) + ").";
}

} // namespace

MacroPattern DetectTriggerPattern(UINT autoShootKey, UINT autoWallKey) {
    if (autoWallKey != 0 && IsBindDown(autoWallKey)) return MacroPattern::Combo;
    if (autoShootKey != 0 && IsBindDown(autoShootKey)) return MacroPattern::Click;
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

bool SendBind(UINT bind, UINT defaultKey, bool down, std::string& error) {
    if (IsPadBind(bind)) {
        // Controller button output goes to the game through the virtual pad
        // (ViGEmBus driver + ViGEmClient).
        VigemEnsurePlugged();
        std::string padError;
        if (VigemSendButton(PadButtonOf(bind), down, padError)) {
            error.clear();
            return true;
        }
        // No driver: fall back to the slot's default keyboard/mouse key so the
        // macro keeps working. The clear driver message stays in `error`.
        std::string keyError;
        if (SendVirtualKey(defaultKey, down, keyError)) {
            error = padError;
            return true;
        }
        error = padError;
        return false;
    }
    return SendVirtualKey(bind != 0 ? bind : defaultKey, down, error);
}

bool TapBind(UINT bind, UINT defaultKey, std::string& error) {
    std::string warn;
    if (!SendBind(bind, defaultKey, true, error)) return false;
    if (!error.empty()) warn = error;
    Sleep(12);
    if (!SendBind(bind, defaultKey, false, error)) return false;
    if (!error.empty() && warn.empty()) warn = error;
    error = warn;
    return true;
}

bool FireMacro(MacroPattern pattern, UINT shootBind, UINT wallBind, UINT placeBind, int wallDelayMs,
               bool pumpAfterKill, int pumpDelayMs, UINT pumpBind, std::string& error) {
    error.clear();
    if (pattern == MacroPattern::None) {
        error = "No trigger key is held.";
        return false;
    }
    if (shootBind == 0) {
        error = "The Shoot keybind is not set.";
        return false;
    }
    if (pattern == MacroPattern::Combo && wallBind == 0) {
        error = "The Wall keybind is not set.";
        return false;
    }

    // Click a shot of the user's Shoot bind first (down, 10 ms, up).
    // Combo uses the same shot and then taps the Wall/build bind after the
    // user's delay. Shoot is never held across the Wall tap.
    std::string warn;
    if (!SendBind(shootBind, kDefaultShootKey, true, error)) return false;
    if (!error.empty()) warn = error;
    Sleep(10);
    if (!SendBind(shootBind, kDefaultShootKey, false, error)) return false;
    if (!error.empty() && warn.empty()) warn = error;

    if (pattern == MacroPattern::Combo) {
        const int delay = wallDelayMs < 0 ? 0 : (wallDelayMs > 100 ? 100 : wallDelayMs);
        if (delay > 0) Sleep(static_cast<DWORD>(delay));
        if (!SendBind(placeBind, kDefaultPlaceKey, true, error)) return false;
        if (!error.empty() && warn.empty()) warn = error;
        std::string wallError;
        const bool wallSent = TapBind(wallBind, kDefaultWallKey, wallError);
        std::string releaseError;
        const bool placeReleased = SendBind(placeBind, kDefaultPlaceKey, false, releaseError);
        if (!wallSent) {
            error = wallError.empty() ? "The building bind could not be sent." : wallError;
            return false;
        }
        if (!placeReleased) {
            error = releaseError.empty() ? "The Place bind could not be released." : releaseError;
            return false;
        }
        if (!wallError.empty() && warn.empty()) warn = wallError;
        if (!releaseError.empty() && warn.empty()) warn = releaseError;
    }

    if (pumpAfterKill && pumpBind != 0) {
        const int delay = pumpDelayMs < 0 ? 0 : pumpDelayMs;
        if (delay > 0) Sleep(static_cast<DWORD>(delay));
        if (!TapBind(pumpBind, kDefaultPumpKey, error)) return false;
        if (!error.empty() && warn.empty()) warn = error;
    }
    // A fallback key may have been sent instead of the pad button; keep that
    // clear message so the menu can show it.
    error = warn;
    return true;
}

} // namespace pm
