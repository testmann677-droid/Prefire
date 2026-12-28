#pragma once

#include "KeyUtils.h"
#include "License.h"
#include "SetupImages.h"
#include "Types.h"
#include <windows.h>
#include <atomic>
#include <cmath>
#include <string>
#include <unordered_map>

namespace pm {

struct SectionUi {
    float anim = 0.0f;  // shown progress 0..1, eased
    float hover = 0.0f; // header hover fade 0..1
    float animFrom = 0.0f;
    float animTo = 0.0f;
    double animStart = 0.0;
    float height = 0.0f;
    float width = -1.0f;
    unsigned int revision = 0;
    int lang = -1;
    bool initialized = false;
    bool lastOpen = false;
    bool scrollPending = false; // opened by click: scroll the list to it once fully open
    double scrollStart = 0.0;   // time the section was opened
    float totalH = 0.0f;        // header + open body height, for the scroll target
    float headerContentY = 0.0f; // header Y in the list's content space
    std::string title; // translated section title (drawn in the sticky header)
};

struct GuiInputs {
    HWND hwnd = nullptr;
    float scale = 1.0f;
    bool enabled = false;
    const HotkeyStatus* hotkeys = nullptr;
    const EngineStatus* status = nullptr;
    const char* configPath = "";
    const char* notice = "";
    const char* licensePlan = "";
    const char* licenseKey = ""; // full active key, shown in the sign-out page
    double licenseSeconds = -1.0; // negative means lifetime
    bool setupActive = false;
    bool invis = false;
    bool hudMode = false;
    int setupStep = 0;   // setup step 0..5 (see kSetup* constants)
    int setupStatus = 0; // 0 = waiting for Enter, 1 = analyzing, 2 = done, 3 = not found
    bool setupRescan = false; // Rescan opened Setup from F1 / the Rescan button: own 4-page flow
    bool analyzerActive = false;
    int analyzerStatus = 0; // kWc* wall capture phases below
    // Updater and Content tab state.
    const char* appVersion = "";
    int updateState = 0; // 0 idle, 1 checking, 2 latest, 3 available, 4 downloading, 5 check failed, 6 download failed, 7 ready, 8 saved to Downloads
    const char* updateVersion = "";
    const char* updateSavedPath = "";
    int updateProgress = -1;
    bool updateBanner = false;
    int hiddenState = 0; // 0 idle, 1 downloading, 2 ready, 3 failed
    int hiddenProgress = -1;
};

// Guided wall capture flow (Configure in the Colours section).
//  Step 1: Place a wall, frame the box, press F1 -> Analyzing (about 1 s).
//          Found: "Wall detected. Press F2 to continue."
//          Not found: failure message, F1 retries.
//  Step 2: Damage your wall now, press F1 -> Analyzing -> saved.
//          Not found: failure message, F1 retries.
// F1 is the only retry key; there is no Redo button and no Take Pic key.
constexpr int kWcPrompt1 = 0;
constexpr int kWcAnalyzing1 = 1;
constexpr int kWcFailed1 = 2;
constexpr int kWcDetected = 3;
constexpr int kWcPrompt2 = 4;
constexpr int kWcAnalyzing2 = 5;
constexpr int kWcFailed2 = 6;
constexpr int kWcSaved = 7;

inline bool AnalyzerIsAnalyzing(int status) {
    return status == kWcAnalyzing1 || status == kWcAnalyzing2;
}

// F1 (or the Scan button) starts a scan only from a waiting state.
inline bool AnalyzerScanStart(int& status) {
    if (status == kWcPrompt1 || status == kWcFailed1) {
        status = kWcAnalyzing1;
        return true;
    }
    if (status == kWcPrompt2 || status == kWcFailed2) {
        status = kWcAnalyzing2;
        return true;
    }
    return false;
}

// End of the 1 second Analyzing wait: record the scan result.
inline void AnalyzerScanFinish(int& status, bool found, int step) {
    if (step == 0) status = found ? kWcDetected : kWcFailed1;
    else status = found ? kWcSaved : kWcFailed2;
}

// F2 (or the Continue button) moves from "Wall detected" to step 2.
inline bool AnalyzerContinue(int& status) {
    if (status != kWcDetected) return false;
    status = kWcPrompt2;
    return true;
}

inline bool AnalyzerCanContinue(int status) { return status == kWcDetected; }

// Setup steps. Every page is its own message and Enter (pad: down arrow)
// moves on. The scan pages read the health bar inside the red box.
//  Intro:     congratulations card with the key time left.
//  Language:  seven languages.
//  Keybinds:  device question with icons, pad type, driver prompt and keys.
//  Vis:       where should the app be: taskbar, tray or none.
//  Build:     picture 1, build two walls and break the second one.
//  FullPos:   picture 2, move the red box onto the green health bar.
//  FullScan:  press Enter to scan the full health wall.
//  HalfPos:   picture 3, hit the wall and move the box onto the orange bar.
//  HalfScan:  press Enter to scan the damaged wall.
//  Done:      "All set!", applies the settings and closes.
// setupStatus: 0 = waiting for Enter, 1 = analyzing, 2 = done, 3 = not found.
constexpr int kSetupIntro = 0;
constexpr int kSetupLanguage = 1;
constexpr int kSetupDisplay = 2; // monitor resolution and refresh rate
constexpr int kSetupKeybinds = 3;
constexpr int kSetupVis = 4;  // where should the app be: taskbar, tray or none
constexpr int kSetupBuild = 5;
constexpr int kSetupFullPos = 6;
constexpr int kSetupFullScan = 7;
constexpr int kSetupHalfPos = 8;
constexpr int kSetupHalfScan = 9;
constexpr int kSetupDone = 10;
constexpr int kSetupSteps = 11;

inline bool SetupIsScanStep(int step) { return step == kSetupFullScan || step == kSetupHalfScan; }
inline bool SetupIsPositionStep(int step) { return step == kSetupFullPos || step == kSetupHalfPos; }
inline bool SetupShowsBox(int step) { return SetupIsPositionStep(step) || SetupIsScanStep(step); }

// v1.8.8: the capture box is hidden while a scan runs ("Analyzing...").
// The box outline and handles must never be in the screenshot: they sat on
// the health bar and changed the picked colour. Status 0 = waiting, 1 =
// analyzing, 2 = found, 3 = not found.
inline bool SetupBoxVisible(int step, int status) {
    if (!SetupShowsBox(step)) return false;
    if (SetupIsScanStep(step) && status == 1) return false;
    return true;
}

// Short built-in UI sounds (defined in main.cpp): 0 tap/click, 1 next ding,
// 2 scan blip, 3 success ding, 4 not found, 5 finish jingle, 6 soft hover,
// 7 all-done jingle ("dadadada du da").
// The click and hover sounds use the user's own files when present (see
// %USERPROFILE%\Downloads\sounds). The volume is a percentage copied from the
// settings (Settings section slider).
void PlayUiSound(int kind);
extern std::atomic<int> g_uiSoundVolume;
extern std::atomic<bool> g_hoverSoundEnabled;
void ReloadUserSounds();

struct GuiOutputs {
    bool toggleEnabled = false;
    bool toggleInvis = false;
    bool toggleHud = false;
    bool toggleHudLock = false;
    bool requestExit = false;
    bool activate = false;
    bool requestSignOut = false;
    bool requestReset = false;
    bool setupNext = false;
    bool setupSkip = false;
    bool setupRedo = false;
    bool setupBack = false;
    bool setupDetect = false;
    bool setupClick = false; // soft tap sound for a chosen option
    bool analyzerScan = false;
    bool analyzerContinue = false;
    bool analyzerClose = false;
    std::string activationKey;
    int pickColorSlot = -1;
    bool autoPick = false;
    bool checkUpdate = false;
    bool downloadUpdate = false;
    bool applyUpdate = false;
    bool downloadHidden = false;
    bool openHidden = false;
    bool openDriverPage = false; // open the ViGEmBus driver download page
    int menuHeight = 0;      // natural menu window height in pixels
};

class GUI {
public:
    void Initialize(float scale);
    void Draw(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawGate(const char* message, GuiOutputs& out);
    void ResetGate();

    bool RecordingKey() const { return recorder_.Active(); }
    // True while a bind slot is listening that also accepts controller buttons.
    bool RecordingWantsPad() const { return recorder_.Active() && recordAllowPad_; }
    // Feeds a controller button into the listening bind slot (from the pad
    // poll in the app tick, which only runs when a pad is connected).
    void FeedRecordedPad(UINT bind);
    // Captures a key or mouse button while recording and blocks it from the UI.
    bool HandleRecordingMessage(UINT message, WPARAM wParam);
    bool Animating() const {
        if (listScrollAnim_) return true;
        for (const SectionUi& s : sections_) {
            if (!s.initialized) continue;
            const float target = s.lastOpen ? 1.0f : 0.0f;
            if (s.anim != target || s.animTo != target) return true;
        }
        return false;
    }
    bool TakeSetupRequest() {
        const bool value = setupRequest_;
        setupRequest_ = false;
        return value;
    }

    // Smooth hover value (0..1) for custom-drawn widgets, keyed by ImGui ID.
    float HoverT(ImGuiID id, bool hovered, float dt, float speed = 0.055f);
    // Hover sound tick for custom-drawn widgets (one clean tick per hover start).
    void HoverTick(ImGuiID id, bool hovered);
    // Shared button look: kind 0 neutral, 1 accent primary, 2 ghost link,
    // 3 selected option.
    bool AnimButton(const char* id, const char* label, const char* icon, const char* trailingIcon,
                    const ImVec2& size, int kind, float dt, bool disabled = false, const char* tooltip = nullptr,
                    bool* hoveredOut = nullptr);

private:
    void DrawHeader(const GuiInputs& in, GuiOutputs& out);
    void DrawStatusCard(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawMenu(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawSetup(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawAnalyzer(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawHud(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawColourSlot(AppConfig& cfg, int slot, float width, GuiOutputs& out, bool showTitle = true);
    void DrawKeybindRow(AppConfig& cfg, const char* label, UINT& key, int slot, bool keyboardOnly,
                        const GuiInputs& in, bool allowPad = true, const char* valueOverride = nullptr,
                        const char* icon = nullptr);
    void DrawTriggerBox(AppConfig& cfg, const char* label, UINT& key, int slot, float width,
                        const GuiInputs& in);
    void DrawHotkeyRow(AppConfig& cfg, const char* label, UINT& key, int slot, const GuiInputs& in,
                        const char* icon = nullptr);
    void PollRecorder(AppConfig& cfg, const GuiInputs& in);
    void AcceptBind(AppConfig& cfg, UINT captured);
    void DrawResetConfirm(AppConfig& cfg, GuiOutputs& out);
    void DrawResizeGrip(AppConfig& cfg, const GuiInputs& in, bool hud);
    void DragWindow(const GuiInputs& in, bool activated, int* savedX = nullptr,
                    int* savedY = nullptr);

    float scale_ = 1.0f;
    int recordingSlot_ = -1; // -1 none; 0..5 keybinds; 10..17 hotkeys
    bool recordingKeyboardOnly_ = false;
    bool recordAllowPad_ = true;
    bool pendingClear_ = false; // Backspace/Delete clears a card action bind
    AppConfig* recordTarget_ = nullptr; // config being edited while a slot listens
    pm::KeyRecorder recorder_;
    double recordWarningUntil_ = 0.0;
    std::string recordWarning_;
    POINT dragCursor_{};
    RECT dragWindow_{};
    bool dragging_ = false;
    bool resizeDragging_ = false;
    bool resizeHud_ = false;
    int resizeEdge_ = 0; // bit 1 left, 2 right, 4 top, 8 bottom
    POINT resizeCursor_{};
    RECT resizeStartRect_{};
    char keyInput_[kKeyInputCapacity] = {};
    bool keyFocus_ = true;
    bool setupWasActive_ = false;
    bool resetPopupRequested_ = false;
    bool setupRequest_ = false;
    float listContentH_ = 0.0f;
    // Setup card state: the three embedded pictures, the smooth progress
    // bar and the short slide/fade when the step changes.
    SetupImages images_;
    float setupBar_ = 0.0f;
    int setupShownStep_ = -1;
    int setupShownStatus_ = -1;   // scan state animation (waiting / analyzing / done)
    float setupStatusT_ = 0.0f;   // 0..1 ease for the current scan state
    float setupSpin_ = 0.0f;      // spinner angle, advanced by frame delta
    double setupStepStart_ = 0.0;
    double setupLastTime_ = 0.0;
    // One shared smooth scroll for the section list: every section opens with
    // the same scroll timing, and only the section just opened asks for it.
    bool signOutOpen_ = false;
    bool signOutCopied_ = false;
    bool listScrollAnim_ = false;
    float listScrollFrom_ = 0.0f;
    float listScrollTo_ = 0.0f;
    double listScrollStart_ = 0.0;
    std::unordered_map<unsigned int, float> hoverAnims_;
    bool volumeDirty_ = false;
    // Language is a normal collapsible tab like the others.
    bool languageOpen_ = false;
    // Clean fade/morph between gate, Setup, menu and HUD states (masks the
    // first frame after a window resize).
    int lastUiState_ = -1;
    float uiFade_ = 0.0f;
    double uiFadeStart_ = 0.0;
    // Update notice: scroll the list down once when the banner appears.
    bool prevUpdateBanner_ = false;
    bool bannerScrollPending_ = false;
    SectionUi sections_[11];
};

// Last-frame mouse position for hover detection that also catches a fast
// pointer sweep across a widget.
void GuiSetPrevMouse(const ImVec2& pos);

} // namespace pm
