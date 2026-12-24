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


#ifndef __TBA_STL_VISION_RASTER_RASTERFILL_H
#define __TBA_STL_VISION_RASTER_RASTERFILL_H

/*
 * rasterFill.h
 *
 * Flood fill of the Vision raster engine: ExtFloodFill with
 * FLOODFILLBORDER and FLOODFILLSURFACE. The fill is 4-connected, span based and
 * uses an explicit stack (no recursion). The region is limited by the clip list
 * of the surface; the fill colour is the brush of 'blit' (solid, hatch or
 * pattern, tiled from the brush origin), applied with R2_COPYPEN.
 *
 * Rules (see the header of rasterFill.cpp for the details):
 *  - The requested COLORREF is converted to the native pixel of the surface with
 *    pixelFromRGB(). On a palette surface that is the index of the nearest palette
 *    entry (the same rule as GDI), and the comparison is on palette indices.
 *  - The comparison ignores the alpha channel and the unused top byte of 32 bpp
 *    surfaces (only the colour channel bits are compared).
 *  - BORDER: the region is the 4-connected pixels reached from the start point
 *    whose colour is not the border colour. SURFACE: the pixels reached whose colour
 *    is the given colour.
 *  - Returns false (nothing drawn) when the start point is outside the clip (or the
 *    surface), when BORDER and the start colour is the border colour, or when
 *    SURFACE and the start colour differs from the given colour.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/image/imageSpec.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterBlit.h"

// Fill types (Win32 FLOODFILLBORDER and FLOODFILLSURFACE values).
enum RasterFloodFillType
{
    RASTER_FLOODFILLBORDER = 0,
    RASTER_FLOODFILLSURFACE = 1
};

/*
 * ExtFloodFill on 'dst'. (x, y) is the start pixel in surface coordinates,
 * 'rgb' is the colour of the ExtFloodFill COLORREF argument (its alpha is ignored):
 * the border colour for RASTER_FLOODFILLBORDER, the surface colour to replace for
 * RASTER_FLOODFILLSURFACE. The painted colour is not 'rgb': it is the brush of
 * 'blit' (a NULL brush paints the raw pattern pixel), tiled from its origin.
 * 'fillType' is a RasterFloodFillType. Returns false, drawing nothing, when the
 * start test fails (see above); returns true when the region was filled.
 *
 * Throws EXCEPTION_FORMAT_ERROR for an unknown fillType and EXCEPTION_OUT_OF_MEM
 * when the bit grids cannot be allocated.
 */
bool rasterExtFloodFill(cRasterSurface& dst, const cRasterBlit& blit,
                        int32 x, int32 y, const color& rgb, uint32 fillType);

#endif // __TBA_STL_VISION_RASTER_RASTERFILL_H
