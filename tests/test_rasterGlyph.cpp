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
 * test_rasterGlyph.cpp
 *
 * Tests of the glyph sets and the CompositeGlyphs walk. The glyphs are our own
 * 5x7 digits (the bit rows below are written here) with a one-pixel anti-aliased ring
 * (coverage 0x60 next to an inked pixel), so that partial coverage is exercised.
 *
 * The reference implementation is written from rasterGlyph.h and the Porter-Duff
 * formulas, one pixel at a time. It does not use the glyph packing, the sorted id
 * table or the placement list of rasterGlyph.cpp: each glyph is found by a linear
 * search in the test's own definitions, and the pen walk is redone here.
 *
 * Coverage:
 *  - the glyph set API: formats, replacement, freeing (all or nothing), padded rows;
 *  - A8 glyphs Over a solid and an image source, negative and positive origin
 *    offsets, advances in x and in y, deltas between elements, a glyph set switch
 *    (ids that exist in both sets), missing ids skipped without moving the pen;
 *  - the direct and the accumulated (mask format) paths with Over, Src, Xor and Add,
 *    and the claim that they differ where overlapping glyphs meet a non-Over op;
 *  - A1 glyphs (direct and accumulated, A1 and A8 masks) and ARGB glyphs with component
 *    alpha (A8R8G8B8 accumulated mask, and an A8 mask that unifies the alpha);
 *  - destinations A8R8G8B8, X8R8G8B8, A8 and A1; clipping at the destination edges and
 *    with a two-rectangle clip; a glyph origin pen start;
 *  - the error cases (bad formats, X8R8G8B8 mask format, NULL elements).
 * Every destination byte is decoded and compared with the reference, pixel by pixel.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterGlyph.h"
#include "testUtils.h"
#include "tests.h"

namespace {

////////////////////////////////////////////////////////////////////////////
// Our own 5x7 digit font: seven rows, the most significant of the five bits is the left
// pixel. Written here by hand.

const uint8 g_font[10][7] =
{
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E },   // 0
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E },   // 1
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F },   // 2
    { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E },   // 3
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 },   // 4
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E },   // 5
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E },   // 6
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 },   // 7
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E },   // 8
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }    // 9
};

const uint32 GLYPH_W = 5;
const uint32 GLYPH_H = 7;

////////////////////////////////////////////////////////////////////////////
// Reference: pixel arithmetic and the picture model (independent of the library)

// The packed read value of a pixel of format 'fmt' in 'bits' (row stride in bytes).
uint32 refRead(const uint8* bits, int32 stride, RasterCompFormat fmt, uint32 x, uint32 y)
{
    const uint8* row = bits + (int64)y * stride;
    if (fmt == RASTER_COMP_A8R8G8B8)
        return (uint32)row[4 * x] | ((uint32)row[4 * x + 1] << 8) |
               ((uint32)row[4 * x + 2] << 16) | ((uint32)row[4 * x + 3] << 24);
    if (fmt == RASTER_COMP_X8R8G8B8)
        return (uint32)row[4 * x] | ((uint32)row[4 * x + 1] << 8) |
               ((uint32)row[4 * x + 2] << 16) | 0xFF000000u;
    if (fmt == RASTER_COMP_A8)
        return (uint32)row[x] << 24;
    return (((row[x / 8] >> (x % 8)) & 1) != 0) ? 0xFF000000u : 0;
}

// The value a pixel holds after being stored in 'fmt' (what a later read returns).
uint32 refStore(RasterCompFormat fmt, uint32 v)
{
    switch (fmt)
    {
    case RASTER_COMP_A8R8G8B8: return v;
    case RASTER_COMP_X8R8G8B8: return (v & 0x00FFFFFF) | 0xFF000000u;
    case RASTER_COMP_A8:       return v & 0xFF000000u;
    default:                   return (((v >> 24) & 0xFF) >= 0x80) ? 0xFF000000u : 0;
    }
}

uint32 refMul(uint32 a, uint32 b)
{
    uint32 t = a * b + 128;
    return (t + (t >> 8)) >> 8;
}

uint32 refDiv(uint32 a, uint32 b)
{
    return (a * 255 + b / 2) / b;
}

uint32 refSat(uint32 x, uint32 y)
{
    uint32 sum = x + y;
    return (sum > 255) ? 255 : sum;
}

// Channel c (0 blue .. 3 alpha) of a 0xAARRGGBB value.
uint32 refChan(uint32 v, uint32 c)
{
    return (v >> (8 * c)) & 0xFF;
}

// One pixel: s source, d destination, m the mask (hasMask), perChannel selects the
// channels of m, else its alpha is used for every channel.
uint32 refCombine(uint32 op, uint32 s, uint32 d, bool hasMask, uint32 m, bool perChannel)
{
    uint32 da = refChan(d, 3);
    uint32 r = 0;
    for (uint32 c = 0; c < 4; c++)
    {
        uint32 mc = 255;
        if (hasMask)
            mc = perChannel ? refChan(m, c) : refChan(m, 3);
        uint32 sp = refMul(refChan(s, c), mc);
        uint32 sa = refMul(refChan(s, 3), mc);
        uint32 dc = refChan(d, c);
        uint32 out = 0;
        if (op == 0)
            out = 0;
        else if (op == 1)
            out = sp;
        else if (op == 2)
            out = dc;
        else if (op == 13)
        {
            uint32 free = 255 - da;
            uint32 scaled = sp;
            if (sa > free)
                scaled = refMul(sp, refDiv(free, sa));
            out = refSat(scaled, dc);
        }
        else
        {
            // Porter-Duff factors (Fa, Fb) of RENDER, scalar alpha form.
            uint32 fa = 0;
            uint32 fb = 0;
            switch (op)
            {
            case 3:  fa = 255;      fb = 255 - sa; break;   // Over
            case 4:  fa = 255 - da; fb = 255;      break;   // OverReverse
            case 5:  fa = da;       fb = 0;        break;   // In
            case 6:  fa = 0;        fb = sa;       break;   // InReverse
            case 7:  fa = 255 - da; fb = 0;        break;   // Out
            case 8:  fa = 0;        fb = 255 - sa; break;   // OutReverse
            case 9:  fa = da;       fb = 255 - sa; break;   // Atop
            case 10: fa = 255 - da; fb = sa;       break;   // AtopReverse
            case 11: fa = 255 - da; fb = 255 - sa; break;   // Xor
            default: fa = 255;      fb = 255;      break;   // Add
            }
            out = refSat(refMul(sp, fa), refMul(dc, fb));
        }
        r |= out << (8 * c);
    }
    return r;
}

// A picture of the test: a solid colour or a buffer with a repeat mode.
struct cPic
{
    bool solid;
    uint32 solidValue;
    RasterCompFormat fmt;
    uint32 w;
    uint32 h;
    int32 stride;
    RasterCompRepeat repeat;
    cArray<uint8> bits;
};

// Repeat mapping of one coordinate; false for a transparent pixel.
bool refMap(int64 v, uint32 size, RasterCompRepeat repeat, uint32& out)
{
    int64 n = size;
    if (repeat == RASTER_COMP_REPEAT_NONE)
    {
        if (v < 0 || v >= n)
            return false;
        out = (uint32)v;
    }
    else if (repeat == RASTER_COMP_REPEAT_PAD)
    {
        out = (uint32)(v < 0 ? 0 : (v >= n ? n - 1 : v));
    }
    else if (repeat == RASTER_COMP_REPEAT_REFLECT)
    {
        int64 p = 2 * n;
        int64 m = ((v % p) + p) % p;
        out = (uint32)(m >= n ? p - 1 - m : m);
    }
    else
    {
        out = (uint32)(((v % n) + n) % n);
    }
    return true;
}

uint32 refSample(const cPic& pic, int64 x, int64 y)
{
    if (pic.solid)
        return pic.solidValue;
    uint32 ix = 0;
    uint32 iy = 0;
    if (!refMap(x, pic.w, pic.repeat, ix) || !refMap(y, pic.h, pic.repeat, iy))
        return 0;
    return refRead(pic.bits.getBuffer(), pic.stride, pic.fmt, ix, iy);
}

////////////////////////////////////////////////////////////////////////////
// Glyph definitions and packing (the packing is the code under test's input only)

// The glyph as ARGB values per pixel (the canonical value of a set is refStore of it).
struct cGlyphDef
{
    uint32 id;
    uint32 w;
    uint32 h;
    int32 ox;
    int32 oy;
    int32 ax;
    int32 ay;
    cArray<uint32> px;
};

// Digit 'digit' as a glyph. 'full' is the coverage of an inked pixel; a clear pixel
// next to an inked one gets 0x60. argb selects three channels (premultiplied).
cGlyphDef makeDigit(uint32 id, uint32 digit, uint32 full, bool argb,
                    int32 ox, int32 oy, int32 ax, int32 ay)
{
    cGlyphDef g;
    g.id = id;
    g.w = GLYPH_W;
    g.h = GLYPH_H;
    g.ox = ox;
    g.oy = oy;
    g.ax = ax;
    g.ay = ay;
    g.px.changeSize(GLYPH_W * GLYPH_H);
    for (uint32 y = 0; y < GLYPH_H; y++)
        for (uint32 x = 0; x < GLYPH_W; x++)
        {
            bool ink = ((g_font[digit][y] >> (GLYPH_W - 1 - x)) & 1) != 0;
            bool nearInk = false;
            if (x > 0 && ((g_font[digit][y] >> (GLYPH_W - x)) & 1)) nearInk = true;
            if (x + 1 < GLYPH_W && ((g_font[digit][y] >> (GLYPH_W - 2 - x)) & 1)) nearInk = true;
            if (y > 0 && ((g_font[digit][y - 1] >> (GLYPH_W - 1 - x)) & 1)) nearInk = true;
            if (y + 1 < GLYPH_H && ((g_font[digit][y + 1] >> (GLYPH_W - 1 - x)) & 1)) nearInk = true;
            uint32 cov = ink ? full : (nearInk ? 0x60 : 0);
            uint32 v = cov << 24;
            if (argb)
                v = (cov << 24) | ((cov / 4) << 16) | ((cov / 2) << 8) | cov;
            g.px[y * GLYPH_W + x] = v;
        }
    return g;
}

// The number of packed bytes of a row of 'w' pixels in 'fmt'.
uint32 rowBytes(RasterCompFormat fmt, uint32 w)
{
    if (fmt == RASTER_COMP_A1)
        return (w + 7) / 8;
    if (fmt == RASTER_COMP_A8)
        return w;
    return 4 * w;
}

// Packs the glyph into 'out' (rows padded by 'pad' bytes) in format 'fmt'.
void packGlyph(const cGlyphDef& g, RasterCompFormat fmt, uint32 pad, cArray<uint8>& out,
               uint32& stride)
{
    uint32 row = rowBytes(fmt, g.w);
    stride = row + pad;
    out.changeSize(stride * g.h);
    uint8* bits = out.getBuffer();
    for (uint32 i = 0; i < stride * g.h; i++)
        bits[i] = 0xA5;   // padding filled with garbage on purpose
    for (uint32 y = 0; y < g.h; y++)
        for (uint32 x = 0; x < g.w; x++)
        {
            uint32 v = refStore(fmt, g.px[y * g.w + x]);
            uint8* p = bits + y * stride;
            if (fmt == RASTER_COMP_A1)
            {
                uint8 bit = (uint8)(1u << (x % 8));
                if (v != 0)
                    p[x / 8] |= bit;
                else
                    p[x / 8] &= (uint8)~bit;
            }
            else if (fmt == RASTER_COMP_A8)
            {
                p[x] = (uint8)(v >> 24);
            }
            else
            {
                p[4 * x] = (uint8)v;
                p[4 * x + 1] = (uint8)(v >> 8);
                p[4 * x + 2] = (uint8)(v >> 16);
                p[4 * x + 3] = (uint8)(v >> 24);
            }
        }
}

////////////////////////////////////////////////////////////////////////////
// A scene: two glyph sets, a list of elements, a source, a destination and a mask mode

struct cSetSpec
{
    RasterCompFormat fmt;
    uint32 pad;
    cArray<cGlyphDef> defs;
    cSetSpec() : fmt(RASTER_COMP_A8), pad(0) {}
};

struct cEltSpec
{
    bool isSwitch;
    uint32 set;          // the set of a switch element
    int32 dx;
    int32 dy;
    cArray<uint32> ids;
};

// A glyph placed by the reference walk.
struct cPlace
{
    uint32 set;
    uint32 def;
    int32 left;
    int32 top;
};

struct cCounts
{
    uint32 cases;
    uint32 pixels;
    uint32 mismatches;
    uint32 glyphs;
    cCounts() : cases(0), pixels(0), mismatches(0), glyphs(0) {}
};

struct cScene
{
    RasterPictOp op;
    cSetSpec sets[2];
    cArray<cEltSpec> elts;
    int32 startSet;      // -1: no set in force at the start
    cPic src;
    int32 srcX;
    int32 srcY;
    RasterCompFormat dstFmt;
    uint32 dstW;
    uint32 dstH;
    uint32 dstSeed;
    int32 dstX;          // the pen start
    int32 dstY;
    bool hasClip;
    cArray<cRasterRect> clip;
    bool accumulate;
    RasterCompFormat accFmt;
    cScene() : op(RASTER_PICT_OVER), startSet(0), srcX(0), srcY(0), dstFmt(RASTER_COMP_A8R8G8B8),
               dstW(0), dstH(0), dstSeed(1), dstX(0), dstY(0), hasClip(false),
               accumulate(false), accFmt(RASTER_COMP_A8) {}
};

uint32 glyphRandom(uint32& seed)
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}

// A source picture of random bytes.
cPic randomPic(uint32 seed, RasterCompFormat fmt, uint32 w, uint32 h, RasterCompRepeat repeat)
{
    cPic p;
    p.solid = false;
    p.solidValue = 0;
    p.fmt = fmt;
    p.w = w;
    p.h = h;
    p.repeat = repeat;
    uint32 row = rowBytes(fmt, w);
    p.stride = (int32)row;
    p.bits.changeSize(row * h);
    for (uint32 i = 0; i < row * h; i++)
        p.bits[i] = (uint8)glyphRandom(seed);
    return p;
}

cPic solidPic(uint32 argb)
{
    cPic p;
    p.solid = true;
    p.solidValue = argb;
    p.fmt = RASTER_COMP_A8R8G8B8;
    p.w = 0;
    p.h = 0;
    p.stride = 0;
    p.repeat = RASTER_COMP_REPEAT_NORMAL;
    return p;
}

// The result of one run: the destination bytes and the reference's model.
struct cRun
{
    cArray<uint8> bits;
    uint32 drawn;
};

// Visibility of a destination pixel: inside one of the rectangles.
bool insideRects(const cArray<cRasterRect>& rs, int32 x, int32 y)
{
    for (uint32 i = 0; i < rs.getSize(); i++)
        if (x >= rs[i].left && x < rs[i].right && y >= rs[i].top && y < rs[i].bottom)
            return true;
    return false;
}

// The reference walk and composite. Returns the pixel model (read values) of the
// destination after the request, from the destination's initial bytes.
void referenceRun(const cScene& s, const cArray<uint32>& before, cArray<uint32>& model,
                  uint32& drawn)
{
    // Pass 1: placements, by linear search in the definitions.
    cArray<cPlace> places;
    int32 set = s.startSet;
    int32 penX = s.dstX;
    int32 penY = s.dstY;
    for (uint32 e = 0; e < s.elts.getSize(); e++)
    {
        const cEltSpec& elt = s.elts[e];
        if (elt.isSwitch)
        {
            set = (int32)elt.set;
            continue;
        }
        penX += elt.dx;
        penY += elt.dy;
        for (uint32 i = 0; i < elt.ids.getSize(); i++)
        {
            if (set < 0)
                continue;
            const cSetSpec& ss = s.sets[set];
            for (uint32 d = 0; d < ss.defs.getSize(); d++)
            {
                const cGlyphDef& g = ss.defs[d];
                if (g.id != elt.ids[i])
                    continue;
                cPlace p;
                p.set = (uint32)set;
                p.def = d;
                p.left = penX - g.ox;
                p.top = penY - g.oy;
                if (g.w != 0 && g.h != 0)
                {
                    places.append(p);
                }
                penX += g.ax;
                penY += g.ay;
                break;
            }
        }
    }
    drawn = places.getSize();
    model = before;
    if (places.getSize() == 0)
        return;

    // Visibility: the destination bounds and the clip.
    const uint32 dw = s.dstW;
    const uint32 dh = s.dstH;
    cArray<cRasterRect> rects;
    if (s.hasClip)
        rects = s.clip;
    else
        rects.append(cRasterRect(0, 0, (int32)dw, (int32)dh));
    // An unclipped destination is the whole bounds; a clipped one may still be bounded.
    if (s.hasClip)
    {
        cArray<cRasterRect> clipped;
        for (uint32 i = 0; i < rects.getSize(); i++)
        {
            cRasterRect r = rects[i];
            cRasterRect bounds(0, 0, (int32)dw, (int32)dh);
            if (r.intersect(bounds))
                clipped.append(r);
        }
        rects = clipped;
    }
    if (s.accumulate)
    {
        // The union of the glyph rectangles and the summed mask on it.
        int32 l = places[0].left, t = places[0].top, r = 0, b = 0;
        bool allArgb = true;
        for (uint32 k = 0; k < places.getSize(); k++)
        {
            const cPlace& p = places[k];
            const cGlyphDef& g = s.sets[p.set].defs[p.def];
            if (p.left < l) l = p.left;
            if (p.top < t) t = p.top;
            if ((int32)(p.left + g.w) > r || k == 0) r = p.left + (int32)g.w;
            if ((int32)(p.top + g.h) > b || k == 0) b = p.top + (int32)g.h;
            if (s.sets[p.set].fmt != RASTER_COMP_A8R8G8B8)
                allArgb = false;
        }
        uint32 mw = (uint32)(r - l);
        uint32 mh = (uint32)(b - t);
        cArray<uint32> acc;
        acc.changeSize(mw * mh);
        for (uint32 i = 0; i < mw * mh; i++)
            acc[i] = 0;
        for (uint32 k = 0; k < places.getSize(); k++)
        {
            const cPlace& p = places[k];
            const cGlyphDef& g = s.sets[p.set].defs[p.def];
            RasterCompFormat gf = s.sets[p.set].fmt;
            for (uint32 y = 0; y < g.h; y++)
                for (uint32 x = 0; x < g.w; x++)
                {
                    uint32& a = acc[(uint32)(p.top - t + (int32)y) * mw + (uint32)(p.left - l + (int32)x)];
                    uint32 gv = refStore(gf, g.px[y * g.w + x]);
                    uint32 sum = 0;
                    for (uint32 c = 0; c < 4; c++)
                        sum |= refSat(refChan(gv, c), refChan(a, c)) << (8 * c);
                    a = refStore(s.accFmt, sum);
                }
        }
        bool perChannel = (s.accFmt == RASTER_COMP_A8R8G8B8) && allArgb;
        for (uint32 y = 0; y < mh; y++)
            for (uint32 x = 0; x < mw; x++)
            {
                int32 dx = l + (int32)x;
                int32 dy = t + (int32)y;
                if (dx < 0 || dy < 0 || (uint32)dx >= dw || (uint32)dy >= dh)
                    continue;
                if (!insideRects(rects, dx, dy))
                    continue;
                // Source point: x - dstX + srcX with the pen start.
                uint32 sv = refSample(s.src, (int64)dx - s.dstX + s.srcX, (int64)dy - s.dstY + s.srcY);
                uint32 m = acc[y * mw + x];
                uint32 d = model[(uint32)dy * dw + (uint32)dx];
                model[(uint32)dy * dw + (uint32)dx] = refStore(s.dstFmt, refCombine(s.op, sv, d, true, m, perChannel));
            }
        return;
    }

    // Direct: each glyph in order, its own rectangle.
    for (uint32 k = 0; k < places.getSize(); k++)
    {
        const cPlace& p = places[k];
        const cGlyphDef& g = s.sets[p.set].defs[p.def];
        RasterCompFormat gf = s.sets[p.set].fmt;
        bool perChannel = (gf == RASTER_COMP_A8R8G8B8);
        for (uint32 y = 0; y < g.h; y++)
            for (uint32 x = 0; x < g.w; x++)
            {
                int32 dx = p.left + (int32)x;
                int32 dy = p.top + (int32)y;
                if (dx < 0 || dy < 0 || (uint32)dx >= dw || (uint32)dy >= dh)
                    continue;
                if (!insideRects(rects, dx, dy))
                    continue;
                uint32 sv = refSample(s.src, (int64)dx - s.dstX + s.srcX, (int64)dy - s.dstY + s.srcY);
                uint32 m = refStore(gf, g.px[y * g.w + x]);
                uint32 d = model[(uint32)dy * dw + (uint32)dx];
                model[(uint32)dy * dw + (uint32)dx] = refStore(s.dstFmt, refCombine(s.op, sv, d, true, m, perChannel));
            }
    }
}

// Runs the scene through the library, compares it with the reference and returns the
// library's destination bytes.
cRun runScene(const cScene& s, cCounts& counts)
{
    // The sets, packed.
    cRasterGlyphSet set0(s.sets[0].fmt);
    cRasterGlyphSet set1(s.sets[1].fmt);
    cRasterGlyphSet* sets[2] = { &set0, &set1 };
    for (uint32 k = 0; k < 2; k++)
        for (uint32 i = 0; i < s.sets[k].defs.getSize(); i++)
        {
            const cGlyphDef& g = s.sets[k].defs[i];
            cArray<uint8> packed;
            uint32 stride = 0;
            packGlyph(g, s.sets[k].fmt, s.sets[k].pad, packed, stride);
            sets[k]->addGlyph(g.id, g.w, g.h, g.ox, g.oy, g.ax, g.ay, packed.getBuffer(), stride);
        }

    // The elements.
    cArray<RasterGlyphElt> elts;
    for (uint32 e = 0; e < s.elts.getSize(); e++)
    {
        const cEltSpec& spec = s.elts[e];
        if (spec.isSwitch)
            elts.append(RasterGlyphElt::makeSwitch(sets[spec.set]));
        else
            elts.append(RasterGlyphElt::makeGlyphs(spec.dx, spec.dy, spec.ids.getBuffer(),
                                                   spec.ids.getSize()));
    }
    const cRasterGlyphSet* start = (s.startSet < 0) ? NULL : sets[s.startSet];

    // The source and the destination.
    cRasterCompImage src = s.src.solid
        ? cRasterCompImage::makeSolid(s.src.solidValue)
        : cRasterCompImage::makeImage(s.src.bits.getBuffer(), s.src.w, s.src.h, s.src.stride,
                                      s.src.fmt, s.src.repeat);
    uint32 dstRow = rowBytes(s.dstFmt, s.dstW);
    cRun run;
    run.bits.changeSize(dstRow * s.dstH);
    uint32 seed = s.dstSeed;
    for (uint32 i = 0; i < dstRow * s.dstH; i++)
        run.bits[i] = (uint8)glyphRandom(seed);
    cArray<uint32> before;
    before.changeSize(s.dstW * s.dstH);
    for (uint32 y = 0; y < s.dstH; y++)
        for (uint32 x = 0; x < s.dstW; x++)
            before[y * s.dstW + x] = refRead(run.bits.getBuffer(), (int32)dstRow, s.dstFmt, x, y);

    cRasterCompImage dst = cRasterCompImage::makeImage(run.bits.getBuffer(), s.dstW, s.dstH,
                                                       (int32)dstRow, s.dstFmt,
                                                       RASTER_COMP_REPEAT_NONE);
    if (s.hasClip)
        dst.setClip(s.clip.getBuffer(), s.clip.getSize());

    RasterCompFormat accFmt = s.accFmt;
    run.drawn = rasterCompositeGlyphs(s.op, src, s.srcX, s.srcY, dst, s.dstX, s.dstY, start,
                                      s.accumulate ? &accFmt : NULL,
                                      elts.getBuffer(), elts.getSize());

    // The reference.
    cArray<uint32> model;
    uint32 refDrawn = 0;
    referenceRun(s, before, model, refDrawn);
    TESTS_ASSERT(refDrawn == run.drawn);
    counts.glyphs += run.drawn;
    for (uint32 y = 0; y < s.dstH; y++)
        for (uint32 x = 0; x < s.dstW; x++)
        {
            uint32 got = refRead(run.bits.getBuffer(), (int32)dstRow, s.dstFmt, x, y);
            counts.pixels++;
            // A1 destinations keep the exact comparison: one level can flip a threshold bit.
            uint32 tol = (s.dstFmt == RASTER_COMP_A1) ? 0 : fastTolerance(RASTER_FAST_COMPOSITE_MAX_ERROR);
            if (!nearPixel(got, model[y * s.dstW + x], tol))
                counts.mismatches++;
        }
    counts.cases++;
    return run;
}

// The number of destination bytes that differ between two runs of one scene.
uint32 countDifferentPixels(const cRun& a, const cRun& b, const cScene& s)
{
    uint32 row = rowBytes(s.dstFmt, s.dstW);
    uint32 diff = 0;
    for (uint32 y = 0; y < s.dstH; y++)
        for (uint32 x = 0; x < s.dstW; x++)
            if (refRead(a.bits.getBuffer(), (int32)row, s.dstFmt, x, y) !=
                refRead(b.bits.getBuffer(), (int32)row, s.dstFmt, x, y))
                diff++;
    return diff;
}

// Builds an element list.
cEltSpec glyphElt(int32 dx, int32 dy, uint32 n, const uint32* ids)
{
    cEltSpec e;
    e.isSwitch = false;
    e.set = 0;
    e.dx = dx;
    e.dy = dy;
    e.ids.changeSize(n);
    for (uint32 i = 0; i < n; i++)
        e.ids[i] = ids[i];
    return e;
}

cEltSpec switchElt(uint32 set)
{
    cEltSpec e;
    e.isSwitch = true;
    e.set = set;
    e.dx = 0;
    e.dy = 0;
    return e;
}

// The digits 0..9 as ids 0..9 in one set.
void addDigits(cSetSpec& set, uint32 firstId, uint32 digits, uint32 full, bool argb,
               int32 ox, int32 oy, int32 ax, int32 ay)
{
    set.defs.changeSize(0);
    for (uint32 d = 0; d < digits; d++)
        set.defs.append(makeDigit(firstId + d, d, full, argb, ox, oy, ax, ay));
}

////////////////////////////////////////////////////////////////////////////
// The set of cases

void test_api(cCounts& counts)
{
    // Formats: A1, A8 and ARGB32 only.
    TESTS_ALL_EXCEPTION(cRasterGlyphSet bad(RASTER_COMP_X8R8G8B8));
    cRasterGlyphSet set(RASTER_COMP_A8);
    TESTS_ASSERT(set.getFormat() == RASTER_COMP_A8);
    TESTS_ASSERT(set.getCount() == 0);

    // AddGlyphs in any order, then lookup by id.
    uint8 a[8 * 2];
    for (uint32 i = 0; i < 16; i++)
        a[i] = (uint8)(i * 13);
    uint32 order[5] = { 40, 7, 300, 1, 12 };
    for (uint32 i = 0; i < 5; i++)
        set.addGlyph(order[i], 8, 2, 1, 1, 8, 0, a, 8);
    TESTS_ASSERT(set.getCount() == 5);
    for (uint32 i = 0; i < 5; i++)
        TESTS_ASSERT(set.findGlyph(order[i]) != NULL);
    TESTS_ASSERT(set.findGlyph(41) == NULL);
    TESTS_ASSERT(set.findGlyph(0) == NULL);

    // Adding an existing id replaces the glyph (its metrics and pixels).
    set.addGlyph(7, 3, 1, -2, 4, 3, 1, a, 3);
    TESTS_ASSERT(set.getCount() == 5);
    const cRasterGlyph* g7 = set.findGlyph(7);
    TESTS_ASSERT(g7 != NULL);
    TESTS_ASSERT(g7->getWidth() == 3);
    TESTS_ASSERT(g7->getOriginX() == -2);
    TESTS_ASSERT(g7->getOriginY() == 4);
    TESTS_ASSERT(g7->getAdvanceX() == 3);
    TESTS_ASSERT(g7->getAdvanceY() == 1);
    // A padded row (stride 8 for 3 pixels) is copied without its padding.
    TESTS_ASSERT(g7->getStride() == 3);
    TESTS_ASSERT(g7->getBits()[0] == a[0]);
    TESTS_ASSERT(g7->getBits()[2] == a[2]);

    // FreeGlyphs: a missing id frees nothing and reports false.
    uint32 bad[2] = { 1, 999 };
    TESTS_ASSERT(!set.freeGlyphs(bad, 2));
    TESTS_ASSERT(set.getCount() == 5);
    TESTS_ASSERT(set.findGlyph(1) != NULL);
    uint32 good[2] = { 1, 40 };
    TESTS_ASSERT(set.freeGlyphs(good, 2));
    TESTS_ASSERT(set.getCount() == 3);
    TESTS_ASSERT(set.findGlyph(1) == NULL);
    TESTS_ASSERT(set.findGlyph(7) != NULL && set.findGlyph(12) != NULL && set.findGlyph(300) != NULL);
    // A NULL pixel pointer for a non-empty glyph is rejected.
    TESTS_EXCEPTION(set.addGlyph(9, 2, 2, 0, 0, 0, 0, NULL, 2));
    TESTS_EXCEPTION(set.addGlyph(9, 2, 2, 0, 0, 0, 0, a, 1));
    // An empty glyph stores metrics only.
    set.addGlyph(9, 0, 0, 0, 0, 5, 0, NULL, 0);
    TESTS_ASSERT(set.findGlyph(9) != NULL && set.findGlyph(9)->getAdvanceX() == 5);

    // A1 packing: one byte per 8 pixels.
    cRasterGlyphSet bits(RASTER_COMP_A1);
    uint8 one[2] = { 0x05, 0x80 };
    bits.addGlyph(3, 9, 1, 0, 0, 9, 0, one, 2);
    TESTS_ASSERT(bits.findGlyph(3)->getStride() == 2);

    // A rejected X8R8G8B8 mask format.
    RasterCompFormat x8 = RASTER_COMP_X8R8G8B8;
    cRasterCompImage dst;
    cRasterCompImage src = cRasterCompImage::makeSolid(0xFFFFFFFF);
    RasterGlyphElt none = RasterGlyphElt::makeGlyphs(0, 0, NULL, 0);
    TESTS_EXCEPTION(rasterCompositeGlyphs(RASTER_PICT_OVER, src, 0, 0, dst, 0, 0, &set, &x8,
                                          &none, 1));
    TESTS_EXCEPTION(rasterCompositeGlyphs(RASTER_PICT_OVER, src, 0, 0, dst, 0, 0, &set, NULL,
                                          NULL, 1));
    counts.cases++;
}

void test_digits(cCounts& counts)
{
    // A8 digits over a solid, origin offsets (negative and positive), x and y advances,
    // deltas between elements, the whole set of digits. Several destination formats.
    uint32 allIds[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    uint32 some[3] = { 3, 1, 4 };
    uint32 col[4] = { 5, 6, 7, 8 };
    uint32 holes[5] = { 0, 77, 2, 99999, 4 };

    cScene s;
    addDigits(s.sets[0], 0, 10, 255, false, 1, 6, 6, 0);
    s.sets[0].fmt = RASTER_COMP_A8;
    s.sets[0].pad = 0;
    s.sets[1].fmt = RASTER_COMP_A8;
    s.sets[1].pad = 0;
    s.startSet = 0;
    s.op = RASTER_PICT_OVER;
    s.src = solidPic(0xFF2040C0);
    s.dstFmt = RASTER_COMP_A8R8G8B8;
    s.dstW = 64;
    s.dstH = 20;
    s.dstSeed = 11;
    s.dstX = 0;
    s.dstY = 0;
    s.elts.append(glyphElt(3, 8, 10, allIds));           // a line of ten digits
    s.elts.append(glyphElt(-4, 9, 3, some));            // a negative delta
    s.elts.append(glyphElt(40, -3, 4, col));            // a second line (deltas)
    s.elts.append(glyphElt(0, 0, 5, holes));            // missing ids: 77, 99999
    cRun r1 = runScene(s, counts);
    TESTS_ASSERT(r1.drawn == 10 + 3 + 4 + 3);

    // The same walk with negative origin offsets and an image source (repeat NORMAL,
    // srcX/srcY non-zero), over an X8R8G8B8 destination.
    cScene t = s;
    addDigits(t.sets[0], 0, 10, 200, false, -2, -1, 4, 2);
    t.src = randomPic(5, RASTER_COMP_A8R8G8B8, 7, 5, RASTER_COMP_REPEAT_NORMAL);
    t.srcX = -3;
    t.srcY = 2;
    t.dstFmt = RASTER_COMP_X8R8G8B8;
    t.dstX = 2;
    t.dstY = 1;
    t.dstSeed = 12;
    runScene(t, counts);

    // Advances in y only (a column), Src clears each glyph rectangle.
    cScene u = s;
    addDigits(u.sets[0], 0, 10, 255, false, 0, 6, 0, 8);
    u.op = RASTER_PICT_SRC;
    u.src = randomPic(6, RASTER_COMP_A8R8G8B8, 4, 4, RASTER_COMP_REPEAT_PAD);
    u.srcX = 1;
    u.srcY = -2;
    u.elts.changeSize(0);
    u.elts.append(glyphElt(2, 0, 4, col));
    u.elts.append(glyphElt(10, -2, 2, some + 1));
    u.dstFmt = RASTER_COMP_A8;
    u.dstSeed = 13;
    runScene(u, counts);

    // Reflect and none repeat for the image, Over, A8R8G8B8 destination.
    cScene v = s;
    v.src = randomPic(7, RASTER_COMP_A8R8G8B8, 3, 3, RASTER_COMP_REPEAT_REFLECT);
    v.srcX = -5;
    v.srcY = 4;
    v.dstSeed = 14;
    runScene(v, counts);
    v.src.repeat = RASTER_COMP_REPEAT_NONE;
    v.dstSeed = 15;
    runScene(v, counts);
    v.src.repeat = RASTER_COMP_REPEAT_PAD;
    v.dstSeed = 16;
    runScene(v, counts);
}

void test_switch(cCounts& counts)
{
    // Set 0: A8 digits 0..4 (ids 0..4). Set 1: A1 digits 5..9 with the ids 1..5, so the
    // same ids mean different glyphs in the two sets. Set 1 has padded rows.
    cScene s;
    addDigits(s.sets[0], 0, 5, 255, false, 1, 6, 6, 0);
    s.sets[0].pad = 1;
    s.sets[1].fmt = RASTER_COMP_A1;
    s.sets[1].pad = 3;
    s.sets[1].defs.changeSize(0);
    for (uint32 d = 0; d < 5; d++)
        s.sets[1].defs.append(makeDigit(1 + d, 5 + d, 255, false, 2, 5, 6, 0));
    s.sets[0].fmt = RASTER_COMP_A8;
    s.startSet = 0;
    s.op = RASTER_PICT_OVER;
    s.src = solidPic(0xFF102030);
    s.dstFmt = RASTER_COMP_A8R8G8B8;
    s.dstW = 56;
    s.dstH = 16;
    s.dstSeed = 21;
    uint32 a[3] = { 0, 1, 2 };
    uint32 b[3] = { 1, 2, 3 };
    uint32 c[2] = { 4, 5 };
    s.elts.append(glyphElt(2, 8, 3, a));          // set 0: digits 0, 1, 2
    s.elts.append(switchElt(1));                  // set 1
    s.elts.append(glyphElt(4, 0, 3, b));          // set 1: ids 1..3 = digits 5, 6, 7
    s.elts.append(switchElt(0));                  // back to set 0
    s.elts.append(glyphElt(-1, -2, 2, c));        // set 0: id 4 and a missing id 5
    s.elts.append(switchElt(1));
    s.elts.append(glyphElt(0, 9, 2, c));          // set 1: ids 4 and 5 are digits 8 and 9
    runScene(s, counts);

    // A switch at the very start (no start set) skips the glyphs before it.
    cScene t = s;
    t.startSet = -1;
    t.dstSeed = 22;
    t.elts.changeSize(0);
    t.elts.append(glyphElt(0, 0, 3, a));          // no set: skipped
    t.elts.append(switchElt(1));
    t.elts.append(glyphElt(3, 3, 3, b));
    cRun r = runScene(t, counts);
    TESTS_ASSERT(r.drawn == 3);
}

void test_overlap(cCounts& counts)
{
    // Digits with an x advance of 2 overlap each other: the direct and the accumulated
    // paths differ for ops other than Over. Both must match the reference.
    uint32 ids[6] = { 0, 1, 2, 3, 4, 5 };
    cScene s;
    addDigits(s.sets[0], 0, 6, 255, false, 0, 0, 2, 0);
    s.sets[0].fmt = RASTER_COMP_A8;
    s.sets[0].pad = 0;
    s.startSet = 0;
    s.elts.append(glyphElt(1, 1, 6, ids));
    s.src = solidPic(0xB0C08040);
    s.dstFmt = RASTER_COMP_A8R8G8B8;
    s.dstW = 24;
    s.dstH = 12;
    s.dstSeed = 31;
    uint32 ops[3] = { RASTER_PICT_XOR, RASTER_PICT_SRC, RASTER_PICT_ADD };
    uint32 total = 0;
    for (uint32 k = 0; k < 3; k++)
    {
        s.op = (RasterPictOp)ops[k];
        s.accumulate = false;
        cRun direct = runScene(s, counts);
        s.accumulate = true;
        s.accFmt = RASTER_COMP_A8;
        cRun acc = runScene(s, counts);
        uint32 diff = countDifferentPixels(direct, acc, s);
        cout << "rasterGlyph: op " << ops[k] << " overlapping digits, direct vs accumulated "
             << diff << " pixels differ" << endl;
        TESTS_ASSERT(diff > 0);
        total += diff;
    }
    // Over: the two agree (the sum of Over coverages is the same as the sequence).
    s.op = RASTER_PICT_OVER;
    s.accumulate = false;
    cRun over = runScene(s, counts);
    s.accumulate = true;
    cRun overAcc = runScene(s, counts);
    cout << "rasterGlyph: op Over, direct vs accumulated " << countDifferentPixels(over, overAcc, s)
         << " pixels differ" << endl;
    cout << "rasterGlyph: overlapping total " << total << endl;
}

void test_a1(cCounts& counts)
{
    // A1 glyphs (packed one bit per pixel, padded rows) over A8 and ARGB destinations.
    uint32 ids[5] = { 0, 2, 4, 6, 8 };
    cScene s;
    addDigits(s.sets[0], 0, 10, 255, false, 1, 6, 6, 0);
    s.sets[0].fmt = RASTER_COMP_A1;
    s.sets[0].pad = 2;
    s.startSet = 0;
    s.elts.append(glyphElt(1, 2, 5, ids));
    s.elts.append(glyphElt(-3, 8, 4, ids + 1));
    s.src = solidPic(0xFF804020);
    s.dstFmt = RASTER_COMP_A8;
    s.dstW = 40;
    s.dstH = 16;
    s.dstSeed = 41;
    s.op = RASTER_PICT_OVER;
    runScene(s, counts);
    s.accumulate = true;
    s.accFmt = RASTER_COMP_A1;
    runScene(s, counts);
    s.accFmt = RASTER_COMP_A8;
    runScene(s, counts);
    s.op = RASTER_PICT_XOR;
    s.dstFmt = RASTER_COMP_A8R8G8B8;
    s.dstSeed = 42;
    runScene(s, counts);
    s.accumulate = false;
    runScene(s, counts);
    s.op = RASTER_PICT_SRC;
    s.dstFmt = RASTER_COMP_A1;
    s.src = randomPic(9, RASTER_COMP_A8, 5, 5, RASTER_COMP_REPEAT_NORMAL);
    s.dstSeed = 43;
    runScene(s, counts);
}

void test_argb(cCounts& counts)
{
    // ARGB glyphs: component alpha in the direct path and with an ARGB mask; an A8 mask
    // unifies the alpha.
    uint32 ids[4] = { 0, 1, 2, 3 };
    cScene s;
    addDigits(s.sets[0], 0, 4, 255, true, 1, 6, 6, 0);
    s.sets[0].fmt = RASTER_COMP_A8R8G8B8;
    s.sets[0].pad = 0;
    s.startSet = 0;
    s.elts.append(glyphElt(2, 8, 4, ids));
    s.elts.append(glyphElt(0, 10, 4, ids));
    s.src = solidPic(0xFF3366CC);
    s.dstFmt = RASTER_COMP_A8R8G8B8;
    s.dstW = 30;
    s.dstH = 16;
    s.dstSeed = 51;
    s.op = RASTER_PICT_OVER;
    runScene(s, counts);
    s.op = RASTER_PICT_ATOP;
    runScene(s, counts);
    s.op = RASTER_PICT_SRC;
    s.accumulate = true;
    s.accFmt = RASTER_COMP_A8R8G8B8;
    cRun comp = runScene(s, counts);
    s.accFmt = RASTER_COMP_A8;
    cRun unified = runScene(s, counts);
    cout << "rasterGlyph: ARGB Src, ARGB mask vs A8 mask " << countDifferentPixels(comp, unified, s)
         << " pixels differ" << endl;
    s.accumulate = false;
    s.op = RASTER_PICT_OVER;
    s.src = randomPic(10, RASTER_COMP_A8R8G8B8, 6, 6, RASTER_COMP_REPEAT_NORMAL);
    s.srcX = 4;
    s.srcY = 1;
    s.dstSeed = 52;
    runScene(s, counts);
    s.op = RASTER_PICT_IN_REVERSE;
    s.dstFmt = RASTER_COMP_X8R8G8B8;
    s.dstSeed = 53;
    runScene(s, counts);
}

void test_clip(cCounts& counts)
{
    // Glyphs run off every edge of a small destination; with a two-rectangle clip.
    uint32 ids[6] = { 0, 1, 2, 3, 4, 5 };
    cScene s;
    addDigits(s.sets[0], 0, 6, 255, false, 0, 0, 5, 0);
    s.sets[0].fmt = RASTER_COMP_A8;
    s.sets[0].pad = 0;
    s.startSet = 0;
    s.elts.append(glyphElt(-9, 2, 3, ids));
    s.elts.append(glyphElt(20, 3, 6, ids));
    s.elts.append(glyphElt(-2, 8, 2, ids + 2));
    s.src = randomPic(60, RASTER_COMP_A8R8G8B8, 10, 10, RASTER_COMP_REPEAT_PAD);
    s.srcX = 2;
    s.srcY = -3;
    s.dstFmt = RASTER_COMP_A8R8G8B8;
    s.dstW = 24;
    s.dstH = 12;
    s.dstSeed = 61;
    s.dstX = 1;
    s.dstY = 2;
    s.op = RASTER_PICT_OVER;
    runScene(s, counts);
    s.op = RASTER_PICT_XOR;
    runScene(s, counts);
    s.accumulate = true;
    s.accFmt = RASTER_COMP_A8;
    runScene(s, counts);

    // A clip of two rectangles (one of them partly outside the destination).
    cRasterRect rects[2] = { cRasterRect(0, 0, 10, 6), cRasterRect(12, 4, 40, 12) };
    s.hasClip = true;
    s.clip.changeSize(2);
    s.clip[0] = rects[0];
    s.clip[1] = rects[1];
    s.op = RASTER_PICT_SRC;
    s.accumulate = false;
    runScene(s, counts);
    s.accumulate = true;
    s.accFmt = RASTER_COMP_A1;
    s.dstFmt = RASTER_COMP_A8;
    s.dstSeed = 62;
    runScene(s, counts);

    // An empty clip writes nothing.
    s.clip.changeSize(0);
    s.dstSeed = 63;
    runScene(s, counts);
}

} // namespace

class cTestRasterGlyph : public cTestObject
{
public:
    virtual void test()
    {
        cCounts counts;
        test_api(counts);
        test_digits(counts);
        test_switch(counts);
        test_overlap(counts);
        test_a1(counts);
        test_argb(counts);
        test_clip(counts);
        cout << "rasterGlyph: " << counts.cases << " cases, " << counts.glyphs << " glyphs drawn, "
             << counts.pixels << " pixels compared, " << counts.mismatches << " mismatches" << endl;
        TESTS_ASSERT(counts.mismatches == 0);
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterGlyph g_globalTestRasterGlyph;
