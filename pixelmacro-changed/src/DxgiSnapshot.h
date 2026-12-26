#pragma once

#include <cstdint>
#include <string>

namespace pm {

// Captures the whole virtual desktop with the DXGI Desktop Duplication API
// only. `pixels` must point at a top-down BGRA8 buffer of width*height pixels
// with `stride` bytes per row. Displays that cannot be duplicated are left
// black; false is returned only when no display could be captured.
bool CaptureDesktopSnapshot(int originX, int originY, int width, int height, std::uint8_t* pixels,
                            int stride, std::string& error);

} // namespace pm
