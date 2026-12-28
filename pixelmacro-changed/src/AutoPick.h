#pragma once

#include "ColorMatcher.h"
#include "Types.h"
#include <cstdint>
#include <string>
#include <vector>

namespace pm {

// Fixed offset from the health bar's top-left corner (3 right, 3 down).
constexpr int kAutoPickOffsetX = 3;
constexpr int kAutoPickOffsetY = 3;

struct AutoPickResult {
    bool found = false;
    int slot = -1; // 0 = full hp (green bar), 1 = half hp (orange bar)
    int barLeft = 0;
    int barTop = 0;
    int barWidth = 0;
    int barHeight = 0;
    int sampleX = 0;
    int sampleY = 0;
    TargetColor color{};
};

// Finds a horizontal green or orange health bar in the middle area of a
// top-down BGRA8 frame, then reads the 3x3 pixel block centred 3 right and
// 3 down from the bar's top-left corner and stores the average of the bar
// pixels in that block.
// Returns false when no health bar is found. When
// `roiOverride` is given (frame pixel coordinates), only that area is scanned.
// `preferSlot`: -1 = any bar, 0 = green (full health) bar only, 1 = orange
// (damaged wall) bar only. Setup / Rescan / Auto Pick pass the wanted slot so
// the damaged-wall scan never picks a green bar by mistake.
bool DetectHealthBar(const std::uint8_t* pixels, int width, int height, int stride, AutoPickResult& out,
                     const RECT* roiOverride = nullptr, int preferSlot = -1);

// Live scan for the macro engine. It applies the same picking rule as
// DetectHealthBar to a whole frame (the scan box): find the green health bar
// and the orange health bar, go to the bar's top-left corner (the first green
// or orange bar pixel, top to bottom then left to right), move 3 pixels right
// and 3 pixels down, and read the average of the 3x3 block there. The picked
// colour is compared with
// the stored wall colours: greenTarget for the green bar, orangeTarget for the
// orange bar. No other pixel in the frame can set foundGreen or foundOrange.
// When one target colour is not set, its flag mirrors the old ScanFrame rule
// (always true while the other target is enabled). The scan never uses the
// corner pixel itself and does not allocate memory.
void ScanTargets(const std::uint8_t* pixels, int width, int height, int stride,
                 const ColorBounds& greenTarget, const ColorBounds& orangeTarget,
                 bool& foundGreen, bool& foundOrange);

// Takes one screenshot of the virtual desktop (DXGI Desktop Duplication, with
// a GDI BitBlt fallback when DXGI is unavailable). Output is top-down BGRA8.
bool CaptureScreenForAutoPick(int& originX, int& originY, int& width, int& height,
                              std::vector<std::uint8_t>& pixels, int& stride, std::string& error);

} // namespace pm
