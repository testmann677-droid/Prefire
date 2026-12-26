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

const ImVec4 kGreen(0.46f, 0.84f, 0.55f, 1.0f);
const ImVec4 kAmber(0.98f, 0.74f, 0.40f, 1.0f);
const ImVec4 kInk(0.045f, 0.075f, 0.055f, 1.0f);
} // namespace

// Tutorial card. Every step is its own message:
//  congratulations, language, device and keys, build two walls (picture 1),
//  put the red box on the full wall (picture 2), scan, damaged wall
//  (picture 3), scan, all set. Enter (pad: down arrow) moves on and scans.
//  One "Skip tutorial" link sits at the top right; there are no other buttons.
void GUI::DrawSetup(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    PollRecorder(cfg, in);
    images_.Ensure();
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
    dl->AddRect(winPos, ImVec2(winPos.x + w, winPos.y + h), ColA(kBorder, 1.0f), rounding, 0, 1.0f);
    const ImVec2 deco(winPos.x + w - 58.0f * scale_, winPos.y + 196.0f * scale_);
    dl->AddCircle(deco, 40.0f * scale_, ColA(kAccent, 0.05f), 48, 1.5f * scale_);
    dl->AddCircle(deco, 62.0f * scale_, ColA(kAccent, 0.03f), 64, 1.5f * scale_);

    // The whole Tutorial card is draggable like a normal window. The drag area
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
    const float baseFs = ImGui::GetStyle().FontSizeBase;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    bool buttonHovered = false;
    const int step = std::clamp(in.setupStep, 0, kTutorialSteps - 1);
    const double now = ImGui::GetTime();
    if (step != setupShownStep_) {
        setupShownStep_ = step;
        setupStepStart_ = now;
        setupBar_ = 0.0f;
    }
    const float appearRaw =
        static_cast<float>(std::clamp((now - setupStepStart_) / 0.34, 0.0, 1.0));
    // Ease-out cubic for a soft slide-up of the page content.
    const float ease = 1.0f - (1.0f - appearRaw) * (1.0f - appearRaw) * (1.0f - appearRaw);
    const float alpha = appearRaw;

    // Header: plain Setup title on the left, one Skip link on the right.
    const float headerH = 30.0f * scale_;
    {
        const float titleFs = fs * 1.26f;
        const std::string title = CutText(T(S_REPLAY_TUTORIAL), innerW * 0.5f, font, titleFs);
        dl->AddText(font, titleFs, ImVec2(std::floor(innerX + 2.0f * scale_), std::floor(topY + (headerH - titleFs) * 0.5f)),
                    ColA(kTextBright, 1.0f), title.c_str());

        const std::string skipLabel = T(S_TUT_SKIP);
        const std::string skipShown = CutText(skipLabel, innerW * 0.36f, font, fs);
        const float skipTextW = TxtWidth(skipShown, font, fs);
        // Width the shared button needs: padding, leading icon + gap, label.
        const float skipW = std::min(innerW * 0.62f, skipTextW + 16.0f * scale_ + 7.0f * scale_ + 24.0f * scale_ + 8.0f * scale_);
        const float skipH = 26.0f * scale_;
        ImGui::SetCursorScreenPos(ImVec2(innerX + innerW - skipW, topY + (headerH - skipH) * 0.5f));
        bool skipHovered = false;
        if (AnimButton("##setup_skip", skipShown.c_str(), icons::kX, nullptr, ImVec2(skipW, skipH), 2, dt, false,
                       nullptr, &skipHovered)) {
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
        const std::string stepText = FmtInt2(S_STEP_OF, step + 1, kTutorialSteps);
        dl->AddText(font, stepFs, ImVec2(std::floor(innerX), std::floor(stepY)), ColA(kMuted, 1.0f), stepText.c_str());
    }
    const float barY = stepY + stepFs + 6.0f * scale_;
    const float barH = 6.0f * scale_;
    {
        dl->AddRectFilled(ImVec2(innerX, barY), ImVec2(innerX + innerW, barY + barH),
                          ImGui::GetColorU32(ImVec4(0.160f, 0.160f, 0.160f, 1.0f)), barH * 0.5f);
        const float target =
            static_cast<float>(step == kTutorialDone ? kTutorialSteps : step + 1) / static_cast<float>(kTutorialSteps);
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

    const float contentTop = barY + barH + 16.0f * scale_;
    const float hintH = 32.0f * scale_;
    const float hintY = winPos.y + h - pad - hintH;
    const float contentBottom = hintY - 12.0f * scale_;
    const float contentH = std::max(40.0f * scale_, contentBottom - contentTop);
    const float slide = (1.0f - ease) * 12.0f * scale_;
    const float cx = innerX + innerW * 0.5f;

    // Footer hint: a soft pill with a leading icon. Enter continues; on a
    // failed scan R scans again.
    {
        const char* hintIcon = nullptr;
        std::string hint;
        if (TutorialIsScanStep(step)) {
            if (in.setupStatus == 3) {
                hint = T(S_TUT_RESCAN_KEY);
                hintIcon = icons::kReset;
            }
        } else if (step != kTutorialDone) {
            hint = T(cfg.tutorialDevice == 1 ? S_TUT_NEXT_PAD : S_TUT_NEXT_KB);
            hintIcon = cfg.tutorialDevice == 1 ? icons::kGamepad : icons::kEnter;
        }
        if (!hint.empty()) {
            const float iconSize = 15.0f * scale_;
            const float textFs = fs * 0.93f;
            const std::string shown = CutText(hint, innerW - 64.0f * scale_, font, textFs);
            const float tw = TxtWidth(shown, font, textFs);
            const float iw = icons::Measure(hintIcon, iconSize).x;
            const float pillW = std::min(innerW, iw + 7.0f * scale_ + tw + 32.0f * scale_);
            const float px = cx - pillW * 0.5f;
            dl->AddRectFilled(ImVec2(px, hintY), ImVec2(px + pillW, hintY + hintH), ColA(kSurfaceHi, 1.0f),
                              hintH * 0.5f);
            dl->AddRect(ImVec2(px, hintY), ImVec2(px + pillW, hintY + hintH), ColA(kBorder, 1.0f), hintH * 0.5f,
                        0, 1.0f);
            const float contentW = iw + 7.0f * scale_ + tw;
            const float sx = cx - contentW * 0.5f;
            const float cy = hintY + hintH * 0.5f;
            icons::DrawCentered(dl, hintIcon, ImVec2(sx + iw * 0.5f, cy), iconSize, ColA(kAccent, 1.0f));
            dl->AddText(font, textFs, ImVec2(std::floor(sx + iw + 7.0f * scale_), std::floor(cy - textFs * 0.55f)),
                        ColA(kMuted, 1.0f), shown.c_str());
        }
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

    if (step == kTutorialIntro) {
        // Centred hero: accent circle with a party icon, title, body, key chip.
        const float baseCy = contentTop + slide + contentH * 0.36f;
        const float r = 38.0f * scale_;
        dl->AddCircleFilled(ImVec2(cx, baseCy), r, ColA(kAccent, 0.12f * alpha), 48);
        dl->AddCircle(ImVec2(cx, baseCy), r, ColA(kAccent, 0.55f * alpha), 48, 1.6f * scale_);
        icons::DrawCentered(dl, icons::kParty, ImVec2(cx, baseCy), 34.0f * scale_, ColA(kAccent, alpha));

        const float cTitleFs = baseFs * 1.62f;
        const std::string cTitle = CutText(T(S_TUT_CONGRATS_TITLE), innerW, font, cTitleFs);
        const float tw = TxtWidth(cTitle, font, cTitleFs);
        float y = baseCy + r + 20.0f * scale_;
        dl->AddText(font, cTitleFs, ImVec2(std::floor(cx - tw * 0.5f), std::floor(y)), ColA(kTextBright, alpha),
                    cTitle.c_str());
        y += cTitleFs + 8.0f * scale_;
        y = DrawCenteredWrapped(dl, font, T(S_TUT_CONGRATS_BODY), cx, y, fs, ColA(kMuted, alpha), innerW * 0.88f);
        y += 6.0f * scale_;

        // Key chip: key icon and the time left (or lifetime access).
        std::string timeText;
        if (in.licenseSeconds < 0.0) {
            timeText = T(S_TUT_CONGRATS_LIFETIME);
        } else {
            const long long total = static_cast<long long>(std::max(0.0, in.licenseSeconds));
            char buf[128]{};
            std::snprintf(buf, sizeof(buf), T(S_TUT_CONGRATS_TIME), static_cast<int>(total / 86400),
                          static_cast<int>((total % 86400) / 3600), static_cast<int>((total % 3600) / 60));
            timeText = buf;
        }
        const float chipFs = baseFs * 1.16f;
        const float chipIcon = 18.0f * scale_;
        const std::string chipShown = CutText(timeText, innerW - 80.0f * scale_, font, chipFs);
        const float chipTextW = TxtWidth(chipShown, font, chipFs);
        const float chipIconW = icons::Measure(icons::kKey, chipIcon).x;
        const float chipW = std::min(innerW, chipIconW + 9.0f * scale_ + chipTextW + 44.0f * scale_);
        const float chipH = 44.0f * scale_;
        const ImVec2 q0(cx - chipW * 0.5f, y);
        const ImVec2 q1(q0.x + chipW, q0.y + chipH);
        dl->AddRectFilled(q0, q1, ColA(kAccentBg, alpha), chipH * 0.5f);
        dl->AddRect(q0, q1, ColA(kAccentDim, alpha), chipH * 0.5f, 0, 1.0f);
        const float qCy = (q0.y + q1.y) * 0.5f;
        const float qx = cx - (chipIconW + 9.0f * scale_ + chipTextW) * 0.5f;
        icons::DrawCentered(dl, icons::kKey, ImVec2(qx + chipIconW * 0.5f, qCy), chipIcon, ColA(kAccent, alpha));
        dl->AddText(font, chipFs, ImVec2(std::floor(qx + chipIconW + 9.0f * scale_), std::floor(qCy - chipFs * 0.55f)),
                    ColA(kTextBright, alpha), chipShown.c_str());
        y = q1.y + 18.0f * scale_;
        DrawCenteredWrapped(dl, font, T(S_TUTORIAL_INTRO_BODY), cx, y, fs * 0.95f, ColA(kMuted, alpha),
                            innerW * 0.9f);
        ImGui::SetCursorScreenPos(innerStart);
    } else if (step == kTutorialLanguage) {
        drawPageTitle(S_TUTORIAL_LANG_TITLE, S_TUTORIAL_LANG_TITLE, false);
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
            const std::string shown = CutText(full, btnW - 44.0f * scale_, font, fs);
            char id[24]{};
            std::snprintf(id, sizeof(id), "##lang%d", i);
            bool hov = false;
            if (AnimButton(id, shown.c_str(), nullptr, selected ? icons::kCheck : nullptr, ImVec2(btnW, btnH),
                           selected ? 3 : 0, dt, false, full.c_str(), &hov)) {
                cfg.language = lang;
                SetLanguage(cfg.language);
                out.setupClick = true;
            }
            if (hov) buttonHovered = true;
        }
        ImGui::SetCursorScreenPos(innerStart);
    } else if (step == kTutorialDisplay) {
        // Monitor and refresh rate: sets the default scan box and the scan
        // interval (below 144 Hz -> 5 ms / 200 Hz, 144 Hz and up -> 2 ms / 500 Hz).
        const float afterDisplay = drawPageTitle(S_TUT_DISPLAY_TITLE, S_TUT_DISPLAY_BODY, true);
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
            icons::DrawCentered(dl, icons::kMonitor, ImVec2(p.x + btnW * 0.5f, p.y + 28.0f * scale_), 24.0f * scale_,
                                ColA(selected ? kTextBright : kMuted, alpha));
            const std::string shown = CutText(T(resIds[i]), btnW - 12.0f * scale_, font, fs);
            const float tw = TxtWidth(shown, font, fs);
            dl->AddText(font, fs, ImVec2(std::floor(p.x + (btnW - tw) * 0.5f), std::floor(p.y + cardH - 24.0f * scale_)),
                        ColA(selected ? kTextBright : kText, alpha), shown.c_str());
            if (clicked) {
                if (cfg.setupMonitor != i) {
                    cfg.setupMonitor = i;
                    cfg.box = DefaultScanBoxForMonitor(i);
                    ClampConfig(cfg);
                }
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
            if (AnimButton(id, shown.c_str(), nullptr, selected ? icons::kCheck : nullptr, ImVec2(hzW, hzH),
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
    } else if (step == kTutorialKeybinds) {
        float y = drawPageTitle(S_TUTORIAL_KEYS_TITLE,
                                cfg.tutorialDevice == 1 ? S_TUT_KEYS_PAD_BODY : S_TUTORIAL_KEYS_BODY, true);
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
            const bool selected = cfg.tutorialDevice == i;
            const ImVec2 p2(p.x + cardW, p.y + cardH);
            const ImVec4 fill = selected ? MixCol(kAccentBg, kAccentBgHi, hov) : MixCol(kSurfaceHi, kSurfaceHover, hov);
            const ImVec4 border = selected ? kAccent : MixCol(kBorder, kBorderHi, hov);
            dl->AddRectFilled(p, p2, ColA(fill, alpha), 12.0f * scale_);
            dl->AddRect(p, p2, ColA(border, alpha), 12.0f * scale_, 0,
                        selected ? 1.6f * scale_ : 1.0f * scale_);
            const ImVec2 ic(p.x + cardW * 0.5f, p.y + 36.0f * scale_);
            icons::DrawCentered(dl, i == 0 ? icons::kKeyboard : icons::kGamepad, ic, 28.0f * scale_,
                                ColA(selected ? kTextBright : MixCol(kMuted, kText, hov), alpha));
            const std::string full = T(i == 0 ? S_DEVICE_KB : S_DEVICE_PAD);
            const std::string shown = CutText(full, cardW - 16.0f * scale_, font, fs * 0.95f);
            const float tw = TxtWidth(shown, font, fs * 0.95f);
            dl->AddText(font, fs * 0.95f, ImVec2(std::floor(p.x + (cardW - tw) * 0.5f), std::floor(p.y + cardH - 27.0f * scale_)),
                        ColA(selected ? kTextBright : kText, alpha), shown.c_str());
            if (selected) {
                const ImVec2 tc(p2.x - 14.0f * scale_, p.y + 14.0f * scale_);
                dl->AddCircleFilled(tc, 9.0f * scale_, ColA(kAccent, alpha), 24);
                icons::DrawCentered(dl, icons::kCheck, tc, 11.0f * scale_, ColA(ImVec4(0.040f, 0.040f, 0.040f, 1.0f), alpha));
            }
            if (clicked) {
                cfg.tutorialDevice = i;
                SwitchBindProfile(cfg, i == 0 ? 0 : (cfg.padLayout == 1 ? 2 : 1));
                out.setupClick = true;
            }
            if (shown != full && hovered) ImGui::SetTooltip("%s", full.c_str());
        }
        y += cardH + 10.0f * scale_;
        if (cfg.tutorialDevice == 1) {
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
                if (AnimButton(id, shown.c_str(), icons::kGamepad, selected ? icons::kCheck : nullptr,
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
            const float iconSize = 17.0f * scale_;
            icons::DrawCentered(dl, driverReady ? icons::kCircleCheck : icons::kCircleAlert,
                                ImVec2(innerX + iconSize * 0.5f, y + fs * 0.7f), iconSize,
                                ColA(driverReady ? kGreen : kAmber, alpha));
            ImGui::SetCursorScreenPos(ImVec2(innerX + iconSize + 8.0f * scale_, y));
            ImGui::PushTextWrapPos(innerX + innerW);
            if (driverReady) {
                ImGui::TextColored(kGreen, "%s", T(S_VIGEM_OK));
            } else {
                ImGui::TextColored(kBad, "%s", T(S_DRIVER_TITLE));
                ImGui::TextColored(kMuted, "%s", T(S_DRIVER_HOWTO));
            }
            ImGui::PopTextWrapPos();
            y = ImGui::GetItemRectMax().y + 6.0f * scale_;
            if (!driverReady) {
                ImGui::SetCursorScreenPos(ImVec2(innerX, y));
                bool hov = false;
                if (AnimButton("##setup_driver", T(S_DRIVER_INSTALL), icons::kDownload, nullptr,
                               ImVec2(std::min(innerW, 200.0f * scale_), 30.0f * scale_), 1, dt, false, nullptr, &hov)) {
                    out.openDriverPage = true;
                }
                if (hov) buttonHovered = true;
                y += 36.0f * scale_;
            } else {
                y += 4.0f * scale_;
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(innerX, y));
        DrawKeybindRow(cfg, T(S_SHOOT_KEY), cfg.shootKey, 0, false, in, true, nullptr, icons::kCrosshair);
        DrawKeybindRow(cfg, T(S_WALL_KEY), cfg.wallKey, 1, false, in, true, nullptr, icons::kBrickWall);
        DrawKeybindRow(cfg, T(S_PLACE_KEY), cfg.placeKey, 2, false, in, true, nullptr, icons::kPointer);
        DrawKeybindRow(cfg, T(S_PUMP_KEY), cfg.pumpKey, 3, false, in, true, nullptr, icons::kZap);
    } else if (step == kTutorialBuild || step == kTutorialFullPos || step == kTutorialHalfPos) {
        Str titleId = S_TUT_BUILD_TITLE;
        Str bodyId = S_TUT_BUILD_BODY;
        int picIndex = kPicStep1;
        if (step == kTutorialFullPos) {
            titleId = S_TUT_FULL_TITLE;
            bodyId = S_TUT_FULL_BODY;
            picIndex = kPicStep2;
        } else if (step == kTutorialHalfPos) {
            titleId = S_TUT_HALF_TITLE;
            bodyId = S_TUT_HALF_BODY;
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
    } else if (TutorialIsScanStep(step)) {
        const float afterBody = drawPageTitle(S_TUT_SCAN_TITLE, S_TUT_SCAN_BODY, true);
        const float areaTop = afterBody + 4.0f * scale_;
        const float areaBottom = contentBottom;
        const float midY = areaTop + (areaBottom - areaTop) * 0.46f + slide;
        const float ringR = 30.0f * scale_;
        const ImVec2 ic(cx, midY - 26.0f * scale_);
        const float bigFs = baseFs * 1.34f;
        const int st = in.setupStatus;
        if (st == 1) {
            // Spinning arc spinner with "Analyzing..." underneath.
            const ImU32 track = ImGui::GetColorU32(ImVec4(0.160f, 0.160f, 0.160f, 1.0f));
            dl->AddCircle(ic, ringR, track, 40, 3.0f * scale_);
            const float spin = static_cast<float>(now) * 4.2f;
            dl->PathArcTo(ic, ringR, spin, spin + 4.1f, 24);
            dl->PathStroke(ColA(kAccent, alpha), 0, 3.2f * scale_);
            icons::DrawCentered(dl, icons::kScan, ic, 22.0f * scale_, ColA(kAccent, 0.75f * alpha));
            const std::string text = T(S_TUT_ANALYZING);
            const float shownFs = std::min(bigFs, fs * 1.15f);
            const std::string shown = CutText(text, innerW, font, shownFs);
            const float tw = TxtWidth(shown, font, shownFs);
            dl->AddText(font, shownFs, ImVec2(std::floor(cx - tw * 0.5f), std::floor(ic.y + ringR + 22.0f * scale_)),
                        ColA(kAccent, alpha), shown.c_str());
        } else {
            const bool ok = st == 2;
            const bool bad = st == 3;
            const ImVec4 tone = ok ? kGreen : (bad ? kAmber : kAccent);
            dl->AddCircleFilled(ic, ringR, ColA(tone, 0.12f * alpha), 48);
            dl->AddCircle(ic, ringR, ColA(tone, 0.60f * alpha), 48, 1.6f * scale_);
            icons::DrawCentered(dl, ok ? icons::kCheck : (bad ? icons::kCircleAlert : icons::kScan), ic,
                                28.0f * scale_, ColA(tone, alpha));
            if (ok || !bad) {
                const std::string text = ok ? T(step == kTutorialFullScan ? S_TUT_HALFWAY : S_TUT_ALL_SET)
                                            : T(cfg.tutorialDevice == 1 ? S_TUT_SCAN_KEY_PAD : S_TUT_SCAN_KEY_KB);
                const float shownFs = std::min(bigFs, std::max(fs, bigFs * (innerW / std::max(1.0f, TxtWidth(text, font, bigFs)))));
                const std::string shown = CutText(text, innerW, font, shownFs);
                const float tw = TxtWidth(shown, font, shownFs);
                dl->AddText(font, shownFs, ImVec2(std::floor(cx - tw * 0.5f), std::floor(ic.y + ringR + 20.0f * scale_)),
                            ColA(ok ? kTextBright : kAccent, alpha), shown.c_str());
            } else {
                DrawCenteredWrapped(dl, font, T(S_TUT_NOT_FOUND), cx, ic.y + ringR + 16.0f * scale_, bigFs * 0.86f,
                                    ColA(kAmber, alpha), innerW * 0.92f);
            }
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
        icons::DrawCentered(dl, icons::kCheck, ImVec2(cx, baseCy), 40.0f * scale_ * pop, ColA(kGreen, alpha));
        const float doneFs = baseFs * 1.75f;
        const std::string doneTitle = CutText(T(S_TUT_DONE_TITLE), innerW, font, doneFs);
        const float dw = TxtWidth(doneTitle, font, doneFs);
        float y = baseCy + r + 24.0f * scale_;
        dl->AddText(font, doneFs, ImVec2(std::floor(cx - dw * 0.5f), std::floor(y)), ColA(kTextBright, alpha),
                    doneTitle.c_str());
        y += doneFs + 10.0f * scale_;
        DrawCenteredWrapped(dl, font, T(S_TUT_DONE_BODY), cx, y, fs, ColA(kMuted, alpha), innerW * 0.88f);
        ImGui::SetCursorScreenPos(innerStart);
    }
    ImGui::PopStyleVar(); // Alpha

    if (dragHovered && !buttonHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

} // namespace pm
