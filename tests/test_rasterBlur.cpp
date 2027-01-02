/*
 * Copyright (c) 2000-2026, Elad Raz. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the following disclaimer.
 *
 * Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation
 * and/or other materials provided with the distribution.
 *
 * Neither the name of the copyright holder nor the names of its contributors
 * may be used to endorse or promote products derived from this software
 * without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE
 */

/*
 * test_rasterBlur.cpp
 *
 * Tests of rasterBlur.h, in the exact and in the VISION_FAST_MATH build.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterBlur.h"
#include "Vision/raster/internal/rasterFastMath.h"
#include "testUtils.h"
#include "tests.h"

namespace {

const uint8 PADDING = 0xA5;

double absValue(double v)
{
    return (v < 0) ? -v : v;
}

// The blur of the definition in doubles: three box blurs across and three down, each the mean of the
// 2r+1 cells of its window, with the cells outside of the mask taken as zero.
void oracleLine(double* p, uint64 stride, uint32 n, uint32 r, double* tmp)
{
    const double width = 2.0 * r + 1;
    for (uint32 i = 0; i < n; i++)
    {
        const uint32 lo = (i > r) ? i - r : 0;
        uint64 hi = (uint64)i + r;
        if (hi > n - 1)
            hi = n - 1;
        double sum = 0;
        for (uint64 j = lo; j <= hi; j++)
            sum += p[j * stride];
        tmp[i] = sum / width;
    }
    for (uint32 i = 0; i < n; i++)
        p[i * stride] = tmp[i];
}

void oracleBlur(cArray<double>& grid, uint32 w, uint32 h, uint32 r)
{
    cArray<double> tmp;
    tmp.changeSize((w > h) ? w : h, false);
    for (uint32 pass = 0; pass < 3; pass++)
        for (uint32 y = 0; y < h; y++)
            oracleLine(grid.getBuffer() + (uint64)y * w, 1, w, r, tmp.getBuffer());
    for (uint32 pass = 0; pass < 3; pass++)
        for (uint32 x = 0; x < w; x++)
            oracleLine(grid.getBuffer() + x, w, h, r, tmp.getBuffer());
}

// A level of the blur against the value v of the definition: the nearest level, where a tie
// (1e-6) may go either way. The fast build is allowed its own error RASTER_FAST_BLUR_MAX_ERROR
// before the rounding; that is far less than one level, so a floor instead of a rounding fails.
bool levelMatches(uint8 got, double v)
{
    const double slack = rasterFastMathEnabled() ? RASTER_FAST_BLUR_MAX_ERROR : 0;
    return absValue((double)got - v) <= 0.5 + 1e-6 + slack;
}

void fillRandom(uint8* bits, uint32 w, uint32 h, uint32 stride, uint32& seed)
{
    for (uint32 y = 0; y < h; y++)
        for (uint32 x = 0; x < w; x++)
            bits[(uint64)y * stride + x] = (uint8)(nextRandom(seed) >> 7);
}

// Blurs a random mask with radius r and compares every pixel with the oracle. The bytes between
// width and stride must not change.
void checkRandomMask(uint32 w, uint32 h, uint32 stride, uint32 r, uint32& seed)
{
    TESTS_ASSERT_EQUAL(rasterBlurRadius((double)r), (int32)r);
    cArray<uint8> mask;
    mask.changeSize((uint32)((uint64)h * stride), false);
    uint8* bits = mask.getBuffer();
    fillRandom(bits, w, h, stride, seed);
    for (uint32 y = 0; y < h; y++)
        for (uint32 x = w; x < stride; x++)
            bits[(uint64)y * stride + x] = PADDING;
    cArray<double> grid;
    grid.changeSize(w * h, false);
    for (uint32 y = 0; y < h; y++)
        for (uint32 x = 0; x < w; x++)
            grid.getBuffer()[(uint64)y * w + x] = bits[(uint64)y * stride + x];
    oracleBlur(grid, w, h, r);

    rasterBlur(bits, w, h, stride, (double)r);

    for (uint32 y = 0; y < h; y++)
    {
        for (uint32 x = 0; x < w; x++)
            TESTS_ASSERT(levelMatches(bits[(uint64)y * stride + x], grid.getBuffer()[(uint64)y * w + x]));
        for (uint32 x = w; x < stride; x++)
            TESTS_ASSERT_EQUAL(bits[(uint64)y * stride + x], PADDING);
    }
}

// The blur in whole numbers: the six passes are plain sums over the windows, exact in 64 bits, and
// the sum over d = n^6 is rounded half up once. The exact build must match it bit for bit.
void integerLine(uint64* p, uint64 stride, uint32 n, uint32 r, uint64* tmp)
{
    for (uint32 i = 0; i < n; i++)
    {
        const uint32 lo = (i > r) ? i - r : 0;
        uint64 hi = (uint64)i + r;
        if (hi > n - 1)
            hi = n - 1;
        uint64 sum = 0;
        for (uint64 j = lo; j <= hi; j++)
            sum += p[j * stride];
        tmp[i] = sum;
    }
    for (uint32 i = 0; i < n; i++)
        p[i * stride] = tmp[i];
}

void integerBlur(cArray<uint64>& grid, uint32 w, uint32 h, uint32 r)
{
    cArray<uint64> tmp;
    tmp.changeSize((w > h) ? w : h, false);
    for (uint32 pass = 0; pass < 3; pass++)
        for (uint32 y = 0; y < h; y++)
            integerLine(grid.getBuffer() + (uint64)y * w, 1, w, r, tmp.getBuffer());
    for (uint32 pass = 0; pass < 3; pass++)
        for (uint32 x = 0; x < w; x++)
            integerLine(grid.getBuffer() + x, w, h, r, tmp.getBuffer());
}

// Blurs a random mask and compares it with the whole-number blur: equal in the exact build, and
// within RASTER_FAST_BLUR_MAX_LEVELS of it in the fast build.
void checkIntegerOracle(uint32 w, uint32 h, uint32 r, uint32& seed)
{
    cArray<uint8> mask;
    mask.changeSize(w * h, false);
    uint8* bits = mask.getBuffer();
    fillRandom(bits, w, h, w, seed);
    cArray<uint64> grid;
    grid.changeSize(w * h, false);
    for (uint32 i = 0; i < w * h; i++)
        grid.getBuffer()[i] = bits[i];
    integerBlur(grid, w, h, r);
    const uint64 n = 2 * r + 1;
    const uint64 d = n * n * n * n * n * n;
    cArray<uint8> expected;
    expected.changeSize(w * h, false);
    for (uint32 i = 0; i < w * h; i++)
        expected.getBuffer()[i] = (uint8)((2 * grid.getBuffer()[i] + d) / (2 * d));

    rasterBlur(bits, w, h, w, (double)r);
    // The nearest level of the unrounded blur differs from the result only where the blur lies within
    // the fast error of a half: about 0.2% of the pixels. A dropped rounding term in the fixed point
    // mean shifts the blur down by about 0.012 levels, and then 1.4% of the pixels differ.
    uint32 disagree = 0;
    for (uint32 i = 0; i < w * h; i++)
    {
        const uint32 got = bits[i];
        const uint32 want = expected.getBuffer()[i];
        const uint32 diff = (got > want) ? got - want : want - got;
        TESTS_ASSERT(diff <= fastTolerance(RASTER_FAST_BLUR_MAX_LEVELS));
        const double value = (double)grid.getBuffer()[i] / (double)d;
        if ((uint64)(value + 0.5) != got)
            disagree++;
    }
    TESTS_ASSERT(disagree * 1000 <= (uint64)w * h * 6);
}

// The integer weights of the three box passes: c[d + 3r] is the number of ways to write d as a sum
// of three values in -r..r, for d in -3r..3r. Exact integers, independent of the oracle.
void tripleCounts(uint32 r, cArray<uint64>& c)
{
    const uint32 len = 6 * r + 1;
    cArray<uint64> cur, next;
    cur.changeSize(len, false);
    next.changeSize(len, false);
    for (uint32 i = 0; i < len; i++)
        cur.getBuffer()[i] = (i == 3 * r) ? 1 : 0;
    for (uint32 pass = 0; pass < 3; pass++)
    {
        for (uint32 i = 0; i < len; i++)
        {
            uint64 sum = 0;
            for (int32 d = -(int32)r; d <= (int32)r; d++)
            {
                const int32 j = (int32)i - d;
                if (j >= 0 && j < (int32)len)
                    sum += cur.getBuffer()[j];
            }
            next.getBuffer()[i] = sum;
        }
        for (uint32 i = 0; i < len; i++)
            cur.getBuffer()[i] = next.getBuffer()[i];
    }
    c.changeSize(len, false);
    for (uint32 i = 0; i < len; i++)
        c.getBuffer()[i] = cur.getBuffer()[i];
}

} // namespace

// ---- Shadows: the page painted whole, in strips, and against the definition ----

const int32 INT_LOW = -2147483647 - 1;
const int32 INT_HIGH = 2147483647;

cRasterRoundRect roundBox(int32 l, int32 t, int32 r, int32 b, int32 radius)
{
    cRasterRoundRect s;
    s.left = l;
    s.top = t;
    s.right = r;
    s.bottom = b;
    for (int i = 0; i < 4; i++)
        s.rx[i] = s.ry[i] = radius;
    return s;
}

cRasterRoundRect shiftedBy(const cRasterRoundRect& s, int32 dx, int32 dy)
{
    cRasterRoundRect m = s;
    m.left += dx;
    m.right += dx;
    m.top += dy;
    m.bottom += dy;
    return m;
}

// The colour premultiplied, as rasterShadow() composes it (full coverage).
uint32 premultipliedOf(uint32 argb)
{
    const uint32 a = argb >> 24, r = (argb >> 16) & 255, g = (argb >> 8) & 255, b = argb & 255;
    return (a << 24) | (((r * a + 127) / 255) << 16) | (((g * a + 127) / 255) << 8) |
           ((b * a + 127) / 255);
}

// A page of 0xAARRGGBB pixels.
class cPage
{
public:
    cPage(uint32 w, uint32 h, uint32 colour) : m_w(w), m_h(h)
    {
        m_px.changeSize(w * h, false);
        for (uint32 i = 0; i < w * h; i++)
            m_px[i] = colour;
    }
    uint32 width() const { return m_w; }
    uint32 height() const { return m_h; }
    uint32& at(uint32 x, uint32 y) { return m_px[y * m_w + x]; }
    uint32 at(uint32 x, uint32 y) const { return m_px[y * m_w + x]; }
    cRasterCompImage image()
    {
        return cRasterCompImage::makeImage((uint8*)m_px.getBuffer(), m_w, m_h, (int32)(m_w * 4),
                                           RASTER_COMP_A8R8G8B8);
    }
private:
    cArray<uint32> m_px;
    uint32 m_w, m_h;
};

// The shadow as the definition: the coverage of the whole shape with room of 3r on every side,
// blurred whole, times what the hole does not cover, composited once with OVER.
void wholeShadow(cPage& page, const cRasterRoundRect& shape, const cRasterRoundRect* hole,
                 double sigma, uint32 argb)
{
    const uint32 spread = 3 * rasterBlurRadius(sigma);
    const uint32 w = page.width(), h = page.height();
    const uint32 sw = w + 2 * spread, sh = h + 2 * spread;
    cArray<uint8> cover;
    cover.changeSize(sw * sh, false);
    for (uint32 i = 0; i < sw * sh; i++)
        cover[i] = 0;
    cRasterCompImage room = cRasterCompImage::makeImage(cover.getBuffer(), sw, sh, (int32)sw,
                                                        RASTER_COMP_A8);
    cRasterRoundRect::fill(room, shiftedBy(shape, spread, spread), NULL, 0xFFFFFFFF, false);
    rasterBlur(cover.getBuffer(), sw, sh, sw, sigma);

    cArray<uint8> hole_, mask;
    hole_.changeSize(w * h, false);
    mask.changeSize(w * h, false);
    for (uint32 i = 0; i < w * h; i++)
        hole_[i] = 0;
    if (hole)
    {
        cRasterCompImage holeImage = cRasterCompImage::makeImage(hole_.getBuffer(), w, h, (int32)w,
                                                                 RASTER_COMP_A8);
        cRasterRoundRect::fill(holeImage, *hole, NULL, 0xFFFFFFFF, false);
    }
    for (uint32 y = 0; y < h; y++)
        for (uint32 x = 0; x < w; x++)
        {
            const uint32 b = cover[(y + spread) * sw + x + spread];
            const uint32 k = hole_[y * w + x];
            mask[y * w + x] = (uint8)((b * (255 - k) + 127) / 255);
        }
    cRasterCompImage src = cRasterCompImage::makeSolid(premultipliedOf(argb));
    cRasterCompImage m = cRasterCompImage::makeImage(mask.getBuffer(), w, h, (int32)w,
                                                     RASTER_COMP_A8);
    cRasterCompImage dst = page.image();
    rasterComposite(RASTER_PICT_OVER, src, 0, 0, &m, 0, 0, dst, 0, 0, w, h);
}

// The inner shadow as the definition: the coverage of the shape times 1 - the blur of the opening.
void wholeInnerShadow(cPage& page, const cRasterRoundRect& shape, const cRasterRoundRect& inner,
                      double sigma, uint32 argb)
{
    const uint32 spread = 3 * rasterBlurRadius(sigma);
    const uint32 w = page.width(), h = page.height();
    const uint32 sw = w + 2 * spread, sh = h + 2 * spread;
    cArray<uint8> open, edge, mask;
    open.changeSize(sw * sh, false);
    for (uint32 i = 0; i < sw * sh; i++)
        open[i] = 0;
    cRasterCompImage room = cRasterCompImage::makeImage(open.getBuffer(), sw, sh, (int32)sw,
                                                        RASTER_COMP_A8);
    cRasterRoundRect::fill(room, shiftedBy(inner, spread, spread), NULL, 0xFFFFFFFF, false);
    rasterBlur(open.getBuffer(), sw, sh, sw, sigma);
    edge.changeSize(w * h, false);
    mask.changeSize(w * h, false);
    for (uint32 i = 0; i < w * h; i++)
        edge[i] = 0;
    cRasterCompImage edgeImage = cRasterCompImage::makeImage(edge.getBuffer(), w, h, (int32)w,
                                                             RASTER_COMP_A8);
    cRasterRoundRect::fill(edgeImage, shape, NULL, 0xFFFFFFFF, false);
    for (uint32 y = 0; y < h; y++)
        for (uint32 x = 0; x < w; x++)
        {
            const uint32 b = open[(y + spread) * sw + x + spread];
            const uint32 s = edge[y * w + x];
            mask[y * w + x] = (uint8)((s * (255 - b) + 127) / 255);
        }
    cRasterCompImage src = cRasterCompImage::makeSolid(premultipliedOf(argb));
    cRasterCompImage m = cRasterCompImage::makeImage(mask.getBuffer(), w, h, (int32)w,
                                                     RASTER_COMP_A8);
    cRasterCompImage dst = page.image();
    rasterComposite(RASTER_PICT_OVER, src, 0, 0, &m, 0, 0, dst, 0, 0, w, h);
}

void checkSamePage(const cPage& a, const cPage& b)
{
    TESTS_ASSERT_EQUAL(a.width(), b.width());
    TESTS_ASSERT_EQUAL(a.height(), b.height());
    for (uint32 y = 0; y < a.height(); y++)
        for (uint32 x = 0; x < a.width(); x++)
            TESTS_ASSERT_EQUAL(a.at(x, y), b.at(x, y));
}

// Five strips of uneven heights, which cover the page.
void stripsOf(uint32 w, uint32 h, cRasterRect rects[5])
{
    const uint32 cuts[6] = { 0, 7, 30, 31, 60, h };
    for (uint32 i = 0; i < 5; i++)
        rects[i] = cRasterRect(0, (int32)cuts[i], (int32)w, (int32)cuts[i + 1]);
}

// Shadow of a shape on a page of the given background: whole, all strips at once, and one strip
// after another, must all equal the definition.
void checkShadowWholeAndStrips(const cRasterRoundRect& shape, const cRasterRoundRect* hole,
                               double sigma, uint32 argb, uint32 w = 120, uint32 h = 90)
{
    const uint32 background = 0xFF405060;
    cPage want(w, h, background);
    wholeShadow(want, shape, hole, sigma, argb);

    cPage whole(w, h, background);
    cRasterCompImage image = whole.image();
    rasterShadow(image, shape, hole, sigma, argb);
    checkSamePage(whole, want);

    cRasterRect rects[5];
    stripsOf(w, h, rects);
    cPage strips(w, h, background);
    image = strips.image();
    image.setClip(rects, 5);
    rasterShadow(image, shape, hole, sigma, argb);
    checkSamePage(strips, want);

    cPage one(w, h, background);
    image = one.image();
    for (uint32 i = 0; i < 5; i++)
    {
        image.setClip(&rects[i], 1);
        rasterShadow(image, shape, hole, sigma, argb);
    }
    checkSamePage(one, want);
}

void checkInnerWholeAndStrips(const cRasterRoundRect& shape, const cRasterRoundRect& inner,
                              double sigma, uint32 argb, uint32 w = 120, uint32 h = 90)
{
    const uint32 background = 0xFF405060;
    cPage want(w, h, background);
    wholeInnerShadow(want, shape, inner, sigma, argb);

    cPage whole(w, h, background);
    cRasterCompImage image = whole.image();
    rasterInnerShadow(image, shape, inner, sigma, argb);
    checkSamePage(whole, want);

    cRasterRect rects[5];
    stripsOf(w, h, rects);
    cPage strips(w, h, background);
    image = strips.image();
    image.setClip(rects, 5);
    rasterInnerShadow(image, shape, inner, sigma, argb);
    checkSamePage(strips, want);
}

class cTestRasterBlur : public cTestObject
{
public:
    virtual void test()
    {
        testRadius();
        testSinglePixel();
        testConstant();
        testSum();
        testRandomMasks();
        testStrideAndPadding();
        testSigmaLimits();
        testArguments();
        testShadowWholeAndStrips();
        testShadowDefinition();
        testShadowExtremes();
        testShadowAlphaAndClip();
        testInnerShadow();
        testShadowRadii();
        testRadiusZeroWithHole();
        testShadowHugeBox();
        testShadowPill();
        testShadowManyClips();
    }

    void testRadius()
    {
        TESTS_ASSERT_EQUAL(rasterBlurRadius(0), 0);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(0.5), 0);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(1), 1);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(2), 2);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(5), 5);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(10), 10);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(20), 20);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(RASTER_BLUR_MAX_SIGMA), 128);
    }

    // A pixel at the centre of a 21 x 21 mask, sigma 2 (radius 2): symmetric, and its values are the
    // products of the one dimensional weights of the definition.
    void testSinglePixel()
    {
        const uint32 size = 21, centre = 10, r = 2, n = 2 * r + 1;
        cArray<uint8> mask;
        mask.changeSize(size * size, false);
        uint8* bits = mask.getBuffer();
        for (uint32 i = 0; i < size * size; i++)
            bits[i] = 0;
        bits[centre * size + centre] = 255;
        rasterBlur(bits, size, size, size, 2.0);

        cArray<uint64> c;
        tripleCounts(r, c);
        const double d = (double)n * n * n;
        // The weight of an offset: zero beyond 3r, where the three windows cannot reach.
        for (int32 dy = -10; dy <= 10; dy++)
            for (int32 dx = -10; dx <= 10; dx++)
            {
                const int32 reach = 3 * (int32)r;
                const double kx = (dx >= -reach && dx <= reach) ? c.getBuffer()[dx + reach] / d : 0;
                const double ky = (dy >= -reach && dy <= reach) ? c.getBuffer()[dy + reach] / d : 0;
                const double v = 255.0 * kx * ky;
                const uint8 got = bits[(centre + dy) * size + centre + dx];
                TESTS_ASSERT(levelMatches(got, v));
                // Mirror images are exact: the same sums are added in the same order of values.
                TESTS_ASSERT_EQUAL(got, bits[(centre - dy) * size + centre + dx]);
                TESTS_ASSERT_EQUAL(got, bits[(centre + dy) * size + centre - dx]);
                // The transposed pixel takes the passes in the other order in the fast build.
                TESTS_ASSERT(nearValue(got, bits[(centre + dx) * size + centre + dy],
                                       fastTolerance(RASTER_FAST_BLUR_MAX_LEVELS)));
            }
    }

    // A constant mask stays constant well inside (3r from the edges), where the window of the last
    // pass lies in the mask.
    void testConstant()
    {
        const uint32 w = 40, h = 40, r = 3;
        cArray<uint8> mask;
        mask.changeSize(w * h, false);
        for (uint32 i = 0; i < w * h; i++)
            mask.getBuffer()[i] = 77;
        rasterBlur(mask.getBuffer(), w, h, w, (double)r);
        for (uint32 y = 3 * r; y < h - 3 * r; y++)
            for (uint32 x = 3 * r; x < w - 3 * r; x++)
                TESTS_ASSERT_EQUAL(mask.getBuffer()[y * w + x], 77);
    }

    // Nothing reaches the edge, so the blur keeps the total coverage up to rounding: each pixel
    // is rounded by at most half a level.
    void testSum()
    {
        const uint32 w = 100, h = 100, r = 5;
        cArray<uint8> mask;
        mask.changeSize(w * h, false);
        uint8* bits = mask.getBuffer();
        uint32 seed = 7;
        for (uint32 i = 0; i < w * h; i++)
            bits[i] = 0;
        for (uint32 y = 40; y < 60; y++)
            for (uint32 x = 40; x < 60; x++)
                bits[y * w + x] = (uint8)(nextRandom(seed) >> 7);
        uint64 before = 0;
        for (uint32 i = 0; i < w * h; i++)
            before += bits[i];
        rasterBlur(bits, w, h, w, (double)r);
        uint64 after = 0;
        for (uint32 i = 0; i < w * h; i++)
            after += bits[i];
        // Each pixel is the correct rounding of its value, so it is off by at most one half, and the
        // fast build adds its own error on each pixel.
        const double slack = rasterFastMathEnabled() ? RASTER_FAST_BLUR_MAX_ERROR : 0;
        const double tolerance = (0.5 + slack) * w * h;
        TESTS_ASSERT(absValue((double)after - (double)before) <= tolerance);
    }

    void testRandomMasks()
    {
        uint32 seed = 12345;
        checkRandomMask(60, 50, 60, 1, seed);
        checkRandomMask(64, 40, 70, 2, seed);
        checkRandomMask(90, 70, 90, 5, seed);
        checkRandomMask(120, 110, 121, 20, seed);
        checkRandomMask(300, 260, 300, 128, seed);
        // Narrow masks, and masks smaller than the radius.
        checkRandomMask(1, 50, 1, 20, seed);
        checkRandomMask(50, 1, 50, 20, seed);
        checkRandomMask(7, 9, 7, 20, seed);
        checkRandomMask(3, 200, 8, 5, seed);
        checkRandomMask(200, 3, 200, 5, seed);
        checkRandomMask(5, 400, 5, 128, seed);
        // Whole-number oracle on 200 x 200 masks. A float quotient misrounds only where the blur lies
        // within its own error of a half, about one pixel in 30000 at radius 20, hence several masks.
        const uint32 radii[4] = { 1, 2, 5, 20 };
        for (uint32 i = 0; i < 4; i++)
            for (uint32 m = 0; m < 4; m++)
                checkIntegerOracle(200, 200, radii[i], seed);
    }

    void testStrideAndPadding()
    {
        uint32 seed = 99;
        checkRandomMask(33, 17, 64, 3, seed);
        // Zero sized masks touch nothing and do not throw.
        uint8 bits[4] = { 1, 2, 3, 4 };
        rasterBlur(bits, 0, 5, 0, 3.0);
        rasterBlur(bits, 5, 0, 7, 3.0);
        TESTS_ASSERT_EQUAL(bits[0], 1);
        TESTS_ASSERT_EQUAL(bits[3], 4);
    }

    // sigma 0, negative and NaN make no blur; infinity is the largest blur.
    void testSigmaLimits()
    {
        const double inf = 1e308 * 10;
        const double nan = inf - inf;
        const uint32 w = 30, h = 20;
        cArray<uint8> original, bits, largest;
        original.changeSize(w * h, false);
        bits.changeSize(w * h, false);
        largest.changeSize(w * h, false);
        uint32 seed = 5;
        fillRandom(original.getBuffer(), w, h, w, seed);
        const double values[] = { 0.0, -1.0, -inf, nan };
        for (uint32 i = 0; i < 4; i++)
        {
            for (uint32 j = 0; j < w * h; j++)
                bits.getBuffer()[j] = original.getBuffer()[j];
            rasterBlur(bits.getBuffer(), w, h, w, values[i]);
            for (uint32 j = 0; j < w * h; j++)
                TESTS_ASSERT_EQUAL(bits.getBuffer()[j], original.getBuffer()[j]);
        }
        TESTS_ASSERT_EQUAL(rasterBlurRadius(nan), 0);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(-inf), 0);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(inf), 128);
        TESTS_ASSERT_EQUAL(rasterBlurRadius(1e300), 128);

        // +infinity is the largest sigma, and so is anything above it.
        for (uint32 j = 0; j < w * h; j++)
            bits.getBuffer()[j] = original.getBuffer()[j];
        for (uint32 j = 0; j < w * h; j++)
            largest.getBuffer()[j] = original.getBuffer()[j];
        rasterBlur(bits.getBuffer(), w, h, w, inf);
        rasterBlur(largest.getBuffer(), w, h, w, RASTER_BLUR_MAX_SIGMA);
        for (uint32 j = 0; j < w * h; j++)
            TESTS_ASSERT_EQUAL(bits.getBuffer()[j], largest.getBuffer()[j]);
    }

    void testArguments()
    {
        uint8 bits[16] = { 0 };
        // A stride smaller than the width is an error.
        TESTS_EXCEPTION(rasterBlur(bits, 10, 10, 9, 3.0));
        // width * height must not wrap in 32 bits: 2^32 cells is too many.
        TESTS_EXCEPTION(rasterBlur(bits, 65536, 65536, 65536, 3.0));
    }

    void testShadowWholeAndStrips()
    {
        const uint32 argb = 0xC0102030;
        checkShadowWholeAndStrips(roundBox(20, 15, 100, 70, 12), NULL, 4, argb);
        checkShadowWholeAndStrips(roundBox(20, 15, 100, 70, 12), NULL, 20, 0xFF000000);
        checkShadowWholeAndStrips(roundBox(20, 15, 100, 70, 0), NULL, 2, argb);
        checkShadowWholeAndStrips(roundBox(-30, 40, 200, 300, 8), NULL, 6, argb);
        checkShadowWholeAndStrips(roundBox(10, 10, 20, 12, 2), NULL, 128, argb);
        // The hole: where it is covered, the shadow is left out.
        const cRasterRoundRect hole = roundBox(35, 30, 85, 55, 6);
        checkShadowWholeAndStrips(roundBox(20, 15, 100, 70, 12), &hole, 3, argb);
        const cRasterRoundRect overhang = roundBox(50, 40, 140, 60, 0);
        checkShadowWholeAndStrips(roundBox(20, 15, 100, 70, 12), &overhang, 5, argb);
        // Long straight sides, so that the middle is stretched: the strips start inside it.
        const cRasterRoundRect middleHole = roundBox(60, 40, 150, 120, 10);
        checkShadowWholeAndStrips(roundBox(-20, -50, 300, 300, 4), NULL, 3, argb, 200, 160);
        checkShadowWholeAndStrips(roundBox(-20, -50, 300, 300, 4), &middleHole, 3, argb, 200, 160);
        checkShadowWholeAndStrips(roundBox(-20, -50, 300, 300, 30), &middleHole, 4, argb, 200, 160);
    }

    void testInnerShadow()
    {
        const uint32 argb = 0xFF102030;
        const cRasterRoundRect shape = roundBox(10, 8, 110, 80, 14);
        checkInnerWholeAndStrips(shape, roundBox(30, 28, 90, 60, 8), 4, argb);
        checkInnerWholeAndStrips(shape, roundBox(30, 28, 90, 60, 0), 12, 0x80405060);
        checkInnerWholeAndStrips(shape, roundBox(-50, -50, 300, 300, 0), 3, argb);
        checkInnerWholeAndStrips(roundBox(-20, -50, 300, 300, 4), roundBox(60, 40, 150, 120, 10), 3,
                                 argb, 200, 160);
        checkInnerWholeAndStrips(roundBox(-20, -50, 300, 300, 4), roundBox(60, 40, 150, 120, 10), 3,
                                 argb, 200, 160);
        // sigma 0: the shape without the opening.
        cPage a(120, 90, 0), b(120, 90, 0);
        cRasterCompImage ia = a.image(), ib = b.image();
        const cRasterRoundRect opening = roundBox(30, 28, 90, 60, 8);
        rasterInnerShadow(ia, shape, opening, 0, argb);
        cRasterRoundRect::fill(ib, shape, &opening, argb, false);
        checkSamePage(a, b);
    }

    // The shadow of a box is the product of the one dimensional weights of the definition.
    void testShadowDefinition()
    {
        const uint32 w = 200, h = 200, r = 3, n = 2 * r + 1;
        cPage page(w, h, 0);
        cRasterCompImage image = page.image();
        rasterShadow(image, roundBox(50, 50, 150, 150, 0), NULL, 3.0, 0xFF000000);
        cArray<uint64> c;
        tripleCounts(r, c);
        const double d = (double)n * n * n;
        // The weight of the offset dx for a box of the cells 50..149 in the row of the pixel x.
        for (uint32 y = 40; y < 160; y += 3)
            for (uint32 x = 40; x < 160; x += 3)
            {
                double gx = 0, gy = 0;
                for (int32 j = 50; j < 150; j++)
                {
                    const int32 dx = (int32)x - j, dy = (int32)y - j;
                    if (dx >= -3 * (int32)r && dx <= 3 * (int32)r)
                        gx += c.getBuffer()[dx + 3 * r] / d;
                    if (dy >= -3 * (int32)r && dy <= 3 * (int32)r)
                        gy += c.getBuffer()[dy + 3 * r] / d;
                }
                const double v = 255.0 * gx * gy;
                TESTS_ASSERT(levelMatches((uint8)(page.at(x, y) >> 24), v));
            }
    }

    void testShadowExtremes()
    {
        const uint32 w = 40, h = 30, argb = 0xFF336699;
        // A box of the whole int32 range covers the page: every pixel is the colour.
        cPage all(w, h, 0);
        cRasterCompImage image = all.image();
        rasterShadow(image, roundBox(INT_LOW, INT_LOW, INT_HIGH, INT_HIGH, 0), NULL, 5.0, argb);
        for (uint32 y = 0; y < h; y++)
            for (uint32 x = 0; x < w; x++)
                TESTS_ASSERT_EQUAL(all.at(x, y), argb);
        // Boxes beyond either end of the range show nothing.
        cPage left(w, h, 0x12345678), right(w, h, 0x12345678);
        image = left.image();
        rasterShadow(image, roundBox(INT_LOW, INT_LOW, INT_LOW + 20, INT_HIGH, 0), NULL, 5.0, argb);
        image = right.image();
        rasterShadow(image, roundBox(INT_HIGH - 20, INT_LOW, INT_HIGH, INT_HIGH, 0), NULL, 5.0, argb);
        for (uint32 y = 0; y < h; y++)
            for (uint32 x = 0; x < w; x++)
            {
                TESTS_ASSERT_EQUAL(left.at(x, y), 0x12345678u);
                TESTS_ASSERT_EQUAL(right.at(x, y), 0x12345678u);
            }
        // Huge corners, and a box whose left edge is inside the page: it must not fail, and the
        // interior beyond the reach of the blur is the colour.
        cPage huge(w, h, 0);
        image = huge.image();
        rasterShadow(image, roundBox(INT_LOW, INT_LOW, INT_HIGH, INT_HIGH, INT_HIGH), NULL, 7.0, argb);
        cPage edge(w, h, 0);
        image = edge.image();
        rasterShadow(image, roundBox(10, 5, INT_HIGH, INT_HIGH, 0), NULL, 2.0, argb);
        for (uint32 y = 11; y < h; y++)
            for (uint32 x = 16; x < w; x++)
                TESTS_ASSERT_EQUAL(edge.at(x, y), argb);
        for (uint32 y = 0; y < h; y++)
            for (uint32 x = 0; x < 4; x++)
                TESTS_ASSERT_EQUAL(edge.at(x, y), 0u);
    }

    void testShadowAlphaAndClip()
    {
        const uint32 w = 60, h = 40;
        // A colour of alpha 0x80: the full coverage of a box shows the premultiplied colour.
        cPage half(w, h, 0);
        cRasterCompImage image = half.image();
        rasterShadow(image, roundBox(INT_LOW, INT_LOW, INT_HIGH, INT_HIGH, 0), NULL, 3.0,
                     0x80336699);
        TESTS_ASSERT_EQUAL(half.at(30, 20), premultipliedOf(0x80336699));
        // Several disjoint rectangles: the pixels outside them are left alone, the others are the
        // whole shadow.
        cRasterRect clip[2] = { cRasterRect(0, 0, 25, 40), cRasterRect(30, 5, 60, 30) };
        const cRasterRoundRect shape = roundBox(10, 8, 50, 35, 9);
        cPage whole(w, h, 0x11223344), some(w, h, 0x11223344);
        image = whole.image();
        rasterShadow(image, shape, NULL, 3.0, 0xC0102030);
        image = some.image();
        image.setClip(clip, 2);
        rasterShadow(image, shape, NULL, 3.0, 0xC0102030);
        for (uint32 y = 0; y < h; y++)
            for (uint32 x = 0; x < w; x++)
            {
                const bool inside = (x < 25) || (x >= 30 && x < 60 && y >= 5 && y < 30);
                if (inside) {
                    TESTS_ASSERT_EQUAL(some.at(x, y), whole.at(x, y));
                } else {
                    TESTS_ASSERT_EQUAL(some.at(x, y), 0x11223344u);
                }
            }
    }

    // Four different radii, the largest not at the first corner, across and down, on a long shape.
    void testShadowRadii()
    {
        cRasterRoundRect shape = roundBox(10, 8, 410, 268, 0);
        const int32 rx[4] = { 4, 30, 12, 7 }, ry[4] = { 9, 6, 25, 11 };
        for (int i = 0; i < 4; i++)
        {
            shape.rx[i] = rx[i];
            shape.ry[i] = ry[i];
        }
        checkShadowWholeAndStrips(shape, NULL, 3, 0xC0102030, 440, 280);
        // A long hole whose straight part differs from the shape's.
        cRasterRoundRect hole = roundBox(30, 60, 390, 130, 8);
        hole.ry[2] = 20;
        checkShadowWholeAndStrips(shape, &hole, 3, 0xC0102030, 440, 280);
        checkInnerWholeAndStrips(shape, hole, 3, 0xC0102030, 440, 280);
    }

    // Without a blur the shadow is the shape less the hole; where both are the same box, nothing shows.
    void testRadiusZeroWithHole()
    {
        const uint32 w = 60, h = 40, background = 0xFF405060;
        const cRasterRoundRect shape = roundBox(5, 5, 50, 30, 6);
        const cRasterRoundRect hole = roundBox(15, 12, 40, 25, 3);
        cPage a(w, h, background), b(w, h, background);
        cRasterCompImage ia = a.image(), ib = b.image();
        rasterShadow(ia, shape, &hole, 0, 0xC0102030);
        cRasterRoundRect::fill(ib, shape, &hole, 0xC0102030, false);
        checkSamePage(a, b);
        cPage c(w, h, background);
        cRasterCompImage ic = c.image();
        rasterShadow(ic, shape, &shape, 0, 0xFF102030);
        for (uint32 y = 0; y < h; y++)
            for (uint32 x = 0; x < w; x++)
                TESTS_ASSERT_EQUAL(c.at(x, y), background);
    }

    // The huge box of int32 coordinates and radii: its corner is far away, and the pixel (0, 0) lies
    // outside of it, so its shadow is zero; the straight part is the colour.
    void testShadowHugeBox()
    {
        const uint32 w = 120, h = 120, background = 0;
        cRasterRoundRect shape = roundBox(-292893200, -292893200, 1707106800, 1707106800, 1000000000);
        cPage page(w, h, background);
        cRasterCompImage image = page.image();
        rasterShadow(image, shape, NULL, 1.5, 0xFF202020);
        TESTS_ASSERT_EQUAL(page.at(0, 0), background);
        TESTS_ASSERT_EQUAL(page.at(100, 100), 0xFF202020u);
        TESTS_ASSERT_EQUAL(page.at(119, 119), 0xFF202020u);
        // (0, 119) lies 57 pixels inside the corner arc, so it is the colour too.
        TESTS_ASSERT_EQUAL(page.at(0, 119), 0xFF202020u);

        // Reflect the same circle across the centre of the first 64 pixels.
        shape = roundBox(-1707106736, -1707106736, 292893264, 292893264, 1000000000);
        cPage mirror(64, 64, background);
        cRasterCompImage reflected = mirror.image();
        rasterShadow(reflected, shape, NULL, 1.5, 0xFF202020);
        for (uint32 y = 0; y < 64; ++y)
            for (uint32 x = 0; x < 64; ++x)
                TESTS_ASSERT_EQUAL(mirror.at(x, y), page.at(63 - x, 63 - y));
    }

    // A pill: its radius is far larger than its height, and is fitted to it before anything else.
    void testShadowPill()
    {
        checkShadowWholeAndStrips(roundBox(10, 10, 1010, 40, 9999), NULL, 3, 0xC0102030, 1030, 64);
        checkInnerWholeAndStrips(roundBox(10, 10, 1010, 40, 9999), roundBox(30, 20, 990, 30, 9999),
                                 3, 0xC0102030, 1030, 64);
    }

    // Many clips: the parts of the page are one or several, and the pixels are the same either way.
    void testShadowManyClips()
    {
        const uint32 w = 320, h = 80, background = 0xFF405060;
        const cRasterRoundRect shape = roundBox(20, 10, 300, 60, 10);
        cPage want(w, h, background);
        wholeShadow(want, shape, NULL, 20, 0xC0102030);
        cArray<cRasterRect> clips;
        clips.changeSize(40, false);
        for (uint32 i = 0; i < 40; i++)
            clips[i] = cRasterRect((int32)(i * 8), 0, (int32)(i * 8 + 8), (int32)h);
        cPage many(w, h, background);
        cRasterCompImage image = many.image();
        image.setClip(clips.getBuffer(), 40);
        rasterShadow(image, shape, NULL, 20, 0xC0102030);
        checkSamePage(many, want);
        // Two clips at opposite corners, far apart: each is computed on its own.
        cRasterRect corners[2] = { cRasterRect(0, 0, 20, 20), cRasterRect(290, 55, 320, 80) };
        cPage distant(w, h, background);
        image = distant.image();
        image.setClip(corners, 2);
        rasterShadow(image, shape, NULL, 20, 0xC0102030);
        for (uint32 y = 0; y < h; y++)
            for (uint32 x = 0; x < w; x++)
            {
                const bool inside = (x < 20 && y < 20) || (x >= 290 && y >= 55);
                TESTS_ASSERT_EQUAL(distant.at(x, y), inside ? want.at(x, y) : background);
            }
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterBlur g_globalTestRasterBlur;
