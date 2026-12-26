#pragma once

#include "Types.h"
#include <windows.h>

namespace pm {

class HotkeyManager {
public:
    static constexpr int kToggleMacro = 1;
    static constexpr int kToggleMenu = 2;
    static constexpr int kToggleBox = 3;
    static constexpr int kPick1 = 4;
    static constexpr int kPick2 = 5;
    static constexpr int kHideAll = 6;
    static constexpr int kInvis = 7;
    static constexpr int kHudLock = 8;
    static constexpr int kAutoPick = 9;

    // Registers the user-configured hotkeys (F5 arm, F6 menu, F7 box, F8/F9
    // pickers, F3 hide and F4 Invis by default).
    static HotkeyStatus RegisterAll(HWND window, const AppConfig& cfg);
    static void UnregisterAll(HWND window);
};

} // namespace pm
