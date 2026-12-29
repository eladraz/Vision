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
 * rasterBrush.cpp
 *
 * Brushes of the raster engine: the factories of
 * cRasterBrush, the 8x8 hatch bitmaps of the six Win32 hatch styles, the
 * per-pixel brush sampling (tiled from the brush origin, with the mono and DIB
 * conversion rules) and the span/rectangle fills used by the shapes.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterInternal.h"
#include "Vision/raster/rasterBlit.h"
#include "Vision/raster/rasterRegion.h"

// The hatch bitmaps (8 rows of 8 pixels, bit 7 = leftmost). Unverified against
// a Windows machine.
static const uint8 hatchBitmaps[6][8] =
{
    { 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00 },   // HS_HORIZONTAL
    { 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08 },   // HS_VERTICAL
    { 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 },   // HS_FDIAGONAL
    { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 },   // HS_BDIAGONAL
    { 0x08, 0x08, 0x08, 0xFF, 0x08, 0x08, 0x08, 0x08 },   // HS_CROSS
    { 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 }    // HS_DIAGCROSS
};

const uint8* rasterHatchBits(uint32 style)
{
    if (style > RASTER_HS_DIAGCROSS)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    return hatchBitmaps[style];
}

cRasterBrush cRasterBrush::makeHatch(uint32 style, pixelFormat foreground)
{
    rasterHatchBits(style);   // validates the style
    cRasterBrush b;
    b.kind = RASTER_BRUSH_HATCH;
    b.color = foreground;
    b.hatch = style;
    b.tileWidth = 8;
    b.tileHeight = 8;
    return b;
}

cRasterBrush cRasterBrush::makeMonoPattern(uint32 width, uint32 height, const uint8* bits)
{
    if ((width == 0) || (height == 0) || (bits == NULL))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    cRasterBrush b;
    b.kind = RASTER_BRUSH_MONO;
    b.tileWidth = width;
    b.tileHeight = height;
    b.tileBits.changeSize(width * height, false);
    for (uint32 i = 0; i < width * height; i++)
        b.tileBits[i] = (bits[i] != 0) ? 1 : 0;
    return b;
}

cRasterBrush cRasterBrush::makeDibPattern(uint32 width, uint32 height, const ::color* colors)
{
    if ((width == 0) || (height == 0) || (colors == NULL))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    cRasterBrush b;
    b.kind = RASTER_BRUSH_DIB;
    b.tileWidth = width;
    b.tileHeight = height;
    b.tileColors.changeSize(width * height, false);
    for (uint32 i = 0; i < width * height; i++)
        b.tileColors[i] = colors[i];
    return b;
}

// Offset inside a tile of size 'size' for the device coordinate 'v'.
static uint32 tileOffset(int32 v, int32 origin, uint32 size)
{
    int64 d = (int64)v - (int64)origin;
    int64 m = d % (int64)size;
    if (m < 0)
        m += size;
    return (uint32)m;
}

// True if two colors have the same RGB channels.
static bool sameRgb(const color& a, const color& b)
{
    return (a.red == b.red) && (a.green == b.green) && (a.blue == b.blue);
}

bool rasterBrushSample(const cRasterBrush& brush, const cRasterBlit& blit,
                       const cRasterSurface& dst, int32 x, int32 y,
                       pixelFormat& out)
{
    uint32 mask = dst.getFormat().pixelMask();
    switch (brush.kind)
    {
    case RASTER_BRUSH_HATCH:
        {
            uint32 tx = tileOffset(x, blit.brushOriginX, 8);
            uint32 ty = tileOffset(y, blit.brushOriginY, 8);
            uint8 row = hatchBitmaps[brush.hatch][ty];
            if ((row >> (7 - tx)) & 1)
            {
                out = brush.color & mask;
                return true;
            }
            if (blit.bkMode == RASTER_OPAQUE)
            {
                out = blit.bkColor & mask;
                return true;
            }
            return false;
        }
    case RASTER_BRUSH_MONO:
        {
            uint32 tx = tileOffset(x, blit.brushOriginX, brush.tileWidth);
            uint32 ty = tileOffset(y, blit.brushOriginY, brush.tileHeight);
            bool one = brush.tileBits[ty * brush.tileWidth + tx] != 0;
            out = (one ? blit.bkColor : blit.textColor) & mask;
            return true;
        }
    case RASTER_BRUSH_DIB:
        {
            uint32 tx = tileOffset(x, blit.brushOriginX, brush.tileWidth);
            uint32 ty = tileOffset(y, blit.brushOriginY, brush.tileHeight);
            const color& c = brush.tileColors[ty * brush.tileWidth + tx];
            if (dst.getFormat().bitsPerPixel == 1)
            {
                // A color to mono conversion: the background color is 1
                color bk;
                dst.rgbFromPixel(blit.bkColor & mask, bk);
                out = sameRgb(c, bk) ? 1 : 0;
            } else
            {
                out = dst.pixelFromRGB(c.red, c.green, c.blue) & mask;
            }
            return true;
        }
    default:
        out = brush.color & mask;
        return true;
    }
}

void rasterBrushFillSpan(cRasterSurface& dst, const cRasterBlit& blit,
                         int32 x0, int32 x1, int32 y, uint32 rop2)
{
    if (x1 <= x0)
        return;
    if (blit.brush == NULL)
    {
        dst.hline(x0, x1, y, blit.pattern, rop2);
        return;
    }
    if (blit.brush->kind == RASTER_BRUSH_SOLID)
    {
        dst.hline(x0, x1, y, blit.brush->color, rop2);
        return;
    }

    // Paint the pixels in runs of consecutive painted pixels
    uint32 n = (uint32)(x1 - x0);
    cSArray<pixelFormat> values;
    values.changeSize(n, false);
    pixelFormat* v = values.getBuffer();
    cSArray<uint8> flags;
    flags.changeSize(n, false);
    uint8* painted = flags.getBuffer();
    for (uint32 i = 0; i < n; i++)
        painted[i] = rasterBrushSample(*blit.brush, blit, dst, x0 + (int32)i, y, v[i]) ? 1 : 0;

    uint32 i = 0;
    while (i < n)
    {
        if (!painted[i])
        {
            i++;
            continue;
        }
        uint32 start = i;
        while ((i < n) && painted[i])
            i++;
        dst.writeSpan(x0 + (int32)start, y, i - start, v + start, rop2);
    }
}

void rasterBrushFillRect(cRasterSurface& dst, const cRasterBlit& blit,
                         const cRasterRect& rect, uint32 rop2)
{
    if (rect.isEmpty())
        return;
    if ((blit.brush != NULL) && (blit.brush->kind == RASTER_BRUSH_SOLID))
    {
        dst.fillRect(rect, blit.brush->color, rop2);
        return;
    }
    if (blit.brush == NULL)
    {
        dst.fillRect(rect, blit.pattern, rop2);
        return;
    }
    for (int32 y = rect.top; y < rect.bottom; y++)
        rasterBrushFillSpan(dst, blit, rect.left, rect.right, y, rop2);
}

void rasterBrushFillRegion(cRasterSurface& dst, const cRasterBlit& blit,
                           const cRasterRegion& region, uint32 rop2)
{
    for (uint32 b = 0; b < region.getBandCount(); b++)
    {
        const cRasterBand& band = region.getBand(b);
        for (int32 y = band.top; y < band.bottom; y++)
        {
            for (uint32 s = 0; s < band.spans.getSize(); s++)
                rasterBrushFillSpan(dst, blit, band.spans[s].left, band.spans[s].right,
                                    y, rop2);
        }
    }
}
