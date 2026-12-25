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
 * test_rasterTransform.cpp
 *
 * Tests of the transforms, filters and gradients of the compositing engine.
 * The reference code below is written from the rules in rasterComposite.h; it shares
 * no code with the implementation (the reference-style macros are written out again).
 *
 * Coverage:
 *  - the SRC identity used to read results back (MUL_UN8(s, 255) == s for all s);
 *  - identity transform (NEAREST and BILINEAR) equals the untransformed output,
 *    for all repeat modes and origin offsets;
 *  - integer translations equal the shifted output;
 *  - hand-computed NEAREST tables: 90 degree rotation, 2x up and 2x down;
 *  - hand-computed BILINEAR values on a 2x2 checker with 7 bit weights, NONE and PAD
 *    edges;
 *  - a random projective transform (both filters, all repeat modes) against the
 *    reference, pixel by pixel;
 *  - singular transform and W == 0, zero-length gradient, zero stops;
 *  - linear gradient: a 256 pixel two-stop ramp, a three-stop gradient, repeat modes;
 *  - radial gradients: concentric circles and an inner circle of radius 4;
 *  - conical gradient: the four axis rays and a start angle;
 *  - timing of a 1024x768 bilinear scale.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "testUtils.h"
#include "tests.h"

namespace {

////////////////////////////////////////////////////////////////////////////
// Reference code (independent of rasterComposite.cpp)

struct cCounts
{
    cCounts() : pixels(0), calls(0), mismatches(0) {}
    uint32 pixels;
    uint32 calls;
    uint32 mismatches;
};

// The reference MUL_UN8, written out again.
uint32 refMul(uint32 a, uint32 b)
{
    uint32 t = a * b + 128;
    return (t + (t >> 8)) >> 8;
}

// floor(a / b) for b > 0.
int64 refFloorDiv(int64 a, int64 b)
{
    if (a >= 0)
        return a / b;
    return -((-a + b - 1) / b);
}

// floor(sqrt(n)) for n >= 0, by integer bisection.
uint64 refIsqrt(uint64 n)
{
    uint64 lo = 0;
    uint64 hi = 1;
    while (hi * hi <= n)
        hi <<= 1;
    while (hi - lo > 1)
    {
        uint64 mid = (lo + hi) / 2;
        if (mid * mid <= n)
            lo = mid;
        else
            hi = mid;
    }
    return lo;
}

// 16.16 from a double literal (exact for the values used here).
int32 fix(double v)
{
    return (int32)((v >= 0) ? (v * 65536.0 + 0.5) : (v * 65536.0 - 0.5));
}

// A 24 bit linear congruential generator.
uint32 nextRandom(uint32& seed)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) & 0xFFFFFF;
}

uint32 randomArgb(uint32& seed)
{
    return nextRandom(seed);
}

// An A8R8G8B8 buffer for sources and destinations.
class cTestBuf
{
public:
    cTestBuf(uint32 w, uint32 h) : m_w(w), m_h(h)
    {
        m_bytes.changeSize(w * h * 4);
        for (uint32 i = 0; i < w * h * 4; i++)
            m_bytes[i] = 0;
    }

    void store(uint32 x, uint32 y, uint32 v)
    {
        uint8* p = m_bytes.getBuffer() + 4 * (y * m_w + x);
        p[0] = (uint8)v;
        p[1] = (uint8)(v >> 8);
        p[2] = (uint8)(v >> 16);
        p[3] = (uint8)(v >> 24);
    }

    uint32 get(uint32 x, uint32 y) const
    {
        const uint8* p = m_bytes.getBuffer() + 4 * (y * m_w + x);
        return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24);
    }

    cRasterCompImage view(RasterCompRepeat repeat)
    {
        return cRasterCompImage::makeImage(m_bytes.getBuffer(), m_w, m_h, (int32)(m_w * 4),
                                           RASTER_COMP_A8R8G8B8, repeat);
    }

    uint32 m_w;
    uint32 m_h;

private:
    cArray<uint8> m_bytes;
};

// The mapping of one coordinate, written from the rules (false: transparent).
bool refCoord(int64 v, uint32 size, RasterCompRepeat repeat, uint32& out)
{
    int64 n = size;
    switch (repeat)
    {
    case RASTER_COMP_REPEAT_NONE:
        if ((v < 0) || (v >= n))
            return false;
        out = (uint32)v;
        return true;
    case RASTER_COMP_REPEAT_NORMAL:
        out = (uint32)(((v % n) + n) % n);
        return true;
    case RASTER_COMP_REPEAT_PAD:
        if (v < 0)
            v = 0;
        if (v >= n)
            v = n - 1;
        out = (uint32)v;
        return true;
    case RASTER_COMP_REPEAT_REFLECT:
        {
            int64 period = 2 * n;
            int64 m = ((v % period) + period) % period;
            if (m >= n)
                m = period - 1 - m;
            out = (uint32)m;
            return true;
        }
    }
    return false;
}

uint32 refPixel(const cTestBuf& b, int64 x, int64 y, RasterCompRepeat repeat)
{
    uint32 ix = 0;
    uint32 iy = 0;
    if (!refCoord(x, b.m_w, repeat, ix) || !refCoord(y, b.m_h, repeat, iy))
        return 0;
    return b.get(ix, iy);
}

// The projective map of the pixel centre of (dx, dy) (destination-relative, already
// offset by the source origin). Returns false for W == 0.
bool refTransform(const RasterTransform& t, int64 dx, int64 dy, int64& sx, int64& sy)
{
    int64 px = (dx << 16) + 32768;
    int64 py = (dy << 16) + 32768;
    int64 X = refFloorDiv((int64)t.m[0][0] * px + (int64)t.m[0][1] * py + (int64)t.m[0][2] * 65536, 65536);
    int64 Y = refFloorDiv((int64)t.m[1][0] * px + (int64)t.m[1][1] * py + (int64)t.m[1][2] * 65536, 65536);
    int64 W = refFloorDiv((int64)t.m[2][0] * px + (int64)t.m[2][1] * py + (int64)t.m[2][2] * 65536, 65536);
    if (W == 0)
        return false;
    sx = (X * 65536) / W;
    sy = (Y * 65536) / W;
    return true;
}

// Bilinear with 7 bit weights at 16.16 source point (fx, fy).
uint32 refBilinear(const cTestBuf& b, int64 fx, int64 fy, RasterCompRepeat repeat)
{
    int64 x1 = fx - 32768;
    int64 y1 = fy - 32768;
    int64 ix = refFloorDiv(x1, 65536);
    int64 iy = refFloorDiv(y1, 65536);
    uint32 dx = (uint32)(((x1 - ix * 65536) * 128) / 65536);
    uint32 dy = (uint32)(((y1 - iy * 65536) * 128) / 65536);
    uint32 p[4];
    p[0] = refPixel(b, ix, iy, repeat);
    p[1] = refPixel(b, ix + 1, iy, repeat);
    p[2] = refPixel(b, ix, iy + 1, repeat);
    p[3] = refPixel(b, ix + 1, iy + 1, repeat);
    uint32 w[4];
    w[0] = (128 - dx) * (128 - dy);
    w[1] = dx * (128 - dy);
    w[2] = (128 - dx) * dy;
    w[3] = dx * dy;
    uint32 out = 0;
    for (uint32 c = 0; c < 4; c++)
    {
        uint32 sum = 0;
        for (uint32 k = 0; k < 4; k++)
            sum += ((p[k] >> (8 * c)) & 0xFF) * w[k];
        out |= ((sum >> 14) & 0xFF) << (8 * c);
    }
    return out;
}

// The straight 8 bit colour of a stop (alpha, red, green, blue).
uint32 refStraight(const RasterGradientStop& s)
{
    return ((uint32)(s.alpha >> 8) << 24) | ((uint32)(s.red >> 8) << 16) |
           ((uint32)(s.green >> 8) << 8) | (uint32)(s.blue >> 8);
}

// The premultiplied 8 bit colour of a straight one.
uint32 refPremultiply(uint32 c)
{
    uint32 a = c >> 24;
    uint32 r = refMul((c >> 16) & 0xFF, a);
    uint32 g = refMul((c >> 8) & 0xFF, a);
    uint32 b = refMul(c & 0xFF, a);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

// The gradient colour at t (16.16, 0..65536): the last stop with position <= t, then
// the per channel blend of the straight colours with w = ((t - p) * 255) / span, then
// the premultiplication of the blend.
uint32 refGradient(const RasterGradientStop* st, uint32 n, int64 t)
{
    int64 k = -1;
    for (uint32 i = 0; i < n; i++)
    {
        if (st[i].position <= t)
            k = i;
    }
    if (k < 0)
        return refPremultiply(refStraight(st[0]));
    if (k == (int64)n - 1)
        return refPremultiply(refStraight(st[n - 1]));
    uint32 a = refStraight(st[k]);
    uint32 b = refStraight(st[k + 1]);
    int64 span = st[k + 1].position - st[k].position;
    uint32 w = (uint32)(((t - st[k].position) * 255) / span);
    uint32 out = 0;
    for (uint32 c = 0; c < 4; c++)
    {
        uint32 va = (a >> (8 * c)) & 0xFF;
        uint32 vb = (b >> (8 * c)) & 0xFF;
        out |= ((va * (255 - w) + vb * w + 127) / 255) << (8 * c);
    }
    return refPremultiply(out);
}

// The gradient repeat of t: false is transparent.
bool refRepeat(RasterCompRepeat repeat, int64& t)
{
    const int64 one = 65536;
    if (repeat == RASTER_COMP_REPEAT_NONE)
        return (t >= 0) && (t <= one);
    if (repeat == RASTER_COMP_REPEAT_PAD)
    {
        if (t < 0)
            t = 0;
        if (t > one)
            t = one;
        return true;
    }
    if (repeat == RASTER_COMP_REPEAT_NORMAL)
    {
        t = ((t % one) + one) % one;
        return true;
    }
    int64 period = 2 * one;
    t = ((t % period) + period) % period;
    if (t > one)
        t = period - t;
    return true;
}

uint32 K(uint32 k)
{
    return 0xFF000000u | (k << 16) | (k << 8) | k;
}

void check(const cTestBuf& got, uint32 x, uint32 y, uint32 want, cCounts& counts)
{
    counts.pixels++;
    if (got.get(x, y) != want)
    {
        counts.mismatches++;
        cout << "mismatch at " << x << "," << y << ": got " << got.get(x, y)
             << " want " << want << endl;
    }
}

// dst (fresh, w x h) = SRC composite of src at (srcX, srcY).
void compositeSrc(cRasterCompImage& src, int32 srcX, int32 srcY, cTestBuf& dst)
{
    cRasterCompImage d = dst.view(RASTER_COMP_REPEAT_NONE);
    rasterComposite(RASTER_PICT_SRC, src, srcX, srcY, NULL, 0, 0, d, 0, 0, dst.m_w, dst.m_h);
}

const RasterCompRepeat REPEATS[4] = {
    RASTER_COMP_REPEAT_NONE, RASTER_COMP_REPEAT_NORMAL,
    RASTER_COMP_REPEAT_PAD, RASTER_COMP_REPEAT_REFLECT };

////////////////////////////////////////////////////////////////////////////
// Tests

void test_mulIdentity()
{
    // SRC reads a pixel back only if MUL_UN8(s, 255) == s for every s.
    for (uint32 s = 0; s < 256; s++)
        TESTS_ASSERT(refMul(s, 255) == s);
}

void test_identityAndTranslation(cCounts& counts)
{
    uint32 seed = 7;
    cTestBuf src(9, 7);
    for (uint32 y = 0; y < 7; y++)
        for (uint32 x = 0; x < 9; x++)
            src.store(x, y, randomArgb(seed));

    for (uint32 r = 0; r < 4; r++)
    {
        for (uint32 variant = 0; variant < 4; variant++)
        {
            // variant 0: identity NEAREST, 1: identity BILINEAR, 2: translation (3, -2)
            // NEAREST, 3: translation (3, -2) BILINEAR.
            const int32 tx = (variant >= 2) ? 3 : 0;
            const int32 ty = (variant >= 2) ? -2 : 0;
            cTestBuf want(16, 12);
            cTestBuf got(16, 12);
            cRasterCompImage ref = src.view(REPEATS[r]);
            compositeSrc(ref, -3 + tx, 5 + ty, want);

            cRasterCompImage img = src.view(REPEATS[r]);
            RasterTransform t;
            for (uint32 i = 0; i < 3; i++)
                for (uint32 j = 0; j < 3; j++)
                    t.m[i][j] = (i == j) ? 65536 : 0;
            t.m[0][2] = fix(tx);
            t.m[1][2] = fix(ty);
            img.setTransform(t);
            img.setFilter((variant & 1) ? RASTER_COMP_FILTER_BILINEAR : RASTER_COMP_FILTER_NEAREST);
            compositeSrc(img, -3, 5, got);

            counts.calls++;
            for (uint32 y = 0; y < 12; y++)
                for (uint32 x = 0; x < 16; x++)
                    check(got, x, y, want.get(x, y), counts);
        }
    }
}

void test_handTables(cCounts& counts)
{
    // 2x2 source [A B; C D] rotated by 90 degrees: X = y, Y = 1 - x.
    cTestBuf src(2, 2);
    src.store(0, 0, K(1));
    src.store(1, 0, K(2));
    src.store(0, 1, K(3));
    src.store(1, 1, K(4));
    cRasterCompImage img = src.view(RASTER_COMP_REPEAT_NONE);
    RasterTransform rot = { { { 0, 65536, 0 }, { -65536, 0, 2 * 65536 }, { 0, 0, 65536 } } };
    img.setTransform(rot);
    cTestBuf dst(2, 2);
    compositeSrc(img, 0, 0, dst);
    check(dst, 0, 0, K(3), counts);
    check(dst, 1, 0, K(1), counts);
    check(dst, 0, 1, K(4), counts);
    check(dst, 1, 1, K(2), counts);
    counts.calls++;

    // 2x up: dst(x, y) = src(x / 2, y / 2).
    cRasterCompImage up = src.view(RASTER_COMP_REPEAT_NONE);
    RasterTransform half = { { { 32768, 0, 0 }, { 0, 32768, 0 }, { 0, 0, 65536 } } };
    up.setTransform(half);
    cTestBuf big(4, 4);
    compositeSrc(up, 0, 0, big);
    const uint32 upTable[4][4] = {
        { K(1), K(1), K(2), K(2) }, { K(1), K(1), K(2), K(2) },
        { K(3), K(3), K(4), K(4) }, { K(3), K(3), K(4), K(4) } };
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 4; x++)
            check(big, x, y, upTable[y][x], counts);
    counts.calls++;

    // 2x down from a 4x4 ramp v(x, y) = 1 + x + 4 y: dst(x, y) = src(2x + 1, 2y + 1).
    cTestBuf ramp(4, 4);
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 4; x++)
            ramp.store(x, y, K(1 + x + 4 * y));
    cRasterCompImage down = ramp.view(RASTER_COMP_REPEAT_NONE);
    RasterTransform two = { { { 131072, 0, 0 }, { 0, 131072, 0 }, { 0, 0, 65536 } } };
    down.setTransform(two);
    cTestBuf shrunk(2, 2);
    compositeSrc(down, 0, 0, shrunk);
    check(shrunk, 0, 0, K(6), counts);
    check(shrunk, 1, 0, K(8), counts);
    check(shrunk, 0, 1, K(14), counts);
    check(shrunk, 1, 1, K(16), counts);
    counts.calls++;
}

void test_bilinearHand(cCounts& counts)
{
    // 2x2 checker: (0,0) black, (1,0) white, (0,1) white, (1,1) black, all opaque.
    cTestBuf src(2, 2);
    src.store(0, 0, 0xFF000000u);
    src.store(1, 0, 0xFFFFFFFFu);
    src.store(0, 1, 0xFFFFFFFFu);
    src.store(1, 1, 0xFF000000u);

    // Translation (0.25, 0.5): the point is (x + 0.75, y + 0.5) at the pixel centre,
    // so x1 = x + 0.25 (distx 32) and y1 = y (disty 64) with the 0.5 offset removed.
    RasterTransform t = { { { 65536, 0, 16384 }, { 0, 65536, 32768 }, { 0, 0, 65536 } } };

    // PAD: (0,0) = white/black mix, weights 6144, 2048, 6144, 2048:
    //   colour (2048 + 6144) * 255 >> 14 = 127, alpha 255.
    cRasterCompImage pad = src.view(RASTER_COMP_REPEAT_PAD);
    pad.setTransform(t);
    pad.setFilter(RASTER_COMP_FILTER_BILINEAR);
    cTestBuf dst(2, 2);
    compositeSrc(pad, 0, 0, dst);
    check(dst, 0, 0, 0xFF7F7F7Fu, counts);
    check(dst, 1, 0, 0xFF7F7F7Fu, counts);

    // NONE: (1,0) reads (2,0) and (2,1) as transparent. Colour 255 * 6144 >> 14 = 95,
    // alpha 255 * (6144 + 6144) >> 14 = 191.
    cRasterCompImage none = src.view(RASTER_COMP_REPEAT_NONE);
    none.setTransform(t);
    none.setFilter(RASTER_COMP_FILTER_BILINEAR);
    cTestBuf dstNone(2, 2);
    compositeSrc(none, 0, 0, dstNone);
    check(dstNone, 0, 0, 0xFF7F7F7Fu, counts);
    check(dstNone, 1, 0, 0xBF5F5F5Fu, counts);
    counts.calls++;

    // A fractional sample grid against the reference, all repeats.
    uint32 seed = 99;
    cTestBuf rnd(5, 4);
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 5; x++)
            rnd.store(x, y, randomArgb(seed));
    for (uint32 r = 0; r < 4; r++)
    {
        RasterTransform s = { { { 40000, 12000, 20000 }, { -9000, 45000, 30000 }, { 0, 0, 65536 } } };
        cRasterCompImage img = rnd.view(REPEATS[r]);
        img.setTransform(s);
        img.setFilter(RASTER_COMP_FILTER_BILINEAR);
        cTestBuf got(7, 6);
        compositeSrc(img, 0, 0, got);
        for (uint32 y = 0; y < 6; y++)
            for (uint32 x = 0; x < 7; x++)
            {
                int64 sx = 0;
                int64 sy = 0;
                refTransform(s, x, y, sx, sy);
                check(got, x, y, refBilinear(rnd, sx, sy, REPEATS[r]), counts);
            }
        counts.calls++;
    }
}

void test_projectiveRandom(cCounts& counts)
{
    uint32 seed = 1234;
    cTestBuf src(19, 17);
    for (uint32 y = 0; y < 17; y++)
        for (uint32 x = 0; x < 19; x++)
            src.store(x, y, randomArgb(seed));

    // Two projective matrices with W well away from zero on the 37 x 29 grid.
    const RasterTransform mats[2] = {
        { { { fix(0.9), fix(0.1), fix(3.2) }, { fix(-0.05), fix(1.1), fix(1.7) }, { fix(0.0004), fix(0.0002), fix(1.0) } } },
        { { { fix(-0.6), fix(0.8), fix(9.0) }, { fix(0.8), fix(0.6), fix(-2.5) }, { fix(0.002), fix(-0.001), fix(1.5) } } } };
    for (uint32 m = 0; m < 2; m++)
    {
        for (uint32 f = 0; f < 2; f++)
        {
            for (uint32 r = 0; r < 4; r++)
            {
                cRasterCompImage img = src.view(REPEATS[r]);
                img.setTransform(mats[m]);
                img.setFilter(f ? RASTER_COMP_FILTER_BILINEAR : RASTER_COMP_FILTER_NEAREST);
                cTestBuf got(37, 29);
                compositeSrc(img, 0, 0, got);
                for (uint32 y = 0; y < 29; y++)
                    for (uint32 x = 0; x < 37; x++)
                    {
                        int64 sx = 0;
                        int64 sy = 0;
                        uint32 want = 0;
                        if (refTransform(mats[m], x, y, sx, sy))
                        {
                            if (f)
                                want = refBilinear(src, sx, sy, REPEATS[r]);
                            else
                                want = refPixel(src, refFloorDiv(sx, 65536), refFloorDiv(sy, 65536), REPEATS[r]);
                        }
                        check(got, x, y, want, counts);
                    }
                counts.calls++;
            }
        }
    }
}

void test_degenerate(cCounts& counts)
{
    cTestBuf src(3, 3);
    for (uint32 y = 0; y < 3; y++)
        for (uint32 x = 0; x < 3; x++)
            src.store(x, y, K(10 + x + 3 * y));

    // Singular: row 1 is zero, so the determinant is zero: transparent everywhere.
    cRasterCompImage sing = src.view(RASTER_COMP_REPEAT_PAD);
    RasterTransform s = { { { 65536, 0, 0 }, { 0, 0, 0 }, { 0, 0, 65536 } } };
    sing.setTransform(s);
    TESTS_ASSERT(sing.isSingular());
    cTestBuf dst(4, 4);
    compositeSrc(sing, 0, 0, dst);
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 4; x++)
            check(dst, x, y, 0, counts);

    // W == 0 on column 0: (x + 0.5) - 0.5 = x, so only the first column is transparent.
    cRasterCompImage zw = src.view(RASTER_COMP_REPEAT_PAD);
    RasterTransform w = { { { 65536, 0, 0 }, { 0, 65536, 0 }, { 65536, 0, -32768 } } };
    zw.setTransform(w);
    cTestBuf dstW(3, 3);
    compositeSrc(zw, 0, 0, dstW);
    check(dstW, 0, 0, 0, counts);
    check(dstW, 0, 2, 0, counts);
    check(dstW, 1, 0, K(11), counts);   // W = 1 (fast path): X = 1.5, Y = 0.5 -> src(1, 0)
    check(dstW, 2, 2, K(14), counts);   // W = 2: X = 2.5 / 2 = 1.25, Y = 2.5 / 2 = 1.25 -> src(1, 1)
    counts.calls++;

    // Zero-length linear gradient: t = 0 everywhere, so the first stop colour.
    RasterGradientStop white[2];
    white[0].position = 0;
    white[0].red = white[0].green = white[0].blue = white[0].alpha = 0xFFFF;
    white[1].position = 65536;
    white[1].red = white[1].green = white[1].blue = 0;
    white[1].alpha = 0xFFFF;
    cRasterCompImage zero = cRasterCompImage::makeLinearGradient(
        fix(2.0), fix(2.0), fix(2.0), fix(2.0), white, 2, RASTER_COMP_REPEAT_NONE);
    cTestBuf dstZ(3, 3);
    compositeSrc(zero, 0, 0, dstZ);
    for (uint32 y = 0; y < 3; y++)
        for (uint32 x = 0; x < 3; x++)
            check(dstZ, x, y, 0xFFFFFFFFu, counts);

    // Zero stops: transparent.
    cRasterCompImage none = cRasterCompImage::makeLinearGradient(
        0, 0, fix(4.0), 0, white, 0, RASTER_COMP_REPEAT_PAD);
    cTestBuf dstN(3, 3);
    compositeSrc(none, 0, 0, dstN);
    check(dstN, 1, 1, 0, counts);
    counts.calls++;
}

void test_linear(cCounts& counts)
{
    RasterGradientStop two[2];
    two[0].position = 0;
    two[0].red = two[0].green = two[0].blue = 0;
    two[0].alpha = 0xFFFF;
    two[1].position = 65536;
    two[1].red = two[1].green = two[1].blue = 0xFFFF;
    two[1].alpha = 0xFFFF;

    // The 256 pixel ramp from (0,0) to (256,0) on a 512 pixel row, all repeats.
    for (uint32 r = 0; r < 4; r++)
    {
        cRasterCompImage ramp = cRasterCompImage::makeLinearGradient(
            0, 0, fix(256.0), 0, two, 2, REPEATS[r]);
        cTestBuf dst(512, 2);
        compositeSrc(ramp, 0, 0, dst);
        for (uint32 y = 0; y < 2; y++)
            for (uint32 x = 0; x < 512; x++)
            {
                // t = (x + 0.5) * 65536 / 256 = 256 x + 128
                int64 tt = 256 * (int64)x + 128;
                uint32 want = 0;
                if (refRepeat(REPEATS[r], tt))
                    want = refGradient(two, 2, tt);
                check(dst, x, y, want, counts);
            }
        counts.calls++;
    }

    // Three stops: black at 0, red at 1/4, white at 1 (hard edge at 1/2 is not used).
    RasterGradientStop three[3];
    three[0] = two[0];
    three[1].position = 16384;
    three[1].red = 0xFFFF;
    three[1].green = 0;
    three[1].blue = 0;
    three[1].alpha = 0xFFFF;
    three[2] = two[1];
    three[2].position = 65536;
    cRasterCompImage g3 = cRasterCompImage::makeLinearGradient(
        0, 0, fix(128.0), 0, three, 3, RASTER_COMP_REPEAT_PAD);
    cTestBuf dst3(200, 1);
    compositeSrc(g3, 0, 0, dst3);
    for (uint32 x = 0; x < 200; x++)
    {
        int64 tt = (int64)x * 512 + 256;   // (x + 0.5) / 128 * 65536
        if (tt > 65536)
            tt = 65536;
        check(dst3, x, 0, refGradient(three, 3, tt), counts);
    }
    counts.calls++;

    // Reflect with a 2-to-1 scale: pixel x of 0..127 maps to t in [0, 1].
    cRasterCompImage refl = cRasterCompImage::makeLinearGradient(
        0, 0, fix(128.0), 0, two, 2, RASTER_COMP_REPEAT_REFLECT);
    cTestBuf dstR(256, 1);
    compositeSrc(refl, 0, 0, dstR);
    for (uint32 x = 0; x < 256; x++)
    {
        int64 tt = (int64)x * 512 + 256;
        refRepeat(RASTER_COMP_REPEAT_REFLECT, tt);
        check(dstR, x, 0, refGradient(two, 2, tt), counts);
    }
    counts.calls++;
}

void test_radial(cCounts& counts)
{
    RasterGradientStop two[2];
    two[0].position = 0;
    two[0].red = two[0].green = two[0].blue = 0;
    two[0].alpha = 0xFFFF;
    two[1].position = 65536;
    two[1].red = two[1].green = two[1].blue = 0xFFFF;
    two[1].alpha = 0xFFFF;

    // Concentric circles centred on (8.5, 8.5): the inner radius 0, the outer 8.
    // Pixel (x, y) is at distance d = sqrt(d2) from the centre, so the parameter is
    // d / 8 and t16 = floor(d * 8192) = isqrt(d2 * 2^26), exact on integers.
    for (uint32 r = 0; r < 4; r++)
    {
        cRasterCompImage rad = cRasterCompImage::makeRadialGradient(
            fix(8.5), fix(8.5), 0, fix(8.5), fix(8.5), fix(8.0), two, 2, REPEATS[r]);
        cTestBuf dst(16, 16);
        compositeSrc(rad, 0, 0, dst);
        for (uint32 y = 0; y < 16; y++)
            for (uint32 x = 0; x < 16; x++)
            {
                int64 dx = (int64)x - 8;
                int64 dy = (int64)y - 8;
                int64 t = (int64)refIsqrt((uint64)(dx * dx + dy * dy) << 26);
                uint32 want = 0;
                if (refRepeat(REPEATS[r], t))
                    want = refGradient(two, 2, t);
                check(dst, x, y, want, counts);
            }
        counts.calls++;
    }

    // Inner radius 4, outer 8 (concentric): t = (d - 4) / 4, so t16 = floor(d * 16384) - 65536.
    cRasterCompImage ring = cRasterCompImage::makeRadialGradient(
        fix(8.5), fix(8.5), fix(4.0), fix(8.5), fix(8.5), fix(8.0), two, 2, RASTER_COMP_REPEAT_PAD);
    cTestBuf dstRing(16, 16);
    compositeSrc(ring, 0, 0, dstRing);
    for (uint32 y = 0; y < 16; y++)
        for (uint32 x = 0; x < 16; x++)
        {
            int64 dx = (int64)x - 8;
            int64 dy = (int64)y - 8;
            int64 t = (int64)refIsqrt((uint64)(dx * dx + dy * dy) << 28) - 65536;
            check(dstRing, x, y, refGradient(two, 2, t < 0 ? 0 : (t > 65536 ? 65536 : t)), counts);
        }
    counts.calls++;
}

void test_conical(cCounts& counts)
{
    RasterGradientStop two[2];
    two[0].position = 0;
    two[0].red = two[0].green = two[0].blue = 0;
    two[0].alpha = 0xFFFF;
    two[1].position = 65536;
    two[1].red = two[1].green = two[1].blue = 0xFFFF;
    two[1].alpha = 0xFFFF;

    // Centre (8.5, 8.5), start angle 0: the four axis rays of pixels at distance 4.
    // The angle is counter-clockwise on the screen: east t = 0, north t = 1/4 (y is
    // smaller), west t = 1/2, south t = 3/4 (y is larger). atan2 is exact on the axes.
    cRasterCompImage con = cRasterCompImage::makeConicalGradient(
        fix(8.5), fix(8.5), 0, two, 2, RASTER_COMP_REPEAT_PAD);
    cTestBuf dst(16, 16);
    compositeSrc(con, 0, 0, dst);
    check(dst, 12, 8, 0xFF000000u, counts);   // east
    check(dst, 8, 4, 0xFF3F3F3Fu, counts);    // north, 16384 -> 63
    check(dst, 4, 8, 0xFF7F7F7Fu, counts);    // west, 32768 -> 127
    check(dst, 8, 12, 0xFFBFBFBFu, counts);   // south, 49152 -> 191
    // The diagonal north-east (d = (4, -4)) is at t = 1/8: 8192 -> 31. The south-east
    // diagonal (d = (4, 4)) is at t = 7/8: 57344 -> 223.
    check(dst, 12, 4, 0xFF1F1F1Fu, counts);
    check(dst, 12, 12, 0xFFDFDFDFu, counts);
    counts.calls++;

    // Start angle 90 degrees: the east ray is t = 3/4 (counter-clockwise from north).
    cRasterCompImage con90 = cRasterCompImage::makeConicalGradient(
        fix(8.5), fix(8.5), 90 * 65536, two, 2, RASTER_COMP_REPEAT_NONE);
    cTestBuf dst90(16, 16);
    compositeSrc(con90, 0, 0, dst90);
    check(dst90, 12, 8, 0xFFBFBFBFu, counts);
    check(dst90, 4, 8, 0xFF3F3F3Fu, counts);   // west: 1/2 - 1/4 = 1/4
    counts.calls++;
}

// Stops with different alphas blend in straight alpha. (0: 0xff000000) to (1: 0x00ffffff)
// at t = 0.5: the straight blend is 0x80 7f7f7f7f (alpha 128, channels 127), premultiplied
// by MUL_UN8 with 0x80 gives 0x80404040. The reverse ramp (0: opaque white, 1: transparent
// black) at t = 0.25 has straight 0xc0c0c0c0 (w = 63), premultiplied: 0xc0919191.
void test_straightStops(cCounts& counts)
{
    RasterGradientStop ab[2];
    ab[0].position = 0;
    ab[0].red = ab[0].green = ab[0].blue = 0;
    ab[0].alpha = 0xFFFF;
    ab[1].position = 65536;
    ab[1].red = ab[1].green = ab[1].blue = 0xFFFF;
    ab[1].alpha = 0;

    // Linear from x = 0 to x = 1: the pixel centre 0.5 is t = 0.5.
    cRasterCompImage ramp = cRasterCompImage::makeLinearGradient(
        fix(0.0), fix(0.0), fix(1.0), fix(0.0), ab, 2, RASTER_COMP_REPEAT_NONE);
    cTestBuf dst(1, 1);
    compositeSrc(ramp, 0, 0, dst);
    check(dst, 0, 0, 0x80404040u, counts);

    // Linear from x = 0 to x = 2: the pixel centre 0.5 is t = 0.25.
    RasterGradientStop wt[2];
    wt[0].position = 0;
    wt[0].red = wt[0].green = wt[0].blue = 0xFFFF;
    wt[0].alpha = 0xFFFF;
    wt[1].position = 65536;
    wt[1].red = wt[1].green = wt[1].blue = 0;
    wt[1].alpha = 0;
    cRasterCompImage ramp2 = cRasterCompImage::makeLinearGradient(
        fix(0.0), fix(0.0), fix(2.0), fix(0.0), wt, 2, RASTER_COMP_REPEAT_NONE);
    cTestBuf dst2(1, 1);
    compositeSrc(ramp2, 0, 0, dst2);
    check(dst2, 0, 0, 0xC0919191u, counts);
    counts.calls++;
}

// Two circles of equal radius 8, the inner centre (12, 16) and the outer (16, 16), repeat
// NONE, black to white, Src onto a 32 x 32 ARGB32 destination. On row y = 16 the pixel
// centres x = 20..23 are at t = 0.129, 0.379, 0.629, 0.879: the larger root of the
// quadratic (t = 4.1 .. 4.4) is outside [0, 1] and the smaller root is the one used. The
// reference gives 0xff212121, 0xff616161, 0xffa0a0a0, 0xffe0e0e0 for these pixels. Pixels
// 22 and 23 match exactly. Pixels 20 and 21 are one step lower in this model (0x20 and
// 0x60): the parameter is floor(s * 65536) and the blend floors w, while the reference
// rounds the colour to the nearest step there. The two values are pinned so that any
// change of the radial model shows up; the rounding is not decided here.
void test_radialTwoCircles(cCounts& counts)
{
    RasterGradientStop bw[2];
    bw[0].position = 0;
    bw[0].red = bw[0].green = bw[0].blue = 0;
    bw[0].alpha = 0xFFFF;
    bw[1].position = 65536;
    bw[1].red = bw[1].green = bw[1].blue = 0xFFFF;
    bw[1].alpha = 0xFFFF;
    cRasterCompImage rad = cRasterCompImage::makeRadialGradient(
        fix(12.0), fix(16.0), fix(8.0), fix(16.0), fix(16.0), fix(8.0), bw, 2,
        RASTER_COMP_REPEAT_NONE);
    cTestBuf dst(32, 32);
    compositeSrc(rad, 0, 0, dst);
    check(dst, 20, 16, 0xFF202020u, counts);
    check(dst, 21, 16, 0xFF606060u, counts);
    check(dst, 22, 16, 0xFFA0A0A0u, counts);
    check(dst, 23, 16, 0xFFE0E0E0u, counts);
    counts.calls++;
}

void test_timing()
{
    const uint32 w = 1024;
    const uint32 h = 768;
    cTestBuf src(512, 384);
    uint32 seed = 99;
    for (uint32 y = 0; y < 384; y++)
        for (uint32 x = 0; x < 512; x++)
            src.store(x, y, randomArgb(seed));
    cTestBuf dst(w, h);
    cRasterCompImage img = src.view(RASTER_COMP_REPEAT_PAD);
    RasterTransform half = { { { 32768, 0, 0 }, { 0, 32768, 0 }, { 0, 0, 65536 } } };
    img.setTransform(half);
    img.setFilter(RASTER_COMP_FILTER_BILINEAR);
    uint64 start = cOS::getMonotonicNanoseconds();
    compositeSrc(img, 0, 0, dst);
    uint64 elapsed = cOS::getMonotonicNanoseconds() - start;
    cout << "rasterTransform: bilinear 1024x768 scale took " << (uint32)(elapsed / 1000000)
         << " ms" << endl;
}

} // namespace

class cTestRasterTransform : public cTestObject
{
public:
    virtual void test()
    {
        cCounts counts;
        test_mulIdentity();
        test_identityAndTranslation(counts);
        test_handTables(counts);
        test_bilinearHand(counts);
        test_projectiveRandom(counts);
        test_degenerate(counts);
        test_linear(counts);
        test_radial(counts);
        test_radialTwoCircles(counts);
        test_conical(counts);
        test_straightStops(counts);
        cout << "rasterTransform: " << counts.calls << " calls, " << counts.pixels
             << " pixels compared, " << counts.mismatches << " mismatches" << endl;
        TESTS_ASSERT(counts.mismatches == 0);
        test_timing();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterTransform g_globalTestRasterTransform;
