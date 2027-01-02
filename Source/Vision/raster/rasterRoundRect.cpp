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
 * rasterRoundRect.cpp
 *
 * Rounded rectangles, their borders and dashed lines (see rasterRoundRect.h).
 *
 * The coverage of a pixel comes from the geometry alone, never from the clip, so that a strip or a
 * single pixel is the same as the whole picture. Only the corner blocks and the tucked edges have
 * coverage between 0 and 1; the corner curves are integrated with three points. The rows are walked
 * in runs: a band of rows which share one pattern is one call of the compositor, and the pixels
 * outside the visible part are never looked at.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterRoundRect.h"
#include "Vision/raster/rasterPathStroke.h"
#include "Vision/raster/rasterPolygon.h"
#include "Vision/raster/internal/rasterMath.h"

namespace {

typedef int64 i64;
typedef uint64 u64;

i64 clampTo(i64 v, i64 lo, i64 hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

int32 toInt32(i64 v)
{
    return (int32)clampTo(v, -2147483647 - 1, 2147483647);
}

// A double in whole units, clamped before it is converted. NaN counts as far away.
i64 toI64(double v)
{
    if (!(v > -1e12))
        return -1000000000000LL;
    if (v > 1e12)
        return 1000000000000LL;
    return (i64)v;
}

// The distance of a point from an edge inside the shape, where it cannot be negative.
u64 nonNegative(i64 v)
{
    return (v < 0) ? 0 : (u64)v;
}

double clampUnit(double v)
{
    return (v < 0) ? 0 : ((v > 1) ? 1 : v);
}

// floor(a * b / c) for 0 <= a, b < 2^34 and 0 < c < 2^34, exactly. The product is split so that
// no step overflows int64; the result is at most a when b <= c.
i64 mulDiv(i64 a, i64 b, i64 c)
{
    const i64 hi = a * (b >> 17), lo = a * (b & 0x1FFFF);
    const i64 q = hi / c, r = hi % c;
    return q * 131072 + (r * 131072 + lo) / c;
}

// A shape in whole units: its edges, and the radii of the top left, top right, bottom right and
// bottom left corners, clockwise from the first. A corner is round when both of its radii are above 0.
struct cGeom
{
    cGeom() : l(0), t(0), r(0), b(0), empty(true)
    {
        for (int i = 0; i < 4; i++)
            rx[i] = ry[i] = 0;
    }
    i64 l, t, r, b;
    i64 rx[4], ry[4];
    bool empty;
};

cGeom toGeom(const cRasterRoundRect& s)
{
    cGeom g;
    g.l = s.left;
    g.t = s.top;
    g.r = s.right;
    g.b = s.bottom;
    g.empty = (g.r <= g.l) || (g.b <= g.t);
    for (int i = 0; i < 4; i++)
    {
        g.rx[i] = s.rx[i];
        g.ry[i] = s.ry[i];
    }
    return g;
}

// Fits the radii as CSS does. A corner with a radius of 0 or less is square. Where the two radii on
// one side are longer than the side, all radii are scaled by the same factor: the smallest of the
// sides over their sums. The scaled radii are rounded down, so that they still fit.
void fitGeom(cGeom& g)
{
    for (int i = 0; i < 4; i++)
        if (g.rx[i] <= 0 || g.ry[i] <= 0)
            g.rx[i] = g.ry[i] = 0;
    if (g.empty)
        return;
    const i64 w = g.r - g.l, h = g.b - g.t;
    const i64 side[4] = {w, h, w, h};
    const i64 sum[4] = {g.rx[0] + g.rx[1], g.ry[1] + g.ry[2], g.rx[2] + g.rx[3], g.ry[3] + g.ry[0]};
    i64 num = 1, den = 1;
    for (int k = 0; k < 4; k++)
        if (sum[k] > side[k] && (double)side[k] / sum[k] < (double)num / den)
        {
            num = side[k];
            den = sum[k];
        }
    if (num == den)
        return;
    for (int i = 0; i < 4; i++)
    {
        g.rx[i] = mulDiv(g.rx[i], num, den);
        g.ry[i] = mulDiv(g.ry[i], num, den);
        // A radius which rounds down to 0 makes its corner square, as it was for a radius of 0.
        if (g.rx[i] == 0 || g.ry[i] == 0)
            g.rx[i] = g.ry[i] = 0;
    }
}

// U(w): the distance from the side of a corner with radii a across and b down, at which the curve
// of the corner has the height w (counted up from the bottom of the corner block, as V does).
double curveAt(double a, double b, double w)
{
    double d = (b - w) / b;
    d = (d < 0) ? 0 : ((d > 1) ? 1 : d);
    return a * d * d / (1 + rasterSqrt(1 - d * d));
}

// The coverage of the pixel [u, u + 1) x [v, v + 1) of a corner block: u is the distance of the
// pixel's column from the outer side, v the distance of its row from the top (or bottom) edge. The
// curve is V(t) = b - (b / a) sqrt(t (2a - t)), from b at t = 0 to 0 at t = a, and inside is below it.
double cornerCover(double a, double b, double u, double v)
{
    const double nearEdge = rasterMin(rasterMax(curveAt(a, b, v + 1), u), u + 1);
    const double farEdge = rasterMin(rasterMax(curveAt(a, b, v), u), u + 1);
    double cover = u + 1 - farEdge;
    if (farEdge > nearEdge)
    {
        // With t = s * s the integrand (v + 1 - V(t)) * 2s is smooth, and three Gauss points are
        // enough over [sqrt(nearEdge), sqrt(farEdge)].
        const double kNode = 0.7745966692414834;   // sqrt(3 / 5)
        const double lo = rasterSqrt(nearEdge), hi = rasterSqrt(farEdge);
        const double mid = (lo + hi) / 2, half = (hi - lo) / 2;
        const double node[3] = {mid - half * kNode, mid, mid + half * kNode};
        const double weight[3] = {5.0 / 9, 8.0 / 9, 5.0 / 9};
        for (int i = 0; i < 3; i++)
        {
            const double s = node[i];
            const double inside = (v + 1 - b) + (b / a) * s * rasterSqrt(rasterMax(0, 2 * a - s * s));
            cover += half * weight[i] * inside * 2 * s;
        }
    }
    return clampUnit(cover);
}

// Whether the pixel (x, y) lies in the corner block k, the box of its corner: the top left, top
// right, bottom right and bottom left ones.
bool inBlock(const cGeom& g, int k, i64 x, i64 y)
{
    switch (k)
    {
    case 0: return g.rx[0] > 0 && x < g.l + g.rx[0] && y < g.t + g.ry[0];
    case 1: return g.rx[1] > 0 && x >= g.r - g.rx[1] && y < g.t + g.ry[1];
    case 2: return g.rx[2] > 0 && x >= g.r - g.rx[2] && y >= g.b - g.ry[2];
    default: return g.rx[3] > 0 && x < g.l + g.rx[3] && y >= g.b - g.ry[3];
    }
}

// The curve of a corner with radii a across and b down, at distance u from its outer side: the
// height V(u) = b - (b / a) sqrt(u (2a - u)) of the curve, from b at the side to 0 at the far end.
double curveHeight(double a, double b, double u)
{
    u = (u < 0) ? 0 : ((u > a) ? a : u);
    return b - (b / a) * rasterSqrt(u * (2 * a - u));
}

// The rows [lo, hi) of the box which the column x (a real column) lies inside of: the corners which
// cover the column bound the rows, the top ones from above and the bottom ones from below.
void columnBounds(const cGeom& g, double x, double& lo, double& hi)
{
    const double l = (double)g.l, r = (double)g.r, t = (double)g.t, b = (double)g.b;
    lo = t;
    hi = b;
    if (g.rx[0] > 0 && x < l + g.rx[0])
        lo = rasterMax(lo, t + curveHeight((double)g.rx[0], (double)g.ry[0], x - l));
    if (g.rx[1] > 0 && x >= r - g.rx[1])
        lo = rasterMax(lo, t + curveHeight((double)g.rx[1], (double)g.ry[1], r - x));
    if (g.rx[2] > 0 && x >= r - g.rx[2])
        hi = rasterMin(hi, b - curveHeight((double)g.rx[2], (double)g.ry[2], r - x));
    if (g.rx[3] > 0 && x < l + g.rx[3])
        hi = rasterMin(hi, b - curveHeight((double)g.rx[3], (double)g.ry[3], x - l));
}

// The part of the row [y, y + 1) which lies inside the shape in the column x, from 0 to 1.
struct cRowInside
{
    const cGeom* g;
    double y;

    double at(double x) const
    {
        double lo, hi;
        columnBounds(*g, x, lo, hi);
        return clampUnit(rasterMin(hi, y + 1) - rasterMax(lo, y));
    }
};

double absolute(double v)
{
    return (v < 0) ? -v : v;
}

// The integral of f over [a, b] by adaptive Simpson, given f at a, the middle and b, and the
// Simpson estimate 'whole' of that interval.
double adaptiveSimpson(const cRowInside& f, double a, double b, double fa, double fm, double fb,
                       double whole, double eps, int depth)
{
    const double m = (a + b) / 2;
    const double flm = f.at((a + m) / 2), frm = f.at((m + b) / 2);
    const double left = (m - a) / 6 * (fa + 4 * flm + fm);
    const double right = (b - m) / 6 * (fm + 4 * frm + fb);
    const double delta = left + right - whole;
    if (depth <= 0 || absolute(delta) <= 15 * eps)
        return left + right + delta / 15;
    return adaptiveSimpson(f, a, m, fa, flm, fm, left, eps / 2, depth - 1) +
           adaptiveSimpson(f, m, b, fm, frm, fb, right, eps / 2, depth - 1);
}

// The coverage of a pixel where two corner blocks overlap, as the diagonal corners of a box may do:
// the pixel is inside where it is inside both corners, so its coverage is the integral over its
// columns of the part of its row which lies inside. The curves have a square root at their ends,
// so the integral is adaptive; the pixels are few.
double overlapCover(const cGeom& g, i64 x, i64 y)
{
    const cRowInside f = {&g, (double)y};
    const double fa = f.at((double)x), fm = f.at((double)x + 0.5), fb = f.at((double)x + 1);
    return adaptiveSimpson(f, (double)x, (double)x + 1, fa, fm, fb, (fa + 4 * fm + fb) / 6,
                           1e-6, 10);
}

// The coverage of the pixel (x, y) by a fitted shape, from 0 to 1. Inside a single corner block the
// coverage is the closed form of cornerCover(); where two blocks overlap, overlapCover().
double shapeCover(const cGeom& g, i64 x, i64 y)
{
    if (g.empty || x < g.l || x >= g.r || y < g.t || y >= g.b)
        return 0;
    int found = -1, count = 0;
    for (int k = 0; k < 4; k++)
        if (inBlock(g, k, x, y))
        {
            count++;
            if (found < 0)
                found = k;
        }
    if (count == 0)
        return 1;
    if (count > 1)
        return overlapCover(g, x, y);
    const double xl = (double)(x - g.l), xr = (double)(g.r - 1 - x);
    const double yt = (double)(y - g.t), yb = (double)(g.b - 1 - y);
    switch (found)
    {
    case 0: return cornerCover((double)g.rx[0], (double)g.ry[0], xl, yt);
    case 1: return cornerCover((double)g.rx[1], (double)g.ry[1], xr, yt);
    case 2: return cornerCover((double)g.rx[2], (double)g.ry[2], xr, yb);
    default: return cornerCover((double)g.rx[3], (double)g.ry[3], xl, yb);
    }
}

// The coverage of a pixel outside the band of the curves of a shape which is not tucked: the pixel
// is wholly inside or wholly outside, and the ellipse of its corner says which without a square
// root. The corner point of the pixel which is farthest from the centre of the ellipse decides.
double wholeCover(const cGeom& g, i64 x, i64 y)
{
    if (g.empty || x < g.l || x >= g.r || y < g.t || y >= g.b)
        return 0;
    int found = -1, count = 0;
    for (int k = 0; k < 4; k++)
        if (inBlock(g, k, x, y))
        {
            count++;
            if (found < 0)
                found = k;
        }
    if (count == 0)
        return 1;
    if (count > 1)
        return overlapCover(g, x, y);
    const bool left = (found == 0 || found == 3), top = (found == 0 || found == 1);
    const double a = (double)g.rx[found], b = (double)g.ry[found];
    const double u = left ? (double)(x - g.l) : (double)(g.r - 1 - x);
    const double v = top ? (double)(y - g.t) : (double)(g.b - 1 - y);
    const double du = (a - u) / a, dv = (b - v) / b;
    return (du * du + dv * dv <= 1) ? 1 : 0;
}

// A shape as it is drawn. A tucked shape lies half a pixel inside its edges, for what an opaque
// border covers: its cover of a pixel is the mean of the four cells of the doubled pixel, which
// are the cover of the doubled shape d.
struct cShape
{
    cGeom g;
    cGeom d;
    bool tucked;
};

cShape makeShape(const cRasterRoundRect& s, bool tucked)
{
    cShape shape;
    shape.g = toGeom(s);
    fitGeom(shape.g);
    shape.tucked = tucked;
    if (!tucked)
        return shape;
    const cGeom& g = shape.g;
    cGeom& d = shape.d;
    d.l = 2 * g.l + 1;
    d.t = 2 * g.t + 1;
    d.r = 2 * g.r - 1;
    d.b = 2 * g.b - 1;
    for (int i = 0; i < 4; i++)
    {
        d.rx[i] = (g.rx[i] > 0) ? 2 * g.rx[i] - 1 : 0;
        d.ry[i] = (g.ry[i] > 0) ? 2 * g.ry[i] - 1 : 0;
    }
    // The doubled radii are fitted again: a side which was exactly full is half a pixel too long.
    d.empty = g.empty || (d.r <= d.l) || (d.b <= d.t);
    fitGeom(d);
    shape.g.empty = shape.g.empty || d.empty;
    return shape;
}

// The coverage of the pixel (x, y) of a shape as it is drawn, from 0 to 1.
double coverOf(const cShape& s, i64 x, i64 y)
{
    if (!s.tucked)
        return shapeCover(s.g, x, y);
    if (s.g.empty || x < s.g.l || x >= s.g.r || y < s.g.t || y >= s.g.b)
        return 0;
    double sum = 0;
    for (i64 j = 0; j < 2; j++)
        for (i64 i = 0; i < 2; i++)
            sum += shapeCover(s.d, 2 * x + i, 2 * y + j);
    return sum / 4;
}

// The columns of one row where the drawing may change from pixel to pixel, as ranges [from, to),
// and the cuts between which a row is constant. A row 'all' varies everywhere.
struct cRowCuts
{
    enum { MAX_RANGES = 32, MAX_CUTS = 96 };

    cRowCuts() : ranges(0), all(false), curved(false), cuts(0) {}

    void addRange(i64 from, i64 to)
    {
        if (to > from && ranges < MAX_RANGES)
        {
            rangeFrom[ranges] = from;
            rangeTo[ranges] = to;
            ranges++;
        }
    }

    void addCut(i64 x)
    {
        if (cuts < MAX_CUTS)
            cut[cuts++] = x;
    }

    bool varies(i64 x) const
    {
        if (all)
            return true;
        for (int i = 0; i < ranges; i++)
            if (rangeFrom[i] <= x && x < rangeTo[i])
                return true;
        return false;
    }

    i64 rangeFrom[MAX_RANGES], rangeTo[MAX_RANGES];
    int ranges;
    bool all;
    bool curved;   // the row runs through a corner block
    i64 cut[MAX_CUTS];
    int cuts;
};

// The rectangle [x0, x1) x [y0, y1) of the corner block k of a fitted shape.
struct cBlock
{
    i64 x0, x1, y0, y1;
};

cBlock blockOf(const cGeom& g, int k)
{
    cBlock b;
    switch (k)
    {
    case 0: b.x0 = g.l; b.x1 = g.l + g.rx[0]; b.y0 = g.t; b.y1 = g.t + g.ry[0]; break;
    case 1: b.x0 = g.r - g.rx[1]; b.x1 = g.r; b.y0 = g.t; b.y1 = g.t + g.ry[1]; break;
    case 2: b.x0 = g.r - g.rx[2]; b.x1 = g.r; b.y0 = g.b - g.ry[2]; b.y1 = g.b; break;
    default: b.x0 = g.l; b.x1 = g.l + g.rx[3]; b.y0 = g.b - g.ry[3]; b.y1 = g.b; break;
    }
    return b;
}

// Whether two corner blocks of a shape share a pixel. The blocks of the two corners of a side never
// do, but diagonal ones may, when their radii are longer than the box.
bool blocksOverlap(const cGeom& g)
{
    for (int k = 0; k < 4; k++)
        for (int j = k + 1; j < 4; j++)
        {
            if (g.rx[k] <= 0 || g.rx[j] <= 0)
                continue;
            const cBlock a = blockOf(g, k), b = blockOf(g, j);
            if (a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1)
                return true;
        }
    return false;
}

// The curves of a shape in row y. A row through a corner block is curved: its pixels differ from
// the row above and below. Where the blocks do not overlap, only the columns of the curve between
// the pixels wholly inside and wholly outside of it are ranges, as the curve is nearest there; the
// others are constant along the row. A tucked shape has its edge columns and its top and bottom
// rows, and its curves are all ranges.
void addCurves(const cGeom& g, bool tucked, i64 y, cRowCuts& c)
{
    if (g.empty || y < g.t || y >= g.b)
        return;
    const bool narrow = !tucked && !blocksOverlap(g);
    for (int k = 0; k < 4; k++)
    {
        if (g.rx[k] <= 0)
            continue;
        const cBlock bl = blockOf(g, k);
        if (y < bl.y0 || y >= bl.y1)
            continue;
        c.curved = true;
        if (!narrow)
        {
            c.addRange(bl.x0, bl.x1);
            continue;
        }
        // The pixels [u, u + 1) of the row with u + 1 <= nearEdge are outside, and those with u >= farEdge
        // are inside: u is the distance from the outer side, and v the distance of the row from the
        // top edge (or the bottom one).
        const bool top = (k == 0 || k == 1), left = (k == 0 || k == 3);
        const double a = (double)g.rx[k], b = (double)g.ry[k];
        const double v = top ? (double)(y - g.t) : (double)(g.b - 1 - y);
        const double nearEdge = curveAt(a, b, v + 1), farEdge = curveAt(a, b, v);
        const i64 u0 = (i64)rasterMax(0, rasterFloor(nearEdge) - 1);
        const i64 u1 = (i64)rasterMin(a, rasterFloor(farEdge) + 2);
        if (u1 <= u0)
            continue;
        if (left)
            c.addRange(g.l + u0, g.l + u1);
        else
            c.addRange(g.r - u1, g.r - u0);
    }
    if (tucked)
    {
        c.addRange(g.l, g.l + 1);
        c.addRange(g.r - 1, g.r);
        if (y == g.t || y == g.b - 1)
            c.all = true;
    }
}

// What is drawn: the outer shape, and an inner shape (a hole, or the inside of a border), and the
// colours, premultiplied. With 'sides' each side has its own colour, and 'width' is the width of
// each side of a border (0 when the inner shape reaches the outer edge, or beyond it).
struct cPaint
{
    cPaint() : hasInner(false), sides(false), uniform(false)
    {
        for (int k = 0; k < 4; k++)
            premult[k] = 0, width[k] = 0;
    }
    cShape outer;
    cShape inner;
    bool hasInner;
    bool sides;
    bool uniform;        // All four sides have the same positive width.
    uint32 premult[4];   // top, right, bottom, left
    i64 width[4];
};

// The sides which are nearest to the point (px, py), a bit each. Side k is nearest when its distance
// from its outer edge, over its width, is no more than that of any side of width above 0; the
// comparison is by multiplication, so that the joints are straight lines.
uint32 nearestSides(const cPaint& p, i64 px, i64 py)
{
    const cGeom& o = p.outer.g;
    const u64 d[4] = {nonNegative(py - o.t), nonNegative(o.r - px), nonNegative(o.b - py),
                      nonNegative(px - o.l)};
    uint32 mask = 0;
    for (int k = 0; k < 4; k++)
    {
        if (p.width[k] == 0)
            continue;
        bool nearest = true;
        for (int j = 0; j < 4 && nearest; j++)
            if (p.width[j] != 0 && d[k] * (u64)p.width[j] > d[j] * (u64)p.width[k])
                nearest = false;
        if (nearest)
            mask |= 1u << k;
    }
    return mask;
}

// Each of the 8 by 8 samples has twelve votes so it can split them evenly
// between any number of equally near sides without favouring the first.
uint32 sampledSides(const cPaint& p, i64 x, i64 y)
{
    const uint32 votes = 12, total = 64 * votes;
    const cGeom& o = p.outer.g;
    double left[8], right[8], top[8], bottom[8];
    for (int i = 0; i < 8; i++)
    {
        const double px = (double)x + (i + 0.5) / 8, py = (double)y + (i + 0.5) / 8;
        left[i] = rasterMax(0, px - o.l);
        right[i] = rasterMax(0, o.r - px);
        top[i] = rasterMax(0, py - o.t);
        bottom[i] = rasterMax(0, o.b - py);
    }
    const double w[4] = {(double)p.width[0], (double)p.width[1], (double)p.width[2],
                         (double)p.width[3]};
    uint32 count[4] = {0, 0, 0, 0};
    for (int j = 0; j < 8; j++)
        for (int i = 0; i < 8; i++)
        {
            const double d[4] = {top[j], right[i], bottom[j], left[i]};
            int nearest[4], n = 0;
            for (int k = 0; k < 4; k++)
            {
                if (w[k] == 0)
                    continue;
                if (n != 0)
                {
                    const int best = nearest[0];
                    if (d[k] * w[best] > d[best] * w[k])
                        continue;
                    if (d[k] * w[best] < d[best] * w[k])
                        n = 0;
                }
                nearest[n++] = k;
            }
            for (int k = 0; k < n; k++)
                count[nearest[k]] += votes / n;
        }
    uint32 colour = 0;
    for (int shift = 0; shift < 32; shift += 8)
    {
        uint32 sum = 0;
        for (int k = 0; k < 4; k++)
            sum += count[k] * ((p.premult[k] >> shift) & 255);
        colour |= ((sum + total / 2) / total) << shift;
    }
    return colour;
}

// The colour of a pixel: the side which is nearest to all of its four corners, as the nearest sides
// of a pixel form convex regions; otherwise the sampled mix.
uint32 sideColour(const cPaint& p, i64 x, i64 y)
{
    if (p.uniform)
    {
        // Equal widths put the diagonal through pixel corners. Only ties at
        // the centre split a pixel, including the middle of an odd-sized box.
        const cGeom& o = p.outer.g;
        const i64 top = y - o.t, right = o.r - 1 - x, bottom = o.b - 1 - y, left = x - o.l;
        const i64 across = t_min(left, right), down = t_min(top, bottom);
        if (across < down && left != right)
            return p.premult[left < right ? 3 : 1];
        if (down < across && top != bottom)
            return p.premult[top < bottom ? 0 : 2];
        return sampledSides(p, x, y);
    }
    const uint32 common = nearestSides(p, x, y) & nearestSides(p, x + 1, y) &
                          nearestSides(p, x, y + 1) & nearestSides(p, x + 1, y + 1);
    for (int k = 0; k < 4; k++)
        if (common & (1u << k))
            return p.premult[k];
    return sampledSides(p, x, y);
}

// The joints of a border in row y. Two sides of width above 0 meet along the line where their
// distances over their widths are equal: a joint of the border runs from the outer corner to the
// inner one. Its columns in the row are varying; a horizontal joint makes the whole row varying.
void addJoints(const cPaint& p, i64 y, cRowCuts& c)
{
    if (p.uniform)
    {
        const cGeom& o = p.outer.g;
        const i64 d = t_min(y - o.t, o.b - 1 - y);
        const i64 mid = o.l + (o.r - o.l) / 2;
        if (d < (o.r - o.l) / 2)
        {
            c.addRange(o.l + d, o.l + d + 1);
            c.addRange(o.r - d - 1, o.r - d);
        }
        else
            c.addRange(mid, mid + 1);
        return;
    }
    // The distance of side k from its outer edge is alpha * x + beta * y + gamma.
    const i64 alpha[4] = {0, -1, 0, 1}, beta[4] = {1, 0, -1, 0};
    const cGeom& o = p.outer.g;
    const double gamma[4] = {-(double)o.t, (double)o.r, (double)o.b, -(double)o.l};
    for (int k = 0; k < 4; k++)
        for (int j = k + 1; j < 4; j++)
        {
            if (p.width[k] == 0 || p.width[j] == 0)
                continue;
            // The equal distances: a * x + bb * y + cc = 0, exact in int64 but for cc.
            const i64 a = alpha[k] * p.width[j] - alpha[j] * p.width[k];
            const i64 bb = beta[k] * p.width[j] - beta[j] * p.width[k];
            const double cc = gamma[k] * (double)p.width[j] - gamma[j] * (double)p.width[k];
            if (a != 0)
            {
                const double x0 = -((double)bb * (double)y + cc) / (double)a;
                const double x1 = -((double)bb * (double)(y + 1) + cc) / (double)a;
                const double lo = rasterMin(x0, x1), hi = rasterMax(x0, x1);
                c.addRange(toI64(lo) - 2, toI64(hi) + 3);
            }
            else if (bb != 0)
            {
                const double ys = -cc / (double)bb;
                if (ys > (double)y - 2 && ys < (double)y + 3)
                    c.all = true;
            }
        }
}

// The cuts of row y: every column where the drawing of the row may change, clipped to the visible
// columns and sorted, so that each span between two cuts is either wholly varying or constant.
void rowCuts(const cPaint& p, const cRasterRect& vis, i64 y, cRowCuts& c)
{
    addCurves(p.outer.g, p.outer.tucked, y, c);
    if (p.hasInner)
        addCurves(p.inner.g, p.inner.tucked, y, c);
    if (p.sides)
        addJoints(p, y, c);
    c.addCut(p.outer.g.l);
    c.addCut(p.outer.g.r);
    if (p.hasInner)
    {
        c.addCut(p.inner.g.l);
        c.addCut(p.inner.g.r);
    }
    for (int i = 0; i < c.ranges; i++)
    {
        c.addCut(c.rangeFrom[i]);
        c.addCut(c.rangeTo[i]);
    }
    c.addCut(vis.left);
    c.addCut(vis.right);
    for (int i = 0; i < c.cuts; i++)
        c.cut[i] = clampTo(c.cut[i], vis.left, vis.right);
    for (int i = 1; i < c.cuts; i++)
        for (int j = i; j > 0 && c.cut[j - 1] > c.cut[j]; j--)
        {
            const i64 tmp = c.cut[j - 1];
            c.cut[j - 1] = c.cut[j];
            c.cut[j] = tmp;
        }
    int n = 0;
    for (int i = 0; i < c.cuts; i++)
        if (n == 0 || c.cut[n - 1] != c.cut[i])
            c.cut[n++] = c.cut[i];
    c.cuts = n;
}

// The colour (premultiplied) and the coverage, 0..255, of the pixel (x, y) of the drawing. A pixel
// of a constant span of the row ('constant') is wholly in or out of the curves, where it is not
// tucked, and wholeCover() says which.
void pixelAt(const cPaint& p, i64 x, i64 y, bool constant, uint32& colour, uint32& cov)
{
    const bool whole = constant && !p.outer.tucked;
    double c = whole ? wholeCover(p.outer.g, x, y) : coverOf(p.outer, x, y);
    if (c > 0 && p.hasInner)
        c -= whole ? wholeCover(p.inner.g, x, y) : coverOf(p.inner, x, y);
    if (!(c > 0))
    {
        colour = 0;
        cov = 0;
        return;
    }
    c = (c > 1) ? 1 : c;
    cov = (uint32)(c * 255 + 0.5);
    colour = p.sides ? sideColour(p, x, y) : p.premult[0];
}

// The visible part of a destination: its pixels, within the bounds of its clip list.
cRasterRect visibleOf(const cRasterCompImage& dst)
{
    cRasterRect visible(0, 0, toInt32(dst.getWidth()), toInt32(dst.getHeight()));
    if (dst.hasClip())
    {
        cRasterRect bounds;
        const cArray<cRasterRect>& clip = dst.getClip();
        for (uint32 i = 0; i < clip.getSize(); i++)
            bounds.unite(clip[i]);
        visible.intersect(bounds);
    }
    return visible;
}

// Premultiplies a colour and scales it by a coverage 0..255, rounded half up.
uint32 premultiplied(uint32 argb, uint32 cov)
{
    const uint32 a = argb >> 24, r = (argb >> 16) & 255, g = (argb >> 8) & 255, b = argb & 255;
    const uint32 pa = (a * cov + 127) / 255;
    const uint32 pr = (r * a * cov + 32512) / 65025;
    const uint32 pg = (g * a * cov + 32512) / 65025;
    const uint32 pb = (b * a * cov + 32512) / 65025;
    return (pa << 24) | (pr << 16) | (pg << 8) | pb;
}

// Composites the rows of a drawing as runs. Pixels which are wholly covered and have one colour are
// one call of the compositor; the partly covered pixels of a row are one call with a mask, for each
// row of the band.
class cRowPainter
{
public:
    cRowPainter(cRasterCompImage& dst)
        : m_dst(dst), m_y(0), m_height(0), m_run(false), m_part(false), m_runStart(0),
          m_runEnd(0), m_runColour(0), m_partStart(0), m_count(0)
    {
    }

    void start(i64 y, i64 height)
    {
        m_y = y;
        m_height = height;
    }

    // The pixels [x0, x1) of one colour and coverage, in order along the row.
    void span(i64 x0, i64 x1, uint32 colour, uint32 cov)
    {
        // A curve usually contributes one or two pixels. Use the same combiner without
        // building a source, a mask and a clip list for each of these short runs.
        if (m_height == 1 && x1 - x0 <= 8 && !m_dst.hasClip() &&
            m_dst.getFormat() == RASTER_COMP_A8R8G8B8 && m_dst.getBits())
        {
            if (!cov || !colour)
                return;
            uint8* pixel = m_dst.getBits() + m_y * m_dst.getStride() + 4 * x0;
            for (i64 x = x0; x < x1; ++x, pixel += 4)
            {
                const uint32 under = pixel[0] | ((uint32)pixel[1] << 8) | ((uint32)pixel[2] << 16) |
                                     ((uint32)pixel[3] << 24);
                const uint32 result = rasterCompositePixel(RASTER_PICT_OVER, colour, cov != 255,
                                                            cov << 24, false, under);
                for (int i = 0; i < 4; ++i)
                    pixel[i] = (uint8)(result >> (8 * i));
            }
            return;
        }
        if (cov == 255)
        {
            flushPart();
            if (m_run && colour == m_runColour && m_runEnd == x0)
                m_runEnd = x1;
            else
            {
                flushRun();
                m_run = true;
                m_runStart = x0;
                m_runEnd = x1;
                m_runColour = colour;
            }
        }
        else if (cov == 0)
        {
            flushRun();
            flushPart();
        }
        else
            for (i64 x = x0; x < x1; x++)
                partial(x, colour, cov);
    }

    void finish()
    {
        flushRun();
        flushPart();
    }

private:
    void partial(i64 x, uint32 colour, uint32 cov)
    {
        flushRun();
        if (m_part && m_partStart + (i64)m_count != x)
            flushPart();
        if (!m_part)
        {
            m_part = true;
            m_partStart = x;
            m_count = 0;
        }
        if (m_count == m_colours.getSize())
        {
            const uint32 size = m_count * 2 + 64;
            m_colours.changeSize(size);
            m_covers.changeSize(size);
        }
        m_colours[m_count] = colour;
        m_covers[m_count] = (uint8)cov;
        m_count++;
    }

    void flushRun()
    {
        if (!m_run)
            return;
        m_run = false;
        if (m_runColour == 0 || m_height <= 0)
            return;   // a transparent colour adds nothing
        cRasterCompImage src = cRasterCompImage::makeSolid(m_runColour);
        rasterComposite(RASTER_PICT_OVER, src, 0, 0, NULL, 0, 0, m_dst, (int32)m_runStart,
                        (int32)m_y, (uint32)(m_runEnd - m_runStart), (uint32)m_height);
    }

    void flushPart()
    {
        if (!m_part)
            return;
        m_part = false;
        cRasterCompImage src = cRasterCompImage::makeImage((uint8*)m_colours.getBuffer(), m_count,
                                                           1, (int32)(m_count * 4),
                                                           RASTER_COMP_A8R8G8B8);
        cRasterCompImage mask = cRasterCompImage::makeImage(m_covers.getBuffer(), m_count, 1,
                                                            (int32)m_count, RASTER_COMP_A8);
        for (i64 y = m_y; y < m_y + m_height; y++)
            rasterComposite(RASTER_PICT_OVER, src, 0, 0, &mask, 0, 0, m_dst, (int32)m_partStart,
                            (int32)y, m_count, 1);
    }

    cRasterCompImage& m_dst;
    i64 m_y, m_height;
    bool m_run, m_part;
    i64 m_runStart, m_runEnd;
    uint32 m_runColour;
    i64 m_partStart;
    uint32 m_count;
    cArray<uint32> m_colours;
    cArray<uint8> m_covers;
};

// Draws the pixels of row y, 'height' rows of which have the same drawing.
void paintRow(cRowPainter& out, const cPaint& p, const cRasterRect& vis, i64 y, i64 height)
{
    cRowCuts c;
    rowCuts(p, vis, y, c);
    out.start(y, height);
    for (int i = 0; i + 1 < c.cuts; i++)
    {
        const i64 x0 = c.cut[i], x1 = c.cut[i + 1];
        uint32 colour = 0, cov = 0;
        if (c.varies(x0))
            for (i64 x = x0; x < x1; x++)
            {
                pixelAt(p, x, y, false, colour, cov);
                out.span(x, x + 1, colour, cov);
            }
        else
        {
            pixelAt(p, x0, y, true, colour, cov);
            out.span(x0, x1, colour, cov);
        }
    }
    out.finish();
}

// Whether row y has curves, whose pixels differ from one row to the next.
bool curvedRow(const cPaint& p, i64 y)
{
    cRowCuts c;
    addCurves(p.outer.g, p.outer.tucked, y, c);
    if (p.hasInner)
        addCurves(p.inner.g, false, y, c);
    return c.all || c.curved;
}

// Draws the drawing over the visible part of the destination. The rows are bands which share one
// pattern, so that a straight band is one row of calls; the rows of the curves are drawn one by one.
void drawRing(cRasterCompImage& dst, const cPaint& p)
{
    const cRasterRect vis = visibleOf(dst);
    if (vis.isEmpty())
        return;
    // The rows where the pattern changes: the ends of the shapes, of their corner blocks and of a
    // tucked edge.
    i64 ys[24];
    int n = 0;
    const cGeom* shapes[2] = {&p.outer.g, &p.inner.g};
    const int count = p.hasInner ? 2 : 1;
    ys[n++] = vis.top;
    ys[n++] = vis.bottom;
    for (int s = 0; s < count; s++)
    {
        const cGeom& g = *shapes[s];
        ys[n++] = g.t;
        ys[n++] = g.b;
        ys[n++] = g.t + g.ry[0];
        ys[n++] = g.t + g.ry[1];
        ys[n++] = g.b - g.ry[2];
        ys[n++] = g.b - g.ry[3];
    }
    if (p.outer.tucked)
    {
        ys[n++] = p.outer.g.t + 1;
        ys[n++] = p.outer.g.b - 1;
    }
    for (int i = 0; i < n; i++)
        ys[i] = clampTo(ys[i], vis.top, vis.bottom);
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && ys[j - 1] > ys[j]; j--)
        {
            const i64 tmp = ys[j - 1];
            ys[j - 1] = ys[j];
            ys[j] = tmp;
        }
    cRowPainter out(dst);
    for (int i = 0; i + 1 < n; i++)
    {
        const i64 y0 = ys[i], y1 = ys[i + 1];
        if (y1 <= y0)
            continue;
        // Between the straight edges of the hole only the left and right sides show.
        const bool fixedSides = p.uniform && !p.inner.g.empty && y0 >= p.inner.g.t && y1 <= p.inner.g.b;
        if ((p.sides && !fixedSides) || curvedRow(p, y0))
            for (i64 y = y0; y < y1; y++)
                paintRow(out, p, vis, y, 1);
        else
            paintRow(out, p, vis, y0, y1 - y0);
    }
}

// The length of the closed outline of a fitted shape: the straight sides, and a quarter ellipse per
// corner, with Ramanujan's formula for the whole ellipse.
double perimeter(const cGeom& g)
{
    const double w = (double)(g.r - g.l), h = (double)(g.b - g.t);
    double length = 2 * w + 2 * h;
    for (int i = 0; i < 4; i++)
    {
        length -= (double)(g.rx[i] + g.ry[i]);
        const double a = (double)g.rx[i], b = (double)g.ry[i];
        if (a > 0 && b > 0)
            length += (3 * (a + b) - rasterSqrt((3 * a + b) * (a + 3 * b))) * RASTER_PI / 4;
    }
    return length;
}

} // namespace

cRasterRoundRect::cRasterRoundRect() : left(0), top(0), right(0), bottom(0)
{
    for (int i = 0; i < 4; i++)
        rx[i] = ry[i] = 0;
}

bool cRasterRoundRect::isRounded() const
{
    for (int i = 0; i < 4; i++)
        if (rx[i] > 0 && ry[i] > 0)
            return true;
    return false;
}

cRasterRoundRect cRasterRoundRect::fitted() const
{
    cGeom g = toGeom(*this);
    fitGeom(g);
    cRasterRoundRect result = *this;
    for (int i = 0; i < 4; i++)
    {
        result.rx[i] = toInt32(g.rx[i]);
        result.ry[i] = toInt32(g.ry[i]);
    }
    return result;
}

cRasterRoundRect cRasterRoundRect::grown(int32 by) const
{
    cRasterRoundRect result = *this;
    result.left = toInt32((i64)left - by);
    result.top = toInt32((i64)top - by);
    result.right = toInt32((i64)right + by);
    result.bottom = toInt32((i64)bottom + by);
    for (int i = 0; i < 4; i++)
    {
        result.rx[i] = (rx[i] > 0 && (i64)rx[i] + by > 0) ? toInt32((i64)rx[i] + by) : 0;
        result.ry[i] = (ry[i] > 0 && (i64)ry[i] + by > 0) ? toInt32((i64)ry[i] + by) : 0;
    }
    return result;
}

cRasterRoundRect cRasterRoundRect::within(int32 above, int32 toRight, int32 below,
                                          int32 toLeft) const
{
    cRasterRoundRect result = *this;
    i64 l = (i64)left + toLeft, t = (i64)top + above;
    i64 r = (i64)right - toRight, b = (i64)bottom - below;
    if (r < l) r = l;
    if (b < t) b = t;
    result.left = toInt32(l);
    result.top = toInt32(t);
    result.right = toInt32(r);
    result.bottom = toInt32(b);
    const i64 across[4] = {toLeft, toRight, toRight, toLeft};
    const i64 down[4] = {above, above, below, below};
    for (int i = 0; i < 4; i++)
    {
        result.rx[i] = (rx[i] > across[i]) ? toInt32((i64)rx[i] - across[i]) : 0;
        result.ry[i] = (ry[i] > down[i]) ? toInt32((i64)ry[i] - down[i]) : 0;
    }
    return result;
}

int32 cRasterRoundRect::indent(int32 rx, int32 ry, int32 row)
{
    if (row >= ry || rx <= 0 || ry <= 0)
        return 0;
    // The half pixels across the ellipse at the row's middle, as in doubled units of a pixel.
    const double a = 2.0 * rx, b = 2.0 * ry, dy = b - 2.0 * row - 1;
    double s = 0;
    if (dy < b && dy > -b)
        s = rasterSqrt(b * b - dy * dy) / b;
    double low = rasterFloor(a * s);
    if (low < 0) low = 0;
    if (low > a) low = a;
    return (int32)(((i64)a - (i64)low) / 2);
}

void cRasterRoundRect::span(int32 row, int32& from, int32& to) const
{
    cGeom g = toGeom(*this);
    fitGeom(g);
    i64 lo = g.l, hi = g.r;
    if (!g.empty)
    {
        const i64 down = (i64)row - g.t, up = g.b - 1 - row;
        if (down < g.ry[0]) lo = g.l + indent((int32)g.rx[0], (int32)g.ry[0], (int32)down);
        else if (up < g.ry[3]) lo = g.l + indent((int32)g.rx[3], (int32)g.ry[3], (int32)up);
        if (down < g.ry[1]) hi = g.r - indent((int32)g.rx[1], (int32)g.ry[1], (int32)down);
        else if (up < g.ry[2]) hi = g.r - indent((int32)g.rx[2], (int32)g.ry[2], (int32)up);
    }
    from = toInt32(lo);
    to = toInt32(hi);
}

void cRasterRoundRect::appendTo(cRasterPath& path, double moved) const
{
    const double x = left + moved, y = top + moved;
    const double w = (double)right - left - 2 * moved, h = (double)bottom - top - 2 * moved;
    if (!(w > 0 && h > 0))
        return;
    double radii[8];
    for (int i = 0; i < 4; i++)
    {
        radii[2 * i] = rasterMax(0, rx[i] - moved);
        radii[2 * i + 1] = rasterMax(0, ry[i] - moved);
    }
    path.roundRect(cRasterMatrix(), x, y, w, h, radii);
}

void cRasterRoundRect::fill(cRasterCompImage& dst, const cRasterRoundRect& shape,
                            const cRasterRoundRect* hole, uint32 argb, bool tucked)
{
    if ((argb >> 24) == 0)
        return;
    cPaint p;
    p.outer = makeShape(shape, tucked);
    if (p.outer.g.empty)
        return;
    if (hole)
    {
        p.inner = makeShape(*hole, false);
        p.hasInner = !p.inner.g.empty;
    }
    for (int k = 0; k < 4; k++)
        p.premult[k] = premultiplied(argb, 255);
    drawRing(dst, p);
}

void cRasterRoundRect::fillBorder(cRasterCompImage& dst, const cRasterRoundRect& outer,
                                  const cRasterRoundRect& inner, const uint32 argb[4])
{
    if (((argb[0] | argb[1] | argb[2] | argb[3]) >> 24) == 0)
        return;
    if (argb[0] == argb[1] && argb[1] == argb[2] && argb[2] == argb[3])
    {
        fill(dst, outer, &inner, argb[0]);
        return;
    }
    cPaint p;
    p.outer = makeShape(outer, false);
    if (p.outer.g.empty)
        return;
    p.inner = makeShape(inner, false);
    p.hasInner = true;
    p.sides = true;
    const cGeom &o = p.outer.g, &in = p.inner.g;
    p.width[0] = nonNegative(in.t - o.t);
    p.width[1] = nonNegative(o.r - in.r);
    p.width[2] = nonNegative(o.b - in.b);
    p.width[3] = nonNegative(in.l - o.l);
    p.uniform = p.width[0] > 0 && p.width[0] == p.width[1] && p.width[1] == p.width[2] &&
                p.width[2] == p.width[3];
    for (int k = 0; k < 4; k++)
        p.premult[k] = premultiplied(argb[k], 255);
    drawRing(dst, p);
}

void cRasterRoundRect::strokeDashed(cRasterCompImage& dst, const cRasterRoundRect& middle,
                                    int32 width, bool dotted, uint32 argb)
{
    cGeom g = toGeom(middle);
    fitGeom(g);
    if (g.empty || width <= 0 || (argb >> 24) == 0)
        return;
    const double w = width;
    // The pattern of the line, as an HTML canvas has it: dots, or dashes and gaps in units of the width.
    double dash = 0, gap = 2 * w;
    if (!dotted)
    {
        dash = ((width >= 3) ? 2 : 3) * w;
        gap = ((width >= 3) ? 1 : 2) * w;
    }
    // The pattern is scaled a little, so that a whole number of repetitions fits the closed line.
    const double period = dash + gap;
    const double length = perimeter(g);
    const double reps = rasterMax(1, rasterFloor(length / period + 0.5));
    const double scale = length / (reps * period);
    cRasterRoundRect curve = middle;
    for (int i = 0; i < 4; i++)
    {
        curve.rx[i] = toInt32(g.rx[i]);
        curve.ry[i] = toInt32(g.ry[i]);
    }
    cRasterPath path;
    curve.appendTo(path);
    cRasterStroke stroke;
    stroke.width = w;
    stroke.cap = dotted ? RASTER_CAP_ROUND : RASTER_CAP_BUTT;
    stroke.dash.changeSize(2);
    stroke.dash[0] = dash * scale;
    stroke.dash[1] = gap * scale;
    cRasterPath outline;
    stroke.outline(path, cRasterMatrix(), outline);

    // The polygon is clipped to the columns of the line, so that its coverage is the same as in the
    // whole picture, unless those are wider than 8192 columns: then to the visible ones.
    const cRasterRect visible = visibleOf(dst);
    const double half = w / 2 + 2;
    cRasterRect area(toInt32(toI64((double)g.l - half)), toInt32(toI64((double)g.t - half)),
                     toInt32(toI64((double)g.r + half)), toInt32(toI64((double)g.b + half)));
    if ((i64)area.right - area.left > 8192)
        area.intersect(visible);
    cRasterRect rows = area;
    rows.intersect(visible);
    if (rows.isEmpty())
        return;
    const i64 bandRows = 32;
    cArray<uint8> bits;
    bits.changeSize((uint)area.width() * (uint)bandRows);
    cRasterPolygonCoverage poly;
    const cRasterCompImage solid = cRasterCompImage::makeSolid(premultiplied(argb, 255));
    for (i64 y0 = rows.top; y0 < rows.bottom; y0 += bandRows)
    {
        const i64 y1 = (rows.bottom < y0 + bandRows) ? rows.bottom : y0 + bandRows;
        const cRasterRect band(area.left, (int32)y0, area.right, (int32)y1);
        poly.reset(band);
        outline.addTo(poly);
        poly.close();
        cRasterCompImage mask = cRasterCompImage::makeImage(bits.getBuffer(), band.width(),
                                                            band.height(), (int32)band.width(),
                                                            RASTER_COMP_A8);
        poly.render(RASTER_WINDING, mask, band.left, band.top);
        cRasterRect cols = band;
        cols.intersect(visible);
        if (!cols.isEmpty())
            rasterComposite(RASTER_PICT_OVER, solid, 0, 0, &mask, cols.left - band.left, 0, dst,
                            cols.left, cols.top, cols.width(), cols.height());
    }
}
