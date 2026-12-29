#include "GUI.h"

#include "GuiStyle.h"
#include "I18n.h"
#include "Icons.h"
#include "ViGEmOut.h"
#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>

namespace pm {
namespace {
using namespace gui;

// Colour with a fade factor. ImGui has no (ImVec4, alpha) overload.
ImU32 ColA(const ImVec4& colour, float alpha) {
    return ImGui::GetColorU32(ImVec4(colour.x, colour.y, colour.z, colour.w * alpha));
}

ImVec4 MixCol(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

// UTF-8 safe text width for a specific font size.
float TxtWidth(const std::string& text, ImFont* font, float fontSize) {
    if (text.empty()) return 0.0f;
    if (font == nullptr) font = ImGui::GetFont();
    if (fontSize <= 0.0f) fontSize = ImGui::GetFontSize();
    return font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str()).x;
}

// Shortens text with "..." so it fits in maxWidth pixels. Keeps UTF-8 code
// points intact, so translated labels never clip.
std::string CutText(const std::string& text, float maxWidth, ImFont* font = nullptr, float fontSize = 0.0f) {
    if (text.empty() || maxWidth <= 0.5f) return std::string();
    if (font == nullptr) font = ImGui::GetFont();
    if (fontSize <= 0.0f) fontSize = ImGui::GetFontSize();
    if (TxtWidth(text, font, fontSize) <= maxWidth) return text;
    const std::string dots = "...";
    const float dotsW = TxtWidth(dots, font, fontSize);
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
        if (TxtWidth(candidate, font, fontSize) <= maxWidth) {
            best = i + len;
            i += len;
        } else {
            break;
        }
    }
    if (best == 0) return std::string();
    return text.substr(0, best) + dots;
}

// Wraps text to maxWidth and draws every line centred on cx. Returns the Y
// coordinate below the last line.
float DrawCenteredWrapped(ImDrawList* dl, ImFont* font, const std::string& text, float cx, float y, float size,
                          ImU32 col, float maxWidth, float lineGap = 0.0f) {
    if (text.empty()) return y;
    const float lineH = size * 1.38f + lineGap;
    float curY = y;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t nl = text.find('\n', pos);
        const std::string para = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        size_t p = 0;
        while (p <= para.size()) {
            std::string line;
            while (p < para.size()) {
                const size_t sp = para.find(' ', p);
                const std::string word = para.substr(p, sp == std::string::npos ? std::string::npos : sp - p);
                const size_t next = (sp == std::string::npos) ? para.size() : sp + 1;
                if (word.empty()) {
                    p = next;
                    continue;
                }
                const std::string candidate = line.empty() ? word : line + " " + word;
                if (!line.empty() && TxtWidth(candidate, font, size) > maxWidth) break;
                line = candidate;
                p = next;
            }
            if (!line.empty()) {
                const float lw = TxtWidth(line, font, size);
                dl->AddText(font, size, ImVec2(std::floor(cx - lw * 0.5f), std::floor(curY)), col, line.c_str());
            }
            curY += lineH;
            if (p >= para.size()) break;
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return curY;
}

// Shows a key in its readable 6-groups-per-line layout for the sign-out page.
std::string WrapKeyLines(const std::string& canonical) {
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

const ImVec4 kGreen(0.46f, 0.84f, 0.55f, 1.0f);
const ImVec4 kAmber(0.98f, 0.74f, 0.40f, 1.0f);
const ImVec4 kInk(0.045f, 0.075f, 0.055f, 1.0f);
} // namespace

// Setup card. Every step is its own message:
//  congratulations, language, device and keys, build two walls (picture 1),
//  put the red box on the full wall (picture 2), scan, damaged wall
//  (picture 3), scan, all set. Every step has Back and Next (Finish on the
//  last step) at the bottom; Enter and Backspace do the same. Only the X at
//  the top right closes setup (v1.8.11: Esc does not close it).
void GUI::DrawSetup(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    PollRecorder(cfg, in);
    images_.Ensure();
    // v1.8.5: all Setup text is 10 percent bigger. The font push covers every
    // Setup widget (cards, keybind rows, wrapped body text).
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.10f);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float pad = 22.0f * scale_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 16.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::BeginChild("##setupcard", avail, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 winPos = ImGui::GetWindowPos();
    const ImVec2 winSize = ImGui::GetWindowSize();
    const float w = winSize.x;
    const float h = winSize.y;
    const float rounding = 16.0f * scale_;

    // Card: soft graphite panel with a hairline border and a faint accent
    // ring decoration in the top-right corner (stays clear of the corners).
    const ImVec4 cardFill(0.045f, 0.045f, 0.045f, 1.0f);
    dl->AddRectFilled(winPos, ImVec2(winPos.x + w, winPos.y + h), ColA(cardFill, 1.0f), rounding);
    // v1.7.26: no grey outline around the Setup card.
    const ImVec2 deco(winPos.x + w - 58.0f * scale_, winPos.y + 196.0f * scale_);
    dl->AddCircle(deco, 40.0f * scale_, ColA(kAccent, 0.05f), 48, 1.5f * scale_);
    dl->AddCircle(deco, 62.0f * scale_, ColA(kAccent, 0.03f), 64, 1.5f * scale_);

    // The whole Setup card is draggable like a normal window. The drag area
    // is submitted first, so the Skip link and the option cards win the mouse
    // over their own rects.
    const ImVec2 innerStart = ImGui::GetCursorScreenPos();
    const float innerX = innerStart.x;
    const float topY = innerStart.y;
    const float innerW = std::max(1.0f, w - pad * 2.0f);
    ImGui::SetCursorScreenPos(winPos);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##setupdrag", winSize);
    const bool dragHovered = ImGui::IsItemHovered();
    DragWindow(in, ImGui::IsItemActivated(), &cfg.setupX, &cfg.setupY);
    ImGui::SetCursorScreenPos(innerStart);

    ImFont* const font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    const float baseFs = ImGui::GetStyle().FontSizeBase * 1.10f;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    bool buttonHovered = false;
    const int step = std::clamp(in.setupStep, 0, kSetupSteps - 1);
    // Rescan (F1 / Wall detection tab) is its own flow with four pages.
    const bool rescan = in.setupRescan;
    const int rescanPage = step == kSetupFullPos ? 0 : (step == kSetupFullScan ? 1 : (step == kSetupHalfPos ? 2 : 3));
    const double now = ImGui::GetTime();
    // Opening Setup again (after the key gate or from the menu) starts the
    // page fade and slide from zero, so the change of window reads as one
    // clean reveal instead of a hard cut.
    static int s_lastSetupFrame = -1000;
    if (ImGui::GetFrameCount() - s_lastSetupFrame > 3) {
        setupShownStep_ = -1;
        setupShownStatus_ = -1;
        setupBar_ = 0.0f;
        setupStatusT_ = 0.0f;
        setupSpin_ = 0.0f;
    }
    s_lastSetupFrame = ImGui::GetFrameCount();
    if (step != setupShownStep_) {
        setupShownStep_ = step;
        setupStepStart_ = now;
        setupBar_ = 0.0f;
        setupShownStatus_ = in.setupStatus;
        setupStatusT_ = 0.0f;
        signOutOpen_ = false;
        signOutCopied_ = false;
    }
    // Smooth state change on the scan pages (waiting -> analyzing -> done):
    // each state eases in with a small grow and fade. The spinner angle moves
    // with the frame delta, so it stays smooth at every frame rate.
    if (in.setupStatus != setupShownStatus_) {
        setupShownStatus_ = in.setupStatus;
        setupStatusT_ = 0.0f;
    }
    setupStatusT_ = AnimApproach(setupStatusT_, 1.0f, dt, 0.16f);
    if (in.setupStatus == 1) {
        setupSpin_ += dt * 5.2f;
        if (setupSpin_ > 6.2831853f) setupSpin_ -= 6.2831853f;
    }
    const float appearRaw =
        static_cast<float>(std::clamp((now - setupStepStart_) / 0.34, 0.0, 1.0));
    // Ease-out cubic for a soft slide-up of the page content.
    const float ease = 1.0f - (1.0f - appearRaw) * (1.0f - appearRaw) * (1.0f - appearRaw);
    const float alpha = appearRaw;

    // Header: plain Setup title on the left, one X close button on the right.
    const float headerH = 30.0f * scale_;
    {
        const float titleFs = fs * 1.26f;
        const std::string title = CutText(T(rescan ? S_SEC_COLOURS : S_REPLAY_SETUP), innerW * 0.5f, font, titleFs);
        dl->AddText(font, titleFs, ImVec2(std::floor(innerX + 2.0f * scale_), std::floor(topY + (headerH - titleFs) * 0.5f)),
                    ColA(kTextBright, 1.0f), title.c_str());

        // v1.8.11: the X has no box (no fill, no border, no hover box): it is a
        // bare icon. It is the only way to close Setup; Esc no longer does.
        const float skipH = 26.0f * scale_;
        const float skipW = skipH;
        const ImVec2 closePos(innerX + innerW - skipW, topY + (headerH - skipH) * 0.5f);
        ImGui::SetCursorScreenPos(closePos);
        ImGui::PushID("##setup_skip");
        const ImGuiID closeId = ImGui::GetID("##setup_skip_btn");
        ImGui::InvisibleButton("##setup_skip_btn", ImVec2(skipW, skipH));
        const bool skipHovered = ImGui::IsItemHovered();
        const bool skipClicked = ImGui::IsItemClicked();
        ImGui::PopID();
        HoverTick(closeId, skipHovered);
        const float closeHover = HoverT(closeId, skipHovered, dt);
        const ImVec4 closeCol = MixCol(kMuted, kTextBright, closeHover);
        icons::DrawCentered(dl, icons::kX, ImVec2(closePos.x + skipW * 0.5f, closePos.y + skipH * 0.5f),
                            16.0f * scale_, ColA(closeCol, alpha));
        if (skipClicked) {
            PlayUiSound(0);
            out.setupSkip = true;
            out.setupClick = true;
        }
        if (skipHovered) buttonHovered = true;
        ImGui::SetCursorScreenPos(innerStart);
    }

    // Step line, then one slim progress bar that fills smoothly from the left.
    const float stepFs = fs * 0.86f;
    const float stepY = topY + headerH + 10.0f * scale_;
    {
        const std::string stepText =
            FmtInt2(S_STEP_OF, rescan ? rescanPage + 1 : step + 1, rescan ? 4 : kSetupSteps);
        dl->AddText(font, stepFs, ImVec2(std::floor(innerX), std::floor(stepY)), ColA(kMuted, 1.0f), stepText.c_str());
    }
    const float barY = stepY + stepFs + 6.0f * scale_;
    const float barH = 6.0f * scale_;
    {
        dl->AddRectFilled(ImVec2(innerX, barY), ImVec2(innerX + innerW, barY + barH),
                          ImGui::GetColorU32(ImVec4(0.160f, 0.160f, 0.160f, 1.0f)), barH * 0.5f);
        const float target = rescan ? static_cast<float>(rescanPage + 1) / 4.0f
                                    : static_cast<float>(step == kSetupDone ? kSetupSteps : step + 1) /
                                          static_cast<float>(kSetupSteps);
        setupBar_ = AnimApproach(setupBar_, target, dt, 0.28f);
        const float fillW = innerW * std::clamp(setupBar_, 0.0f, 1.0f);
        if (fillW > 1.0f) {
            const float rr = std::min(barH * 0.5f, fillW * 0.5f);
            dl->AddRectFilled(ImVec2(innerX, barY), ImVec2(innerX + fillW, barY + barH),
                              ImGui::GetColorU32(kAccent), rr);
            dl->AddCircleFilled(ImVec2(innerX + std::min(innerW - barH * 0.5f, fillW), barY + barH * 0.5f),
                                barH * 0.55f, ColA(kTextBright, 0.80f), 16);
        }
    }

    // Footer: Back on the left, Next (Finish on the last step) on the right.
    // Both buttons are the same length. Each button is only one small arrow
    // icon in the middle, with no text. Backspace and Enter do the same.
    // There is no Redo button and no R key any more.
    const float navIconSize = 26.0f * scale_;
    const float navBtnGap = 12.0f * scale_;
    const float navBtnW = std::max(1.0f, (innerW - navBtnGap) * 0.5f);
    const float btnH = 54.0f * scale_;
    const float footerY = winPos.y + h - pad - btnH;
    const float contentTop = barY + barH + 16.0f * scale_;
    const float contentBottom = footerY - 12.0f * scale_;
    const float contentH = std::max(40.0f * scale_, contentBottom - contentTop);
    const float slide = (1.0f - ease) * 12.0f * scale_;
    const float cx = innerX + innerW * 0.5f;
    {
        // Back / Next: two equally long rounded boxes. Each one holds one
        // small arrow icon, centred in the box. No text.
        auto drawNavBtn = [&](const char* id, const char* icon, bool rightSide, bool primary,
                              bool enabled) -> bool {
            const ImVec2 pos(rightSide ? innerX + innerW - navBtnW : innerX, footerY);
            const ImVec2 size(navBtnW, btnH);
            ImGui::PushID(id);
            const ImGuiID hid = ImGui::GetID("##nb");
            ImGui::SetCursorScreenPos(pos);
            ImGui::InvisibleButton("##nb", size);
            const bool hovered = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            const bool clicked = ImGui::IsItemClicked();
            ImGui::PopID();
            if (hovered) buttonHovered = true;
            HoverTick(hid, hovered && enabled);
            // No click sound here: the app tick plays one full step sound
            // (next or back), so the sound is never cut short by a second one.
            const float hov = HoverT(hid, hovered && enabled, dt, 0.055f);
            const float a = enabled ? 1.0f : 0.45f;
            ImVec4 fill = primary ? MixCol(kAccentBg, kAccentBgHi, hov) : MixCol(kSurfaceHi, kSurfaceHover, hov);
            ImVec4 border = primary ? MixCol(kAccentDim, kAccent, hov) : MixCol(kBorder, kBorderHi, hov);
            if (held && enabled) fill = ImVec4(fill.x * 0.92f, fill.y * 0.92f, fill.z * 0.92f, fill.w);
            const float rounding = 10.0f * scale_;
            dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), ColA(fill, alpha * a), rounding);
            dl->AddRect(pos, ImVec2(pos.x + size.x, pos.y + size.y), ColA(border, alpha * a), rounding, 0, 1.0f);
            const ImVec4 iconCol = primary ? MixCol(kAccent, kTextBright, hov) : MixCol(kMuted, kText, hov);
            // The arrow ink is centred on the box middle line (both axes).
            icons::DrawCentered(dl, icon, ImVec2(pos.x + size.x * 0.5f, pos.y + size.y * 0.5f), navIconSize,
                                ColA(iconCol, alpha * a));
            return clicked && enabled;
        };
        if (drawNavBtn("##setup_back", icons::kArrowLeft, false, false, step != kSetupIntro)) {
            out.setupBack = true;
        }
        if (drawNavBtn("##setup_next", icons::kArrowRight, true, true, true)) {
            out.setupNext = true;
        }
        ImGui::SetCursorScreenPos(innerStart);
    }

    const float titleFs = baseFs * 1.42f;
    auto drawPageTitle = [&](Str titleId, Str bodyId, bool hasBody) -> float {
        const ImVec2 p(innerX, contentTop + slide);
        const std::string title = CutText(T(titleId), innerW, font, titleFs);
        dl->AddText(font, titleFs, ImVec2(std::floor(p.x), std::floor(p.y)), ColA(kTextBright, alpha), title.c_str());
        float y = p.y + titleFs + 5.0f * scale_;
        if (hasBody) {
            ImGui::SetCursorScreenPos(ImVec2(innerX, y));
            ImGui::PushTextWrapPos(innerX + innerW);
            ImGui::PushStyleColor(ImGuiCol_Text, ColA(kMuted, 1.0f));
            ImGui::TextUnformatted(T(bodyId));
            ImGui::PopStyleColor();
            ImGui::PopTextWrapPos();
            y = ImGui::GetItemRectMax().y + ImGui::GetStyle().ItemSpacing.y;
        }
        return y;
    };

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);

    if (step == kSetupIntro) {
        const std::string fullKey = (in.licenseKey != nullptr) ? in.licenseKey : "";
        if (signOutOpen_ && !fullKey.empty()) {
            // Sign-out page: show the full key, warn that it is gone when it is
            // not saved, then copy it or sign out to the key entry page.
            float y = contentTop + slide + 4.0f * scale_;
            const std::string sTitle = CutText(T(S_SIGN_OUT_TITLE), innerW, font, titleFs);
            const float stw = TxtWidth(sTitle, font, titleFs);
            dl->AddText(font, titleFs, ImVec2(std::floor(cx - stw * 0.5f), std::floor(y)), ColA(kTextBright, alpha),
                        sTitle.c_str());
            y += titleFs + 8.0f * scale_;
            y = DrawCenteredWrapped(dl, font, T(S_SIGN_OUT_WARN), cx, y, fs * 0.95f, ColA(kAmber, alpha),
                                    innerW * 0.92f);
            y += 8.0f * scale_;
            const std::string wrapped = WrapKeyLines(fullKey);
            const float keyFs = baseFs * 0.90f;
            const float keyLineH = keyFs * 1.42f;
            int lines = 1;
            for (char c : wrapped) if (c == '\n') ++lines;
            const float boxPad = 11.0f * scale_;
            const float boxH = keyLineH * static_cast<float>(lines) + boxPad * 2.0f;
            const ImVec2 k0(innerX, y);
            const ImVec2 k1(innerX + innerW, y + boxH);
            dl->AddRectFilled(k0, k1, ColA(ImVec4(0.075f, 0.075f, 0.075f, 1.0f), alpha), 10.0f * scale_);
            dl->AddRect(k0, k1, ColA(kBorder, alpha), 10.0f * scale_, 0, 1.0f);
            float ky = y + boxPad;
            size_t pos = 0;
            while (pos <= wrapped.size()) {
                const size_t nl = wrapped.find('\n', pos);
                const std::string line = wrapped.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
                if (!line.empty()) {
                    const float lw = TxtWidth(line, font, keyFs);
                    dl->AddText(font, keyFs, ImVec2(std::floor(cx - lw * 0.5f), std::floor(ky)),
                                ColA(kTextBright, alpha), line.c_str());
                }
                ky += keyLineH;
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
            y = k1.y + 12.0f * scale_;
            const float gap = 10.0f * scale_;
            const float sBtnW = std::max(1.0f, (innerW - gap) * 0.5f);
            const float sBtnH = 34.0f * scale_;
            ImGui::SetCursorScreenPos(ImVec2(innerX, y));
            bool hov = false;
            if (AnimButton("##copykey", T(S_COPY_KEY), icons::kKey, nullptr, ImVec2(sBtnW, sBtnH), 1, dt, false,
                           nullptr, &hov)) {
                ImGui::SetClipboardText(fullKey.c_str());
                signOutCopied_ = true;
                PlayUiSound(3);
            }
            if (hov) buttonHovered = true;
            ImGui::SetCursorScreenPos(ImVec2(innerX + sBtnW + gap, y));
            hov = false;
            if (AnimButton("##signout", T(S_SIGN_OUT), nullptr, nullptr, ImVec2(sBtnW, sBtnH), 0, dt, false, nullptr,
                           &hov)) {
                signOutOpen_ = false;
                signOutCopied_ = false;
                out.requestSignOut = true;
            }
            if (hov) buttonHovered = true;
            if (signOutCopied_) {
                const std::string copied = T(S_KEY_COPIED);
                const float cw = TxtWidth(copied, font, fs * 0.92f);
                dl->AddText(font, fs * 0.92f, ImVec2(std::floor(cx - cw * 0.5f), std::floor(y + sBtnH + 6.0f * scale_)),
                            ColA(kGreen, alpha), copied.c_str());
            }
            ImGui::SetCursorScreenPos(innerStart);
        } else {
        // Centred hero: accent circle with a party icon, title, body, key chip.
        const float baseCy = contentTop + slide + contentH * 0.36f;
        const float r = 38.0f * scale_;
        dl->AddCircleFilled(ImVec2(cx, baseCy), r, ColA(kAccent, 0.12f * alpha), 48);
        dl->AddCircle(ImVec2(cx, baseCy), r, ColA(kAccent, 0.55f * alpha), 48, 1.6f * scale_);
        icons::DrawCentered(dl, icons::kParty, ImVec2(cx, baseCy), 22.0f * scale_, ColA(kAccent, alpha));

        const float cTitleFs = baseFs * 1.62f;
        const std::string cTitle = CutText(T(S_SETUP_CONGRATS_TITLE), innerW, font, cTitleFs);
        const float tw = TxtWidth(cTitle, font, cTitleFs);
        float y = baseCy + r + 20.0f * scale_;
        dl->AddText(font, cTitleFs, ImVec2(std::floor(cx - tw * 0.5f), std::floor(y)), ColA(kTextBright, alpha),
                    cTitle.c_str());
        y += cTitleFs + 8.0f * scale_;
        y = DrawCenteredWrapped(dl, font, T(S_SETUP_CONGRATS_BODY), cx, y, fs, ColA(kMuted, alpha), innerW * 0.88f);
        y += 6.0f * scale_;

        // Key chip: key icon and the time left (or lifetime access).
        std::string timeText;
        if (in.licenseSeconds < 0.0) {
            timeText = T(S_SETUP_CONGRATS_LIFETIME);
        } else {
            const long long total = static_cast<long long>(std::max(0.0, in.licenseSeconds));
            char buf[128]{};
            std::snprintf(buf, sizeof(buf), T(S_SETUP_CONGRATS_TIME), static_cast<int>(total / 86400),
                          static_cast<int>((total % 86400) / 3600), static_cast<int>((total % 3600) / 60));
            timeText = buf;
        }
        const float chipFs = baseFs * 1.16f;
        const std::string chipShown = CutText(timeText, innerW - 80.0f * scale_, font, chipFs);
        const float chipTextW = TxtWidth(chipShown, font, chipFs);
        // No key icon in the chip: the time text is centred on its own. The
        // "Copy my key and sign out" button below keeps its key icon.
        const float chipW = std::min(innerW, chipTextW + 44.0f * scale_);
        const float chipH = 44.0f * scale_;
        const ImVec2 q0(cx - chipW * 0.5f, y);
        const ImVec2 q1(q0.x + chipW, q0.y + chipH);
        dl->AddRectFilled(q0, q1, ColA(kAccentBg, alpha), chipH * 0.5f);
        dl->AddRect(q0, q1, ColA(kAccentDim, alpha), chipH * 0.5f, 0, 1.0f);
        const float qCy = (q0.y + q1.y) * 0.5f;
        dl->AddText(font, chipFs,
                    ImVec2(std::floor(cx - chipTextW * 0.5f), std::floor(qCy - icons::TextInkMid(chipShown.c_str(), chipFs))),
                    ColA(kTextBright, alpha), chipShown.c_str());
        y = q1.y + 18.0f * scale_;
        const float bodyBottom = DrawCenteredWrapped(dl, font, T(S_SETUP_INTRO_BODY), cx, y, fs * 0.95f,
                                                     ColA(kMuted, alpha), innerW * 0.9f);
        if (!fullKey.empty()) {
            const float sBtnW = std::min(innerW, 250.0f * scale_);
            const float sBtnH = 30.0f * scale_;
            const float btnY = std::min(bodyBottom + 6.0f * scale_, contentBottom - sBtnH);
            ImGui::SetCursorScreenPos(ImVec2(cx - sBtnW * 0.5f, btnY));
            bool hov = false;
            if (AnimButton("##signoutopen", T(S_COPY_SIGN_OUT), icons::kKey, nullptr, ImVec2(sBtnW, sBtnH), 2, dt,
                           false, nullptr, &hov)) {
                signOutOpen_ = true;
                signOutCopied_ = false;
            }
            if (hov) buttonHovered = true;
        }
        ImGui::SetCursorScreenPos(innerStart);
        }
    } else if (step == kSetupLanguage) {
        drawPageTitle(S_SETUP_LANG_TITLE, S_SETUP_LANG_TITLE, false);
        const float gap = 10.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap) * 0.5f);
        const float btnH = 44.0f * scale_;
        float y = contentTop + slide + titleFs + 16.0f * scale_;
        const int langCount = static_cast<int>(Lang::Count);
        for (int i = 0; i < langCount; ++i) {
            const int row = i / 2;
            const int col = i % 2;
            const float bx = innerX + static_cast<float>(col) * (btnW + gap);
            const float by = y + static_cast<float>(row) * (btnH + gap);
            ImGui::SetCursorScreenPos(ImVec2(bx, by));
            const Lang lang = static_cast<Lang>(i);
            const bool selected = cfg.language == lang;
            const std::string full = LanguageName(lang);
            {
                // No circle and no checkmark: the selected language is shown
                // only by the accent outline and its tinted fill.
                const std::string shown = CutText(full, btnW - 30.0f * scale_, font, fs);
                char id[24]{};
                std::snprintf(id, sizeof(id), "##lang%d", i);
                bool hov = false;
                if (AnimButton(id, shown.c_str(), nullptr, nullptr, ImVec2(btnW, btnH),
                               selected ? 3 : 0, dt, false, nullptr, &hov)) {
                    cfg.language = lang;
                    SetLanguage(cfg.language);
                    out.setupClick = true;
                }
                if (hov) buttonHovered = true;
            }
        }
        ImGui::SetCursorScreenPos(innerStart);
    } else if (step == kSetupDisplay) {
        // Monitor and refresh rate: sets the default scan box and the scan
        // interval (below 144 Hz -> 5 ms / 200 Hz, 144 Hz and up -> 2 ms / 500 Hz).
        const float afterDisplay = drawPageTitle(S_SETUP_DISPLAY_TITLE, S_SETUP_DISPLAY_BODY, true);
        const float gap = 10.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap * 2.0f) / 3.0f);
        const float cardH = 72.0f * scale_;
        float y = afterDisplay + 16.0f * scale_;
        const Str resIds[3] = {S_RES_1080, S_RES_1440, S_RES_4K};
        for (int i = 0; i < 3; ++i) {
            const ImVec2 p(innerX + static_cast<float>(i) * (btnW + gap), y);
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(400 + i);
            const ImGuiID hid = ImGui::GetID("##mon");
            ImGui::InvisibleButton("##mon", ImVec2(btnW, cardH));
            const bool hovered = ImGui::IsItemHovered();
            const bool clicked = ImGui::IsItemClicked();
            ImGui::PopID();
            const float hov = HoverT(hid, hovered, dt);
            if (hovered) buttonHovered = true;
            const bool selected = cfg.setupMonitor == i;
            const ImVec2 p2(p.x + btnW, p.y + cardH);
            const ImVec4 fill = selected ? MixCol(kAccentBg, kAccentBgHi, hov) : MixCol(kSurfaceHi, kSurfaceHover, hov);
            const ImVec4 border = selected ? kAccent : MixCol(kBorder, kBorderHi, hov);
            dl->AddRectFilled(p, p2, ColA(fill, alpha), 12.0f * scale_);
            dl->AddRect(p, p2, ColA(border, alpha), 12.0f * scale_, 0, 1.0f);
            icons::DrawCentered(dl, icons::kMonitor, ImVec2(p.x + btnW * 0.5f, p.y + 27.0f * scale_), 16.0f * scale_,
                                ColA(selected ? kTextBright : kMuted, alpha));
            const std::string shown = CutText(T(resIds[i]), btnW - 12.0f * scale_, font, fs);
            const float tw = TxtWidth(shown, font, fs);
            const float labelCy = p.y + cardH - 23.0f * scale_;
            dl->AddText(font, fs,
                        ImVec2(std::floor(p.x + (btnW - tw) * 0.5f),
                               std::floor(labelCy - icons::TextInkMid(shown.c_str(), fs))),
                        ColA(selected ? kTextBright : kText, alpha), shown.c_str());
            if (clicked) {
                PlayUiSound(0);
                // v1.8.11: every press sets the box to the standard size for
                // that monitor, centred on the screen (also the same one).
                cfg.setupMonitor = i;
                cfg.box = DefaultScanBoxForMonitor(i, cfg.analyzerBox);
                ClampConfig(cfg);
                out.setupClick = true;
            }
        }
        y += cardH + gap;
        const float hzW = std::max(1.0f, (innerW - gap) * 0.5f);
        const float hzH = 38.0f * scale_;
        const Str hzIds[4] = {S_HZ_UNDER144, S_HZ_144, S_HZ_240, S_HZ_360};
        for (int i = 0; i < 4; ++i) {
            const int row = i / 2;
            const int col = i % 2;
            char id[24]{};
            std::snprintf(id, sizeof(id), "##hz%d", i);
            ImGui::SetCursorScreenPos(ImVec2(innerX + static_cast<float>(col) * (hzW + gap), y + static_cast<float>(row) * (hzH + gap)));
            const std::string full = T(hzIds[i]);
            const std::string shown = CutText(full, hzW - 40.0f * scale_, font, fs * 0.95f);
            const bool selected = cfg.setupRefresh == i;
            bool hov = false;
            if (AnimButton(id, shown.c_str(), nullptr, nullptr, ImVec2(hzW, hzH),
                           selected ? 3 : 0, dt, false, full.c_str(), &hov)) {
                cfg.setupRefresh = i;
                out.setupClick = true;
            }
            if (hov) buttonHovered = true;
        }
        y += 2.0f * hzH + gap + 8.0f * scale_;
        const int scanMs = ScanMsForRefreshChoice(cfg.setupRefresh);
        const std::string hint = FmtInt2(S_SCAN_HINT, ScanHzForMs(scanMs), ScanHzForMs(scanMs));
        dl->AddText(font, fs * 0.95f, ImVec2(std::floor(innerX + 2.0f * scale_), std::floor(y)),
                    ColA(kMuted, alpha), CutText(hint, innerW - 8.0f * scale_, font, fs * 0.95f).c_str());
        ImGui::SetCursorScreenPos(innerStart);
    } else if (step == kSetupKeybinds) {
        float y = drawPageTitle(S_SETUP_KEYS_TITLE,
                                cfg.setupDevice == 1 ? S_SETUP_KEYS_PAD_BODY : S_SETUP_KEYS_BODY, true);
        // A new user (or an old settings file with empty binds) must never see
        // empty keybind rows: an empty game bind falls back to the default
        // for the active device profile.
        EnsureBindProfiles(cfg);
        {
            const auto defaults = DefaultBindValues(cfg.activeBindProfile);
            if (!IsBindBindable(cfg.shootKey)) cfg.shootKey = defaults[kBindShoot];
            if (!IsBindBindable(cfg.wallKey)) cfg.wallKey = defaults[kBindWall];
            if (!IsBindBindable(cfg.placeKey)) cfg.placeKey = defaults[kBindPlace];
            if (!IsBindBindable(cfg.pumpKey)) cfg.pumpKey = defaults[kBindPump];
        }
        y += 4.0f * scale_;
        // Device cards: keyboard and mouse, or controller.
        const float gap = 10.0f * scale_;
        const float cardW = std::max(1.0f, (innerW - gap) * 0.5f);
        const float cardH = 92.0f * scale_;
        for (int i = 0; i < 2; ++i) {
            const ImVec2 p(innerX + static_cast<float>(i) * (cardW + gap), y);
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(300 + i);
            const ImGuiID hid = ImGui::GetID("##dev");
            ImGui::InvisibleButton("##dev", ImVec2(cardW, cardH));
            const bool hovered = ImGui::IsItemHovered();
            const bool clicked = ImGui::IsItemClicked();
            ImGui::PopID();
            const float hov = HoverT(hid, hovered, dt);
            if (hovered) buttonHovered = true;
            const bool selected = cfg.setupDevice == i;
            const ImVec2 p2(p.x + cardW, p.y + cardH);
            const ImVec4 fill = selected ? MixCol(kAccentBg, kAccentBgHi, hov) : MixCol(kSurfaceHi, kSurfaceHover, hov);
            const ImVec4 border = selected ? kAccent : MixCol(kBorder, kBorderHi, hov);
            dl->AddRectFilled(p, p2, ColA(fill, alpha), 12.0f * scale_);
            dl->AddRect(p, p2, ColA(border, alpha), 12.0f * scale_, 0,
                        selected ? 1.6f * scale_ : 1.0f * scale_);
            const ImVec2 ic(p.x + cardW * 0.5f, p.y + 34.0f * scale_);
            icons::DrawCentered(dl, i == 0 ? icons::kKeyboard : icons::kGamepad, ic, 18.0f * scale_,
                                ColA(selected ? kTextBright : MixCol(kMuted, kText, hov), alpha));
            const std::string full = T(i == 0 ? S_DEVICE_KB : S_DEVICE_PAD);
            const float deviceFs = fs * 0.95f;
            const std::string shown = CutText(full, cardW - 16.0f * scale_, font, deviceFs);
            const float tw = TxtWidth(shown, font, deviceFs);
            const float labelCy = p.y + cardH - 24.0f * scale_;
            dl->AddText(font, deviceFs,
                        ImVec2(std::floor(p.x + (cardW - tw) * 0.5f),
                               std::floor(labelCy - icons::TextInkMid(shown.c_str(), deviceFs))),
                        ColA(selected ? kTextBright : kText, alpha), shown.c_str());
            if (clicked) {
                PlayUiSound(0);
                cfg.setupDevice = i;
                SwitchBindProfile(cfg, i == 0 ? 0 : (cfg.padLayout == 1 ? 2 : 1));
                out.setupClick = true;
            }
            if (shown != full && hovered) ImGui::SetTooltip("%s", full.c_str());
        }
        y += cardH + 10.0f * scale_;
        if (cfg.setupDevice == 1) {
            // Pad type: PS5 or Xbox cards.
            const float padH = 40.0f * scale_;
            for (int i = 0; i < 2; ++i) {
                const int profile = i == 0 ? 1 : 2;
                const bool selected = cfg.activeBindProfile == profile;
                const float bx = innerX + static_cast<float>(i) * (cardW + gap);
                ImGui::SetCursorScreenPos(ImVec2(bx, y));
                char id[24]{};
                std::snprintf(id, sizeof(id), "##pad%d", i);
                const std::string full = T(i == 0 ? S_PRESET_PS5 : S_PRESET_XBOX);
                const std::string shown = CutText(full, cardW - 66.0f * scale_, font, fs * 0.95f);
                bool hov = false;
                if (AnimButton(id, shown.c_str(), icons::kGamepad, nullptr,
                               ImVec2(cardW, padH), selected ? 3 : 0, dt, false, full.c_str(), &hov)) {
                    cfg.padLayout = i == 0 ? 0 : 1;
                    SwitchBindProfile(cfg, profile);
                    out.setupClick = true;
                }
                if (hov) buttonHovered = true;
            }
            y += padH + 10.0f * scale_;
            VigemEnsurePlugged();
            const bool driverReady = VigemDriverPresent();
            if (driverReady) {
                const std::string okText = T(S_VIGEM_OK);
                const float okFs = fs * 0.95f;
                const float iconSize = 13.0f * scale_;
                const float iconW = icons::Width(icons::kCircleCheck, iconSize);
                const float textW = TxtWidth(okText, font, okFs);
                const float startX = cx - (iconW + 6.0f * scale_ + textW) * 0.5f;
                const float rowCy = y + icons::TextInkMid(okText.c_str(), okFs);
                icons::DrawCentered(dl, icons::kCircleCheck, ImVec2(startX + iconW * 0.5f, rowCy), iconSize,
                                    ColA(kGreen, alpha));
                dl->AddText(font, okFs, ImVec2(std::floor(startX + iconW + 6.0f * scale_), std::floor(y)),
                            ColA(kGreen, alpha), okText.c_str());
                y += okFs + 8.0f * scale_;
            } else {
                // Centred prompt: accent ring, title, short how-to and the
                // install button, all on the vertical middle line of Setup.
                const float ringR = 14.0f * scale_;
                const ImVec2 ic(cx, y + ringR);
                dl->AddCircleFilled(ic, ringR, ColA(kAmber, 0.12f * alpha), 40);
                dl->AddCircle(ic, ringR, ColA(kAmber, 0.60f * alpha), 40, 1.6f * scale_);
                icons::DrawCentered(dl, icons::kCircleAlert, ic, 12.0f * scale_, ColA(kAmber, alpha));
                y += ringR * 2.0f + 6.0f * scale_;
                const std::string dTitle = T(S_DRIVER_TITLE);
                const float dTitleFs = fs * 1.02f;
                const float tw = TxtWidth(dTitle, font, dTitleFs);
                dl->AddText(font, dTitleFs, ImVec2(std::floor(cx - tw * 0.5f), std::floor(y)),
                            ColA(kTextBright, alpha), dTitle.c_str());
                y += dTitleFs + 2.0f * scale_;
                y = DrawCenteredWrapped(dl, font, T(S_DRIVER_HOWTO), cx, y, fs * 0.90f, ColA(kMuted, alpha),
                                        innerW * 0.88f);
                y += 6.0f * scale_;
                const float bw = std::min(innerW, 190.0f * scale_);
                ImGui::SetCursorScreenPos(ImVec2(cx - bw * 0.5f, y));
                bool hov = false;
                if (AnimButton("##setup_driver", T(S_DRIVER_INSTALL), icons::kDownload, nullptr,
                               ImVec2(bw, 28.0f * scale_), 1, dt, false, nullptr, &hov)) {
                    out.openDriverPage = true;
                }
                if (hov) buttonHovered = true;
                y += 32.0f * scale_;
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(innerX, y));
        DrawKeybindRow(cfg, T(S_SHOOT_KEY), cfg.shootKey, 0, false, in, true, nullptr, icons::kCrosshair);
        DrawKeybindRow(cfg, T(S_WALL_KEY), cfg.wallKey, 1, false, in, true, nullptr, icons::kBrickWall);
        // Pumpgun is the third row now; Place building moved down to the
        // fourth row (the two rows are swapped).
        DrawKeybindRow(cfg, T(S_PUMP_KEY), cfg.pumpKey, 3, false, in, true, nullptr, icons::kZap);
        DrawKeybindRow(cfg, T(S_PLACE_KEY), cfg.placeKey, 2, false, in, true, nullptr, icons::kPointer);
        {
            // Hint at the last spot (below the last keybind row): use a
            // secondary keybind, for example 0. It never moves the rows above.
            const float hintFs2 = fs * 0.86f;
            const ImVec2 afterRows = ImGui::GetCursorScreenPos();
            const float hintY = std::floor(afterRows.y + 1.0f * scale_);
            const std::string hintShown = CutText(T(S_PLACE_KEY_HINT), innerW - 24.0f * scale_, font, hintFs2);
            dl->AddText(font, hintFs2, ImVec2(std::floor(innerX + 24.0f * scale_), hintY), ColA(kMuted, alpha),
                        hintShown.c_str());
            ImGui::SetCursorScreenPos(ImVec2(innerX, hintY + hintFs2 + 5.0f * scale_));
        }
    } else if (step == kSetupBuild || step == kSetupFullPos || step == kSetupHalfPos) {
        Str titleId = S_SETUP_BUILD_TITLE;
        Str bodyId = S_SETUP_BUILD_BODY;
        int picIndex = kPicStep1;
        if (step == kSetupFullPos) {
            titleId = S_SETUP_FULL_TITLE;
            bodyId = S_SETUP_FULL_BODY;
            picIndex = kPicStep2;
        } else if (step == kSetupHalfPos) {
            titleId = S_SETUP_HALF_TITLE;
            bodyId = S_SETUP_HALF_BODY;
            picIndex = kPicStep3;
        }
        const float afterBody = drawPageTitle(titleId, bodyId, true);
        const float frameTop = afterBody + 8.0f * scale_;
        const float frameBottom = contentBottom;
        const float frameH = std::max(60.0f * scale_, frameBottom - frameTop);
        // The picture fits the free space and an even frame wraps it closely,
        // centred in the remaining area.
        const int srcW = images_.Width(picIndex);
        const int srcH = images_.Height(picIndex);
        if (srcW > 0 && srcH > 0) {
            const float aspect = static_cast<float>(srcW) / static_cast<float>(srcH);
            const float margin = 8.0f * scale_;
            const float maxW = innerW - margin * 2.0f;
            const float maxH = frameH - margin * 2.0f;
            float pw = maxW;
            float ph = pw / aspect;
            if (ph > maxH) {
                ph = maxH;
                pw = ph * aspect;
            }
            const float rim = 6.0f * scale_;
            const float fw = pw + rim * 2.0f;
            const float fh = ph + rim * 2.0f;
            const float fx = innerX + (innerW - fw) * 0.5f;
            const float fy = frameTop + (frameH - fh) * 0.5f;
            dl->AddRectFilled(ImVec2(fx, fy + slide), ImVec2(fx + fw, fy + slide + fh),
                              ColA(ImVec4(0.030f, 0.030f, 0.030f, 1.0f), alpha), 13.0f * scale_);
            dl->AddRect(ImVec2(fx, fy + slide), ImVec2(fx + fw, fy + slide + fh), ColA(kBorder, alpha), 13.0f * scale_,
                        0, 1.0f);
            const ImVec2 drawn = images_.Draw(dl, picIndex, ImVec2(fx + rim, fy + slide + rim), ImVec2(pw, ph),
                                              8.0f * scale_);
            if (drawn.x > 1.0f && drawn.y > 1.0f) {
                dl->AddRect(ImVec2(fx + rim, fy + slide + rim),
                            ImVec2(fx + rim + drawn.x, fy + slide + rim + drawn.y), ColA(kBorderHi, alpha),
                            8.0f * scale_, 0, 1.0f);
            }
        }
        ImGui::SetCursorScreenPos(innerStart);
    } else if (SetupIsScanStep(step)) {
        const float afterBody = drawPageTitle(S_SETUP_SCAN_TITLE, S_SETUP_SCAN_BODY, true);
        const float areaTop = afterBody + 4.0f * scale_;
        const float areaBottom = contentBottom;
        const float midY = areaTop + (areaBottom - areaTop) * 0.46f + slide;
        const float ringR = 30.0f * scale_;
        const ImVec2 ic(cx, midY - 26.0f * scale_);
        const float bigFs = baseFs * 1.34f;
        const int st = in.setupStatus;
        // Every state change eases in with a small grow and fade, so the ring
        // never pops in or jumps.
        const float stT = std::clamp(setupStatusT_, 0.0f, 1.0f);
        const float pop = 0.90f + 0.10f * stT;
        const float rr = ringR * (st == 0 ? 1.0f : pop);
        const float ringA = st == 0 ? alpha : alpha * stT;
        if (st == 1) {
            // Clean spinner: grey track ring and one accent arc with a soft
            // head dot. No icon inside the circle.
            const ImU32 track = ImGui::GetColorU32(ImVec4(0.160f, 0.160f, 0.160f, 1.0f));
            dl->AddCircleFilled(ic, rr, ColA(kAccent, 0.06f * ringA), 64);
            dl->AddCircle(ic, rr, track, 64, 3.0f * scale_);
            const float spin = setupSpin_;
            const float arc = 4.2f;
            dl->PathArcTo(ic, rr, spin, spin + arc, 48);
            dl->PathStroke(ColA(kAccent, ringA), 0, 3.4f * scale_);
            const ImVec2 spinHead(ic.x + std::cos(spin + arc) * rr, ic.y + std::sin(spin + arc) * rr);
            dl->AddCircleFilled(spinHead, 2.6f * scale_, ColA(kAccent, ringA), 16);
            const std::string text = T(S_SETUP_ANALYZING);
            const float shownFs = std::min(bigFs, fs * 1.15f);
            const std::string shown = CutText(text, innerW, font, shownFs);
            const float tw = TxtWidth(shown, font, shownFs);
            dl->AddText(font, shownFs, ImVec2(std::floor(cx - tw * 0.5f), std::floor(ic.y + ringR + 22.0f * scale_)),
                        ColA(kAccent, alpha), shown.c_str());
        } else {
            const bool ok = st == 2;
            const bool bad = st == 3;
            const ImVec4 tone = ok ? kGreen : (bad ? kAmber : kAccent);
            dl->AddCircleFilled(ic, rr, ColA(tone, 0.12f * ringA), 64);
            dl->AddCircle(ic, rr, ColA(tone, 0.60f * ringA), 64, 2.0f * scale_);
            if (bad) {
                // Not found: amber alert icon.
                icons::DrawCentered(dl, icons::kCircleAlert, ic, 24.0f * scale_ * pop, ColA(kAmber, ringA));
                DrawCenteredWrapped(dl, font, T(S_SETUP_NOT_FOUND), cx, ic.y + ringR + 16.0f * scale_,
                                    bigFs * 0.86f, ColA(kAmber, alpha), innerW * 0.92f);
            } else {
                // Waiting: crosshair in the circle (ink-box centre). Done: the
                // green checkmark inside the green circle, 2 pixels lower
                // (v1.8.7).
                if (ok) {
                    icons::DrawCentered(dl, icons::kCheck, ImVec2(ic.x, ic.y + 2.0f * scale_),
                                        26.0f * scale_ * pop, ColA(kGreen, ringA));
                } else {
                    icons::DrawCentered(dl, icons::kCrosshair, ImVec2(ic.x, ic.y + 1.0f * scale_), 22.0f * scale_ * pop,
                                        ColA(kAccent, ringA));
                }
                const std::string text = ok ? T(step == kSetupFullScan ? S_SETUP_HALFWAY : S_SETUP_ALL_SET)
                                            : T(cfg.setupDevice == 1 ? S_SETUP_SCAN_KEY_PAD : S_SETUP_SCAN_KEY_KB);
                const float shownFs = std::min(bigFs, std::max(fs, bigFs * (innerW / std::max(1.0f, TxtWidth(text, font, bigFs)))));
                const std::string shown = CutText(text, innerW, font, shownFs);
                const float tw = TxtWidth(shown, font, shownFs);
                dl->AddText(font, shownFs, ImVec2(std::floor(cx - tw * 0.5f), std::floor(ic.y + ringR + 20.0f * scale_)),
                            ColA(ok ? kTextBright : kAccent, alpha), shown.c_str());
            }
        }
        ImGui::SetCursorScreenPos(innerStart);
    } else if (step == kSetupVis) {
        // Own step: where should the app be? Taskbar (default), System tray
        // or None. Three cards in one row above the footer.
        const float afterQ = drawPageTitle(S_VIS_QUESTION, S_VIS_BODY, true);
        const float gap = 10.0f * scale_;
        const float cardW = std::max(1.0f, (innerW - gap * 2.0f) / 3.0f);
        const float cardH = 92.0f * scale_;
        float y = std::max(afterQ + 26.0f * scale_, contentTop + slide + 76.0f * scale_);
        y = std::min(y, contentBottom - cardH - 4.0f * scale_);
        const Str visIds[3] = {S_VIS_TASKBAR, S_VIS_TRAY, S_VIS_FULLY_HIDDEN};
        const char* visIcons[3] = {icons::kAppWindow, icons::kEye, icons::kCircleX};
        const int visModes[3] = {1, 2, 0}; // 1 = taskbar, 2 = system tray, 0 = none
        for (int i = 0; i < 3; ++i) {
            const ImVec2 p(innerX + static_cast<float>(i) * (cardW + gap), y);
            ImGui::SetCursorScreenPos(ImVec2(p.x, y));
            ImGui::PushID(500 + i);
            const ImGuiID hid = ImGui::GetID("##vis");
            ImGui::InvisibleButton("##vis", ImVec2(cardW, cardH));
            const bool hovered = ImGui::IsItemHovered();
            const bool clicked = ImGui::IsItemClicked();
            ImGui::PopID();
            if (hovered) buttonHovered = true;
            HoverTick(hid, hovered);
            const float hov = HoverT(hid, hovered, dt);
            const bool selected = cfg.visibilityMode == visModes[i];
            const ImVec2 p2(p.x + cardW, p.y + cardH);
            const ImVec4 fill = selected ? MixCol(kTabActive, kSurfaceHover, hov)
                                         : MixCol(kSurfaceHi, kSurfaceHover, hov);
            const ImVec4 border = selected ? kTextBright : MixCol(kBorder, kBorderHi, hov);
            dl->AddRectFilled(p, p2, ColA(fill, alpha), 12.0f * scale_);
            dl->AddRect(p, p2, ColA(border, alpha), 12.0f * scale_, 0,
                        selected ? 1.6f * scale_ : 1.0f * scale_);
            const ImVec2 ic(p.x + cardW * 0.5f, p.y + 34.0f * scale_);
            icons::DrawCentered(dl, visIcons[i], ic, 18.0f * scale_,
                                ColA(selected ? kTextBright : MixCol(kMuted, kText, hov), alpha));
            const std::string full = T(visIds[i]);
            const float visFs = fs * 0.95f;
            const std::string shown = CutText(full, cardW - 16.0f * scale_, font, visFs);
            const float tw = TxtWidth(shown, font, visFs);
            const float labelCy = p.y + cardH - 24.0f * scale_;
            dl->AddText(font, visFs,
                        ImVec2(std::floor(p.x + (cardW - tw) * 0.5f),
                               std::floor(labelCy - icons::TextInkMid(shown.c_str(), visFs))),
                        ColA(selected ? kTextBright : kText, alpha), shown.c_str());
            if (clicked) {
                PlayUiSound(0);
                cfg.visibilityMode = visModes[i];
                ApplyVisibilityMode(cfg);
                ClampConfig(cfg);
                out.setupClick = true;
            }
            if (shown != full && hovered) ImGui::SetTooltip("%s", full.c_str());
        }
        ImGui::SetCursorScreenPos(innerStart);
    } else {
        // Done page: big green check that pops in, "All set!" and the summary.
        const float pop = 0.72f + 0.28f * ease;
        const float r = 46.0f * scale_ * pop;
        const float baseCy = contentTop + slide + contentH * 0.40f;
        dl->AddCircleFilled(ImVec2(cx, baseCy), r + 9.0f * scale_, ColA(kGreen, 0.10f * alpha), 48);
        dl->AddCircleFilled(ImVec2(cx, baseCy), r, ColA(kGreen, 0.18f * alpha), 48);
        dl->AddCircle(ImVec2(cx, baseCy), r, ColA(kGreen, 0.65f * alpha), 48, 2.0f * scale_);
        // The tick sits a little left in the circle. v1.8.6: 2 pixels up
        // (v1.8.4 had it 3 pixels lower still).
        icons::DrawCentered(dl, icons::kCheck, ImVec2(cx - 2.0f * scale_, baseCy + 8.5f * scale_),
                            34.0f * scale_ * pop, ColA(kGreen, alpha));
        const float doneFs = baseFs * 1.75f;
        const std::string doneTitle = CutText(T(S_SETUP_DONE_TITLE), innerW, font, doneFs);
        const float dw = TxtWidth(doneTitle, font, doneFs);
        float y = baseCy + r + 24.0f * scale_;
        dl->AddText(font, doneFs, ImVec2(std::floor(cx - dw * 0.5f), std::floor(y)), ColA(kTextBright, alpha),
                    doneTitle.c_str());
        y += doneFs + 10.0f * scale_;
        DrawCenteredWrapped(dl, font, T(S_SETUP_DONE_BODY), cx, y, fs, ColA(kMuted, alpha), innerW * 0.88f);
        y += 12.0f * scale_;
        ImGui::SetCursorScreenPos(innerStart);
    }
    ImGui::PopStyleVar(); // Alpha

    if (dragHovered && !buttonHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

} // namespace pm
