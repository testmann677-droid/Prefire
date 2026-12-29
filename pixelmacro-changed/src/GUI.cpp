#include "GUI.h"

#include "Icons.h"
#include "ViGEmOut.h"
#include "GuiStyle.h"
#include "I18n.h"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cfloat>
#include <string>

namespace pm {
namespace {

using namespace gui;

// Hover is decided from the exact current pointer position only. The old
// version interpolated the path from the previous frame and marked every
// widget the pointer crossed as hovered, so hover sounds and animations played
// late, after the pointer had already left the tab. Exact testing keeps sound
// and animation on the widget under the pointer right now.
ImVec2 g_prevMouse(-1.0e9f, -1.0e9f);
struct HoverState {
    bool hovered = false;
    int frame = -1;
};
std::unordered_map<unsigned int, HoverState> g_hoverWas;

bool FastHover(const ImVec2& a, const ImVec2& b) {
    if (ImGui::GetStyle().Alpha < 0.5f) return false;
    const ImVec2 cur = ImGui::GetIO().MousePos;
    return cur.x >= a.x && cur.x <= b.x && cur.y >= a.y && cur.y <= b.y;
}

// One clean hover tick per frame: if two widgets both report a hover start in
// the same frame (layout moved under the pointer), only the first one sounds.
// The edge is stored per widget, so moving fast across a row of tabs plays one
// tick per tab, instantly, and never after the pointer has left.
void EdgeHoverSound(ImGuiID id, bool hovered) {
    if (id == 0) return;
    static int s_lastSoundFrame = -1;
    const int frame = ImGui::GetFrameCount();
    HoverState& st = g_hoverWas[id];
    // A widget that was not drawn in the previous frame (a closed tab, a
    // hidden row) starts fresh, so opening a tab under the pointer plays its
    // hover tick cleanly instead of staying stuck "already hovered".
    const bool was = st.hovered && st.frame >= frame - 1;
    st.hovered = hovered;
    st.frame = frame;
    if (!hovered || was) return;
    if (s_lastSoundFrame == frame) return;
    s_lastSoundFrame = frame;
    PlayUiSound(6);
}

void HoverSoundHere() { EdgeHoverSound(ImGui::GetItemID(), ImGui::IsItemHovered()); }

constexpr float kKeybindRowH = 34.0f; // logical pixels (taller rows)
constexpr float kSectionAnimSeconds = 0.11f;  // quick, smooth tab open/close
constexpr float kSectionScrollSeconds = 0.10f; // quick scroll with the open tab

// Rounded, collapsible section. Height is measured once per language with an
// invisible pass, then the body child slides open/closed to that height.
// The measurement runs at the same inner width as the real child (minus its
// horizontal padding), so wrapped text is never taller when drawn than when
// measured. Cached heights are discarded when the width, language or caller
// revision changes (e.g. a colour gets picked or a warning line appears).
int SectionIconKind(const char* bodyId) {
    if (std::strcmp(bodyId, "##body_colours") == 0) return 1;
    if (std::strcmp(bodyId, "##body_detection") == 0) return 2;
    if (std::strcmp(bodyId, "##body_scanbox") == 0) return 3;
    if (std::strcmp(bodyId, "##body_advanced") == 0) return 4;
    if (std::strcmp(bodyId, "##body_hotkeys") == 0) return 5;
    if (std::strcmp(bodyId, "##body_keybinds") == 0) return 6;
    if (std::strcmp(bodyId, "##body_experimental") == 0) return 7;
    if (std::strcmp(bodyId, "##body_window") == 0) return 8;
    if (std::strcmp(bodyId, "##body_updates") == 0) return 9;
    if (std::strcmp(bodyId, "##body_language") == 0) return 10;
    return 0;
}

// Lucide icon for each section header.
const char* SectionIcon(int kind) {
    switch (kind) {
    case 1: return icons::kPalette;
    case 2: return icons::kCrosshair;
    case 3: return icons::kScan;
    case 4: return icons::kSliders;
    case 5: return icons::kKeyboard;
    case 6: return icons::kKeyboard;
    case 7: return icons::kFlask;
    case 8: return icons::kAppWindow;
    case 9: return icons::kRefresh;
    case 10: return icons::kLanguages;
    default: return nullptr;
    }
}

ImVec4 MixCol(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

ImU32 ColU32(const ImVec4& c, float alpha = 1.0f) {
    return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

float FrameDelta() { return std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f); }

template <typename F>
void DrawSection(SectionUi& s, const char* bodyId, const char* title, bool& open, float scale, F&& draw,
                 unsigned int revision = 0) {
    if (!s.initialized) {
        s.initialized = true;
        s.anim = open ? 1.0f : 0.0f;
        s.animFrom = s.anim;
        s.animTo = s.anim;
        s.animStart = ImGui::GetTime();
        s.height = 0.0f;
        s.width = -1.0f;
        s.lang = -1;
        s.hover = 0.0f;
    }
    const float dt = FrameDelta();
    const float padX = 12.0f * scale;
    const float padY = 11.0f * scale;
    const float rowH = 36.0f * scale;
    const float rowW = ImGui::GetContentRegionAvail().x;
    if (s.lang != static_cast<int>(CurrentLanguage()) || std::fabs(s.width - rowW) > 0.5f ||
        s.revision != revision) {
        s.lang = static_cast<int>(CurrentLanguage());
        s.width = rowW;
        s.revision = revision;
        s.height = 0.0f;
    }

    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(bodyId);
    ImGui::InvisibleButton("##row", ImVec2(rowW, rowH));
    const ImGuiID rowId = ImGui::GetItemID();
    const bool hovered = ImGui::IsItemHovered() || FastHover(p, ImVec2(p.x + rowW, p.y + rowH));
    const bool clicked = ImGui::IsItemClicked();
    ImGui::PopID();
    EdgeHoverSound(rowId, hovered);
    if (clicked) {
        open = !open;
        s.scrollPending = open;
        s.scrollStart = ImGui::GetTime();
        // Start a fresh tween from the current shown height.
        s.animFrom = s.anim;
        s.animTo = open ? 1.0f : 0.0f;
        s.animStart = ImGui::GetTime();
        PlayUiSound(0);
    }
    s.lastOpen = open;
    // Header position in the scroll list's content space. The shared list
    // scroll uses it to bring the section just opened to the top of the list.
    s.headerContentY = (p.y - ImGui::GetWindowPos().y) + ImGui::GetScrollY();
    s.title = title;

    // Hover colour fades in and out fast (55 ms), so a quick sweep across the
    // tabs tracks the pointer without lag or a stuck highlight.
    s.hover = AnimApproach(s.hover, hovered ? 1.0f : 0.0f, dt, 0.055f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rounding = 10.0f * scale;
    const ImVec4 fill = open ? MixCol(kTabActive, kSurfaceHover, s.hover) : MixCol(kSurface, kSurfaceHi, s.hover);
    const ImVec4 line = open ? MixCol(kAccentDim, kAccent, s.hover) : MixCol(kBorder, kBorderHi, s.hover);
    dl->AddRectFilled(p, ImVec2(p.x + rowW, p.y + rowH), ColU32(fill), rounding);
    dl->AddRect(p, ImVec2(p.x + rowW, p.y + rowH), ColU32(line), rounding, 0, 1.0f);

    const float fontH = ImGui::GetFontSize();
    const ImVec4 titleCol = open ? kTextBright : MixCol(kText, kTextBright, s.hover);
    const char* const icon = SectionIcon(SectionIconKind(bodyId));
    const ImVec4 iconCol = open ? kAccent : MixCol(kMuted, kText, s.hover);
    if (icon != nullptr) {
        // Exact ink-box centre on the row's middle line. v1.8.4 moved the
        // icon and the title 2 pixels down. v1.8.5 moves the icon 2 pixels
        // up again (+1); the title stays where it is (+2).
        icons::DrawCentered(dl, icon, ImVec2(p.x + 21.0f * scale, p.y + rowH * 0.5f + 1.0f * scale), 16.0f * scale,
                            ColU32(iconCol));
    }
    const std::string titleShown = ElideText(title, std::max(1.0f, rowW - 62.0f * scale));
    dl->AddText(ImVec2(p.x + 39.0f * scale,
                       std::floor(p.y + rowH * 0.5f + 2.0f * scale - icons::TextInkMid(titleShown.c_str(), fontH))),
                ColU32(titleCol), titleShown.c_str());

    // Chevron on the right: rotates smoothly from ">" to "v" with the section.
    const float cx = p.x + rowW - 16.0f * scale;
    const float cy = p.y + rowH * 0.5f;
    const float a = 3.6f * scale;
    const float ang = std::clamp(s.anim, 0.0f, 1.0f) * 1.5707963f;
    const float ca = std::cos(ang);
    const float sa = std::sin(ang);
    const ImU32 chev = ColU32(MixCol(kMuted, kTextBright, std::max(s.hover, open ? 1.0f : 0.0f)));
    const ImVec2 c0(cx + (-a * 0.5f) * ca - (-a) * sa, cy + (-a * 0.5f) * sa + (-a) * ca);
    const ImVec2 c1(cx + (a * 0.5f) * ca - 0.0f * sa, cy + (a * 0.5f) * sa + 0.0f * ca);
    const ImVec2 c2(cx + (-a * 0.5f) * ca - (a)*sa, cy + (-a * 0.5f) * sa + (a)*ca);
    dl->AddLine(c0, c1, chev, 1.5f * std::max(1.0f, scale * 0.75f));
    dl->AddLine(c1, c2, chev, 1.5f * std::max(1.0f, scale * 0.75f));

    // Time-based tween with a smoothstep curve: the same duration and curve
    // for every section. A click mid-animation starts a new tween from the
    // current shown height, so it never jumps.
    const double now = ImGui::GetTime();
    const float target = open ? 1.0f : 0.0f;
    if (s.animTo != target) {
        s.animFrom = s.anim;
        s.animTo = target;
        s.animStart = now;
    }
    if (s.anim != s.animTo) {
        if (kSectionAnimSeconds <= 0.0f) {
            s.anim = s.animTo;
        } else {
            const float t = std::clamp(static_cast<float>((now - s.animStart) / kSectionAnimSeconds), 0.0f, 1.0f);
            const float ease = t * t * (3.0f - 2.0f * t);
            s.anim = s.animFrom + (s.animTo - s.animFrom) * ease;
            if (t >= 1.0f) s.anim = s.animTo;
        }
    }

    if (s.anim > 0.001f) {
        if (s.height <= 0.0f) {
            const ImVec2 saved = ImGui::GetCursorPos();
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.0f);
            ImGui::BeginDisabled(); // measuring must never steal a click
            ImGui::SetCursorPos(ImVec2(saved.x + padX * 2.0f, saved.y + padY));
            ImGui::BeginGroup();
            draw();
            ImGui::EndGroup();
            // One logical pixel of slack absorbs font-metric rounding so the
            // last row never touches the child's bottom clip edge.
            s.height = std::ceil(ImGui::GetItemRectSize().y) + 1.0f * scale;
            ImGui::EndDisabled();
            ImGui::PopStyleVar();
            ImGui::SetCursorPos(saved);
        }
        // Same gap, padding and rounding for every section body.
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale * s.anim));
        const float childH = (s.height + padY * 2.0f) * s.anim;
        const ImVec2 c0 = ImGui::GetCursorScreenPos();
        ImGui::PushStyleColor(ImGuiCol_ChildBg, kSurface);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f * scale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
        ImGui::BeginChild(bodyId, ImVec2(0.0f, childH), ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, s.anim);
        draw();
        ImGui::PopStyleVar();
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
        ImGui::GetWindowDrawList()->AddRect(c0, ImVec2(c0.x + rowW, c0.y + childH),
                                             ImGui::GetColorU32(kBorder), 10.0f * scale, 0, 1.0f);
    } else {
        s.scrollPending = false;
    }
    // Full height of this row plus its open body, used for the scroll target.
    s.totalH = rowH + (s.height > 0.0f ? 6.0f * scale + (s.height + padY * 2.0f) : 0.0f) * s.anim;
    // Each tab sits 2 logical pixels further apart from the next one.
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f * scale);
}

struct RowCardResult {
    bool clicked = false;
    bool hovered = false;
};

// Full-width row card: label on the left, value on the right. Same surface,
// border, height and rounding as the section rows below it.
RowCardResult DrawRowCard(const char* id, const char* label, const char* value, bool chevron, float scale,
                          const ImVec4& valueColor) {
    const float rowH = 30.0f * scale;
    const float rowW = ImGui::GetContentRegionAvail().x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    ImGui::InvisibleButton("##row", ImVec2(rowW, rowH));
    RowCardResult res;
    res.hovered = ImGui::IsItemHovered() || FastHover(p, ImVec2(p.x + rowW, p.y + rowH));
    res.clicked = ImGui::IsItemClicked();
    EdgeHoverSound(ImGui::GetItemID(), res.hovered);
    if (res.clicked) PlayUiSound(0);
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rounding = 8.0f * scale;
    dl->AddRectFilled(p, ImVec2(p.x + rowW, p.y + rowH),
                      ImGui::GetColorU32(res.hovered ? kSurfaceHover : kSurface), rounding);
    dl->AddRect(p, ImVec2(p.x + rowW, p.y + rowH), ImGui::GetColorU32(res.hovered ? kBorderHi : kBorder),
                rounding, 0, 1.0f);
    const float fontH = ImGui::GetFontSize();
    const float pad = 12.0f * scale;
    const float chevPad = chevron ? 14.0f * scale : 0.0f;
    const std::string valueShown = ElideText(value, std::max(0.0f, rowW * 0.58f - pad));
    const float vw = ImGui::CalcTextSize(valueShown.c_str()).x;
    const float valueX = p.x + rowW - pad - chevPad - vw;
    const std::string labelShown = ElideText(label, std::max(0.0f, valueX - (p.x + pad) - 10.0f * scale));
    const float textY = p.y + rowH * 0.5f - icons::TextInkMid(labelShown.c_str(), fontH);
    dl->AddText(ImVec2(p.x + pad, textY), ImGui::GetColorU32(kText), labelShown.c_str());
    dl->AddText(ImVec2(valueX, textY), ImGui::GetColorU32(valueColor), valueShown.c_str());
    if (chevron) {
        icons::DrawCentered(dl, icons::kChevronDown, ImVec2(p.x + rowW - 16.0f * scale, p.y + rowH * 0.5f),
                            15.0f * scale, ImGui::GetColorU32(kMuted));
    }
    return res;
}

// Checkbox whose label is elided to the available width instead of clipping.
bool CheckboxFit(const char* label, bool* value) {
    const float maxTextW = std::max(
        1.0f, ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x);
    const std::string shown = ElideText(label, maxTextW);
    const bool changed = ImGui::Checkbox(shown.c_str(), value);
    if (shown != label && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", label);
    return changed;
}

// Scan box colour block: one caption line with the live swatch and hex on the
// right, then the R/G/B fields. This keeps the scan box as compact as the
// other sections instead of stacking two full-width swatch lines.
void ScanColourBlock(const char* label, std::uint8_t& r, std::uint8_t& g, std::uint8_t& b, float width,
                     float scale) {
    // Every colour block gets its own ID scope, so the scan box colour and the
    // active scan box colour never collide (the R/G/B fields used the same
    // IDs in both blocks).
    ImGui::PushID(label);
    const float fs = ImGui::GetFontSize();
    const float sw = 18.0f * scale;
    const float lineH = std::max(fs, sw);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float alpha = ImGui::GetStyle().Alpha;
    char hex[16]{};
    std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", r, g, b);
    const float hexFs = fs * 0.95f;
    const float hexW = ImGui::GetFont()->CalcTextSizeA(hexFs, FLT_MAX, 0.0f, hex).x;
    const float swX = p.x + width - sw - hexW - 8.0f * scale;
    const std::string shown = ElideText(label, std::max(1.0f, swX - p.x - 8.0f * scale));
    dl->AddText(ImVec2(p.x, p.y + (lineH - fs) * 0.5f),
                ImGui::GetColorU32(ImVec4(kMuted.x, kMuted.y, kMuted.z, alpha)), shown.c_str());
    const ImVec2 s0(swX, p.y + (lineH - sw) * 0.5f);
    dl->AddRectFilled(s0, ImVec2(s0.x + sw, s0.y + sw),
                      ImGui::GetColorU32(ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, alpha)), 5.0f * scale);
    dl->AddRect(s0, ImVec2(s0.x + sw, s0.y + sw),
                ImGui::GetColorU32(ImVec4(kBorderHi.x, kBorderHi.y, kBorderHi.z, alpha)), 5.0f * scale, 0, 1.0f);
    dl->AddText(nullptr, hexFs, ImVec2(p.x + width - hexW, p.y + (lineH - hexFs) * 0.5f),
                ImGui::GetColorU32(ImVec4(kMuted.x, kMuted.y, kMuted.z, alpha)), hex);
    ImGui::Dummy(ImVec2(width, lineH + 4.0f * scale));
    int rgb[3] = {r, g, b};
    if (RgbFields(rgb, width, scale)) {
        r = static_cast<std::uint8_t>(std::clamp(rgb[0], 0, 255));
        g = static_cast<std::uint8_t>(std::clamp(rgb[1], 0, 255));
        b = static_cast<std::uint8_t>(std::clamp(rgb[2], 0, 255));
    }
    ImGui::PopID();
}

} // namespace

void GUI::Initialize(float scale) { scale_ = scale > 0.0f ? scale : 1.0f; }

void GUI::HoverTick(ImGuiID id, bool hovered) { EdgeHoverSound(id, hovered); }

// Smooth hover value 0..1 for a widget. Stored per ImGui ID so the fade keeps
// running while the pointer moves on or leaves.
float GUI::HoverT(ImGuiID id, bool hovered, float dt, float speed) {
    float& value = hoverAnims_[id];
    // Fast, time-based fade (default 55 ms). A large frame delta jumps straight
    // to the target, so a fast sweep never shows a late or stuck hover.
    const float d = std::clamp(dt, 0.0f, 0.1f);
    value = AnimApproach(value, hovered ? 1.0f : 0.0f, d, speed);
    if (!hovered && d >= speed) value = 0.0f;
    if (value < 0.002f && !hovered) value = 0.0f;
    return value;
}

// One button style for the whole app: rounded card with an optional leading
// and trailing Lucide icon, a soft accent glow on primary buttons and an
// animated hover fade.
// kind: 0 neutral card, 1 accent primary, 2 ghost (quiet link button),
// 3 accent-tinted selected option.
bool GUI::AnimButton(const char* id, const char* label, const char* icon, const char* trailingIcon,
                     const ImVec2& size, int kind, float dt, bool disabled, const char* tooltip,
                     bool* hoveredOut) {
    ImGui::PushID(id);
    const ImGuiID hid = ImGui::GetID("##ab");
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (disabled) ImGui::BeginDisabled();
    ImGui::InvisibleButton("##ab", size);
    const bool hovered = ImGui::IsItemHovered() ||
                         (!disabled && FastHover(p, ImVec2(p.x + size.x, p.y + size.y)));
    const bool held = ImGui::IsItemActive();
    const bool clicked = ImGui::IsItemClicked();
    if (disabled) ImGui::EndDisabled();
    ImGui::PopID();

    if (hoveredOut != nullptr) *hoveredOut = hovered && !disabled;
    EdgeHoverSound(hid, hovered && !disabled);
    if (clicked && !disabled) PlayUiSound(0);
    const float hover = HoverT(hid, hovered && !disabled, dt, 0.055f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    ImVec4 fill, border, text, iconCol;
    switch (kind) {
    case 1:
        fill = MixCol(kAccentBg, kAccentBgHi, hover);
        border = MixCol(kAccentDim, kAccent, hover);
        text = kTextBright;
        iconCol = MixCol(kAccent, kTextBright, hover);
        break;
    case 2:
        fill = ImVec4(kSurfaceHover.x, kSurfaceHover.y, kSurfaceHover.z, hover * 0.85f);
        border = ImVec4(kBorderHi.x, kBorderHi.y, kBorderHi.z, hover);
        text = MixCol(kMuted, kTextBright, hover);
        iconCol = text;
        break;
    case 3:
        fill = MixCol(kAccentBg, kAccentBgHi, hover);
        border = kAccent;
        text = kTextBright;
        iconCol = kAccent;
        break;
    default:
        fill = MixCol(kSurfaceHi, kSurfaceHover, hover);
        border = MixCol(kBorder, kBorderHi, hover);
        text = MixCol(kText, kTextBright, hover);
        iconCol = MixCol(kMuted, kText, hover);
        break;
    }
    if (held) fill = ImVec4(fill.x * 0.92f, fill.y * 0.92f, fill.z * 0.92f, fill.w);
    const float alpha = disabled ? 0.45f : 1.0f;
    const float rounding = 8.0f * scale_;
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ColU32(fill, alpha), rounding);
    dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), ColU32(border, alpha), rounding, 0, 1.0f);

    const bool hasLabel = label != nullptr && label[0] != '\0';
    const float iconSize = 16.0f * scale_;
    const float padX = 12.0f * scale_;
    const float gap = 7.0f * scale_;
    const float labelGap = hasLabel ? gap : 0.0f;
    const float leadW = icon ? icons::Measure(icon, iconSize).x + labelGap : 0.0f;
    const float trailW = trailingIcon ? labelGap + icons::Measure(trailingIcon, iconSize).x : 0.0f;
    const float maxText = std::max(1.0f, size.x - padX * 2.0f - leadW - trailW);
    const std::string shown = hasLabel ? ElideText(label, maxText) : std::string();
    const float tw = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, shown.c_str()).x;
    const float totalW = leadW + tw + trailW;
    // An icon-only button (empty label) centres the icon on the button middle.
    float x = p.x + std::max(hasLabel ? padX : 0.0f, (size.x - totalW) * 0.5f);
    const float cy = p.y + size.y * 0.5f;
    if (icon) {
        // Left-align the ink edge so the icon-to-label gap is exactly `gap`
        // for every icon, whatever its ink width.
        icons::DrawLeft(dl, icon, x, cy, iconSize, ColU32(iconCol, alpha));
        x += leadW;
    }
    // Draw the text so the middle of its ink sits on `cy`, the icon line.
    if (hasLabel) {
        dl->AddText(font, fs, ImVec2(std::floor(x), std::floor(cy - icons::TextInkMid(shown.c_str(), fs))),
                    ColU32(text, alpha), shown.c_str());
    }
    if (trailingIcon) {
        icons::DrawLeft(dl, trailingIcon, x + tw + labelGap, cy, iconSize, ColU32(iconCol, alpha));
    }
    if (hovered && tooltip != nullptr && tooltip[0]) ImGui::SetTooltip("%s", tooltip);
    return clicked && !disabled;
}

void GUI::ResetGate() {
    keyInput_[0] = '\0';
    keyFocus_ = true;
}

// Moves the OS window with the mouse from a header drag handle. The window
// follows the cursor, so ImGui's window-relative mouse coordinates stay near
// the click point while dragging. Read the real cursor position and the
// physical button state instead: that keeps the drag smooth and makes it stop
// as soon as the mouse button is released.
void GUI::DragWindow(const GuiInputs& in, bool activated, int* savedX, int* savedY) {
    if (!in.hwnd) {
        dragging_ = false;
        return;
    }
    if (activated && ImGui::IsMouseDown(0)) {
        POINT cursor{};
        RECT windowRect{};
        if (GetCursorPos(&cursor) && GetWindowRect(in.hwnd, &windowRect)) {
            dragCursor_ = cursor;
            dragWindow_ = windowRect;
            dragging_ = true;
            SetCapture(in.hwnd);
        }
    }
    if (!dragging_) return;
    if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0 || !IsWindow(in.hwnd)) {
        dragging_ = false;
        if (IsWindow(in.hwnd) && GetCapture() == in.hwnd) ReleaseCapture();
        return;
    }
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    int x = static_cast<int>(dragWindow_.left) + (cursor.x - dragCursor_.x);
    int y = static_cast<int>(dragWindow_.top) + (cursor.y - dragCursor_.y);

    // Keep part of the window on the virtual desktop across all monitors, so
    // it can never be dragged completely out of reach.
    const int w = static_cast<int>(dragWindow_.right - dragWindow_.left);
    const int h = static_cast<int>(dragWindow_.bottom - dragWindow_.top);
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    const int vh = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));
    const int keep = std::min(48, std::max(8, std::min(w, h)));
    x = std::clamp(x, vx - w + keep, vx + vw - keep);
    y = std::clamp(y, vy - h + keep, vy + vh - keep);

    if (savedX) *savedX = x;
    if (savedY) *savedY = y;
    RECT current{};
    if (GetWindowRect(in.hwnd, &current) && current.left == x && current.top == y) return;
    SetWindowPos(in.hwnd, HWND_TOPMOST, x, y, 0, 0,
                 SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void GUI::DrawHeader(const GuiInputs& in, GuiOutputs& out) {
    const float dt = FrameDelta();
    const float height = 32.0f * scale_;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float available = ImGui::GetContentRegionAvail().x;
    const std::string hudLabel = T(S_HUD_BUTTON);
    const std::string exitLabel = T(S_EXIT);
    const float hudWidth = std::max(74.0f * scale_, ImGui::CalcTextSize(hudLabel.c_str()).x + 24.0f * scale_);
    const float exitWidth = std::max(58.0f * scale_, ImGui::CalcTextSize(exitLabel.c_str()).x + 24.0f * scale_);
    const float dragWidth = std::max(80.0f * scale_, available - exitWidth - hudWidth - spacing * 2.0f);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##drag", ImVec2(dragWidth, height));
    DragWindow(in, ImGui::IsItemActivated());

    // App title only (no icon tile): larger, with room to breathe.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float titleFs = ImGui::GetFontSize() * 1.22f;
    const std::string titleShown = ElideText(T(S_APP_TITLE), std::max(1.0f, dragWidth - 8.0f * scale_));
    dl->AddText(ImGui::GetFont(), titleFs,
                ImVec2(std::floor(p.x + 4.0f * scale_), std::floor(p.y + (height - titleFs) * 0.5f)),
                ColU32(kTextBright), titleShown.c_str());

    ImGui::SameLine();
    if (AnimButton("##hudbtn", hudLabel.c_str(), nullptr, nullptr, ImVec2(hudWidth, height), 0, dt)) {
        out.toggleHud = true;
    }
    ImGui::SameLine();
    if (AnimButton("##exitbtn", exitLabel.c_str(), nullptr, nullptr, ImVec2(exitWidth, height), 0, dt)) {
        out.requestExit = true;
    }
}

void GUI::DrawColourSlot(AppConfig& cfg, int slot, float width, GuiOutputs& out, bool showTitle) {
    ImGui::PushID(slot);
    if (showTitle) {
        const std::string titleFull = T(slot == 0 ? S_FULL_HP : S_HALF_HP);
        const std::string title = ElideText(titleFull.c_str(), width);
        ImGui::TextColored(kMuted, "%s", title.c_str());
        if (title != titleFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", titleFull.c_str());
    }
    // v1.7.26: no colour wheel popup here. The set colour is shown as a
    // swatch with its hex value; the screen colour picker is the only control.
    ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
    DrawSwatchHex(cfg.target[slot].set ? cfg.target[slot].r : 0, cfg.target[slot].set ? cfg.target[slot].g : 0,
                  cfg.target[slot].set ? cfg.target[slot].b : 0, cfg.target[slot].set, width, scale_);
    ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
    const UINT pickerKey = slot == 0 ? cfg.hkPick1 : cfg.hkPick2;
    const std::string pickFull = Fmt1(S_PICK_KEY, KeyName(pickerKey));
    const std::string pickShown = ElideText(pickFull.c_str(), std::max(1.0f, width - 14.0f * scale_));
    if (ImGui::Button(pickShown.c_str(), ImVec2(width, 28.0f * scale_))) {
        out.pickColorSlot = slot;
    }
    EdgeHoverSound(ImGui::GetItemID(),
                   ImGui::IsItemHovered() || FastHover(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()));
    if (pickShown != pickFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", pickFull.c_str());
    ImGui::PopID();
}

bool GUI::HandleRecordingMessage(UINT message, WPARAM wParam) {
    if (!recorder_.Active()) return false;
    switch (message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        UINT vk = static_cast<UINT>(wParam);
        if (vk == VK_ESCAPE) {
            recorder_.Cancel();
            recordingSlot_ = -1;
            return true;
        }
        // Left and right modifiers share one message code. Pick the side that
        // is physically down so both can be bound separately.
        if (vk == VK_SHIFT) vk = (GetAsyncKeyState(VK_RSHIFT) & 0x8000) ? VK_RSHIFT : VK_LSHIFT;
        else if (vk == VK_CONTROL) vk = (GetAsyncKeyState(VK_RCONTROL) & 0x8000) ? VK_RCONTROL : VK_LCONTROL;
        else if (vk == VK_MENU) vk = (GetAsyncKeyState(VK_RMENU) & 0x8000) ? VK_RMENU : VK_LMENU;
        recorder_.Push(vk);
        return true;
    }
    case WM_KEYUP:
    case WM_SYSKEYUP:
        return true;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        recorder_.Push(VK_LBUTTON);
        return true;
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
        recorder_.Push(VK_RBUTTON);
        return true;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONDBLCLK:
        recorder_.Push(VK_MBUTTON);
        return true;
    case WM_XBUTTONDOWN:
    case WM_XBUTTONDBLCLK:
        recorder_.Push(GET_XBUTTON_WPARAM(wParam) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2);
        return true;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
    case WM_XBUTTONUP:
        return true;
    default:
        return false;
    }
}

void GUI::PollRecorder(AppConfig& cfg, const GuiInputs& in) {
    (void)in;
    recordTarget_ = &cfg;
    pendingClear_ = false;
    if (!recorder_.Active()) {
        recordingSlot_ = -1;
        return;
    }
    const UINT captured = recorder_.Poll();
    if (captured != 0) AcceptBind(cfg, captured);
    if (!recorder_.Active()) recordingSlot_ = -1;
}

void GUI::FeedRecordedPad(UINT bind) {
    if (!recorder_.Active() || !recordAllowPad_ || !IsPadBind(bind)) return;
    AppConfig* cfg = recordTarget_;
    if (cfg) AcceptBind(*cfg, bind);
}

// One place that validates a captured key/mouse button/controller button and
// writes it into the listening slot. Used by keyboard/mouse capture and by the
// controller button capture from the pad poll.
void GUI::AcceptBind(AppConfig& cfg, UINT captured) {
    const int slot = recordingSlot_;
    if (slot < 0 || captured == 0) return;
    const bool pad = IsPadBind(captured);
    const std::string capturedName = BindName(captured);
    const auto reject = [&](Str message, const std::string& name) {
        char buffer[512]{};
        std::snprintf(buffer, sizeof(buffer), T(message), name.c_str());
        recordWarning_ = buffer;
        recordWarningUntil_ = ImGui::GetTime() + 4.0;
    };
    // A hotkey row that does not accept a pad must not take a controller button.
    if (pad && !recordAllowPad_) {
        reject(S_HOTKEY_ONLY, capturedName);
        recorder_.Cancel();
        return;
    }
    // Keyboard-only rows (hotkeys, Auto Pick trigger) reject mouse buttons.
    if (!pad && recordingKeyboardOnly_ && !IsHotkeyKey(captured)) {
        reject(S_HOTKEY_ONLY, capturedName);
        recorder_.Cancel();
        return;
    }
    const UINT hotkeys[] = {cfg.hkArm, cfg.hkMenu, cfg.hkBox, cfg.hkPick1, cfg.hkPick2,
                            cfg.hkHide, cfg.hkInvis, cfg.hkHudLock, cfg.hkAutoPick};
    const auto usedByHotkey = [&](UINT bind, bool skipAutoPick) {
        for (int i = 0; i < 9; ++i) {
            if (skipAutoPick && i == 8) continue;
            if (hotkeys[i] != 0 && hotkeys[i] == bind) return true;
        }
        return false;
    };
    (void)0;

    if (slot >= 10 && slot <= 18) {
        // Hotkeys: every hotkey accepts a keyboard key, a mouse button or a
        // controller button. A key already used by another hotkey is swapped
        // with this one, so every hotkey always shows the key you just set.
        UINT* const hk[9] = {&cfg.hkArm, &cfg.hkMenu, &cfg.hkBox, &cfg.hkPick1, &cfg.hkPick2,
                             &cfg.hkHide, &cfg.hkInvis, &cfg.hkHudLock, &cfg.hkAutoPick};
        const int myIndex = slot - 10;
        if (usedByHotkey(captured, slot == 18)) {
            for (int i = 0; i < 9; ++i) {
                if (i == myIndex || *hk[i] != captured) continue;
                if (i == 8) continue; // AutoPick keeps its own key
                std::swap(*hk[i], *hk[myIndex]);
                break;
            }
        } else {
            *hk[myIndex] = captured;
        }
        CaptureBindProfile(cfg);
        recorder_.Cancel();
        return;
    }
    if (slot >= 0 && slot <= 5) {
        if (usedByHotkey(captured, false)) {
            reject(S_RESERVED_KEY, capturedName);
        } else if (slot == 0) {
            cfg.shootKey = captured;
        } else if (slot == 1) {
            cfg.wallKey = captured;
        } else if (slot == 2) {
            cfg.placeKey = captured;
        } else if (slot == 3) {
            cfg.pumpKey = captured;
        } else if (slot == 4) {
            cfg.autoShootKey = captured;
        } else if (slot == 5) {
            cfg.autoWallKey = captured;
        }
    } else if (slot >= 19 && slot <= 21) {
        // Memorized build binds (Keybinds tab and Experimental tab): keyboard,
        // mouse or controller button, never a hotkey.
        if (usedByHotkey(captured, false)) {
            reject(S_RESERVED_KEY, capturedName);
        } else if (slot == 19) {
            cfg.stairKey = captured;
        } else if (slot == 20) {
            cfg.coneKey = captured;
        } else if (slot == 21) {
            cfg.floorKey = captured;
        }
    }
    // Keep the active device profile in sync at once, so switching devices
    // captures the fresh binds and never wipes them.
    CaptureBindProfile(cfg);
    recorder_.Cancel();
}

void GUI::DrawKeybindRow(AppConfig& cfg, const char* label, UINT& key, int slot, bool keyboardOnly,
                         const GuiInputs& in, bool allowPad, const char* valueOverride, const char* icon) {
    ImGui::PushID(slot);
    const float rowH = kKeybindRowH * scale_;
    const float avail = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float gap = 8.0f * scale_;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool recording = recorder_.Active() && recordingSlot_ == slot;

    // The button is sized to its widest translated label and stays right
    // aligned. The key name sits right before it; the label elides if needed.
    const std::string recordLabel = T(S_RECORD_KEY);
    const std::string cancelLabel = T(S_CANCEL_ESC);
    const float btnTextW = std::max(ImGui::CalcTextSize(recordLabel.c_str()).x,
                                    ImGui::CalcTextSize(cancelLabel.c_str()).x);
    float btnW = std::max(86.0f * scale_, btnTextW + 16.0f * scale_);
    btnW = std::min(btnW, std::max(48.0f * scale_, avail * 0.62f));
    btnW = std::min(btnW, std::max(1.0f, avail - 1.0f));
    const float leftW = std::max(0.0f, avail - btnW - gap);

    std::string keyText;
    if (recording) {
        if (allowPad) keyText = T(S_PRESS_KEY_PAD);
        else keyText = T(keyboardOnly ? S_PRESS_KEY : S_PRESS_KEY_MOUSE);
    } else if (valueOverride != nullptr) {
        keyText = valueOverride;
    } else {
        keyText = KeyName(key);
    }
    const std::string keyShown = ElideText(keyText.c_str(), std::max(1.0f, leftW * 0.60f));
    const float keyW = ImGui::CalcTextSize(keyShown.c_str()).x;
    const float keyX = p.x + avail - btnW - gap - keyW;
    const float iconW = (icon != nullptr) ? 20.0f * scale_ : 0.0f; // icon column only when an icon is given
    const std::string labelShown = ElideText(label, std::max(0.0f, keyX - p.x - gap - iconW));
    const float textY = p.y + rowH * 0.5f - icons::TextInkMid(labelShown.c_str(), ImGui::GetFontSize());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (icon != nullptr) {
        icons::DrawLeft(dl, icon, p.x + 3.0f * scale_, p.y + rowH * 0.5f, 13.0f * scale_,
                        ImGui::GetColorU32(recording ? kText : kMuted));
    }
    dl->AddText(ImVec2(p.x + iconW, textY), ImGui::GetColorU32(kMuted), labelShown.c_str());
    const bool hasValue = key != 0 || valueOverride != nullptr;
    const ImVec4 keyCol =
        recording ? kAccent : (hasValue ? kText : ImVec4(kMuted.x, kMuted.y, kMuted.z, 0.6f));
    dl->AddText(ImVec2(keyX, textY), ImGui::GetColorU32(keyCol), keyShown.c_str());

    // Reserve the left part of the row, then put the button directly after it.
    ImGui::Dummy(ImVec2(std::max(1.0f, avail - btnW), rowH));
    if (ImGui::IsItemHovered()) {
        if (labelShown != label) ImGui::SetTooltip("%s", label);
        else if (keyShown != keyText) ImGui::SetTooltip("%s", keyText.c_str());
    }
    ImGui::SameLine(0.0f, 0.0f);
    const std::string btnFull = recording ? cancelLabel : recordLabel;
    const std::string btnShown = ElideText(btnFull.c_str(), std::max(1.0f, btnW - 14.0f * scale_));
    if (recording) {
        PushAccentButton();
        if (ImGui::Button(btnShown.c_str(), ImVec2(btnW, rowH))) {
            recorder_.Cancel();
            recordingSlot_ = -1;
        }
        PopAccentButton();
    } else {
        if (ImGui::Button(btnShown.c_str(), ImVec2(btnW, rowH))) {
            recorder_.Cancel();
            pendingClear_ = false;
            recordingSlot_ = slot;
            recordingKeyboardOnly_ = keyboardOnly;
            recordAllowPad_ = allowPad;
            recordTarget_ = &cfg;
            recorder_.Begin(in.hwnd, keyboardOnly);
        }
    }
    EdgeHoverSound(ImGui::GetItemID(),
                   ImGui::IsItemHovered() || FastHover(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()));
    if (btnShown != btnFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", btnFull.c_str());
    ImGui::PopID();
}

// Compact two-box trigger picker: small label above the key name, click the
// box to record a keyboard or mouse key. Used for the Autoshoot pair at the
// top of the menu.
void GUI::DrawTriggerBox(AppConfig& cfg, const char* label, UINT& key, int slot, float width,
                         const GuiInputs& in) {
    (void)cfg;
    ImGui::PushID(slot);
    const float boxH = 44.0f * scale_;
    const float avail = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float w = std::min(width, avail);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool recording = recorder_.Active() && recordingSlot_ == slot;
    // A transparent ImGui button gives the same click-on-release behaviour as
    // the other buttons, so the release is handled before recording starts.
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    const bool clicked = ImGui::Button("##trigger_box", ImVec2(w, boxH));
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();
    const bool hovered = ImGui::IsItemHovered() || FastHover(p, ImVec2(p.x + w, p.y + boxH));
    EdgeHoverSound(ImGui::GetItemID(), hovered);
    if (clicked) {
        if (recording) {
            recorder_.Cancel();
            recordingSlot_ = -1;
        } else {
            recorder_.Cancel();
            pendingClear_ = false;
            recordingSlot_ = slot;
            recordingKeyboardOnly_ = false;
            recordAllowPad_ = true;
            recordTarget_ = &cfg;
            recorder_.Begin(in.hwnd, false);
        }
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rounding = 8.0f * scale_;
    const float hover = HoverT(ImGui::GetID("##trigger_box"), hovered, FrameDelta());
    const ImU32 bg = ColU32(recording ? kAccentBg : MixCol(kSurfaceHi, kSurfaceHover, hover));
    const ImU32 border = ColU32(recording ? kAccentDim : MixCol(kBorder, kBorderHi, hover));
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + boxH), bg, rounding);
    dl->AddRect(p, ImVec2(p.x + w, p.y + boxH), border, rounding, 0, 1.0f);
    ImFont* font = ImGui::GetFont();
    const float pad = 10.0f * scale_;
    const float labelFs = ImGui::GetFontSize() * 0.82f;
    const float keyFs = ImGui::GetFontSize();
    const std::string labelShown = ElideText(label, std::max(1.0f, w - pad * 2.0f));
    dl->AddText(font, labelFs, ImVec2(p.x + pad, p.y + 8.0f * scale_), ImGui::GetColorU32(kMuted),
                labelShown.c_str());
    const std::string keyFull = recording ? std::string(T(S_PRESS_KEY_PAD)) : KeyName(key);
    const std::string keyShown = ElideText(keyFull.c_str(), std::max(1.0f, w - pad * 2.0f));
    const ImU32 keyCol = ImGui::GetColorU32(recording ? kAccent : (key == 0 ? kMuted : kText));
    dl->AddText(font, keyFs, ImVec2(p.x + pad, p.y + boxH - keyFs - 8.0f * scale_), keyCol, keyShown.c_str());
    if (labelShown != label && hovered) ImGui::SetTooltip("%s", label);
    ImGui::PopID();
}

void GUI::DrawHotkeyRow(AppConfig& cfg, const char* label, UINT& key, int slot, const GuiInputs& in,
                        const char* icon) {
    // Every hotkey accepts a keyboard key, a mouse button or a controller
    // button, the same way as the other binds. The icon column is shared with
    // the other keybind rows.
    DrawKeybindRow(cfg, label, key, slot, false, in, true, nullptr, icon);
}

void GUI::DrawResetConfirm(AppConfig& cfg, GuiOutputs& out) {
    if (resetPopupRequested_) {
        ImGui::OpenPopup("##reset_confirm");
        resetPopupRequested_ = false;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f * scale_, 20.0f * scale_));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 10.0f * scale_);
    if (ImGui::BeginPopupModal("##reset_confirm", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoTitleBar)) {
        const std::string confirmLabel = T(S_RESET_CONFIRM);
        const std::string cancelLabel = T(S_CANCEL);
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float btnTextW = std::max(ImGui::CalcTextSize(confirmLabel.c_str()).x,
                                        ImGui::CalcTextSize(cancelLabel.c_str()).x);
        const float dialogW =
            std::max(340.0f * scale_, (btnTextW + 24.0f * scale_) * 2.0f + spacing);
        ImGui::TextColored(kText, "%s", T(S_RESET_TITLE));
        ImGui::Spacing();
        ImGui::Spacing();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + dialogW);
        ImGui::TextColored(kMuted, "%s", T(S_RESET_BODY));
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::Spacing();
        ImGui::Spacing();
        // Two equal buttons fill the dialog width so the row is symmetric.
        // The destructive choice is tinted red so it never looks like Cancel.
        const float resetBtnW = (dialogW - spacing) * 0.5f;
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.36f, 0.13f, 0.13f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.46f, 0.16f, 0.16f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.30f, 0.10f, 0.10f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, kTextBright);
        if (ImGui::Button(confirmLabel.c_str(), ImVec2(resetBtnW, 32.0f * scale_))) {
            const bool setupDone = cfg.setupDone;
            cfg = AppConfig{};
            cfg.setupDone = setupDone;
            SetLanguage(cfg.language);
            for (SectionUi& section : sections_) section = SectionUi{};
            if (recorder_.Active()) recorder_.Cancel();
            recordingSlot_ = -1;
            out.requestReset = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::SameLine();
        if (ImGui::Button(cancelLabel.c_str(), ImVec2(resetBtnW, 32.0f * scale_))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

void GUI::DrawStatusCard(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    const EngineStatus status = in.status ? *in.status : EngineStatus{};
    const bool scanning = in.status && status.scanning;
    const bool armed = in.enabled;
    const float dt = FrameDelta();

    const float padX = 12.0f * scale_;
    const float padY = 12.0f * scale_;
    const float statusH = 22.0f * scale_;
    const float armH = 36.0f * scale_;
    const float triggerBoxH = 46.0f * scale_;
    const float replayH = 32.0f * scale_;
    const float gap = 8.0f * scale_;
    const float spacingY = ImGui::GetStyle().ItemSpacing.y;
    const float extra = std::max(0.0f, gap - spacingY);
    (void)statusH;
    const float cardH = padY * 2.0f + armH + triggerBoxH + replayH + extra * 2.0f +
                        spacingY * 5.0f + 2.0f * scale_;
    const float cardW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 cp = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
    ImGui::BeginChild("##status_card", ImVec2(0.0f, cardH), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* cdl = ImGui::GetWindowDrawList();
    // Slightly lighter card with a soft top sheen and a hairline border.
    const ImVec4 cardTop(0.075f, 0.075f, 0.075f, 1.0f);
    const ImVec4 cardBot(0.040f, 0.040f, 0.040f, 1.0f);
    cdl->AddRectFilledMultiColor(cp, ImVec2(cp.x + cardW, cp.y + cardH), ColU32(cardTop), ColU32(cardTop),
                                 ColU32(cardBot), ColU32(cardBot));
    cdl->AddRect(cp, ImVec2(cp.x + cardW, cp.y + cardH), ColU32(kBorder), 12.0f * scale_, 0, 1.0f);

    // (Top status row removed: no scanner armed/stopped text or box.)
    (void)scanning; (void)status;

    // Row 2: big Arm / Stop button with a play or stop icon.
    {
        const std::string armLabel = armed ? Fmt1(S_ARM_ARMED, KeyName(cfg.hkArm)) : Fmt1(S_ARM_IDLE, KeyName(cfg.hkArm));
        const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        if (AnimButton("##armbtn", armLabel.c_str(), armed ? icons::kStop : icons::kPlay, nullptr,
                       ImVec2(availW, armH), 1, dt)) {
            out.toggleEnabled = true;
        }
        ImGui::Dummy(ImVec2(0.0f, extra));
    }

    // Two equal trigger key boxes side by side directly below Arm / Stop.
    {
        const float boxGap = 8.0f * scale_;
        const float boxW = std::max(1.0f, (ImGui::GetContentRegionAvail().x - boxGap) * 0.5f);
        DrawTriggerBox(cfg, T(S_AUTOSHOOT_KEY), cfg.autoShootKey, 4, boxW, in);
        ImGui::SameLine(0.0f, boxGap);
        DrawTriggerBox(cfg, T(S_AUTOSHOOT_WALL_KEY), cfg.autoWallKey, 5, boxW, in);
    }
    ImGui::Dummy(ImVec2(0.0f, extra));

    // Row 3: Replay setup as a neutral card button with the cap icon.
    {
        const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        if (AnimButton("##replaybtn", T(S_REPLAY_SETUP), icons::kSettings, nullptr, ImVec2(availW, replayH), 0, dt)) {
            setupRequest_ = true;
            PlayUiSound(0);
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void GUI::DrawResizeGrip(AppConfig& cfg, const GuiInputs& in, bool hud) {
    if (!in.hwnd || recorder_.Active()) return;
    if (hud && cfg.hudLocked) return;
    if (!ImGui::IsMouseDown(0)) resizeDragging_ = false;

    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    const float grip = 18.0f * scale_;
    const float edge = 6.0f * scale_;
    const float corner = 16.0f * scale_;
    const float cornerHud = 16.0f * scale_;

    // Invisible resize zones. The HUD has one visible corner grip; the menu
    // has no visible grip at all, only eight invisible edge and corner zones
    // so it can still be resized by dragging any edge or corner.
    struct Zone {
        const char* id;
        float x0, y0, x1, y1;
        int dir;
        const char* cursorId;
    };
    Zone zones[8];
    int zoneCount = 0;
    if (hud) {
        zones[zoneCount++] = {"##grip", ws.x - grip, ws.y - grip, ws.x, ws.y, 2 | 8, "br"};
    } else {
        zones[zoneCount++] = {"##rz_l", 0.0f, corner, edge, ws.y - corner, 1, "l"};
        zones[zoneCount++] = {"##rz_r", ws.x - edge, corner, ws.x, ws.y - corner, 2, "r"};
        zones[zoneCount++] = {"##rz_t", corner, 0.0f, ws.x - corner, edge, 4, "t"};
        zones[zoneCount++] = {"##rz_b", corner, ws.y - edge, ws.x - corner, ws.y, 8, "b"};
        zones[zoneCount++] = {"##rz_tl", 0.0f, 0.0f, corner, edge, 1 | 4, "tl"};
        zones[zoneCount++] = {"##rz_tr", ws.x - corner, 0.0f, ws.x, edge, 2 | 4, "tr"};
        zones[zoneCount++] = {"##rz_bl", 0.0f, ws.y - edge, corner, ws.y, 1 | 8, "bl"};
        zones[zoneCount++] = {"##rz_br", ws.x - corner, ws.y - edge, ws.x, ws.y, 2 | 8, "br"};
        (void)cornerHud;
    }

    bool anyActive = false;
    ImGui::PushID(hud ? "##hud_resize" : "##menu_resize");
    for (int i = 0; i < zoneCount; ++i) {
        const Zone& z = zones[i];
        ImGui::SetCursorScreenPos(ImVec2(wp.x + z.x0, wp.y + z.y0));
        ImGui::SetNextItemAllowOverlap();
        ImGui::PushID(z.id);
        ImGui::InvisibleButton(z.id, ImVec2(std::max(1.0f, z.x1 - z.x0), std::max(1.0f, z.y1 - z.y0)));
        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();
        if (active) anyActive = true;
        if (hovered || active) {
            const int d = z.dir;
            ImGuiMouseCursor cur = ImGuiMouseCursor_ResizeNWSE;
            if (d == 1 || d == 2) cur = ImGuiMouseCursor_ResizeEW;
            else if (d == 4 || d == 8) cur = ImGuiMouseCursor_ResizeNS;
            else if (d == 5 || d == 10) cur = ImGuiMouseCursor_ResizeNWSE;
            else if (d == 6 || d == 9) cur = ImGuiMouseCursor_ResizeNESW;
            ImGui::SetMouseCursor(cur);
        }
        if (ImGui::IsItemActivated()) {
            GetCursorPos(&resizeCursor_);
            resizeHud_ = hud;
            resizeEdge_ = z.dir;
            resizeDragging_ = GetWindowRect(in.hwnd, &resizeStartRect_) != 0;
        }
        ImGui::PopID();
    }
    ImGui::PopID();

    if (resizeDragging_ && ImGui::IsMouseDown(0)) {
        POINT cursor{};
        GetCursorPos(&cursor);
        const int dx = cursor.x - resizeCursor_.x;
        const int dy = cursor.y - resizeCursor_.y;
        const int startW = static_cast<int>(resizeStartRect_.right - resizeStartRect_.left);
        const int startH = static_cast<int>(resizeStartRect_.bottom - resizeStartRect_.top);
        const int minW = resizeHud_ ? std::max<int>(kMinHudW, static_cast<int>(std::lround(kMinHudW * scale_)))
                                    : std::max<int>(kMinPanelW, static_cast<int>(std::lround(kMinPanelW * scale_)));
        const int minH = resizeHud_ ? std::max<int>(kMinHudH, static_cast<int>(std::lround(kMinHudH * scale_)))
                                    : std::max<int>(kMinPanelH, static_cast<int>(std::lround(kMinPanelH * scale_)));
        // Use the work area of the monitor that holds this window so resizing
        // works on a second monitor (including negative coordinates).
        RECT work{};
        HMONITOR monitor = MonitorFromRect(&resizeStartRect_, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (monitor && GetMonitorInfoW(monitor, &info)) {
            work = info.rcWork;
        } else {
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        }
        int left = resizeStartRect_.left;
        int top = resizeStartRect_.top;
        int right = resizeStartRect_.right;
        int bottom = resizeStartRect_.bottom;
        if (resizeEdge_ & 1) left = std::clamp(left + dx, static_cast<int>(work.left), right - minW);
        if (resizeEdge_ & 2) right = std::clamp(right + dx, left + minW, static_cast<int>(work.right));
        if (resizeEdge_ & 4) top = std::clamp(top + dy, static_cast<int>(work.top), bottom - minH);
        if (resizeEdge_ & 8) bottom = std::clamp(bottom + dy, top + minH, static_cast<int>(work.bottom));
        if (!(resizeEdge_ & 1) && !(resizeEdge_ & 2)) { left = resizeStartRect_.left; right = resizeStartRect_.right; }
        if (!(resizeEdge_ & 4) && !(resizeEdge_ & 8)) { top = resizeStartRect_.top; bottom = resizeStartRect_.bottom; }
        const int newW = std::max(1, right - left);
        const int newH = std::max(1, bottom - top);
        if (newW != startW || newH != startH || left != resizeStartRect_.left || top != resizeStartRect_.top) {
            SetWindowPos(in.hwnd, HWND_TOPMOST, left, top, newW, newH, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            if (resizeHud_) {
                cfg.hudW = newW;
                cfg.hudH = newH;
                cfg.hudX = left;
                cfg.hudY = top;
            } else {
                cfg.panelW = newW;
                cfg.panelH = newH;
                cfg.panelX = left;
                cfg.panelY = top;
            }
        }
    }
    if (!anyActive && !ImGui::IsMouseDown(0)) resizeDragging_ = false;

    // Only the HUD keeps the small visual corner lines. The menu shows none.
    if (hud) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 col = ImGui::GetColorU32(resizeDragging_ ? kBorderHi : kMuted);
        const ImVec2 br(wp.x + ws.x - 4.0f * scale_, wp.y + ws.y - 4.0f * scale_);
        for (int i = 0; i < 3; ++i) {
            const float off = static_cast<float>(i + 1) * 4.0f * scale_;
            dl->AddLine(ImVec2(br.x - off, br.y), ImVec2(br.x, br.y - off), col, 1.3f * scale_);
        }
    }
}

void GUI::DrawMenu(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    PollRecorder(cfg, in);

    DrawHeader(in, out);
    // Move the whole menu body down 8 logical pixels below the header.
    {
        const float gap = std::max(0.0f, 8.0f * scale_ - ImGui::GetStyle().ItemSpacing.y);
        ImGui::Dummy(ImVec2(0.0f, gap));
    }
    // Red banner on open when a newer version is available.
    const bool bannerNow = in.updateBanner && in.updateVersion && *in.updateVersion != '\0';
    if (bannerNow && !prevUpdateBanner_) bannerScrollPending_ = true;
    prevUpdateBanner_ = bannerNow;
    if (bannerNow) {
        const float bannerW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const float bannerH = 30.0f * scale_;
        const ImVec2 bp = ImGui::GetCursorScreenPos();
        ImDrawList* bdl = ImGui::GetWindowDrawList();
        bdl->AddRectFilled(bp, ImVec2(bp.x + bannerW, bp.y + bannerH),
                           ImGui::GetColorU32(ImVec4(0.72f, 0.12f, 0.12f, 1.0f)), 8.0f * scale_);
        const std::string bannerText = Fmt1(S_UPDATE_BANNER, in.updateVersion);
        const std::string bannerShown = ElideText(bannerText.c_str(), std::max(1.0f, bannerW - 20.0f * scale_));
        bdl->AddText(ImVec2(bp.x + 10.0f * scale_, bp.y + (bannerH - ImGui::GetFontSize()) * 0.5f),
                     IM_COL32(255, 255, 255, 255), bannerShown.c_str());
        ImGui::Dummy(ImVec2(bannerW, bannerH));
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
    }
    DrawStatusCard(cfg, in, out);

    // Controller driver prompt: shown in red at the top when a controller is
    // selected or a pad button is used as an output and ViGEmBus is missing.
    {
        const bool padInUse = cfg.setupDevice == 1 || IsPadBind(cfg.shootKey) || IsPadBind(cfg.wallKey) ||
                              IsPadBind(cfg.placeKey) || IsPadBind(cfg.pumpKey);
        if (padInUse) {
            VigemEnsurePlugged();
            if (!VigemDriverPresent()) {
                const float bw = std::max(1.0f, ImGui::GetContentRegionAvail().x);
                const float gc = FrameDelta();
                const float textW = std::max(1.0f, bw - 24.0f * scale_);
                const std::string title = T(S_DRIVER_TITLE);
                const std::string body = T(S_DRIVER_BODY);
                const std::string how = T(S_DRIVER_HOWTO);
                const float fs = ImGui::GetFontSize();
                const float wrapW = textW;
                const ImVec2 dp = ImGui::GetCursorScreenPos();
                ImDrawList* ddl = ImGui::GetWindowDrawList();
                // Approximate card height from wrapped text lines + button.
                auto wrappedLines = [&](const std::string& text) {
                    int lines = 1;
                    const char* end = text.c_str() + text.size();
                    const char* cur = text.c_str();
                    while (cur < end) {
                        const char* nx = ImGui::GetFont()->CalcWordWrapPosition(fs, cur, end, wrapW);
                        if (nx <= cur) break;
                        cur = nx;
                        while (cur < end && (*cur == ' ' || *cur == '\n')) ++cur;
                        if (cur < end) ++lines;
                    }
                    return lines;
                };
                const float lineH = ImGui::GetTextLineHeight();
                const int bodyLines = wrappedLines(body) + wrappedLines(how);
                const float titleFs = fs * 1.06f;
                const float textBlockH = titleFs + 6.0f * scale_ + static_cast<float>(bodyLines) * lineH;
                const float btnH = 28.0f * scale_;
                const float cardH = 12.0f * scale_ + textBlockH + 8.0f * scale_ + btnH + 12.0f * scale_;
                ddl->AddRectFilled(dp, ImVec2(dp.x + bw, dp.y + cardH), ImGui::GetColorU32(ImVec4(0.16f, 0.045f, 0.045f, 1.0f)), 10.0f * scale_);
                ddl->AddRect(dp, ImVec2(dp.x + bw, dp.y + cardH), ImGui::GetColorU32(kBad), 10.0f * scale_, 0, 1.0f);
                float ty = dp.y + 12.0f * scale_;
                ddl->AddText(ImGui::GetFont(), titleFs, ImVec2(std::floor(dp.x + 12.0f * scale_), std::floor(ty)),
                             ImGui::GetColorU32(ImVec4(0.95f, 0.62f, 0.62f, 1.0f)), title.c_str(), nullptr, textW);
                ty += titleFs + 6.0f * scale_;
                ddl->AddText(ImGui::GetFont(), fs, ImVec2(std::floor(dp.x + 12.0f * scale_), std::floor(ty)),
                             ImGui::GetColorU32(ImVec4(0.92f, 0.80f, 0.80f, 1.0f)), (body + "\n" + how).c_str(), nullptr, textW);
                ImGui::SetCursorScreenPos(ImVec2(dp.x + 12.0f * scale_, dp.y + 12.0f * scale_ + textBlockH + 8.0f * scale_));
                const float btnW = std::max(1.0f, bw - 24.0f * scale_);
                if (AnimButton("##getdriver", T(S_DRIVER_INSTALL), icons::kDownload, nullptr, ImVec2(btnW, btnH), 1, gc)) {
                    out.openDriverPage = true;
                }
                ImGui::SetCursorScreenPos(ImVec2(dp.x, dp.y + cardH + 6.0f * scale_));
                ImGui::Dummy(ImVec2(bw, 0.0f));
            }
        }
    }

    // One quiet notice line: errors first, then warnings, notice, setup hint.
    std::string notice;
    ImVec4 noticeCol = kWarn;
    const EngineStatus status = in.status ? *in.status : EngineStatus{};
    if (!status.captureError.empty()) {
        notice = std::string("Capture: ") + status.captureError;
        noticeCol = kBad;
    } else if (!status.inputError.empty()) {
        notice = std::string("Input: ") + status.inputError;
        noticeCol = kBad;
    } else if (in.hotkeys && !in.hotkeys->error.empty()) {
        notice = Fmt1(S_HOTKEY_ISSUE, in.hotkeys->error);
        noticeCol = kBad;
    } else if (!recordWarning_.empty() && ImGui::GetTime() < recordWarningUntil_) {
        notice = recordWarning_;
        noticeCol = kWarn;
    } else if (in.notice && *in.notice) {
        notice = in.notice;
        noticeCol = kMuted;
    } else if (!cfg.target[0].set || !cfg.target[1].set) {
        notice = T(S_SETUP_INCOMPLETE);
        noticeCol = kWarn;
    }
    // A notice line takes room above the Key row. Its height is subtracted
    // from the window height below, so the window height does not jump when a
    // notice appears or clears (the section list scrolls instead).
    if (!notice.empty()) {
        ImGui::PushTextWrapPos(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x);
        ImGui::PushStyleColor(ImGuiCol_Text, noticeCol);
        ImGui::TextUnformatted(notice.c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }

    // Licence information is shown in the HUD only (countdown at its top).

    // Give the tabs 7 more logical pixels below the status box so the space
    // between the box and the tab list reads better.
    {
        const float gap = std::max(0.0f, 7.0f * scale_ - ImGui::GetStyle().ItemSpacing.y);
        ImGui::Dummy(ImVec2(0.0f, gap));
    }
    // Section list: fills the space above the Reset button and scrolls with a
    // slim scrollbar. Sections slide open and closed in place; nothing is
    // re-paged, so the layout never jumps or shows a cut row.
    const float resetH = 30.0f * scale_;
    const float spacingY = ImGui::GetStyle().ItemSpacing.y;
    const float scrollH =
        std::max(60.0f * scale_, ImGui::GetContentRegionAvail().y - resetH - spacingY - (36.0f * scale_ + spacingY));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.240f, 0.240f, 0.240f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.360f, 0.360f, 0.360f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(0.660f, 0.660f, 0.660f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 6.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 3.0f * scale_);
    ImGui::BeginChild("##menu_scroll", ImVec2(0.0f, scrollH), ImGuiChildFlags_None, ImGuiWindowFlags_None);
    // Any user scroll (wheel or scrollbar drag) cancels the follow scroll at
    // once, so the list reacts instantly and never fights the pointer.
    {
        const ImGuiIO& io = ImGui::GetIO();
        const ImVec2 wp = ImGui::GetWindowPos();
        const bool overScrollbar = io.MousePos.x >= wp.x + ImGui::GetWindowWidth() - 10.0f * scale_ &&
                                   io.MousePos.x <= wp.x + ImGui::GetWindowWidth() &&
                                   io.MousePos.y >= wp.y && io.MousePos.y <= wp.y + ImGui::GetWindowHeight();
        if (io.MouseWheel != 0.0f || (ImGui::IsMouseDown(0) && overScrollbar)) {
            listScrollAnim_ = false;
            for (SectionUi& section : sections_) section.scrollPending = false;
        }
    }
    if (listScrollAnim_) {
        if (kSectionScrollSeconds <= 0.0f) {
            // Instant jump: no animated scroll, so opening a tab never stutters.
            ImGui::SetScrollY(listScrollTo_);
            listScrollAnim_ = false;
        } else {
            const float t = std::clamp(static_cast<float>((ImGui::GetTime() - listScrollStart_) / kSectionScrollSeconds),
                                       0.0f, 1.0f);
            const float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
            ImGui::SetScrollY(std::max(0.0f, listScrollFrom_ + (listScrollTo_ - listScrollFrom_) * ease));
            if (t >= 1.0f) {
                listScrollAnim_ = false;
                ImGui::SetScrollY(listScrollTo_);
            }
        }
    }

    // Language: a normal full-size tab like the others that opens its list
    // of languages in place.
    DrawSection(sections_[9], "##body_language", T(S_LANGUAGE), languageOpen_, scale_, [&]() {
        const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        for (int i = 0; i < static_cast<int>(Lang::Count); ++i) {
            const Lang option = static_cast<Lang>(i);
            const bool current = cfg.language == option;
            const std::string name = LanguageName(option);
            char idBuf[24]{};
            std::snprintf(idBuf, sizeof(idBuf), "##lang%d", i);
            if (AnimButton(idBuf, name.c_str(), nullptr, current ? icons::kCheck : nullptr,
                           ImVec2(availW, 30.0f * scale_), current ? 3 : 0, FrameDelta())) {
                cfg.language = option;
                SetLanguage(cfg.language);
                languageOpen_ = false;
            }
        }
    }, static_cast<unsigned int>(cfg.language));

    // 1) Colours: Auto Pick is the main way to set the wall colours. Only the
    //    set / not set state is shown here; the colour value and swatch live
    //    in Advanced Settings with the manual picker.
    // 1) Wall detection: clean tab. No colour values and no explanation text;
    //    only the Rescan button. Rescan and F1 run the Setup tutorial's wall
    //    scan (Enter scans, Backspace goes back) - handled in the main loop.
    DrawSection(sections_[0], "##body_colours", T(S_SEC_COLOURS), cfg.secColours, scale_, [&]() {
        const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const std::string rescanLabel = std::string("Rescan (") + KeyName(cfg.hkAutoPick) + ")";
        PushAccentButton();
        if (ImGui::Button(ElideText(rescanLabel.c_str(), std::max(1.0f, availW - 14.0f * scale_)).c_str(),
                          ImVec2(availW, 32.0f * scale_))) {
            PlayUiSound(0);
            out.autoPick = true;
        }
        PopAccentButton();
        HoverSoundHere();
    }, static_cast<unsigned int>(cfg.hkAutoPick));

    // 2) Detection. Height can change when the Arm hotkey label changes the
    // single-shot radio option length.
    DrawSection(sections_[1], "##body_detection", T(S_SEC_DETECTION), cfg.secDetection, scale_, [&]() {
        int scanIndex = ScanIndexForMs(cfg.scanIntervalMs);
        const int scanMs = ScanMsForIndex(scanIndex);
        char rateText[48]{};
        std::snprintf(rateText, sizeof(rateText), "%d ms  ·  %d Hz", scanMs, ScanHzForMs(scanMs));
        if (LabeledSlider(T(S_SCAN_INTERVAL), "##scanRate", &scanIndex, 0, kMaxScanIntervalMs - kMinScanIntervalMs,
                          rateText, kMuted, scale_))
            cfg.scanIntervalMs = ScanMsForIndex(scanIndex);

        int delay = cfg.triggerDelayMs;
        char delayText[32]{};
        std::snprintf(delayText, sizeof(delayText), "%d ms", delay);
        if (LabeledSlider(T(S_TRIGGER_DELAY), "##triggerDelay", &delay, 0, kMaxTriggerDelayMs, delayText, kMuted,
                          scale_))
            cfg.triggerDelayMs = std::clamp(delay, 0, kMaxTriggerDelayMs);

        int wallDelay = cfg.wallDelayMs;
        char wallDelayText[32]{};
        std::snprintf(wallDelayText, sizeof(wallDelayText), "%d ms", wallDelay);
        if (LabeledSlider(T(S_WALL_DELAY), "##wallDelay", &wallDelay, 0, kMaxWallDelayMs, wallDelayText, kMuted,
                          scale_))
            cfg.wallDelayMs = std::clamp(wallDelay, 0, kMaxWallDelayMs);

        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        const int modeChoice = ChoiceRow(T(S_FIRE_MODE), T(S_MODE_HOLD), cfg.fireMode == 0, T(S_MODE_TOGGLE),
                                         cfg.fireMode == 1, scale_);
        if (modeChoice == 0) cfg.fireMode = 0;
        else if (modeChoice == 1) cfg.fireMode = 1;
        if (cfg.fireMode == 1) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
            ImGui::TextColored(kMuted, "%s", T(S_TOGGLE_HINT));
            ImGui::PopTextWrapPos();
        }

        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        CheckboxFit(T(S_PUMP_KILL), &cfg.pumpAfterKill);
        int pumpDelay = cfg.pumpDelayMs;
        char pumpText[32]{};
        std::snprintf(pumpText, sizeof(pumpText), "%d ms", pumpDelay);
        bool pumpEdited = false;
        if (cfg.pumpAfterKill) {
            pumpEdited = LabeledSlider(T(S_PUMP_DELAY), "##pumpDelay", &pumpDelay, 0, kMaxPumpDelayMs, pumpText, kText,
                                       scale_);
        } else {
            ImGui::BeginDisabled();
            pumpEdited = LabeledSlider(T(S_PUMP_DELAY), "##pumpDelay", &pumpDelay, 0, kMaxPumpDelayMs, pumpText, kMuted,
                                       scale_);
            ImGui::EndDisabled();
        }
        if (pumpEdited) cfg.pumpDelayMs = std::clamp(pumpDelay, 0, kMaxPumpDelayMs);

    }, static_cast<unsigned int>(cfg.hkArm) + 131u * static_cast<unsigned int>(cfg.fireMode) + 7u);

    // 3) Scan box. Height can change when the Box hotkey label makes the Reset
    // button move to its own line.
    DrawSection(sections_[2], "##body_scanbox", T(S_SEC_SCANBOX), cfg.secScanBox, scale_, [&]() {
        // Monitor size option: the box scales with the chosen monitor.
        static const int kMonW[3] = {1920, 2560, 3840};
        static const int kMonH[3] = {1080, 1440, 2160};
        int mon = std::clamp(cfg.setupMonitor, 0, 2);
        {
            const float avail0 = std::max(1.0f, ImGui::GetContentRegionAvail().x);
            ImGui::TextColored(kMuted, "%s", "Monitor size");
            const float bGap = 6.0f * scale_;
            const float bw3 = std::max(30.0f, (avail0 - 2.0f * bGap) / 3.0f);
            for (int i = 0; i < 3; ++i) {
                if (i > 0) ImGui::SameLine(0.0f, bGap);
                char lbl[24]{};
                std::snprintf(lbl, sizeof(lbl), "%dx%d", kMonW[i], kMonH[i]);
                ImGui::PushID(900 + i);
                const bool selected = mon == i;
                if (selected) PushAccentButton();
                const std::string lblShown = ElideText(lbl, std::max(1.0f, bw3 - 12.0f * scale_));
                if (ImGui::Button(lblShown.c_str(), ImVec2(bw3, 26.0f * scale_))) {
                    // v1.8.11: pressing a monitor size always sets the box to
                    // the standard size for that monitor, centred on the
                    // screen. Before, the old box coordinates were only
                    // multiplied, so the box drifted off-centre after a few
                    // size changes.
                    cfg.box = DefaultScanBoxForMonitor(i, cfg.analyzerBox);
                    cfg.setupMonitor = i;
                    mon = i;
                    ClampConfig(cfg);
                }
                if (selected) PopAccentButton();
                EdgeHoverSound(ImGui::GetItemID(), ImGui::IsItemHovered());
                ImGui::PopID();
            }
        }
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        // X and Y are draggable sliders too, so the box moves smoothly.
        {
            const int maxX = std::max(0, kMonW[mon] - BoxWidth(cfg.box));
            const int maxY = std::max(0, kMonH[mon] - BoxHeight(cfg.box));
            int x = static_cast<int>(cfg.box.left);
            char xText[32]{};
            std::snprintf(xText, sizeof(xText), "%d px", x);
            if (LabeledSlider("X", "##boxX", &x, 0, maxX, xText, kMuted, scale_)) {
                const int wk = BoxWidth(cfg.box);
                cfg.box = RECT{x, cfg.box.top, x + wk, cfg.box.bottom};
                ClampConfig(cfg);
            }
            int y = static_cast<int>(cfg.box.top);
            char yText[32]{};
            std::snprintf(yText, sizeof(yText), "%d px", y);
            if (LabeledSlider("Y", "##boxY", &y, 0, maxY, yText, kMuted, scale_)) {
                const int hk = BoxHeight(cfg.box);
                cfg.box = RECT{cfg.box.left, y, cfg.box.right, y + hk};
                ClampConfig(cfg);
            }
        }

        const int maxWidth = std::max(1, static_cast<int>(GetSystemMetrics(SM_CXVIRTUALSCREEN)));
        const int maxHeight = std::max(1, static_cast<int>(GetSystemMetrics(SM_CYVIRTUALSCREEN)));
        int sliderWidth = BoxWidth(cfg.box);
        int sliderHeight = BoxHeight(cfg.box);
        char widthText[32]{};
        std::snprintf(widthText, sizeof(widthText), "%d px", sliderWidth);
        if (LabeledSlider(T(S_BOX_WIDTH), "##boxWidth", &sliderWidth, 1, maxWidth, widthText, kMuted, scale_)) {
            ResizeBoxAroundCenter(cfg.box, sliderWidth, BoxHeight(cfg.box));
            ClampConfig(cfg);
        }
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        char heightText[32]{};
        std::snprintf(heightText, sizeof(heightText), "%d px", sliderHeight);
        if (LabeledSlider(T(S_BOX_HEIGHT), "##boxHeight", &sliderHeight, 1, maxHeight, heightText, kMuted, scale_)) {
            ResizeBoxAroundCenter(cfg.box, BoxWidth(cfg.box), sliderHeight);
            ClampConfig(cfg);
        }

        const std::string drawBoxLabel = Fmt1(S_DRAW_BOX, KeyName(cfg.hkBox));
        CheckboxFit(drawBoxLabel.c_str(), &cfg.drawBox);
        const float checkboxW = ImGui::GetItemRectSize().x;
        const float contentW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const std::string resetBoxFull = T(S_RESET_BOX);
        const float resetW = std::min(
            contentW, std::max(104.0f * scale_, ImGui::CalcTextSize(resetBoxFull.c_str()).x + 16.0f * scale_));
        const float gap = 8.0f * scale_;
        if (checkboxW + gap + resetW <= contentW) {
            const float resetX = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - resetW;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX(), resetX));
        } else {
            // Not enough room beside the checkbox: give Reset its own line.
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + contentW - resetW);
        }
        const std::string resetBoxShown = ElideText(resetBoxFull.c_str(), std::max(1.0f, resetW - 14.0f * scale_));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kSurfaceHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, kSurfaceHi);
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        if (ImGui::Button(resetBoxShown.c_str(), ImVec2(resetW, 24.0f * scale_))) {
            // v1.8.13: reset to the standard box, centred on the monitor that
            // holds the red Setup box (the screen where the game runs).
            cfg.box = DefaultScanBoxForMonitor(cfg.setupMonitor, cfg.analyzerBox);
            ClampConfig(cfg);
        }
        EdgeHoverSound(ImGui::GetItemID(), ImGui::IsItemHovered());
        if (resetBoxShown != resetBoxFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", resetBoxFull.c_str());
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar();

        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        ImGui::TextColored(kMuted, "%s", T(S_BOX_COLOUR));
        {
            bool hasColour = true;
            ColourWheelButton("##boxcol", cfg.boxR, cfg.boxG, cfg.boxB, hasColour, ImGui::GetContentRegionAvail().x, scale_, T(S_BOX_COLOUR));
        }
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        CheckboxFit(T(S_BOX_ACTIVE_COLOR), &cfg.boxActiveColor);
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        ImGui::BeginDisabled(!cfg.boxActiveColor);
        ImGui::TextColored(kMuted, "%s", T(S_BOX_ACTIVE_COLOR_LABEL));
        {
            bool hasColour = true;
            ColourWheelButton("##boxactivecol", cfg.boxActiveR, cfg.boxActiveG, cfg.boxActiveB, hasColour,
                              ImGui::GetContentRegionAvail().x, scale_, T(S_BOX_ACTIVE_COLOR_LABEL), cfg.boxActiveColor);
        }
        ImGui::EndDisabled();
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        {
            int thickness = cfg.boxThickness;
            char text[32]{};
            std::snprintf(text, sizeof(text), "%d px", thickness);
            if (LabeledSlider(T(S_BOX_THICKNESS), "##boxThickness", &thickness, 1, 16, text, kMuted, scale_))
                cfg.boxThickness = thickness;
        }
        {
            int roundness = cfg.boxRoundness;
            char text[32]{};
            std::snprintf(text, sizeof(text), "%d %%", roundness);
            if (LabeledSlider(T(S_BOX_ROUNDNESS), "##boxRoundness", &roundness, 0, 100, text, kMuted, scale_))
                cfg.boxRoundness = roundness;
        }
    }, cfg.hkBox);

    // 4) Hotkeys.
    // 5) Hotkeys.
    DrawSection(sections_[4], "##body_hotkeys", T(S_SEC_HOTKEYS), cfg.secHotkeys, scale_, [&]() {
        DrawHotkeyRow(cfg, T(S_HK_ARM), cfg.hkArm, 10, in, icons::kKeyboard);
        DrawHotkeyRow(cfg, T(S_HK_MENU), cfg.hkMenu, 11, in, icons::kSettings);
        DrawHotkeyRow(cfg, T(S_HK_BOX), cfg.hkBox, 12, in, icons::kScan);
        DrawHotkeyRow(cfg, T(S_HK_PICK1), cfg.hkPick1, 13, in, icons::kDroplet);
        DrawHotkeyRow(cfg, T(S_HK_PICK2), cfg.hkPick2, 14, in, icons::kPalette);
        DrawHotkeyRow(cfg, T(S_HK_HIDE), cfg.hkHide, 15, in, icons::kCircleX);
        DrawHotkeyRow(cfg, T(S_HK_INVIS), cfg.hkInvis, 16, in, icons::kEye);
        DrawHotkeyRow(cfg, T(S_HK_HUD_LOCK), cfg.hkHudLock, 17, in, icons::kLock);
        // Auto Pick trigger accepts a keyboard key (no mouse button) or a
        // controller button.
        DrawKeybindRow(cfg, T(S_HK_AUTO_PICK), cfg.hkAutoPick, 18, true, in, true, nullptr, icons::kScanSearch);
    }, static_cast<unsigned int>(cfg.hkArm + cfg.hkMenu + cfg.hkBox + cfg.hkPick1 + cfg.hkPick2 + cfg.hkHide +
                                 cfg.hkInvis + cfg.hkHudLock + cfg.hkAutoPick));

    // 6) Keybinds. The warning row keeps its height in both cases so the
    //    section never changes height when the same-key warning appears.
    DrawSection(sections_[5], "##body_keybinds", T(S_SEC_KEYBINDS), cfg.secKeybinds, scale_, [&]() {
        // Device profiles keep KBM, PS5 and Xbox bind sets independent.
        // Returning to a profile restores every edited bind slot.
        const float qGap = 8.0f * scale_;
        const float qAvail = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const float qThird = std::max(1.0f, (qAvail - 2.0f * qGap) / 3.0f);
        const float qH = 28.0f * scale_;
        {
            const Str profileLabels[kBindProfileCount] = {S_DEVICE_KB, S_PRESET_PS5, S_PRESET_XBOX};
            for (int profile = 0; profile < kBindProfileCount; ++profile) {
                if (profile > 0) ImGui::SameLine(0.0f, qGap);
                const std::string full = T(profileLabels[profile]);
                const std::string shown = ElideText(full.c_str(), std::max(1.0f, qThird - 14.0f * scale_));
                ImGui::PushID(profile + 500);
                const bool selected = cfg.activeBindProfile == profile;
                if (selected) PushAccentButton();
                if (ImGui::Button(shown.c_str(), ImVec2(qThird, qH)) && cfg.activeBindProfile != profile) {
                    SwitchBindProfile(cfg, profile);
                    PlayUiSound(0);
                }
                EdgeHoverSound(ImGui::GetItemID(), ImGui::IsItemHovered());
                if (selected) PopAccentButton();
                ImGui::PopID();
                if (shown != full && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", full.c_str());
            }
        }
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        // Virtual pad output status: shown when an output slot holds a
        // controller button. The driver check never blocks.
        if (IsPadBind(cfg.shootKey) || IsPadBind(cfg.wallKey) || IsPadBind(cfg.placeKey) ||
            IsPadBind(cfg.pumpKey)) {
            VigemEnsurePlugged();
            const bool ready = VigemDriverPresent();
            ImGui::TextColored(ready ? ImVec4(0.45f, 0.82f, 0.52f, 1.0f) : kWarn, "%s",
                               T(ready ? S_VIGEM_OK : S_VIGEM_MISSING));
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        }
        DrawKeybindRow(cfg, T(S_SHOOT_KEY), cfg.shootKey, 0, false, in, true, nullptr, nullptr);
        DrawKeybindRow(cfg, T(S_WALL_KEY), cfg.wallKey, 1, false, in, true, nullptr, nullptr);
        DrawKeybindRow(cfg, T(S_PLACE_KEY), cfg.placeKey, 2, false, in, true, nullptr, nullptr);
        DrawKeybindRow(cfg, T(S_PUMP_KEY), cfg.pumpKey, 3, false, in, true, nullptr, nullptr);
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        // Memorized builds: the three build keys used by the Experimental
        // mechanic, also listed in the Experimental tab.
        DrawKeybindRow(cfg, T(S_STAIR_KEY), cfg.stairKey, 19, false, in, true, nullptr, nullptr);
        DrawKeybindRow(cfg, T(S_CONE_KEY), cfg.coneKey, 20, false, in, true, nullptr, nullptr);
        DrawKeybindRow(cfg, T(S_FLOOR_KEY), cfg.floorKey, 21, false, in, true, nullptr, nullptr);
        {
            // Hint at the last spot (below the last keybind row): use a
            // secondary keybind, for example 0. It never moves the rows above.
            const float hintX = ImGui::GetCursorPosX() + 24.0f * scale_;
            ImGui::SetCursorPosX(hintX);
            ImGui::TextColored(kMuted, "%s", T(S_PLACE_KEY_HINT));
        }
        std::string warn;
        if (cfg.shootKey != 0 && cfg.shootKey == cfg.wallKey) warn = T(S_SAME_KEY);
        if (!warn.empty()) {
            const float warnW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
            const std::string shown = ElideText(warn.c_str(), warnW);
            ImGui::TextColored(kWarn, "%s", shown.c_str());
            if (shown != warn && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", warn.c_str());
        } else {
            ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight()));
        }
    });

    // 6b) Experimental: memorized builds. OFF by default (cfg default is
    //     false), but the toggle works and can switch it on.
    DrawSection(sections_[10], "##body_experimental", T(S_SEC_EXPERIMENTAL), cfg.secExperimental, scale_, [&]() {
        CheckboxFit(T(S_EXPERIMENTAL_ENABLE), &cfg.experimentalBuilds);
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        DrawKeybindRow(cfg, T(S_STAIR_KEY), cfg.stairKey, 19, false, in, true, nullptr, nullptr);
        DrawKeybindRow(cfg, T(S_CONE_KEY), cfg.coneKey, 20, false, in, true, nullptr, nullptr);
        DrawKeybindRow(cfg, T(S_FLOOR_KEY), cfg.floorKey, 21, false, in, true, nullptr, nullptr);
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        // Delay before the pump key goes down again after the building bind.
        int pumpBuild = cfg.pumpBuildDelayMs;
        char pumpBuildText[32]{};
        std::snprintf(pumpBuildText, sizeof(pumpBuildText), "%d ms", pumpBuild);
        if (LabeledSlider("Pump delay after build bind", "##pumpBuildDelay", &pumpBuild, 0, 200, pumpBuildText,
                          kMuted, scale_))
            cfg.pumpBuildDelayMs = std::clamp(pumpBuild, 0, 200);
    });

    // 7) Window: Invis state and Invis hotkey. The app has no open/close animation.
    DrawSection(sections_[6], "##body_window", T(S_SEC_WINDOW), cfg.secWindow, scale_, [&]() {
        const std::string state = Fmt2(S_INVIS, T(in.invis ? S_ON : S_OFF), KeyName(cfg.hkInvis));
        ImGui::TextColored(kMuted, "%s", state.c_str());
        CheckboxFit(T(S_HUD_LOCK_OPTION), &cfg.hudLocked);
        CheckboxFit(T(S_HIDE_TO_TRAY), &cfg.hideToTray);
        CheckboxFit(T(S_HIDE_FROM_TASKBAR), &cfg.hideFromTaskbar);
        cfg.visibilityMode = cfg.hideToTray ? 2 : (cfg.hideFromTaskbar ? 0 : 1);
        // Appearance (same tab as Window now): rounded corners for the main
        // window and the closed-menu tracker.
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        {
            int value = cfg.windowRounding;
            char text[32]{};
            std::snprintf(text, sizeof(text), "%d px", value);
            if (LabeledSlider(T(S_WIN_ROUNDING), "##windowRounding", &value, kMinWindowRounding, kMaxWindowRounding, text, kMuted, scale_))
                cfg.windowRounding = value;
        }
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        {
            int value = cfg.trackerRounding;
            char text[32]{};
            std::snprintf(text, sizeof(text), "%d %%", value);
            if (LabeledSlider(T(S_TRACKER_ROUNDING), "##trackerRounding", &value, 0, 100, text, kMuted, scale_))
                cfg.trackerRounding = value;
        }
        ImGui::Dummy(ImVec2(0.0f, 3.0f * scale_));
        CheckboxFit(T(S_HOVER_SOUND), &cfg.hoverSound);
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        {
            // Sound volume: quiet by default; a short ding previews it on release.
            int value = cfg.uiVolume;
            char text[32]{};
            std::snprintf(text, sizeof(text), "%d %%", value);
            bool activeNow = false;
            if (LabeledSlider(T(S_UI_VOLUME), "##uiVolume", &value, 0, 100, text, kMuted, scale_, &activeNow)) {
                cfg.uiVolume = std::clamp(value, 0, 100);
                volumeDirty_ = true;
            }
            if (volumeDirty_ && !activeNow) {
                volumeDirty_ = false;
                g_uiSoundVolume.store(cfg.uiVolume);
                PlayUiSound(1);
            }
        }
    });

    // 7b) Advanced Settings: manual colour picker with the colour wheel,
    //     colour tolerance and miss threshold.
    DrawSection(sections_[3], "##body_advanced", T(S_SEC_ADVANCED), cfg.secAdvanced, scale_, [&]() {
        const float advW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        (void)advW;
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
        ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
        ImGui::TextUnformatted(T(S_ADV_WARNING));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        const float pickerGap = ImGui::GetStyle().ItemSpacing.x;
        const float pickerCol = std::max(100.0f, (ImGui::GetContentRegionAvail().x - pickerGap) * 0.5f);
        if (ImGui::BeginTable("##manual_picker", 2, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextColumn();
            DrawColourSlot(cfg, 0, pickerCol - 4.0f * scale_, out);
            ImGui::TableNextColumn();
            DrawColourSlot(cfg, 1, pickerCol - 4.0f * scale_, out);
            ImGui::EndTable();
        }
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        int tolerance = cfg.tolerance;
        char tolText[32]{};
        std::snprintf(tolText, sizeof(tolText), "%d %%", tolerance);
        if (LabeledSlider(T(S_TOLERANCE), "##tolerance", &tolerance, 0, 100, tolText, kMuted, scale_))
            cfg.tolerance = tolerance;
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        CheckboxFit(T(S_ENABLE_MISS), &cfg.missThresholdEnabled);
        const bool missDisabled = !cfg.missThresholdEnabled;
        ImGui::BeginDisabled(missDisabled);
        if (missDisabled) {
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.170f, 0.170f, 0.170f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.170f, 0.170f, 0.170f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.170f, 0.170f, 0.170f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.260f, 0.260f, 0.260f, 1.0f));
        }
        int miss = cfg.missThreshold;
        char missText[32]{};
        std::snprintf(missText, sizeof(missText), "%d %s", miss, T(miss == 1 ? S_UNIT_FRAME : S_UNIT_FRAMES));
        if (LabeledSlider(T(S_MISS_FRAMES), "##missFrames", &miss, 1, 10, missText, kMuted, scale_))
            cfg.missThreshold = miss;
        if (missDisabled) ImGui::PopStyleColor(4);
        ImGui::EndDisabled();
    });

    // 9) Updates: check for updates, choose where to save, download and restart.
    DrawSection(sections_[8], "##body_updates", T(S_SEC_UPDATES), cfg.secUpdates, scale_, [&]() {
        std::string status;
        ImVec4 statusCol = kMuted;
        char buf[160]{};
        switch (in.updateState) {
        case 1: status = T(S_UPDATE_CHECKING); break;
        case 2: status = T(S_UPDATE_UP_TO_DATE); break;
        case 3: status = Fmt1(S_UPDATE_AVAILABLE, in.updateVersion ? in.updateVersion : ""); statusCol = kWarn; break;
        case 4: std::snprintf(buf, sizeof(buf), T(S_UPDATE_DOWNLOADING), std::max(0, in.updateProgress)); status = buf; break;
        case 5: status = T(S_UPDATE_FAILED); statusCol = kWarn; break;
        case 6: status = T(S_UPDATE_DOWNLOAD_FAILED); statusCol = kBad; break;
        case 7: status = T(S_UPDATE_DOWNLOADED_SAME); statusCol = kText; break;
        case 8: status = Fmt1(S_UPDATE_DOWNLOADED_DOWNLOADS, in.updateSavedPath ? in.updateSavedPath : ""); statusCol = kText; break;
        default: break;
        }
        if (!status.empty()) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 8.0f * scale_);
            ImGui::TextColored(statusCol, "%s", status.c_str());
            ImGui::PopTextWrapPos();
        }
        const bool busy = in.updateState == 1 || in.updateState == 4;
        ImGui::BeginDisabled(busy);
        PushAccentButton();
        if (ImGui::Button(T(S_UPDATE_CHECK), ImVec2(-FLT_MIN, 30.0f * scale_))) out.checkUpdate = true;
        EdgeHoverSound(ImGui::GetItemID(), ImGui::IsItemHovered());
        PopAccentButton();
        ImGui::EndDisabled();
        if (in.updateState == 3 || in.updateState == 4) {
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
            const int choice = ChoiceRow(T(S_UPDATE_LOCATION), T(S_UPDATE_SAME_FOLDER), cfg.updateChoice == 0,
                                         T(S_UPDATE_DOWNLOADS), cfg.updateChoice == 1, scale_);
            if (choice == 0) cfg.updateChoice = 0;
            else if (choice == 1) cfg.updateChoice = 1;
            ImGui::BeginDisabled(in.updateState == 4);
            PushAccentButton();
            if (ImGui::Button(T(S_UPDATE_DOWNLOAD), ImVec2(-FLT_MIN, 30.0f * scale_))) out.downloadUpdate = true;
            EdgeHoverSound(ImGui::GetItemID(), ImGui::IsItemHovered());
            PopAccentButton();
            ImGui::EndDisabled();
        } else if (in.updateState == 7) {
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
            PushAccentButton();
            if (ImGui::Button(T(S_UPDATE_RESTART), ImVec2(-FLT_MIN, 30.0f * scale_))) out.applyUpdate = true;
            EdgeHoverSound(ImGui::GetItemID(), ImGui::IsItemHovered());
            PopAccentButton();
        }
        // Content (same tab as Updates now): version, changelog bullets and
        // the hidden version entry.
        ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
        const std::string ver = Fmt1(S_UPDATE_CURRENT, in.appVersion ? in.appVersion : "");
        ImGui::TextColored(kDim, "%s", ver.c_str());
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        const Str bullets[3] = {S_CONTENT_CHANGELOG1, S_CONTENT_CHANGELOG2, S_CONTENT_CHANGELOG3};
        for (const Str bullet : bullets) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 8.0f * scale_);
            ImGui::TextColored(kMuted, "%s", T(bullet));
            ImGui::PopTextWrapPos();
        }
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        // The hidden version option is shown only when an update is about
        // to be installed (available, downloading or ready).
        const bool aboutToUpdate = in.updateState == 3 || in.updateState == 4 || in.updateState == 7 ||
                                   in.updateState == 8;
        if (aboutToUpdate) {
            CheckboxFit(T(S_CONTENT_HIDDEN_OPTION), &cfg.installHidden);
            ImGui::SameLine(0.0f, 6.0f * scale_);
            {
                const ImVec2 ip = ImGui::GetCursorScreenPos();
                const float infoSize = 18.0f * scale_;
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 1.0f * scale_);
                ImGui::PushID("##hiddeninfo");
                ImGui::InvisibleButton("##hiddeninfo", ImVec2(infoSize, infoSize));
                const bool infoHover = ImGui::IsItemHovered();
                EdgeHoverSound(ImGui::GetItemID(), infoHover);
                ImGui::PopID();
                ImDrawList* idl = ImGui::GetWindowDrawList();
                const ImVec2 ic(ip.x + infoSize * 0.5f, ip.y + infoSize * 0.5f + 1.0f * scale_);
                const ImVec4 icol = infoHover ? kTextBright : kMuted;
                idl->AddCircle(ic, infoSize * 0.46f, ImGui::GetColorU32(icol), 24, 1.3f * scale_);
                icons::DrawCentered(idl, icons::kInfo, ic, 12.0f * scale_, ImGui::GetColorU32(icol));
                if (infoHover) {
                    ImGui::SetTooltip("%s",
                                      "Hidden version: safe for screen shares. It hides from Task Manager.");
                }
            }
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
            if (in.hiddenState == 1) {
                char hbuf[160]{};
                std::snprintf(hbuf, sizeof(hbuf), T(S_CONTENT_HIDDEN_DOWNLOADING), std::max(0, in.hiddenProgress));
                ImGui::TextColored(kMuted, "%s", hbuf);
            } else if (in.hiddenState == 2) {
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 8.0f * scale_);
                ImGui::TextColored(kText, "%s", T(S_CONTENT_HIDDEN_READY));
                ImGui::PopTextWrapPos();
            } else if (in.hiddenState == 3) {
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 8.0f * scale_);
                ImGui::TextColored(kBad, "%s", T(S_CONTENT_HIDDEN_FAILED));
                ImGui::PopTextWrapPos();
            }
            ImGui::BeginDisabled(in.hiddenState == 1);
            if (ImGui::Button(T(S_CONTENT_HIDDEN_DOWNLOAD), ImVec2(-FLT_MIN, 30.0f * scale_))) out.downloadHidden = true;
            EdgeHoverSound(ImGui::GetItemID(), ImGui::IsItemHovered());
            ImGui::EndDisabled();
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
            if (ImGui::Button(T(S_CONTENT_OPEN_HIDDEN), ImVec2(-FLT_MIN, 30.0f * scale_))) out.openHidden = true;
            EdgeHoverSound(ImGui::GetItemID(), ImGui::IsItemHovered());
        }
    }, static_cast<unsigned int>(in.updateState) + 16u * static_cast<unsigned int>(in.hiddenState));

    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale_));
    listContentH_ = std::max(0.0f, ImGui::GetCursorPosY() - spacingY);
    // A section that was just opened scrolls the list with it while it grows:
    // the scroll target uses this frame's content height (not last frame's),
    // so the whole opened section is visible as soon as it is open.
    {
        const float viewH = ImGui::GetWindowHeight();
        const float freshMax = std::max(0.0f, listContentH_ - viewH);
        for (SectionUi& section : sections_) {
            if (!section.initialized || !section.scrollPending) continue;
            if (!section.lastOpen) {
                section.scrollPending = false;
                continue;
            }
            const float topTarget = std::clamp(section.headerContentY - 4.0f * scale_, 0.0f, freshMax);
            // If the section fits in the list, top target shows all of it; if
            // it sits near the bottom, freshMax scrolls just enough to show
            // its bottom edge as well.
            const float target = topTarget;
            if (listScrollAnim_) {
                listScrollTo_ = target;
            } else {
                const float cur = ImGui::GetScrollY();
                if (std::fabs(target - cur) > 1.0f) {
                    listScrollFrom_ = cur;
                    listScrollTo_ = target;
                    listScrollStart_ = ImGui::GetTime();
                    listScrollAnim_ = true;
                }
            }
            if (!listScrollAnim_ && section.anim >= 0.999f) section.scrollPending = false;
        }
    }
    // Update notice: scroll the list down once so the user sees it.
    if (bannerScrollPending_) {
        bannerScrollPending_ = false;
        const float maxScroll = std::max(0.0f, ImGui::GetScrollMaxY());
        const float target = std::clamp(sections_[8].headerContentY - 4.0f * scale_, 0.0f, maxScroll);
        if (std::fabs(target - ImGui::GetScrollY()) > 1.0f) {
            listScrollFrom_ = ImGui::GetScrollY();
            listScrollTo_ = target;
            listScrollStart_ = ImGui::GetTime();
            listScrollAnim_ = true;
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(5);
    ImGui::PopStyleColor(5);

    // Reset: a quiet ghost button centred at the bottom, left of the resize grip.
    {
        const float linkW = std::max(1.0f, ImGui::GetContentRegionAvail().x - 18.0f * scale_);
        if (AnimButton("##resetbtn", T(S_RESET), icons::kReset, nullptr, ImVec2(linkW, resetH), 2, FrameDelta())) {
            resetPopupRequested_ = true;
        }
    }
    out.menuHeight = static_cast<int>(std::lround(listContentH_ + resetH + 160.0f * scale_));

    DrawResetConfirm(cfg, out);
}

void GuiSetPrevMouse(const ImVec2& pos) { g_prevMouse = pos; }

} // namespace pm
