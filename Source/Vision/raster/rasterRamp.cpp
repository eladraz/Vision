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
 * rasterRamp.cpp
 *
 * Gradients of many colours (see rasterRamp.h). The place of a pixel is the same number in
 * both builds: only the colour of a place may be read from the table of the fast build, and
 * only where the table cell is smooth (see smoothCell()). A pixel's colour depends on the ramp
 * and the pixel alone, so a page drawn in pieces is the page drawn whole.
 *
 * The conic direction: rasterAtan2(dx, up), with dx to the right and up upwards, is the angle
 * from the top, clockwise on screen, in radians from -pi to pi. The turns are that times
 * 180 / pi, less the start, divided by 360, and minus their whole part.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterRamp.h"
#include "Vision/raster/internal/rasterMath.h"
#include "Vision/raster/internal/rasterGradient.h"
#include "Vision/raster/internal/rasterFastMath.h"

namespace {

// A NaN, for a place where there is no colour.
double quietNaN()
{
    volatile double zero = 0;
    return zero / zero;
}

// A channel value from 0 to 255, rounded half up.
uint32 roundUnit(double v)
{
    return (v <= 0) ? 0 : (v >= 255) ? 255 : (uint32)(v + 0.5);
}

// The premultiplied colour of an entry, as reals in 0..255: blue, green, red, then alpha.
void premulReal(uint32 argb, double* out)
{
    const double alpha = (double)(argb >> 24);
    for (uint32 s = 0; s < 3; ++s)
        out[s] = (double)((argb >> (8 * s)) & 255) * alpha / 255;
    out[3] = alpha;
}

// A premultiplied pixel from its reals, each channel rounded once.
uint32 fromReal(const double* v)
{
    uint32 result = roundUnit(v[3]) << 24;
    for (uint32 s = 0; s < 3; ++s)
        result |= roundUnit(v[s]) << (8 * s);
    return result;
}

// A straight colour from the premultiplied reals: the colour is divided by the alpha.
uint32 straightReal(const double* v)
{
    const uint32 alpha = roundUnit(v[3]);
    if (!alpha)
        return 0;
    uint32 result = alpha << 24;
    for (uint32 s = 0; s < 3; ++s)
        result |= roundUnit(v[s] * 255 / v[3]) << (8 * s);
    return result;
}

// The index of the last entry at or before 'at' (0 when there is none). The hint, or the
// entry after it, is tried first: a row moves its place slowly, so that is the usual answer.
uint32 findEntry(const cRasterRampEntry* e, uint32 n, double at, uint32 hint)
{
    if (hint < n && e[hint].at <= at && (hint + 1 >= n || e[hint + 1].at > at))
        return hint;
    if (hint + 1 < n && e[hint + 1].at <= at && (hint + 2 >= n || e[hint + 2].at > at))
        return hint + 1;
    uint32 low = 0, high = n - 1;
    while (low < high)
    {
        const uint32 middle = (low + high + 1) / 2;
        if (e[middle].at <= at)
            low = middle;
        else
            high = middle - 1;
    }
    return low;
}

// The premultiplied reals between entries a and b at 'at', in the segment of the two.
void mixReal(const cRasterRampEntry& a, const cRasterRampEntry& b, double at, double* out)
{
    const double span = b.at - a.at;
    const double u = (span > 0) ? (at - a.at) / span : 0;
    double pa[4], pb[4];
    premulReal(a.argb, pa);
    premulReal(b.argb, pb);
    for (uint32 s = 0; s < 4; ++s)
        out[s] = pa[s] + (pb[s] - pa[s]) * u;
}

#if VISION_FAST_MATH
// The premultiplied colour at 'at', rounded once. n is at least 1 and at is not NaN.
uint32 premulAt(const cRasterRampEntry* e, uint32 n, double at, uint32& hint)
{
    if (!n)
        return 0;
    const uint32 low = findEntry(e, n, at, hint);
    hint = low;
    double v[4];
    if (low + 1 < n && at > e[low].at)
        mixReal(e[low], e[low + 1], at, v);
    else
        premulReal(e[low].argb, v);
    return fromReal(v);
}

#endif

// The straight colour at 'at', as color() gives it.
uint32 colourAt(const cRasterRampEntry* e, uint32 n, double at, uint32& hint)
{
    if (!n)
        return 0;
    const uint32 low = findEntry(e, n, at, hint);
    hint = low;
    if (low + 1 < n && at > e[low].at)
    {
        double v[4];
        mixReal(e[low], e[low + 1], at, v);
        return straightReal(v);
    }
    return e[low].argb;
}

// The number of pixels whose places are computed together, and the noinline mark of the slow path.
const uint32 RAMP_PIECE = 256;
#if defined(__GNUC__) || defined(__clang__)
#define RAMP_NOINLINE __attribute__((noinline))
#else
#define RAMP_NOINLINE
#endif

// Clamps a place to 0..1. A comparison selects the end, so NaN stays NaN.
inline double clampPlace(double v)
{
    return (v < 0) ? 0 : (v > 1) ? 1 : v;
}

// The square root of rasterSqrt(): the processor's, for v > 0 (0 for v <= 0, NaN stays NaN).
inline double rootOf(double v)
{
#if defined(__GNUC__) || defined(__clang__)
    return (v <= 0) ? 0 : __builtin_sqrt(v);
#else
    return rasterSqrt(v);
#endif
}

// The expressions of the places. place() and the rows of rampRow() both use them, so that
// a pixel has the same place from either.
inline double linearAt(double gx, double x, double dx, double rowTerm, double square)
{
    return ((gx - x) * dx + rowTerm) / square;
}

inline double radialDy(double gy, double y, double ry)
{
    const double dy = (gy - y) / ry;
    return dy * dy;
}

inline double radialSum(double gx, double x, double rx, double dySquare)
{
    const double dx = (gx - x) / rx;
    return dx * dx + dySquare;
}

// The place of a point of gradient space, before it is clamped to 0..1. NaN where the
// geometry has no place (the gradient is not defined there).
double placeExact(const cRasterRamp& r, double gx, double gy)
{
    switch (r.kind)
    {
    case RASTER_RAMP_LINEAR:
    {
        const double dx = r.x1 - r.x, dy = r.y1 - r.y, square = dx * dx + dy * dy;
        // A gradient of no length has the last colour everywhere.
        if (square == 0)
            return 1;
        return linearAt(gx, r.x, dx, (gy - r.y) * dy, square);
    }
    case RASTER_RAMP_RADIAL:
        return rootOf(radialSum(gx, r.x, r.rx, radialDy(gy, r.y, r.ry)));
    case RASTER_RAMP_CIRCLES:
    {
        // The circle at t has its centre at c0 + t (c1 - c0) and radius r0 + t (r1 - r0). A
        // point lies on it where |p - c(t)|^2 = r(t)^2, a quadratic in t. The canvas takes the
        // largest root whose radius is not negative, and otherwise none.
        const double ex = gx - r.x, ey = gy - r.y;
        const double dx = r.x1 - r.x, dy = r.y1 - r.y, dr = r.r1 - r.r0;
        const double a = dx * dx + dy * dy - dr * dr;
        const double b = -2 * (ex * dx + ey * dy + r.r0 * dr);
        const double c = ex * ex + ey * ey - r.r0 * r.r0;
        double t1, t2;
        // Subtracting fractional centres can leave a residual for tangent circles.
        // Treat it as linear, or a spurious, very distant root wins over the real one.
        const double tolerance = 1e-12;
        if (rasterAbs(a) <= tolerance * (dx * dx + dy * dy + dr * dr))
        {
            if (rasterAbs(b) <= 2 * tolerance * (rasterAbs(ex * dx) + rasterAbs(ey * dy) +
                                                  rasterAbs(r.r0 * dr)))
                return quietNaN();
            t1 = t2 = -c / b;
        }
        else
        {
            const double disc = b * b - 4 * a * c;
            if (!(disc >= 0))
                return quietNaN();
            const double s = rasterSqrt(disc);
            // The root of the larger magnitude, then the other from the product of the roots.
            const double q = -0.5 * (b + ((b < 0) ? -s : s));
            if (q == 0)
                t1 = t2 = 0;
            else
            {
                t1 = q / a;
                t2 = c / q;
            }
            if (t1 < t2)
            {
                const double swap = t1;
                t1 = t2;
                t2 = swap;
            }
        }
        if (r.r0 + t1 * dr >= 0)
            return t1;
        if (r.r0 + t2 * dr >= 0)
            return t2;
        return quietNaN();
    }
    default:
    {
        // Conic.
        const double turns = (rasterAtan2(gx - r.x, r.y - gy) * 180 / RASTER_PI - r.from) / 360;
        return turns - rasterFloor(turns);
    }
    }
}

// The straight-segment state of the last colour found: the premultiplied ends and their
// difference, so that a run of pixels in one segment computes them once.
struct cSegment
{
    bool valid, mixes;
    uint32 low;
    double at, span;
    double pa[4], pd[4];
};

// The premultiplied colour at 'at' (not NaN), rounded once, with the segment kept in s.
uint32 segmentPremul(const cRasterRampEntry* e, uint32 n, double at, cSegment& s)
{
    if (!n)
        return 0;
    if (!s.valid || at < s.at || (s.low + 1 < n && at >= e[s.low + 1].at))
    {
        s.low = findEntry(e, n, at, s.low);
        s.valid = true;
        s.at = e[s.low].at;
        s.mixes = s.low + 1 < n;
        premulReal(e[s.low].argb, s.pa);
        if (s.mixes)
        {
            double pb[4];
            s.span = e[s.low + 1].at - s.at;
            premulReal(e[s.low + 1].argb, pb);
            for (uint32 k = 0; k < 4; ++k)
                s.pd[k] = pb[k] - s.pa[k];
        }
    }
    if (s.mixes && at > s.at)
    {
        const double u = (at - s.at) / s.span;
        double v[4];
        for (uint32 k = 0; k < 4; ++k)
            v[k] = s.pa[k] + s.pd[k] * u;
        return fromReal(v);
    }
    return fromReal(s.pa);
}


#if VISION_FAST_MATH

// The first entry whose place is at least 'v' (n when none), and the first above it.
uint32 firstAtLeast(const cRasterRampEntry* e, uint32 n, double v)
{
    uint32 low = 0, high = n;
    while (low < high)
    {
        const uint32 middle = (low + high) / 2;
        if (e[middle].at < v)
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

uint32 firstAbove(const cRasterRampEntry* e, uint32 n, double v)
{
    uint32 low = 0, high = n;
    while (low < high)
    {
        const uint32 middle = (low + high) / 2;
        if (e[middle].at <= v)
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

// The table of the fast build: the colours at the places k / RAMP_CELLS, k = 0..RAMP_CELLS.
const uint32 RAMP_CELLS = 2048;
const double RAMP_CELL = 1.0 / RAMP_CELLS;
// The states of a cell (m_known).
const uint8 CELL_UNKNOWN = 0;
const uint8 CELL_TABLE = 1;
const uint8 CELL_EXACT = 2;
// The largest error of the fast arc tangent in turns is RASTER_FAST_ATAN_MAX_ERROR_TURNS;
// this margin is about three times that.
const double RAMP_ATAN_MARGIN = 1e-8;

// Whether the cell k (its centre k / RAMP_CELLS) is one colour segment with no stop within half
// a cell of its centre, and its colours change by at most a level per cell: the largest
// premultiplied difference of a channel between the two stops is at most their distance in
// cells. Then the colour of a place in the cell differs from the centre's by at most half a
// level, and the table holds the colour to within RASTER_FAST_RAMP_MAX_LEVELS.
bool smoothCell(const cRasterRampEntry* e, uint32 n, uint32 k)
{
    const double centre = (double)k * RAMP_CELL, half = 0.5 * RAMP_CELL;
    const uint32 below = firstAtLeast(e, n, centre - half);
    const uint32 upto = firstAbove(e, n, centre + half);
    if (below != upto)
        return false;
    // Constant beyond the first stop and beyond the last.
    if (!below || upto == n)
        return true;
    double pa[4], pb[4];
    premulReal(e[below - 1].argb, pa);
    premulReal(e[upto].argb, pb);
    double largest = 0;
    for (uint32 s = 0; s < 4; ++s)
    {
        const double d = (pa[s] > pb[s]) ? pa[s] - pb[s] : pb[s] - pa[s];
        if (d > largest)
            largest = d;
    }
    return largest <= (e[upto].at - e[below - 1].at) * RAMP_CELLS;
}

// Fills the state of cell k the first time it is met.
uint8 cellState(const cRasterRampEntry* e, uint32 n, uint32 k, uint32* table, uint8* known)
{
    if (known[k] == CELL_UNKNOWN)
    {
        if (smoothCell(e, n, k))
        {
            uint32 hint = 0;
            table[k] = premulAt(e, n, (double)k * RAMP_CELL, hint);
            known[k] = CELL_TABLE;
        }
        else
            known[k] = CELL_EXACT;
    }
    return known[k];
}

// The cell of a place from 0 to 1.
uint32 cellOf(double t)
{
    return (uint32)(t * RAMP_CELLS + 0.5);
}

// The turns of the conic gradient of a point, by the fast arc tangent (see placeExact()).
double fastConicTurns(const cRasterRamp& r, double gx, double gy)
{
    const double turns = (rasterGradientAtan2Fast(gx - r.x, r.y - gy) * 180 / RASTER_PI - r.from) / 360;
    return turns - rasterFloor(turns);
}

#endif
// The colour of a pixel whose place t is known (0 to 1), from the table where it may be read.
#if VISION_FAST_MATH
// Not inlined into the loops: it runs once for each cell which is met for the first time,
// and for the cells which take the exact colour.
RAMP_NOINLINE uint32 slowColour(double t, const cRasterRampEntry* e, uint32 n, uint32* table,
                                uint8* known, cSegment& seg)
{
    const uint32 k = cellOf(t);
    if (cellState(e, n, k, table, known) == CELL_TABLE)
        return table[k];
    return segmentPremul(e, n, t, seg);
}
#endif

inline uint32 colourOf(double t, const cRasterRampEntry* e, uint32 n, uint32* table, uint8* known,
                       cSegment& seg)
{
#if VISION_FAST_MATH
    if (table)
    {
        const uint32 k = cellOf(t);
        if (known[k] == CELL_TABLE)
            return table[k];
        return slowColour(t, e, n, table, known, seg);
    }
#else
    (void)table;
    (void)known;
#endif
    return segmentPremul(e, n, t, seg);
}

// The places of m pixels from the centre (pcx + j, cy) of a row, clamped, for the kinds
// other than the conic one. The linear and radial places are computed in loops which the
// compiler can vectorise; the bits are those of placeExact().
void piecePlaces(const cRasterRamp& r, const cRasterMatrix* inverse, double pcx, double cy,
                 uint32 m, double* t)
{
    if (!inverse && r.kind == RASTER_RAMP_LINEAR)
    {
        const double dx = r.x1 - r.x, dy = r.y1 - r.y, square = dx * dx + dy * dy;
        if (square == 0)
        {
            for (uint32 j = 0; j < m; ++j)
                t[j] = 1;
            return;
        }
        const double rowTerm = (cy - r.y) * dy;
        for (uint32 j = 0; j < m; ++j)
            t[j] = clampPlace(linearAt(pcx + (double)j, r.x, dx, rowTerm, square));
        return;
    }
    if (!inverse && r.kind == RASTER_RAMP_RADIAL)
    {
        const double dySquare = radialDy(cy, r.y, r.ry);
        for (uint32 j = 0; j < m; ++j)
            t[j] = clampPlace(rootOf(radialSum(pcx + (double)j, r.x, r.rx, dySquare)));
        return;
    }
    for (uint32 j = 0; j < m; ++j)
    {
        const double x = pcx + (double)j;
        double gx = x, gy = cy;
        if (inverse)
            inverse->apply(x, cy, gx, gy);
        t[j] = clampPlace(placeExact(r, gx, gy));
    }
}

// The colours of the conic pixels of a piece: the fast angle decides the cell only where its
// error cannot carry the place into another cell or over the seam, and the cell is a table
// one. Otherwise the exact place decides.
void conicPiece(const cRasterRamp& r, const cRasterMatrix* inverse, double pcx, double cy,
                uint32 m, uint32* out, const cRasterRampEntry* e, uint32 n, uint32* table,
                uint8* known, cSegment& seg)
{
    for (uint32 j = 0; j < m; ++j)
    {
        const double x = pcx + (double)j;
        double gx = x, gy = cy;
        if (inverse)
            inverse->apply(x, cy, gx, gy);
#if VISION_FAST_MATH
        if (table)
        {
            const double turns = fastConicTurns(r, gx, gy);
            if (turns > RAMP_ATAN_MARGIN && turns < 1 - RAMP_ATAN_MARGIN)
            {
                const uint32 k = cellOf(turns);
                if (cellState(e, n, k, table, known) == CELL_TABLE &&
                    rasterAbs(turns - (double)k * RAMP_CELL) < 0.5 * RAMP_CELL - RAMP_ATAN_MARGIN)
                {
                    out[j] = table[k];
                    continue;
                }
            }
        }
#endif
        const double t = clampPlace(placeExact(r, gx, gy));
        out[j] = (t == t) ? colourOf(t, e, n, table, known, seg) : 0;
    }
}

// The premultiplied colours of n pixels whose centres are (cx + i, cy) in gradient space, under
// the inverse of the transform when there is one (inverse is NULL for none). table and known
// are the table of the fast build (NULL in the exact one).
void rampRow(const cRasterRamp& r, const cRasterMatrix* inverse, bool singular, double cx, double cy,
             uint32 n, uint32* out, uint32* table, uint8* known)
{
    const cRasterRampEntry* e = r.getEntries().getBuffer();
    const uint32 count = r.getEntries().getSize();
    if (singular)
    {
        for (uint32 i = 0; i < n; ++i)
            out[i] = 0;
        return;
    }
    cSegment seg;
    seg.valid = false;
    seg.mixes = false;
    seg.low = 0;
    seg.at = seg.span = 0;
    double t[RAMP_PIECE];
    for (uint32 base = 0; base < n; base += RAMP_PIECE)
    {
        const uint32 m = (n - base < RAMP_PIECE) ? n - base : RAMP_PIECE;
        const double pcx = cx + (double)base;
        if (r.kind == RASTER_RAMP_CONIC)
        {
            conicPiece(r, inverse, pcx, cy, m, out + base, e, count, table, known, seg);
            continue;
        }
        piecePlaces(r, inverse, pcx, cy, m, t);
        for (uint32 j = 0; j < m; ++j)
        {
            const double v = t[j];
            out[base + j] = (v == v) ? colourOf(v, e, count, table, known, seg) : 0;
        }
    }
}

// True on a little endian machine, where a uint32 pixel 0xAARRGGBB is the A8R8G8B8 bytes.
bool littleEndian()
{
    const uint32 probe = 1;
    return *(const uint8*)&probe == 1;
}

// Composites the rows of the rectangle [l, r) x [t, b) of the gradient, which lies inside the clip.
// The rows are drawn in bands of about 64 KB, each one composited with one call.
void paintRect(const cRasterRamp& ramp, const cRasterMatrix* inverse, bool singular,
               cRasterCompImage& dst, int64 l, int64 t, int64 r, int64 b, int32 originX,
               int32 originY, uint32 alpha, uint32* table, uint8* known)
{
    const uint32 width = (uint32)(r - l);
    const bool masked = alpha < 255;
    const cRasterCompImage mask = cRasterCompImage::makeSolid(alpha << 24);
    uint64 bandRows = 65536 / ((uint64)width * 4);
    if (bandRows == 0)
        bandRows = 1;
    if (bandRows > (uint64)(b - t))
        bandRows = (uint64)(b - t);
    const uint32 rowsPerBand = (uint32)bandRows;
    cArray<uint32> values((uint32)((uint64)width * rowsPerBand));
    const bool little = littleEndian();
    cArray<uint8> bytes(little ? 0 : (uint32)((uint64)width * rowsPerBand * 4));
    cArray<uint32> across(width);
    // A linear gradient across the image has the same colours in every row, and one down it
    // the same in every pixel of a row: those are computed once.
    const bool acrossRows = !inverse && ramp.kind == RASTER_RAMP_LINEAR && ramp.y1 == ramp.y &&
                            ramp.x1 != ramp.x;
    const bool downRows = !inverse && ramp.kind == RASTER_RAMP_LINEAR && ramp.x1 == ramp.x &&
                          ramp.y1 != ramp.y;
    const double cx = (double)(l - originX) + 0.5;
    if (acrossRows)
        rampRow(ramp, inverse, singular, cx, (double)(t - originY) + 0.5, width, across.getBuffer(),
                table, known);
    for (int64 y = t; y < b; y += (int64)rowsPerBand)
    {
        const uint32 rows = (uint32)((b - y < (int64)rowsPerBand) ? b - y : (int64)rowsPerBand);
        for (uint32 j = 0; j < rows; ++j)
        {
            uint32* line = values.getBuffer() + (uint64)j * width;
            const double cy = (double)(y + j - originY) + 0.5;
            if (acrossRows)
            {
                for (uint32 i = 0; i < width; ++i)
                    line[i] = across[i];
            }
            else if (downRows)
            {
                uint32 value = 0;
                rampRow(ramp, inverse, singular, cx, cy, 1, &value, table, known);
                for (uint32 i = 0; i < width; ++i)
                    line[i] = value;
            }
            else
                rampRow(ramp, inverse, singular, cx, cy, width, line, table, known);
        }
        uint8* pixels = (uint8*)values.getBuffer();
        if (!little)
        {
            // A big endian machine: the bytes B, G, R, A of each pixel, low byte first.
            const uint32* p = values.getBuffer();
            for (uint32 i = 0; i < width * rows; ++i)
            {
                bytes[4 * i] = (uint8)p[i];
                bytes[4 * i + 1] = (uint8)(p[i] >> 8);
                bytes[4 * i + 2] = (uint8)(p[i] >> 16);
                bytes[4 * i + 3] = (uint8)(p[i] >> 24);
            }
            pixels = bytes.getBuffer();
        }
        cRasterCompImage source = cRasterCompImage::makeImage(pixels, width, rows, (int32)(width * 4),
                                                              RASTER_COMP_A8R8G8B8);
        rasterComposite(RASTER_PICT_OVER, source, 0, 0, masked ? &mask : NULL, 0, 0, dst,
                        (int32)l, (int32)y, width, rows);
    }
}


#if VISION_FAST_MATH
// The table is made the first time it is used; its cells are filled as places are met.
void prepareTable(const cRasterRamp& ramp, cArray<uint32>& table, cArray<uint8>& known,
                  uint32*& colours, uint8*& states)
{
    // The vectorised radial loop and steep, densely spaced stops cost less to
    // interpolate directly than to look up and then fall back to interpolation.
    if (ramp.kind == RASTER_RAMP_RADIAL || ramp.kind == RASTER_RAMP_CIRCLES ||
        ramp.getEntries().getSize() > RAMP_CELLS / 128)
        return;
    if (known.getSize() != RAMP_CELLS + 1)
    {
        table.changeSize(RAMP_CELLS + 1);
        known.changeSize(RAMP_CELLS + 1);
        for (uint32 k = 0; k <= RAMP_CELLS; ++k)
            known[k] = CELL_UNKNOWN;
    }
    colours = table.getBuffer();
    states = known.getBuffer();
}
#endif

}

cRasterRamp::cRasterRamp() :
    kind(RASTER_RAMP_LINEAR), x(0), y(0), x1(0), y1(0), rx(1), ry(1), r0(0), r1(0), from(0),
    m_transformed(false), m_singular(false)
{
}

void cRasterRamp::setEntries(const cRasterRampEntry* entries, uint32 count)
{
    if (!entries || !count || count > MAX_ENTRIES)
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    for (uint32 i = 0; i < count; ++i)
    {
        // Infinity and NaN cannot be placed, and a place which falls is not in order.
        if (!rasterFinite(entries[i].at) || (i && entries[i].at < entries[i - 1].at))
            XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    }
    m_entries.changeSize(count);
    for (uint32 i = 0; i < count; ++i)
        m_entries[i] = entries[i];
    // The colours of the table belong to the old entries.
    m_table.changeSize(0);
    m_known.changeSize(0);
}

void cRasterRamp::setTransform(const cRasterMatrix& transform)
{
    m_transformed = true;
    m_singular = !transform.invert(m_inverse);
}

double cRasterRamp::place(double px, double py) const
{
    if (m_singular)
        return quietNaN();
    double gx = px, gy = py;
    if (m_transformed)
        m_inverse.apply(px, py, gx, gy);
    return clampPlace(placeExact(*this, gx, gy));
}

uint32 cRasterRamp::color(double at) const
{
    if (!(at == at))
        return 0;
    uint32 hint = 0;
    return colourAt(m_entries.getBuffer(), m_entries.getSize(), at, hint);
}

void cRasterRamp::row(int32 px, int32 py, uint32 n, uint32* argb) const
{
    uint32* table = NULL;
    uint8* known = NULL;
#if VISION_FAST_MATH
    prepareTable(*this, m_table, m_known, table, known);
#endif
    rampRow(*this, m_transformed ? &m_inverse : NULL, m_singular, (double)px + 0.5,
            (double)py + 0.5, n, argb, table, known);
}

void cRasterRamp::paint(cRasterCompImage& dst, const cRasterRect& area, int32 originX, int32 originY,
                        uint32 alpha) const
{
    if (alpha > 255)
        alpha = 255;
    if (!alpha || dst.isSolid())
        return;
    uint32* table = NULL;
    uint8* known = NULL;
#if VISION_FAST_MATH
    prepareTable(*this, m_table, m_known, table, known);
#endif
    const cRasterMatrix* inverse = m_transformed ? &m_inverse : NULL;

    // The rectangles to draw: those of the clip, or the image, each cut to the area. int64
    // throughout, so that no edge overflows.
    const int64 width = dst.getWidth(), height = dst.getHeight();
    const int64 areaL = area.left, areaT = area.top, areaR = area.right, areaB = area.bottom;
    cRasterRect rects[1] = {cRasterRect(0, 0, (int32)(width > 0x7FFFFFFF ? 0x7FFFFFFF : width),
                                        (int32)(height > 0x7FFFFFFF ? 0x7FFFFFFF : height))};
    const cRasterRect* list = rects;
    uint32 count = 1;
    if (dst.hasClip())
    {
        list = dst.getClip().getBuffer();
        count = dst.getClip().getSize();
    }
    for (uint32 i = 0; i < count; ++i)
    {
        const cRasterRect& rect = list[i];
        if (rect.isEmpty())
            continue;
        const int64 l = t_max(t_max(areaL, (int64)rect.left), (int64)0);
        const int64 t = t_max(t_max(areaT, (int64)rect.top), (int64)0);
        const int64 r = t_min(t_min(areaR, (int64)rect.right), width);
        const int64 b = t_min(t_min(areaB, (int64)rect.bottom), height);
        if (l < r && t < b)
            paintRect(*this, inverse, m_singular, dst, l, t, r, b, originX, originY, alpha, table, known);
    }
}
