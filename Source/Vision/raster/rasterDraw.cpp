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
 * rasterDraw.cpp
 *
 * The drawing functions of cRasterSurface: setPixel, hline, vline,
 * fillRect, writeSpan (ROP2) and patBlt, bitBlt (ROP3, with format conversion
 * and overlap-safe copies). Every function is clipped by the surface bounds and
 * the clip list, visits every visible pixel exactly once and adds the changed
 * area to the dirty rectangle. The code is the simple row loop: read the
 * source, evaluate the ROP per pixel, write the result back.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterInternal.h"
#include "Vision/raster/internal/rasterKernels.h"

static int32 minInt32(int32 a, int32 b) { return (a < b) ? a : b; }
static int32 maxInt32(int32 a, int32 b) { return (a > b) ? a : b; }

// The number of clip rectangles to visit: the clip list, or the bounds
static uint32 clipCount(const cRasterSurface& s)
{
    return s.hasClip() ? s.getClipCount() : 1;
}

// Clip rectangle 'index' (the bounds when there is no clip list)
static cRasterRect clipAt(const cRasterSurface& s, uint32 index)
{
    return s.hasClip() ? s.getClipRect(index) : s.getBounds();
}

// True if two surfaces of the same palette format have different palettes (a
// raw index copy would then change the colors)
static bool palettesDiffer(const cRasterSurface& a, const cRasterSurface& b)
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
        if ((ca.red != cb.red) || (ca.green != cb.green) || (ca.blue != cb.blue))
            return true;
    }
    return false;
}

/*
 * ROP2 on the visible part of the row y, pixels x0 <= x < x1. The pen is the
 * constant 'pen', or penArr[x - x0] when penArr is not NULL.
 */
static void rop2Span(cRasterSurface& s, int64 x0, int64 x1, int32 y,
                     pixelFormat pen, const pixelFormat* penArr, uint32 rop2)
{
    if (x1 <= x0)
        return;
    cRasterRect bounds = s.getBounds();
    if ((y < 0) || (y >= bounds.bottom))
        return;
    int32 a = (int32)((x0 > bounds.left) ? x0 : bounds.left);
    int32 b = (int32)((x1 < bounds.right) ? x1 : bounds.right);
    if (a >= b)
        return;

    cRasterFormat format = s.getFormat();
    uint32 mask = format.pixelMask();
    uint32 n = clipCount(s);
    for (uint32 i = 0; i < n; i++)
    {
        cRasterRect c = clipAt(s, i);
        if ((y < c.top) || (y >= c.bottom))
            continue;
        int32 p = maxInt32(a, c.left);
        int32 q = minInt32(b, c.right);
        if (p >= q)
            continue;

        uint8* row = s.rowPtr((uint32)y);
        if ((penArr == NULL) && ((rop2 == RASTER_R2_COPYPEN) || (rop2 < RASTER_R2_BLACK) ||
         (rop2 > RASTER_R2_WHITE)) &&
            (format.bitsPerPixel >= 8))
        {
            // Solid fill of the run (the kernel table for 32 bpp)
            rasterFillPixels(row, (uint32)p, (uint32)(q - p), pen & mask, format.bitsPerPixel);
            s.markDirty(cRasterRect(p, y, q, y + 1));
            continue;
        }
        for (int32 x = p; x < q; x++)
        {
            uint32 value = penArr ? penArr[x - x0] : pen;
            uint32 d = rasterGetRaw(row, (uint32)x, format);
            uint32 r = rasterRop2Eval(rop2, value & mask, d) & mask;
            rasterSetRaw(row, (uint32)x, format, r);
        }
        s.markDirty(cRasterRect(p, y, q, y + 1));
    }
}

void cRasterSurface::setPixel(int32 x, int32 y, pixelFormat pixel, uint32 rop2)
{
    rop2Span(*this, x, (int64)x + 1, y, pixel, NULL, rop2);
}

void cRasterSurface::hline(int32 x0, int32 x1, int32 y, pixelFormat pixel, uint32 rop2)
{
    rop2Span(*this, x0, x1, y, pixel, NULL, rop2);
}

void cRasterSurface::vline(int32 x, int32 y0, int32 y1, pixelFormat pixel, uint32 rop2)
{
    cRasterRect bounds = getBounds();
    int32 top = maxInt32(y0, bounds.top);
    int32 bottom = minInt32(y1, bounds.bottom);
    for (int32 y = top; y < bottom; y++)
    {
        rop2Span(*this, x, (int64)x + 1, y, pixel, NULL, rop2);
    }
}

void cRasterSurface::fillRect(const cRasterRect& rect, pixelFormat pixel, uint32 rop2)
{
    cRasterRect r = rect;
    if (!r.intersect(getBounds()))
        return;
    for (int32 y = r.top; y < r.bottom; y++)
    {
        rop2Span(*this, r.left, r.right, y, pixel, NULL, rop2);
    }
}

void cRasterSurface::writeSpan(int32 x, int32 y, uint32 count,
                               const pixelFormat* src, uint32 rop2)
{
    if (count == 0)
        return;
    rop2Span(*this, x, (int64)x + count, y, 0, src, rop2);
}

/*
 * ROP3 on the rectangle 'rect' of 'dst' (destination coordinates, the part
 * outside the surface or the clip list is not drawn). The source pixel of the
 * destination pixel (x, y) is:
 *   - block[(y - rect.top) * rect.width() + (x - rect.left)] when 'block' is
 *     not NULL (a copy of the whole source block, row major, in the format of
 *     'src'): used when the source is the destination surface itself;
 *   - the pixel (ox + x - rect.left, oy + y - rect.top) of 'src' otherwise;
 *   - zero when 'src' is NULL (the ROP does not use the source).
 * A source pixel in a different format is converted through its RGB value.
 */
static void rop3Blit(cRasterSurface& dst, const cRasterRect& rect, uint32 rop3,
                     pixelFormat pattern, const cRasterSurface* src,
                     int32 ox, int32 oy, const pixelFormat* block)
{
    cRasterRect visible = rect;
    if (!visible.intersect(dst.getBounds()))
        return;

    cRasterFormat format = dst.getFormat();
    uint32 mask = format.pixelMask();
    pattern &= mask;
    bool convert = (src != NULL) &&
                   ((src->getFormat() != format) || palettesDiffer(*src, dst));
    // SRCCOPY between identical layouts: plain row copies (8 bpp and wider)
    bool rowCopy = (src != NULL) && !convert && (block == NULL) &&
                   (rasterRop3Table(rop3) == rasterRop3Table(RASTER_SRCCOPY)) &&
                   (format.bitsPerPixel >= 8);
    uint32 bytesPerPixel = format.bitsPerPixel / 8;
    int32 blockWidth = rect.width();

    // Without a source (PatBlt): a ROP that reads neither S nor D is a solid fill, and
    // 32 bpp ROPs that read D only run as a row of the kernel table (the source is
    // then the destination row, which the ROP does not use)
    bool noSource = (src == NULL) && (block == NULL) && !rasterRop3UsesSource(rop3);
    bool solidFill = noSource && !rasterRop3UsesDest(rop3) && (format.bitsPerPixel >= 8);
    uint32 fillValue = solidFill ? (rasterRop3Eval(rop3, pattern, 0, 0) & mask) : 0;

    cSArray<pixelFormat> values;
    values.changeSize((uint32)visible.width(), false);
    pixelFormat* source = values.getBuffer();

    uint32 n = clipCount(dst);
    for (uint32 i = 0; i < n; i++)
    {
        cRasterRect c = clipAt(dst, i);
        cRasterRect part = visible;
        if (!part.intersect(c))
            continue;

        int32 count = part.width();
        const cRasterKernels& kernels = rasterKernels();
        for (int32 y = part.top; y < part.bottom; y++)
        {
            if (solidFill)
            {
                rasterFillPixels(dst.rowPtr((uint32)y), (uint32)part.left, (uint32)count,
                                 fillValue, format.bitsPerPixel);
                continue;
            }
            if (noSource && (format.bitsPerPixel == 32))
            {
                uint32* p = (uint32*)dst.rowPtr((uint32)y) + part.left;
                kernels.ropRow32(p, p, pattern, rop3, (uint32)count);
                continue;
            }
            if (rowCopy)
            {
                const uint8* from = src->rowPtr((uint32)(oy + (y - rect.top)));
                uint8* to = dst.rowPtr((uint32)y);
                cOS::memcpy(to + (uint32)part.left * bytesPerPixel,
                            from + (uint32)(ox + (part.left - rect.left)) * bytesPerPixel,
                            (uint32)count * bytesPerPixel);
                continue;
            }
            // The source pixels of this row of the visible part
            if (block != NULL)
            {
                const pixelFormat* line = block + (uint32)((y - rect.top) * blockWidth +
                                                           (part.left - rect.left));
                for (int32 k = 0; k < count; k++)
                    source[k] = line[k];
            } else if (src != NULL)
            {
                src->readSpan(ox + (part.left - rect.left),
                              oy + (y - rect.top),
                              (uint32)count, source);
            } else
            {
                for (int32 k = 0; k < count; k++)
                    source[k] = 0;
            }

            uint8* row = dst.rowPtr((uint32)y);
            for (int32 k = 0; k < count; k++)
            {
                uint32 x = (uint32)(part.left + k);
                uint32 s = source[k];
                if (convert)
                    s = rasterConvertPixel(*src, s, dst);
                uint32 d = rasterGetRaw(row, x, format);
                uint32 r = rasterRop3Eval(rop3, pattern, s & mask, d) & mask;
                rasterSetRaw(row, x, format, r);
            }
        }
        dst.markDirty(part);
    }
}

// The 64 bit rectangle (x0,y0,x1,y1) intersected with 'bounds'; false if empty
static bool clip64(int64 x0, int64 y0, int64 x1, int64 y1,
                   const cRasterRect& bounds, cRasterRect& out)
{
    if (x0 < bounds.left)   x0 = bounds.left;
    if (y0 < bounds.top)    y0 = bounds.top;
    if (x1 > bounds.right)  x1 = bounds.right;
    if (y1 > bounds.bottom) y1 = bounds.bottom;
    if ((x0 >= x1) || (y0 >= y1))
        return false;
    out = cRasterRect((int32)x0, (int32)y0, (int32)x1, (int32)y1);
    return true;
}

void cRasterSurface::patBlt(const cRasterRect& rect, uint32 rop3, pixelFormat pattern)
{
    cRasterRect r = rect;
    if (!r.intersect(getBounds()))
        return;
    rop3Blit(*this, r, rop3, pattern, NULL, 0, 0, NULL);
}

void cRasterSurface::bitBlt(int32 dx, int32 dy, int32 w, int32 h,
                            const cRasterSurface& src, int32 sx, int32 sy,
                            uint32 rop3, pixelFormat pattern)
{
    if ((w <= 0) || (h <= 0))
        return;

    // All the rectangle math is done in 64 bits: coordinates near the 32 bit
    // limits must not wrap around
    int64 x0 = dx, y0 = dy;
    int64 x1 = (int64)dx + w, y1 = (int64)dy + h;

    if (!rasterRop3UsesSource(rop3))
    {
        // The source is not read at all (and may be empty or this surface)
        cRasterRect r;
        if (!clip64(x0, y0, x1, y1, getBounds(), r))
            return;
        rop3Blit(*this, r, rop3, pattern, NULL, 0, 0, NULL);
        return;
    }

    // Clip the source rectangle to the source surface, moving the destination
    int64 s0x = sx, s0y = sy;
    if (s0x < 0) { x0 -= s0x; s0x = 0; }
    if (s0y < 0) { y0 -= s0y; s0y = 0; }
    int64 sw = (int64)src.getWidth() - s0x;
    int64 sh = (int64)src.getHeight() - s0y;
    if (x1 - x0 > sw) x1 = x0 + sw;
    if (y1 - y0 > sh) y1 = y0 + sh;
    if ((x1 <= x0) || (y1 <= y0))
        return;

    // Then to the destination surface, moving the source
    cRasterRect r;
    if (!clip64(x0, y0, x1, y1, getBounds(), r))
        return;
    int32 ox = (int32)(s0x + (r.left - x0));
    int32 oy = (int32)(s0y + (r.top - y0));

    if (&src != this)
    {
        rop3Blit(*this, r, rop3, pattern, &src, ox, oy, NULL);
        return;
    }

    // Same surface: copy the source block first, so that the overlap is
    // resolved as if the source had been copied before the blit
    int32 bw = r.width();
    int32 bh = r.height();
    cSArray<pixelFormat> block;
    block.changeSize((uint32)bw * (uint32)bh, false);
    for (int32 y = 0; y < bh; y++)
    {
        readSpan(ox, oy + y, (uint32)bw, block.getBuffer() + (uint32)y * (uint32)bw);
    }
    rop3Blit(*this, r, rop3, pattern, &src, ox, oy, block.getBuffer());
}
