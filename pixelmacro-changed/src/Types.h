#pragma once

#include "Controller.h"
#include "I18n.h"
#include "KeyUtils.h"

#include <windows.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace pm {

// Fixed macro cooldown required by the specification.
constexpr int kCooldownMs = 300;

// Defaults taken from the owner's saved settings (the app build/settings.ini).
constexpr int kDefaultTolerance = 0;        // Targets/Tolerance=0
constexpr int kDefaultMissThreshold = 2;    // Scan/MissThreshold=2
constexpr bool kDefaultMissThresholdOn = false; // Scan/UseMissThreshold=0
constexpr int kDefaultTriggerDelayMs = 0;   // Input/TriggerDelayMs=0
constexpr bool kDefaultPumpAfterKill = true;   // Input/ShiftAfterShot=1
constexpr bool kDefaultSingleShot = false;  // Input/SingleShot=0
constexpr int kMaxTriggerDelayMs = 500;

// New pumpgun setting: default delay 120 ms.
constexpr int kDefaultPumpDelayMs = 120;
constexpr int kMaxPumpDelayMs = 500;

// Delay from Shoot to Wall for the Autoshoot + Wall trigger (0..100 ms).
// 10 ms matches the old working combo timing.
constexpr int kDefaultWallDelayMs = 10;
constexpr int kMaxWallDelayMs = 100;

// Default in-game output keybinds (same as the old working build).
inline constexpr UINT kDefaultShootKey = VK_LBUTTON;   // Left Click
inline constexpr UINT kDefaultWallKey = VK_XBUTTON2;   // Mouse 5
inline constexpr UINT kDefaultPlaceKey = '0';          // Place building
inline constexpr UINT kDefaultPumpKey = VK_LSHIFT;     // Pumpgun
// Default trigger keys (old defaults: Left Shift click, Left Alt combo).
inline constexpr UINT kDefaultAutoShootKey = VK_LSHIFT;
inline constexpr UINT kDefaultAutoWallKey = VK_LMENU;

// Memorized builds (Experimental): Stair, Cone and Floor. The Wall bind is the
// existing Wall keybind. Defaults: Stair = Mouse 4, Cone = E, Floor = F.
inline constexpr UINT kDefaultStairKey = VK_XBUTTON1;
inline constexpr UINT kDefaultConeKey = 'E';
inline constexpr UINT kDefaultFloorKey = 'F';

// Saved settings format written by this build. Version 3 and older files hold
// the old keybind layout, so their keybinds are not applied on load.
constexpr int kSettingsVersion = 5;

// Key that continues the wall capture flow after a wall is detected.
inline constexpr UINT kCaptureContinueKey = VK_F2;

// Active scan box colour while a trigger key is held (green by default).
constexpr std::uint8_t kDefaultBoxActiveR = 40;
constexpr std::uint8_t kDefaultBoxActiveG = 255;
constexpr std::uint8_t kDefaultBoxActiveB = 90;

// Smallest resized menu / HUD size in logical pixels. The layout code scales
// these with the monitor DPI and clamps them to the monitor work area so a
// saved size can never make rows, buttons or the reset link clip. A stored
// size of 0 means the built-in default size.
constexpr int kMinPanelW = 420;
constexpr int kMinPanelH = 460;
constexpr int kMinHudW = 280;
constexpr int kMinHudH = 184;

// Tighter scan loop for lower latency (was a fixed 16 ms).
constexpr int kDefaultScanIntervalMs = 2; // 500 Hz
// UI sound volume in percent. All app sounds are quiet by default.
constexpr int kDefaultUiVolume = 14;
// Scan interval used by the setup monitor page: below 144 Hz -> 200 Hz scan
// (5 ms), 144 Hz and above (including 240 and 360 Hz) -> 500 Hz scan (2 ms).
constexpr int kScanMsLowRefresh = 5;
constexpr int kScanMsHighRefresh = 2;
inline int ScanMsForRefreshChoice(int refresh) { return refresh <= 0 ? kScanMsLowRefresh : kScanMsHighRefresh; }
constexpr int kMinScanIntervalMs = 1;
constexpr int kMaxScanIntervalMs = 16;
constexpr UINT kAcquireTimeoutMs = 1; // was 4 ms

// App loop frame interval in milliseconds (v1.8.9). The HUD and the wall scan
// are paced low so the CPU stays near zero; the menu stays smooth on input.
//   scanning: wall scan "Analyzing..." (about 60 fps)
//   smooth:   menu/Setup animation, pointer on the HUD/menu, input, window move
//   hudMode:  HUD waiting for input: 10 fps on a small window
//   menu:     10 fps just after input, then 4 fps (never a long blackout, so
//             a settings change or tab switch always shows at once)
inline int FrameIntervalMs(bool hudMode, bool scanning, bool smooth, bool warm) {
    if (scanning) return 16;
    if (smooth) return 16;
    if (hudMode) return 100;
    return warm ? 100 : 250;
}

// Appearance defaults: the main window and the HUD always have real rounded
// corners (8..24 px). The closed-menu tracker keeps its own setting.
constexpr int kMinWindowRounding = 8;      // px, smallest visible rounding
constexpr int kDefaultWindowRounding = 12; // px, rounded by default
constexpr int kMaxWindowRounding = 24;    // px
constexpr int kDefaultTrackerRounding = 0; // 0..100 %, 100 = circle

// Hotkey defaults.
inline constexpr UINT kDefaultHkArm = VK_F5;
inline constexpr UINT kDefaultHkMenu = VK_F6;
inline constexpr UINT kDefaultHkBox = VK_F7;
inline constexpr UINT kDefaultHkPick1 = VK_F8;
inline constexpr UINT kDefaultHkPick2 = VK_F9;
inline constexpr UINT kDefaultHkHide = VK_F3;
inline constexpr UINT kDefaultHkInvis = VK_F4;
inline constexpr UINT kDefaultHkHudLock = VK_F10;
inline constexpr UINT kDefaultHkAutoPick = VK_F1; // F1: F11 is fullscreen in game

// Setup step fade (seconds). Short on purpose so input is never blocked.
constexpr float kSetupStepSeconds = 0.15f;

// One user-selected target colour. Values are raw sRGB bytes exactly as DXGI
// delivers them (B8G8R8A8), so no colour-space conversion is applied.
struct TargetColor {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    bool set = false;
};

constexpr int kBindProfileSlots = 18;
constexpr int kBindProfileCount = 3;
enum BindProfileSlot : std::size_t {
    kBindShoot, kBindWall, kBindPlace, kBindPump, kBindStair, kBindCone, kBindFloor,
    kBindAutoShoot, kBindAutoWall, kBindAutoPick, kBindArm, kBindMenu, kBindBox,
    kBindPick1, kBindPick2, kBindHide, kBindInvis, kBindHudLock
};

struct BindProfile {
    std::array<UINT, kBindProfileSlots> values{};
};

struct AppConfig {
    // Colour 1 = "Wall healthbar at full hp" (green pixel), colour 2 =
    // "Wall healthbar at half hp" (orange pixel). Both start unset.
    TargetColor target[2];
    int tolerance = kDefaultTolerance;
    int missThreshold = kDefaultMissThreshold;
    bool missThresholdEnabled = kDefaultMissThresholdOn;
    int triggerDelayMs = kDefaultTriggerDelayMs;
    // "Pull out pumpgun after every kill" (was Tap Shift after each shot).
    bool pumpAfterKill = kDefaultPumpAfterKill;
    int pumpDelayMs = kDefaultPumpDelayMs;
    // Experimental builds: delay (0..200 ms) before pressing the pump key
    // again after the building bind.
    int pumpBuildDelayMs = 0;
    bool singleShot = kDefaultSingleShot;
    // Detection trigger mode: 0 = Hold (scan while the trigger key is held),
    // 1 = Toggle (press once to scan and shoot, press again to stop).
    int fireMode = 0;

    // In-game output keybinds the macro sends (all rebindable).
    UINT shootKey = kDefaultShootKey;   // Shoot (Left Click)
    UINT wallKey = kDefaultWallKey;     // Wall (Mouse 5)
    UINT placeKey = kDefaultPlaceKey;   // Place building (0)
    UINT pumpKey = kDefaultPumpKey;     // Pumpgun (Left Shift)

    // Memorized builds (Experimental tab). While the Autoshoot + Wall trigger
    // is held, pressing Wall, Stair, Cone or Floor switches the build key used
    // for the next placements. Default stays Wall.
    UINT stairKey = kDefaultStairKey; // Stair (Mouse 4)
    UINT coneKey = kDefaultConeKey;   // Cone (E)
    UINT floorKey = kDefaultFloorKey; // Floor (F)
    bool experimentalBuilds = false;  // Enable toggle in the Experimental tab

    // Top trigger keys. Both use the old pixel scan: when the wall colours
    // disappear, fire the output sequence below.
    UINT autoShootKey = kDefaultAutoShootKey; // Autoshoot key (Click trigger)
    UINT autoWallKey = kDefaultAutoWallKey;   // Autoshoot + Wall key (Combo trigger)
    int wallDelayMs = kDefaultWallDelayMs;    // Shoot -> Wall delay, 0..100 ms

    // Big default scan box: X=392 Y=143 W=1136 H=795 on 1920x1080 (the owner's box).
    RECT box{392, 143, 1528, 938};
    bool drawBox = false;
    bool configured = false;
    int panelX = 16;
    int panelY = 16;

    Lang language = Lang::EN;
    // Controller naming preset: 0 = PS5 (DualSense names), 1 = Xbox names.
    int padLayout = 0;
    // The active bind set is 0 = KBM, 1 = PS5, 2 = Xbox. Profiles keep all
    // bind slots independent while the active set remains in the legacy fields.
    int activeBindProfile = 0;
    std::array<BindProfile, kBindProfileCount> bindProfiles{};
    bool bindProfilesReady = false;
    // Setup first question: 0 = keyboard and mouse, 1 = controller.
    int setupDevice = 0;
    // Setup monitor / refresh answers: monitor 0 = 1080p, 1 = 1440p, 2 = 4K;
    // refresh 0 = below 144 Hz, 1 = 144-150 Hz, 2 = 240 Hz, 3 = 360 Hz.
    int setupMonitor = 0;
    int setupRefresh = 0;
    bool setupDone = false; // setup wizard done
    // Setup wizard window position. -1 means the default centred position.
    int setupX = -1;
    int setupY = -1;

    // Wall Color Analyzer (F1) window position and its box on screen.
    // -1 position means centred; an empty box means the default centred box.
    int analyzerX = -1;
    int analyzerY = -1;
    RECT analyzerBox{0, 0, 0, 0};

    // Remappable hotkeys (keyboard keys only).
    UINT hkArm = kDefaultHkArm;
    UINT hkMenu = kDefaultHkMenu;
    UINT hkBox = kDefaultHkBox;
    UINT hkPick1 = kDefaultHkPick1;
    UINT hkPick2 = kDefaultHkPick2;
    UINT hkHide = kDefaultHkHide;
    UINT hkInvis = kDefaultHkInvis;
    UINT hkHudLock = kDefaultHkHudLock; // Lock / unlock the HUD position
    // Auto Pick trigger key. Keyboard key or controller button.
    UINT hkAutoPick = kDefaultHkAutoPick; // F1: scan key of the wall capture flow

    // Scan box style.
    std::uint8_t boxR = 255;
    std::uint8_t boxG = 40;
    std::uint8_t boxB = 40;
    // Second scan box colour while a trigger key is held (green by default).
    bool boxActiveColor = true;
    std::uint8_t boxActiveR = kDefaultBoxActiveR;
    std::uint8_t boxActiveG = kDefaultBoxActiveG;
    std::uint8_t boxActiveB = kDefaultBoxActiveB;
    int boxThickness = 2;
    int boxRoundness = 0; // 0 = sharp corners, 100 = full circle
    int windowRounding = kDefaultWindowRounding;   // main window corner radius in px
    int trackerRounding = kDefaultTrackerRounding; // closed-menu tracker (0..100 %)
    int uiVolume = kDefaultUiVolume;               // UI sound volume in percent (0..100)
    bool hoverSound = true;                        // play the soft hover sound

    int scanIntervalMs = kDefaultScanIntervalMs;

    // HUD (F6 small window) position and click-through lock. -1 means the
    // default position (next to the menu); a dragged HUD stores its own
    // position so the next launch / F6 returns it to the same place.
    int hudX = -1;
    int hudY = -1;
    bool hudLocked = false;
    // User-resized window sizes in pixels; 0 means the built-in default.
    int panelW = 0;
    int panelH = 0;
    int hudW = 0;
    int hudH = 0;

    // Window section options: hide to the system tray and hide from the
    // taskbar (the window stays usable). On first launch the app shows in
    // the taskbar; the choice is saved and kept after restart and update.
    bool hideToTray = false;
    bool hideFromTaskbar = false;
    // New user visibility choice: 0 = fully hidden, 1 = taskbar (default),
    // 2 = system tray only. Saved and restored with the other window options.
    int visibilityMode = 1;

    // Collapsible section state.
    bool secColours = true;
    bool secDetection = true;
    bool secScanBox = false;
    bool secAdvanced = false;
    bool secHotkeys = false;
    bool secKeybinds = false;
    bool secExperimental = false;
    bool secWindow = false;
    bool secAppearance = false;
    bool secUpdates = false;
    bool secContent = false;
    // Updates: 0 = same folder as this app, 1 = Downloads folder.
    int updateChoice = 0;
    // Content tab: also install the hidden version with an update.
    bool installHidden = false;
};

inline std::array<UINT, kBindProfileSlots> CurrentBindValues(const AppConfig& c) {
    return {c.shootKey, c.wallKey, c.placeKey, c.pumpKey, c.stairKey, c.coneKey, c.floorKey,
            c.autoShootKey, c.autoWallKey, c.hkAutoPick, c.hkArm, c.hkMenu, c.hkBox, c.hkPick1,
            c.hkPick2, c.hkHide, c.hkInvis, c.hkHudLock};
}

inline void ApplyBindValues(AppConfig& c, const std::array<UINT, kBindProfileSlots>& v) {
    c.shootKey = v[kBindShoot]; c.wallKey = v[kBindWall]; c.placeKey = v[kBindPlace];
    c.pumpKey = v[kBindPump]; c.stairKey = v[kBindStair]; c.coneKey = v[kBindCone];
    c.floorKey = v[kBindFloor]; c.autoShootKey = v[kBindAutoShoot]; c.autoWallKey = v[kBindAutoWall];
    c.hkAutoPick = v[kBindAutoPick]; c.hkArm = v[kBindArm]; c.hkMenu = v[kBindMenu];
    c.hkBox = v[kBindBox]; c.hkPick1 = v[kBindPick1]; c.hkPick2 = v[kBindPick2];
    c.hkHide = v[kBindHide]; c.hkInvis = v[kBindInvis]; c.hkHudLock = v[kBindHudLock];
}

inline std::array<UINT, kBindProfileSlots> DefaultBindValues(int profile) {
    std::array<UINT, kBindProfileSlots> v = {
        kDefaultShootKey, kDefaultWallKey, kDefaultPlaceKey, kDefaultPumpKey, kDefaultStairKey,
        kDefaultConeKey, kDefaultFloorKey, kDefaultAutoShootKey, kDefaultAutoWallKey, kDefaultHkAutoPick,
        kDefaultHkArm, kDefaultHkMenu, kDefaultHkBox, kDefaultHkPick1, kDefaultHkPick2,
        kDefaultHkHide, kDefaultHkInvis, kDefaultHkHudLock};
    if (profile == 1) {
        v[kBindShoot] = PadBind(PadButton::R1);
        v[kBindWall] = PadBind(PadButton::RT);
        v[kBindPlace] = PadBind(PadButton::Triangle);
        v[kBindPump] = PadBind(PadButton::Square);
        v[kBindAutoPick] = PadBind(PadButton::L1);
    } else if (profile == 2) {
        v[kBindShoot] = PadBind(PadButton::RT);
        v[kBindWall] = PadBind(PadButton::R1);
        v[kBindPlace] = PadBind(PadButton::Triangle);
        v[kBindPump] = PadBind(PadButton::Square);
        v[kBindAutoPick] = PadBind(PadButton::L1);
    }
    return v;
}

inline void EnsureBindProfiles(AppConfig& c) {
    if (c.bindProfilesReady) return;
    c.activeBindProfile = std::clamp(c.activeBindProfile, 0, kBindProfileCount - 1);
    for (int i = 0; i < kBindProfileCount; ++i) c.bindProfiles[i].values = DefaultBindValues(i);
    c.bindProfiles[c.activeBindProfile].values = CurrentBindValues(c);
    c.bindProfilesReady = true;
}

inline void CaptureBindProfile(AppConfig& c) {
    EnsureBindProfiles(c);
    c.bindProfiles[c.activeBindProfile].values = CurrentBindValues(c);
}

inline void SwitchBindProfile(AppConfig& c, int profile) {
    EnsureBindProfiles(c);
    CaptureBindProfile(c);
    c.activeBindProfile = std::clamp(profile, 0, kBindProfileCount - 1);
    ApplyBindValues(c, c.bindProfiles[c.activeBindProfile].values);
    c.padLayout = c.activeBindProfile == 2 ? 1 : 0;
    PadSetLayout(c.padLayout);
}

enum class TriggerOutcome : int {
    None = 0,
    FiredCombo,
    FiredClick,
    NoModifier,
    Cooldown,
    ForegroundBlocked,
    SendFailed,
};

struct HotkeyStatus {
    bool arm = false;
    bool menu = false;
    bool box = false;
    bool pick1 = false;
    bool pick2 = false;
    bool hide = false;
    bool invis = false;
    bool hudLock = false;
    bool autoPick = false;
    std::string error;
};

struct EngineStatus {
    bool scanning = false;
    bool armed = false;
    bool autoDisarmed = false;
    bool captureOk = false;
    bool waitingForTrigger = false;
    float scanHz = 0.0f;
    double secondsSinceLastTrigger = -1.0;
    TriggerOutcome lastTriggerKind = TriggerOutcome::None;
    double secondsSinceLastEvent = -1.0;
    TriggerOutcome lastOutcome = TriggerOutcome::None;
    std::string captureError;
    std::string inputError;
};

// Game output slots (Shoot, Wall, Pumpgun, Place building) are key presses
// sent to the game. Windows cannot press a controller button without a
// virtual gamepad driver, so a controller button in an output slot keeps the
// slot's default keyboard/mouse key as the sent output.
inline UINT OutputBindKey(UINT bind, UINT defaultKey) {
    if (IsPadBind(bind)) return defaultKey;
    return bind != 0 ? bind : defaultKey;
}

// Memorized builds: the four build slots that can be picked while the
// Autoshoot + Wall trigger is held.
enum class BuildSlot : int { Wall = 0, Stair = 1, Cone = 2, Floor = 3, Count = 4 };

inline UINT BuildBind(const AppConfig& c, BuildSlot slot) {
    switch (slot) {
    case BuildSlot::Stair: return c.stairKey;
    case BuildSlot::Cone: return c.coneKey;
    case BuildSlot::Floor: return c.floorKey;
    default: return c.wallKey;
    }
}

inline UINT BuildDefaultKey(BuildSlot slot) {
    switch (slot) {
    case BuildSlot::Stair: return kDefaultStairKey;
    case BuildSlot::Cone: return kDefaultConeKey;
    case BuildSlot::Floor: return kDefaultFloorKey;
    default: return kDefaultWallKey;
    }
}

// The key the macro sends for a build slot. A controller button in a build
// slot keeps the slot's default keyboard/mouse key (Windows cannot press pad
// buttons without a virtual gamepad driver).
inline UINT BuildOutputKey(const AppConfig& c, BuildSlot slot) {
    return OutputBindKey(BuildBind(c, slot), BuildDefaultKey(slot));
}

// Which slot a freshly pressed key matches, or BuildSlot::Count when the key
// is not a build bind. Wall wins when two slots share a key.
inline BuildSlot BuildSlotForKey(const AppConfig& c, UINT key) {
    if (key == 0) return BuildSlot::Count;
    const BuildSlot order[4] = {BuildSlot::Wall, BuildSlot::Stair, BuildSlot::Cone, BuildSlot::Floor};
    for (const BuildSlot slot : order) {
        if (BuildBind(c, slot) == key) return slot;
    }
    return BuildSlot::Count;
}

inline int BoxWidth(const RECT& r) { return r.right - r.left; }
inline int BoxHeight(const RECT& r) { return r.bottom - r.top; }

// The tracker uses its own rounding while the menu is closed (hidden with F3
// or the F6 small window). With the menu open the scan box keeps the Scan box
// section setting.
inline int TrackerRoundnessFor(bool menuClosed, int boxRoundness, int trackerRounding) {
    return std::clamp(menuClosed ? trackerRounding : boxRoundness, 0, 100);
}

// Corner radius helper shared by the overlay renderer and the self test.
// Returns the corner radius in pixels and sets `circle` when roundness is 100.
inline int CornerRadiusPx(int width, int height, int roundness, bool& circle) {
    const int half = std::max(0, std::min(width, height) / 2);
    roundness = std::clamp(roundness, 0, 100);
    circle = roundness >= 100;
    if (circle) return half;
    return static_cast<int>(half * (static_cast<double>(roundness) / 100.0) + 0.5);
}

// Moves an animation value toward `target` at `durationSec` per full 0..1
// sweep. Never overshoots. A zero duration jumps straight to the target.
inline float AnimApproach(float value, float target, float dt, float durationSec) {
    if (durationSec <= 0.0f) return target;
    if (dt < 0.0f) dt = 0.0f;
    const float step = dt / durationSec;
    if (value < target) return std::min(target, value + step);
    return std::max(target, value - step);
}

// Fade helper for the setup step fade: 0 = invisible, 1 = solid.
inline float AnimAlpha(float anim) { return std::clamp(anim, 0.0f, 1.0f); }

// Scan rate slider: index 0 = slowest (16 ms), index 15 = fastest (1 ms).
inline int ScanMsForIndex(int index) {
    return std::clamp(kMaxScanIntervalMs - index, kMinScanIntervalMs, kMaxScanIntervalMs);
}
inline int ScanIndexForMs(int ms) {
    return std::clamp(kMaxScanIntervalMs - std::clamp(ms, kMinScanIntervalMs, kMaxScanIntervalMs), 0,
                      kMaxScanIntervalMs - kMinScanIntervalMs);
}
inline int ScanHzForMs(int ms) {
    const int m = std::clamp(ms, kMinScanIntervalMs, kMaxScanIntervalMs);
    return (1000 + m / 2) / m;
}

// Default Auto Pick (Wall Color Analyzer) box: medium size, spawned at the
// top right corner of the virtual screen, 24 px in from the top and right
// edges. The box stays draggable and resizable after it appears.
inline RECT DefaultAnalyzerBox(int vx, int vy, int vw, int vh) {
    int aw = std::clamp(vw * 56 / 100, 360, 960);
    int ah = std::clamp(vh * 46 / 100, 260, 700);
    aw = std::min(aw, std::max(1, vw));
    ah = std::min(ah, std::max(1, vh));
    const int margin = 24;
    int x = vx + vw - aw - margin;
    if (x < vx) x = vx;
    int y = vy + margin;
    if (y + ah > vy + vh) y = std::max(vy, vy + vh - ah);
    return RECT{x, y, x + aw, y + ah};
}

// Monitor that holds the centre of a reference box (the red Setup / Rescan
// box, which the user drags onto the game). Falls back to the primary monitor
// when the reference box is empty or on no monitor.
inline void MonitorBoundsForRect(const RECT& reference, RECT& bounds, RECT* work) {
    const POINT centre{static_cast<LONG>((reference.left + reference.right) / 2),
                       static_cast<LONG>((reference.top + reference.bottom) / 2)};
    RECT mon{0, 0, std::max(1, static_cast<int>(GetSystemMetrics(SM_CXSCREEN))),
             std::max(1, static_cast<int>(GetSystemMetrics(SM_CYSCREEN)))};
    RECT wr = mon;
    if (HMONITOR hm = MonitorFromPoint(centre, MONITOR_DEFAULTTONEAREST)) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hm, &mi)) {
            mon = mi.rcMonitor;
            wr = mi.rcWork;
        }
    }
    bounds = mon;
    if (work) *work = wr;
}

// Default scan box for the monitor picked in Setup: 1080p = 980 x 821,
// 1440p = 4/3 of that, 4K = 2x, centred on the monitor that holds the red
// Setup box (the screen where the game runs).
// v1.8.13: before, the box was centred on the whole virtual desktop (between
// two monitors) and then always on the primary monitor (the wrong screen
// when the game runs on another monitor). The box is also kept inside that
// monitor so the outline is always on screen.
inline RECT DefaultScanBoxForMonitor(int monitorRes, const RECT& reference) {
    const double f = monitorRes == 2 ? 2.0 : (monitorRes == 1 ? 4.0 / 3.0 : 1.0);
    RECT mon{};
    MonitorBoundsForRect(reference, mon, nullptr);
    const int mw = std::max(1, static_cast<int>(mon.right - mon.left));
    const int mh = std::max(1, static_cast<int>(mon.bottom - mon.top));
    const int maxW = std::max(64, mw - 24); // keep the outline inside the screen
    const int maxH = std::max(64, mh - 24);
    const int w = std::min(maxW, std::max(64, static_cast<int>((980.0 * f + 0.5))));
    const int h = std::min(maxH, std::max(64, static_cast<int>((821.0 * f + 0.5))));
    const int x = mon.left + (mw - w) / 2;
    const int y = mon.top + (mh - h) / 2;
    return RECT{x, y, x + w, y + h};
}

// Old default box (v1.7.5 and older): same size, centred on the screen.
inline RECT LegacyAnalyzerBox(int vx, int vy, int vw, int vh) {
    int aw = std::clamp(vw * 40 / 100, 240, 520);
    int ah = std::clamp(vh * 35 / 100, 180, 360);
    aw = std::min(aw, std::max(1, vw));
    ah = std::min(ah, std::max(1, vh));
    return RECT{vx + (vw - aw) / 2, vy + (vh - ah) / 2, vx + (vw - aw) / 2 + aw, vy + (vh - ah) / 2 + ah};
}

// The Setup wizard opens by itself on a fresh install and each time a key is
// entered on the key screen, and never closes until the user finishes or
// skips it.
inline bool SetupAutoOpens(const AppConfig& c) { return !c.setupDone; }

// Applies the Setup visibility choice (0 = fully hidden, 1 = taskbar,
// 2 = system tray) to the window options. Mode 1 leaves the saved window
// switches as they are, so the old two switches keep their own behaviour.
// Applies the Setup visibility choice (0 = none, 1 = taskbar, 2 = system
// tray) to the window options. None and System tray both remove the taskbar
// button; System tray keeps the tray icon and never hides or closes the menu.
// Taskbar puts the button back. The legacy "hide to tray" window switch is
// cleared by the visibility choice.
inline void ApplyVisibilityMode(AppConfig& c) {
    if (c.visibilityMode == 0) { c.hideFromTaskbar = true; c.hideToTray = false; }
    else if (c.visibilityMode == 2) { c.hideFromTaskbar = true; c.hideToTray = false; }
    else { c.hideFromTaskbar = false; c.hideToTray = false; }
}

inline void ClampConfig(AppConfig& c) {
    c.tolerance = std::clamp(c.tolerance, 0, 255);
    c.missThreshold = std::clamp(c.missThreshold, 1, 10);
    c.triggerDelayMs = std::clamp(c.triggerDelayMs, 0, kMaxTriggerDelayMs);
    c.pumpDelayMs = std::clamp(c.pumpDelayMs, 0, kMaxPumpDelayMs);
    c.pumpBuildDelayMs = std::clamp(c.pumpBuildDelayMs, 0, 200);
    c.visibilityMode = std::clamp(c.visibilityMode, 0, 2);
    c.wallDelayMs = std::clamp(c.wallDelayMs, 0, kMaxWallDelayMs);
    c.scanIntervalMs = std::clamp(c.scanIntervalMs, kMinScanIntervalMs, kMaxScanIntervalMs);
    c.boxThickness = std::clamp(c.boxThickness, 1, 16);
    c.boxRoundness = std::clamp(c.boxRoundness, 0, 100);
    c.windowRounding = std::clamp(c.windowRounding, kMinWindowRounding, kMaxWindowRounding);
    c.uiVolume = std::clamp(c.uiVolume, 0, 100);
    c.trackerRounding = std::clamp(c.trackerRounding, 0, 100);
    c.fireMode = std::clamp(c.fireMode, 0, 1);
    c.setupMonitor = std::clamp(c.setupMonitor, 0, 2);
    c.setupRefresh = std::clamp(c.setupRefresh, 0, 3);
    c.language = static_cast<Lang>(std::clamp(static_cast<int>(c.language), 0, 6));

    // Trigger keybinds: any recordable keyboard/mouse key or controller
    // button. Empty or invalid values fall back to the old working defaults
    // so nothing is left blank.
    if (!IsBindBindable(c.shootKey)) c.shootKey = kDefaultShootKey;
    if (!IsBindBindable(c.wallKey)) c.wallKey = kDefaultWallKey;
    if (!IsBindBindable(c.placeKey)) c.placeKey = kDefaultPlaceKey;
    if (!IsBindBindable(c.pumpKey)) c.pumpKey = kDefaultPumpKey;
    if (!IsBindBindable(c.autoShootKey)) c.autoShootKey = kDefaultAutoShootKey;
    if (!IsBindBindable(c.autoWallKey)) c.autoWallKey = kDefaultAutoWallKey;
    if (!IsBindBindable(c.stairKey)) c.stairKey = kDefaultStairKey;
    if (!IsBindBindable(c.coneKey)) c.coneKey = kDefaultConeKey;
    if (!IsBindBindable(c.floorKey)) c.floorKey = kDefaultFloorKey;

    // Auto Pick trigger: keyboard key or controller button (no mouse button).
    if (!IsBindBindable(c.hkAutoPick) ||
        (!IsPadBind(c.hkAutoPick) && !IsHotkeyKey(c.hkAutoPick))) {
        c.hkAutoPick = kDefaultHkAutoPick;
    }
    // Every other hotkey also takes a keyboard key, a mouse button or a
    // controller button. Pad and mouse hotkeys are polled by the app.
    if (!IsBindBindable(c.hkArm)) c.hkArm = kDefaultHkArm;
    if (!IsBindBindable(c.hkMenu)) c.hkMenu = kDefaultHkMenu;
    if (!IsBindBindable(c.hkBox)) c.hkBox = kDefaultHkBox;
    if (!IsBindBindable(c.hkPick1)) c.hkPick1 = kDefaultHkPick1;
    if (!IsBindBindable(c.hkPick2)) c.hkPick2 = kDefaultHkPick2;
    if (!IsBindBindable(c.hkHide)) c.hkHide = kDefaultHkHide;
    if (!IsBindBindable(c.hkInvis)) c.hkInvis = kDefaultHkInvis;
    if (!IsBindBindable(c.hkHudLock)) c.hkHudLock = kDefaultHkHudLock;
    c.padLayout = std::clamp(c.padLayout, 0, 1);
    c.setupDevice = std::clamp(c.setupDevice, 0, 1);

    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    const int vh = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));

    int w = std::clamp(BoxWidth(c.box), 1, vw);
    int h = std::clamp(BoxHeight(c.box), 1, vh);
    int x = std::clamp(static_cast<int>(c.box.left), vx, vx + vw - w);
    int y = std::clamp(static_cast<int>(c.box.top), vy, vy + vh - h);
    c.box = RECT{x, y, x + w, y + h};

    c.panelX = std::clamp(c.panelX, vx, vx + vw - 64);
    c.panelY = std::clamp(c.panelY, vy, vy + vh - 64);
    // -1 is the unset HUD sentinel. A saved HUD can have negative coordinates
    // on a monitor left of the primary, so only -1 means unset.
    if (c.hudX != -1) c.hudX = std::clamp(c.hudX, vx, vx + vw - 64);
    if (c.hudY != -1) c.hudY = std::clamp(c.hudY, vy, vy + vh - 64);
    if (c.setupX != -1) c.setupX = std::clamp(c.setupX, vx, vx + vw - 64);
    if (c.setupY != -1) c.setupY = std::clamp(c.setupY, vy, vy + vh - 64);
    if (c.analyzerX != -1) c.analyzerX = std::clamp(c.analyzerX, vx, vx + vw - 64);
    if (c.analyzerY != -1) c.analyzerY = std::clamp(c.analyzerY, vy, vy + vh - 64);
    {
        // Analyzer box: min 48 px, default is a medium-size box at the top
        // right of the screen. A box that was never moved from the old
        // centred default also moves to the new top-right default once; a
        // box the user dragged somewhere else keeps its place.
        int aw = BoxWidth(c.analyzerBox);
        int ah = BoxHeight(c.analyzerBox);
        const RECT legacyDefault = LegacyAnalyzerBox(vx, vy, vw, vh);
        if (aw <= 0 || ah <= 0) {
            c.analyzerBox = DefaultAnalyzerBox(vx, vy, vw, vh);
        } else if (c.analyzerBox.left == legacyDefault.left && c.analyzerBox.top == legacyDefault.top &&
                   c.analyzerBox.right == legacyDefault.right && c.analyzerBox.bottom == legacyDefault.bottom) {
            c.analyzerBox = DefaultAnalyzerBox(vx, vy, vw, vh);
        } else {
            aw = std::clamp(aw, 48, vw);
            ah = std::clamp(ah, 48, vh);
            const int ax = std::clamp(static_cast<int>(c.analyzerBox.left), vx, vx + vw - aw);
            const int ay = std::clamp(static_cast<int>(c.analyzerBox.top), vy, vy + vh - ah);
            c.analyzerBox = RECT{ax, ay, ax + aw, ay + ah};
        }
    }
    if (c.panelW > 0) c.panelW = std::clamp(c.panelW, kMinPanelW, std::max(kMinPanelW, vw));
    else c.panelW = 0;
    if (c.panelH > 0) c.panelH = std::clamp(c.panelH, kMinPanelH, std::max(kMinPanelH, vh));
    else c.panelH = 0;
    if (c.hudW > 0) c.hudW = std::clamp(c.hudW, kMinHudW, std::max(kMinHudW, vw));
    else c.hudW = 0;
    if (c.hudH > 0) c.hudH = std::clamp(c.hudH, kMinHudH, std::max(kMinHudH, vh));
    else c.hudH = 0;
}

// HUD lock styles: locked = click-through (mouse input passes to the game
// under the HUD); unlocked = a normal draggable window.
inline LONG_PTR HudClickThroughStyle(LONG_PTR exStyle, bool locked) {
    // WS_EX_LAYERED is needed together with WS_EX_TRANSPARENT so Windows
    // passes mouse input to the window of another process under the HUD.
    if (locked) return exStyle | static_cast<LONG_PTR>(WS_EX_TRANSPARENT | WS_EX_LAYERED);
    return exStyle & ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT | WS_EX_LAYERED);
}

// Hit-test result for the HUD: locked passes the hit to the window below.
inline LRESULT HudHitTestResult(bool locked) { return locked ? HTTRANSPARENT : HTCLIENT; }

inline bool SameSettings(const AppConfig& a, const AppConfig& b) {
    return a.tolerance == b.tolerance && a.missThreshold == b.missThreshold &&
           a.missThresholdEnabled == b.missThresholdEnabled &&
           a.triggerDelayMs == b.triggerDelayMs &&
           a.pumpAfterKill == b.pumpAfterKill && a.pumpDelayMs == b.pumpDelayMs &&
           a.pumpBuildDelayMs == b.pumpBuildDelayMs &&
           a.singleShot == b.singleShot && a.fireMode == b.fireMode && a.wallDelayMs == b.wallDelayMs &&
           a.shootKey == b.shootKey && a.wallKey == b.wallKey && a.placeKey == b.placeKey &&
           a.pumpKey == b.pumpKey && a.autoShootKey == b.autoShootKey && a.autoWallKey == b.autoWallKey &&
           a.stairKey == b.stairKey && a.coneKey == b.coneKey && a.floorKey == b.floorKey &&
           a.experimentalBuilds == b.experimentalBuilds &&
           a.box.left == b.box.left && a.box.top == b.box.top &&
           a.box.right == b.box.right && a.box.bottom == b.box.bottom &&
           a.drawBox == b.drawBox && a.configured == b.configured &&
           a.panelX == b.panelX && a.panelY == b.panelY &&
           a.language == b.language && a.padLayout == b.padLayout &&
           a.activeBindProfile == b.activeBindProfile &&
           a.setupDevice == b.setupDevice && a.setupDone == b.setupDone &&
           a.setupMonitor == b.setupMonitor && a.setupRefresh == b.setupRefresh &&
           a.setupX == b.setupX && a.setupY == b.setupY &&
           a.analyzerX == b.analyzerX && a.analyzerY == b.analyzerY &&
           a.analyzerBox.left == b.analyzerBox.left && a.analyzerBox.top == b.analyzerBox.top &&
           a.analyzerBox.right == b.analyzerBox.right && a.analyzerBox.bottom == b.analyzerBox.bottom &&
           a.hkArm == b.hkArm && a.hkMenu == b.hkMenu && a.hkBox == b.hkBox &&
           a.hkPick1 == b.hkPick1 && a.hkPick2 == b.hkPick2 && a.hkHide == b.hkHide &&
           a.hkInvis == b.hkInvis && a.hkHudLock == b.hkHudLock && a.hkAutoPick == b.hkAutoPick &&
           a.boxR == b.boxR && a.boxG == b.boxG && a.boxB == b.boxB &&
           a.boxActiveColor == b.boxActiveColor &&
           a.boxActiveR == b.boxActiveR && a.boxActiveG == b.boxActiveG && a.boxActiveB == b.boxActiveB &&
           a.boxThickness == b.boxThickness && a.boxRoundness == b.boxRoundness &&
           a.windowRounding == b.windowRounding && a.trackerRounding == b.trackerRounding &&
           a.uiVolume == b.uiVolume && a.hoverSound == b.hoverSound &&
           a.scanIntervalMs == b.scanIntervalMs &&
           a.hudX == b.hudX && a.hudY == b.hudY && a.hudLocked == b.hudLocked &&
           a.panelW == b.panelW && a.panelH == b.panelH && a.hudW == b.hudW && a.hudH == b.hudH &&
           a.hideToTray == b.hideToTray && a.hideFromTaskbar == b.hideFromTaskbar &&
           a.visibilityMode == b.visibilityMode &&
           a.secColours == b.secColours && a.secDetection == b.secDetection &&
           a.secScanBox == b.secScanBox && a.secAdvanced == b.secAdvanced &&
           a.secHotkeys == b.secHotkeys && a.secKeybinds == b.secKeybinds &&
           a.secExperimental == b.secExperimental &&
           a.secWindow == b.secWindow && a.secAppearance == b.secAppearance &&
           a.secUpdates == b.secUpdates && a.secContent == b.secContent &&
           a.updateChoice == b.updateChoice && a.installHidden == b.installHidden &&
           a.target[0].r == b.target[0].r && a.target[0].g == b.target[0].g &&
           a.target[0].b == b.target[0].b && a.target[0].set == b.target[0].set &&
           a.target[1].r == b.target[1].r && a.target[1].g == b.target[1].g &&
           a.target[1].b == b.target[1].b && a.target[1].set == b.target[1].set;
}

} // namespace pm
