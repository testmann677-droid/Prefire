#include "GUI.h"

#include "GuiStyle.h"
#include "I18n.h"
#include "Icons.h"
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
float gapSmall(float scale) { return 19.0f * scale; }
} // namespace

// (The tutorial card is drawn in TutorialPanel.cpp.)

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
        const float headerH = 26.0f * scale_;
        const float badge = 24.0f * scale_;
        const ImVec2 b0(p.x, p.y + (headerH - badge) * 0.5f);
        const ImVec2 b1(b0.x + badge, b0.y + badge);
        dl->AddRectFilled(b0, b1, ImGui::GetColorU32(kAccentBg), 7.0f * scale_);
        dl->AddRect(b0, b1, ImGui::GetColorU32(kAccentDim), 7.0f * scale_, 0, 1.0f);
        icons::DrawCentered(dl, icons::kScanSearch, ImVec2((b0.x + b1.x) * 0.5f, (b0.y + b1.y) * 0.5f), 14.0f * scale_,
                            ImGui::GetColorU32(kAccent));
        const std::string titleFull = T(S_ANALYZER_TITLE);
        const std::string title = ElideText(titleFull, innerW - 112.0f * scale_, font, fs * 1.04f);
        dl->AddText(font, fs * 1.04f, ImVec2(b1.x + 9.0f * scale_, p.y + (headerH - fs * 1.04f) * 0.5f),
                    ImGui::GetColorU32(kTextBright), title.c_str());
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
        const ImVec4 kWellFill(0.050f, 0.050f, 0.050f, 1.0f);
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
            const float hoverT =
                HoverT(ImGui::GetID("##cardbtn"), (hovered || held) && !b.disabled, ImGui::GetIO().DeltaTime);
            ImVec4 bg = b.accent ? ImVec4(kAccentBg.x + (kAccentBgHi.x - kAccentBg.x) * hoverT,
                                          kAccentBg.y + (kAccentBgHi.y - kAccentBg.y) * hoverT,
                                          kAccentBg.z + (kAccentBgHi.z - kAccentBg.z) * hoverT, 1.0f)
                                 : ImVec4(kSurfaceHi.x + (kSurfaceHover.x - kSurfaceHi.x) * hoverT,
                                          kSurfaceHi.y + (kSurfaceHover.y - kSurfaceHi.y) * hoverT,
                                          kSurfaceHi.z + (kSurfaceHover.z - kSurfaceHi.z) * hoverT, 1.0f);
            ImVec4 border = b.accent ? ImVec4(kAccentDim.x + (kAccent.x - kAccentDim.x) * hoverT,
                                              kAccentDim.y + (kAccent.y - kAccentDim.y) * hoverT,
                                              kAccentDim.z + (kAccent.z - kAccentDim.z) * hoverT, 1.0f)
                                     : ImVec4(kBorder.x + (kBorderHi.x - kBorder.x) * hoverT,
                                              kBorder.y + (kBorderHi.y - kBorder.y) * hoverT,
                                              kBorder.z + (kBorderHi.z - kBorder.z) * hoverT, 1.0f);
            bg.w = alpha;
            border.w = alpha;
            btnDl->AddRectFilled(bp, ImVec2(bp.x + bw, bp.y + btnH), ImGui::GetColorU32(bg), 8.0f * scale_);
            btnDl->AddRect(bp, ImVec2(bp.x + bw, bp.y + btnH), ImGui::GetColorU32(border), 8.0f * scale_, 0, 1.0f);
            const ImVec4 labelCol = b.disabled ? ImVec4(0.70f, 0.70f, 0.70f, 1.0f) : kTextBright;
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
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float pad = 12.0f * scale_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::BeginChild("##hudcard", ImVec2(avail.x, avail.y), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 cardPos = ImGui::GetWindowPos();
    const ImVec2 cardSize = ImGui::GetWindowSize();
    // Card: graphite gradient with a hairline border.
    const ImVec4 cardTop(0.075f, 0.075f, 0.075f, 1.0f);
    const ImVec4 cardBot(0.040f, 0.040f, 0.040f, 1.0f);
    dl->AddRectFilledMultiColor(cardPos, ImVec2(cardPos.x + cardSize.x, cardPos.y + cardSize.y),
                                ImGui::GetColorU32(cardTop), ImGui::GetColorU32(cardTop),
                                ImGui::GetColorU32(cardBot), ImGui::GetColorU32(cardBot));
    dl->AddRect(cardPos, ImVec2(cardPos.x + cardSize.x, cardPos.y + cardSize.y), ImGui::GetColorU32(kBorder),
                12.0f * scale_, 0, 1.0f);

    // Whole HUD body is one drag area when unlocked. Submitted first, so the
    // Lock, close, Arm/Disarm and Menu buttons drawn below still take their
    // own clicks. When locked the window is click-through and never moves.
    const ImVec2 contentStart = ImGui::GetCursorScreenPos();
    bool dragHovered = false;
    if (!locked) {
        ImGui::SetCursorScreenPos(cardPos);
        const float resizeCorner = 22.0f * scale_;
        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("##huddragall", ImVec2(std::max(1.0f, cardSize.x - resizeCorner),
                                                       std::max(1.0f, cardSize.y - resizeCorner)));
        dragHovered = ImGui::IsItemHovered();
        DragWindow(in, ImGui::IsItemActivated(), &cfg.hudX, &cfg.hudY);
        ImGui::SetCursorScreenPos(contentStart);
    }
    bool buttonHovered = false;

    ImFont* const font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    const float baseFs = ImGui::GetStyle().FontSizeBase;
    const float spacingX = ImGui::GetStyle().ItemSpacing.x;
    const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);

    // Licence line (HUD only): plan and time left, quiet at the very top.
    if (in.licensePlan && *in.licensePlan) {
        const float licFs = baseFs * 0.88f;
        const std::string licFull = in.licenseSeconds < 0.0 ? Fmt1(S_KEY_NEVER, in.licensePlan)
                                                            : Fmt1(S_KEY_TIME_LEFT, Clock(in.licenseSeconds));
        const std::string licText = ElideText(licFull, availW - 20.0f * scale_, font, licFs);
        const ImVec2 lp = ImGui::GetCursorScreenPos();
        const ImVec4 licCol = (in.licenseSeconds >= 0.0 && in.licenseSeconds < 60.0) ? kWarn : kDim;
        icons::DrawCentered(dl, icons::kClock, ImVec2(lp.x + 6.0f * scale_, lp.y + licFs * 0.5f), 12.0f * scale_,
                            ImGui::GetColorU32(licCol));
        dl->AddText(font, licFs, ImVec2(std::floor(lp.x + 17.0f * scale_), std::floor(lp.y)), ImGui::GetColorU32(licCol),
                    licText.c_str());
        ImGui::Dummy(ImVec2(availW, licFs + 5.0f * scale_));
    }

    // Header: brand icon and title on the left, Lock and close on the right.
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float headerH = 24.0f * scale_;
    {
        const float brandSize = 15.0f * scale_;
        icons::DrawCentered(dl, icons::kScan, ImVec2(p0.x + brandSize * 0.5f, p0.y + headerH * 0.5f), brandSize,
                            ImGui::GetColorU32(kAccent));
        const float titleFs = baseFs * 0.92f;
        dl->AddText(font, titleFs, ImVec2(std::floor(p0.x + brandSize + 7.0f * scale_), std::floor(p0.y + (headerH - titleFs) * 0.5f)),
                    ImGui::GetColorU32(kMuted), T(S_APP_TITLE));

        const float closeSize = 24.0f * scale_;
        const float lockH = 24.0f * scale_;
        const char* lockText = T(locked ? S_HUD_UNLOCK : S_HUD_LOCK);
        const float lockFs = baseFs * 0.86f;
        const float lockIconW = 13.0f * scale_ + 5.0f * scale_;
        const float lockW = std::max(44.0f * scale_, TextWidthAt(lockText, font, lockFs) + lockIconW + 16.0f * scale_);
        const float lockX = p0.x + availW - (locked ? 0.0f : closeSize + 4.0f * scale_) - lockW;
        const float lockY = p0.y + (headerH - lockH) * 0.5f;
        ImGui::SetCursorScreenPos(ImVec2(lockX, lockY));
        bool lockHovered = false;
        if (AnimButton("##hudlock", lockText, locked ? icons::kLock : icons::kUnlock, nullptr, ImVec2(lockW, lockH), 2,
                       dt, false, nullptr, &lockHovered)) {
            out.toggleHudLock = true;
        }
        if (lockHovered) buttonHovered = true;

        if (!locked) {
            const float closeX = p0.x + availW - closeSize;
            const float closeY = p0.y + (headerH - closeSize) * 0.5f;
            ImGui::SetCursorScreenPos(ImVec2(closeX, closeY));
            ImGui::PushID("##hudclose");
            const ImGuiID cid = ImGui::GetID("##x");
            ImGui::InvisibleButton("##x", ImVec2(closeSize, closeSize));
            const bool closeHover = ImGui::IsItemHovered();
            const bool closeClicked = ImGui::IsItemClicked();
            ImGui::PopID();
            const float ch = HoverT(cid, closeHover, dt);
            if (closeHover) {
                buttonHovered = true;
                ImGui::SetTooltip("%s", T(S_CLOSE));
            }
            const ImVec2 a(closeX, closeY);
            const ImVec2 b(closeX + closeSize, closeY + closeSize);
            if (ch > 0.01f) {
                dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(kSurfaceHover.x, kSurfaceHover.y, kSurfaceHover.z, ch)),
                                  6.0f * scale_);
                dl->AddRect(a, b, ImGui::GetColorU32(ImVec4(kBorderHi.x, kBorderHi.y, kBorderHi.z, ch)), 6.0f * scale_,
                            0, 1.0f);
            }
            icons::DrawCentered(dl, icons::kX, ImVec2(closeX + closeSize * 0.5f, closeY + closeSize * 0.5f),
                                15.0f * scale_,
                                ImGui::GetColorU32(ImVec4(kMuted.x + (kTextBright.x - kMuted.x) * ch,
                                                         kMuted.y + (kTextBright.y - kMuted.y) * ch,
                                                         kMuted.z + (kTextBright.z - kMuted.z) * ch, 1.0f)));
            if (closeClicked) out.requestExit = true;
        }
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + headerH + 5.0f * scale_));
    }

    // Status row: ringed dot, Armed / Idle in large text, scan rate on the right.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float statusFs = baseFs * 1.26f;
        const float rowH = std::max(20.0f * scale_, statusFs);
        const ImVec2 dc(p.x + 10.0f * scale_, p.y + rowH * 0.5f);
        const float dotR = 9.0f * scale_;
        dl->AddCircleFilled(dc, dotR, ImGui::GetColorU32(armed ? kAccent : kSurfaceHover));
        if (armed) {
            dl->AddCircle(dc, dotR + 3.0f * scale_, ImGui::GetColorU32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.25f)), 24,
                          1.2f * scale_);
            dl->AddCircleFilled(dc, 3.6f * scale_, ImGui::GetColorU32(ImVec4(0.040f, 0.040f, 0.040f, 1.0f)));
        } else {
            dl->AddCircle(dc, dotR, ImGui::GetColorU32(kBorderHi), 24, 1.0f * scale_);
            dl->AddCircleFilled(dc, 3.2f * scale_, ImGui::GetColorU32(kDim));
        }
        const std::string statusText = T(armed ? S_ST_ARMED : S_ST_IDLE);
        const float statusX = p.x + 26.0f * scale_;
        dl->AddText(font, statusFs, ImVec2(std::floor(statusX), std::floor(p.y + (rowH - statusFs) * 0.5f)),
                    ImGui::GetColorU32(armed ? kAccent : kMuted), statusText.c_str());
        char rate[24]{};
        std::snprintf(rate, sizeof(rate), "%d Hz", ScanHzForMs(cfg.scanIntervalMs));
        const float statusW = TextWidthAt(statusText, font, statusFs);
        const float metaFs = baseFs * 0.98f;
        const std::string meta = ElideText(rate, std::max(0.0f, availW - 30.0f * scale_ - statusW), font, metaFs);
        if (!meta.empty()) {
            const float metaW = TextWidthAt(meta, font, metaFs);
            const float gaugeS = 13.0f * scale_;
            const float metaX = p.x + availW - metaW;
            icons::DrawCentered(dl, icons::kGauge, ImVec2(metaX - gapSmall(scale_), p.y + rowH * 0.5f), gaugeS,
                                ImGui::GetColorU32(kDim));
            dl->AddText(font, metaFs, ImVec2(std::floor(metaX), std::floor(p.y + (rowH - metaFs) * 0.5f)),
                        ImGui::GetColorU32(kMuted), meta.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH + 4.0f * scale_));
    }

    // Activity row: one short state line with a radar icon.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float actFs = baseFs * 1.04f;
        const float rowH = std::max(18.0f * scale_, actFs);
        const std::string state = scanning ? std::string(T(S_ST_SCANNING))
                                           : std::string(T(S_ST_SCANNING)) + ": " + T(S_OFF);
        const ImVec4 tone = scanning ? kAccent : kDim;
        icons::DrawCentered(dl, icons::kRadar, ImVec2(p.x + 8.0f * scale_, p.y + rowH * 0.5f), 15.0f * scale_,
                            ImGui::GetColorU32(tone));
        const std::string shown = ElideText(state, std::max(1.0f, availW - 24.0f * scale_), font, actFs);
        dl->AddText(font, actFs, ImVec2(std::floor(p.x + 22.0f * scale_), std::floor(p.y + (rowH - actFs) * 0.5f)),
                    ImGui::GetColorU32(scanning ? kAccent : ImVec4(0.74f, 0.74f, 0.74f, 1.0f)), shown.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH + 5.0f * scale_));
    }

    // Hairline divider above the button row.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(p.x, std::floor(p.y)), ImVec2(p.x + availW, std::floor(p.y)), ImGui::GetColorU32(kBorder),
                    1.0f);
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 7.0f * scale_));
    }

    // Button row: Arm / Stop with icon, then Menu. Right margin keeps the
    // resize grip clear of the Menu button.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float btnH = 30.0f * scale_;
        const float rowW = std::max(80.0f * scale_, availW - 6.0f * scale_);
        const float half = std::max(40.0f * scale_, (rowW - spacingX) * 0.5f);
        ImGui::SetCursorScreenPos(p);
        bool hovArm = false;
        if (AnimButton("##hudarm", T(armed ? S_HUD_DISARM : S_HUD_ARM), armed ? icons::kStop : icons::kPlay, nullptr,
                       ImVec2(half, btnH), armed ? 1 : 0, dt, false, nullptr, &hovArm)) {
            out.toggleEnabled = true;
        }
        if (hovArm) buttonHovered = true;
        ImGui::SetCursorScreenPos(ImVec2(p.x + half + spacingX, p.y));
        bool hovMenu = false;
        if (AnimButton("##hudmenu", T(S_MENU_BUTTON), icons::kDashboard, nullptr, ImVec2(half, btnH), 0, dt, false,
                       nullptr, &hovMenu)) {
            out.toggleHud = true;
        }
        if (hovMenu) buttonHovered = true;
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
    const int volume = cfg.uiVolume < 0 ? -100 : (cfg.uiVolume > 100 ? 100 : cfg.uiVolume);
    g_uiSoundVolume.store(volume);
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
        const float maxTagW = std::max(0.0f, rowW - titleW - 34.0f * scale_);
        const std::string tag = maxTagW > 12.0f * scale_
                                    ? ElideText(T(S_GATE_KEY_REQUIRED), maxTagW, font, fs)
                                    : std::string();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float badge = 22.0f * scale_;
        const ImVec2 b0(p.x, p.y + (std::max(ImGui::GetTextLineHeight(), fs) - badge) * 0.5f);
        const ImVec2 b1(b0.x + badge, b0.y + badge);
        dl->AddRectFilled(b0, b1, ImGui::GetColorU32(kAccentBg), 6.0f * scale_);
        dl->AddRect(b0, b1, ImGui::GetColorU32(kAccentDim), 6.0f * scale_, 0, 1.0f);
        icons::DrawCentered(dl, icons::kScan, ImVec2((b0.x + b1.x) * 0.5f, (b0.y + b1.y) * 0.5f), 14.0f * scale_,
                            ImGui::GetColorU32(kAccent));
        dl->AddText(font, fs, ImVec2(b1.x + 9.0f * scale_, p.y), ImGui::GetColorU32(kTextBright), title.c_str());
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
        "##key", "XXXX-XXXX-XXXX-XXXX-XXXX", keyInput_, sizeof(keyInput_),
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
