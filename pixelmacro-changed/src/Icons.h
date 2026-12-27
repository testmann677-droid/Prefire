// Generated from the Lucide icon font (lucide-static, ISC license).
// Each constant is the UTF-8 glyph of one Lucide icon in that font.
#pragma once

#include "imgui.h"
#include <cmath>

namespace pm {
namespace icons {

constexpr const char* kDroplet = "\xEE\x82\xB4";
constexpr const char* kPalette = "\xEE\x87\x9D";
constexpr const char* kCrosshair = "\xEE\x82\xAC";
constexpr const char* kScan = "\xEE\x89\x97";
constexpr const char* kSliders = "\xEE\x8A\x9A";
constexpr const char* kCommand = "\xEE\x82\x9A";
constexpr const char* kKeyboard = "\xEE\x8A\x84";
constexpr const char* kFlask = "\xEE\x83\x95";
constexpr const char* kAppWindow = "\xEE\x90\xA6";
constexpr const char* kRefresh = "\xEE\x85\x85";
constexpr const char* kDownload = "\xEE\x82\xB2";
constexpr const char* kMouse = "\xEE\x8A\x8E";
constexpr const char* kMouseClick = "\xEE\x84\xA0";
constexpr const char* kGamepad = "\xEE\x83\x9F";
constexpr const char* kPlay = "\xEE\x84\xBC";
constexpr const char* kStop = "\xEE\x85\xA7";
constexpr const char* kCap = "\xEE\x88\xB4";
constexpr const char* kX = "\xEE\x86\xB2";
constexpr const char* kEnter = "\xEE\x82\xA1";
constexpr const char* kArrowRight = "\xEE\x81\x89";
constexpr const char* kArrowLeft = "\xEE\x81\x88";
constexpr const char* kCheck = "\xEE\x81\xAC";
constexpr const char* kCircleCheck = "\xEE\x88\xA6";
constexpr const char* kCircleX = "\xEE\x82\x84";
constexpr const char* kCircleAlert = "\xEE\x81\xB7";
constexpr const char* kLoader = "\xEE\x84\x8A";
constexpr const char* kKey = "\xEE\x92\xA3";
constexpr const char* kLanguages = "\xEE\x83\xBE";
constexpr const char* kScanLine = "\xEE\x89\x98";
constexpr const char* kMonitor = "\xEE\x84\x9D";
constexpr const char* kVolume = "\xEE\x86\xAB";
constexpr const char* kMute = "\xEE\x86\xAC";
constexpr const char* kLock = "\xEE\x84\x8B";
constexpr const char* kUnlock = "\xEE\x84\x8C";
constexpr const char* kDashboard = "\xEE\x87\x81";
constexpr const char* kSettings = "\xEE\x89\x85";
constexpr const char* kRadar = "\xEE\x92\x97";
constexpr const char* kActivity = "\xEE\x80\xB8";
constexpr const char* kSparkles = "\xEE\x90\x92";
constexpr const char* kBrickWall = "\xEE\x96\x81";
constexpr const char* kImage = "\xEE\x83\xB6";
constexpr const char* kChevronDown = "\xEE\x81\xAD";
constexpr const char* kChevronRight = "\xEE\x81\xAF";
constexpr const char* kReset = "\xEE\x85\x88";
constexpr const char* kAlert = "\xEE\x86\x93";
constexpr const char* kScanSearch = "\xEE\x94\xB7";
constexpr const char* kTarget = "\xEE\x86\x80";
constexpr const char* kClock = "\xEE\x82\x87";
constexpr const char* kInfo = "\xEE\x83\xB9";
constexpr const char* kBadgeCheck = "\xEE\x89\x81";
constexpr const char* kParty = "\xEE\x8D\x83";
constexpr const char* kRocket = "\xEE\x8A\x86";
constexpr const char* kZap = "\xEE\x86\xB4";
constexpr const char* kGauge = "\xEE\x86\xBF";
constexpr const char* kEye = "\xEE\x82\xBA";
constexpr const char* kPointer = "\xEE\x87\x83";
constexpr const char* kFocus = "\xEE\x8A\x9E";

// Every icon the UI draws, for the font glyph range builder.
constexpr const char* kAll = "\xEE\x87\x9D""\xEE\x82\xB4\xEE\x82\xAC\xEE\x89\x97\xEE\x8A\x9A\xEE\x82\x9A\xEE\x8A\x84\xEE\x83\x95\xEE\x90\xA6\xEE\x85\x85\xEE\x82\xB2\xEE\x8A\x8E\xEE\x84\xA0\xEE\x83\x9F\xEE\x84\xBC\xEE\x85\xA7\xEE\x88\xB4\xEE\x86\xB2\xEE\x82\xA1\xEE\x81\x89\xEE\x81\x88\xEE\x81\xAC\xEE\x88\xA6\xEE\x82\x84\xEE\x81\xB7\xEE\x84\x8A\xEE\x92\xA3\xEE\x83\xBE\xEE\x89\x98\xEE\x84\x9D\xEE\x86\xAB\xEE\x86\xAC\xEE\x84\x8B\xEE\x84\x8C\xEE\x87\x81\xEE\x89\x85\xEE\x92\x97\xEE\x80\xB8\xEE\x90\x92\xEE\x96\x81\xEE\x83\xB6\xEE\x81\xAD\xEE\x81\xAF\xEE\x85\x88\xEE\x86\x93\xEE\x94\xB7\xEE\x86\x80\xEE\x82\x87\xEE\x83\xB9\xEE\x89\x81\xEE\x8D\x83\xEE\x8A\x86\xEE\x86\xB4\xEE\x86\xBF\xEE\x82\xBA\xEE\x87\x83\xEE\x8A\x9E";

inline int FirstCodepoint(const char* icon) {
    if (icon == nullptr) return 0;
    const unsigned char* s = reinterpret_cast<const unsigned char*>(icon);
    if (s[0] < 0x80) return s[0];
    if ((s[0] & 0xE0) == 0xC0) return ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
    if ((s[0] & 0xF0) == 0xE0) return ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
    return ((s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
}

// Ink box of an icon glyph at `size`: left/top/right/bottom in pixels relative
// to the glyph origin. Lucide glyphs sit high in the line box, so centring by
// the text line height puts them too high; centring by the ink box is exact.
inline bool InkBox(const char* icon, float size, float& x0, float& y0, float& x1, float& y1) {
    ImFont* font = ImGui::GetFont();
    if (font == nullptr || icon == nullptr) return false;
    const int cp = FirstCodepoint(icon);
    if (cp == 0) return false;
    ImFontBaked* baked = font->GetFontBaked(size);
    if (baked == nullptr) return false;
    ImFontGlyph* g = baked->FindGlyphNoFallback(static_cast<ImWchar>(cp));
    if (g == nullptr || !g->Visible) return false;
    // RenderText scales glyph offsets by size / baked->Size, so do the same
    // here. Without it the ink box is wrong whenever the baked size differs
    // from the requested size (fractional DPI scales), and icons drawn in a
    // circle land off-centre.
    const float scale = baked->Size > 0.0f ? size / baked->Size : 1.0f;
    x0 = g->X0 * scale;
    y0 = g->Y0 * scale;
    x1 = g->X1 * scale;
    y1 = g->Y1 * scale;
    return true;
}

// Optical centring: a glyph's ink box is not always its visual centre. A
// diagonal tick reads slightly low-left, a cone reads high-right, arrows read
// better a touch forward. Values are a small fraction of the icon size.
inline void OpticalNudge(const char* icon, float& nx, float& ny) {
    // Lucide glyphs carry a little more ink below the middle of their ink box,
    // so every icon gets a small downward nudge. Icons in circles and ticks
    // read slightly high without it.
    nx = 0.01f;
    ny = 0.025f;
    const int cp = FirstCodepoint(icon);
    // v1.7.26: the scan icon reads too far right, the check too far up and
    // both arrow glyphs sit too high inside their buttons.
    if (cp == FirstCodepoint(kScan) || cp == FirstCodepoint(kScanLine) || cp == FirstCodepoint(kScanSearch)) { nx = -0.10f; ny = 0.06f; }
    else if (cp == FirstCodepoint(kCheck)) { nx = 0.0f; ny = 0.16f; }
    else if (cp == FirstCodepoint(kCircleCheck) || cp == FirstCodepoint(kCircleAlert) || cp == FirstCodepoint(kCircleX)) { nx = 0.0f; ny = 0.05f; }
    else if (cp == FirstCodepoint(kParty)) { nx = -0.02f; ny = 0.04f; }
    else if (cp == FirstCodepoint(kKey)) { nx = 0.0f; ny = 0.04f; }
    else if (cp == FirstCodepoint(kArrowRight)) { nx = 0.03f; ny = 0.20f; }
    else if (cp == FirstCodepoint(kArrowLeft)) { nx = -0.03f; ny = 0.20f; }
    else if (cp == FirstCodepoint(kDownload)) { nx = 0.0f; ny = 0.04f; }
    else if (cp == FirstCodepoint(kMouse) || cp == FirstCodepoint(kMouseClick)) { nx = 0.0f; ny = 0.04f; }
    else if (cp == FirstCodepoint(kKeyboard) || cp == FirstCodepoint(kGamepad) || cp == FirstCodepoint(kMonitor)) { nx = 0.0f; ny = 0.03f; }
    else if (cp == FirstCodepoint(kAppWindow) || cp == FirstCodepoint(kEye)) { nx = 0.0f; ny = 0.03f; }
    else if (cp == FirstCodepoint(kX)) { nx = 0.0f; ny = 0.03f; }
}

// Width of the icon ink at `size`. Use it for layout so the gap between an
// icon and its label is the same in every row.
inline float Width(const char* icon, float size) {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (InkBox(icon, size, x0, y0, x1, y1)) return std::max(1.0f, x1 - x0);
    if (icon == nullptr) return 0.0f;
    ImFont* font = ImGui::GetFont();
    if (font == nullptr) return 0.0f;
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, icon).x;
}

inline ImVec2 Measure(const char* icon, float size) {
    if (icon == nullptr) return ImVec2(0.0f, 0.0f);
    return ImVec2(Width(icon, size), size);
}

// Draws an icon with its ink box top-left at pos.
inline void Draw(ImDrawList* dl, const char* icon, const ImVec2& pos, float size, ImU32 col) {
    if (dl == nullptr || icon == nullptr) return;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (InkBox(icon, size, x0, y0, x1, y1)) {
        dl->AddText(nullptr, size, ImVec2(std::floor(pos.x - x0), std::floor(pos.y - y0)), col, icon);
        return;
    }
    dl->AddText(nullptr, size, ImVec2(std::floor(pos.x), std::floor(pos.y)), col, icon);
}

// Draws an icon so its ink box is centred on `centre`, with a small optical
// correction for glyphs whose visual weight is not in the middle of the ink.
inline void DrawCentered(ImDrawList* dl, const char* icon, const ImVec2& centre, float size, ImU32 col) {
    if (dl == nullptr || icon == nullptr) return;
    float nx = 0.0f, ny = 0.0f;
    OpticalNudge(icon, nx, ny);
    const ImVec2 c(centre.x + nx * size, centre.y + ny * size);
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (InkBox(icon, size, x0, y0, x1, y1)) {
        dl->AddText(nullptr, size,
                    ImVec2(std::floor(c.x - (x0 + x1) * 0.5f), std::floor(c.y - (y0 + y1) * 0.5f)), col, icon);
        return;
    }
    const ImVec2 sz = Measure(icon, size);
    dl->AddText(nullptr, size, ImVec2(std::floor(c.x - sz.x * 0.5f), std::floor(c.y - sz.y * 0.5f)), col, icon);
}

// Draws an icon with its ink left edge at `leftX` and its ink vertically
// centred on `cy`, so icon columns and labels line up exactly.
inline void DrawLeft(ImDrawList* dl, const char* icon, float leftX, float cy, float size, ImU32 col) {
    if (dl == nullptr || icon == nullptr) return;
    float nx = 0.0f, ny = 0.0f;
    OpticalNudge(icon, nx, ny);
    const float ccy = cy + ny * size;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (InkBox(icon, size, x0, y0, x1, y1)) {
        dl->AddText(nullptr, size,
                    ImVec2(std::floor(leftX - x0), std::floor(ccy - (y0 + y1) * 0.5f)), col, icon);
        return;
    }
    DrawCentered(dl, icon, ImVec2(leftX + Width(icon, size) * 0.5f, ccy), size, col);
}

} // namespace icons
} // namespace pm
