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



#ifndef __TBA_STL_VISION_RASTER_RASTERSHAPE_H
#define __TBA_STL_VISION_RASTER_RASTERSHAPE_H

/*
 * rasterShape.h
 *
 * GDI shapes on the Vision raster surface: Rectangle,
 * RoundRect, Ellipse, Arc, Chord, Pie, Polygon, PolyPolygon, PolyBezier and
 * PolyBezierTo. Each shape is a brush fill of its interior and a pen outline,
 * both combined with the destination by the ROP2 (as in GDI: SetROP2(R2_NOT)
 * with a solid brush inverts the interior too). Every pixel is drawn once: the
 * interior excludes the pixels of the outline, so an XOR shape drawn twice
 * restores the destination. A NULL brush (hollow) or a NULL/PS_NULL pen skips
 * that part.
 *
 * Fills use cRasterRegion: the interior of every shape is a region, and
 * the polygon scan conversion is the one of cRasterRegion::setPolygon /
 * setPolyPolygon, so a polygon fill and a polygon region agree pixel for pixel.
 * Outlines use the line functions (rasterLine.h): cosmetic and styled pens
 * draw the path with the Bresenham rules, geometric pens stroke it.
 *
 * Coordinates are logical and signed. Rectangles are half-open (right and bottom
 * exclusive) as in GDI; inverted boxes are normalized.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterLine.h"
#include "Vision/raster/rasterRegion.h"

/*
 * Arc direction of rasterArc/rasterChord/rasterPie (Win32 AD_* values). The
 * default of GDI is counterclockwise. The drawn path runs from the start radial
 * to the end radial in this direction.
 */
enum RasterArcDirection
{
    RASTER_AD_COUNTERCLOCKWISE = 1,
    RASTER_AD_CLOCKWISE        = 2
};

/*
 * Brush kinds. SOLID is a raw pixel. rasterBlit.h adds the hatch brushes (an 8x8
 * monochrome tile of the Win32 HS_* styles), monochrome pattern brushes (a
 * tile of 0/1 bits: 1 = background color, 0 = text color of the device
 * context) and DIB pattern brushes (a tile of RGB colors, converted to the
 * destination format when used). */
enum RasterBrushKind
{
    RASTER_BRUSH_SOLID = 0,
    RASTER_BRUSH_HATCH = 1,
    RASTER_BRUSH_MONO  = 2,
    RASTER_BRUSH_DIB   = 3
};

/*
 * A brush. The fields beyond 'kind' and 'color' are used only by the kinds that
 * need them, so a solid brush is unchanged: makeSolid(pixel) still gives
 * kind SOLID with the raw pixel in 'color'.
 *
 *  - SOLID: 'color' is the raw pixel of the destination surface.
 *  - HATCH: 'color' is the raw foreground pixel, 'hatch' the RASTER_HS_* style.
 *    The 0 bits of the hatch are the background (blit bkColor) when bkMode is
 *    OPAQUE and are not drawn when it is TRANSPARENT.
 *  - MONO: tileBits (tileWidth x tileHeight, one byte per pixel, 0 or 1).
 *  - DIB: tileColors (tileWidth x tileHeight RGB colors).
 */
class cRasterBrush
{
public:
    cRasterBrush()
        : kind(RASTER_BRUSH_SOLID), color(0), hatch(0), tileWidth(0), tileHeight(0)
    {
    }

    // A solid brush of the raw pixel 'pixel'.
    static cRasterBrush makeSolid(pixelFormat pixel)
    {
        cRasterBrush b;
        b.kind = RASTER_BRUSH_SOLID;
        b.color = pixel;
        return b;
    }

    // A hatch brush: 'style' is a RasterHatchStyle (throws otherwise).
    static cRasterBrush makeHatch(uint32 style, pixelFormat foreground);

    // A monochrome pattern brush: bits[y * width + x] != 0 means 1.
    static cRasterBrush makeMonoPattern(uint32 width, uint32 height, const uint8* bits);

    // A DIB pattern brush: colors[y * width + x], copied.
    static cRasterBrush makeDibPattern(uint32 width, uint32 height, const ::color* colors);

    uint32 kind;             // RasterBrushKind
    pixelFormat color;       // SOLID and HATCH: the raw pixel
    uint32 hatch;            // HATCH: RasterHatchStyle
    uint32 tileWidth;        // MONO and DIB: the tile size
    uint32 tileHeight;
    cArray<uint8> tileBits;  // MONO: 0 or 1 per pixel
    cArray<::color> tileColors; // DIB: colors per pixel
};

/*
 * What a shape call draws with. The defaults give a hollow shape with a null
 * pen; set 'brush' and/or 'pen' to draw.
 *
 *  - brush: NULL means no interior fill. The pointer is kept by reference only
 *    for the duration of the call.
 *  - pen: NULL (or a PS_NULL pen) means no outline. A cosmetic or geometric pen
 *    (cRasterPen) draws the outline; its 'color' is the raw pen pixel. A wide
 *    PS_INSIDEFRAME pen shrinks the box of Rectangle, RoundRect, Ellipse, Chord
 *    and Pie so that the outline stays inside it.
 *  - rop2: the ROP2 (RASTER_R2_*) of the outline and of the fill.
 *  - bkMode / bkPixel: the background of styled cosmetic pens in OPAQUE mode
 *    (the gap pixels of dashes), as in cRasterLineState.
 */
class cRasterShapeStyle
{
public:
    cRasterShapeStyle()
        : brush(NULL), pen(NULL), rop2(RASTER_R2_COPYPEN),
          bkMode(RASTER_TRANSPARENT), bkPixel(0), textPixel(0),
          brushOriginX(0), brushOriginY(0)
    {
    }

    const cRasterBrush* brush;
    const cRasterPen* pen;
    uint32 rop2;
    uint32 bkMode;
    pixelFormat bkPixel;
    // Mono pattern brushes: the text (0 bit) and background (1 bit) pixels.
    pixelFormat textPixel;
    // The brush origin in device coordinates (SetBrushOrgEx).
    int32 brushOriginX;
    int32 brushOriginY;
};

/*
 * Rectangle: outline and interior together cover [l,r) x [t,b) (the outline of
 * a 1-pixel cosmetic pen is the border of [l, r-1] x [t, b-1], the interior is
 * inside it). With a null pen the fill is one pixel smaller: [l,r-1) x [t,b-1)
 * (Win32 Rectangle remarks). Empty boxes (zero width or height after
 * normalization) draw nothing.
 */
void rasterRectangle(cRasterSurface& dst, const cRasterShapeStyle& style,
                     int32 left, int32 top, int32 right, int32 bottom);

/*
 * RoundRect with corner ellipses of width 'ellipseWidth' and height
 * 'ellipseHeight' (the region of cRasterRegion::setRoundRect; negative sizes
 * are taken as absolute values). The outline follows the boundary of that region.
 */
void rasterRoundRect(cRasterSurface& dst, const cRasterShapeStyle& style,
                     int32 left, int32 top, int32 right, int32 bottom,
                     int32 ellipseWidth, int32 ellipseHeight);

/*
 * Ellipse in the box. The interior is cRasterRegion::setEllipse of the box;
 * the outline follows the boundary of that region.
 */
void rasterEllipse(cRasterSurface& dst, const cRasterShapeStyle& style,
                   int32 left, int32 top, int32 right, int32 bottom);

/*
 * Arc: the part of the ellipse of the box from the radial to (xStart, yStart)
 * to the radial to (xEnd, yEnd), in 'direction'. Outline only (no fill). Equal
 * start and end radials draw the complete ellipse outline.
 */
void rasterArc(cRasterSurface& dst, const cRasterShapeStyle& style,
               int32 left, int32 top, int32 right, int32 bottom,
               int32 xStart, int32 yStart, int32 xEnd, int32 yEnd,
               uint32 direction = RASTER_AD_COUNTERCLOCKWISE);

/*
 * Chord: the arc of rasterArc closed by the straight chord. The interior is
 * the polygon of the arc points (filled with the brush); the outline is the arc
 * plus the chord. Equal radials give the complete ellipse.
 */
void rasterChord(cRasterSurface& dst, const cRasterShapeStyle& style,
                 int32 left, int32 top, int32 right, int32 bottom,
                 int32 xStart, int32 yStart, int32 xEnd, int32 yEnd,
                 uint32 direction = RASTER_AD_COUNTERCLOCKWISE);

/*
 * Pie: the arc closed by two radials through the centre of the box. The
 * interior is the polygon (centre, arc points); the outline is centre -> arc
 * -> centre. Equal radials give the complete ellipse and one radial.
 */
void rasterPie(cRasterSurface& dst, const cRasterShapeStyle& style,
               int32 left, int32 top, int32 right, int32 bottom,
               int32 xStart, int32 yStart, int32 xEnd, int32 yEnd,
               uint32 direction = RASTER_AD_COUNTERCLOCKWISE);

/*
 * Polygon: 'count' points (count >= 3, the polygon is closed implicitly). The
 * interior is filled with 'mode' (RASTER_ALTERNATE or RASTER_WINDING) and the
 * outline is the closed path. Fewer than 3 points draw nothing.
 */
void rasterPolygon(cRasterSurface& dst, const cRasterShapeStyle& style,
                   const cRasterPoint* points, uint32 count,
                   RasterPolyFillMode mode = RASTER_ALTERNATE);

/*
 * PolyPolygon: 'polyCount' closed contours, contour c has counts[c] points,
 * consecutive in 'points'. The interior is the fill of all the contours together
 * with 'mode' (cRasterRegion::setPolyPolygon); each contour is outlined.
 */
void rasterPolyPolygon(cRasterSurface& dst, const cRasterShapeStyle& style,
                       const cRasterPoint* points, const uint32* counts,
                       uint32 polyCount, RasterPolyFillMode mode = RASTER_ALTERNATE);

/*
 * PolyBezier: the cubic Bezier curve through points[0], then the triples
 * (points[1..3], points[4..6], ...). 'count' must be 3n+1 with n >= 1. The
 * curve is flattened (rasterFlattenBezier rules) and the polyline is stroked
 * with the pen. Outline only.
 */
void rasterPolyBezier(cRasterSurface& dst, const cRasterShapeStyle& style,
                      const cRasterPoint* points, uint32 count);

/*
 * PolyBezierTo: as rasterPolyBezier, but the curve starts at the current
 * position of 'state' and 'count' is 3n (the control and end points). The
 * current position moves to the last point.
 */
void rasterPolyBezierTo(cRasterSurface& dst, cRasterLineState& state,
                        const cRasterShapeStyle& style,
                        const cRasterPoint* points, uint32 count);

/*
 * Flatten one cubic Bezier curve p0..p3 into integer points: the points after
 * p0 up to and including p3, appended to 'out'. The number of segments is
 * 1 + (sum of the control polygon's Manhattan lengths) / 8, at most 64. Point i
 * is B(i/N) evaluated exactly in 64 bit integers and rounded half up. Returns
 * false (nothing appended) if a coordinate is beyond +-2^20.
 */
bool rasterFlattenBezier(const cRasterPoint& p0, const cRasterPoint& p1,
                         const cRasterPoint& p2, const cRasterPoint& p3,
                         cArray<cRasterPoint>& out);

#endif // __TBA_STL_VISION_RASTER_RASTERSHAPE_H
