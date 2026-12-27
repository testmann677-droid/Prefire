#pragma once

#include "GUI.h"
#include "Icons.h"
#include "I18n.h"
#include "KeyUtils.h"
#include "Types.h"
#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>

namespace pm {
namespace gui {

// Monochrome theme: black and dark grey only. The "accent" is a soft light
// grey, never blue, so the whole app stays neutral.
const ImVec4 kAccent(0.88f, 0.88f, 0.88f, 1.0f);
const ImVec4 kAccentDim(0.42f, 0.42f, 0.42f, 1.0f);
const ImVec4 kText(0.90f, 0.90f, 0.90f, 1.0f);
const ImVec4 kMuted(0.62f, 0.62f, 0.62f, 1.0f);
const ImVec4 kDim(0.43f, 0.43f, 0.43f, 1.0f);
// Content cards sit near-black on a dark grey window background.
const ImVec4 kSurface(0.030f, 0.030f, 0.030f, 1.0f);
const ImVec4 kSurfaceHi(0.078f, 0.078f, 0.078f, 1.0f);
const ImVec4 kSurfaceHover(0.125f, 0.125f, 0.125f, 1.0f);
// Open tab header: clearly lighter than the closed tabs.
const ImVec4 kTabActive(0.170f, 0.170f, 0.170f, 1.0f);
const ImVec4 kTextBright(0.97f, 0.97f, 0.97f, 1.0f);
const ImVec4 kBorder(0.155f, 0.155f, 0.155f, 1.0f);
const ImVec4 kBorderHi(0.300f, 0.300f, 0.300f, 1.0f);
const ImVec4 kWarn(0.80f, 0.68f, 0.42f, 1.0f);
const ImVec4 kBad(0.80f, 0.45f, 0.45f, 1.0f);
const ImVec4 kAccentBg(0.130f, 0.130f, 0.130f, 1.0f);
const ImVec4 kAccentBgHi(0.210f, 0.210f, 0.210f, 1.0f);

inline ImVec4 BlendCol(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

inline std::string Fmt1(Str id, const std::string& a) {
    char buffer[1024]{};
    std::snprintf(buffer, sizeof(buffer), T(id), a.c_str());
    return buffer;
}

inline std::string Fmt2(Str id, const std::string& a, const std::string& b) {
    char buffer[1024]{};
    std::snprintf(buffer, sizeof(buffer), T(id), a.c_str(), b.c_str());
    return buffer;
}

inline std::string FmtInt2(Str id, int a, int b) {
    char buffer[256]{};
    std::snprintf(buffer, sizeof(buffer), T(id), a, b);
    return buffer;
}

inline std::string KeyName(UINT vk) {
    if (vk == 0) return T(S_NOT_SET_KEY);
    return BindName(vk);
}

inline std::string Ago(double seconds) {
    char buffer[48]{};
    if (seconds < 1.0) {
        std::snprintf(buffer, sizeof(buffer), "%.0f ms", seconds * 1000.0);
    } else if (seconds < 60.0) {
        std::snprintf(buffer, sizeof(buffer), "%.1f s", seconds);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.0f min", seconds / 60.0);
    }
    return buffer;
}

inline std::string Clock(double seconds) {
    char buffer[32]{};
    const long long total = static_cast<long long>(std::max(0.0, seconds));
    // Whole minutes only: the key line shows "1 day 23h 58m", no seconds.
    if (total >= 86400) {
        std::snprintf(buffer, sizeof(buffer), "%lldd %lldh %lldm", total / 86400, (total % 86400) / 3600,
                      (total % 3600) / 60);
    } else if (total >= 3600) {
        std::snprintf(buffer, sizeof(buffer), "%lldh %lldm", total / 3600, (total % 3600) / 60);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%lldm", total / 60);
    }
    return buffer;
}

// Shortens text with "..." so it fits in maxWidth pixels at the current font
// size. Keeps UTF-8 code points intact, so translated labels never clip.
inline std::string ElideText(const char* text, float maxWidth) {
    if (!text || !*text) return {};
    if (maxWidth <= 0.0f) return {};
    if (ImGui::CalcTextSize(text).x <= maxWidth) return text;
    const char* ellipsis = "...";
    if (maxWidth <= ImGui::CalcTextSize(ellipsis).x) return {};
    std::string out(text);
    while (!out.empty() && ImGui::CalcTextSize((out + ellipsis).c_str()).x > maxWidth) {
        // Remove one complete UTF-8 code point, not only its last byte.
        unsigned char last = static_cast<unsigned char>(out.back());
        out.pop_back();
        while ((last & 0xC0) == 0x80 && !out.empty()) {
            last = static_cast<unsigned char>(out.back());
            out.pop_back();
        }
    }
    return out.empty() ? std::string() : out + ellipsis;
}

inline void FloatColor(const TargetColor& color, float out[3]) {
    out[0] = static_cast<float>(color.r) / 255.0f;
    out[1] = static_cast<float>(color.g) / 255.0f;
    out[2] = static_cast<float>(color.b) / 255.0f;
}

inline void StoreColor(TargetColor& color, const float in[3]) {
    const auto toByte = [](float value) {
        return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    };
    color.r = toByte(in[0]);
    color.g = toByte(in[1]);
    color.b = toByte(in[2]);
    color.set = true;
}

inline void ResizeBoxAroundCenter(RECT& box, int width, int height) {
    const long long centerX = static_cast<long long>(box.left) + BoxWidth(box) / 2;
    const long long centerY = static_cast<long long>(box.top) + BoxHeight(box) / 2;
    const int w = std::max(1, width);
    const int h = std::max(1, height);
    const int left = static_cast<int>(centerX - w / 2);
    const int top = static_cast<int>(centerY - h / 2);
    box = RECT{left, top, left + w, top + h};
}

// Quiet accent style for the one primary action in a view.
inline void PushAccentButton() {
    ImGui::PushStyleColor(ImGuiCol_Button, kAccentBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentBgHi);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAccentBg);
    ImGui::PushStyleColor(ImGuiCol_Border, kAccentDim);
}

inline void PopAccentButton() { ImGui::PopStyleColor(4); }

// Right-aligned muted text on the current line. If the text does not fit in
// the remaining width it is shortened with "..." instead of running off the
// right edge. Call it after the left-hand item, or at the start of a new row.
inline void RightText(const std::string& text, float pad, const ImVec4& color = kMuted) {
    ImGui::SameLine(0.0f, 0.0f);
    const float right = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - pad;
    const float startX = ImGui::GetCursorPosX();
    const float available = std::max(0.0f, right - startX);
    const std::string shown = ElideText(text.c_str(), available);
    const float tw = ImGui::CalcTextSize(shown.c_str()).x;
    ImGui::SetCursorPosX(std::max(startX, right - tw));
    ImGui::TextColored(color, "%s", shown.c_str());
}

inline void MutedLabel(const char* text) { ImGui::TextColored(kMuted, "%s", text); }

// Label on the left, value on the right, slider below. Every slider shares
// one visible 4 px track and one 14 px round thumb so it reads on the dark
// panel. Returns true when the value changed.
inline bool LabeledSlider(const char* label, const char* id, int* value, int minValue, int maxValue,
                          const std::string& valueText, const ImVec4& labelColor = kMuted,
                          float scale = 1.0f, bool* activeOut = nullptr) {
    const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float valueW = ImGui::CalcTextSize(valueText.c_str()).x;
    const std::string labelShown = ElideText(label, std::max(1.0f, availW - valueW - 8.0f * scale));
    ImGui::TextColored(labelColor, "%s", labelShown.c_str());
    RightText(valueText, 0.0f, kText);
    const float trackH = 4.0f * scale;
    const float thumbR = 7.0f * scale;
    const float h = 20.0f * scale;
    const float pad = thumbR + 1.0f * scale;
    const float trackW = std::max(1.0f, availW - pad * 2.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    ImGui::InvisibleButton("##slider", ImVec2(availW, h));
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImGui::PopID();
    if (activeOut != nullptr) *activeOut = active;
    bool changed = false;
    if (active && maxValue > minValue) {
        const float mx = ImGui::GetIO().MousePos.x;
        const float t = std::clamp((mx - (p.x + pad)) / trackW, 0.0f, 1.0f);
        const int nv = minValue + static_cast<int>(std::lround(t * static_cast<float>(maxValue - minValue)));
        if (nv != *value) {
            *value = nv;
            changed = true;
        }
    }
    const float t = maxValue > minValue
                        ? std::clamp(static_cast<float>(*value - minValue) / static_cast<float>(maxValue - minValue),
                                     0.0f, 1.0f)
                        : 0.0f;
    const float cy = p.y + h * 0.5f;
    const float x0 = p.x + pad;
    const float x1 = x0 + trackW;
    const float fx = x0 + trackW * t;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float tr = trackH * 0.5f;
    dl->AddRectFilled(ImVec2(x0, cy - tr), ImVec2(x1, cy + tr),
                      ImGui::GetColorU32(ImVec4(0.180f, 0.180f, 0.180f, 1.0f)), tr);
    if (fx > x0 + 0.5f) {
        dl->AddRectFilled(ImVec2(x0, cy - tr), ImVec2(fx, cy + tr), ImGui::GetColorU32(kAccentDim), tr);
    }
    const ImVec4 thumbCol = active ? ImVec4(0.98f, 0.98f, 0.98f, 1.0f)
                                   : (hovered ? ImVec4(0.94f, 0.94f, 0.94f, 1.0f) : kAccent);
    dl->AddCircleFilled(ImVec2(fx, cy), thumbR, ImGui::GetColorU32(thumbCol), 24);
    return changed;
}

// Small labels (R/G/B, X/Y/W/H) and compact values (hex, Last Trigger).
// They sit only slightly above body text so fields stay calm and compact.
constexpr float kLabelFontFactor = 1.1f;
constexpr float kValueFontFactor = 1.15f;

inline float LabelBlockHeight(float scale) {
    return ImGui::GetFontSize() * kLabelFontFactor * 0.78f + 4.0f * scale;
}

// Number field with centred text. Step 0 removes the +/- buttons.
inline bool CenteredInputInt(const char* id, int* value, float width, int minValue = -100000,
                             int maxValue = 100000) {
    char buffer[24]{};
    std::snprintf(buffer, sizeof(buffer), "%d", *value);
    const float textW = ImGui::CalcTextSize(buffer).x;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2(std::max(2.0f, (width - textW) * 0.5f), ImGui::GetStyle().FramePadding.y));
    // One field style everywhere: filled rounded box, no outline.
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.110f, 0.110f, 0.110f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, kSurfaceHover);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.180f, 0.180f, 0.180f, 1.0f));
    ImGui::SetNextItemWidth(width);
    const bool changed = ImGui::InputInt(id, value, 0, 0);
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);
    if (changed) *value = std::clamp(*value, minValue, maxValue);
    return changed;
}

// Three equal RGB fields with R, G, B labels above them and centred numbers.
inline bool RgbFields(int rgb[3], float width, float scale) {
    const float gutter = 8.0f * scale;
    const float colW = std::max(40.0f * scale, (width - gutter * 2.0f) / 3.0f);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize() * kLabelFontFactor;
    const float blockH = LabelBlockHeight(scale);
    const char* names[3] = {"R", "G", "B"};
    const char* ids[3] = {"##r", "##g", "##b"};
    for (int i = 0; i < 3; ++i) {
        const float tw = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, names[i]).x;
        dl->AddText(nullptr, fs, ImVec2(start.x + i * (colW + gutter) + (colW - tw) * 0.5f, start.y),
                    ImGui::GetColorU32(kMuted), names[i]);
    }
    bool changed = false;
    for (int i = 0; i < 3; ++i) {
        ImGui::SetCursorScreenPos(ImVec2(start.x + i * (colW + gutter), start.y + blockH));
        ImGui::PushID(i);
        changed |= CenteredInputInt(ids[i], &rgb[i], colW, 0, 255);
        ImGui::PopID();
    }
    const float frameH = ImGui::GetFrameHeight();
    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + blockH + frameH + ImGui::GetStyle().ItemSpacing.y));
    return changed;
}

// Rounded colour swatch plus hex text (normal body grey, 12 px glyphs).
inline void DrawSwatchHex(int r, int g, int b, bool set, float width, float scale,
                          float hexFactor = kValueFontFactor) {
    const float sw = 24.0f * scale;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p1(p.x + sw, p.y + sw);
    if (set) {
        dl->AddRectFilled(p, p1, ImGui::GetColorU32(ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, 1.0f)),
                          6.0f * scale);
    } else {
        dl->AddRectFilled(p, p1, ImGui::GetColorU32(kSurfaceHi), 6.0f * scale);
    }
    dl->AddRect(p, p1, ImGui::GetColorU32(set ? kBorderHi : kBorder), 6.0f * scale, 0, 1.0f);
    if (set) {
        char hex[16]{};
        std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", r, g, b);
        const float fs = ImGui::GetFontSize() * hexFactor;
        dl->AddText(nullptr, fs, ImVec2(p.x + sw + 10.0f * scale, p.y + (sw - fs) * 0.5f + 1.0f * scale),
                    ImGui::GetColorU32(kMuted), hex);
    }
    ImGui::Dummy(ImVec2(width, sw));
}

// Colour swatch button that opens a colour wheel popup (no RGB number fields).
// Draws a full-width rounded row with the swatch, hex text when set and a
// chevron. Returns true when the colour changed. `hasValue` is updated too.
inline bool ColourWheelButton(const char* id, std::uint8_t& r, std::uint8_t& g, std::uint8_t& b, bool& hasValue,
                              float width, float scale, const char* placeholder, bool enabled = true) {
    ImGui::PushID(id);
    const float rowH = 34.0f * scale;
    const float w = std::max(1.0f, width);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec4 fill = enabled ? kSurfaceHi : ImVec4(0.055f, 0.055f, 0.055f, 1.0f);
    const ImVec4 border = kBorder;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rounding = 8.0f * scale;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH), ImGui::GetColorU32(fill), rounding);
    dl->AddRect(p, ImVec2(p.x + w, p.y + rowH), ImGui::GetColorU32(border), rounding, 0, 1.0f);
    const float sw = 18.0f * scale;
    const ImVec2 s0(p.x + 10.0f * scale, p.y + (rowH - sw) * 0.5f);
    if (hasValue) {
        dl->AddRectFilled(s0, ImVec2(s0.x + sw, s0.y + sw), ImGui::GetColorU32(ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, 1.0f)),
                          5.0f * scale);
    } else {
        dl->AddRectFilled(s0, ImVec2(s0.x + sw, s0.y + sw), ImGui::GetColorU32(kSurface), 5.0f * scale);
    }
    dl->AddRect(s0, ImVec2(s0.x + sw, s0.y + sw), ImGui::GetColorU32(kBorderHi), 5.0f * scale, 0, 1.0f);
    char hex[16]{};
    if (hasValue) std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", r, g, b);
    const char* shown = hasValue ? hex : placeholder;
    const ImVec4 textCol = hasValue ? kText : kMuted;
    const float fs = ImGui::GetFontSize();
    const std::string shownText = ElideText(shown, std::max(1.0f, w - sw - 46.0f * scale));
    dl->AddText(ImVec2(std::floor(s0.x + sw + 10.0f * scale),
                        std::floor(p.y + rowH * 0.5f - icons::TextInkMid(shownText.c_str(), fs))),
                ImGui::GetColorU32(textCol), shownText.c_str());
    icons::DrawCentered(dl, icons::kChevronDown, ImVec2(p.x + w - 15.0f * scale, p.y + rowH * 0.5f), 14.0f * scale,
                        ImGui::GetColorU32(kMuted));
    if (enabled) {
        ImGui::SetCursorScreenPos(p);
        ImGui::InvisibleButton("##wheelbtn", ImVec2(w, rowH));
        if (ImGui::IsItemClicked()) ImGui::OpenPopup("##wheelpop");
    } else {
        ImGui::Dummy(ImVec2(w, rowH));
    }
    bool changed = false;
    const ImVec2 popPos(p.x, p.y + rowH + 4.0f * scale);
    ImGui::SetNextWindowPos(popPos);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 8.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 10.0f * scale);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.055f, 0.055f, 0.055f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, kBorderHi);
    if (ImGui::BeginPopup("##wheelpop")) {
        float col[4] = {r / 255.0f, g / 255.0f, b / 255.0f, 1.0f};
        if (!hasValue) { col[0] = 0.85f; col[1] = 0.25f; col[2] = 0.25f; }
        const float pickerW = std::clamp(w - 24.0f * scale, 180.0f * scale, 260.0f * scale);
        ImGui::SetNextItemWidth(pickerW);
        const ImGuiColorEditFlags flags = ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoInputs |
                                          ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoSidePreview |
                                          ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoLabel |
                                          ImGuiColorEditFlags_NoOptions;
        if (ImGui::ColorPicker4("##wheel", col, flags)) {
            r = static_cast<std::uint8_t>(std::lround(std::clamp(col[0], 0.0f, 1.0f) * 255.0f));
            g = static_cast<std::uint8_t>(std::lround(std::clamp(col[1], 0.0f, 1.0f) * 255.0f));
            b = static_cast<std::uint8_t>(std::lround(std::clamp(col[2], 0.0f, 1.0f) * 255.0f));
            hasValue = true;
            changed = true;
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    ImGui::PopID();
    return changed;
}

// Compact stacked choice: label on its own line, then the radio options below.
// Options wrap to a second line when a translated label is too long, so they
// never clip at the right edge. Returns the clicked option index, or -1.
inline int ChoiceRow(const char* rowLabel, const char* opt0, bool selected0, const char* opt1, bool selected1,
                     float scale) {
    const float fs = ImGui::GetFontSize();
    const float itemH = std::max(24.0f * scale, fs + 6.0f * scale);
    const float r = 6.5f * scale;
    const float dotGap = 8.0f * scale;
    const float optGap = 20.0f * scale;
    const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float labelH = fs + 2.0f * scale;
    const std::string labelShown = ElideText(rowLabel, availW);
    dl->AddText(ImVec2(p.x, p.y), ImGui::GetColorU32(kMuted), labelShown.c_str());

    int clicked = -1;
    const char* options[2] = {opt0, opt1};
    const bool selected[2] = {selected0, selected1};
    float x = p.x;
    float y = p.y + labelH;
    for (int i = 0; i < 2; ++i) {
        const float textMaxW = std::max(1.0f, availW - (r * 2.0f + dotGap));
        const std::string optionShown = ElideText(options[i], textMaxW);
        const float tw = ImGui::CalcTextSize(optionShown.c_str()).x;
        const float w = r * 2.0f + dotGap + tw;
        if (x > p.x && x + w > p.x + availW) {
            x = p.x;
            y += itemH + 2.0f * scale;
        }
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushID(i);
        ImGui::InvisibleButton("##choice", ImVec2(std::max(1.0f, w), itemH));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) clicked = i;
        ImGui::PopID();
        const ImVec2 c(x + r, y + itemH * 0.5f);
        const ImU32 ring = ImGui::GetColorU32(selected[i] ? kAccent : (hovered ? kText : kMuted));
        dl->AddCircle(c, r, ring, 24, 1.5f * scale);
        if (selected[i]) dl->AddCircleFilled(c, r * 0.5f, ImGui::GetColorU32(kAccent));
        dl->AddText(ImVec2(x + r * 2.0f + dotGap, y + (itemH - fs) * 0.5f), ImGui::GetColorU32(kText),
                    optionShown.c_str());
        x += w + optGap;
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, y + itemH + ImGui::GetStyle().ItemSpacing.y));
    return clicked;
}

} // namespace gui
} // namespace pm
