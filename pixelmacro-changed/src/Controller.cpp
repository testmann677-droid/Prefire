#include "Controller.h"

#include "KeyUtils.h"
#include "ViGEmOut.h"

#include <dinput.h>
#include <xinput.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cwctype>
#include <string>
#include <vector>

namespace pm {
namespace {

std::atomic<bool> g_connected{false};
std::atomic<UINT> g_mask{0};
std::atomic<UINT> g_testMask{0};
std::atomic<int> g_layout{0};
std::atomic<int> g_testMode{-1};

long long MsNow() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
XInputGetStateFn g_xinputGetState = nullptr;
bool g_xinputTried = false;

IDirectInput8W* g_di = nullptr;
bool g_diTried = false;

struct DiPad {
    IDirectInputDevice8W* device = nullptr;
    bool playstation = false;
};

std::vector<DiPad> g_diPads;
HWND g_window = nullptr;

enum class PadSource { None, XInput, DirectInput };
std::atomic<PadSource> g_source{PadSource::None};
long long g_lastProbeMs = -100000;
long long g_lastDiProbeMs = -100000;

void EnsureXInput() {
    if (g_xinputTried) return;
    g_xinputTried = true;
    const wchar_t* names[] = {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"};
    for (const wchar_t* name : names) {
        HMODULE module = LoadLibraryW(name);
        if (!module) continue;
        g_xinputGetState = reinterpret_cast<XInputGetStateFn>(GetProcAddress(module, "XInputGetState"));
        if (g_xinputGetState) return;
        FreeLibrary(module);
    }
}

UINT XInputMask(const XINPUT_GAMEPAD& pad) {
    UINT mask = 0;
    const auto add = [&mask](PadButton b) { mask |= PadBit(b); };
    if (pad.wButtons & XINPUT_GAMEPAD_A) add(PadButton::Cross);
    if (pad.wButtons & XINPUT_GAMEPAD_B) add(PadButton::Circle);
    if (pad.wButtons & XINPUT_GAMEPAD_X) add(PadButton::Square);
    if (pad.wButtons & XINPUT_GAMEPAD_Y) add(PadButton::Triangle);
    if (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) add(PadButton::L1);
    if (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) add(PadButton::R1);
    if (pad.wButtons & XINPUT_GAMEPAD_BACK) add(PadButton::Share);
    if (pad.wButtons & XINPUT_GAMEPAD_START) add(PadButton::Options);
    if (pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) add(PadButton::L3);
    if (pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) add(PadButton::R3);
    if (pad.wButtons & XINPUT_GAMEPAD_DPAD_UP) add(PadButton::DpadUp);
    if (pad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) add(PadButton::DpadDown);
    if (pad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) add(PadButton::DpadLeft);
    if (pad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) add(PadButton::DpadRight);
    if (pad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) add(PadButton::LT);
    if (pad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) add(PadButton::RT);
    return mask;
}

bool LooksPlayStation(const std::wstring& productName) {
    std::wstring low = productName;
    std::transform(low.begin(), low.end(), low.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    const wchar_t* needles[] = {L"dualsense", L"dualshock", L"wireless controller", L"ps5", L"ps4"};
    for (const wchar_t* needle : needles) {
        if (low.find(needle) != std::wstring::npos) return true;
    }
    return false;
}

BOOL CALLBACK EnumDiDevice(LPCDIDEVICEINSTANCEW instance, LPVOID) {
    if (!g_di || !instance) return DIENUM_CONTINUE;
    IDirectInputDevice8W* device = nullptr;
    if (FAILED(g_di->CreateDevice(instance->guidInstance, &device, nullptr)) || !device) {
        return DIENUM_CONTINUE;
    }
    if (FAILED(device->SetDataFormat(&c_dfDIJoystick)) ||
        FAILED(device->SetCooperativeLevel(g_window ? g_window : GetDesktopWindow(),
                                           DISCL_BACKGROUND | DISCL_NONEXCLUSIVE))) {
        device->Release();
        return DIENUM_CONTINUE;
    }
    device->Acquire();
    DiPad pad;
    pad.device = device;
    pad.playstation = LooksPlayStation(instance->tszProductName);
    g_diPads.push_back(pad);
    return DIENUM_CONTINUE;
}

void ReleaseDiPads() {
    for (DiPad& pad : g_diPads) {
        if (pad.device) {
            pad.device->Unacquire();
            pad.device->Release();
        }
    }
    g_diPads.clear();
}

void RefreshDirectInput(HWND window) {
    g_window = window;
    if (!g_diTried) {
        g_diTried = true;
        HMODULE module = LoadLibraryW(L"dinput8.dll");
        if (module) {
            using CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
            CreateFn create = reinterpret_cast<CreateFn>(GetProcAddress(module, "DirectInput8Create"));
            if (create) {
                create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                       reinterpret_cast<LPVOID*>(&g_di), nullptr);
            }
        }
    }
    ReleaseDiPads();
    if (g_di) g_di->EnumDevices(DI8DEVCLASS_GAMECTRL, EnumDiDevice, nullptr, DIEDFL_ATTACHEDONLY);
}

UINT DiMask(const DIJOYSTATE& js, bool playstation) {
    UINT mask = 0;
    const auto add = [&mask](PadButton b) { mask |= PadBit(b); };
    const auto btn = [&js](int index) { return index >= 0 && index < 32 && (js.rgbButtons[index] & 0x80) != 0; };
    if (playstation) {
        // DualShock / DualSense over DirectInput HID.
        if (btn(0)) add(PadButton::Square);
        if (btn(1)) add(PadButton::Cross);
        if (btn(2)) add(PadButton::Circle);
        if (btn(3)) add(PadButton::Triangle);
        if (btn(4)) add(PadButton::L1);
        if (btn(5)) add(PadButton::R1);
        if (btn(6)) add(PadButton::LT);
        if (btn(7)) add(PadButton::RT);
        if (btn(8)) add(PadButton::Share);
        if (btn(9)) add(PadButton::Options);
        if (btn(10)) add(PadButton::L3);
        if (btn(11)) add(PadButton::R3);
    } else {
        // Xbox-compatible pad over DirectInput HID.
        if (btn(0)) add(PadButton::Cross);
        if (btn(1)) add(PadButton::Circle);
        if (btn(2)) add(PadButton::Square);
        if (btn(3)) add(PadButton::Triangle);
        if (btn(4)) add(PadButton::L1);
        if (btn(5)) add(PadButton::R1);
        if (btn(6)) add(PadButton::Share);
        if (btn(7)) add(PadButton::Options);
        if (btn(8)) add(PadButton::L3);
        if (btn(9)) add(PadButton::R3);
        // Triggers on the Z axis when the driver reports them as an axis.
        if (js.lZ > 49152) add(PadButton::LT);
        if (js.lZ < 16384) add(PadButton::RT);
    }
    const DWORD pov = js.rgdwPOV[0];
    if (pov != 0xFFFFFFFFul) {
        const DWORD deg = pov / 100;
        if (deg >= 315 || deg <= 45) add(PadButton::DpadUp);
        if (deg >= 45 && deg <= 135) add(PadButton::DpadRight);
        if (deg >= 135 && deg <= 225) add(PadButton::DpadDown);
        if (deg >= 225 && deg <= 315) add(PadButton::DpadLeft);
    }
    return mask;
}

UINT ReadDirectInput() {
    UINT mask = 0;
    for (auto it = g_diPads.begin(); it != g_diPads.end();) {
        DIJOYSTATE state{};
        HRESULT hr = it->device->Poll();
        if (FAILED(hr)) hr = it->device->Acquire();
        if (SUCCEEDED(hr)) hr = it->device->GetDeviceState(sizeof(state), &state);
        if (FAILED(hr)) {
            it->device->Release();
            it = g_diPads.erase(it);
            continue;
        }
        mask |= DiMask(state, it->playstation);
        ++it;
    }
    return mask;
}

DWORD g_xiUsers = 0; // bit i = XInput user i had a pad at the last probe

UINT ReadXInput(bool& any, bool fullScan) {
    any = false;
    UINT mask = 0;
    if (!g_xinputGetState) return 0;
    if (fullScan || g_xiUsers == 0) {
        g_xiUsers = 0;
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            XINPUT_STATE state{};
            if (VigemUserIndex() == static_cast<int>(i)) continue; // our own virtual pad
            if (g_xinputGetState(i, &state) == ERROR_SUCCESS) {
                g_xiUsers |= (1u << i);
                any = true;
                mask |= XInputMask(state.Gamepad);
            }
        }
        return mask;
    }
    // Steady state: read only the user slots that had a pad at the last probe.
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        if ((g_xiUsers & (1u << i)) == 0) continue;
        if (VigemUserIndex() == static_cast<int>(i)) continue; // our own virtual pad
        XINPUT_STATE state{};
        if (g_xinputGetState(i, &state) == ERROR_SUCCESS) {
            any = true;
            mask |= XInputMask(state.Gamepad);
        } else {
            g_xiUsers &= ~(1u << i);
        }
    }
    return mask;
}

} // namespace

bool IsBindBindable(UINT bind) {
    if (bind == 0) return false;
    if (IsPadBind(bind)) return true;
    return IsTriggerKeyBindable(bind);
}

bool IsBindDown(UINT bind) {
    if (bind == 0) return false;
    if (IsPadBind(bind)) {
        const PadButton b = PadButtonOf(bind);
        return (PadMask() & PadBit(b)) != 0;
    }
    return (GetAsyncKeyState(static_cast<int>(bind)) & 0x8000) != 0;
}

void PadSetLayout(int layout) { g_layout.store(layout == 1 ? 1 : 0, std::memory_order_relaxed); }

int PadGetLayout() { return g_layout.load(std::memory_order_relaxed); }

// Player-facing controller button name. PS5 layout uses the DualSense names,
// Xbox layout uses the Xbox names. No combined "A / Cross" strings any more.
std::string PadButtonName(PadButton button) {
    const bool xbox = g_layout.load(std::memory_order_relaxed) == 1;
    switch (button) {
    case PadButton::Cross: return xbox ? "A" : "Cross";
    case PadButton::Circle: return xbox ? "B" : "Circle";
    case PadButton::Square: return xbox ? "X" : "Square";
    case PadButton::Triangle: return xbox ? "Y" : "Triangle";
    case PadButton::L1: return xbox ? "LB" : "L1";
    case PadButton::R1: return xbox ? "RB" : "R1";
    case PadButton::LT: return xbox ? "LT" : "L2";
    case PadButton::RT: return xbox ? "RT" : "R2";
    case PadButton::Share: return xbox ? "View" : "Create";
    case PadButton::Options: return xbox ? "Menu" : "Options";
    case PadButton::L3: return "L3";
    case PadButton::R3: return "R3";
    case PadButton::DpadUp: return "D-pad Up";
    case PadButton::DpadDown: return "D-pad Down";
    case PadButton::DpadLeft: return "D-pad Left";
    case PadButton::DpadRight: return "D-pad Right";
    default: return "Not set";
    }
}

std::string BindName(UINT bind) {
    if (IsPadBind(bind)) return PadButtonName(PadButtonOf(bind));
    return VirtualKeyName(bind);
}

bool PadConnected() { return g_connected.load(std::memory_order_relaxed); }

UINT PadMask() {
    // Test hook: the injected button state is read directly, so the engine loop
    // sees a button press at once, exactly like a real pad poll.
    if (PadTestMode()) return g_testMask.load(std::memory_order_relaxed);
    return g_mask.load(std::memory_order_relaxed);
}

// Engine-loop pad poll: only for XInput pads that are already connected. No
// device probing, no DirectInput, nothing when the pad source is something
// else. The app tick keeps doing the full PadTick.
void PadEnginePoll() {
    if (PadTestMode()) return;
    if (g_source.load(std::memory_order_relaxed) != PadSource::XInput) return;
    if (!g_xinputGetState) return;
    const UINT users = g_xiUsers;
    if (users == 0) return;
    UINT mask = 0;
    bool any = false;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        if ((users & (1u << i)) == 0) continue;
        if (VigemUserIndex() == static_cast<int>(i)) continue;
        XINPUT_STATE state{};
        if (g_xinputGetState(i, &state) == ERROR_SUCCESS) {
            any = true;
            mask |= XInputMask(state.Gamepad);
        }
    }
    if (any) g_mask.store(mask, std::memory_order_relaxed);
}

bool PadTestMode() {
    int mode = g_testMode.load(std::memory_order_relaxed);
    if (mode < 0) {
        mode = std::getenv("PM_TEST_PAD") != nullptr ? 1 : 0;
        g_testMode.store(mode, std::memory_order_relaxed);
    }
    return mode != 0;
}

bool PadTestSetButton(int button, bool down) {
    if (!PadTestMode()) return false;
    UINT mask = g_testMask.load(std::memory_order_relaxed);
    if (button <= 0 || button >= static_cast<int>(PadButton::Count)) {
        if (button == 0) mask = 0; // clear everything
    } else if (down) {
        mask |= 1u << (button - 1);
    } else {
        mask &= ~(1u << (button - 1));
    }
    g_testMask.store(mask, std::memory_order_relaxed);
    return true;
}

void PadTick(HWND window) {
    if (PadTestMode()) {
        g_connected.store(true, std::memory_order_relaxed);
        g_mask.store(g_testMask.load(std::memory_order_relaxed), std::memory_order_relaxed);
        return;
    }

    const long long now = MsNow();

    // No pad yet: probe XInput at most once per second, and open the slower
    // DirectInput fallback only once every 10 seconds. Nothing else is read.
    // The DirectInput device scan is the one costly probe, so a slower cadence
    // keeps the hidden build idle CPU near zero while idle.
    if (g_source == PadSource::None) {
        if (now - g_lastProbeMs < 1000) return;
        g_lastProbeMs = now;
        EnsureXInput();
        bool any = false;
        const UINT xiMask = ReadXInput(any, true);
        if (any) {
            g_source = PadSource::XInput;
            g_mask.store(xiMask, std::memory_order_relaxed);
            g_connected.store(true, std::memory_order_relaxed);
            return;
        }
        if (now - g_lastDiProbeMs >= 10000) {
            g_lastDiProbeMs = now;
            RefreshDirectInput(window);
            const UINT diMask = ReadDirectInput();
            if (!g_diPads.empty()) {
                g_source = PadSource::DirectInput;
                g_mask.store(diMask, std::memory_order_relaxed);
                g_connected.store(true, std::memory_order_relaxed);
                return;
            }
        }
        g_mask.store(0, std::memory_order_relaxed);
        g_connected.store(false, std::memory_order_relaxed);
        return;
    }

    if (g_source == PadSource::XInput) {
        bool any = false;
        const UINT xiMask = ReadXInput(any, false);
        if (any) {
            g_mask.store(xiMask, std::memory_order_relaxed);
            g_connected.store(true, std::memory_order_relaxed);
        } else {
            g_source = PadSource::None;
            g_lastProbeMs = now; // wait one second before probing again
            g_mask.store(0, std::memory_order_relaxed);
            g_connected.store(false, std::memory_order_relaxed);
        }
        return;
    }

    // DirectInput fallback active: check once a second whether XInput has a
    // pad now, otherwise read the DirectInput devices.
    g_window = window;
    if (now - g_lastProbeMs >= 1000) {
        g_lastProbeMs = now;
        EnsureXInput();
        bool any = false;
        const UINT xiMask = ReadXInput(any, true);
        if (any) {
            ReleaseDiPads();
            g_source = PadSource::XInput;
            g_mask.store(xiMask, std::memory_order_relaxed);
            g_connected.store(true, std::memory_order_relaxed);
            return;
        }
    }
    const UINT diMask = ReadDirectInput();
    if (g_diPads.empty()) {
        g_source = PadSource::None;
        g_mask.store(0, std::memory_order_relaxed);
        g_connected.store(false, std::memory_order_relaxed);
        return;
    }
    g_mask.store(diMask, std::memory_order_relaxed);
    g_connected.store(true, std::memory_order_relaxed);
}

} // namespace pm
