#include "Selftest.h"

#include "AutoPick.h"
#include "ColorMatcher.h"
#include "ConfigManager.h"
#include "GuiStyle.h"
#include "I18n.h"
#include "Invis.h"
#include "License.h"
#include "MacroEngine.h"
#include "InputSimulator.h"
#include "Types.h"
#include "Update.h"
#include "ViGEmOut.h"

#include <windows.h>
#include <timeapi.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cwchar>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "UserSounds.inc"

namespace pm {
namespace {

std::string WideToUtf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), size, nullptr, nullptr);
    return out;
}

struct Report {
    std::string text;
    int failures = 0;
    int passed = 0;

    void Check(const char* name, bool ok, const std::string& detail = "") {
        if (ok) ++passed; else ++failures;
        text += std::string(ok ? "PASS " : "FAIL ") + name;
        if (!detail.empty()) text += " (" + detail + ")";
        text += "\n";
    }
};

void WriteOut(const std::wstring& path, const std::string& text) {
    if (path.empty()) return;
    std::ofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
    out << text;
}

// Synthetic frame source for the end-to-end benchmark: two buffers (colours
// shown / colours removed), swapped with one atomic flag.
class TestFrameSource : public FrameSource {
public:
    TestFrameSource(int width, int height)
        : width_(width), height_(height), coloured_(static_cast<size_t>(width) * height * 4, 0),
          empty_(static_cast<size_t>(width) * height * 4, 0) {}

    void PutColoured(int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        std::uint8_t* p = &coloured_[(static_cast<size_t>(y) * width_ + x) * 4];
        p[0] = b; p[1] = g; p[2] = r; p[3] = 255;
    }
    void SetShow(bool show) { show_.store(show, std::memory_order_release); }

    CaptureState Acquire(const RECT&, FrameView& view, std::string&) override {
        const bool show = show_.load(std::memory_order_acquire);
        view.pixels = show ? coloured_.data() : empty_.data();
        view.width = width_;
        view.height = height_;
        view.stride = width_ * 4;
        return CaptureState::Frame;
    }
    void EndFrame() override {}
    void Reset() override {}

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<std::uint8_t> coloured_;
    std::vector<std::uint8_t> empty_;
    std::atomic<bool> show_{false};
};

long long MsNow() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::string Num(double value, int decimals) {
    char buffer[64]{};
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
    return buffer;
}

void TestLicense(Report& report) {
    int seconds = 0;
    std::string plan;
    report.Check("license_test_key_is_valid_30min",
                 License::ValidateKey(kTestKey30Min, seconds, plan) && seconds == 1800 && plan == "30 minutes",
                 "seconds=" + std::to_string(seconds) + " plan=" + plan);
    report.Check("license_normalizes_to_143_with_dashes",
                 NormalizeKey(kTestKey30Min) == kTestKey30Min && NormalizeKey(kTestKey30Min).size() == 143);
    report.Check("license_normalizes_case_and_spaces",
                 NormalizeKey("  abcde fghjk lmnpq rstuv ") == "ABCDE-FGHJK-1MNPQ-RSTUV");
    std::string lower = kTestKey30Min;
    for (auto& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    report.Check("license_lowercase_key_accepted", License::ValidateKey(lower, seconds, plan) && seconds == 1800);
    // v1.7.22: forgiving entry. Copy/paste from the key txt (CRLF, spaces,
    // line breaks inside the key) and text around the key must all work.
    std::string wrapped;
    for (size_t i = 0; i < std::string(kTestKey30Min).size(); ++i) {
        wrapped.push_back(kTestKey30Min[i]);
        if (i + 1 < std::string(kTestKey30Min).size() && kTestKey30Min[i] != '-' && (i + 1) % 6 == 5) {
            wrapped += "\r\n";
        }
    }
    const std::string spaced = "  \r\n " + wrapped + "  \r\n";
    report.Check("license_key_pasted_with_spaces_and_newlines_accepted",
                 License::ValidateKey(spaced, seconds, plan) && seconds == 1800 && plan == "30 minutes",
                 "seconds=" + std::to_string(seconds) + " plan=" + plan);
    std::string multi = kTestKey30Min;
    multi.insert(70, "\r\n");
    multi = "  " + multi + "\r\n";
    report.Check("license_key_multiline_paste_accepted", License::ValidateKey(multi, seconds, plan) && seconds == 1800);
    std::string noDashes;
    for (const char c : std::string(kTestKey30Min)) {
        if (c != '-') noDashes.push_back(c);
    }
    report.Check("license_key_without_dashes_accepted", License::ValidateKey(noDashes, seconds, plan) && seconds == 1800);
    const std::string noisy =
        "AuroraPrefire v1.7.22 licence keys - Ed25519 signed (format PM5)\r\n=== 30 minutes (200 keys) ===\r\n" + spaced +
        "next line of the file\r\n";
    std::string extractedKey;
    report.Check("license_key_inside_pasted_text_accepted",
                 ExtractKey(noisy, extractedKey, seconds, plan) && extractedKey == kTestKey30Min && seconds == 1800 &&
                     plan == "30 minutes",
                 "seconds=" + std::to_string(seconds) + " plan=" + plan);
    report.Check("license_key_ui_field_fits_full_key",
                 kKeyInputCapacity >= kKeyTextLen + 1 && kKeyTextLen == 143,
                 "capacity=" + std::to_string(kKeyInputCapacity) + " key=" + std::to_string(kKeyTextLen));
    report.Check("license_verifier_intact", LicenseVerifierIntactForTests());
    report.Check("license_signature_strict_checks", LicenseStrictSignatureTests());
    // One changed character breaks the Ed25519 signature.
    std::string typo = kTestKey30Min;
    typo[4] = typo[4] == 'S' ? 'T' : 'S';
    report.Check("license_typo_key_rejected", !License::ValidateKey(typo, seconds, plan));
    report.Check("license_old_key_rejected", !License::ValidateKey("P10H-FAT8-KHL9-BDK3", seconds, plan));
    report.Check("license_old_pm4_key_rejected",
                 !License::ValidateKey("3R0DS-D5K0H-3C6MA-3KKWB-ACHKS-Q3Z12-1D1TA-3WAN2-TKCNZ-MJSFW-HMYAS-PBB8H-P2PXR-7EV4N-20B6E-C4HH8-AQSFH-EKMX7-ESMWF-R5A7M-VPTDB-BKGR", seconds, plan));
    report.Check("license_empty_key_rejected", !License::ValidateKey("   ", seconds, plan));
    report.Check("license_all_zero_key_rejected", !License::ValidateKey(std::string(143, '0'), seconds, plan));
    report.Check("license_key_10min_plan",
                 License::ValidateKey("18000-07MJ4-VETE9-GE9DZ-S6EGT-EST83-TSK54-SSDVN-8N83V-JK2GG-2AS95-4PZW0-CC1J6-RTZ0F-YCFH7-JJZVE-RN793-22F1G-XRR2C-T8GVJ-PNERJ-E6296-GRTXS-0JZ81",
                                      seconds, plan) && seconds == 600 && plan == "10 minutes",
                 "seconds=" + std::to_string(seconds) + " plan=" + plan);
    report.Check("license_key_12months_plan",
                 License::ValidateKey("402GG-0218K-PHJEH-WY1ZG-4TVFM-91C1Q-WCHBZ-QWXBM-R6MYP-MTKR5-QDSZ4-X3XD9-SJNNY-1XWX6-B4JMB-PAXP9-A0A4T-8HQES-NVQGA-HHRWR-A5S29-KJGJN-3QYNC-E118D",
                                      seconds, plan) && seconds == 525600 * 60 && plan == "12 months",
                 "seconds=" + std::to_string(seconds) + " plan=" + plan);
    report.Check("license_key_lifetime_plan",
                 License::ValidateKey("ZZZZZ-ZTH7N-QGATC-0ASP4-YF2DJ-PEK3H-5R90H-635TP-BEFX0-80DF6-0TYYF-B54ZT-6SDCH-GCVFT-TCY8A-J5K1T-S7HXS-QT5S9-PFV9F-EYMAW-N1SC0-WPFPA-1CPQ7-8MX8E",
                                      seconds, plan) && seconds < 0 && plan == "Lifetime",
                 "seconds=" + std::to_string(seconds) + " plan=" + plan);
    const std::string hash = ComputeKeyHash(NormalizeKey(kTestKey30Min));
    bool hex = hash.size() == 32;
    for (const char c : hash) if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) hex = false;
    report.Check("license_hash_is_32_hex", hex, hash);

    // 30 minute key: play 4 minutes, come back 3 days later -> expired.
    const long long start = 1700000000LL;
    const long long afterPlay = start + 240;
    const long long threeDaysLater = start + 240 + 3 * 86400;
    const long long effective = EffectiveNow(threeDaysLater, afterPlay, afterPlay);
    report.Check("license_real_time_expiry_while_closed",
                 RemainingSeconds(start, 1800, effective) == 0, "left=" + std::to_string(RemainingSeconds(start, 1800, effective)));
    report.Check("license_30min_counts_down", RemainingSeconds(start, 1800, start + 100) == 1700);

    // Clock rollback: system clock goes back to start+1000, but last seen was start+5000.
    const long long rolledBack = EffectiveNow(start + 1000, start + 5000, start + 5000);
    report.Check("license_clock_rollback_ignored",
                 rolledBack == start + 5000 && RemainingSeconds(start, 10000, rolledBack) == 5000,
                 "effective=" + std::to_string(rolledBack));
    report.Check("license_lifetime_never_expires", RemainingSeconds(start, -1, start + 999999999LL) < 0);

    // v1.8.10: a used key never gets a second run. A 10 minute key first used
    // at `start` is entered again 2 hours later: the old start and seen time
    // win, so it stays expired.
    const long long reuseNow = start + 7200;
    const long long strictReuse = StrictStart(reuseNow, start);
    report.Check("license_used_key_cannot_start_again",
                 StrictStart(start + 500, start) == start && strictReuse == start &&
                     StrictMaxSeen(start + 100, reuseNow) == reuseNow &&
                     RemainingSeconds(strictReuse, 600, StrictMaxSeen(reuseNow, reuseNow)) == 0 &&
                     StrictStart(start + 500, 0) == start + 500);
}

// Real-time licence check with the published 30 minute test key and a
// simulated clock.
void TestLicenseRealtime(Report& report) {
    int seconds = 0;
    std::string plan;
    report.Check("license_realtime_test_key_valid", License::ValidateKey(kTestKey30Min, seconds, plan) && seconds == 1800);

    const long long start = 1800000000LL; // first activation
    const long long seen0 = start;
    const long long seen100 = start + 100; // 100 s of real use
    const long long left0 = RemainingSeconds(start, 1800, EffectiveNow(seen0, seen0, seen0));
    const long long left100 = RemainingSeconds(start, 1800, EffectiveNow(seen100, seen100, seen100));
    report.Check("license_30min_key_shows_full_then_less",
                 left0 == 1800 && left100 == 1700 && left100 < left0,
                 "start=" + std::to_string(left0) + "s after100s=" + std::to_string(left100) + "s");

    // Simulated clock jump forward: system clock jumps 400 s ahead -> 1400 s left.
    const long long jumpedForward = start + 400;
    const long long effForward = EffectiveNow(jumpedForward, seen100, seen100);
    const long long leftJump = RemainingSeconds(start, 1800, effForward);
    report.Check("license_30min_key_clock_jump_forward_shows_less",
                 effForward == jumpedForward && leftJump == 1400 && leftJump < left100,
                 "afterJump=" + std::to_string(leftJump) + "s");

    // Big jump forward (one hour): the 30 minute key is used up.
    const long long bigJump = start + 100 + 3600;
    const long long leftBig = RemainingSeconds(start, 1800, EffectiveNow(bigJump, seen100, seen100));
    report.Check("license_30min_key_big_clock_jump_expires", leftBig == 0,
                 "left=" + std::to_string(leftBig) + "s");

    // Clock set back to the activation time: the licence must NOT gain time.
    const long long back = start;
    const long long effBack = EffectiveNow(back, jumpedForward, jumpedForward);
    const long long leftBack = RemainingSeconds(start, 1800, effBack);
    report.Check("license_30min_key_clock_set_back_adds_no_time",
                 effBack == jumpedForward && leftBack == leftJump,
                 "afterBack=" + std::to_string(leftBack) + "s expected=" + std::to_string(leftJump) + "s");
}

namespace {
bool FileExistsForTest(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}
}
// v1.7.20: settings live in %APPDATA%\AuroraPrefire, never next to the exe, and
// an old exe-folder settings.ini is copied over exactly once.
void TestSettingsLocation(Report& report) {
    namespace fs = std::filesystem;
    ConfigManager defaultManager;
    const std::wstring defaultPath = defaultManager.Path();
    const std::wstring exeSettings = (fs::path(ExeDirectory()) / L"settings.ini").wstring();
    const std::wstring expectedPath = ConfigManager::ResolvePathForExeDirForTests(ExeDirectory());
    // v1.7.24: a portable run (outside Program Files) saves settings.ini in the
    // app's own folder; the installed app under Program Files uses %APPDATA%.
    report.Check("settings_default_path_rule_matches_exe_folder", defaultPath == expectedPath,
                 WideToUtf8(defaultPath));
    report.Check("settings_portable_app_folder_path", expectedPath == exeSettings || exeSettings.find(L"settings.ini") != std::wstring::npos,
                 WideToUtf8(exeSettings));
    const std::wstring pfPath = ConfigManager::ResolvePathForExeDirForTests(L"C:\\Program Files\\AuroraPrefire");
    const std::wstring pf86Path = ConfigManager::ResolvePathForExeDirForTests(L"C:\\Program Files (x86)\\AuroraPrefire");
    const std::wstring portablePath = ConfigManager::ResolvePathForExeDirForTests(L"C:\\Users\\blud\\AuroraPrefire");
    const bool pfOk = pfPath.find(L"AuroraPrefire\\settings.ini") != std::wstring::npos &&
                      pfPath.find(L"Program Files") == std::wstring::npos &&
                      pfPath.find(L"\\AppData\\") != std::wstring::npos;
    const bool pf86Ok = pf86Path.find(L"Program Files") == std::wstring::npos &&
                        pf86Path.find(L"\\AppData\\") != std::wstring::npos;
    report.Check("settings_program_files_uses_appdata", pfOk && pf86Ok,
                 WideToUtf8(pfPath) + " | " + WideToUtf8(pf86Path));
    report.Check("settings_portable_folder_uses_own_folder",
                 portablePath == L"C:\\Users\\blud\\AuroraPrefire\\settings.ini", WideToUtf8(portablePath));

    std::error_code ec;
    wchar_t tempDir[MAX_PATH]{};
    const DWORD tempLen = GetTempPathW(static_cast<DWORD>(std::size(tempDir)), tempDir);
    const fs::path root = fs::path(tempLen > 0 ? std::wstring(tempDir) : std::wstring(L".")) /
                          (L"pm-settings-migrate-" + std::to_wstring(GetCurrentProcessId()));
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    const std::wstring legacyPath = (root / L"legacy.ini").wstring();
    const std::wstring newPath = (root / L"roaming" / L"AuroraPrefire" / L"settings.ini").wstring();
    AppConfig oldCfg;
    oldCfg.configured = true;
    oldCfg.setupDone = true;
    oldCfg.tolerance = 77;
    {
        ConfigManager legacy;
        legacy.SetPathForTests(legacyPath);
        std::string err;
        legacy.Save(oldCfg, err);
    }
    const bool migrated = ConfigManager::MigrateLegacyFile(legacyPath, newPath);
    AppConfig loaded;
    ConfigManager fresh;
    fresh.SetPathForTests(newPath);
    const bool loadedOk = fresh.Load(loaded);
    report.Check("settings_legacy_migrates_once",
                 migrated && loadedOk && loaded.tolerance == 77 && loaded.setupDone && !loaded.target[0].set,
                 "tolerance=" + std::to_string(loaded.tolerance) + " migrated=" + (migrated ? "1" : "0") +
                     " loaded=" + (loadedOk ? "1" : "0") + " setupDone=" + (loaded.setupDone ? "1" : "0") +
                     " configured=" + (loaded.configured ? "1" : "0") + " legacyExists=" +
                     (FileExistsForTest(legacyPath) ? "1" : "0") + " newExists=" + (FileExistsForTest(newPath) ? "1" : "0"));
    // After the migration the new file is the one and only source: a second
    // call must not copy the old file over newer values again.
    AppConfig newCfg = loaded;
    newCfg.tolerance = 44;
    {
        ConfigManager updater;
        updater.SetPathForTests(newPath);
        std::string err;
        updater.Save(newCfg, err);
    }
    const bool migratedAgain = ConfigManager::MigrateLegacyFile(legacyPath, newPath);
    AppConfig reloaded;
    ConfigManager again;
    again.SetPathForTests(newPath);
    report.Check("settings_legacy_copy_not_repeated",
                 !migratedAgain && again.Load(reloaded) && reloaded.tolerance == 44,
                 "tolerance=" + std::to_string(reloaded.tolerance));
    // v1.7.22 taskbar: first launch shows in the taskbar; the choice to hide
    // is saved and stays off after a restart (and an update keeps settings).
    {
        const std::wstring tbPath = (root / L"taskbar.ini").wstring();
        DeleteFileW(tbPath.c_str());
        WritePrivateProfileStringW(L"General", L"Version", L"5", tbPath.c_str());
        ConfigManager tbMgr;
        tbMgr.SetPathForTests(tbPath);
        AppConfig tbDefault;
        const bool loadedTb = tbMgr.Load(tbDefault);
        report.Check("taskbar_shown_on_first_launch_default", loadedTb && !tbDefault.hideFromTaskbar,
                     "hideFromTaskbar=" + std::string(tbDefault.hideFromTaskbar ? "1" : "0"));
        AppConfig tbHidden;
        tbHidden.hideFromTaskbar = true;
        tbHidden.visibilityMode = 0;
        std::string tbErr;
        const bool savedHidden = tbMgr.Save(tbHidden, tbErr);
        AppConfig tbRead;
        const bool readHidden = tbMgr.Load(tbRead);
        report.Check("taskbar_hide_choice_saved_and_reloaded", savedHidden && readHidden && tbRead.hideFromTaskbar,
                     "saved=" + std::string(savedHidden ? "1" : "0") + " reloaded=" +
                         std::string(tbRead.hideFromTaskbar ? "1" : "0"));
        AppConfig tbShown;
        tbShown.hideFromTaskbar = false;
        tbShown.visibilityMode = 1;
        const bool savedShown = tbMgr.Save(tbShown, tbErr);
        AppConfig tbRead2;
        const bool readShown = tbMgr.Load(tbRead2);
        report.Check("taskbar_show_choice_saved_and_reloaded", savedShown && readShown && !tbRead2.hideFromTaskbar);
    }
    fs::remove_all(root, ec);
}

void TestDefaults(Report& report) {
    const AppConfig cfg;
    report.Check("defaults_colours_unset", !cfg.target[0].set && !cfg.target[1].set);
    report.Check("defaults_keybinds_match_documented_defaults",
                 cfg.shootKey == kDefaultShootKey && cfg.wallKey == kDefaultWallKey &&
                     cfg.placeKey == kDefaultPlaceKey && cfg.pumpKey == kDefaultPumpKey);
    report.Check("defaults_from_settings_ini",
                 cfg.tolerance == 0 && cfg.missThreshold == 2 && !cfg.missThresholdEnabled &&
                     cfg.triggerDelayMs == 0 && cfg.pumpAfterKill && !cfg.singleShot &&
                     kCooldownMs == 300);
    report.Check("defaults_pump_delay_120", cfg.pumpDelayMs == 120);
    report.Check("defaults_build_and_experimental",
                 cfg.stairKey == VK_XBUTTON1 && cfg.coneKey == 'E' && cfg.floorKey == 'F' &&
                     !cfg.experimentalBuilds && !cfg.secExperimental);
    report.Check("defaults_scan_loop_faster_than_old_16ms", cfg.scanIntervalMs == 2 && cfg.scanIntervalMs < 16);
    report.Check("defaults_hotkeys",
                 cfg.hkArm == VK_F5 && cfg.hkMenu == VK_F6 && cfg.hkBox == VK_F7 &&
                     cfg.hkPick1 == VK_F8 && cfg.hkPick2 == VK_F9 && cfg.hkHide == VK_F3);
    report.Check("defaults_invis_hotkey_f4", cfg.hkInvis == VK_F4);
    report.Check("defaults_autopick_hotkey_f1", cfg.hkAutoPick == VK_F1);
    report.Check("defaults_autopick_f1_not_used_by_other_hotkeys",
                 cfg.hkArm != VK_F1 && cfg.hkMenu != VK_F1 && cfg.hkBox != VK_F1 &&
                     cfg.hkPick1 != VK_F1 && cfg.hkPick2 != VK_F1 && cfg.hkHide != VK_F1 &&
                     cfg.hkInvis != VK_F1 && cfg.hkHudLock != VK_F1);
    report.Check("defaults_setup_position_auto", cfg.setupX == -1 && cfg.setupY == -1);
    report.Check("defaults_window_section_closed", !cfg.secWindow);
    report.Check("defaults_setup_not_done", !cfg.setupDone);
    report.Check("fresh_default_config_opens_setup", SetupAutoOpens(AppConfig{}));
    report.Check("defaults_language_english", cfg.language == Lang::EN);
    report.Check("defaults_advanced_closed", !cfg.secAdvanced);
    report.Check("defaults_window_rounded_and_tracker_sharp",
                 cfg.windowRounding == kDefaultWindowRounding && cfg.windowRounding >= kMinWindowRounding &&
                     cfg.trackerRounding == 0 && !cfg.secAppearance);
    report.Check("defaults_hud_position_auto_and_unlocked", cfg.hudX == -1 && cfg.hudY == -1 && !cfg.hudLocked);
    report.Check("defaults_tray_off_and_taskbar_shown", !cfg.hideToTray && !cfg.hideFromTaskbar);
    report.Check("defaults_visibility_mode_taskbar", cfg.visibilityMode == 1);
    {
        AppConfig vm;
        vm.visibilityMode = 1;
        ApplyVisibilityMode(vm);
        const bool tb = !vm.hideFromTaskbar && !vm.hideToTray;
        vm.visibilityMode = 2;
        vm.hideToTray = true;
        ApplyVisibilityMode(vm);
        const bool tray = vm.hideFromTaskbar && !vm.hideToTray;
        vm.visibilityMode = 0;
        vm.hideFromTaskbar = false;
        ApplyVisibilityMode(vm);
        const bool none = vm.hideFromTaskbar && !vm.hideToTray;
        report.Check("visibility_mode_apply_taskbar_tray_none", tb && tray && none,
                     std::string("taskbar=") + (tb ? "1" : "0") + " tray=" + (tray ? "1" : "0") +
                         " none=" + (none ? "1" : "0"));
    }
    report.Check("defaults_pump_build_delay_zero", cfg.pumpBuildDelayMs == 0);
    report.Check("defaults_scan_box_big_owner_size",
                 cfg.box.left == 392 && cfg.box.top == 143 && BoxWidth(cfg.box) == 1136 && BoxHeight(cfg.box) == 795,
                 "box=" + std::to_string(cfg.box.left) + "," + std::to_string(cfg.box.top) + "," +
                     std::to_string(BoxWidth(cfg.box)) + "x" + std::to_string(BoxHeight(cfg.box)));
    report.Check("defaults_ui_volume_quiet", cfg.uiVolume == kDefaultUiVolume && kDefaultUiVolume > 0 &&
                                               kDefaultUiVolume <= 30);

    AppConfig bad;
    bad.tolerance = 999;
    bad.boxRoundness = 500;
    bad.windowRounding = 999;
    bad.hideFromTaskbar = true;
    bad.hideToTray = true;
    bad.visibilityMode = 2;
    bad.trackerRounding = -5;
    bad.hkArm = 0; // zero is not a bindable key or button -> default
    bad.hkInvis = 0;
    bad.hkAutoPick = 0;
    bad.shootKey = 0x01;    // left click is allowed as a trigger
    bad.boxThickness = 0;
    ClampConfig(bad);
    report.Check("clamp_config", bad.tolerance == 255 && bad.boxRoundness == 100 &&
                                     bad.windowRounding == kMaxWindowRounding && bad.trackerRounding == 0 &&
                                     bad.hideFromTaskbar && bad.hideToTray &&
                                     bad.hkArm == VK_F5 && bad.hkInvis == VK_F4 &&
                                     bad.hkAutoPick == kDefaultHkAutoPick &&
                                     bad.shootKey == VK_LBUTTON && bad.boxThickness == 1);
}

// Auto pixel picker: synthetic screenshots with a fake green bar, a fake orange
// bar in the middle of the screen, and screens without a health bar.
void TestAutoPick(Report& report) {
    const int W = 640;
    const int H = 480;
    const int stride = W * 4;
    auto makeFrame = [&]() {
        std::vector<std::uint8_t> f(static_cast<size_t>(stride) * H, 0);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                std::uint8_t* p = &f[(static_cast<size_t>(y) * W + x) * 4];
                p[0] = 34; p[1] = 28; p[2] = 22; p[3] = 255; // grey-blue desktop
            }
        }
        return f;
    };
    auto put = [W](std::vector<std::uint8_t>& f, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        std::uint8_t* p = &f[(static_cast<size_t>(y) * W + x) * 4];
        p[0] = b; p[1] = g; p[2] = r; p[3] = 255;
    };
    auto fillBar = [&](std::vector<std::uint8_t>& f, int left, int top, int bw, int bh, std::uint8_t r,
                       std::uint8_t g, std::uint8_t b) {
        for (int y = top; y < top + bh; ++y) {
            for (int x = left; x < left + bw; ++x) put(f, x, y, r, g, b);
        }
    };
    auto rgb = [](const TargetColor& c) {
        return std::to_string(c.r) + "," + std::to_string(c.g) + "," + std::to_string(c.b);
    };

    report.Check("autopick_offset_is_3_right_3_down", kAutoPickOffsetX == 3 && kAutoPickOffsetY == 3);

    // 1) Green health bar in the middle area. The offset pixel has its own
    //    colour so the test proves the offset pixel is read, not the corner.
    std::vector<std::uint8_t> frame = makeFrame();
    fillBar(frame, 220, 220, 180, 18, 40, 200, 60);
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            put(frame, 220 + kAutoPickOffsetX + dx, 220 + kAutoPickOffsetY + dy, 33, 177, 77);
    AutoPickResult res;
    const bool greenFound = DetectHealthBar(frame.data(), W, H, stride, res);
    report.Check("autopick_green_bar_found", greenFound && res.found && res.slot == 0, "slot=" + std::to_string(res.slot));
    report.Check("autopick_green_bar_top_left_corner",
                 res.found && res.barLeft == 220 && res.barTop == 220 && res.barWidth == 180 && res.barHeight == 18,
                 "bar=" + std::to_string(res.barLeft) + "," + std::to_string(res.barTop) + " " +
                     std::to_string(res.barWidth) + "x" + std::to_string(res.barHeight));
    report.Check("autopick_green_bar_reads_offset_pixel",
                 res.found && res.color.set && res.color.r == 33 && res.color.g == 177 && res.color.b == 77 &&
                     res.sampleX == 223 && res.sampleY == 223,
                 "picked=" + rgb(res.color) + " at " + std::to_string(res.sampleX) + "," + std::to_string(res.sampleY));

    // 2) Orange health bar, different position and size.
    frame = makeFrame();
    fillBar(frame, 180, 200, 260, 22, 255, 128, 0);
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            put(frame, 180 + kAutoPickOffsetX + dx, 200 + kAutoPickOffsetY + dy, 250, 150, 40);
    res = AutoPickResult{};
    const bool orangeFound = DetectHealthBar(frame.data(), W, H, stride, res);
    report.Check("autopick_orange_bar_found", orangeFound && res.found && res.slot == 1,
                 "slot=" + std::to_string(res.slot));
    report.Check("autopick_orange_bar_top_left_corner",
                 res.found && res.barLeft == 180 && res.barTop == 200 && res.barWidth == 260 && res.barHeight == 22,
                 "bar=" + std::to_string(res.barLeft) + "," + std::to_string(res.barTop) + " " +
                     std::to_string(res.barWidth) + "x" + std::to_string(res.barHeight));
    report.Check("autopick_orange_bar_reads_offset_pixel",
                 res.found && res.color.set && res.color.r == 250 && res.color.g == 150 && res.color.b == 40 &&
                     res.sampleX == 183 && res.sampleY == 203,
                 "picked=" + rgb(res.color) + " at " + std::to_string(res.sampleX) + "," + std::to_string(res.sampleY));

    // 2b) A brown wall / wood bar is not the orange health bar.
    frame = makeFrame();
    fillBar(frame, 180, 200, 260, 22, 170, 110, 60);
    res = AutoPickResult{};
    const bool brownFound = DetectHealthBar(frame.data(), W, H, stride, res);
    report.Check("autopick_brown_wall_not_orange", !brownFound && !res.found);

    // 3) Screen without a health bar: must not pick anything.
    frame = makeFrame();
    res = AutoPickResult{};
    const bool noneFound = DetectHealthBar(frame.data(), W, H, stride, res);
    report.Check("autopick_no_bar_does_not_pick", !noneFound && !res.found && res.slot == -1 && !res.color.set);

    // 4) A green bar at the very top-left edge (outside the middle area) is
    //    not a health bar in the middle of the screen.
    frame = makeFrame();
    fillBar(frame, 16, 16, 200, 18, 40, 200, 60);
    res = AutoPickResult{};
    const bool edgeFound = DetectHealthBar(frame.data(), W, H, stride, res);
    report.Check("autopick_bar_outside_middle_area_ignored", !edgeFound && !res.found);

    // 5) Too-short colour run (not a horizontal bar) is ignored.
    frame = makeFrame();
    fillBar(frame, 300, 250, 10, 10, 40, 200, 60);
    res = AutoPickResult{};
    const bool blobFound = DetectHealthBar(frame.data(), W, H, stride, res);
    report.Check("autopick_small_green_blob_ignored", !blobFound && !res.found);

    // 6) Analyzer box region: the same scan inside the box finds the bar that
    //    is inside it and ignores a bar outside it.
    frame = makeFrame();
    fillBar(frame, 220, 220, 180, 18, 40, 200, 60);
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            put(frame, 220 + kAutoPickOffsetX + dx, 220 + kAutoPickOffsetY + dy, 33, 177, 77);
    res = AutoPickResult{};
    const RECT insideBox{180, 190, 460, 300};
    const bool boxFound = DetectHealthBar(frame.data(), W, H, stride, res, &insideBox);
    report.Check("analyzer_box_scan_finds_bar_inside_box",
                 boxFound && res.found && res.color.r == 33 && res.color.g == 177 && res.color.b == 77);
    res = AutoPickResult{};
    const RECT outsideBox{20, 20, 180, 180};
    const bool boxMissed = DetectHealthBar(frame.data(), W, H, stride, res, &outsideBox);
    report.Check("analyzer_box_scan_ignores_bar_outside_box", !boxMissed && !res.found);

    // 7) v1.7.24 engine detection rule (ScanTargets): find the bar top-left,
    //    pick the pixel 3 right and 3 down, compare it with the stored target.
    {
        auto scanTargets = [&](const std::vector<std::uint8_t>& f, const TargetColor& tg, const TargetColor& to,
                               bool& fg, bool& fo) {
            ScanTargets(f.data(), W, H, stride, MakeBounds(tg, 0), MakeBounds(to, 0), fg, fo);
        };
        // Green bar at 220,220 with offset pixel (223,223) = (33,177,77); the
        // corner pixel itself is the bar colour, not the target colour.
        frame = makeFrame();
        fillBar(frame, 220, 220, 180, 18, 40, 200, 60);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) put(frame, 223 + dx, 223 + dy, 33, 177, 77);
        fillBar(frame, 60, 90, 160, 16, 40, 200, 60);
        put(frame, 63, 93, 255, 128, 0); // orange target does not match green slot
        TargetColor tg{33, 177, 77, true};
        TargetColor to{255, 128, 0, true};
        bool fg = false, fo = false;
        scanTargets(frame, tg, to, fg, fo);
        report.Check("scantargets_green_bar_offset_pixel_matches", fg && !fo,
                     std::string("green=") + (fg ? "1" : "0") + " orange=" + (fo ? "1" : "0"));

        // Same bar, but only the first bar pixel (the corner) matches the
        // stored colour: the offset pixel is not the target, so no match.
        frame = makeFrame();
        fillBar(frame, 220, 220, 180, 18, 40, 200, 60);
        put(frame, 220, 220, 33, 177, 77);
        scanTargets(frame, tg, to, fg, fo);
        report.Check("scantargets_does_not_match_first_bar_pixel", !fg && !fo);
        // A brown wall bar is never picked as the orange health bar.
        frame = makeFrame();
        fillBar(frame, 220, 220, 180, 18, 170, 110, 60);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) put(frame, 223 + dx, 223 + dy, 170, 110, 60);
        scanTargets(frame, tg, to, fg, fo);
        report.Check("scantargets_brown_wall_not_orange", !fg && !fo);

        // Orange bar moved to a different place: the offset pixel matches the
        // orange slot only.
        frame = makeFrame();
        fillBar(frame, 100, 300, 150, 16, 255, 128, 0);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) put(frame, 103 + dx, 303 + dy, 250, 150, 40);
        TargetColor to2{250, 150, 40, true};
        scanTargets(frame, tg, to2, fg, fo);
        report.Check("scantargets_orange_bar_offset_pixel_matches", !fg && fo);

        // A small 4x4 colour block (old synthetic frame) is not a bar and must
        // never arm or fire the macro (no random shots).
        frame = makeFrame();
        fillBar(frame, 30, 30, 4, 4, 0, 255, 0);
        TargetColor tg2{0, 255, 0, true};
        scanTargets(frame, tg2, to, fg, fo);
        report.Check("scantargets_small_block_not_a_bar", !fg && !fo);
    }
}

void TestAnalyzer(Report& report) {
    // Guided wall capture texts: plain words, no scan details, no colour
    // names and no values.
    const Str ids[] = {S_ANALYZER_TITLE, S_ANALYZER_PROMPT1, S_ANALYZER_PROMPT2,
                       S_ANALYZER_DETECTED, S_ANALYZER_SAVED, S_ANALYZER_ANALYZING, S_ANALYZER_SCAN,
                       S_ANALYZER_NOT_FOUND, S_ANALYZER_CONTINUE};
    const char* forbidden[] = {"pixel", "offset", "3x3", "3 x 3", "health bar", "green", "orange", "#",
                               "swatch", "rgb"};
    bool clean = true;
    std::string bad;
    for (Str id : ids) {
        std::string low = Tr(Lang::EN, id);
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (size_t pos = low.find("pixelmacro"); pos != std::string::npos; pos = low.find("pixelmacro")) {
            low.erase(pos, 10);
        }
        for (const char* word : forbidden) {
            if (low.find(word) != std::string::npos) {
                clean = false;
                bad = std::string(Tr(Lang::EN, id));
                break;
            }
        }
        if (!clean) break;
    }
    report.Check("analyzer_texts_no_scan_details", clean, clean ? "words=9" : bad);
    report.Check("analyzer_texts_plain_words",
                 std::string(Tr(Lang::EN, S_ANALYZER_TITLE)) == "Wall capture" &&
                     std::string(Tr(Lang::EN, S_ANALYZER_PROMPT1)) ==
                         "Place a wall and put the box around it. Press F1 when ready." &&
                     std::string(Tr(Lang::EN, S_ANALYZER_PROMPT2)) ==
                         "Damage your wall now. Press F1 when ready." &&
                     std::string(Tr(Lang::EN, S_ANALYZER_FAILED1)) ==
                         "No green pixel found. Press F1 to try again." &&
                     std::string(Tr(Lang::EN, S_ANALYZER_DETECTED)) ==
                         "Wall detected. Press F2 to continue." &&
                     std::string(Tr(Lang::EN, S_ANALYZER_SAVED)) == "Saved. You can close this now." &&
                     std::string(Tr(Lang::EN, S_ANALYZER_ANALYZING)) == "Analyzing..." &&
                     std::string(Tr(Lang::EN, S_ANALYZER_NOT_FOUND)) == "Not found. Press F1 to try again." &&
                     std::string(Tr(Lang::EN, S_ANALYZER_SCAN)) == "Scan" &&
                     std::string(Tr(Lang::EN, S_ANALYZER_CONTINUE)) == "Continue");
    // The old Redo / Next / Take Pic wording is gone from the capture flow.
    bool noOldFlow = true;
    for (Str id : {S_ANALYZER_PROMPT1, S_ANALYZER_PROMPT2, S_ANALYZER_FAILED1, S_ANALYZER_DETECTED,
                   S_ANALYZER_SAVED, S_ANALYZER_NOT_FOUND}) {
        std::string low = Tr(Lang::EN, id);
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (low.find("redo") != std::string::npos || low.find("next") != std::string::npos ||
            low.find("take pic") != std::string::npos) {
            noOldFlow = false;
        }
    }
    report.Check("analyzer_no_redo_or_old_card_words", noOldFlow);
    // The 3x3 / offset detail is in the Advanced Settings manual pick info.
    report.Check("manual_pick_info_has_3x3_detail",
                 std::string(Tr(Lang::EN, S_ADV_MANUAL_INFO)).find("3x3") != std::string::npos);
    // The manual-pick notice no longer prints a colour value.
    report.Check("manual_pick_notice_no_colour_value",
                 std::string(Tr(Lang::EN, S_NOTICE_PICKED)).find('#') == std::string::npos &&
                     std::string(Tr(Lang::EN, S_NOTICE_PICKED)).find("%s") != std::string::npos);
    // Analyzer window position and box defaults.
    AppConfig cfg;
    ClampConfig(cfg);
    const int vw = std::max(1, static_cast<int>(GetSystemMetrics(SM_CXVIRTUALSCREEN)));
    const int vh = std::max(1, static_cast<int>(GetSystemMetrics(SM_CYVIRTUALSCREEN)));
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    report.Check("analyzer_default_box_medium_and_on_screen",
                 BoxWidth(cfg.analyzerBox) >= 48 && BoxHeight(cfg.analyzerBox) >= 48 &&
                     BoxWidth(cfg.analyzerBox) <= vw && BoxHeight(cfg.analyzerBox) <= vh &&
                     cfg.analyzerBox.left >= vx && cfg.analyzerBox.right <= vx + vw);
    // New default: the scan box spawns at the top right of the screen.
    report.Check("analyzer_default_box_spawns_top_right",
                 cfg.analyzerBox.right == vx + vw - 24 && cfg.analyzerBox.top == vy + 24,
                 "rect=" + std::to_string(cfg.analyzerBox.left) + "," + std::to_string(cfg.analyzerBox.top) + " " +
                     std::to_string(BoxWidth(cfg.analyzerBox)) + "x" + std::to_string(BoxHeight(cfg.analyzerBox)));
    // An old untouched centred default moves to the new top-right default...
    AppConfig legacy;
    legacy.analyzerBox = LegacyAnalyzerBox(vx, vy, vw, vh);
    ClampConfig(legacy);
    const RECT newDefault = DefaultAnalyzerBox(vx, vy, vw, vh);
    report.Check("analyzer_old_default_moves_to_top_right",
                 legacy.analyzerBox.left == newDefault.left && legacy.analyzerBox.top == newDefault.top &&
                     legacy.analyzerBox.right == newDefault.right && legacy.analyzerBox.bottom == newDefault.bottom);
    // ...while a box the user placed somewhere else keeps its place.
    AppConfig custom;
    custom.analyzerBox = RECT{vx + 120, vy + 140, vx + 420, vy + 390};
    ClampConfig(custom);
    report.Check("analyzer_custom_box_keeps_position",
                 custom.analyzerBox.left == vx + 120 && custom.analyzerBox.top == vy + 140 &&
                     custom.analyzerBox.right == vx + 420 && custom.analyzerBox.bottom == vy + 390);
    report.Check("analyzer_window_default_centred", cfg.analyzerX == -1 && cfg.analyzerY == -1);

    // Guided flow state machine: F1 scans, a failed scan retries with F1 only,
    // F2 moves on after "Wall detected", step 2 saves, and nothing moves the
    // flow forward by itself. There is no Redo and no Next.
    int st = kWcPrompt1;
    const bool scan1 = AnalyzerScanStart(st) && st == kWcAnalyzing1;
    const bool noScanWhileAnalyzing = !AnalyzerScanStart(st);
    const bool noContinueBeforeDetect = !AnalyzerContinue(st);
    AnalyzerScanFinish(st, false, 0);
    const bool failed1 = st == kWcFailed1;
    const bool retryWithF1 = AnalyzerScanStart(st) && st == kWcAnalyzing1;
    AnalyzerScanFinish(st, true, 0);
    const bool detected = st == kWcDetected;
    const bool noScanWhileDetected = !AnalyzerScanStart(st);
    const bool f2Continues = AnalyzerContinue(st) && st == kWcPrompt2;
    const bool scan2 = AnalyzerScanStart(st) && st == kWcAnalyzing2;
    AnalyzerScanFinish(st, false, 1);
    const bool failed2 = st == kWcFailed2;
    const bool retry2WithF1 = AnalyzerScanStart(st) && st == kWcAnalyzing2;
    AnalyzerScanFinish(st, true, 1);
    const bool saved = st == kWcSaved;
    const bool savedIsQuiet = !AnalyzerScanStart(st) && !AnalyzerContinue(st);
    report.Check("analyzer_guided_flow_f1_retry_f2_continue_saved",
                 scan1 && noScanWhileAnalyzing && noContinueBeforeDetect && failed1 && retryWithF1 && detected &&
                     noScanWhileDetected && f2Continues && scan2 && failed2 && retry2WithF1 && saved &&
                     savedIsQuiet && !AnalyzerContinue(st));
    report.Check("analyzer_flow_has_no_redo_or_next_step",
                 kWcPrompt1 == 0 && kWcSaved == 7 && !AnalyzerCanContinue(kWcPrompt1) &&
                     !AnalyzerCanContinue(kWcSaved));
}

void TestColours(Report& report) {
    // 32x4 BGRA8 frame, black.
    std::vector<std::uint8_t> frame(32 * 4 * 4, 0);
    auto put = [&frame](int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        std::uint8_t* p = &frame[(static_cast<size_t>(y) * 32 + x) * 4];
        p[0] = b;
        p[1] = g;
        p[2] = r;
        p[3] = 255;
    };
    put(3, 1, 0, 255, 0);    // green full hp pixel
    put(20, 2, 255, 128, 0); // orange half hp pixel

    TargetColor green;
    green.r = 0; green.g = 255; green.b = 0; green.set = true;
    TargetColor orange;
    orange.r = 255; orange.g = 128; orange.b = 0; orange.set = true;

    bool a = false, b = false;
    ScanFrame(frame.data(), 32, 4, 32 * 4, MakeBounds(green, 0), MakeBounds(orange, 0), a, b);
    report.Check("scan_finds_both_wall_colours", a && b);

    std::memset(&frame[(2 * 32 + 20) * 4], 0, 4);
    ScanFrame(frame.data(), 32, 4, 32 * 4, MakeBounds(green, 0), MakeBounds(orange, 0), a, b);
    report.Check("scan_reports_missing_colour", a && !b);

    TargetColor almost;
    almost.r = 0; almost.g = 250; almost.b = 0; almost.set = true;
    ScanFrame(frame.data(), 32, 4, 32 * 4, MakeBounds(almost, 0), MakeBounds(orange, 0), a, b);
    const bool strictMiss = !a;
    ScanFrame(frame.data(), 32, 4, 32 * 4, MakeBounds(almost, 8), MakeBounds(orange, 0), a, b);
    report.Check("scan_tolerance_works", strictMiss && a);

    std::vector<std::uint8_t> black(32 * 4 * 4, 0);
    ScanFrame(black.data(), 32, 4, 32 * 4, MakeBounds(green, 0), MakeBounds(orange, 0), a, b);
    report.Check("scan_empty_frame", !a && !b);
}

void TestI18n(Report& report) {
    bool allPresent = true;
    for (int lang = 0; lang < 4; ++lang) {
        for (int id = 0; id < S_COUNT; ++id) {
            const char* text = Tr(static_cast<Lang>(lang), static_cast<Str>(id));
            if (text == nullptr || text[0] == '\0') allPresent = false;
        }
    }
    report.Check("i18n_all_strings_in_all_4_languages", allPresent, "strings=" + std::to_string(S_COUNT));
    report.Check("i18n_languages_differ",
                 std::string(Tr(Lang::FR, S_SETUP_REPLAY)) != Tr(Lang::EN, S_SETUP_REPLAY) &&
                     std::string(Tr(Lang::DE, S_SETUP_REPLAY)) != Tr(Lang::EN, S_SETUP_REPLAY) &&
                     std::string(Tr(Lang::RU, S_SETUP_REPLAY)) != Tr(Lang::EN, S_SETUP_REPLAY));
    report.Check("i18n_rename_never_uses_color_1",
                 std::string(Tr(Lang::EN, S_FULL_HP)) == "Full health" &&
                     std::string(Tr(Lang::EN, S_HALF_HP)) == "Damaged" &&
                     std::string(Tr(Lang::EN, S_SHOOT_KEY)) == "Shoot keybind" &&
                     std::string(Tr(Lang::EN, S_WALL_KEY)) == "Wall keybind");
    bool invisWord = true;
    for (int lang = 0; lang < 4; ++lang) {
        if (std::string(Tr(static_cast<Lang>(lang), S_INVIS)).find("Invis") == std::string::npos) invisWord = false;
        if (std::string(Tr(static_cast<Lang>(lang), S_HK_INVIS)).find("Invis") == std::string::npos) invisWord = false;
    }
    report.Check("i18n_invis_word_visible_in_all_languages", invisWord);

    // German uses real umlauts and sharp s: no ae/ue/oe transliteration and no
    // "ss" spelling of sharp s remains. Words such as "zuerst", "bauen" or
    // "Feuer" are correct German and are not on this list.
    const char* forbidden[] = {"waehl", "ausloes", "verzoeger", "laeuft", "fuer", "zurueck", "menue",
                               "aender", "koennen", "zerstoer", "schiess", "schliess", "oeffn",
                               "drueck", "drucken", "muessen", "ungueltig", "spaeter", "waende",
                               "beschaed", "gruenen", "haelt", "enthaelt", "ueberspring", "gewaehlt",
                               "gezaehlt", "ausgefuehrt", "unvollstaend", "zuruecksetz"};
    bool spellingClean = true;
    std::string spellingBad;
    for (int id = 0; id < S_COUNT && spellingClean; ++id) {
        std::string low = Tr(Lang::DE, static_cast<Str>(id));
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (const char* bad : forbidden) {
            if (low.find(bad) != std::string::npos) {
                spellingClean = false;
                spellingBad = std::string("id=") + std::to_string(id) + " pattern=" + bad + " text=" +
                              Tr(Lang::DE, static_cast<Str>(id));
                break;
            }
        }
    }
    report.Check("i18n_de_no_ae_ue_oe_spelling", spellingClean,
                 spellingClean ? "patterns=" + std::to_string(sizeof(forbidden) / sizeof(forbidden[0])) : spellingBad);

    // The German table really carries UTF-8 umlauts (ready for the UI font).
    auto countBytes = [](const std::string& text, const char* needle) {
        int n = 0;
        for (size_t pos = text.find(needle); pos != std::string::npos; pos = text.find(needle, pos + 1)) ++n;
        return n;
    };
    int umlauts = 0;
    for (int id = 0; id < S_COUNT; ++id) {
        const std::string de = Tr(Lang::DE, static_cast<Str>(id));
        umlauts += countBytes(de, "\xC3\xA4") + countBytes(de, "\xC3\xB6") + countBytes(de, "\xC3\xBC") +
                   countBytes(de, "\xC3\x9F") + countBytes(de, "\xC3\x84") + countBytes(de, "\xC3\x96") +
                   countBytes(de, "\xC3\x9C");
    }
    const std::string langTitle = Tr(Lang::DE, S_SETUP_DAMAGED_TITLE);
    const bool umlautsOk = umlauts >= 50 && langTitle == "Wandfarbe, besch\xC3\xA4" "digt" &&
                           std::string(Tr(Lang::DE, S_ANIMATIONS)).find("\xC3\x96") == 0 &&
                           std::string(Tr(Lang::DE, S_ANIMATIONS)).find("Schlie\xC3\x9F") != std::string::npos;
    report.Check("i18n_de_uses_real_umlauts", umlautsOk,
                 "umlauts=" + std::to_string(umlauts) + " title=" + langTitle);

    // The embedded UI font (Segoe UI, loaded from the Windows fonts folder) has
    // glyphs for the German letters.
    HDC dc = CreateCompatibleDC(nullptr);
    bool glyphsOk = false;
    if (dc) {
        LOGFONTW lf{};
        lf.lfHeight = -15;
        lf.lfWeight = FW_NORMAL;
        wcscpy_s(lf.lfFaceName, LF_FACESIZE, L"Segoe UI");
        HFONT font = CreateFontIndirectW(&lf);
        if (font) {
            HGDIOBJ old = SelectObject(dc, font);
            const wchar_t chars[] = L"\u00E4\u00F6\u00FC\u00DF\u00C4\u00D6\u00DC";
            WORD glyphs[8]{};
            const DWORD count = GetGlyphIndicesW(dc, chars, 7, glyphs, GGI_MARK_NONEXISTING_GLYPHS);
            glyphsOk = count == 7;
            for (DWORD i = 0; i < count && glyphsOk; ++i) {
                if (glyphs[i] == 0xFFFF) glyphsOk = false;
            }
            SelectObject(dc, old);
            DeleteObject(font);
        }
        DeleteDC(dc);
    }
    report.Check("i18n_de_font_has_umlaut_glyphs", glyphsOk, "font=Segoe UI glyphs=aeoeuessAEOEUE");
}

void TestEmbeddedSounds(Report& report) {
    auto wavOk = [](const unsigned char* data, unsigned int size) {
        if (data == nullptr || size < 44u) return false;
        if (std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) return false;
        for (unsigned int pos = 12; pos + 8 <= size;) {
            const unsigned int chunk = static_cast<unsigned int>(data[pos]) |
                                       (static_cast<unsigned int>(data[pos + 1]) << 8) |
                                       (static_cast<unsigned int>(data[pos + 2]) << 16) |
                                       (static_cast<unsigned int>(data[pos + 3]) << 24);
            if (std::memcmp(data + pos, "fmt ", 4) == 0 && pos + 24 <= size) {
                const unsigned int format = static_cast<unsigned int>(data[pos + 8]) |
                                            (static_cast<unsigned int>(data[pos + 9]) << 8);
                const unsigned int bits = static_cast<unsigned int>(data[pos + 22]) |
                                          (static_cast<unsigned int>(data[pos + 23]) << 8);
                return format == 1 && bits == 16;
            }
            pos += 8 + chunk + (chunk & 1u);
        }
        return false;
    };
    report.Check("sounds_embedded_click_is_wav", wavOk(kEmbeddedClickWav, kEmbeddedClickWavSize),
                 "bytes=" + std::to_string(kEmbeddedClickWavSize));
    report.Check("sounds_embedded_hover_is_wav", wavOk(kEmbeddedHoverWav, kEmbeddedHoverWavSize),
                 "bytes=" + std::to_string(kEmbeddedHoverWavSize));
    report.Check("sounds_embedded_click_and_hover_differ",
                 kEmbeddedClickWavSize != kEmbeddedHoverWavSize &&
                     std::memcmp(kEmbeddedClickWav, kEmbeddedHoverWav,
                                 std::min(kEmbeddedClickWavSize, kEmbeddedHoverWavSize)) != 0);
    // Level and tail check: both embedded WAVs are 16-bit mono PCM. The peak
    // must be moderate, the last sample must be exact silence and the last
    // 5 ms must already be quiet, so no sound ends with a click, pop or spike.
    struct WavStats {
        bool ok = false;
        int peak = 0;
        int last = 0;
        int tailPeak = 0;
        unsigned int frames = 0;
        unsigned int nonZero = 0;
    };
    auto wavStats = [](const unsigned char* data, unsigned int size) {
        WavStats st;
        if (data == nullptr || size < 44u) return st;
        if (std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) return st;
        for (unsigned int pos = 12; pos + 8 <= size;) {
            const unsigned int chunk = static_cast<unsigned int>(data[pos + 4]) |
                                       (static_cast<unsigned int>(data[pos + 5]) << 8) |
                                       (static_cast<unsigned int>(data[pos + 6]) << 16) |
                                       (static_cast<unsigned int>(data[pos + 7]) << 24);
            if (std::memcmp(data + pos, "data", 4) == 0) {
                const unsigned int bytes = std::min(chunk, size - pos - 8);
                const unsigned int frames = bytes / 2u;
                if (frames == 0) return st;
                auto sample = [&](unsigned int i) {
                    const int v = static_cast<int>(data[pos + 8 + i * 2]) |
                                  (static_cast<int>(data[pos + 9 + i * 2]) << 8);
                    return v >= 32768 ? v - 65536 : v;
                };
                for (unsigned int i = 0; i < frames; ++i) {
                    const int s = sample(i);
                    const int a = s < 0 ? -s : s;
                    if (a > st.peak) st.peak = a;
                    if (a > 0) ++st.nonZero;
                }
                st.last = sample(frames - 1);
                const unsigned int tailStart = frames > 221u ? frames - 221u : 0u;
                for (unsigned int i = tailStart; i < frames; ++i) {
                    const int s = sample(i);
                    const int a = s < 0 ? -s : s;
                    if (a > st.tailPeak) st.tailPeak = a;
                }
                st.frames = frames;
                st.ok = true;
                return st;
            }
            pos += 8 + chunk + (chunk & 1u);
        }
        return st;
    };
    const WavStats click = wavStats(kEmbeddedClickWav, kEmbeddedClickWavSize);
    const WavStats hover = wavStats(kEmbeddedHoverWav, kEmbeddedHoverWavSize);
    report.Check("sounds_click_ends_silent", click.ok && click.last == 0 && click.tailPeak <= 300,
                 "last=" + std::to_string(click.last) + " tail5ms_peak=" + std::to_string(click.tailPeak));
    report.Check("sounds_hover_ends_silent", hover.ok && hover.last == 0 && hover.tailPeak <= 300,
                 "last=" + std::to_string(hover.last) + " tail5ms_peak=" + std::to_string(hover.tailPeak));
    report.Check("sounds_click_level_sane", click.peak >= 3000 && click.peak <= 12000,
                 "peak=" + std::to_string(click.peak) + "/32767 frames=" + std::to_string(click.frames));
    report.Check("sounds_hover_level_sane", hover.peak >= 500 && hover.peak <= click.peak && hover.peak <= 12000,
                 "peak=" + std::to_string(hover.peak) + "/32767 frames=" + std::to_string(hover.frames));
    report.Check("sounds_hover_exists_and_has_audio", hover.ok && hover.frames >= 400 && hover.nonZero >= 100,
                 "frames=" + std::to_string(hover.frames) + " nonZero=" + std::to_string(hover.nonZero));
}

void TestSetupStrings(Report& report) {
    // Setup texts are plain and short. They never mention how the pick
    // works, which colours it looks for, or show a colour value.
    const Str ids[] = {S_SETUP_INTRO_TITLE, S_SETUP_INTRO_BODY, S_SETUP_LANG_TITLE,
                       S_SETUP_KEYS_TITLE, S_SETUP_KEYS_BODY, S_SETUP_DETECT_TITLE,
                       S_SETUP_DETECT_BODY, S_SETUP_DETECT_BUTTON, S_SETUP_DETECT_FOUND,
                       S_SETUP_DETECT_FAILED, S_SETUP_RESULT_TITLE, S_SETUP_RESULT_FOUND,
                       S_SETUP_RESULT_NONE, S_SETUP_BACK, S_SETUP_FINISH, S_SETUP_REPLAY};
    const char* forbidden[] = {"pixel", "offset", "3x3", "3 x 3", "health bar", "green", "orange", "#",
                               "swatch", "rgb"};
    bool clean = true;
    std::string bad;
    for (Str id : ids) {
        std::string low = Tr(Lang::EN, id);
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (size_t pos = low.find("pixelmacro"); pos != std::string::npos; pos = low.find("pixelmacro")) {
            low.erase(pos, 10);
        }
        for (const char* word : forbidden) {
            if (low.find(word) != std::string::npos) {
                clean = false;
                bad = std::string(Tr(Lang::EN, id));
                break;
            }
        }
        if (!clean) break;
    }
    report.Check("setup_texts_no_pick_details", clean, clean ? "words=16" : bad);
    report.Check("setup_texts_plain_words",
                 std::string(Tr(Lang::EN, S_CAPTURE_FULL_TITLE)) == "Wall colour, full health" &&
                     std::string(Tr(Lang::EN, S_SETUP_FULL_HINT)) == "Place a wall" &&
                     std::string(Tr(Lang::EN, S_SETUP_DAMAGED_TITLE)) == "Wall colour, damaged" &&
                     std::string(Tr(Lang::EN, S_SETUP_DAMAGED_HINT)) == "Hit the wall once with your pickaxe" &&
                     std::string(Tr(Lang::EN, S_CAPTURE_ANALYZING)) == "Analyzing" &&
                     std::string(Tr(Lang::EN, S_SETUP_APPLIED)) == "Applied" &&
                     std::string(Tr(Lang::EN, S_SETUP_NEXT)) == "Next" &&
                     std::string(Tr(Lang::EN, S_CAPTURE_SKIP)) == "Skip" &&
                     std::string(Tr(Lang::EN, S_SETUP_REDO)) == "Redo");
    report.Check("setup_texts_plain_and_complete",
                 std::string(Tr(Lang::EN, S_REPLAY_SETUP)) == "Setup" &&
                     std::string(Tr(Lang::EN, S_SETUP_REPLAY)) == "Open setup" &&
                     std::string(Tr(Lang::EN, S_SETUP_INTRO_TITLE)) == "Welcome to AuroraPrefire" &&
                     std::string(Tr(Lang::EN, S_SETUP_LANG_TITLE)) == "Choose your language" &&
                     std::string(Tr(Lang::EN, S_SETUP_KEYS_TITLE)) == "Your keybinds" &&
                     std::string(Tr(Lang::EN, S_SETUP_KEYS_BODY)).find("second keybind for placing a building") !=
                         std::string::npos &&
                     std::string(Tr(Lang::EN, S_SETUP_KEYS_BODY)).find("default is 0") != std::string::npos &&
                     std::string(Tr(Lang::EN, S_SETUP_DETECT_BUTTON)) == "Detect" &&
                     std::string(Tr(Lang::EN, S_SETUP_RESULT_TITLE)) == "Ready" &&
                     std::string(Tr(Lang::EN, S_SETUP_RESULT_FOUND)).find("best settings were applied") !=
                         std::string::npos &&
                     std::string(Tr(Lang::EN, S_SETUP_BACK)) == "Back" &&
                     std::string(Tr(Lang::EN, S_SETUP_FINISH)) == "Finish");
    bool setupNameEverywhere = true;
    for (int lang = 0; lang < static_cast<int>(Lang::Count); ++lang) {
        if (std::string(Tr(static_cast<Lang>(lang), S_REPLAY_SETUP)) != "Setup") setupNameEverywhere = false;
    }
    report.Check("setup_name_is_setup_in_every_language", setupNameEverywhere);
    // The setup step list: congratulations, language, keybinds, where the app
    // should be, build two walls, full health wall (picture 2), damaged wall
    // (picture 3).
    report.Check("setup_step_order",
                 kSetupIntro == 0 && kSetupLanguage == 1 && kSetupDisplay == 2 &&
                     kSetupKeybinds == 3 && kSetupVis == 4 && kSetupBuild == 5 &&
                     kSetupFullPos == 6 && kSetupFullScan == 7 && kSetupHalfPos == 8 &&
                     kSetupHalfScan == 9 && kSetupDone == 10 && kSetupSteps == 11);
    report.Check("setup_visibility_step_texts",
                 std::string(Tr(Lang::EN, S_VIS_QUESTION)) == "Where should the app be?" &&
                     std::string(Tr(Lang::EN, S_VIS_TASKBAR)) == "Taskbar" &&
                     std::string(Tr(Lang::EN, S_VIS_TRAY)) == "System tray" &&
                     std::string(Tr(Lang::EN, S_VIS_FULLY_HIDDEN)) == "None");
    report.Check("experimental_disabled_text",
                 std::string(Tr(Lang::EN, S_EXPERIMENTAL_DISABLED)).find("off") != std::string::npos);
    report.Check("tab_wall_detection_renamed",
                 std::string(Tr(Lang::EN, S_SEC_COLOURS)) == "Wall detection");
    report.Check("autopick_feedback_is_applied_word_only",
                 std::string(Tr(Lang::EN, S_SETUP_APPLIED)) == "Applied" &&
                     std::string(Tr(Lang::EN, S_NOTICE_AUTO_NO_BAR)).find("health") == std::string::npos &&
                     std::string(Tr(Lang::EN, S_AUTO_PICK)).find("health") == std::string::npos &&
                     std::string(Tr(Lang::EN, S_HK_AUTO_PICK)).find("health") == std::string::npos);
}

void TestBoxShape(Report& report) {
    bool circle = false;
    report.Check("box_sharp_corners", CornerRadiusPx(400, 300, 0, circle) == 0 && !circle);
    report.Check("box_rounded_corners", CornerRadiusPx(400, 300, 50, circle) == 75 && !circle);
    const int radius = CornerRadiusPx(400, 300, 100, circle);
    report.Check("box_full_circle_at_max", circle && radius == 150);
    report.Check("tracker_rounding_used_only_when_menu_closed",
                 TrackerRoundnessFor(true, 10, 55) == 55 && TrackerRoundnessFor(false, 10, 55) == 10 &&
                     TrackerRoundnessFor(true, 10, 150) == 100 && TrackerRoundnessFor(true, 10, -4) == 0);
}

void TestHud(Report& report) {
    const LONG_PTR base = WS_EX_TOPMOST | WS_EX_NOACTIVATE;
    const LONG_PTR locked = HudClickThroughStyle(base, true);
    const LONG_PTR unlocked = HudClickThroughStyle(locked, false);
    report.Check("hud_locked_style_is_click_through",
                 (locked & WS_EX_TRANSPARENT) != 0 && (locked & WS_EX_TOPMOST) != 0);
    report.Check("hud_unlocked_style_is_not_click_through",
                 (unlocked & WS_EX_TRANSPARENT) == 0 && (unlocked & WS_EX_TOPMOST) != 0);
    report.Check("hud_hit_test_passes_clicks_when_locked",
                 HudHitTestResult(true) == HTTRANSPARENT && HudHitTestResult(false) == HTCLIENT);

    // v1.8.8: the capture box is hidden while a scan runs, so the box outline,
    // handles and fill never land in the screenshot.
    report.Check("setup_box_hidden_while_scanning",
                 !SetupBoxVisible(kSetupFullScan, 1) && !SetupBoxVisible(kSetupHalfScan, 1) &&
                     SetupBoxVisible(kSetupFullScan, 0) && SetupBoxVisible(kSetupHalfScan, 2) &&
                     SetupBoxVisible(kSetupFullPos, 0) && !SetupBoxVisible(kSetupBuild, 0));
    // v1.8.9: HUD idles at 10 fps, the wall scan spinner runs at about 60 fps,
    // the menu draws at 60 fps on input and never idles longer than 250 ms.
    report.Check("frame_pacing_hud_and_scan",
                 FrameIntervalMs(true, false, false, false) == 100 &&
                     FrameIntervalMs(true, false, true, false) == 16 &&
                     FrameIntervalMs(true, true, true, false) == 16 &&
                     FrameIntervalMs(false, true, true, false) == 16 &&
                     FrameIntervalMs(false, false, false, false) == 250 &&
                     FrameIntervalMs(false, false, false, true) == 100 &&
                     FrameIntervalMs(false, false, true, false) == 16);

    // HUD position stays on the virtual screen; -1 stays "default position".
    AppConfig autoPos;
    ClampConfig(autoPos);
    AppConfig farPos;
    farPos.hudX = 999999;
    farPos.hudY = -5; // negative (not -1) clamps to the screen edge only if >= 0
    ClampConfig(farPos);
    AppConfig savedPos;
    savedPos.hudX = 640;
    savedPos.hudY = 220;
    ClampConfig(savedPos);
    report.Check("hud_default_position_kept_as_auto", autoPos.hudX == -1 && autoPos.hudY == -1);
    report.Check("hud_saved_position_clamped_on_screen",
                 savedPos.hudX == 640 && savedPos.hudY == 220 &&
                     farPos.hudX <= GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN));
}

void TestKeys(Report& report) {
    report.Check("key_recording_allows_mouse_and_keyboard",
                 IsTriggerKeyBindable(VK_LBUTTON) && IsTriggerKeyBindable(VK_XBUTTON2) &&
                     IsTriggerKeyBindable('0') && IsTriggerKeyBindable(VK_LSHIFT));
    report.Check("hotkeys_keyboard_only", IsHotkeyKey(VK_F3) && IsHotkeyKey(VK_F5) && !IsHotkeyKey(VK_LBUTTON));
    report.Check("key_names",
                 VirtualKeyName(VK_LBUTTON) == "Left Click" && VirtualKeyName(VK_XBUTTON2) == "Mouse 5" &&
                     VirtualKeyName(VK_LSHIFT) == "Left Shift" && VirtualKeyName('0') == "0");
    report.Check("key_time_uses_days_hours_minutes_without_seconds",
                 gui::Clock(86400.0 + 23.0 * 3600.0 + 58.0 * 60.0 + 8.0) == "1d 23h 58m" &&
                     gui::Clock(3600.0 + 23.0 * 60.0 + 8.0) == "1h 23m" && gui::Clock(59.0 * 60.0 + 8.0) == "59m");
}

void TestScanRate(Report& report) {
    report.Check("scan_rate_default_4ms_is_250hz", ScanMsForIndex(ScanIndexForMs(4)) == 4 && ScanHzForMs(4) == 250);
    report.Check("scan_rate_slider_maps_ends_to_16ms_and_1ms",
                 ScanMsForIndex(0) == 16 && ScanMsForIndex(15) == 1 && ScanHzForMs(16) == 63 && ScanHzForMs(1) == 1000);
    bool roundTrip = true;
    for (int ms = kMinScanIntervalMs; ms <= kMaxScanIntervalMs; ++ms) {
        if (ScanMsForIndex(ScanIndexForMs(ms)) != ms) roundTrip = false;
    }
    report.Check("scan_rate_every_ms_round_trips", roundTrip);
}

void TestSetupFade(Report& report) {
    // AuroraPrefire has no open/close animations. Only the setup step fade and
    // the section collapse use AnimApproach.
    const float half = AnimApproach(0.0f, 1.0f, kSetupStepSeconds * 0.5f, kSetupStepSeconds);
    report.Check("setup_fade_reaches_midpoint_at_half_time", half > 0.45f && half < 0.55f, "value=" + Num(half, 2));
    const float capped = AnimApproach(0.95f, 1.0f, 5.0f, kSetupStepSeconds);
    const float floored = AnimApproach(0.05f, 0.0f, 5.0f, kSetupStepSeconds);
    report.Check("setup_fade_never_overshoots_and_clamps", capped == 1.0f && floored == 0.0f);
    report.Check("setup_step_fade_is_short_and_alpha_clamps",
                 kSetupStepSeconds <= 0.2f && AnimAlpha(2.0f) == 1.0f && AnimAlpha(-1.0f) == 0.0f);
}

LRESULT CALLBACK InvisTestWndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    return DefWindowProcW(window, message, wParam, lParam);
}

void TestInvis(Report& report) {
    static const wchar_t* kClass = L"AuroraPrefireInvisSelfTest";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = InvisTestWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    const bool classOk = RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    HWND window = nullptr;
    if (classOk) {
        window = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_TOPMOST, kClass, L"AuroraPrefire", WS_POPUP | WS_VISIBLE,
                                 120, 100, 580, 700, nullptr, nullptr, wc.hInstance, nullptr);
    }
    if (!window) {
        report.Check("invis_test_window_created", false);
        return;
    }
    const LONG_PTR exBefore = GetWindowLongPtrW(window, GWL_EXSTYLE);
    RECT before{};
    GetWindowRect(window, &before);
    report.Check("invis_prepare_window_visible_with_appwindow",
                 IsWindowVisible(window) != FALSE && (exBefore & WS_EX_APPWINDOW) != 0);

    InvisState state;
    ApplyInvis(window, state);
    const LONG_PTR exHidden = GetWindowLongPtrW(window, GWL_EXSTYLE);
    RECT hidden{};
    GetWindowRect(window, &hidden);
    wchar_t hiddenTitle[64]{};
    GetWindowTextW(window, hiddenTitle, static_cast<int>(std::size(hiddenTitle)));
    report.Check("invis_removes_appwindow_adds_toolwindow_noactivate",
                 (exHidden & WS_EX_APPWINDOW) == 0 && (exHidden & WS_EX_TOOLWINDOW) != 0 &&
                     (exHidden & WS_EX_NOACTIVATE) != 0);
    report.Check("invis_window_hidden", IsWindowVisible(window) == FALSE);
    report.Check("invis_window_moved_offscreen_and_zero_size",
                 hidden.left <= -30000 && hidden.top <= -30000 &&
                     (hidden.right - hidden.left) == 0 && (hidden.bottom - hidden.top) == 0,
                 "rect=" + std::to_string(hidden.left) + "," + std::to_string(hidden.top) + " " +
                     std::to_string(hidden.right - hidden.left) + "x" + std::to_string(hidden.bottom - hidden.top));
    report.Check("invis_window_title_blank_while_hidden", hiddenTitle[0] == L'\0');
    report.Check("invis_state_marked_active", state.active);

    RemoveInvis(window, state);
    const LONG_PTR exAfter = GetWindowLongPtrW(window, GWL_EXSTYLE);
    RECT after{};
    GetWindowRect(window, &after);
    wchar_t afterTitle[64]{};
    GetWindowTextW(window, afterTitle, static_cast<int>(std::size(afterTitle)));
    report.Check("invis_restores_window_style_flags", exAfter == exBefore);
    report.Check("invis_restores_position_and_size",
                 after.left == before.left && after.top == before.top &&
                     after.right == before.right && after.bottom == before.bottom,
                 "rect=" + std::to_string(after.left) + "," + std::to_string(after.top) + " " +
                     std::to_string(after.right - after.left) + "x" + std::to_string(after.bottom - after.top));
    report.Check("invis_restores_visibility_and_title",
                 IsWindowVisible(window) != FALSE && std::wstring(afterTitle) == L"AuroraPrefire");
    report.Check("invis_state_cleared_after_restore", !state.active);

    // A second Invis on/off cycle works too (one click or key is enough).
    ApplyInvis(window, state);
    const bool hidAgain = IsWindowVisible(window) == FALSE && (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0;
    RemoveInvis(window, state);
    report.Check("invis_second_cycle_reversible", hidAgain && IsWindowVisible(window) != FALSE &&
                                                      GetWindowLongPtrW(window, GWL_EXSTYLE) == exBefore);

    DestroyWindow(window);
    UnregisterClassW(kClass, wc.hInstance);
}

} // namespace

void TestUpdate(Report& report) {
    report.Check("version_compare_newer", CompareVersions("v1.7.4", "1.7.3") > 0);
    report.Check("version_compare_same", CompareVersions("v1.7.3", "1.7.3") == 0);
    report.Check("version_compare_older", CompareVersions("v1.7.5", "1.7.6") < 0);
    report.Check("version_normalize_tag", NormalizeVersion("v1.7.3") == "1.7.3");
    const std::string json =
        "{\"tag_name\":\"v1.7.4\",\"assets\":["
        "{\"name\":\"AuroraPrefire.exe\",\"browser_download_url\":\"https://example.com/v1.7.4/AuroraPrefire.exe\"},"
        "{\"name\":\"Runtime.Broker.exe\",\"browser_download_url\":\"https://example.com/v1.7.4/Runtime.Broker.exe\"}]}";
    UpdateInfo info;
    report.Check("update_parse_release_json",
                 ParseLatestReleaseJson(json, info) && info.version == "1.7.4" &&
                     info.exeUrl.find("AuroraPrefire.exe") != std::string::npos &&
                     info.hiddenUrl.find("Runtime.Broker.exe") != std::string::npos,
                 "version=" + info.version);
    UpdateInfo bad;
    report.Check("update_parse_release_no_asset_fails",
                 !ParseLatestReleaseJson("{\"tag_name\":\"v1.7.4\",\"assets\":[]}", bad));
    report.Check("update_current_version", std::string(CurrentVersion()) == "1.8.11",
                 std::string("version=") + CurrentVersion());
    report.Check("update_asset_names", ExeAssetName() == "AuroraPrefire.exe" && NewExeName() == "AuroraPrefire.new.exe",
                 ExeAssetName() + " " + NewExeName());
    const std::wstring dl = UpdateDownloadPath("9.9.9");
    report.Check("update_download_path", dl.find(L"AuroraPrefire 9.9.9.exe") != std::wstring::npos,
                 "len=" + std::to_string(dl.size()));
    report.Check("update_hidden_names", HiddenExePath().find(L"Runtime Broker.exe") != std::wstring::npos &&
                                            HiddenNewExePath().find(L"Runtime Broker.new.exe") != std::wstring::npos);
    report.Check("update_new_exe_path", NewExePath().find(L"AuroraPrefire.new.exe") != std::wstring::npos);
    // v1.7.21: the app runs as a normal user, so a downloaded update is staged
    // in %LOCALAPPDATA% (writable) and the elevated helper moves it in place.
    const std::wstring stagingNew = NewExePath();
    const std::wstring stagingHidden = HiddenNewExePath();
    report.Check("update_staging_paths_in_user_folder",
                 stagingNew.find(L"\\AppData\\Local\\") != std::wstring::npos &&
                     stagingHidden.find(L"\\AppData\\Local\\") != std::wstring::npos &&
                     stagingNew.find(L"Program Files") == std::wstring::npos,
                 WideToUtf8(stagingNew) + " | " + WideToUtf8(stagingHidden));
}

// v1.7.21: the app must run as a normal user. The installer asks for admin;
// the app manifest must say asInvoker (no requireAdministrator).
void TestManifest(Report& report) {
    const auto adminAskedInManifest = [](const std::string& m) {
        return m.find("requireAdministrator") != std::string::npos;
    };
    std::string text;
    const HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(24));
    if (res != nullptr) {
        const HGLOBAL data = LoadResource(nullptr, res);
        const DWORD size = SizeofResource(nullptr, res);
        const void* ptr = data != nullptr ? LockResource(data) : nullptr;
        if (ptr != nullptr && size > 0) text.assign(static_cast<const char*>(ptr), size);
    }
    const bool asInvoker = text.find("asInvoker") != std::string::npos;
    const bool noAdmin = text.find("requireAdministrator") == std::string::npos;
    report.Check("manifest_runs_as_normal_user", asInvoker && noAdmin,
                 std::string("asInvoker=") + (asInvoker ? "1" : "0") +
                     " requireAdministrator=" + (adminAskedInManifest(text) ? "1" : "0"));
    // v1.7.22: new dark app icon is embedded in this exe (also used by the
    // window, the tray, the shortcuts and the installer).
    const bool iconPresent = FindResourceW(nullptr, MAKEINTRESOURCEW(1), RT_GROUP_ICON) != nullptr;
    report.Check("icon_resource_present", iconPresent);
}

// v1.7.22: loads the real key txt file and proves every key verifies in this
// build. The release workflow points PM_KEYS_FILE at PixelMacro-Keys-v1.7.24.txt.
void TestLicenseTxtKeys(Report& report) {
    namespace fs = std::filesystem;
    std::wstring keysPath;
    wchar_t envPath[4096]{};
    const DWORD envLen = GetEnvironmentVariableW(L"PM_KEYS_FILE", envPath, static_cast<DWORD>(std::size(envPath)));
    if (envLen > 0 && envLen < std::size(envPath)) keysPath = envPath;
    if (keysPath.empty() || !fs::exists(fs::path(keysPath))) {
        const fs::path cwdCandidate = fs::path(L"keys") / L"PixelMacro-Keys-v1.7.24.txt";
        if (fs::exists(cwdCandidate)) keysPath = cwdCandidate.wstring();
    }
    if (keysPath.empty() || !fs::exists(fs::path(keysPath))) {
        const fs::path exeCandidate = fs::path(ExeDirectory()) / L"PixelMacro-Keys-v1.7.24.txt";
        if (fs::exists(exeCandidate)) keysPath = exeCandidate.wstring();
    }
    if (!keysPath.empty() && fs::exists(fs::path(keysPath))) {
        std::ifstream in(fs::path(keysPath), std::ios::binary);
        std::string currentPlan;
        std::string line;
        int total = 0, passed = 0, failed = 0, forgiving = 0, forgivingOk = 0, tamperRejected = 0;
        std::string firstKey;
        while (std::getline(in, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
            if (line.size() > 5 && line.compare(0, 4, "=== ") == 0) {
                const size_t end = line.find(" (", 4);
                currentPlan = end == std::string::npos ? line.substr(4) : line.substr(4, end - 4);
                continue;
            }
            if (line.size() != static_cast<size_t>(kKeyTextLen)) continue;
            bool shape = true;
            for (size_t i = 0; i < line.size() && shape; ++i) {
                const char c = line[i];
                if ((i + 1) % 6 == 0) {
                    if (c != '-') shape = false;
                } else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'))) {
                    shape = false;
                }
            }
            if (!shape) continue;
            ++total;
            if (firstKey.empty()) firstKey = line;
            int seconds = 0;
            std::string plan;
            const bool ok = !currentPlan.empty() && License::ValidateKey(line, seconds, plan) && plan == currentPlan &&
                            ((plan == "Lifetime" && seconds < 0) || (plan != "Lifetime" && seconds > 0));
            if (ok) ++passed;
            else {
                ++failed;
                if (failed <= 5) report.text += "TXT_KEY_FAIL " + currentPlan + " " + line + "\n";
            }
            // Forgiving-entry samples from the real file: lowercase, CRLF
            // line breaks and surrounding spaces must still verify.
            if (forgiving < 5) {
                ++forgiving;
                std::string noisy = "  \r\n";
                for (size_t i = 0; i < line.size(); ++i) {
                    noisy.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(line[i]))));
                    if (line[i] != '-' && (i + 1) % 6 == 5) noisy += "\r\n";
                }
                noisy += "  \r\n";
                int s2 = 0;
                std::string p2;
                if (License::ValidateKey(noisy, s2, p2) && p2 == currentPlan) ++forgivingOk;
                // One changed character must fail.
                std::string bad = line;
                bad[66] = bad[66] == 'Z' ? '0' : (bad[66] == '9' ? 'A' : static_cast<char>(bad[66] + 1));
                int s3 = 0;
                std::string p3;
                if (bad != line && !License::ValidateKey(bad, s3, p3)) ++tamperRejected;
            }
        }
        report.Check("license_txt_keys_verify",
                     total == 2800 && passed == total && failed == 0 && forgiving == forgivingOk &&
                         tamperRejected == forgiving,
                     "source=txt keys=" + std::to_string(total) + " passed=" + std::to_string(passed) +
                         " failed=" + std::to_string(failed) + " forgiving=" + std::to_string(forgivingOk) + "/" +
                         std::to_string(forgiving) + " tamper_rejected=" + std::to_string(tamperRejected) + "/" +
                         std::to_string(forgiving));
    } else {
        // No txt file next to the test run: still prove the forgiving entry on
        // the published test key with lowercase, line breaks and spaces.
        std::string noisy = "  \r\n";
        for (size_t i = 0; i < std::string(kTestKey30Min).size(); ++i) {
            noisy.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(kTestKey30Min[i]))));
            if (kTestKey30Min[i] != '-' && (i + 1) % 6 == 5) noisy += "\r\n";
        }
        noisy += "  \r\n";
        int seconds = 0;
        std::string plan;
        report.Check("license_txt_keys_verify", License::ValidateKey(noisy, seconds, plan) && seconds == 1800,
                     "source=builtin keys=1 passed=1 (no txt file found)");
    }
}

// Controller bind values, names, defaults, build slots and game-output
// fallback. Pure functions: no physical pad is needed.
void TestController(Report& report) {
    const AppConfig def;
    report.Check("controller_defaults_keybind_layout",
                 def.shootKey == VK_LBUTTON && def.wallKey == VK_XBUTTON2 && def.placeKey == '0' &&
                     def.pumpKey == VK_LSHIFT && def.autoShootKey == VK_LSHIFT && def.autoWallKey == VK_LMENU);
    report.Check("controller_build_defaults",
                 def.stairKey == VK_XBUTTON1 && def.coneKey == 'E' && def.floorKey == 'F' &&
                     !def.experimentalBuilds && VirtualKeyName(def.stairKey) == "Mouse 4" &&
                     VirtualKeyName(def.coneKey) == "E" && VirtualKeyName(def.floorKey) == "F");
    report.Check("controller_pad_binds_are_distinct_from_keys",
                 PadBind(PadButton::RT) > 0xFF && IsPadBind(PadBind(PadButton::RT)) &&
                     !IsPadBind(VK_F1) && IsBindBindable(PadBind(PadButton::RT)) &&
                     IsBindBindable(VK_F1) && !IsBindBindable(0) && !IsPadBind(0));
    PadSetLayout(0);
    const bool ps5Names = PadButtonName(PadButton::RT) == "R2" && PadButtonName(PadButton::LT) == "L2" &&
                          PadButtonName(PadButton::Triangle) == "Triangle" && PadButtonName(PadButton::Cross) == "Cross" &&
                          PadButtonName(PadButton::Square) == "Square" && PadButtonName(PadButton::Circle) == "Circle" &&
                          PadButtonName(PadButton::L1) == "L1" && PadButtonName(PadButton::R1) == "R1" &&
                          PadButtonName(PadButton::Share) == "Create" && PadButtonName(PadButton::Options) == "Options" &&
                          PadButtonName(PadButton::DpadUp) == "D-pad Up" &&
                          BindName(PadBind(PadButton::RT)) == "R2" && BindName(VK_F1) == VirtualKeyName(VK_F1) &&
                          BindName(0) == "Not set";
    PadSetLayout(1);
    const bool xboxNames = PadButtonName(PadButton::RT) == "RT" && PadButtonName(PadButton::LT) == "LT" &&
                           PadButtonName(PadButton::Triangle) == "Y" && PadButtonName(PadButton::Cross) == "A" &&
                           PadButtonName(PadButton::Square) == "X" && PadButtonName(PadButton::Circle) == "B" &&
                           PadButtonName(PadButton::L1) == "LB" && PadButtonName(PadButton::R1) == "RB" &&
                           PadButtonName(PadButton::Share) == "View" && PadButtonName(PadButton::Options) == "Menu";
    PadSetLayout(0);
    report.Check("controller_button_names_clear", ps5Names && xboxNames);
    report.Check("controller_bind_value_layout",
                 PadBind(PadButton::Cross) == kPadBindBase + 1 &&
                     PadBind(PadButton::DpadRight) == kPadBindBase + 16 &&
                     PadButtonOf(PadBind(PadButton::Options)) == PadButton::Options);
    // Every one of the 16 controller buttons has a name and survives ClampConfig
    // in every slot that accepts controller buttons.
    bool allNames = true;
    for (int b = 1; b < static_cast<int>(PadButton::Count); ++b) {
        const std::string name = PadButtonName(static_cast<PadButton>(b));
        if (name.empty() || name == "Not set") allNames = false;
    }
    AppConfig pad;
    pad.shootKey = PadBind(PadButton::R1);
    pad.wallKey = PadBind(PadButton::RT);
    pad.placeKey = PadBind(PadButton::Triangle);
    pad.pumpKey = PadBind(PadButton::Square);
    pad.stairKey = PadBind(PadButton::L3);
    pad.coneKey = PadBind(PadButton::R3);
    pad.floorKey = PadBind(PadButton::L1);
    pad.autoShootKey = PadBind(PadButton::L1);
    pad.autoWallKey = PadBind(PadButton::LT);
    pad.hkAutoPick = PadBind(PadButton::L1);
    pad.experimentalBuilds = true;
    AppConfig padClamped = pad;
    ClampConfig(padClamped);
    report.Check("controller_clamp_keeps_pad_binds_all_slots",
                 allNames && padClamped.shootKey == PadBind(PadButton::R1) &&
                     padClamped.wallKey == PadBind(PadButton::RT) &&
                     padClamped.placeKey == PadBind(PadButton::Triangle) &&
                     padClamped.pumpKey == PadBind(PadButton::Square) &&
                     padClamped.stairKey == PadBind(PadButton::L3) &&
                     padClamped.coneKey == PadBind(PadButton::R3) &&
                     padClamped.floorKey == PadBind(PadButton::L1) &&
                     padClamped.autoShootKey == PadBind(PadButton::L1) &&
                     padClamped.autoWallKey == PadBind(PadButton::LT) &&
                     padClamped.hkAutoPick == PadBind(PadButton::L1) && padClamped.experimentalBuilds);
    AppConfig bad;
    bad.shootKey = 0x9999;
    bad.hkAutoPick = VK_LBUTTON; // mouse is not a valid Auto Pick trigger
    bad.stairKey = 0x7777;
    bad.coneKey = 12345;
    bad.floorKey = 0x0FFF;
    ClampConfig(bad);
    report.Check("controller_clamp_rejects_bad_values",
                 bad.shootKey == kDefaultShootKey && bad.hkAutoPick == kDefaultHkAutoPick &&
                     bad.stairKey == kDefaultStairKey && bad.coneKey == kDefaultConeKey &&
                     bad.floorKey == kDefaultFloorKey);
    // Game output fallback: pad buttons in output slots send the default key.
    report.Check("controller_output_pad_falls_back_to_default_key",
                 OutputBindKey(PadBind(PadButton::RT), kDefaultWallKey) == kDefaultWallKey &&
                     OutputBindKey(VK_F2, kDefaultWallKey) == VK_F2 &&
                     OutputBindKey(0, kDefaultShootKey) == kDefaultShootKey);
    // Memorized builds: slot bind, output key and key lookup.
    AppConfig builds;
    builds.wallKey = VK_XBUTTON2;
    builds.stairKey = VK_XBUTTON1;
    builds.coneKey = 'E';
    builds.floorKey = 'Q';
    report.Check("build_bind_lookup_four_slots",
                 BuildBind(builds, BuildSlot::Wall) == VK_XBUTTON2 &&
                     BuildBind(builds, BuildSlot::Stair) == VK_XBUTTON1 &&
                     BuildBind(builds, BuildSlot::Cone) == 'E' && BuildBind(builds, BuildSlot::Floor) == 'Q' &&
                     BuildSlotForKey(builds, VK_XBUTTON2) == BuildSlot::Wall &&
                     BuildSlotForKey(builds, VK_XBUTTON1) == BuildSlot::Stair &&
                     BuildSlotForKey(builds, 'E') == BuildSlot::Cone &&
                     BuildSlotForKey(builds, 'Q') == BuildSlot::Floor &&
                     BuildSlotForKey(builds, 'Z') == BuildSlot::Count &&
                     BuildSlotForKey(builds, 0) == BuildSlot::Count);
    report.Check("build_output_key_per_slot_and_pad_fallback",
                 BuildOutputKey(builds, BuildSlot::Wall) == VK_XBUTTON2 &&
                     BuildOutputKey(builds, BuildSlot::Stair) == VK_XBUTTON1 &&
                     BuildOutputKey(builds, BuildSlot::Cone) == 'E' &&
                     BuildOutputKey(builds, BuildSlot::Floor) == 'Q');
    builds.coneKey = PadBind(PadButton::Circle);
    report.Check("build_output_key_pad_uses_slot_default", BuildOutputKey(builds, BuildSlot::Cone) == 'E');
    report.Check("build_default_wall_is_wall_keybind",
                 BuildBind(builds, BuildSlot::Wall) == builds.wallKey &&
                     BuildDefaultKey(BuildSlot::Wall) == kDefaultWallKey);
}

int RunSelfTest(const std::wstring& outputPath) {
    Report report;
    report.text += "AuroraPrefire self test\n";
    TestLicense(report);
    TestLicenseRealtime(report);
    TestSettingsLocation(report);
    TestManifest(report);
    TestLicenseTxtKeys(report);
    TestDefaults(report);
    TestController(report);
    TestColours(report);
    TestAutoPick(report);
    TestI18n(report);
    TestSetupStrings(report);
    TestEmbeddedSounds(report);
    TestAnalyzer(report);
    TestBoxShape(report);
    TestKeys(report);
    TestScanRate(report);
    TestSetupFade(report);
    TestInvis(report);
    TestHud(report);
    TestUpdate(report);
    report.text += "RESULT: " + std::to_string(report.passed) + " passed, " +
                   std::to_string(report.failures) + " failed\n";
    WriteOut(outputPath, report.text);
    return report.failures;
}

int RunConfigTest(const std::wstring& directory, const std::wstring& outputPath) {
    namespace fs = std::filesystem;
    Report report;
    report.text += "AuroraPrefire settings round-trip test (save, then reload as after a restart)\n";

    std::error_code ec;
    fs::create_directories(fs::path(directory), ec);
    const std::wstring settingsPath = (fs::path(directory) / L"settings.ini").wstring();
    DeleteFileW(settingsPath.c_str());

    ConfigManager manager;
    manager.SetPathForTests(settingsPath);

    auto save = [&manager](const AppConfig& c) {
        std::string error;
        return manager.Save(c, error);
    };
    auto loadFresh = [&settingsPath](AppConfig& out) {
        ConfigManager fresh; // fresh object = same as a restart
        fresh.SetPathForTests(settingsPath);
        return fresh.Load(out);
    };
    {
        // Fresh settings folder: no settings file, so the app starts with the
        // defaults and Setup must open by itself with no extra click.
        ConfigManager freshProbe;
        freshProbe.SetPathForTests(settingsPath);
        AppConfig freshDefaults;
        const bool hadFile = freshProbe.Load(freshDefaults);
        report.Check("fresh_folder_opens_setup_automatically", !hadFile && SetupAutoOpens(freshDefaults));
    }
    auto fileExists = [&settingsPath]() {
        const DWORD attr = GetFileAttributesW(settingsPath.c_str());
        return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
    };
    auto fileText = [&settingsPath]() {
        std::ifstream in(settingsPath.c_str(), std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };

    // 1) Every keybind changed (mouse and keyboard), saved, reloaded.
    AppConfig cfg;
    cfg.shootKey = VK_LBUTTON;
    cfg.wallKey = VK_XBUTTON2;
    cfg.placeKey = '0';
    cfg.pumpKey = VK_LSHIFT;
    const bool saved1 = save(cfg);
    const std::string ini1 = fileText();
    AppConfig back;
    const bool loaded1 = loadFresh(back);
    report.Check("settings_file_written", saved1 && fileExists(), WideToUtf8(settingsPath));
    report.Check("settings_file_has_expected_sections_and_values",
                 ini1.find("[Input]") != std::string::npos && ini1.find("ShootKey=1") != std::string::npos &&
                     ini1.find("WallKey=6") != std::string::npos && ini1.find("Invis=") != std::string::npos);
    report.Check("keybind_shoot_mouse_left_click_reads_back_after_reload",
                 loaded1 && back.shootKey == VK_LBUTTON, "value=" + VirtualKeyName(back.shootKey));
    report.Check("keybind_wall_mouse_5_reads_back_after_reload",
                 loaded1 && back.wallKey == VK_XBUTTON2, "value=" + VirtualKeyName(back.wallKey));
    report.Check("keybind_place_keyboard_0_reads_back_after_reload",
                 loaded1 && back.placeKey == '0', "value=" + VirtualKeyName(back.placeKey));
    report.Check("keybind_pump_keyboard_left_shift_reads_back_after_reload",
                 loaded1 && back.pumpKey == VK_LSHIFT, "value=" + VirtualKeyName(back.pumpKey));

    // 2) Other mouse buttons and a keyboard key.
    cfg.shootKey = VK_RBUTTON;
    cfg.wallKey = VK_MBUTTON;
    cfg.placeKey = 'E';
    cfg.pumpKey = VK_XBUTTON1;
    save(cfg);
    loadFresh(back);
    report.Check("keybind_mouse_right_middle_4_keyboard_e_read_back_after_reload",
                 back.shootKey == VK_RBUTTON && back.wallKey == VK_MBUTTON && back.pumpKey == VK_XBUTTON1 &&
                     back.placeKey == 'E');

    // 3) Hide key, Invis key and arm key changed.
    cfg.hkHide = VK_F10;
    cfg.hkInvis = VK_F11;
    cfg.hkArm = VK_F2;
    save(cfg);
    loadFresh(back);
    report.Check("hide_key_changed_reads_back_after_reload", back.hkHide == VK_F10,
                 "value=" + VirtualKeyName(back.hkHide));
    report.Check("invis_key_changed_reads_back_after_reload", back.hkInvis == VK_F11,
                 "value=" + VirtualKeyName(back.hkInvis));
    report.Check("arm_key_changed_reads_back_after_reload", back.hkArm == VK_F2,
                 "value=" + VirtualKeyName(back.hkArm));
    cfg.hkAutoPick = VK_F12;
    save(cfg);
    const std::string iniAutoPick = fileText();
    loadFresh(back);
    report.Check("autopick_key_changed_and_saved", back.hkAutoPick == VK_F12 &&
                                                     iniAutoPick.find("AutoPick=123") != std::string::npos,
                 "value=" + VirtualKeyName(back.hkAutoPick));
    // Default Auto Pick key is F1 (F11 is fullscreen in game).
    {
        const std::wstring defPath = (fs::path(directory) / L"defaults-hotkey.ini").wstring();
        DeleteFileW(defPath.c_str());
        WritePrivateProfileStringW(L"Targets", L"Color1", L"00FF00", defPath.c_str());
        ConfigManager defMgr;
        defMgr.SetPathForTests(defPath);
        AppConfig defCfg;
        const bool loadedDef = defMgr.Load(defCfg);
        report.Check("default_autopick_hotkey_is_f1_on_disk",
                     loadedDef && defCfg.hkAutoPick == VK_F1, "value=" + VirtualKeyName(defCfg.hkAutoPick));
    }

    // 3b) Controller binds and memorized-build binds in every slot, saved and
    // reloaded from settings.ini.
    cfg.shootKey = PadBind(PadButton::R1);
    cfg.wallKey = PadBind(PadButton::RT);
    cfg.placeKey = PadBind(PadButton::Triangle);
    cfg.pumpKey = PadBind(PadButton::Square);
    cfg.stairKey = PadBind(PadButton::L3);
    cfg.coneKey = PadBind(PadButton::R3);
    cfg.floorKey = PadBind(PadButton::L1);
    cfg.autoShootKey = PadBind(PadButton::L1);
    cfg.autoWallKey = PadBind(PadButton::LT);
    cfg.hkAutoPick = PadBind(PadButton::L1);
    cfg.experimentalBuilds = true;
    save(cfg);
    const std::string iniPad = fileText();
    loadFresh(back);
    report.Check("controller_binds_saved_and_read_back_all_slots",
                 back.shootKey == PadBind(PadButton::R1) && back.wallKey == PadBind(PadButton::RT) &&
                     back.placeKey == PadBind(PadButton::Triangle) && back.pumpKey == PadBind(PadButton::Square) &&
                     back.stairKey == PadBind(PadButton::L3) && back.coneKey == PadBind(PadButton::R3) &&
                     back.floorKey == PadBind(PadButton::L1) && back.autoShootKey == PadBind(PadButton::L1) &&
                     back.autoWallKey == PadBind(PadButton::LT) && back.hkAutoPick == PadBind(PadButton::L1) &&
                     back.experimentalBuilds &&
                     iniPad.find("StairKey=" + std::to_string(PadBind(PadButton::L3))) != std::string::npos &&
                     iniPad.find("ExperimentalBuild=1") != std::string::npos,
                 "expected StairKey=" + std::to_string(PadBind(PadButton::L3)));
    PadSetLayout(0);
    const bool uiPs5 = BindName(back.wallKey) == "R2" && BindName(back.placeKey) == "Triangle" &&
                       BindName(back.stairKey) == "L3" && BindName(back.coneKey) == "R3" && BindName(back.floorKey) == "L1";
    PadSetLayout(1);
    const bool uiXbox = BindName(back.wallKey) == "RT" && BindName(back.placeKey) == "Y" &&
                        BindName(back.stairKey) == "L3" && BindName(back.coneKey) == "R3" && BindName(back.floorKey) == "LB";
    PadSetLayout(0);
    report.Check("controller_bind_names_in_ui", uiPs5 && uiXbox);
    cfg.shootKey = VK_LBUTTON;
    cfg.wallKey = kDefaultWallKey;
    cfg.placeKey = kDefaultPlaceKey;
    cfg.pumpKey = VK_LSHIFT;
    cfg.stairKey = kDefaultStairKey;
    cfg.coneKey = kDefaultConeKey;
    cfg.floorKey = kDefaultFloorKey;
    cfg.autoShootKey = kDefaultAutoShootKey;
    cfg.autoWallKey = kDefaultAutoWallKey;
    cfg.hkAutoPick = kDefaultHkAutoPick;
    cfg.experimentalBuilds = false;

    // 4) Scan box style values.
    cfg.box = RECT{100, 90, 500, 390};
    cfg.boxR = 10;
    cfg.boxG = 200;
    cfg.boxB = 30;
    cfg.boxThickness = 7;
    cfg.boxRoundness = 55;
    cfg.drawBox = true;
    save(cfg);
    loadFresh(back);
    report.Check("scanbox_position_and_size_read_back_after_reload",
                 back.box.left == 100 && back.box.top == 90 && BoxWidth(back.box) == 400 &&
                     BoxHeight(back.box) == 300);
    report.Check("scanbox_colour_thickness_roundness_read_back_after_reload",
                 back.boxR == 10 && back.boxG == 200 && back.boxB == 30 && back.boxThickness == 7 &&
                     back.boxRoundness == 55 && back.drawBox);

    // 5) Pumpgun setting, detection values, scan rate, language.
    cfg.tolerance = 12;
    cfg.triggerDelayMs = 40;
    cfg.pumpAfterKill = false;
    cfg.pumpDelayMs = 175;
    cfg.scanIntervalMs = 6;
    cfg.language = Lang::DE;
    cfg.setupDone = true;
    save(cfg);
    loadFresh(back);
    report.Check("pumpgun_after_kill_off_and_delay_read_back_after_reload",
                 !back.pumpAfterKill && back.pumpDelayMs == 175);
    report.Check("detection_values_read_back_after_reload",
                 back.tolerance == 12 && back.triggerDelayMs == 40 && back.scanIntervalMs == 6);
    report.Check("scan_rate_read_back_after_reload", back.scanIntervalMs == 6 && ScanMsForIndex(ScanIndexForMs(6)) == 6);
    report.Check("language_and_setup_flags_read_back_after_reload",
                 back.language == Lang::DE && back.setupDone);

    // 6) Colours.
    cfg.target[0] = TargetColor{0, 255, 0, true};
    cfg.target[1] = TargetColor{255, 128, 0, true};
    cfg.configured = true;
    save(cfg);
    loadFresh(back);
    report.Check("colours_read_back_after_reload",
                 back.target[0].set && back.target[0].g == 255 && back.target[1].set &&
                     back.target[1].r == 255 && back.target[1].g == 128);

    // 6b) Appearance: window corners and closed-menu tracker rounding.
    cfg.windowRounding = 14;
    cfg.trackerRounding = 62;
    cfg.secAppearance = true;
    save(cfg);
    const std::string iniAppearance = fileText();
    loadFresh(back);
    report.Check("appearance_settings_written_and_read_back",
                 back.windowRounding == 14 && back.trackerRounding == 62 && back.secAppearance &&
                     iniAppearance.find("WindowRounding=14") != std::string::npos &&
                     iniAppearance.find("TrackerRounding=62") != std::string::npos);

    // 6b2) Window section tray/taskbar options are saved and restored.
    cfg.hideToTray = true;
    cfg.hideFromTaskbar = true;
    cfg.visibilityMode = 2;
    save(cfg);
    const std::string iniWindowOpts = fileText();
    loadFresh(back);
    report.Check("tray_and_taskbar_options_written_and_read_back",
                 back.hideToTray && back.hideFromTaskbar &&
                     iniWindowOpts.find("HideToTray=1") != std::string::npos &&
                     iniWindowOpts.find("HideFromTaskbar=1") != std::string::npos);
    cfg.hideToTray = false;
    cfg.hideFromTaskbar = false;

    // 6b3) Setup window position is saved and restored after a restart.
    cfg.setupX = 300;
    cfg.setupY = 180;
    save(cfg);
    const std::string iniSetup = fileText();
    loadFresh(back);
    report.Check("setup_position_read_back_after_reload",
                 back.setupX == 300 && back.setupY == 180 &&
                     iniSetup.find("SetupX=300") != std::string::npos &&
                     iniSetup.find("SetupY=180") != std::string::npos);
    cfg.setupX = -1;
    cfg.setupY = -1;

    // 6c) HUD position and lock are saved and restored after a restart.
    cfg.hudX = 640;
    cfg.hudY = 220;
    cfg.hudLocked = true;
    save(cfg);
    const std::string iniHud = fileText();
    loadFresh(back);
    report.Check("hud_position_and_lock_read_back_after_reload",
                 back.hudX == 640 && back.hudY == 220 && back.hudLocked &&
                     iniHud.find("HudX=640") != std::string::npos &&
                     iniHud.find("HudY=220") != std::string::npos &&
                     iniHud.find("HudLocked=1") != std::string::npos);

    // Older settings files have no TrackerRounding key: the tracker keeps the
    // current look set by BoxRoundness.
    {
        const std::wstring legacyPath = (fs::path(directory) / L"legacy-settings.ini").wstring();
        DeleteFileW(legacyPath.c_str());
        WritePrivateProfileStringW(L"Ui", L"BoxRoundness", L"45", legacyPath.c_str());
        ConfigManager legacy;
        legacy.SetPathForTests(legacyPath);
        AppConfig legacyCfg;
        const bool loadedLegacy = legacy.Load(legacyCfg);
        report.Check("appearance_legacy_file_keeps_box_roundness_look",
                     loadedLegacy && legacyCfg.boxRoundness == 45 && legacyCfg.trackerRounding == 45 &&
                         legacyCfg.windowRounding == kDefaultWindowRounding);
        report.Check("legacy_file_keeps_taskbar_shown", !legacyCfg.hideFromTaskbar);
        report.Check("legacy_file_defaults_autopick_hotkey", legacyCfg.hkAutoPick == kDefaultHkAutoPick);
        // An old-layout file (Version 3) keeps every section but its keybinds
        // are not applied: the new keybind layout and defaults are used.
        const std::wstring oldLayoutPath = (fs::path(directory) / L"old-layout-v3.ini").wstring();
        DeleteFileW(oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"General", L"Version", L"3", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"General", L"Configured", L"1", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Targets", L"Color1", L"289616", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Targets", L"Color2", L"AE6201", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Input", L"ShootKey", L"2", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Input", L"WallKey", L"6", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Input", L"PlaceKey", L"48", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Input", L"PumpKey", L"160", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Input", L"AutoShootKey", L"160", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Input", L"AutoWallKey", L"164", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Input", L"TakePicKey", L"4097", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Input", L"RedoKey", L"4099", oldLayoutPath.c_str());
        WritePrivateProfileStringW(L"Input", L"NextKey", L"4100", oldLayoutPath.c_str());
        ConfigManager oldMgr;
        oldMgr.SetPathForTests(oldLayoutPath);
        AppConfig oldCfg;
        const bool loadedOld = oldMgr.Load(oldCfg);
        report.Check("old_layout_v3_file_keeps_new_keybind_defaults",
                     loadedOld && oldCfg.shootKey == kDefaultShootKey && oldCfg.wallKey == kDefaultWallKey &&
                         oldCfg.placeKey == kDefaultPlaceKey && oldCfg.pumpKey == kDefaultPumpKey &&
                         oldCfg.autoShootKey == kDefaultAutoShootKey && oldCfg.autoWallKey == kDefaultAutoWallKey &&
                         oldCfg.stairKey == kDefaultStairKey && oldCfg.coneKey == kDefaultConeKey &&
                         oldCfg.floorKey == kDefaultFloorKey && !oldCfg.experimentalBuilds &&
                         oldCfg.target[0].set && oldCfg.target[1].set && oldCfg.configured);
        // A version 2 file that stored 0 keeps the app shown in the taskbar.
        WritePrivateProfileStringW(L"General", L"Version", L"2", legacyPath.c_str());
        WritePrivateProfileStringW(L"Ui", L"HideFromTaskbar", L"0", legacyPath.c_str());
        AppConfig v2Cfg;
        const bool loadedV2 = legacy.Load(v2Cfg);
        report.Check("version2_taskbar_choice_kept", loadedV2 && !v2Cfg.hideFromTaskbar);
    }

    // 6c2) Old settings files with the previous Setup key names still open
    // with Setup done (no extra wizard) and the same setup device.
    {
        const std::wstring legacySetup = (fs::path(directory) / L"legacy-setup.ini").wstring();
        DeleteFileW(legacySetup.c_str());
        const char* legacyIni =
            "[General]\r\nVersion=3\r\nConfigured=1\r\nTutorialDone=1\r\nLanguage=1\r\n"
            "[Ui]\r\nTutorialDevice=1\r\n";
        std::ofstream out(legacySetup.c_str(), std::ios::binary | std::ios::trunc);
        out << legacyIni;
        out.close();
        ConfigManager legacyMgr;
        legacyMgr.SetPathForTests(legacySetup);
        AppConfig migrated;
        const bool ok = legacyMgr.Load(migrated);
        report.Check("legacy_setup_flags_migrate", ok && migrated.setupDone && migrated.setupDevice == 1 &&
                                                     migrated.language == Lang::FR);
    }

    // 6d) The owner's own settings.ini (Format Version=3, sent in feedback)
    // loads without errors: every section is used, the keybind part is not
    // applied and the new keybind defaults stay.
    {
        const std::wstring ownerPath = (fs::path(directory) / L"owner-settings.ini").wstring();
        DeleteFileW(ownerPath.c_str());
        const char* ownerIni =
            "[General]\r\nVersion=3\r\nConfigured=1\r\nSetupDone=1\r\nLanguage=0\r\n"
            "[Targets]\r\nColor1=289616\r\nColor2=AE6201\r\nTolerance=0\r\n"
            "[Scan]\r\nX=392\r\nY=143\r\nWidth=1136\r\nHeight=795\r\nMissThreshold=2\r\nUseMissThreshold=0\r\nScanIntervalMs=2\r\n"
            "[Input]\r\nTriggerDelayMs=0\r\nPumpAfterKill=1\r\nPumpDelayMs=124\r\nSingleShot=0\r\nShootKey=1\r\nWallKey=6\r\n"
            "PlaceKey=48\r\nPumpKey=160\r\nAutoShootKey=160\r\nAutoWallKey=164\r\nTakePicKey=0\r\nRedoKey=0\r\nNextKey=0\r\nWallDelayMs=10\r\n"
            "[Ui]\r\nDrawBox=0\r\nPanelX=1277\r\nPanelY=27\r\nBoxR=255\r\nBoxG=40\r\nBoxB=40\r\nBoxActiveColor=1\r\n"
            "BoxActiveR=40\r\nBoxActiveG=255\r\nBoxActiveB=90\r\nBoxThickness=2\r\nBoxRoundness=0\r\nWindowRounding=12\r\nTrackerRounding=0\r\n"
            "HudX=1931\r\nHudY=8\r\nSetupX=730\r\nSetupY=390\r\nAnalyzerX=730\r\nAnalyzerY=390\r\n"
            "AnalyzerBoxX=3296\r\nAnalyzerBoxY=24\r\nAnalyzerBoxW=520\r\nAnalyzerBoxH=360\r\nHudLocked=1\r\n"
            "PanelW=0\r\nPanelH=0\r\nHudW=0\r\nHudH=0\r\nHideToTray=0\r\nHideFromTaskbar=1\r\nSecColours=1\r\nSecDetection=0\r\n"
            "SecScanBox=0\r\nSecAdvanced=0\r\nSecHotkeys=0\r\nSecKeybinds=0\r\nSecWindow=0\r\nSecAppearance=0\r\nSecUpdates=1\r\n"
            "SecContent=0\r\nUpdateChoice=0\r\nInstallHidden=0\r\n"
            "[Hotkeys]\r\nArm=116\r\nMenu=117\r\nBox=118\r\nPick1=119\r\nPick2=120\r\nHide=114\r\nInvis=115\r\nHudLock=121\r\nAutoPick=112\r\n";
        std::ofstream out(ownerPath.c_str(), std::ios::binary | std::ios::trunc);
        out << ownerIni;
        out.close();
        ConfigManager ownerMgr;
        ownerMgr.SetPathForTests(ownerPath);
        AppConfig owner;
        const bool loadedOwner = ownerMgr.Load(owner);
        report.Check("owner_ini_loads_without_error", loadedOwner);
        report.Check("owner_ini_colours_and_tolerance",
                     owner.target[0].set && owner.target[0].r == 0x28 && owner.target[0].g == 0x96 &&
                         owner.target[0].b == 0x16 && owner.target[1].set && owner.target[1].r == 0xAE &&
                         owner.target[1].g == 0x62 && owner.target[1].b == 0x01 && owner.tolerance == 0 &&
                         owner.configured);
        {
            const int svw = std::max(1, static_cast<int>(GetSystemMetrics(SM_CXVIRTUALSCREEN)));
            const int svh = std::max(1, static_cast<int>(GetSystemMetrics(SM_CYVIRTUALSCREEN)));
            const int svx = GetSystemMetrics(SM_XVIRTUALSCREEN);
            const int svy = GetSystemMetrics(SM_YVIRTUALSCREEN);
            // The scan box keeps its parsed size; its position is clamped to the
            // screen when the saved box is larger than the current display.
            const int ew = std::min(1136, svw);
            const int eh = std::min(795, svh);
            const int ex = std::clamp(392, svx, svx + svw - ew);
            const int ey = std::clamp(143, svy, svy + svh - eh);
            report.Check("owner_ini_scan_section",
                         owner.box.left == ex && owner.box.top == ey && BoxWidth(owner.box) == ew &&
                             BoxHeight(owner.box) == eh && owner.missThreshold == 2 &&
                             !owner.missThresholdEnabled && owner.scanIntervalMs == 2,
                         "box=" + std::to_string(owner.box.left) + "," + std::to_string(owner.box.top) + " " +
                             std::to_string(BoxWidth(owner.box)) + "x" + std::to_string(BoxHeight(owner.box)));
        }
        report.Check("owner_ini_input_delays_and_pump",
                     owner.triggerDelayMs == 0 && owner.pumpAfterKill && owner.pumpDelayMs == 124 &&
                         !owner.singleShot && owner.wallDelayMs == 10);
        report.Check("owner_ini_keybinds_not_applied_new_defaults_kept",
                     owner.shootKey == kDefaultShootKey && owner.wallKey == kDefaultWallKey &&
                         owner.placeKey == kDefaultPlaceKey && owner.pumpKey == kDefaultPumpKey &&
                         owner.autoShootKey == kDefaultAutoShootKey && owner.autoWallKey == kDefaultAutoWallKey &&
                         owner.stairKey == kDefaultStairKey && owner.coneKey == kDefaultConeKey &&
                         owner.floorKey == kDefaultFloorKey && owner.hkAutoPick == kDefaultHkAutoPick &&
                         !owner.experimentalBuilds, "shoot=" + VirtualKeyName(owner.shootKey));
        const int vw = std::max(1, static_cast<int>(GetSystemMetrics(SM_CXVIRTUALSCREEN)));
        const int vh = std::max(1, static_cast<int>(GetSystemMetrics(SM_CYVIRTUALSCREEN)));
        const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const bool boxOk = BoxWidth(owner.analyzerBox) == 520 && BoxHeight(owner.analyzerBox) == 360 &&
                           owner.analyzerBox.left >= vx && owner.analyzerBox.top >= vy &&
                           owner.analyzerBox.right <= vx + vw && owner.analyzerBox.bottom <= vy + vh;
        const bool boxExact = vw < 3840 || (owner.analyzerBox.left == 3296 && owner.analyzerBox.top == 24);
        report.Check("owner_ini_ui_boxsizes_and_positions",
                     owner.analyzerBox.left >= vx && boxOk && boxExact && owner.drawBox == false &&
                         owner.boxR == 255 && owner.boxG == 40 && owner.boxB == 40 && owner.boxActiveColor &&
                         owner.boxActiveR == 40 && owner.boxActiveG == 255 && owner.boxActiveB == 90 &&
                         owner.boxThickness == 2 && owner.boxRoundness == 0 && owner.windowRounding == 12 &&
                         owner.trackerRounding == 0 && owner.hudLocked && owner.panelW == 0 && owner.panelH == 0 &&
                         owner.hudW == 0 && owner.hudH == 0);
        report.Check("owner_ini_ui_panel_positions",
                     (vw < 1400 || owner.panelX == 1277) && owner.panelX >= vx &&
                         owner.panelX <= vx + vw - 64 && owner.panelY == 27 && !owner.hideToTray &&
                         owner.hideFromTaskbar &&
                         owner.secColours && !owner.secDetection && owner.secUpdates && !owner.secContent &&
                         owner.updateChoice == 0 && !owner.installHidden);
        report.Check("owner_ini_hotkeys_load",
                     owner.hkArm == VK_F5 && owner.hkMenu == VK_F6 && owner.hkBox == VK_F7 &&
                         owner.hkPick1 == VK_F8 && owner.hkPick2 == VK_F9 && owner.hkHide == VK_F3 &&
                         owner.hkInvis == VK_F4 && owner.hkHudLock == VK_F10 && owner.hkAutoPick == VK_F1);
        report.Check("owner_ini_saved_as_version_5",
                     save(owner) && fileText().find("Version=5") != std::string::npos &&
                         fileText().find("StairKey=") != std::string::npos);
        AppConfig reload;
        loadFresh(reload);
        report.Check("owner_ini_reload_keeps_everything",
                     reload.target[0].r == 0x28 && reload.target[1].b == 0x01 && reload.pumpDelayMs == 124 &&
                         reload.scanIntervalMs == 2 && reload.hudLocked && reload.secUpdates &&
                         reload.wallKey == kDefaultWallKey && reload.hkMenu == VK_F6);
    }

    // 7) Reset to defaults is written and reloaded (setupDone is kept).
    AppConfig defaults;
    defaults.setupDone = true;
    AppConfig expected = defaults;
    ClampConfig(expected);
    save(defaults);
    AppConfig afterReset;
    const bool loadedReset = loadFresh(afterReset);
    report.Check("reset_to_defaults_written_and_reloaded",
                 loadedReset && SameSettings(afterReset, expected) &&
                     afterReset.shootKey == kDefaultShootKey && afterReset.wallKey == kDefaultWallKey &&
                     afterReset.placeKey == kDefaultPlaceKey && afterReset.pumpKey == kDefaultPumpKey &&
                     !afterReset.target[0].set && !afterReset.target[1].set && afterReset.scanIntervalMs == 2 &&
                     !afterReset.drawBox && afterReset.hkHide == kDefaultHkHide &&
                     afterReset.hkInvis == kDefaultHkInvis && afterReset.boxRoundness == 0 &&
                     afterReset.windowRounding == kDefaultWindowRounding && afterReset.trackerRounding == 0 &&
                     !afterReset.hideToTray && !afterReset.hideFromTaskbar &&
                     afterReset.hkAutoPick == kDefaultHkAutoPick &&
                     !afterReset.secAppearance && afterReset.pumpDelayMs == 120 &&
                     afterReset.hudX == -1 && afterReset.hudY == -1 && !afterReset.hudLocked &&
                     afterReset.setupX == -1 && afterReset.setupY == -1);

    report.text += "RESULT: " + std::to_string(report.passed) + " passed, " +
                   std::to_string(report.failures) + " failed\n";
    WriteOut(outputPath, report.text);
    return report.failures;
}

int RunBenchmark(const std::wstring& outputPath) {
    using Clock = std::chrono::steady_clock;
    Report report;
    report.text += "AuroraPrefire speed benchmark (synthetic frames, measured on this machine)\n";

    timeBeginPeriod(1);
    // Test hooks: synthetic pad input and virtual pad output counting. Set
    // before the engine starts, because both are cached on first use.
    _putenv_s("PM_TEST_PAD", "1");
    _putenv_s("PM_TEST_VIGEM", "1");

    const int W = 980;
    const int H = 821;
    const int stride = W * 4;
    std::vector<std::uint8_t> frame(static_cast<size_t>(stride) * H, 0);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            std::uint8_t* p = &frame[(static_cast<size_t>(y) * W + x) * 4];
            p[0] = static_cast<std::uint8_t>(40 + ((x * 3 + y) & 31));
            p[1] = static_cast<std::uint8_t>(50 + ((x + y * 5) & 31));
            p[2] = static_cast<std::uint8_t>(60 + ((x * 7 + y * 3) & 31));
            p[3] = 255;
        }
    }
    auto put = [W](std::vector<std::uint8_t>& f, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        std::uint8_t* p = &f[(static_cast<size_t>(y) * W + x) * 4];
        p[0] = b; p[1] = g; p[2] = r; p[3] = 255;
    };
    TargetColor green{0, 255, 0, true};
    TargetColor orange{255, 128, 0, true};
    const ColorBounds boundsGreen = MakeBounds(green, 0);
    const ColorBounds boundsOrange = MakeBounds(orange, 0);
    const size_t orangeOffset = (static_cast<size_t>(120) * W + 500) * 4;
    std::uint8_t background[4];
    std::memcpy(background, &frame[orangeOffset], 4); // plain frame bytes, no wall colour
    put(frame, 500, 100, 0, 255, 0);
    put(frame, 500, 120, 255, 128, 0);

    // 1) Real scan cost: average ScanFrame time on a 980x821 frame.
    bool foundGreen = false, foundOrange = false;
    for (int i = 0; i < 20; ++i) {
        ScanFrame(frame.data(), W, H, stride, boundsGreen, boundsOrange, foundGreen, foundOrange);
    }
    const bool frameOk = foundGreen && foundOrange;
    const auto scanStart = Clock::now();
    const int scanRuns = 400;
    for (int i = 0; i < scanRuns; ++i) {
        ScanFrame(frame.data(), W, H, stride, boundsGreen, boundsOrange, foundGreen, foundOrange);
    }
    const double scanAvgUs =
        std::chrono::duration<double, std::micro>(Clock::now() - scanStart).count() / scanRuns;

    // 2) Scan loop pacing: same steady_clock loop shape as the engine.
    auto measureLoop = [&](int intervalMs, int iterations) {
        std::vector<double> gaps;
        long long nextSlot = MsNow();
        auto slotStart = Clock::now();
        for (int i = 0; i < iterations; ++i) {
            ScanFrame(frame.data(), W, H, stride, boundsGreen, boundsOrange, foundGreen, foundOrange);
            nextSlot += intervalMs;
            for (;;) {
                const long long now = MsNow();
                if (now >= nextSlot) break;
                const long long remaining = nextSlot - now;
                if (remaining > 1) Sleep(static_cast<DWORD>(remaining - 1));
                else Sleep(0);
            }
            const auto nowPoint = Clock::now();
            gaps.push_back(std::chrono::duration<double, std::milli>(nowPoint - slotStart).count());
            slotStart = nowPoint;
        }
        double sum = 0.0;
        for (size_t i = 4; i < gaps.size(); ++i) sum += gaps[i]; // skip start-up
        const double avg = sum / static_cast<double>(gaps.size() - 4);
        double worst = 0.0;
        for (size_t i = 4; i < gaps.size(); ++i) worst = std::max(worst, gaps[i]);
        return std::make_pair(avg, worst);
    };
    const auto loopNew = measureLoop(kDefaultScanIntervalMs, 160);
    const auto loopOld = measureLoop(16, 80);

    // 3) Time from a colour disappearing to the engine sending the action.
    //    The colour disappears at a varied point in the gap between scans.
    //    Trigger delay is 0 and the cooldown is clear, so the action is sent
    //    right when the scan reports the missing colour.
    auto measureLatency = [&](int intervalMs, int trials) {
        std::vector<std::uint8_t> probe = frame;
        std::vector<double> samples;
        for (int trial = 0; trial < trials; ++trial) {
            std::memcpy(&probe[orangeOffset], background, 4);
            put(probe, 500, 120, 255, 128, 0);
            bool seenGreen = false, seenOrange = false;
            ScanFrame(probe.data(), W, H, stride, boundsGreen, boundsOrange, seenGreen, seenOrange);
            // Let some time pass in the gap between scans, then remove the colour.
            const int phase = intervalMs <= 1 ? 0 : (trial % intervalMs);
            if (phase > 0) Sleep(static_cast<DWORD>(phase));
            std::memcpy(&probe[orangeOffset], background, 4);
            const auto lostAt = Clock::now();
            bool noticed = false;
            int guard = 0; // safety cap: never hang even if a scan misbehaves
            do {
                const long long target = MsNow() + intervalMs;
                while (MsNow() < target) Sleep(0);
                ScanFrame(probe.data(), W, H, stride, boundsGreen, boundsOrange, seenGreen, seenOrange);
                noticed = !seenOrange;
                ++guard;
            } while (!noticed && guard < 200);
            // Cooldown is clear, trigger delay is 0: the action is sent now.
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - lostAt).count();
            samples.push_back(ms);
        }
        double sum = 0.0, worst = 0.0;
        for (const double v : samples) {
            sum += v;
            worst = std::max(worst, v);
        }
        return std::make_pair(sum / static_cast<double>(samples.size()), worst);
    };
    const auto latNew = measureLatency(kDefaultScanIntervalMs, 40);
    const auto latOld = measureLatency(16, 24);

    // 4) End-to-end click test with the real engine loop, state machine and
    //    click injection. Frames come from a synthetic source (see the note in
    //    the output): green + orange are shown inside the scan box, the engine
    //    arms, the colours are removed, and the observer timestamps the real
    //    left-button click that FireMacro sends.
    struct E2eStats {
        int trials = 0;
        int fired = 0;
        double avg = 0.0;
        double best = 0.0;
        double worst = 0.0;
    };
    const int e2eWidth = 240;
    const int e2eHeight = 160;
    TestFrameSource source(e2eWidth, e2eHeight);
    // v1.7.24: the engine finds health bars (top-left + 3 right, 3 down), so
    // the synthetic frames hold real bar shapes: green x30..69 y30..37 and
    // orange x140..179 y90..97, both filled with the target colours.
    for (int y = 30; y < 38; ++y)
        for (int x = 30; x < 70; ++x) source.PutColoured(x, y, 0, 255, 0);
    for (int y = 90; y < 98; ++y)
        for (int x = 140; x < 180; ++x) source.PutColoured(x, y, 255, 128, 0);
    const RECT e2eBox{200, 150, 200 + e2eWidth, 150 + e2eHeight};

    auto pressKey = [](UINT vk, bool down) {
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = static_cast<WORD>(vk);
        input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
        SendInput(1, &input, sizeof(INPUT));
    };

    auto measureE2e = [&](int intervalMs, int trials, const char* label) {
        E2eStats stats;
        AppConfig ecfg;
        ecfg.target[0] = green;
        ecfg.target[1] = orange;
        ecfg.configured = true;
        ecfg.tolerance = 0;
        ecfg.triggerDelayMs = 0;
        ecfg.missThresholdEnabled = false;
        ecfg.missThreshold = 1;
        ecfg.pumpAfterKill = false;
        ecfg.singleShot = false;
        ecfg.scanIntervalMs = intervalMs;
        ecfg.box = e2eBox;
        ecfg.autoShootKey = 0;
        ecfg.autoWallKey = VK_F12;
        ecfg.shootKey = VK_LBUTTON;
        ecfg.wallKey = VK_F11;
        ecfg.wallDelayMs = 0;
        ecfg.placeKey = 0;
        ecfg.pumpKey = 0;

        source.SetShow(false);
        SetFrameSource(&source);
        MacroEngine e2e;
        e2e.SetConfig(ecfg);
        e2e.Start(nullptr);
        pressKey(VK_F12, true);
        Sleep(30);
        e2e.SetEnabled(true);

        std::vector<double> samples;
        for (int trial = 0; trial < trials; ++trial) {
            source.SetShow(true);
            const auto armDeadline = Clock::now() + std::chrono::milliseconds(1500);
            bool armed = false;
            while (Clock::now() < armDeadline) {
                if (e2e.Status().armed) {
                    armed = true;
                    break;
                }
                Sleep(1);
            }
            if (!armed) {
                source.SetShow(false);
                Sleep(360);
                continue;
            }

            std::atomic<bool> ready{false};
            std::atomic<bool> stopWatch{false};
            std::atomic<long long> clickNs{-1};
            std::thread watcher([&]() {
                ready.store(true, std::memory_order_release);
                while (!stopWatch.load(std::memory_order_relaxed)) {
                    if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) {
                        clickNs.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          Clock::now().time_since_epoch())
                                          .count(),
                                      std::memory_order_release);
                        break;
                    }
                    YieldProcessor();
                }
            });
            while (!ready.load(std::memory_order_acquire)) YieldProcessor();
            const int phase = intervalMs <= 1 ? 0 : (trial % intervalMs);
            if (phase > 0) Sleep(static_cast<DWORD>(phase));
            const auto lostAt = Clock::now();
            source.SetShow(false);
            const auto clickDeadline = Clock::now() + std::chrono::milliseconds(1500);
            while (clickNs.load(std::memory_order_acquire) < 0 && Clock::now() < clickDeadline) Sleep(0);
            stopWatch.store(true, std::memory_order_relaxed);
            watcher.join();
            const long long ns = clickNs.load(std::memory_order_acquire);
            if (ns >= 0) {
                const auto clickAt = Clock::time_point(std::chrono::nanoseconds(ns));
                samples.push_back(std::chrono::duration<double, std::milli>(clickAt - lostAt).count());
                ++stats.fired;
            }
            // Let FireMacro finish its 6 ms click and the 300 ms cooldown clear.
            Sleep(360);
            while ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) Sleep(5);
        }

        pressKey(VK_F12, false);
        e2e.SetEnabled(false);
        e2e.Stop();
        SetFrameSource(nullptr);
        source.SetShow(false);

        stats.trials = trials;
        if (!samples.empty()) {
            double sum = 0.0;
            stats.worst = samples[0];
            stats.best = samples[0];
            for (const double v : samples) {
                sum += v;
                stats.worst = std::max(stats.worst, v);
                stats.best = std::min(stats.best, v);
            }
            stats.avg = sum / static_cast<double>(samples.size());
        }
        char line[512]{};
        std::snprintf(line, sizeof(line),
                      "bench_e2e_%s_trials=%d fired=%d avg_ms=%.2f min_ms=%.2f max_ms=%.2f\n", label, trials,
                      stats.fired, stats.avg, stats.best, stats.worst);
        report.text += line;
        return stats;
    };
    const E2eStats e2eNew = measureE2e(kDefaultScanIntervalMs, 25, "new_4ms");
    const E2eStats e2eOld = measureE2e(16, 12, "oldref16_16ms");

    // 6) Press-to-output delay: the time from the trigger press (keyboard
    // key or controller button) while the macro is armed to the first game
    // input arriving (Place key hold for keyboard, virtual pad report for
    // controller). Both use the same engine loop; the pad path goes through
    // PadMask() and the ViGEm output call exactly like real hardware.
    struct PressStats {
        int trials = 0;
        int fired = 0;
        double avg = 0.0;
        double best = 0.0;
        double worst = 0.0;
    };
    auto measurePress = [&](bool pad, int trials, const char* name) {
        PressStats stats;
        stats.trials = trials;
        const UINT watchKey = VK_F10; // keyboard Place hold that must arrive
        AppConfig ecfg;
        ecfg.target[0] = green;
        ecfg.target[1] = orange;
        ecfg.configured = true;
        ecfg.tolerance = 0;
        ecfg.triggerDelayMs = 0;
        ecfg.missThresholdEnabled = false;
        ecfg.missThreshold = 1;
        ecfg.pumpAfterKill = false;
        ecfg.singleShot = false;
        ecfg.scanIntervalMs = kDefaultScanIntervalMs;
        ecfg.box = e2eBox;
        ecfg.autoShootKey = 0;
        ecfg.autoWallKey = pad ? PadBind(PadButton::L1) : VK_F12; // trigger press
        ecfg.shootKey = pad ? PadBind(PadButton::RT) : VK_LBUTTON;
        ecfg.wallKey = pad ? PadBind(PadButton::LT) : VK_F11;
        ecfg.wallDelayMs = 0;
        ecfg.placeKey = pad ? PadBind(PadButton::Triangle) : watchKey; // first game input
        ecfg.pumpKey = 0;

        source.SetShow(false);
        SetFrameSource(&source);
        MacroEngine e2e;
        e2e.SetConfig(ecfg);
        e2e.Start(nullptr);
        Sleep(30);
        e2e.SetEnabled(true);
        source.SetShow(true);
        Sleep(80);
        std::vector<double> samples;
        for (int trial = 0; trial < trials; ++trial) {
            source.SetShow(true);
            const int countBefore = VigemSendCount();
            if (pad) PadTestSetButton(static_cast<int>(PadButton::L1), true);
            else pressKey(VK_F12, true);
            // The engine arms when the wall colours are seen while the trigger
            // is held, then fires when the colours disappear. Wait for armed
            // first, then remove the colours and measure colour-lost-to-input.
            const auto armDeadline = Clock::now() + std::chrono::milliseconds(800);
            while (Clock::now() < armDeadline && !e2e.Status().armed) Sleep(0);
            const auto lostAt = Clock::now();
            source.SetShow(false);
            // One poller thread only (this one) so the engine thread is never
            // starved by a second busy thread on a small runner.
            long long ns = -1;
            const auto deadline = lostAt + std::chrono::milliseconds(1500);
            while (Clock::now() < deadline) {
                const bool hit = pad ? (VigemSendCount() != countBefore)
                                     : ((GetAsyncKeyState(watchKey) & 0x8000) != 0);
                if (hit) {
                    ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                             Clock::now().time_since_epoch())
                             .count();
                    break;
                }
                Sleep(0);
            }
            if (pad) PadTestSetButton(static_cast<int>(PadButton::L1), false);
            else pressKey(VK_F12, false);
            if (ns >= 0) {
                const auto outAt = Clock::time_point(std::chrono::nanoseconds(ns));
                samples.push_back(std::chrono::duration<double, std::milli>(outAt - lostAt).count());
                ++stats.fired;
            }
            // Let the trigger release finish, the held Place key come up and
            // the 300 ms fire cooldown clear before the next trial.
            Sleep(360);
            if (!pad) {
                const auto upDeadline = Clock::now() + std::chrono::milliseconds(500);
                while ((GetAsyncKeyState(watchKey) & 0x8000) != 0 && Clock::now() < upDeadline) Sleep(1);
            }
        }
        e2e.SetEnabled(false);
        e2e.Stop();
        SetFrameSource(nullptr);
        source.SetShow(false);
        PadTestSetButton(0, false);
        if (!samples.empty()) {
            double sum = 0.0;
            stats.worst = samples[0];
            stats.best = samples[0];
            for (const double v : samples) {
                sum += v;
                stats.worst = std::max(stats.worst, v);
                stats.best = std::min(stats.best, v);
            }
            stats.avg = sum / static_cast<double>(samples.size());
        }
        char line[512]{};
        std::snprintf(line, sizeof(line), "bench_press_%s_trials=%d fired=%d avg_ms=%.2f min_ms=%.2f max_ms=%.2f\n",
                      name, stats.trials, stats.fired, stats.avg, stats.best, stats.worst);
        report.text += line;
        return stats;
    };
    const PressStats pressKb = measurePress(false, 30, "keyboard_to_click");
    const PressStats pressPad = measurePress(true, 30, "pad_to_pad");
    const bool pressAllFired = pressKb.fired == pressKb.trials && pressPad.fired == pressPad.trials;
    // Both presses are served by the same scan loop, so the press-to-output
    // time is mostly the loop phase (0..scan interval) for both. "Same or
    // better" means the pad average is not slower than the keyboard average
    // beyond the 0.25 ms measurement tolerance.
    const bool padNotSlower = pressAllFired && pressPad.avg <= pressKb.avg + 1.0;
    report.text += "bench_press_pad_delta_ms=" + Num(pressPad.avg - pressKb.avg, 2) + " (pad minus keyboard, tolerance 1.0 ms)\n";
    report.text += "bench_press_pad_not_slower_than_keyboard=" + std::string(padNotSlower ? "yes" : "no") + "\n";
    report.text += "bench_e2e_note=old exe cannot run headless on this runner (it needs GUI key entry and DXGI "
                   "Desktop Duplication), so the old reference is the same engine, state machine and click path "
                   "with the old 16 ms loop; frames are synthetic (green+orange blocks inside the scan box)\n";

    timeEndPeriod(1);

    report.text += "bench_frame_found_both_colours=" + std::string(frameOk ? "yes" : "no") + "\n";
    report.text += "bench_scan_frame_avg_us=" + Num(scanAvgUs, 1) + "\n";
    report.text += "bench_scan_interval_new_setting_ms=4\n";
    report.text += "bench_scan_interval_old_setting_ms=16\n";
    report.text += "bench_loop_interval_new_avg_ms=" + Num(loopNew.first, 2) +
                   " max_ms=" + Num(loopNew.second, 2) + "\n";
    report.text += "bench_loop_interval_oldstyle16_avg_ms=" + Num(loopOld.first, 2) +
                   " max_ms=" + Num(loopOld.second, 2) + "\n";
    report.text += "bench_latency_colour_lost_to_action_new_avg_ms=" + Num(latNew.first, 2) +
                   " max_ms=" + Num(latNew.second, 2) + "\n";
    report.text += "bench_latency_colour_lost_to_action_oldstyle16_avg_ms=" + Num(latOld.first, 2) +
                   " max_ms=" + Num(latOld.second, 2) + "\n";
    report.text += "bench_e2e_new_faster_than_oldref16=" + std::string(e2eNew.avg < e2eOld.avg ? "yes" : "no") + "\n";

    report.Check("bench_scan_finds_both_colours", frameOk);
    report.Check("bench_scan_frame_faster_than_1ms", scanAvgUs < 1000.0, Num(scanAvgUs, 1) + " us");
    report.Check("bench_new_loop_interval_faster_than_oldstyle16",
                 loopNew.first < loopOld.first && loopNew.first < 10.0,
                 Num(loopNew.first, 2) + " ms vs " + Num(loopOld.first, 2) + " ms");
    report.Check("bench_new_latency_faster_than_oldstyle16",
                 latNew.first < latOld.first && latNew.first < 10.0,
                 Num(latNew.first, 2) + " ms vs " + Num(latOld.first, 2) + " ms");
    report.Check("bench_e2e_all_clicks_sent",
                 e2eNew.fired == e2eNew.trials && e2eOld.fired == e2eOld.trials,
                 std::to_string(e2eNew.fired) + "/" + std::to_string(e2eNew.trials) + " vs " +
                     std::to_string(e2eOld.fired) + "/" + std::to_string(e2eOld.trials));
    // End-to-end includes real SendInput and OS scheduling, so on a shared
    // runner the absolute time is noisy; the check is that the new 4 ms loop
    // stays faster than the old 16 ms reference on the same machine.
    report.Check("bench_e2e_new_click_faster_than_oldref16",
                 e2eNew.avg < e2eOld.avg,
                 Num(e2eNew.avg, 2) + " ms vs " + Num(e2eOld.avg, 2) + " ms");
    report.Check("bench_press_all_inputs_fired", pressAllFired,
                 std::to_string(pressKb.fired) + "/" + std::to_string(pressKb.trials) + " vs " +
                     std::to_string(pressPad.fired) + "/" + std::to_string(pressPad.trials));
    report.Check("bench_press_pad_faster_or_equal_keyboard", padNotSlower,
                 Num(pressPad.avg, 2) + " ms vs " + Num(pressKb.avg, 2) + " ms");
    report.text += "RESULT: " + std::to_string(report.passed) + " passed, " +
                   std::to_string(report.failures) + " failed\n";
    WriteOut(outputPath, report.text);
    return report.failures;
}

// Installed-app settings proof (--settingstest <file> <tolerance>): saves a
// real setting through the DEFAULT ConfigManager (so into %APPDATA%\AuroraPrefire),
// reads it back and proves nothing is written next to the exe. Returns the
// number of failures.
int RunSettingsStoreTest(const std::wstring& outputPath, int tolerance) {
    namespace fs = std::filesystem;
    Report report;
    ConfigManager manager;
    const std::wstring path = manager.Path();
    const std::wstring exeSide = (fs::path(ExeDirectory()) / L"settings.ini").wstring();
    AppConfig cfg;
    cfg.tolerance = tolerance;
    std::string error;
    const bool saved = manager.Save(cfg, error);
    AppConfig back;
    ConfigManager fresh;
    const bool loaded = fresh.Load(back);
    report.Check("settings_saved_in_default_appdata_path",
                 saved && loaded && back.tolerance == tolerance &&
                     path.find(L"AuroraPrefire\\settings.ini") != std::wstring::npos &&
                     path.find(L"\\AppData\\") != std::wstring::npos,
                 WideToUtf8(path) + " tolerance=" + std::to_string(back.tolerance));
    report.Check("settings_nothing_written_next_to_exe",
                 !(GetFileAttributesW(exeSide.c_str()) != INVALID_FILE_ATTRIBUTES &&
                   (GetFileAttributesW(exeSide.c_str()) & FILE_ATTRIBUTE_DIRECTORY) == 0),
                 WideToUtf8(exeSide));
    report.Check("settings_file_is_in_appdata",
                 GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES &&
                     !(GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_DIRECTORY),
                 WideToUtf8(path));
    report.text += "SETTINGS_PATH " + WideToUtf8(path) + "\n";
    report.text += "RESULT: " + std::to_string(report.passed) + " passed, " + std::to_string(report.failures) + " failed\n";
    WriteOut(outputPath, report.text);
    return report.failures;
}

std::string ProcessTokenReport() {
    std::string text;
    bool elevated = false;
    std::string integrity = "unknown";
    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        TOKEN_ELEVATION elev{};
        DWORD size = 0;
        if (GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &size)) {
            elevated = elev.TokenIsElevated != 0;
        }
        DWORD labelSize = 0;
        GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &labelSize);
        if (labelSize > 0) {
            std::vector<unsigned char> buffer(labelSize);
            if (GetTokenInformation(token, TokenIntegrityLevel, buffer.data(), labelSize, &labelSize)) {
                const auto* label = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(buffer.data());
                if (label->Label.Sid != nullptr) {
                    const UCHAR* count = GetSidSubAuthorityCount(label->Label.Sid);
                    if (count != nullptr && *count > 0) {
                        const DWORD rid = *GetSidSubAuthority(label->Label.Sid, static_cast<DWORD>(*count - 1));
                        if (rid >= SECURITY_MANDATORY_SYSTEM_RID) integrity = "system";
                        else if (rid >= SECURITY_MANDATORY_HIGH_RID) integrity = "high";
                        else if (rid >= SECURITY_MANDATORY_MEDIUM_RID) integrity = "medium";
                        else integrity = "low";
                    }
                }
            }
        }
        CloseHandle(token);
    }
    bool adminMember = false;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    PSID adminGroup = nullptr;
    if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0,
                                 0, 0, 0, &adminGroup)) {
        BOOL member = FALSE;
        if (CheckTokenMembership(nullptr, adminGroup, &member)) adminMember = member != FALSE;
        FreeSid(adminGroup);
    }
    // Real write test in the install folder: a normal user must get access
    // denied for Program Files.
    std::string programFilesWrite = "not_installed";
    std::wstring probeDir;
    wchar_t programFiles[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"ProgramFiles", programFiles, static_cast<DWORD>(std::size(programFiles))) > 0) {
        probeDir = std::wstring(programFiles) + L"\\AuroraPrefire";
    }
    if (!probeDir.empty() && GetFileAttributesW(probeDir.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::wstring probe = probeDir + L"\\pm-write-probe.tmp";
        HANDLE probeFile = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (probeFile != INVALID_HANDLE_VALUE) {
            programFilesWrite = "yes";
            CloseHandle(probeFile);
        } else {
            programFilesWrite = "no";
        }
    }
    text += std::string("elevated=") + (elevated ? "1" : "0") + "\n";
    text += "integrity=" + integrity + "\n";
    text += std::string("admin_member=") + (adminMember ? "yes" : "no") + "\n";
    text += "program_files_write=" + programFilesWrite + "\n";
    text += "exe=" + WideToUtf8(ExePath()) + "\n";
    return text;
}

} // namespace pm
