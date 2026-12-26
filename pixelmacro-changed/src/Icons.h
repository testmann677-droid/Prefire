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

inline ImVec2 Measure(const char* icon, float size) {
    if (icon == nullptr) return ImVec2(0.0f, 0.0f);
    ImFont* font = ImGui::GetFont();
    if (font == nullptr) return ImVec2(0.0f, 0.0f);
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, icon);
}

// Draws an icon with its top-left corner at pos.
inline void Draw(ImDrawList* dl, const char* icon, const ImVec2& pos, float size, ImU32 col) {
    if (dl == nullptr || icon == nullptr) return;
    dl->AddText(nullptr, size, ImVec2(std::floor(pos.x), std::floor(pos.y)), col, icon);
}

// Draws an icon centred on a point.
inline void DrawCentered(ImDrawList* dl, const char* icon, const ImVec2& centre, float size, ImU32 col) {
    if (dl == nullptr || icon == nullptr) return;
    const ImVec2 sz = Measure(icon, size);
    dl->AddText(nullptr, size, ImVec2(std::floor(centre.x - sz.x * 0.5f), std::floor(centre.y - sz.y * 0.5f)), col, icon);
}

} // namespace icons
} // namespace pm
