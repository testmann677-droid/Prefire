#pragma once

#include <windows.h>

#include <string>

namespace pm {

// Bind value layout: 0 = not set; 1..255 = keyboard key or mouse button
// (Windows virtual key); 0x1001..0x1010 = controller button. A bind slot holds
// one value, so a keyboard key, a mouse button or a controller button can be
// recorded in the same slot and saved in settings.ini like any other bind.
constexpr UINT kPadBindBase = 0x1000;

enum class PadButton : int {
    None = 0,
    Cross = 1,   // Cross / A
    Circle = 2,  // Circle / B
    Square = 3,  // Square / X
    Triangle = 4,// Triangle / Y
    L1 = 5,      // L1 / LB
    R1 = 6,      // R1 / RB
    LT = 7,      // LT / L2
    RT = 8,      // RT / R2
    Share = 9,   // Share / Back
    Options = 10,// Options / Start
    L3 = 11,
    R3 = 12,
    DpadUp = 13,
    DpadDown = 14,
    DpadLeft = 15,
    DpadRight = 16,
    Count = 17
};

inline bool IsPadBind(UINT bind) {
    return bind >= kPadBindBase && bind < kPadBindBase + static_cast<UINT>(PadButton::Count);
}

inline UINT PadBind(PadButton button) { return kPadBindBase + static_cast<UINT>(button); }

inline PadButton PadButtonOf(UINT bind) {
    return IsPadBind(bind) ? static_cast<PadButton>(bind - kPadBindBase) : PadButton::None;
}

inline UINT PadBit(PadButton button) { return 1u << (static_cast<int>(button) - 1); }

// Controller naming layout preset: 0 = PS5 (DualSense names), 1 = Xbox names.
enum class PadLayout : int { PS5 = 0, Xbox = 1 };
void PadSetLayout(int layout); // 0 = PS5, 1 = Xbox
int PadGetLayout();

// True for any bind a keybind slot can hold: a keyboard key, a mouse button or
// a controller button. Escape cannot be bound.
bool IsBindBindable(UINT bind);

// True while a bind is held: keyboard/mouse uses GetAsyncKeyState, controller
// buttons read the snapshot filled by PadTick. For a controller button this
// returns false when no pad is connected.
bool IsBindDown(UINT bind);

// Player-facing controller button name. Both pads are named, for example
// "RT / R2", "Triangle / Y", "Cross / A", "D-pad Up".
std::string PadButtonName(PadButton button);

// Name for any bind value: controller buttons use PadButtonName, keyboard and
// mouse use VirtualKeyName, 0 returns "Not set".
std::string BindName(UINT bind);

// True when a controller button (XInput or DirectInput fallback) is present.
bool PadConnected();

// Current controller buttons as a bitmask of PadBit(button). Safe to read from
// any thread; it only returns the snapshot filled by PadTick.
UINT PadMask();

// Fast pad poll for the macro engine loop: refreshes the button snapshot for
// XInput pads that are already connected, with no probing and no DirectInput
// work. Does nothing when no pad is connected or in test mode.
void PadEnginePoll();

// Poll the controller. Call this ONLY from the normal app tick. When no pad is
// present it only probes now and then and reads nothing else. When a pad is
// present it reads the pad state and stores the button snapshot.
void PadTick(HWND window);

// Test hook used by the release screenshots/audit when no physical pad is
// attached. Active only when the process was started with PM_TEST_PAD=1.
bool PadTestMode();
bool PadTestSetButton(int button, bool down);

} // namespace pm
