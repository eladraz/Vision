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
 * Differential test of the trapezoid and triangle rasterizer. The oldTrap namespace is the
 * rasterizer as it was before the incremental edge stepping (commits 22d220c and 3053d87 of
 * the fast-math branch, copied verbatim): it is the oracle. Random trapezoids, triangles,
 * strips and fans (degenerate, tiny, huge, negative coordinates, shared edges, left == right,
 * top == bottom, half-pixel ties, origin offsets, clip lists, pre-filled masks) are added to
 * an A8 and to an A1 mask by both, and the masks are compared byte for byte.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterTrapezoid.h"
#include "Vision/raster/internal/rasterFastMath.h"
#include "testUtils.h"
#include "tests.h"

// The rasterizer before the edge stepping (the oracle).
namespace oldTrap {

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

// The walk of the reference rasteriser for a trapezoid without a horizontal edge (see
// rasterTrapezoid.h): each edge keeps its x and an error term and moves down the sample heights
// (15 per pixel row: a small step of 4369 and the big step of 4370 from the last one of a row to
// the first one of the next). The walk starts at the first sample of the trapezoid (not at the
// rectangle), and the coverage of a row is summed in acc before the saturating add.
const int64 W_FIRST = 2185;
const int64 W_STEP_SMALL = 4369;
const int64 W_STEP_BIG = 4370;
const int64 W_LAST = W_FIRST + 14 * W_STEP_SMALL;
const int64 W_X_STEP_SMALL = 3855;
const int64 W_X_FIRST = 1928;

int64 wCeilSample(int64 y)
{
    if (y < 0)
        y = 0;
    const int64 f = y & 0xFFFF;
    const int64 i = y - f;
    int64 k = floorDiv(f - W_FIRST + (W_STEP_SMALL - 1), W_STEP_SMALL);
    int64 s = i + W_FIRST + k * W_STEP_SMALL;
    if (s - i > W_LAST)
        s = i + FIXED_ONE + W_FIRST;
    return s;
}

int64 wFloorSample(int64 y)
{
    const int64 f = y & 0xFFFF;
    const int64 i = y - f;
    int64 k = floorDiv(f - 1 - W_FIRST, W_STEP_SMALL);
    int64 s = i + W_FIRST + k * W_STEP_SMALL;
    if (s - i < W_FIRST)
        s = i - FIXED_ONE + W_LAST;
    return s;
}

class wEdge
{
public:
    // The line from its top point, its x and error term at the first sample 'yStart' (may lie
    // above the top point: the walk then goes backwards).
    void init(const cRasterFixedLine& line, int64 yStart)
    {
        const cRasterFixedPoint& top = (line.p1.y <= line.p2.y) ? line.p1 : line.p2;
        const cRasterFixedPoint& bot = (line.p1.y <= line.p2.y) ? line.p2 : line.p1;
        x = top.x;
        const int64 ddx = (int64)bot.x - top.x;
        dy = (int64)bot.y - top.y;
        if (ddx >= 0)
        {
            sign = 1;
            stepx = ddx / dy;
            dx = ddx % dy;
            e = -dy;
        }
        else
        {
            sign = -1;
            stepx = -((-ddx) / dy);
            dx = (-ddx) % dy;
            e = 0;
        }
        move(yStart - top.y);
    }

    // Moves the position by n sample units (n may be negative: the walk goes backwards).
    void move(int64 n)
    {
        x += n * stepx;
        const int64 ne = e + n * dx;
        if (n >= 0)
        {
            if (ne > 0)
            {
                const int64 k = (ne + dy - 1) / dy;
                e = ne - k * dy;
                x += k * sign;
            }
            else
                e = ne;
        }
        else
        {
            if (ne <= -dy)
            {
                const int64 k = -ne / dy;
                e = ne + k * dy;
                x -= k * sign;
            }
            else
                e = ne;
        }
    }
    int64 x;
    int64 e;
    int64 dx;
    int64 dy;
    int64 stepx;
    int64 sign;
};

void wStoreRow(uint8* line, int64 lo, int64 hi, cArray<uint32>& acc, const cRasterRect& r)
{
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

void rasterTrapInRectWalk(const cRasterFixedTrapezoid& t, cRasterCompImage& mask, const cRasterRect& r,
                          cArray<uint32>& acc)
{
    uint8* bits = mask.getBits();
    const int64 stride = mask.getStride();
    const int64 width = mask.getWidth();
    const int64 height = mask.getHeight();
    int64 top = wCeilSample(t.top);
    int64 bottom = t.bottom;
    if ((bottom >> 16) >= height)
        bottom = height * FIXED_ONE - 1;
    bottom = wFloorSample(bottom);
    if (bottom < top)
        return;

    wEdge l;
    wEdge rt;
    l.init(t.left, top);
    rt.init(t.right, top);
    int64 y = top;
    for (;;)
    {
        const int64 row = y >> 16;
        int64 lo = r.right;
        int64 hi = r.left - 1;
        bool last = false;
        for (;;)
        {
            int64 lx = l.x < 0 ? 0 : l.x;
            int64 rx = (rt.x >> 16) >= width ? width * FIXED_ONE - 1 : rt.x;
            if (rx > lx && row >= r.top && row < r.bottom)
            {
                const int64 lxi = lx >> 16;
                const int64 rxi = rx >> 16;
                const int64 lxs = ((lx & 0xFFFF) + W_X_FIRST) / W_X_STEP_SMALL;
                const int64 rxs = ((rx & 0xFFFF) + W_X_FIRST) / W_X_STEP_SMALL;
                for (int64 px = lxi; px <= rxi; px++)
                {
                    if (px < r.left || px >= r.right)
                        continue;
                    int64 c;
                    if (lxi == rxi)
                        c = rxs - lxs;
                    else if (px == lxi)
                        c = 17 - lxs;
                    else if (px == rxi)
                        c = rxs;
                    else
                        c = 17;
                    acc[(uint32)(px - r.left)] += (uint32)c;
                    if (px < lo) lo = px;
                    if (px > hi) hi = px;
                }
            }
            if (y == bottom)
            {
                last = true;
                break;
            }
            const bool bigStep = ((y & 0xFFFF) == W_LAST);
            if (bigStep)
            {
                l.move(W_STEP_BIG);
                rt.move(W_STEP_BIG);
                y += W_STEP_BIG;
            }
            else
            {
                l.move(W_STEP_SMALL);
                rt.move(W_STEP_SMALL);
                y += W_STEP_SMALL;
            }
            if ((y >> 16) != row)
                break;
        }
        if ((row >= r.top) && (row < r.bottom) && (lo <= hi))
            wStoreRow(bits + row * stride, lo, hi, acc, r);
        if (last)
            return;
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
        else if ((s.left.p1.y == s.left.p2.y) || (s.right.p1.y == s.right.p2.y))
            rasterTrapInRect(s, mask, rects[i], acc);
        else
            rasterTrapInRectWalk(s, mask, rects[i], acc);
    }
}

} // namespace

// rasterTriangleToTrapezoids() is not copied: it did not change, and the public one is used.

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


} // namespace oldTrap

namespace {

// A small deterministic generator (LCG, high bits).
class cDiffRandom
{
public:
    explicit cDiffRandom(uint32 seed) : m_state(seed) {}
    uint32 next()
    {
        m_state = m_state * 1664525u + 1013904223u;
        return m_state >> 8;
    }
    uint32 below(uint32 n) { return next() % n; }
private:
    uint32 m_state;
};

// A 16.16 coordinate: a whole pixel in [lo, hi] and a fraction (often none, or a half).
int32 randomCoord(cDiffRandom& rnd, int32 lo, int32 hi)
{
    int32 pix = lo + (int32)rnd.below((uint32)(hi - lo + 1));
    uint32 pick = rnd.below(6);
    int32 frac;
    if (pick == 0)
        frac = 0;
    else if (pick == 1)
        frac = 0x8000;
    else
        frac = (int32)rnd.below(65536);
    return pix * 65536 + frac;
}

// A trapezoid of one of several shapes, around a box of 'span' pixels.
cRasterFixedTrapezoid randomTrapezoid(cDiffRandom& rnd, int32 span)
{
    cRasterFixedTrapezoid t;
    const int32 lo = -span / 4;
    const int32 hi = span + span / 4;
    const uint32 kind = rnd.below(12);
    t.top = randomCoord(rnd, lo, hi);
    t.bottom = (kind == 0) ? t.top : randomCoord(rnd, lo, hi);
    if (kind == 1)
        t.bottom = t.top + (int32)rnd.below(65536);          // less than one pixel high
    if (kind == 2 && rnd.below(2))
        t.bottom = t.top - 65536 * (int32)(1 + rnd.below(8)); // crossed rows
    t.left.p1 = cRasterFixedPoint(randomCoord(rnd, lo, hi), randomCoord(rnd, lo, hi));
    t.left.p2 = cRasterFixedPoint(randomCoord(rnd, lo, hi), randomCoord(rnd, lo, hi));
    t.right.p1 = cRasterFixedPoint(randomCoord(rnd, lo, hi), randomCoord(rnd, lo, hi));
    t.right.p2 = cRasterFixedPoint(randomCoord(rnd, lo, hi), randomCoord(rnd, lo, hi));
    if (kind == 3)
        t.right = t.left;                                   // left == right
    if (kind == 4)
    {
        t.left.p1.y = t.top;                                // lines spanning exactly the rows
        t.left.p2.y = t.bottom;
        t.right.p1.y = t.top;
        t.right.p2.y = t.bottom;
    }
    if (kind == 5)
    {
        t.left.p1.y = t.left.p2.y;                          // horizontal edges
        t.right.p1.y = t.right.p2.y;
    }
    if (kind == 6)
        t.right.p1 = t.left.p2;                             // shared vertex
    if (kind == 7)
    {
        // Shared edge: the right line is the left line reversed.
        t.right.p1 = t.left.p2;
        t.right.p2 = t.left.p1;
    }
    if (kind == 8)
    {
        // Huge coordinates (up to the 2^30 limit after the origin offset).
        t.left.p1.x = -16000 * 65536 + (int32)rnd.below(65536);
        t.left.p2.x = 16000 * 65536 - (int32)rnd.below(65536);
    }
    return t;
}

cRasterFixedTriangle randomTriangle(cDiffRandom& rnd, int32 span)
{
    const int32 lo = -span / 4;
    const int32 hi = span + span / 4;
    cRasterFixedTriangle tri(cRasterFixedPoint(randomCoord(rnd, lo, hi), randomCoord(rnd, lo, hi)),
                             cRasterFixedPoint(randomCoord(rnd, lo, hi), randomCoord(rnd, lo, hi)),
                             cRasterFixedPoint(randomCoord(rnd, lo, hi), randomCoord(rnd, lo, hi)));
    const uint32 kind = rnd.below(10);
    if (kind == 0)
        tri.p3 = tri.p1;                                    // two equal points
    else if (kind == 1)
        tri.p3 = cRasterFixedPoint((tri.p1.x + tri.p2.x) / 2, (tri.p1.y + tri.p2.y) / 2); // collinear-ish
    else if (kind == 2)
        tri.p2.y = tri.p1.y;                                // horizontal side
    return tri;
}

// The mask bytes of a random mask of the format, with the bytes filled by the generator.
struct cMaskCase
{
    uint32 width;
    uint32 height;
    uint32 stride;
    bool a1;
    cArray<uint8> bits;
};

void makeMaskCase(cDiffRandom& rnd, cMaskCase& c, bool a1)
{
    c.width = 1 + rnd.below(a1 ? 150 : 120);
    c.height = 1 + rnd.below(120);
    c.a1 = a1;
    const uint32 pad = rnd.below(3);
    c.stride = a1 ? ((c.width + 7) / 8 + pad) : (c.width + pad);
    c.bits.changeSize(c.stride * c.height);
    for (uint32 i = 0; i < c.bits.getSize(); i++)
        c.bits[i] = (uint8)rnd.below(256);
}

cRasterCompImage imageOf(cMaskCase& c)
{
    return cRasterCompImage::makeImage(c.bits.getBuffer(), c.width, c.height, (int32)c.stride,
                                       c.a1 ? RASTER_COMP_A1 : RASTER_COMP_A8);
}

// One random case: the shapes of one call, applied by the oracle and the new code.
// The largest A8 byte difference of the run, in levels (printed by the test).
uint32 g_maxAaDiff = 0;

uint32 runCase(cDiffRandom& rnd, uint32& mismatches)
{
    cMaskCase base;
    makeMaskCase(rnd, base, rnd.below(3) == 0);
    cMaskCase other;
    other.width = base.width;
    other.height = base.height;
    other.stride = base.stride;
    other.a1 = base.a1;
    other.bits.changeSize(base.bits.getSize());
    for (uint32 i = 0; i < base.bits.getSize(); i++)
        other.bits[i] = base.bits[i];

    cRasterCompImage oldMask = imageOf(other);
    cRasterCompImage newMask = imageOf(base);
    if (rnd.below(3) == 0)
    {
        // A clip list of two disjoint rectangles (as the mask clip is in the callers).
        cRasterRect clip[2];
        const int32 mid = (int32)(base.height / 2);
        clip[0] = cRasterRect((int32)rnd.below(base.width), 0, (int32)base.width, mid);
        clip[1] = cRasterRect(0, mid, (int32)(rnd.below(base.width + 1)), (int32)base.height);
        clip[0].intersect(cRasterRect(0, 0, (int32)base.width, (int32)base.height));
        newMask.setClip(clip, 2);
        oldMask.setClip(clip, 2);
    }

    const int32 span = (int32)((base.width > base.height ? base.width : base.height) + 8);
    const int32 xOff = (int32)rnd.below(41) - 20;
    const int32 yOff = (int32)rnd.below(41) - 20;
    const uint32 kind = rnd.below(4);
    const uint32 count = 1 + rnd.below(6);
    if (kind == 0)
    {
        cArray<cRasterFixedTrapezoid> traps;
        traps.changeSize(count);
        for (uint32 i = 0; i < count; i++)
            traps[i] = randomTrapezoid(rnd, span);
        oldTrap::rasterAddTrapezoids(oldMask, xOff, yOff, traps.getBuffer(), count);
        rasterAddTrapezoids(newMask, xOff, yOff, traps.getBuffer(), count);
    }
    else if (kind == 1)
    {
        cArray<cRasterFixedTriangle> tris;
        tris.changeSize(count);
        for (uint32 i = 0; i < count; i++)
            tris[i] = randomTriangle(rnd, span);
        oldTrap::rasterAddTriangles(oldMask, xOff, yOff, tris.getBuffer(), count);
        rasterAddTriangles(newMask, xOff, yOff, tris.getBuffer(), count);
    }
    else
    {
        cArray<cRasterFixedPoint> pts;
        pts.changeSize(count + 2);
        for (uint32 i = 0; i < pts.getSize(); i++)
            pts[i] = cRasterFixedPoint(randomCoord(rnd, -span / 4, span + span / 4),
                                       randomCoord(rnd, -span / 4, span + span / 4));
        if (kind == 2)
        {
            oldTrap::rasterAddTriStrip(oldMask, xOff, yOff, pts.getBuffer(), pts.getSize());
            rasterAddTriStrip(newMask, xOff, yOff, pts.getBuffer(), pts.getSize());
        }
        else
        {
            oldTrap::rasterAddTriFan(oldMask, xOff, yOff, pts.getBuffer(), pts.getSize());
            rasterAddTriFan(newMask, xOff, yOff, pts.getBuffer(), pts.getSize());
        }
    }

    // The whole buffer (the padding and the bits beyond the row included).
    for (uint32 i = 0; i < base.bits.getSize(); i++)
    {
        uint32 a = base.bits[i], b = other.bits[i];
        uint32 d = (a > b) ? (a - b) : (b - a);
        if (d > g_maxAaDiff)
            g_maxAaDiff = d;
        if (d != 0)
            mismatches++;
    }
    return count;
}

} // namespace

class cTestRasterTrapezoidDiff : public cTestObject
{
public:
    virtual void test()
    {
        cDiffRandom rnd(20260101);
        uint32 mismatches = 0;
        uint32 shapes = 0;
        const uint32 cases = 100000;
        for (uint32 i = 0; i < cases; i++)
            shapes += runCase(rnd, mismatches);
        cout << "trapezoid diff: " << cases << " masks, " << shapes << " shapes, "
             << mismatches << " mismatching bytes, max A8 difference " << g_maxAaDiff
             << " level(s)" << endl;
        TESTS_ASSERT(mismatches == 0);
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterTrapezoidDiff g_globalTestRasterTrapezoidDiff;
