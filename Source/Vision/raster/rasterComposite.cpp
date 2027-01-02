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
 * Parts of this file follow pixman 0.40, which is MIT licensed: stopLevel(), gradientColor() and
 * linearWalk() are written after its gradient walker (pixman-gradient-walker.c) and its linear
 * gradient scanline (pixman-linear-gradient.c). The copyright notices of those files:
 *
 * Copyright (c) 2000 SuSE, Inc.
 * Copyright (c) 2007 Red Hat, Inc.
 * Copyright (c) 2000 Keith Packard, member of The XFree86 Project, Inc.
 *             2005 Lars Knoll & Zack Rusin, Trolltech
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the next
 * paragraph) shall be included in all copies or substantial portions of the
 * Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */


/*
 * rasterComposite.cpp
 *
 * Porter-Duff compositing. The formulas are those of
 * rasterComposite.h. The engine works on rows of each clip piece:
 *
 *  1. The source and the mask rows are obtained as 0xAARRGGBB values: in place for a
 *     plain A8R8G8B8 buffer whose pixels lie inside it, else sampled pixel by pixel
 *     through sampleAt() (origin offsets, repeat modes, transforms, filters and
 *     gradients). A solid source is a constant row.
 *  2. The destination row is combined in place for an A8R8G8B8 buffer, else gathered
 *     in its own format (an X8R8G8B8 alpha is 0xFF, an A1 pixel is 0x00 or 0xFF).
 *  3. The row kernels of internal/rasterKernels.h (the table chosen at start-up)
 *     combine the row with the reference's integer macros. The Porter-Duff operators
 *     are the same arithmetic as rasterCompositePixel().
 *  4. A gathered row is written back in the destination format. An A1 destination
 *     keeps bit (x & 7) of byte (x >> 3), set when the result alpha is >= 0x80.
 *
 * The blend modes are composed row by row too (blendRow), with exact shortcuts. A
 * source or mask that overlaps the destination other than at the same position uses
 * the per-pixel loop (compositePixelwise), which visits the pixels in the reference
 * order. A source or mask at the same position as the destination is read a row at a
 * time before the row is written.
 *
 * The clip list is applied per rectangle: the operation rectangle is clipped by the
 * image bounds, then each clip rectangle is intersected with it.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/internal/rasterKernels.h"
#include "Vision/raster/internal/rasterGradient.h"

// The exact build: the blend modes and gradients must round the same way everywhere
// (CMakeLists.txt sets the matching option for the other compilers). VISION_FAST_MATH
// builds contract freely.
#if defined(_MSC_VER) && !VISION_FAST_MATH
#pragma fp_contract(off)
#endif

namespace {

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
    if (!mapCoordinate(y, img.getHeight(), img.getRepeatY(), iy))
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

// The unit-interval accessors of the blend formulas. The reference one is the formula as
// written: v / 255.0 for a byte and a / b for a divisor. The fast one (blendRow) reads v / 255.0
// from a table filled with the same expression, and skips a division by exactly 1.0, which
// is the identity in IEEE arithmetic. Both give the same bits.
struct cReferenceUnit
{
    double unit(uint32 v) const { return (double)v / 255.0; }
    double divide(double x, double d) const { return x / d; }
};

struct cFastUnit
{
    const double* units; // units[v] = (double)v / 255.0 for v = 0..255
    double unit(uint32 v) const { return units[v]; }
    double divide(double x, double d) const { return (d == 1.0) ? x : x / d; }
};

// The blend modes of combineBlend() (defined after the Porter-Duff block).
template <class U>
uint32 combineBlend(RasterPictOp op, const uint32* sp, const uint32* sa, const uint32* dc, uint32 da,
                    const U& u);

// The whole pixel: masks, then the four channels. 'mask' is the mask pixel (only
// read when hasMask). perChannel selects a component-alpha mask. The Porter-Duff
// operators are computed by rasterKernelCombinePixel(), the arithmetic of the row
// kernels; the blend modes are computed here, by the same formula for any unit accessor.
template <class U>
uint32 combineT(RasterPictOp op, uint32 s, uint32 d, bool hasMask, uint32 mask, bool perChannel,
                const U& u)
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
    return combineBlend(op, sp, sa, dc, da, u);
}

uint32 combine(RasterPictOp op, uint32 s, uint32 d, bool hasMask, uint32 mask, bool perChannel)
{
    return combineT(op, s, d, hasMask, mask, perChannel, cReferenceUnit());
}

////////////////////////////////////////////////////////////////////////////
// Blend modes. The W3C compositing and blending formulas in premultiplied form. For
// a colour channel with source alpha as, destination alpha ad, premultiplied source
// sp and destination dc (in 0..1), with cs = sp/as and cb = dc/ad the unpremultiplied
// colours, the result is
//     sp*(1-ad) + dc*(1-as) + as*ad*B(cb, cs)
// The alpha channel is the Over alpha. The separable modes use the channel's own
// alpha; the non-separable ones (hue, saturation, colour, luminosity) need all three
// colours and use the alpha of the pixel's source. Computed in double; the result
// is rounded to the nearest 8-bit step.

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

// The channels of a pixel are blue, green, red (see channelOf()), so the weight of red is the last.
double lumD(const double* c)
{
    return 0.11 * c[0] + 0.59 * c[1] + 0.3 * c[2];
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
// u supplies the byte-to-unit values and the divisions (see cReferenceUnit).
template <class U>
uint32 combineBlend(RasterPictOp op, const uint32* sp, const uint32* sa, const uint32* dc, uint32 da,
                    const U& u)
{
    const double ad = u.unit(da);
    const double as3 = u.unit(sa[3]);
    const bool separable = (op < RASTER_PICT_HSL_HUE);
    double colour[3] = { 0.0, 0.0, 0.0 };
    if (!separable)
    {
        double cs[3];
        double cb[3];
        for (int i = 0; i < 3; i++)
        {
            cs[i] = (as3 > 0.0) ? clampUnit(u.divide(u.unit(sp[i]), as3)) : 0.0;
            cb[i] = (ad > 0.0) ? clampUnit(u.divide(u.unit(dc[i]), ad)) : 0.0;
        }
        nonSeparableBlend(op, cb, cs, colour);
    }
    uint32 result = toByte(as3 + ad - as3 * ad) << 24;
    for (uint32 c = 0; c < 3; c++)
    {
        const double as = separable ? u.unit(sa[c]) : as3;
        double b = colour[c];
        if (separable)
        {
            const double cs = (as > 0.0) ? clampUnit(u.divide(u.unit(sp[c]), as)) : 0.0;
            const double cb = (ad > 0.0) ? clampUnit(u.divide(u.unit(dc[c]), ad)) : 0.0;
            b = separableBlend(op, cb, cs);
        }
        const double v = u.unit(sp[c]) * (1.0 - ad) + u.unit(dc[c]) * (1.0 - as) + as * ad * b;
        result |= toByte(v) << (8 * c);
    }
    return result;
}

////////////////////////////////////////////////////////////////////////////
// Blend rows. blendRow() gives the values combine() gives for a row, with three exact
// shortcuts (each one is enumerated by tests/test_rasterBlendFast.cpp):
//  - a source pixel of 0 leaves the destination unchanged: its masked source and source
//    alpha are 0, so each channel is dc/255 (that is dc) and the alpha is da, in any mode.
//  - a destination pixel of 0 gives the source term in any mode: with dc = 0 and da = 0
//    every term that has ad vanishes, so each colour channel is sp/255 (that is sp) and the
//    alpha is as3 (the masked source alpha).
//  - an opaque pixel (da == 255 and sa == 255 in all four channels) has as = ad = 1, so
//    each separable colour channel is B(dc/255, sp/255): a function of two bytes. Those
//    values are a 256 x 256 table built with the same separableBlend() and toByte().
//    The table is built once a call has seen enough opaque pixels.

// The opaque pixels a call must see before its blend table is built.
const uint64 BLEND_TABLE_MIN_OPAQUE = 16384;

struct cBlendState
{
    RasterPictOp op;
    uint64 opaqueSeen;
    bool tableReady;
    double units[256]; // units[v] = (double)v / 255.0, the reference value of a byte
    cArray<uint8> table;
};

// The mask value of channel c: 255 without a mask, the channel of a component mask, else the alpha.
inline uint32 maskOf(bool hasMask, uint32 m, bool perChannel, uint32 c)
{
    if (!hasMask)
        return 255;
    return perChannel ? channelOf(m, c) : channelOf(m, 3);
}

// The source term of combine() for a destination of 0: the masked source channels.
uint32 sourceTerm(uint32 s, bool hasMask, uint32 m, bool perChannel)
{
    uint32 out = 0;
    for (uint32 c = 0; c < 4; c++)
        out |= rasterMulUn8(channelOf(s, c), maskOf(hasMask, m, perChannel, c)) << (8 * c);
    return out;
}

// tab[dc * 256 + sp] = toByte(B(dc/255, sp/255)) for a separable mode, as combineBlend()
// with as = ad = 1 (cb = dc/255 / 1.0 and cs = sp/255 / 1.0, both clamped).
void buildOpaqueBlendTable(RasterPictOp op, cArray<uint8>& tab)
{
    tab.changeSize(256 * 256);
    for (uint32 dc = 0; dc < 256; dc++)
    {
        for (uint32 sp = 0; sp < 256; sp++)
        {
            const double cb = clampUnit((double)dc / 255.0 / 1.0);
            const double cs = clampUnit((double)sp / 255.0 / 1.0);
            tab[dc * 256 + sp] = (uint8)toByte(separableBlend(op, cb, cs));
        }
    }
}

// d[i] = combine(op, s[i], d[i], mask, perChannel) for a row of n pixels. m may be NULL.
void blendRow(cBlendState& st, uint32* d, const uint32* s, const uint32* m, bool perChannel, uint32 n)
{
    const RasterPictOp op = st.op;
    const bool separable = (op < RASTER_PICT_HSL_HUE);
    const bool hasMask = (m != NULL);
    for (uint32 i = 0; i < n; i++)
    {
        const uint32 sv = s[i];
        const uint32 dv = d[i];
        const uint32 mv = hasMask ? m[i] : 0;
        if (sv == 0)
            continue;
        if (dv == 0)
        {
            d[i] = sourceTerm(sv, hasMask, mv, perChannel);
            continue;
        }
        if (separable && (channelOf(dv, 3) == 255))
        {
            const uint32 sa0 = channelOf(sv, 3);
            bool opaque = true;
            uint32 sp[4];
            for (uint32 c = 0; c < 4; c++)
            {
                const uint32 mc = maskOf(hasMask, mv, perChannel, c);
                if (rasterMulUn8(sa0, mc) != 255)
                    opaque = false;
                sp[c] = rasterMulUn8(channelOf(sv, c), mc);
            }
            if (opaque)
            {
                if (!st.tableReady)
                {
                    st.opaqueSeen++;
                    if (st.opaqueSeen >= BLEND_TABLE_MIN_OPAQUE)
                    {
                        buildOpaqueBlendTable(op, st.table);
                        st.tableReady = true;
                    }
                }
                if (st.tableReady)
                {
                    const uint8* tab = st.table.getBuffer();
                    uint32 out = 0xFF000000u;
                    for (uint32 c = 0; c < 3; c++)
                        out |= (uint32)tab[channelOf(dv, c) * 256 + sp[c]] << (8 * c);
                    d[i] = out;
                    continue;
                }
            }
        }
        d[i] = combineT(op, sv, dv, hasMask, mv, perChannel, cFastUnit{ st.units });
    }
}

////////////////////////////////////////////////////////////////////////////
// Transforms, filters and gradients. The rules are in rasterComposite.h.

const int64 FIX_ONE = 65536;

// Square root of the soft light blend: the 80-step Newton iteration, which
// rasterGradientSqrt() returns with the same bits in fewer steps.
double sqrtD(double v)
{
    return rasterGradientSqrt(v);
}

// The square root and arc tangent of the gradient samplers: the exact helpers, or with
// VISION_FAST_MATH the approximations of rasterFastMath.h. The row path takes the square
// roots from the kernel table instead, with the same values.
double gradientSqrt(double v)
{
#if VISION_FAST_MATH
    return rasterGradientSqrtFast(v);
#else
    return rasterGradientSqrt(v);
#endif
}

double gradientAtan2(double y, double x)
{
#if VISION_FAST_MATH
    return rasterGradientAtan2Fast(y, x);
#else
    return rasterGradientAtan2(y, x);
#endif
}

// Maps a gradient parameter t (16.16) through the repeat mode. False: transparent.
bool gradientRepeat(const cRasterCompImage& img, int64& t)
{
    switch (img.getRepeat())
    {
    case RASTER_COMP_REPEAT_NONE:
        return (t >= 0) && (t <= FIX_ONE);
    case RASTER_COMP_REPEAT_PAD:
        if (t < 0)
        {
            t = 0;
            return img.isGradientExtendedBefore();
        }
        if (t > FIX_ONE)
        {
            t = FIX_ONE;
            return img.isGradientExtendedAfter();
        }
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
    // Inside the picture none of the four neighbours needs repeat handling.
    uint32 p00, p10, p01, p11;
    if (ix >= 0 && iy >= 0 && ix + 1 < img.getWidth() && iy + 1 < img.getHeight())
    {
        const uint32 x = (uint32)ix, y = (uint32)iy;
        p00 = readImage(img, x, y);
        p10 = readImage(img, x + 1, y);
        p01 = readImage(img, x, y + 1);
        p11 = readImage(img, x + 1, y + 1);
    }
    else
    {
        p00 = fetch(img, ix, iy);
        p10 = fetch(img, ix + 1, iy);
        p01 = fetch(img, ix, iy + 1);
        p11 = fetch(img, ix + 1, iy + 1);
    }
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
        if (!gradientRepeat(img, t))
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
                double sq = gradientSqrt(disc);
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
            if (!gradientRepeat(img, t))
                continue;
            return gradientColor(stops, t, repeat);
        }
        return 0;
    }

    // CONICAL: the counter-clockwise angle of (p - c) on the screen in turns, minus the
    // start angle, modulo one turn. Y grows downwards, so the y difference is negated.
    const double PI = 3.14159265358979323846;
    double ang = gradientAtan2(-(py - g[1] * scale), px - g[0] * scale) / (2.0 * PI);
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

////////////////////////////////////////////////////////////////////////////
// Gradient rows. gradientRow() gives the n values sampleAt() gives at (sx + i, sy),
// with the same arithmetic. Three things make it faster, none of them changes a bit:
//  - a colour table of gradientColor(stops, t, repeat) for t = 0..65536, built by calling it
//    (see buildGradientTable). Every repeated parameter is in that range, so the table
//    is indexed by it directly.
//  - a linear gradient takes the walk of its span once per row (linearWalk), not per pixel.
//  - radial and conical sums use the same double expressions as gradientSample(), with
//    the loop-invariant ones computed once. The radial square roots of a block of pixels
//    run together in the kernel table (gradientSqrtRow), and the conical angle is
//    gradientAtan2 of rasterGradient.cpp.

const uint32 GRADIENT_TABLE_SIZE = (uint32)FIX_ONE + 1;

// The colour of a gradient at t, already mapped by the repeat mode (0..65536).
inline uint32 gradientColourAt(const cRasterCompImage& img, int64 t, const uint32* table)
{
    if (table != NULL)
        return table[(uint32)t];
    return gradientColor(img.getStops(), t, img.getRepeat());
}

// The table of gradientColor() for every t of the parameter range. The stops are not empty.
void buildGradientTable(const cRasterCompImage& img, cArray<uint32>& table)
{
    const cArray<RasterGradientStop>& stops = img.getStops();
    table.changeSize(GRADIENT_TABLE_SIZE);
    for (int64 t = 0; t <= FIX_ONE; t++)
        table[(uint32)t] = gradientColor(stops, t, img.getRepeat());
}

// A gradient source of a call covering at least this many pixels gets its colour table; a
// smaller call samples through gradientColor() directly (the same values, no table build).
const uint64 GRADIENT_TABLE_MIN_PIXELS = 40000;

// The colour table of a gradient image when the call covers enough pixels, else NULL.
const uint32* gradientTableFor(const cRasterCompImage& img, uint64 pixels, cArray<uint32>& table)
{
    if (img.isSolid() || (img.getGradient() == RASTER_COMP_GRADIENT_NONE) ||
        (img.getStops().getSize() == 0) || (pixels < GRADIENT_TABLE_MIN_PIXELS))
        return NULL;
    buildGradientTable(img, table);
    return table.getBuffer();
}

// The radial constants of gradientSample(), computed with the same expressions.
struct cRadialConst
{
    double c1x, c1y, r1, cdx, cdy, dr, A;
};

cRadialConst radialConst(const int32* g)
{
    const double scale = 1.0 / FIX_ONE;
    cRadialConst k;
    double c1x = g[0] * scale, c1y = g[1] * scale, r1 = g[2] * scale;
    double c2x = g[3] * scale, c2y = g[4] * scale, r2 = g[5] * scale;
    double cdx = c2x - c1x, cdy = c2y - c1y, dr = r2 - r1;
    k.c1x = c1x;
    k.c1y = c1y;
    k.r1 = r1;
    k.cdx = cdx;
    k.cdy = cdy;
    k.dr = dr;
    k.A = cdx * cdx + cdy * cdy - dr * dr;
    return k;
}

// A radial pixel after the quadratic of its roots: the kind, and the coefficients A, B, C.
enum RadialKind
{
    RADIAL_NONE,
    RADIAL_LINEAR,
    RADIAL_QUADRATIC
};

struct cRadialPixel
{
    RadialKind kind;
    double A, B, C;
};

// The quadratic of the gradient-space point (px, py) (the expressions of gradientSample()).
// For a quadratic pixel, the discriminant is returned in disc: its square root is the
// next step, taken for the whole block by the kernel table.
inline void radialQuadratic(const cRadialConst& k, double px, double py, cRadialPixel& p, double& disc)
{
    double pdx = px - k.c1x, pdy = py - k.c1y;
    double A = k.A;
    double B = pdx * k.cdx + pdy * k.cdy + k.r1 * k.dr;
    double C = pdx * pdx + pdy * pdy - k.r1 * k.r1;
    p.A = A;
    p.B = B;
    p.C = C;
    disc = 0.0;
    p.kind = RADIAL_NONE;
    if ((A < 1e-12) && (A > -1e-12))
    {
        p.kind = RADIAL_LINEAR;
        return;
    }
    disc = B * B - A * C;
    if (disc >= 0.0)
        p.kind = RADIAL_QUADRATIC;
    else
        disc = 0.0;
}

// The radial colour of a pixel, from its quadratic and sq = the square root of its
// discriminant (for a quadratic pixel). The roots are tried in the order of gradientSample().
uint32 radialColour(const cRasterCompImage& img, const cRadialConst& k, const cRadialPixel& p, double sq,
                    const uint32* table)
{
    double s[2];
    int roots = 0;
    if (p.kind == RADIAL_LINEAR)
    {
        if (p.B != 0.0)
            s[roots++] = p.C / (2.0 * p.B);
    }
    else if (p.kind == RADIAL_QUADRATIC)
    {
        s[roots++] = (p.B + sq) / p.A;
        s[roots++] = (p.B - sq) / p.A;
        if (s[0] < s[1])
        {
            double tmp = s[0];
            s[0] = s[1];
            s[1] = tmp;
        }
    }
    for (int i = 0; i < roots; i++)
    {
        if (k.r1 + s[i] * k.dr < 0.0)
            continue;
        int64 t = (int64)(s[i] * FIX_ONE);
        if ((double)t > s[i] * FIX_ONE)
            t--;
        if (!gradientRepeat(img, t))
            continue;
        return gradientColourAt(img, t, table);
    }
    return 0;
}

// The conical colour at the gradient-space point (px, py), as gradientSample() gives it.
// cx, cy and start are its per-call constants.
uint32 conicalColourAt(const cRasterCompImage& img, double px, double py, double cx, double cy,
                       double start, const uint32* table)
{
    const double PI = 3.14159265358979323846;
    double ang = gradientAtan2(-(py - cy), px - cx) / (2.0 * PI);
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
    return gradientColourAt(img, t, table);
}

// The n values of a gradient source (not solid) at (sx + i, sy), as sampleAt() gives them.
void gradientRow(const cRasterCompImage& img, int64 sx, int64 sy, uint32 n, const uint32* table,
                 uint32* out)
{
    if (n == 0)
        return;
    if (img.isSingular() || (img.getStops().getSize() == 0))
    {
        for (uint32 i = 0; i < n; i++)
            out[i] = 0;
        return;
    }
    const bool hasTransform = img.hasTransform();
    const RasterTransform& T = img.getTransform();
    const int32* g = img.getGeometry();
    const double scale = 1.0 / FIX_ONE;

    if (img.getGradient() == RASTER_COMP_GRADIENT_LINEAR)
    {
        // sx is the first pixel of the span, the spanX of sampleAt(): the walk is taken there once, and
        // pixel i of the row has the step i. A transform that is not affine with W == 1 samples per pixel.
        const bool affine = !hasTransform || (T.m[2][0] == 0 && T.m[2][1] == 0 && T.m[2][2] == FIX_ONE);
        if (!affine)
        {
            for (uint32 i = 0; i < n; i++)
                out[i] = sampleAt(img, sx + (int64)i, sy, sx);
            return;
        }
        int64 fx = (sx << 16) + FIX_ONE / 2;
        int64 fy = (sy << 16) + FIX_ONE / 2;
        int64 unitX = FIX_ONE;
        int64 unitY = 0;
        if (hasTransform)
        {
            transformPoint(T, fx, fy, fx, fy);
            unitX = T.m[0][0];
            unitY = T.m[1][0];
        }
        const cLinearWalk w = linearWalk(g, fx, fy, unitX, unitY);
        for (uint32 i = 0; i < n; i++)
        {
            int64 t = w.t0 + (int64)(w.inc * (double)i);
            out[i] = gradientRepeat(img, t) ? gradientColourAt(img, t, table) : 0;
        }
        return;
    }

    if (img.getGradient() == RASTER_COMP_GRADIENT_RADIAL)
    {
        // Blocks of pixels: the quadratics first, then the square roots of their discriminants
        // together (gradientSqrtRow of the kernel table, the values of gradientSqrt()), then the
        // roots and colours. Each pixel gets the bits of the one-pixel expressions.
        const cRadialConst k = radialConst(g);
        const cRasterKernels& kernels = rasterKernels();
        const uint32 BLOCK = 64;
        cRadialPixel pix[BLOCK];
        double disc[BLOCK];
        for (uint32 base = 0; base < n; base += BLOCK)
        {
            const uint32 m = (n - base < BLOCK) ? (n - base) : BLOCK;
            for (uint32 j = 0; j < m; j++)
            {
                uint32 i = base + j;
                int64 fx = ((sx + (int64)i) << 16) + FIX_ONE / 2;
                int64 fy = (sy << 16) + FIX_ONE / 2;
                pix[j].kind = RADIAL_NONE;
                pix[j].A = pix[j].B = pix[j].C = 0.0;
                disc[j] = 0.0;
                if (hasTransform && !transformPoint(T, fx, fy, fx, fy))
                {
                    out[i] = 0;
                    continue;
                }
                double px = fx * scale;
                double py = fy * scale;
                radialQuadratic(k, px, py, pix[j], disc[j]);
            }
            kernels.gradientSqrtRow(disc, m);
            for (uint32 j = 0; j < m; j++)
            {
                uint32 i = base + j;
                // A pixel without a quadratic (or outside the transform) has no roots: 0.
                out[i] = radialColour(img, k, pix[j], disc[j], table);
            }
        }
        return;
    }

    // CONICAL
    const double cx = g[0] * scale;
    const double cy = g[1] * scale;
    const double start = (double)g[2] * scale / 360.0;
    for (uint32 i = 0; i < n; i++)
    {
        int64 fx = ((sx + (int64)i) << 16) + FIX_ONE / 2;
        int64 fy = (sy << 16) + FIX_ONE / 2;
        if (hasTransform && !transformPoint(T, fx, fy, fx, fy))
        {
            out[i] = 0;
            continue;
        }
        double px = fx * scale;
        double py = fy * scale;
        out[i] = conicalColourAt(img, px, py, cx, cy, start, table);
    }
}

} // namespace

////////////////////////////////////////////////////////////////////////////
// cRasterCompImage

cRasterCompImage::cRasterCompImage() :
    m_solid(false),
    m_componentAlpha(false),
    m_hasClip(false),
    m_hasTransform(false),
    m_singular(false),
    m_bits(NULL),
    m_width(0),
    m_height(0),
    m_stride(0),
    m_solidValue(0),
    m_format(RASTER_COMP_A8R8G8B8),
    m_repeat(RASTER_COMP_REPEAT_NONE),
    m_repeatY(RASTER_COMP_REPEAT_NONE),
    m_filter(RASTER_COMP_FILTER_NEAREST),
    m_gradient(RASTER_COMP_GRADIENT_NONE),
    m_extendBefore(true),
    m_extendAfter(true)
{
    for (uint32 i = 0; i < 6; i++)
        m_geom[i] = 0;
    for (uint32 r = 0; r < 3; r++)
        for (uint32 c = 0; c < 3; c++)
            m_transform.m[r][c] = (r == c) ? FIX_ONE : 0;
}

void cRasterCompImage::setStops(const RasterGradientStop* stops, uint32 count)
{
    m_stops.changeSize(count);
    for (uint32 i = 0; i < count; i++)
        m_stops[i] = stops[i];
}

cRasterCompImage cRasterCompImage::makeLinearGradient(int32 x1, int32 y1, int32 x2, int32 y2,
                                                      const RasterGradientStop* stops, uint32 count,
                                                      RasterCompRepeat repeat)
{
    cRasterCompImage img;
    img.m_gradient = RASTER_COMP_GRADIENT_LINEAR;
    img.m_geom[0] = x1;
    img.m_geom[1] = y1;
    img.m_geom[2] = x2;
    img.m_geom[3] = y2;
    img.setStops(stops, count);
    img.m_repeat = repeat;
    return img;
}

cRasterCompImage cRasterCompImage::makeRadialGradient(int32 innerX, int32 innerY, int32 innerRadius,
                                                      int32 outerX, int32 outerY, int32 outerRadius,
                                                      const RasterGradientStop* stops, uint32 count,
                                                      RasterCompRepeat repeat)
{
    cRasterCompImage img;
    img.m_gradient = RASTER_COMP_GRADIENT_RADIAL;
    img.m_geom[0] = innerX;
    img.m_geom[1] = innerY;
    img.m_geom[2] = innerRadius;
    img.m_geom[3] = outerX;
    img.m_geom[4] = outerY;
    img.m_geom[5] = outerRadius;
    img.setStops(stops, count);
    img.m_repeat = repeat;
    return img;
}

cRasterCompImage cRasterCompImage::makeConicalGradient(int32 centerX, int32 centerY, int32 angle,
                                                       const RasterGradientStop* stops, uint32 count,
                                                       RasterCompRepeat repeat)
{
    cRasterCompImage img;
    img.m_gradient = RASTER_COMP_GRADIENT_CONICAL;
    img.m_geom[0] = centerX;
    img.m_geom[1] = centerY;
    img.m_geom[2] = angle;
    img.setStops(stops, count);
    img.m_repeat = repeat;
    return img;
}

void cRasterCompImage::setTransform(const RasterTransform& transform)
{
    double a[3][3];
    for (uint32 r = 0; r < 3; r++)
        for (uint32 c = 0; c < 3; c++)
            a[r][c] = transform.m[r][c];
    double det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
                 a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                 a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    m_transform = transform;
    m_hasTransform = true;
    m_singular = (det == 0.0);
}

cRasterCompImage cRasterCompImage::makeSolid(uint32 argb)
{
    cRasterCompImage img;
    img.m_solid = true;
    img.m_solidValue = argb;
    img.m_repeat = RASTER_COMP_REPEAT_NORMAL;
    return img;
}

cRasterCompImage cRasterCompImage::makeImage(uint8* bits,
                                             uint32 width,
                                             uint32 height,
                                             int32 stride,
                                             RasterCompFormat format,
                                             RasterCompRepeat repeat)
{
    if (((format != RASTER_COMP_A8R8G8B8) && (format != RASTER_COMP_X8R8G8B8) &&
         (format != RASTER_COMP_A8) && (format != RASTER_COMP_A1)) ||
        ((repeat != RASTER_COMP_REPEAT_NONE) && (repeat != RASTER_COMP_REPEAT_NORMAL) &&
         (repeat != RASTER_COMP_REPEAT_PAD) && (repeat != RASTER_COMP_REPEAT_REFLECT)))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    if ((width != 0) && (height != 0) && (bits == NULL))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if ((height > 1) && (stride == 0))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    cRasterCompImage img;
    img.m_bits = bits;
    img.m_width = width;
    img.m_height = height;
    img.m_stride = stride;
    img.m_format = format;
    img.setRepeat(repeat);
    return img;
}

uint32 cRasterCompImage::sampleBuffer(int32 x, int32 y) const
{
    if (m_filter == RASTER_COMP_FILTER_BILINEAR)
        return bilinearSample(*this, (int64)x - FIX_ONE / 2, (int64)y - FIX_ONE / 2);
    return fetch(*this, x >> 16, y >> 16);
}

cRasterCompImage cRasterCompImage::fromSurface(cRasterSurface& surface)
{
    const cRasterFormat& f = surface.getFormat();
    if ((f.bitsPerPixel != 32) || (f.redMask != 0x00FF0000) ||
        (f.greenMask != 0x0000FF00) || (f.blueMask != 0x000000FF))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    RasterCompFormat format = RASTER_COMP_A8R8G8B8;
    if (f.alphaMask == 0)
        format = RASTER_COMP_X8R8G8B8;
    else if (f.alphaMask != 0xFF000000)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    // Row 0 is the first row in memory for a top-down surface, the last one for a
    // bottom-up surface, where the stride is negative.
    uint32 pitch = surface.getBytesPerLine();
    int32 stride = surface.isBottomUp() ? -(int32)pitch : (int32)pitch;
    uint8* bits = NULL;
    if ((surface.getWidth() != 0) && (surface.getHeight() != 0))
        bits = surface.rowPtr(0);

    cRasterCompImage img = makeImage(bits, surface.getWidth(), surface.getHeight(),
                                     stride, format, RASTER_COMP_REPEAT_NONE);
    if (surface.hasClip())
    {
        uint32 count = surface.getClipCount();
        cArray<cRasterRect> rects;
        rects.changeSize(count);
        for (uint32 i = 0; i < count; i++)
            rects[i] = surface.getClipRect(i);
        img.setClip(rects.getBuffer(), count);
    }
    return img;
}

void cRasterCompImage::setClip(const cRasterRect* rects, uint32 count)
{
    m_clip.changeSize(count);
    for (uint32 i = 0; i < count; i++)
        m_clip[i] = rects[i];
    m_hasClip = true;
}

void cRasterCompImage::clearClip()
{
    m_clip.changeSize(0);
    m_hasClip = false;
}

////////////////////////////////////////////////////////////////////////////
// Compositing

uint32 rasterCompositePixel(RasterPictOp op, uint32 s, bool hasMask, uint32 m,
                            bool maskPerChannel, uint32 d)
{
    return combine(op, s, d, hasMask, m, maskPerChannel);
}

namespace {

// The pieces to composite: the clip rectangles intersected with the operation, or the
// operation itself when there is no clip.
void computePieces(const cRasterCompImage& dst, const cRasterRect& area, cArray<cRasterRect>& pieces)
{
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
}

// The per-pixel loop: every destination pixel is sampled, combined and stored in
// order. It is the reference order of the engine, used for the blend modes and for a
// source or mask that overlaps the destination in another way than the same position.
void compositePixelwise(RasterPictOp op,
                        const cRasterCompImage& src, int32 srcX, int32 srcY,
                        const cRasterCompImage* mask, int32 maskX, int32 maskY,
                        cRasterCompImage& dst, int32 dstX, int32 dstY,
                        const cArray<cRasterRect>& pieces)
{
    const bool hasMask = (mask != NULL);
    const bool perChannel = hasMask && mask->isComponentAlpha() &&
                            (mask->getFormat() == RASTER_COMP_A8R8G8B8);
    for (uint32 k = 0; k < pieces.getSize(); k++)
    {
        const cRasterRect part = pieces[k];
        for (int32 y = part.top; y < part.bottom; y++)
        {
            for (int32 x = part.left; x < part.right; x++)
            {
                int64 sx = (int64)x - dstX + srcX;
                int64 sy = (int64)y - dstY + srcY;
                uint32 s = sampleAt(src, sx, sy, (int64)part.left - dstX + srcX);
                uint32 m = 0;
                if (hasMask)
                {
                    int64 mx = (int64)x - dstX + maskX;
                    int64 my = (int64)y - dstY + maskY;
                    m = sampleAt(*mask, mx, my, (int64)part.left - dstX + maskX);
                }
                uint32 d = readImage(dst, (uint32)x, (uint32)y);
                writePixel(dst, (uint32)x, (uint32)y,
                           combine(op, s, d, hasMask, m, perChannel));
            }
        }
    }
}

// The memory extent of a buffer image, for the overlap test. False for a solid image
// or an empty one.
bool bufferExtent(const cRasterCompImage& img, const uint8*& lo, const uint8*& hi)
{
    if (img.isSolid() || (img.getBits() == NULL) || (img.getWidth() == 0) || (img.getHeight() == 0))
        return false;
    uint32 rowBytes = 0;
    switch (img.getFormat())
    {
    case RASTER_COMP_A8R8G8B8:
    case RASTER_COMP_X8R8G8B8:
        rowBytes = 4 * img.getWidth();
        break;
    case RASTER_COMP_A8:
        rowBytes = img.getWidth();
        break;
    case RASTER_COMP_A1:
        rowBytes = (img.getWidth() + 7) / 8;
        break;
    }
    int64 span = (int64)(img.getHeight() - 1) * img.getStride();
    int64 low = (span < 0) ? span : 0;
    int64 high = ((span > 0) ? span : 0) + rowBytes;
    lo = img.getBits() + low;
    hi = img.getBits() + high;
    return true;
}

// How a source or mask relates to the destination memory. NONE: the memory does not
// overlap. SAME: the image is the destination at the same position (same buffer,
// format, stride and origin, plain sampling, the operation inside the image): a row
// is read completely before it is written, which is the order of the per-pixel loop.
// OTHER: any other overlap, which takes the per-pixel loop.
enum cOverlapKind
{
    OVERLAP_NONE,
    OVERLAP_SAME,
    OVERLAP_OTHER
};

cOverlapKind classifyOverlap(const cRasterCompImage& img, int32 ix, int32 iy,
                             const cRasterCompImage& dst, int32 dstX, int32 dstY,
                             const cRasterRect& area)
{
    const uint8* alo = NULL;
    const uint8* ahi = NULL;
    const uint8* blo = NULL;
    const uint8* bhi = NULL;
    if (!bufferExtent(img, alo, ahi) || !bufferExtent(dst, blo, bhi))
        return OVERLAP_NONE;
    if (!((alo < bhi) && (blo < ahi)))
        return OVERLAP_NONE;
    if ((img.getBits() == dst.getBits()) && (img.getStride() == dst.getStride()) &&
        (img.getFormat() == dst.getFormat()) && (ix == dstX) && (iy == dstY) &&
        !img.hasTransform() && (img.getGradient() == RASTER_COMP_GRADIENT_NONE) &&
        (img.getFilter() == RASTER_COMP_FILTER_NEAREST) &&
        (area.left >= 0) && (area.top >= 0) &&
        (area.right <= (int32)img.getWidth()) && (area.bottom <= (int32)img.getHeight()))
    {
        return OVERLAP_SAME;
    }
    return OVERLAP_OTHER;
}

bool hostLittleEndian()
{
    const uint32 one = 1;
    return *(const uint8*)&one == 1;
}

bool aligned4(const uint8* p)
{
    return (((uint64)p) & 3) == 0;
}

// True when a sampled source (or mask) pixel is its stored value: a buffer of the given
// format that is plain (no transform, gradient or bilinear filter) at the requested
// coordinates inside the image.
bool plainInside(const cRasterCompImage& img, int64 sx, int64 sy, uint32 n, RasterCompFormat format)
{
    if (img.isSolid() || (img.getBits() == NULL))
        return false;
    if (img.getFormat() != format)
        return false;
    if (img.hasTransform() || (img.getGradient() != RASTER_COMP_GRADIENT_NONE) ||
        (img.getFilter() == RASTER_COMP_FILTER_BILINEAR))
        return false;
    if ((sx < 0) || (sy < 0) || (sx + (int64)n > (int64)img.getWidth()) || (sy >= (int64)img.getHeight()))
        return false;
    return true;
}

// The row of an A8R8G8B8 buffer image in place, when it is plain and inside.
bool directRow(const cRasterCompImage& img, int64 sx, int64 sy, uint32 n, const uint32*& out)
{
    static const bool littleEndian = hostLittleEndian();
    if (!littleEndian || !plainInside(img, sx, sy, n, RASTER_COMP_A8R8G8B8))
        return false;
    const uint8* p = img.getBits() + sy * (int64)img.getStride() + 4 * sx;
    if (!aligned4(p))
        return false;
    out = (const uint32*)p;
    return true;
}

// The alpha bytes of an A8 buffer image in place, when it is plain and inside.
bool directAlphaRow(const cRasterCompImage& img, int64 sx, int64 sy, uint32 n, const uint8*& out)
{
    if (!plainInside(img, sx, sy, n, RASTER_COMP_A8))
        return false;
    out = img.getBits() + sy * (int64)img.getStride() + sx;
    return true;
}

// The bits of an A1 buffer image in place, when it is plain and inside: out points at the
// byte holding pixel sx, bit0 is the bit of that pixel in the byte (0..7).
bool directA1Row(const cRasterCompImage& img, int64 sx, int64 sy, uint32 n, const uint8*& out, uint32& bit0)
{
    if (!plainInside(img, sx, sy, n, RASTER_COMP_A1))
        return false;
    out = img.getBits() + sy * (int64)img.getStride() + (sx >> 3);
    bit0 = (uint32)(sx & 7);
    return true;
}

// The n values sampleAt() gives at (sx + i, sy): in place when allowed and possible (an
// A8R8G8B8 row, or the alpha of an A8 or A1 row expanded by the kernels), else sampled into
// tmp (which holds at least n values). A gradient is sampled with its colour table
// (table, may be NULL).
const uint32* sampledRow(const cRasterCompImage& img, int64 sx, int64 sy, uint32 n,
                         bool allowDirect, cArray<uint32>& tmp, const uint32* table, const cRasterKernels& kernels)
{
    const uint32* direct = NULL;
    if (allowDirect && directRow(img, sx, sy, n, direct))
        return direct;
    if (!img.isSolid() && (img.getGradient() != RASTER_COMP_GRADIENT_NONE))
    {
        gradientRow(img, sx, sy, n, table, tmp.getBuffer());
        return tmp.getBuffer();
    }
    uint32* out = tmp.getBuffer();
    if (allowDirect)
    {
        if (directRow(img, sx, sy, n, direct))
            return direct;
        const uint8* bytes = NULL;
        uint32 bit0 = 0;
        if (directAlphaRow(img, sx, sy, n, bytes))
        {
            kernels.expandA8Row(out, bytes, n);
            return out;
        }
        if (directA1Row(img, sx, sy, n, bytes, bit0))
        {
            kernels.expandA1Row(out, bytes, bit0, n);
            return out;
        }
    }
    for (uint32 i = 0; i < n; i++)
        out[i] = sampleAt(img, sx + i, sy, sx);
    return out;
}

} // namespace

void rasterComposite(RasterPictOp op,
                     const cRasterCompImage& src, int32 srcX, int32 srcY,
                     const cRasterCompImage* mask, int32 maskX, int32 maskY,
                     cRasterCompImage& dst, int32 dstX, int32 dstY,
                     uint32 width, uint32 height)
{
    if (!rasterPictOpSupported((uint32)op) || dst.isSolid())
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    const bool hasMask = (mask != NULL);
    const bool perChannel = hasMask && mask->isComponentAlpha() &&
                            (mask->getFormat() == RASTER_COMP_A8R8G8B8);

    // The operation rectangle, limited to the destination bounds.
    cRasterRect area(dstX, dstY, dstX + (int32)width, dstY + (int32)height);
    if (!area.intersect(cRasterRect(0, 0, (int32)dst.getWidth(), (int32)dst.getHeight())))
        return;

    cArray<cRasterRect> pieces;
    computePieces(dst, area, pieces);

    const cOverlapKind srcKind = classifyOverlap(src, srcX, srcY, dst, dstX, dstY, area);
    const cOverlapKind maskKind = hasMask ? classifyOverlap(*mask, maskX, maskY, dst, dstX, dstY, area)
                                          : OVERLAP_NONE;
    if ((srcKind == OVERLAP_OTHER) || (maskKind == OVERLAP_OTHER))
    {
        compositePixelwise(op, src, srcX, srcY, mask, maskX, maskY, dst, dstX, dstY, pieces);
        return;
    }

    // Row path: each row of each piece is composed by a kernel of the table.
    const cRasterKernels& kernels = rasterKernels();
    uint32 maxWidth = 0;
    uint64 covered = 0;
    for (uint32 k = 0; k < pieces.getSize(); k++)
    {
        uint32 w = (uint32)(pieces[k].right - pieces[k].left);
        if (w > maxWidth)
            maxWidth = w;
        covered += (uint64)w * (uint64)(pieces[k].bottom - pieces[k].top);
    }
    cArray<uint32> srcTable;
    cArray<uint32> maskTable;
    const uint32* srcColours = gradientTableFor(src, covered, srcTable);
    const uint32* maskColours = hasMask ? gradientTableFor(*mask, covered, maskTable) : NULL;
    cArray<uint32> srcBuf;
    cArray<uint32> maskBuf;
    cArray<uint32> dstBuf;
    srcBuf.changeSize(maxWidth);
    maskBuf.changeSize(maxWidth);
    dstBuf.changeSize(maxWidth);

    static const bool littleEndian = hostLittleEndian();
    const bool dstFormatDirect = littleEndian && (dst.getFormat() == RASTER_COMP_A8R8G8B8);
    const RasterCompFormat dstFormat = dst.getFormat();
    const bool srcSolid = src.isSolid();
    const uint32 solid = src.getSolid();
    cBlendState blend;
    blend.op = op;
    blend.opaqueSeen = 0;
    blend.tableReady = false;
    for (uint32 v = 0; v < 256; v++)
        blend.units[v] = (double)v / 255.0;

    for (uint32 k = 0; k < pieces.getSize(); k++)
    {
        const cRasterRect part = pieces[k];
        const uint32 w = (uint32)(part.right - part.left);
        if (w == 0)
            continue;
        for (int32 y = part.top; y < part.bottom; y++)
        {
            const int64 sx = (int64)part.left - dstX + srcX;
            const int64 sy = (int64)y - dstY + srcY;
            const int64 mx = (int64)part.left - dstX + maskX;
            const int64 my = (int64)y - dstY + maskY;

            // The destination row: in place for A8R8G8B8, else gathered and scattered back.
            // A8 and A1 rows are expanded and packed by the kernels.
            uint8* dstBytes = dst.getBits() + (int64)y * dst.getStride() + 4 * (int64)part.left;
            const bool dstInPlace = dstFormatDirect && aligned4(dstBytes);
            uint32* d = NULL;
            if (dstInPlace)
            {
                d = (uint32*)dstBytes;
            }
            else
            {
                d = dstBuf.getBuffer();
                if (dstFormat == RASTER_COMP_A8)
                {
                    kernels.expandA8Row(d, dst.getBits() + (int64)y * dst.getStride() + part.left, w);
                }
                else if (dstFormat == RASTER_COMP_A1)
                {
                    kernels.expandA1Row(d, dst.getBits() + (int64)y * dst.getStride() + (part.left >> 3),
                                        (uint32)(part.left & 7), w);
                }
                else
                {
                    for (uint32 i = 0; i < w; i++)
                        d[i] = readImage(dst, (uint32)part.left + i, (uint32)y);
                }
            }

            // The mask: the alpha bytes of an A8 image in place for a unified OVER, else a
            // uint32 row (expanded from A8 or A1 by the kernels).
            const uint32* mrow = NULL;
            const uint8* mbytes = NULL;
            bool haveMaskBytes = false;
            if (hasMask)
            {
                if ((op == RASTER_PICT_OVER) && !perChannel && (maskKind == OVERLAP_NONE) &&
                    directAlphaRow(*mask, mx, my, w, mbytes))
                {
                    haveMaskBytes = true;
                }
                else
                {
                    mrow = sampledRow(*mask, mx, my, w, maskKind == OVERLAP_NONE, maskBuf, maskColours, kernels);
                }
            }

            if (op >= RASTER_PICT_BLEND_FIRST)
            {
                const uint32* srow = NULL;
                if (srcSolid)
                {
                    uint32* s = srcBuf.getBuffer();
                    for (uint32 i = 0; i < w; i++)
                        s[i] = solid;
                    srow = s;
                }
                else
                {
                    srow = sampledRow(src, sx, sy, w, srcKind == OVERLAP_NONE, srcBuf, srcColours, kernels);
                }
                blendRow(blend, d, srow, mrow, perChannel, w);
            }
            else if (srcSolid)
            {
                if (!hasMask && (op == RASTER_PICT_OVER))
                {
                    kernels.overSolidRow(d, solid, w);
                }
                else if (!hasMask && (op == RASTER_PICT_SRC))
                {
                    // The SRC value does not depend on the destination.
                    kernels.fillRow32(d, rasterKernelCombinePixel(op, solid, 0, false, 0, false), w);
                }
                else if (!hasMask && (op == RASTER_PICT_CLEAR))
                {
                    kernels.fillRow32(d, 0, w);
                }
                else if (haveMaskBytes)
                {
                    kernels.overMaskSolidRow(d, solid, mbytes, w);
                }
                else
                {
                    uint32* s = srcBuf.getBuffer();
                    for (uint32 i = 0; i < w; i++)
                        s[i] = solid;
                    kernels.composeRow(op, d, s, mrow, perChannel, w);
                }
            }
            else
            {
                const uint32* srow = sampledRow(src, sx, sy, w, srcKind == OVERLAP_NONE, srcBuf, srcColours, kernels);
                if (!hasMask && (op == RASTER_PICT_OVER))
                    kernels.overRow(d, srow, w);
                else if (!hasMask && (op == RASTER_PICT_SRC))
                    kernels.copyRow32(d, srow, w);
                else if (haveMaskBytes)
                    kernels.overMaskRow(d, srow, mbytes, w);
                else
                    kernels.composeRow(op, d, srow, mrow, perChannel, w);
            }

            if (!dstInPlace)
            {
                if (dstFormat == RASTER_COMP_A8)
                {
                    kernels.packA8Row(dst.getBits() + (int64)y * dst.getStride() + part.left, d, w);
                }
                else if (dstFormat == RASTER_COMP_A1)
                {
                    kernels.packA1Row(dst.getBits() + (int64)y * dst.getStride() + (part.left >> 3),
                                      (uint32)(part.left & 7), d, w);
                }
                else
                {
                    for (uint32 i = 0; i < w; i++)
                        writePixel(dst, (uint32)part.left + i, (uint32)y, d[i]);
                }
            }
        }
    }
}
