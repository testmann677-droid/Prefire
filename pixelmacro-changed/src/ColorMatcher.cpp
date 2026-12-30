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

    // Desktop Duplication produces BGRA8. One 16-byte load holds four pixels,
    // one 32-bit lane each. The byte range check gives 0xFF per matching byte;
    // masking off the alpha byte and comparing the whole 32-bit lane gives
    // 0xFFFFFFFF for a pixel whose three colour bytes all match. One movemask
    // then covers 16 pixels for a target, and the loop leaves as soon as both
    // colours have been seen. This is the hot path of the scanner.
    const __m128i zero = _mm_setzero_si128();
    const __m128i rgbMask = _mm_set1_epi32(0x00FFFFFF);
    const __m128i lowA = _mm_set1_epi32(static_cast<int>(PackLow(a)));
    const __m128i spanA = _mm_set1_epi32(static_cast<int>(PackSpan(a)));
    const __m128i lowB = _mm_set1_epi32(static_cast<int>(PackLow(b)));
    const __m128i spanB = _mm_set1_epi32(static_cast<int>(PackSpan(b)));

    auto hit = [&](const __m128i px, const __m128i low, const __m128i span) {
        const __m128i inRange = _mm_cmpeq_epi8(_mm_subs_epu8(_mm_sub_epi8(px, low), span), zero);
        return _mm_cmpeq_epi32(_mm_and_si128(inRange, rgbMask), rgbMask);
    };
    auto anyHit = [](const __m128i value) { return _mm_movemask_ps(_mm_castsi128_ps(value)) != 0; };

    for (int y = 0; y < height; ++y) {
        const std::uint8_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(stride);
        int x = 0;

        for (; x + 16 <= width; x += 16) {
            const __m128i p0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x) * 4));
            const __m128i p1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x + 4) * 4));
            const __m128i p2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x + 8) * 4));
            const __m128i p3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x + 12) * 4));
            if (useA && !foundA) {
                const __m128i h = _mm_or_si128(_mm_or_si128(hit(p0, lowA, spanA), hit(p1, lowA, spanA)),
                                               _mm_or_si128(hit(p2, lowA, spanA), hit(p3, lowA, spanA)));
                if (anyHit(h)) foundA = true;
            }
            if (useB && !foundB) {
                const __m128i h = _mm_or_si128(_mm_or_si128(hit(p0, lowB, spanB), hit(p1, lowB, spanB)),
                                               _mm_or_si128(hit(p2, lowB, spanB), hit(p3, lowB, spanB)));
                if (anyHit(h)) foundB = true;
            }
            if (foundA && foundB) return;
        }
        for (; x + 4 <= width; x += 4) {
            const __m128i px = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + static_cast<size_t>(x) * 4));
            if (useA && !foundA && anyHit(hit(px, lowA, spanA))) foundA = true;
            if (useB && !foundB && anyHit(hit(px, lowB, spanB))) foundB = true;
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
