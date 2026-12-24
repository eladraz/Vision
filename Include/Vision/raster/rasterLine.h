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

#ifndef __TBA_STL_VISION_RASTER_RASTERLINE_H
#define __TBA_STL_VISION_RASTER_RASTERLINE_H

/*
 * rasterLine.h
 *
 * GDI-exact lines for the Vision raster surface: cosmetic
 * lines (Bresenham with the diamond-exit rule, last pixel excluded), styled
 * cosmetic lines (dash/dot patterns that continue across the segments of one
 * call), geometric wide pens (caps, joins, miter limit, drawn as the union of
 * convex pieces), PS_INSIDEFRAME and PS_NULL, all combined with a ROP2 through
 * cRasterSurface::setPixel(). It implements the semantics of
 * gdi32 LineTo, Polyline and ExtCreatePen.
 *
 * Coordinates are logical surface coordinates (signed 32 bit, see
 * cRasterSurface). A line is drawn between two points: the start pixel is
 * drawn, the end pixel is not (except that the next segment of a polyline
 * draws it as its start pixel). Nothing is drawn outside the surface clip.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"

// Pen style values (Win32 numbers, so ExtCreatePen's style passes through).
enum RasterPenStyle
{
    RASTER_PS_SOLID        = 0,
    RASTER_PS_DASH         = 1,     // 18 on, 6 off
    RASTER_PS_DOT          = 2,     // 3 on, 3 off
    RASTER_PS_DASHDOT      = 3,     // 9 on, 6 off, 3 on, 6 off
    RASTER_PS_DASHDOTDOT   = 4,     // 9 on, 3 off, 3 on, 3 off, 3 on, 3 off
    RASTER_PS_NULL         = 5,     // draws nothing
    RASTER_PS_INSIDEFRAME  = 6,     // solid for lines; closed shapes stroke inside
    RASTER_PS_ALTERNATE    = 8,     // 1 on, 1 off
    RASTER_PS_STYLE_MASK   = 0x0000000F,

    RASTER_PS_ENDCAP_ROUND  = 0x00000000,
    RASTER_PS_ENDCAP_SQUARE = 0x00000100,
    RASTER_PS_ENDCAP_FLAT   = 0x00000200,
    RASTER_PS_ENDCAP_MASK   = 0x00000F00,

    RASTER_PS_JOIN_ROUND    = 0x00000000,
    RASTER_PS_JOIN_BEVEL    = 0x00001000,
    RASTER_PS_JOIN_MITER    = 0x00002000,
    RASTER_PS_JOIN_MASK     = 0x0000F000,

    RASTER_PS_COSMETIC      = 0x00000000,
    RASTER_PS_GEOMETRIC     = 0x00010000,
    RASTER_PS_TYPE_MASK     = 0x000F0000
};

// Background mode of the styled cosmetic pens (Win32 values).
enum RasterBkMode
{
    RASTER_TRANSPARENT = 1,
    RASTER_OPAQUE      = 2
};

/*
 * class cRasterPoint
 * A logical point (signed 32 bit, like the Win32 POINT).
 */
class cRasterPoint
{
public:
    cRasterPoint() : x(0), y(0) {}
    cRasterPoint(int32 px, int32 py) : x(px), y(py) {}
    int32 x;
    int32 y;
};

/*
 * class cRasterPen
 * A pen: the style word, the width, the raw pixel of the stroke and the miter
 * limit. The style word is the Win32 PS_* value of ExtCreatePen (style bits,
 * cap bits, join bits, PS_COSMETIC/PS_GEOMETRIC). A geometric pen of width 1
 * (or 0) is drawn as a cosmetic pen with its style (the same thing on GDI).
 * The pen is a plain value type.
 */
class cRasterPen
{
public:
    // Default: solid cosmetic pen of width 1, pixel 0, miter limit 10.
    cRasterPen() : style(RASTER_PS_SOLID), width(1), color(0), miterLimit(10.0f) {}

    // Cosmetic pen of width 1 (the CreatePen form). 'style' is a RASTER_PS_* style.
    static cRasterPen makeCosmetic(uint32 style, pixelFormat pixel)
    {
        cRasterPen p;
        p.style = style & RASTER_PS_STYLE_MASK;
        p.color = pixel;
        return p;
    }

    // Geometric pen (the ExtCreatePen form). 'style' is a complete PS_* word.
    static cRasterPen makeGeometric(uint32 style, uint32 penWidth,
                                    pixelFormat pixel, float limit = 10.0f)
    {
        cRasterPen p;
        p.style = (style & ~RASTER_PS_TYPE_MASK) | RASTER_PS_GEOMETRIC;
        p.width = penWidth;
        p.color = pixel;
        p.miterLimit = limit;
        return p;
    }

    // true if the stroke is a wide geometric outline (geometric and width > 1).
    bool isWide() const
    {
        return ((style & RASTER_PS_TYPE_MASK) == RASTER_PS_GEOMETRIC) && (width > 1);
    }

    uint32 style;       // RASTER_PS_* word (style, cap, join, type bits)
    uint32 width;       // logical width; cosmetic pens are always drawn 1 pixel wide
    pixelFormat color;  // the raw pixel of the stroke (a surface pixel value)
    float miterLimit;   // miter length / line width above which a miter becomes a bevel
};

/*
 * class cRasterLineState
 * The current position (MoveToEx/LineTo) and the background of the styled
 * pens (SetBkMode/SetBkColor). The state belongs to a device context; the
 * drawing functions read it and update the position. The dash pattern restarts
 * at the beginning of every call.
 */
class cRasterLineState
{
public:
    // Position (0, 0), transparent background, background pixel 0.
    cRasterLineState() : m_x(0), m_y(0), m_bkMode(RASTER_TRANSPARENT), m_bkPixel(0) {}

    // Current position.
    int32 getX() const { return m_x; }
    int32 getY() const { return m_y; }

    // Set the current position without drawing (MoveToEx).
    void moveTo(int32 x, int32 y) { m_x = x; m_y = y; }

    // Background mode (RASTER_TRANSPARENT or RASTER_OPAQUE) and the background pixel.
    uint32 getBkMode() const { return m_bkMode; }
    pixelFormat getBkPixel() const { return m_bkPixel; }
    void setBackground(uint32 mode, pixelFormat pixel)
    {
        m_bkMode = mode;
        m_bkPixel = pixel;
    }

private:
    int32 m_x;
    int32 m_y;
    uint32 m_bkMode;
    pixelFormat m_bkPixel;
};

/*
 * Draw a line from the current position to (x, y) and move the current position
 * there (LineTo). Cosmetic pens: the pixels of the Bresenham line, the end pixel
 * excluded. Wide pens: the outline of the segment with the pen caps. A zero
 * length line draws nothing. PS_NULL draws nothing but moves the position.
 * rop2 - a RasterRop2 code applied to every drawn pixel (once per pixel).
 */
void rasterLineTo(cRasterSurface& dst, cRasterLineState& state,
                  const cRasterPen& pen, int32 x, int32 y,
                  uint32 rop2 = RASTER_R2_COPYPEN);

/*
 * Polyline: draws points[0] -> points[1] -> ... -> points[count-1] as one
 * call. Like Win32 Polyline it neither uses nor updates the current position
 * ('state' supplies only the background). Styled cosmetic patterns continue
 * across the segments; wide pens get joins at the interior points. count < 2
 * draws nothing. PolyPolyline is one rasterPolyline() call per sub-polyline
 * (each restarts its pattern).
 */
void rasterPolyline(cRasterSurface& dst, cRasterLineState& state,
                    const cRasterPen& pen, const cRasterPoint* points,
                    uint32 count, uint32 rop2 = RASTER_R2_COPYPEN);

/*
 * PolylineTo: draws current position -> points[0] -> ... -> points[count-1]
 * (the segments are drawn from the current position, which is then set to the
 * last point). The same rules as rasterPolyline() otherwise.
 */
void rasterPolylineTo(cRasterSurface& dst, cRasterLineState& state,
                      const cRasterPen& pen, const cRasterPoint* points,
                      uint32 count, uint32 rop2 = RASTER_R2_COPYPEN);

#endif // __TBA_STL_VISION_RASTER_RASTERLINE_H
