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
    RegisterOne(window, kToggleMacro, cfg.hkArm, status.arm, status);
    RegisterOne(window, kToggleMenu, cfg.hkMenu, status.menu, status);
    RegisterOne(window, kToggleBox, cfg.hkBox, status.box, status);
    RegisterOne(window, kPick1, cfg.hkPick1, status.pick1, status);
    RegisterOne(window, kPick2, cfg.hkPick2, status.pick2, status);
    RegisterOne(window, kHideAll, cfg.hkHide, status.hide, status);
    RegisterOne(window, kInvis, cfg.hkInvis, status.invis, status);
    RegisterOne(window, kHudLock, cfg.hkHudLock, status.hudLock, status);
    // Auto Pick trigger can be a controller button. It is then handled by the
    // pad poll in the app tick, so there is nothing to register with Windows.
    if (IsPadBind(cfg.hkAutoPick)) {
        status.autoPick = true;
    } else {
        RegisterOne(window, kAutoPick, cfg.hkAutoPick, status.autoPick, status);
    }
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
