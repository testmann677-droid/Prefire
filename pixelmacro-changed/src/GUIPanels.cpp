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

    // The whole Setup card is draggable like a normal window. The drag area is
    // submitted first, so the Next / Skip / Redo buttons below win the mouse
    // over their own rects.
    const ImVec2 winPos = ImGui::GetWindowPos();
    const ImVec2 winSize = ImGui::GetWindowSize();
    const ImVec2 innerStart = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(winPos);
    ImGui::SetNextItemAllowOverlap(); // Next / Skip / Redo drawn later still take their own clicks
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

    // Header: visible drag handle and "Setup" on the left, step text on the right.
    {
        const ImVec2 p = innerStart;
        const float headerH = 20.0f * scale_;
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 2; ++col) {
                dl->AddCircleFilled(
                    ImVec2(p.x + (2.0f + col * 5.0f) * scale_, p.y + (4.0f + row * 6.0f) * scale_),
                    1.7f * scale_, ImGui::GetColorU32(kMuted));
            }
        }
        const std::string titleFull = T(S_REPLAY_TUTORIAL); // "Setup"
        const std::string title = ElideText(titleFull, innerW - 96.0f * scale_, font, fs);
        dl->AddText(font, fs, ImVec2(p.x + 16.0f * scale_, p.y + (headerH - fs) * 0.5f),
                    ImGui::GetColorU32(kText), title.c_str());
        const std::string stepText = FmtInt2(S_STEP_OF, in.setupStep + 1, 2);
        const float sw = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, stepText.c_str()).x;
        dl->AddText(font, fs, ImVec2(p.x + innerW - sw, p.y + (headerH - fs) * 0.5f),
                    ImGui::GetColorU32(kMuted), stepText.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + headerH + 14.0f * scale_));
    }

    // Step name (plain words) and one short hint line.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float titleFs = baseFs * 1.32f;
        const std::string titleFull = T(in.setupStep == 0 ? S_SETUP_FULL_TITLE : S_SETUP_DAMAGED_TITLE);
        const std::string title = ElideText(titleFull, innerW, font, titleFs);
        dl->AddText(font, titleFs, p, ImGui::GetColorU32(kText), title.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + titleFs + 8.0f * scale_));
        const std::string hintFull = T(in.setupStep == 0 ? S_SETUP_FULL_HINT : S_SETUP_DAMAGED_HINT);
        const std::string hint = ElideText(hintFull, innerW, font, fs);
        ImGui::TextColored(kMuted, "%s", hint.c_str());
        if (hint != hintFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", hintFull.c_str());
    }

    // Status word only: "Analyzing", then "Applied" (or "Not found."). No
    // colour value, no swatch and no extra text.
    {
        ImGui::Dummy(ImVec2(0.0f, 12.0f * scale_));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float statusFs = baseFs * 1.25f;
        Str statusId = S_SETUP_ANALYZING;
        ImVec4 col = kAccent;
        if (in.setupStatus == 1) {
            statusId = S_SETUP_APPLIED;
        } else if (in.setupStatus == 2) {
            statusId = S_SETUP_NOT_FOUND;
            col = kWarn;
        }
        dl->AddText(font, statusFs, p, ImGui::GetColorU32(col), T(statusId));
        ImGui::Dummy(ImVec2(innerW, statusFs + 4.0f * scale_));
    }

    // Footer buttons: Next, Skip, Redo (same size, pinned to the bottom).
    {
        const float btnH = 34.0f * scale_;
        const float gap = 8.0f * scale_;
        const float btnW = (innerW - gap * 2.0f) / 3.0f;
        const float bottomY = winPos.y + winSize.y - pad - btnH;
        const float y = std::max(ImGui::GetCursorScreenPos().y + 4.0f * scale_, bottomY);
        ImGui::SetCursorScreenPos(ImVec2(innerStart.x, y));
        const char* labels[3] = {T(S_SETUP_NEXT), T(S_SETUP_SKIP), T(S_SETUP_REDO)};
        for (int i = 0; i < 3; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, gap);
            const std::string shown = ElideText(labels[i], std::max(1.0f, btnW - 12.0f * scale_), font, fs);
            if (i == 0) PushAccentButton();
            const bool clicked = ImGui::Button(shown.c_str(), ImVec2(btnW, btnH));
            if (i == 0) PopAccentButton();
            if (ImGui::IsItemHovered()) buttonHovered = true;
            if (clicked) {
                if (i == 0) out.setupNext = true;
                else if (i == 1) out.setupSkip = true;
                else out.setupRedo = true;
            }
        }
    }
    if (dragHovered && !buttonHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

// Wall Color Analyzer (F1): same card style as Setup. It shows one short
// prompt (or result line), the Scan button and Close. It never names a colour,
// never shows a value or swatch and never explains how the scan works.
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

    // Header: drag dots and the title on the left, step text on the right.
    {
        const ImVec2 p = innerStart;
        const float headerH = 20.0f * scale_;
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
        const std::string stepText = FmtInt2(S_STEP_OF, in.analyzerStep + 1, 2);
        const float sw = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, stepText.c_str()).x;
        dl->AddText(font, fs, ImVec2(p.x + innerW - sw, p.y + (headerH - fs) * 0.5f),
                    ImGui::GetColorU32(kMuted), stepText.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + headerH + 14.0f * scale_));
    }

    // Main text: prompt, captured line, failure line. Space is reserved for
    // three lines so the layout never jumps between states.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float bodyFs = baseFs * 1.10f;
        const float lineH = bodyFs * 1.38f;
        std::string text;
        ImVec4 col = kText;
        const std::string scanKey = BindName(TakePicBind(cfg));
        const std::string redoKey = BindName(cfg.hkRedo != 0 ? cfg.hkRedo : TakePicBind(cfg));
        if (in.analyzerStatus == kAnalyzerCaptured) {
            text = Fmt1(in.analyzerStep == 0 ? S_ANALYZER_DONE1 : S_ANALYZER_DONE2, redoKey);
        } else if (in.analyzerStatus == kAnalyzerNotFound) {
            text = Fmt1(S_ANALYZER_NOT_FOUND, scanKey);
            col = kWarn;
        } else if (in.analyzerStatus == kAnalyzerAnalyzing) {
            text = Fmt1(in.analyzerStep == 0 ? S_ANALYZER_PROMPT1 : S_ANALYZER_PROMPT2, scanKey);
            col = kMuted;
        } else {
            text = Fmt1(in.analyzerStep == 0 ? S_ANALYZER_PROMPT1 : S_ANALYZER_PROMPT2, scanKey);
        }
        if (!text.empty()) {
            dl->AddText(font, bodyFs, p, ImGui::GetColorU32(col), text.c_str(), nullptr, innerW);
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + lineH * 3.0f));
    }

    // Status line: the step state in one word ("Analyzing" / "Captured" /
    // "Not found."). The step number stays in the header on the right.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float statusFs = baseFs * 1.25f;
        if (in.analyzerStatus == kAnalyzerAnalyzing) {
            dl->AddText(font, statusFs, p, ImGui::GetColorU32(kAccent), T(S_SETUP_ANALYZING));
        } else if (in.analyzerStatus == kAnalyzerCaptured) {
            dl->AddText(font, statusFs, p, ImGui::GetColorU32(kAccent), T(S_ANALYZER_CAPTURED));
        } else if (in.analyzerStatus == kAnalyzerNotFound) {
            dl->AddText(font, statusFs, p, ImGui::GetColorU32(kWarn), T(S_SETUP_NOT_FOUND));
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + statusFs + 4.0f * scale_));
    }

    // Footer buttons: Scan (Take Pic: current step), Redo (scan the current
    // step again at any time, also while Analyzing), Next (explicit step
    // advance, enabled only after a capture) and Close. Each button shows its
    // key or controller button under the label.
    {
        const float btnH = 44.0f * scale_;
        const float gap = 6.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap * 3.0f) / 4.0f);
        const float bottomY = winPos.y + winSize.y - pad - btnH;
        const float y = std::max(ImGui::GetCursorScreenPos().y + 4.0f * scale_, bottomY);
        ImGui::SetCursorScreenPos(ImVec2(innerStart.x, y));
        const float bindFs = fs * 0.86f;
        struct CardButton {
            const char* label;
            std::string bindText;
            bool accent = false;
            bool disabled = false;
        };
        CardButton buttons[4];
        buttons[0].label = T(S_ANALYZER_SCAN);
        buttons[0].bindText = BindName(TakePicBind(cfg));
        buttons[0].accent = true;
        buttons[0].disabled = in.analyzerStatus == kAnalyzerAnalyzing;
        buttons[1].label = T(S_ANALYZER_REDO);
        buttons[1].bindText = BindName(cfg.hkRedo);
        buttons[2].label = T(S_SETUP_NEXT);
        buttons[2].bindText = BindName(cfg.hkNext);
        buttons[2].disabled = !AnalyzerCanAdvance(in.analyzerStatus);
        buttons[3].label = T(S_CLOSE);
        buttons[3].bindText = "Esc";

        ImDrawList* btnDl = ImGui::GetWindowDrawList();
        int clicked = -1;
        for (int i = 0; i < 4; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, gap);
            const CardButton& b = buttons[i];
            ImGui::PushID(i);
            const ImVec2 bp = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##cardbtn", ImVec2(btnW, btnH));
            const bool hovered = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            if (hovered) buttonHovered = true;
            if (ImGui::IsItemClicked() && !b.disabled) clicked = i;
            ImGui::PopID();
            const float alpha = b.disabled ? ImGui::GetStyle().DisabledAlpha : 1.0f;
            ImVec4 bg = b.accent && !b.disabled ? kAccentBg : (hovered ? kSurfaceHover : kSurfaceHi);
            ImVec4 border = b.accent && !b.disabled ? kAccentDim : (hovered || held ? kBorderHi : kBorder);
            bg.w = alpha;
            border.w = alpha;
            btnDl->AddRectFilled(bp, ImVec2(bp.x + btnW, bp.y + btnH), ImGui::GetColorU32(bg), 8.0f * scale_);
            btnDl->AddRect(bp, ImVec2(bp.x + btnW, bp.y + btnH), ImGui::GetColorU32(border), 8.0f * scale_, 0, 1.0f);
            const ImVec4 labelCol = b.disabled ? ImVec4(kMuted.x, kMuted.y, kMuted.z, alpha)
                                               : (hovered ? kText : kText);
            const ImVec4 bindCol = b.disabled ? ImVec4(kMuted.x, kMuted.y, kMuted.z, alpha * 0.8f)
                                              : (b.bindText == T(S_NOT_SET_KEY) ? kMuted : kAccent);
            const std::string labelShown =
                ElideText(b.label, std::max(1.0f, btnW - 8.0f * scale_), font, fs);
            const std::string bindShown =
                ElideText(b.bindText, std::max(1.0f, btnW - 8.0f * scale_), font, bindFs);
            const float labelW = TextWidthAt(labelShown, font, fs);
            const float bindW = TextWidthAt(bindShown, font, bindFs);
            const float totalH = fs + 2.0f * scale_ + bindFs;
            const float top = bp.y + (btnH - totalH) * 0.5f;
            btnDl->AddText(font, fs, ImVec2(bp.x + (btnW - labelW) * 0.5f, top),
                           ImGui::GetColorU32(labelCol), labelShown.c_str());
            btnDl->AddText(font, bindFs, ImVec2(bp.x + (btnW - bindW) * 0.5f, top + fs + 2.0f * scale_),
                           ImGui::GetColorU32(bindCol), bindShown.c_str());
            if (hovered && bindShown != b.bindText) ImGui::SetTooltip("%s", b.bindText.c_str());
        }
        if (clicked == 0 && !buttons[0].disabled) out.analyzerScan = true;
        else if (clicked == 1) out.analyzerRedo = true;
        else if (clicked == 2 && !buttons[2].disabled) out.analyzerNext = true;
        else if (clicked == 3) out.analyzerClose = true;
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
    dl->AddRect(c0, ImVec2(c0.x + avail.x, c0.y + avail.y), ImGui::GetColorU32(kBorder), 10.0f * scale_,
                0, 1.0f);

    // Whole HUD body is one drag area when unlocked. Submitted first, so the
    // Lock, close, Arm/Disarm and Menu buttons drawn below still take their
    // own clicks. When locked the window is click-through and never moves.
    const ImVec2 cardPos = ImGui::GetWindowPos();
    const ImVec2 cardSize = ImGui::GetWindowSize();
    const ImVec2 contentStart = ImGui::GetCursorScreenPos();
    bool dragHovered = false;
    if (!locked) {
        ImGui::SetCursorScreenPos(cardPos);
        ImGui::SetNextItemAllowOverlap(); // buttons drawn later still take their own clicks
        ImGui::InvisibleButton("##huddragall", cardSize);
        dragHovered = ImGui::IsItemHovered();
        DragWindow(in, ImGui::IsItemActivated(), &cfg.hudX, &cfg.hudY);
        ImGui::SetCursorScreenPos(contentStart);
    }
    bool buttonHovered = false;

    ImFont* const font = ImGui::GetFont();
    const float fontS = ImGui::GetFontSize();
    const float baseFs = ImGui::GetStyle().FontSizeBase;
    const float spacingX = ImGui::GetStyle().ItemSpacing.x;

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
    // row out of the bottom of the card. Content needs 138 logical pixels
    // including the outer and card padding, so the minimum is 144 and the
    // default is 148.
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

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void GUI::Draw(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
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
        DrawResizeGrip(cfg, in, in.hudMode);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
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
