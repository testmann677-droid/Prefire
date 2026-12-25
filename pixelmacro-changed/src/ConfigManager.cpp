#include "ConfigManager.h"

#include "AppIdentity.h"

#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <iterator>

namespace pm {
namespace fs = std::filesystem;

namespace {

std::string Narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), size, nullptr, nullptr);
    return out;
}

std::wstring ExeDirectory() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD copied = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (copied == 0) return L".";
        if (copied < buffer.size()) {
            buffer.resize(copied);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    return fs::path(buffer).parent_path().wstring();
}

bool ParseColor(const std::wstring& text, TargetColor& out) {
    if (text.size() != 6) return false;
    for (wchar_t c : text) {
        const bool hex = (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
        if (!hex) return false;
    }
    const unsigned long value = std::wcstoul(text.c_str(), nullptr, 16);
    out.r = static_cast<std::uint8_t>((value >> 16) & 0xFF);
    out.g = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    out.b = static_cast<std::uint8_t>(value & 0xFF);
    out.set = true;
    return true;
}

void FormatColor(const TargetColor& color, wchar_t* buffer, size_t count) {
    std::swprintf(buffer, count, L"%02X%02X%02X", color.r, color.g, color.b);
}

int ReadInt(const wchar_t* section, const wchar_t* key, int fallback, const std::wstring& path) {
    return static_cast<int>(GetPrivateProfileIntW(section, key, fallback, path.c_str()));
}

std::wstring ReadString(const wchar_t* section, const wchar_t* key, const std::wstring& path) {
    wchar_t buffer[64]{};
    GetPrivateProfileStringW(section, key, L"", buffer, static_cast<DWORD>(std::size(buffer)), path.c_str());
    return buffer;
}

bool FileExists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

UINT ReadTrigger(const wchar_t* section, const wchar_t* key, UINT fallback, const std::wstring& path) {
    const int value = ReadInt(section, key, static_cast<int>(fallback), path);
    if (value <= 0) return 0;
    const UINT bind = static_cast<UINT>(value);
    // Keyboard/mouse keys (1..255) or controller buttons (0x1001..0x1010).
    return IsBindBindable(bind) ? bind : 0;
}

UINT ReadAutoPickBind(const wchar_t* section, const wchar_t* key, UINT fallback, const std::wstring& path) {
    const int value = ReadInt(section, key, static_cast<int>(fallback), path);
    if (value <= 0) return fallback;
    const UINT bind = static_cast<UINT>(value);
    if (IsPadBind(bind) || IsHotkeyKey(bind)) return bind;
    return fallback;
}

UINT ReadHotkey(const wchar_t* section, const wchar_t* key, UINT fallback, const std::wstring& path) {
    // A hotkey slot takes a keyboard key, a mouse button or a controller button.
    const int value = ReadInt(section, key, static_cast<int>(fallback), path);
    if (value <= 0) return fallback;
    const UINT bind = static_cast<UINT>(value);
    return IsBindBindable(bind) ? bind : fallback;
}

} // namespace

ConfigManager::ConfigManager() { ResolvePath(); }

void ConfigManager::ResolvePath() {
    const std::wstring exeDir = ExeDirectory();
    const fs::path primary = fs::path(exeDir) / L"settings.ini";

    const fs::path probe = fs::path(exeDir) / L"settings.ini.write-probe";
    HANDLE handle = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
        dir_ = exeDir;
        path_ = primary.wstring();
        return;
    }

    wchar_t localAppData[MAX_PATH]{};
    const DWORD length =
        GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, static_cast<DWORD>(std::size(localAppData)));
    if (length > 0 && length < std::size(localAppData)) {
        const fs::path fallbackDir = fs::path(localAppData) / PM_DATA_DIR;
        dir_ = fallbackDir.wstring();
        CreateDirectoryW(dir_.c_str(), nullptr);
        path_ = (fallbackDir / L"settings.ini").wstring();
        return;
    }

    dir_ = exeDir;
    path_ = primary.wstring();
}

std::string ConfigManager::PathUtf8() const { return Narrow(path_); }

void ConfigManager::SetPath(const std::wstring& path) {
    path_ = path;
    const size_t slash = path.find_last_of(L"\\/");
    dir_ = slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

void ConfigManager::SetPathForTests(const std::wstring& path) { SetPath(path); }

bool ConfigManager::Load(AppConfig& cfg) const {
    AppConfig loaded;
    if (!FileExists(path_)) return false;

    const int settingsVersion = ReadInt(L"General", L"Version", 0, path_);
    loaded.configured = ReadInt(L"General", L"Configured", 0, path_) != 0;
    loaded.tutorialDone = ReadInt(L"General", L"TutorialDone", 0, path_) != 0;
    loaded.language = static_cast<Lang>(ReadInt(L"General", L"Language", 0, path_));

    loaded.tolerance = ReadInt(L"Targets", L"Tolerance", kDefaultTolerance, path_);
    const bool have1 = ParseColor(ReadString(L"Targets", L"Color1", path_), loaded.target[0]);
    const bool have2 = ParseColor(ReadString(L"Targets", L"Color2", path_), loaded.target[1]);
    if (!have1) loaded.target[0] = TargetColor{};
    if (!have2) loaded.target[1] = TargetColor{};

    loaded.box.left = ReadInt(L"Scan", L"X", 470, path_);
    loaded.box.top = ReadInt(L"Scan", L"Y", 130, path_);
    loaded.box.right = loaded.box.left + ReadInt(L"Scan", L"Width", 980, path_);
    loaded.box.bottom = loaded.box.top + ReadInt(L"Scan", L"Height", 821, path_);
    loaded.missThreshold = ReadInt(L"Scan", L"MissThreshold", kDefaultMissThreshold, path_);
    loaded.missThresholdEnabled = ReadInt(L"Scan", L"UseMissThreshold", kDefaultMissThresholdOn ? 1 : 0, path_) != 0;
    loaded.scanIntervalMs = ReadInt(L"Scan", L"ScanIntervalMs", kDefaultScanIntervalMs, path_);

    loaded.triggerDelayMs = ReadInt(L"Input", L"TriggerDelayMs", kDefaultTriggerDelayMs, path_);
    // Old builds stored ShiftAfterShot / ShiftDelayMs for the pumpgun output.
    const int oldShiftAfter = ReadInt(L"Input", L"ShiftAfterShot", kDefaultPumpAfterKill ? 1 : 0, path_);
    const int oldShiftDelay = ReadInt(L"Input", L"ShiftDelayMs", kDefaultPumpDelayMs, path_);
    loaded.pumpAfterKill = ReadInt(L"Input", L"PumpAfterKill", oldShiftAfter, path_) != 0;
    loaded.pumpDelayMs = ReadInt(L"Input", L"PumpDelayMs", oldShiftDelay, path_);
    loaded.singleShot = ReadInt(L"Input", L"SingleShot", kDefaultSingleShot ? 1 : 0, path_) != 0;

    // Keybind part: this build has its own keybind layout (Shoot left click,
    // Wall Mouse 5, Pumpgun Shift, Place building 0, Stair / Cone / Floor and
    // F1 / F2 for the capture flow). Settings files from the old layout
    // (Version 3 and older) keep every other section but their keybinds are
    // not applied: the new defaults are used instead. Files written by this
    // build (Version 4+) store and reload their keybinds as usual.
    if (settingsVersion >= kSettingsVersion) {
        const auto MigrateTrigger = [&](const wchar_t* legacyKey, UINT fallback) {
            const int value = ReadInt(L"Input", legacyKey, 0, path_);
            if (value > 0 && IsBindBindable(static_cast<UINT>(value))) {
                return static_cast<UINT>(value);
            }
            return fallback;
        };
        const UINT legacyAutoShoot = MigrateTrigger(L"ClickKey", kDefaultAutoShootKey);
        const UINT legacyAutoWall = MigrateTrigger(L"ComboKey", kDefaultAutoWallKey);
        loaded.shootKey = ReadTrigger(L"Input", L"ShootKey", kDefaultShootKey, path_);
        loaded.wallKey = ReadTrigger(L"Input", L"WallKey", kDefaultWallKey, path_);
        loaded.placeKey = ReadTrigger(L"Input", L"PlaceKey", kDefaultPlaceKey, path_);
        loaded.pumpKey = ReadTrigger(L"Input", L"PumpKey", kDefaultPumpKey, path_);
        loaded.stairKey = ReadTrigger(L"Input", L"StairKey", kDefaultStairKey, path_);
        loaded.coneKey = ReadTrigger(L"Input", L"ConeKey", kDefaultConeKey, path_);
        loaded.floorKey = ReadTrigger(L"Input", L"FloorKey", kDefaultFloorKey, path_);
        loaded.autoShootKey = ReadTrigger(L"Input", L"AutoShootKey", legacyAutoShoot, path_);
        loaded.autoWallKey = ReadTrigger(L"Input", L"AutoWallKey", legacyAutoWall, path_);
        loaded.experimentalBuilds = ReadInt(L"Input", L"ExperimentalBuild", 0, path_) != 0;
    } else {
        loaded.shootKey = kDefaultShootKey;
        loaded.wallKey = kDefaultWallKey;
        loaded.placeKey = kDefaultPlaceKey;
        loaded.pumpKey = kDefaultPumpKey;
        loaded.stairKey = kDefaultStairKey;
        loaded.coneKey = kDefaultConeKey;
        loaded.floorKey = kDefaultFloorKey;
        loaded.autoShootKey = kDefaultAutoShootKey;
        loaded.autoWallKey = kDefaultAutoWallKey;
        loaded.experimentalBuilds = false;
    }
    loaded.wallDelayMs = ReadInt(L"Input", L"WallDelayMs", kDefaultWallDelayMs, path_);

    loaded.drawBox = ReadInt(L"Ui", L"DrawBox", 0, path_) != 0;
    loaded.panelX = ReadInt(L"Ui", L"PanelX", 16, path_);
    loaded.panelY = ReadInt(L"Ui", L"PanelY", 16, path_);
    loaded.boxR = static_cast<std::uint8_t>(ReadInt(L"Ui", L"BoxR", 255, path_));
    loaded.boxG = static_cast<std::uint8_t>(ReadInt(L"Ui", L"BoxG", 40, path_));
    loaded.boxB = static_cast<std::uint8_t>(ReadInt(L"Ui", L"BoxB", 40, path_));
    loaded.boxActiveColor = ReadInt(L"Ui", L"BoxActiveColor", 1, path_) != 0;
    loaded.boxActiveR = static_cast<std::uint8_t>(ReadInt(L"Ui", L"BoxActiveR", kDefaultBoxActiveR, path_));
    loaded.boxActiveG = static_cast<std::uint8_t>(ReadInt(L"Ui", L"BoxActiveG", kDefaultBoxActiveG, path_));
    loaded.boxActiveB = static_cast<std::uint8_t>(ReadInt(L"Ui", L"BoxActiveB", kDefaultBoxActiveB, path_));
    loaded.boxThickness = ReadInt(L"Ui", L"BoxThickness", 2, path_);
    loaded.boxRoundness = ReadInt(L"Ui", L"BoxRoundness", 0, path_);
    // Appearance. Defaults keep the old look. Older settings files have no
    // TrackerRounding key: start it from BoxRoundness so their look is kept.
    loaded.windowRounding = ReadInt(L"Ui", L"WindowRounding", kDefaultWindowRounding, path_);
    loaded.trackerRounding = ReadInt(L"Ui", L"TrackerRounding", loaded.boxRoundness, path_);
    loaded.hudX = ReadInt(L"Ui", L"HudX", -1, path_);
    loaded.hudY = ReadInt(L"Ui", L"HudY", -1, path_);
    loaded.setupX = ReadInt(L"Ui", L"SetupX", -1, path_);
    loaded.setupY = ReadInt(L"Ui", L"SetupY", -1, path_);
    loaded.analyzerX = ReadInt(L"Ui", L"AnalyzerX", -1, path_);
    loaded.analyzerY = ReadInt(L"Ui", L"AnalyzerY", -1, path_);
    {
        const int abW = ReadInt(L"Ui", L"AnalyzerBoxW", 0, path_);
        const int abH = ReadInt(L"Ui", L"AnalyzerBoxH", 0, path_);
        if (abW > 0 && abH > 0) {
            const int abX = ReadInt(L"Ui", L"AnalyzerBoxX", 0, path_);
            const int abY = ReadInt(L"Ui", L"AnalyzerBoxY", 0, path_);
            loaded.analyzerBox = RECT{abX, abY, abX + abW, abY + abH};
        }
    }
    loaded.hudLocked = ReadInt(L"Ui", L"HudLocked", 0, path_) != 0;
    loaded.panelW = ReadInt(L"Ui", L"PanelW", 0, path_);
    loaded.panelH = ReadInt(L"Ui", L"PanelH", 0, path_);
    loaded.hudW = ReadInt(L"Ui", L"HudW", 0, path_);
    loaded.hudH = ReadInt(L"Ui", L"HudH", 0, path_);
    loaded.hideToTray = ReadInt(L"Ui", L"HideToTray", 0, path_) != 0;
    loaded.hideFromTaskbar = ReadInt(L"Ui", L"HideFromTaskbar", 1, path_) != 0;
    // Version 3 hides the app from the taskbar by default. Older settings
    // files stored the old default (0), so switch it on once on upgrade; the
    // Window section checkbox can still turn it off again.
    if (settingsVersion < 3) loaded.hideFromTaskbar = true;
    loaded.secColours = ReadInt(L"Ui", L"SecColours", 1, path_) != 0;
    loaded.secDetection = ReadInt(L"Ui", L"SecDetection", 1, path_) != 0;
    loaded.secScanBox = ReadInt(L"Ui", L"SecScanBox", 0, path_) != 0;
    loaded.secAdvanced = ReadInt(L"Ui", L"SecAdvanced", 0, path_) != 0;
    loaded.secHotkeys = ReadInt(L"Ui", L"SecHotkeys", 0, path_) != 0;
    loaded.secKeybinds = ReadInt(L"Ui", L"SecKeybinds", 0, path_) != 0;
    loaded.secExperimental = ReadInt(L"Ui", L"SecExperimental", 0, path_) != 0;
    loaded.secWindow = ReadInt(L"Ui", L"SecWindow", 0, path_) != 0;
    loaded.secAppearance = ReadInt(L"Ui", L"SecAppearance", 0, path_) != 0;
    loaded.secUpdates = ReadInt(L"Ui", L"SecUpdates", 0, path_) != 0;
    loaded.secContent = ReadInt(L"Ui", L"SecContent", 0, path_) != 0;
    loaded.updateChoice = std::clamp(ReadInt(L"Ui", L"UpdateChoice", 0, path_), 0, 1);
    loaded.installHidden = ReadInt(L"Ui", L"InstallHidden", 0, path_) != 0;

    loaded.hkArm = ReadHotkey(L"Hotkeys", L"Arm", kDefaultHkArm, path_);
    loaded.hkMenu = ReadHotkey(L"Hotkeys", L"Menu", kDefaultHkMenu, path_);
    loaded.hkBox = ReadHotkey(L"Hotkeys", L"Box", kDefaultHkBox, path_);
    loaded.hkPick1 = ReadHotkey(L"Hotkeys", L"Pick1", kDefaultHkPick1, path_);
    loaded.hkPick2 = ReadHotkey(L"Hotkeys", L"Pick2", kDefaultHkPick2, path_);
    loaded.hkHide = ReadHotkey(L"Hotkeys", L"Hide", kDefaultHkHide, path_);
    loaded.hkInvis = ReadHotkey(L"Hotkeys", L"Invis", kDefaultHkInvis, path_);
    loaded.hkHudLock = ReadHotkey(L"Hotkeys", L"HudLock", kDefaultHkHudLock, path_);
    // The Auto Pick trigger accepts a keyboard key (stored in [Hotkeys]) or a
    // controller button. Older files only hold a keyboard key.
    loaded.hkAutoPick = ReadAutoPickBind(L"Hotkeys", L"AutoPick", kDefaultHkAutoPick, path_);
    loaded.padLayout = std::clamp(ReadInt(L"Controller", L"Layout", 0, path_), 0, 1);
    loaded.tutorialDevice = std::clamp(ReadInt(L"Ui", L"TutorialDevice", 0, path_), 0, 1);

    loaded.configured = loaded.configured && loaded.target[0].set && loaded.target[1].set;
    ClampConfig(loaded);
    PadSetLayout(loaded.padLayout);
    cfg = loaded;
    return true;
}

bool ConfigManager::Save(const AppConfig& cfg, std::string& error) const {
    error.clear();
    CreateDirectoryW(dir_.c_str(), nullptr);

    const std::wstring temp = path_ + L".tmp";
    DeleteFileW(temp.c_str());

    wchar_t color1[16]{};
    wchar_t color2[16]{};
    if (cfg.target[0].set) FormatColor(cfg.target[0], color1, std::size(color1));
    if (cfg.target[1].set) FormatColor(cfg.target[1], color2, std::size(color2));

    auto writeInt = [&temp](const wchar_t* section, const wchar_t* key, int value) {
        wchar_t buffer[32]{};
        std::swprintf(buffer, std::size(buffer), L"%d", value);
        WritePrivateProfileStringW(section, key, buffer, temp.c_str());
    };

    WritePrivateProfileStringW(L"General", L"Version", L"4", temp.c_str());
    writeInt(L"General", L"Configured", cfg.configured ? 1 : 0);
    writeInt(L"General", L"TutorialDone", cfg.tutorialDone ? 1 : 0);
    writeInt(L"General", L"Language", static_cast<int>(cfg.language));

    WritePrivateProfileStringW(L"Targets", L"Color1", color1, temp.c_str());
    WritePrivateProfileStringW(L"Targets", L"Color2", color2, temp.c_str());
    writeInt(L"Targets", L"Tolerance", cfg.tolerance);

    writeInt(L"Scan", L"X", static_cast<int>(cfg.box.left));
    writeInt(L"Scan", L"Y", static_cast<int>(cfg.box.top));
    writeInt(L"Scan", L"Width", BoxWidth(cfg.box));
    writeInt(L"Scan", L"Height", BoxHeight(cfg.box));
    writeInt(L"Scan", L"MissThreshold", cfg.missThreshold);
    writeInt(L"Scan", L"UseMissThreshold", cfg.missThresholdEnabled ? 1 : 0);
    writeInt(L"Scan", L"ScanIntervalMs", cfg.scanIntervalMs);

    writeInt(L"Input", L"TriggerDelayMs", cfg.triggerDelayMs);
    writeInt(L"Input", L"PumpAfterKill", cfg.pumpAfterKill ? 1 : 0);
    writeInt(L"Input", L"PumpDelayMs", cfg.pumpDelayMs);
    writeInt(L"Input", L"SingleShot", cfg.singleShot ? 1 : 0);
    writeInt(L"Input", L"ShootKey", static_cast<int>(cfg.shootKey));
    writeInt(L"Input", L"WallKey", static_cast<int>(cfg.wallKey));
    writeInt(L"Input", L"PlaceKey", static_cast<int>(cfg.placeKey));
    writeInt(L"Input", L"PumpKey", static_cast<int>(cfg.pumpKey));
    writeInt(L"Input", L"StairKey", static_cast<int>(cfg.stairKey));
    writeInt(L"Input", L"ConeKey", static_cast<int>(cfg.coneKey));
    writeInt(L"Input", L"FloorKey", static_cast<int>(cfg.floorKey));
    writeInt(L"Input", L"AutoShootKey", static_cast<int>(cfg.autoShootKey));
    writeInt(L"Input", L"AutoWallKey", static_cast<int>(cfg.autoWallKey));
    writeInt(L"Input", L"ExperimentalBuild", cfg.experimentalBuilds ? 1 : 0);
    writeInt(L"Input", L"WallDelayMs", cfg.wallDelayMs);

    writeInt(L"Ui", L"DrawBox", cfg.drawBox ? 1 : 0);
    writeInt(L"Ui", L"PanelX", cfg.panelX);
    writeInt(L"Ui", L"PanelY", cfg.panelY);
    writeInt(L"Ui", L"BoxR", cfg.boxR);
    writeInt(L"Ui", L"BoxG", cfg.boxG);
    writeInt(L"Ui", L"BoxB", cfg.boxB);
    writeInt(L"Ui", L"BoxActiveColor", cfg.boxActiveColor ? 1 : 0);
    writeInt(L"Ui", L"BoxActiveR", cfg.boxActiveR);
    writeInt(L"Ui", L"BoxActiveG", cfg.boxActiveG);
    writeInt(L"Ui", L"BoxActiveB", cfg.boxActiveB);
    writeInt(L"Ui", L"BoxThickness", cfg.boxThickness);
    writeInt(L"Ui", L"BoxRoundness", cfg.boxRoundness);
    writeInt(L"Ui", L"WindowRounding", cfg.windowRounding);
    writeInt(L"Ui", L"TrackerRounding", cfg.trackerRounding);
    writeInt(L"Ui", L"HudX", cfg.hudX);
    writeInt(L"Ui", L"HudY", cfg.hudY);
    writeInt(L"Ui", L"SetupX", cfg.setupX);
    writeInt(L"Ui", L"SetupY", cfg.setupY);
    writeInt(L"Ui", L"AnalyzerX", cfg.analyzerX);
    writeInt(L"Ui", L"AnalyzerY", cfg.analyzerY);
    writeInt(L"Ui", L"AnalyzerBoxX", static_cast<int>(cfg.analyzerBox.left));
    writeInt(L"Ui", L"AnalyzerBoxY", static_cast<int>(cfg.analyzerBox.top));
    writeInt(L"Ui", L"AnalyzerBoxW", BoxWidth(cfg.analyzerBox));
    writeInt(L"Ui", L"AnalyzerBoxH", BoxHeight(cfg.analyzerBox));
    writeInt(L"Ui", L"HudLocked", cfg.hudLocked ? 1 : 0);
    writeInt(L"Ui", L"PanelW", cfg.panelW);
    writeInt(L"Ui", L"PanelH", cfg.panelH);
    writeInt(L"Ui", L"HudW", cfg.hudW);
    writeInt(L"Ui", L"HudH", cfg.hudH);
    writeInt(L"Ui", L"HideToTray", cfg.hideToTray ? 1 : 0);
    writeInt(L"Ui", L"HideFromTaskbar", cfg.hideFromTaskbar ? 1 : 0);
    writeInt(L"Ui", L"SecColours", cfg.secColours ? 1 : 0);
    writeInt(L"Ui", L"SecDetection", cfg.secDetection ? 1 : 0);
    writeInt(L"Ui", L"SecScanBox", cfg.secScanBox ? 1 : 0);
    writeInt(L"Ui", L"SecAdvanced", cfg.secAdvanced ? 1 : 0);
    writeInt(L"Ui", L"SecHotkeys", cfg.secHotkeys ? 1 : 0);
    writeInt(L"Ui", L"SecKeybinds", cfg.secKeybinds ? 1 : 0);
    writeInt(L"Ui", L"SecExperimental", cfg.secExperimental ? 1 : 0);
    writeInt(L"Ui", L"SecWindow", cfg.secWindow ? 1 : 0);
    writeInt(L"Ui", L"SecAppearance", cfg.secAppearance ? 1 : 0);
    writeInt(L"Ui", L"SecUpdates", cfg.secUpdates ? 1 : 0);
    writeInt(L"Ui", L"SecContent", cfg.secContent ? 1 : 0);
    writeInt(L"Ui", L"UpdateChoice", cfg.updateChoice);
    writeInt(L"Ui", L"InstallHidden", cfg.installHidden ? 1 : 0);
    writeInt(L"Ui", L"TutorialDevice", cfg.tutorialDevice);
    writeInt(L"Controller", L"Layout", cfg.padLayout);

    writeInt(L"Hotkeys", L"Arm", static_cast<int>(cfg.hkArm));
    writeInt(L"Hotkeys", L"Menu", static_cast<int>(cfg.hkMenu));
    writeInt(L"Hotkeys", L"Box", static_cast<int>(cfg.hkBox));
    writeInt(L"Hotkeys", L"Pick1", static_cast<int>(cfg.hkPick1));
    writeInt(L"Hotkeys", L"Pick2", static_cast<int>(cfg.hkPick2));
    writeInt(L"Hotkeys", L"Hide", static_cast<int>(cfg.hkHide));
    writeInt(L"Hotkeys", L"Invis", static_cast<int>(cfg.hkInvis));
    writeInt(L"Hotkeys", L"HudLock", static_cast<int>(cfg.hkHudLock));
    writeInt(L"Hotkeys", L"AutoPick", static_cast<int>(cfg.hkAutoPick));

    if (!FileExists(temp)) {
        error = "Could not create the settings file.";
        return false;
    }

    if (!MoveFileExW(temp.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        error = "Could not replace " + PathUtf8() + " (error " + std::to_string(GetLastError()) + ").";
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

} // namespace pm
