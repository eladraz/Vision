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
 * rasterTrapezoid.cpp
 *
 * Coverage rasterizer of RENDER trapezoids and triangles. The
 * model is the one documented in rasterTrapezoid.h. Per trapezoid and per pixel row
 * the 15 sub-scanlines are evaluated in 16.16 fixed point; the coverage of the row
 * is accumulated in a row buffer and then added to the mask (saturating, or
 * thresholded for A1). A trapezoid is clipped to the rectangles of the mask clip
 * list (disjoint, so each pixel is written once per trapezoid).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterTrapezoid.h"

namespace {

const int64 FIXED_ONE = 65536;

// floor(n / d) for d > 0 (C++ division truncates towards zero).
int64 floorDiv(int64 n, int64 d)
{
    int64 q = n / d;
    if ((n % d != 0) && (n < 0))
        q--;
    return q;
}

// The 16.16 x of a line at the sample height y (16.16). Either direction is accepted.
int64 lineAt(const cRasterFixedLine& line, int64 y)
{
    int64 x1 = line.p1.x, y1 = line.p1.y, x2 = line.p2.x, y2 = line.p2.y;
    if (y1 == y2)
        return x1;
    if (y2 < y1)
    {
        int64 t = x1; x1 = x2; x2 = t;
        t = y1; y1 = y2; y2 = t;
    }
    return x1 + floorDiv((x2 - x1) * (y - y1), y2 - y1);
}

// The sample height of sub-scanline n (n = 15 * row + j): round((2n + 1) * 65536 / 30).
int64 sampleY(int64 n)
{
    return (2 * (2 * n + 1) * FIXED_ONE + 30) / 60;
}

// Shifts a 16.16 value by a whole number of pixels; the result must stay in range.
int64 shiftFixed(int32 v, int32 pixels)
{
    int64 r = (int64)v + ((int64)pixels * FIXED_ONE);
    if (r > ((int64)1 << 30) || r < -((int64)1 << 30))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    return r;
}

// The ceiling of a / b for b > 0.
int64 ceilDiv(int64 a, int64 b)
{
    return -floorDiv(-a, b);
}

// A1 masks: one sample per pixel row, at the row centre (16.16 y = row + 1/2). A pixel
// is set when its own centre (px + 1/2) lies in the span [xL, xR) of that sample.
void rasterTrapInRectA1(const cRasterFixedTrapezoid& t, cRasterCompImage& mask, const cRasterRect& r)
{
    uint8* bits = mask.getBits();
    const int64 stride = mask.getStride();
    const int64 half = FIXED_ONE / 2;
    int64 rowFirst = floorDiv(t.top, FIXED_ONE);
    if (rowFirst < r.top)
        rowFirst = r.top;
    int64 rowLast = floorDiv(t.bottom - 1, FIXED_ONE);
    if (rowLast > r.bottom - 1)
        rowLast = r.bottom - 1;
    for (int64 row = rowFirst; row <= rowLast; row++)
    {
        const int64 y = row * FIXED_ONE + half;
        if (y < t.top || y >= t.bottom)
            continue;
        const int64 xl = lineAt(t.left, y);
        const int64 xr = lineAt(t.right, y);
        // Centres c = px * 65536 + 32768 with xl <= c < xr.
        int64 px0 = ceilDiv(xl - half, FIXED_ONE);
        int64 px1 = ceilDiv(xr - half, FIXED_ONE) - 1;
        if (px0 < r.left) px0 = r.left;
        if (px1 > r.right - 1) px1 = r.right - 1;
        uint8* line = bits + row * stride;
        for (int64 px = px0; px <= px1; px++)
            line[px >> 3] |= (uint8)(1 << (px & 7));
    }
}

// Adds the coverage of 't' (already in mask coordinates) to the rows and columns of
// the rectangle 'r' of the mask (A8). 'acc' holds r.getWidth() counters, all zero on entry.
void rasterTrapInRect(const cRasterFixedTrapezoid& t, cRasterCompImage& mask,
                      const cRasterRect& r, cArray<uint32>& acc)
{
    uint8* bits = mask.getBits();
    const int64 stride = mask.getStride();
    int64 rowFirst = floorDiv(t.top, FIXED_ONE);
    if (rowFirst < r.top)
        rowFirst = r.top;
    int64 rowLast = floorDiv(t.bottom - 1, FIXED_ONE);
    if (rowLast > r.bottom - 1)
        rowLast = r.bottom - 1;

    for (int64 row = rowFirst; row <= rowLast; row++)
    {
        int64 lo = r.right;
        int64 hi = r.left - 1;
        for (int64 j = 0; j < RASTER_TRAP_SUBLINES; j++)
        {
            const int64 y = sampleY(RASTER_TRAP_SUBLINES * row + j);
            if (y < t.top || y >= t.bottom)
                continue;
            const int64 xl = lineAt(t.left, y);
            const int64 xr = lineAt(t.right, y);
            if (xr <= xl)
                continue;

            int64 px0 = floorDiv(xl, FIXED_ONE);
            if (px0 < r.left)
                px0 = r.left;
            int64 px1 = floorDiv(xr - 1, FIXED_ONE);
            if (px1 > r.right - 1)
                px1 = r.right - 1;
            if (px0 > px1)
                continue;
            if (px0 < lo) lo = px0;
            if (px1 > hi) hi = px1;

            for (int64 px = px0; px <= px1; px++)
            {
                const int64 pl = px * FIXED_ONE;
                const int64 pr = pl + FIXED_ONE;
                const int64 a = (xl > pl) ? xl : pl;
                const int64 b = (xr < pr) ? xr : pr;
                if (b <= a)
                    continue;
                uint32 c;
                if (b - a >= FIXED_ONE)
                {
                    c = RASTER_TRAP_XLEVELS;
                }
                else
                {
                    // Left-edge partial rounds half down; right-edge and both-edge partials
                    // round half up (the reference AddTraps calibration, see rasterTrapezoid.h).
                    const int64 q = (b - a) * RASTER_TRAP_XLEVELS;
                    const bool leftOnly = (xl > pl) && (xr >= pr);
                    c = (uint32)(leftOnly ? ((q + 0x7FFF) >> 16) : ((q + 0x8000) >> 16));
                }
                acc[(uint32)(px - r.left)] += c;
            }
        }

        // Store the row with the saturating add.
        uint8* line = bits + row * stride;
        for (int64 px = lo; px <= hi; px++)
        {
            uint32& v = acc[(uint32)(px - r.left)];
            const uint32 cov = v;
            v = 0;
            if (cov == 0)
                continue;
            const uint32 sum = line[px] + cov;
            line[px] = (uint8)((sum > 0xFF) ? 0xFF : sum);
        }
    }
}

// The clip rectangles of the mask (the whole mask when there is no clip list), in
// mask pixels.
void forEachRect(const cRasterCompImage& mask, cArray<cRasterRect>& rects)
{
    const cRasterRect whole(0, 0, (int32)mask.getWidth(), (int32)mask.getHeight());
    rects.changeSize(0);
    if (!mask.hasClip())
    {
        rects.append(whole);
        return;
    }
    const cArray<cRasterRect>& clip = mask.getClip();
    for (uint32 i = 0; i < clip.getSize(); i++)
    {
        cRasterRect r = clip[i];
        if (r.intersect(whole))
            rects.append(r);
    }
}

void checkMask(const cRasterCompImage& mask)
{
    if (mask.isSolid() ||
        (mask.getFormat() != RASTER_COMP_A8 && mask.getFormat() != RASTER_COMP_A1))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
}

// Adds one trapezoid, offset by (xOff, yOff) pixels, to the rectangles of the mask.
void addTrapezoid(cRasterCompImage& mask, const cArray<cRasterRect>& rects, int32 xOff, int32 yOff,
                  const cRasterFixedTrapezoid& t, cArray<uint32>& acc)
{
    cRasterFixedTrapezoid s;
    s.top = (int32)shiftFixed(t.top, yOff);
    s.bottom = (int32)shiftFixed(t.bottom, yOff);
    s.left.p1 = cRasterFixedPoint((int32)shiftFixed(t.left.p1.x, xOff), (int32)shiftFixed(t.left.p1.y, yOff));
    s.left.p2 = cRasterFixedPoint((int32)shiftFixed(t.left.p2.x, xOff), (int32)shiftFixed(t.left.p2.y, yOff));
    s.right.p1 = cRasterFixedPoint((int32)shiftFixed(t.right.p1.x, xOff), (int32)shiftFixed(t.right.p1.y, yOff));
    s.right.p2 = cRasterFixedPoint((int32)shiftFixed(t.right.p2.x, xOff), (int32)shiftFixed(t.right.p2.y, yOff));
    if (s.bottom <= s.top)
        return;
    const bool a1 = (mask.getFormat() == RASTER_COMP_A1);
    for (uint32 i = 0; i < rects.getSize(); i++)
    {
        if (a1)
            rasterTrapInRectA1(s, mask, rects[i]);
        else
            rasterTrapInRect(s, mask, rects[i], acc);
    }
}

} // namespace

// The trapezoids of a triangle: the upper one (from the top vertex to the middle
// vertex) and the lower one (from the middle vertex to the bottom vertex). Both are
// bounded by the long edge (top to bottom vertex) and by one short edge.
uint32 rasterTriangleToTrapezoids(const cRasterFixedTriangle& tri, cRasterFixedTrapezoid out[2])
{
    cRasterFixedPoint a = tri.p1;
    cRasterFixedPoint b = tri.p2;
    cRasterFixedPoint c = tri.p3;
    cRasterFixedPoint t;
    if (b.y < a.y) { t = a; a = b; b = t; }
    if (c.y < a.y) { t = a; a = c; c = t; }
    if (c.y < b.y) { t = b; b = c; c = t; }
    if (a.y == c.y)
        return 0;

    // The sign of the cross product tells on which side of the long edge b lies.
    const int64 cross = ((int64)c.x - a.x) * ((int64)b.y - a.y) -
                        ((int64)c.y - a.y) * ((int64)b.x - a.x);
    if (cross == 0)
        return 0;
    const bool longRight = (cross > 0);
    const cRasterFixedLine longEdge(a, c);

    uint32 n = 0;
    if (b.y > a.y)
    {
        cRasterFixedTrapezoid& u = out[n++];
        u.top = a.y;
        u.bottom = b.y;
        const cRasterFixedLine shortEdge(a, b);
        u.left = longRight ? shortEdge : longEdge;
        u.right = longRight ? longEdge : shortEdge;
    }
    if (c.y > b.y)
    {
        cRasterFixedTrapezoid& l = out[n++];
        l.top = b.y;
        l.bottom = c.y;
        const cRasterFixedLine shortEdge(b, c);
        l.left = longRight ? shortEdge : longEdge;
        l.right = longRight ? longEdge : shortEdge;
    }
    return n;
}

void rasterAddTrapezoids(cRasterCompImage& mask, int32 xOff, int32 yOff,
                         const cRasterFixedTrapezoid* traps, uint32 count)
{
    checkMask(mask);
    cArray<cRasterRect> rects;
    forEachRect(mask, rects);
    cArray<uint32> acc;
    acc.changeSize(mask.getWidth(), (uint32)0);
    for (uint32 i = 0; i < count; i++)
        addTrapezoid(mask, rects, xOff, yOff, traps[i], acc);
}

namespace {

void addTriangle(cRasterCompImage& mask, const cArray<cRasterRect>& rects, int32 xOff, int32 yOff,
                 const cRasterFixedTriangle& tri, cArray<uint32>& acc)
{
    cRasterFixedTrapezoid traps[2];
    const uint32 n = rasterTriangleToTrapezoids(tri, traps);
    for (uint32 k = 0; k < n; k++)
        addTrapezoid(mask, rects, xOff, yOff, traps[k], acc);
}

} // namespace

void rasterAddTriangles(cRasterCompImage& mask, int32 xOff, int32 yOff,
                        const cRasterFixedTriangle* tris, uint32 count)
{
    checkMask(mask);
    cArray<cRasterRect> rects;
    forEachRect(mask, rects);
    cArray<uint32> acc;
    acc.changeSize(mask.getWidth(), (uint32)0);
    for (uint32 i = 0; i < count; i++)
        addTriangle(mask, rects, xOff, yOff, tris[i], acc);
}

void rasterAddTriStrip(cRasterCompImage& mask, int32 xOff, int32 yOff,
                       const cRasterFixedPoint* points, uint32 count)
{
    checkMask(mask);
    cArray<cRasterRect> rects;
    forEachRect(mask, rects);
    cArray<uint32> acc;
    acc.changeSize(mask.getWidth(), (uint32)0);
    for (uint32 i = 0; i + 2 < count; i++)
        addTriangle(mask, rects, xOff, yOff,
                    cRasterFixedTriangle(points[i], points[i + 1], points[i + 2]), acc);
}

void rasterAddTriFan(cRasterCompImage& mask, int32 xOff, int32 yOff,
                     const cRasterFixedPoint* points, uint32 count)
{
    checkMask(mask);
    cArray<cRasterRect> rects;
    forEachRect(mask, rects);
    cArray<uint32> acc;
    acc.changeSize(mask.getWidth(), (uint32)0);
    for (uint32 i = 1; i + 1 < count; i++)
        addTriangle(mask, rects, xOff, yOff,
                    cRasterFixedTriangle(points[0], points[i], points[i + 1]), acc);
}

void rasterCompositeTrapezoids(RasterPictOp op,
                               const cRasterCompImage& src, int32 srcX, int32 srcY,
                               cRasterCompImage& dst,
                               RasterCompFormat maskFormat,
                               const cRasterFixedTrapezoid* traps, uint32 count)
{
    if (maskFormat != RASTER_COMP_A8 && maskFormat != RASTER_COMP_A1)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if (count == 0)
        return;

    // The unclipped bounding box of the trapezoids (RENDER's origin for the source).
    int64 bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    for (uint32 i = 0; i < count; i++)
    {
        const cRasterFixedTrapezoid& t = traps[i];
        const int64 xs[4] = { t.left.p1.x, t.left.p2.x, t.right.p1.x, t.right.p2.x };
        int64 left = xs[0], right = xs[0];
        for (int k = 1; k < 4; k++)
        {
            if (xs[k] < left) left = xs[k];
            if (xs[k] > right) right = xs[k];
        }
        const int64 l = floorDiv(left, FIXED_ONE);
        const int64 r = -floorDiv(-right, FIXED_ONE);
        const int64 tp = floorDiv(t.top, FIXED_ONE);
        const int64 bt = -floorDiv(-(int64)t.bottom, FIXED_ONE);
        if (i == 0)
        {
            bx0 = l; bx1 = r; by0 = tp; by1 = bt;
        }
        else
        {
            if (l < bx0) bx0 = l;
            if (r > bx1) bx1 = r;
            if (tp < by0) by0 = tp;
            if (bt > by1) by1 = bt;
        }
    }
    if (bx1 <= bx0 || by1 <= by0)
        return;

    // Intersect with the destination and its clip (the bounding box of the clip list).
    cRasterRect area((int32)bx0, (int32)by0, (int32)bx1, (int32)by1);
    if (!area.intersect(cRasterRect(0, 0, (int32)dst.getWidth(), (int32)dst.getHeight())))
        return;
    if (dst.hasClip())
    {
        cRasterRect clipBox;
        const cArray<cRasterRect>& clip = dst.getClip();
        for (uint32 i = 0; i < clip.getSize(); i++)
            clipBox.unite(clip[i]);
        if (!area.intersect(clipBox))
            return;
    }

    const uint32 bw = (uint32)area.width();
    const uint32 bh = (uint32)area.height();
    const uint32 stride = (maskFormat == RASTER_COMP_A1) ? (bw + 7) / 8 : bw;
    cArray<uint8> buffer;
    buffer.changeSize(stride * bh, (uint8)0);
    cRasterCompImage mask = cRasterCompImage::makeImage(buffer.getBuffer(), bw, bh,
                                                        (int32)stride, maskFormat);
    // Mask pixel (0, 0) is the destination point (area.left, area.top).
    rasterAddTrapezoids(mask, -area.left, -area.top, traps, count);

    // Source pixel of destination pixel (x, y) is (x - bx0 + srcX, y - by0 + srcY).
    rasterComposite(op, src,
                    srcX + (int32)(area.left - bx0), srcY + (int32)(area.top - by0),
                    &mask, 0, 0,
                    dst, area.left, area.top, bw, bh);
}
