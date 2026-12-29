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
 * rasterStroke.cpp
 *
 * Wide geometric pens (the stroke rules). The stroke of a
 * polyline is the union of convex pieces: a quadrilateral per segment, a square
 * or round cap at the two ends, and a round, bevel or miter join at every
 * interior point. The pieces are rasterised into a coverage mask: a pixel is
 * covered when its centre (the integer point) is inside a piece, using half open
 * rows and columns for the convex pieces and a closed disc for round pieces.
 * Every covered pixel is then combined with the ROP2 exactly once, so pieces
 * that overlap never apply an XOR twice. Only this file knows about the
 * geometry; the polygon fill is internal.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterLine.h"
#include "Vision/raster/internal/rasterLineInternal.h"

// Floating point helpers (no libm in portable code)

static double absD(double v)
{
    return (v < 0) ? -v : v;
}

static double clampD(double v, double lo, double hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static double sqrtD(double v)
{
    if (v <= 0)
        return 0;
    double x = (v > 1) ? v : 1;
    for (uint32 k = 0; k < 200; k++)
        x = 0.5 * (x + v / x);
    return x;
}

// Floor and ceiling of a value inside the int32 range
static int32 floorI(double v)
{
    int32 t = (int32)v;
    return ((double)t > v) ? (t - 1) : t;
}

static int32 ceilI(double v)
{
    int32 t = (int32)v;
    return ((double)t < v) ? (t + 1) : t;
}

// Ceiling of a value inside the int64 range (relative coordinates may span
// more than 32 bits when the path origin is far from the surface)
static int64 ceilL(double v)
{
    int64 t = (int64)v;
    return ((double)t < v) ? (t + 1) : t;
}

static int64 floorL(double v)
{
    int64 t = (int64)v;
    return ((double)t > v) ? (t - 1) : t;
}

/*
 * The coverage mask: one byte per pixel of a rectangle of the surface.
 */
class cStrokeMask
{
public:
    cStrokeMask() : m_left(0), m_top(0), m_width(0), m_height(0), m_originX(0), m_originY(0) {}

    // Allocate the mask of 'rect' (not empty), cleared. The geometry is computed
    // relative to (originX, originY), an integer point of the path, so that a
    // translated stroke gets bit identical coordinates (exact boundaries).
    void init(const cRasterRect& rect, int32 originX, int32 originY)
    {
        m_originX = originX;
        m_originY = originY;
        m_left = rect.left;
        m_top = rect.top;
        m_width = rect.width();
        m_height = rect.height();
        uint64 size = (uint64)m_width * m_height;
        if (size > 0x20000000)
            XSTL_THROW(cException, EXCEPTION_OUT_OF_MEM);
        m_bits.changeSize((uint32)size, false);
        uint8* b = m_bits.getBuffer();
        for (uint32 k = 0; k < (uint32)size; k++)
            b[k] = 0;
    }

    int32 left() const { return m_left; }
    int32 top() const { return m_top; }
    int32 right() const { return m_left + (int32)m_width; }
    int32 bottom() const { return m_top + (int32)m_height; }
    int32 originX() const { return m_originX; }
    int32 originY() const { return m_originY; }

    // Mark the pixel (x, y) if it is inside the mask.
    void set(int32 x, int32 y)
    {
        if ((x >= left()) && (x < right()) && (y >= top()) && (y < bottom()))
            setInside(x, y);
    }

    // Mark (x, y), which the caller checked to be inside the mask.
    void setInside(int32 x, int32 y)
    {
        m_bits.getBuffer()[(uint32)(y - m_top) * m_width + (uint32)(x - m_left)] = 1;
    }

    bool isSet(int32 x, int32 y) const
    {
        return m_bits.getBuffer()[(uint32)(y - m_top) * m_width + (uint32)(x - m_left)] != 0;
    }

private:
    int32 m_left;
    int32 m_top;
    uint32 m_width;
    uint32 m_height;
    int32 m_originX;
    int32 m_originY;
    cBuffer m_bits;
};

/*
 * Fill the convex polygon with 'n' vertices (xs, ys), n <= 4. The pixel (x, y)
 * is inside when lo <= x < hi on its row y, where [lo, hi) is the intersection
 * of the polygon with the row (edges use ya <= y < yb, so a shared edge is not
 * counted twice).
 */
static void fillConvex(cStrokeMask& mask, const double* xs, const double* ys, uint32 n)
{
    for (int32 y = mask.top(); y < mask.bottom(); y++)
    {
        bool any = false;
        double lo = 0;
        double hi = 0;
        double yc = (double)((int64)y - mask.originY());
        for (uint32 k = 0; k < n; k++)
        {
            uint32 k2 = (k + 1) % n;
            double ya = ys[k];
            double yb = ys[k2];
            if (!((ya <= yc && yc < yb) || (yb <= yc && yc < ya)))
                continue;
            double x = xs[k] + (yc - ya) * (xs[k2] - xs[k]) / (yb - ya);
            if (!any || (x < lo)) lo = x;
            if (!any || (x > hi)) hi = x;
            any = true;
        }
        if (!any)
            continue;

        // Clamp in the double domain before the conversion (relative x)
        double left = (double)((int64)mask.left() - mask.originX()) - 1;
        double right = (double)((int64)mask.right() - mask.originX()) + 1;
        int64 i0 = ceilL(clampD(lo, left, right)) + mask.originX();
        int64 i1 = ceilL(clampD(hi, left, right)) + mask.originX();
        if (i0 < mask.left()) i0 = mask.left();
        if (i1 > mask.right()) i1 = mask.right();
        for (int64 x = i0; x < i1; x++)
            mask.setInside((int32)x, y);
    }
}

// Fill the closed disc of radius 'r' centred on (cx, cy).
static void fillDisc(cStrokeMask& mask, double cx, double cy, double r)
{
    double r2 = r * r;
    double left = (double)((int64)mask.left() - mask.originX()) - 1;
    double right = (double)((int64)mask.right() - mask.originX()) + 1;
    double top = (double)((int64)mask.top() - mask.originY()) - 1;
    double bottom = (double)((int64)mask.bottom() - mask.originY()) + 1;
    int64 x0 = floorL(clampD(cx - r, left, right)) + mask.originX();
    int64 x1 = ceilL(clampD(cx + r, left, right)) + mask.originX();
    int64 y0 = floorL(clampD(cy - r, top, bottom)) + mask.originY();
    int64 y1 = ceilL(clampD(cy + r, top, bottom)) + mask.originY();
    for (int64 y = y0; y <= y1; y++)
    {
        for (int64 x = x0; x <= x1; x++)
        {
            double dx = (double)(x - mask.originX()) - cx;
            double dy = (double)(y - mask.originY()) - cy;
            if ((dx * dx + dy * dy <= r2) && (x >= mask.left()) && (x < mask.right()) &&
                (y >= mask.top()) && (y < mask.bottom()))
            {
                mask.setInside((int32)x, (int32)y);
            }
        }
    }
}

// Unit direction from p to q (p != q).
static void unitDirection(const cRasterPoint& p, const cRasterPoint& q, double& ux, double& uy)
{
    double dx = (double)q.x - (double)p.x;
    double dy = (double)q.y - (double)p.y;
    double len = sqrtD(dx * dx + dy * dy);
    ux = dx / len;
    uy = dy / len;
}

void rasterLineStrokeWide(cRasterSurface& dst, const cRasterPen& pen,
                          const cRasterPoint& start,
                          const cRasterPoint* points, uint32 count,
                          uint32 rop2)
{
    // The path without repeated points
    cArray<cRasterPoint> path;
    path.append(start);
    for (uint32 k = 0; k < count; k++)
    {
        const cRasterPoint& last = path[path.getSize() - 1];
        if ((last.x != points[k].x) || (last.y != points[k].y))
            path.append(points[k]);
    }
    if (path.getSize() < 2)
        return;

    cRasterRect visible = dst.getClipBounds();
    if (visible.isEmpty())
        return;

    double h = (double)pen.width / 2.0;
    uint32 cap = pen.style & RASTER_PS_ENDCAP_MASK;
    uint32 join = pen.style & RASTER_PS_JOIN_MASK;
    double limit = (double)pen.miterLimit;

    // The bounding box of the stroke, grown by the half width (and the miter
    // tip, which is at most miterLimit half widths away)
    double growth = h + 2;
    if ((join == RASTER_PS_JOIN_MITER) && (limit > 1))
        growth = h * limit + 2;
    double minX = path[0].x, maxX = path[0].x, minY = path[0].y, maxY = path[0].y;
    for (uint32 k = 1; k < path.getSize(); k++)
    {
        double px = path[k].x;
        double py = path[k].y;
        if (px < minX) minX = px;
        if (px > maxX) maxX = px;
        if (py < minY) minY = py;
        if (py > maxY) maxY = py;
    }
    cRasterRect box(floorI(clampD(minX - growth, visible.left - 1.0, visible.right + 1.0)),
                    floorI(clampD(minY - growth, visible.top - 1.0, visible.bottom + 1.0)),
                    ceilI(clampD(maxX + growth, visible.left - 1.0, visible.right + 1.0)) + 1,
                    ceilI(clampD(maxY + growth, visible.top - 1.0, visible.bottom + 1.0)) + 1);
    if (!box.intersect(visible))
        return;

    // Geometry relative to the first point of the path (an integer)
    int32 ox = path[0].x;
    int32 oy = path[0].y;
    cStrokeMask mask;
    mask.init(box, ox, oy);

    uint32 segments = path.getSize() - 1;
    for (uint32 k = 0; k < segments; k++)
    {
        const cRasterPoint& a = path[k];
        const cRasterPoint& b = path[k + 1];
        double ux, uy;
        unitDirection(a, b, ux, uy);
        double nx = -uy * h;
        double ny = ux * h;
        double e0 = ((k == 0) && (cap == RASTER_PS_ENDCAP_SQUARE)) ? h : 0;
        double e1 = ((k + 1 == segments) && (cap == RASTER_PS_ENDCAP_SQUARE)) ? h : 0;
        double ax = (double)((int64)a.x - ox), ay = (double)((int64)a.y - oy);
        double bx = (double)((int64)b.x - ox), by = (double)((int64)b.y - oy);

        double xs[4] = { ax - e0 * ux + nx, bx + e1 * ux + nx, bx + e1 * ux - nx, ax - e0 * ux - nx };
        double ys[4] = { ay - e0 * uy + ny, by + e1 * uy + ny, by + e1 * uy - ny, ay - e0 * uy - ny };
        fillConvex(mask, xs, ys, 4);

        if ((k == 0) && (cap == RASTER_PS_ENDCAP_ROUND))
            fillDisc(mask, ax, ay, h);
        if ((k + 1 == segments) && (cap == RASTER_PS_ENDCAP_ROUND))
            fillDisc(mask, bx, by, h);
    }

    // Joins at the interior points
    for (uint32 k = 0; k + 2 < path.getSize(); k++)
    {
        const cRasterPoint& p = path[k + 1];
        double jx = (double)((int64)p.x - ox);
        double jy = (double)((int64)p.y - oy);
        if (join == RASTER_PS_JOIN_ROUND)
        {
            fillDisc(mask, jx, jy, h);
        }
        double dAx, dAy, dBx, dBy;
        unitDirection(path[k], p, dAx, dAy);
        unitDirection(p, path[k + 2], dBx, dBy);
        double cross = dAx * dBy - dAy * dBx;
        double c = dAx * dBx + dAy * dBy;
        if (absD(cross) < 1e-9)
            continue;   // collinear or reversed: no bevel or miter piece

        // The outer side of the bend is opposite to the turn
        double sO = (cross > 0) ? -1.0 : 1.0;
        double uAx = -dAy, uAy = dAx;
        double uBx = -dBy, uBy = dBx;
        double paX = jx + sO * h * uAx, paY = jy + sO * h * uAy;
        double pbX = jx + sO * h * uBx, pbY = jy + sO * h * uBy;

        // Miter ratio |tip - J| / h = sqrt(2 / (1 + c)) against the limit
        bool miter = (join == RASTER_PS_JOIN_MITER) && (1.0 + c > 1e-9) &&
                     (2.0 / (1.0 + c) <= limit * limit);
        if (miter)
        {
            double tipX = jx + sO * h * (uAx + uBx) / (1.0 + c);
            double tipY = jy + sO * h * (uAy + uBy) / (1.0 + c);
            double xs[4] = { jx, paX, tipX, pbX };
            double ys[4] = { jy, paY, tipY, pbY };
            fillConvex(mask, xs, ys, 4);
        }
        else
        {
            double xs[3] = { jx, paX, pbX };
            double ys[3] = { jy, paY, pbY };
            fillConvex(mask, xs, ys, 3);
        }
    }

    // Each covered pixel gets the ROP2 once
    for (int32 y = mask.top(); y < mask.bottom(); y++)
    {
        for (int32 x = mask.left(); x < mask.right(); x++)
        {
            if (mask.isSet(x, y))
                dst.setPixel(x, y, pen.color, rop2);
        }
    }
}
