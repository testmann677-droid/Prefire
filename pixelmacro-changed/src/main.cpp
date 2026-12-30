#include <windows.h>
#include <objbase.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <timeapi.h>
#include <wrl/client.h>

#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

#include "AppIdentity.h"
#include "AutoPick.h"
#include "ConfigManager.h"
#include "Controller.h"
#include "GUI.h"
#include "HotkeyManager.h"
#include "I18n.h"
#include "Icons.h"
#include "Invis.h"
#include "License.h"
#include "MacroEngine.h"
#include "ViGEmOut.h"
#include "ScanBoxOverlay.h"
#include "ScreenColorPicker.h"
#include "Selftest.h"
#include "Types.h"
#include "Update.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace pm {

// Command line options:
//   --config <settings.ini>  use a specific settings file
//   --hud                    open in the compact HUD instead of the menu
struct LaunchOptions {
    std::wstring configPath;
    bool hudMode = false;
};
LaunchOptions g_launch;

namespace {

constexpr wchar_t kWindowClass[] = PM_WINDOW_CLASS;
constexpr wchar_t kWindowTitle[] = PM_WINDOW_TITLE;
constexpr float kMenuWidth = 540.0f;
constexpr float kMenuHeight = 720.0f;
constexpr float kGateWidth = 480.0f;
constexpr float kGateHeight = 430.0f;
constexpr float kSetupWidth = 560.0f;
constexpr float kSetupHeight = 684.0f;
constexpr float kAnalyzerWidth = 460.0f;
constexpr float kAnalyzerHeight = 300.0f;
// How long "Analyzing..." stays visible before the result shows (about 1 s).
constexpr long long kSetupAnalyzeMs = 1000;
constexpr float kHudWidth = 384.0f;
constexpr float kHudHeight = 184.0f;

// Read-only queries for the build runner (SendMessageW).
// WM_APP+1 armed, +2 Invis on, +3 rendered frames, +4 successful macro fires,
// +5 last trigger outcome, +6 HUD mode, +7 HUD locked. They change nothing.
constexpr UINT kMsgQueryArmed = WM_APP + 1;
constexpr UINT kMsgQueryInvis = WM_APP + 2;
constexpr UINT kMsgQueryFrames = WM_APP + 3;
constexpr UINT kMsgQueryFires = WM_APP + 4;
constexpr UINT kMsgQueryOutcome = WM_APP + 5;
constexpr UINT kMsgQueryHud = WM_APP + 6;
constexpr UINT kMsgQueryHudLock = WM_APP + 7;
constexpr UINT kMsgQueryTray = WM_APP + 8;
constexpr UINT kMsgQueryTaskbarHidden = WM_APP + 9;
constexpr UINT kMsgQueryAnalyzer = WM_APP + 10; // 0 closed; else 1 + step*10 + status
constexpr UINT kMsgTestPad = WM_APP + 11; // test hook: button = wParam, down = lParam (PM_TEST_PAD only)
constexpr UINT kMsgWake = WM_APP + 12; // test hook: wake the UI so it renders a fresh frame at the current size
constexpr UINT kTrayCallbackMessage = WM_APP + 20;
constexpr UINT kMsgUpdateWake = WM_APP + 21;

std::wstring DirectoryOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

// Work area of the monitor nearest to a window rectangle. This keeps saved
// menu/HUD positions on second monitors (including monitors with negative
// coordinates) instead of clamping them to the primary monitor.
RECT WorkAreaForWindowAt(int x, int y, int width, int height) {
    RECT rect{x, y, x + std::max(1, width), y + std::max(1, height)};
    HMONITOR monitor = MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (monitor && GetMonitorInfoW(monitor, &info)) return info.rcWork;
    RECT fallback{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &fallback, 0);
    return fallback;
}

std::string Narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), size, nullptr, nullptr);
    return out;
}

std::string Fmt(Str id, const std::string& a) {
    char buffer[1024]{};
    std::snprintf(buffer, sizeof(buffer), T(id), a.c_str());
    return buffer;
}

// Segoe UI keeps the menu crisp and includes the Cyrillic glyphs needed for
// Russian plus the accented glyphs for French and German.
void AddUiFont(ImGuiIO& io, float scale) {
    bool baseLoaded = false;
    wchar_t windowsDirectory[MAX_PATH]{};
    if (GetWindowsDirectoryW(windowsDirectory, static_cast<UINT>(std::size(windowsDirectory))) > 0) {
        const std::wstring path = std::wstring(windowsDirectory) + L"\\Fonts\\segoeui.ttf";
        char utf8Path[MAX_PATH * 4]{};
        if (WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, utf8Path,
                                static_cast<int>(sizeof(utf8Path)), nullptr, nullptr) > 0) {
            // Only the glyphs the UI can show: Latin (EN/FR/DE) and basic
            // Cyrillic (RU). No oversampling: smaller atlas, same sharp text.
            static const ImWchar ranges[] = {
                0x0020, 0x00FF, // Basic Latin + Latin Supplement
                0x0400, 0x045F, // Cyrillic
                0,
            };
            ImFontConfig config;
            config.OversampleH = 1;
            config.OversampleV = 1;
            if (io.Fonts->AddFontFromFileTTF(utf8Path, 15.0f * scale, &config, ranges) != nullptr) {
                baseLoaded = true;
            }
        }
    }
    if (!baseLoaded) {
        ImFontConfig fallback;
        fallback.SizePixels = 15.0f * scale;
        io.Fonts->AddFontDefault(&fallback);
    }
    // Lucide icon font (RCDATA 301), merged into the UI font so every icon is
    // one text glyph. Oversampling 2 keeps the line icons crisp. Only the icons
    // the UI uses are rasterised.
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(301), RT_RCDATA);
    if (res != nullptr) {
        const DWORD size = SizeofResource(nullptr, res);
        HGLOBAL handle = LoadResource(nullptr, res);
        const void* data = handle ? LockResource(handle) : nullptr;
        if (data != nullptr && size > 0) {
            static std::vector<char> iconFont;
            iconFont.assign(static_cast<const char*>(data), static_cast<const char*>(data) + size);
            static ImVector<ImWchar> iconRanges;
            ImFontGlyphRangesBuilder builder;
            builder.AddText(icons::kAll);
            builder.BuildRanges(&iconRanges);
            ImFontConfig iconConfig;
            iconConfig.MergeMode = true;
            iconConfig.OversampleH = 2;
            iconConfig.OversampleV = 2;
            iconConfig.PixelSnapH = true;
            io.Fonts->AddFontFromMemoryTTF(iconFont.data(), static_cast<int>(iconFont.size()), 15.0f * scale,
                                           &iconConfig, iconRanges.Data);
        }
    }
}

bool SameHotkeys(const AppConfig& a, const AppConfig& b) {
    return a.hkArm == b.hkArm && a.hkMenu == b.hkMenu && a.hkBox == b.hkBox && a.hkPick1 == b.hkPick1 &&
           a.hkPick2 == b.hkPick2 && a.hkHide == b.hkHide && a.hkInvis == b.hkInvis &&
           a.hkHudLock == b.hkHudLock && a.hkAutoPick == b.hkAutoPick;
}

long long MsNow() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Waits until a window message arrives or the timeout ends. Replaces fixed
// Sleep polling: idle CPU drops to almost zero while input stays instant.
void WaitForMessages(DWORD timeoutMs) {
    MsgWaitForMultipleObjects(0, nullptr, FALSE, timeoutMs, QS_ALLINPUT);
}

// Takes keyboard focus away from the game (or any other app) so Enter,
// Backspace and other keys in Setup / Rescan / the menu go to the app and
// not to the game chat. Windows can block SetForegroundWindow from a
// background process; attaching to the current foreground thread makes it
// reliable while our window opens.
void ForceForeground(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;
    const HWND foreground = GetForegroundWindow();
    if (foreground == hwnd) {
        SetFocus(hwnd);
        return;
    }
    const DWORD fgThread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD myThread = GetCurrentThreadId();
    bool attached = false;
    if (fgThread != 0 && fgThread != myThread) {
        attached = AttachThreadInput(myThread, fgThread, TRUE) != FALSE;
    }
    ShowWindow(hwnd, SW_SHOWNORMAL);
    BringWindowToTop(hwnd);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    SetFocus(hwnd);
    if (attached) AttachThreadInput(myThread, fgThread, FALSE);
}

// Releases untouched pages from the working set. Called a few times per
// minute so idle RAM stays low without touching the private commit.
void TrimWorkingSet() {
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

// Dark, calm ImGui palette: neutral surfaces, hairline borders, one accent.
void ApplyDarkStyle(float scale) {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 8.0f;
    style.FrameRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.PopupRounding = 8.0f;
    style.ScrollbarRounding = 4.0f;
    style.WindowBorderSize = 0.0f;
    style.FrameBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.ScrollbarSize = 8.0f;
    style.GrabMinSize = 10.0f;
    style.WindowPadding = ImVec2(16.0f, 12.0f);
    style.FramePadding = ImVec2(8.0f, 4.0f);
    style.ItemSpacing = ImVec2(8.0f, 4.0f);
    style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);

    // Write the palette straight into the style. Pushing and popping a partial
    // stack left ImGui's default blue buttons in place; every widget now keeps
    // the neutral dark surfaces and only the primary action uses the accent.
    auto col = [&style](ImGuiCol index, float r, float g, float b, float a = 1.0f) {
        style.Colors[index] = ImVec4(r, g, b, a);
    };
    col(ImGuiCol_Text, 0.90f, 0.90f, 0.90f);
    col(ImGuiCol_TextDisabled, 0.40f, 0.40f, 0.40f);
    // Black window with dark grey cards on top. No colour accent.
    col(ImGuiCol_WindowBg, 0.055f, 0.055f, 0.055f);
    col(ImGuiCol_ChildBg, 0.030f, 0.030f, 0.030f);
    col(ImGuiCol_PopupBg, 0.050f, 0.050f, 0.050f, 0.99f);
    col(ImGuiCol_Border, 0.155f, 0.155f, 0.155f);
    col(ImGuiCol_BorderShadow, 0.0f, 0.0f, 0.0f, 0.0f);
    col(ImGuiCol_FrameBg, 0.085f, 0.085f, 0.085f);
    col(ImGuiCol_FrameBgHovered, 0.125f, 0.125f, 0.125f);
    col(ImGuiCol_FrameBgActive, 0.180f, 0.180f, 0.180f);
    col(ImGuiCol_TitleBg, 0.055f, 0.055f, 0.055f);
    col(ImGuiCol_TitleBgActive, 0.055f, 0.055f, 0.055f);
    col(ImGuiCol_TitleBgCollapsed, 0.055f, 0.055f, 0.055f);
    col(ImGuiCol_MenuBarBg, 0.035f, 0.035f, 0.035f);
    // A visible scrollbar makes it clear when a long section scrolls.
    col(ImGuiCol_ScrollbarBg, 0.040f, 0.040f, 0.040f, 1.0f);
    col(ImGuiCol_ScrollbarGrab, 0.250f, 0.250f, 0.250f);
    col(ImGuiCol_ScrollbarGrabHovered, 0.360f, 0.360f, 0.360f);
    col(ImGuiCol_ScrollbarGrabActive, 0.660f, 0.660f, 0.660f);
    col(ImGuiCol_CheckMark, 0.90f, 0.90f, 0.90f);
    // Checked checkboxes use this newer ImGui colour. Without this line it is
    // derived from the default blue dark theme and shows a blue background.
    col(ImGuiCol_CheckboxSelectedBg, 0.185f, 0.185f, 0.185f);
    col(ImGuiCol_SliderGrab, 0.88f, 0.88f, 0.88f);
    col(ImGuiCol_SliderGrabActive, 0.98f, 0.98f, 0.98f);
    col(ImGuiCol_Button, 0.090f, 0.090f, 0.090f);
    col(ImGuiCol_ButtonHovered, 0.140f, 0.140f, 0.140f);
    col(ImGuiCol_ButtonActive, 0.190f, 0.190f, 0.190f);
    col(ImGuiCol_Header, 0.070f, 0.070f, 0.070f);
    col(ImGuiCol_HeaderHovered, 0.115f, 0.115f, 0.115f);
    col(ImGuiCol_HeaderActive, 0.095f, 0.095f, 0.095f);
    col(ImGuiCol_Separator, 0.155f, 0.155f, 0.155f);
    col(ImGuiCol_SeparatorHovered, 0.350f, 0.350f, 0.350f);
    col(ImGuiCol_SeparatorActive, 0.700f, 0.700f, 0.700f);
    col(ImGuiCol_ResizeGrip, 0.200f, 0.200f, 0.200f);
    col(ImGuiCol_ResizeGripHovered, 0.360f, 0.360f, 0.360f);
    col(ImGuiCol_ResizeGripActive, 0.660f, 0.660f, 0.660f);
    col(ImGuiCol_TextSelectedBg, 0.550f, 0.550f, 0.550f, 0.35f);
    col(ImGuiCol_ModalWindowDimBg, 0.0f, 0.0f, 0.0f, 0.60f);
    col(ImGuiCol_NavHighlight, 0.850f, 0.850f, 0.850f, 0.60f);
    style.DisabledAlpha = 0.45f;
    style.ScaleAllSizes(scale);
}

} // namespace

struct UpdateShared {
    std::mutex mutex;
    int state = 0; // 0 idle, 1 checking, 2 latest, 3 available, 4 downloading, 5 check failed, 6 download failed, 7 ready same folder, 8 saved to Downloads
    std::string version;
    std::string savedPath;
    bool banner = false;
    bool busy = false;
    std::string exeUrl;
    std::string hiddenUrl;
    int hiddenState = 0; // 0 idle, 1 downloading, 2 ready, 3 failed
    bool hiddenBusy = false;
    std::atomic<int> progress{0};
    std::atomic<int> hiddenProgress{0};
};

class App;
App* g_app = nullptr;

class App {
public:
    bool Initialize(HINSTANCE instance, HWND window);
    void Tick();
    bool HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result);
    void Shutdown();
    bool QuitRequested() const { return quit_; }

private:
    bool CreateDevice();
    void CreateRenderTarget();
    void CleanupRenderTarget();
    void ResizeSwapChain();
    void ApplyWindowLayout();
    void ApplyGateWindow();
    void ApplyWindowRounding();
    void StartFeatures(bool forceSetup = false);
    void LockForLicense();
    void TickGate();
    void ToggleMenu();
    void ToggleHidden();
    void ToggleInvis();
    void ToggleEnabled();
    void ToggleScanBox();
    void OpenColorPicker(int slot);
    void TriggerAnalyzer();
    void ContinueAnalyzer();
    void StartAnalyzerScan();
    bool RunAnalyzerScan();
    void UpdateAnalyzer();
    void CloseAnalyzer();
    void StartSetupStep(int step);
    void StartSetupDetect();
    void FinishSetupScan(bool applyResult);
    void UpdateSetup();
    void ApplyBestSettings();
    void CloseSetup(bool finished);
    void ProcessHotkeys();
    void RequestHotkey(int id);
    void ProcessAnalyzerKeys();
    void ResetAnalyzerKeyEdges();
    void ApplyGuiOutputs(const GuiOutputs& outputs);
    void ApplyClickThroughState();
    void UpdateEngineConfig();
    void UpdateScanBox();
    void UpdatePanelFromWindow();
    void SaveConfig(bool announce);
    void NoteUiActivity(int activeMs, int warmMs) {
        const auto now = std::chrono::steady_clock::now();
        uiActiveUntil_ = now + std::chrono::milliseconds(activeMs);
        uiWarmUntil_ = now + std::chrono::milliseconds(warmMs);
    }
    void SetNotice(std::string text);
    void TryAutoArm();
    void ApplyTrayState();
    void AddTrayIcon();
    void RemoveTrayIcon();
    void ShowFromTray();
    void ApplyTaskbarStyle();
#if !PM_SECRET
    void StartUpdateCheck();
    void StartUpdateDownload();
    void ApplyUpdateNow();
    void StartHiddenDownload();
    void OpenHiddenApp();
#endif

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    bool quit_ = false;
    bool hidden_ = false;
    bool invis_ = false;
    bool hudMode_ = false;
    bool setupActive_ = false;
    bool setupRescan_ = false; // Setup opened from F1 / Rescan: wall scan part only
    int setupStep_ = 0;       // setup step kSetup* from GUI.h
    int setupStatus_ = 0;     // 0 = working / analyzing, 1 = done / found, 2 = failed / not found
    bool setupFound_[2] = {false, false}; // auto detect result per wall colour
    int setupColor_ = 0;      // wall colour being detected in the setup
    bool setupPickQueued_ = false;
    // v1.8.5: the setup screenshot runs on a worker thread, so the spinner on
    // the UI thread keeps spinning smoothly while the screen is captured.
    std::thread setupScanThread_;
    std::atomic<bool> setupScanDone_{false};
    bool setupScanRunning_ = false;
    bool setupScanWasVisible_ = false;
    bool setupScanExcluded_ = false;
    LONG_PTR setupScanOldEx_ = 0;
    bool setupScanMacroWasEnabled_ = false;
    int setupScanColor_ = 0;
    AutoPickResult setupScanResult_;
    long long setupStartMs_ = 0;
    long long setupDoneMs_ = 0;     // time the scan result or the done card showed
    bool setupEnterPrev_ = false; // Enter key edge for the setup scan
    bool setupRPrev_ = false;     // R key edge for a rescan
    bool setupBackPrev_ = false;  // Backspace edge to go one setup step back
    bool setupF7Prev_ = false;    // F7 edge to skip setup
    bool setupEscPrev_ = false;   // Esc edge (kept for the step start state)
    bool reqSetupNext_ = false;   // footer Next / Finish button clicked
    bool reqSetupBack_ = false;   // footer Back button clicked
    bool reqSetupRedo_ = false;   // footer Redo button clicked
    UINT setupPadMask_ = 0;       // pad buttons seen in the last setup tick
    bool analyzerActive_ = false;
    int analyzerStep_ = 0;   // 0 = full health, 1 = damaged
    int analyzerStatus_ = 0; // kWc* wall capture phases from GUI.h
    bool analyzerFound_ = false;
    long long analyzerStartMs_ = 0;
    UINT prevPadMask_ = 0;      // controller buttons seen in the last app tick
    bool mouseHkPrev_[9] = {};  // mouse-button hotkey state from the last tick
    bool continueKeyPrev_ = false; // F2 key edge while the capture panel is open
    bool wantAutoArm_ = false;
    bool clickThrough_ = false;
    bool appliedHudLocked_ = false;
    bool trayHidden_ = false;
    bool trayAdded_ = false;
    bool appliedHideToTray_ = false;
    bool appliedVisibility_ = -1;
    bool appliedHideFromTaskbar_ = false;
    bool winAnim_ = false;
    RECT winFrom_{};
    RECT winTo_{};
    std::chrono::steady_clock::time_point winAnimStart_{};
    UINT taskbarCreatedMsg_ = 0;
    HICON trayIcon_ = nullptr;
    bool resizePending_ = false;
    int appliedWindowRounding_ = -1;
    long long nextTrimMs_ = 0;
    float scale_ = 1.0f;
    std::chrono::steady_clock::time_point lastRender_{};
    std::chrono::steady_clock::time_point uiActiveUntil_{};
    std::chrono::steady_clock::time_point uiWarmUntil_{};
    DWORD lastInputTick_ = 0;
    POINT lastHudCursor_{};
    bool haveHudCursor_ = false;
    unsigned long long framesRendered_ = 0;

    License license_;
    bool locked_ = true;
    bool featuresStarted_ = false;
    std::string gateMessage_;
    ConfigManager config_;
    AppConfig cfg_{};
    AppConfig lastSaved_{};
    AppConfig engineCfg_{};
    AppConfig hotkeysCfg_{};
    AppConfig autoSaveRef_{};
    long long dirtySinceMs_ = 0;
    GUI gui_;
    MacroEngine engine_;
    ScanBoxOverlay boxOverlay_;
    AnalyzerBoxOverlay analyzerBox_;
    HotkeyStatus hotkeys_{};

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> renderTarget_;

    std::string configPathUtf8_;
    std::string notice_;
    std::atomic<bool> requestToggle_{false};
    std::atomic<bool> requestBox_{false};
    std::atomic<int> requestPickSlot_{-1};
    std::atomic<bool> requestAutoPick_{false};
    std::atomic<bool> requestMenu_{false};
    std::atomic<bool> requestHide_{false};
    std::atomic<bool> requestInvis_{false};
    std::atomic<bool> requestHudLock_{false};
    std::shared_ptr<UpdateShared> update_ = std::make_shared<UpdateShared>();
#if !PM_SECRET
    std::string updateVersionShown_;
    std::string updateSavedShown_;
#endif
#if PM_SECRET
    void StartHiddenAutoUpdate();
#endif
};

namespace {

LRESULT CALLBACK OverlayWndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    // No system frame styles are used, so there is no non-client area to paint.
    if (message == WM_NCCALCSIZE && wParam) return 0;
    // Allow programmatic sizes larger than the monitor (UI audit captures a
    // 1280x760 window on a smaller test desktop). The resize grip still caps
    // the size to the monitor work area, and maximizing is unchanged.
    if (message == WM_GETMINMAXINFO && lParam) {
        MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
        info->ptMaxTrackSize.x = std::max<LONG>(info->ptMaxTrackSize.x, 8192);
        info->ptMaxTrackSize.y = std::max<LONG>(info->ptMaxTrackSize.y, 8192);
    }
    if (g_app) {
        LRESULT result = 0;
        if (g_app->HandleMessage(window, message, wParam, lParam, result)) return result;
    }
    if (ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam)) return 1;
    return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace

int Run(HINSTANCE instance) {
    const HICON iconBig = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    const HICON iconSmall = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                          GetSystemMetrics(SM_CXSMICON),
                                                          GetSystemMetrics(SM_CYSMICON), 0));

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = OverlayWndProc;
    windowClass.hInstance = instance;
    windowClass.hIcon = iconBig;
    windowClass.hIconSm = iconSmall;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&windowClass)) return 1;

    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
    // Plain pop-up window: no system frame, so Windows never paints its own
    // resize grip or caption dots. DWM still rounds the corners through the
    // corner preference set in ApplyWindowRounding. Resizing and dragging are
    // done by the app itself (invisible edge zones and the top bar).
    const DWORD style = WS_POPUP;
    HWND window = CreateWindowExW(exStyle, kWindowClass, kWindowTitle, style, 16, 16, 420, 180,
                                  nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    // Window icon (big and small) for the title bar, task switcher and shell.
    if (iconBig) SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(iconBig));
    if (iconSmall) SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(iconSmall));

    App app;
    g_app = &app;
    if (!app.Initialize(instance, window)) {
        MessageBoxW(window, PM_WINDOW_TITLE L" could not initialise Direct3D 11.", kWindowTitle, MB_ICONERROR | MB_OK);
        app.Shutdown();
        g_app = nullptr;
        DestroyWindow(window);
        UnregisterClassW(kWindowClass, instance);
        return 1;
    }

    // 1 ms message wait while Setup / HUD animates: smooth 60 fps spinner.
    timeBeginPeriod(1);
    MSG message{};
    bool running = true;
    while (running) {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (!running || app.QuitRequested()) break;
        app.Tick();
    }

    app.Shutdown();
    timeEndPeriod(1);
    g_app = nullptr;
    UnregisterClassW(kWindowClass, instance);
    return 0;
}

} // namespace pm

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    // Headless command line tools used by the build/test workflow.
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
#if !PM_SECRET
        if (argc >= 2 && std::wstring(argv[1]) == L"--selftest") {
            const std::wstring outPath = argc >= 3 ? std::wstring(argv[2]) : L"";
            const int failures = pm::RunSelfTest(outPath);
            LocalFree(argv);
            return failures;
        }
        if (argc >= 3 && std::wstring(argv[1]) == L"--activate") {
            pm::License license;
            license.Load(); // read the stored key and the used-key history first
            std::string errorCode;
            const std::string key = pm::Narrow(std::wstring(argv[2]));
            const bool ok = license.Activate(key, errorCode);
            LocalFree(argv);
            return ok ? 0 : 2;
        }
        if (argc >= 3 && std::wstring(argv[1]) == L"--autotest") {
            const std::wstring dir = std::wstring(argv[2]);
            const std::wstring outPath = argc >= 4 ? std::wstring(argv[3]) : L"";
            const int failures = pm::RunConfigTest(dir, outPath);
            LocalFree(argv);
            return failures;
        }
        if (argc >= 3 && std::wstring(argv[1]) == L"--bench") {
            const std::wstring outPath = std::wstring(argv[2]);
            const int failures = pm::RunBenchmark(outPath);
            LocalFree(argv);
            return failures;
        }
        if (argc >= 3 && std::wstring(argv[1]) == L"--settingstest") {
            const std::wstring outPath = std::wstring(argv[2]);
            const int tolerance = argc >= 4 ? _wtoi(argv[3]) : 50;
            const int failures = pm::RunSettingsStoreTest(outPath, tolerance);
            LocalFree(argv);
            return failures;
        }
        if (argc >= 4 && std::wstring(argv[1]) == L"--keytest") {
            const int failures = pm::RunKeyTestFile(std::wstring(argv[2]), std::wstring(argv[3]));
            LocalFree(argv);
            return failures > 255 ? 255 : failures;
        }
        if (argc >= 3 && std::wstring(argv[1]) == L"--settaskbar") {
            // Test hook for the release check: saves the same taskbar choice
            // that the Window section checkbox saves (1 = hide from taskbar).
            pm::ConfigManager manager;
            pm::AppConfig config;
            manager.Load(config);
            const bool hideTaskbar = std::wstring(argv[2]) == L"1";
            config.hideFromTaskbar = hideTaskbar;
            config.hideToTray = false;
            config.visibilityMode = hideTaskbar ? 0 : 1;
            std::string error;
            const bool ok = manager.Save(config, error);
            LocalFree(argv);
            return ok ? 0 : 3;
        }
        if (argc >= 3 && std::wstring(argv[1]) == L"--licensestatus") {
            pm::License license;
            license.Load();
            const pm::LicenseStatus st = license.Status();
            const char* state = "Missing";
            if (st.state == pm::LicenseState::Active) state = "Active";
            else if (st.state == pm::LicenseState::Expired) state = "Expired";
            else if (st.state == pm::LicenseState::Tampered) state = "Tampered";
            std::ofstream file(std::filesystem::path(argv[2]), std::ios::binary | std::ios::trunc);
            if (file) {
                file << "state=" << state << "\n";
                file << "plan=" << st.plan << "\n";
                file << "key=" << st.key << "\n";
                file << "seconds_left=" << static_cast<long long>(st.secondsLeft) << "\n";
                file << "start=" << st.start << "\n";
                file << "expiry=" << st.expiry << "\n";
            }
            LocalFree(argv);
            return 0;
        }
        if (argc >= 3 && std::wstring(argv[1]) == L"--tokeninfo") {
            const std::wstring outPath = std::wstring(argv[2]);
            std::ofstream file(std::filesystem::path(outPath), std::ios::binary | std::ios::trunc);
            if (file) file << pm::ProcessTokenReport();
            LocalFree(argv);
            return 0;
        }
#endif
        if (argc >= 4 && std::wstring(argv[1]) == L"--apply-update") {
            const unsigned long pid = argc >= 5 ? static_cast<unsigned long>(std::wcstoul(argv[4], nullptr, 10)) : 0ul;
            const int code = pm::RunApplyUpdateHelper(std::wstring(argv[2]), std::wstring(argv[3]), pid);
            LocalFree(argv);
            return code;
        }
        for (int i = 1; i < argc; ++i) {
            const std::wstring arg = argv[i];
            if (arg == L"--config" && i + 1 < argc) {
                pm::g_launch.configPath = argv[++i];
            } else if (arg == L"--hud") {
                pm::g_launch.hudMode = true;
            } else if (arg == L"--restore-exe" && i + 1 < argc) {
                ++i; // old Invis option, ignored
            }
        }
        LocalFree(argv);
    }

    {
        HWND existing = pm::g_launch.configPath.empty() ? FindWindowW(PM_WINDOW_CLASS, nullptr) : nullptr;
        if (existing) {
#if !PM_SECRET
            ShowWindow(existing, SW_SHOWNOACTIVATE);
            SetForegroundWindow(existing);
#endif
            return 0;
        }
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const int result = pm::Run(instance);
    CoUninitialize();
    return result;
}

namespace pm {

bool App::Initialize(HINSTANCE instance, HWND window) {
    instance_ = instance;
    hwnd_ = window;
    scale_ = std::clamp(GetDpiForWindow(window) / 96.0f, 1.0f, 2.0f);

    if (!g_launch.configPath.empty()) config_.SetPath(g_launch.configPath);
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    if (!config_.Load(cfg_)) cfg_ = AppConfig{};
    ApplyVisibilityMode(cfg_);
    ClampConfig(cfg_);
    SetLanguage(cfg_.language);
    lastSaved_ = cfg_;
    engineCfg_ = cfg_;
    hotkeysCfg_ = cfg_;
    autoSaveRef_ = cfg_;
    configPathUtf8_ = config_.PathUtf8();
    license_.Load();

    if (!CreateDevice()) return false;
    CreateRenderTarget();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ApplyDarkStyle(scale_);
    AddUiFont(io, scale_);

    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(device_.Get(), context_.Get());
    gui_.Initialize(scale_);

    boxOverlay_.Initialize(instance_);
    analyzerBox_.Initialize(instance_);
    resizePending_ = true;

    if (license_.Unlocked()) {
        StartFeatures();
    } else {
        const LicenseStatus status = license_.Status();
        if (status.state == LicenseState::Expired) {
            gateMessage_ = T(S_ERR_EXPIRED_KEY);
        } else if (status.state == LicenseState::Tampered) {
            gateMessage_ = T(S_ERR_TAMPER);
        }
        ApplyGateWindow();
    }
    return true;
}

bool App::CreateDevice() {
    DXGI_SWAP_CHAIN_DESC description{};
    description.BufferCount = 1;
    description.BufferDesc.Width = 0;
    description.BufferDesc.Height = 0;
    description.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    description.BufferDesc.RefreshRate.Numerator = 60;
    description.BufferDesc.RefreshRate.Denominator = 1;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.OutputWindow = hwnd_;
    description.SampleDesc.Count = 1;
    description.Windowed = TRUE;
    description.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;

    HRESULT result = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 2, D3D11_SDK_VERSION, &description,
        swapChain_.GetAddressOf(), device_.GetAddressOf(), nullptr, context_.GetAddressOf());
    if (FAILED(result)) {
        result = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, 2, D3D11_SDK_VERSION, &description,
            swapChain_.GetAddressOf(), device_.GetAddressOf(), nullptr, context_.GetAddressOf());
    }
    return SUCCEEDED(result);
}

void App::CreateRenderTarget() {
    if (!swapChain_ || !device_) return;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())))) return;
    device_->CreateRenderTargetView(backBuffer.Get(), nullptr, renderTarget_.GetAddressOf());
}

void App::CleanupRenderTarget() { renderTarget_.Reset(); }

void App::ResizeSwapChain() {
    if (!swapChain_) return;
    ImGui_ImplDX11_InvalidateDeviceObjects();
    CleanupRenderTarget();
    RECT client{};
    GetClientRect(hwnd_, &client);
    const UINT width = static_cast<UINT>(std::max<int>(1, client.right - client.left));
    const UINT height = static_cast<UINT>(std::max<int>(1, client.bottom - client.top));
    swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    CreateRenderTarget();
    ImGui_ImplDX11_CreateDeviceObjects();
}

// One layout function for every visible state: centred setup card, full
// menu, or the compact F6 small window. No open/close animation.
void App::ApplyWindowLayout() {
    if (!hwnd_ || invis_ || locked_) return;
    if (hidden_ || trayHidden_) {
        ShowWindow(hwnd_, SW_HIDE);
        return;
    }

    // Visible windows are normal app windows (taskbar entry, Alt-Tab), except
    // when "Hide from taskbar" is on: WS_EX_TOOLWINDOW removes the taskbar
    // button and Alt-Tab entry and keeps the window usable. Invis and F3
    // remove them from view too. A locked HUD stays click-through so mouse
    // input goes to the game under it.
    LONG_PTR exStyle = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    exStyle &= ~(WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    if (cfg_.hideFromTaskbar) {
        exStyle |= WS_EX_TOOLWINDOW;
    } else {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW);
    }
    clickThrough_ = hudMode_ && cfg_.hudLocked;
    exStyle = HudClickThroughStyle(exStyle, clickThrough_);
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, exStyle);
    if (clickThrough_) SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
    appliedHudLocked_ = cfg_.hudLocked;
    appliedHideFromTaskbar_ = cfg_.hideFromTaskbar;

    // The Setup window is a normal draggable window: it opens centred the
    // first time, then reopens where it was left, anywhere on the monitor.
    // The full menu and HUD use the monitor that owns their saved position.
    RECT primaryWork{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &primaryWork, 0);

    int width = 0;
    int height = 0;
    int x = primaryWork.left;
    int y = primaryWork.top;

    if (setupActive_ || analyzerActive_) {
        // Setup: normal draggable window, centred the first time, then
        // reopened where it was left. Wall capture panel: anchored in the
        // top-right corner of the primary monitor's work area.
        const bool analyzer = analyzerActive_;
        const float wantW = analyzer ? kAnalyzerWidth : kSetupWidth;
        const float wantH = analyzer ? kAnalyzerHeight : kSetupHeight;
        if (analyzer) {
            const int workW = std::max<int>(240, static_cast<int>(primaryWork.right - primaryWork.left));
            const int workH = std::max<int>(240, static_cast<int>(primaryWork.bottom - primaryWork.top));
            width = std::min(static_cast<int>(std::lround(wantW * scale_)), workW);
            height = std::min(static_cast<int>(std::lround(wantH * scale_)), workH);
            // Anchored beside the capture box (the owner's box sits in the top
            // right corner): the panel takes the free space directly left of
            // the box at the same top edge, so the box is never covered. When
            // the box is at the left edge, the panel sits at the top-left work
            // edge and the box stays usable.
            const int margin = 8;
            const int boxLeft = static_cast<int>(cfg_.analyzerBox.left);
            const int boxTop = static_cast<int>(cfg_.analyzerBox.top);
            x = boxLeft - width - 16;
            y = boxTop;
            if (x < static_cast<int>(primaryWork.left) + margin) x = static_cast<int>(primaryWork.left) + margin;
            if (x + width > static_cast<int>(primaryWork.right) - margin) {
                x = static_cast<int>(primaryWork.right) - width - margin;
            }
            if (y < static_cast<int>(primaryWork.top) + margin) y = static_cast<int>(primaryWork.top) + margin;
            if (y + height > static_cast<int>(primaryWork.bottom) - margin) {
                y = std::max<int>(static_cast<int>(primaryWork.top) + margin,
                                  static_cast<int>(primaryWork.bottom) - height - margin);
            }
            cfg_.analyzerX = x;
            cfg_.analyzerY = y;
        } else {
            const int savedPosX = cfg_.setupX;
            const int savedPosY = cfg_.setupY;
            const bool setupSaved = !(savedPosX == -1 && savedPosY == -1);
            RECT work = setupSaved ? WorkAreaForWindowAt(savedPosX, savedPosY,
                                                         static_cast<int>(std::lround(wantW * scale_)),
                                                         static_cast<int>(std::lround(wantH * scale_)))
                                   : primaryWork;
            if (!setupSaved) work = primaryWork;
            const int workW = std::max<int>(240, work.right - work.left);
            const int workH = std::max<int>(200, work.bottom - work.top);
            width = std::min(static_cast<int>(std::lround(wantW * scale_)), std::max(240, workW));
            height = std::min(static_cast<int>(std::lround(wantH * scale_)), std::max(200, workH));
            if (setupSaved) {
                x = std::clamp(savedPosX, static_cast<int>(work.left),
                               static_cast<int>(work.left) + workW - width);
                y = std::clamp(savedPosY, static_cast<int>(work.top),
                               static_cast<int>(work.top) + workH - height);
            } else {
                x = work.left + (workW - width) / 2;
                y = work.top + (workH - height) / 2;
            }
            cfg_.setupX = x;
            cfg_.setupY = y;
        }
    } else {
        // Minimums are logical (100% DPI) sizes, scaled to the current DPI and
        // then capped to the monitor work area. A window restored on another
        // monitor or DPI can therefore never become smaller than its content.
        int menuW = cfg_.panelW > 0 ? cfg_.panelW : static_cast<int>(std::lround(kMenuWidth * scale_));
        int menuH = cfg_.panelH > 0 ? cfg_.panelH : static_cast<int>(std::lround(kMenuHeight * scale_));
        const RECT menuWork = WorkAreaForWindowAt(cfg_.panelX, cfg_.panelY, menuW, menuH);
        const int menuWorkWidth = std::max<int>(240, menuWork.right - menuWork.left);
        const int menuWorkHeight = std::max<int>(240, menuWork.bottom - menuWork.top);
        const int menuMaxW = std::max(1, menuWorkWidth - 16);
        const int menuMaxH = std::max(1, menuWorkHeight - 16);
        const int menuMinW = std::min(
            menuMaxW, std::max(kMinPanelW, static_cast<int>(std::lround(kMinPanelW * scale_))));
        const int menuMinH = std::min(
            menuMaxH, std::max(kMinPanelH, static_cast<int>(std::lround(kMinPanelH * scale_))));
        menuW = std::clamp(menuW, menuMinW, menuMaxW);
        menuH = std::clamp(menuH, menuMinH, menuMaxH);
        const int panelX = std::clamp(cfg_.panelX, static_cast<int>(menuWork.left),
                                      static_cast<int>(menuWork.left) + menuWorkWidth - menuW);
        const int panelY = std::clamp(cfg_.panelY, static_cast<int>(menuWork.top),
                                      static_cast<int>(menuWork.top) + menuWorkHeight - menuH);
        cfg_.panelX = panelX;
        cfg_.panelY = panelY;
        if (hudMode_) {
            const bool hudSaved = !(cfg_.hudX == -1 && cfg_.hudY == -1);
            int hudWantedW = cfg_.hudW > 0 ? cfg_.hudW : static_cast<int>(std::lround(kHudWidth * scale_));
            int hudWantedH = cfg_.hudH > 0 ? cfg_.hudH : static_cast<int>(std::lround(kHudHeight * scale_));
            const RECT hudWork = hudSaved ? WorkAreaForWindowAt(cfg_.hudX, cfg_.hudY, hudWantedW, hudWantedH)
                                          : menuWork;
            const int hudWorkWidth = std::max<int>(240, hudWork.right - hudWork.left);
            const int hudWorkHeight = std::max<int>(240, hudWork.bottom - hudWork.top);
            const int hudMinW = std::min(
                hudWorkWidth, std::max(kMinHudW, static_cast<int>(std::lround(kMinHudW * scale_))));
            const int hudMinH = std::min(
                hudWorkHeight, std::max(kMinHudH, static_cast<int>(std::lround(kMinHudH * scale_))));
            width = std::clamp(hudWantedW, hudMinW, hudWorkWidth);
            height = std::clamp(hudWantedH, hudMinH, hudWorkHeight);
            if (hudSaved) {
                // Saved HUD position from the last drag (restored on launch),
                // including negative coordinates on a left-side monitor.
                x = std::clamp(cfg_.hudX, static_cast<int>(hudWork.left),
                               static_cast<int>(hudWork.left) + hudWorkWidth - width);
                y = std::clamp(cfg_.hudY, static_cast<int>(hudWork.top),
                               static_cast<int>(hudWork.top) + hudWorkHeight - height);
            } else {
                x = std::clamp(panelX + menuW - width, static_cast<int>(menuWork.left),
                               static_cast<int>(menuWork.left) + menuWorkWidth - width);
                y = std::clamp(panelY, static_cast<int>(menuWork.top),
                               static_cast<int>(menuWork.top) + menuWorkHeight - height);
            }
            cfg_.hudX = x;
            cfg_.hudY = y;
        } else {
            width = menuW;
            height = menuH;
            x = panelX;
            y = panelY;
        }
    }

    // v1.7.24: smooth morph between key entry, Setup and the menu. When the
    // window is already visible and the target size/position differs, the
    // frame loop interpolates the window rectangle over ~170 ms.
    const bool visibleNow = IsWindowVisible(hwnd_) != FALSE;
    RECT currentRect{};
    const bool haveRect = GetWindowRect(hwnd_, &currentRect) != FALSE;
    const bool sizeMoved = !haveRect || std::abs(currentRect.left - x) > 2 ||
                           std::abs(currentRect.top - y) > 2 ||
                           std::abs((currentRect.right - currentRect.left) - width) > 2 ||
                           std::abs((currentRect.bottom - currentRect.top) - height) > 2;
    if (visibleNow && haveRect && sizeMoved) {
        winFrom_ = currentRect;
        winTo_ = RECT{x, y, x + width, y + height};
        winAnimStart_ = std::chrono::steady_clock::now();
        winAnim_ = true;
    } else {
        winAnim_ = false;
        SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width, height, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    }
    resizePending_ = true;
    ApplyWindowRounding();
    ShowWindow(hwnd_, SW_SHOWNORMAL);
    ForceForeground(hwnd_);
}

// Main window corners. On Windows 11 (build 22000+) DWM can round an opaque
// borderless window itself, and those corners are antialiased and smooth. A
// Win32 window region has hard pixel edges, so it is only the fallback for
// older Windows versions where DWM corner rounding is not available.
void App::ApplyWindowRounding() {
    if (!hwnd_ || invis_ || hidden_) return;
    const bool rounded = cfg_.windowRounding > 0;
    const DWORD cornerPref =
        !rounded ? 1u /* DWMWCP_DONOTROUND */
                 : (cfg_.windowRounding >= 12 ? 2u /* DWMWCP_ROUND */ : 3u /* DWMWCP_ROUNDSMALL */);
    const HRESULT hr = DwmSetWindowAttribute(hwnd_, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref,
                                             sizeof(cornerPref));
    if (SUCCEEDED(hr)) {
        // No hairline system border around the rounded shape.
        const DWORD borderColor = 0xFFFFFFFEu; // DWMWA_COLOR_NONE
        DwmSetWindowAttribute(hwnd_, 34 /* DWMWA_BORDER_COLOR */, &borderColor, sizeof(borderColor));
        // Let DWM draw the corners: old region shapes must be removed.
        SetWindowRgn(hwnd_, nullptr, TRUE);
    } else if (!rounded) {
        SetWindowRgn(hwnd_, nullptr, TRUE);
    } else {
        RECT rectangle{};
        if (!GetWindowRect(hwnd_, &rectangle)) return;
        const int width = std::max(1, static_cast<int>(rectangle.right - rectangle.left));
        const int height = std::max(1, static_cast<int>(rectangle.bottom - rectangle.top));
        const int radius = std::clamp(static_cast<int>(std::lround(cfg_.windowRounding * scale_)), 1,
                                      std::min(width, height) / 2);
        HRGN region = CreateRoundRectRgn(0, 0, width + 1, height + 1, radius * 2, radius * 2);
        if (region && !SetWindowRgn(hwnd_, region, TRUE)) DeleteObject(region);
    }
    // Force DWM to recompute the non-client frame after changing the corner
    // attributes on a window whose size did not change.
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    SendMessageW(hwnd_, WM_NCACTIVATE, TRUE, 0);
    appliedWindowRounding_ = cfg_.windowRounding;
}

void App::ApplyGateWindow() {
    if (!hwnd_) return;
#if PM_SECRET
    // Runtime Broker: the licence gate never shows a window. When the key is
    // missing or expired the build stays silent and hidden in the background;
    // the tick loop renders nothing and the silent updater still works.
    hidden_ = true;
    locked_ = true;
    ShowWindow(hwnd_, SW_HIDE);
    return;
#endif

    LONG_PTR exStyle = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    exStyle &= ~(WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    if (cfg_.hideFromTaskbar) {
        exStyle |= WS_EX_TOOLWINDOW;
    } else {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW);
    }
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, exStyle);
    appliedHideFromTaskbar_ = cfg_.hideFromTaskbar;
    clickThrough_ = false;

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int workWidth = std::max<int>(240, work.right - work.left);
    const int workHeight = std::max<int>(240, work.bottom - work.top);
    int width = std::min(static_cast<int>(std::lround(kGateWidth * scale_)), std::max(240, workWidth - 16));
    int height = std::min(static_cast<int>(std::lround(kGateHeight * scale_)), std::max(240, workHeight - 16));
    const int x = work.left + (workWidth - width) / 2;
    const int y = work.top + (workHeight - height) / 2;

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width, height, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    resizePending_ = true;
    ApplyWindowRounding();
    ShowWindow(hwnd_, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
}

// Auto-arm: the app arms itself as soon as the key is accepted (returning
// user) and after the setup is done or skipped. F5 stays a manual toggle.
void App::TryAutoArm() {
    if (!wantAutoArm_) return;
    wantAutoArm_ = false;
    if (!engine_.Enabled()) engine_.SetEnabled(true);
}

void App::StartFeatures(bool forceSetup) {
    if (featuresStarted_) return;
    hotkeys_ = HotkeyManager::RegisterAll(hwnd_, cfg_);
    hotkeysCfg_ = cfg_;
    engine_.SetConfig(cfg_);
    engineCfg_ = cfg_;
    engine_.Start(hwnd_);
    featuresStarted_ = true;
    locked_ = false;
    hidden_ = false;
    invis_ = false;
    trayHidden_ = false;
    hudMode_ = g_launch.hudMode;
    setupRescan_ = false;
    analyzerActive_ = false;
    analyzerStep_ = 0;
    analyzerStatus_ = kWcPrompt1;
#if PM_SECRET
    // Runtime Broker starts hidden so Task Manager shows it under background
    // processes. Hotkeys still work; F6 opens the menu.
    setupActive_ = false;
    wantAutoArm_ = true;
    TryAutoArm();
    hidden_ = true;
    ShowWindow(hwnd_, SW_HIDE);
    // Silent self-update: checks the same release and swaps itself when newer.
    StartHiddenAutoUpdate();
#else
    // A key entered on the key screen always opens Setup by itself; a normal
    // launch only opens it on a fresh install.
    setupActive_ = forceSetup || SetupAutoOpens(cfg_);
    wantAutoArm_ = !setupActive_;
    if (setupActive_) {
        notice_.clear();
        setupStep_ = kSetupIntro;
        setupStatus_ = 0;
        setupFound_[0] = setupFound_[1] = false;
        setupColor_ = 0;
        setupStartMs_ = MsNow();
        setupPickQueued_ = false;
        ApplyWindowLayout();
    }
    TryAutoArm();
    ApplyWindowLayout();
#endif
#if !PM_SECRET
    // Check the Prefire release on open. A newer version shows a red banner.
    // PM_UPDATE_UI_TEST lets the release workflow capture fixed UI states.
    const char* uiTest = std::getenv("PM_UPDATE_UI_TEST");
    if (uiTest != nullptr && uiTest[0] != '\0') {
        const std::string mode = uiTest;
        std::lock_guard<std::mutex> lock(update_->mutex);
        if (mode == "none") {
            update_->state = 2;
            update_->banner = false;
        } else {
            update_->version = "v9.9.9";
            update_->banner = true;
            if (mode == "ready") {
                update_->state = 7;
            } else if (mode == "saved") {
                update_->state = 8;
                update_->savedPath = Narrow(UpdateDownloadPath("9.9.9"));
            } else {
                update_->state = 3;
            }
        }
    } else {
        StartUpdateCheck();
    }
#endif
    resizePending_ = true;
    nextTrimMs_ = MsNow() + 2500;
}

void App::LockForLicense() {
    invis_ = false;
    if (hwnd_) {
        RemovePropW(hwnd_, PM_INVIS_PROP);
        ShowWindow(hwnd_, SW_HIDE);
    }
    wantAutoArm_ = false;
    engine_.SetEnabled(false);
    engine_.Stop();
    if (featuresStarted_) {
        HotkeyManager::UnregisterAll(hwnd_);
        featuresStarted_ = false;
    }
    boxOverlay_.SetVisible(false);
    analyzerBox_.SetVisible(false);
    locked_ = true;
    hidden_ = false;
    hudMode_ = false;
    setupActive_ = false;
    analyzerActive_ = false;
    setupPickQueued_ = false;
    const LicenseStatus status = license_.Status();
    gateMessage_ = status.state == LicenseState::Tampered ? T(S_ERR_TAMPER) : T(S_ERR_EXPIRED_KEY);
    gui_.ResetGate();
#if PM_SECRET
    // Hidden build: never show a window when the licence is missing or expired.
    // Stay silent in the background; the silent updater still works.
    hidden_ = true;
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
#else
    ApplyGateWindow();
#endif
}

void App::TickGate() {
    if (!renderTarget_) return;

    // The locked screen is static: redraw at 60 fps only while the user gives
    // input (typing a key), then fall back to two frames per second for the
    // text cursor blink. WaitForMessages wakes the loop at once on input.
    const auto gateNow = std::chrono::steady_clock::now();
    LASTINPUTINFO gateInput{};
    gateInput.cbSize = sizeof(gateInput);
    if (GetLastInputInfo(&gateInput) && gateInput.dwTime != lastInputTick_) {
        lastInputTick_ = gateInput.dwTime;
        uiActiveUntil_ = gateNow + std::chrono::milliseconds(600);
    }
    const auto gateMinFrame = gateNow < uiActiveUntil_ ? std::chrono::milliseconds(16)
                                                       : std::chrono::milliseconds(500);
    if (lastRender_.time_since_epoch().count() != 0 && gateNow - lastRender_ < gateMinFrame) {
        const long long remainMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(gateMinFrame - (gateNow - lastRender_)).count();
        WaitForMessages(static_cast<DWORD>(std::clamp<long long>(remainMs, 1, 500)));
        return;
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    GuiOutputs outputs;
    gui_.DrawGate(gateMessage_.c_str(), outputs);
    ImGui::Render();

    const float clear[4] = {0.055f, 0.055f, 0.055f, 1.0f};
    context_->OMSetRenderTargets(1, renderTarget_.GetAddressOf(), nullptr);
    context_->ClearRenderTargetView(renderTarget_.Get(), clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    swapChain_->Present(1, 0);
    ++framesRendered_;
    lastRender_ = std::chrono::steady_clock::now();

    if (outputs.activate) {
        std::string errorCode;
        if (license_.Activate(outputs.activationKey, errorCode)) {
            gateMessage_.clear();
            gui_.ResetGate();
            PlayUiSound(7); // happy all-done jingle when a key is pasted
            StartFeatures(true); // Setup opens by itself after a key is entered
        } else if (errorCode == "expired") {
            // v1.8.10: a key that already ran out stays used up.
            gateMessage_ = T(S_ERR_EXPIRED_KEY);
        } else {
            gateMessage_ = errorCode == "empty" ? T(S_ERR_EMPTY_KEY) : T(S_ERR_INVALID_KEY);
        }
    }
    if (outputs.requestExit) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

// F6: switch between the full menu and the compact small window. If the
// window was hidden with F3, F6 brings it back.
void App::ToggleMenu() {
    if (invis_ || locked_ || trayHidden_) return;
    if (hidden_) {
        hidden_ = false;
        notice_.clear();
        ApplyWindowLayout();
        return;
    }
    if (hwnd_) {
        // Remember where the window was before switching between menu and HUD.
        RECT wr{};
        if (GetWindowRect(hwnd_, &wr)) {
            if (hudMode_) {
                cfg_.hudX = wr.left;
                cfg_.hudY = wr.top;
            } else {
                cfg_.panelX = wr.left;
                cfg_.panelY = wr.top;
            }
        }
    }
    hudMode_ = !hudMode_;
    notice_.clear();
    ApplyWindowLayout();
}

// Applies the HUD lock style without moving or resizing the window.
void App::ApplyClickThroughState() {
    if (!hwnd_ || invis_ || hidden_ || locked_) return;
    clickThrough_ = hudMode_ && cfg_.hudLocked;
    LONG_PTR exStyle = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    exStyle &= ~static_cast<LONG_PTR>(WS_EX_NOACTIVATE);
    if (cfg_.hideFromTaskbar) {
        exStyle |= WS_EX_TOOLWINDOW;
    } else {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW);
    }
    exStyle = HudClickThroughStyle(exStyle, clickThrough_);
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, exStyle);
    if (clickThrough_) SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    appliedHudLocked_ = cfg_.hudLocked;
    appliedHideFromTaskbar_ = cfg_.hideFromTaskbar;
}

void App::ToggleInvis() {
    if (!hwnd_ || hidden_ || locked_ || trayHidden_) return;
    requestToggle_ = false;
    requestBox_ = false;
    requestPickSlot_ = -1;
    requestMenu_ = false;
    if (!invis_) {
        // Save the current menu/HUD position before the window is hidden.
        SaveConfig(false);
        // Invis on: only hide the app/HUD in place. The normal process stays
        // listed in Task Manager with its normal name and icon; macros and
        // hotkeys keep working. F4 brings the window back.
        invis_ = true;
        SetNotice(T(S_NOTICE_INVIS_ON));
        boxOverlay_.SetVisible(false);
        ShowWindow(hwnd_, SW_HIDE);
    } else {
        invis_ = false;
        ApplyWindowRounding();
        if (!hidden_ && !trayHidden_) {
            ApplyWindowLayout();
            SetForegroundWindow(hwnd_);
            SetFocus(hwnd_);
        }
        SetNotice(T(S_NOTICE_INVIS_OFF));
    }
    UpdateScanBox();
}

void App::AddTrayIcon() {
    if (trayAdded_ || !hwnd_) return;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = hwnd_;
    data.uID = 1;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    data.uCallbackMessage = kTrayCallbackMessage;
    if (!trayIcon_) {
        trayIcon_ = static_cast<HICON>(LoadImageW(instance_, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                 GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                                 LR_DEFAULTCOLOR));
        if (!trayIcon_) trayIcon_ = LoadIconW(nullptr, IDI_APPLICATION);
    }
    data.hIcon = trayIcon_;
    lstrcpynW(data.szTip, kWindowTitle, static_cast<int>(std::size(data.szTip)));
    if (Shell_NotifyIconW(NIM_ADD, &data) || Shell_NotifyIconW(NIM_MODIFY, &data)) trayAdded_ = true;
}

void App::RemoveTrayIcon() {
    if (!trayAdded_ || !hwnd_) {
        trayAdded_ = false;
        return;
    }
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = hwnd_;
    data.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &data);
    trayAdded_ = false;
}

// Hide to system tray: the window, taskbar button and tray icon follow the
// option both ways. While hidden to the tray nothing renders (0 frames).
void App::ApplyTrayState() {
    if (!hwnd_) return;
    const bool canShow = !invis_ && !hidden_ && !locked_;
    const bool windowHide = cfg_.hideToTray && canShow;
    // v1.7.24: System tray (visibilityMode 2) keeps the tray icon and removes
    // the taskbar button, but the menu window stays open and visible.
    const bool trayIconWanted = (windowHide || (cfg_.visibilityMode == 2 && canShow)) && !trayHidden_;
    if (trayIconWanted) {
        AddTrayIcon();
    } else if (!trayHidden_) {
        RemoveTrayIcon();
    }
    if (windowHide) {
        if (!trayHidden_) {
            trayHidden_ = true;
            AddTrayIcon();
            LONG_PTR exStyle = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
            if (cfg_.hideFromTaskbar) exStyle |= WS_EX_TOOLWINDOW;
            else exStyle &= ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW);
            SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, exStyle);
            appliedHideFromTaskbar_ = cfg_.hideFromTaskbar;
            ShowWindow(hwnd_, SW_HIDE);
        }
    } else if (trayHidden_) {
        trayHidden_ = false;
        if (!hidden_ && !invis_ && !locked_) ApplyWindowLayout();
    }
    appliedHideToTray_ = cfg_.hideToTray;
    appliedVisibility_ = cfg_.visibilityMode;
}

void App::ShowFromTray() {
    cfg_.hideToTray = false;
    appliedHideToTray_ = false;
    if (cfg_.visibilityMode != 2) RemoveTrayIcon();
    trayHidden_ = false;
    SaveConfig(false);
    if (!hidden_ && !invis_ && !locked_) {
        ApplyWindowLayout();
        SetForegroundWindow(hwnd_);
    }
}

// Hide from taskbar: WS_EX_TOOLWINDOW removes the taskbar button and the
// Alt-Tab entry; the window stays visible and usable. Reversed when off.
void App::ApplyTaskbarStyle() {
    if (!hwnd_ || invis_ || hidden_ || locked_ || trayHidden_) return;
    LONG_PTR exStyle = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    exStyle &= ~static_cast<LONG_PTR>(WS_EX_NOACTIVATE);
    if (cfg_.hideFromTaskbar) {
        exStyle |= WS_EX_TOOLWINDOW;
    } else {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW);
    }
    exStyle = HudClickThroughStyle(exStyle, hudMode_ && cfg_.hudLocked);
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, exStyle);
    // Re-show so the shell adds or removes the taskbar button right away.
    ShowWindow(hwnd_, SW_HIDE);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    appliedHideFromTaskbar_ = cfg_.hideFromTaskbar;
}

// F3: hide/show the window. The scan box stays visible if it is switched on.
void App::ToggleHidden() {
    if (invis_ || locked_ || trayHidden_) return;
    // Save the current menu/HUD position before the window is hidden.
    if (!hidden_) SaveConfig(false);
    hidden_ = !hidden_;
    notice_.clear();
    if (hidden_) {
        ShowWindow(hwnd_, SW_HIDE);
    } else {
        ApplyWindowLayout();
    }
    UpdateScanBox();
    requestToggle_ = false;
    requestBox_ = false;
    requestPickSlot_ = -1;
    requestMenu_ = false;
}

void App::ToggleEnabled() {
    if (!cfg_.configured || !cfg_.target[0].set || !cfg_.target[1].set) {
        SetNotice(T(S_SETUP_INCOMPLETE));
        return;
    }
    wantAutoArm_ = false; // manual choice wins over auto-arm
    const bool enable = !engine_.Enabled();
    engine_.SetEnabled(enable);
    if (enable) {
        SetNotice(T(S_NOTICE_ARMED));
    } else {
        SetNotice(T(S_NOTICE_DISARMED));
    }
}

void App::ToggleScanBox() {
    cfg_.drawBox = !cfg_.drawBox;
    UpdateScanBox();
}

void App::SetNotice(std::string text) { notice_ = std::move(text); }

void App::OpenColorPicker(int slot) {
    const bool wasVisible = IsWindowVisible(hwnd_) != FALSE;
    const bool boxWasVisible = cfg_.drawBox && boxOverlay_.Visible();
    const bool macroWasEnabled = engine_.Enabled();
    slot = std::clamp(slot, 0, 1);

    if (macroWasEnabled) engine_.SetEnabled(false);
    engine_.Stop();
    if (wasVisible) ShowWindow(hwnd_, SW_HIDE);
    if (boxWasVisible) boxOverlay_.SetVisible(false);
    DwmFlush();
    Sleep(90);

    TargetColor color;
    std::string error;
    const bool picked = PickScreenColor(instance_, slot, color, error);

    if (wasVisible && !hidden_) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    }
    if (boxWasVisible) boxOverlay_.SetVisible(true);

    if (picked) {
        cfg_.target[slot] = color;
        // No colour value in the notice line: values live only in Advanced
        // Settings with the manual picker.
        SetNotice(Fmt(S_NOTICE_PICKED, T(slot == 0 ? S_FULL_HP : S_HALF_HP)));
    } else if (!error.empty()) {
        SetNotice(Fmt(S_NOTICE_PICK_FAILED, error));
    } else {
        // The user cancelled with Esc or right click: no "cancelled" notice.
        notice_.clear();
    }

    engine_.SetConfig(cfg_);
    engineCfg_ = cfg_;
    engine_.Start(hwnd_);
    if (macroWasEnabled) engine_.SetEnabled(true);
    TryAutoArm();

    requestToggle_ = false;
    requestBox_ = false;
    requestMenu_ = false;
    requestHide_ = false;
    requestPickSlot_ = -1;
}

// Wall capture sound: same smooth scan blip as the other UI sounds.
void PlayCaptureSound() { PlayUiSound(2); }

// UI sound volume in percent, copied from the saved settings every tick.
std::atomic<int> g_uiSoundVolume{kDefaultUiVolume};
std::atomic<bool> g_hoverSoundEnabled{true};

namespace {

// User sounds: WAV files from the user's sounds folder, matched by file name.
// 0 = click sounds, 1 = hover sounds.
struct UserSoundSource {
    std::vector<unsigned char> raw;
    bool present = false;
};
UserSoundSource g_userSource[2];
#include "UserSounds.inc"

bool ContainsNoCase(const std::wstring& text, const wchar_t* needle) {
    std::wstring lower = text;
    for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
    std::wstring n = needle;
    for (auto& c : n) c = static_cast<wchar_t>(towlower(c));
    return lower.find(n) != std::wstring::npos;
}

bool ReadWholeFile(const std::filesystem::path& path, std::vector<unsigned char>& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size < 44 || size > 8 * 1024 * 1024) return false;
    file.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(size));
    file.read(reinterpret_cast<char*>(out.data()), size);
    return static_cast<bool>(file);
}

// Looks for a WAV whose file name contains `keyword` in the user's sounds
// folders: %USERPROFILE%\Downloads\sounds, the exe's sounds folder, then
// %LOCALAPPDATA%\AuroraPrefire\sounds (old PixelMacro folder is read too).
// Exact names like hover.wav win.
bool FindUserSound(const wchar_t* keyword, std::vector<unsigned char>& out) {
    std::vector<std::filesystem::path> dirs;
    wchar_t buffer[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"USERPROFILE", buffer, MAX_PATH) > 0) {
        dirs.push_back(std::filesystem::path(buffer) / L"Downloads" / L"sounds");
    }
    wchar_t exe[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH) > 0) {
        dirs.push_back(std::filesystem::path(exe).parent_path() / L"sounds");
    }
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) > 0) {
        dirs.push_back(std::filesystem::path(buffer) / PM_DATA_DIR / L"sounds");
        dirs.push_back(std::filesystem::path(buffer) / L"PixelMacro" / L"sounds");
    }
    for (const auto& dir : dirs) {
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) continue;
        std::vector<std::filesystem::path> matches;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            const auto& p = entry.path();
            if (!p.has_extension() || !ContainsNoCase(p.extension().wstring(), L".wav")) continue;
            if (ContainsNoCase(p.filename().wstring(), keyword)) matches.push_back(p);
        }
        if (matches.empty()) continue;
        std::sort(matches.begin(), matches.end(),
                  [](const std::filesystem::path& a, const std::filesystem::path& b) {
                      return a.filename().wstring().size() < b.filename().wstring().size() ||
                             (a.filename().wstring().size() == b.filename().wstring().size() &&
                              a.filename().wstring() < b.filename().wstring());
                  });
        for (const auto& m : matches) {
            out.clear();
            if (ReadWholeFile(m, out)) return true;
        }
    }
    return false;
}

// Scales the PCM samples of a WAV file in memory (8, 16 or 24 bit PCM).
void ScaleWav(std::vector<unsigned char>& wav, float gain) {
    if (wav.size() < 44) return;
    if (std::memcmp(wav.data(), "RIFF", 4) != 0 || std::memcmp(wav.data() + 8, "WAVE", 4) != 0) return;
    auto u16 = [&wav](size_t at) -> unsigned int { return wav[at] | (static_cast<unsigned int>(wav[at + 1]) << 8); };
    auto u32 = [&wav](size_t at) -> unsigned int {
        return wav[at] | (static_cast<unsigned int>(wav[at + 1]) << 8) | (static_cast<unsigned int>(wav[at + 2]) << 16) |
               (static_cast<unsigned int>(wav[at + 3]) << 24);
    };
    unsigned int format = 0, bits = 0;
    size_t pos = 12;
    while (pos + 8 <= wav.size()) {
        const unsigned int size = u32(pos + 4);
        if (std::memcmp(wav.data() + pos, "fmt ", 4) == 0 && pos + 24 <= wav.size()) {
            format = u16(pos + 8);
            bits = u16(pos + 22);
        } else if (std::memcmp(wav.data() + pos, "data", 4) == 0) {
            if (format != 1) return; // only uncompressed PCM is scaled
            const size_t begin = pos + 8;
            const size_t end = std::min(wav.size(), begin + static_cast<size_t>(size));
            if (bits == 16) {
                for (size_t i = begin; i + 2 <= end; i += 2) {
                    const int v = static_cast<short>(u16(i));
                    const int scaled = std::clamp(static_cast<int>(std::lround(v * gain)), -32768, 32767);
                    wav[i] = static_cast<unsigned char>(scaled & 0xFF);
                    wav[i + 1] = static_cast<unsigned char>((scaled >> 8) & 0xFF);
                }
            } else if (bits == 8) {
                for (size_t i = begin; i < end; ++i) {
                    const int v = static_cast<int>(wav[i]) - 128;
                    const int scaled = std::clamp(128 + static_cast<int>(std::lround(v * gain)), 0, 255);
                    wav[i] = static_cast<unsigned char>(scaled);
                }
            } else if (bits == 24) {
                for (size_t i = begin; i + 3 <= end; i += 3) {
                    int v = wav[i] | (wav[i + 1] << 8) | (wav[i + 2] << 16);
                    if (v & 0x800000) v |= ~0xFFFFFF;
                    const int scaled = std::clamp(static_cast<int>(std::lround(v * gain)), -8388608, 8388607);
                    wav[i] = static_cast<unsigned char>(scaled & 0xFF);
                    wav[i + 1] = static_cast<unsigned char>((scaled >> 8) & 0xFF);
                    wav[i + 2] = static_cast<unsigned char>((scaled >> 16) & 0xFF);
                }
            }
            return;
        }
        pos += 8 + static_cast<size_t>(size) + (size & 1u);
    }
}

} // namespace

// Re-reads the user's own click and hover WAV files. Called at start and
// again now and then, so files added while the app runs are picked up.
void ReloadUserSounds() {
    for (int i = 0; i < 2; ++i) {
        g_userSource[i].raw.clear();
        g_userSource[i].present = false;
        std::vector<unsigned char> raw;
        const wchar_t* keyword = i == 0 ? L"click" : L"hover";
        if (FindUserSound(keyword, raw)) {
            g_userSource[i].raw = std::move(raw);
            g_userSource[i].present = true;
        }
    }
}

// UI sounds: short, soft chimes built into the app (no external file).
// 0 tap/click, 1 next (two-note), 2 scan blip, 3 success (C-E-G), 4 soft
// not-found, 5 finish (C-E-G-C), 6 soft hover, 7 all-done jingle
// ("dadadada du da"). The click (0) and hover (6)
// play the user's own WAV files when present; otherwise these built-in tones
// play. Every note starts and ends at exactly zero: no click, no static.
// Mono 16-bit PCM at 44.1 kHz. Volume is baked in per buffer; a small pool
// keeps buffers alive while they play so a running sound is never overwritten.
void PlayUiSound(int kind) {
    struct Note {
        double freq;
        double startMs;
        double durMs;
        double amp;
    };
    struct SoundDef {
        const Note* notes;
        int count;
        int totalMs;
    };
    static const Note n0[] = {{523.25, 0.0, 55.0, 0.18}};
    static const Note n1[] = {{659.25, 0.0, 110.0, 0.22}, {783.99, 70.0, 180.0, 0.22}};
    static const Note n2[] = {{440.0, 0.0, 70.0, 0.20}, {587.33, 50.0, 100.0, 0.18}};
    static const Note n3[] = {{523.25, 0.0, 120.0, 0.22}, {659.25, 80.0, 140.0, 0.22}, {783.99, 160.0, 220.0, 0.22}};
    static const Note n4[] = {{392.0, 0.0, 130.0, 0.20}, {329.63, 110.0, 190.0, 0.20}};
    static const Note n5[] = {{523.25, 0.0, 150.0, 0.22}, {659.25, 120.0, 160.0, 0.22}, {783.99, 240.0, 180.0, 0.22},
                              {1046.5, 360.0, 320.0, 0.22}};
    static const Note n6[] = {{830.61, 0.0, 36.0, 0.10}};
    // All-done jingle: "da da da da, du daa".
    static const Note n7[] = {{659.25, 0.0, 78.0, 0.22},
                              {659.25, 95.0, 78.0, 0.22},
                              {659.25, 190.0, 78.0, 0.22},
                              {659.25, 285.0, 78.0, 0.22},
                              {880.0, 385.0, 250.0, 0.24},
                              {783.99, 640.0, 360.0, 0.24}};
    static const SoundDef defs[8] = {{n0, 1, 70},  {n1, 2, 260}, {n2, 2, 160}, {n3, 3, 390},
                                     {n4, 2, 310}, {n5, 4, 700}, {n6, 1, 52}, {n7, 6, 1000}};
    struct Bank {
        float gain = -1.0f;
        unsigned long long lastUsed = 0;
        std::vector<unsigned char> wav[8];
    };
    static std::vector<std::unique_ptr<Bank>> banks;
    const int idx = std::clamp(kind, 0, 7);
    if (idx == 6 && !g_hoverSoundEnabled.load()) return;
    const float volume = static_cast<float>(std::clamp(g_uiSoundVolume.load(), 0, 100)) / 100.0f;
    if (volume <= 0.001f) return;
    // PlaySoundW has one channel: a new sound stops the one that is playing.
    // A hover tick must never cut a step / click / scan / jingle sound, so a
    // tick is dropped while a real UI sound is still playing (plus a small
    // safety gap). Hover ticks keep their short 18 ms gap among themselves.
    static unsigned long long s_lastHoverMs = 0;
    static unsigned long long s_mainSoundEndMs = 0;
    const unsigned long long soundNowMs = GetTickCount64();
    if (idx == 6) {
        if (soundNowMs < s_mainSoundEndMs + 30) return;
        if (soundNowMs - s_lastHoverMs < 18) return;
        s_lastHoverMs = soundNowMs;
    } else {
        s_mainSoundEndMs = soundNowMs + static_cast<unsigned long long>(defs[idx].totalMs);
    }
    const float baseGain = (idx == 0 || idx == 6) ? 0.55f : 0.80f;
    const float gain = baseGain * volume;
    Bank* bank = nullptr;
    if (!banks.empty() && banks.back()->gain == gain) bank = banks.back().get();
    if (bank == nullptr) {
        auto fresh = std::make_unique<Bank>();
        fresh->gain = gain;
        const int rate = 44100;
        for (int k = 0; k < 8; ++k) {
            std::vector<unsigned char>& out = fresh->wav[k];
            // The owner sounds are embedded in the exe (fetched from GitHub at
            // build time), so the app does not depend on files in Downloads.
            // Built-in tones play only when both are missing.
            const bool diskKind = (k == 0 && g_userSource[0].present) || (k == 6 && g_userSource[1].present);
            const bool embeddedKind = (k == 0 && kEmbeddedClickWavSize > 0) || (k == 6 && kEmbeddedHoverWavSize > 0);
            if (diskKind || embeddedKind) {
                const float kindGain = ((k == 0 || k == 6) ? 0.55f : 0.80f) * volume;
                if (embeddedKind) {
                    const unsigned char* src = k == 0 ? kEmbeddedClickWav : kEmbeddedHoverWav;
                    const unsigned int len = k == 0 ? kEmbeddedClickWavSize : kEmbeddedHoverWavSize;
                    out.assign(src, src + len);
                } else {
                    const int slot = k == 0 ? 0 : 1;
                    out = g_userSource[slot].raw;
                }
                ScaleWav(out, kindGain);
                continue;
            }
            const float kindGain = ((k == 0 || k == 6) ? 0.55f : 0.80f) * volume;
            const SoundDef& def = defs[k];
            // Mono 16-bit PCM: `count` samples, 2 bytes each.
            const int count = rate * def.totalMs / 1000;
            out.assign(static_cast<size_t>(44 + count * 2), 0);
            auto put16 = [](unsigned char* p, unsigned int v) {
                p[0] = static_cast<unsigned char>(v & 0xFF);
                p[1] = static_cast<unsigned char>((v >> 8) & 0xFF);
            };
            auto put32 = [](unsigned char* p, unsigned int v) {
                p[0] = static_cast<unsigned char>(v & 0xFF);
                p[1] = static_cast<unsigned char>((v >> 8) & 0xFF);
                p[2] = static_cast<unsigned char>((v >> 16) & 0xFF);
                p[3] = static_cast<unsigned char>((v >> 24) & 0xFF);
            };
            unsigned char* h = out.data();
            const unsigned int dataBytes = static_cast<unsigned int>(count * 2);
            std::memcpy(h, "RIFF", 4);
            put32(h + 4, 36 + dataBytes);
            std::memcpy(h + 8, "WAVEfmt ", 8);
            put32(h + 16, 16);
            put16(h + 20, 1);
            put16(h + 22, 1);
            put32(h + 24, static_cast<unsigned int>(rate));
            put32(h + 28, static_cast<unsigned int>(rate * 2));
            put16(h + 32, 2);
            put16(h + 34, 16);
            std::memcpy(h + 36, "data", 4);
            put32(h + 40, dataBytes);
            unsigned char* pcm = h + 44;
            const int fade = rate * 4 / 1000;
            for (int i = 0; i < count; ++i) {
                const double ms = 1000.0 * static_cast<double>(i) / rate;
                double v = 0.0;
                for (int n = 0; n < def.count; ++n) {
                    const Note& note = def.notes[n];
                    if (ms < note.startMs || ms >= note.startMs + note.durMs) continue;
                    const double t = ms - note.startMs;
                    const double local = t / note.durMs;
                    // Smooth raised-cosine attack (8 ms) and release (45 % of
                    // the note). Both ends of every note reach exactly zero.
                    double atk = std::clamp(t / 8.0, 0.0, 1.0);
                    atk = 0.5 - 0.5 * std::cos(3.14159265358979 * atk);
                    double rel = std::clamp((note.durMs - t) / (note.durMs * 0.45), 0.0, 1.0);
                    rel = 0.5 - 0.5 * std::cos(3.14159265358979 * rel);
                    const double env = atk * rel * (0.55 + 0.45 * std::exp(-2.2 * local));
                    const double w = 6.283185307179586 * note.freq * (t / 1000.0);
                    v += note.amp * env * (std::sin(w) + 0.10 * std::sin(2.0 * w));
                }
                // Soft limiter rounds the sum instead of clipping it.
                const double shaped = std::tanh(v * 1.15) / 1.15;
                // Extra 4 ms fade at both ends of the whole clip, so the very
                // first and very last sample are exact digital silence.
                double clip = 1.0;
                if (i < fade) clip = static_cast<double>(i) / fade;
                if (i >= count - fade) clip = static_cast<double>(count - 1 - i) / fade;
                const int sv = static_cast<int>(std::clamp(shaped * kindGain * clip, -1.0, 1.0) * 32767.0);
                put16(pcm + i * 2, static_cast<unsigned int>(sv & 0xFFFF));
            }
        }
        banks.push_back(std::move(fresh));
        bank = banks.back().get();
        // Drop old volume buffers after 2.5 s so they are never freed while a
        // sound from them may still be playing.
        const unsigned long long now = GetTickCount64();
        for (auto it = banks.begin(); it != banks.end() && banks.size() > 1;) {
            if (it->get() != bank && now - (*it)->lastUsed > 2500) it = banks.erase(it);
            else ++it;
        }
    }
    bank->lastUsed = GetTickCount64();
    if (bank->wav[idx].empty()) return;
    PlaySoundW(reinterpret_cast<LPCWSTR>(bank->wav[idx].data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

// Wall capture: clicking Configure (Colours section) or pressing F1 opens the
// guided panel in the top-right corner. Step 1: place a wall, frame the box,
// press F1. On F1 the sound plays and "Analyzing..." shows for about one
// second; the box is then scanned for the green health bar pixel 3 right and
// 3 down from the bar's top-left corner. Found: "Wall detected. Press F2 to
// continue." Not found: F1 tries again. Step 2: damage the wall and press F1;
// the same scan saves the damaged wall colours. Then "Saved. You can close
// this now."
void App::TriggerAnalyzer() {
    if (locked_ || invis_) return;
    if (setupActive_) {
        // Setup is already open: F1 / Rescan starts the scan on a scan page,
        // exactly like Enter does.
        if (SetupIsScanStep(setupStep_) && (setupStatus_ == 0 || setupStatus_ == 3)) StartSetupDetect();
        return;
    }
    if (trayHidden_) {
        RemoveTrayIcon();
        trayHidden_ = false;
    }
    hidden_ = false;
    analyzerActive_ = false;
    setupRescan_ = true;
    setupActive_ = true;
    notice_.clear();
    hudMode_ = false;
    ApplyWindowLayout();
    // v1.7.24: Rescan is the Setup tutorial wall scan, 1 to 1: the same
    // position and scan pages, Enter scans, Backspace goes back, Finish or the
    // last scan returns to the menu.
    StartSetupStep(kSetupFullPos);
}

// F2 (or the Continue button): "Wall detected" -> step 2 "Damage your wall
// now".
void App::ContinueAnalyzer() {
    if (!analyzerActive_) return;
    if (!AnalyzerContinue(analyzerStatus_)) return;
    analyzerStep_ = 1;
    analyzerFound_ = false;
    analyzerStartMs_ = MsNow();
    UpdateScanBox();
}

void App::StartAnalyzerScan() {
    analyzerFound_ = RunAnalyzerScan();
    analyzerStartMs_ = MsNow();
    PlayCaptureSound();
    UpdateScanBox();
}

// One capture scan: same screenshot and detection as Auto Pick, limited to the
// capture box. Step 1 needs a green health bar (full health). Step 2 accepts
// the damaged wall's bar (green or orange) and saves the pixel again. The
// picked colour goes into the step's slot and is saved like Auto Pick saves.
bool App::RunAnalyzerScan() {
    if (!hwnd_) return false;
    const bool wasVisible = IsWindowVisible(hwnd_) != FALSE;
    const bool macroWasEnabled = engine_.Enabled();
    if (macroWasEnabled) engine_.SetEnabled(false);
    engine_.Stop();
    // Keep the window open while analyzing: make it transparent for the short
    // capture instead of hiding or minimizing it.
    const LONG_PTR oldEx = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    if (wasVisible) {
        SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, oldEx | WS_EX_LAYERED);
        SetLayeredWindowAttributes(hwnd_, 0, 0, LWA_ALPHA);
    }
    analyzerBox_.SetVisible(false);
    DwmFlush();
    Sleep(45);

    int originX = 0, originY = 0, width = 0, height = 0, stride = 0;
    std::vector<std::uint8_t> pixels;
    std::string error;
    AutoPickResult result;
    const bool captured = CaptureScreenForAutoPick(originX, originY, width, height, pixels, stride, error);
    if (captured) {
        const RECT roi{cfg_.analyzerBox.left - originX, cfg_.analyzerBox.top - originY,
                       cfg_.analyzerBox.right - originX, cfg_.analyzerBox.bottom - originY};
        DetectHealthBar(pixels.data(), width, height, stride, result, &roi, analyzerStep_ == 0 ? 0 : 1);
    }

    if (wasVisible) {
        SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
        if (!clickThrough_) SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, oldEx);
        if (!hidden_) {
            ForceForeground(hwnd_);
        }
    }

    // Step 1 looks for the green health bar pixel; step 2 reads the orange
    // (damaged) bar pixel. The fresh scan must return the requested bar kind.
    const bool found = result.found && result.color.set && result.slot == (analyzerStep_ == 0 ? 0 : 1);
    if (found) {
        cfg_.target[analyzerStep_ == 0 ? 0 : 1] = result.color;
        SaveConfig(false);
    }

    engine_.SetConfig(cfg_);
    engineCfg_ = cfg_;
    engine_.Start(hwnd_);
    if (macroWasEnabled) engine_.SetEnabled(true);
    TryAutoArm();
    return found;
}

void App::UpdateAnalyzer() {
    if (!analyzerActive_) return;
    if (AnalyzerIsAnalyzing(analyzerStatus_) && MsNow() - analyzerStartMs_ >= kSetupAnalyzeMs) {
        AnalyzerScanFinish(analyzerStatus_, analyzerFound_, analyzerStep_);
    }
    // Keep the saved capture box in sync with the on-screen drag/resize.
    const RECT& b = analyzerBox_.Box();
    if (b.right > b.left && b.bottom > b.top) cfg_.analyzerBox = b;
}

// Esc or Close: the box hides. Colours already saved stay saved. The next
// open starts again at step 1.
void App::CloseAnalyzer() {
    if (!analyzerActive_) {
        analyzerBox_.SetVisible(false);
        return;
    }
    const RECT& b = analyzerBox_.Box();
    if (b.right > b.left && b.bottom > b.top) cfg_.analyzerBox = b;
    analyzerActive_ = false;
    analyzerStep_ = 0;
    analyzerStatus_ = kWcPrompt1;
    analyzerFound_ = false;
    analyzerBox_.SetVisible(false);
    if (hwnd_ && !locked_ && !hidden_ && !invis_ && !trayHidden_) {
        ApplyWindowLayout();
        SetForegroundWindow(hwnd_);
        SetFocus(hwnd_);
    }
    UpdateScanBox();
    SaveConfig(false);
}

// Setup step start. Every step is its own page; Enter (pad: down arrow)
// moves on. The Full position page starts the red box centred on the work
// area so it can be dragged onto the health bar, as in picture 2.
void App::StartSetupStep(int step) {
    FinishSetupScan(false);
    setupStep_ = std::clamp(step, 0, kSetupSteps - 1);
    setupStatus_ = 0;
    setupFound_[0] = setupFound_[1] = false;
    setupColor_ = (setupStep_ == kSetupHalfScan) ? 1 : 0;
    setupPickQueued_ = false;
    setupDoneMs_ = 0;
    setupStartMs_ = MsNow();
    setupEnterPrev_ = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
    setupRPrev_ = (GetAsyncKeyState('R') & 0x8000) != 0;
    setupBackPrev_ = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
    setupF7Prev_ = (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
    setupEscPrev_ = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    reqSetupNext_ = reqSetupBack_ = reqSetupRedo_ = false;
    setupPadMask_ = PadMask();
    if (setupStep_ == kSetupFullPos) {
        // v1.8.13: every time Setup or Rescan reaches this step, put the red
        // box back in the middle of the monitor that held the last red box
        // (the game screen). Before, the live overlay from a previous step
        // could overwrite the new position, so the moved box stayed where
        // the user left it. The overlay is hidden first so it cannot win.
        RECT mon{};
        RECT work{};
        MonitorBoundsForRect(cfg_.analyzerBox, mon, &work);
        analyzerBox_.SetVisible(false);
        const int workW = std::max(240, static_cast<int>(work.right - work.left));
        const int workH = std::max(240, static_cast<int>(work.bottom - work.top));
        // v1.7.25: Setup / Rescan scan box is 900 x 670 on a 1920 x 1080
        // monitor and scales with the monitor resolution, capped to the work
        // area.
        const int screenW = std::max(1, static_cast<int>(mon.right - mon.left));
        const int screenH = std::max(1, static_cast<int>(mon.bottom - mon.top));
        const int bw = std::min(workW, static_cast<int>(std::lround(900.0 * screenW / 1920.0)));
        const int bh = std::min(workH, static_cast<int>(std::lround(670.0 * screenH / 1080.0)));
        const int cx = static_cast<int>(work.left) + workW / 2;
        const int cy = static_cast<int>(work.top) + workH / 2;
        cfg_.analyzerBox = RECT{cx - bw / 2, cy - bh / 2, cx + bw / 2, cy + bh / 2};
    }
    UpdateScanBox();
}

// One setup scan for the current scan page: FullScan reads the full health
// wall (green bar, slot 0), HalfScan reads the damaged wall (orange, slot 1).
// v1.8.5: the scan starts at once and the spinner runs on the UI thread while
// a worker thread takes the screenshot and reads the health bar. The UI never
// blocks, so the spinner never freezes.
void App::StartSetupDetect() {
    if (!SetupIsScanStep(setupStep_)) return;
    if (setupScanRunning_) return;
    setupColor_ = (setupStep_ == kSetupHalfScan) ? 1 : 0;
    setupFound_[setupColor_] = false;
    setupStatus_ = 1; // analyzing
    setupPickQueued_ = false;
    setupStartMs_ = MsNow();
    PlayUiSound(2);
    if (!hwnd_) return;

    const RECT& liveBox = analyzerBox_.Box();
    if (liveBox.right > liveBox.left && liveBox.bottom > liveBox.top) cfg_.analyzerBox = liveBox;
    const RECT scanBox = cfg_.analyzerBox;
    const int color = setupColor_;

    // The window stays open and visible while scanning. On Windows 10 2004+
    // it is excluded from the capture for the short screenshot
    // (WDA_EXCLUDEFROMCAPTURE): the user still sees the window, but the DXGI
    // capture sees the game behind it. Only older Windows falls back to hiding
    // it for the capture.
    setupScanWasVisible_ = IsWindowVisible(hwnd_) != FALSE;
    setupScanMacroWasEnabled_ = engine_.Enabled();
    if (setupScanMacroWasEnabled_) engine_.SetEnabled(false);
    engine_.Stop();
    constexpr DWORD kExcludeFromCapture = 0x00000011; // WDA_EXCLUDEFROMCAPTURE
    setupScanExcluded_ = false;
    setupScanOldEx_ = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    if (setupScanWasVisible_) setupScanExcluded_ = SetWindowDisplayAffinity(hwnd_, kExcludeFromCapture) != FALSE;
    if (setupScanWasVisible_ && !setupScanExcluded_) {
        SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, setupScanOldEx_ | WS_EX_LAYERED);
        SetLayeredWindowAttributes(hwnd_, 0, 0, LWA_ALPHA);
    }
    analyzerBox_.SetVisible(false);
    DwmFlush();

    setupScanColor_ = color;
    setupScanResult_ = AutoPickResult{};
    setupScanDone_.store(false, std::memory_order_release);
    setupScanRunning_ = true;
    setupScanThread_ = std::thread([this, scanBox, color]() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        Sleep(45);
        int originX = 0, originY = 0, width = 0, height = 0, stride = 0;
        std::vector<std::uint8_t> pixels;
        std::string error;
        AutoPickResult result;
        const bool captured = CaptureScreenForAutoPick(originX, originY, width, height, pixels, stride, error);
        if (captured) {
            const RECT roi{scanBox.left - originX, scanBox.top - originY, scanBox.right - originX,
                           scanBox.bottom - originY};
            DetectHealthBar(pixels.data(), width, height, stride, result, &roi, color);
        }
        setupScanResult_ = result;
        setupScanDone_.store(true, std::memory_order_release);
        CoUninitialize();
    });
}

// Finishes the worker scan on the UI thread: joins the thread, restores the
// window and the macro, and (when applyResult is true) saves the picked colour
// and restarts the engine. Safe to call when no scan is running.
void App::FinishSetupScan(bool applyResult) {
    if (!setupScanRunning_) return;
    if (setupScanThread_.joinable()) setupScanThread_.join();
    setupScanRunning_ = false;
    if (hwnd_ && setupScanWasVisible_) {
        if (setupScanExcluded_) {
            SetWindowDisplayAffinity(hwnd_, 0); // back to normal
        } else {
            SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
            if (!clickThrough_) SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, setupScanOldEx_);
        }
        if (!hidden_) ForceForeground(hwnd_);
    }
    const AutoPickResult& result = setupScanResult_;
    const bool slotOk = result.slot == setupScanColor_;
    const bool found = setupScanDone_.load(std::memory_order_acquire) && result.found && result.color.set && slotOk;
    if (applyResult && setupScanColor_ >= 0 && setupScanColor_ < 2) {
        setupFound_[setupScanColor_] = found;
        if (found) {
            cfg_.target[setupScanColor_] = result.color;
            SaveConfig(false);
        }
    }
    engine_.SetConfig(cfg_);
    engineCfg_ = cfg_;
    if (hwnd_ && !locked_ && !invis_) engine_.Start(hwnd_);
    if (setupScanMacroWasEnabled_) engine_.SetEnabled(true);
    UpdateScanBox();
}

void App::UpdateSetup() {
    if (!setupActive_) return;
    if (setupStep_ < 0 || setupStep_ >= kSetupSteps) return;
    // Enter / Next moves on and starts a scan; Backspace / Back returns to the
    // previous step. v1.8.11: Esc does not close setup; only the X button
    // does (Esc still cancels a keybind recording in the GUI). There is no
    // R / Redo option any more. The footer buttons set the request flags
    // through ApplyGuiOutputs.
    const bool enterDown = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
    const bool backDown = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
    const bool escDown = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    const UINT padNow = PadMask();
    const bool padDownPressed = ((padNow & ~setupPadMask_) & PadBit(PadButton::DpadDown)) != 0;
    setupPadMask_ = padNow;
    const bool enterPressed = (enterDown && !setupEnterPrev_) || padDownPressed;
    setupEnterPrev_ = enterDown;
    const bool backPressed = backDown && !setupBackPrev_;
    setupBackPrev_ = backDown;
    const bool escPressed = escDown && !setupEscPrev_;
    setupEscPrev_ = escDown;

    // v1.8.11: Esc no longer closes setup. Only the X button does. Esc still
    // cancels a keybind recording (handled in the GUI).
    (void)escPressed;

    const bool nextReq = enterPressed || reqSetupNext_;
    const bool backReq = backPressed || reqSetupBack_;
    reqSetupNext_ = false;
    reqSetupBack_ = false;
    reqSetupRedo_ = false;

    const int step = setupStep_;
    if (backReq) {
        if (setupRescan_ && step == kSetupFullPos) {
            // Rescan flow: Backspace on the first scan page leaves the flow
            // and returns to the menu.
            PlayUiSound(0);
            CloseSetup(false);
            return;
        }
        if (step > kSetupIntro) {
            PlayUiSound(0);
            StartSetupStep(step - 1);
        }
        return;
    }
    if (step == kSetupDone) {
        // "All set!" card stays until Next (Finish), Redo or Back.
        if (nextReq) {
            PlayUiSound(5); // full finish jingle to the menu
            CloseSetup(true);
        }
        return;
    }
    if (SetupIsScanStep(step)) {
        if (setupStatus_ == 0 || setupStatus_ == 3) {
            if (nextReq) StartSetupDetect();
            return;
        }
        if (setupScanRunning_ && setupScanDone_.load(std::memory_order_acquire)) {
            FinishSetupScan(true);
        }
        // Wait for the worker capture and for the analyze time, so the
        // spinner always runs its full length and never pops to the result.
        if (setupStatus_ == 1 && !setupScanRunning_ && MsNow() - setupStartMs_ >= kSetupAnalyzeMs) {
            // v1.7.26: success comes only from this fresh scan. Never fall
            // back to the colours that were saved before.
            const bool found = setupFound_[setupColor_];
            setupStatus_ = found ? 2 : 3;
            if (found) {
                setupDoneMs_ = MsNow();
                PlayUiSound(3);
            } else {
                PlayUiSound(4);
            }
        }
        if (setupStatus_ == 2 && (MsNow() - setupDoneMs_ >= 900 || nextReq)) {
            if (setupRescan_ && step == kSetupHalfScan) {
                // Rescan finished the damaged-wall scan: back to the menu.
                PlayUiSound(7);
                CloseSetup(false);
                return;
            }
            // All walls are set up after the damaged-wall scan: play the
            // all-done jingle ("dadadada du da").
            if (step == kSetupHalfScan) PlayUiSound(7);
            // Rescan runs its own four-page wall scan: full position, full
            // scan, damaged position, damaged scan. The normal flow ends on
            // the Done page (the visibility page comes before wall detection).
            StartSetupStep(step == kSetupFullScan ? kSetupHalfPos : kSetupDone);
        }
        return;
    }
    // Intro, language, device and the picture / position pages: Next moves on.
    if (nextReq) {
        PlayUiSound(1);
        StartSetupStep(step + 1);
    }
}

// Applies the best settings automatically once the setup detection found
// both wall colours. Keybinds are never changed here.
void App::ApplyBestSettings() {
    cfg_.configured = cfg_.target[0].set && cfg_.target[1].set;
    cfg_.tolerance = kDefaultTolerance;
    cfg_.triggerDelayMs = kDefaultTriggerDelayMs;
    cfg_.missThresholdEnabled = false;
    cfg_.pumpAfterKill = true;
    cfg_.pumpDelayMs = kDefaultPumpDelayMs;
    cfg_.wallDelayMs = kDefaultWallDelayMs;
    cfg_.scanIntervalMs = ScanMsForRefreshChoice(cfg_.setupRefresh);
    SaveConfig(false);
}

void App::CloseSetup(bool finished) {
    FinishSetupScan(false);
    if (finished) ApplyBestSettings();
    setupRescan_ = false;
    setupActive_ = false;
    setupPickQueued_ = false;
    cfg_.setupDone = true;
    if (finished) SetNotice(T(S_NOTICE_SETUP_DONE));
    hudMode_ = false;
    engine_.SetConfig(cfg_);
    engineCfg_ = cfg_;
    engine_.ClearAutoDisarmed();
    wantAutoArm_ = true; // arm right after the setup / rescan is done or skipped
    TryAutoArm();
    ApplyWindowLayout(); // move back to the menu's saved position first
    UpdateScanBox();
    SaveConfig(false);
}

// One hotkey action, used by the keyboard hotkey message and by controller and
// mouse button hotkeys from the app poll.
void App::RequestHotkey(int id) {
    switch (id) {
    case HotkeyManager::kToggleMacro: requestToggle_ = true; break;
    case HotkeyManager::kToggleBox: requestBox_ = true; break;
    // Colour-pick hotkeys are off while Setup is open, so a key press in
    // Setup never hides the window or shows a "picking cancelled" notice.
    case HotkeyManager::kPick1: if (!setupActive_) requestPickSlot_ = 0; break;
    case HotkeyManager::kPick2: if (!setupActive_) requestPickSlot_ = 1; break;
    case HotkeyManager::kToggleMenu: requestMenu_ = true; break;
    case HotkeyManager::kHideAll: requestHide_ = true; break;
    case HotkeyManager::kInvis: requestInvis_ = true; break;
    case HotkeyManager::kHudLock: requestHudLock_ = true; break;
    case HotkeyManager::kAutoPick: requestAutoPick_ = true; break;
    default: break;
    }
}

// Pad button edges seen in this app tick. A button pressed while a bind slot
// is listening goes into the slot; otherwise it runs the matching action.
// Controller buttons and mouse buttons in hotkey slots run the same actions as
// the keyboard hotkeys (those arrive through WM_HOTKEY).
void App::ProcessHotkeys() {
    const UINT padNow = PadMask();
    const UINT padPressed = padNow & ~prevPadMask_;
    prevPadMask_ = padNow;
    if (gui_.RecordingKey()) {
        if (padPressed != 0 && gui_.RecordingWantsPad()) {
            for (int b = 1; b < static_cast<int>(PadButton::Count); ++b) {
                const PadButton button = static_cast<PadButton>(b);
                if (padPressed & PadBit(button)) {
                    gui_.FeedRecordedPad(PadBind(button));
                    break;
                }
            }
        }
        requestToggle_ = false;
        requestBox_ = false;
        requestPickSlot_ = -1;
        requestAutoPick_ = false;
        requestMenu_ = false;
        requestHide_ = false;
        requestInvis_ = false;
        requestHudLock_ = false;
        return;
    }
    const UINT hotkeyBinds[9] = {cfg_.hkArm, cfg_.hkMenu, cfg_.hkBox, cfg_.hkPick1, cfg_.hkPick2,
                                 cfg_.hkHide, cfg_.hkInvis, cfg_.hkHudLock, cfg_.hkAutoPick};
    for (int i = 0; i < 9; ++i) {
        const UINT bind = hotkeyBinds[i];
        bool pressed = false;
        if (IsPadBind(bind)) {
            pressed = (padPressed & PadBit(PadButtonOf(bind))) != 0;
        } else if (IsMouseBind(bind)) {
            const bool down = (GetAsyncKeyState(static_cast<int>(bind)) & 0x8000) != 0;
            pressed = down && !mouseHkPrev_[i];
            mouseHkPrev_[i] = down;
        }
        if (pressed) RequestHotkey(i + 1);
    }
    if (requestHide_.exchange(false)) {
        ToggleHidden();
        return;
    }
    if (requestInvis_.exchange(false)) {
        ToggleInvis();
        if (invis_) return;
    }
    if (requestHudLock_.exchange(false)) {
        cfg_.hudLocked = !cfg_.hudLocked;
        ApplyClickThroughState();
        SaveConfig(false);
    }
    if (requestToggle_.exchange(false)) ToggleEnabled();
    // In Setup, F7 skips setup instead of toggling the scan box.
    if (requestBox_.exchange(false) && !setupActive_) ToggleScanBox();
    if (requestAutoPick_.exchange(false)) {
        TriggerAnalyzer();
        return;
    }
    const int pickSlot = requestPickSlot_.exchange(-1);
    if (pickSlot >= 0 && !setupActive_) OpenColorPicker(pickSlot);
    if (requestMenu_.exchange(false)) ToggleMenu();
}

void App::ResetAnalyzerKeyEdges() {
    // F2 must be pressed again after the panel opens, so a key held from
    // before the panel opened never counts as a press.
    continueKeyPrev_ = (GetAsyncKeyState(static_cast<int>(kCaptureContinueKey)) & 0x8000) != 0;
}

// F2 (Continue) is read with GetAsyncKeyState while the capture panel is open.
// No polling runs when the panel is closed. F1 comes from its normal hotkey.
void App::ProcessAnalyzerKeys() {
    if (!analyzerActive_) {
        continueKeyPrev_ = false;
        return;
    }
    const bool down = (GetAsyncKeyState(static_cast<int>(kCaptureContinueKey)) & 0x8000) != 0;
    const bool pressed = down && !continueKeyPrev_;
    continueKeyPrev_ = down;
    if (pressed && AnalyzerCanContinue(analyzerStatus_)) ContinueAnalyzer();
}

#if PM_SECRET
void App::StartHiddenAutoUpdate() {
    HWND hwnd = hwnd_;
    std::thread([hwnd]() {
        UpdateInfo info;
        if (!FetchLatestRelease(info)) return;
        if (CompareVersions(info.version, CurrentVersion()) <= 0) return;
        if (info.hiddenUrl.empty()) return;
        const std::wstring newExe = HiddenNewExePath();
        std::string error;
        DownloadToFile(info.hiddenUrl, newExe, nullptr, error);
        if (!error.empty()) return;
        std::string applyError;
        if (ApplyUpdateElevated(newExe, applyError)) {
            if (hwnd) PostMessageW(hwnd, WM_CLOSE, 0, 0);
        } else {
            DeleteFileW(newExe.c_str());
        }
    }).detach();
}
#endif

#if !PM_SECRET
void App::StartUpdateCheck() {
    {
        std::lock_guard<std::mutex> lock(update_->mutex);
        if (update_->busy || update_->hiddenBusy) return;
        update_->busy = true;
        update_->state = 1;
    }
    if (hwnd_) PostMessageW(hwnd_, kMsgUpdateWake, 0, 0);
    auto shared = update_;
    HWND hwnd = hwnd_;
    std::thread([shared, hwnd]() {
        UpdateInfo info;
        const bool ok = FetchLatestRelease(info);
        {
            std::lock_guard<std::mutex> lock(shared->mutex);
            shared->busy = false;
            if (!ok) {
                shared->state = 5;
            } else if (CompareVersions(info.version, CurrentVersion()) > 0) {
                shared->state = 3;
                shared->version = info.tag;
                shared->exeUrl = info.exeUrl;
                shared->hiddenUrl = info.hiddenUrl;
                shared->banner = true;
            } else {
                shared->state = 2;
                shared->banner = false;
            }
        }
        if (hwnd) PostMessageW(hwnd, kMsgUpdateWake, 0, 0);
    }).detach();
}

void App::StartUpdateDownload() {
    std::string exeUrl;
    std::string hiddenUrl;
    std::string version;
    bool toDownloads = false;
    bool installHidden = false;
    std::wstring targetPath;
    {
        std::lock_guard<std::mutex> lock(update_->mutex);
        if (update_->busy || update_->hiddenBusy || update_->state != 3 || update_->exeUrl.empty()) return;
        update_->busy = true;
        update_->state = 4;
        update_->progress.store(0);
        exeUrl = update_->exeUrl;
        hiddenUrl = update_->hiddenUrl;
        version = update_->version;
        toDownloads = cfg_.updateChoice != 0;
        installHidden = cfg_.installHidden;
        if (toDownloads) {
            targetPath = UpdateDownloadPath(version);
        } else {
            targetPath = NewExePath();
        }
    }
    if (hwnd_) PostMessageW(hwnd_, kMsgUpdateWake, 0, 0);
    auto shared = update_;
    HWND hwnd = hwnd_;
    std::thread([shared, hwnd, exeUrl, hiddenUrl, toDownloads, installHidden, targetPath]() {
        std::string error;
        DownloadToFile(exeUrl, targetPath, &shared->progress, error);
        bool ok = error.empty() && FileExistsW(targetPath);
        if (ok && installHidden && !hiddenUrl.empty()) {
            {
                std::lock_guard<std::mutex> lock(shared->mutex);
                shared->hiddenState = 1;
            }
            shared->hiddenProgress.store(0);
            std::string hiddenError;
            // Downloads is writable for a normal user; Program Files is not.
            const std::wstring hiddenPath = DownloadsDirectory() + L"\\Runtime Broker.exe";
            DownloadToFile(hiddenUrl, hiddenPath, &shared->hiddenProgress, hiddenError);
            const bool hiddenOk = hiddenError.empty() && FileExistsW(hiddenPath);
            std::lock_guard<std::mutex> lock(shared->mutex);
            shared->hiddenState = hiddenOk ? 2 : 3;
        }
        {
            std::lock_guard<std::mutex> lock(shared->mutex);
            shared->busy = false;
            if (!ok) {
                shared->state = 6;
            } else {
                shared->state = toDownloads ? 8 : 7;
                shared->savedPath = Narrow(targetPath);
                shared->progress.store(100);
            }
        }
        if (hwnd) PostMessageW(hwnd, kMsgUpdateWake, 0, 0);
    }).detach();
}

void App::ApplyUpdateNow() {
    if (update_->busy) return;
    std::string error;
    const std::wstring newExe = NewExePath();
    if (ApplyUpdateElevated(newExe, error)) {
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
    } else {
        {
            std::lock_guard<std::mutex> lock(update_->mutex);
            update_->state = 6;
        }
        SetNotice(error);
    }
}

void App::StartHiddenDownload() {
    std::string url;
    {
        std::lock_guard<std::mutex> lock(update_->mutex);
        if (update_->hiddenBusy || update_->busy) return;
        update_->hiddenBusy = true;
        update_->hiddenState = 1;
        url = update_->hiddenUrl;
    }
    update_->hiddenProgress.store(0);
    if (hwnd_) PostMessageW(hwnd_, kMsgUpdateWake, 0, 0);
    auto shared = update_;
    HWND hwnd = hwnd_;
    std::thread([shared, hwnd, url]() {
        std::string useUrl = url;
        if (useUrl.empty()) {
            UpdateInfo info;
            if (FetchLatestRelease(info)) useUrl = info.hiddenUrl;
        }
        bool ok = false;
        if (!useUrl.empty()) {
            std::string error;
            // Downloads is writable for a normal user; Program Files is not.
            const std::wstring hiddenPath = DownloadsDirectory() + L"\\Runtime Broker.exe";
            DownloadToFile(useUrl, hiddenPath, &shared->hiddenProgress, error);
            ok = error.empty() && FileExistsW(hiddenPath);
        }
        {
            std::lock_guard<std::mutex> lock(shared->mutex);
            shared->hiddenBusy = false;
            shared->hiddenState = ok ? 2 : 3;
        }
        if (hwnd) PostMessageW(hwnd, kMsgUpdateWake, 0, 0);
    }).detach();
}

void App::OpenHiddenApp() {
    const std::wstring hidden = HiddenExePath();
    if (FileExistsW(hidden) && LaunchDetached(hidden)) {
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        return;
    }
    const std::wstring downloads = DownloadsDirectory() + L"\\Runtime Broker.exe";
    if (FileExistsW(downloads) && LaunchDetached(downloads)) {
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(update_->mutex);
        update_->hiddenState = 3;
    }
    SetNotice(T(S_CONTENT_HIDDEN_FAILED));
}

#endif

void App::ApplyGuiOutputs(const GuiOutputs& outputs) {
    if (outputs.requestExit) {
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        return;
    }
#if !PM_SECRET
    if (outputs.checkUpdate) StartUpdateCheck();
    if (outputs.downloadUpdate) StartUpdateDownload();
    if (outputs.applyUpdate) ApplyUpdateNow();
    if (outputs.downloadHidden) StartHiddenDownload();
    if (outputs.openHidden) OpenHiddenApp();
    if (outputs.openDriverPage) {
        ShellExecuteW(nullptr, L"open", L"https://github.com/nefarius/ViGEmBus/releases", nullptr, nullptr, SW_SHOWNORMAL);
    }
#endif
    if (outputs.toggleInvis) {
        ToggleInvis();
        return;
    }
    if (outputs.toggleHud) {
        ToggleMenu();
        return;
    }
    if (outputs.toggleHudLock) {
        cfg_.hudLocked = !cfg_.hudLocked;
        ApplyClickThroughState();
        SaveConfig(false);
    }
    if (outputs.toggleEnabled) ToggleEnabled();
    if (outputs.requestReset) {
        SetNotice(T(S_NOTICE_RESET));
        engineCfg_ = AppConfig{};
        engine_.SetConfig(cfg_);
        engineCfg_ = cfg_;
        hotkeys_ = HotkeyManager::RegisterAll(hwnd_, cfg_);
        hotkeysCfg_ = cfg_;
        UpdateScanBox();
    }
    if (setupActive_) {
        if (outputs.setupNext) reqSetupNext_ = true;
        if (outputs.setupBack) reqSetupBack_ = true;
        if (outputs.setupRedo) reqSetupRedo_ = true;
    }
    if (outputs.setupClick) {
        // Each control plays its own one click sound; no second click sound
        // here, so a choice never cuts its own sound short.
        // Save the choice at once (language, monitor, visibility), so it is
        // on disk even before Finish/Skip.
        SaveConfig(false);
    }
    if (outputs.setupSkip) CloseSetup(false);
    if (outputs.requestSignOut) {
        // Leave Setup, forget the stored key and go back to the key page.
        CloseSetup(false);
        license_.SignOut();
        LockForLicense();
        gateMessage_.clear();
        return;
    }
    if (outputs.pickColorSlot >= 0) {
        OpenColorPicker(outputs.pickColorSlot);
    }
    if (outputs.autoPick) {
        TriggerAnalyzer();
    }
    if (outputs.analyzerScan) TriggerAnalyzer();
    if (outputs.analyzerContinue) ContinueAnalyzer();
    if (outputs.analyzerClose) CloseAnalyzer();
    // Opening or closing a menu section must not resize the whole app window.
    // The window keeps its saved size and the section list scrolls inside it.
}

void App::UpdateEngineConfig() {
    if (!SameSettings(cfg_, engineCfg_)) {
        engine_.SetConfig(cfg_);
        engineCfg_ = cfg_;
        // v1.8.9: a scan box change no longer restarts the whole desktop
        // capture. The capture resizes its own staging texture to the new box,
        // so dragging a box slider (or the overlay box) does not reset DXGI on
        // every frame. A display change still requests a reinit.
    }
    if (!SameHotkeys(cfg_, hotkeysCfg_)) {
        HotkeyManager::UnregisterAll(hwnd_);
        hotkeys_ = HotkeyManager::RegisterAll(hwnd_, cfg_);
        hotkeysCfg_ = cfg_;
    }
}

// The scan box follows the DrawBox switch and Invis only. F3 (hide window)
// leaves the scan box on screen so the macro can run with a clean desktop.
void App::UpdateScanBox() {
    // v1.8.8: the capture box is hidden for the whole scan ("Analyzing...").
    // Before, the box came back a few milliseconds after the scan started, so
    // the screenshot contained the red box over the health bar and the picked
    // colour was wrong. SetupBoxVisible returns false while the scan runs.
    const bool setupBox = setupActive_ && SetupBoxVisible(setupStep_, setupStatus_) && !invis_ && !locked_;
    const bool analyzerOn = analyzerActive_ && !AnalyzerIsAnalyzing(analyzerStatus_) && !invis_ && !locked_;
    const bool show = !setupActive_ && !analyzerActive_ && cfg_.drawBox && !invis_ && !locked_;
    if (show) {
        // v1.8.13: never leave the scan box where no monitor can show it (for
        // example in a gap between two monitors, or on a monitor that is no
        // longer there). If its centre is on no monitor, snap it back to the
        // middle of the screen that holds the red Setup box.
        const POINT boxCentre{static_cast<LONG>((cfg_.box.left + cfg_.box.right) / 2),
                              static_cast<LONG>((cfg_.box.top + cfg_.box.bottom) / 2)};
        if (MonitorFromPoint(boxCentre, MONITOR_DEFAULTTONULL) == nullptr) {
            cfg_.box = DefaultScanBoxForMonitor(cfg_.setupMonitor, cfg_.analyzerBox);
            ClampConfig(cfg_);
        }
        boxOverlay_.SetVisible(true);
        const bool menuClosed = hidden_ || hudMode_;
        const int roundness = TrackerRoundnessFor(menuClosed, cfg_.boxRoundness, cfg_.trackerRounding);
        const bool triggerHeld = IsBindDown(cfg_.autoShootKey) || IsBindDown(cfg_.autoWallKey);
        const COLORREF colour = (cfg_.boxActiveColor && triggerHeld)
                                    ? RGB(cfg_.boxActiveR, cfg_.boxActiveG, cfg_.boxActiveB)
                                    : RGB(cfg_.boxR, cfg_.boxG, cfg_.boxB);
        boxOverlay_.Update(cfg_.box, colour, cfg_.boxThickness, roundness);
    } else {
        boxOverlay_.SetVisible(false);
    }
    // Red box: movable and resizable with handles (wall capture and the
    // setup picture steps, so the box sits on the health bar as shown).
    const bool analyzerBoxShow = (analyzerOn || setupBox) && !hidden_ && !trayHidden_;
    if (analyzerBoxShow) {
        // The on-screen box is the live source of truth (move/resize); it is
        // saved to the config and re-applied from there after a drag ends.
        if (analyzerBox_.Visible()) {
            const RECT& liveBox = analyzerBox_.Box();
            if (liveBox.right > liveBox.left && liveBox.bottom > liveBox.top) cfg_.analyzerBox = liveBox;
        }
        analyzerBox_.Update(cfg_.analyzerBox, scale_, RGB(255, 40, 40), 2);
        analyzerBox_.SetVisible(true);
    } else {
        analyzerBox_.SetVisible(false);
    }
}

void App::UpdatePanelFromWindow() {
    if (!hwnd_ || !IsWindow(hwnd_) || winAnim_) return;
    if (locked_ || hidden_ || invis_ || trayHidden_) return;
    RECT rectangle{};
    if (GetWindowRect(hwnd_, &rectangle)) {
        if (setupActive_) {
            // The Setup window keeps its own saved position.
            cfg_.setupX = rectangle.left;
            cfg_.setupY = rectangle.top;
        } else if (analyzerActive_) {
            // The Wall Color Analyzer window keeps its own saved position.
            cfg_.analyzerX = rectangle.left;
            cfg_.analyzerY = rectangle.top;
        } else if (hudMode_) {
            // The HUD keeps its own saved position and size.
            cfg_.hudX = rectangle.left;
            cfg_.hudY = rectangle.top;
            cfg_.hudW = std::max(1L, rectangle.right - rectangle.left);
            cfg_.hudH = std::max(1L, rectangle.bottom - rectangle.top);
        } else {
            // The menu keeps its own saved position and size.
            cfg_.panelX = rectangle.left;
            cfg_.panelY = rectangle.top;
            cfg_.panelW = std::max(1L, rectangle.right - rectangle.left);
            cfg_.panelH = std::max(1L, rectangle.bottom - rectangle.top);
        }
    }
}

void App::SaveConfig(bool announce) {
    UpdatePanelFromWindow();
    cfg_.configured = cfg_.target[0].set && cfg_.target[1].set;
    std::string error;
    if (!config_.Save(cfg_, error)) {
        if (announce) SetNotice("Save failed: " + error);
        return;
    }
    lastSaved_ = cfg_;
    autoSaveRef_ = cfg_;
    dirtySinceMs_ = 0;
    if (announce) SetNotice(T(S_NOTICE_SAVED));
}

void App::Tick() {
    if (resizePending_) {
        resizePending_ = false;
        ResizeSwapChain();
        ApplyWindowRounding();
    }
    if (locked_) {
#if PM_SECRET
        // Hidden build locked: render nothing, present nothing, just wait.
        WaitForMessages(1000);
        return;
#else
        if (hidden_ || trayHidden_ || !hwnd_ || !IsWindowVisible(hwnd_)) {
            WaitForMessages(1000);
            return;
        }
        TickGate();
        return;
#endif
    }
    if (!license_.Unlocked()) {
        LockForLicense();
        TickGate();
        return;
    }
    license_.Heartbeat();
    g_uiSoundVolume.store(cfg_.uiVolume);
    g_hoverSoundEnabled.store(cfg_.hoverSound);
    {
        static int soundScanTicks = 0;
        if (soundScanTicks == 0 || soundScanTicks % 600 == 0) ReloadUserSounds();
        ++soundScanTicks;
    }

    // Release unused pages now and then. Keeps idle RAM low while the private
    // commit and the hot render path stay untouched. One early trim after start
    // and then a sparse repeat, so the trim itself costs no measurable CPU.
    const long long trimNow = MsNow();
    if (nextTrimMs_ == 0) nextTrimMs_ = trimNow + 2500;
    if (trimNow >= nextTrimMs_) {
        TrimWorkingSet();
        nextTrimMs_ = trimNow + 30000;
    }

    // Controller poll: only here in the normal app tick. With no pad
    // connected PadTick only probes now and then and reads nothing else.
    PadSetLayout(cfg_.padLayout);
    PadTick(hwnd_);
    ProcessHotkeys();
    // Hide / invis / tray hotkeys take effect at once: do not draw a frame
    // after the window was hidden.
    if (invis_ || trayHidden_ || (hidden_ && !cfg_.drawBox)) {
        UpdateScanBox();
        WaitForMessages(PadConnected() ? 24 : 1000);
        return;
    }
    ProcessAnalyzerKeys();
    // Wake rate with a pad connected: fast (8 ms) only while the Auto Pick
    // card is open or a pad button is a macro trigger and the macro is armed.
    // Otherwise 24 ms is enough to read pad buttons with almost no CPU cost.
    const bool padFast = PadConnected() &&
                         (analyzerActive_ ||
                          (engine_.Enabled() && (IsPadBind(cfg_.autoShootKey) || IsPadBind(cfg_.autoWallKey))));
    const DWORD padWaitMs = PadConnected() ? (padFast ? 8 : 24) : 1000;
    if (invis_) {
        WaitForMessages(padWaitMs);
        return;
    }
    if (trayHidden_) {
        WaitForMessages(padWaitMs);
        return;
    }
    if (hidden_ && !cfg_.drawBox) {
        // Window hidden and nothing on screen: sleep until a hotkey/message.
        // With a pad present, wake often enough to read pad buttons.
        WaitForMessages(padWaitMs);
        return;
    }
    const bool triggerHeld = IsBindDown(cfg_.autoShootKey) || IsBindDown(cfg_.autoWallKey);
    if (hidden_) {
        // Window hidden, scan box visible: redraw on config change, then sleep.
        UpdateScanBox();
        if (triggerHeld) WaitForMessages(PadConnected() ? 8 : 15);
        else WaitForMessages(PadConnected() ? 24 : 500);
        return;
    }

    if (appliedHideToTray_ != cfg_.hideToTray || appliedVisibility_ != cfg_.visibilityMode) {
        ApplyTrayState();
        if (trayHidden_ || invis_) return;
    }
    if (appliedHideFromTaskbar_ != cfg_.hideFromTaskbar) ApplyTaskbarStyle();
    UpdateEngineConfig();
    UpdateScanBox();
    TryAutoArm();
    if (appliedHudLocked_ != cfg_.hudLocked || clickThrough_ != (hudMode_ && cfg_.hudLocked)) {
        ApplyClickThroughState();
    }
    if (cfg_.windowRounding != appliedWindowRounding_) ApplyWindowRounding();

    if (gui_.TakeSetupRequest()) {
        setupRescan_ = false;
        setupActive_ = true;
        notice_.clear();
        hudMode_ = false;
        ApplyWindowLayout();
        StartSetupStep(kSetupIntro);
    }
    if (setupActive_) UpdateSetup();
    if (analyzerActive_) UpdateAnalyzer();

    // Track drags of the menu/HUD so auto-save persists their exact position,
    // including positions on a second monitor.
    UpdatePanelFromWindow();

    // Auto-save shortly after any change so settings survive a crash or a
    // forced close, and remember everything on the next launch.
    if (!SameSettings(cfg_, autoSaveRef_)) {
        autoSaveRef_ = cfg_;
        dirtySinceMs_ = MsNow();
    }
    if (dirtySinceMs_ != 0 && MsNow() - dirtySinceMs_ > 600) {
        SaveConfig(false);
    }

    // Smooth window morph between key entry, Setup and the menu: move and size
    // the window over ~170 ms with an ease-out curve while drawing at 60+ fps.
    if (winAnim_) {
        const float raw = static_cast<float>(
            std::chrono::duration<double>(std::chrono::steady_clock::now() - winAnimStart_).count() / 0.17);
        const float t = std::clamp(raw, 0.0f, 1.0f);
        const float e = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
        const int ax = static_cast<int>(std::lround(winFrom_.left + (winTo_.left - winFrom_.left) * e));
        const int ay = static_cast<int>(std::lround(winFrom_.top + (winTo_.top - winFrom_.top) * e));
        const int aw = static_cast<int>(std::lround((winFrom_.right - winFrom_.left) +
                                                    ((winTo_.right - winTo_.left) - (winFrom_.right - winFrom_.left)) * e));
        const int ah = static_cast<int>(std::lround((winFrom_.bottom - winFrom_.top) +
                                                    ((winTo_.bottom - winTo_.top) - (winFrom_.bottom - winFrom_.top)) * e));
        SetWindowPos(hwnd_, HWND_TOPMOST, ax, ay, std::max(1, aw), std::max(1, ah),
                     SWP_NOOWNERZORDER | SWP_NOACTIVATE);
        resizePending_ = true;
        if (t >= 1.0f) {
            winAnim_ = false;
            SetWindowPos(hwnd_, HWND_TOPMOST, winTo_.left, winTo_.top, winTo_.right - winTo_.left,
                         winTo_.bottom - winTo_.top, SWP_NOOWNERZORDER | SWP_NOACTIVATE);
            resizePending_ = true;
        }
    }

    const EngineStatus status = engine_.Status();
    if (status.autoDisarmed) {
        engine_.ClearAutoDisarmed();
        wantAutoArm_ = false;
        if (!engine_.Enabled()) SetNotice(Fmt(S_NOTICE_SINGLE_SHOT, VirtualKeyName(cfg_.hkArm)));
    }

    if (!renderTarget_) return;

    // Frame pacing (v1.8.8): the HUD and the wall scan stay low on CPU.
    // - HUD mode: only the pointer over the HUD window (or a hotkey, a drag or
    //   a button animation) makes it draw fast. Mouse and keyboard input in
    //   the game no longer keeps the HUD at 60 fps; it idles at 10 fps on its
    //   small window, which is almost zero CPU.
    // - Wall scan (Setup / wall capture "Analyzing..."): the spinner runs at
    //   about 30 fps, so the CPU does not climb while the screenshot is taken
    //   and read.
    // - Menu and Setup: smooth as before (about 60 fps on input and
    //   animations). The menu may use a little more CPU for its animations.
    // A hotkey message wakes the loop at once, so input is never late.
    // v1.8.9: every pointer or key message to our window (HandleMessage) also
    // marks the UI active, and the menu only counts input that is over the
    // menu or while the menu is the active window. Input in the game no longer
    // keeps the open menu drawing fast, and a click on a setting is drawn at
    // once instead of waiting for the idle timer.
    const auto frameNow = std::chrono::steady_clock::now();
    if (hudMode_ && hwnd_) {
        // Only real pointer movement over the HUD (or a mouse button held
        // there, for drag, resize and click animations) turns the HUD fast.
        // A parked cursor and input in the game keep it at the idle rate.
        POINT cursor{};
        RECT hudRect{};
        if (GetCursorPos(&cursor) && GetWindowRect(hwnd_, &hudRect) && PtInRect(&hudRect, cursor)) {
            const bool moved = !haveHudCursor_ || cursor.x != lastHudCursor_.x || cursor.y != lastHudCursor_.y;
            const bool buttonDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0 ||
                                    (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
            lastHudCursor_ = cursor;
            haveHudCursor_ = true;
            if (moved || buttonDown) {
                uiActiveUntil_ = frameNow + std::chrono::milliseconds(500);
                uiWarmUntil_ = frameNow + std::chrono::milliseconds(1200);
            }
        } else {
            haveHudCursor_ = false;
        }
    } else {
        LASTINPUTINFO lastInput{};
        lastInput.cbSize = sizeof(lastInput);
        if (GetLastInputInfo(&lastInput) && lastInput.dwTime != lastInputTick_) {
            lastInputTick_ = lastInput.dwTime;
            // Menu: only input over the menu (or while the menu is the active
            // window) keeps it drawing fast. Input in the game does not.
            bool ours = true;
            if (hwnd_) {
                POINT cursor{};
                RECT rect{};
                const bool over = GetCursorPos(&cursor) && GetWindowRect(hwnd_, &rect) && PtInRect(&rect, cursor);
                ours = over || GetForegroundWindow() == hwnd_;
            }
            if (ours) {
                uiActiveUntil_ = frameNow + std::chrono::milliseconds(600);
                uiWarmUntil_ = frameNow + std::chrono::milliseconds(2000);
            }
        }
    }
    const auto renderNow = std::chrono::steady_clock::now();
    const bool inputNow = renderNow < uiActiveUntil_;
    const bool scanning = (setupActive_ && SetupIsScanStep(setupStep_) && setupStatus_ == 1) ||
                          (analyzerActive_ && AnalyzerIsAnalyzing(analyzerStatus_));
    // The menu may use a little more CPU for smooth animations.
    // v1.8.14: a held trigger key no longer forces the menu to draw at 60 fps
    // while the scanner runs. The scan box colour still updates on a short
    // timer in the wait below, so the window stays at its idle rate and the
    // CPU stays low while scanning.
    const bool smoothNow = gui_.RecordingKey() || gui_.Animating() || inputNow || winAnim_ ||
                           ((setupActive_ || analyzerActive_) && !scanning);
    const auto minFrame = std::chrono::milliseconds(
        FrameIntervalMs(hudMode_, scanning, smoothNow, renderNow < uiWarmUntil_));
    if (lastRender_.time_since_epoch().count() != 0 && renderNow - lastRender_ < minFrame) {
        const long long remainMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(minFrame - (renderNow - lastRender_)).count();
        DWORD waitMs = static_cast<DWORD>(std::clamp<long long>(remainMs, 1, 5000));
        // v1.8.14: while a trigger key is held (the macro scans) the scan box
        // can change colour. Wake soon enough to update the box, without
        // drawing the window at 60 fps.
        if (triggerHeld && cfg_.drawBox && waitMs > 15) waitMs = 15;
        // With a pad connected, wake often enough to read pad buttons for the
        // Auto Pick card, without rendering extra frames.
        if (PadConnected()) {
            const DWORD cap = padFast ? 8 : 24;
            if (waitMs > cap) waitMs = cap;
        }
        WaitForMessages(waitMs);
        return;
    }

    const LicenseStatus licenseStatus = license_.Status();
    const std::string activeKey = license_.ActiveKey();
    GuiInputs inputs;
    inputs.hwnd = hwnd_;
    inputs.scale = scale_;
    inputs.enabled = engine_.Enabled();
    inputs.hotkeys = &hotkeys_;
    inputs.status = &status;
    inputs.configPath = configPathUtf8_.c_str();
    inputs.notice = notice_.c_str();
    inputs.licensePlan = licenseStatus.plan.c_str();
    inputs.licenseKey = activeKey.c_str();
    inputs.licenseSeconds = licenseStatus.lifetime ? -1.0 : licenseStatus.secondsLeft;
    inputs.setupActive = setupActive_;
    inputs.invis = invis_;
    inputs.hudMode = hudMode_;
    inputs.setupStep = setupStep_;
    inputs.setupStatus = setupStatus_;
    inputs.setupRescan = setupRescan_;
    inputs.analyzerActive = analyzerActive_;
    inputs.analyzerStatus = analyzerStatus_;
#if !PM_SECRET
    inputs.appVersion = CurrentVersion();
    {
        std::lock_guard<std::mutex> lock(update_->mutex);
        inputs.updateState = update_->state;
        updateVersionShown_ = update_->version;
        updateSavedShown_ = update_->savedPath;
        inputs.updateVersion = updateVersionShown_.c_str();
        inputs.updateSavedPath = updateSavedShown_.c_str();
        inputs.updateProgress = update_->progress.load();
        inputs.updateBanner = update_->banner;
        inputs.hiddenState = update_->hiddenState;
        inputs.hiddenProgress = update_->hiddenProgress.load();
    }
#endif

    GuiOutputs outputs;
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    gui_.Draw(cfg_, inputs, outputs);
    ImGui::Render();

    const float clear[4] = {0.055f, 0.055f, 0.055f, 1.0f};
    context_->OMSetRenderTargets(1, renderTarget_.GetAddressOf(), nullptr);
    context_->ClearRenderTargetView(renderTarget_.Get(), clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    swapChain_->Present(1, 0);
    ++framesRendered_;
    lastRender_ = std::chrono::steady_clock::now();

    ApplyGuiOutputs(outputs);
    UpdateScanBox();
}

bool App::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result) {
    (void)window;
    // v1.8.9: any pointer or key message to our window counts as UI activity at
    // once, so a settings click, a hover or a keybind press is drawn in the
    // next frame. The app never waits for the idle timer while the user works.
    switch (message) {
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
    case WM_CHAR:
        NoteUiActivity(600, 2000);
        break;
    default:
        break;
    }
    // While a keybind is recording, the next key or mouse button is captured
    // here so it never clicks a menu button or misses a fast press.
    if (gui_.HandleRecordingMessage(message, wParam)) return true;
    if (message == kTrayCallbackMessage && trayAdded_) {
        if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) ShowFromTray();
        return true;
    }
    if (taskbarCreatedMsg_ != 0 && message == taskbarCreatedMsg_) {
        if (cfg_.hideToTray || cfg_.visibilityMode == 2) {
            trayAdded_ = false;
            AddTrayIcon();
        }
        return true;
    }
    if (message == kMsgUpdateWake) {
        uiActiveUntil_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
        return true;
    }
    if (message == kMsgWake) {
        // Screenshot helper: keeps the window in smooth mode long enough to
        // present a fresh frame at the current size. Changes nothing else.
        const auto wakeNow = std::chrono::steady_clock::now();
        uiActiveUntil_ = wakeNow + std::chrono::milliseconds(3000);
        uiWarmUntil_ = wakeNow + std::chrono::milliseconds(6000);
        return true;
    }
    switch (message) {
    case kMsgQueryArmed:
        result = (!locked_ && engine_.Enabled()) ? 1 : 0;
        return true;
    case kMsgQueryInvis:
        result = invis_ ? 1 : 0;
        return true;
    case kMsgQueryFrames:
        result = static_cast<LRESULT>(framesRendered_ & 0x7FFFFFFF);
        return true;
    case kMsgQueryFires:
        result = locked_ ? 0 : engine_.FireCount();
        return true;
    case kMsgQueryOutcome:
        result = static_cast<LRESULT>(engine_.Status().lastOutcome);
        return true;
    case kMsgQueryHud:
        result = hudMode_ ? 1 : 0;
        return true;
    case kMsgQueryHudLock:
        result = cfg_.hudLocked ? 1 : 0;
        return true;
    case kMsgQueryTray:
        result = trayAdded_ ? 1 : 0;
        return true;
    case kMsgQueryTaskbarHidden:
        result = (GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) ? 1 : 0;
        return true;
    case kMsgQueryAnalyzer:
        result = analyzerActive_ ? static_cast<LRESULT>(1 + analyzerStep_ * 10 + analyzerStatus_) : 0;
        return true;
    case kMsgTestPad:
        result = PadTestSetButton(static_cast<int>(wParam), lParam != 0) ? 1 : 0;
        return true;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (analyzerActive_ && wParam == VK_ESCAPE) {
            CloseAnalyzer();
            result = 0;
            return true;
        }
        return false;
    case WM_HOTKEY: {
        // A hotkey must show at once, also when the HUD idles at 10 fps.
        NoteUiActivity(600, 2000);
        RequestHotkey(static_cast<int>(wParam));
        return true;
    }
    case WM_NCHITTEST:
        // Never let the hidden frame take clicks for caption drag or resize:
        // the app owns dragging and resizing.
        result = clickThrough_ ? HudHitTestResult(true) : HTCLIENT;
        return true;
    case WM_CLOSE:
        DestroyWindow(hwnd_);
        return true;
    case WM_SIZE:
        resizePending_ = true;
        return false;
    case WM_DISPLAYCHANGE:
        engine_.RequestReinit();
        resizePending_ = true;
        return false;
    case WM_DESTROY:
        quit_ = true;
        RemoveTrayIcon();
        RemovePropW(hwnd_, PM_INVIS_PROP);
        PostQuitMessage(0);
        return true;
    default:
        return false;
    }
}

void App::Shutdown() {
    FinishSetupScan(false);
    engine_.Stop();
    RemoveTrayIcon();
    UpdatePanelFromWindow();

    // Always persist changed settings (including window positions), even if
    // the user has not finished colour setup yet.
    if (!SameSettings(cfg_, lastSaved_)) {
        std::string error;
        config_.Save(cfg_, error);
    }
    license_.Shutdown();

    boxOverlay_.Shutdown();
    analyzerBox_.Shutdown();
    if (hwnd_) HotkeyManager::UnregisterAll(hwnd_);
    VigemShutdown();

    if (ImGui::GetCurrentContext()) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
    }

    renderTarget_.Reset();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();

    if (hwnd_ && IsWindow(hwnd_)) {
        RemovePropW(hwnd_, PM_INVIS_PROP);
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

} // namespace pm
