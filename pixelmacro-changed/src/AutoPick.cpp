#include "AutoPick.h"

#include "DxgiSnapshot.h"

#include <windows.h>

#include <emmintrin.h>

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
    // Orange health bar (damaged wall): bright, saturated orange. Brown wall
    // and wood colours are darker and less saturated (small green-over-blue
    // gap), so they must not count as the orange bar.
    if (r >= 175 && g >= 70 && g <= 195 && r - g >= 45 && g - b >= 60 && r - b >= 120 && r >= g) {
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

struct Rgb8 {
    std::uint8_t r = 0, g = 0, b = 0;
};

// Average of the bar pixels in the 3x3 block centred at (cx, cy), clipped to
// the frame edges. Only pixels of the same bar kind count, so a rounded
// corner, a border or a background pixel inside the block never changes the
// picked colour. The picked wall colour is this block average, not one pixel.
Rgb8 AverageBlock3(const std::uint8_t* pixels, int width, int height, int stride, int cx, int cy,
                   BarKind kind) {
    int sr = 0, sg = 0, sb = 0, n = 0;
    for (int dy = -1; dy <= 1; ++dy) {
        const int y = cy + dy;
        if (y < 0 || y >= height) continue;
        for (int dx = -1; dx <= 1; ++dx) {
            const int x = cx + dx;
            if (x < 0 || x >= width) continue;
            const std::uint8_t* p = pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride) +
                                    static_cast<std::size_t>(x) * 4u;
            if (KindOf(p[2], p[1], p[0]) != kind) continue;
            sb += p[0];
            sg += p[1];
            sr += p[2];
            ++n;
        }
    }
    Rgb8 out;
    if (n > 0) {
        out.r = static_cast<std::uint8_t>((sr + n / 2) / n);
        out.g = static_cast<std::uint8_t>((sg + n / 2) / n);
        out.b = static_cast<std::uint8_t>((sb + n / 2) / n);
    }
    return out;
}

} // namespace

bool DetectHealthBar(const std::uint8_t* pixels, int width, int height, int stride, AutoPickResult& out,
                     const RECT* roiOverride, int preferSlot) {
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

    // v1.7.26: a bar only counts when the pixel 3 right and 3 down from its
    // top-left corner is really a pixel of that bar colour. This stops the
    // scan from reporting a green/orange find on a dark or wrong screen.
    auto sampleKindOf = [&](const Bar& bar) -> BarKind {
        const int sx = bar.left + kAutoPickOffsetX;
        const int sy = bar.top + kAutoPickOffsetY;
        if (sx < 0 || sy < 0 || sx >= width || sy >= height) return BarKind::None;
        const Rgb8 s = AverageBlock3(pixels, width, height, stride, sx, sy, bar.kind);
        return KindOf(s.r, s.g, s.b);
    };
    const Bar* best = nullptr;
    long long bestArea = 0;
    for (const Bar& bar : bars) {
        if (preferSlot == 0 && bar.kind != BarKind::Green) continue;
        if (preferSlot == 1 && bar.kind != BarKind::Orange) continue;
        const int w = bar.width();
        const int h = bar.height();
        if (h < kAutoPickOffsetY + 1) continue;               // must contain the offset pixel
        if (w < minRun || w * 2 < h * 3) continue;            // a horizontal bar, not a block
        if (w > (roiX1 - roiX0) * 95 / 100) continue;         // not a full-width UI strip
        if (sampleKindOf(bar) != bar.kind) continue;           // offset pixel must be the bar colour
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

    const Rgb8 sample = AverageBlock3(pixels, width, height, stride, sx, sy, best->kind);
    if (KindOf(sample.r, sample.g, sample.b) != best->kind) return false;
    out.found = true;
    out.slot = best->kind == BarKind::Green ? 0 : 1;
    out.barLeft = best->left;
    out.barTop = best->top;
    out.barWidth = best->width();
    out.barHeight = best->height();
    out.sampleX = sx;
    out.sampleY = sy;
    out.color.b = sample.b;
    out.color.g = sample.g;
    out.color.r = sample.r;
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

namespace {

// Frame-level health bar detector used by the macro engine (ScanTargets).
// It applies the exact picking rule of DetectHealthBar without heap use:
// a bar is a horizontal run of green or orange pixels, at least minRun wide,
// rebuilt row by row; the bar's top-left corner is the first pixel of its
// first row, and the picked pixel is corner + (3, 3).

struct LiveBar {
    BarKind kind = BarKind::None;
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
    int lastRow = -1;
    int width() const { return right - left; }
    int height() const { return bottom - top; }
};

inline bool IsKindPixel(std::uint8_t r, std::uint8_t g, std::uint8_t b, BarKind kind) {
    if (kind == BarKind::Green) return g >= 115 && g - r >= 35 && g - b >= 35;
    if (kind == BarKind::Orange) {
        return r >= 175 && g >= 70 && g <= 195 && r - g >= 45 && g - b >= 60 && r - b >= 120 && r >= g;
    }
    return false;
}

// Fast necessary-condition check for a whole row: both bar colours need
// g >= 65 and g - b >= 35. Rows that fail it cannot hold a bar pixel, so they
// are skipped with SSE2 before any scalar run scan runs.
inline bool RowHasBarCandidate(const std::uint8_t* row, int width) {
    const __m128i mask = _mm_set1_epi32(0x000000FF);
    const __m128i c65 = _mm_set1_epi8(65);
    const __m128i c35 = _mm_set1_epi8(35);
    int x = 0;
    for (; x + 4 <= width; x += 4) {
        const __m128i p = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x) * 4u));
        const __m128i b = _mm_and_si128(p, mask);
        const __m128i g = _mm_and_si128(_mm_srli_epi32(p, 8), mask);
        const __m128i gOk = _mm_cmpeq_epi8(_mm_max_epu8(g, c65), g);
        const __m128i d = _mm_subs_epu8(g, b);
        const __m128i dOk = _mm_cmpeq_epi8(_mm_max_epu8(d, c35), d);
        if ((_mm_movemask_epi8(_mm_and_si128(gOk, dOk)) & 0x1111) != 0) return true;
    }
    for (; x < width; ++x) {
        const std::uint8_t* q = row + static_cast<size_t>(x) * 4u;
        if (q[1] >= 65 && static_cast<int>(q[1]) - static_cast<int>(q[0]) >= 35) return true;
    }
    return false;
}

// Adds every qualifying run of one kind on row y into the fixed bar table,
// with the same gap bridging (HP text over the bar) and vertical merge rules
// as DetectHealthBar.
void CollectRowBars(const std::uint8_t* row, int y, int width, BarKind kind, int minRun, int maxGap,
                    int maxBarH, LiveBar* bars, int& barCount, int maxBars) {
    int x = 0;
    while (x < width) {
        while (x < width && !IsKindPixel(row[x * 4 + 2], row[x * 4 + 1], row[x * 4], kind)) ++x;
        if (x >= width) break;
        const int runStart = x;
        while (x < width && IsKindPixel(row[x * 4 + 2], row[x * 4 + 1], row[x * 4], kind)) ++x;
        // Bridge neutral pixels (HP text, separator) into the next run of the
        // same colour. The run start never moves, so the bar's left edge stays
        // the true first pixel of the bar.
        for (;;) {
            int g = x;
            while (g < width && g - x < maxGap) {
                const std::uint8_t* q = row + static_cast<size_t>(g) * 4u;
                const BarKind bridge = KindOf(q[2], q[1], q[0]);
                if (bridge == kind) break;
                if (bridge != BarKind::None) { g = x; break; }
                const int rr = q[2], gg = q[1], bb = q[0];
                const int mn = std::min(rr, std::min(gg, bb));
                const int mx = std::max(rr, std::max(gg, bb));
                if (mx - mn > 110) { g = x; break; }
                ++g;
            }
            if (g >= width || g - x >= maxGap) break;
            if (!IsKindPixel(row[g * 4 + 2], row[g * 4 + 1], row[g * 4], kind)) break;
            while (g < width && IsKindPixel(row[g * 4 + 2], row[g * 4 + 1], row[g * 4], kind)) ++g;
            x = g;
        }
        const int runEnd = x;
        if (runEnd - runStart < minRun) continue;
        LiveBar* match = nullptr;
        for (int i = 0; i < barCount; ++i) {
            LiveBar& bar = bars[i];
            if (bar.kind != kind || bar.lastRow != y - 1) continue;
            if (bar.height() >= maxBarH) continue;
            if (std::abs(bar.left - runStart) > 10 || std::abs(bar.right - runEnd) > 14) continue;
            match = &bar;
            break;
        }
        if (match) {
            match->lastRow = y;
            match->bottom = y + 1;
        } else if (barCount < maxBars) {
            LiveBar bar;
            bar.kind = kind;
            bar.left = runStart;
            bar.right = runEnd;
            bar.top = y;
            bar.bottom = y + 1;
            bar.lastRow = y;
            bars[barCount++] = bar;
        }
    }
}

inline bool InRangeByte(std::uint8_t value, std::uint8_t low, std::uint8_t span) {
    return static_cast<std::uint8_t>(value - low) <= span;
}

inline bool BoundsMatch(const std::uint8_t* p, const ColorBounds& b) {
    return InRangeByte(p[2], b.loR, b.spanR) && InRangeByte(p[1], b.loG, b.spanG) && InRangeByte(p[0], b.loB, b.spanB);
}

} // namespace

void ScanTargets(const std::uint8_t* pixels, int width, int height, int stride,
                 const ColorBounds& greenTarget, const ColorBounds& orangeTarget,
                 bool& foundGreen, bool& foundOrange) {
    foundGreen = false;
    foundOrange = false;
    const bool useG = greenTarget.enabled;
    const bool useO = orangeTarget.enabled;
    if (!useG && !useO) return;
    // Same rule as the old ScanFrame when one target colour is not set.
    if (!useO) foundOrange = true;
    if (!useG) foundGreen = true;
    // The picked pixel is corner + (3, 3), so a frame smaller than 4x4 can
    // never yield a valid pick.
    if (!pixels || width < kAutoPickOffsetX + 1 || height < kAutoPickOffsetY + 1 || stride < width * 4) return;

    const int minRun = std::max(12, width / 80);
    const int maxGap = std::clamp(width / 45, 12, 64);
    const int maxBarH = std::clamp(height / 8, 12, 80);

    constexpr int kMaxBars = 48;
    LiveBar bars[kMaxBars];
    int barCount = 0;

    // Row by row, top to bottom. Only rows that can hold a bar pixel are
    // scanned in detail. The whole frame is inside the scan box, so there is
    // no inner middle-area crop here.
    for (int y = 0; y < height; ++y) {
        const std::uint8_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(stride);
        if (!RowHasBarCandidate(row, width)) continue;
        if (useG) CollectRowBars(row, y, width, BarKind::Green, minRun, maxGap, maxBarH, bars, barCount, kMaxBars);
        if (useO) CollectRowBars(row, y, width, BarKind::Orange, minRun, maxGap, maxBarH, bars, barCount, kMaxBars);
    }

    const LiveBar* bestG = nullptr;
    const LiveBar* bestO = nullptr;
    long long areaG = 0;
    long long areaO = 0;
    for (int i = 0; i < barCount; ++i) {
        const LiveBar& bar = bars[i];
        const int w = bar.width();
        const int h = bar.height();
        if (h < kAutoPickOffsetY + 1) continue;   // corner + 3 down must be inside the bar
        if (w < minRun || w * 2 < h * 3) continue; // a horizontal bar, not a block
        if (w > width * 95 / 100) continue;       // not a full-width strip
        const long long area = static_cast<long long>(w) * h;
        if (bar.kind == BarKind::Green) {
            if (useG && area > areaG) { areaG = area; bestG = &bar; }
        } else if (bar.kind == BarKind::Orange) {
            if (useO && area > areaO) { areaO = area; bestO = &bar; }
        }
    }

    // Scan first (corner of the bar), then act (pixel 3 right and 3 down).
    auto pick = [&](const LiveBar* bar, const ColorBounds& target) -> bool {
        if (bar == nullptr) return false;
        const int sx = bar->left + kAutoPickOffsetX;
        const int sy = bar->top + kAutoPickOffsetY;
        if (sx < 0 || sy < 0 || sx >= width || sy >= height) return false;
        const Rgb8 sample = AverageBlock3(pixels, width, height, stride, sx, sy, bar->kind);
        if (KindOf(sample.r, sample.g, sample.b) != bar->kind) return false;
        const std::uint8_t bytes[4] = {sample.b, sample.g, sample.r, 255};
        return BoundsMatch(bytes, target);
    };
    if (useG) foundGreen = pick(bestG, greenTarget);
    if (useO) foundOrange = pick(bestO, orangeTarget);
}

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
