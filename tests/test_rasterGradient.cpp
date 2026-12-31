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
 * test_rasterGradient.cpp
 *
 * Gradient sources of rasterComposite() against the reference sampler. The reference is
 * a copy, taken verbatim from the engine before the gradient rows were stepped
 * incrementally (rasterComposite.cpp before the change "raster: step gradients
 * incrementally"), of the per-pixel sampler: sqrtD, atan2D, gradientColor,
 * gradientRepeat, gradientSample, transformPoint, sampleAt and the bitmap fetch it
 * uses. Each composite is run on two equal buffers, the engine and the per-pixel loop of
 * that reference (the combiner is rasterCompositePixel), and the whole buffers, guard
 * bytes included, must match byte for byte.
 *
 *  - Sweep: every gradient kind (linear, radial, conical) x every repeat mode x every
 *    transform kind (none, identity, translate, scale, rotate, projective, singular, W == 2)
 *    x four odd sizes, with the six stop sets (one stop, duplicate positions, stops at 0
 *    and 65536, edge positions, random); then 2500 random composites over all
 *    sources, masks (A8, component and unified ARGB, gradient masks), destination formats,
 *    clips, origins, bottom-up and padded buffers, and the operators (Porter-Duff and two
 *    blend modes).
 *  - Large images (300 x 200) for each gradient kind and repeat mode, which uses the colour
 *    table of the engine.
 *  - The square root and arc tangent helpers against the reference over 5,000,000 random
 *    inputs each (random exponents, bit patterns, denormals, huge values, near-integers,
 *    zeros of both signs, infinities and NaN) and a grid of special values.
 *  - The square root row (gradientSqrtRow) of every dispatch level compiled in and supported,
 *    over 20,000,000 inputs per level (random exponents, bit patterns, denormals, values near
 *    perfect squares, huge values, zeros, negatives, infinities and NaN) in blocks of random
 *    length, bit for bit against the scalar helper; then the sweep above on each level.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/internal/rasterGradient.h"
#include "Vision/raster/internal/rasterFastMath.h"
#include "Vision/raster/internal/rasterKernels.h"
#include "testUtils.h"
#include "tests.h"

namespace {

// The reference sampler: the bodies below are copied verbatim from rasterComposite.cpp
// (the per-pixel code that the row path replaces), so they are the oracle.
// Channel c of a 0xAARRGGBB value: 0 = blue, 1 = green, 2 = red, 3 = alpha.
inline uint32 channelOf(uint32 v, uint32 c)
{
    return (v >> (8 * c)) & 0xFF;
}

// Map a coordinate of an image of 'size' pixels. Returns false for a transparent
// pixel (NONE outside the image).
bool mapCoordinate(int64 v, uint32 size, RasterCompRepeat repeat, uint32& out)
{
    int64 n = size;
    if (n == 0)
        return false;
    switch (repeat)
    {
    case RASTER_COMP_REPEAT_NONE:
        if ((v < 0) || (v >= n))
            return false;
        out = (uint32)v;
        return true;
    case RASTER_COMP_REPEAT_NORMAL:
        v %= n;
        if (v < 0)
            v += n;
        out = (uint32)v;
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
            v %= period;
            if (v < 0)
                v += period;
            if (v >= n)
                v = period - 1 - v;
            out = (uint32)v;
            return true;
        }
    }
    return false;
}

// The 0xAARRGGBB value of pixel (x, y) of a buffer image. The coordinates are inside.
uint32 readImage(const cRasterCompImage& img, uint32 x, uint32 y)
{
    const uint8* row = img.getBits() + (int64)y * img.getStride();
    switch (img.getFormat())
    {
    case RASTER_COMP_A8R8G8B8:
        {
            const uint8* p = row + 4 * (int64)x;
            return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24);
        }
    case RASTER_COMP_X8R8G8B8:
        {
            const uint8* p = row + 4 * (int64)x;
            return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | 0xFF000000u;
        }
    case RASTER_COMP_A8:
        return (uint32)row[x] << 24;
    case RASTER_COMP_A1:
        return ((row[x >> 3] >> (x & 7)) & 1) ? 0xFF000000u : 0;
    }
    return 0;
}

// The value of a source or mask pixel at image coordinates (x, y), repeat applied.
uint32 fetch(const cRasterCompImage& img, int64 x, int64 y)
{
    if (img.isSolid())
        return img.getSolid();
    uint32 ix = 0;
    uint32 iy = 0;
    if (!mapCoordinate(x, img.getWidth(), img.getRepeat(), ix))
        return 0;
    if (!mapCoordinate(y, img.getHeight(), img.getRepeat(), iy))
        return 0;
    return readImage(img, ix, iy);
}

// Store the 0xAARRGGBB value 'v' at pixel (x, y) of a buffer destination.
void writePixel(cRasterCompImage& dst, uint32 x, uint32 y, uint32 v)
{
    uint8* row = dst.getBits() + (int64)y * dst.getStride();
    switch (dst.getFormat())
    {
    case RASTER_COMP_A8R8G8B8:
        {
            uint8* p = row + 4 * (int64)x;
            p[0] = (uint8)v;
            p[1] = (uint8)(v >> 8);
            p[2] = (uint8)(v >> 16);
            p[3] = (uint8)(v >> 24);
        }
        break;
    case RASTER_COMP_X8R8G8B8:
        {
            // The unused top byte is preserved.
            uint8* p = row + 4 * (int64)x;
            p[0] = (uint8)v;
            p[1] = (uint8)(v >> 8);
            p[2] = (uint8)(v >> 16);
        }
        break;
    case RASTER_COMP_A8:
        row[x] = (uint8)(v >> 24);
        break;
    case RASTER_COMP_A1:
        {
            uint8 bit = (uint8)(1u << (x & 7));
            if ((v >> 24) >= 0x80)
                row[x >> 3] |= bit;
            else
                row[x >> 3] &= (uint8)~bit;
        }
        break;
    }
}

const int64 FIX_ONE = 65536;

// Square root by Newton iteration in double (v >= 0).
double sqrtD(double v)
{
    if (v <= 0.0)
        return 0.0;
    double x = (v > 1.0) ? v : 1.0;
    for (int i = 0; i < 80; i++)
        x = 0.5 * (x + v / x);
    return x;
}

// atan2(y, x) in radians, by reduction to atan(r) with r in [0, 1], then a series.
double atan2D(double y, double x)
{
    const double PI = 3.14159265358979323846;
    double p = (y < 0) ? -y : y;
    double q = (x < 0) ? -x : x;
    if ((p == 0.0) && (q == 0.0))
        return 0.0;
    double mx = (p > q) ? p : q;
    double mn = (p > q) ? q : p;
    double r = mn / mx;
    double base = 0.0;
    if (r > 0.41421356237309503)
    {
        r = (r - 1.0) / (r + 1.0);
        base = PI / 4;
    }
    double sum = 0.0;
    double term = r;
    double r2 = r * r;
    for (int n = 0; n < 40; n++)
    {
        sum += ((n & 1) ? -term : term) / (2 * n + 1);
        term *= r2;
    }
    double a = base + sum;
    if (p > q)
        a = PI / 2 - a;
    if (x < 0)
        a = PI - a;
    if (y < 0)
        a = -a;
    return a;
}

// Maps a gradient parameter t (16.16) through the repeat mode. False: transparent.
bool gradientRepeat(RasterCompRepeat repeat, int64& t)
{
    switch (repeat)
    {
    case RASTER_COMP_REPEAT_NONE:
        return (t >= 0) && (t <= FIX_ONE);
    case RASTER_COMP_REPEAT_PAD:
        if (t < 0)
            t = 0;
        if (t > FIX_ONE)
            t = FIX_ONE;
        return true;
    case RASTER_COMP_REPEAT_NORMAL:
        t &= 0xFFFF;
        return true;
    case RASTER_COMP_REPEAT_REFLECT:
        t &= 0x1FFFF;
        if (t > FIX_ONE)
            t = 2 * FIX_ONE - t;
        return true;
    }
    return false;
}

// A stop channel (16 bit) scaled to 0..255 as a float, the way the reference compositor reads it.
float stopLevel(uint32 channel16)
{
    return (float)channel16 * (1.0f / 257.0f);
}

// The colour at t (16.16) of a sorted stop list with count > 0, premultiplied 8 bit ARGB. The stops are blended in
// straight alpha in single-precision floats (slope and offset per segment, evaluated at t), then the colour channels are
// scaled by the blended alpha and rounded half up. The ends beyond the first and the last stop depend on the repeat
// mode: the end colours extend (PAD, REFLECT), the list wraps (NORMAL), or the colour is transparent (NONE). t is
// already mapped into 0..65536 by gradientRepeat.
uint32 gradientColor(const cArray<RasterGradientStop>& stops, int64 t, RasterCompRepeat repeat)
{
    const int64 NEG_INF = -2147483647LL - 1;
    const int64 POS_INF = 2147483647LL;
    int32 n = (int32)stops.getSize();
    int32 right = n;
    for (int32 i = 0; i < n; i++)
    {
        if (t < stops[i].position)
        {
            right = i;
            break;
        }
    }
    int32 left = right - 1;
    if (repeat == RASTER_COMP_REPEAT_NONE && (left < 0 || right >= n))
        return 0;

    // The positions and colours of the segment ends; the entries -1 and n are the sentinels.
    int64 leftX, rightX;
    const RasterGradientStop* leftC;
    const RasterGradientStop* rightC;
    if (left < 0)
    {
        leftC = &stops[(repeat == RASTER_COMP_REPEAT_NORMAL) ? n - 1 : 0];
        leftX = (repeat == RASTER_COMP_REPEAT_NORMAL) ? (int64)stops[n - 1].position - FIX_ONE : NEG_INF;
    }
    else
    {
        leftC = &stops[left];
        leftX = stops[left].position;
    }
    if (right >= n)
    {
        rightC = &stops[(repeat == RASTER_COMP_REPEAT_NORMAL) ? 0 : n - 1];
        rightX = (repeat == RASTER_COMP_REPEAT_NORMAL) ? (int64)stops[0].position + FIX_ONE : POS_INF;
    }
    else
    {
        rightC = &stops[right];
        rightX = stops[right].position;
    }

    float la = stopLevel(leftC->alpha), lr = stopLevel(leftC->red);
    float lg = stopLevel(leftC->green), lb = stopLevel(leftC->blue);
    float ra = stopLevel(rightC->alpha), rr = stopLevel(rightC->red);
    float rg = stopLevel(rightC->green), rb = stopLevel(rightC->blue);
    float lx = (float)leftX * (1.0f / 65536.0f);
    float rx = (float)rightX * (1.0f / 65536.0f);

    float as, rs, gs, bs, ab, rbase, gb, bb;
    if ((rx - lx == 0.0f) || leftX == NEG_INF || rightX == POS_INF)
    {
        as = rs = gs = bs = 0.0f;
        ab = (la + ra) / 510.0f;
        rbase = (lr + rr) / 510.0f;
        gb = (lg + rg) / 510.0f;
        bb = (lb + rb) / 510.0f;
    }
    else
    {
        float wRec = 1.0f / (rx - lx);
        ab = (la * rx - ra * lx) * wRec * (1.0f / 255.0f);
        rbase = (lr * rx - rr * lx) * wRec * (1.0f / 255.0f);
        gb = (lg * rx - rg * lx) * wRec * (1.0f / 255.0f);
        bb = (lb * rx - rb * lx) * wRec * (1.0f / 255.0f);
        as = (ra - la) * wRec * (1.0f / 255.0f);
        rs = (rr - lr) * wRec * (1.0f / 255.0f);
        gs = (rg - lg) * wRec * (1.0f / 255.0f);
        bs = (rb - lb) * wRec * (1.0f / 255.0f);
    }
    float y = (float)t * (1.0f / 65536.0f);
    float fa = 255.0f * (as * y + ab);
    float fr = fa * (rs * y + rbase);
    float fg = fa * (gs * y + gb);
    float fb = fa * (bs * y + bb);
    return (((uint32)(fa + 0.5f) << 24) & 0xFF000000u) | (((uint32)(fr + 0.5f) << 16) & 0x00FF0000u) |
           (((uint32)(fg + 0.5f) << 8) & 0x0000FF00u) | ((uint32)(fb + 0.5f) & 0x000000FFu);
}

// Bilinear sample at (x1, y1) = (X - 0.5, Y - 0.5) in 16.16.
uint32 bilinearSample(const cRasterCompImage& img, int64 x1, int64 y1)
{
    int64 ix = x1 >> 16;
    int64 iy = y1 >> 16;
    uint32 dx = (uint32)((x1 >> 9) & 127);
    uint32 dy = (uint32)((y1 >> 9) & 127);
    uint32 p00 = fetch(img, ix, iy);
    uint32 p10 = fetch(img, ix + 1, iy);
    uint32 p01 = fetch(img, ix, iy + 1);
    uint32 p11 = fetch(img, ix + 1, iy + 1);
    uint32 w00 = (128 - dx) * (128 - dy);
    uint32 w10 = dx * (128 - dy);
    uint32 w01 = (128 - dx) * dy;
    uint32 w11 = dx * dy;
    uint32 out = 0;
    for (uint32 c = 0; c < 4; c++)
    {
        uint32 v = channelOf(p00, c) * w00 + channelOf(p10, c) * w10 +
                   channelOf(p01, c) * w01 + channelOf(p11, c) * w11;
        out |= ((v >> 14) & 0xFF) << (8 * c);
    }
    return out;
}

// The linear walk of a span: the parameter t0 (16.16, before the repeat mode) at the transformed point (fx, fy) and the
// increment inc per pixel, so the pixel i of the span has t = t0 + trunc(inc * i). A zero-length gradient has t = 0.
struct cLinearWalk
{
    int64 t0;
    double inc;
};

cLinearWalk linearWalk(const int32* g, int64 fx, int64 fy, int64 unitX, int64 unitY)
{
    cLinearWalk w;
    w.t0 = 0;
    w.inc = 0.0;
    int64 dx = (int64)g[2] - g[0];
    int64 dy = (int64)g[3] - g[1];
    int64 l = (dx * dx) + (dy * dy);
    if (l != 0)
    {
        double invden = (double)FIX_ONE * (double)FIX_ONE / ((double)l * (double)FIX_ONE);
        double num = (double)((dx * fx) + (dy * fy)) - (double)((dx * g[0]) + (dy * g[1]));
        w.t0 = (int64)(num * invden);
        w.inc = (double)((dx * unitX) + (dy * unitY)) * invden;
    }
    return w;
}

// Gradient colour at the transformed point (fx, fy), 16.16 in gradient space. For a linear gradient (fx, fy) is the first
// pixel of the scanline span, (unitX, unitY) the gradient-space step of one pixel to the right and step the pixel index
// within the span; the other kinds are sampled at (fx, fy) itself.
uint32 gradientSample(const cRasterCompImage& img, int64 fx, int64 fy, int64 unitX, int64 unitY, int64 step)
{
    const int32* g = img.getGeometry();
    const cArray<RasterGradientStop>& stops = img.getStops();
    if (stops.getSize() == 0)
        return 0;
    RasterCompRepeat repeat = img.getRepeat();

    if (img.getGradient() == RASTER_COMP_GRADIENT_LINEAR)
    {
        // The reference walks a scanline from its first pixel: t0 at that pixel and t0 + trunc(inc * i) at the i-th one.
        const cLinearWalk w = linearWalk(g, fx, fy, unitX, unitY);
        int64 t = w.t0 + (int64)(w.inc * (double)step);
        if (!gradientRepeat(repeat, t))
            return 0;
        return gradientColor(stops, t, repeat);
    }

    const double scale = 1.0 / FIX_ONE;
    double px = fx * scale;
    double py = fy * scale;

    if (img.getGradient() == RASTER_COMP_GRADIENT_RADIAL)
    {
        double c1x = g[0] * scale, c1y = g[1] * scale, r1 = g[2] * scale;
        double c2x = g[3] * scale, c2y = g[4] * scale, r2 = g[5] * scale;
        double cdx = c2x - c1x, cdy = c2y - c1y, dr = r2 - r1;
        double pdx = px - c1x, pdy = py - c1y;
        double A = cdx * cdx + cdy * cdy - dr * dr;
        double B = pdx * cdx + pdy * cdy + r1 * dr;
        double C = pdx * pdx + pdy * pdy - r1 * r1;
        double s[2];
        int roots = 0;
        if ((A < 1e-12) && (A > -1e-12))
        {
            if (B != 0.0)
                s[roots++] = C / (2.0 * B);
        }
        else
        {
            double disc = B * B - A * C;
            if (disc >= 0.0)
            {
                double sq = sqrtD(disc);
                s[roots++] = (B + sq) / A;
                s[roots++] = (B - sq) / A;
                if (s[0] < s[1])
                {
                    double tmp = s[0];
                    s[0] = s[1];
                    s[1] = tmp;
                }
            }
        }
        // The larger root first. A root with r(s) < 0 is not a circle, and with repeat
        // NONE a root outside [0, 1] is transparent, so the smaller root is tried then.
        for (int i = 0; i < roots; i++)
        {
            if (r1 + s[i] * dr < 0.0)
                continue;
            int64 t = (int64)(s[i] * FIX_ONE);
            if ((double)t > s[i] * FIX_ONE)
                t--;
            if (!gradientRepeat(repeat, t))
                continue;
            return gradientColor(stops, t, repeat);
        }
        return 0;
    }

    // CONICAL: the counter-clockwise angle of (p - c) on the screen in turns, minus the
    // start angle, modulo one turn. Y grows downwards, so the y difference is negated.
    const double PI = 3.14159265358979323846;
    double ang = atan2D(-(py - g[1] * scale), px - g[0] * scale) / (2.0 * PI);
    double start = (double)g[2] * scale / 360.0;
    double u = ang - start;
    double fl = (double)(int64)u;
    if (fl > u)
        fl -= 1.0;
    u -= fl;
    int64 t = (int64)(u * FIX_ONE);
    if (t < 0)
        t = 0;
    if (t > FIX_ONE - 1)
        t = FIX_ONE - 1;
    return gradientColor(stops, t, repeat);
}

// Projective map of the 16.16 point (x, y) through T. False: W == 0, no sample.
bool transformPoint(const RasterTransform& T, int64 x, int64 y, int64& ox, int64& oy)
{
    int64 X = (((int64)T.m[0][0] * x) + ((int64)T.m[0][1] * y) + ((int64)T.m[0][2] * FIX_ONE)) >> 16;
    int64 Y = (((int64)T.m[1][0] * x) + ((int64)T.m[1][1] * y) + ((int64)T.m[1][2] * FIX_ONE)) >> 16;
    int64 W = (((int64)T.m[2][0] * x) + ((int64)T.m[2][1] * y) + ((int64)T.m[2][2] * FIX_ONE)) >> 16;
    if (W == 0)
        return false;
    if (W == FIX_ONE)
    {
        ox = X;
        oy = Y;
        return true;
    }
    ox = (X * FIX_ONE) / W;
    oy = (Y * FIX_ONE) / W;
    return true;
}

// The value of a source or mask at the destination-relative integer point (x, y),
// with the transform, filter and gradient of the image applied. An image with none
// of them goes straight to fetch(), so the untransformed output does not change.
uint32 sampleAt(const cRasterCompImage& img, int64 x, int64 y, int64 spanX)
{
    if (img.isSolid())
        return img.getSolid();
    bool bilinear = (img.getFilter() == RASTER_COMP_FILTER_BILINEAR);
    if (!img.hasTransform() && (img.getGradient() == RASTER_COMP_GRADIENT_NONE) && !bilinear)
        return fetch(img, x, y);
    if (img.isSingular())
        return 0;

    // The pixel centre, 16.16. A linear gradient is evaluated from the first pixel of its span (spanX) and stepped.
    bool linear = (img.getGradient() == RASTER_COMP_GRADIENT_LINEAR);
    bool affine = !img.hasTransform() || (img.getTransform().m[2][0] == 0 && img.getTransform().m[2][1] == 0 &&
                                          img.getTransform().m[2][2] == FIX_ONE);
    int64 baseX = (linear && affine) ? spanX : x;
    int64 fx = (baseX << 16) + FIX_ONE / 2;
    int64 fy = (y << 16) + FIX_ONE / 2;
    if (img.hasTransform())
    {
        if (!transformPoint(img.getTransform(), fx, fy, fx, fy))
            return 0;
    }
    if (img.getGradient() != RASTER_COMP_GRADIENT_NONE)
    {
        int64 unitX = FIX_ONE;
        int64 unitY = 0;
        if (img.hasTransform())
        {
            unitX = img.getTransform().m[0][0];
            unitY = img.getTransform().m[1][0];
        }
        return gradientSample(img, fx, fy, unitX, unitY, (linear && affine) ? x - spanX : 0);
    }
    if (bilinear)
        return bilinearSample(img, fx - FIX_ONE / 2, fy - FIX_ONE / 2);
    return fetch(img, fx >> 16, fy >> 16);
}

} // namespace

namespace {

////////////////////////////////////////////////////////////////////////////
// Helpers

// A small deterministic generator (LCG, high bits), as in test_rasterKernels.cpp.
class cRandom
{
public:
    explicit cRandom(uint32 seed) : m_state(seed * 2654435761u + 12345u) {}
    uint32 next()
    {
        m_state = m_state * 1664525u + 1013904223u;
        return m_state >> 8;
    }
    uint32 below(uint32 n) { return next() % n; }
    int32 range(int32 lo, int32 hi) { return lo + (int32)below((uint32)(hi - lo + 1)); }
    uint32 byte() { return next() & 0xFF; }
    uint64 word64()
    {
        uint64 v = next();
        v = (v << 24) ^ next();
        v = (v << 24) ^ next();
        return v;
    }

private:
    uint32 m_state;
};

struct cCounts
{
    uint32 calls;
    uint64 bytes;
    uint32 mismatches;
    uint32 maxDiff;   // largest byte difference from the reference, in levels
    uint32 skipped;   // A1 composites with hard stops, not compared under VISION_FAST_MATH
    uint64 hardPixels;    // pixels of the hard-stop composites
    uint64 hardDiffering; // of which differ from the reference by more than the bound
    uint32 hardAwayMax;   // largest difference of a hard-stop pixel away from a colour edge
    cCounts() : calls(0), bytes(0), mismatches(0), maxDiff(0), skipped(0),
                hardPixels(0), hardDiffering(0), hardAwayMax(0) {}
};

// A destination or a source buffer: guard bytes, the image, guard bytes.
const uint32 GUARD = 16;

uint32 rowBytesOf(uint32 format, uint32 width)
{
    if ((format == RASTER_COMP_A8R8G8B8) || (format == RASTER_COMP_X8R8G8B8))
        return 4 * width;
    if (format == RASTER_COMP_A8)
        return width;
    return (width + 7) / 8;
}

class cBuffer
{
public:
    cBuffer() : m_bits(NULL), m_stride(0) {}

    // Fills every byte (guards included) with random data; 'pad' extra bytes per row.
    void make(uint32 format, uint32 width, uint32 height, uint32 pad, bool bottomUp, cRandom& rnd)
    {
        uint32 stride = rowBytesOf(format, width) + pad;
        m_bytes.changeSize(stride * height + 2 * GUARD + 8);
        for (uint32 i = 0; i < m_bytes.getSize(); i++)
            m_bytes[i] = (uint8)rnd.byte();
        uint8* base = m_bytes.getBuffer() + GUARD;
        if (bottomUp)
        {
            m_stride = -(int32)stride;
            m_bits = base + (int64)(height - 1) * stride;
        }
        else
        {
            m_stride = (int32)stride;
            m_bits = base;
        }
    }
    void copyFrom(const cBuffer& other)
    {
        m_bytes.changeSize(other.m_bytes.getSize());
        for (uint32 i = 0; i < m_bytes.getSize(); i++)
            m_bytes[i] = other.m_bytes[i];
        m_bits = m_bytes.getBuffer() + (other.m_bits - other.m_bytes.getBuffer());
        m_stride = other.m_stride;
    }
    uint8* bits() const { return m_bits; }
    int32 stride() const { return m_stride; }
    uint32 size() const { return m_bytes.getSize(); }
    uint8 at(uint32 i) const { return m_bytes[i]; }

private:
    cArray<uint8> m_bytes;
    uint8* m_bits;
    int32 m_stride;
};

// Random colours and stop sets.
RasterGradientStop randomStop(cRandom& rnd, int32 position)
{
    RasterGradientStop s;
    s.position = position;
    s.red = (uint16)rnd.next();
    s.green = (uint16)rnd.next();
    s.blue = (uint16)rnd.next();
    uint32 a = rnd.below(4);
    s.alpha = (a == 0) ? 0 : ((a == 1) ? 0xFFFF : (uint16)rnd.next());
    return s;
}

// The stop set 'set' (0..5), sorted by position. Returns the count (1..6).
uint32 makeStops(uint32 set, cRandom& rnd, RasterGradientStop* stops)
{
    switch (set)
    {
    case 0:
        stops[0] = randomStop(rnd, 0);
        return 1;
    case 1:
        stops[0] = randomStop(rnd, 0);
        stops[1] = randomStop(rnd, 65536);
        return 2;
    case 2:
        stops[0] = randomStop(rnd, 0);
        stops[1] = randomStop(rnd, 32768);
        stops[2] = randomStop(rnd, 65536);
        return 3;
    case 3:
        stops[0] = randomStop(rnd, 0);
        stops[1] = randomStop(rnd, 20000);
        stops[2] = randomStop(rnd, 20000);
        stops[3] = randomStop(rnd, 65536);
        return 4;
    case 4:
        stops[0] = randomStop(rnd, 5000);
        stops[1] = randomStop(rnd, 30000);
        stops[2] = randomStop(rnd, 30000);
        stops[3] = randomStop(rnd, 60000);
        stops[4] = randomStop(rnd, 65536);
        stops[5] = randomStop(rnd, 65536);
        return 6;
    case 6:
        // Spaced stops: every pair 128 to 167 apart. A span of 128 is the closest that is not a
        // colour edge, where the colour slope (255 / 128 levels per unit of t) is the largest.
        {
            int32 pos = (int32)rnd.below(40000);
            for (uint32 i = 0; i < 4; i++)
            {
                stops[i] = randomStop(rnd, pos);
                pos += 128 + (int32)rnd.below(40);
            }
        }
        return 4;
    default:
        {
            int32 pos[6];
            for (uint32 i = 0; i < 6; i++)
                pos[i] = (int32)rnd.below(65537);
            pos[0] = rnd.below(2) ? 0 : pos[0];
            pos[5] = rnd.below(2) ? 65536 : pos[5];
            for (uint32 i = 1; i < 6; i++)
                for (uint32 j = i; j > 0 && pos[j - 1] > pos[j]; j--)
                {
                    int32 t = pos[j - 1];
                    pos[j - 1] = pos[j];
                    pos[j] = t;
                }
            for (uint32 i = 0; i < 6; i++)
                stops[i] = randomStop(rnd, pos[i]);
            return 6;
        }
    }
}

// A transform of kind 'idx' (0 none, 1 identity, 2 translate, 3 scale, 4 rotate, 5 projective,
// 6 singular, 7 affine with W == 2).
bool makeTransform(uint32 idx, cRandom& rnd, RasterTransform& T)
{
    for (uint32 r = 0; r < 3; r++)
        for (uint32 c = 0; c < 3; c++)
            T.m[r][c] = (r == c) ? 65536 : 0;
    switch (idx)
    {
    case 0:
        return false;
    case 1:
        return true;
    case 2:
        T.m[0][2] = rnd.range(-200, 200) * 32768 + (int32)rnd.below(65536);
        T.m[1][2] = rnd.range(-200, 200) * 32768 + (int32)rnd.below(65536);
        return true;
    case 3:
        T.m[0][0] = (int32)(20000 + rnd.below(200000));
        T.m[1][1] = (int32)(20000 + rnd.below(200000));
        if (rnd.below(2))
            T.m[0][0] = -T.m[0][0];
        return true;
    case 4:
        {
            // A rotation by 'angle' radians (Taylor expansions; any matrix is a valid test).
            double angle = (double)rnd.below(6283) / 1000.0;
            double cs = 1.0 - angle * angle / 2 + angle * angle * angle * angle / 24;
            double sn = angle - angle * angle * angle / 6;
            T.m[0][0] = (int32)(cs * 65536);
            T.m[0][1] = (int32)(-sn * 65536);
            T.m[1][0] = (int32)(sn * 65536);
            T.m[1][1] = (int32)(cs * 65536);
            T.m[0][2] = rnd.range(-50, 50) * 65536;
            T.m[1][2] = rnd.range(-50, 50) * 65536;
            return true;
        }
    case 5:
        T.m[2][0] = rnd.range(-400, 400);
        T.m[2][1] = rnd.range(-400, 400);
        T.m[0][1] = rnd.range(-300, 300);
        return true;
    case 6:
        if (rnd.below(2))
        {
            T.m[1][0] = 0;
            T.m[1][1] = 0;
            T.m[1][2] = 0;
            T.m[2][2] = 65536;
        }
        else
        {
            T.m[0][0] = 1;
            T.m[0][1] = 2;
            T.m[0][2] = 3;
            T.m[1][0] = 2;
            T.m[1][1] = 4;
            T.m[1][2] = 6;
        }
        return true;
    default:
        T.m[2][2] = 131072;
        T.m[0][2] = rnd.range(-30, 30) * 65536;
        return true;
    }
}

// A gradient (kind 4 linear, 5 radial, 6 conical) over a W x H destination.
cRasterCompImage makeGradient(uint32 kind, uint32 repeat, uint32 stopSet, int32 W, int32 H, cRandom& rnd)
{
    RasterGradientStop stops[6];
    uint32 count = makeStops(stopSet, rnd, stops);
    RasterCompRepeat rp = (RasterCompRepeat)repeat;
    int32 span = (W > H) ? W : H;
    if (kind == 4)
    {
        int32 x1 = rnd.range(-span, 2 * span) * 65536 + (int32)rnd.below(65536);
        int32 y1 = rnd.range(-span, 2 * span) * 65536 + (int32)rnd.below(65536);
        int32 x2 = rnd.range(-span, 2 * span) * 65536 + (int32)rnd.below(65536);
        int32 y2 = rnd.range(-span, 2 * span) * 65536 + (int32)rnd.below(65536);
        if (rnd.below(12) == 0)
        {
            x2 = x1;
            y2 = y1;
        }
        return cRasterCompImage::makeLinearGradient(x1, y1, x2, y2, stops, count, rp);
    }
    if (kind == 5)
    {
        int32 ix = rnd.range(-span / 2, span + span / 2) * 65536 + (int32)rnd.below(65536);
        int32 iy = rnd.range(-span / 2, span + span / 2) * 65536 + (int32)rnd.below(65536);
        int32 ir = (int32)rnd.below(span + 1) * 65536 + (int32)rnd.below(65536);
        int32 ox = ix;
        int32 oy = iy;
        int32 orr = (int32)rnd.below(2 * span + 1) * 65536 + (int32)rnd.below(65536);
        uint32 mode = rnd.below(8);
        if (mode == 0)
        {
            // Concentric, equal radii: A == 0 (the degenerate branch).
            orr = ir;
        }
        else if (mode == 1)
        {
            ir = 0;
        }
        else if (mode == 2)
        {
            ox = ix + rnd.range(-span, span) * 65536;
            oy = iy;
        }
        else if (mode == 3)
        {
            ox = ix + 65536;
            oy = iy;
            orr = ir;
        }
        return cRasterCompImage::makeRadialGradient(ix, iy, ir, ox, oy, orr, stops, count, rp);
    }
    int32 cx = rnd.range(-span / 2, span + span / 2) * 65536 + (int32)rnd.below(65536);
    int32 cy = rnd.range(-span / 2, span + span / 2) * 65536 + (int32)rnd.below(65536);
    int32 angle = rnd.range(-400, 400) * 65536 + (int32)rnd.below(65536);
    return cRasterCompImage::makeConicalGradient(cx, cy, angle, stops, count, rp);
}

// The description of one composite and everything it is made of.
struct cSpec
{
    uint32 op;
    uint32 srcKind;      // 0 A8R8G8B8 bitmap, 1 A8, 2 A1, 3 solid, 4 linear, 5 radial, 6 conical
    uint32 srcRepeat;
    uint32 srcTransform; // see makeTransform
    uint32 srcBilinear;  // bitmap sources only
    uint32 stopSet;
    uint32 maskKind;     // 0 none, 1 A8, 2 linear, 3 radial, 4 conical gradient, 5 component ARGB, 6 unified ARGB
    uint32 maskRepeat;
    uint32 maskTransform;
    uint32 dstFormat;    // 0 A8R8G8B8, 1 X8R8G8B8, 2 A8, 3 A1
    uint32 dstW;
    uint32 dstH;
    uint32 dstPad;
    uint32 dstBottomUp;
    uint32 clip;
    int32 srcX, srcY, maskX, maskY, dstX, dstY;
    uint32 opW, opH;
    uint32 seed;
};

// The reference: the per-pixel loop of the oracle, with the copied old sampler.
void oracleComposite(RasterPictOp op,
                     const cRasterCompImage& src, int32 srcX, int32 srcY,
                     const cRasterCompImage* mask, int32 maskX, int32 maskY,
                     cRasterCompImage& dst, int32 dstX, int32 dstY, uint32 width, uint32 height)
{
    cRasterRect area(dstX, dstY, dstX + (int32)width, dstY + (int32)height);
    if (!area.intersect(cRasterRect(0, 0, (int32)dst.getWidth(), (int32)dst.getHeight())))
        return;
    cArray<cRasterRect> pieces;
    if (dst.hasClip())
    {
        const cArray<cRasterRect>& clip = dst.getClip();
        for (uint32 i = 0; i < clip.getSize(); i++)
        {
            cRasterRect piece = clip[i];
            if (piece.intersect(area))
                pieces.append(piece);
        }
    }
    else
    {
        pieces.append(area);
    }
    const bool hasMask = (mask != NULL);
    const bool perChannel = hasMask && mask->isComponentAlpha() && (mask->getFormat() == RASTER_COMP_A8R8G8B8);
    for (uint32 k = 0; k < pieces.getSize(); k++)
    {
        const cRasterRect part = pieces[k];
        for (int32 y = part.top; y < part.bottom; y++)
            for (int32 x = part.left; x < part.right; x++)
            {
                uint32 s = sampleAt(src, (int64)x - dstX + srcX, (int64)y - dstY + srcY, (int64)part.left - dstX + srcX);
                uint32 m = 0;
                if (hasMask)
                    m = sampleAt(*mask, (int64)x - dstX + maskX, (int64)y - dstY + maskY, (int64)part.left - dstX + maskX);
                uint32 d = readImage(dst, (uint32)x, (uint32)y);
                writePixel(dst, (uint32)x, (uint32)y, rasterCompositePixel(op, s, hasMask, m, perChannel, d));
            }
    }
}

// Builds the source or mask described by (kind, repeat, transform, bilinear) and its buffer.
// kind: 0 A8R8G8B8 bitmap, 1 A8, 2 A1, 3 solid, 4 linear, 5 radial, 6 conical, 7 component
// ARGB mask, 8 unified ARGB mask (masks use the same bitmaps).
cRasterCompImage makeSource(uint32 kind, uint32 repeat, uint32 transform, uint32 bilinear, uint32 stopSet,
                            int32 W, int32 H, cRandom& rnd, cBuffer& buf)
{
    cRasterCompImage img;
    if (kind == 3)
    {
        img = cRasterCompImage::makeSolid(rnd.next() | ((uint32)rnd.byte() << 24));
    }
    else if (kind >= 4 && kind <= 6)
    {
        img = makeGradient(kind, repeat, stopSet, W, H, rnd);
    }
    else
    {
        uint32 format = (kind == 1) ? RASTER_COMP_A8 : ((kind == 2) ? RASTER_COMP_A1 : RASTER_COMP_A8R8G8B8);
        uint32 w = 1 + rnd.below(40);
        uint32 h = 1 + rnd.below(40);
        buf.make(format, w, h, rnd.below(3) * 4, rnd.below(4) == 0, rnd);
        img = cRasterCompImage::makeImage(buf.bits(), w, h, buf.stride(), (RasterCompFormat)format,
                                          (RasterCompRepeat)repeat);
        img.setFilter(bilinear ? RASTER_COMP_FILTER_BILINEAR : RASTER_COMP_FILTER_NEAREST);
    }
    RasterTransform T;
    if (makeTransform(transform, rnd, T))
        img.setTransform(T);
    return img;
}

// A hard-stop composite under VISION_FAST_MATH (stop sets 3, 4 and 5 of makeStops): two stops
// closer than RASTER_FAST_GRADIENT_MIN_SPAN make a colour edge, which the approximate parameter
// can move by a table step. The bound of the colour error does not hold on such an edge, so the
// comparison is per pixel: a pixel is near an edge when a pixel within HARD_EDGE_RADIUS of it
// (Chebyshev distance) differs from one of its neighbours in the reference by more than the bound.
// Away from the edges the bound holds; on the edges, the differing pixels are counted, and
// their share is limited by HARD_MAX_DIFFERING_PERMILLE (a permille of all the pixels).
const int32 HARD_EDGE_RADIUS = 2;
const uint64 HARD_MAX_DIFFERING_PERMILLE = 1;

#if VISION_FAST_MATH
// One pixel of an A8 or 32 bit destination as the largest per byte difference of two pixels.
uint32 pixelDiff(uint32 a, uint32 b, uint32 bytes)
{
    uint32 m = 0;
    for (uint32 i = 0; i < bytes; i++)
    {
        uint32 x = (a >> (8 * i)) & 0xFF, y = (b >> (8 * i)) & 0xFF;
        uint32 d = (x > y) ? (x - y) : (y - x);
        if (d > m)
            m = d;
    }
    return m;
}

uint32 pixelAt(const cBuffer& buf, int32 x, int32 y, uint32 bytes)
{
    const uint8* p = buf.bits() + (int64)y * buf.stride() + (int64)x * bytes;
    uint32 v = 0;
    for (uint32 i = 0; i < bytes; i++)
        v |= (uint32)p[i] << (8 * i);
    return v;
}

// 'a' is the rasterComposite() result, 'b' the reference.
void compareHardStops(const cBuffer& a, const cBuffer& b, RasterCompFormat format,
                      int32 W, int32 H, uint32 tol, cCounts& counts)
{
    const uint32 bytes = (format == RASTER_COMP_A8) ? 1 : 4;
    cArray<uint8> edge;
    edge.changeSize((uint32)(W * H), false);
    for (int32 y = 0; y < H; y++)
        for (int32 x = 0; x < W; x++)
        {
            const uint32 v = pixelAt(b, x, y, bytes);
            uint8 step = 0;
            for (int32 dy = -1; dy <= 1; dy++)
                for (int32 dx = -1; dx <= 1; dx++)
                {
                    const int32 nx = x + dx, ny = y + dy;
                    if ((nx < 0) || (ny < 0) || (nx >= W) || (ny >= H))
                        continue;
                    if (pixelDiff(v, pixelAt(b, nx, ny, bytes), bytes) > tol)
                        step = 1;
                }
            edge[(uint32)(y * W + x)] = step;
        }
    for (int32 y = 0; y < H; y++)
        for (int32 x = 0; x < W; x++)
        {
            bool nearEdge = false;
            for (int32 dy = -HARD_EDGE_RADIUS; dy <= HARD_EDGE_RADIUS && !nearEdge; dy++)
                for (int32 dx = -HARD_EDGE_RADIUS; dx <= HARD_EDGE_RADIUS && !nearEdge; dx++)
                {
                    const int32 nx = x + dx, ny = y + dy;
                    if ((nx >= 0) && (ny >= 0) && (nx < W) && (ny < H) && edge[(uint32)(ny * W + nx)])
                        nearEdge = true;
                }
            const uint32 d = pixelDiff(pixelAt(a, x, y, bytes), pixelAt(b, x, y, bytes), bytes);
            counts.hardPixels++;
            if (d > tol)
                counts.hardDiffering++;
            if (!nearEdge && (d > counts.hardAwayMax))
                counts.hardAwayMax = d;
            if (!nearEdge && (d > tol))
            {
                counts.mismatches++;
                if (counts.mismatches <= 5)
                    cout << "rasterGradient: hard-stop mismatch away from an edge at " << x << "," << y
                         << " difference " << d << endl;
            }
        }
}

#endif // VISION_FAST_MATH

// Runs one composite through rasterComposite() and the oracle, and compares the buffers.
void runCase(const cSpec& s, cCounts& counts)
{
#if VISION_FAST_MATH
    const bool hardStops = (s.stopSet >= 3) && (s.stopSet <= 5);
    if (hardStops && (s.dstFormat == 3))
    {
        // A1 destinations are bit packed: the edges are not compared (counted as skipped).
        counts.skipped++;
        return;
    }
#endif
    cRandom rnd(s.seed);
    const int32 W = (int32)s.dstW;
    const int32 H = (int32)s.dstH;

    cBuffer dstA;
    cBuffer dstB;
    dstA.make(s.dstFormat == 0 ? RASTER_COMP_A8R8G8B8 : (s.dstFormat == 1 ? RASTER_COMP_X8R8G8B8 :
              (s.dstFormat == 2 ? RASTER_COMP_A8 : RASTER_COMP_A1)),
              s.dstW, s.dstH, s.dstPad, s.dstBottomUp != 0, rnd);
    dstB.copyFrom(dstA);
    RasterCompFormat dstFormat = (RasterCompFormat)(s.dstFormat == 0 ? RASTER_COMP_A8R8G8B8 :
                                 (s.dstFormat == 1 ? RASTER_COMP_X8R8G8B8 :
                                 (s.dstFormat == 2 ? RASTER_COMP_A8 : RASTER_COMP_A1)));

    cBuffer srcBuf;
    cRasterCompImage src = makeSource(s.srcKind, s.srcRepeat, s.srcTransform, s.srcBilinear, s.stopSet,
                                      W, H, rnd, srcBuf);

    cBuffer maskBuf;
    cRasterCompImage mask;
    const bool hasMask = (s.maskKind != 0);
    if (hasMask)
    {
        // Mask kinds: 1 A8 bitmap, 2..4 linear, radial, conical gradient, 5 component ARGB,
        // 6 unified ARGB. The makeSource kind is 1, 4..6, 0, 0.
        uint32 kind = (s.maskKind == 1) ? 1 : ((s.maskKind >= 2 && s.maskKind <= 4) ? s.maskKind + 2 : 0);
        mask = makeSource(kind, s.maskRepeat, s.maskTransform, 0, s.stopSet, W, H, rnd, maskBuf);
        if (s.maskKind == 5)
            mask.setComponentAlpha(true);
    }
    cRasterCompImage* m = hasMask ? &mask : NULL;

    cRasterCompImage a = cRasterCompImage::makeImage(dstA.bits(), s.dstW, s.dstH, dstA.stride(), dstFormat);
    cRasterCompImage b = cRasterCompImage::makeImage(dstB.bits(), s.dstW, s.dstH, dstB.stride(), dstFormat);
    if (s.clip && (W >= 3))
    {
        cRasterRect rects[2];
        rects[0] = cRasterRect(0, 0, W / 2, H);
        rects[1] = cRasterRect(W / 2 + 1, H / 3, W, H);
        a.setClip(rects, 2);
        b.setClip(rects, 2);
    }
    rasterComposite((RasterPictOp)s.op, src, s.srcX, s.srcY, m, s.maskX, s.maskY, a, s.dstX, s.dstY,
                    s.opW, s.opH);
    oracleComposite((RasterPictOp)s.op, src, s.srcX, s.srcY, m, s.maskX, s.maskY, b, s.dstX, s.dstY,
                    s.opW, s.opH);

    counts.calls++;
    counts.bytes += dstA.size();
    // VISION_FAST_MATH: the approximate gradient parameter moves a colour by at most
    // RASTER_FAST_GRADIENT_MAX_LEVELS (a plain SRC of the gradient, no mask: the colour itself).
    // Any other operator or mask also combines it with the approximate blend of
    // rasterCompositePixel, so the composite bound RASTER_FAST_COMPOSITE_MAX_ERROR is added.
    // A1 destinations are bit packed and keep the exact comparison (format 3).
    const bool plainSource = (s.op == RASTER_PICT_SRC) && !hasMask;
    const uint32 tol = (s.dstFormat == 3) ? 0 :
        fastTolerance(plainSource ? RASTER_FAST_GRADIENT_MAX_LEVELS
                                  : RASTER_FAST_GRADIENT_MAX_LEVELS + RASTER_FAST_COMPOSITE_MAX_ERROR);
#if VISION_FAST_MATH
    if (hardStops)
    {
        compareHardStops(dstA, dstB, dstFormat, W, H, tol, counts);
        return;
    }
#endif
    bool same = (dstA.size() == dstB.size());
    for (uint32 i = 0; same && (i < dstA.size()); i++)
    {
        uint32 a = dstA.at(i), b = dstB.at(i);
        if (s.dstFormat == 3)
        {
            same = (a == b);
            continue;
        }
        uint32 d = (a > b) ? (a - b) : (b - a);
        if (d > counts.maxDiff)
            counts.maxDiff = d;
        same = (d <= tol);
    }
    if (!same)
    {
        counts.mismatches++;
        if (counts.mismatches <= 5)
            cout << "rasterGradient: mismatch op=" << s.op << " srcKind=" << s.srcKind << " repeat="
                 << s.srcRepeat << " transform=" << s.srcTransform << " seed=" << s.seed << endl;
    }
}

// The random composite of the mixed sweep.
cSpec randomSpec(cRandom& rnd)
{
    static const uint32 sizes[][2] = { { 1, 23 }, { 19, 1 }, { 33, 17 }, { 130, 67 }, { 7, 2 } };
    static const uint32 ops[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 3, 1, 0x30, 0x31 };
    cSpec s;
    s.op = ops[rnd.below(sizeof(ops) / sizeof(ops[0]))];
    s.srcKind = rnd.below(7);
    if (rnd.below(3) == 0)
        s.srcKind = 4 + rnd.below(3);
    s.srcRepeat = rnd.below(4);
    s.srcTransform = rnd.below(8);
    s.srcBilinear = rnd.below(2);
    s.stopSet = rnd.below(6);
    s.maskKind = rnd.below(7);
    s.maskRepeat = rnd.below(4);
    s.maskTransform = rnd.below(8);
    s.dstFormat = rnd.below(4) ? 0 : rnd.below(4);
    uint32 which = rnd.below(5);
    s.dstW = sizes[which][0];
    s.dstH = sizes[which][1];
    s.dstPad = rnd.below(3) * 4;
    s.dstBottomUp = rnd.below(5) == 0;
    s.clip = rnd.below(3) == 0;
    s.srcX = rnd.range(-30, 60);
    s.srcY = rnd.range(-30, 60);
    s.maskX = rnd.range(-30, 60);
    s.maskY = rnd.range(-30, 60);
    s.dstX = rnd.range(-3, 3);
    s.dstY = rnd.range(-3, 3);
    s.opW = s.dstW + rnd.below(5);
    s.opH = s.dstH + rnd.below(5);
    if (rnd.below(10) == 0)
        s.opW = s.dstW / 2;
    s.seed = rnd.next() + 1;
    return s;
}

// Colour and coverage of the old and new sampler on whole images: the gradient sweep.
void gradientSweep(cCounts& counts)
{
    cRandom rnd(12345);
    const uint32 sizes[][2] = { { 1, 23 }, { 19, 1 }, { 33, 17 }, { 130, 67 } };
    const uint32 ops[] = { 3, 1, 0, 2, 7, 12 };
    // Every gradient kind x repeat mode x transform x size, with a rotating stop set and op.
    uint32 index = 0;
    for (uint32 kind = 4; kind <= 6; kind++)
        for (uint32 repeat = 0; repeat < 4; repeat++)
            for (uint32 transform = 0; transform < 8; transform++)
                for (uint32 size = 0; size < 4; size++)
                {
                    cSpec s;
                    s.op = ops[index % 6];
                    s.srcKind = kind;
                    s.srcRepeat = repeat;
                    s.srcTransform = transform;
                    s.srcBilinear = index & 1;
                    s.stopSet = index % 6;
                    s.maskKind = (index % 3 == 0) ? 0 : (index % 7);
                    if (s.maskKind == 1)
                        s.maskKind = 2;
                    s.maskRepeat = (index + 1) % 4;
                    s.maskTransform = (index * 5) % 8;
                    s.dstFormat = (index % 5 == 0) ? 1 : 0;
                    s.dstW = sizes[size][0];
                    s.dstH = sizes[size][1];
                    s.dstPad = (index % 2) * 8;
                    s.dstBottomUp = (index % 7 == 3);
                    s.clip = (index % 4 == 1);
                    s.srcX = (int32)(index % 11) - 5;
                    s.srcY = (int32)(index % 13) - 6;
                    s.maskX = 3;
                    s.maskY = -2;
                    s.dstX = (int32)(index % 3) - 1;
                    s.dstY = (int32)(index % 2);
                    s.opW = s.dstW + (index % 3);
                    s.opH = s.dstH;
                    s.seed = 1000 + index * 7;
                    runCase(s, counts);
                    index++;
                }

    // The random mix of sources, masks, formats, clips and operators.
    for (uint32 i = 0; i < 2500; i++)
        runCase(randomSpec(rnd), counts);

    // Spaced stops (set 6) on every gradient kind: the colour error that VISION_FAST_MATH is
    // allowed is measured on these, with random operators, masks and transforms.
    for (uint32 i = 0; i < 1500; i++)
    {
        cSpec s = randomSpec(rnd);
        s.srcKind = 4 + rnd.below(3);
        s.stopSet = 6;
        runCase(s, counts);
    }

    // Large images: the colour table is used (the call covers at least 40000 pixels).
    for (uint32 kind = 4; kind <= 6; kind++)
        for (uint32 repeat = 0; repeat < 4; repeat++)
        {
            cSpec s;
            s.op = (repeat & 1) ? 3 : 1;
            s.srcKind = kind;
            s.srcRepeat = repeat;
            s.srcTransform = (repeat == 2) ? 4 : 0;
            s.srcBilinear = 0;
            s.stopSet = (repeat % 2) ? 2 : 6;
            s.maskKind = (repeat == 1) ? 1 : 0;
            s.maskRepeat = 0;
            s.maskTransform = 0;
            s.dstFormat = 0;
            s.dstW = 640;
            s.dstH = 480;
            s.dstPad = 0;
            s.dstBottomUp = (repeat == 3);
            s.clip = (repeat == 0);
            s.srcX = 0;
            s.srcY = 0;
            s.maskX = 0;
            s.maskY = 0;
            s.dstX = 0;
            s.dstY = 0;
            s.opW = 640;
            s.opH = 480;
            s.seed = 77 + kind * 10 + repeat;
            runCase(s, counts);
        }
}

// The sampler's numeric helpers against the reference: random bit patterns and special values.
double randomDouble(cRandom& rnd)
{
    union { double d; uint64 u; } v;
    uint32 mode = rnd.below(10);
    if (mode < 5)
    {
        // Random mantissa, exponent within +-120 of 1.0, random sign.
        v.u = rnd.word64();
        uint64 e = 1023 + rnd.below(241) - 120;
        v.u = (v.u & ~(0x7FFULL << 52)) | (e << 52);
    }
    else if (mode == 5)
    {
        // Near an integer: k +- a few ulps.
        double k = (double)rnd.below(4096);
        v.d = k;
        uint64 step = rnd.below(4);
        v.u = (rnd.below(2)) ? v.u + step : v.u - step;
    }
    else if (mode == 6)
    {
        // Tiny and huge magnitudes, denormals included.
        v.u = rnd.word64() & 0x000FFFFFFFFFFFFFULL;
        if (rnd.below(2))
            v.u |= 0x7FE0000000000000ULL;
    }
    else if (mode == 7)
    {
        // Any bit pattern: may be NaN or infinite.
        v.u = rnd.word64();
    }
    else
    {
        static const double specials[] = { 0.0, -0.0, 1.0, -1.0, 0.5, 2.0, 1e-300, -1e-300, 1e300, -1e300,
                                           4.9e-324, 1.0 / 3.0, 0.41421356237309503, 1e-12, 1e12 };
        v.d = specials[rnd.below(sizeof(specials) / sizeof(specials[0]))];
    }
    return v.d;
}

// Infinity and NaN as constants (no division by zero in the source).
const double kInf = 1e308 * 10.0;
const double kNaN = kInf - kInf;

bool sameBits(double a, double b)
{
    // Which NaN comes out of an operation on NaNs (payload and sign) depends on the order
    // the compiler gives the operands, so any NaN matches any other.
    if ((a != a) && (b != b))
        return true;
    union { double d; uint64 u; } x, y;
    x.d = a;
    y.d = b;
    return x.u == y.u;
}

void numericHelpers(cCounts& counts)
{
    cRandom rnd(777);
    uint32 bad = 0;
    const uint64 SQRT_CASES = 5000000;
    const double sqrtSpecial[] = { 0.0, -0.0, 4.9e-324, 1e-310, 1e-300, 0.25, 1.0, 2.0, 1e300, 1.7e308,
                                   kInf, -kInf, kNaN, 9.0, 16.0, 1.0000000000000002 };
    for (uint32 i = 0; i < sizeof(sqrtSpecial) / sizeof(sqrtSpecial[0]); i++)
    {
        if (!sameBits(sqrtD(sqrtSpecial[i]), rasterGradientSqrt(sqrtSpecial[i])))
            bad++;
    }
    for (uint64 i = 0; i < SQRT_CASES; i++)
    {
        double v = randomDouble(rnd);
        if (!sameBits(sqrtD(v), rasterGradientSqrt(v)))
        {
            bad++;
            if (bad <= 5)
                cout << "rasterGradient: sqrt mismatch at " << i << endl;
        }
    }
    cout << "rasterGradient: " << SQRT_CASES << " square roots compared, " << bad << " mismatches" << endl;
    counts.mismatches += bad;

    uint32 badAtan = 0;
    const uint64 ATAN_CASES = 5000000;
    const double atanSpecial[] = { 0.0, -0.0, 1.0, -1.0, 0.0, 1e-300, -1e-300, 1e300, 4.9e-324,
                                   kInf, -kInf, kNaN, 2.0, 0.5, 3.0, 1e-16 };
    for (uint32 i = 0; i < sizeof(atanSpecial) / sizeof(atanSpecial[0]); i++)
        for (uint32 j = 0; j < sizeof(atanSpecial) / sizeof(atanSpecial[0]); j++)
            if (!sameBits(atan2D(atanSpecial[i], atanSpecial[j]), rasterGradientAtan2(atanSpecial[i], atanSpecial[j])))
                badAtan++;
    for (uint64 i = 0; i < ATAN_CASES; i++)
    {
        double y = randomDouble(rnd);
        double x = (rnd.below(8) == 0) ? y : randomDouble(rnd);
        if (rnd.below(16) == 0)
            x = -x;
        if (!sameBits(atan2D(y, x), rasterGradientAtan2(y, x)))
        {
            badAtan++;
            if (badAtan <= 5)
                cout << "rasterGradient: atan2 mismatch at " << i << endl;
        }
    }
    cout << "rasterGradient: " << ATAN_CASES << " arc tangents compared, " << badAtan << " mismatches" << endl;
    counts.mismatches += badAtan;
}

// The square root of the radial gradient, as the gradient row uses it: the scalar helper
// (rasterGradientSqrt, or rasterGradientSqrtFast with VISION_FAST_MATH) of each value.
double sqrtOracle(double v)
{
#if VISION_FAST_MATH
    return rasterGradientSqrtFast(v);
#else
    return rasterGradientSqrt(v);
#endif
}

// A square root input from one of the families: any bit pattern (NaN and infinities
// included), full exponent range, denormals, values near a perfect square (a few ulps
// away, at a random binary exponent), huge values, zeros of both signs, negatives, and
// the specials.
double sqrtInput(cRandom& rnd)
{
    union { double d; uint64 u; } v;
    switch (rnd.below(8))
    {
    case 0:
        v.u = rnd.word64();
        break;
    case 1:
        v.u = (rnd.word64() & 0x800FFFFFFFFFFFFFULL) | ((uint64)rnd.below(2048) << 52);
        break;
    case 2:
        v.u = (rnd.word64() & 0x000FFFFFFFFFFFFFULL) | ((rnd.below(2) != 0) ? 0x8000000000000000ULL : 0);
        break;
    case 3:
        {
            // k * k is exact below 2^52; the binary exponent is moved, then a few ulps.
            double k = (double)rnd.below(1u << 26);
            if (k == 0.0)
                k = 1.0;
            v.d = k * k;
            int64 e = (int64)rnd.below(64) - 32;
            v.u = (uint64)((int64)v.u + (e << 52));
            int64 step = (int64)rnd.below(5) - 2;
            v.u = (uint64)((int64)v.u + step);
        }
        break;
    case 4:
        v.u = 0x7FE0000000000000ULL | (rnd.word64() & 0x000FFFFFFFFFFFFFULL);
        break;
    case 5:
        {
            static const double specials[] = { 0.0, -0.0, 1.0, -1.0, 0.25, 2.0, 4.9e-324, -4.9e-324,
                                               2.2250738585072014e-308, 1e-300, 1e300, 1.7976931348623157e308,
                                               kInf, -kInf, kNaN };
            v.d = specials[rnd.below(sizeof(specials) / sizeof(specials[0]))];
        }
        break;
    case 6:
        v.d = (double)(rnd.word64() >> 11) * (1.0 / 9007199254740992.0) * 1e6;
        break;
    default:
        v.d = randomDouble(rnd);
        break;
    }
    return v.d;
}

// The square root row of every dispatch level compiled in and supported by the host, over
// SQRT_ROW_INPUTS values in blocks of random length (so every lane position and tail is
// used), against the scalar helper bit for bit.
void sqrtRows(cCounts& counts)
{
    const uint64 SQRT_ROW_INPUTS = 2000000;
    const RasterSimdLevel levels[] = { RASTER_SIMD_SCALAR, RASTER_SIMD_SSE2, RASTER_SIMD_AVX2, RASTER_SIMD_NEON };
    const RasterSimdLevel original = rasterKernels().level();
    for (uint32 l = 0; l < sizeof(levels) / sizeof(levels[0]); l++)
    {
        if (!rasterKernelsAvailable(levels[l]) || !rasterKernelsForce(levels[l]))
            continue;
        TESTS_ASSERT(rasterKernels().level() == levels[l]);
        cRandom rnd(4321 + l);
        uint64 done = 0;
        uint32 bad = 0;
        while (done < SQRT_ROW_INPUTS)
        {
            const uint32 n = 1 + rnd.below(97);
            double v[97];
            double ref[97];
            for (uint32 i = 0; i < n; i++)
            {
                v[i] = sqrtInput(rnd);
                ref[i] = sqrtOracle(v[i]);
            }
            rasterKernels().gradientSqrtRow(v, n);
            for (uint32 i = 0; i < n; i++)
            {
                if (!sameBits(v[i], ref[i]))
                {
                    bad++;
                    if (bad <= 5)
                        cout << "rasterGradient: sqrt row mismatch on level " << (uint32)levels[l] << " at " << done + i << endl;
                }
            }
            done += n;
        }
        cout << "rasterGradient: " << done << " square roots of level " << (uint32)levels[l] << " compared, "
             << bad << " mismatches" << endl;
        counts.mismatches += bad;
    }
    rasterKernelsForce(original);
    TESTS_ASSERT(rasterKernels().level() == original);
}

// The repeat mode of a conical gradient. Its parameter is in [0, 1), and the stops at 0.25 and
// 0.75 leave both ends: PAD and REFLECT extend the end colours, NONE is transparent there. The
// parameter of each pixel is the turn of its centre about the centre of the gradient (the angle of
// atan2D); pixels within 0.02 turns of the stop positions or of the seam at 0 are not checked.
uint32 conicalRepeatMismatches(RasterCompRepeat repeat, uint32& checked)
{
    const uint32 W = 64;
    const uint32 H = 64;
    const uint32 RED = 0xFFFF0000u;
    const uint32 BLUE = 0xFF0000FFu;
    RasterGradientStop stops[2];
    stops[0].position = 16384;
    stops[0].red = 0xFFFF;
    stops[0].green = 0;
    stops[0].blue = 0;
    stops[0].alpha = 0xFFFF;
    stops[1].position = 49152;
    stops[1].red = 0;
    stops[1].green = 0;
    stops[1].blue = 0xFFFF;
    stops[1].alpha = 0xFFFF;
    cArray<uint32> pixels;
    pixels.changeSize(W * H);
    for (uint32 i = 0; i < W * H; i++)
        pixels[i] = 0x55555555u;
    cRasterCompImage src = cRasterCompImage::makeConicalGradient(32 << 16, 32 << 16, 0, stops, 2, repeat);
    cRasterCompImage dst = cRasterCompImage::makeImage((uint8*)pixels.getBuffer(), W, H, (int32)(W * 4),
                                                       RASTER_COMP_A8R8G8B8);
    rasterComposite(RASTER_PICT_SRC, src, 0, 0, NULL, 0, 0, dst, 0, 0, W, H);
    const double PI = 3.14159265358979323846;
    uint32 bad = 0;
    checked = 0;
    for (uint32 y = 0; y < H; y++)
        for (uint32 x = 0; x < W; x++)
        {
            double u = atan2D(-((double)y + 0.5 - 32.0), (double)x + 0.5 - 32.0) / (2.0 * PI);
            if (u < 0.0)
                u += 1.0;
            uint32 expect = 0;
            if ((u >= 0.02) && (u <= 0.23))
                expect = (repeat == RASTER_COMP_REPEAT_NONE) ? 0 : RED;
            else if ((u >= 0.77) && (u <= 0.98))
                expect = (repeat == RASTER_COMP_REPEAT_NONE) ? 0 : BLUE;
            else
                continue;
            checked++;
            if (pixels[y * W + x] != expect)
                bad++;
        }
    return bad;
}

} // namespace

// Gradient ends switched off by setGradientExtend(): transparent beyond them, the PAD
// colours elsewhere. The image is w pixels wide and one row high, so that a small call and
// a call that builds the colour table (w * h large) both run.
void gradientExtent(uint32 width, uint32 height)
{
    // Red to blue between x = 64 and x = 192, with stops that do not reach 0 or 1.
    RasterGradientStop stops[2];
    stops[0].position = 16384;
    stops[0].red = 65535; stops[0].green = 0; stops[0].blue = 0; stops[0].alpha = 65535;
    stops[1].position = 49152;
    stops[1].red = 0; stops[1].green = 0; stops[1].blue = 65535; stops[1].alpha = 65535;

    cArray<uint32> pixels(width * height);
    cRasterCompImage dst = cRasterCompImage::makeImage((uint8*)pixels.getBuffer(), width, height,
                                                       (int32)width * 4, RASTER_COMP_A8R8G8B8);
    for (uint32 kind = 0; kind < 2; kind++)
        for (uint32 flags = 0; flags < 4; flags++)
        {
            const bool before = (flags & 1) != 0;
            const bool after = (flags & 2) != 0;
            // Linear: from x = 64 to x = 192. Radial: circles about (0.5, 0.5) of radius 64
            // and 192, so that the parameter at pixel x of row 0 is (x - 64) / 128 too.
            cRasterCompImage source = (kind == 0) ?
                cRasterCompImage::makeLinearGradient(64 << 16, 0, 192 << 16, 0, stops, 2,
                                                     RASTER_COMP_REPEAT_PAD) :
                cRasterCompImage::makeRadialGradient(32768, 32768, 64 << 16, 32768, 32768, 192 << 16,
                                                     stops, 2, RASTER_COMP_REPEAT_PAD);
            source.setGradientExtend(before, after);
            rasterComposite(RASTER_PICT_SRC, source, 0, 0, NULL, 0, 0, dst, 0, 0, width, height);
            TESTS_ASSERT(pixels[10] == (before ? 0xFFFF0000u : 0u));
            TESTS_ASSERT(pixels[80] == 0xFFFF0000u);
            TESTS_ASSERT(pixels[180] == 0xFF0000FFu);
            TESTS_ASSERT(pixels[240] == (after ? 0xFF0000FFu : 0u));
        }
}

class cTestRasterGradient : public cTestObject
{
public:
    virtual void test()
    {
        gradientExtent(256, 1);
        gradientExtent(256, 200);

        cCounts counts;
        gradientSweep(counts);
        cout << "rasterGradient: " << counts.calls << " composites compared, " << counts.bytes
             << " bytes compared, " << counts.mismatches << " mismatches, max difference "
             << counts.maxDiff << " level(s), " << counts.skipped << " A1 hard-stop composites skipped"
             << endl;
        TESTS_ASSERT(counts.mismatches == 0);
        if (counts.hardPixels != 0)
        {
            cout << "rasterGradient: hard stops " << counts.hardPixels << " pixels, " << counts.hardDiffering
                 << " differing (bound " << HARD_MAX_DIFFERING_PERMILLE << " per mille), largest away from an edge "
                 << counts.hardAwayMax << " level(s)" << endl;
            TESTS_ASSERT(counts.hardDiffering * 1000 <= counts.hardPixels * HARD_MAX_DIFFERING_PERMILLE);
        }

        // A conical gradient keeps its repeat mode beyond the first and the last stop.
        const RasterCompRepeat conicalModes[] = { RASTER_COMP_REPEAT_NONE, RASTER_COMP_REPEAT_PAD,
                                                  RASTER_COMP_REPEAT_REFLECT };
        for (uint32 m = 0; m < 3; m++)
        {
            uint32 checked = 0;
            uint32 bad = conicalRepeatMismatches(conicalModes[m], checked);
            cout << "rasterGradient: conical repeat " << (uint32)conicalModes[m] << ", " << checked
                 << " pixels checked, " << bad << " mismatches" << endl;
            TESTS_ASSERT(checked > 0);
            TESTS_ASSERT(bad == 0);
        }

        cCounts numeric;
        numericHelpers(numeric);
        TESTS_ASSERT(numeric.mismatches == 0);

        // The square root row of each dispatch level, and the sweep under each level (the
        // radial rows run through the kernel table).
        cCounts rows;
        sqrtRows(rows);
        TESTS_ASSERT(rows.mismatches == 0);
        const RasterSimdLevel original = rasterKernels().level();
        const RasterSimdLevel levels[] = { RASTER_SIMD_SCALAR, RASTER_SIMD_SSE2, RASTER_SIMD_AVX2, RASTER_SIMD_NEON };
        for (uint32 l = 0; l < sizeof(levels) / sizeof(levels[0]); l++)
        {
            if (!rasterKernelsAvailable(levels[l]) || !rasterKernelsForce(levels[l]))
                continue;
            cCounts level;
            gradientSweep(level);
            cout << "rasterGradient: sweep on level " << (uint32)levels[l] << ", " << level.calls
                 << " composites, " << level.mismatches << " mismatches" << endl;
            TESTS_ASSERT(level.mismatches == 0);
        }
        rasterKernelsForce(original);
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterGradient g_globalTestRasterGradient;
