#pragma once

#include "KeyUtils.h"
#include "Types.h"
#include <windows.h>
#include <cmath>
#include <string>

namespace pm {

struct SectionUi {
    float anim = 0.0f; // shown progress 0..1, eased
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
    float headerContentY = 0.0f; // header Y in the list's content space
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
    double licenseSeconds = -1.0; // negative means lifetime
    bool tutorialActive = false;
    bool invis = false;
    bool hudMode = false;
    int setupStep = 0;   // 0 = full health, 1 = damaged
    int setupStatus = 0; // 0 = Analyzing, 1 = Applied, 2 = Not found
    bool analyzerActive = false;
    int analyzerStep = 0;   // 0 = full health, 1 = damaged
    int analyzerStatus = 0; // kAnalyzer* constants below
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

// Wall Color Analyzer step status. Manual-step flow: a scan only records the
// current step; the key never advances. "Captured" means the step has a
// colour; pressing the key again rescans the same step, and Next moves on.
constexpr int kAnalyzerPrompt = 0;
constexpr int kAnalyzerAnalyzing = 1;
constexpr int kAnalyzerNotFound = 2;
constexpr int kAnalyzerCaptured = 3;

// Auto Pick key (or Scan button): scan the current step again. Never moves to
// the next step, whether the step was empty, not found or already captured.
inline void AnalyzerRequestScan(int& status) {
    if (status == kAnalyzerPrompt || status == kAnalyzerNotFound || status == kAnalyzerCaptured) {
        status = kAnalyzerAnalyzing;
    }
}

// Explicit Next action. Returns true when the whole Auto Pick flow is done
// (step 2 was captured and Next finishes it).
inline bool AnalyzerAdvance(int& step, int& status) {
    if (status != kAnalyzerCaptured) return false;
    if (step == 0) {
        step = 1;
        status = kAnalyzerPrompt;
        return false;
    }
    step = 0;
    status = kAnalyzerPrompt;
    return true;
}

inline bool AnalyzerCanAdvance(int status) { return status == kAnalyzerCaptured; }

struct GuiOutputs {
    bool toggleEnabled = false;
    bool toggleInvis = false;
    bool toggleHud = false;
    bool toggleHudLock = false;
    bool requestExit = false;
    bool activate = false;
    bool requestReset = false;
    bool setupNext = false;
    bool setupSkip = false;
    bool setupRedo = false;
    bool analyzerScan = false;
    bool analyzerRedo = false;
    bool analyzerNext = false;
    bool analyzerClose = false;
    std::string activationKey;
    int pickColorSlot = -1;
    bool autoPick = false;
    bool checkUpdate = false;
    bool downloadUpdate = false;
    bool applyUpdate = false;
    bool downloadHidden = false;
    bool openHidden = false;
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
    bool TakeTutorialRequest() {
        const bool value = tutorialRequest_;
        tutorialRequest_ = false;
        return value;
    }

private:
    void DrawHeader(const GuiInputs& in, GuiOutputs& out);
    void DrawStatusCard(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawMenu(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawSetup(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawAnalyzer(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawHud(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out);
    void DrawColourSlot(AppConfig& cfg, int slot, float width, GuiOutputs& out, bool showTitle = true);
    void DrawKeybindRow(AppConfig& cfg, const char* label, UINT& key, int slot, bool keyboardOnly,
                        const GuiInputs& in, bool allowPad = true, const char* valueOverride = nullptr);
    void DrawTriggerBox(AppConfig& cfg, const char* label, UINT& key, int slot, float width,
                        const GuiInputs& in);
    void DrawHotkeyRow(AppConfig& cfg, const char* label, UINT& key, int slot, const GuiInputs& in);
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
    POINT resizeCursor_{};
    RECT resizeStartRect_{};
    char keyInput_[64] = {};
    bool keyFocus_ = true;
    bool tutorialWasActive_ = false;
    bool resetPopupRequested_ = false;
    bool tutorialRequest_ = false;
    float listContentH_ = 0.0f;
    // One shared smooth scroll for the section list: every section opens with
    // the same scroll timing, and only the section just opened asks for it.
    bool listScrollAnim_ = false;
    float listScrollFrom_ = 0.0f;
    float listScrollTo_ = 0.0f;
    double listScrollStart_ = 0.0;
    SectionUi sections_[10];
};

} // namespace pm
