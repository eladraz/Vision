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
        const double inf = 1.0 / 0.0;
        const double nan = 0.0 / 0.0;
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

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterBlur g_globalTestRasterBlur;
