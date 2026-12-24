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


#ifndef __TBA_STL_VISION_RASTER_RASTERPALETTE_H
#define __TBA_STL_VISION_RASTER_RASTERPALETTE_H

/*
 * rasterPalette.h
 *
 * Colour reduction of the Vision raster engine: the default
 * palettes of Windows, the nearest-colour rule used when a true-colour image is
 * written to a 1, 4 or 8 bpp surface (GetDIBits, SetDIBits, CreateDIBitmap,
 * BitBlt into a palette surface), and optional dithering. The default behaviour
 * is GDI's nearest colour, never dithering.
 *
 * The metric (documented, not verified against Windows): the squared Euclidean
 * distance in 8 bit RGB, (dr*dr + dg*dg + db*db), with no channel weights and no
 * gamma. The entry with the lowest index wins a tie. A palette format
 * (cRasterSurface::pixelFromRGB) uses the same rule, so createConverted() and the
 * blits agree with the functions here.
 *
 * Mono reduction: a true-colour pixel becomes the palette index of the nearest of
 * the surface's two palette entries (the default 1 bpp palette is black (0) and
 * white (1), so a gray of 0x7F is 0 and 0x80 is 1). BitBlt colour to mono
 * instead compares with the background colour (cRasterBlit::srcBkColor).
 *
 * Standard palettes (exact RGB values, index order):
 *  - rasterVga16Colors(): the Windows default 16 colour palette (the 16 entries
 *    of a 4 bpp DIB created by the default 16 colour system palette).
 *  - rasterSystem20Colors(): the 20 static (system) colours of the default 256
 *    colour palette. They sit at the palette indices returned by
 *    rasterSystem20Index(): 0..9 and 246..255.
 *
 * Dithering (optional, not used by default): rasterCreateDithered() with
 * RASTER_DITHER_ORDERED (4x4 Bayer matrix, offsets within +-15) or
 * RASTER_DITHER_FLOYD (Floyd-Steinberg error diffusion, integer arithmetic, rows
 * left to right). Both quantize with the same nearest-colour rule.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/image/imageSpec.h"
#include "Vision/raster/rasterSurface.h"

// Dithering modes of rasterCreateDithered().
enum RasterDitherMode
{
    RASTER_DITHER_NONE    = 0,   // nearest colour, the GDI default
    RASTER_DITHER_ORDERED = 1,   // 4x4 ordered (Bayer) dither
    RASTER_DITHER_FLOYD   = 2    // Floyd-Steinberg error diffusion
};

// The 16 colours of the default VGA (system) palette, index 0..15. 'out' receives
// RASTER_VGA16_COUNT entries.
enum { RASTER_VGA16_COUNT = 16 };
void rasterVga16Colors(color* out);

// The 20 system colours of the default 256 colour palette, in the order of
// rasterSystem20Index(). 'out' receives RASTER_SYSTEM20_COUNT entries.
enum { RASTER_SYSTEM20_COUNT = 20 };
void rasterSystem20Colors(color* out);

// The palette index of system colour 'i' (0..19): 0..9 for i < 10, else 236 + i.
uint32 rasterSystem20Index(uint32 i);

/*
 * The index of the palette entry nearest to (r, g, b): the squared RGB distance,
 * the lowest index wins a tie. 'count' must be at least 1.
 */
uint32 rasterNearestIndex(const color* palette, uint32 count,
                          channelFormat r, channelFormat g, channelFormat b);

/*
 * Create 'dst' as a copy of 'src' reduced to 'format' (a palette format: 1, 4 or
 * 8 bpp; a true-colour format is copied by createConverted). The destination
 * palette is 'palette' (paletteCount entries, the rest black) or the default one
 * when 'palette' is NULL. 'mode' is a RasterDitherMode. RASTER_DITHER_NONE gives
 * exactly cRasterSurface::createConverted(). Throws EXCEPTION_FORMAT_ERROR for a
 * non palette format with a dither mode, or an unknown mode.
 */
void rasterCreateDithered(cRasterSurface& dst, const cRasterSurface& src,
                          const cRasterFormat& format,
                          const color* palette, uint32 paletteCount,
                          uint32 mode);

#endif // __TBA_STL_VISION_RASTER_RASTERPALETTE_H
