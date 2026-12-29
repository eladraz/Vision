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
 * rasterBlit.cpp
 *
 * GDI blits: BitBlt and PatBlt with a brush, StretchBlt,
 * MaskBlt and TransparentBlt. One engine walks the visible destination pixels,
 * maps each to a source block, reduces it, converts it with the mono/color
 * rules, takes the brush pixel and applies the ROP3.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterInternal.h"
#include "Vision/raster/rasterBlit.h"

// How the source block of one destination pixel is reduced
enum BlitReduce
{
    BLIT_CORNER = 0,   // the first pixel of the block (COLORONCOLOR, BitBlt)
    BLIT_AND    = 1,   // BLACKONWHITE
    BLIT_OR     = 2,   // WHITEONBLACK
    BLIT_AVERAGE = 3   // HALFTONE
};

// One axis: output index k covers the source positions [a, b)
struct cBlitAxis
{
    int64 outSize;    // |destination extent|, at least 1
    int64 srcSize;    // |source extent|
    int64 srcStart;   // source coordinate of position 0
    int64 dir;        // +1, or -1 for a mirrored source
    int64 dstStart;   // destination coordinate of output 0
    bool dstMirror;   // a negative destination extent
};

// The whole job of one blit
struct cBlitPlan
{
    cRasterSurface* dst;
    const cRasterBlit* params;
    const cRasterSurface* src;   // NULL when the ROPs do not read the source
    const cRasterSurface* mask;  // MaskBlt only
    int64 mx, my;
    cBlitAxis x, y;
    uint32 rop3;                 // the ROP (foreground ROP for MaskBlt)
    uint32 rop3Back;             // MaskBlt: the background ROP
    uint32 reduce;               // BlitReduce
    bool hasKey;                 // TransparentBlt: the key color is skipped
    color key;
    pixelFormat keyPixel;        // the key converted to the source format
    bool raw;                    // source pixels are used as they are
    bool needPattern;            // the brush (or pattern pixel) is read

    cBlitPlan() : dst(NULL), params(NULL), src(NULL), mask(NULL), mx(0), my(0),
                  rop3(0), rop3Back(0), reduce(BLIT_CORNER), hasKey(false), keyPixel(0), raw(false),
                  needPattern(false)
    {
        key.red = key.green = key.blue = key.alpha = 0;
    }
};

static bool sameRgb(const color& a, const color& b)
{
    return (a.red == b.red) && (a.green == b.green) && (a.blue == b.blue);
}
// True if two palette surfaces have different palettes
static bool blitPalettesDiffer(const cRasterSurface& a, const cRasterSurface& b)
{
    if (!a.getFormat().isPalette())
        return false;
    uint32 n = a.getPaletteSize();
    if (n != b.getPaletteSize())
        return true;
    for (uint32 i = 0; i < n; i++)
    {
        color ca, cb;
        a.getPaletteEntry(i, ca);
        b.getPaletteEntry(i, cb);
        if (!sameRgb(ca, cb))
            return true;
    }
    return false;
}

// The raw destination pixel of the source pixel 'v' (the mono/color rules)
static pixelFormat mapPixel(const cBlitPlan& plan, pixelFormat v)
{
    const cRasterSurface& src = *plan.src;
    cRasterSurface& dst = *plan.dst;
    uint32 sb = src.getBitsPerPixel();
    uint32 db = dst.getBitsPerPixel();
    uint32 mask = dst.getFormat().pixelMask();
    const cRasterBlit& p = *plan.params;
    if ((sb == 1) && (db != 1))
        return ((v & 1) ? p.bkColor : p.textColor) & mask;
    if ((db == 1) && (sb != 1))
    {
        color rgb;
        src.rgbFromPixel(v, rgb);
        return sameRgb(rgb, p.srcBkColor) ? 1 : 0;
    }
    if (plan.raw)
        return v & mask;
    return rasterConvertPixel(src, v, dst) & mask;
}

// Source coordinates [lo, hi) of output k, and the corner coordinate
static void axisRange(const cBlitAxis& ax, int64 k, int64& lo, int64& hi, int64& corner)
{
    int64 a = k * ax.srcSize / ax.outSize;
    int64 b = (k + 1) * ax.srcSize / ax.outSize;
    if (b <= a)
        b = a + 1;
    corner = ax.srcStart + ax.dir * a;
    if (ax.dir > 0)
    {
        lo = ax.srcStart + a;
        hi = ax.srcStart + b;
    } else
    {
        lo = ax.srcStart - b + 1;
        hi = ax.srcStart - a + 1;
    }
}

static int64 dstCoord(const cBlitAxis& ax, int64 k)
{
    return ax.dstMirror ? (ax.dstStart - k) : (ax.dstStart + k);
}

// The mapped source value of output (i, j); false if nothing is drawn there
struct cAxisCell
{
    int64 lo, hi, corner;
};

static bool sourceAt(const cBlitPlan& plan, const cAxisCell& cx, const cAxisCell& cy,
                     pixelFormat& out)
{
    const cRasterSurface& src = *plan.src;
    int64 clo = cx.lo, chi = cx.hi, cc = cx.corner;
    int64 rlo = cy.lo, rhi = cy.hi, rc = cy.corner;
    int64 sw = src.getWidth(), sh = src.getHeight();

    if (plan.reduce == BLIT_CORNER)
    {
        if ((cc < 0) || (cc >= sw) || (rc < 0) || (rc >= sh))
            return false;
        pixelFormat v = 0;
        src.peekPixel((int32)cc, (int32)rc, v);
        // The key is compared in the source format (a 565 source matches the
        // key after quantisation), as GDI compares device colors
        if (plan.hasKey && (v == plan.keyPixel))
            return false;
        out = mapPixel(plan, v);
        return true;
    }

    // Merging modes: the block clipped to the source
    if (clo < 0) clo = 0;
    if (chi > sw) chi = sw;
    if (rlo < 0) rlo = 0;
    if (rhi > sh) rhi = sh;
    if ((clo >= chi) || (rlo >= rhi))
        return false;

    cRasterFormat df = plan.dst->getFormat();
    uint32 acc = (plan.reduce == BLIT_AND) ? df.pixelMask() : 0;
    uint64 sumR = 0, sumG = 0, sumB = 0;
    uint64 count = 0;
    for (int64 y = rlo; y < rhi; y++)
    {
        for (int64 x = clo; x < chi; x++)
        {
            pixelFormat v = 0;
            src.peekPixel((int32)x, (int32)y, v);
            pixelFormat m = mapPixel(plan, v);
            if (plan.reduce == BLIT_AND)
                acc &= m;
            else if (plan.reduce == BLIT_OR)
                acc |= m;
            else
            {
                color c;
                plan.dst->rgbFromPixel(m, c);
                sumR += c.red; sumG += c.green; sumB += c.blue;
            }
            count++;
        }
    }
    if (plan.reduce == BLIT_AVERAGE)
    {
        channelFormat r = (channelFormat)((sumR + count / 2) / count);
        channelFormat g = (channelFormat)((sumG + count / 2) / count);
        channelFormat b = (channelFormat)((sumB + count / 2) / count);
        acc = plan.dst->pixelFromRGB(r, g, b);
    }
    out = acc;
    return true;
}

// The brush pixel of destination (X, Y); false if the brush leaves it alone
static bool patternAt(const cBlitPlan& plan, int32 X, int32 Y, pixelFormat& out)
{
    const cRasterBlit& p = *plan.params;
    if (p.brush == NULL)
    {
        out = p.pattern & plan.dst->getFormat().pixelMask();
        return true;
    }
    return rasterBrushSample(*p.brush, p, *plan.dst, X, Y, out);
}

// Every visible destination pixel of every clip rectangle
static void runPlan(cBlitPlan& plan)
{
    cRasterSurface& dst = *plan.dst;
    cRasterFormat format = dst.getFormat();
    uint32 mask = format.pixelMask();
    int64 outW = plan.x.outSize, outH = plan.y.outSize;
    uint32 clipN = dst.hasClip() ? dst.getClipCount() : 1;

    for (uint32 c = 0; c < clipN; c++)
    {
        cRasterRect cr = dst.hasClip() ? dst.getClipRect(c) : dst.getBounds();

        // Output rows and columns whose destination pixel is inside the clip
        int64 j0, j1, i0, i1;
        if (plan.y.dstMirror)
        {
            j0 = plan.y.dstStart - cr.bottom + 1;
            j1 = plan.y.dstStart - cr.top + 1;
        } else
        {
            j0 = cr.top - plan.y.dstStart;
            j1 = cr.bottom - plan.y.dstStart;
        }
        if (plan.x.dstMirror)
        {
            i0 = plan.x.dstStart - cr.right + 1;
            i1 = plan.x.dstStart - cr.left + 1;
        } else
        {
            i0 = cr.left - plan.x.dstStart;
            i1 = cr.right - plan.x.dstStart;
        }
        if (j0 < 0) j0 = 0;
        if (i0 < 0) i0 = 0;
        if (j1 > outH) j1 = outH;
        if (i1 > outW) i1 = outW;

        // The source ranges of the columns are the same for every row
        cSArray<cAxisCell> cols;
        if ((plan.src != NULL) && (i1 > i0))
        {
            cols.changeSize((uint32)(i1 - i0), false);
            for (int64 i = i0; i < i1; i++)
                axisRange(plan.x, i, cols[(uint32)(i - i0)].lo, cols[(uint32)(i - i0)].hi,
                          cols[(uint32)(i - i0)].corner);
        }

        for (int64 j = j0; j < j1; j++)
        {
            cAxisCell cy = { 0, 0, 0 };
            if (plan.src != NULL)
                axisRange(plan.y, j, cy.lo, cy.hi, cy.corner);
            int32 Y = (int32)dstCoord(plan.y, j);
            uint8* row = dst.rowPtr((uint32)Y);
            int64 firstX = -1, lastX = -1;
            for (int64 i = i0; i < i1; i++)
            {
                int32 X = (int32)dstCoord(plan.x, i);
                pixelFormat P = 0;
                if (plan.needPattern && !patternAt(plan, X, Y, P))
                    continue;

                pixelFormat S = 0;
                if (plan.src != NULL && !sourceAt(plan, cols[(uint32)(i - i0)], cy, S))
                    continue;

                uint32 rop = plan.rop3;
                if (plan.mask != NULL)
                {
                    pixelFormat bit = 0;
                    int64 mxi = plan.mx + i, myj = plan.my + j;
                    if ((mxi < 0) || (myj < 0) || (mxi >= plan.mask->getWidth()) ||
                        (myj >= plan.mask->getHeight()))
                        continue;
                    if (!plan.mask->peekPixel((int32)mxi, (int32)myj, bit))
                        continue;
                    rop = (bit & 1) ? plan.rop3 : plan.rop3Back;
                }

                uint32 D = rasterGetRaw(row, (uint32)X, format);
                uint32 r = (rasterRop3Table(rop) == 0xCC) ? (S & mask) :
                           (rasterRop3Eval(rop, P & mask, S & mask, D) & mask);
                rasterSetRaw(row, (uint32)X, format, r);
                if (firstX < 0)
                    firstX = X;
                lastX = X;
            }
            if (firstX >= 0)
                dst.markDirty(cRasterRect((int32)firstX, Y, (int32)lastX + 1, Y + 1));
        }
    }
}

// A copy of the whole surface, used when a blit reads its own destination
static void copySurface(const cRasterSurface& s, cRasterSurface& out)
{
    uint32 w = s.getWidth(), h = s.getHeight();
    out.createOwned(w, h, s.getFormat());
    if (s.getFormat().isPalette())
    {
        uint32 n = s.getPaletteSize();
        cSArray<color> entries;
        entries.changeSize(n, false);
        for (uint32 i = 0; i < n; i++)
            s.getPaletteEntry(i, entries[i]);
        out.setPalette(entries.getBuffer(), n);
    }
    cSArray<pixelFormat> line;
    line.changeSize(w, false);
    for (uint32 y = 0; y < h; y++)
    {
        s.readSpan(0, (int32)y, w, line.getBuffer());
        out.writeSpan(0, (int32)y, w, line.getBuffer());
    }
}

// Set up the job for a source (or none) and run it on 'dst'
static void blitWith(cRasterSurface& dst, const cRasterSurface* src, cBlitPlan& job)
{
    if (src != NULL)
        job.raw = (src->getFormat() == dst.getFormat()) && !blitPalettesDiffer(*src, dst);
    job.src = src;
    runPlan(job);
}

static void setupAxis(cBlitAxis& ax, int32 d, int32 dExtent, int32 s, int32 sExtent)
{
    ax.outSize = (dExtent < 0) ? -(int64)dExtent : (int64)dExtent;
    ax.srcSize = (sExtent < 0) ? -(int64)sExtent : (int64)sExtent;
    ax.srcStart = s;
    ax.dir = (sExtent < 0) ? -1 : 1;
    ax.dstStart = d;
    ax.dstMirror = (dExtent < 0);
}

// The common part of the plans: the destination, the brush and the ROP
static void initPlan(cBlitPlan& plan, cRasterSurface& dst, const cRasterBlit& params,
                     uint32 rop3)
{
    plan.dst = &dst;
    plan.params = &params;
    plan.rop3 = plan.rop3Back = rop3;
    plan.needPattern = rasterRop3UsesPattern(rop3);
}

void cRasterSurface::patBlt(const cRasterBlit& params, const cRasterRect& rect, uint32 rop3)
{
    if (rect.isEmpty())
        return;
    cBlitPlan plan;
    initPlan(plan, *this, params, rop3);
    setupAxis(plan.x, rect.left, rect.width(), rect.left, rect.width());
    setupAxis(plan.y, rect.top, rect.height(), rect.top, rect.height());
    blitWith(*this, NULL, plan);
}

void cRasterSurface::blit(const cRasterBlit& params, int32 dx, int32 dy, int32 w, int32 h,
                          const cRasterSurface& src, int32 sx, int32 sy, uint32 rop3)
{
    if ((w <= 0) || (h <= 0))
        return;
    bool usesSource = rasterRop3UsesSource(rop3);
    cRasterSurface copy;
    const cRasterSurface* from = &src;
    if (usesSource && (&src == this))
    {
        copySurface(*this, copy);
        from = &copy;
    }
    cBlitPlan plan;
    initPlan(plan, *this, params, rop3);
    setupAxis(plan.x, dx, w, sx, w);
    setupAxis(plan.y, dy, h, sy, h);
    blitWith(*this, usesSource ? from : NULL, plan);
}

static uint32 reduceOf(uint32 stretchMode)
{
    switch (stretchMode)
    {
    case RASTER_BLACKONWHITE: return BLIT_AND;
    case RASTER_WHITEONBLACK: return BLIT_OR;
    case RASTER_HALFTONE:     return BLIT_AVERAGE;
    default:                  return BLIT_CORNER;
    }
}

void cRasterSurface::stretchBlt(const cRasterBlit& params, int32 dx, int32 dy, int32 dw, int32 dh,
                                const cRasterSurface& src, int32 sx, int32 sy, int32 sw, int32 sh,
                                uint32 rop3)
{
    if ((dw == 0) || (dh == 0) || (sw == 0) || (sh == 0))
        return;
    cRasterSurface copy;
    const cRasterSurface* from = &src;
    if (&src == this)
    {
        copySurface(*this, copy);
        from = &copy;
    }
    cBlitPlan plan;
    initPlan(plan, *this, params, rop3);
    plan.reduce = reduceOf(params.stretchMode);
    setupAxis(plan.x, dx, dw, sx, sw);
    setupAxis(plan.y, dy, dh, sy, sh);
    blitWith(*this, rasterRop3UsesSource(rop3) ? from : NULL, plan);
}

void cRasterSurface::maskBlt(const cRasterBlit& params, int32 dx, int32 dy, int32 w, int32 h,
                             const cRasterSurface& src, int32 sx, int32 sy,
                             const cRasterSurface& mask, int32 mx, int32 my, uint32 rop4)
{
    if ((w <= 0) || (h <= 0))
        return;
    uint32 fore = rasterRop4Foreground(rop4);
    uint32 back = rasterRop4Background(rop4);
    bool usesSource = rasterRop3UsesSource(fore) || rasterRop3UsesSource(back);
    cRasterSurface copy;
    const cRasterSurface* from = &src;
    if (usesSource && (&src == this))
    {
        copySurface(*this, copy);
        from = &copy;
    }
    cBlitPlan plan;
    initPlan(plan, *this, params, fore);
    plan.rop3Back = back;
    plan.needPattern = rasterRop3UsesPattern(fore) || rasterRop3UsesPattern(back);
    plan.mask = &mask;
    plan.mx = mx;
    plan.my = my;
    setupAxis(plan.x, dx, w, sx, w);
    setupAxis(plan.y, dy, h, sy, h);
    blitWith(*this, usesSource ? from : NULL, plan);
}

void cRasterSurface::transparentBlt(const cRasterBlit& params, int32 dx, int32 dy,
                                    int32 dw, int32 dh, const cRasterSurface& src,
                                    int32 sx, int32 sy, int32 sw, int32 sh,
                                    const color& transparent)
{
    if ((dw == 0) || (dh == 0) || (sw == 0) || (sh == 0))
        return;
    cRasterSurface copy;
    const cRasterSurface* from = &src;
    if (&src == this)
    {
        copySurface(*this, copy);
        from = &copy;
    }
    cBlitPlan plan;
    initPlan(plan, *this, params, RASTER_SRCCOPY);
    plan.hasKey = true;
    plan.key = transparent;
    plan.keyPixel = src.pixelFromRGB(transparent.red, transparent.green, transparent.blue) &
                    src.getFormat().pixelMask();
    setupAxis(plan.x, dx, dw, sx, sw);
    setupAxis(plan.y, dy, dh, sy, sh);
    blitWith(*this, from, plan);
}
