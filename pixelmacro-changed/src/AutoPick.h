#pragma once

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
// top-down BGRA8 frame, then reads the pixel 3 right and 3 down from the
// bar's top-left corner. Returns false when no health bar is found. When
// `roiOverride` is given (frame pixel coordinates), only that area is scanned.
bool DetectHealthBar(const std::uint8_t* pixels, int width, int height, int stride, AutoPickResult& out,
                     const RECT* roiOverride = nullptr);

// Takes one screenshot of the virtual desktop (DXGI Desktop Duplication, with
// a GDI BitBlt fallback when DXGI is unavailable). Output is top-down BGRA8.
bool CaptureScreenForAutoPick(int& originX, int& originY, int& width, int& height,
                              std::vector<std::uint8_t>& pixels, int& stride, std::string& error);

} // namespace pm
