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
 * rasterBlur.cpp
 *
 * Soft shadows (see rasterBlur.h).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterBlur.h"

#include "Vision/raster/internal/rasterMath.h"
#include "xStl/data/array.h"

// Columns which are blurred together. Sixteen cells of 8 bytes are two cache lines per row,
// and a strip of a few thousand rows stays in the second level cache.
static const uint32 BLUR_LANES = 16;

#if VISION_FAST_MATH
// A cell is a level in 8 fraction bits (at most 255 * 256 = 65280), so one pass rounds its mean to
// 1/256 of a level. The sum of 257 cells (the largest window) is below 2^25, so 32 bits are enough.
typedef uint32 cBlurCell;
static const cBlurCell BLUR_UNIT = 256;
#else
// A cell is a whole number of levels and no pass divides. The three passes across give sums of
// at most 255 * 257^3 < 2^33 and the six passes give sums of at most 255 * 257^6 < 2^57, which is
// a cell of 64 bits. The radius is at most 128 (RASTER_BLUR_MAX_SIGMA), so 257 is the widest box.
// Every intermediate value is exact, and the final sum S over the divisor d = 257^6 is rounded once.
typedef uint64 cBlurCell;
static const cBlurCell BLUR_UNIT = 1;
#endif

/*
 * sigma after the clamp to 0..RASTER_BLUR_MAX_SIGMA. NaN fails the test and becomes 0.
 */
static double clampSigma(double sigma)
{
    if (!(sigma > 0))
        return 0;
    if (sigma > RASTER_BLUR_MAX_SIGMA)
        return RASTER_BLUR_MAX_SIGMA;
    return sigma;
}

int32 rasterBlurRadius(double sigma)
{
    // A box of width 2r+1 has a variance of ((2r+1)^2 - 1) / 12, so three of them have a quarter of
    // (2r+1)^2 - 1. That is sigma^2 when 2r+1 = sqrt(4 sigma^2 + 1). The value is at most 128.
    const double s = clampSigma(sigma);
    return (int32)((rasterSqrt(4 * s * s + 1) - 1) / 2 + 0.5);
}

// round(2^32 / n): the reciprocal of a box width, so that a mean is a multiplication.
static uint64 blurRecip(uint32 n)
{
    return (((uint64)1 << 32) + n / 2) / n;
}

// The result of a box pass from its running sum.
static inline cBlurCell blurMean(cBlurCell sum, uint64 recip)
{
#if VISION_FAST_MATH
    // sum / n as sum * recip / 2^32, rounded to the nearest unit.
    return (cBlurCell)(((uint64)sum * recip + ((uint64)1 << 31)) >> 32);
#else
    (void)recip;
    return sum;
#endif
}

/*
 * One box pass over a line of n cells: out[i] is the sum of in[i-r..i+r], with the cells
 * outside of the line taken as zero. The sum slides along the line, so each cell costs
 * one addition and one subtraction whatever the radius.
 */
static void boxLine(const cBlurCell* in, cBlurCell* out, uint32 n, uint32 r, uint64 recip)
{
    if (n == 0)
        return;
    cBlurCell sum = 0;
    const uint32 last = (r < n) ? r : n - 1;
    for (uint32 j = 0; j <= last; j++)
        sum += in[j];
    for (uint32 i = 0; i < n; i++)
    {
        out[i] = blurMean(sum, recip);
        if ((uint64)i + r + 1 < n)
            sum += in[i + r + 1];
        if (i >= r)
            sum -= in[i - r];
    }
}

/*
 * The same box pass down a strip of 'lanes' columns: row y is the cells in[y * lanes ..].
 * The columns are adjacent in memory, so one row is read at a time and the sums of the
 * lanes are kept side by side.
 */
static void boxStrip(const cBlurCell* in, cBlurCell* out, uint32 h, uint32 lanes, uint32 r,
                     uint64 recip)
{
    cBlurCell sum[BLUR_LANES] = { 0 };
    const uint32 last = (r < h) ? r : h - 1;
    for (uint32 j = 0; j <= last; j++)
        for (uint32 k = 0; k < lanes; k++)
            sum[k] += in[(uint64)j * lanes + k];
    for (uint32 i = 0; i < h; i++)
    {
        cBlurCell* row = out + (uint64)i * lanes;
        for (uint32 k = 0; k < lanes; k++)
            row[k] = blurMean(sum[k], recip);
        if ((uint64)i + r + 1 < h)
        {
            const cBlurCell* add = in + ((uint64)i + r + 1) * lanes;
            for (uint32 k = 0; k < lanes; k++)
                sum[k] += add[k];
        }
        if (i >= r)
        {
            const cBlurCell* del = in + ((uint64)i - r) * lanes;
            for (uint32 k = 0; k < lanes; k++)
                sum[k] -= del[k];
        }
    }
}

/*
 * A cell of the last pass as a level of the mask, with n the width of the box.
 */
static inline uint8 blurLevel(cBlurCell v, uint32 n)
{
#if VISION_FAST_MATH
    (void)n;
    // v is in 1/256 of a level; round to the nearest level.
    return (uint8)((v + 128) >> 8);
#else
    // v / d is the blur with d = n^6 (three passes of n across and three down). Rounding half up
    // is floor(v / d + 1/2) = floor((2v + d) / (2d)), and 2v + d stays below 2^63.
    const uint64 n3 = (uint64)n * n * n;
    const uint64 d = n3 * n3;
    return (uint8)((2 * (uint64)v + d) / (2 * d));
#endif
}

void rasterBlur(uint8* bits, uint32 width, uint32 height, uint32 stride, double sigma)
{
    if (stride < width)
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    const int32 radius = rasterBlurRadius(sigma);
    if (radius == 0 || width == 0 || height == 0)
        return;
    // The cells are indexed with 32 bits by cArray.
    const uint64 count = (uint64)width * height;
    if (count > 0xFFFFFFFFu)
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);

    const uint32 r = (uint32)radius;
    const uint32 n = 2 * r + 1;
    const uint64 recip = blurRecip(n);

    // Across: each row is blurred in two scratch rows and its result kept in 'cells'. 'cells' is the
    // whole mask at the cell type, so the passes down need no copy of the rows.
    cArray<cBlurCell> cells;
    cells.changeSize((uint32)count, false);
    cArray<cBlurCell> rowA, rowB;
    rowA.changeSize(width, false);
    rowB.changeSize(width, false);
    cBlurCell* a = rowA.getBuffer();
    cBlurCell* b = rowB.getBuffer();
    for (uint32 y = 0; y < height; y++)
    {
        const uint8* src = bits + (uint64)y * stride;
        for (uint32 x = 0; x < width; x++)
            a[x] = (cBlurCell)src[x] * BLUR_UNIT;
        boxLine(a, b, width, r, recip);
        boxLine(b, a, width, r, recip);
        boxLine(a, cells.getBuffer() + (uint64)y * width, width, r, recip);
    }

    // Down: a strip of columns at a time, so the cache holds one strip while its three passes run.
    // The last strip is padded with zero columns which are not written back.
    const uint32 lanes = (width < BLUR_LANES) ? width : BLUR_LANES;
    cArray<cBlurCell> stripA, stripB;
    stripA.changeSize((uint32)((uint64)height * lanes), false);
    stripB.changeSize((uint32)((uint64)height * lanes), false);
    cBlurCell* sa = stripA.getBuffer();
    cBlurCell* sb = stripB.getBuffer();
    for (uint64 x0 = 0; x0 < width; x0 += lanes)
    {
        const uint32 valid = (width - x0 < lanes) ? (uint32)(width - x0) : lanes;
        for (uint32 y = 0; y < height; y++)
        {
            const cBlurCell* row = cells.getBuffer() + (uint64)y * width + x0;
            for (uint32 k = 0; k < lanes; k++)
                sa[(uint64)y * lanes + k] = (k < valid) ? row[k] : 0;
        }
        boxStrip(sa, sb, height, lanes, r, recip);
        boxStrip(sb, sa, height, lanes, r, recip);
        boxStrip(sa, sb, height, lanes, r, recip);
        for (uint32 y = 0; y < height; y++)
        {
            uint8* dst = bits + (uint64)y * stride + x0;
            for (uint32 k = 0; k < valid; k++)
                dst[k] = blurLevel(sb[(uint64)y * lanes + k], n);
        }
    }
}

// An integer rectangle which may lie far outside of the page, with its edges in 64 bits.
struct cSpan
{
    int64 left, top, right, bottom;

    bool isEmpty() const { return right <= left || bottom <= top; }
    uint64 width() const { return isEmpty() ? 0 : (uint64)(right - left); }
    uint64 height() const { return isEmpty() ? 0 : (uint64)(bottom - top); }
};

static cSpan spanOf(const cRasterRect& r)
{
    cSpan s = { r.left, r.top, r.right, r.bottom };
    return s;
}

static cSpan intersectSpans(const cSpan& a, const cSpan& b)
{
    cSpan s = { a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top,
                a.right < b.right ? a.right : b.right, a.bottom < b.bottom ? a.bottom : b.bottom };
    return s;
}

// A mask of w x h bytes must be addressable with 32 bits, as cArray counts.
static void checkArea(uint64 w, uint64 h)
{
    if (w * h > 0xFFFFFFFFu)
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
}

static const int32 INT32_LOWEST = (int32)(-2147483647 - 1);
static const int32 INT32_HIGHEST = 2147483647;

// A coordinate of a mask, moved from the page, is kept in 32 bits. The shapes' own edges and radii
// are int32, and a shape moved by a few pixels stays within a step of them, so a clamp only moves
// what lies beyond every int32 coordinate, which is outside of any page.
static int32 limitCoord(int64 v)
{
    if (v < (int64)INT32_LOWEST)
        return INT32_LOWEST;
    if (v > (int64)INT32_HIGHEST)
        return INT32_HIGHEST;
    return (int32)v;
}

// One axis of a shape, as the blur sees it. Away from the corners a column has the same coverage as
// every other column of its straight side. Let [lo, hi) be the edges, rho the largest fitted radius
// of the corners on this axis and R the spread of the blur. The columns [lo + rho, hi - rho) are
// alike, and a column x of them blurs to the same values as the column fs = lo + rho + R when its
// window [x - R, x + R] lies in them: that holds for x in [fs, fe), fe = hi - rho - R. So the run
// [fs, fe) is kept as one column, fs, and the columns from fe move by delta = fe - fs - 1. The
// compressed shape then has its straight side alike up to fs + R, which is what the window of fs
// needs, and its corners keep their place from the high edge.
struct cAxis
{
    int64 lo, hi;     // the edges of the shape, as the page has them
    int64 fs, fe;     // the run of alike columns: fs stands for [fs, fe)
    int64 delta;      // how many of the run are taken out (0: nothing is)

    cAxis() : lo(0), hi(0), fs(0), fe(0), delta(0) {}

    cAxis(int64 l, int64 h, int64 rho, int64 R) : lo(l), hi(h), fs(0), fe(0), delta(0)
    {
        fs = lo + rho + R;
        fe = hi - rho - R;
        if (fe - fs >= 2)
            delta = fe - fs - 1;
    }

    // The high edge of the compressed shape.
    int64 hiCompressed() const { return hi - delta; }

    // The column of the compressed shape which stands for the page column x.
    int64 map(int64 x) const
    {
        if (delta == 0 || x < fs)
            return x;
        if (x < fe)
            return fs;
        return x - delta;
    }

    // True when the columns a..b-1 have one value: a run's column, or a single column.
    bool constantOn(int64 a, int64 b) const
    {
        return b - a <= 1 || isAlike(a);
    }

    bool isAlike(int64 x) const { return delta > 0 && x >= fs && x < fe; }
};

// The largest fitted radius of the corners across, and down.
static int64 radiusAcross(const cRasterRoundRect& s)
{
    int64 r = 0;
    for (int i = 0; i < 4; i++)
        if (s.rx[i] > r)
            r = s.rx[i];
    return r;
}

static int64 radiusDown(const cRasterRoundRect& s)
{
    int64 r = 0;
    for (int i = 0; i < 4; i++)
        if (s.ry[i] > r)
            r = s.ry[i];
    return r;
}

// A shape of the fitted radii, moved so that the page point (ox, oy) is its origin, with its high
// edges compressed. Its edges are formed in 64 bits and kept in 32 bits.
static cRasterRoundRect compressedShape(const cRasterRoundRect& fitted, const cAxis& ax,
                                        const cAxis& ay, int64 ox, int64 oy)
{
    cRasterRoundRect m;
    m.left = limitCoord(ax.lo - ox);
    m.right = limitCoord(ax.hiCompressed() - ox);
    m.top = limitCoord(ay.lo - oy);
    m.bottom = limitCoord(ay.hiCompressed() - oy);
    for (int i = 0; i < 4; i++)
    {
        m.rx[i] = (int32)fitted.rx[i];
        m.ry[i] = (int32)fitted.ry[i];
    }
    return m;
}

// The coverage of a shape, blurred or not, over the compressed page: its values are looked up by
// the page coordinates of a pixel, and are zero outside of the part of the compressed page which
// holds them.
class cShadowLayer
{
public:
    // A layer which is zero everywhere.
    cShadowLayer() : present(false), w(0), h(0)
    {
        dom.left = dom.top = dom.right = dom.bottom = 0;
    }

    // The layer of a shape for the pixels 'o' of the page. A blurred layer is the blur of sigma,
    // with the room its blur needs; 'spread' is 3 times the radius of the blur.
    cShadowLayer(const cRasterRoundRect& shape, int64 spread, const cSpan& o, bool blur,
                 double sigma);

    bool isPresent() const { return present; }

    // The value 0..255 of the page pixel (x, y).
    uint32 value(int64 x, int64 y) const
    {
        if (!present)
            return 0;
        const int64 u = ax.map(x), v = ay.map(y);
        if (u < dom.left || u >= dom.right || v < dom.top || v >= dom.bottom)
            return 0;
        return cover[(uint64)(v - dom.top) * w + (uint64)(u - dom.left)];
    }

    // The values of the pixels x .. x+n-1 of the row y, for a cell whose columns have the same
    // alikeness (no run ends inside it).
    void row(int64 x, int64 y, uint32 n, uint8* out) const
    {
        const int64 v = present ? ay.map(y) : 0;
        if (!present || v < dom.top || v >= dom.bottom)
        {
            for (uint32 i = 0; i < n; i++)
                out[i] = 0;
            return;
        }
        const uint8* line = cover.getBuffer() + (uint64)(v - dom.top) * w;
        const int64 u0 = ax.map(x);
        if (ax.isAlike(x))
        {
            const uint8 value = (u0 >= dom.left && u0 < dom.right) ? line[u0 - dom.left] : 0;
            for (uint32 i = 0; i < n; i++)
                out[i] = value;
            return;
        }
        for (uint32 i = 0; i < n; i++)
        {
            const int64 u = u0 + i;
            out[i] = (u >= dom.left && u < dom.right) ? line[u - dom.left] : 0;
        }
    }

    const cAxis& axisAcross() const { return ax; }
    const cAxis& axisDown() const { return ay; }

    // True when the layer has one value on the columns a..b-1 and the rows c..d-1.
    bool constantOn(int64 a, int64 b, int64 c, int64 d) const
    {
        return !present || (ax.constantOn(a, b) && ay.constantOn(c, d));
    }

private:
    bool present;
    cAxis ax, ay;
    cSpan dom;        // the part of the compressed page which holds 'cover'
    uint32 w, h;
    cArray<uint8> cover;
};

cShadowLayer::cShadowLayer(const cRasterRoundRect& shape, int64 spread, const cSpan& o,
                           bool blur, double sigma)
    : present(false), w(0), h(0)
{
    dom.left = dom.top = dom.right = dom.bottom = 0;
    const cRasterRoundRect fitted = shape.fitted();
    ax = cAxis(shape.left, shape.right, radiusAcross(fitted), spread);
    ay = cAxis(shape.top, shape.bottom, radiusDown(fitted), spread);
    if (o.isEmpty())
        return;
    // The columns and rows of the pixels, in the compressed page.
    const int64 room = blur ? spread : 0;
    const int64 u0 = ax.map(o.left), u1 = ax.map(o.right - 1);
    const int64 v0 = ay.map(o.top), v1 = ay.map(o.bottom - 1);
    // Outside of the shape the coverage is zero, and a blur of it reaches 'room' beyond.
    cSpan d;
    d.left = (u0 - room > ax.lo - room) ? u0 - room : ax.lo - room;
    d.right = (u1 + room + 1 < ax.hiCompressed() + room) ? u1 + room + 1 : ax.hiCompressed() + room;
    d.top = (v0 - room > ay.lo - room) ? v0 - room : ay.lo - room;
    d.bottom = (v1 + room + 1 < ay.hiCompressed() + room) ? v1 + room + 1 : ay.hiCompressed() + room;
    if (!blur)
    {
        // Without a blur the pixels are only those of the shape.
        d.left = (u0 > ax.lo) ? u0 : ax.lo;
        d.right = (u1 + 1 < ax.hiCompressed()) ? u1 + 1 : ax.hiCompressed();
        d.top = (v0 > ay.lo) ? v0 : ay.lo;
        d.bottom = (v1 + 1 < ay.hiCompressed()) ? v1 + 1 : ay.hiCompressed();
    }
    if (d.isEmpty())
        return;
    dom = d;
    w = (uint32)d.width();
    h = (uint32)d.height();
    checkArea(w, h);
    cover.changeSize((uint32)((uint64)w * h), false);
    for (uint32 i = 0; i < w * h; i++)
        cover[i] = 0;
    cRasterCompImage mask = cRasterCompImage::makeImage(cover.getBuffer(), w, h, (int32)w,
                                                        RASTER_COMP_A8);
    cRasterRoundRect::fill(mask, compressedShape(fitted, ax, ay, d.left, d.top), NULL,
                           0xFFFFFFFF, false);
    if (blur)
        rasterBlur(cover.getBuffer(), w, h, w, sigma);
    present = true;
}

// Blends the colour over the pixels 'o' with the mask X * (255 - Y) / 255 of the two layers
// (Y may be absent). The pixels are cut into cells at the ends of the runs, so that a cell where
// both layers have one value is one solid colour, scaled by that value: rasterMulUn8() is the
// product the mask path takes, so the bits are those of the mask. A cell of value zero is not
// touched, and the rest are composed row by row from the layers' rows.
static void composeCells(cRasterCompImage& dst, const cSpan& o, uint32 colour,
                         const cShadowLayer& x, const cShadowLayer& y)
{
    int64 xs[6], ys[6];
    uint32 nx = 0, ny = 0;
    xs[nx++] = o.left;
    xs[nx++] = o.right;
    ys[ny++] = o.top;
    ys[ny++] = o.bottom;
    const cAxis* across[2] = { &x.axisAcross(), &y.axisAcross() };
    const cAxis* down[2] = { &x.axisDown(), &y.axisDown() };
    for (uint32 k = 0; k < 2; k++)
    {
        if (k == 1 && !y.isPresent())
            break;
        const cAxis& a = *across[k];
        const cAxis& b = *down[k];
        if (a.delta > 0)
        {
            if (a.fs > o.left && a.fs < o.right) xs[nx++] = a.fs;
            if (a.fe > o.left && a.fe < o.right) xs[nx++] = a.fe;
        }
        if (b.delta > 0)
        {
            if (b.fs > o.top && b.fs < o.bottom) ys[ny++] = b.fs;
            if (b.fe > o.top && b.fe < o.bottom) ys[ny++] = b.fe;
        }
    }
    for (uint32 i = 1; i < nx; i++)
        for (uint32 j = i; j > 0 && xs[j - 1] > xs[j]; j--)
        {
            const int64 t = xs[j - 1];
            xs[j - 1] = xs[j];
            xs[j] = t;
        }
    for (uint32 i = 1; i < ny; i++)
        for (uint32 j = i; j > 0 && ys[j - 1] > ys[j]; j--)
        {
            const int64 t = ys[j - 1];
            ys[j - 1] = ys[j];
            ys[j] = t;
        }
    cArray<uint8> mask, line;
    for (uint32 i = 0; i + 1 < nx; i++)
    {
        const int64 xa = xs[i], xb = xs[i + 1];
        if (xb <= xa)
            continue;
        for (uint32 j = 0; j + 1 < ny; j++)
        {
            const int64 ya = ys[j], yb = ys[j + 1];
            if (yb <= ya)
                continue;
            const uint32 cw = (uint32)(xb - xa), ch = (uint32)(yb - ya);
            if (x.constantOn(xa, xb, ya, yb) && y.constantOn(xa, xb, ya, yb))
            {
                const uint32 v = (x.value(xa, ya) * (255 - y.value(xa, ya)) + 127) / 255;
                if (v == 0)
                    continue;
                uint32 scaled = 0;
                for (uint32 c = 0; c < 4; c++)
                    scaled |= rasterMulUn8((colour >> (8 * c)) & 0xFF, v) << (8 * c);
                cRasterCompImage src = cRasterCompImage::makeSolid(scaled);
                rasterComposite(RASTER_PICT_OVER, src, 0, 0, NULL, 0, 0, dst, (int32)xa, (int32)ya,
                                cw, ch);
                continue;
            }
            checkArea(cw, ch);
            mask.changeSize(cw * ch, false);
            line.changeSize(cw, false);
            bool any = false;
            for (uint32 py = 0; py < ch; py++)
            {
                uint8* out = mask.getBuffer() + (uint64)py * cw;
                x.row(xa, ya + py, cw, out);
                if (y.isPresent())
                {
                    y.row(xa, ya + py, cw, line.getBuffer());
                    for (uint32 px = 0; px < cw; px++)
                        out[px] = (uint8)((out[px] * (255u - line[px]) + 127) / 255);
                }
                for (uint32 px = 0; px < cw; px++)
                    any = any || out[px] != 0;
            }
            if (!any)
                continue;
            cRasterCompImage src = cRasterCompImage::makeSolid(colour);
            cRasterCompImage m = cRasterCompImage::makeImage(mask.getBuffer(), cw, ch, (int32)cw,
                                                             RASTER_COMP_A8);
            rasterComposite(RASTER_PICT_OVER, src, 0, 0, &m, 0, 0, dst, (int32)xa, (int32)ya,
                            cw, ch);
        }
    }
}

// The colour premultiplied, with the full coverage of a mask: its alpha is the alpha of the colour.
static uint32 premultipliedColour(uint32 argb)
{
    const uint32 a = argb >> 24, r = (argb >> 16) & 255, g = (argb >> 8) & 255, b = argb & 255;
    return (a << 24) | (((r * a + 127) / 255) << 16) | (((g * a + 127) / 255) << 8) |
           ((b * a + 127) / 255);
}

// The parts of the destination which may be written, each cut to 'bounds': the clip list, or the
// whole image. The clip list is disjoint, so no pixel is blended twice. Where several parts would
// each build their layers over their own room, and one part over all of them costs less, one part
// covering them all is used: the pixels outside the clip are not written by the composition.
static void chooseParts(const cRasterCompImage& dst, const cSpan& bounds, int64 room,
                        cArray<cSpan>& parts)
{
    const cSpan page = { 0, 0, (int64)dst.getWidth(), (int64)dst.getHeight() };
    uint32 count = 1;
    if (dst.hasClip())
        count = dst.getClip().getSize();
    parts.changeSize(count, false);
    uint32 n = 0;
    uint64 work = 0;
    cSpan all = { 0, 0, 0, 0 };
    bool first = true;
    for (uint32 i = 0; i < count; i++)
    {
        const cSpan piece = dst.hasClip() ? spanOf(dst.getClip()[i]) : page;
        const cSpan part = intersectSpans(intersectSpans(piece, page), bounds);
        if (part.isEmpty())
            continue;
        parts[n++] = part;
        work += (part.width() + 2 * room) * (part.height() + 2 * room);
        if (first)
            all = part;
        else
        {
            all.left = all.left < part.left ? all.left : part.left;
            all.top = all.top < part.top ? all.top : part.top;
            all.right = all.right > part.right ? all.right : part.right;
            all.bottom = all.bottom > part.bottom ? all.bottom : part.bottom;
        }
        first = false;
    }
    if (n > 1)
    {
        const uint64 whole = (all.width() + 2 * room) * (all.height() + 2 * room);
        if (whole <= work)
        {
            parts[0] = all;
            n = 1;
        }
    }
    parts.changeSize(n, true);
}

void rasterShadow(cRasterCompImage& dst, const cRasterRoundRect& shape,
                  const cRasterRoundRect* hole, double sigma, uint32 argb)
{
    if ((argb >> 24) == 0 || shape.isEmpty())
        return;
    const int32 radius = rasterBlurRadius(sigma);
    if (radius == 0)
    {
        // Without a blur: the shape less the hole.
        cRasterRoundRect::fill(dst, shape, hole, argb, false);
        return;
    }
    // The blur of a pixel depends on the coverage within 3r of it, so each part of the destination
    // is computed from its own part of the shape, with that much room around it.
    const int64 spread = 3 * (int64)radius;
    const uint32 colour = premultipliedColour(argb);
    const cSpan reach = { (int64)shape.left - spread, (int64)shape.top - spread,
                          (int64)shape.right + spread, (int64)shape.bottom + spread };
    cArray<cSpan> parts;
    chooseParts(dst, reach, spread, parts);
    const bool hasHole = hole && !hole->isEmpty();
    for (uint32 p = 0; p < parts.getSize(); p++)
    {
        const cShadowLayer blur(shape, spread, parts[p], true, sigma);
        cShadowLayer knockOut;
        if (hasHole)
            knockOut = cShadowLayer(*hole, spread, parts[p], false, sigma);
        composeCells(dst, parts[p], colour, blur, knockOut);
    }
}

void rasterInnerShadow(cRasterCompImage& dst, const cRasterRoundRect& shape,
                       const cRasterRoundRect& inner, double sigma, uint32 argb)
{
    if ((argb >> 24) == 0 || shape.isEmpty())
        return;
    const int32 radius = rasterBlurRadius(sigma);
    if (radius == 0)
    {
        // The shape without the opening: its coverage times 1 - the coverage of the opening.
        cRasterRoundRect::fill(dst, shape, &inner, argb, false);
        return;
    }
    // The shadow is the coverage of the shape times 1 - the blur of the opening. The blur needs the
    // opening within 3r of each pixel, so each part is computed with that much room.
    const int64 spread = 3 * (int64)radius;
    const uint32 colour = premultipliedColour(argb);
    const cSpan within = { (int64)shape.left, (int64)shape.top, (int64)shape.right,
                           (int64)shape.bottom };
    cArray<cSpan> parts;
    chooseParts(dst, within, spread, parts);
    for (uint32 p = 0; p < parts.getSize(); p++)
    {
        const cShadowLayer edge(shape, spread, parts[p], false, sigma);
        const cShadowLayer opening(inner, spread, parts[p], true, sigma);
        composeCells(dst, parts[p], colour, edge, opening);
    }
}
