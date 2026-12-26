#include "GUI.h"

#include "ViGEmOut.h"
#include "GuiStyle.h"
#include "I18n.h"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace pm {
namespace {

using namespace gui;

constexpr float kKeybindRowH = 26.0f; // logical pixels
constexpr float kSectionAnimSeconds = 0.22f;
constexpr float kSectionScrollSeconds = 0.30f;

// Rounded, collapsible section. Height is measured once per language with an
// invisible pass, then the body child slides open/closed to that height.
// The measurement runs at the same inner width as the real child (minus its
// horizontal padding), so wrapped text is never taller when drawn than when
// measured. Cached heights are discarded when the width, language or caller
// revision changes (e.g. a colour gets picked or a warning line appears).
// Small monochrome icon for each section header (drawn with plain shapes).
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
    return 0;
}

void DrawSectionIcon(ImDrawList* dl, int kind, const ImVec2& c, float u, ImU32 col) {
    const float th = 1.5f * u;
    switch (kind) {
    case 1: // droplet: wall colours
        dl->AddCircleFilled(ImVec2(c.x, c.y + 1.5f * u), 4.2f * u, col);
        dl->AddTriangleFilled(ImVec2(c.x, c.y - 6.5f * u), ImVec2(c.x - 3.6f * u, c.y + 1.0f * u),
                              ImVec2(c.x + 3.6f * u, c.y + 1.0f * u), col);
        break;
    case 2: // target: detection
        dl->AddCircle(c, 4.8f * u, col, 20, th);
        dl->AddCircleFilled(c, 1.7f * u, col);
        dl->AddLine(ImVec2(c.x, c.y - 7.5f * u), ImVec2(c.x, c.y - 5.6f * u), col, th);
        dl->AddLine(ImVec2(c.x, c.y + 5.6f * u), ImVec2(c.x, c.y + 7.5f * u), col, th);
        dl->AddLine(ImVec2(c.x - 7.5f * u, c.y), ImVec2(c.x - 5.6f * u, c.y), col, th);
        dl->AddLine(ImVec2(c.x + 5.6f * u, c.y), ImVec2(c.x + 7.5f * u, c.y), col, th);
        break;
    case 3: // frame: scan box
        dl->AddRect(ImVec2(c.x - 6.5f * u, c.y - 5.2f * u), ImVec2(c.x + 6.5f * u, c.y + 5.2f * u), col, 1.6f * u,
                    0, th);
        dl->AddLine(ImVec2(c.x - 6.5f * u, c.y), ImVec2(c.x - 7.8f * u, c.y), col, th);
        dl->AddLine(ImVec2(c.x + 6.5f * u, c.y), ImVec2(c.x + 7.8f * u, c.y), col, th);
        break;
    case 4: // sliders: advanced settings
        dl->AddLine(ImVec2(c.x - 6.5f * u, c.y - 4.0f * u), ImVec2(c.x + 6.5f * u, c.y - 4.0f * u), col, th);
        dl->AddLine(ImVec2(c.x - 6.5f * u, c.y), ImVec2(c.x + 6.5f * u, c.y), col, th);
        dl->AddLine(ImVec2(c.x - 6.5f * u, c.y + 4.0f * u), ImVec2(c.x + 6.5f * u, c.y + 4.0f * u), col, th);
        dl->AddCircleFilled(ImVec2(c.x - 2.0f * u, c.y - 4.0f * u), 2.0f * u, col);
        dl->AddCircleFilled(ImVec2(c.x + 3.0f * u, c.y), 2.0f * u, col);
        dl->AddCircleFilled(ImVec2(c.x - 4.0f * u, c.y + 4.0f * u), 2.0f * u, col);
        break;
    case 5: // keyboard: hotkeys
        dl->AddRect(ImVec2(c.x - 7.2f * u, c.y - 4.8f * u), ImVec2(c.x + 7.2f * u, c.y + 4.8f * u), col, 2.0f * u,
                    0, th);
        for (int k = 0; k < 4; ++k) {
            const float kx = c.x + (-4.4f + static_cast<float>(k) * 2.9f) * u;
            dl->AddCircleFilled(ImVec2(kx, c.y - 1.6f * u), 0.95f * u, col);
        }
        dl->AddLine(ImVec2(c.x - 3.6f * u, c.y + 2.2f * u), ImVec2(c.x + 3.6f * u, c.y + 2.2f * u), col, th);
        break;
    case 6: // key: keybinds
        dl->AddCircle(ImVec2(c.x - 4.4f * u, c.y), 3.2f * u, col, 16, th);
        dl->AddLine(ImVec2(c.x - 1.2f * u, c.y), ImVec2(c.x + 7.4f * u, c.y), col, th);
        dl->AddLine(ImVec2(c.x + 4.0f * u, c.y), ImVec2(c.x + 4.0f * u, c.y + 3.2f * u), col, th);
        dl->AddLine(ImVec2(c.x + 7.4f * u, c.y), ImVec2(c.x + 7.4f * u, c.y + 3.2f * u), col, th);
        break;
    case 7: // flask: experimental
        dl->AddLine(ImVec2(c.x - 2.2f * u, c.y - 6.5f * u), ImVec2(c.x + 2.2f * u, c.y - 6.5f * u), col, th);
        dl->AddLine(ImVec2(c.x - 2.2f * u, c.y - 6.5f * u), ImVec2(c.x - 2.2f * u, c.y - 2.0f * u), col, th);
        dl->AddLine(ImVec2(c.x + 2.2f * u, c.y - 6.5f * u), ImVec2(c.x + 2.2f * u, c.y - 2.0f * u), col, th);
        dl->AddLine(ImVec2(c.x - 2.2f * u, c.y - 2.0f * u), ImVec2(c.x - 6.2f * u, c.y + 6.0f * u), col, th);
        dl->AddLine(ImVec2(c.x + 2.2f * u, c.y - 2.0f * u), ImVec2(c.x + 6.2f * u, c.y + 6.0f * u), col, th);
        dl->AddLine(ImVec2(c.x - 6.2f * u, c.y + 6.0f * u), ImVec2(c.x + 6.2f * u, c.y + 6.0f * u), col, th);
        break;
    case 8: // monitor: window
        dl->AddRect(ImVec2(c.x - 6.8f * u, c.y - 5.6f * u), ImVec2(c.x + 6.8f * u, c.y + 3.4f * u), col, 1.5f * u,
                    0, th);
        dl->AddLine(ImVec2(c.x, c.y + 3.4f * u), ImVec2(c.x, c.y + 6.2f * u), col, th);
        dl->AddLine(ImVec2(c.x - 4.0f * u, c.y + 6.2f * u), ImVec2(c.x + 4.0f * u, c.y + 6.2f * u), col, th);
        break;
    case 9: // download arrow: updates
        dl->AddLine(ImVec2(c.x, c.y - 6.4f * u), ImVec2(c.x, c.y + 2.6f * u), col, th);
        dl->AddLine(ImVec2(c.x - 3.4f * u, c.y - 0.6f * u), ImVec2(c.x, c.y + 2.8f * u), col, th);
        dl->AddLine(ImVec2(c.x + 3.4f * u, c.y - 0.6f * u), ImVec2(c.x, c.y + 2.8f * u), col, th);
        dl->AddLine(ImVec2(c.x - 6.2f * u, c.y + 6.0f * u), ImVec2(c.x + 6.2f * u, c.y + 6.0f * u), col, th);
        break;
    default:
        break;
    }
}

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
    }
    const float padX = 12.0f * scale;
    const float padY = 10.0f * scale;
    const float rowH = 30.0f * scale;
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
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked();
    ImGui::PopID();
    if (clicked) {
        open = !open;
        s.scrollPending = open;
        PlayUiSound(0);
    }
    s.lastOpen = open;
    // Header position in the scroll list's content space. The shared list
    // scroll uses it to bring the section just opened to the top of the list.
    s.headerContentY = (p.y - ImGui::GetWindowPos().y) + ImGui::GetScrollY();
    s.title = title;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rounding = 8.0f * scale;
    // Every section header has the same height and rounding. The open tab
    // gets a clearly lighter fill, a brighter border, an accent bar on its left
    // edge and brighter text, so the active tab is obvious at a glance.
    const ImVec4 fill = open ? kTabActive : (hovered ? ImVec4(0.078f, 0.084f, 0.099f, 1.0f) : kSurface);
    const ImVec4 line = open ? kAccentDim : kBorder;
    dl->AddRectFilled(p, ImVec2(p.x + rowW, p.y + rowH), ImGui::GetColorU32(fill), rounding);
    dl->AddRect(p, ImVec2(p.x + rowW, p.y + rowH), ImGui::GetColorU32(line), rounding, 0, open ? 1.4f : 1.0f);

    const float fontH = ImGui::GetFontSize();
    const ImU32 titleCol = ImGui::GetColorU32(open ? kTextBright : kText);
    const int iconKind = SectionIconKind(bodyId);
    if (iconKind > 0) {
        DrawSectionIcon(dl, iconKind, ImVec2(p.x + 17.0f * scale, p.y + rowH * 0.5f), scale,
                        ImGui::GetColorU32(open ? kAccent : kMuted));
    }
    const std::string titleShown = ElideText(title, std::max(1.0f, rowW - 52.0f * scale));
    dl->AddText(ImVec2(p.x + 30.0f * scale, p.y + (rowH - fontH) * 0.5f), titleCol, titleShown.c_str());

    // Chevron on the right.
    const float cx = p.x + rowW - 15.0f * scale;
    const float cy = p.y + rowH * 0.5f;
    const float a = 3.5f * scale;
    const ImU32 chev = ImGui::GetColorU32(kMuted);
    if (open) {
        dl->AddLine(ImVec2(cx - a, cy + a * 0.5f), ImVec2(cx, cy - a * 0.5f), chev, 1.4f);
        dl->AddLine(ImVec2(cx, cy - a * 0.5f), ImVec2(cx + a, cy + a * 0.5f), chev, 1.4f);
    } else {
        dl->AddLine(ImVec2(cx - a * 0.5f, cy - a), ImVec2(cx + a * 0.5f, cy), chev, 1.4f);
        dl->AddLine(ImVec2(cx + a * 0.5f, cy), ImVec2(cx - a * 0.5f, cy + a), chev, 1.4f);
    }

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
        const float t = std::clamp(static_cast<float>((now - s.animStart) / kSectionAnimSeconds), 0.0f, 1.0f);
        const float ease = t * t * (3.0f - 2.0f * t);
        s.anim = s.animFrom + (s.animTo - s.animFrom) * ease;
        if (t >= 1.0f) s.anim = s.animTo;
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
    res.hovered = ImGui::IsItemHovered();
    res.clicked = ImGui::IsItemClicked();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rounding = 8.0f * scale;
    dl->AddRectFilled(p, ImVec2(p.x + rowW, p.y + rowH),
                      ImGui::GetColorU32(res.hovered ? kSurfaceHover : kSurface), rounding);
    dl->AddRect(p, ImVec2(p.x + rowW, p.y + rowH), ImGui::GetColorU32(res.hovered ? kBorderHi : kBorder),
                rounding, 0, 1.0f);
    const float fontH = ImGui::GetFontSize();
    const float textY = p.y + (rowH - fontH) * 0.5f;
    const float pad = 12.0f * scale;
    const float chevPad = chevron ? 14.0f * scale : 0.0f;
    const std::string valueShown = ElideText(value, std::max(0.0f, rowW * 0.58f - pad));
    const float vw = ImGui::CalcTextSize(valueShown.c_str()).x;
    const float valueX = p.x + rowW - pad - chevPad - vw;
    const std::string labelShown = ElideText(label, std::max(0.0f, valueX - (p.x + pad) - 10.0f * scale));
    dl->AddText(ImVec2(p.x + pad, textY), ImGui::GetColorU32(kText), labelShown.c_str());
    dl->AddText(ImVec2(valueX, textY), ImGui::GetColorU32(valueColor), valueShown.c_str());
    if (chevron) {
        const float cx = p.x + rowW - 15.0f * scale;
        const float cy = p.y + rowH * 0.5f;
        const float a = 3.5f * scale;
        const ImU32 chev = ImGui::GetColorU32(kMuted);
        dl->AddLine(ImVec2(cx - a, cy - a * 0.5f), ImVec2(cx, cy + a * 0.5f), chev, 1.4f);
        dl->AddLine(ImVec2(cx, cy + a * 0.5f), ImVec2(cx + a, cy - a * 0.5f), chev, 1.4f);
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
    const float height = 28.0f * scale_;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float available = ImGui::GetContentRegionAvail().x;
    const std::string hudLabel = T(S_HUD_BUTTON);
    const std::string exitLabel = T(S_EXIT);
    // Buttons grow with their translated label so text is never clipped.
    const float hudWidth = std::max(84.0f * scale_, ImGui::CalcTextSize(hudLabel.c_str()).x + 20.0f * scale_);
    const float exitWidth = std::max(64.0f * scale_, ImGui::CalcTextSize(exitLabel.c_str()).x + 20.0f * scale_);
    const float dragWidth = std::max(80.0f * scale_, available - exitWidth - hudWidth - spacing * 2.0f);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##drag", ImVec2(dragWidth, height));
    DragWindow(in, ImGui::IsItemActivated());
    const std::string titleShown = ElideText(T(S_APP_TITLE), std::max(1.0f, dragWidth - 4.0f * scale_));
    ImGui::GetWindowDrawList()->AddText(ImVec2(p.x, p.y + (height - ImGui::GetFontSize()) * 0.5f),
                                        ImGui::GetColorU32(kText), titleShown.c_str());

    ImGui::SameLine();
    if (ImGui::Button(hudLabel.c_str(), ImVec2(hudWidth, height))) out.toggleHud = true;
    ImGui::SameLine();
    if (ImGui::Button(exitLabel.c_str(), ImVec2(exitWidth, height))) out.requestExit = true;
}

void GUI::DrawColourSlot(AppConfig& cfg, int slot, float width, GuiOutputs& out, bool showTitle) {
    TargetColor& color = cfg.target[slot];
    ImGui::PushID(slot);
    if (showTitle) {
        const std::string titleFull = T(slot == 0 ? S_FULL_HP : S_HALF_HP);
        const std::string title = ElideText(titleFull.c_str(), width);
        ImGui::TextColored(kMuted, "%s", title.c_str());
        if (title != titleFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", titleFull.c_str());
    }
    int rgb[3] = {color.r, color.g, color.b};
    if (RgbFields(rgb, width, scale_)) {
        color.r = static_cast<std::uint8_t>(std::clamp(rgb[0], 0, 255));
        color.g = static_cast<std::uint8_t>(std::clamp(rgb[1], 0, 255));
        color.b = static_cast<std::uint8_t>(std::clamp(rgb[2], 0, 255));
        color.set = true;
    }
    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale_));
    const UINT pickerKey = slot == 0 ? cfg.hkPick1 : cfg.hkPick2;
    const std::string pickFull = Fmt1(S_PICK_KEY, KeyName(pickerKey));
    const std::string pickShown = ElideText(pickFull.c_str(), std::max(1.0f, width - 14.0f * scale_));
    if (ImGui::Button(pickShown.c_str(), ImVec2(width, 28.0f * scale_))) {
        out.pickColorSlot = slot;
    }
    if (pickShown != pickFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", pickFull.c_str());
    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale_));
    // The swatch line is always reserved (empty box until a colour is set) so
    // the section height never changes when a colour gets picked.
    DrawSwatchHex(color.r, color.g, color.b, color.set, width, scale_);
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
    } else if (slot >= 10 && slot <= 18) {
        // Every hotkey accepts a keyboard key, a mouse button or a controller
        // button; only duplicates with other hotkeys are rejected.
        if (usedByHotkey(captured, slot == 18)) {
            reject(S_RESERVED_KEY, capturedName);
        } else if (slot == 10) {
            cfg.hkArm = captured;
        } else if (slot == 11) {
            cfg.hkMenu = captured;
        } else if (slot == 12) {
            cfg.hkBox = captured;
        } else if (slot == 13) {
            cfg.hkPick1 = captured;
        } else if (slot == 14) {
            cfg.hkPick2 = captured;
        } else if (slot == 15) {
            cfg.hkHide = captured;
        } else if (slot == 16) {
            cfg.hkInvis = captured;
        } else if (slot == 17) {
            cfg.hkHudLock = captured;
        } else if (slot == 18) {
            cfg.hkAutoPick = captured;
        }
    }
    recorder_.Cancel();
}

void GUI::DrawKeybindRow(AppConfig& cfg, const char* label, UINT& key, int slot, bool keyboardOnly,
                         const GuiInputs& in, bool allowPad, const char* valueOverride) {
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
    const std::string labelShown = ElideText(label, std::max(0.0f, keyX - p.x - gap));
    const float textY = p.y + (rowH - ImGui::GetFontSize()) * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(ImVec2(p.x, textY), ImGui::GetColorU32(kMuted), labelShown.c_str());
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
    const bool hovered = ImGui::IsItemHovered();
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
    const ImU32 bg = ImGui::GetColorU32(recording ? kAccentBg : (hovered ? kSurfaceHover : kSurfaceHi));
    const ImU32 border = ImGui::GetColorU32(recording ? kAccentDim : (hovered ? kBorderHi : kBorder));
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

void GUI::DrawHotkeyRow(AppConfig& cfg, const char* label, UINT& key, int slot, const GuiInputs& in) {
    // Every hotkey accepts a keyboard key, a mouse button or a controller
    // button, the same way as the other binds.
    DrawKeybindRow(cfg, label, key, slot, false, in, true, nullptr);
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
            const bool tutorialDone = cfg.tutorialDone;
            cfg = AppConfig{};
            cfg.tutorialDone = tutorialDone;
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

    const float padX = 12.0f * scale_;
    const float padY = 10.0f * scale_;
    const float statusH = 20.0f * scale_;
    const float armH = 32.0f * scale_;
    const float triggerBoxH = 44.0f * scale_;
    const float replayH = 28.0f * scale_;
    const float gap = 8.0f * scale_;
    const float spacingY = ImGui::GetStyle().ItemSpacing.y;
    const float extra = std::max(0.0f, gap - spacingY);
    // Height follows the exact content stack: status line, Arm button, the
    // two trigger boxes on one row, and Replay tutorial. Both the item spacing
    // after every row and the spacer dummies are counted, so the last button
    // always ends above the card's bottom padding.
    const float cardH = padY * 2.0f + statusH + armH + triggerBoxH + replayH + extra * 3.0f +
                        spacingY * 6.0f + 2.0f * scale_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kSurface);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f * scale_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
    ImGui::BeginChild("##status_card", ImVec2(0.0f, cardH), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    // Row 1: status dot, status word, quiet meta on the right. The meta is
    // elided so it can never overlap the status word at narrow widths.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float availW = ImGui::GetContentRegionAvail().x;
        const float fontH = ImGui::GetFontSize();
        const float textY = p.y + (statusH - fontH) * 0.5f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddCircleFilled(ImVec2(p.x + 5.0f * scale_, p.y + statusH * 0.5f), 3.5f * scale_,
                            ImGui::GetColorU32(armed ? kAccent : kDim));
        const std::string stateWord = T(armed ? S_ST_ARMED : S_ST_IDLE);
        dl->AddText(ImVec2(p.x + 16.0f * scale_, textY), ImGui::GetColorU32(armed ? kAccent : kMuted),
                    stateWord.c_str());

        std::string trigger = T(S_NEVER);
        if (status.secondsSinceLastTrigger >= 0.0) trigger = Fmt1(S_AGO, Ago(status.secondsSinceLastTrigger));
        std::string meta = std::string(T(S_LAST_TRIGGER)) + " " + trigger;
        if (scanning) {
            char hz[32]{};
            std::snprintf(hz, sizeof(hz), "  ·  %.0f Hz", status.scanHz);
            meta += hz;
        }
        const float stateRight = p.x + 16.0f * scale_ + ImGui::CalcTextSize(stateWord.c_str()).x;
        const std::string metaShown = ElideText(meta.c_str(), std::max(0.0f, p.x + availW - stateRight - 12.0f * scale_));
        if (!metaShown.empty()) {
            const float mw = ImGui::CalcTextSize(metaShown.c_str()).x;
            dl->AddText(ImVec2(p.x + availW - mw, textY), ImGui::GetColorU32(kMuted), metaShown.c_str());
        }
        ImGui::Dummy(ImVec2(availW, statusH));
        ImGui::Dummy(ImVec2(0.0f, extra));
    }

    // Row 2: arm / disarm.
    const std::string armLabel = armed ? Fmt1(S_ARM_ARMED, KeyName(cfg.hkArm)) : Fmt1(S_ARM_IDLE, KeyName(cfg.hkArm));
    const std::string armShown = ElideText(armLabel.c_str(), std::max(1.0f, ImGui::GetContentRegionAvail().x - 16.0f * scale_));
    if (armed) PushAccentButton();
    if (ImGui::Button(armShown.c_str(), ImVec2(-FLT_MIN, armH))) out.toggleEnabled = true;
    if (armed) PopAccentButton();
    if (armShown != armLabel && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", armLabel.c_str());
    ImGui::Dummy(ImVec2(0.0f, extra));

    // Two equal trigger key boxes side by side directly below Arm / Stop.
    {
        const float boxGap = 8.0f * scale_;
        const float boxW = std::max(1.0f, (ImGui::GetContentRegionAvail().x - boxGap) * 0.5f);
        DrawTriggerBox(cfg, T(S_AUTOSHOOT_KEY), cfg.autoShootKey, 4, boxW, in);
        ImGui::SameLine(0.0f, boxGap);
        DrawTriggerBox(cfg, T(S_AUTOSHOOT_WALL_KEY), cfg.autoWallKey, 5, boxW, in);
    }
    ImGui::Dummy(ImVec2(0.0f, extra));

    // Row 3: Replay tutorial. Invis lives once, inside the Window section.
    const std::string replayFull = T(S_REPLAY_TUTORIAL);
    const std::string replayShown =
        ElideText(replayFull.c_str(), std::max(1.0f, ImGui::GetContentRegionAvail().x - 16.0f * scale_));
    if (ImGui::Button(replayShown.c_str(), ImVec2(-FLT_MIN, replayH))) {
        tutorialRequest_ = true;
    }
    if (replayShown != replayFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", replayFull.c_str());

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void GUI::DrawResizeGrip(AppConfig& cfg, const GuiInputs& in, bool hud) {
    if (!in.hwnd || recorder_.Active()) return;
    if (hud && cfg.hudLocked) return;
    if (!ImGui::IsMouseDown(0)) resizeDragging_ = false;

    const float grip = 18.0f * scale_;
    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    const ImVec2 gp(wp.x + ws.x - grip, wp.y + ws.y - grip);
    ImGui::SetCursorScreenPos(gp);
    ImGui::PushID(hud ? "##hud_resize" : "##menu_resize");
    ImGui::InvisibleButton("##grip", ImVec2(grip, grip));
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    if (ImGui::IsItemActivated()) {
        GetCursorPos(&resizeCursor_);
        resizeHud_ = hud;
        resizeDragging_ = GetWindowRect(in.hwnd, &resizeStartRect_) != 0;
    }
    if (resizeDragging_ && active && ImGui::IsMouseDown(0)) {
        POINT cursor{};
        GetCursorPos(&cursor);
        const int dx = cursor.x - resizeCursor_.x;
        const int dy = cursor.y - resizeCursor_.y;
        const int startW = static_cast<int>(resizeStartRect_.right - resizeStartRect_.left);
        const int startH = static_cast<int>(resizeStartRect_.bottom - resizeStartRect_.top);
        const int minW = hud ? std::max<int>(kMinHudW, static_cast<int>(std::lround(kMinHudW * scale_)))
                             : std::max<int>(kMinPanelW, static_cast<int>(std::lround(kMinPanelW * scale_)));
        const int minH = hud ? std::max<int>(kMinHudH, static_cast<int>(std::lround(kMinHudH * scale_)))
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
        const int maxW = std::max(minW, static_cast<int>(work.right - resizeStartRect_.left));
        const int maxH = std::max(minH, static_cast<int>(work.bottom - resizeStartRect_.top));
        const int newW = std::clamp(startW + dx, minW, maxW);
        const int newH = std::clamp(startH + dy, minH, maxH);
        SetWindowPos(in.hwnd, HWND_TOPMOST, resizeStartRect_.left, resizeStartRect_.top, newW, newH,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        if (resizeHud_) {
            cfg.hudW = newW;
            cfg.hudH = newH;
        } else {
            cfg.panelW = newW;
            cfg.panelH = newH;
        }
    }
    if (!active) resizeDragging_ = false;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 col = ImGui::GetColorU32(hovered || active ? kBorderHi : kMuted);
    const ImVec2 br(wp.x + ws.x - 4.0f * scale_, wp.y + ws.y - 4.0f * scale_);
    for (int i = 0; i < 3; ++i) {
        const float off = static_cast<float>(i + 1) * 4.0f * scale_;
        dl->AddLine(ImVec2(br.x - off, br.y), ImVec2(br.x, br.y - off), col, 1.3f * scale_);
    }
    ImGui::PopID();
}

void GUI::DrawMenu(AppConfig& cfg, const GuiInputs& in, GuiOutputs& out) {
    PollRecorder(cfg, in);

    DrawHeader(in, out);
    // Red banner on open when a newer version is available.
    if (in.updateBanner && in.updateVersion && *in.updateVersion) {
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
    const float noticeH =
        notice.empty() ? 0.0f : (ImGui::GetTextLineHeight() + ImGui::GetStyle().ItemSpacing.y);
    if (!notice.empty()) {
        ImGui::PushTextWrapPos(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x);
        ImGui::PushStyleColor(ImGuiCol_Text, noticeCol);
        ImGui::TextUnformatted(notice.c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }

    // Licence information is shown in the HUD only (countdown at its top).

    // Language row card: label left, current language right. A click opens the
    // list of the four languages.
    {
        const ImVec2 rowPos = ImGui::GetCursorScreenPos();
        const float rowW = ImGui::GetContentRegionAvail().x;
        const RowCardResult row =
            DrawRowCard("##language_row", T(S_LANGUAGE), LanguageName(cfg.language), true, scale_, kMuted);
        if (row.clicked) ImGui::OpenPopup("##language_popup");
        ImGui::SetNextWindowPos(ImVec2(rowPos.x, rowPos.y + 32.0f * scale_ + 4.0f * scale_));
        ImGui::SetNextWindowSize(ImVec2(rowW, 0.0f));
        ImGui::SetNextWindowFocus();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f * scale_, 6.0f * scale_));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f * scale_);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Border, kBorderHi);
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.070f, 0.075f, 0.086f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Header, kTabActive);
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.120f, 0.140f, 0.172f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, kAccentBg);
        if (ImGui::BeginPopup("##language_popup")) {
            for (int i = 0; i < static_cast<int>(Lang::Count); ++i) {
                const Lang option = static_cast<Lang>(i);
                const bool current = cfg.language == option;
                if (ImGui::Selectable(LanguageName(option), current, ImGuiSelectableFlags_None, ImVec2(0.0f, 26.0f * scale_))) {
                    cfg.language = option;
                    SetLanguage(cfg.language);
                }
                if (current) {
                    ImDrawList* ldl = ImGui::GetWindowDrawList();
                    const ImVec2 a = ImGui::GetItemRectMin();
                    const ImVec2 b = ImGui::GetItemRectMax();
                    const float cx = b.x - 14.0f * scale_;
                    const float cy = (a.y + b.y) * 0.5f;
                    const ImU32 tick = ImGui::GetColorU32(kAccent);
                    ldl->AddLine(ImVec2(cx - 4.0f * scale_, cy + 0.5f * scale_), ImVec2(cx - 1.0f * scale_, cy + 3.5f * scale_), tick, 1.8f);
                    ldl->AddLine(ImVec2(cx - 1.0f * scale_, cy + 3.5f * scale_), ImVec2(cx + 4.0f * scale_, cy - 3.0f * scale_), tick, 1.8f);
                }
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor(5);
        ImGui::PopStyleVar(3);
    }

    // The top bar and licence rows stay fixed. The section list fills the
    // remaining height so the Reset link stays anchored at the bottom, and
    // only the list scrolls when sections are open.
    const float resetH = 20.0f * scale_;
    const float spacingY = ImGui::GetStyle().ItemSpacing.y;
    const float listTop = ImGui::GetCursorScreenPos().y - ImGui::GetWindowPos().y;
    const float availForChild = std::max(
        40.0f * scale_, ImGui::GetContentRegionAvail().y - resetH - spacingY - 2.0f * scale_);
    const float scrollH = availForChild;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    ImGui::BeginChild("##menu_scroll", ImVec2(0.0f, scrollH), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float scrollWinH = ImGui::GetWindowHeight();
    // Paged list: one wheel step moves from one section header to the next.
    // The list always rests with a section header at the top edge, so a
    // scrolled page never starts with a cut row and no header is hidden.
    if (listStopCount_ > 1 && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows |
                                                       ImGuiHoveredFlags_AllowWhenBlockedByPopup)) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0.0f) {
            int next = listSnapIndex_ + (wheel < 0.0f ? 1 : -1);
            next = std::clamp(next, 0, listStopCount_ - 1);
            if (next != listSnapIndex_) {
                listSnapIndex_ = next;
                listScrollFrom_ = ImGui::GetScrollY();
                listScrollTo_ = listStops_[next];
                listScrollStart_ = ImGui::GetTime();
                listScrollAnim_ = true;
            }
        }
    }
    if (listScrollAnim_) {
        const float t = std::clamp(static_cast<float>((ImGui::GetTime() - listScrollStart_) / kSectionScrollSeconds),
                                   0.0f, 1.0f);
        const float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
        ImGui::SetScrollY(std::max(0.0f, listScrollFrom_ + (listScrollTo_ - listScrollFrom_) * ease));
        if (t >= 1.0f) {
            listScrollAnim_ = false;
            ImGui::SetScrollY(listScrollTo_);
        }
    }

    // Page breaks: a gap before a section pushes it to a fresh page so no page
    // ends on a cut row.
    auto SectionSpacer = [&](int k) {
        if (spacers_[k] > 0.01f) ImGui::Dummy(ImVec2(0.0f, spacers_[k]));
    };
    // 1) Colours: Auto Pick is the main way to set the wall colours. Only the
    //    set / not set state is shown here; the colour value and swatch live
    //    in Advanced Settings with the manual picker.
    SectionSpacer(0);
    DrawSection(sections_[0], "##body_colours", T(S_SEC_COLOURS), cfg.secColours, scale_, [&]() {
        const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const float rowH = 24.0f * scale_;
        ImFont* const font = ImGui::GetFont();
        const float fs = ImGui::GetFontSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (int slot = 0; slot < 2; ++slot) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const std::string label = T(slot == 0 ? S_FULL_HP : S_HALF_HP);
            const std::string value = cfg.target[slot].set ? std::string(T(S_SET)) : std::string(T(S_NOT_SET_KEY));
            dl->AddText(font, fs, ImVec2(p.x, p.y + (rowH - fs) * 0.5f), ImGui::GetColorU32(kMuted),
                        ElideText(label.c_str(), availW * 0.6f).c_str());
            const float vw = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, value.c_str()).x;
            dl->AddText(font, fs, ImVec2(p.x + availW - vw, p.y + (rowH - fs) * 0.5f),
                        ImGui::GetColorU32(cfg.target[slot].set ? kText : kDim), value.c_str());
            ImGui::Dummy(ImVec2(availW, rowH));
        }
        const float autoW = ImGui::GetContentRegionAvail().x;
        const std::string autoFull = Fmt1(S_AUTO_PICK, KeyName(cfg.hkAutoPick));
        const std::string autoShown = ElideText(autoFull.c_str(), std::max(1.0f, autoW - 16.0f * scale_));
        PushAccentButton();
        if (ImGui::Button(autoShown.c_str(), ImVec2(autoW, 30.0f * scale_))) out.autoPick = true;
        PopAccentButton();
        if (autoShown != autoFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", autoFull.c_str());
    });

    // 2) Detection. Height can change when the Arm hotkey label changes the
    // single-shot radio option length.
    SectionSpacer(1);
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
        const int modeChoice = ChoiceRow(T(S_FIRE_MODE),
                                         Fmt1(S_SINGLE_SHOT, KeyName(cfg.hkArm)).c_str(), cfg.singleShot,
                                         T(S_REPEAT_ARMED), !cfg.singleShot, scale_);
        if (modeChoice == 0) cfg.singleShot = true;
        else if (modeChoice == 1) cfg.singleShot = false;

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

    }, cfg.hkArm);

    // 3) Scan box. Height can change when the Box hotkey label makes the Reset
    // button move to its own line.
    SectionSpacer(2);
    DrawSection(sections_[2], "##body_scanbox", T(S_SEC_SCANBOX), cfg.secScanBox, scale_, [&]() {
        int x = static_cast<int>(cfg.box.left);
        int y = static_cast<int>(cfg.box.top);
        int w = BoxWidth(cfg.box);
        int h = BoxHeight(cfg.box);
        bool positionChanged = false;
        bool sizeChanged = false;
        {
            const float gutter = 8.0f * scale_;
            const float colW =
                std::max(40.0f * scale_, (ImGui::GetContentRegionAvail().x - gutter * 3.0f) / 4.0f);
            const ImVec2 start = ImGui::GetCursorScreenPos();
            const float labelFs = ImGui::GetFontSize() * kLabelFontFactor;
            const float fieldY = start.y + LabelBlockHeight(scale_);
            const char* heads[4] = {"X", "Y", "W", "H"};
            for (int i = 0; i < 4; ++i) {
                ImGui::GetWindowDrawList()->AddText(nullptr, labelFs,
                                                    ImVec2(start.x + i * (colW + gutter), start.y),
                                                    ImGui::GetColorU32(kMuted), heads[i]);
            }
            int* values[4] = {&x, &y, &w, &h};
            const char* ids[4] = {"##x", "##y", "##w", "##h"};
            for (int i = 0; i < 4; ++i) {
                ImGui::SetCursorScreenPos(ImVec2(start.x + i * (colW + gutter), fieldY));
                ImGui::PushID(i);
                const bool changed = CenteredInputInt(ids[i], values[i], colW, i < 2 ? -100000 : 1, 100000);
                ImGui::PopID();
                if (i < 2) positionChanged |= changed;
                else sizeChanged |= changed;
            }
            const float frameH = ImGui::GetFrameHeight();
            ImGui::SetCursorScreenPos(
                ImVec2(start.x, fieldY + frameH + ImGui::GetStyle().ItemSpacing.y));
        }
        if (positionChanged) cfg.box = RECT{x, y, x + BoxWidth(cfg.box), y + BoxHeight(cfg.box)};
        if (sizeChanged) ResizeBoxAroundCenter(cfg.box, std::max(1, w), std::max(1, h));
        if (positionChanged || sizeChanged) ClampConfig(cfg);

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
            cfg.box = RECT{470, 130, 1450, 951};
            ClampConfig(cfg);
        }
        if (resetBoxShown != resetBoxFull && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", resetBoxFull.c_str());
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar();

        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        ScanColourBlock(T(S_BOX_COLOUR), cfg.boxR, cfg.boxG, cfg.boxB, ImGui::GetContentRegionAvail().x, scale_);
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        CheckboxFit(T(S_BOX_ACTIVE_COLOR), &cfg.boxActiveColor);
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        ImGui::BeginDisabled(!cfg.boxActiveColor);
        ScanColourBlock(T(S_BOX_ACTIVE_COLOR_LABEL), cfg.boxActiveR, cfg.boxActiveG, cfg.boxActiveB,
                        ImGui::GetContentRegionAvail().x, scale_);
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
    SectionSpacer(4);
    DrawSection(sections_[4], "##body_hotkeys", T(S_SEC_HOTKEYS), cfg.secHotkeys, scale_, [&]() {
        DrawHotkeyRow(cfg, T(S_HK_ARM), cfg.hkArm, 10, in);
        DrawHotkeyRow(cfg, T(S_HK_MENU), cfg.hkMenu, 11, in);
        DrawHotkeyRow(cfg, T(S_HK_BOX), cfg.hkBox, 12, in);
        DrawHotkeyRow(cfg, T(S_HK_PICK1), cfg.hkPick1, 13, in);
        DrawHotkeyRow(cfg, T(S_HK_PICK2), cfg.hkPick2, 14, in);
        DrawHotkeyRow(cfg, T(S_HK_HIDE), cfg.hkHide, 15, in);
        // Auto Pick trigger accepts a keyboard key (no mouse button) or a
        // controller button.
        DrawKeybindRow(cfg, T(S_HK_AUTO_PICK), cfg.hkAutoPick, 18, true, in, true, nullptr);
    });

    // 6) Keybinds. The warning row keeps its height in both cases so the
    //    section never changes height when the same-key warning appears.
    SectionSpacer(5);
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
                if (ImGui::Button(shown.c_str(), ImVec2(qThird, qH))) SwitchBindProfile(cfg, profile);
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
        DrawKeybindRow(cfg, T(S_SHOOT_KEY), cfg.shootKey, 0, false, in);
        DrawKeybindRow(cfg, T(S_WALL_KEY), cfg.wallKey, 1, false, in);
        DrawKeybindRow(cfg, T(S_PLACE_KEY), cfg.placeKey, 2, false, in);
        DrawKeybindRow(cfg, T(S_PUMP_KEY), cfg.pumpKey, 3, false, in);
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        // Memorized builds: the three build keys used by the Experimental
        // mechanic, also listed in the Experimental tab.
        DrawKeybindRow(cfg, T(S_STAIR_KEY), cfg.stairKey, 19, false, in);
        DrawKeybindRow(cfg, T(S_CONE_KEY), cfg.coneKey, 20, false, in);
        DrawKeybindRow(cfg, T(S_FLOOR_KEY), cfg.floorKey, 21, false, in);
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

    // 6b) Experimental: memorized builds. Enable toggle plus the Stair, Cone
    //     and Floor keybinds (same binds as the Keybinds tab).
    SectionSpacer(10);
    DrawSection(sections_[10], "##body_experimental", T(S_SEC_EXPERIMENTAL), cfg.secExperimental, scale_, [&]() {
        CheckboxFit(T(S_EXPERIMENTAL_ENABLE), &cfg.experimentalBuilds);
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale_));
        DrawKeybindRow(cfg, T(S_STAIR_KEY), cfg.stairKey, 19, false, in);
        DrawKeybindRow(cfg, T(S_CONE_KEY), cfg.coneKey, 20, false, in);
        DrawKeybindRow(cfg, T(S_FLOOR_KEY), cfg.floorKey, 21, false, in);
    });

    // 7) Window: Invis state and Invis hotkey. PixelMacro has no open/close animation.
    SectionSpacer(6);
    DrawSection(sections_[6], "##body_window", T(S_SEC_WINDOW), cfg.secWindow, scale_, [&]() {
        const std::string state = Fmt2(S_INVIS, T(in.invis ? S_ON : S_OFF), KeyName(cfg.hkInvis));
        ImGui::TextColored(kMuted, "%s", state.c_str());
        DrawHotkeyRow(cfg, T(S_HK_INVIS), cfg.hkInvis, 16, in);
        DrawHotkeyRow(cfg, T(S_HK_HUD_LOCK), cfg.hkHudLock, 17, in);
        CheckboxFit(T(S_HUD_LOCK_OPTION), &cfg.hudLocked);
        CheckboxFit(T(S_HIDE_TO_TRAY), &cfg.hideToTray);
        CheckboxFit(T(S_HIDE_FROM_TASKBAR), &cfg.hideFromTaskbar);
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
    });

    // 7b) Advanced Settings: manual colour picker (3x3 pixels, 3 right and 3
    //     down), colour tolerance and miss threshold. Same behaviour and same
    //     saved values as before; the tutorial still applies its best settings.
    SectionSpacer(3);
    DrawSection(sections_[3], "##body_advanced", T(S_SEC_ADVANCED), cfg.secAdvanced, scale_, [&]() {
        const float advW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + advW);
        ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
        ImGui::TextUnformatted(T(S_ADV_WARNING));
        ImGui::PopStyleColor();
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted(T(S_ADV_MANUAL_INFO));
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
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.23f, 0.25f, 0.30f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.23f, 0.25f, 0.30f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.23f, 0.25f, 0.30f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.34f, 0.37f, 0.43f, 1.0f));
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
    SectionSpacer(8);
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
            PopAccentButton();
            ImGui::EndDisabled();
        } else if (in.updateState == 7) {
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
            PushAccentButton();
            if (ImGui::Button(T(S_UPDATE_RESTART), ImVec2(-FLT_MIN, 30.0f * scale_))) out.applyUpdate = true;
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
        CheckboxFit(T(S_CONTENT_HIDDEN_OPTION), &cfg.installHidden);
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
        ImGui::EndDisabled();
        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale_));
        if (ImGui::Button(T(S_CONTENT_OPEN_HIDDEN), ImVec2(-FLT_MIN, 30.0f * scale_))) out.openHidden = true;
    }, static_cast<unsigned int>(in.updateState) + 16u * static_cast<unsigned int>(in.hiddenState));

    // 8 px bottom padding inside the scroll list so the last row never touches the edge.
    ImGui::Dummy(ImVec2(0.0f, 8.0f * scale_));
    listContentH_ = std::max(0.0f, ImGui::GetCursorPosY() - spacingY);
    // Paged list: whole sections are packed into pages. A section that would
    // be cut at the bottom edge is pushed to the next page by a gap, so the
    // page bottom always lands between sections, and every page starts on a
    // section header.
    float stopsTmp[12];
    int stopN = 0;
    stopsTmp[stopN++] = 0.0f;
    float newGap[11] = {};
    float pageTop = 0.0f;
    int openSections = 0;
    {
        struct SecRef {
            int idx;
            float y;
            float end;
        };
        SecRef refs[11];
        int rn = 0;
        for (int k = 0; k < 11; ++k) {
            const SectionUi& sec = sections_[k];
            if (sec.initialized && !sec.title.empty()) refs[rn++] = {k, sec.headerContentY, 0.0f};
        }
        for (int x = 1; x < rn; ++x) {
            SecRef t = refs[x];
            int j = x - 1;
            while (j >= 0 && refs[j].y > t.y) {
                refs[j + 1] = refs[j];
                --j;
            }
            refs[j + 1] = t;
        }
        // Work in base coordinates (without the page-break gaps) so the gaps
        // are the same on every frame and the layout never oscillates.
        float cumOld = 0.0f;
        for (int x = 0; x < rn; ++x) {
            refs[x].y -= cumOld;
            cumOld += spacers_[refs[x].idx];
        }
        const float listEnd = ImGui::GetCursorPosY() - spacingY - cumOld;
        for (int x = 0; x < rn; ++x) refs[x].end = (x + 1 < rn) ? (refs[x + 1].y - spacingY) : listEnd;
        float cumNew = 0.0f;
        for (int x = 0; x < rn; ++x) {
            if (sections_[refs[x].idx].lastOpen) ++openSections;
            if (refs[x].end > pageTop + scrollWinH - 1.0f && refs[x].y > pageTop + 0.5f) {
                newGap[refs[x].idx] = std::max(0.0f, pageTop + scrollWinH + 1.0f - refs[x].y);
                pageTop = pageTop + scrollWinH + 1.0f;
                stopsTmp[stopN++] = pageTop + cumNew;
            }
            cumNew += newGap[refs[x].idx];
        }
    }
    // Bottom room so the last page stop can rest at the top of the view.
    float sumOld = 0.0f;
    float sumNew = 0.0f;
    for (int k = 0; k < 11; ++k) {
        sumOld += spacers_[k];
        sumNew += newGap[k];
    }
    const float padBottom =
        std::max(1.0f, stopsTmp[stopN - 1] + scrollWinH - (ImGui::GetCursorPosY() - sumOld + sumNew));
    ImGui::Dummy(ImVec2(0.0f, padBottom));
    for (int k = 0; k < 11; ++k) spacers_[k] = newGap[k];
    listStopCount_ = stopN;
    for (int x = 0; x < stopN; ++x) listStops_[x] = stopsTmp[x];
    // The section that was just opened (and is now fully open) asks for one
    // shared smooth scroll that puts its header at the top of the list.
    bool anySectionAnim = false;
    for (const SectionUi& section : sections_) {
        if (!section.initialized) continue;
        const float target = section.lastOpen ? 1.0f : 0.0f;
        if (section.anim != target || section.animTo != target) anySectionAnim = true;
    }
    for (SectionUi& section : sections_) {
        if (!section.initialized || !section.scrollPending) continue;
        if (!section.lastOpen) {
            section.scrollPending = false;
            continue;
        }
        if (section.anim < 1.0f) continue;
        section.scrollPending = false;
        for (int i = 0; i < listStopCount_; ++i) {
            if (std::fabs(listStops_[i] - section.headerContentY) < 0.5f) listSnapIndex_ = i;
        }
        const float cur = ImGui::GetScrollY();
        if (std::fabs(listStops_[listSnapIndex_] - cur) > 0.5f) {
            listScrollFrom_ = cur;
            listScrollTo_ = listStops_[listSnapIndex_];
            listScrollStart_ = ImGui::GetTime();
            listScrollAnim_ = true;
        }
    }
    // Rest on the current stop: keeps the header at the top after sections
    // open, close or the list is re-laid out.
    if (!listScrollAnim_ && !anySectionAnim && listStopCount_ > 0) {
        int idx = std::clamp(listSnapIndex_, 0, listStopCount_ - 1);
        const float maxScroll = ImGui::GetScrollMaxY();
        if (maxScroll <= 0.5f || openSections == 0) {
            idx = 0; // short or fully collapsed content: always rest at the top
        } else {
            while (idx > 0 && listStops_[idx] > maxScroll + 0.5f) --idx;
        }
        listSnapIndex_ = idx;
        const float want = listStops_[idx];
        if (std::fabs(ImGui::GetScrollY() - want) > 0.5f) ImGui::SetScrollY(want);
    }
    // Opaque bottom band: hides a row that the page edge would cut in half.
    {
        const bool moreBelow = ImGui::GetScrollY() < ImGui::GetScrollMaxY() - 0.5f;
        if (moreBelow) {
            ImDrawList* fadeDl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos();
            const ImVec2 ws = ImGui::GetWindowSize();
            ImVec4 bgc = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
            bgc.w = 1.0f;
            const float bandH = 34.0f * scale_;
            fadeDl->AddRectFilled(ImVec2(wp.x, wp.y + ws.y - bandH), ImVec2(wp.x + ws.x, wp.y + ws.y),
                                  ImGui::GetColorU32(bgc));
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();

    // Reset follows the list as a quiet text link (asks before clearing settings).
    // Leave the bottom-right corner free so the resize grip never covers it.
    {
        const float availLinkW = ImGui::GetContentRegionAvail().x;
        const float linkW = std::max(1.0f, availLinkW - 20.0f * scale_);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID("##reset_link");
        ImGui::InvisibleButton("##reset", ImVec2(linkW, resetH));
        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        ImGui::PopID();
        const char* text = T(S_RESET);
        const float tw = ImGui::CalcTextSize(text).x;
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(p.x + (linkW - tw) * 0.5f, p.y + (resetH - ImGui::GetFontSize()) * 0.5f),
            ImGui::GetColorU32(hovered ? kText : kMuted), text);
        if (clicked) resetPopupRequested_ = true;
    }
    out.menuHeight = static_cast<int>(
        std::lround(listTop + listContentH_ + spacingY + resetH + 16.0f * scale_ - noticeH));

    DrawResetConfirm(cfg, out);
}

} // namespace pm
