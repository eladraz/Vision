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
 * rasterBlur.cpp
 *
 * Soft shadows (see rasterBlur.h).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterBlur.h"

#include "Vision/raster/internal/rasterMath.h"
#include "xStl/data/array.h"

// Columns which are blurred together. Sixteen cells of 8 bytes are two cache lines per row,
// and a strip of a few thousand rows stays in the second level cache.
static const uint32 BLUR_LANES = 16;

#if VISION_FAST_MATH
// A cell is a level in 8 fraction bits (at most 255 * 256 = 65280), so one pass rounds its mean to
// 1/256 of a level. The sum of 257 cells (the largest window) is below 2^25, so 32 bits are enough.
typedef uint32 cBlurCell;
static const cBlurCell BLUR_UNIT = 256;
#else
// A cell is a whole number of levels and no pass divides. The three passes across give sums of
// at most 255 * 257^3 < 2^33 and the six passes give sums of at most 255 * 257^6 < 2^57, which is
// a cell of 64 bits. The radius is at most 128 (RASTER_BLUR_MAX_SIGMA), so 257 is the widest box.
// Every intermediate value is exact, and the final sum S over the divisor d = 257^6 is rounded once.
typedef uint64 cBlurCell;
static const cBlurCell BLUR_UNIT = 1;
#endif

/*
 * sigma after the clamp to 0..RASTER_BLUR_MAX_SIGMA. NaN fails the test and becomes 0.
 */
static double clampSigma(double sigma)
{
    if (!(sigma > 0))
        return 0;
    if (sigma > RASTER_BLUR_MAX_SIGMA)
        return RASTER_BLUR_MAX_SIGMA;
    return sigma;
}

int32 rasterBlurRadius(double sigma)
{
    // A box of width 2r+1 has a variance of ((2r+1)^2 - 1) / 12, so three of them have a quarter of
    // (2r+1)^2 - 1. That is sigma^2 when 2r+1 = sqrt(4 sigma^2 + 1). The value is at most 128.
    const double s = clampSigma(sigma);
    return (int32)((rasterSqrt(4 * s * s + 1) - 1) / 2 + 0.5);
}

// round(2^32 / n): the reciprocal of a box width, so that a mean is a multiplication.
static uint64 blurRecip(uint32 n)
{
    return (((uint64)1 << 32) + n / 2) / n;
}

// The result of a box pass from its running sum.
static inline cBlurCell blurMean(cBlurCell sum, uint64 recip)
{
#if VISION_FAST_MATH
    // sum / n as sum * recip / 2^32, rounded to the nearest unit.
    return (cBlurCell)(((uint64)sum * recip + ((uint64)1 << 31)) >> 32);
#else
    (void)recip;
    return sum;
#endif
}

/*
 * One box pass over a line of n cells: out[i] is the sum of in[i-r..i+r], with the cells
 * outside of the line taken as zero. The sum slides along the line, so each cell costs
 * one addition and one subtraction whatever the radius.
 */
static void boxLine(const cBlurCell* in, cBlurCell* out, uint32 n, uint32 r, uint64 recip)
{
    if (n == 0)
        return;
    cBlurCell sum = 0;
    const uint32 last = (r < n) ? r : n - 1;
    for (uint32 j = 0; j <= last; j++)
        sum += in[j];
    for (uint32 i = 0; i < n; i++)
    {
        out[i] = blurMean(sum, recip);
        if ((uint64)i + r + 1 < n)
            sum += in[i + r + 1];
        if (i >= r)
            sum -= in[i - r];
    }
}

/*
 * The same box pass down a strip of 'lanes' columns: row y is the cells in[y * lanes ..].
 * The columns are adjacent in memory, so one row is read at a time and the sums of the
 * lanes are kept side by side.
 */
static void boxStrip(const cBlurCell* in, cBlurCell* out, uint32 h, uint32 lanes, uint32 r,
                     uint64 recip)
{
    cBlurCell sum[BLUR_LANES] = { 0 };
    const uint32 last = (r < h) ? r : h - 1;
    for (uint32 j = 0; j <= last; j++)
        for (uint32 k = 0; k < lanes; k++)
            sum[k] += in[(uint64)j * lanes + k];
    for (uint32 i = 0; i < h; i++)
    {
        cBlurCell* row = out + (uint64)i * lanes;
        for (uint32 k = 0; k < lanes; k++)
            row[k] = blurMean(sum[k], recip);
        if ((uint64)i + r + 1 < h)
        {
            const cBlurCell* add = in + ((uint64)i + r + 1) * lanes;
            for (uint32 k = 0; k < lanes; k++)
                sum[k] += add[k];
        }
        if (i >= r)
        {
            const cBlurCell* del = in + ((uint64)i - r) * lanes;
            for (uint32 k = 0; k < lanes; k++)
                sum[k] -= del[k];
        }
    }
}

/*
 * A cell of the last pass as a level of the mask, with n the width of the box.
 */
static inline uint8 blurLevel(cBlurCell v, uint32 n)
{
#if VISION_FAST_MATH
    (void)n;
    // v is in 1/256 of a level; round to the nearest level.
    return (uint8)((v + 128) >> 8);
#else
    // v / d is the blur with d = n^6 (three passes of n across and three down). Rounding half up
    // is floor(v / d + 1/2) = floor((2v + d) / (2d)), and 2v + d stays below 2^63.
    const uint64 n3 = (uint64)n * n * n;
    const uint64 d = n3 * n3;
    return (uint8)((2 * (uint64)v + d) / (2 * d));
#endif
}

void rasterBlur(uint8* bits, uint32 width, uint32 height, uint32 stride, double sigma)
{
    if (stride < width)
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    const int32 radius = rasterBlurRadius(sigma);
    if (radius == 0 || width == 0 || height == 0)
        return;
    // The cells are indexed with 32 bits by cArray.
    const uint64 count = (uint64)width * height;
    if (count > 0xFFFFFFFFu)
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);

    const uint32 r = (uint32)radius;
    const uint32 n = 2 * r + 1;
    const uint64 recip = blurRecip(n);

    // Across: each row is blurred in two scratch rows and its result kept in 'cells'. 'cells' is the
    // whole mask at the cell type, so the passes down need no copy of the rows.
    cArray<cBlurCell> cells;
    cells.changeSize((uint32)count, false);
    cArray<cBlurCell> rowA, rowB;
    rowA.changeSize(width, false);
    rowB.changeSize(width, false);
    cBlurCell* a = rowA.getBuffer();
    cBlurCell* b = rowB.getBuffer();
    for (uint32 y = 0; y < height; y++)
    {
        const uint8* src = bits + (uint64)y * stride;
        for (uint32 x = 0; x < width; x++)
            a[x] = (cBlurCell)src[x] * BLUR_UNIT;
        boxLine(a, b, width, r, recip);
        boxLine(b, a, width, r, recip);
        boxLine(a, cells.getBuffer() + (uint64)y * width, width, r, recip);
    }

    // Down: a strip of columns at a time, so the cache holds one strip while its three passes run.
    // The last strip is padded with zero columns which are not written back.
    const uint32 lanes = (width < BLUR_LANES) ? width : BLUR_LANES;
    cArray<cBlurCell> stripA, stripB;
    stripA.changeSize((uint32)((uint64)height * lanes), false);
    stripB.changeSize((uint32)((uint64)height * lanes), false);
    cBlurCell* sa = stripA.getBuffer();
    cBlurCell* sb = stripB.getBuffer();
    for (uint64 x0 = 0; x0 < width; x0 += lanes)
    {
        const uint32 valid = (width - x0 < lanes) ? (uint32)(width - x0) : lanes;
        for (uint32 y = 0; y < height; y++)
        {
            const cBlurCell* row = cells.getBuffer() + (uint64)y * width + x0;
            for (uint32 k = 0; k < lanes; k++)
                sa[(uint64)y * lanes + k] = (k < valid) ? row[k] : 0;
        }
        boxStrip(sa, sb, height, lanes, r, recip);
        boxStrip(sb, sa, height, lanes, r, recip);
        boxStrip(sa, sb, height, lanes, r, recip);
        for (uint32 y = 0; y < height; y++)
        {
            uint8* dst = bits + (uint64)y * stride + x0;
            for (uint32 k = 0; k < valid; k++)
                dst[k] = blurLevel(sb[(uint64)y * lanes + k], n);
        }
    }
}
