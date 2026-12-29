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
 * rasterPalette.cpp
 *
 * Colour reduction. The nearest-colour search is a linear scan
 * with the squared RGB distance and the first (lowest index) entry winning ties,
 * the same rule as cRasterSurface::pixelFromRGB for palette surfaces. Dithering
 * works on integer per-channel errors; the ordered dither uses the 4x4 Bayer
 * matrix with offsets 2*b - 15 (b in 0..15), the Floyd-Steinberg one the weights
 * 7/16, 3/16, 5/16, 1/16 with a serpentine-free left-to-right scan.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterInternal.h"
#include "Vision/raster/rasterPalette.h"

// The Windows default 16 colour palette, index order, as {red, green, blue}
static const uint8 kVga16[RASTER_VGA16_COUNT][3] = {
    {0x00, 0x00, 0x00}, {0x80, 0x00, 0x00}, {0x00, 0x80, 0x00}, {0x80, 0x80, 0x00},
    {0x00, 0x00, 0x80}, {0x80, 0x00, 0x80}, {0x00, 0x80, 0x80}, {0xC0, 0xC0, 0xC0},
    {0x80, 0x80, 0x80}, {0xFF, 0x00, 0x00}, {0x00, 0xFF, 0x00}, {0xFF, 0xFF, 0x00},
    {0x00, 0x00, 0xFF}, {0xFF, 0x00, 0xFF}, {0x00, 0xFF, 0xFF}, {0xFF, 0xFF, 0xFF}
};

// The 20 static colours of the default 256 colour palette: entries 0..9 then 246..255
static const uint8 kSystem20[RASTER_SYSTEM20_COUNT][3] = {
    {0x00, 0x00, 0x00}, {0x80, 0x00, 0x00}, {0x00, 0x80, 0x00}, {0x80, 0x80, 0x00},
    {0x00, 0x00, 0x80}, {0x80, 0x00, 0x80}, {0x00, 0x80, 0x80}, {0xC0, 0xC0, 0xC0},
    {0xC0, 0xDC, 0xC0}, {0xA6, 0xCA, 0xF0},
    {0xFF, 0xFB, 0xF0}, {0xA0, 0xA0, 0xA4}, {0x80, 0x80, 0x80}, {0xFF, 0x00, 0x00},
    {0x00, 0xFF, 0x00}, {0xFF, 0xFF, 0x00}, {0x00, 0x00, 0xFF}, {0xFF, 0x00, 0xFF},
    {0x00, 0xFF, 0xFF}, {0xFF, 0xFF, 0xFF}
};

// The 4x4 Bayer matrix (ordered dither thresholds 0..15)
static const uint8 kBayer[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}
};

// Store a {red, green, blue} table entry as a color (the struct is blue first)
static void setColor(color& c, uint8 r, uint8 g, uint8 b)
{
    c.blue = b;
    c.green = g;
    c.red = r;
    c.alpha = 0;
}

void rasterVga16Colors(color* out)
{
    for (uint32 i = 0; i < RASTER_VGA16_COUNT; i++)
        setColor(out[i], kVga16[i][0], kVga16[i][1], kVga16[i][2]);
}

void rasterSystem20Colors(color* out)
{
    for (uint32 i = 0; i < RASTER_SYSTEM20_COUNT; i++)
        setColor(out[i], kSystem20[i][0], kSystem20[i][1], kSystem20[i][2]);
}

uint32 rasterSystem20Index(uint32 i)
{
    return (i < 10) ? i : (236 + i);
}

uint32 rasterNearestIndex(const color* palette, uint32 count,
                          channelFormat r, channelFormat g, channelFormat b)
{
    uint32 best = 0;
    uint32 bestDistance = 0;
    for (uint32 i = 0; i < count; i++)
    {
        int32 dr = (int32)r - (int32)palette[i].red;
        int32 dg = (int32)g - (int32)palette[i].green;
        int32 db = (int32)b - (int32)palette[i].blue;
        uint32 distance = (uint32)(dr * dr + dg * dg + db * db);
        if ((i == 0) || (distance < bestDistance))
        {
            best = i;
            bestDistance = distance;
        }
    }
    return best;
}

// Clamp an integer channel value to 0..255
static channelFormat clampChannel(int32 v)
{
    if (v < 0)
        return 0;
    if (v > 255)
        return 255;
    return (channelFormat)v;
}

void rasterCreateDithered(cRasterSurface& dst, const cRasterSurface& src,
                          const cRasterFormat& format,
                          const color* palette, uint32 paletteCount,
                          uint32 mode)
{
    if ((mode != RASTER_DITHER_NONE) && (mode != RASTER_DITHER_ORDERED) &&
        (mode != RASTER_DITHER_FLOYD))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    if (mode == RASTER_DITHER_NONE)
    {
        cRasterSurface::createConverted(dst, src, format, palette, paletteCount,
                                        src.isBottomUp());
        return;
    }
    if (!format.isPalette())
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    uint32 width = src.getWidth();
    uint32 height = src.getHeight();
    dst.createOwned(width, height, format, src.isBottomUp(), 4);
    if (palette != NULL)
        dst.setPalette(palette, paletteCount);

    // The destination palette, copied once
    uint32 entries = dst.getPaletteSize();
    cArray<color> pal;
    pal.changeSize(entries, false);
    for (uint32 i = 0; i < entries; i++)
        dst.getPaletteEntry(i, pal[i]);

    // Source pixels as RGB rows, and the error rows of Floyd-Steinberg
    // (3 channels, two rows, one extra column on each side)
    cArray<uint32> raw;
    raw.changeSize(width, false);
    cArray<int32> errCur;
    cArray<int32> errNext;
    errCur.changeSize((width + 2) * 3, false);
    errNext.changeSize((width + 2) * 3, false);
    for (uint32 i = 0; i < (width + 2) * 3; i++)
    {
        errCur[i] = 0;
        errNext[i] = 0;
    }

    uint32 mask = format.pixelMask();
    for (uint32 y = 0; y < height; y++)
    {
        src.readSpan(0, (int32)y, width, raw.getBuffer());
        uint8* row = dst.rowPtr(y);
        for (uint32 x = 0; x < width; x++)
        {
            color rgb;
            src.rgbFromPixel(raw[x], rgb);
            int32 index = 0;
            channelFormat q[3];
            int32 target[3];
            if (mode == RASTER_DITHER_ORDERED)
            {
                int32 offset = 2 * (int32)kBayer[y & 3][x & 3] - 15;
                target[0] = (int32)rgb.red + offset;
                target[1] = (int32)rgb.green + offset;
                target[2] = (int32)rgb.blue + offset;
            } else
            {
                target[0] = (int32)rgb.red + errCur[(x + 1) * 3 + 0];
                target[1] = (int32)rgb.green + errCur[(x + 1) * 3 + 1];
                target[2] = (int32)rgb.blue + errCur[(x + 1) * 3 + 2];
            }
            q[0] = clampChannel(target[0]);
            q[1] = clampChannel(target[1]);
            q[2] = clampChannel(target[2]);
            index = rasterNearestIndex(pal.getBuffer(), entries, q[0], q[1], q[2]);

            if (mode == RASTER_DITHER_FLOYD)
            {
                // The quantization error of the chosen entry (not clamped)
                int32 err[3];
                err[0] = target[0] - (int32)pal[index].red;
                err[1] = target[1] - (int32)pal[index].green;
                err[2] = target[2] - (int32)pal[index].blue;
                for (int c = 0; c < 3; c++)
                {
                    errCur[(x + 2) * 3 + c] += (err[c] * 7) / 16;
                    errNext[x * 3 + c] += (err[c] * 3) / 16;
                    errNext[(x + 1) * 3 + c] += (err[c] * 5) / 16;
                    errNext[(x + 2) * 3 + c] += err[c] / 16;
                }
            }

            rasterSetRaw(row, x, format, ((uint32)index) & mask);
        }
        if (mode == RASTER_DITHER_FLOYD)
        {
            for (uint32 i = 0; i < (width + 2) * 3; i++)
            {
                errCur[i] = errNext[i];
                errNext[i] = 0;
            }
        }
    }
}
