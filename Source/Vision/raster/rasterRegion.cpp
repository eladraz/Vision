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
 * rasterRegion.cpp
 *
 * Implementation of cRasterRegion: the Y-X banded representation, the
 * canonical form, the set operations of CombineRgn (one sweep over the band
 * boundaries, one interval operation per row), offsets, point and rectangle
 * tests, and the region shapes (rectangle, ellipse, round rectangle, polygon).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterRegion.h"

// Largest coordinate magnitude accepted by setPolygon (keeps the 64 bit math exact)
static const int64 RASTER_POLY_MAX_COORD = 0x20000000;

// True if both span lists are equal (element by element).
static bool sameSpans(const cArray<cRasterSpan>& a, const cArray<cRasterSpan>& b)
{
    if (a.getSize() != b.getSize())
        return false;
    for (uint i = 0; i < a.getSize(); i++)
    {
        if (a[i] != b[i])
            return false;
    }
    return true;
}

// Append the span [l, r) to a sorted span list; it merges with the last span
// when they touch or overlap, so the list stays non-touching.
static void spanAppend(cArray<cRasterSpan>& out, int32 l, int32 r)
{
    if (l >= r)
        return;
    if (!out.isEmpty() && (out.getLast().right >= l))
    {
        if (r > out.getLast().right)
            out.getLast().right = r;
        return;
    }
    out.append(cRasterSpan(l, r));
}

// Floor division for a positive divisor.
static int64 floorDiv(int64 a, int64 b)
{
    int64 q = a / b;
    if ((a % b != 0) && (a < 0))
        q--;
    return q;
}

// Interval operation of one row: out = op(a, b) over the spans of the two lists.
static void combineSpans(const cArray<cRasterSpan>& a, const cArray<cRasterSpan>& b,
                         RasterRegionOp op, cArray<cRasterSpan>& out)
{
    // Sorted boundaries of both lists (every span contributes left, right).
    cArray<int32> xs;
    uint ia = 0, ib = 0;
    while ((ia < 2 * a.getSize()) || (ib < 2 * b.getSize()))
    {
        int32 v;
        bool takeA;
        if (ib >= 2 * b.getSize())
            takeA = true;
        else if (ia >= 2 * a.getSize())
            takeA = false;
        else
        {
            int32 va = (ia % 2 == 0) ? a[ia / 2].left : a[ia / 2].right;
            int32 vb = (ib % 2 == 0) ? b[ib / 2].left : b[ib / 2].right;
            takeA = (va <= vb);
        }
        if (takeA)
        {
            v = (ia % 2 == 0) ? a[ia / 2].left : a[ia / 2].right;
            ia++;
        }
        else
        {
            v = (ib % 2 == 0) ? b[ib / 2].left : b[ib / 2].right;
            ib++;
        }
        if (xs.isEmpty() || (xs.getLast() != v))
            xs.append(v);
    }

    // Walk the elementary intervals [x0, x1) with two monotone cursors.
    uint ca = 0, cb = 0;
    for (uint k = 0; k + 1 < xs.getSize(); k++)
    {
        int32 x0 = xs[k];
        int32 x1 = xs[k + 1];
        while ((ca < a.getSize()) && (a[ca].right <= x0))
            ca++;
        while ((cb < b.getSize()) && (b[cb].right <= x0))
            cb++;
        bool inA = (ca < a.getSize()) && (a[ca].left <= x0);
        bool inB = (cb < b.getSize()) && (b[cb].left <= x0);
        bool in = false;
        switch (op)
        {
        case RASTER_RGN_AND:  in = inA && inB; break;
        case RASTER_RGN_OR:   in = inA || inB; break;
        case RASTER_RGN_XOR:  in = inA != inB; break;
        case RASTER_RGN_DIFF: in = inA && !inB; break;
        case RASTER_RGN_COPY: in = inA; break;
        default: break;
        }
        if (in)
            spanAppend(out, x0, x1);
    }
}

// Ellipse test of a pixel centre given by its doubled offsets (x, y) from the
// centre of a w x h box: inside when x^2 h^2 + y^2 w^2 <= w^2 h^2.
static bool ellipseInside(int64 x, int64 y, int64 w, int64 h)
{
    return (x * x * h * h) + (y * y * w * w) <= (w * w * h * h);
}

/*
 * The first column i in [0, cols) whose pixel is inside the ellipse of size
 * w x h, for the row with doubled vertical offset 'yd'. The columns are the
 * left ones (X = 2i + 1 - w), and inside is monotone along them, so this is a
 * binary search. Returns 'cols' when no column is inside.
 */
static int32 leftEdge(int32 cols, int64 yd, int32 w, int32 h)
{
    int32 lo = 0;
    int32 hi = cols;
    while (lo < hi)
    {
        int32 mid = lo + (hi - lo) / 2;
        if (ellipseInside(2 * (int64)mid + 1 - w, yd, w, h))
            hi = mid;
        else
            lo = mid + 1;
    }
    return lo;
}

cRasterRegion::cRasterRegion()
{
}

void cRasterRegion::setEmpty()
{
    cArray<cRasterBand> none;
    assignBands(none);
}

// Replace the bands (already canonical) and recompute the bounding box.
void cRasterRegion::assignBands(cArray<cRasterBand>& bands)
{
    m_bands = bands;
    updateExtents();
}

void cRasterRegion::updateExtents()
{
    m_extents = cRasterRect();
    if (m_bands.isEmpty())
        return;
    int32 left = m_bands[0].spans[0].left;
    int32 right = m_bands[0].spans[0].right;
    for (uint i = 0; i < m_bands.getSize(); i++)
    {
        const cArray<cRasterSpan>& spans = m_bands[i].spans;
        if (spans[0].left < left)
            left = spans[0].left;
        if (spans[spans.getSize() - 1].right > right)
            right = spans[spans.getSize() - 1].right;
    }
    m_extents = cRasterRect(left, m_bands[0].top,
                            right, m_bands[m_bands.getSize() - 1].bottom);
}

/*
 * Append the rows [top, bottom) with 'spans'. A row range that touches the
 * last band (same bottom edge, same spans) extends that band, so identical
 * adjacent bands are always merged. Empty rows or spans are dropped.
 */
void cRasterRegion::appendBand(cArray<cRasterBand>& bands, int32 top, int32 bottom,
                               const cArray<cRasterSpan>& spans)
{
    if ((top >= bottom) || spans.isEmpty())
        return;
    if (!bands.isEmpty())
    {
        cRasterBand& last = bands.getLast();
        if ((last.bottom == top) && sameSpans(last.spans, spans))
        {
            last.bottom = bottom;
            return;
        }
    }
    cRasterBand band;
    band.top = top;
    band.bottom = bottom;
    band.spans = spans;
    bands.append(band);
}

// Win32 normalizes inverted coordinates of the rectangle based shapes.
static void normalizeBox(int32& left, int32& top, int32& right, int32& bottom)
{
    if (left > right)
    {
        int32 t = left; left = right; right = t;
    }
    if (top > bottom)
    {
        int32 t = top; top = bottom; bottom = t;
    }
}

int cRasterRegion::setRect(int32 left, int32 top, int32 right, int32 bottom)
{
    normalizeBox(left, top, right, bottom);
    cArray<cRasterBand> bands;
    if ((left < right) && (top < bottom))
    {
        cArray<cRasterSpan> spans;
        spans.append(cRasterSpan(left, right));
        appendBand(bands, top, bottom, spans);
    }
    assignBands(bands);
    return getType();
}

int cRasterRegion::setRect(const cRasterRect& rect)
{
    return setRect(rect.left, rect.top, rect.right, rect.bottom);
}

int cRasterRegion::setEllipse(int32 left, int32 top, int32 right, int32 bottom)
{
    normalizeBox(left, top, right, bottom);
    int64 w = (int64)right - left;
    int64 h = (int64)bottom - top;
    if ((w <= 0) || (h <= 0))
    {
        setEmpty();
        return RASTER_NULLREGION;
    }
    if ((w > RASTER_REGION_MAX_SHAPE) || (h > RASTER_REGION_MAX_SHAPE))
    {
        setEmpty();
        return RASTER_REGION_ERROR;
    }
    int32 W = (int32)w;
    int32 H = (int32)h;
    cArray<cRasterBand> bands;
    int32 half = (W + 1) / 2;
    for (int32 j = 0; j < H; j++)
    {
        // Pixel rows: the doubled vertical offset of the row centre.
        int32 lo = leftEdge(half, 2 * (int64)j + 1 - H, W, H);
        cArray<cRasterSpan> spans;
        spanAppend(spans, left + lo, right - lo);
        appendBand(bands, top + j, top + j + 1, spans);
    }
    assignBands(bands);
    return getType();
}

int cRasterRegion::setRoundRect(int32 left, int32 top, int32 right, int32 bottom,
                                int32 ellipseWidth, int32 ellipseHeight)
{
    normalizeBox(left, top, right, bottom);
    int64 w = (int64)right - left;
    int64 h = (int64)bottom - top;
    if ((w <= 0) || (h <= 0))
    {
        setEmpty();
        return RASTER_NULLREGION;
    }
    if ((w > RASTER_REGION_MAX_SHAPE) || (h > RASTER_REGION_MAX_SHAPE))
    {
        setEmpty();
        return RASTER_REGION_ERROR;
    }
    int32 W = (int32)w;
    int32 H = (int32)h;
    int32 ew = (ellipseWidth < 0) ? 0 : ((ellipseWidth > W) ? W : ellipseWidth);
    int32 eh = (ellipseHeight < 0) ? 0 : ((ellipseHeight > H) ? H : ellipseHeight);
    int32 cw = ew / 2;   // corner columns on each side
    int32 ch = eh / 2;   // corner rows on each side

    cArray<cRasterBand> bands;
    for (int32 j = 0; j < H; j++)
    {
        int32 lo = 0;
        // Distance of the row from the nearest horizontal edge.
        int32 dy = (j < H - 1 - j) ? j : (H - 1 - j);
        if (dy < ch)
        {
            // Corner row: the first corner column inside the corner ellipse.
            lo = leftEdge(cw, 2 * (int64)dy + 1 - eh, ew, eh);
        }
        cArray<cRasterSpan> spans;
        spanAppend(spans, left + lo, right - lo);
        appendBand(bands, top + j, top + j + 1, spans);
    }
    assignBands(bands);
    return getType();
}

int cRasterRegion::setPolygon(const cRasterPoint* points, uint32 count, RasterPolyFillMode mode)
{
    if (count < 3)
    {
        setEmpty();
        return RASTER_REGION_ERROR;
    }
    uint32 contourCount = count;
    return setPolyPolygon(points, &contourCount, 1, mode);
}

int cRasterRegion::setPolyPolygon(const cRasterPoint* points, const uint32* counts,
                                  uint32 polyCount, RasterPolyFillMode mode)
{
    // Contours with fewer than 3 points contribute no edges; the points of all
    // contours are read consecutively from 'points'.
    // The sum is computed in 64 bits after the pointer checks; a total that
    // does not fit 32 bits is refused (the offsets below are 32 bit).
    uint64 total = 0;
    if ((counts != NULL) && (points != NULL))
    {
        for (uint32 c = 0; c < polyCount; c++)
            total += counts[c];
    }
    if ((points == NULL) || (counts == NULL) || (polyCount == 0) || (total < 3) ||
        (total > 0xFFFFFFFFULL) ||
        ((mode != RASTER_ALTERNATE) && (mode != RASTER_WINDING)))
    {
        setEmpty();
        return RASTER_REGION_ERROR;
    }

    int32 minY = points[0].y;
    int32 maxY = points[0].y;
    int32 minX = points[0].x;
    int32 maxX = points[0].x;
    for (uint32 k = 0; k < total; k++)
    {
        int64 px = points[k].x;
        int64 py = points[k].y;
        if ((px > RASTER_POLY_MAX_COORD) || (px < -RASTER_POLY_MAX_COORD) ||
            (py > RASTER_POLY_MAX_COORD) || (py < -RASTER_POLY_MAX_COORD))
        {
            setEmpty();
            return RASTER_REGION_ERROR;
        }
        if (points[k].x < minX) minX = points[k].x;
        if (points[k].x > maxX) maxX = points[k].x;
        if (points[k].y < minY) minY = points[k].y;
        if (points[k].y > maxY) maxY = points[k].y;
    }

    if (((int64)maxY - minY > RASTER_REGION_MAX_SHAPE) || ((int64)maxX - minX > RASTER_REGION_MAX_SHAPE))
    {
        setEmpty();
        return RASTER_REGION_ERROR;
    }

    // Non-horizontal edges, oriented upwards-to-downwards: (xa, ya) is the top end.
    struct cEdge
    {
        int64 xa, ya, xb, yb;
        int32 dir;
    };
    cArray<cEdge> edges;
    uint32 base = 0;
    for (uint32 c = 0; c < polyCount; c++)
    {
        uint32 n = counts[c];
        for (uint32 k = 0; (n >= 3) && (k < n); k++)
        {
            const cRasterPoint& p = points[base + k];
            const cRasterPoint& q = points[base + (k + 1) % n];
            if (p.y == q.y)
                continue;
            cEdge e;
            if (p.y < q.y)
            {
                e.xa = p.x; e.ya = p.y; e.xb = q.x; e.yb = q.y; e.dir = 1;
            }
            else
            {
                e.xa = q.x; e.ya = q.y; e.xb = p.x; e.yb = p.y; e.dir = -1;
            }
            edges.append(e);
        }
        base += n;
    }

    // A crossing starts to count at the first pixel p with p + 0.5 >= x_c
    // (GDI convention: a centre on a left edge is inside, on a right edge outside),
    // where x_c = N / (2 D) for the row y: p = ceil((N - D) / (2D)).
    struct cEvent
    {
        int64 p;
        int32 dir;
    };
    cArray<cRasterBand> bands;
    cArray<cEvent> events;
    for (int32 y = minY; y < maxY; y++)
    {
        events.changeSize(0);
        for (uint32 k = 0; k < edges.getSize(); k++)
        {
            const cEdge& e = edges[k];
            if ((e.ya > y) || (y >= e.yb))
                continue;
            int64 D = e.yb - e.ya;
            int64 N = 2 * e.xa * D + (2 * (int64)y + 1 - 2 * e.ya) * (e.xb - e.xa);
            cEvent ev;
            ev.p = floorDiv(N - D + 2 * D - 1, 2 * D);
            ev.dir = e.dir;
            // Insertion sort by p (rows have few crossings).
            events.append(ev);
            uint pos = events.getSize() - 1;
            while ((pos > 0) && (events[pos - 1].p > ev.p))
            {
                events[pos] = events[pos - 1];
                pos--;
            }
            events[pos] = ev;
        }

        // Sweep: the state after all crossings with p <= x applies to [p, next).
        cArray<cRasterSpan> spans;
        int64 inCount = 0;
        int64 wind = 0;
        uint k = 0;
        while (k < events.getSize())
        {
            int64 p = events[k].p;
            while ((k < events.getSize()) && (events[k].p == p))
            {
                inCount++;
                wind += events[k].dir;
                k++;
            }
            if (k >= events.getSize())
                break;
            int64 next = events[k].p;
            bool inside = (mode == RASTER_ALTERNATE) ? ((inCount & 1) != 0) : (wind != 0);
            if (inside && (next > p))
                spanAppend(spans, (int32)p, (int32)next);
        }
        appendBand(bands, y, y + 1, spans);
    }
    assignBands(bands);
    return getType();
}

int cRasterRegion::combine(const cRasterRegion& a, const cRasterRegion& b, RasterRegionOp op)
{
    if ((op < RASTER_RGN_AND) || (op > RASTER_RGN_COPY))
    {
        setEmpty();
        return RASTER_REGION_ERROR;
    }

    // Build into a temporary: 'a' or 'b' may be this object.
    cArray<cRasterBand> result;
    cArray<cRasterSpan> noSpans;
    if (op == RASTER_RGN_COPY)
    {
        result = a.m_bands;
    }
    else
    {
        // The boundaries of both region: the sorted list of band edges.
        cArray<int32> ys;
        uint ia = 0, ib = 0;
        uint na = 2 * a.m_bands.getSize();
        uint nb = 2 * b.m_bands.getSize();
        while ((ia < na) || (ib < nb))
        {
            int32 va = 0, vb = 0;
            if (ia < na)
                va = (ia % 2 == 0) ? a.m_bands[ia / 2].top : a.m_bands[ia / 2].bottom;
            if (ib < nb)
                vb = (ib % 2 == 0) ? b.m_bands[ib / 2].top : b.m_bands[ib / 2].bottom;
            int32 v;
            if ((ib >= nb) || ((ia < na) && (va <= vb)))
            {
                v = va;
                ia++;
            }
            else
            {
                v = vb;
                ib++;
            }
            if (ys.isEmpty() || (ys.getLast() != v))
                ys.append(v);
        }

        // Every segment between two boundaries has one spans list per input.
        uint ca = 0, cb = 0;
        for (uint k = 0; k + 1 < ys.getSize(); k++)
        {
            int32 y0 = ys[k];
            int32 y1 = ys[k + 1];
            while ((ca < a.m_bands.getSize()) && (a.m_bands[ca].bottom <= y0))
                ca++;
            while ((cb < b.m_bands.getSize()) && (b.m_bands[cb].bottom <= y0))
                cb++;
            const cArray<cRasterSpan>& sa = ((ca < a.m_bands.getSize()) && (a.m_bands[ca].top <= y0)) ?
                                            a.m_bands[ca].spans : noSpans;
            const cArray<cRasterSpan>& sb = ((cb < b.m_bands.getSize()) && (b.m_bands[cb].top <= y0)) ?
                                            b.m_bands[cb].spans : noSpans;
            cArray<cRasterSpan> out;
            combineSpans(sa, sb, op, out);
            appendBand(result, y0, y1, out);
        }
    }
    assignBands(result);
    return getType();
}

int cRasterRegion::offset(int32 dx, int32 dy)
{
    if (!m_bands.isEmpty())
    {
        // Overflow: leave the region unchanged and report the error (OffsetRgn).
        const int64 lo = -(int64)0x80000000LL;
        const int64 hi = 0x7fffffffLL;
        if (((int64)m_extents.left + dx < lo) || ((int64)m_extents.right + dx > hi) ||
            ((int64)m_extents.top + dy < lo) || ((int64)m_extents.bottom + dy > hi))
            return RASTER_REGION_ERROR;
    }
    for (uint i = 0; i < m_bands.getSize(); i++)
    {
        cRasterBand& band = m_bands[i];
        band.top += dy;
        band.bottom += dy;
        for (uint j = 0; j < band.spans.getSize(); j++)
        {
            band.spans[j].left += dx;
            band.spans[j].right += dx;
        }
    }
    updateExtents();
    return getType();
}

int cRasterRegion::getType() const
{
    if (m_bands.isEmpty())
        return RASTER_NULLREGION;
    if ((m_bands.getSize() == 1) && (m_bands[0].spans.getSize() == 1))
        return RASTER_SIMPLEREGION;
    return RASTER_COMPLEXREGION;
}

bool cRasterRegion::containsPoint(int32 x, int32 y) const
{
    for (uint i = 0; i < m_bands.getSize(); i++)
    {
        const cRasterBand& band = m_bands[i];
        if ((y < band.top) || (y >= band.bottom))
            continue;
        for (uint j = 0; j < band.spans.getSize(); j++)
        {
            if ((x >= band.spans[j].left) && (x < band.spans[j].right))
                return true;
        }
    }
    return false;
}

bool cRasterRegion::intersectsRect(const cRasterRect& rect) const
{
    if (rect.isEmpty())
        return false;
    for (uint i = 0; i < m_bands.getSize(); i++)
    {
        const cRasterBand& band = m_bands[i];
        if ((band.top >= rect.bottom) || (band.bottom <= rect.top))
            continue;
        for (uint j = 0; j < band.spans.getSize(); j++)
        {
            if ((band.spans[j].left < rect.right) && (band.spans[j].right > rect.left))
                return true;
        }
    }
    return false;
}

bool cRasterRegion::equals(const cRasterRegion& other) const
{
    if (m_bands.getSize() != other.m_bands.getSize())
        return false;
    for (uint i = 0; i < m_bands.getSize(); i++)
    {
        const cRasterBand& a = m_bands[i];
        const cRasterBand& b = other.m_bands[i];
        if ((a.top != b.top) || (a.bottom != b.bottom) || !sameSpans(a.spans, b.spans))
            return false;
    }
    return true;
}

bool cRasterRegion::isCanonical() const
{
    if (m_bands.isEmpty())
        return (m_extents == cRasterRect());

    for (uint i = 0; i < m_bands.getSize(); i++)
    {
        const cRasterBand& band = m_bands[i];
        // Non-empty band, with sorted, non-touching, non-empty spans.
        if ((band.top >= band.bottom) || band.spans.isEmpty())
            return false;
        for (uint j = 0; j < band.spans.getSize(); j++)
        {
            if (band.spans[j].left >= band.spans[j].right)
                return false;
            if ((j > 0) && (band.spans[j - 1].right >= band.spans[j].left))
                return false;
        }
        if (i > 0)
        {
            const cRasterBand& prev = m_bands[i - 1];
            // Sorted and disjoint bands.
            if (band.top < prev.bottom)
                return false;
            // Adjacent identical bands must have been merged.
            if ((prev.bottom == band.top) && sameSpans(prev.spans, band.spans))
                return false;
        }
    }

    // The box is the bounding box of all spans.
    cRasterRect expected = cRasterRect();
    expected.left = m_bands[0].spans[0].left;
    expected.right = m_bands[0].spans[0].right;
    expected.top = m_bands[0].top;
    expected.bottom = m_bands[m_bands.getSize() - 1].bottom;
    for (uint i = 0; i < m_bands.getSize(); i++)
    {
        const cArray<cRasterSpan>& spans = m_bands[i].spans;
        if (spans[0].left < expected.left)
            expected.left = spans[0].left;
        if (spans[spans.getSize() - 1].right > expected.right)
            expected.right = spans[spans.getSize() - 1].right;
    }
    return (expected == m_extents);
}

uint32 cRasterRegion::getRectCount() const
{
    uint32 count = 0;
    for (uint i = 0; i < m_bands.getSize(); i++)
        count += m_bands[i].spans.getSize();
    return count;
}

cArray<cRasterRect> cRasterRegion::getRects() const
{
    cArray<cRasterRect> rects;
    for (uint i = 0; i < m_bands.getSize(); i++)
    {
        const cRasterBand& band = m_bands[i];
        for (uint j = 0; j < band.spans.getSize(); j++)
        {
            rects.append(cRasterRect(band.spans[j].left, band.top,
                                     band.spans[j].right, band.bottom));
        }
    }
    return rects;
}
