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



#ifndef __TBA_STL_VISION_RASTER_RASTERBLIT_H
#define __TBA_STL_VISION_RASTER_RASTERBLIT_H

/*
 * rasterBlit.h
 *
 * Blits and brushes of the Vision raster engine: BitBlt,
 * PatBlt, StretchBlt, MaskBlt and TransparentBlt on cRasterSurface, with the
 * brush and mono/color rules of GDI. The 256 ternary raster
 * operations are the generic ROP3 path of rasterTypes.h; the 15 named ones are
 * checked against their reverse-Polish names in the tests.
 *
 * Summary of the rules:
 *  - P (pattern) at device pixel (x, y) comes from the brush, tiled from the
 *    brush origin (SetBrushOrgEx). A hatch 0 bit is skipped in TRANSPARENT mode.
 *  - Mono source to color destination: 1 bits give the background pixel, 0 bits
 *    the text pixel of the destination. Color source to mono destination: a
 *    pixel equal to 'srcBkColor' gives 1, every other pixel 0.
 *  - StretchBlt: destination pixel k covers source positions [floor(k*S/D),
 *    floor((k+1)*S/D)) (at least one). COLORONCOLOR takes the first one. The
 *    merging modes combine the block: BLACKONWHITE ANDs, WHITEONBLACK ORs,
 *    HALFTONE averages the RGB values. Negative extents mirror.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/image/imageSpec.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterShape.h"

class cRasterRegion;

// Stretch modes (Win32 values of SetStretchBltMode).
enum RasterStretchMode
{
    RASTER_BLACKONWHITE = 1,
    RASTER_WHITEONBLACK = 2,
    RASTER_COLORONCOLOR = 3,
    RASTER_HALFTONE     = 4
};

// Hatch styles (Win32 HS_* values).
enum RasterHatchStyle
{
    RASTER_HS_HORIZONTAL = 0,
    RASTER_HS_VERTICAL   = 1,
    RASTER_HS_FDIAGONAL  = 2,
    RASTER_HS_BDIAGONAL  = 3,
    RASTER_HS_CROSS      = 4,
    RASTER_HS_DIAGCROSS  = 5
};

// Win32 ROP4 (MaskBlt): the table of the foreground ROP3 is in bits 16..23 of
// the low 24 bits, the background table in bits 24..31 (MAKEROP4).
inline uint32 rasterRop3FromTable(uint32 table) { return (table & 0xFF) << 16; }
inline uint32 rasterRop4Foreground(uint32 rop4) { return rop4 & 0x00FFFFFF; }
inline uint32 rasterRop4Background(uint32 rop4) { return rasterRop3FromTable(rop4 >> 24); }

/*
 * class cRasterBlit
 *
 * The device-context state of a blit: the brush (or a raw pattern pixel), its
 * origin, the mono/color pixels and the stretch mode. All pixels are raw values
 * of the DESTINATION surface (textColor, bkColor, pattern); srcBkColor is an RGB
 * color (the background of the source device context).
 */
class cRasterBlit
{
public:
    cRasterBlit()
        : brush(NULL), pattern(0), brushOriginX(0), brushOriginY(0),
          textColor(0), bkColor(0), bkMode(RASTER_OPAQUE),
          stretchMode(RASTER_COLORONCOLOR)
    {
        srcBkColor.red = srcBkColor.green = srcBkColor.blue = srcBkColor.alpha = 0;
    }

    const cRasterBrush* brush;   // NULL: P is the raw pixel 'pattern'
    pixelFormat pattern;
    int32 brushOriginX;
    int32 brushOriginY;
    pixelFormat textColor;       // mono source to color: the 0 bits
    pixelFormat bkColor;         // mono source to color: the 1 bits; hatch background
    color srcBkColor;            // color source to mono: pixels equal to this are 1
    uint32 bkMode;               // RASTER_OPAQUE or RASTER_TRANSPARENT (hatch)
    uint32 stretchMode;          // RasterStretchMode
};

/*
 * Sample the brush at device pixel (x, y) for the destination 'dst'. Returns
 * false if the pixel is not painted (a transparent hatch background); otherwise
 * 'out' is the raw destination pixel. A NULL brush is not allowed here.
 */
bool rasterBrushSample(const cRasterBrush& brush, const cRasterBlit& blit,
                       const cRasterSurface& dst, int32 x, int32 y,
                       pixelFormat& out);

/*
 * Combine the brush (or the raw pattern pixel of 'blit' when brush is NULL) with
 * the destination row y, pixels x0 <= x < x1: dst = ROP2(P, dst). Painted
 * pixels only (transparent hatch pixels are left alone). Solid brushes use
 * cRasterSurface::hline.
 */
void rasterBrushFillSpan(cRasterSurface& dst, const cRasterBlit& blit,
                         int32 x0, int32 x1, int32 y, uint32 rop2);

// The same for every row of the rectangle (right and bottom exclusive).
void rasterBrushFillRect(cRasterSurface& dst, const cRasterBlit& blit,
                         const cRasterRect& rect, uint32 rop2);

// The same for every span of a region (FillRgn, shape interiors).
void rasterBrushFillRegion(cRasterSurface& dst, const cRasterBlit& blit,
                           const cRasterRegion& region, uint32 rop2);

// The 8x8 bitmap of a hatch style, one byte per row, bit 7 = leftmost pixel.
const uint8* rasterHatchBits(uint32 style);

#endif // __TBA_STL_VISION_RASTER_RASTERBLIT_H
