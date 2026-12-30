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
 * Parts of this file follow pixman 0.40, which is MIT licensed: sampleCeilY(), sampleFloorY(), struct sEdge
 * and rasterTrapInRectWalk() are written after its trapezoid rasteriser (pixman-trap.c and pixman-edge.c). The
 * copyright notices of those files:
 *
 * Copyright (c) 2002 Keith Packard, member of The XFree86 Project, Inc.
 * Copyright (c) 2004 Keith Packard
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the next
 * paragraph) shall be included in all copies or substantial portions of the
 * Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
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

// The row scratch of the A8 path: acc[i] holds the partial coverage of pixel r.left + i
// (the partial pixels, at the two ends of each span) and diff[i] the difference of the
// full-pixel runs (+17 where a run starts, -17 where it ends), whose prefix sum is the
// full-pixel coverage. Both are all zero between rows.
class cTrapScratch
{
public:
    explicit cTrapScratch(uint32 width)
    {
        acc.changeSize(width, (uint32)0);
        diff.changeSize(width, (int32)0);
    }
    cArray<uint32> acc;
    cArray<int32> diff;
};

// The 16.16 x of a line at successive sample heights, stepped without a division. The
// value is lineAt() of the line at the height: with (x1, y1) the endpoint of smaller y,
// x(Y) = x1 + floor(dx * (Y - y1) / dy) and the quotient q and remainder r (0 <= r < dy)
// of dx * (Y - y1) by dy are kept. For a step D = Y' - Y with dx * D = qd * dy + rd
// (0 <= rd < dy), the new quotient is q + qd + floor((r + rd) / dy). Here r + rd < 2 dy, so
// that floor is 0 or 1 and one comparison gives the exact new (q, r). The steps of the
// sample heights are 4369 or 4370 (the quotients for those are computed once per line); any
// other step is divided. A horizontal line (y1 == y2) is x1 at every height, as in lineAt().
class cEdgeStepper
{
public:
    cEdgeStepper() : m_flat(true), m_x1(0), m_y(0), m_y1(0), m_dx(0), m_dy(1), m_q(0), m_r(0) {}

    // Starts at height y with the line 'line'.
    void start(const cRasterFixedLine& line, int64 y)
    {
        int64 x1 = line.p1.x, y1 = line.p1.y, x2 = line.p2.x, y2 = line.p2.y;
        m_y = y;
        if (y1 == y2)
        {
            m_flat = true;
            m_x1 = x1;
            return;
        }
        if (y2 < y1)
        {
            int64 t = x1; x1 = x2; x2 = t;
            t = y1; y1 = y2; y2 = t;
        }
        m_flat = false;
        m_x1 = x1;
        m_y1 = y1;
        m_dx = x2 - x1;
        m_dy = y2 - y1;
        const int64 num = m_dx * (y - y1);
        m_q = floorDiv(num, m_dy);
        m_r = num - m_q * m_dy;
        for (uint32 k = 0; k < 2; k++)
            divideStep(STEP_OF[k], m_qd[k], m_rd[k]);
    }

    // The 16.16 x at the current height.
    int64 value() const
    {
        return m_flat ? m_x1 : m_x1 + m_q;
    }

    // Moves to the height y (any height not before the current one).
    void advance(int64 y)
    {
        const int64 d = y - m_y;
        m_y = y;
        if (m_flat)
            return;
        int64 qd, rd;
        if (d == STEP_OF[0]) { qd = m_qd[0]; rd = m_rd[0]; }
        else if (d == STEP_OF[1]) { qd = m_qd[1]; rd = m_rd[1]; }
        else divideStep(d, qd, rd);
        m_q += qd;
        m_r += rd;
        if (m_r >= m_dy)
        {
            m_r -= m_dy;
            m_q++;
        }
    }

private:
    // The sample heights step by 65536 * 4 / 30 (4369.07): the steps are 4369 or 4370.
    static const int64 STEP_OF[2];

    // dx * d = qd * dy + rd with 0 <= rd < dy.
    void divideStep(int64 d, int64& qd, int64& rd) const
    {
        const int64 product = m_dx * d;
        qd = floorDiv(product, m_dy);
        rd = product - qd * m_dy;
    }

    bool m_flat;
    int64 m_x1;
    int64 m_y;
    int64 m_y1;
    int64 m_dx;
    int64 m_dy;
    int64 m_q;
    int64 m_r;
    int64 m_qd[2];
    int64 m_rd[2];
};

const int64 cEdgeStepper::STEP_OF[2] = { 4369, 4370 };

// The A8 coverage of the pixel px of one span [xl, xr) of a sub-scanline, when the pixel is
// not a full pixel of the span (or when it is one, the same formula gives 17).
void addSpanPixel(int64 px, int64 xl, int64 xr, const cRasterRect& r, cTrapScratch& s)
{
    const int64 pl = px * FIXED_ONE;
    const int64 pr = pl + FIXED_ONE;
    const int64 a = (xl > pl) ? xl : pl;
    const int64 b = (xr < pr) ? xr : pr;
    if (b <= a)
        return;
    uint32 c;
    if (b - a >= FIXED_ONE)
    {
        c = RASTER_TRAP_XLEVELS;
    }
    else
    {
        const int64 q = (b - a) * RASTER_TRAP_XLEVELS;
        // Left-edge partial rounds half down; right-edge and both-edge partials
        // round half up (the reference AddTraps calibration, see rasterTrapezoid.h).
        const bool leftOnly = (xl > pl) && (xr >= pr);
        c = (uint32)(leftOnly ? ((q + 0x7FFF) >> 16) : ((q + 0x8000) >> 16));
    }
    s.acc[(uint32)(px - r.left)] += c;
}

// Adds the coverage of 't' (already in mask coordinates) to the rows and columns of
// the rectangle 'r' of the mask (A8), evaluating the edges at every sample height. It serves
// the trapezoids with a horizontal edge. 'scratch' is all zero on entry and on exit.
//
// Within a span [xl, xr) the pixels strictly between its first and last pixel are full (their
// bounds lie inside the span), so they are added as one run through 'diff'; only the two end
// pixels need the partial formula. The clip to 'r' does not change this: a pixel strictly
// between the clipped ends is still strictly between the unclipped ones.
void rasterTrapInRectSamples(const cRasterFixedTrapezoid& t, cRasterCompImage& mask,
                             const cRasterRect& r, cTrapScratch& s)
{
    uint8* bits = mask.getBits();
    const int64 stride = mask.getStride();
    int64 rowFirst = floorDiv(t.top, FIXED_ONE);
    if (rowFirst < r.top)
        rowFirst = r.top;
    int64 rowLast = floorDiv(t.bottom - 1, FIXED_ONE);
    if (rowLast > r.bottom - 1)
        rowLast = r.bottom - 1;
    if (rowFirst > rowLast)
        return;

    // The edges are stepped through the sub-scanlines of the rows in order (no gaps).
    cEdgeStepper left;
    cEdgeStepper right;
    left.start(t.left, sampleY(RASTER_TRAP_SUBLINES * rowFirst));
    right.start(t.right, sampleY(RASTER_TRAP_SUBLINES * rowFirst));
    bool first = true;

    for (int64 row = rowFirst; row <= rowLast; row++)
    {
        int64 lo = r.right;
        int64 hi = r.left - 1;
        for (int64 j = 0; j < RASTER_TRAP_SUBLINES; j++)
        {
            const int64 y = sampleY(RASTER_TRAP_SUBLINES * row + j);
            if (!first)
            {
                left.advance(y);
                right.advance(y);
            }
            first = false;
            if (y < t.top || y >= t.bottom)
                continue;
            const int64 xl = left.value();
            const int64 xr = right.value();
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

            addSpanPixel(px0, xl, xr, r, s);
            if (px1 > px0)
            {
                addSpanPixel(px1, xl, xr, r, s);
                if (px1 - px0 >= 2)
                {
                    s.diff[(uint32)(px0 + 1 - r.left)] += RASTER_TRAP_XLEVELS;
                    s.diff[(uint32)(px1 - r.left)] -= RASTER_TRAP_XLEVELS;
                }
            }
        }

        // Store the row with the saturating add (the prefix sum of 'diff' is the run coverage).
        uint8* line = bits + row * stride;
        int64 run = 0;
        for (int64 px = lo; px <= hi; px++)
        {
            const uint32 i = (uint32)(px - r.left);
            run += s.diff[i];
            s.diff[i] = 0;
            const uint32 cov = s.acc[i] + (uint32)run;
            s.acc[i] = 0;
            if (cov == 0)
                continue;
            const uint32 sum = line[px] + cov;
            line[px] = (uint8)((sum > 0xFF) ? 0xFF : sum);
        }
    }
}

// The sample grid of the 8-bit rasteriser: 15 sub-scanlines per row (heights STEP_Y_SMALL apart, the first at
// Y_FIRST) and 17 horizontal positions per pixel.
const int64 Y_SAMPLES = 15;
const int64 X_SAMPLES = 17;
const int64 Y_STEP_SMALL = FIXED_ONE / Y_SAMPLES;
const int64 Y_STEP_BIG = FIXED_ONE - (Y_SAMPLES - 1) * Y_STEP_SMALL;
const int64 Y_FIRST = Y_STEP_BIG / 2;
const int64 Y_LAST = Y_FIRST + (Y_SAMPLES - 1) * Y_STEP_SMALL;
const int64 X_STEP_SMALL = FIXED_ONE / X_SAMPLES;
const int64 X_STEP_BIG = FIXED_ONE - (X_SAMPLES - 1) * X_STEP_SMALL;
const int64 X_FIRST = X_STEP_BIG / 2;

// The smallest sample height >= y, and the largest one <= y (y16.16).
int64 sampleCeilY(int64 y)
{
    int64 f = y & 0xFFFF;
    int64 i = y - f;
    f = floorDiv(f - Y_FIRST + (Y_STEP_SMALL - 1), Y_STEP_SMALL) * Y_STEP_SMALL + Y_FIRST;
    if (f > Y_LAST)
    {
        f = Y_FIRST;
        i += FIXED_ONE;
    }
    return i | f;
}

int64 sampleFloorY(int64 y)
{
    int64 f = y & 0xFFFF;
    int64 i = y - f;
    f = floorDiv(f - 1 - Y_FIRST, Y_STEP_SMALL) * Y_STEP_SMALL + Y_FIRST;
    if (f < Y_FIRST)
    {
        f = Y_LAST;
        i -= FIXED_ONE;
    }
    return i | f;
}

// One edge of a trapezoid walked down the sample rows by an error term, like pixman's rasteriser does: the x
// moves by a whole step per sub-scanline plus one unit whenever the error passes zero.
struct sEdge
{
    int64 x, e, stepx, dx, dy, signdx;
    int64 stepxSmall, dxSmall, stepxBig, dxBig;

    void multi(int64 n, int64& stepOut, int64& dxOut) const
    {
        int64 ne = n * dx;
        int64 st = n * stepx;
        if (ne > 0)
        {
            int64 nx = ne / dy;
            ne -= nx * dy;
            st += nx * signdx;
        }
        dxOut = ne;
        stepOut = st;
    }

    // The line (either direction) from its top point down to yStart.
    void init(const cRasterFixedLine& line, int64 yStart)
    {
        const cRasterFixedPoint& top = (line.p1.y <= line.p2.y) ? line.p1 : line.p2;
        const cRasterFixedPoint& bot = (line.p1.y <= line.p2.y) ? line.p2 : line.p1;
        x = top.x;
        e = 0;
        const int64 ddx = (int64)bot.x - top.x;
        dy = (int64)bot.y - top.y;
        dx = 0;
        stepx = 0;
        signdx = 1;
        if (ddx >= 0)
        {
            signdx = 1;
            stepx = ddx / dy;
            dx = ddx % dy;
            e = -dy;
        }
        else
        {
            signdx = -1;
            stepx = -(-ddx / dy);
            dx = (-ddx) % dy;
            e = 0;
        }
        multi(Y_STEP_SMALL, stepxSmall, dxSmall);
        multi(Y_STEP_BIG, stepxBig, dxBig);
        step(yStart - top.y);
    }

    void step(int64 n)
    {
        x += n * stepx;
        const int64 ne = e + n * dx;
        if (n >= 0 && ne > 0)
        {
            const int64 nx = (ne + dy - 1) / dy;
            e = ne - nx * dy;
            x += nx * signdx;
        }
        else if (n < 0 && ne <= -dy)
        {
            // Backwards (the line starts below the first sample): the inverse of the forward step.
            const int64 nx = -ne / dy;
            e = ne + nx * dy;
            x -= nx * signdx;
        }
        else
            e = ne;
    }

    void stepSmall()
    {
        x += stepxSmall;
        e += dxSmall;
        if (e > 0)
        {
            e -= dy;
            x += signdx;
        }
    }

    void stepBig()
    {
        x += stepxBig;
        e += dxBig;
        if (e > 0)
        {
            e -= dy;
            x += signdx;
        }
    }
};

void addCoverage(uint8* line, int64 px, int64 value, const cRasterRect& r)
{
    if (px < r.left || px >= r.right)
        return;
    const int64 sum = line[px] + value;
    line[px] = (uint8)((sum > 0xFF) ? 0xFF : sum);
}

// The walk: the edges of a trapezoid without a horizontal edge are walked down the sample rows
// (sEdge), so the walk starts at the first sample inside 'r' (the walk of an edge is the same
// from any starting sample). A sub-scanline adds its 17 positions per pixel to the mask
// directly; the sum over the sub-scanlines of one trapezoid is at most 255.
void rasterTrapInRectWalk(const cRasterFixedTrapezoid& t, cRasterCompImage& mask, const cRasterRect& r)
{
    const int64 width = mask.getWidth();
    const int64 height = mask.getHeight();
    int64 top = t.top;
    if (top < 0)
        top = 0;
    if (top < (int64)r.top * FIXED_ONE)
        top = (int64)r.top * FIXED_ONE;
    top = sampleCeilY(top);
    int64 bottom = t.bottom;
    if ((bottom >> 16) >= height)
        bottom = height * FIXED_ONE - 1;
    if ((bottom >> 16) >= r.bottom)
        bottom = (int64)r.bottom * FIXED_ONE - 1;
    bottom = sampleFloorY(bottom);
    if (bottom < top)
        return;

    sEdge l, rt;
    l.init(t.left, top);
    rt.init(t.right, top);

    uint8* bits = mask.getBits();
    const int64 stride = mask.getStride();
    int64 y = top;
    for (;;)
    {
        const int64 row = y >> 16;
        int64 lx = l.x;
        if (lx < 0)
            lx = 0;
        int64 rx = rt.x;
        if ((rx >> 16) >= width)
            rx = width * FIXED_ONE - 1;
        if (rx > lx && row >= r.top && row < r.bottom)
        {
            uint8* line = bits + row * stride;
            int64 lxi = lx >> 16;
            int64 rxi = rx >> 16;
            const int64 lxs = ((lx & 0xFFFF) + X_FIRST) / X_STEP_SMALL;
            const int64 rxs = ((rx & 0xFFFF) + X_FIRST) / X_STEP_SMALL;
            if (lxi == rxi)
            {
                addCoverage(line, lxi, rxs - lxs, r);
            }
            else
            {
                addCoverage(line, lxi, X_SAMPLES - lxs, r);
                for (int64 px = lxi + 1; px < rxi; px++)
                    addCoverage(line, px, X_SAMPLES, r);
                addCoverage(line, rxi, rxs, r);
            }
        }
        if (y == bottom)
            break;
        if ((y & 0xFFFF) != Y_LAST)
        {
            l.stepSmall();
            rt.stepSmall();
            y += Y_STEP_SMALL;
        }
        else
        {
            l.stepBig();
            rt.stepBig();
            y += Y_STEP_BIG;
        }
    }
}

// Adds the coverage of 't' to the rectangle 'r' of the mask (A8): the walk, or for a trapezoid
// with a horizontal edge the per-sample evaluation (see rasterTrapInRectSamples).
void rasterTrapInRect(const cRasterFixedTrapezoid& t, cRasterCompImage& mask,
                      const cRasterRect& r, cTrapScratch& s)
{
    if ((t.left.p1.y == t.left.p2.y) || (t.right.p1.y == t.right.p2.y))
    {
        rasterTrapInRectSamples(t, mask, r, s);
        return;
    }
    rasterTrapInRectWalk(t, mask, r);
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
                  const cRasterFixedTrapezoid& t, cTrapScratch& scratch)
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
            rasterTrapInRect(s, mask, rects[i], scratch);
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
    cTrapScratch scratch(mask.getWidth());
    for (uint32 i = 0; i < count; i++)
        addTrapezoid(mask, rects, xOff, yOff, traps[i], scratch);
}

namespace {

void addTriangle(cRasterCompImage& mask, const cArray<cRasterRect>& rects, int32 xOff, int32 yOff,
                 const cRasterFixedTriangle& tri, cTrapScratch& scratch)
{
    cRasterFixedTrapezoid traps[2];
    const uint32 n = rasterTriangleToTrapezoids(tri, traps);
    for (uint32 k = 0; k < n; k++)
        addTrapezoid(mask, rects, xOff, yOff, traps[k], scratch);
}

} // namespace

void rasterAddTriangles(cRasterCompImage& mask, int32 xOff, int32 yOff,
                        const cRasterFixedTriangle* tris, uint32 count)
{
    checkMask(mask);
    cArray<cRasterRect> rects;
    forEachRect(mask, rects);
    cTrapScratch scratch(mask.getWidth());
    for (uint32 i = 0; i < count; i++)
        addTriangle(mask, rects, xOff, yOff, tris[i], scratch);
}

void rasterAddTriStrip(cRasterCompImage& mask, int32 xOff, int32 yOff,
                       const cRasterFixedPoint* points, uint32 count)
{
    checkMask(mask);
    cArray<cRasterRect> rects;
    forEachRect(mask, rects);
    cTrapScratch scratch(mask.getWidth());
    for (uint32 i = 0; i + 2 < count; i++)
        addTriangle(mask, rects, xOff, yOff,
                    cRasterFixedTriangle(points[i], points[i + 1], points[i + 2]), scratch);
}

void rasterAddTriFan(cRasterCompImage& mask, int32 xOff, int32 yOff,
                     const cRasterFixedPoint* points, uint32 count)
{
    checkMask(mask);
    cArray<cRasterRect> rects;
    forEachRect(mask, rects);
    cTrapScratch scratch(mask.getWidth());
    for (uint32 i = 1; i + 1 < count; i++)
        addTriangle(mask, rects, xOff, yOff,
                    cRasterFixedTriangle(points[0], points[i], points[i + 1]), scratch);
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
