#include "ColorMatcher.h"

#include <algorithm>
#include <cstdint>
#include <emmintrin.h>

namespace pm {
namespace {

inline bool InRange(std::uint8_t value, std::uint8_t low, std::uint8_t span) {
    return static_cast<std::uint8_t>(value - low) <= span;
}

// BGRA bytes are packed into one 32-bit lane. The alpha lane is marked as an
// always-match (low 0, span 255) so it is ignored by the RGB check.
inline std::uint32_t PackLow(const ColorBounds& bounds) {
    return static_cast<std::uint32_t>(bounds.loB) |
           (static_cast<std::uint32_t>(bounds.loG) << 8) |
           (static_cast<std::uint32_t>(bounds.loR) << 16);
}

inline std::uint32_t PackSpan(const ColorBounds& bounds) {
    return static_cast<std::uint32_t>(bounds.spanB) |
           (static_cast<std::uint32_t>(bounds.spanG) << 8) |
           (static_cast<std::uint32_t>(bounds.spanR) << 16) | (255u << 24);
}

// A 16-byte vector holds four BGRA pixels. Bits 0-2, 4-6, 8-10 and 12-14 are
// the B/G/R match bits for those pixels; the alpha bits are ignored.
inline bool AnyRgbMatch(int mask) {
    const int rgb = mask & 0x7777;
    return (rgb & 0x0007) == 0x0007 || (rgb & 0x0070) == 0x0070 ||
           (rgb & 0x0700) == 0x0700 || (rgb & 0x7000) == 0x7000;
}

std::uint8_t Low(std::uint8_t value, int tolerance) {
    return static_cast<std::uint8_t>(std::max(0, static_cast<int>(value) - tolerance));
}

std::uint8_t High(std::uint8_t value, int tolerance) {
    return static_cast<std::uint8_t>(std::min(255, static_cast<int>(value) + tolerance));
}

} // namespace

ColorBounds MakeBounds(const TargetColor& color, int tolerance) {
    ColorBounds bounds;
    if (!color.set) return bounds;
    tolerance = std::clamp(tolerance, 0, 255);

    const std::uint8_t loR = Low(color.r, tolerance);
    const std::uint8_t hiR = High(color.r, tolerance);
    const std::uint8_t loG = Low(color.g, tolerance);
    const std::uint8_t hiG = High(color.g, tolerance);
    const std::uint8_t loB = Low(color.b, tolerance);
    const std::uint8_t hiB = High(color.b, tolerance);

    bounds.loR = loR;
    bounds.loG = loG;
    bounds.loB = loB;
    bounds.spanR = static_cast<std::uint8_t>(hiR - loR);
    bounds.spanG = static_cast<std::uint8_t>(hiG - loG);
    bounds.spanB = static_cast<std::uint8_t>(hiB - loB);
    bounds.enabled = true;
    return bounds;
}

void ScanFrame(const std::uint8_t* pixels, int width, int height, int stride,
               const ColorBounds& a, const ColorBounds& b, bool& foundA, bool& foundB) {
    foundA = false;
    foundB = false;
    if (!pixels || width <= 0 || height <= 0) return;

    const bool useA = a.enabled;
    const bool useB = b.enabled;
    if (!useA && !useB) return;

    if (useA && !useB) foundB = true;
    if (useB && !useA) foundA = true;

    // Desktop Duplication produces BGRA8. The common path checks 16 pixels per
    // step (four SSE2 loads in parallel) and leaves as soon as both target
    // colours have been seen. A static row is pure memory bandwidth; the
    // unrolled loop cuts loop overhead and stops as early as possible.
    const __m128i zero = _mm_setzero_si128();
    const __m128i lowA = _mm_set1_epi32(static_cast<int>(PackLow(a)));
    const __m128i spanA = _mm_set1_epi32(static_cast<int>(PackSpan(a)));
    const __m128i lowB = _mm_set1_epi32(static_cast<int>(PackLow(b)));
    const __m128i spanB = _mm_set1_epi32(static_cast<int>(PackSpan(b)));

    auto matchA = [&](const __m128i px) {
        return AnyRgbMatch(_mm_movemask_epi8(
            _mm_cmpeq_epi8(_mm_subs_epu8(_mm_sub_epi8(px, lowA), spanA), zero)));
    };
    auto matchB = [&](const __m128i px) {
        return AnyRgbMatch(_mm_movemask_epi8(
            _mm_cmpeq_epi8(_mm_subs_epu8(_mm_sub_epi8(px, lowB), spanB), zero)));
    };

    for (int y = 0; y < height; ++y) {
        const std::uint8_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(stride);
        int x = 0;

        for (; x + 16 <= width; x += 16) {
            const __m128i p0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x) * 4));
            const __m128i p1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x + 4) * 4));
            const __m128i p2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x + 8) * 4));
            const __m128i p3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x + 12) * 4));
            if (useA && !foundA) {
                if (matchA(p0) || matchA(p1) || matchA(p2) || matchA(p3)) foundA = true;
            }
            if (useB && !foundB) {
                if (matchB(p0) || matchB(p1) || matchB(p2) || matchB(p3)) foundB = true;
            }
            if (foundA && foundB) return;
        }
        for (; x + 4 <= width; x += 4) {
            const __m128i px = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x) * 4));
            if (useA && !foundA && matchA(px)) foundA = true;
            if (useB && !foundB && matchB(px)) foundB = true;
            if (foundA && foundB) return;
        }

        for (; x < width; ++x) {
            const std::uint8_t* pixel = row + static_cast<size_t>(x) * 4;
            const std::uint8_t blue = pixel[0];
            const std::uint8_t green = pixel[1];
            const std::uint8_t red = pixel[2];

            if (useA && !foundA && InRange(red, a.loR, a.spanR) && InRange(green, a.loG, a.spanG) &&
                InRange(blue, a.loB, a.spanB)) {
                foundA = true;
            }
            if (useB && !foundB && InRange(red, b.loR, b.spanR) && InRange(green, b.loG, b.spanG) &&
                InRange(blue, b.loB, b.spanB)) {
                foundB = true;
            }
            if (foundA && foundB) return;
        }
    }
}

} // namespace pm
