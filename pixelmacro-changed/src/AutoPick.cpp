#include "AutoPick.h"

#include "DxgiSnapshot.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace pm {
namespace {

enum class BarKind { None, Green, Orange };

// Health bar colours: bright green at full HP, orange at lower HP. Tuned so
// the game's green/orange bars match while grey walls and UI stay out.
BarKind KindOf(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    if (g >= 115 && g - r >= 35 && g - b >= 35) return BarKind::Green;
    // The orange health bar (damaged wall) ranges from bright amber to deep
    // orange depending on lighting, so the window is wider than before.
    if (r >= 150 && g >= 65 && g <= 215 && r - g >= 35 && g - b >= 35 && r - b >= 90 && r >= g) {
        return BarKind::Orange;
    }
    return BarKind::None;
}

struct Bar {
    BarKind kind = BarKind::None;
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
    int lastRow = -1;
    int width() const { return right - left; }
    int height() const { return bottom - top; }
};

} // namespace

bool DetectHealthBar(const std::uint8_t* pixels, int width, int height, int stride, AutoPickResult& out,
                     const RECT* roiOverride) {
    out = AutoPickResult{};
    if (!pixels || width <= 0 || height <= 0 || stride < width * 4) return false;

    // "Around the middle of the screen": the central area, away from the
    // corners and the very edges where other UI lives. With an analyzer box,
    // the same scan runs only inside that box.
    int roiX0 = width * 18 / 100;
    int roiX1 = std::max(roiX0 + 1, width * 82 / 100);
    int roiY0 = height * 20 / 100;
    int roiY1 = std::max(roiY0 + 1, height * 80 / 100);
    if (roiOverride) {
        roiX0 = std::clamp(static_cast<int>(roiOverride->left), 0, width);
        roiY0 = std::clamp(static_cast<int>(roiOverride->top), 0, height);
        roiX1 = std::clamp(static_cast<int>(roiOverride->right), roiX0, width);
        roiY1 = std::clamp(static_cast<int>(roiOverride->bottom), roiY0, height);
        if (roiX1 - roiX0 < 2 || roiY1 - roiY0 < 2) return false;
    }

    const int minRun = std::max(12, width / 80);
    // The HP numbers and the thin separator are drawn over the bar, splitting
    // its colour into short pieces. A run may bridge a small neutral gap (white
    // text, dark separator or their anti-aliased edge) up to this width.
    const int maxGap = std::clamp(width / 45, 12, 64);
    const int maxBarH = std::clamp(height / 8, 12, 80);

    std::vector<Bar> bars;
    bars.reserve(16);

    for (int y = roiY0; y < roiY1; ++y) {
        const std::uint8_t* row = pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride);
        int x = roiX0;
        while (x < roiX1) {
            const std::uint8_t* p = row + static_cast<std::size_t>(x) * 4u;
            const BarKind kind = KindOf(p[2], p[1], p[0]);
            if (kind == BarKind::None) {
                ++x;
                continue;
            }
            const int runStart = x;
            while (x < roiX1) {
                const std::uint8_t* q = row + static_cast<std::size_t>(x) * 4u;
                if (KindOf(q[2], q[1], q[0]) != kind) break;
                ++x;
            }
            // Gap-tolerant merge for the orange bar: bridge neutral pixels
            // (HP text over the bar, separator line) into the next orange run.
            if (kind == BarKind::Orange) {
                for (;;) {
                    int g = x;
                    while (g < roiX1 && g - x < maxGap) {
                        const std::uint8_t* q = row + static_cast<std::size_t>(g) * 4u;
                        const BarKind bridge = KindOf(q[2], q[1], q[0]);
                        if (bridge == BarKind::Orange) break;
                        if (bridge != BarKind::None) { g = x; break; }
                        const int rr = q[2], gg = q[1], bb = q[0];
                        const int mn = std::min(rr, std::min(gg, bb));
                        const int mx = std::max(rr, std::max(gg, bb));
                        if (mx - mn > 110) { g = x; break; } // a different colour: not text
                        ++g;
                    }
                    if (g >= roiX1 || g - x >= maxGap) break;
                    const std::uint8_t* q = row + static_cast<std::size_t>(g) * 4u;
                    if (KindOf(q[2], q[1], q[0]) != BarKind::Orange) break;
                    while (g < roiX1) {
                        const std::uint8_t* r2 = row + static_cast<std::size_t>(g) * 4u;
                        if (KindOf(r2[2], r2[1], r2[0]) != BarKind::Orange) break;
                        ++g;
                    }
                    x = g;
                }
            }
            const int runEnd = x;
            if (runEnd - runStart < minRun) continue;

            // A bar is made of matching runs on consecutive rows with almost
            // the same left and right edge.
            Bar* match = nullptr;
            for (Bar& bar : bars) {
                if (bar.kind != kind || bar.lastRow != y - 1) continue;
                if (bar.height() >= maxBarH) continue;
                if (std::abs(bar.left - runStart) > 10 || std::abs(bar.right - runEnd) > 14) continue;
                match = &bar;
                break;
            }
            if (match) {
                match->lastRow = y;
                match->bottom = y + 1;
            } else {
                Bar bar;
                bar.kind = kind;
                bar.left = runStart;
                bar.right = runEnd;
                bar.top = y;
                bar.bottom = y + 1;
                bar.lastRow = y;
                bars.push_back(bar);
            }
        }
    }

    const Bar* best = nullptr;
    long long bestArea = 0;
    for (const Bar& bar : bars) {
        const int w = bar.width();
        const int h = bar.height();
        if (h < kAutoPickOffsetY + 1) continue;               // must contain the offset pixel
        if (w < minRun || w * 2 < h * 3) continue;            // a horizontal bar, not a block
        if (w > (roiX1 - roiX0) * 95 / 100) continue;         // not a full-width UI strip
        const long long area = static_cast<long long>(w) * h;
        if (area > bestArea) {
            bestArea = area;
            best = &bar;
        }
    }
    if (!best) return false;

    const int sx = best->left + kAutoPickOffsetX;
    const int sy = best->top + kAutoPickOffsetY;
    if (sx < 0 || sy < 0 || sx >= width || sy >= height) return false;

    const std::uint8_t* sample =
        pixels + static_cast<std::size_t>(sy) * static_cast<std::size_t>(stride) + static_cast<std::size_t>(sx) * 4u;
    out.found = true;
    out.slot = best->kind == BarKind::Green ? 0 : 1;
    out.barLeft = best->left;
    out.barTop = best->top;
    out.barWidth = best->width();
    out.barHeight = best->height();
    out.sampleX = sx;
    out.sampleY = sy;
    out.color.b = sample[0];
    out.color.g = sample[1];
    out.color.r = sample[2];
    out.color.set = true;
    return true;
}

namespace {

// GDI BitBlt fallback for displays where DXGI Desktop Duplication is not
// available (for example a virtual machine without a real output).
bool CaptureWithGdi(int originX, int originY, int width, int height, std::vector<std::uint8_t>& pixels,
                    int stride) {
    HDC screenDc = GetDC(nullptr);
    if (!screenDc) return false;
    HDC memDc = CreateCompatibleDC(screenDc);
    if (!memDc) {
        ReleaseDC(nullptr, screenDc);
        return false;
    }

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // top-down rows
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(memDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bitmap && bits) {
        const HGDIOBJ old = SelectObject(memDc, bitmap);
        ok = BitBlt(memDc, 0, 0, width, height, screenDc, originX, originY, SRCCOPY | CAPTUREBLT) != FALSE;
        GdiFlush();
        if (ok) {
            for (int y = 0; y < height; ++y) {
                std::memcpy(pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride),
                            static_cast<const std::uint8_t*>(bits) +
                                static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4u,
                            static_cast<std::size_t>(width) * 4u);
            }
        }
        SelectObject(memDc, old);
    }
    if (bitmap) DeleteObject(bitmap);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);
    return ok;
}

// DXGI Desktop Duplication creates a D3D11 device and a duplication on every
// scan. On some virtual displays that setup can fail with an access violation
// inside the graphics stack. These guards turn such a fault into a normal
// capture failure so the scan falls back to the GDI capture instead of
// closing the app. They hold no C++ objects that need unwinding (SEH rule).
int CaptureDesktopGuarded(int originX, int originY, int width, int height, std::uint8_t* pixels,
                          int stride, std::string* error) {
#ifdef _MSC_VER
    __try {
        return CaptureDesktopSnapshot(originX, originY, width, height, pixels, stride, *error) ? 1 : 0;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ||
                        GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER
                    : EXCEPTION_CONTINUE_SEARCH) {
        return -1;
    }
#else
    return CaptureDesktopSnapshot(originX, originY, width, height, pixels, stride, *error) ? 1 : 0;
#endif
}

int CaptureWithGdiGuarded(int originX, int originY, int width, int height, std::vector<std::uint8_t>* pixels,
                          int stride) {
#ifdef _MSC_VER
    __try {
        return CaptureWithGdi(originX, originY, width, height, *pixels, stride) ? 1 : 0;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ||
                        GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER
                    : EXCEPTION_CONTINUE_SEARCH) {
        return -1;
    }
#else
    return CaptureWithGdi(originX, originY, width, height, *pixels, stride) ? 1 : 0;
#endif
}

} // namespace

bool CaptureScreenForAutoPick(int& originX, int& originY, int& width, int& height,
                              std::vector<std::uint8_t>& pixels, int& stride, std::string& error) {
    error.clear();
    originX = GetSystemMetrics(SM_XVIRTUALSCREEN);
    originY = GetSystemMetrics(SM_YVIRTUALSCREEN);
    width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (width <= 0 || height <= 0) {
        error = "the virtual desktop has no size";
        return false;
    }
    stride = width * 4;
    pixels.assign(static_cast<std::size_t>(stride) * static_cast<std::size_t>(height), 0);

    std::string dxgiError;
    const int dxgi = CaptureDesktopGuarded(originX, originY, width, height, pixels.data(), stride, &dxgiError);
    if (dxgi == 1) return true;
    if (dxgi < 0) dxgiError = "the DXGI desktop capture stopped unexpectedly";
    const int gdi = CaptureWithGdiGuarded(originX, originY, width, height, &pixels, stride);
    if (gdi == 1) return true;
    if (gdi < 0 && dxgiError.empty()) dxgiError = "the GDI screen capture stopped unexpectedly";
    error = dxgiError.empty() ? "the screen could not be captured" : dxgiError;
    return false;
}

} // namespace pm
