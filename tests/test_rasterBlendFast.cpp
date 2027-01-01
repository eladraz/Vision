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
 * test_rasterBlendFast.cpp
 *
 * Differential tests of the blend modes of the compositing engine (rasterComposite.cpp).
 * The oracle is the old per-pixel engine for the blend modes, copied verbatim from the
 * previous revision (namespace oracle: the blend formulas, the 80-step square root and
 * combine()), with the pixel access of the old compositePixelwise(). Gradient sources
 * are pre-rendered by the production SRC copy, which is the sampler the blend path shares.
 *
 * Covered: every blend mode, random destinations in every format (A8R8G8B8, X8R8G8B8, A8,
 * A1), widths 1..70, sources solid, buffer (any format, any repeat) and gradient (linear,
 * radial, conical, any repeat), masks (none, A8 or A1, ARGB component or alpha, gradient),
 * clip lists, a source that is the destination at the same or another position, and
 * arbitrary bytes (colour above alpha). The exhaustive checks enumerate every pair of
 * byte values for the opaque table and for each shortcut (see the comments in
 * rasterComposite.cpp: a zero source, a zero destination, an opaque pixel). Every
 * available kernel level is tested.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/internal/rasterKernels.h"
#include "testUtils.h"

namespace oracle {

inline uint32 channelOf(uint32 v, uint32 c)
{
    return (v >> (8 * c)) & 0xFF;
}

// The blend modes of combine() (defined after the Porter-Duff block).
uint32 combineBlend(RasterPictOp op, const uint32* sp, const uint32* sa, const uint32* dc, uint32 da);

uint32 combine(RasterPictOp op, uint32 s, uint32 d, bool hasMask, uint32 mask, bool perChannel)
{
    if (op < RASTER_PICT_BLEND_FIRST)
        return rasterKernelCombinePixel(op, s, d, hasMask, mask, perChannel);
    uint32 sa0 = channelOf(s, 3);
    uint32 da = channelOf(d, 3);
    uint32 sp[4];
    uint32 sa[4];
    uint32 dc[4];
    for (uint32 c = 0; c < 4; c++)
    {
        uint32 mc = 255;
        if (hasMask)
            mc = perChannel ? channelOf(mask, c) : channelOf(mask, 3);
        sp[c] = rasterMulUn8(channelOf(s, c), mc);
        sa[c] = rasterMulUn8(sa0, mc);
        dc[c] = channelOf(d, c);
    }
    return combineBlend(op, sp, sa, dc, da);
}


double sqrtD(double v);

double clampUnit(double v)
{
    return (v < 0.0) ? 0.0 : ((v > 1.0) ? 1.0 : v);
}

uint32 toByte(double v)
{
    return (uint32)(clampUnit(v) * 255.0 + 0.5);
}

double screenD(double b, double s)
{
    return b + s - b * s;
}

double hardLightD(double b, double s)
{
    return (s <= 0.5) ? b * 2.0 * s : screenD(b, 2.0 * s - 1.0);
}

double softLightD(double b, double s)
{
    if (s <= 0.5)
        return b - (1.0 - 2.0 * s) * b * (1.0 - b);
    const double d = (b <= 0.25) ? ((16.0 * b - 12.0) * b + 4.0) * b : sqrtD(b);
    return b + (2.0 * s - 1.0) * (d - b);
}

// B(cb, cs) of a separable mode.
double separableBlend(RasterPictOp op, double cb, double cs)
{
    switch (op)
    {
    case RASTER_PICT_MULTIPLY:      return cb * cs;
    case RASTER_PICT_SCREEN:        return screenD(cb, cs);
    case RASTER_PICT_OVERLAY:       return hardLightD(cs, cb);
    case RASTER_PICT_DARKEN:        return (cb < cs) ? cb : cs;
    case RASTER_PICT_LIGHTEN:       return (cb > cs) ? cb : cs;
    case RASTER_PICT_COLOR_DODGE:
        if (cb == 0.0)
            return 0.0;
        if (cs >= 1.0)
            return 1.0;
        return clampUnit(cb / (1.0 - cs));
    case RASTER_PICT_COLOR_BURN:
        if (cb >= 1.0)
            return 1.0;
        if (cs <= 0.0)
            return 0.0;
        return 1.0 - clampUnit((1.0 - cb) / cs);
    case RASTER_PICT_HARD_LIGHT:    return hardLightD(cb, cs);
    case RASTER_PICT_SOFT_LIGHT:    return softLightD(cb, cs);
    case RASTER_PICT_DIFFERENCE:    return (cb > cs) ? cb - cs : cs - cb;
    case RASTER_PICT_EXCLUSION:     return cb + cs - 2.0 * cb * cs;
    default:                        return 0.0;
    }
}

double lumD(const double* c)
{
    return 0.11 * c[0] + 0.59 * c[1] + 0.3 * c[2];   // blue, green, red
}

double satD(const double* c)
{
    double hi = c[0];
    double lo = c[0];
    for (int i = 1; i < 3; i++)
    {
        if (c[i] > hi)
            hi = c[i];
        if (c[i] < lo)
            lo = c[i];
    }
    return hi - lo;
}

// Brings the colour into 0..1 around its luminosity (W3C ClipColor).
void clipColorD(double* c)
{
    const double l = lumD(c);
    double lo = c[0];
    double hi = c[0];
    for (int i = 1; i < 3; i++)
    {
        if (c[i] < lo)
            lo = c[i];
        if (c[i] > hi)
            hi = c[i];
    }
    if (lo < 0.0 && l - lo > 0.0)
        for (int i = 0; i < 3; i++)
            c[i] = l + (c[i] - l) * l / (l - lo);
    if (hi > 1.0 && hi - l > 0.0)
        for (int i = 0; i < 3; i++)
            c[i] = l + (c[i] - l) * (1.0 - l) / (hi - l);
}

void setLumD(double* c, double l)
{
    const double d = l - lumD(c);
    for (int i = 0; i < 3; i++)
        c[i] += d;
    clipColorD(c);
}

// W3C SetSat: the largest channel becomes s, the smallest 0, the middle one scaled between them.
void setSatD(double* c, double s)
{
    int hi = 0;
    for (int i = 1; i < 3; i++)
        if (c[i] > c[hi])
            hi = i;
    int lo = (hi == 0) ? 1 : 0;
    for (int i = 0; i < 3; i++)
        if (i != hi && c[i] < c[lo])
            lo = i;
    const int mid = 3 - hi - lo;
    if (c[hi] > c[lo])
    {
        c[mid] = (c[mid] - c[lo]) * s / (c[hi] - c[lo]);
        c[hi] = s;
    }
    else
    {
        c[mid] = 0.0;
        c[hi] = 0.0;
    }
    c[lo] = 0.0;
}

// B(cb, cs) of a non-separable mode, as a colour triple.
void nonSeparableBlend(RasterPictOp op, const double* cb, const double* cs, double* out)
{
    for (int i = 0; i < 3; i++)
        out[i] = (op == RASTER_PICT_HSL_SATURATION || op == RASTER_PICT_HSL_LUMINOSITY) ? cb[i] : cs[i];
    switch (op)
    {
    case RASTER_PICT_HSL_HUE:
        setSatD(out, satD(cb));
        setLumD(out, lumD(cb));
        break;
    case RASTER_PICT_HSL_SATURATION:
        setSatD(out, satD(cs));
        setLumD(out, lumD(cb));
        break;
    case RASTER_PICT_HSL_COLOR:
        setLumD(out, lumD(cb));
        break;
    case RASTER_PICT_HSL_LUMINOSITY:
        setLumD(out, lumD(cs));
        break;
    default:
        break;
    }
}

// The four channels of a blend mode (sp, sa, dc: masked source and destination channels, da: destination alpha).
uint32 combineBlend(RasterPictOp op, const uint32* sp, const uint32* sa, const uint32* dc, uint32 da)
{
    const double ad = (double)da / 255.0;
    const double as3 = (double)sa[3] / 255.0;
    const bool separable = (op < RASTER_PICT_HSL_HUE);
    double colour[3] = { 0.0, 0.0, 0.0 };
    if (!separable)
    {
        double cs[3];
        double cb[3];
        for (int i = 0; i < 3; i++)
        {
            cs[i] = (as3 > 0.0) ? clampUnit((double)sp[i] / 255.0 / as3) : 0.0;
            cb[i] = (ad > 0.0) ? clampUnit((double)dc[i] / 255.0 / ad) : 0.0;
        }
        nonSeparableBlend(op, cb, cs, colour);
    }
    uint32 result = toByte(as3 + ad - as3 * ad) << 24;
    for (uint32 c = 0; c < 3; c++)
    {
        const double as = separable ? (double)sa[c] / 255.0 : as3;
        double b = colour[c];
        if (separable)
        {
            const double cs = (as > 0.0) ? clampUnit((double)sp[c] / 255.0 / as) : 0.0;
            const double cb = (ad > 0.0) ? clampUnit((double)dc[c] / 255.0 / ad) : 0.0;
            b = separableBlend(op, cb, cs);
        }
        const double v = (double)sp[c] / 255.0 * (1.0 - ad) + (double)dc[c] / 255.0 * (1.0 - as) + as * ad * b;
        result |= toByte(v) << (8 * c);
    }
    return result;
}

// Square root by Newton iteration in double (v >= 0), used by the soft light blend.
double sqrtD(double v)
{
    if (v <= 0.0)
        return 0.0;
    double x = (v > 1.0) ? v : 1.0;
    for (int i = 0; i < 80; i++)
        x = 0.5 * (x + v / x);
    return x;
}

} // namespace oracle

#include "tests.h"

namespace {

// A small deterministic generator (LCG, high bits).
class cRnd
{
public:
    explicit cRnd(uint32 seed) : m_state(seed) {}
    uint32 next()
    {
        m_state = m_state * 1664525u + 1013904223u;
        return m_state >> 8;
    }
    // A value in [lo, hi].
    int32 range(int32 lo, int32 hi) { return lo + (int32)(next() % (uint32)(hi - lo + 1)); }

private:
    uint32 m_state;
};

const RasterPictOp BLEND_OPS[] = {
    RASTER_PICT_MULTIPLY, RASTER_PICT_SCREEN, RASTER_PICT_OVERLAY, RASTER_PICT_DARKEN,
    RASTER_PICT_LIGHTEN, RASTER_PICT_COLOR_DODGE, RASTER_PICT_COLOR_BURN, RASTER_PICT_HARD_LIGHT,
    RASTER_PICT_SOFT_LIGHT, RASTER_PICT_DIFFERENCE, RASTER_PICT_EXCLUSION, RASTER_PICT_HSL_HUE,
    RASTER_PICT_HSL_SATURATION, RASTER_PICT_HSL_COLOR, RASTER_PICT_HSL_LUMINOSITY
};
const uint32 BLEND_COUNT = sizeof(BLEND_OPS) / sizeof(BLEND_OPS[0]);

const RasterSimdLevel LEVELS[] = { RASTER_SIMD_SCALAR, RASTER_SIMD_SSE2, RASTER_SIMD_AVX2, RASTER_SIMD_NEON };
const uint32 LEVEL_COUNT = sizeof(LEVELS) / sizeof(LEVELS[0]);

const RasterCompFormat FORMATS[] = {
    RASTER_COMP_A8R8G8B8, RASTER_COMP_X8R8G8B8, RASTER_COMP_A8, RASTER_COMP_A1
};

// The kinds of a source or mask: solid, a buffer, a gradient.
const uint32 SRC_SOLID = 0;
const uint32 SRC_BUFFER = 1;
const uint32 SRC_GRADIENT = 2;

// A random 0xAARRGGBB value from a mix of kinds: opaque, transparent with colour bits
// set, zero, or any bytes (colour above alpha, which is not premultiplied).
uint32 randomArgb(cRnd& rnd)
{
    switch (rnd.next() % 4)
    {
    case 0:
        return 0xFF000000u | (rnd.next() & 0xFFFFFF);
    case 1:
        return rnd.next() & 0x00FFFFFF;
    case 2:
        return 0;
    default:
        return rnd.next();
    }
}

uint32 rowBytesOf(RasterCompFormat fmt, uint32 w)
{
    switch (fmt)
    {
    case RASTER_COMP_A8R8G8B8:
    case RASTER_COMP_X8R8G8B8:
        return 4 * w;
    case RASTER_COMP_A8:
        return w;
    case RASTER_COMP_A1:
        return (w + 7) / 8;
    }
    return 0;
}

// Sets pixel (x, y) to the 0xAARRGGBB value v, stored in the format of the row (the
// reference writePixel(): X8 keeps its top byte, A1 keeps the bit when alpha >= 0x80).
void storePixel(uint8* row, RasterCompFormat fmt, uint32 x, uint32 v)
{
    switch (fmt)
    {
    case RASTER_COMP_A8R8G8B8:
        row[4 * (int64)x] = (uint8)v;
        row[4 * (int64)x + 1] = (uint8)(v >> 8);
        row[4 * (int64)x + 2] = (uint8)(v >> 16);
        row[4 * (int64)x + 3] = (uint8)(v >> 24);
        break;
    case RASTER_COMP_X8R8G8B8:
        row[4 * (int64)x] = (uint8)v;
        row[4 * (int64)x + 1] = (uint8)(v >> 8);
        row[4 * (int64)x + 2] = (uint8)(v >> 16);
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

// A top-down buffer image of random content. The rows are padded by a random amount.
class cBuffer
{
public:
    cBuffer() : m_fmt(RASTER_COMP_A8R8G8B8), m_w(0), m_h(0), m_stride(0) {}

    void make(RasterCompFormat fmt, uint32 w, uint32 h, cRnd& rnd)
    {
        m_fmt = fmt;
        m_w = w;
        m_h = h;
        uint32 pad = rnd.next() % 3;
        if ((fmt == RASTER_COMP_A8R8G8B8) || (fmt == RASTER_COMP_X8R8G8B8))
            pad *= 4;
        m_stride = (int32)(rowBytesOf(fmt, w) + pad);
        m_bytes.changeSize((uint32)m_stride * h + 8);
        for (uint32 i = 0; i < m_bytes.getSize(); i++)
            m_bytes[i] = (uint8)rnd.next();
        for (uint32 y = 0; y < h; y++)
            for (uint32 x = 0; x < w; x++)
            {
                uint32 v = randomArgb(rnd);
                if (fmt == RASTER_COMP_A1)
                    v = (rnd.next() & 1) ? 0xFF000000u : 0;
                storePixel(row(y), fmt, x, v);
            }
    }

    // A copy of the content and the format of another buffer.
    void copyFrom(const cBuffer& o)
    {
        m_fmt = o.m_fmt;
        m_w = o.m_w;
        m_h = o.m_h;
        m_stride = o.m_stride;
        m_bytes.changeSize(o.m_bytes.getSize());
        for (uint32 i = 0; i < o.m_bytes.getSize(); i++)
            m_bytes[i] = o.m_bytes[i];
    }

    uint8* row(uint32 y) { return m_bytes.getBuffer() + (int64)y * m_stride; }
    const uint8* row(uint32 y) const { return m_bytes.getBuffer() + (int64)y * m_stride; }
    uint8* bits() { return m_bytes.getBuffer(); }
    const uint8* bits() const { return m_bytes.getBuffer(); }
    RasterCompFormat format() const { return m_fmt; }
    uint32 width() const { return m_w; }
    uint32 height() const { return m_h; }
    int32 stride() const { return m_stride; }
    uint32 size() const { return m_bytes.getSize(); }

    cRasterCompImage image(RasterCompRepeat repeat)
    {
        return cRasterCompImage::makeImage(bits(), m_w, m_h, m_stride, m_fmt, repeat);
    }

    bool same(const cBuffer& o) const
    {
        if (size() != o.size())
            return false;
        for (uint32 i = 0; i < size(); i++)
            if (m_bytes[i] != o.m_bytes[i])
                return false;
        return true;
    }

private:
    cArray<uint8> m_bytes;
    RasterCompFormat m_fmt;
    uint32 m_w;
    uint32 m_h;
    int32 m_stride;
};

// The pixel of an image as the reference sampleAt() reads it (repeat applied): the oracle
// image of a source, a mask or a destination.
struct oImage
{
    const uint8* bits;
    uint32 width;
    uint32 height;
    int32 stride;
    RasterCompFormat format;
    RasterCompRepeat repeat;
    bool solid;
    uint32 solidValue;
    // A gradient source: sampled by the copied sampler (oGradientAt), not from pixels.
    const cRasterCompImage* grad;
};

// The reference mapCoordinate() of the engine.
bool oMapCoordinate(int64 v, uint32 size, RasterCompRepeat repeat, uint32& out)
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

// The reference readImage() and the sampleAt() of a plain image (no transform, gradient or filter).
uint32 oReadImage(const oImage& img, uint32 x, uint32 y)
{
    const uint8* row = img.bits + (int64)y * img.stride;
    switch (img.format)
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

// The gradient sampler of rasterComposite(), copied with its helpers: a gradient source is
// sampled at each pixel with the span start of the piece (spanX), as the engine does. The
// gradient sources have no transform.
const int64 FIX_ONE = 65536;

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
                double sq = oracle::sqrtD(disc);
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

// The value of a gradient source at the destination-relative point (x, y), spanX as sampleAt().
uint32 oGradientAt(const cRasterCompImage& img, int64 x, int64 y, int64 spanX)
{
    const bool linear = (img.getGradient() == RASTER_COMP_GRADIENT_LINEAR);
    const int64 baseX = linear ? spanX : x;
    const int64 fx = (baseX << 16) + FIX_ONE / 2;
    const int64 fy = (y << 16) + FIX_ONE / 2;
    return gradientSample(img, fx, fy, FIX_ONE, 0, linear ? x - spanX : 0);
}

uint32 oSample(const oImage& img, int64 x, int64 y, int64 spanX)
{
    if (img.solid)
        return img.solidValue;
    if (img.grad != NULL)
        return oGradientAt(*img.grad, x, y, spanX);
    uint32 ix = 0;
    uint32 iy = 0;
    if (!oMapCoordinate(x, img.width, img.repeat, ix))
        return 0;
    if (!oMapCoordinate(y, img.height, img.repeat, iy))
        return 0;
    return oReadImage(img, ix, iy);
}

// The reference per-pixel engine (the old compositePixelwise): the pieces in order, each
// pixel sampled, combined with the verbatim old blend arithmetic (oracle::combine) and
// stored. dst is written in place.
void oracleComposite(RasterPictOp op, const oImage& src, int32 srcX, int32 srcY,
                     const oImage* mask, int32 maskX, int32 maskY, oImage& dst, int32 dstX, int32 dstY,
                     const cArray<cRasterRect>& pieces, bool perChannel)
{
    const bool hasMask = (mask != NULL);
    for (uint32 k = 0; k < pieces.getSize(); k++)
    {
        const cRasterRect part = pieces[k];
        for (int32 y = part.top; y < part.bottom; y++)
            for (int32 x = part.left; x < part.right; x++)
            {
                uint32 s = oSample(src, (int64)x - dstX + srcX, (int64)y - dstY + srcY,
                                   (int64)part.left - dstX + srcX);
                uint32 m = 0;
                if (hasMask)
                    m = oSample(*mask, (int64)x - dstX + maskX, (int64)y - dstY + maskY,
                                (int64)part.left - dstX + maskX);
                uint32 d = oReadImage(dst, (uint32)x, (uint32)y);
                uint32 v = oracle::combine(op, s, d, hasMask, m, perChannel);
                uint8* row = (uint8*)dst.bits + (int64)y * dst.stride;
                storePixel(row, dst.format, (uint32)x, v);
            }
    }
}

// The source or mask of a case: a solid colour, a buffer, or a gradient, with its
// production image and its oracle image. A gradient's oracle image is its pre-rendered
// pixels over the operation rectangle (rendered by the production SRC copy), so the
// oracle reads them with no offset.
class cSourceCase
{
public:
    cSourceCase() : m_kind(SRC_SOLID), m_solid(0) {}

    // The production image of this source.
    cRasterCompImage image;
    // The oracle view of this source (valid until the next make()).
    oImage oracleView;

    uint32 kind() const { return m_kind; }

private:
    uint32 m_kind;
    uint32 m_solid;
    cBuffer m_buffer;

public:
    // Make a random source of the given kind (a gradient is sampled by the oracle, see oGradientAt).
    void make(cRnd& rnd, uint32 kind, uint32 w, uint32 h, bool asMask, bool& componentAlpha)
    {
        m_kind = kind;
        componentAlpha = false;
        oracleView.grad = NULL;
        if (kind == SRC_SOLID)
        {
            m_solid = randomArgb(rnd);
            image = cRasterCompImage::makeSolid(m_solid);
            oracleView.solid = true;
            oracleView.solidValue = m_solid;
            oracleView.bits = NULL;
            oracleView.width = 0;
            oracleView.height = 0;
            oracleView.stride = 0;
            oracleView.format = RASTER_COMP_A8R8G8B8;
            oracleView.repeat = RASTER_COMP_REPEAT_NONE;
            return;
        }
        if (kind == SRC_BUFFER)
        {
            RasterCompFormat fmt = FORMATS[rnd.next() % 4];
            m_buffer.make(fmt, 1 + rnd.next() % 70, 1 + rnd.next() % 4, rnd);
            RasterCompRepeat repeat = (RasterCompRepeat)(rnd.next() % 4);
            image = m_buffer.image(repeat);
            componentAlpha = asMask && (fmt == RASTER_COMP_A8R8G8B8) && (rnd.next() & 1);
            image.setComponentAlpha(componentAlpha);
            oracleView.solid = false;
            oracleView.bits = m_buffer.bits();
            oracleView.width = m_buffer.width();
            oracleView.height = m_buffer.height();
            oracleView.stride = m_buffer.stride();
            oracleView.format = fmt;
            oracleView.repeat = repeat;
            return;
        }
        // A gradient: the production image, sampled by the oracle through oracleView.grad.
        RasterGradientStop stops[4];
        for (uint32 i = 0; i < 4; i++)
        {
            stops[i].position = (int32)(i == 0 ? 0 : (i == 3 ? 65536 : rnd.range(1, 65535)));
            stops[i].red = (uint16)rnd.next();
            stops[i].green = (uint16)rnd.next();
            stops[i].blue = (uint16)rnd.next();
            stops[i].alpha = (uint16)rnd.next();
        }
        // Keep the stops sorted by position.
        for (uint32 i = 1; i < 4; i++)
            for (uint32 j = i; j > 0 && stops[j].position < stops[j - 1].position; j--)
            {
                RasterGradientStop t = stops[j];
                stops[j] = stops[j - 1];
                stops[j - 1] = t;
            }
        RasterCompRepeat repeat = (RasterCompRepeat)(rnd.next() % 4);
        switch (rnd.next() % 3)
        {
        case 0:
            image = cRasterCompImage::makeLinearGradient(rnd.range(-(100 << 16), 100 << 16),
                                                         rnd.range(-(100 << 16), 100 << 16),
                                                         rnd.range(-(100 << 16), 100 << 16),
                                                         rnd.range(-(100 << 16), 100 << 16),
                                                         stops, 4, repeat);
            break;
        case 1:
            image = cRasterCompImage::makeRadialGradient(rnd.range(-(30 << 16), 30 << 16),
                                                         rnd.range(-(30 << 16), 30 << 16),
                                                         rnd.range(0, 10 << 16),
                                                         rnd.range(-(30 << 16), 30 << 16),
                                                         rnd.range(-(30 << 16), 30 << 16),
                                                         rnd.range(0, 60 << 16), stops, 4, repeat);
            break;
        default:
            image = cRasterCompImage::makeConicalGradient(rnd.range(-(30 << 16), 30 << 16),
                                                          rnd.range(-(30 << 16), 30 << 16),
                                                          rnd.range(0, 359 << 16), stops, 4, repeat);
            break;
        }
        componentAlpha = asMask && (rnd.next() & 1);
        image.setComponentAlpha(componentAlpha);
        oracleView.solid = false;
        oracleView.bits = NULL;
        oracleView.width = 0;
        oracleView.height = 0;
        oracleView.stride = 0;
        oracleView.format = RASTER_COMP_A8R8G8B8;
        oracleView.repeat = RASTER_COMP_REPEAT_NONE;
        oracleView.grad = &image;
    }

private:
    cSourceCase(const cSourceCase&);
    cSourceCase& operator=(const cSourceCase&);
};

// The pieces of a case: the operation rectangle clipped by the image, then by each clip rectangle.
void makePieces(const cRasterRect& area, const cArray<cRasterRect>& clip, bool hasClip, cArray<cRasterRect>& pieces)
{
    if (hasClip)
    {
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
}

// Checks one case: the production rasterComposite() against the oracle. src may alias the
// destination (selfSource: the same buffer, at the same or another position).
// The tolerance of a random case against the oracle. An exact build matches byte for byte. A
// fast build may contract the same formulas differently here and in the library, so a
// channel may then differ by one level (the destination formats of the cases that reach a
// rounding have one byte per channel).
const uint32 CASE_TOL = fastTolerance(1);

// Whether every byte of two buffers of the same shape is within tol levels.
bool sameWithin(const cBuffer& a, const cBuffer& b, uint32 tol)
{
    if (a.size() != b.size())
        return false;
    for (uint32 i = 0; i < a.size(); i++)
    {
        const uint32 x = a.bits()[i];
        const uint32 y = b.bits()[i];
        if (((x > y) ? (x - y) : (y - x)) > tol)
            return false;
    }
    return true;
}

bool runCase(RasterPictOp op, cBuffer& dst, cRnd& rnd, bool hasClip, uint32 srcKind, uint32 maskKind,
             bool selfSource, bool sameOrigin, uint32& mismatchesOut)
{
    const int32 dstX = rnd.range(-6, (int32)dst.width() + 2);
    const int32 dstY = rnd.range(-3, (int32)dst.height() + 1);
    const uint32 w = 1 + rnd.next() % 70;
    const uint32 h = 1 + rnd.next() % 4;
    const int32 srcX = sameOrigin ? dstX : rnd.range(-8, 8);
    const int32 srcY = sameOrigin ? dstY : rnd.range(-8, 8);
    const int32 maskX = rnd.range(-8, 8);
    const int32 maskY = rnd.range(-8, 8);

    cArray<cRasterRect> clip;
    if (hasClip)
    {
        uint32 n = rnd.next() % 4;
        clip.changeSize(n);
        for (uint32 i = 0; i < n; i++)
        {
            int32 l = rnd.range(-4, (int32)dst.width());
            int32 t = rnd.range(-2, (int32)dst.height());
            clip[i] = cRasterRect(l, t, l + rnd.range(0, 40), t + rnd.range(0, 3));
        }
    }

    // The source: a self source reads the destination buffer itself.
    cSourceCase srcCase;
    bool srcComp = false;
    cRasterCompImage srcImage;
    oImage srcView;
    if (selfSource)
    {
        // The production source is the destination buffer; the oracle reads the working copy.
        srcImage = dst.image(RASTER_COMP_REPEAT_NONE);
        srcView.solid = false;
        srcView.grad = NULL;
        srcView.bits = NULL; // set below from the working copy
        srcView.width = dst.width();
        srcView.height = dst.height();
        srcView.stride = dst.stride();
        srcView.format = dst.format();
        srcView.repeat = RASTER_COMP_REPEAT_NONE;
    }
    else
    {
        srcCase.make(rnd, srcKind, w + 8, h + 4, false, srcComp);
        srcImage = srcCase.image;
        srcView = srcCase.oracleView;
    }

    cSourceCase maskCase;
    bool maskComp = false;
    bool hasMask = (maskKind != 0);
    if (hasMask)
        maskCase.make(rnd, (maskKind == 1) ? SRC_BUFFER : SRC_GRADIENT, w + 8, h + 4, true, maskComp);
    // A gradient is pre-rendered at its own offset, so its oracle view has none.
    const int32 oSrcX = srcX;
    const int32 oSrcY = srcY;
    const int32 oMaskX = maskX;
    const int32 oMaskY = maskY;

    // The reference: a copy of the destination, updated in place.
    cBuffer ref;
    ref.copyFrom(dst);
    oImage refDst;
    refDst.solid = false;
    refDst.bits = ref.bits();
    refDst.width = ref.width();
    refDst.height = ref.height();
    refDst.stride = ref.stride();
    refDst.format = ref.format();
    refDst.repeat = RASTER_COMP_REPEAT_NONE;
    if (selfSource)
        srcView.bits = ref.bits();

    cRasterRect area(dstX, dstY, dstX + (int32)w, dstY + (int32)h);
    if (!area.intersect(cRasterRect(0, 0, (int32)dst.width(), (int32)dst.height())))
    {
        // Nothing is drawn: the production must leave the destination alone too.
        cRasterCompImage d = dst.image(RASTER_COMP_REPEAT_NONE);
        if (hasClip)
            d.setClip(clip.getBuffer(), clip.getSize());
        rasterComposite(op, srcImage, srcX, srcY, hasMask ? &maskCase.image : NULL, maskX, maskY, d,
                        dstX, dstY, w, h);
        return dst.same(ref);
    }

    cArray<cRasterRect> pieces;
    makePieces(area, clip, hasClip, pieces);
    const bool perChannel = hasMask && maskComp && (maskCase.oracleView.format == RASTER_COMP_A8R8G8B8);
    oracleComposite(op, srcView, oSrcX, oSrcY, hasMask ? &maskCase.oracleView : NULL, oMaskX, oMaskY,
                    refDst, dstX, dstY, pieces, perChannel);

    // Production.
    cRasterCompImage d = dst.image(RASTER_COMP_REPEAT_NONE);
    if (hasClip)
        d.setClip(clip.getBuffer(), clip.getSize());
    if (selfSource)
        srcImage = dst.image(RASTER_COMP_REPEAT_NONE);
    rasterComposite(op, srcImage, srcX, srcY, hasMask ? &maskCase.image : NULL, maskX, maskY, d, dstX,
                    dstY, w, h);
    if (!sameWithin(dst, ref, CASE_TOL))
    {
        mismatchesOut++;
        return false;
    }
    return true;
}

// Exhaustive checks of the shortcuts and the opaque table. A 256 x 256 pair of images
// visits every pair (x, y) of byte values once.
uint32 enumerateOpaque(RasterPictOp op, RasterCompFormat dstFormat, cRnd& rnd)
{
    uint32 mismatches = 0;
    for (uint32 c = 0; c < 3; c++)
    {
        cBuffer dst;
        cBuffer src;
        dst.make(dstFormat, 256, 256, rnd);
        src.make(RASTER_COMP_A8R8G8B8, 256, 256, rnd);
        for (uint32 y = 0; y < 256; y++)
            for (uint32 x = 0; x < 256; x++)
            {
                // The destination channel c is x; the source channel c is y. All alphas opaque.
                uint32 other = rnd.next() & 0x00FFFFFF;
                uint32 dv = 0xFF000000u | (x << (8 * c)) | (other & ~(0xFFu << (8 * c)));
                uint32 sv = 0xFF000000u | (y << (8 * c)) | (other & ~(0xFFu << (8 * c)));
                storePixel(dst.row(y), dstFormat, x, dv);
                storePixel(src.row(y), RASTER_COMP_A8R8G8B8, x, sv);
            }
        cBuffer ref;
        ref.copyFrom(dst);
        oImage srcView = { src.bits(), 256, 256, src.stride(), RASTER_COMP_A8R8G8B8, RASTER_COMP_REPEAT_NONE, false, 0 };
        oImage refDst = { ref.bits(), 256, 256, ref.stride(), dstFormat, RASTER_COMP_REPEAT_NONE, false, 0 };
        cArray<cRasterRect> pieces;
        pieces.append(cRasterRect(0, 0, 256, 256));
        oracleComposite(op, srcView, 0, 0, NULL, 0, 0, refDst, 0, 0, pieces, false);
        cRasterCompImage s = src.image(RASTER_COMP_REPEAT_NONE);
        cRasterCompImage d = dst.image(RASTER_COMP_REPEAT_NONE);
        rasterComposite(op, s, 0, 0, NULL, 0, 0, d, 0, 0, 256, 256);
        if (!dst.same(ref))
            mismatches++;
    }
    return mismatches;
}

// Source zero: every destination (dc, da) pair in every channel, with masks of every alpha.
uint32 enumerateSourceZero(RasterPictOp op, cRnd& rnd)
{
    uint32 mismatches = 0;
    for (uint32 c = 0; c < 3; c++)
    {
        for (uint32 maskKind = 0; maskKind < 2; maskKind++)
        {
            cBuffer dst;
            cBuffer src;
            cBuffer mask;
            dst.make(RASTER_COMP_A8R8G8B8, 256, 256, rnd);
            src.make(RASTER_COMP_A8R8G8B8, 256, 256, rnd);
            mask.make(RASTER_COMP_A8R8G8B8, 256, 256, rnd);
            for (uint32 y = 0; y < 256; y++)
                for (uint32 x = 0; x < 256; x++)
                {
                    uint32 other = rnd.next() & 0x00FFFFFF;
                    uint32 dv = (y << 24) | (x << (8 * c)) | (other & ~(0xFFu << (8 * c)));
                    storePixel(dst.row(y), RASTER_COMP_A8R8G8B8, x, dv);
                    storePixel(src.row(y), RASTER_COMP_A8R8G8B8, x, 0);
                    // The mask: alpha y (non component), or every channel of x, y (component).
                    uint32 mv = (maskKind == 0) ? ((y << 24) | (rnd.next() & 0xFFFFFF))
                                                : ((x << 24) | (y << 16) | (rnd.next() & 0xFFFF));
                    storePixel(mask.row(y), RASTER_COMP_A8R8G8B8, x, mv);
                }
            cBuffer ref;
            ref.copyFrom(dst);
            cRasterCompImage s = src.image(RASTER_COMP_REPEAT_NONE);
            cRasterCompImage m = mask.image(RASTER_COMP_REPEAT_NONE);
            m.setComponentAlpha(maskKind == 1);
            oImage srcView = { src.bits(), 256, 256, src.stride(), RASTER_COMP_A8R8G8B8, RASTER_COMP_REPEAT_NONE, false, 0 };
            oImage maskView = { mask.bits(), 256, 256, mask.stride(), RASTER_COMP_A8R8G8B8, RASTER_COMP_REPEAT_NONE, false, 0 };
            oImage refDst = { ref.bits(), 256, 256, ref.stride(), RASTER_COMP_A8R8G8B8, RASTER_COMP_REPEAT_NONE, false, 0 };
            cArray<cRasterRect> pieces;
            pieces.append(cRasterRect(0, 0, 256, 256));
            oracleComposite(op, srcView, 0, 0, &maskView, 0, 0, refDst, 0, 0, pieces, maskKind == 1);
            cBuffer out;
            out.copyFrom(dst);
            cRasterCompImage d = out.image(RASTER_COMP_REPEAT_NONE);
            rasterComposite(op, s, 0, 0, &m, 0, 0, d, 0, 0, 256, 256);
            if (!out.same(ref))
                mismatches++;
        }
    }
    return mismatches;
}

// Destination zero: every source (sp, sa) pair in every channel, with masks.
uint32 enumerateDestinationZero(RasterPictOp op, cRnd& rnd)
{
    uint32 mismatches = 0;
    for (uint32 c = 0; c < 3; c++)
    {
        for (uint32 maskKind = 0; maskKind < 2; maskKind++)
        {
            cBuffer dst;
            cBuffer src;
            cBuffer mask;
            dst.make(RASTER_COMP_A8R8G8B8, 256, 256, rnd);
            src.make(RASTER_COMP_A8R8G8B8, 256, 256, rnd);
            mask.make(RASTER_COMP_A8R8G8B8, 256, 256, rnd);
            for (uint32 y = 0; y < 256; y++)
                for (uint32 x = 0; x < 256; x++)
                {
                    storePixel(dst.row(y), RASTER_COMP_A8R8G8B8, x, 0);
                    uint32 other = rnd.next() & 0x00FFFFFF;
                    uint32 sv = (y << 24) | (x << (8 * c)) | (other & ~(0xFFu << (8 * c)));
                    storePixel(src.row(y), RASTER_COMP_A8R8G8B8, x, sv);
                    uint32 mv = (maskKind == 0) ? ((y << 24) | (rnd.next() & 0xFFFFFF))
                                                : ((x << 24) | (y << 16) | (rnd.next() & 0xFFFF));
                    storePixel(mask.row(y), RASTER_COMP_A8R8G8B8, x, mv);
                }
            cBuffer ref;
            ref.copyFrom(dst);
            cRasterCompImage s = src.image(RASTER_COMP_REPEAT_NONE);
            cRasterCompImage m = mask.image(RASTER_COMP_REPEAT_NONE);
            m.setComponentAlpha(maskKind == 1);
            oImage srcView = { src.bits(), 256, 256, src.stride(), RASTER_COMP_A8R8G8B8, RASTER_COMP_REPEAT_NONE, false, 0 };
            oImage maskView = { mask.bits(), 256, 256, mask.stride(), RASTER_COMP_A8R8G8B8, RASTER_COMP_REPEAT_NONE, false, 0 };
            oImage refDst = { ref.bits(), 256, 256, ref.stride(), RASTER_COMP_A8R8G8B8, RASTER_COMP_REPEAT_NONE, false, 0 };
            cArray<cRasterRect> pieces;
            pieces.append(cRasterRect(0, 0, 256, 256));
            oracleComposite(op, srcView, 0, 0, &maskView, 0, 0, refDst, 0, 0, pieces, maskKind == 1);
            cBuffer out;
            out.copyFrom(dst);
            cRasterCompImage d = out.image(RASTER_COMP_REPEAT_NONE);
            rasterComposite(op, s, 0, 0, &m, 0, 0, d, 0, 0, 256, 256);
            if (!out.same(ref))
                mismatches++;
        }
    }
    return mismatches;
}

class cTestRasterBlendFast : public cTestObject
{
public:
    virtual void test()
    {
        const RasterSimdLevel original = rasterKernels().level();
        uint32 cases = 0;
        uint32 mismatches = 0;
        uint32 levelsTested = 0;
        for (uint32 l = 0; l < LEVEL_COUNT; l++)
        {
            if (!rasterKernelsForce(LEVELS[l]))
                continue;
            levelsTested++;
            cRnd rnd(0x5EED0 + l);
            for (uint32 b = 0; b < BLEND_COUNT; b++)
            {
                const RasterPictOp op = BLEND_OPS[b];
                // Random cases: every destination format, every kind of source and mask, clips,
                // a self source at the same and at another position.
                for (uint32 iter = 0; iter < 400; iter++)
                {
                    cBuffer dst;
                    RasterCompFormat fmt = FORMATS[rnd.next() % 4];
                    dst.make(fmt, 1 + rnd.next() % 70, 1 + rnd.next() % 4, rnd);
                    uint32 srcKind = rnd.next() % 3;
                    uint32 maskKind = rnd.next() % 3;
                    bool clip = (rnd.next() % 3) == 0;
                    bool self = (rnd.next() % 8) == 0;
                    bool same = self && (rnd.next() & 1);
                    runCase(op, dst, rnd, clip, srcKind, maskKind, self, same, mismatches);
                    cases++;
                }
                // One large image, opaque-biased, so the opaque table and the shortcuts run in bulk.
                cBuffer big;
                big.make(RASTER_COMP_A8R8G8B8, 512, 384, rnd);
                cBuffer bigSrc;
                bigSrc.make(RASTER_COMP_A8R8G8B8, 512, 384, rnd);
                cBuffer before;
                before.copyFrom(big);
                cRasterCompImage s = bigSrc.image(RASTER_COMP_REPEAT_NONE);
                cRasterCompImage d = big.image(RASTER_COMP_REPEAT_NONE);
#if !VISION_FAST_MATH
                // The oracle comparison is exact-build only: a fast build may contract the same
                // formulas differently in the test and in the library (and approximates the product).
                cBuffer ref;
                ref.copyFrom(big);
                oImage srcView = { bigSrc.bits(), 512, 384, bigSrc.stride(), RASTER_COMP_A8R8G8B8, RASTER_COMP_REPEAT_NONE, false, 0 };
                oImage refDst = { ref.bits(), 512, 384, ref.stride(), RASTER_COMP_A8R8G8B8, RASTER_COMP_REPEAT_NONE, false, 0 };
                cArray<cRasterRect> pieces;
                pieces.append(cRasterRect(0, 0, 512, 384));
                oracleComposite(op, srcView, 0, 0, NULL, 0, 0, refDst, 0, 0, pieces, false);
#endif
                rasterComposite(op, s, 0, 0, NULL, 0, 0, d, 0, 0, 512, 384);
                cases++;
#if !VISION_FAST_MATH
                if (!big.same(ref))
                {
                    mismatches++;
                    cout << "rasterBlendFast: large image mismatch, op " << (uint32)op << " level " << l << endl;
                }
#endif
                // The same image pixel by pixel through the public rasterCompositePixel().
                cBuffer perPixel;
                perPixel.copyFrom(before);
                for (uint32 y = 0; y < 384; y++)
                    for (uint32 x = 0; x < 512; x++)
                    {
                        const uint8* sr = bigSrc.row(y) + 4 * (int64)x;
                        const uint8* dr = before.row(y) + 4 * (int64)x;
                        const uint32 sv = (uint32)sr[0] | ((uint32)sr[1] << 8) | ((uint32)sr[2] << 16) | ((uint32)sr[3] << 24);
                        const uint32 dv = (uint32)dr[0] | ((uint32)dr[1] << 8) | ((uint32)dr[2] << 16) | ((uint32)dr[3] << 24);
                        storePixel(perPixel.row(y), RASTER_COMP_A8R8G8B8, x, rasterCompositePixel(op, sv, false, 0, false, dv));
                    }
                if (!big.same(perPixel))
                {
                    mismatches++;
                    cout << "rasterBlendFast: large image differs from rasterCompositePixel, op " << (uint32)op << " level " << l << endl;
                }
            }

            // The exhaustive checks, for every separable mode and every shortcut.
            uint32 exhaustive = 0;
            for (uint32 b = 0; b < BLEND_COUNT; b++)
            {
                const RasterPictOp op = BLEND_OPS[b];
                if (op >= RASTER_PICT_HSL_HUE)
                    continue;
                exhaustive += enumerateOpaque(op, RASTER_COMP_A8R8G8B8, rnd);
                exhaustive += enumerateOpaque(op, RASTER_COMP_X8R8G8B8, rnd);
                exhaustive += enumerateSourceZero(op, rnd);
                exhaustive += enumerateDestinationZero(op, rnd);
                cases += 4 * 3;
            }
            if (exhaustive != 0)
                cout << "rasterBlendFast: " << exhaustive << " exhaustive mismatches at level " << l << endl;
            mismatches += exhaustive;
        }
        rasterKernelsForce(original);
        cout << "rasterBlendFast: " << cases << " cases on " << levelsTested << " kernel level(s), "
             << mismatches << " mismatches" << endl;
        TESTS_ASSERT(levelsTested >= 1);
        TESTS_ASSERT(mismatches == 0);
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterBlendFast g_globalTestRasterBlendFast;

} // namespace
