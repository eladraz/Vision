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
 * rasterLine.cpp
 *
 * GDI-exact lines:
 *  - cosmetic lines: the Bresenham walk along the major axis with the exact
 *    minor value rounded to the nearest pixel (an exact half goes to the
 *    smaller minor coordinate: up for x-major lines, left for y-major lines,
 *    whatever the direction), the end pixel of every segment excluded,
 *    nothing for a zero length line;
 *  - styled cosmetic lines: dash/dot runs measured in drawn pixels, the phase
 *    continuing across the segments of one call; OPAQUE gaps use the background;
 *  - PS_NULL draws nothing; every other unknown style is solid;
 *  - wide geometric pens are delegated to rasterStroke.cpp.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterLine.h"
#include "Vision/raster/internal/rasterLineInternal.h"

// The dash patterns: runs of on, off, on, ... in pixels (see the API note).
static const uint8 kPatternDash[]       = { 18, 6 };
static const uint8 kPatternDot[]        = { 3, 3 };
static const uint8 kPatternDashDot[]    = { 9, 6, 3, 6 };
static const uint8 kPatternDashDotDot[] = { 9, 3, 3, 3, 3, 3 };
static const uint8 kPatternAlternate[]  = { 1, 1 };

// A dash pattern: the runs and their total length (the cycle).
class cLinePattern
{
public:
    cLinePattern() : runs(NULL), count(0), cycle(0) {}

    cLinePattern(const uint8* r, uint32 n) : runs(r), count(n), cycle(0)
    {
        for (uint32 k = 0; k < n; k++)
            cycle += r[k];
    }

    // The pixel at 'pos' (0 <= pos < cycle) is drawn (on) or a gap (off).
    bool isOn(uint32 pos) const
    {
        uint32 end = 0;
        for (uint32 k = 0; k < count; k++)
        {
            end += runs[k];
            if (pos < end)
                return (k & 1) == 0;
        }
        return true;
    }

    const uint8* runs;
    uint32 count;
    uint32 cycle;
};

// The pattern of a styled cosmetic pen; false for a solid pen.
static bool patternOf(uint32 style, cLinePattern& pattern)
{
    switch (style & RASTER_PS_STYLE_MASK)
    {
    case RASTER_PS_DASH:
        pattern = cLinePattern(kPatternDash, 2);
        return true;
    case RASTER_PS_DOT:
        pattern = cLinePattern(kPatternDot, 2);
        return true;
    case RASTER_PS_DASHDOT:
        pattern = cLinePattern(kPatternDashDot, 4);
        return true;
    case RASTER_PS_DASHDOTDOT:
        pattern = cLinePattern(kPatternDashDotDot, 6);
        return true;
    case RASTER_PS_ALTERNATE:
        pattern = cLinePattern(kPatternAlternate, 2);
        return true;
    default:
        return false;
    }
}

static int64 signOf(int64 v)
{
    return (v > 0) ? 1 : ((v < 0) ? -1 : 0);
}

// Number of pixels a segment draws before its end (max of the deltas).
static uint64 segmentSteps(int64 x0, int64 y0, int64 x1, int64 y1)
{
    int64 ax = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int64 ay = (y1 > y0) ? (y1 - y0) : (y0 - y1);
    return (uint64)((ax > ay) ? ax : ay);
}

/*
 * Draw one cosmetic segment (x0,y0) -> (x1,y1), end excluded. 'phase' is the
 * pattern position of the first pixel (ignored for a solid pen). 'visible' is
 * the clip bounding box of the surface (the caller skips an empty one). Only the
 * pixels of the major coordinate inside 'visible' are walked; the minor value of
 * pixel i never depends on where the walk starts, so the result is the same as
 * a walk from the start point.
 */
static void cosmeticSegment(cRasterSurface& dst,
                            int64 x0, int64 y0, int64 x1, int64 y1,
                            pixelFormat color, bool patterned,
                            const cLinePattern& pattern, uint64 phase,
                            bool opaque, pixelFormat bkPixel,
                            uint32 rop2, const cRasterRect& visible)
{
    int64 dx = x1 - x0;
    int64 dy = y1 - y0;
    uint64 n = segmentSteps(x0, y0, x1, y1);
    if (n == 0)
        return;

    bool xMajor = (dx > 0 ? dx : -dx) >= (dy > 0 ? dy : -dy);
    int64 major0 = xMajor ? x0 : y0;
    int64 minor0 = xMajor ? y0 : x0;
    int64 sMajor = xMajor ? signOf(dx) : signOf(dy);
    int64 sMinor = xMajor ? signOf(dy) : signOf(dx);
    uint64 minorLen = (uint64)(xMajor ? ((dy > 0) ? dy : -dy)
                                      : ((dx > 0) ? dx : -dx));
    // An exact half step rounds the offset up only when that moves the minor
    // coordinate down (the GIQ tie rule lights the top/left pixel).
    uint64 tieUp = (sMinor < 0) ? 1 : 0;

    // Visible range of the major and the minor coordinate
    int64 majLo = xMajor ? visible.left : visible.top;
    int64 majHi = xMajor ? visible.right : visible.bottom;
    int64 minLo = xMajor ? visible.top : visible.left;
    int64 minHi = xMajor ? visible.bottom : visible.right;

    // Pixels i in [iLo, iHi) have their major coordinate visible
    int64 iLo, iHi;
    if (sMajor > 0)
    {
        iLo = majLo - major0;
        iHi = majHi - major0;
    }
    else
    {
        iLo = major0 - majHi + 1;
        iHi = major0 - majLo + 1;
    }
    if (iLo < 0)
        iLo = 0;
    if (iHi > (int64)n)
        iHi = (int64)n;

    for (int64 i = iLo; i < iHi; i++)
    {
        // Exact minor offset m = i * minorLen / n, rounded to the nearest
        // integer; an exact half goes to the smaller minor coordinate (G2).
        // i < n and minorLen <= n < 2^32, so the product fits in 64 bits.
        uint64 prod = (uint64)i * minorLen;
        uint64 q = prod / n;
        uint64 r = prod % n;
        int64 m = (int64)q + (((2 * r > n) || ((2 * r == n) && tieUp)) ? 1 : 0);

        int64 major = major0 + sMajor * i;
        int64 minor = minor0 + sMinor * m;
        if ((minor < minLo) || (minor >= minHi))
            continue;

        int32 px = (int32)(xMajor ? major : minor);
        int32 py = (int32)(xMajor ? minor : major);

        bool on = true;
        if (patterned)
            on = pattern.isOn((uint32)((phase + (uint64)i) % pattern.cycle));
        if (on)
            dst.setPixel(px, py, color, rop2);
        else if (opaque)
            dst.setPixel(px, py, bkPixel, rop2);
    }
}

/*
 * The core of LineTo/Polyline: 'start' then the points, each a segment from the
 * previous one. When 'moveCurrent' is set, the current position of 'state' ends
 * at the last point (LineTo, PolylineTo); Polyline leaves it alone.
 */
static void strokeChain(cRasterSurface& dst, cRasterLineState& state,
                        const cRasterPen& pen, const cRasterPoint& start,
                        const cRasterPoint* points, uint32 count, uint32 rop2,
                        bool moveCurrent)
{
    cRasterPoint last = (count > 0) ? points[count - 1] : start;
    bool isNull = (pen.style & RASTER_PS_STYLE_MASK) == RASTER_PS_NULL;

    if ((count > 0) && !isNull)
    {
        if (pen.isWide())
        {
            rasterLineStrokeWide(dst, pen, start, points, count, rop2);
        }
        else
        {
            cRasterRect visible = dst.getClipBounds();
            cLinePattern pattern;
            // Geometric pens of width 1 are drawn with their style too
            bool patterned = patternOf(pen.style, pattern);
            bool opaque = (state.getBkMode() == RASTER_OPAQUE);

            uint64 phase = 0;
            cRasterPoint from = start;
            if (!visible.isEmpty())
            {
                for (uint32 k = 0; k < count; k++)
                {
                    const cRasterPoint& to = points[k];
                    cosmeticSegment(dst, from.x, from.y, to.x, to.y, pen.color,
                                    patterned, pattern, phase, opaque,
                                    state.getBkPixel(), rop2, visible);
                    if (patterned)
                        phase = (phase + segmentSteps(from.x, from.y, to.x, to.y)) % pattern.cycle;
                    from = to;
                }
            }
        }
    }
    if (moveCurrent)
        state.moveTo(last.x, last.y);
}

void rasterLineTo(cRasterSurface& dst, cRasterLineState& state,
                  const cRasterPen& pen, int32 x, int32 y, uint32 rop2)
{
    cRasterPoint target(x, y);
    strokeChain(dst, state, pen, cRasterPoint(state.getX(), state.getY()),
                &target, 1, rop2, true);
}

void rasterPolyline(cRasterSurface& dst, cRasterLineState& state,
                    const cRasterPen& pen, const cRasterPoint* points,
                    uint32 count, uint32 rop2)
{
    if (count == 0)
        return;
    strokeChain(dst, state, pen, points[0], points + 1, count - 1, rop2, false);
}

void rasterPolylineTo(cRasterSurface& dst, cRasterLineState& state,
                      const cRasterPen& pen, const cRasterPoint* points,
                      uint32 count, uint32 rop2)
{
    strokeChain(dst, state, pen, cRasterPoint(state.getX(), state.getY()),
                points, count, rop2, true);
}
