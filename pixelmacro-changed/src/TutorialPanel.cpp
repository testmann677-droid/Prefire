#include "GUI.h"

#include "GuiStyle.h"
#include "I18n.h"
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

// Keyboard and mouse icon for the device card.
void DrawKbMouseIcon(ImDrawList* dl, const ImVec2& c, float u, ImU32 col) {
    const ImVec2 ka(c.x - 21.0f * u, c.y - 12.0f * u);
    const ImVec2 kb(c.x + 8.0f * u, c.y + 12.0f * u);
    dl->AddRect(ka, kb, col, 3.0f * u, 0, 1.8f * u);
    for (int row = 0; row < 2; ++row) {
        for (int k = 0; k < 4; ++k) {
            const float kx = ka.x + (4.5f + static_cast<float>(k) * 4.9f) * u;
            const float ky = ka.y + (4.5f + static_cast<float>(row) * 4.4f) * u;
            dl->AddRectFilled(ImVec2(kx, ky), ImVec2(kx + 2.8f * u, ky + 2.4f * u), col, 0.6f * u);
        }
    }
    dl->AddLine(ImVec2(ka.x + 5.0f * u, kb.y - 4.0f * u), ImVec2(kb.x - 5.0f * u, kb.y - 4.0f * u), col, 1.6f * u);
    const ImVec2 ma(c.x + 14.0f * u, c.y - 10.0f * u);
    const ImVec2 mb(c.x + 24.0f * u, c.y + 12.0f * u);
    dl->AddRect(ma, mb, col, 4.5f * u, 0, 1.8f * u);
    dl->AddLine(ImVec2(c.x + 19.0f * u, ma.y + 2.0f * u), ImVec2(c.x + 19.0f * u, ma.y + 7.0f * u), col, 1.4f * u);
}

// Gamepad icon for the device and pad type cards.
void DrawGamepadIcon(ImDrawList* dl, const ImVec2& c, float u, ImU32 col) {
    const ImVec2 a(c.x - 22.0f * u, c.y - 11.0f * u);
    const ImVec2 b(c.x + 22.0f * u, c.y + 8.0f * u);
    dl->AddRect(a, b, col, 9.0f * u, 0, 1.8f * u);
    dl->AddCircle(ImVec2(c.x - 15.0f * u, c.y + 7.0f * u), 6.0f * u, col, 12, 1.8f * u);
    dl->AddCircle(ImVec2(c.x + 15.0f * u, c.y + 7.0f * u), 6.0f * u, col, 12, 1.8f * u);
    dl->AddLine(ImVec2(c.x - 12.0f * u, c.y - 4.0f * u), ImVec2(c.x - 12.0f * u, c.y + 2.0f * u), col, 2.2f * u);
    dl->AddLine(ImVec2(c.x - 15.0f * u, c.y - 1.0f * u), ImVec2(c.x - 9.0f * u, c.y - 1.0f * u), col, 2.2f * u);
    dl->AddCircleFilled(ImVec2(c.x + 12.0f * u, c.y - 4.0f * u), 1.8f * u, col);
    dl->AddCircleFilled(ImVec2(c.x + 12.0f * u, c.y + 2.0f * u), 1.8f * u, col);
    dl->AddCircleFilled(ImVec2(c.x + 9.0f * u, c.y - 1.0f * u), 1.8f * u, col);
    dl->AddCircleFilled(ImVec2(c.x + 15.0f * u, c.y - 1.0f * u), 1.8f * u, col);
}

// Small green circle with a tick.
void DrawTick(ImDrawList* dl, const ImVec2& centre, float r, float alpha) {
    dl->AddCircleFilled(centre, r, ColA(ImVec4(0.42f, 0.82f, 0.50f, 1.0f), alpha));
    const ImU32 tick = ColA(ImVec4(0.05f, 0.10f, 0.06f, 1.0f), alpha);
    dl->AddLine(ImVec2(centre.x - r * 0.45f, centre.y + 0.06f * r), ImVec2(centre.x - r * 0.12f, centre.y + 0.40f * r),
                tick, r * 0.24f);
    dl->AddLine(ImVec2(centre.x - r * 0.12f, centre.y + 0.40f * r), ImVec2(centre.x + r * 0.48f, centre.y - 0.36f * r),
                tick, r * 0.24f);
}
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
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kSurface);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale_, 16.0f * scale_));
    ImGui::BeginChild("##setupcard", avail, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRect(c0, ImVec2(c0.x + avail.x, c0.y + avail.y), ImGui::GetColorU32(kBorder), 12.0f * scale_, 0, 1.0f);

    // The whole Tutorial card is draggable like a normal window. The drag area
    // is submitted first, so the Skip link and the option cards win the mouse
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
    const double now = ImGui::GetTime();
    const float dt = static_cast<float>(std::clamp(now - setupLastTime_, 0.0, 0.1));
    setupLastTime_ = now;
    if (step != setupShownStep_) {
        setupShownStep_ = step;
        setupStepStart_ = now;
    }
    const float appear =
        static_cast<float>(std::clamp((now - setupStepStart_) / static_cast<double>(kTutorialStepSeconds), 0.0, 1.0));

    // Header: "Tutorial" on the left, one "Skip tutorial" link on the right.
    const float headerH = 24.0f * scale_;
    const float titleFs = baseFs * 1.34f;
    {
        const std::string title = CutText(T(S_REPLAY_TUTORIAL), innerW * 0.5f, font, fs * 1.06f);
        dl->AddText(font, fs * 1.06f, ImVec2(innerStart.x, innerStart.y + (headerH - fs * 1.06f) * 0.5f),
                    ColA(kTextBright, 1.0f), title.c_str());

        const float skipFs = fs * 0.94f;
        const std::string skipFull = T(S_TUT_SKIP);
        const std::string skip = CutText(skipFull, innerW * 0.48f, font, skipFs);
        const float skipW = TxtWidth(skip, font, skipFs) + 14.0f * scale_;
        const float skipH = 22.0f * scale_;
        const ImVec2 sp(innerStart.x + innerW - skipW, innerStart.y);
        ImGui::SetCursorScreenPos(sp);
        ImGui::PushID("##setup_skip");
        ImGui::InvisibleButton("##skip", ImVec2(skipW, skipH));
        const bool skipHovered = ImGui::IsItemHovered();
        const bool skipClicked = ImGui::IsItemClicked();
        ImGui::PopID();
        if (skipHovered) buttonHovered = true;
        const float sw = TxtWidth(skip, font, skipFs);
        dl->AddText(font, skipFs, ImVec2(sp.x + (skipW - sw) * 0.5f, sp.y + (skipH - skipFs) * 0.5f),
                    ColA(skipHovered ? kTextBright : kMuted, 1.0f), skip.c_str());
        if (skipClicked) {
            out.setupSkip = true;
            out.setupClick = true;
        }
        if (skip != skipFull && skipHovered) ImGui::SetTooltip("%s", skipFull.c_str());
    }

    // Slim one-piece progress bar directly under the header: no segments, no
    // mismatched counters. It fills from the left as the tutorial moves on.
    const float barY = innerStart.y + headerH + 8.0f * scale_;
    const float barH = 6.0f * scale_;
    {
        dl->AddRectFilled(ImVec2(innerStart.x, barY), ImVec2(innerStart.x + innerW, barY + barH),
                          ImGui::GetColorU32(ImVec4(0.205f, 0.225f, 0.265f, 1.0f)), barH * 0.5f);
        const float target =
            static_cast<float>(step == kTutorialDone ? kTutorialSteps : step + 1) / static_cast<float>(kTutorialSteps);
        setupBar_ = AnimApproach(setupBar_, target, dt, 0.25f);
        const float fillW = innerW * std::clamp(setupBar_, 0.0f, 1.0f);
        if (fillW > barH) {
            dl->AddRectFilled(ImVec2(innerStart.x, barY), ImVec2(innerStart.x + fillW, barY + barH),
                              ImGui::GetColorU32(kAccent), barH * 0.5f);
        }
    }

    const float contentTop = barY + barH + 12.0f * scale_;
    const float hintFs = fs * 0.94f;
    const float hintH = hintFs + 4.0f * scale_;
    const float hintY = winPos.y + winSize.y - pad - hintH;
    const float contentBottom = hintY - 10.0f * scale_;
    ImGui::SetCursorScreenPos(ImVec2(innerStart.x, contentTop));

    // Footer hint: Enter continues; on the scan pages R scans again.
    {
        std::string hint;
        if (TutorialIsScanStep(step)) {
            if (in.setupStatus == 0 || in.setupStatus == 3) hint = T(S_TUT_RESCAN_KEY);
        } else if (step != kTutorialDone) {
            hint = T(cfg.tutorialDevice == 1 ? S_TUT_NEXT_PAD : S_TUT_NEXT_KB);
        }
        if (!hint.empty()) {
            const std::string shown = CutText(hint, innerW, font, hintFs);
            const float hw = TxtWidth(shown, font, hintFs);
            dl->AddText(font, hintFs, ImVec2(innerStart.x + (innerW - hw) * 0.5f, hintY), ColA(kMuted, 0.95f),
                        shown.c_str());
        }
    }

    const float alpha = std::clamp(appear, 0.0f, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);

    auto drawTitleAndBody = [&](Str titleId, Str bodyId, bool hasBody) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const std::string title = CutText(T(titleId), innerW, font, titleFs);
        dl->AddText(font, titleFs, p, ColA(kTextBright, alpha), title.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + titleFs + 6.0f * scale_));
        if (hasBody) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
            ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
            ImGui::TextUnformatted(T(bodyId));
            ImGui::PopStyleColor();
            ImGui::PopTextWrapPos();
        }
    };

    if (step == kTutorialIntro) {
        drawTitleAndBody(S_TUT_CONGRATS_TITLE, S_TUT_CONGRATS_BODY, true);
        // Congratulations card: green check mark and the key time left.
        ImGui::Dummy(ImVec2(0.0f, 14.0f * scale_));
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        const float r = 22.0f * scale_;
        DrawTick(dl, ImVec2(cp.x + r, cp.y + r), r, alpha);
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
        const float bigFs = baseFs * 1.45f;
        const float tx = cp.x + r * 2.0f + 14.0f * scale_;
        const std::string bigShown = CutText(timeText, std::max(1.0f, innerW - (tx - cp.x)), font, bigFs);
        dl->AddText(font, bigFs, ImVec2(tx, cp.y + r - bigFs * 0.5f), ColA(kText, alpha), bigShown.c_str());
        ImGui::SetCursorScreenPos(ImVec2(cp.x, cp.y + r * 2.0f + 12.0f * scale_));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted(T(S_TUTORIAL_INTRO_BODY));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    } else if (step == kTutorialLanguage) {
        drawTitleAndBody(S_TUTORIAL_LANG_TITLE, S_TUTORIAL_LANG_TITLE, false);
        ImGui::Dummy(ImVec2(0.0f, 8.0f * scale_));
        const float gap = 8.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap) * 0.5f);
        const float btnH = 40.0f * scale_;
        const int langCount = static_cast<int>(Lang::Count);
        for (int i = 0; i < langCount; ++i) {
            if (i % 2 == 1) ImGui::SameLine(0.0f, gap);
            const Lang lang = static_cast<Lang>(i);
            const bool selected = cfg.language == lang;
            const std::string full = LanguageName(lang);
            const std::string shown = CutText(full, std::max(1.0f, btnW - 16.0f * scale_), font, fs);
            ImGui::PushID(i);
            if (selected) PushAccentButton();
            if (ImGui::Button(shown.c_str(), ImVec2(btnW, btnH))) {
                cfg.language = lang;
                SetLanguage(cfg.language);
                out.setupClick = true;
            }
            if (selected) PopAccentButton();
            ImGui::PopID();
            if (ImGui::IsItemHovered()) buttonHovered = true;
            if (shown != full && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", full.c_str());
        }
    } else if (step == kTutorialKeybinds) {
        drawTitleAndBody(S_TUTORIAL_KEYS_TITLE, cfg.tutorialDevice == 1 ? S_TUT_KEYS_PAD_BODY : S_TUTORIAL_KEYS_BODY, true);
        // Device cards with an icon: keyboard and mouse, or controller.
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        const float gap = 8.0f * scale_;
        const float cardW = std::max(1.0f, (innerW - gap) * 0.5f);
        const float cardH = 88.0f * scale_;
        for (int i = 0; i < 2; ++i) {
            if (i == 1) ImGui::SameLine(0.0f, gap);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::PushID(300 + i);
            ImGui::SetNextItemAllowOverlap();
            ImGui::InvisibleButton("##devicecard", ImVec2(cardW, cardH));
            const bool hovered = ImGui::IsItemHovered();
            const bool clicked = ImGui::IsItemClicked();
            ImGui::PopID();
            if (hovered) buttonHovered = true;
            const bool selected = cfg.tutorialDevice == i;
            const ImVec2 p2(p.x + cardW, p.y + cardH);
            dl->AddRectFilled(p, p2, ColA(selected ? kAccentBg : (hovered ? kSurfaceHover : kSurfaceHi), alpha), 10.0f * scale_);
            dl->AddRect(p, p2, ColA(selected ? kAccent : (hovered ? kBorderHi : kBorder), alpha), 10.0f * scale_, 0,
                        selected ? 1.6f * scale_ : 1.0f * scale_);
            const ImVec2 ic(p.x + cardW * 0.5f, p.y + 33.0f * scale_);
            const ImU32 iconCol = ColA(selected ? kTextBright : kText, alpha);
            if (i == 0) DrawKbMouseIcon(dl, ic, scale_, iconCol);
            else DrawGamepadIcon(dl, ic, scale_, iconCol);
            const std::string full = T(i == 0 ? S_DEVICE_KB : S_DEVICE_PAD);
            const std::string shown = CutText(full, std::max(1.0f, cardW - 12.0f * scale_), font, fs * 0.94f);
            const float tw = TxtWidth(shown, font, fs * 0.94f);
            dl->AddText(font, fs * 0.94f, ImVec2(p.x + (cardW - tw) * 0.5f, p.y + cardH - 24.0f * scale_),
                        ColA(selected ? kTextBright : kText, alpha), shown.c_str());
            if (selected) {
                const ImVec2 tc(p2.x - 13.0f * scale_, p.y + 13.0f * scale_);
                DrawTick(dl, tc, 8.0f * scale_, alpha);
            }
            if (clicked) {
                cfg.tutorialDevice = i;
                SwitchBindProfile(cfg, i == 0 ? 0 : (cfg.padLayout == 1 ? 2 : 1));
                out.setupClick = true;
            }
            if (shown != full && hovered) ImGui::SetTooltip("%s", full.c_str());
        }
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        if (cfg.tutorialDevice == 1) {
            // Pad type: PS5 or Xbox. Two compact cards with the pad icon.
            const float padH = 38.0f * scale_;
            for (int i = 0; i < 2; ++i) {
                if (i == 1) ImGui::SameLine(0.0f, gap);
                const int profile = i == 0 ? 1 : 2;
                const bool selected = cfg.activeBindProfile == profile;
                const ImVec2 p = ImGui::GetCursorScreenPos();
                ImGui::PushID(400 + i);
                ImGui::SetNextItemAllowOverlap();
                ImGui::InvisibleButton("##padcard", ImVec2(cardW, padH));
                const bool hovered = ImGui::IsItemHovered();
                const bool clicked = ImGui::IsItemClicked();
                ImGui::PopID();
                if (hovered) buttonHovered = true;
                const ImVec2 p2(p.x + cardW, p.y + padH);
                dl->AddRectFilled(p, p2, ColA(selected ? kAccentBg : (hovered ? kSurfaceHover : kSurfaceHi), alpha), 8.0f * scale_);
                dl->AddRect(p, p2, ColA(selected ? kAccent : (hovered ? kBorderHi : kBorder), alpha), 8.0f * scale_, 0,
                            selected ? 1.5f * scale_ : 1.0f * scale_);
                DrawGamepadIcon(dl, ImVec2(p.x + 26.0f * scale_, p.y + padH * 0.5f), 0.72f * scale_, ColA(kText, alpha));
                const std::string full = T(i == 0 ? S_PRESET_PS5 : S_PRESET_XBOX);
                const std::string shown =
                    CutText(full, std::max(1.0f, cardW - 58.0f * scale_), font, fs * 0.94f);
                dl->AddText(font, fs * 0.94f, ImVec2(p.x + 46.0f * scale_, p.y + (padH - fs * 0.94f) * 0.5f),
                            ColA(selected ? kTextBright : kText, alpha), shown.c_str());
                if (clicked) {
                    cfg.padLayout = i == 0 ? 0 : 1;
                    SwitchBindProfile(cfg, profile);
                    out.setupClick = true;
                }
                if (shown != full && hovered) ImGui::SetTooltip("%s", full.c_str());
            }
            ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
            VigemEnsurePlugged();
            const bool driverReady = VigemDriverPresent();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
            if (driverReady) {
                ImGui::TextColored(ImVec4(0.42f, 0.82f, 0.50f, 1.0f), "%s", T(S_VIGEM_OK));
            } else {
                ImGui::TextColored(kWarn, "%s", T(S_TUT_DRIVER_PROMPT));
                ImGui::TextColored(kMuted, "%s", T(S_VIGEM_MISSING));
            }
            ImGui::PopTextWrapPos();
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        }
        DrawKeybindRow(cfg, T(S_SHOOT_KEY), cfg.shootKey, 0, false, in);
        DrawKeybindRow(cfg, T(S_WALL_KEY), cfg.wallKey, 1, false, in);
        DrawKeybindRow(cfg, T(S_PLACE_KEY), cfg.placeKey, 2, false, in);
        DrawKeybindRow(cfg, T(S_PUMP_KEY), cfg.pumpKey, 3, false, in);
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
        drawTitleAndBody(titleId, bodyId, true);
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        const float maxPicH = std::max(60.0f * scale_, contentBottom - cp.y);
        const int srcW = images_.Width(picIndex);
        const int srcH = images_.Height(picIndex);
        if (srcW > 0 && srcH > 0) {
            const float aspect = static_cast<float>(srcW) / static_cast<float>(srcH);
            float pw = innerW;
            float ph = pw / aspect;
            if (ph > maxPicH) {
                ph = maxPicH;
                pw = ph * aspect;
            }
            const float px = innerStart.x + (innerW - pw) * 0.5f;
            const ImVec2 drawn = images_.Draw(dl, picIndex, ImVec2(px, cp.y), ImVec2(innerW, maxPicH), 8.0f * scale_);
            if (drawn.x > 1.0f && drawn.y > 1.0f) {
                dl->AddRect(ImVec2(px, cp.y), ImVec2(px + drawn.x, cp.y + drawn.y), ColA(kBorder, alpha), 8.0f * scale_,
                            0, 1.0f);
            }
        }
    } else if (TutorialIsScanStep(step)) {
        drawTitleAndBody(S_TUT_SCAN_TITLE, S_TUT_SCAN_BODY, true);
        // Big centred status line: press key, analyzing, not found, done.
        const float midY = contentTop + (contentBottom - contentTop) * 0.52f;
        const float bigFs = baseFs * 1.5f;
        const float tickR = 16.0f * scale_;
        std::string text;
        ImVec4 colour = kTextBright;
        bool tick = false;
        if (in.setupStatus == 1) {
            text = T(S_TUT_ANALYZING);
            colour = kAccent;
        } else if (in.setupStatus == 2) {
            text = T(step == kTutorialFullScan ? S_TUT_HALFWAY : S_TUT_ALL_SET);
            colour = ImVec4(0.42f, 0.82f, 0.50f, 1.0f);
            tick = true;
        } else if (in.setupStatus == 3) {
            text = T(S_TUT_NOT_FOUND);
            colour = kWarn;
        } else {
            text = T(cfg.tutorialDevice == 1 ? S_TUT_SCAN_KEY_PAD : S_TUT_SCAN_KEY_KB);
            colour = kAccent;
        }
        const float availTextW = innerW - (tick ? tickR * 2.0f + 12.0f * scale_ : 0.0f);
        const float shownFs = std::min(bigFs, std::max(fs, bigFs * (availTextW / std::max(1.0f, TxtWidth(text, font, bigFs)))));
        const std::string shown = CutText(text, availTextW, font, shownFs);
        const float tw = TxtWidth(shown, font, shownFs);
        const float groupW = (tick ? tickR * 2.0f + 12.0f * scale_ : 0.0f) + tw;
        const float gx = innerStart.x + (innerW - groupW) * 0.5f;
        const float ty = midY - shownFs * 0.5f;
        if (tick) DrawTick(dl, ImVec2(gx + tickR, midY), tickR, alpha);
        dl->AddText(font, shownFs, ImVec2(gx + (tick ? tickR * 2.0f + 12.0f * scale_ : 0.0f), ty), ColA(colour, alpha),
                    shown.c_str());
    } else {
        // Done page: big green tick, "All set!" and the short summary. The app
        // applies the settings and closes this card by itself.
        const float checkR = 24.0f * scale_;
        DrawTick(dl, ImVec2(innerStart.x + innerW * 0.5f, contentTop + 44.0f * scale_), checkR, alpha);
        const float doneFs = baseFs * 1.6f;
        const std::string doneTitle = CutText(T(S_TUT_DONE_TITLE), innerW, font, doneFs);
        const float dw = TxtWidth(doneTitle, font, doneFs);
        dl->AddText(font, doneFs, ImVec2(innerStart.x + (innerW - dw) * 0.5f, contentTop + 78.0f * scale_),
                    ColA(kTextBright, alpha), doneTitle.c_str());
        ImGui::SetCursorScreenPos(ImVec2(innerStart.x, contentTop + 78.0f * scale_ + doneFs + 14.0f * scale_));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted(T(S_TUT_DONE_BODY));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }
    ImGui::PopStyleVar(); // Alpha

    if (dragHovered && !buttonHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

} // namespace pm
