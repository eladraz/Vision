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
 * test_rasterComposite.cpp
 *
 * Tests of the Porter-Duff compositing. The reference implementation below is
 * written from the formulas in rasterComposite.h, one pixel and one channel at a
 * time, with the RENDER factor table (Fa, Fb) for the 13 operators and the
 * closed-form saturate. It shares no code with the implementation.
 *
 * Coverage:
 *  - known values computed by hand with MUL_UN8, DIV_UN8 and ADD_UN8 (anchors);
 *  - an exhaustive grid: 14 operators x destination formats (A8R8G8B8, X8R8G8B8,
 *    A8, A1) x source kinds (solid, A8R8G8B8, X8R8G8B8, A8, A1) x source alpha and
 *    colour values x mask kinds (none, unified A8, component alpha A8R8G8B8) with
 *    the destination values on the same row; every stored byte is compared;
 *  - repeat modes none/normal/pad/reflect for source and mask on a 3x3 image over an
 *    8x8 destination, with origin offsets;
 *  - a destination clip of two rectangles;
 *  - a cRasterSurface destination (top-down and bottom-up);
 *  - the time of a 1024x768 Over (reported, not asserted).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterComposite.h"
#include "testUtils.h"
#include "tests.h"

namespace {

////////////////////////////////////////////////////////////////////////////
// Reference implementation (independent of rasterComposite.cpp)

// Exact reference integer macros, written out again.
uint32 refMul(uint32 a, uint32 b)
{
    uint32 p = a * b;
    uint32 t = p + 128;
    return ((t + (t >> 8)) >> 8);
}

uint32 refDiv(uint32 a, uint32 b)
{
    return (a * 255 + b / 2) / b;
}

uint32 refAdd(uint32 x, uint32 y)
{
    uint32 sum = x + y;
    return (sum > 255) ? 255 : sum;
}

// The RENDER factors: result = Fa * src + Fb * dst (scalar alpha form).
void refFactors(uint32 op, uint32 sa, uint32 da, uint32& fa, uint32& fb)
{
    switch (op)
    {
    case 0:  fa = 0;        fb = 0;        break;   // Clear
    case 1:  fa = 255;      fb = 0;        break;   // Src
    case 2:  fa = 0;        fb = 255;      break;   // Dst
    case 3:  fa = 255;      fb = 255 - sa; break;   // Over
    case 4:  fa = 255 - da; fb = 255;      break;   // OverReverse
    case 5:  fa = da;       fb = 0;        break;   // In
    case 6:  fa = 0;        fb = sa;       break;   // InReverse
    case 7:  fa = 255 - da; fb = 0;        break;   // Out
    case 8:  fa = 0;        fb = 255 - sa; break;   // OutReverse
    case 9:  fa = da;       fb = 255 - sa; break;   // Atop
    case 10: fa = 255 - da; fb = sa;       break;   // AtopReverse
    case 11: fa = 255 - da; fb = 255 - sa; break;   // Xor
    case 12: fa = 255;      fb = 255;      break;   // Add
    default: fa = 0;        fb = 0;        break;
    }
}

// One pixel, per channel. s and d are the source and destination channels (index 0
// blue .. 3 alpha), mc the mask value of each channel (255 without a mask). r gets
// the result channels.
void refPixel(uint32 op, const uint32* s, const uint32* d, const uint32* mc, uint32* r)
{
    uint32 da = d[3];
    for (uint32 c = 0; c < 4; c++)
    {
        uint32 sp = refMul(s[c], mc[c]);       // masked source channel
        uint32 sa = refMul(s[3], mc[c]);       // masked source alpha of this channel
        if (op == 13)
        {
            // Saturate: scale the source down to the free destination alpha
            uint32 freeAlpha = 255 - da;
            uint32 scaled = sp;
            if (sa > freeAlpha)
                scaled = refMul(sp, refDiv(freeAlpha, sa));
            r[c] = refAdd(scaled, d[c]);
        }
        else
        {
            uint32 fa = 0;
            uint32 fb = 0;
            refFactors(op, sa, da, fa, fb);
            r[c] = refAdd(refMul(sp, fa), refMul(d[c], fb));
        }
    }
}

// Channels of a 0xAARRGGBB value.
void refChannels(uint32 argb, uint32* c)
{
    c[0] = argb & 0xFF;
    c[1] = (argb >> 8) & 0xFF;
    c[2] = (argb >> 16) & 0xFF;
    c[3] = (argb >> 24) & 0xFF;
}

uint32 refPack(const uint32* c)
{
    return c[0] | (c[1] << 8) | (c[2] << 16) | (c[3] << 24);
}

// Bytes per row of 'w' pixels, rounded up to 4 (the stride used by the tests).
uint32 refStride(RasterCompFormat fmt, uint32 w)
{
    uint32 bytes = 4 * w;
    if (fmt == RASTER_COMP_A8)
        bytes = w;
    else if (fmt == RASTER_COMP_A1)
        bytes = (w + 7) / 8;
    return (bytes + 3) & ~3u;
}

// The stored form of a pixel and back, written independently of the library.
uint32 refLoad(RasterCompFormat fmt, const uint8* row, uint32 x)
{
    switch (fmt)
    {
    case RASTER_COMP_A8R8G8B8:
        return (uint32)row[4 * x] | ((uint32)row[4 * x + 1] << 8) |
               ((uint32)row[4 * x + 2] << 16) | ((uint32)row[4 * x + 3] << 24);
    case RASTER_COMP_X8R8G8B8:
        return (uint32)row[4 * x] | ((uint32)row[4 * x + 1] << 8) |
               ((uint32)row[4 * x + 2] << 16) | 0xFF000000u;
    case RASTER_COMP_A8:
        return (uint32)row[x] << 24;
    case RASTER_COMP_A1:
        return ((row[x / 8] >> (x % 8)) & 1) ? 0xFF000000u : 0;
    }
    return 0;
}

void refStore(RasterCompFormat fmt, uint8* row, uint32 x, uint32 v)
{
    switch (fmt)
    {
    case RASTER_COMP_A8R8G8B8:
        row[4 * x] = (uint8)v;
        row[4 * x + 1] = (uint8)(v >> 8);
        row[4 * x + 2] = (uint8)(v >> 16);
        row[4 * x + 3] = (uint8)(v >> 24);
        break;
    case RASTER_COMP_X8R8G8B8:
        row[4 * x] = (uint8)v;
        row[4 * x + 1] = (uint8)(v >> 8);
        row[4 * x + 2] = (uint8)(v >> 16);
        break;
    case RASTER_COMP_A8:
        row[x] = (uint8)(v >> 24);
        break;
    case RASTER_COMP_A1:
        if ((v >> 24) >= 0x80)
            row[x / 8] = (uint8)(row[x / 8] | (1u << (x % 8)));
        else
            row[x / 8] = (uint8)(row[x / 8] & ~(1u << (x % 8)));
        break;
    }
}

// What a stored value reads back as.
uint32 refRoundTrip(RasterCompFormat fmt, uint32 v)
{
    cArray<uint8> tmp;
    tmp.changeSize(8);
    for (uint32 i = 0; i < 8; i++)
        tmp[i] = 0;
    refStore(fmt, tmp.getBuffer(), 0, v);
    return refLoad(fmt, tmp.getBuffer(), 0);
}

// Repeat of a coordinate: -1 means the pixel is transparent.
bool refMap(int64 v, uint32 n, uint32 rep, uint32& out)
{
    int64 size = n;
    if (rep == RASTER_COMP_REPEAT_NONE)
    {
        if ((v < 0) || (v >= size))
            return false;
        out = (uint32)v;
        return true;
    }
    if (rep == RASTER_COMP_REPEAT_NORMAL)
    {
        out = (uint32)(((v % size) + size) % size);
        return true;
    }
    if (rep == RASTER_COMP_REPEAT_PAD)
    {
        out = (uint32)((v < 0) ? 0 : ((v >= size) ? size - 1 : v));
        return true;
    }
    int64 period = 2 * size;
    int64 t = ((v % period) + period) % period;
    out = (uint32)((t < size) ? t : period - 1 - t);
    return true;
}

// A test image in one of the formats, with its own storage.
class cTestImage
{
public:
    cTestImage(RasterCompFormat fmt, uint32 w, uint32 h) :
        m_fmt(fmt), m_w(w), m_h(h), m_stride(refStride(fmt, w))
    {
        m_bytes.changeSize(m_stride * h + 4);
        for (uint32 i = 0; i < m_bytes.getSize(); i++)
            m_bytes[i] = 0;
    }

    uint32 load(uint32 x, uint32 y) const { return refLoad(m_fmt, row(y), x); }
    void store(uint32 x, uint32 y, uint32 v) { refStore(m_fmt, row(y), x, v); }

    cRasterCompImage view(RasterCompRepeat rep) const
    {
        return cRasterCompImage::makeImage(m_bytes.getBuffer(), m_w, m_h,
                                           (int32)m_stride, m_fmt, rep);
    }

    const uint8* bytes() const { return m_bytes.getBuffer(); }
    uint32 byteCount() const { return m_bytes.getSize(); }
    RasterCompFormat format() const { return m_fmt; }

private:
    uint8* row(uint32 y) { return m_bytes.getBuffer() + y * m_stride; }
    const uint8* row(uint32 y) const { return m_bytes.getBuffer() + y * m_stride; }

    RasterCompFormat m_fmt;
    uint32 m_w;
    uint32 m_h;
    uint32 m_stride;
    cArray<uint8> m_bytes;
};

// Values for the grid: premultiplied colours below their alpha.
const uint32 kAlphas[6] = { 0x00, 0x01, 0x7F, 0x80, 0xFE, 0xFF };

uint32 makeArgb(uint32 a, uint32 pattern)
{
    uint32 r = 0;
    uint32 g = 0;
    uint32 b = 0;
    if (pattern == 1)
    {
        r = a;
        g = a >> 1;
        b = a >> 2;
    }
    else if (pattern == 2)
    {
        r = a >> 2;
        g = a;
        b = a >> 1;
    }
    return (a << 24) | (r << 16) | (g << 8) | b;
}

// 18 premultiplied colours: 6 alphas x 3 colour patterns.
void makeArgbList(uint32* list)
{
    for (uint32 i = 0; i < 6; i++)
        for (uint32 p = 0; p < 3; p++)
            list[i * 3 + p] = makeArgb(kAlphas[i], p);
}

// Random premultiplied pixel: colours at or below the alpha.
uint32 randomArgb(uint32& seed)
{
    uint32 a = nextRandom(seed) & 0xFF;
    uint32 r = nextRandom(seed) % (a + 1);
    uint32 g = nextRandom(seed) % (a + 1);
    uint32 b = nextRandom(seed) % (a + 1);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

////////////////////////////////////////////////////////////////////////////
// Counters

struct cCounts
{
    cCounts() : pixels(0), calls(0), mismatches(0), maxDiff(0) {}
    uint32 pixels;
    uint32 calls;
    uint32 mismatches;
    uint32 maxDiff;   // largest difference of a byte from the reference, in levels
};

// The tolerance of the comparisons with this exact reference: 0 when exact, the composite
// bound of VISION_FAST_MATH otherwise (see RASTER_FAST_COMPOSITE_MAX_ERROR).
const uint32 COMPARE_TOL = fastTolerance(RASTER_FAST_COMPOSITE_MAX_ERROR);

// Compare two images byte by byte (the formats used here have 8 bit channels), counting
// the bytes that differ by more than COMPARE_TOL levels.
void compareImages(const cTestImage& got, const cTestImage& want, cCounts& counts)
{
    TESTS_ASSERT(got.byteCount() == want.byteCount());
    for (uint32 i = 0; i < got.byteCount(); i++)
    {
        int32 d = (int32)got.bytes()[i] - (int32)want.bytes()[i];
        if (d < 0)
            d = -d;
        if ((uint32)d > counts.maxDiff)
            counts.maxDiff = (uint32)d;
        if ((uint32)d > COMPARE_TOL)
            counts.mismatches++;
    }
}

// Runs one grid call: a row of nd x nm destination pixels. Pixel k = i * nm + j has
// destination value dstVals[i] and mask value maskVals[j]; the source is uniform.
void gridCall(uint32 op, RasterCompFormat dstFmt, const uint32* dstVals, uint32 nd,
              bool solidSource, RasterCompFormat srcFmt, uint32 srcVal,
              int maskKind, const uint32* maskVals, uint32 nm, cCounts& counts)
{
    const uint32 w = nd * nm;
    cTestImage dst(dstFmt, w, 1);
    for (uint32 i = 0; i < nd; i++)
        for (uint32 j = 0; j < nm; j++)
            dst.store(i * nm + j, 0, dstVals[i]);

    cTestImage src(srcFmt, w, 1);
    for (uint32 k = 0; k < w; k++)
        src.store(k, 0, srcVal);

    // maskKind: 0 none, 1 unified A8, 2 component alpha A8R8G8B8
    RasterCompFormat maskFmt = (maskKind == 2) ? RASTER_COMP_A8R8G8B8 : RASTER_COMP_A8;
    cTestImage mask(maskFmt, w, 1);
    if (maskKind != 0)
        for (uint32 k = 0; k < w; k++)
            mask.store(k, 0, maskVals[k % nm]);

    // The expected result, from the values before the call.
    cTestImage want = dst;
    uint32 s[4];
    refChannels(refRoundTrip(solidSource ? RASTER_COMP_A8R8G8B8 : srcFmt, srcVal), s);
    for (uint32 k = 0; k < w; k++)
    {
        uint32 d[4];
        uint32 mc[4] = { 255, 255, 255, 255 };
        uint32 r[4];
        refChannels(refRoundTrip(dstFmt, dst.load(k, 0)), d);
        if (maskKind != 0)
        {
            uint32 mv = mask.load(k, 0);
            uint32 mch[4];
            refChannels(mv, mch);
            for (uint32 c = 0; c < 4; c++)
                mc[c] = (maskKind == 2) ? mch[c] : mch[3];
        }
        refPixel(op, s, d, mc, r);
        want.store(k, 0, refPack(r));
    }

    cRasterCompImage srcView = solidSource ? cRasterCompImage::makeSolid(srcVal) : src.view(RASTER_COMP_REPEAT_NONE);
    cRasterCompImage maskView;
    if (maskKind != 0)
    {
        maskView = mask.view(RASTER_COMP_REPEAT_NONE);
        maskView.setComponentAlpha(maskKind == 2);
    }
    cRasterCompImage dstView = dst.view(RASTER_COMP_REPEAT_NONE);
    rasterComposite((RasterPictOp)op, srcView, 0, 0,
                    (maskKind != 0) ? &maskView : NULL, 0, 0,
                    dstView, 0, 0, w, 1);

    compareImages(dst, want, counts);
    counts.pixels += w;
    counts.calls++;
}

////////////////////////////////////////////////////////////////////////////
// Anchors: values computed by hand

// Per channel tolerance of the hand computed anchors (exact unless VISION_FAST_MATH).
const uint32 ANCHOR_TOL = fastTolerance(RASTER_FAST_COMPOSITE_MAX_ERROR);

uint32 pixelOf(RasterPictOp op, uint32 s, uint32 d)
{
    return rasterCompositePixel(op, s, false, 0, false, d);
}

void test_anchors()
{
    // MUL_UN8: 0x80*0x80 = 16384, t = 16512, (16512 + 64) >> 8 = 64
    TESTS_ASSERT(rasterMulUn8(0x80, 0x80) == 0x40);
    // 0xFF*0x7F: t = 32513, (32513 + 127) >> 8 = 127
    TESTS_ASSERT(rasterMulUn8(0xFF, 0x7F) == 0x7F);
    // 0x7F*0x80: t = 16384, (16384 + 64) >> 8 = 64
    TESTS_ASSERT(rasterMulUn8(0x7F, 0x80) == 0x40);
    TESTS_ASSERT(rasterMulUn8(0xFF, 0xFF) == 0xFF);
    // DIV_UN8: (127*255 + 127) / 254 = 128
    TESTS_ASSERT(rasterDivUn8(0x7F, 0xFE) == 0x80);
    // DIV_UN8: (127*255 + 127) / 255 = 127
    TESTS_ASSERT(rasterDivUn8(0x7F, 0xFF) == 0x7F);
    // ADD_UN8 saturates: 0x80 + 0x80 = 0x100 -> 0xFF; 0x40 + 0x3F = 0x7F
    TESTS_ASSERT(rasterAddUn8(0x80, 0x80) == 0xFF);
    TESTS_ASSERT(rasterAddUn8(0x40, 0x3F) == 0x7F);

    // Over: white at alpha 0x80 (premultiplied 0x80808080) on opaque black. Factor
    // 255 - 0x80 = 127 for the black: alpha = 0x80 + MUL(0xFF, 127) = 0x80 + 0x7F.
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_OVER, 0x80808080, 0xFF000000), 0xFF808080, ANCHOR_TOL);

    // Atop: source 0x80808080 over opaque red 0xFFFF0000. Colours: source channels
    // (Fa = Da = 255) plus red*127 -> red 0x80 + 0x7F = 0xFF, blue and green 0x80.
    // Alpha: 0x80 + 0x7F = 0xFF.
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_ATOP, 0x80808080, 0xFFFF0000), 0xFFFF8080, ANCHOR_TOL);

    // Xor of two alpha 0x80 pixels (A8 alpha): MUL(0x80, 127) = 0x40 twice -> 0x80.
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_XOR, 0x80000000, 0x80000000), 0x80000000, ANCHOR_TOL);

    // Saturate: opaque white over alpha 0x80 black. Free alpha 127 < 255, factor
    // DIV_UN8(127, 255) = 127, the source becomes 127; alpha = 127 + 0x80 = 0xFF.
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_SATURATE, 0xFFFFFFFF, 0x80000000), 0xFF7F7F7F, ANCHOR_TOL);

    // Hue, saturation, color and luminosity of (200, 30, 60) on (40, 160, 90), worked out with fractions
    // from the W3C formulas. Luminosity weighs red, green and blue by 0.3, 0.59 and 0.11, so that these
    // colours tell whether red and blue are taken for each other.
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_HSL_HUE, 0xFFC81E3C, 0xFF28A05A), 0xFFC64E63, ANCHOR_TOL);
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_HSL_SATURATION, 0xFFC81E3C, 0xFF28A05A), 0xFF08B24F, ANCHOR_TOL);
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_HSL_COLOR, 0xFFC81E3C, 0xFF28A05A), 0xFFE83E5C, ANCHOR_TOL);
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_HSL_LUMINOSITY, 0xFFC81E3C, 0xFF28A05A), 0xFF08803A, ANCHOR_TOL);

    // Blend modes (premultiplied W3C form). Difference of white on white is black; of white on black, white.
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_DIFFERENCE, 0xFFFFFFFF, 0xFFFFFFFF), 0xFF000000, ANCHOR_TOL);
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_DIFFERENCE, 0xFFFFFFFF, 0xFF000000), 0xFFFFFFFF, ANCHOR_TOL);
    // Multiply of opaque 0.5 on opaque white is 0.5. Screen of opaque 0.5 on black is 0.5.
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_MULTIPLY, 0xFF808080, 0xFFFFFFFF), 0xFF808080, ANCHOR_TOL);
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_SCREEN, 0xFF808080, 0xFF000000), 0xFF808080, ANCHOR_TOL);
    // With a transparent destination the blend term vanishes: the source colour stays, the alpha is Over's.
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_MULTIPLY, 0x80402010, 0x00000000), 0x80402010, ANCHOR_TOL);
    // Non-separable: a source that has the destination's luminosity gives the destination back.
    TESTS_ASSERT_NEAR_PIXEL(pixelOf(RASTER_PICT_HSL_LUMINOSITY, 0xFF336699, 0xFF336699), 0xFF336699, ANCHOR_TOL);
    // The operator range: the Porter-Duff set and the blend modes are computed, the gaps are not.
    TESTS_ASSERT(rasterPictOpSupported(RASTER_PICT_SATURATE));
    TESTS_ASSERT(!rasterPictOpSupported(RASTER_PICT_OP_COUNT));
    TESTS_ASSERT(!rasterPictOpSupported(0x2f));
    TESTS_ASSERT(rasterPictOpSupported(RASTER_PICT_HSL_LUMINOSITY));
    TESTS_ASSERT(!rasterPictOpSupported(0x3f));

    // Component alpha Over: source opaque white, mask 0x80402010 (alpha 0x80, red
    // 0x40, green 0x20, blue 0x10) over opaque black: colours are the mask values,
    // alpha = 0x80 + MUL(0xFF, 255 - 0x80) = 0x80 + 0x7F.
    uint32 mask = 0x80402010;
    TESTS_ASSERT(rasterCompositePixel(RASTER_PICT_OVER, 0xFFFFFFFF, true, mask, true,
                                      0xFF000000) == 0xFF402010);

    // A1 threshold: a Src of alpha 0x7F stores 0, alpha 0x80 stores 1.
    uint8 one[1] = { 0x00 };
    cRasterCompImage a1 = cRasterCompImage::makeImage(one, 1, 1, 4, RASTER_COMP_A1);
    rasterComposite(RASTER_PICT_SRC, cRasterCompImage::makeSolid(0x7F000000), 0, 0,
                    NULL, 0, 0, a1, 0, 0, 1, 1);
    TESTS_ASSERT((one[0] & 1) == 0);
    rasterComposite(RASTER_PICT_SRC, cRasterCompImage::makeSolid(0x80000000), 0, 0,
                    NULL, 0, 0, a1, 0, 0, 1, 1);
    TESTS_ASSERT((one[0] & 1) == 1);

    // X8R8G8B8: the stored top byte is preserved by a Clear.
    uint8 xpixel[4] = { 0x11, 0x22, 0x33, 0x12 };
    cRasterCompImage x8 = cRasterCompImage::makeImage(xpixel, 1, 1, 4, RASTER_COMP_X8R8G8B8);
    rasterComposite(RASTER_PICT_CLEAR, cRasterCompImage::makeSolid(0), 0, 0,
                    NULL, 0, 0, x8, 0, 0, 1, 1);
    TESTS_ASSERT((xpixel[0] | xpixel[1] | xpixel[2]) == 0);
    TESTS_ASSERT(xpixel[3] == 0x12);

    // Repeat REFLECT on a 3 pixel source over 6 pixels: A B C C B A (period 6).
    uint8 srcBytes[12] = { 0x01, 0, 0, 0xFF,  0x02, 0, 0, 0xFF,  0x03, 0, 0, 0xFF };
    cRasterCompImage srcRow = cRasterCompImage::makeImage(srcBytes, 3, 1, 12, RASTER_COMP_A8R8G8B8,
                                                          RASTER_COMP_REPEAT_REFLECT);
    uint8 dstBytes[24];
    for (uint32 i = 0; i < 24; i++)
        dstBytes[i] = 0;
    cRasterCompImage dstRow = cRasterCompImage::makeImage(dstBytes, 6, 1, 24, RASTER_COMP_A8R8G8B8);
    rasterComposite(RASTER_PICT_SRC, srcRow, 0, 0, NULL, 0, 0, dstRow, 0, 0, 6, 1);
    const uint32 expect[6] = { 1, 2, 3, 3, 2, 1 };
    for (uint32 x = 0; x < 6; x++)
        TESTS_ASSERT(dstBytes[4 * x] == expect[x]);

    // The last column is excluded even when the rows wrap. A bilinear sample
    // on its outside edge mixes the last pixel with transparent black.
    srcRow.setRepeat(RASTER_COMP_REPEAT_NONE, RASTER_COMP_REPEAT_NORMAL);
    TESTS_ASSERT(srcRow.sampleBuffer(2 << 16, -65536) == 0xff000003);
    TESTS_ASSERT(srcRow.sampleBuffer(3 << 16, -65536) == 0);
    srcRow.setFilter(RASTER_COMP_FILTER_BILINEAR);
    TESTS_ASSERT(srcRow.sampleBuffer(3 << 16, 65536) == 0x7f000001);
    srcRow.setRepeat(RASTER_COMP_REPEAT_NORMAL, RASTER_COMP_REPEAT_NONE);
    TESTS_ASSERT(srcRow.sampleBuffer(-32768, 32768) == 0xff000003);
    TESTS_ASSERT(srcRow.sampleBuffer(-32768, 98304) == 0);
}

////////////////////////////////////////////////////////////////////////////
// Exhaustive grid

void test_grid(cCounts& counts)
{
    uint32 argbList[18];
    makeArgbList(argbList);

    uint32 alphaList[6];
    for (uint32 i = 0; i < 6; i++)
        alphaList[i] = kAlphas[i] << 24;

    const uint32 bitList[2] = { 0x00000000, 0xFF000000 };
    const RasterCompFormat dstFormats[4] = { RASTER_COMP_A8R8G8B8, RASTER_COMP_X8R8G8B8,
                                             RASTER_COMP_A8, RASTER_COMP_A1 };

    for (uint32 op = 0; op < RASTER_PICT_OP_COUNT; op++)
    {
        for (uint32 df = 0; df < 4; df++)
        {
            const RasterCompFormat dstFmt = dstFormats[df];
            const uint32* dstVals = argbList;
            uint32 nd = 18;
            if (dstFmt == RASTER_COMP_A8)
            {
                dstVals = alphaList;
                nd = 6;
            }
            else if (dstFmt == RASTER_COMP_A1)
            {
                dstVals = bitList;
                nd = 2;
            }

            for (int maskKind = 0; maskKind < 3; maskKind++)
            {
                const uint32* maskVals = argbList;
                uint32 nm = 18;
                if (maskKind == 0)
                {
                    maskVals = argbList;
                    nm = 1;
                }
                else if (maskKind == 1)
                {
                    maskVals = alphaList;
                    nm = 6;
                }

                // Solid sources (ARGB values).
                for (uint32 v = 0; v < 18; v++)
                    gridCall(op, dstFmt, dstVals, nd, true, RASTER_COMP_A8R8G8B8, argbList[v],
                             maskKind, maskVals, nm, counts);
                // Image sources of each format.
                for (uint32 v = 0; v < 18; v++)
                    gridCall(op, dstFmt, dstVals, nd, false, RASTER_COMP_A8R8G8B8, argbList[v],
                             maskKind, maskVals, nm, counts);
                for (uint32 v = 0; v < 18; v++)
                    gridCall(op, dstFmt, dstVals, nd, false, RASTER_COMP_X8R8G8B8, argbList[v],
                             maskKind, maskVals, nm, counts);
                for (uint32 v = 0; v < 6; v++)
                    gridCall(op, dstFmt, dstVals, nd, false, RASTER_COMP_A8, alphaList[v],
                             maskKind, maskVals, nm, counts);
                for (uint32 v = 0; v < 2; v++)
                    gridCall(op, dstFmt, dstVals, nd, false, RASTER_COMP_A1, bitList[v],
                             maskKind, maskVals, nm, counts);
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////
// Repeat modes and origin offsets: 3x3 source and mask over an 8x8 destination

void test_repeat(cCounts& counts)
{
    const RasterCompFormat dstFormats[4] = { RASTER_COMP_A8R8G8B8, RASTER_COMP_X8R8G8B8,
                                             RASTER_COMP_A8, RASTER_COMP_A1 };
    uint32 seed = 12345;
    for (uint32 op = 0; op < RASTER_PICT_OP_COUNT; op++)
    for (uint32 df = 0; df < 4; df++)
    for (uint32 srep = 0; srep < 4; srep++)
    for (uint32 mrep = 0; mrep < 5; mrep++)
    {
        // mrep 4 means no mask
        const bool hasMask = (mrep != 4);
        const RasterCompRepeat rep[4] = { RASTER_COMP_REPEAT_NONE, RASTER_COMP_REPEAT_NORMAL,
                                          RASTER_COMP_REPEAT_PAD, RASTER_COMP_REPEAT_REFLECT };
        const RasterCompFormat dstFmt = dstFormats[df];

        cTestImage dst(dstFmt, 8, 8);
        for (uint32 y = 0; y < 8; y++)
            for (uint32 x = 0; x < 8; x++)
                dst.store(x, y, randomArgb(seed));
        cTestImage src(RASTER_COMP_A8R8G8B8, 3, 3);
        for (uint32 y = 0; y < 3; y++)
            for (uint32 x = 0; x < 3; x++)
                src.store(x, y, randomArgb(seed));
        cTestImage mask(RASTER_COMP_A8, 3, 3);
        for (uint32 y = 0; y < 3; y++)
            for (uint32 x = 0; x < 3; x++)
                mask.store(x, y, (nextRandom(seed) & 0xFF) << 24);

        // Origin offsets: destination rectangle (2,1) 6x7, source origin (-2,5),
        // mask origin (1,-3).
        const int32 dstX = 2, dstY = 1, w = 6, h = 7;
        const int32 srcX = -2, srcY = 5, maskX = 1, maskY = -3;

        cTestImage want = dst;
        for (int32 y = dstY; y < dstY + h; y++)
        for (int32 x = dstX; x < dstX + w; x++)
        {
            uint32 sx = 0, sy = 0, mx = 0, my = 0;
            bool sok = refMap(x - dstX + srcX, 3, rep[srep], sx) &&
                       refMap(y - dstY + srcY, 3, rep[srep], sy);
            uint32 s[4] = { 0, 0, 0, 0 };
            if (sok)
                refChannels(src.load(sx, sy), s);
            uint32 mc[4] = { 255, 255, 255, 255 };
            if (hasMask)
            {
                uint32 mv = 0;
                bool mok = refMap(x - dstX + maskX, 3, rep[mrep], mx) &&
                           refMap(y - dstY + maskY, 3, rep[mrep], my);
                if (mok)
                    mv = mask.load(mx, my);
                for (uint32 c = 0; c < 4; c++)
                    mc[c] = mv >> 24;
            }
            uint32 d[4];
            uint32 r[4];
            refChannels(refRoundTrip(dstFmt, dst.load(x, y)), d);
            refPixel(op, s, d, mc, r);
            want.store(x, y, refPack(r));
            counts.pixels++;
        }

        cRasterCompImage srcView = src.view(rep[srep]);
        cRasterCompImage maskView;
        if (hasMask)
            maskView = mask.view(rep[mrep]);
        cRasterCompImage dstView = dst.view(RASTER_COMP_REPEAT_NONE);
        rasterComposite((RasterPictOp)op, srcView, srcX, srcY,
                        hasMask ? &maskView : NULL, maskX, maskY,
                        dstView, dstX, dstY, w, h);
        counts.calls++;
        compareImages(dst, want, counts);
    }
}

////////////////////////////////////////////////////////////////////////////
// Destination clip: two rectangles, and the empty clip

void test_clip(cCounts& counts)
{
    uint32 seed = 777;
    const cRasterRect clip[2] = { cRasterRect(0, 0, 4, 3), cRasterRect(5, 2, 8, 8) };
    for (uint32 op = 0; op < RASTER_PICT_OP_COUNT; op++)
    for (uint32 mode = 0; mode < 2; mode++)
    {
        // mode 0: two clip rectangles, mode 1: empty clip (nothing may change)
        cTestImage dst(RASTER_COMP_A8R8G8B8, 8, 8);
        for (uint32 y = 0; y < 8; y++)
            for (uint32 x = 0; x < 8; x++)
                dst.store(x, y, randomArgb(seed));
        cTestImage mask(RASTER_COMP_A8, 8, 8);
        for (uint32 y = 0; y < 8; y++)
            for (uint32 x = 0; x < 8; x++)
                mask.store(x, y, (nextRandom(seed) & 0xFF) << 24);
        uint32 sv = randomArgb(seed);

        const int32 dstX = 2, dstY = 1, w = 6, h = 7;
        cTestImage want = dst;
        for (int32 y = dstY; y < dstY + h; y++)
        for (int32 x = dstX; x < dstX + w; x++)
        {
            bool inside = false;
            if (mode == 0)
                for (uint32 i = 0; i < 2; i++)
                    inside = inside || clip[i].contains(x, y);
            if (!inside)
                continue;
            uint32 s[4], d[4], r[4], mc[4];
            refChannels(sv, s);
            refChannels(refRoundTrip(RASTER_COMP_A8R8G8B8, dst.load(x, y)), d);
            uint32 mv = mask.load(x - dstX, y - dstY);
            for (uint32 c = 0; c < 4; c++)
                mc[c] = mv >> 24;
            refPixel(op, s, d, mc, r);
            want.store(x, y, refPack(r));
            counts.pixels++;
        }

        cRasterCompImage dstView = dst.view(RASTER_COMP_REPEAT_NONE);
        if (mode == 0)
            dstView.setClip(clip, 2);
        else
            dstView.setClip(NULL, 0);
        cRasterCompImage maskView = mask.view(RASTER_COMP_REPEAT_NONE);
        rasterComposite((RasterPictOp)op, cRasterCompImage::makeSolid(sv), 0, 0,
                        &maskView, 0, 0, dstView, dstX, dstY, w, h);
        counts.calls++;
        compareImages(dst, want, counts);
    }
}

////////////////////////////////////////////////////////////////////////////
// cRasterSurface destinations: top-down and bottom-up, with a clip

void test_surface(cCounts& counts)
{
    uint32 seed = 4242;
    for (uint32 bottomUp = 0; bottomUp < 2; bottomUp++)
    {
        cRasterSurface surface;
        surface.createOwned(8, 8, cRasterFormat::makeBgra32(), bottomUp != 0, 4);
        cTestImage want(RASTER_COMP_A8R8G8B8, 8, 8);
        for (uint32 y = 0; y < 8; y++)
            for (uint32 x = 0; x < 8; x++)
            {
                uint32 v = randomArgb(seed);
                surface.pokePixel((int32)x, (int32)y, v);
                want.store(x, y, v);
            }
        cRasterRect rect(1, 1, 6, 6);
        surface.setClipRects(&rect, 1);

        cRasterCompImage dst = cRasterCompImage::fromSurface(surface);
        uint32 sv = 0x80402010;
        rasterComposite(RASTER_PICT_OVER, cRasterCompImage::makeSolid(sv), 0, 0,
                        NULL, 0, 0, dst, 0, 0, 8, 8);
        for (int32 y = 1; y < 6; y++)
            for (int32 x = 1; x < 6; x++)
            {
                uint32 s[4], d[4], r[4], mc[4] = { 255, 255, 255, 255 };
                refChannels(sv, s);
                refChannels(want.load(x, y), d);
                refPixel(3, s, d, mc, r);
                want.store(x, y, refPack(r));
            }
        for (int32 y = 0; y < 8; y++)
            for (int32 x = 0; x < 8; x++)
            {
                pixelFormat got = 0;
                TESTS_ASSERT(surface.peekPixel(x, y, got));
                counts.pixels++;
                uint32 wantPixel = want.load(x, y);
                uint32 diff = nearPixelDiff(got, wantPixel);
                if (diff > counts.maxDiff)
                    counts.maxDiff = diff;
                if (!nearPixel(got, wantPixel, COMPARE_TOL))
                    counts.mismatches++;
            }
        counts.calls++;
    }
}

////////////////////////////////////////////////////////////////////////////
// Timing (reported, not asserted)

void test_timing()
{
    const uint32 w = 1024;
    const uint32 h = 768;
    cTestImage src(RASTER_COMP_A8R8G8B8, w, h);
    cTestImage dst(RASTER_COMP_A8R8G8B8, w, h);
    uint32 seed = 99;
    for (uint32 y = 0; y < h; y++)
        for (uint32 x = 0; x < w; x++)
        {
            src.store(x, y, randomArgb(seed));
            dst.store(x, y, randomArgb(seed));
        }
    cRasterCompImage srcView = src.view(RASTER_COMP_REPEAT_NONE);
    cRasterCompImage dstView = dst.view(RASTER_COMP_REPEAT_NONE);
    uint64 start = cOS::getMonotonicNanoseconds();
    rasterComposite(RASTER_PICT_OVER, srcView, 0, 0, NULL, 0, 0, dstView, 0, 0, w, h);
    uint64 elapsed = cOS::getMonotonicNanoseconds() - start;
    cout << "rasterComposite: Over 1024x768 ARGB took " << (uint32)(elapsed / 1000000)
         << " ms" << endl;
}

} // namespace

class cTestRasterComposite : public cTestObject
{
public:
    virtual void test()
    {
        cCounts counts;
        test_anchors();
        test_grid(counts);
        test_repeat(counts);
        test_clip(counts);
        test_surface(counts);
        cout << "rasterComposite: " << counts.calls << " calls, " << counts.pixels
             << " pixels compared, " << counts.mismatches << " mismatches, max difference "
             << counts.maxDiff << " level(s)" << endl;
        TESTS_ASSERT(counts.mismatches == 0);
        test_timing();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterComposite g_globalTestRasterComposite;
