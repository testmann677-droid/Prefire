#include "GUI.h"

#include "GuiStyle.h"
#include "I18n.h"
#include "Icons.h"
#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

namespace pm {
namespace {
using namespace gui;

// Licence key field: keep letters, digits and dashes only. Spaces, tabs and
// line breaks (for example from a pasted key file) are dropped at entry, so
// a key pasted over several lines still lands in the field cleanly.
int KeyInputCharFilter(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackCharFilter) {
        const ImWchar ch = data->EventChar;
        if (ch > 127) return 1;
        const char c = static_cast<char>(ch);
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '-') return 0;
        return 1;
    }
    return 0;
}

// Shows the typed key in a clear readable form: 24 groups of 5 characters,
// six groups per line. This is the same text that Activate() checks.
std::string WrapKeyForDisplay(const std::string& canonical) {
    std::string out;
    int group = 0;
    for (size_t i = 0; i < canonical.size();) {
        size_t end = canonical.find('-', i);
        if (end == std::string::npos) end = canonical.size();
        if (group > 0) {
            if (group % 6 == 0) out.push_back('\n');
            else out.push_back('-');
        }
        out += canonical.substr(i, end - i);
        ++group;
        i = end < canonical.size() ? end + 1 : canonical.size();
    }
    return out;
}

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

// (The setup card is drawn in SetupPanel.cpp.)

// Guided wall capture (Configure in the Colours section). Same card style as
// the setup. The panel is anchored in the top-right corner by the main app.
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
        dl->AddText(font, fs * 1.04f,
                    ImVec2(b1.x + 9.0f * scale_, p.y + headerH * 0.5f - icons::TextMidOffset(fs * 1.04f)),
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
            HoverTick(ImGui::GetID("##cardbtn"), hovered && !b.disabled);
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

namespace {
// HUD refresh-rate readout mapping requested by the owner.
int HudDisplayHz(float hz) {
    if (hz <= 0.0f) return 0;
    const int v = static_cast<int>(std::lround(hz));
    if (v <= 60) return 83;
    if (v < 165) return 167;
    if (v < 260) return 333;
    return 500;
}
} // namespace

void GUI::DrawHud(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    const EngineStatus status = in.status ? *in.status : EngineStatus{};
    const bool armed = in.enabled;
    const bool locked = cfg.hudLocked;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float pad = 12.0f * scale_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::BeginChild("##hudcard", ImVec2(avail.x, avail.y), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 cardPos = ImGui::GetWindowPos();
    const ImVec2 cardSize = ImGui::GetWindowSize();
    // Quiet flat graphite card with one hairline border, no inner outline.
    dl->AddRectFilled(cardPos, ImVec2(cardPos.x + cardSize.x, cardPos.y + cardSize.y),
                      ImGui::GetColorU32(ImVec4(0.050f, 0.050f, 0.050f, 1.0f)), 12.0f * scale_);

    // Whole HUD body is one drag area when unlocked. Submitted first, so the
    // buttons drawn below still take their own clicks.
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
    const float hudIcon = 16.0f * scale_;

    // Header: larger app title on the left, lock control on the right. The
    // lock icon changes with the state (locked / unlocked) and the keybind
    // sits next to it in quiet grey.
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float headerH = 26.0f * scale_;
    {
        const float titleFs = baseFs * 1.42f;
        const std::string title = ElideText(T(S_APP_TITLE), availW * 0.45f, font, titleFs);
        dl->AddText(font, titleFs, ImVec2(std::floor(p0.x + 2.0f * scale_), std::floor(p0.y + (headerH - titleFs) * 0.5f)),
                    ImGui::GetColorU32(kTextBright), title.c_str());

        const float closeSize = 24.0f * scale_;
        const float lockH = 24.0f * scale_;
        const std::string lockKeyName = KeyName(cfg.hkHudLock);
        const char* lockKey = lockKeyName.c_str();
        const float lockFs = baseFs * 0.84f;
        const float lockTextW = TextWidthAt(lockKey, font, lockFs);
        const float lockW = 6.0f * scale_ + lockTextW + 4.0f * scale_ + hudIcon + 8.0f * scale_;
        const float lockX = p0.x + availW - closeSize - 4.0f * scale_ - lockW;
        const float lockY = p0.y + (headerH - lockH) * 0.5f;
        ImGui::SetCursorScreenPos(ImVec2(lockX, lockY));
        ImGui::PushID("##hudlock");
        const ImGuiID lid = ImGui::GetID("##lk");
        ImGui::InvisibleButton("##lk", ImVec2(lockW, lockH));
        const bool lockHover = ImGui::IsItemHovered();
        const bool lockClick = ImGui::IsItemClicked();
        ImGui::PopID();
        if (lockHover) {
            buttonHovered = true;
            ImGui::SetTooltip("%s", T(locked ? S_HUD_UNLOCK : S_HUD_LOCK));
        }
        HoverTick(lid, lockHover);
        const float lh = HoverT(lid, lockHover, dt);
        if (lh > 0.01f) {
            dl->AddRectFilled(ImVec2(lockX, lockY), ImVec2(lockX + lockW, lockY + lockH),
                              ImGui::GetColorU32(ImVec4(kSurfaceHover.x, kSurfaceHover.y, kSurfaceHover.z, lh)), 6.0f * scale_);
        }
        const ImVec4 lockTone = BlendCol(kMuted, kTextBright, lh);
        // Hotkey text on the left, the lock icon on the right.
        dl->AddText(font, lockFs, ImVec2(std::floor(lockX + 6.0f * scale_),
                                         std::floor(lockY + lockH * 0.5f - icons::TextMidOffset(lockFs))),
                    ImGui::GetColorU32(lockTone), lockKey);
        icons::DrawLeft(dl, locked ? icons::kLock : icons::kUnlock, lockX + 6.0f * scale_ + lockTextW + 4.0f * scale_,
                        lockY + lockH * 0.5f, hudIcon, ImGui::GetColorU32(lockTone));
        if (lockClick && !locked) out.toggleHudLock = true;

        {
            // The X is always visible; when the HUD is locked the window is
            // click-through, so the X stays dimmed and cannot be clicked.
            const float closeX = p0.x + availW - closeSize;
            const float closeY = p0.y + (headerH - closeSize) * 0.5f;
            ImGui::SetCursorScreenPos(ImVec2(closeX, closeY));
            ImGui::PushID("##hudclose");
            const ImGuiID cid = ImGui::GetID("##x");
            ImGui::InvisibleButton("##x", ImVec2(closeSize, closeSize));
            const bool closeHover = ImGui::IsItemHovered() && !locked;
            const bool closeClicked = ImGui::IsItemClicked() && !locked;
            ImGui::PopID();
            HoverTick(cid, closeHover);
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
            }
            const float dim = locked ? 0.55f : 1.0f;
            const ImVec4 xcol = BlendCol(kMuted, kTextBright, ch);
            icons::DrawCentered(dl, icons::kX, ImVec2(closeX + closeSize * 0.5f, closeY + closeSize * 0.5f),
                                16.0f * scale_, ImGui::GetColorU32(ImVec4(xcol.x, xcol.y, xcol.z, dim)));
            if (closeClicked) out.requestExit = true;
        }
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + headerH + 6.0f * scale_));
    }

    // Status row: Armed / Idle in large text on the left, live scan rate on
    // the right. No icon, no ring: the number updates about five times a
    // second (for example 498, 500, 501).
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float statusFs = baseFs * 1.04f;
        const float rowH = std::max(22.0f * scale_, statusFs);
        const ImVec2 dc(p.x + 7.0f * scale_, p.y + rowH * 0.5f);
        const float dotR = 5.0f * scale_;
        dl->AddCircleFilled(dc, dotR, ImGui::GetColorU32(armed ? kAccent : kSurfaceHover));
        if (!armed) dl->AddCircle(dc, dotR, ImGui::GetColorU32(kBorderHi), 20, 1.0f * scale_);
        const std::string statusText = T(armed ? S_ST_ARMED : S_ST_IDLE);
        const float statusX = p.x + 18.0f * scale_;
        dl->AddText(font, statusFs, ImVec2(std::floor(statusX), std::floor(p.y + (rowH - statusFs) * 0.5f)),
                    ImGui::GetColorU32(armed ? kTextBright : kMuted), statusText.c_str());
        char rate[24]{};
        std::snprintf(rate, sizeof(rate), "%d Hz", HudDisplayHz(armed ? status.scanHz : 0.0f));
        const float metaFs = baseFs * 1.04f;
        const float statusW = TextWidthAt(statusText, font, statusFs);
        const std::string meta = ElideText(rate, std::max(0.0f, availW - 18.0f * scale_ - statusW - 12.0f * scale_), font, metaFs);
        if (!meta.empty()) {
            const float metaW = TextWidthAt(meta, font, metaFs);
            dl->AddText(font, metaFs, ImVec2(std::floor(p.x + availW - metaW), std::floor(p.y + (rowH - metaFs) * 0.5f)),
                        ImGui::GetColorU32(armed ? kText : kDim), meta.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH + 4.0f * scale_));
    }

    // Keybind hints: one quiet grey line, Arm key on the left and the lock
    // key right-aligned with its icon.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float hintFs = baseFs * 0.85f;
        const float rowH = std::max(16.0f * scale_, hintFs);
        const float cy = p.y + rowH * 0.5f;
        const std::string armKey = KeyName(cfg.hkArm);
        const float armKeyW = TextWidthAt(armKey, font, hintFs);
        icons::DrawLeft(dl, armed ? icons::kStop : icons::kPlay, p.x + 2.0f * scale_, cy, hudIcon,
                        ImGui::GetColorU32(kDim));
        dl->AddText(font, hintFs, ImVec2(std::floor(p.x + 2.0f * scale_ + hudIcon + 4.0f * scale_),
                                         std::floor(cy - icons::TextMidOffset(hintFs))),
                    ImGui::GetColorU32(kDim), armKey.c_str());
        (void)armKeyW;
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH + 7.0f * scale_));
    }

    // Hairline divider above the button row.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(p.x, std::floor(p.y)), ImVec2(p.x + availW, std::floor(p.y)), ImGui::GetColorU32(kBorder),
                    1.0f);
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 8.0f * scale_));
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
        if (AnimButton("##hudmenu", T(S_MENU_BUTTON), icons::kSettings, nullptr, ImVec2(half, btnH), 0, dt, false,
                       nullptr, &hovMenu)) {
            out.toggleHud = true;
        }
        if (hovMenu) buttonHovered = true;
    }

    // Cursor change while hovering any non-button part of the unlocked HUD.
    if (!locked && dragHovered && !buttonHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    DrawResizeGrip(cfg, in, true);

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

void GUI::Draw(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    EnsureBindProfiles(cfg);
    SetLanguage(cfg.language);
    const int volume = cfg.uiVolume < 0 ? -100 : (cfg.uiVolume > 100 ? 100 : cfg.uiVolume);
    g_uiSoundVolume.store(volume);
    ImGuiIO& io = ImGui::GetIO();
    // Clean state morph: gate -> Setup, Setup -> menu, menu -> Setup. The new
    // state starts under a dark cover and fades in, which also hides the first
    // frame after the window resize.
    const int uiState = in.analyzerActive ? 4 : (in.setupActive ? 1 : (in.hudMode ? 3 : 2));
    if (uiState != lastUiState_) {
        lastUiState_ = uiState;
        uiFade_ = 1.0f;
        uiFadeStart_ = ImGui::GetTime();
    }
    // Every check mark stays on the black/grey theme, never blue: override all
    // widget colours that ImGui could otherwise draw in its default blue.
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.95f, 0.95f, 0.95f, 1.0f));
    // Checked checkbox background (new ImGui colour, default is blue-grey).
    ImGui::PushStyleColor(ImGuiCol_CheckboxSelectedBg, ImVec4(0.185f, 0.185f, 0.185f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.180f, 0.180f, 0.180f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.090f, 0.090f, 0.090f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.140f, 0.140f, 0.140f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.190f, 0.190f, 0.190f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.070f, 0.070f, 0.070f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.115f, 0.115f, 0.115f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.095f, 0.095f, 0.095f, 1.0f));
    // Smooth reveal: the content slides up a few pixels while the dark cover
    // eases out, for gate -> Setup, Setup -> menu and menu -> Setup. Time based
    // (ease-out over 280 ms), so it never looks choppy.
    const float fadeT = std::clamp(uiFade_, 0.0f, 1.0f);
    const float slide = fadeT * fadeT * 12.0f * scale_;
    // HUD and hidden mode keep the old minimal spacing and fade (only 60 ms).
    const float fadeSeconds = in.hudMode ? 0.06f : 0.30f;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    const bool hud = in.hudMode && !in.setupActive;
    const float pad = hud ? 8.0f * scale_ : 16.0f * scale_;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, (hud ? pad : 12.0f * scale_) + (hud ? 0.0f : slide)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    // The setup window is resized to the card by the main loop. If a very
    // short screen clamps that height, allow the outer window to scroll so the
    // footer buttons are still reachable instead of being clipped.
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    if (!in.setupActive && !in.analyzerActive)
        flags |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin("##overlay", nullptr, flags);
    if (in.analyzerActive) {
        setupWasActive_ = false;
        DrawAnalyzer(cfg, in, out);
    } else if (in.setupActive) {
        setupWasActive_ = true;
        DrawSetup(cfg, in, out);
    } else {
        setupWasActive_ = false;
        if (in.hudMode) {
            DrawHud(cfg, in, out);
        } else {
            DrawMenu(cfg, in, out);
        }
        if (!in.hudMode) DrawResizeGrip(cfg, in, false);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(9);
    if (uiFade_ > 0.0f) {
        const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
        // Clean state morph in both directions (menu -> Setup and Setup ->
        // menu): a full cover in the window background colour hides the
        // resize and the layout change for the first part of the move, then
        // clears smoothly. This removes the chopped Setup -> menu change.
        const float elapsed = std::clamp(static_cast<float>(ImGui::GetTime() - uiFadeStart_), 0.0f, fadeSeconds);
        const float hold = in.hudMode ? 0.0f : 0.10f;
        float a = 1.0f;
        if (elapsed > hold) {
            const float k = std::clamp((elapsed - hold) / std::max(0.01f, fadeSeconds - hold), 0.0f, 1.0f);
            const float rest = 1.0f - k;
            a = rest * rest * (3.0f - 2.0f * rest);
        }
        if (a > 0.001f) {
            ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize,
                                                          ImGui::GetColorU32(ImVec4(0.055f, 0.055f, 0.055f, a)));
        }
        uiFade_ = std::max(0.0f, uiFade_ - dt / fadeSeconds);
    }
    GuiSetPrevMouse(io.MousePos);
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
        dl->AddText(font, fs * 1.15f, ImVec2(p.x + 2.0f * scale_, p.y - 2.0f * scale_), ImGui::GetColorU32(kTextBright), title.c_str());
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
    // The key box is four lines high, so the whole 143-character key stays
    // visible while it is typed or pasted (it is never clipped to one line).
    const float lineH = ImGui::GetTextLineHeight();
    const float keyBoxH = lineH * 4.0f + 14.0f * scale_;
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.075f, 0.075f, 0.075f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.095f, 0.095f, 0.095f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.105f, 0.105f, 0.105f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, kBorderHi);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * scale_, 7.0f * scale_));
    const bool entered = ImGui::InputTextMultiline(
        "##key", keyInput_, sizeof(keyInput_), ImVec2(-FLT_MIN, keyBoxH),
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsUppercase |
            ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CallbackCharFilter,
        KeyInputCharFilter, nullptr);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(4);
    const bool boxActive = ImGui::IsItemActive();
    const bool enterPressed = boxActive && ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    const bool submitted = entered || enterPressed;
    ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));

    const float gateDt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    const bool clicked = AnimButton("gate_unlock", T(S_GATE_UNLOCK), nullptr, nullptr,
                                   ImVec2(ImGui::GetContentRegionAvail().x, 34.0f * scale_), 1, gateDt);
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
    if (AnimButton("gate_exit", exitText, nullptr, nullptr, ImVec2(exitW, exitH), 0, gateDt)) out.requestExit = true;

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    ImGui::End();
    ImGui::PopStyleVar(2);
    GuiSetPrevMouse(ImGui::GetIO().MousePos);
}

} // namespace pm
