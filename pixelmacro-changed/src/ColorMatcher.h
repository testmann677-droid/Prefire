#pragma once

#include "Types.h"
#include <cstdint>

namespace pm {

// Per-channel tolerance expressed as a lower bound plus a span. Matching uses
// unsigned wrap-around arithmetic, which is branch free and vectorisable.
struct ColorBounds {
    std::uint8_t loR = 0, loG = 0, loB = 0;
    std::uint8_t spanR = 0, spanG = 0, spanB = 0;
    bool enabled = false;
};

ColorBounds MakeBounds(const TargetColor& color, int tolerance);

void ScanFrame(const std::uint8_t* pixels, int width, int height, int stride,
               const ColorBounds& a, const ColorBounds& b, bool& foundA, bool& foundB);

} // namespace pm
