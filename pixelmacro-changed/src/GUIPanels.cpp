#include "GUI.h"

#include "GuiStyle.h"
#include "I18n.h"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace pm {
namespace {
using namespace gui;

// UTF-8 safe text width for a specific font size. Used to keep translated
// labels, status lines and buttons inside their cards instead of clipping.
float TextWidthAt(const std::string& text, ImFont* font, float fontSize) {
    if (text.empty()) return 0.0f;
    if (font == nullptr) font = ImGui::GetFont();
    if (fontSize <= 0.0f) fontSize = ImGui::GetFontSize();
    return font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str()).x;
}

std::string ElideText(const std::string& text, float maxWidth, ImFont* font = nullptr,
                      float fontSize = 0.0f) {
    if (text.empty() || maxWidth <= 0.5f) return std::string();
    if (font == nullptr) font = ImGui::GetFont();
    if (fontSize <= 0.0f) fontSize = ImGui::GetFontSize();
    if (TextWidthAt(text, font, fontSize) <= maxWidth) return text;

    const std::string dots = "...";
    const float dotsW = TextWidthAt(dots, font, fontSize);
    if (dotsW >= maxWidth) return std::string();

    size_t best = 0;
    for (size_t i = 0; i < text.size();) {
        const unsigned char ch = static_cast<unsigned char>(text[i]);
        size_t len = 1;
        if ((ch & 0xE0) == 0xC0) len = 2;
        else if ((ch & 0xF0) == 0xE0) len = 3;
        else if ((ch & 0xF8) == 0xF0) len = 4;
        if (i + len > text.size()) len = text.size() - i;
        const std::string candidate = text.substr(0, i + len) + dots;
        if (TextWidthAt(candidate, font, fontSize) <= maxWidth) {
            best = i + len;
            i += len;
        } else {
            break;
        }
    }
    if (best == 0) return std::string();
    return text.substr(0, best) + dots;
}
} // namespace

void GUI::DrawSetup(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    PollRecorder(cfg, in);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kSurface);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale_, 16.0f * scale_));
    ImGui::BeginChild("##setupcard", avail, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRect(c0, ImVec2(c0.x + avail.x, c0.y + avail.y), ImGui::GetColorU32(kBorder), 12.0f * scale_, 0,
                1.0f);

    // The whole Tutorial card is draggable like a normal window. The drag area
    // is submitted first, so the buttons and keybind rows below win the mouse
    // over their own rects.
    const ImVec2 winPos = ImGui::GetWindowPos();
    const ImVec2 winSize = ImGui::GetWindowSize();
    const ImVec2 innerStart = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(winPos);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##setupdrag", winSize);
    const bool dragHovered = ImGui::IsItemHovered();
    DragWindow(in, ImGui::IsItemActivated(), &cfg.setupX, &cfg.setupY);
    ImGui::SetCursorScreenPos(innerStart);

    ImFont* const font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    const float baseFs = ImGui::GetStyle().FontSizeBase;
    const float innerW = std::max(1.0f, winSize.x - 32.0f * scale_);
    const float pad = 16.0f * scale_;
    bool buttonHovered = false;
    const int step = std::clamp(in.setupStep, 0, kTutorialSteps - 1);

    // Header: drag dots, the Tutorial title and the step counter.
    {
        const ImVec2 p = innerStart;
        const float headerH = 22.0f * scale_;
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 2; ++col) {
                dl->AddCircleFilled(
                    ImVec2(p.x + (2.0f + col * 5.0f) * scale_, p.y + (4.0f + row * 6.0f) * scale_),
                    1.7f * scale_, ImGui::GetColorU32(kMuted));
            }
        }
        const std::string titleFull = T(S_REPLAY_TUTORIAL);
        const std::string title = ElideText(titleFull, innerW - 96.0f * scale_, font, fs);
        dl->AddText(font, fs, ImVec2(p.x + 16.0f * scale_, p.y + (headerH - fs) * 0.5f),
                    ImGui::GetColorU32(kText), title.c_str());
        const std::string stepText = FmtInt2(S_STEP_OF, step + 1, kTutorialSteps);
        const float stepFs = fs * 1.12f;
        const float sw = font->CalcTextSizeA(stepFs, FLT_MAX, 0.0f, stepText.c_str()).x;
        dl->AddText(font, stepFs, ImVec2(p.x + innerW - sw, p.y + (headerH - stepFs) * 0.5f),
                    ImGui::GetColorU32(kText), stepText.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + headerH + 12.0f * scale_));
    }

    // Step title and short body text.
    Str titleId = S_TUTORIAL_INTRO_TITLE;
    Str bodyId = S_TUTORIAL_INTRO_BODY;
    bool hasBody = true;
    switch (step) {
    case kTutorialLanguage:
        titleId = S_TUTORIAL_LANG_TITLE;
        hasBody = false;
        break;
    case kTutorialKeybinds:
        titleId = S_TUTORIAL_KEYS_TITLE;
        bodyId = (cfg.tutorialDevice == 1) ? S_TUT_KEYS_PAD_BODY : S_TUTORIAL_KEYS_BODY;
        break;
    case kTutorialDetect:
        titleId = S_TUTORIAL_DETECT_TITLE;
        bodyId = S_TUTORIAL_DETECT_BODY;
        break;
    case kTutorialResult:
        titleId = S_TUTORIAL_RESULT_TITLE;
        bodyId = (cfg.target[0].set && cfg.target[1].set) ? S_TUTORIAL_RESULT_FOUND : S_TUTORIAL_RESULT_NONE;
        break;
    default:
        break;
    }
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float titleFs = baseFs * 1.34f;
        const std::string titleFull = T(titleId);
        const std::string title = ElideText(titleFull, innerW, font, titleFs);
        dl->AddText(font, titleFs, p, ImGui::GetColorU32(kText), title.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + titleFs + 8.0f * scale_));
    }
    if (hasBody) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted(T(bodyId));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }

    if (step == kTutorialIntro) {
        // First question: keyboard and mouse or controller. The keybind step
        // then shows the matching slots.
        ImGui::Dummy(ImVec2(0.0f, 12.0f * scale_));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        ImGui::TextUnformatted(T(S_TUT_DEVICE_Q));
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        const float gap = 8.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap) * 0.5f);
        const float btnH = 36.0f * scale_;
        for (int i = 0; i < 2; ++i) {
            if (i == 1) ImGui::SameLine(0.0f, gap);
            const bool selected = cfg.tutorialDevice == i;
            const std::string full = T(i == 0 ? S_DEVICE_KB : S_DEVICE_PAD);
            const std::string shown = ElideText(full, std::max(1.0f, btnW - 14.0f * scale_), font, fs);
            ImGui::PushID(100 + i);
            if (selected) PushAccentButton();
            if (ImGui::Button(shown.c_str(), ImVec2(btnW, btnH))) cfg.tutorialDevice = i;
            if (selected) PopAccentButton();
            ImGui::PopID();
            if (ImGui::IsItemHovered()) buttonHovered = true;
            if (shown != full && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", full.c_str());
        }
    } else if (step == kTutorialKeybinds && cfg.tutorialDevice == 1) {
        // Controller keybinds: the pad buttons used in game.
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        DrawKeybindRow(cfg, T(S_SHOOT_KEY), cfg.shootKey, 0, false, in);
        DrawKeybindRow(cfg, T(S_WALL_KEY), cfg.wallKey, 1, false, in);
        DrawKeybindRow(cfg, T(S_PLACE_KEY), cfg.placeKey, 2, false, in);
        DrawKeybindRow(cfg, T(S_PUMP_KEY), cfg.pumpKey, 3, false, in);
    } else if (step == kTutorialLanguage) {
        ImGui::Dummy(ImVec2(0.0f, 14.0f * scale_));
        const float gap = 8.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap) * 0.5f);
        const float btnH = 40.0f * scale_;
        const Lang langs[4] = {Lang::EN, Lang::FR, Lang::DE, Lang::RU};
        for (int i = 0; i < 4; ++i) {
            if (i % 2 == 1) ImGui::SameLine(0.0f, gap);
            const bool selected = cfg.language == langs[i];
            const std::string full = LanguageName(langs[i]);
            const std::string shown = ElideText(full, std::max(1.0f, btnW - 16.0f * scale_), font, fs);
            ImGui::PushID(i);
            if (selected) PushAccentButton();
            if (ImGui::Button(shown.c_str(), ImVec2(btnW, btnH))) {
                cfg.language = langs[i];
                SetLanguage(cfg.language);
            }
            if (selected) PopAccentButton();
            ImGui::PopID();
            if (ImGui::IsItemHovered()) buttonHovered = true;
            if (shown != full && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", full.c_str());
        }
    } else if (step == kTutorialKeybinds) {
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        DrawKeybindRow(cfg, T(S_SHOOT_KEY), cfg.shootKey, 0, false, in);
        DrawKeybindRow(cfg, T(S_WALL_KEY), cfg.wallKey, 1, false, in);
        DrawKeybindRow(cfg, T(S_PLACE_KEY), cfg.placeKey, 2, false, in);
        DrawKeybindRow(cfg, T(S_PUMP_KEY), cfg.pumpKey, 3, false, in);
    } else if (step == kTutorialDetect) {
        ImGui::Dummy(ImVec2(0.0f, 10.0f * scale_));
        const float statusFs = baseFs * 1.18f;
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        Str stId = S_SETUP_ANALYZING;
        ImVec4 col = kAccent;
        if (in.setupStatus == 1) {
            stId = S_TUTORIAL_DETECT_FOUND;
        } else if (in.setupStatus == 2) {
            stId = S_TUTORIAL_DETECT_FAILED;
            col = kWarn;
        }
        const std::string statusShown = ElideText(T(stId), innerW, font, statusFs);
        dl->AddText(font, statusFs, sp, ImGui::GetColorU32(col), statusShown.c_str());
        ImGui::SetCursorScreenPos(ImVec2(sp.x, sp.y + statusFs + 12.0f * scale_));
        const std::string detectFull = T(S_TUTORIAL_DETECT_BUTTON);
        const std::string detectShown = ElideText(detectFull, std::max(1.0f, innerW - 16.0f * scale_), font, fs);
        ImGui::BeginDisabled(in.setupStatus == 0);
        PushAccentButton();
        if (ImGui::Button(detectShown.c_str(), ImVec2(innerW, 32.0f * scale_))) out.setupDetect = true;
        PopAccentButton();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered()) buttonHovered = true;
        if (detectShown != detectFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", detectFull.c_str());
    } else if (step == kTutorialResult) {
        // Clear success mark: green circle with a check when both wall
        // colours are set, orange cross otherwise.
        const bool ok = cfg.target[0].set && cfg.target[1].set;
        ImGui::Dummy(ImVec2(0.0f, 10.0f * scale_));
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        const float r = 15.0f * scale_;
        const float cy = cp.y + r;
        if (ok) {
            dl->AddCircleFilled(ImVec2(cp.x + r, cy), r, ImGui::GetColorU32(ImVec4(0.42f, 0.82f, 0.50f, 1.0f)));
            const ImU32 tick = ImGui::GetColorU32(ImVec4(0.05f, 0.10f, 0.06f, 1.0f));
            dl->AddLine(ImVec2(cp.x + r - 7.0f * scale_, cy + 0.5f * scale_), ImVec2(cp.x + r - 2.0f * scale_, cy + 5.5f * scale_), tick,
                        2.8f * scale_);
            dl->AddLine(ImVec2(cp.x + r - 2.0f * scale_, cy + 5.5f * scale_), ImVec2(cp.x + r + 7.0f * scale_, cy - 5.5f * scale_), tick,
                        2.8f * scale_);
        } else {
            dl->AddCircleFilled(ImVec2(cp.x + r, cy), r, ImGui::GetColorU32(kWarn));
            const ImU32 cross = ImGui::GetColorU32(ImVec4(0.10f, 0.08f, 0.06f, 1.0f));
            dl->AddLine(ImVec2(cp.x + r - 5.5f * scale_, cy - 5.5f * scale_), ImVec2(cp.x + r + 5.5f * scale_, cy + 5.5f * scale_), cross,
                        2.6f * scale_);
            dl->AddLine(ImVec2(cp.x + r + 5.5f * scale_, cy - 5.5f * scale_), ImVec2(cp.x + r - 5.5f * scale_, cy + 5.5f * scale_), cross,
                        2.6f * scale_);
        }
        ImGui::Dummy(ImVec2(0.0f, r * 2.0f));
    }

    // Footer: Back, Replay tutorial, Skip and Next (Finish on the last step).
    {
        const float btnH = 32.0f * scale_;
        const float gap = 6.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap * 3.0f) / 4.0f);
        const float bottomY = winPos.y + winSize.y - pad - btnH;
        // Keep Replay at the same visible footer position on every step.
        const float y = bottomY;
        ImGui::SetCursorScreenPos(ImVec2(innerStart.x, y));
        struct Btn {
            Str id;
            bool accent;
            bool disabled;
            int action;
        };
        const Btn btns[4] = {
            {S_TUTORIAL_BACK, false, step == 0, 0},
            {S_TUTORIAL_REPLAY, false, false, 1},
            {S_SETUP_SKIP, false, step == kTutorialResult, 2},
            {step == kTutorialResult ? S_TUTORIAL_FINISH : S_SETUP_NEXT, true, false, 3},
        };
        for (int i = 0; i < 4; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, gap);
            const std::string full = T(btns[i].id);
            const std::string shown = ElideText(full, std::max(1.0f, btnW - 8.0f * scale_), font, fs);
            ImGui::PushID(i);
            ImGui::BeginDisabled(btns[i].disabled);
            if (btns[i].accent) PushAccentButton();
            const bool clicked = ImGui::Button(shown.c_str(), ImVec2(btnW, btnH));
            if (btns[i].accent) PopAccentButton();
            ImGui::EndDisabled();
            ImGui::PopID();
            if (ImGui::IsItemHovered()) buttonHovered = true;
            if (shown != full && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", full.c_str());
            if (clicked) {
                if (btns[i].action == 0) out.setupBack = true;
                else if (btns[i].action == 1) out.setupRedo = true;
                else if (btns[i].action == 2) out.setupSkip = true;
                else out.setupNext = true;
            }
        }
    }
    if (dragHovered && !buttonHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

// Guided wall capture (Configure in the Colours section). Same card style as
// the tutorial. The panel is anchored in the top-right corner by the main app.
// F1 starts the scan, "Analyzing..." shows for about one second, then the
// result: wall detected and F2 continues, or a failure message where F1
// retries. Step 2 saves the damaged wall colours and says it is done.
void GUI::DrawAnalyzer(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kSurface);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale_, 16.0f * scale_));
    ImGui::BeginChild("##analyzercard", avail, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRect(c0, ImVec2(c0.x + avail.x, c0.y + avail.y), ImGui::GetColorU32(kBorder), 12.0f * scale_, 0,
                1.0f);

    // Whole card is draggable like a normal window; buttons drawn later win
    // their own clicks.
    const ImVec2 winPos = ImGui::GetWindowPos();
    const ImVec2 winSize = ImGui::GetWindowSize();
    const ImVec2 innerStart = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(winPos);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##analyzerdrag", winSize);
    const bool dragHovered = ImGui::IsItemHovered();
    DragWindow(in, ImGui::IsItemActivated(), &cfg.analyzerX, &cfg.analyzerY);
    ImGui::SetCursorScreenPos(innerStart);

    ImFont* const font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    const float baseFs = ImGui::GetStyle().FontSizeBase;
    const float innerW = std::max(1.0f, winSize.x - 32.0f * scale_);
    const float pad = 16.0f * scale_;
    bool buttonHovered = false;
    const int status = in.analyzerStatus;
    const int step = status >= kWcPrompt2 ? 1 : 0;

    // Header: drag dots, title and the step number (1 of 2 / 2 of 2).
    {
        const ImVec2 p = innerStart;
        const float headerH = 22.0f * scale_;
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 2; ++col) {
                dl->AddCircleFilled(
                    ImVec2(p.x + (2.0f + col * 5.0f) * scale_, p.y + (4.0f + row * 6.0f) * scale_),
                    1.7f * scale_, ImGui::GetColorU32(kMuted));
            }
        }
        const std::string titleFull = T(S_ANALYZER_TITLE);
        const std::string title = ElideText(titleFull, innerW - 96.0f * scale_, font, fs);
        dl->AddText(font, fs, ImVec2(p.x + 16.0f * scale_, p.y + (headerH - fs) * 0.5f),
                    ImGui::GetColorU32(kText), title.c_str());
        const std::string stepText = FmtInt2(S_STEP_OF, step + 1, 2);
        const float stepFs = fs * 1.12f;
        const float sw = font->CalcTextSizeA(stepFs, FLT_MAX, 0.0f, stepText.c_str()).x;
        dl->AddText(font, stepFs, ImVec2(p.x + innerW - sw, p.y + (headerH - stepFs) * 0.5f),
                    ImGui::GetColorU32(kText), stepText.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + headerH + 14.0f * scale_));
    }

    // Footer geometry is needed before the message well is drawn.
    const float btnH = 46.0f * scale_;
    const float gap = 8.0f * scale_;
    const float footerTop = winPos.y + winSize.y - pad - btnH;

    // Message well: one recessed card between the header and the footer holds
    // the message and the state line, centred vertically, so the middle of
    // the panel never reads as empty space.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float availTop = p.y;
        const float availBottom = footerTop - 12.0f * scale_;
        const float bodyFs = baseFs * 1.16f;
        const float lineH = bodyFs * 1.34f;
        const float stateFs = baseFs * 1.24f;
        const ImVec4 kWellFill(0.066f, 0.072f, 0.084f, 1.0f);
        const ImVec4 kAmber(0.98f, 0.73f, 0.38f, 1.0f);
        const ImVec4 kGreen(0.45f, 0.82f, 0.52f, 1.0f);
        const ImVec4 kGreenText(0.72f, 0.93f, 0.76f, 1.0f);
        Str msg = S_ANALYZER_PROMPT1;
        Str state = S_ANALYZER_ANALYZING;
        bool hasState = true;
        ImVec4 msgCol = kText;
        ImVec4 stateCol = kAccent;
        switch (status) {
        case kWcPrompt1: msg = S_ANALYZER_PROMPT1; hasState = false; break;
        case kWcAnalyzing1: msg = S_ANALYZER_PROMPT1; state = S_ANALYZER_ANALYZING; break;
        case kWcFailed1: msg = S_ANALYZER_FAILED1; hasState = false; msgCol = kAmber; break;
        case kWcDetected: msg = S_ANALYZER_DETECTED; hasState = false; msgCol = kGreenText; break;
        case kWcPrompt2: msg = S_ANALYZER_PROMPT2; hasState = false; break;
        case kWcAnalyzing2: msg = S_ANALYZER_PROMPT2; state = S_ANALYZER_ANALYZING; break;
        case kWcFailed2: msg = S_ANALYZER_NOT_FOUND; hasState = false; msgCol = kAmber; break;
        case kWcSaved: msg = S_ANALYZER_SAVED; hasState = false; msgCol = kGreenText; break;
        default: break;
        }
        const float dotR = 4.5f * scale_;
        const float dotX = innerStart.x + 16.0f * scale_ + dotR;
        const float textX = dotX + dotR + 11.0f * scale_;
        const float textW = std::max(1.0f, innerStart.x + innerW - 16.0f * scale_ - textX);
        const ImVec4 dotCol = (status == kWcDetected || status == kWcSaved) ? kGreen
                              : ((status == kWcFailed1 || status == kWcFailed2) ? kAmber : kAccent);
        const std::string text = T(msg);
        // Count the wrapped lines so the state line always sits below the
        // whole message in every language.
        int textLines = 1;
        {
            const char* end = text.c_str() + text.size();
            const char* cur = text.c_str();
            while (cur < end && textLines < 5) {
                const char* next = font->CalcWordWrapPosition(bodyFs, cur, end, textW);
                if (next <= cur) break;
                cur = next;
                while (cur < end && (*cur == ' ' || *cur == '\n')) ++cur;
                if (cur < end) ++textLines;
            }
        }
        const float textH = lineH * static_cast<float>(textLines);
        const float blockH = textH + (hasState ? 6.0f * scale_ + stateFs : 0.0f);
        // The message well is sized to its text and centred in the card, so a
        // one-line message never sits in a huge empty box.
        const float wellH = blockH + 26.0f * scale_;
        const float availH = std::max(1.0f, availBottom - availTop);
        const float wellTop = availTop + std::max(0.0f, (availH - wellH) * 0.5f);
        const float wellBottom = wellTop + wellH;
        dl->AddRectFilled(ImVec2(innerStart.x, wellTop), ImVec2(innerStart.x + innerW, wellBottom),
                          ImGui::GetColorU32(kWellFill), 10.0f * scale_);
        dl->AddRect(ImVec2(innerStart.x, wellTop), ImVec2(innerStart.x + innerW, wellBottom),
                    ImGui::GetColorU32(kBorder), 10.0f * scale_, 0, 1.0f);
        const float textY = wellTop + (wellH - blockH) * 0.5f;
        dl->AddCircleFilled(ImVec2(dotX, textY + bodyFs * 0.52f), dotR, ImGui::GetColorU32(dotCol));
        dl->AddText(font, bodyFs, ImVec2(textX, textY), ImGui::GetColorU32(msgCol), text.c_str(), nullptr, textW);
        if (hasState) {
            dl->AddText(font, stateFs, ImVec2(textX, textY + textH + 6.0f * scale_),
                        ImGui::GetColorU32(stateCol), T(state));
        }
        ImGui::SetCursorScreenPos(ImVec2(textX, wellBottom + 12.0f * scale_));
    }

    // Footer: the primary action (Scan with F1 / Continue with F2) and Close.
    // The saved state only needs Close. Each button shows its key under the
    // label.
    {
        const bool saved = status == kWcSaved;
        const bool canContinue = AnalyzerCanContinue(status);
        const bool analyzing = AnalyzerIsAnalyzing(status);
        const float primaryW = saved ? 0.0f : std::max(1.0f, (innerW - gap) * 0.62f);
        const float closeW = saved ? innerW : std::max(1.0f, innerW - gap - primaryW);
        const float bottomY = footerTop;
        const float y = std::max(ImGui::GetCursorScreenPos().y + 4.0f * scale_, bottomY);
        ImGui::SetCursorScreenPos(ImVec2(innerStart.x, y));
        const float bindFs = fs * 0.86f;
        struct CardButton {
            const char* label;
            std::string bindText;
            bool accent = false;
            bool disabled = false;
        };
        CardButton buttons[2];
        int count = 0;
        if (!saved) {
            CardButton& b = buttons[count++];
            b.label = T(canContinue ? S_ANALYZER_CONTINUE : S_ANALYZER_SCAN);
            b.bindText = canContinue ? BindName(kCaptureContinueKey) : BindName(cfg.hkAutoPick);
            b.accent = true;
            b.disabled = analyzing;
        }
        CardButton& closeBtn = buttons[count++];
        closeBtn.label = T(S_CLOSE);
        closeBtn.bindText = "Esc";

        ImDrawList* btnDl = ImGui::GetWindowDrawList();
        int clicked = -1;
        float x = innerStart.x;
        for (int i = 0; i < 2; ++i) {
            if (i >= count) break;
            ImGui::SetCursorScreenPos(ImVec2(x, y));
            CardButton& b = buttons[i];
            const float bw = (i == 0 && count == 2) ? primaryW : closeW;
            ImGui::PushID(i);
            const ImVec2 bp = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##cardbtn", ImVec2(bw, btnH));
            const bool hovered = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            if (hovered) buttonHovered = true;
            if (ImGui::IsItemClicked() && !b.disabled) clicked = i;
            ImGui::PopID();
            const float alpha = b.disabled ? 0.60f : 1.0f;
            ImVec4 bg = b.accent ? kAccentBg : (hovered ? kSurfaceHover : kSurfaceHi);
            ImVec4 border = b.accent ? kAccentDim : (hovered || held ? kBorderHi : kBorder);
            bg.w = alpha;
            border.w = alpha;
            btnDl->AddRectFilled(bp, ImVec2(bp.x + bw, bp.y + btnH), ImGui::GetColorU32(bg), 8.0f * scale_);
            btnDl->AddRect(bp, ImVec2(bp.x + bw, bp.y + btnH), ImGui::GetColorU32(border), 8.0f * scale_, 0, 1.0f);
            const ImVec4 labelCol = b.disabled ? ImVec4(0.74f, 0.77f, 0.82f, 1.0f) : kTextBright;
            const ImVec4 bindCol = b.disabled ? ImVec4(kMuted.x, kMuted.y, kMuted.z, 0.9f)
                                              : (b.accent ? kAccent : kMuted);
            const std::string labelShown = ElideText(b.label, std::max(1.0f, bw - 10.0f * scale_), font, fs);
            const std::string bindShown = ElideText(b.bindText, std::max(1.0f, bw - 10.0f * scale_), font, bindFs);
            const float labelW = TextWidthAt(labelShown, font, fs);
            const float bindW = TextWidthAt(bindShown, font, bindFs);
            const float totalH = fs + 2.0f * scale_ + bindFs;
            const float top = bp.y + (btnH - totalH) * 0.5f;
            btnDl->AddText(font, fs, ImVec2(bp.x + (bw - labelW) * 0.5f, top),
                           ImGui::GetColorU32(labelCol), labelShown.c_str());
            btnDl->AddText(font, bindFs, ImVec2(bp.x + (bw - bindW) * 0.5f, top + fs + 2.0f * scale_),
                           ImGui::GetColorU32(bindCol), bindShown.c_str());
            if (hovered && bindShown != b.bindText) ImGui::SetTooltip("%s", b.bindText.c_str());
            x += bw + gap;
        }
        if (saved) {
            if (clicked == 0) out.analyzerClose = true;
        } else if (clicked == 0) {
            if (canContinue) out.analyzerContinue = true;
            else if (!buttons[0].disabled) out.analyzerScan = true;
        } else if (clicked == 1) {
            out.analyzerClose = true;
        }
    }
    if (dragHovered && !buttonHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void GUI::DrawHud(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    const EngineStatus status = in.status ? *in.status : EngineStatus{};
    const bool scanning = in.status && status.scanning;
    const bool armed = in.enabled;
    const bool locked = cfg.hudLocked;

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    const float pad = 12.0f * scale_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kSurface);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::BeginChild("##hudcard", ImVec2(avail.x, avail.y), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // No border line around the HUD box: the card fill alone defines the box.

    // Whole HUD body is one drag area when unlocked. Submitted first, so the
    // Lock, close, Arm/Disarm and Menu buttons drawn below still take their
    // own clicks. When locked the window is click-through and never moves.
    const ImVec2 cardPos = ImGui::GetWindowPos();
    const ImVec2 cardSize = ImGui::GetWindowSize();
    const ImVec2 contentStart = ImGui::GetCursorScreenPos();
    bool dragHovered = false;
    if (!locked) {
        ImGui::SetCursorScreenPos(cardPos);
        const float resizeCorner = 22.0f * scale_;
        ImGui::SetNextItemAllowOverlap(); // buttons drawn later still take their own clicks
        ImGui::InvisibleButton("##huddragall", ImVec2(std::max(1.0f, cardSize.x - resizeCorner),
                                                       std::max(1.0f, cardSize.y - resizeCorner)));
        dragHovered = ImGui::IsItemHovered();
        DragWindow(in, ImGui::IsItemActivated(), &cfg.hudX, &cfg.hudY);
        ImGui::SetCursorScreenPos(contentStart);
    }
    bool buttonHovered = false;

    ImFont* const font = ImGui::GetFont();
    const float fontS = ImGui::GetFontSize();
    const float baseFs = ImGui::GetStyle().FontSizeBase;
    const float spacingX = ImGui::GetStyle().ItemSpacing.x;

    // Licence information lives in the HUD only: plan and countdown at the
    // top of the HUD card.
    if (in.licensePlan && *in.licensePlan) {
        const float licFs = baseFs * 0.84f;
        const std::string licFull = in.licenseSeconds < 0.0 ? Fmt1(S_KEY_NEVER, in.licensePlan)
                                                            : Fmt1(S_KEY_TIME_LEFT, Clock(in.licenseSeconds));
        const std::string licText = ElideText(licFull, std::max(1.0f, ImGui::GetContentRegionAvail().x), font, licFs);
        const ImVec2 lp = ImGui::GetCursorScreenPos();
        const ImVec4 licCol = (in.licenseSeconds >= 0.0 && in.licenseSeconds < 60.0) ? kWarn : kMuted;
        dl->AddText(font, licFs, lp, ImGui::GetColorU32(licCol), licText.c_str());
        ImGui::Dummy(ImVec2(0.0f, licFs + 4.0f * scale_));
    }

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);

    // Header: visible drag handle (unlocked), title, Lock button, close button.
    const float headerH = 24.0f * scale_;
    const float closeSize = 20.0f * scale_;
    const float lockH = 20.0f * scale_;
    const float headerGap = 4.0f * scale_;
    const char* lockText = T(locked ? S_HUD_UNLOCK : S_HUD_LOCK);
    const float lockFs = baseFs * 0.82f;
    const float lockTextW = TextWidthAt(lockText, font, lockFs);
    const float lockW = std::max(48.0f * scale_, lockTextW + 12.0f * scale_);
    const float trailingW = (locked ? 0.0f : closeSize + headerGap) + lockW + headerGap;
    const float handleW = locked ? 0.0f : 14.0f * scale_;
    const float dragW = std::max(24.0f * scale_, availW - trailingW);
    {
        const ImVec2 p = p0;
        if (!locked) {
            for (int row = 0; row < 3; ++row) {
                for (int col = 0; col < 2; ++col) {
                    dl->AddCircleFilled(
                        ImVec2(p.x + (2.0f + col * 5.0f) * scale_,
                               p.y + headerH * 0.5f - 6.0f * scale_ + row * 6.0f * scale_),
                        1.6f * scale_, ImGui::GetColorU32(dragHovered ? kText : kMuted));
                }
            }
        }
        const float titleFs = baseFs * 0.86f;
        const std::string title = ElideText(T(S_APP_TITLE),
                                            std::max(0.0f, dragW - handleW - 4.0f * scale_), font, titleFs);
        const ImVec2 titleSize = font->CalcTextSizeA(titleFs, FLT_MAX, 0.0f, title.c_str());
        dl->AddText(font, titleFs, ImVec2(p.x + handleW, p.y + (headerH - titleSize.y) * 0.5f),
                    ImGui::GetColorU32(kMuted), title.c_str());

        // One Lock / Unlock button in both states. Locked = click-through, so
        // the HUD passes every click to the game; unlock from the menu Window
        // section.
        const float lockX = p.x + availW - (locked ? 0.0f : closeSize + headerGap) - lockW;
        const float lockY = p.y + (headerH - lockH) * 0.5f;
        ImGui::SetCursorScreenPos(ImVec2(lockX, lockY));
        ImGui::InvisibleButton("##hudlock", ImVec2(lockW, lockH));
        const bool lockHovered = ImGui::IsItemHovered();
        if (lockHovered) buttonHovered = true;
        const bool lockClicked = ImGui::IsItemClicked();
        const ImVec2 lockMin(lockX, lockY);
        const ImVec2 lockMax(lockX + lockW, lockY + lockH);
        dl->AddRectFilled(lockMin, lockMax,
                          ImGui::GetColorU32(lockHovered ? kSurfaceHover : kSurfaceHi), 4.0f * scale_);
        const ImVec2 lockTs = font->CalcTextSizeA(lockFs, FLT_MAX, 0.0f, lockText);
        dl->AddText(font, lockFs,
                    ImVec2(lockX + (lockW - lockTs.x) * 0.5f, lockY + (lockH - lockTs.y) * 0.5f),
                    ImGui::GetColorU32(lockHovered ? kText : kMuted), lockText);
        if (lockClicked) out.toggleHudLock = true;

        if (!locked) {
            const float closeX = p.x + availW - closeSize;
            const float closeY = p.y + (headerH - closeSize) * 0.5f;
            ImGui::SetCursorScreenPos(ImVec2(closeX, closeY));
            ImGui::InvisibleButton("##hudclose", ImVec2(closeSize, closeSize));
            const bool closeHover = ImGui::IsItemHovered();
            if (closeHover) buttonHovered = true;
            const bool closeClicked = ImGui::IsItemClicked();
            const ImVec2 closeMin(closeX, closeY);
            const ImVec2 closeMax(closeX + closeSize, closeY + closeSize);
            dl->AddRectFilled(closeMin, closeMax, ImGui::GetColorU32(closeHover ? kSurfaceHover : kSurfaceHi),
                              4.0f * scale_);
            if (closeHover) dl->AddRect(closeMin, closeMax, ImGui::GetColorU32(kBorderHi), 4.0f * scale_, 0, 1.0f);
            const ImVec2 cc(closeX + closeSize * 0.5f, closeY + closeSize * 0.5f);
            const float xr = 4.2f * scale_;
            const ImU32 xCol = ImGui::GetColorU32(closeHover ? kText : kMuted);
            dl->AddLine(ImVec2(cc.x - xr, cc.y - xr), ImVec2(cc.x + xr, cc.y + xr), xCol, 1.5f * scale_);
            dl->AddLine(ImVec2(cc.x - xr, cc.y + xr), ImVec2(cc.x + xr, cc.y - xr), xCol, 1.5f * scale_);
            if (closeClicked) out.requestExit = true;
        }
    }

    // Rows are placed explicitly so text never overlaps or pushes the button
    // row out of the bottom of the card. The larger minimum includes the HUD
    // licence line and leaves a clean margin below the buttons.
    const float rowGap = 4.0f * scale_;
    float y = p0.y + headerH + rowGap;

    // Row 1: status dot + Armed/Idle, scan rate on the right.
    {
        const float rowH = std::max(17.0f * scale_, fontS);
        const float textY = y + (rowH - fontS) * 0.5f;
        const std::string statusText = T(armed ? S_ST_ARMED : S_ST_IDLE);
        dl->AddCircleFilled(ImVec2(p0.x + 5.0f * scale_, y + rowH * 0.5f), 3.5f * scale_,
                            ImGui::GetColorU32(armed ? kAccent : kDim));
        const float statusX = p0.x + 16.0f * scale_;
        const float statusW = TextWidthAt(statusText, font, fontS);
        const float maxMetaW = std::max(0.0f, availW - 16.0f * scale_ - statusW - 8.0f * scale_);
        char rate[24]{};
        std::snprintf(rate, sizeof(rate), "%d Hz", ScanHzForMs(cfg.scanIntervalMs));
        const std::string meta = maxMetaW > 16.0f * scale_ ? ElideText(rate, maxMetaW, font, fontS) : std::string();
        if (!meta.empty()) {
            const float metaW = TextWidthAt(meta, font, fontS);
            dl->AddText(font, fontS, ImVec2(p0.x + availW - metaW, textY), ImGui::GetColorU32(kMuted),
                        meta.c_str());
        }
        dl->AddText(font, fontS, ImVec2(statusX, textY), ImGui::GetColorU32(armed ? kAccent : kMuted),
                    statusText.c_str());
        y += rowH + rowGap;
    }

    // Row 2: one short activity word. No verbose scanner details in the HUD.
    {
        const float fs = baseFs * 1.08f;
        const float rowH = std::max(17.0f * scale_, fs);
        const std::string state =
            scanning ? std::string(T(S_ST_SCANNING))
                     : std::string(T(S_ST_SCANNING)) + ": " + T(S_OFF);
        const ImVec4 soft(0.70f, 0.73f, 0.78f, 1.0f);
        const std::string shown = ElideText(state, availW, font, fs);
        if (!shown.empty()) {
            dl->AddText(font, fs, ImVec2(p0.x, y + (rowH - fs) * 0.5f),
                        ImGui::GetColorU32(scanning ? kAccent : soft), shown.c_str());
        }
        y += rowH + 8.0f * scale_;
    }

    // Button row: Arm/Idle and Menu (F6). Invis is not part of the F6 window.
    // Leave a small right margin so the resize grip in the corner does not sit
    // on top of the Menu button.
    {
        const float btnH = 28.0f * scale_;
        const float rowW = std::max(80.0f * scale_, availW - 6.0f * scale_);
        const float half = std::max(40.0f * scale_, (rowW - spacingX) * 0.5f);
        ImGui::SetCursorScreenPos(ImVec2(p0.x, y));
        if (armed) PushAccentButton();
        if (ImGui::Button(T(armed ? S_HUD_DISARM : S_HUD_ARM), ImVec2(half, btnH))) out.toggleEnabled = true;
        if (armed) PopAccentButton();
        if (ImGui::IsItemHovered()) buttonHovered = true;
        ImGui::SameLine();
        if (ImGui::Button(T(S_MENU_BUTTON), ImVec2(half, btnH))) out.toggleHud = true;
        if (ImGui::IsItemHovered()) buttonHovered = true;
    }

    // Cursor change while hovering any non-button part of the unlocked HUD.
    if (!locked && dragHovered && !buttonHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    DrawResizeGrip(cfg, in, true);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void GUI::Draw(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    EnsureBindProfiles(cfg);
    SetLanguage(cfg.language);
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    const bool hud = in.hudMode && !in.tutorialActive;
    const float pad = hud ? 8.0f * scale_ : 16.0f * scale_;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, hud ? pad : 12.0f * scale_));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    // The tutorial window is resized to the card by the main loop. If a very
    // short screen clamps that height, allow the outer window to scroll so the
    // footer buttons are still reachable instead of being clipped.
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    if (!in.tutorialActive && !in.analyzerActive)
        flags |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin("##overlay", nullptr, flags);
    if (in.analyzerActive) {
        tutorialWasActive_ = false;
        DrawAnalyzer(cfg, in, out);
    } else if (in.tutorialActive) {
        tutorialWasActive_ = true;
        DrawSetup(cfg, in, out);
    } else {
        tutorialWasActive_ = false;
        if (in.hudMode) {
            DrawHud(cfg, in, out);
        } else {
            DrawMenu(cfg, in, out);
        }
        if (!in.hudMode) DrawResizeGrip(cfg, in, false);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    CaptureBindProfile(cfg);
}

void GUI::DrawGate(const char* message, GuiOutputs& out) {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale_, 12.0f * scale_));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin("##overlay_gate", nullptr, flags);

    // Dark card fills the small window.
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kSurface);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale_, 16.0f * scale_));
    ImGui::BeginChild("##gatecard", ImVec2(avail.x, avail.y), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::GetWindowDrawList()->AddRect(c0, ImVec2(c0.x + avail.x, c0.y + avail.y), ImGui::GetColorU32(kBorder),
                                        12.0f * scale_, 0, 1.0f);

    // Title row: app name on the left, "key required" on the right. The tag
    // shortens instead of colliding with a long app name.
    {
        ImFont* const font = ImGui::GetFont();
        const float fs = ImGui::GetFontSize();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float rowW = ImGui::GetContentRegionAvail().x;
        const std::string title = T(S_APP_TITLE);
        const float titleW = TextWidthAt(title, font, fs);
        const float maxTagW = std::max(0.0f, rowW - titleW - 10.0f * scale_);
        const std::string tag = maxTagW > 12.0f * scale_
                                    ? ElideText(T(S_GATE_KEY_REQUIRED), maxTagW, font, fs)
                                    : std::string();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddText(font, fs, p, ImGui::GetColorU32(kText), title.c_str());
        if (!tag.empty()) {
            const float tagW = TextWidthAt(tag, font, fs);
            dl->AddText(font, fs, ImVec2(p.x + rowW - tagW, p.y), ImGui::GetColorU32(kMuted), tag.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + std::max(ImGui::GetTextLineHeight(), fs) + 8.0f * scale_));
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
    ImGui::TextColored(kMuted, "%s", T(S_GATE_ENTER));
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));

    if (keyFocus_) {
        ImGui::SetKeyboardFocusHere();
        keyFocus_ = false;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool submitted = ImGui::InputTextWithHint(
        "##key", "XXXX-XXXX-XXXX-XXXX", keyInput_, sizeof(keyInput_),
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsUppercase |
            ImGuiInputTextFlags_AutoSelectAll);
    ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));

    PushAccentButton();
    const bool clicked = ImGui::Button(T(S_GATE_UNLOCK), ImVec2(-FLT_MIN, 36.0f * scale_));
    PopAccentButton();
    if (submitted || clicked) {
        out.activate = true;
        out.activationKey = keyInput_;
    }

    if (message && *message) {
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        ImGui::PushStyleColor(ImGuiCol_Text, kBad);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
        ImGui::TextUnformatted(message);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    } else {
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
        ImGui::TextColored(kMuted, "%s", T(S_GATE_HINT));
        ImGui::TextColored(kDim, "%s", T(S_GATE_LIFETIME));
        ImGui::PopTextWrapPos();
    }

    // Exit sits quietly in the bottom-left corner of the card, but never
    // overlaps the hint/error text if a translation wraps onto extra lines.
    const char* exitText = T(S_EXIT);
    const float exitH = 28.0f * scale_;
    const float exitW = std::max(68.0f * scale_, ImGui::CalcTextSize(exitText).x + 22.0f * scale_);
    const float pinnedY = avail.y - ImGui::GetStyle().WindowPadding.y - exitH;
    const float exitY = std::max(ImGui::GetCursorPosY() + 8.0f * scale_, pinnedY);
    ImGui::SetCursorPosY(exitY);
    if (ImGui::Button(exitText, ImVec2(exitW, exitH))) out.requestExit = true;

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    ImGui::End();
    ImGui::PopStyleVar(2);
}

} // namespace pm
