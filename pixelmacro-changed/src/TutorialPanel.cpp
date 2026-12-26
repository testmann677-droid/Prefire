#include "GUI.h"

#include "GuiStyle.h"
#include "I18n.h"
#include "ViGEmOut.h"
#include "imgui.h"

#include <algorithm>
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
} // namespace

// Tutorial card: congratulation card, language, device/driver prompt, keybinds,
// then the three picture steps with the scan key. A smooth progress bar shows
// the place in the tutorial and every step slides in with a short fade.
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
    const double now = ImGui::GetTime();
    const float dt = static_cast<float>(std::clamp(now - setupLastTime_, 0.0, 0.1));
    setupLastTime_ = now;
    if (step != setupShownStep_) {
        setupShownStep_ = step;
        setupStepStart_ = now;
    }
    const float slide = static_cast<float>(
        std::clamp((now - setupStepStart_) / static_cast<double>(kTutorialStepSeconds), 0.0, 1.0));
    const float alpha = std::clamp(slide, 0.0f, 1.0f);
    const float slideOff = (1.0f - slide) * 12.0f * scale_;
    const bool scanStep = step == kTutorialDetect || step == kTutorialResult;
    const bool stepDone = in.setupStatus == 2;
    const float footerTop = winPos.y + winSize.y - pad - 32.0f * scale_ - 10.0f * scale_;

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
        const std::string title = CutText(titleFull, innerW - 96.0f * scale_, font, fs);
        dl->AddText(font, fs, ImVec2(p.x + 16.0f * scale_, p.y + (headerH - fs) * 0.5f),
                    ImGui::GetColorU32(kText), title.c_str());
        const std::string stepText = FmtInt2(S_STEP_OF, step + 1, kTutorialSteps);
        const float stepFs = fs * 1.12f;
        const float sw = font->CalcTextSizeA(stepFs, FLT_MAX, 0.0f, stepText.c_str()).x;
        dl->AddText(font, stepFs, ImVec2(p.x + innerW - sw, p.y + (headerH - stepFs) * 0.5f),
                    ImGui::GetColorU32(kText), stepText.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + headerH + 6.0f * scale_));
    }

    // Progress bar: one rounded segment per step, filled smoothly.
    {
        const ImVec2 barPos = ImGui::GetCursorScreenPos();
        const float barH = 7.0f * scale_;
        const float gap = 5.0f * scale_;
        const float segW = std::max(
            4.0f * scale_,
            (innerW - gap * static_cast<float>(kTutorialSteps - 1)) / static_cast<float>(kTutorialSteps));
        const float target =
            (static_cast<float>(step) + (stepDone ? 1.0f : 0.45f)) / static_cast<float>(kTutorialSteps);
        setupBar_ = AnimApproach(setupBar_, target, dt, 0.28f);
        for (int i = 0; i < kTutorialSteps; ++i) {
            const ImVec2 a(barPos.x + static_cast<float>(i) * (segW + gap), barPos.y);
            const ImVec2 b(a.x + segW, a.y + barH);
            dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(0.205f, 0.225f, 0.265f, 1.0f)), barH * 0.5f);
            const float segStart = static_cast<float>(i) / static_cast<float>(kTutorialSteps);
            const float fill =
                std::clamp((setupBar_ - segStart) * static_cast<float>(kTutorialSteps), 0.0f, 1.0f);
            if (fill > 0.01f) {
                dl->AddRectFilled(a, ImVec2(a.x + std::max(barH, segW * fill), b.y), ImGui::GetColorU32(kAccent),
                                  barH * 0.5f);
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(barPos.x, barPos.y + barH + 12.0f * scale_));
    }

    // Step title and short body text.
    Str titleId = S_TUT_CONGRATS_TITLE;
    Str bodyId = S_TUT_CONGRATS_BODY;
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
    case kTutorialBuild:
        titleId = S_TUT_BUILD_TITLE;
        bodyId = S_TUT_BUILD_BODY;
        break;
    case kTutorialDetect:
        titleId = S_TUT_FULL_TITLE;
        bodyId = S_TUT_FULL_BODY;
        break;
    case kTutorialResult:
        titleId = S_TUT_HALF_TITLE;
        bodyId = S_TUT_HALF_BODY;
        break;
    case kTutorialIntro:
    default:
        titleId = S_TUT_CONGRATS_TITLE;
        bodyId = S_TUT_CONGRATS_BODY;
        break;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float titleFs = baseFs * 1.34f;
        const std::string titleFull = T(titleId);
        const std::string title = CutText(titleFull, innerW, font, titleFs);
        dl->AddText(font, titleFs, ImVec2(p.x, p.y + slideOff), ColA(kText, alpha), title.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + titleFs + 8.0f * scale_ + slideOff));
    }
    if (hasBody) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted(T(bodyId));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }

    if (step == kTutorialIntro) {
        // Congratulations card: green check mark and the key time left.
        ImGui::Dummy(ImVec2(0.0f, 8.0f * scale_));
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        const float r = 20.0f * scale_;
        const float cy = cp.y + r;
        dl->AddCircleFilled(ImVec2(cp.x + r, cy), r, ColA(ImVec4(0.42f, 0.82f, 0.50f, 1.0f), alpha));
        const ImU32 tick = ColA(ImVec4(0.05f, 0.10f, 0.06f, 1.0f), alpha);
        dl->AddLine(ImVec2(cp.x + r - 9.0f * scale_, cy + 0.5f * scale_),
                    ImVec2(cp.x + r - 3.0f * scale_, cy + 7.0f * scale_), tick, 3.2f * scale_);
        dl->AddLine(ImVec2(cp.x + r - 3.0f * scale_, cy + 7.0f * scale_),
                    ImVec2(cp.x + r + 9.5f * scale_, cy - 7.0f * scale_), tick, 3.2f * scale_);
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
        const float tx = cp.x + r * 2.0f + 12.0f * scale_;
        const std::string bigShown =
            CutText(timeText, std::max(1.0f, innerW - (tx - cp.x)), font, bigFs);
        dl->AddText(font, bigFs, ImVec2(tx, cy - bigFs * 0.5f), ColA(kText, alpha),
                    bigShown.c_str());
        ImGui::SetCursorScreenPos(ImVec2(cp.x, cp.y + r * 2.0f + 10.0f * scale_));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted(T(S_TUTORIAL_INTRO_BODY));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    } else if (step == kTutorialLanguage) {
        // Seven languages, two columns.
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        const float gap = 8.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap) * 0.5f);
        const float btnH = 38.0f * scale_;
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
            }
            if (selected) PopAccentButton();
            ImGui::PopID();
            if (ImGui::IsItemHovered()) buttonHovered = true;
            if (shown != full && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", full.c_str());
        }
    } else if (step == kTutorialKeybinds) {
        // Device question: keyboard and mouse or controller, then pad type,
        // the virtual pad driver prompt and the matching keybind rows.
        const float gap = 8.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap) * 0.5f);
        const float btnH = 32.0f * scale_;
        for (int i = 0; i < 2; ++i) {
            if (i == 1) ImGui::SameLine(0.0f, gap);
            const bool selected = cfg.tutorialDevice == i;
            const std::string full = T(i == 0 ? S_DEVICE_KB : S_DEVICE_PAD);
            const std::string shown = CutText(full, std::max(1.0f, btnW - 14.0f * scale_), font, fs);
            ImGui::PushID(100 + i);
            if (selected) PushAccentButton();
            if (ImGui::Button(shown.c_str(), ImVec2(btnW, btnH))) {
                cfg.tutorialDevice = i;
                SwitchBindProfile(cfg, i == 0 ? 0 : (cfg.padLayout == 1 ? 2 : 1));
            }
            if (selected) PopAccentButton();
            ImGui::PopID();
            if (ImGui::IsItemHovered()) buttonHovered = true;
            if (shown != full && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", full.c_str());
        }
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        if (cfg.tutorialDevice == 1) {
            // Pad type: PS5 or Xbox names.
            const float padH = 28.0f * scale_;
            for (int i = 0; i < 2; ++i) {
                if (i == 1) ImGui::SameLine(0.0f, gap);
                const int profile = i == 0 ? 1 : 2;
                const bool selected = cfg.activeBindProfile == profile;
                const std::string full = T(i == 0 ? S_PRESET_PS5 : S_PRESET_XBOX);
                const std::string shown = CutText(full, std::max(1.0f, btnW - 14.0f * scale_), font, fs);
                ImGui::PushID(200 + i);
                if (selected) PushAccentButton();
                if (ImGui::Button(shown.c_str(), ImVec2(btnW, padH))) {
                    cfg.padLayout = i == 0 ? 0 : 1;
                    SwitchBindProfile(cfg, profile);
                }
                if (selected) PopAccentButton();
                ImGui::PopID();
                if (ImGui::IsItemHovered()) buttonHovered = true;
                if (shown != full && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", full.c_str());
            }
            ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
            // Driver install prompt right where the controller is chosen.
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
    } else {
        // Picture steps: 1 = two walls, 2 = full health wall, 3 = damaged wall.
        const int picIndex =
            step == kTutorialBuild ? kPicStep1 : (step == kTutorialDetect ? kPicStep2 : kPicStep3);
        const float statusReserve = scanStep ? 62.0f * scale_ : 6.0f * scale_;
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        const float maxPicH = std::max(60.0f * scale_, footerTop - statusReserve - cp.y - 8.0f * scale_);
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
            const float px = cp.x + (innerW - pw) * 0.5f;
            const ImVec2 drawn = images_.Draw(dl, picIndex, ImVec2(px, cp.y), ImVec2(innerW, maxPicH), 8.0f * scale_);
            if (drawn.x > 1.0f && drawn.y > 1.0f) {
                dl->AddRect(ImVec2(px, cp.y), ImVec2(px + drawn.x, cp.y + drawn.y), ImGui::GetColorU32(kBorder),
                            8.0f * scale_, 0, 1.0f);
                ImGui::SetCursorScreenPos(ImVec2(cp.x, cp.y + drawn.y + 8.0f * scale_));
            } else {
                ImGui::SetCursorScreenPos(ImVec2(cp.x, cp.y + maxPicH));
            }
        } else {
            ImGui::SetCursorScreenPos(ImVec2(cp.x, cp.y + maxPicH));
        }
        if (scanStep) {
            // Status line: press key, analyzing, done (halfway / all set) or
            // not found. A colour value is never shown.
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            const float stFs = baseFs * 1.12f;
            const bool padDevice = cfg.tutorialDevice == 1;
            Str stId = padDevice ? S_TUT_SCAN_KEY_PAD : S_TUT_SCAN_KEY_KB;
            ImVec4 stCol = kText;
            bool drawTick = false;
            if (in.setupStatus == 1) {
                stId = S_TUT_ANALYZING;
                stCol = kAccent;
            } else if (in.setupStatus == 2) {
                stId = step == kTutorialResult ? S_TUT_ALL_SET : S_TUT_HALFWAY;
                stCol = ImVec4(0.42f, 0.82f, 0.50f, 1.0f);
                drawTick = true;
            } else if (in.setupStatus == 3) {
                stId = S_TUT_NOT_FOUND;
                stCol = kWarn;
            }
            float tx = sp.x;
            if (drawTick) {
                const float r = 9.0f * scale_;
                const float cy = sp.y + stFs * 0.5f;
                dl->AddCircleFilled(ImVec2(sp.x + r, cy), r,
                                    ColA(ImVec4(0.42f, 0.82f, 0.50f, 1.0f), alpha));
                const ImU32 tick = ColA(ImVec4(0.05f, 0.10f, 0.06f, 1.0f), alpha);
                dl->AddLine(ImVec2(sp.x + r - 4.5f * scale_, cy + 0.5f * scale_),
                            ImVec2(sp.x + r - 1.0f * scale_, cy + 4.0f * scale_), tick, 2.2f * scale_);
                dl->AddLine(ImVec2(sp.x + r - 1.0f * scale_, cy + 4.0f * scale_),
                            ImVec2(sp.x + r + 5.0f * scale_, cy - 3.5f * scale_), tick, 2.2f * scale_);
                tx = sp.x + r * 2.0f + 8.0f * scale_;
            }
            const std::string stText =
                CutText(T(stId), std::max(1.0f, innerW - (tx - sp.x)), font, stFs);
            dl->AddText(font, stFs, ImVec2(tx, sp.y), ColA(stCol, alpha), stText.c_str());
            ImGui::SetCursorScreenPos(ImVec2(sp.x, sp.y + stFs + 6.0f * scale_));
            if (in.setupStatus == 2 && step == kTutorialDetect) {
                const float hintFs = fs * 0.92f;
                const ImVec2 hp = ImGui::GetCursorScreenPos();
                const std::string hint = CutText(T(S_TUT_RESCAN_KEY), innerW, font, hintFs);
                dl->AddText(font, hintFs, hp, ColA(kMuted, alpha), hint.c_str());
                ImGui::SetCursorScreenPos(ImVec2(hp.x, hp.y + hintFs + 4.0f * scale_));
            }
        }
    }
    ImGui::PopStyleVar(); // Alpha

    // Footer: Back, Replay tutorial, Skip and Next (Finish on the last step).
    {
        const float btnH = 32.0f * scale_;
        const float gap = 6.0f * scale_;
        const float btnW = std::max(1.0f, (innerW - gap * 3.0f) / 4.0f);
        const float y = winPos.y + winSize.y - pad - btnH;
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
            {S_SETUP_SKIP, false, false, 2},
            {step == kTutorialResult ? S_TUTORIAL_FINISH : S_SETUP_NEXT, true, false, 3},
        };
        for (int i = 0; i < 4; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, gap);
            const std::string full = T(btns[i].id);
            const std::string shown = CutText(full, std::max(1.0f, btnW - 8.0f * scale_), font, fs);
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

} // namespace pm
