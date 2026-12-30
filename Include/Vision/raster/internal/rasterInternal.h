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


#ifndef __TBA_STL_VISION_RASTER_RASTERINTERNAL_H
#define __TBA_STL_VISION_RASTER_RASTERINTERNAL_H

/*
 * rasterInternal.h
 *
 * Private helpers shared by rasterSurface.cpp and rasterDraw.cpp. This
 * header is not part of the public API (it lives in Source/, not Include/):
 * packed pixel access for the six depths, the channel mask bit helpers and the
 * color conversion rule of createConverted() and bitBlt().
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"

// Number of set bits of a channel mask.
static inline uint32 rasterMaskBits(uint32 mask)
{
    uint32 count = 0;
    while (mask != 0)
    {
        count += mask & 1;
        mask >>= 1;
    }
    return count;
}

// Position of the lowest set bit of a channel mask (0 for an empty mask).
static inline uint32 rasterMaskShift(uint32 mask)
{
    uint32 shift = 0;
    if (mask == 0)
        return 0;
    while ((mask & 1) == 0)
    {
        mask >>= 1;
        shift++;
    }
    return shift;
}

/*
 * Read the raw value of pixel 'x' of a line whose first byte is 'row'. The
 * result is not masked (it has no bits above the pixel width).
 */
static inline uint32 rasterGetRaw(const uint8* row, uint32 x, const cRasterFormat& f)
{
    switch (f.bitsPerPixel)
    {
    case 1:
        return (row[x >> 3] >> (7 - (x & 7))) & 1;
    case 4:
        return (x & 1) ? (row[x >> 1] & 0x0F) : (row[x >> 1] >> 4);
    case 8:
        return row[x];
    default:
        {
            // 16, 24 and 32 bpp: little endian bytes
            uint32 bytes = f.bitsPerPixel / 8;
            const uint8* p = row + x * bytes;
            uint32 value = 0;
            for (uint32 i = 0; i < bytes; i++)
                value |= (uint32)p[i] << (8 * i);
            return value;
        }
    }
}

/*
 * Write the raw value of pixel 'x' of a line whose first byte is 'row'. The
 * neighbouring pixels of a 1 or 4 bpp byte are preserved. The caller masks
 * 'value' to the pixel width.
 */
static inline void rasterSetRaw(uint8* row, uint32 x, const cRasterFormat& f, uint32 value)
{
    switch (f.bitsPerPixel)
    {
    case 1:
        {
            uint8 mask = (uint8)(1u << (7 - (x & 7)));
            uint8 b = row[x >> 3];
            row[x >> 3] = (uint8)((b & ~mask) | ((value & 1) ? mask : 0));
        }
        break;
    case 4:
        if (x & 1)
            row[x >> 1] = (uint8)((row[x >> 1] & 0xF0) | (value & 0x0F));
        else
            row[x >> 1] = (uint8)((row[x >> 1] & 0x0F) | ((value & 0x0F) << 4));
        break;
    case 8:
        row[x] = (uint8)value;
        break;
    default:
        {
            uint32 bytes = f.bitsPerPixel / 8;
            uint8* p = row + x * bytes;
            for (uint32 i = 0; i < bytes; i++)
                p[i] = (uint8)(value >> (8 * i));
        }
        break;
    }
}

/*
 * The pixel 'value' of 'src' converted to the format of 'dst' through its RGB
 * value (the rule of cRasterSurface::createConverted). A source without an
 * alpha channel is opaque (alpha 255) for a destination with one.
 */
static inline pixelFormat rasterConvertPixel(const cRasterSurface& src,
                                             pixelFormat value,
                                             const cRasterSurface& dst)
{
    color rgb;
    src.rgbFromPixel(value, rgb);
    channelFormat alpha = src.getFormat().alphaMask ? rgb.alpha : 255;
    return dst.pixelFromRGB(rgb.red, rgb.green, rgb.blue, alpha);
}

/*
 * Solid fill of n pixels at x0 of a row of bpp bits (8, 16, 24, 32), with the raw value
 * 'value' masked to the pixel width (rasterBlit.cpp).
 */
void rasterFillPixels(uint8* row, uint32 x0, uint32 n, uint32 value, uint32 bpp);

/*
 * Test hook: enables (default) or disables the blit fast paths of rasterBlit.cpp. When
 * disabled every blit runs the generic per-pixel engine, the reference of the tests.
 */
void rasterBlitFastPathEnable(bool enable);

/*
 * Test hook: enables (default) or disables the lean glyph path of rasterGlyph.cpp. When
 * disabled every placement runs rasterComposite() with its full setup, the reference of the
 * tests.
 */
void rasterGlyphFastPathEnable(bool enable);

#endif // __TBA_STL_VISION_RASTER_RASTERINTERNAL_H
