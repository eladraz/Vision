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
 * rasterPolygon.cpp
 *
 * Coverage of a polygon by signed-area accumulation. Each edge piece adds, to every
 * pixel row it crosses, the signed area it covers in each pixel (the scheme of the
 * classic analytic-coverage rasterizers): a pixel's running sum over a row is the
 * winding-weighted covered area of that pixel. The pieces are split at the clip's
 * left and right boundaries and their outside parts are moved onto the boundary, so
 * the winding of the visible pixels is preserved without touching them. The
 * accumulation covers only the visible bounds of the edges (a closed polygon has a
 * zero running sum right of its bounds, so the pixels there are empty).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterPolygon.h"

namespace {

// Coordinates beyond this magnitude, and NaN or infinity, make an edge unusable.
const double POLYGON_LIMIT = 1e300;

// Edges flatter than this in y add no measurable area and would overflow dx/dy.
const double POLYGON_MIN_DY = 1e-9;

// floor(v) and ceil(v), with the value clamped to [lo, hi] before the integer cast,
// so that a huge coordinate never reaches the conversion. NaN gives lo.
int64 floorClamped(double v, int64 lo, int64 hi)
{
    if (!(v > (double)lo))
        return lo;
    if (v >= (double)hi)
        return hi;
    int64 t = (int64)v;
    if ((double)t > v)
        t--;
    return t;
}

int64 ceilClamped(double v, int64 lo, int64 hi)
{
    if (!(v > (double)lo))
        return lo;
    if (v >= (double)hi)
        return hi;
    int64 t = (int64)v;
    if ((double)t < v)
        t++;
    return t;
}

// Adds the signed area of one edge piece to the accumulation buffer. The coordinates
// are relative to the visible bounds (x in [0, width], y in [0, rows] after clamping),
// (tx, ty) is the top endpoint, (bx, by) the bottom one, and 'stride' is width + 2
// floats per row, so that the cell right of the last column exists.
void accumulateEdge(float* acc, int64 stride, int64 rows, const cRasterPolygonEdge& e,
                    double tx, double ty, double bx, double by)
{
    const double dxdy = (bx - tx) / (by - ty);
    const int64 yFirst = floorClamped(ty, 0, rows);
    const int64 yEnd = ceilClamped(by, 0, rows);
    const int64 xMax = stride - 2;

    for (int64 y = yFirst; y < yEnd; y++)
    {
        const double ytop = ((double)y > ty) ? (double)y : ty;
        const double ybot = ((double)(y + 1) < by) ? (double)(y + 1) : by;
        const double dy = ybot - ytop;
        if (dy <= 0)
            continue;

        // The piece crosses this row from x to xNext; d is its signed height.
        const double x = tx + (ytop - ty) * dxdy;
        const double xNext = tx + (ybot - ty) * dxdy;
        const double d = dy * (double)e.dir;
        const double x0 = (x < xNext) ? x : xNext;
        const double x1 = (x < xNext) ? xNext : x;
        const int64 x0i = floorClamped(x0, 0, xMax);
        const int64 x1i = ceilClamped(x1, 0, xMax);
        const double x0floor = (double)x0i;
        const double x1ceil = (double)x1i;
        float* row = acc + y * stride;

        if (x1i <= x0i + 1)
        {
            // The piece stays within one pixel column (or two adjacent ones).
            const double xmf = 0.5 * (x + xNext) - x0floor;
            row[x0i] += (float)(d - d * xmf);
            row[x0i + 1] += (float)(d * xmf);
            continue;
        }

        // The piece spans several columns: the first, the middle ones and the last.
        const double s = 1.0 / (x1 - x0);
        const double x0f = x0 - x0floor;
        const double a0 = 0.5 * s * (1.0 - x0f) * (1.0 - x0f);
        const double x1f = x1 - x1ceil + 1.0;
        const double am = 0.5 * s * x1f * x1f;
        row[x0i] += (float)(d * a0);
        if (x1i == x0i + 2)
        {
            row[x0i + 1] += (float)(d * (1.0 - a0 - am));
        }
        else
        {
            const double a1 = s * (1.5 - x0f);
            row[x0i + 1] += (float)(d * (a1 - a0));
            for (int64 xi = x0i + 2; xi < x1i - 1; xi++)
                row[xi] += (float)(d * s);
            const double a2 = a1 + (double)(x1i - x0i - 3) * s;
            row[x1i - 1] += (float)(d * (1.0 - a2 - am));
        }
        row[x1i] += (float)(d * am);
    }
}

// The 8-bit coverage of a running sum under the fill rule.
uint8 coverageByte(double sum, RasterPolyFillMode rule)
{
    double c = (sum < 0) ? -sum : sum;
    if (rule == RASTER_ALTERNATE)
    {
        c -= 2.0 * (double)(int64)(c * 0.5);   // c modulo 2, c >= 0
        if (c > 1.0)
            c = 2.0 - c;
    }
    else if (c > 1.0)
    {
        c = 1.0;
    }
    int64 v = (int64)(c * 255.0 + 0.5);
    if (v < 0)
        v = 0;
    if (v > 255)
        v = 255;
    return (uint8)v;
}

} // namespace

cRasterPolygonCoverage::cRasterPolygonCoverage() :
    m_closed(false)
{
}

void cRasterPolygonCoverage::reset(const cRasterRect& clip)
{
    m_clip = clip;
    m_bounds = cRasterRect();
    m_closed = false;
    m_edges.changeSize(0);
}

void cRasterPolygonCoverage::addEdge(double x0, double y0, double x1, double y1)
{
    if (m_closed)
        XSTL_THROW(cException, EXCEPTION_VIOLATION);
    if (m_clip.isEmpty())
        return;
    // NaN and infinity fail both comparisons.
    if (!(x0 > -POLYGON_LIMIT && x0 < POLYGON_LIMIT && x1 > -POLYGON_LIMIT && x1 < POLYGON_LIMIT &&
          y0 > -POLYGON_LIMIT && y0 < POLYGON_LIMIT && y1 > -POLYGON_LIMIT && y1 < POLYGON_LIMIT))
        return;
    const double dy = y1 - y0;
    if (dy < POLYGON_MIN_DY && dy > -POLYGON_MIN_DY)
        return;

    const double left = (double)m_clip.left;
    const double right = (double)m_clip.right;
    const double dx = x1 - x0;

    // Parameters where the edge crosses the clip's left and right boundaries, in order.
    double ts[4];
    int32 count = 0;
    ts[count++] = 0.0;
    if (dx != 0.0)
    {
        const double tl = (left - x0) / dx;
        const double tr = (right - x0) / dx;
        if (tl > 0.0 && tl < 1.0)
            ts[count++] = tl;
        if (tr > 0.0 && tr < 1.0)
            ts[count++] = tr;
        if (count == 3 && ts[1] > ts[2])
        {
            const double t = ts[1];
            ts[1] = ts[2];
            ts[2] = t;
        }
    }
    ts[count++] = 1.0;

    for (int32 i = 0; i + 1 < count; i++)
    {
        // Piece endpoints; the outer ones are the edge's own endpoints.
        const double ta = ts[i];
        const double tb = ts[i + 1];
        double ax = (ta == 0.0) ? x0 : x0 + ta * dx;
        double ay = (ta == 0.0) ? y0 : y0 + ta * dy;
        double bx = (tb == 1.0) ? x1 : x0 + tb * dx;
        double by = (tb == 1.0) ? y1 : y0 + tb * dy;
        ax = (ax < left) ? left : ((ax > right) ? right : ax);
        bx = (bx < left) ? left : ((bx > right) ? right : bx);
        if (ay == by)
            continue;

        cRasterPolygonEdge e;
        e.dir = (dy > 0) ? 1 : -1;
        if (ay < by)
        {
            e.topX = ax; e.topY = ay; e.bottomX = bx; e.bottomY = by;
        }
        else
        {
            e.topX = bx; e.topY = by; e.bottomX = ax; e.bottomY = ay;
        }
        m_edges.append(e);
    }
}

void cRasterPolygonCoverage::close()
{
    m_closed = true;
    m_bounds = cRasterRect();
    if (m_edges.getSize() == 0)
        return;

    double minX = m_edges[0].topX, maxX = minX;
    double minY = m_edges[0].topY, maxY = minY;
    for (uint32 i = 0; i < m_edges.getSize(); i++)
    {
        const cRasterPolygonEdge& e = m_edges[i];
        if (e.topX < minX) minX = e.topX;
        if (e.topX > maxX) maxX = e.topX;
        if (e.bottomX < minX) minX = e.bottomX;
        if (e.bottomX > maxX) maxX = e.bottomX;
        if (e.topY < minY) minY = e.topY;
        if (e.bottomY > maxY) maxY = e.bottomY;
    }

    const int64 left = floorClamped(minX, m_clip.left, m_clip.right);
    const int64 right = ceilClamped(maxX, m_clip.left, m_clip.right);
    const int64 top = floorClamped(minY, m_clip.top, m_clip.bottom);
    const int64 bottom = ceilClamped(maxY, m_clip.top, m_clip.bottom);
    m_bounds = cRasterRect((int32)left, (int32)top, (int32)right, (int32)bottom);
}

void cRasterPolygonCoverage::render(RasterPolyFillMode rule, cRasterCompImage& out)
{
    render(rule, out, 0, 0);
}

void cRasterPolygonCoverage::render(RasterPolyFillMode rule, cRasterCompImage& out,
                                    int32 originX, int32 originY)
{
    if (rule != RASTER_ALTERNATE && rule != RASTER_WINDING)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if (out.isSolid() || out.getFormat() != RASTER_COMP_A8)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    close();

    // The part of the clip that the mask holds: it is the only part written.
    cRasterRect area = m_clip;
    if (!area.intersect(cRasterRect(originX, originY, originX + (int32)out.getWidth(),
                                    originY + (int32)out.getHeight())))
        return;

    uint8* bits = out.getBits();
    const int64 stride = out.getStride();
    for (int32 y = area.top; y < area.bottom; y++)
    {
        uint8* line = bits + (int64)(y - originY) * stride;
        for (int32 x = area.left; x < area.right; x++)
            line[x - originX] = 0;
    }

    if (m_bounds.isEmpty())
        return;

    const int64 width = m_bounds.width();
    const int64 height = m_bounds.height();
    const int64 accStride = width + 2;
    m_acc.changeSize((uint32)(accStride * height));
    float* acc = m_acc.getBuffer();
    for (int64 i = 0; i < accStride * height; i++)
        acc[i] = 0.0f;

    for (uint32 i = 0; i < m_edges.getSize(); i++)
    {
        const cRasterPolygonEdge& e = m_edges[i];
        accumulateEdge(acc, accStride, height, e,
                       e.topX - m_bounds.left, e.topY - m_bounds.top,
                       e.bottomX - m_bounds.left, e.bottomY - m_bounds.top);
    }

    // Row by row, the running sum is the coverage. Pixels of the area outside the
    // bounds stay zero; pixels of the bounds are summed from its first column.
    for (int64 r = 0; r < height; r++)
    {
        const int32 y = m_bounds.top + (int32)r;
        if (y < area.top || y >= area.bottom)
            continue;
        uint8* line = bits + (int64)(y - originY) * stride;
        const float* a = acc + r * accStride;
        double sum = 0.0;
        for (int64 c = 0; c < width; c++)
        {
            sum += a[c];
            const int32 x = m_bounds.left + (int32)c;
            if (x < area.left || x >= area.right)
                continue;
            line[x - originX] = coverageByte(sum, rule);
        }
    }
}
