#include "HotkeyManager.h"

namespace pm {
namespace {

bool RegisterOne(HWND window, int id, UINT key, bool& flag, HotkeyStatus& status) {
    flag = false;
    if (key == 0 || !IsHotkeyKey(key)) {
        if (!status.error.empty()) status.error += ", ";
        status.error += "Hotkey not set";
        return false;
    }
    if (RegisterHotKey(window, id, MOD_NOREPEAT, key)) {
        flag = true;
        return true;
    }
    const DWORD errorCode = GetLastError();
    if (!status.error.empty()) status.error += ", ";
    status.error += VirtualKeyName(key) + " unavailable (error " + std::to_string(errorCode) + ")";
    return false;
}

} // namespace

HotkeyStatus HotkeyManager::RegisterAll(HWND window, const AppConfig& cfg) {
    HotkeyStatus status;
    // A controller button or a mouse button in a hotkey slot is handled by the
    // app poll (pad edges and mouse button edges), so there is nothing to
    // register with Windows for it. Keyboard keys use RegisterHotKey.
    const auto reg = [&](int id, UINT bind, bool& flag) {
        if (bind != 0 && (IsPadBind(bind) || IsMouseBind(bind))) {
            flag = true;
            return;
        }
        RegisterOne(window, id, bind, flag, status);
    };
    reg(kToggleMacro, cfg.hkArm, status.arm);
    reg(kToggleMenu, cfg.hkMenu, status.menu);
    reg(kToggleBox, cfg.hkBox, status.box);
    reg(kPick1, cfg.hkPick1, status.pick1);
    reg(kPick2, cfg.hkPick2, status.pick2);
    reg(kHideAll, cfg.hkHide, status.hide);
    reg(kInvis, cfg.hkInvis, status.invis);
    reg(kHudLock, cfg.hkHudLock, status.hudLock);
    reg(kAutoPick, cfg.hkAutoPick, status.autoPick);
    return status;
}

void HotkeyManager::UnregisterAll(HWND window) {
    UnregisterHotKey(window, kToggleMacro);
    UnregisterHotKey(window, kToggleMenu);
    UnregisterHotKey(window, kToggleBox);
    UnregisterHotKey(window, kPick1);
    UnregisterHotKey(window, kPick2);
    UnregisterHotKey(window, kHideAll);
    UnregisterHotKey(window, kInvis);
    UnregisterHotKey(window, kHudLock);
    UnregisterHotKey(window, kAutoPick);
}

} // namespace pm
