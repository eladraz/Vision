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
 * test_rasterRegion.cpp
 *
 * Tests of cRasterRegion: every combine operation on overlapping,
 * touching, disjoint and nested rectangles with hand-computed band lists, the
 * canonical form after every operation, the result type codes, offsets and the
 * queries, the ellipse / round rectangle / polygon shapes against hand grids,
 * and a randomized differential test against a per-pixel model (combine,
 * offset, all shapes, both polygon fill modes) that also feeds the result into
 * cRasterSurface::setClipRects.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterRegion.h"
#include "testUtils.h"
#include "tests.h"

////////////////////////////////////////////////////////////////////////////
// Helpers

/*
 * Compare a region with an expected band list. 'v' holds, for every band,
 * {top, bottom, count, left1, right1, ..., leftN, rightN}. Also checks the
 * canonical form and the result type. On a mismatch the line is printed.
 */
static void expectRegion(int line, const cRasterRegion& r, int type, const int32* v, uint32 len)
{
    bool ok = r.isCanonical() && (r.getType() == type);
    uint32 pos = 0;
    uint32 band = 0;
    while (ok && (pos < len))
    {
        if (band >= r.getBandCount())
        {
            ok = false;
            break;
        }
        const cRasterBand& b = r.getBand(band);
        int32 n = v[pos + 2];
        if ((b.top != v[pos]) || (b.bottom != v[pos + 1]) || (b.spans.getSize() != (uint32)n))
        {
            ok = false;
            break;
        }
        for (int32 i = 0; i < n; i++)
        {
            if ((b.spans[i].left != v[pos + 3 + 2 * i]) || (b.spans[i].right != v[pos + 4 + 2 * i]))
                ok = false;
        }
        pos += 3 + 2 * n;
        band++;
    }
    if (band != r.getBandCount())
        ok = false;
    if (!ok)
    {
        cout << "Region mismatch at line " << line << " (type " << r.getType() << ")" << endl;
    }
    TESTS_ASSERT(ok);
}

#define EXPECT_REGION(r, type, arr) expectRegion(__LINE__, (r), (type), (arr), sizeof(arr) / sizeof((arr)[0]))

// An empty result: type NULLREGION, no band, empty box, canonical.
static void expectEmpty(int line, const cRasterRegion& r)
{
    bool ok = r.isCanonical() && (r.getType() == RASTER_NULLREGION) && r.isEmpty() &&
              (r.getBandCount() == 0) && (r.getBox() == cRasterRect());
    if (!ok)
    {
        cout << "Region is not empty at line " << line << endl;
    }
    TESTS_ASSERT(ok);
}

static cRasterRegion rectRgn(int32 l, int32 t, int32 r, int32 b)
{
    cRasterRegion region;
    region.setRect(l, t, r, b);
    return region;
}

// The combine of two regions in a new region.
static cRasterRegion combined(const cRasterRegion& a, const cRasterRegion& b, RasterRegionOp op)
{
    cRasterRegion r;
    r.combine(a, b, op);
    return r;
}

////////////////////////////////////////////////////////////////////////////
// Reference model: a grid of 64 x 64 cells, cell (gx, gy) is the pixel
// (gx - 32, gy - 32). Every shape is evaluated pixel by pixel from its
// definition, with no band or span code involved.

#define MODEL_ORIGIN 32
#define MODEL_SIZE   64

struct cModel
{
    uint8 c[MODEL_SIZE][MODEL_SIZE];
    void clear()
    {
        for (int y = 0; y < MODEL_SIZE; y++)
            for (int x = 0; x < MODEL_SIZE; x++)
                c[y][x] = 0;
    }
    bool get(int32 x, int32 y) const
    {
        int32 gx = x + MODEL_ORIGIN;
        int32 gy = y + MODEL_ORIGIN;
        if ((gx < 0) || (gy < 0) || (gx >= MODEL_SIZE) || (gy >= MODEL_SIZE))
            return false;
        return c[gy][gx] != 0;
    }
    void set(int32 x, int32 y, bool v)
    {
        c[y + MODEL_ORIGIN][x + MODEL_ORIGIN] = v ? 1 : 0;
    }
};

// Ellipse test of the offsets (x, y) of a centre in a w x h box (doubled units).
static bool refEllipseTest(int64 x, int64 y, int64 w, int64 h)
{
    return (x * x * h * h + y * y * w * w) <= (w * w * h * h);
}

// Pixel (x, y) inside the ellipse of the box.
static bool refEllipse(int32 x, int32 y, int32 l, int32 t, int32 r, int32 b)
{
    int64 W = (int64)r - l;
    int64 H = (int64)b - t;
    if ((W <= 0) || (H <= 0) || (x < l) || (x >= r) || (y < t) || (y >= b))
        return false;
    return refEllipseTest(2 * ((int64)x - l) + 1 - W, 2 * ((int64)y - t) + 1 - H, W, H);
}

// Pixel (x, y) inside the round rectangle of the box.
static bool refRoundRect(int32 x, int32 y, int32 l, int32 t, int32 r, int32 b, int32 ew, int32 eh)
{
    int64 W = (int64)r - l;
    int64 H = (int64)b - t;
    if ((W <= 0) || (H <= 0) || (x < l) || (x >= r) || (y < t) || (y >= b))
        return false;
    if (ew < 0) ew = 0;
    if (ew > W) ew = (int32)W;
    if (eh < 0) eh = 0;
    if (eh > H) eh = (int32)H;
    int64 i = (int64)x - l;
    int64 j = (int64)y - t;
    int64 cdx = (i < W - 1 - i) ? i : (W - 1 - i);
    int64 cdy = (j < H - 1 - j) ? j : (H - 1 - j);
    if ((cdx < ew / 2) && (cdy < eh / 2))
        return refEllipseTest(2 * cdx + 1 - ew, 2 * cdy + 1 - eh, ew, eh);
    return true;
}

/*
 * Pixel (x, y) inside the polygon: the centre (x + 0.5, y + 0.5) is compared
 * with every edge crossing of its row, exactly: the crossing is at
 * N / (2 D) with D = y1 - y0 > 0 and N = 2 x0 D + (2y + 1 - 2 y0)(x1 - x0),
 * and it counts when x + 0.5 >= N / (2D), i.e. (2x + 1) D >= N (GDI: centre on a left edge is inside).
 */
static bool refPolygon(int32 x, int32 y, const cRasterPoint* pts, uint32 n, bool winding)
{
    int64 parity = 0;
    int64 wind = 0;
    for (uint32 k = 0; k < n; k++)
    {
        const cRasterPoint& p = pts[k];
        const cRasterPoint& q = pts[(k + 1) % n];
        if (p.y == q.y)
            continue;
        const cRasterPoint* top = (p.y < q.y) ? &p : &q;
        const cRasterPoint* bot = (p.y < q.y) ? &q : &p;
        int32 dir = (p.y < q.y) ? 1 : -1;
        if ((y < top->y) || (y >= bot->y))
            continue;
        int64 D = (int64)bot->y - top->y;
        int64 N = 2 * (int64)top->x * D + (2 * (int64)y + 1 - 2 * (int64)top->y) * ((int64)bot->x - top->x);
        if ((2 * (int64)x + 1) * D >= N)
        {
            parity ^= 1;
            wind += dir;
        }
    }
    return winding ? (wind != 0) : (parity != 0);
}

// Apply a combine operation to the models: a = a (op) b.
static void modelCombine(cModel& a, const cModel& b, RasterRegionOp op)
{
    for (int y = 0; y < MODEL_SIZE; y++)
    {
        for (int x = 0; x < MODEL_SIZE; x++)
        {
            bool va = a.c[y][x] != 0;
            bool vb = b.c[y][x] != 0;
            bool v = false;
            switch (op)
            {
            case RASTER_RGN_AND:  v = va && vb; break;
            case RASTER_RGN_OR:   v = va || vb; break;
            case RASTER_RGN_XOR:  v = va != vb; break;
            case RASTER_RGN_DIFF: v = va && !vb; break;
            case RASTER_RGN_COPY: v = va; break;
            default: break;
            }
            a.c[y][x] = v ? 1 : 0;
        }
    }
}

// Shift the model by (dx, dy); the caller checks that nothing leaves the grid.
static void modelOffset(cModel& m, int32 dx, int32 dy)
{
    cModel copy = m;
    m.clear();
    for (int y = 0; y < MODEL_SIZE; y++)
        for (int x = 0; x < MODEL_SIZE; x++)
            if (copy.c[y][x])
                m.set(x - MODEL_ORIGIN + dx, y - MODEL_ORIGIN + dy, true);
}

// The region must match the model: membership of every cell, the box, the
// type, and a disjoint clip list that covers exactly the model pixels.
static void checkAgainstModel(const cRasterRegion& r, const cModel& m, uint32 step)
{
    TESTS_ASSERT(r.isCanonical());
    uint32 count = 0;
    int32 minX = 0, minY = 0, maxX = 0, maxY = 0;
    for (int y = -MODEL_ORIGIN; y < MODEL_ORIGIN; y++)
    {
        for (int x = -MODEL_ORIGIN; x < MODEL_ORIGIN; x++)
        {
            bool expected = m.get(x, y);
            if (expected != r.containsPoint(x, y))
            {
                cout << "Model mismatch at step " << step << " pixel " << x << "," << y << endl;
                TESTS_ASSERT(false);
            }
            if (expected)
            {
                if (count == 0 || x < minX) minX = x;
                if (count == 0 || y < minY) minY = y;
                if (count == 0 || x + 1 > maxX) maxX = x + 1;
                if (count == 0 || y + 1 > maxY) maxY = y + 1;
                count++;
            }
        }
    }
    if (count == 0)
    {
        TESTS_ASSERT(r.getType() == RASTER_NULLREGION);
        TESTS_ASSERT(r.getBox() == cRasterRect());
    }
    else
    {
        TESTS_ASSERT(r.getBox() == cRasterRect(minX, minY, maxX, maxY));
        TESTS_ASSERT(r.getType() == (r.getRectCount() == 1 ? RASTER_SIMPLEREGION : RASTER_COMPLEXREGION));
    }

    // The clip list: disjoint rectangles, union = model.
    cArray<cRasterRect> rects = r.getRects();
    TESTS_ASSERT_EQUAL(rects.getSize(), r.getRectCount());
    static uint8 cover[MODEL_SIZE][MODEL_SIZE];
    for (int y = 0; y < MODEL_SIZE; y++)
        for (int x = 0; x < MODEL_SIZE; x++)
            cover[y][x] = 0;
    for (uint32 k = 0; k < rects.getSize(); k++)
    {
        const cRasterRect& q = rects[k];
        TESTS_ASSERT(!q.isEmpty());
        for (int y = q.top; y < q.bottom; y++)
            for (int x = q.left; x < q.right; x++)
            {
                TESTS_ASSERT((x + MODEL_ORIGIN >= 0) && (y + MODEL_ORIGIN >= 0) &&
                             (x + MODEL_ORIGIN < MODEL_SIZE) && (y + MODEL_ORIGIN < MODEL_SIZE));
                cover[y + MODEL_ORIGIN][x + MODEL_ORIGIN]++;
            }
    }
    for (int y = 0; y < MODEL_SIZE; y++)
        for (int x = 0; x < MODEL_SIZE; x++)
        {
            TESTS_ASSERT(cover[y][x] == (m.c[y][x] ? 1 : 0));
        }
}

////////////////////////////////////////////////////////////////////////////
// Test module

class cTestRasterRegion : public cTestObject
{
public:
    virtual void test()
    {
        test_combineOverlap();
        test_combineTouching();
        test_combineDisjoint();
        test_combineNested();
        test_combineAlias();
        test_resultTypes();
        test_offsetAndQueries();
        test_ellipses();
        test_roundRects();
        test_polygons();
        test_randomDifferential();
    }

    // A and B overlap in the square [5,10) x [5,10).
    void test_combineOverlap()
    {
        cRasterRegion a = rectRgn(0, 0, 10, 10);
        cRasterRegion b = rectRgn(5, 5, 15, 15);
        int32 and_[] = {5, 10, 1, 5, 10};
        EXPECT_REGION(combined(a, b, RASTER_RGN_AND), RASTER_SIMPLEREGION, and_);
        int32 or_[] = {0, 5, 1, 0, 10,
                       5, 10, 1, 0, 15,
                       10, 15, 1, 5, 15};
        EXPECT_REGION(combined(a, b, RASTER_RGN_OR), RASTER_COMPLEXREGION, or_);
        int32 xor_[] = {0, 5, 1, 0, 10,
                        5, 10, 2, 0, 5, 10, 15,
                        10, 15, 1, 5, 15};
        EXPECT_REGION(combined(a, b, RASTER_RGN_XOR), RASTER_COMPLEXREGION, xor_);
        int32 diff[] = {0, 5, 1, 0, 10,
                        5, 10, 1, 0, 5};
        EXPECT_REGION(combined(a, b, RASTER_RGN_DIFF), RASTER_COMPLEXREGION, diff);
        int32 diff2[] = {5, 10, 1, 10, 15,
                         10, 15, 1, 5, 15};
        EXPECT_REGION(combined(b, a, RASTER_RGN_DIFF), RASTER_COMPLEXREGION, diff2);
        int32 copy[] = {0, 10, 1, 0, 10};
        EXPECT_REGION(combined(a, b, RASTER_RGN_COPY), RASTER_SIMPLEREGION, copy);
    }

    // Rectangles that share an edge: spans and bands are merged.
    void test_combineTouching()
    {
        cRasterRegion a = rectRgn(0, 0, 5, 5);
        cRasterRegion b = rectRgn(5, 0, 10, 5);
        int32 row[] = {0, 5, 1, 0, 10};
        EXPECT_REGION(combined(a, b, RASTER_RGN_OR), RASTER_SIMPLEREGION, row);
        EXPECT_REGION(combined(a, b, RASTER_RGN_XOR), RASTER_SIMPLEREGION, row);
        expectEmpty(__LINE__, combined(a, b, RASTER_RGN_AND));
        int32 left[] = {0, 5, 1, 0, 5};
        EXPECT_REGION(combined(a, b, RASTER_RGN_DIFF), RASTER_SIMPLEREGION, left);

        // Stacked rectangles: the two identical bands become one.
        cRasterRegion top = rectRgn(0, 0, 4, 4);
        cRasterRegion bottom = rectRgn(0, 4, 4, 8);
        int32 tall[] = {0, 8, 1, 0, 4};
        EXPECT_REGION(combined(top, bottom, RASTER_RGN_OR), RASTER_SIMPLEREGION, tall);
    }

    void test_combineDisjoint()
    {
        cRasterRegion a = rectRgn(0, 0, 2, 2);
        cRasterRegion b = rectRgn(5, 5, 7, 7);
        int32 or_[] = {0, 2, 1, 0, 2,
                       5, 7, 1, 5, 7};
        EXPECT_REGION(combined(a, b, RASTER_RGN_OR), RASTER_COMPLEXREGION, or_);
        EXPECT_REGION(combined(a, b, RASTER_RGN_XOR), RASTER_COMPLEXREGION, or_);
        expectEmpty(__LINE__, combined(a, b, RASTER_RGN_AND));
        int32 keep[] = {0, 2, 1, 0, 2};
        EXPECT_REGION(combined(a, b, RASTER_RGN_DIFF), RASTER_SIMPLEREGION, keep);
    }

    void test_combineNested()
    {
        cRasterRegion outer = rectRgn(0, 0, 10, 10);
        cRasterRegion inner = rectRgn(2, 2, 4, 4);
        int32 inner_[] = {2, 4, 1, 2, 4};
        EXPECT_REGION(combined(outer, inner, RASTER_RGN_AND), RASTER_SIMPLEREGION, inner_);
        // The union is the outer rectangle again: the rows 2..3 are merged.
        int32 outer_[] = {0, 10, 1, 0, 10};
        EXPECT_REGION(combined(outer, inner, RASTER_RGN_OR), RASTER_SIMPLEREGION, outer_);
        int32 frame[] = {0, 2, 1, 0, 10,
                         2, 4, 2, 0, 2, 4, 10,
                         4, 10, 1, 0, 10};
        EXPECT_REGION(combined(outer, inner, RASTER_RGN_DIFF), RASTER_COMPLEXREGION, frame);
        EXPECT_REGION(combined(outer, inner, RASTER_RGN_XOR), RASTER_COMPLEXREGION, frame);
        expectEmpty(__LINE__, combined(inner, outer, RASTER_RGN_DIFF));
        // Identical operands.
        expectEmpty(__LINE__, combined(outer, outer, RASTER_RGN_XOR));
        EXPECT_REGION(combined(outer, outer, RASTER_RGN_OR), RASTER_SIMPLEREGION, outer_);
    }

    // this may be one of the operands.
    void test_combineAlias()
    {
        cRasterRegion r = rectRgn(0, 0, 10, 10);
        cRasterRegion b = rectRgn(5, 5, 15, 15);
        // The first operand is this object.
        r.combine(r, b, RASTER_RGN_OR);
        int32 or_[] = {0, 5, 1, 0, 10,
                       5, 10, 1, 0, 15,
                       10, 15, 1, 5, 15};
        EXPECT_REGION(r, RASTER_COMPLEXREGION, or_);
        // Both operands are this object (AND leaves the square), then the
        // second operand is this object: b minus the square [0,10)^2.
        r = rectRgn(0, 0, 10, 10);
        r.combine(r, r, RASTER_RGN_AND);
        int32 same[] = {0, 10, 1, 0, 10};
        EXPECT_REGION(r, RASTER_SIMPLEREGION, same);
        r.combine(b, r, RASTER_RGN_DIFF);
        int32 rest[] = {5, 10, 1, 10, 15,
                        10, 15, 1, 5, 15};
        EXPECT_REGION(r, RASTER_COMPLEXREGION, rest);
    }

    void test_resultTypes()
    {
        // The Win32 values.
        TESTS_ASSERT_EQUAL(RASTER_REGION_ERROR, 0);
        TESTS_ASSERT_EQUAL(RASTER_NULLREGION, 1);
        TESTS_ASSERT_EQUAL(RASTER_SIMPLEREGION, 2);
        TESTS_ASSERT_EQUAL(RASTER_COMPLEXREGION, 3);
        TESTS_ASSERT_EQUAL(RASTER_RGN_AND, 1);
        TESTS_ASSERT_EQUAL(RASTER_RGN_OR, 2);
        TESTS_ASSERT_EQUAL(RASTER_RGN_XOR, 3);
        TESTS_ASSERT_EQUAL(RASTER_RGN_DIFF, 4);
        TESTS_ASSERT_EQUAL(RASTER_RGN_COPY, 5);
        TESTS_ASSERT_EQUAL(RASTER_ALTERNATE, 1);
        TESTS_ASSERT_EQUAL(RASTER_WINDING, 2);

        cRasterRegion r;
        TESTS_ASSERT(r.getType() == RASTER_NULLREGION);
        TESTS_ASSERT(r.isEmpty());
        // Empty rectangles (right <= left, bottom <= top) are NULLREGION.
        TESTS_ASSERT_EQUAL(r.setRect(0, 0, 0, 5), RASTER_NULLREGION);
        // Inverted coordinates are normalized (Win32).
        TESTS_ASSERT_EQUAL(r.setRect(5, 5, 3, 9), RASTER_SIMPLEREGION);
        TESTS_ASSERT(r.getBox() == cRasterRect(3, 5, 5, 9));
        TESTS_ASSERT_EQUAL(r.setRect(10, 10, 0, 0), RASTER_SIMPLEREGION);
        TESTS_ASSERT(r.getBox() == cRasterRect(0, 0, 10, 10));
        TESTS_ASSERT_EQUAL(r.setRect(5, 5, 5, 9), RASTER_NULLREGION);
        {
            cRasterRegion e1, e2;
            e1.setEllipse(0, 0, 6, 4);
            e2.setEllipse(6, 4, 0, 0);
            TESTS_ASSERT(e1.equals(e2));
        }
        TESTS_ASSERT_EQUAL(r.setRect(0, 0, 3, 3), RASTER_SIMPLEREGION);
        // Invalid operation codes and shapes are ERROR and leave an empty region.
        TESTS_ASSERT_EQUAL(r.combine(r, r, (RasterRegionOp)0), RASTER_REGION_ERROR);
        TESTS_ASSERT(r.isEmpty());
        TESTS_ASSERT_EQUAL(r.combine(r, r, (RasterRegionOp)6), RASTER_REGION_ERROR);
        TESTS_ASSERT_EQUAL(r.setRect(0, 0, 3, 3), RASTER_SIMPLEREGION);
        cRasterPoint two[2] = { cRasterPoint(0, 0), cRasterPoint(4, 4) };
        TESTS_ASSERT_EQUAL(r.setPolygon(two, 2, RASTER_ALTERNATE), RASTER_REGION_ERROR);
        TESTS_ASSERT(r.isEmpty());
        cRasterPoint tri[3] = { cRasterPoint(0, 0), cRasterPoint(4, 0), cRasterPoint(0, 4) };
        TESTS_ASSERT_EQUAL(r.setPolygon(tri, 3, (RasterPolyFillMode)0), RASTER_REGION_ERROR);
        TESTS_ASSERT_EQUAL(r.setEllipse(0, 0, RASTER_REGION_MAX_SHAPE + 1, 5), RASTER_REGION_ERROR);
        TESTS_ASSERT(r.isEmpty());
        TESTS_ASSERT_EQUAL(r.setEllipse(0, 0, 0, 5), RASTER_NULLREGION);
        TESTS_ASSERT_EQUAL(r.setRoundRect(3, 3, 3, 9, 2, 2), RASTER_NULLREGION);
        // Polygon extents beyond the shape limit are an error.
        cRasterPoint big[3] = { cRasterPoint(0, 0), cRasterPoint(10, 0), cRasterPoint(0, RASTER_REGION_MAX_SHAPE + 1) };
        TESTS_ASSERT_EQUAL(r.setPolygon(big, 3, RASTER_ALTERNATE), RASTER_REGION_ERROR);
        // Offset overflow: ERROR and the region is unchanged.
        r.setRect(0, 0, 10, 10);
        TESTS_ASSERT_EQUAL(r.offset(0x7ffffff6, 0), RASTER_REGION_ERROR);
        TESTS_ASSERT_EQUAL(r.offset(0, 0x7ffffff6), RASTER_REGION_ERROR);
        TESTS_ASSERT_EQUAL(r.offset(0, 0x7ffffff5), RASTER_SIMPLEREGION);
        TESTS_ASSERT_EQUAL(r.offset(0, -0x7ffffff5), RASTER_SIMPLEREGION);
        TESTS_ASSERT_EQUAL(r.offset(-11, 0), RASTER_SIMPLEREGION);
        TESTS_ASSERT_EQUAL(r.offset(-0x7ffffff6, 0), RASTER_REGION_ERROR);
        TESTS_ASSERT_EQUAL(r.offset(11, 0), RASTER_SIMPLEREGION);
        TESTS_ASSERT(r.getBox() == cRasterRect(0, 0, 10, 10));
        TESTS_ASSERT_EQUAL(r.offset(-5, -5), RASTER_SIMPLEREGION);
        TESTS_ASSERT(r.getBox() == cRasterRect(-5, -5, 5, 5));
        // A single rectangle from the rectangle structure.
        TESTS_ASSERT_EQUAL(r.setRect(cRasterRect(1, 1, 2, 2)), RASTER_SIMPLEREGION);
        TESTS_ASSERT(r.getBox() == cRasterRect(1, 1, 2, 2));
    }

    void test_offsetAndQueries()
    {
        cRasterRegion a = rectRgn(0, 0, 10, 10);
        cRasterRegion b = rectRgn(5, 5, 15, 15);
        cRasterRegion r = combined(a, b, RASTER_RGN_OR);
        TESTS_ASSERT(r.getBox() == cRasterRect(0, 0, 15, 15));
        TESTS_ASSERT_EQUAL(r.getBandCount(), 3u);
        TESTS_ASSERT_EQUAL(r.getRectCount(), 3u);
        TESTS_ASSERT(r.containsPoint(0, 0));
        TESTS_ASSERT(!r.containsPoint(10, 0));
        TESTS_ASSERT(r.containsPoint(14, 14));
        TESTS_ASSERT(!r.containsPoint(15, 14));
        TESTS_ASSERT(!r.containsPoint(0, 10));

        // Offset: every edge moves, the shape is kept.
        r.offset(-3, 4);
        int32 moved[] = {4, 9, 1, -3, 7,
                         9, 14, 1, -3, 12,
                         14, 19, 1, 2, 12};
        EXPECT_REGION(r, RASTER_COMPLEXREGION, moved);
        TESTS_ASSERT(r.getBox() == cRasterRect(-3, 4, 12, 19));

        // Rectangle tests: right and bottom edges are exclusive.
        cRasterRegion s = rectRgn(0, 0, 10, 10);
        TESTS_ASSERT(s.containsPoint(9, 9));
        TESTS_ASSERT(!s.containsPoint(10, 9));
        TESTS_ASSERT(!s.containsPoint(-1, 0));
        TESTS_ASSERT(!s.intersectsRect(cRasterRect(10, 0, 12, 5)));
        TESTS_ASSERT(s.intersectsRect(cRasterRect(9, 9, 12, 12)));
        TESTS_ASSERT(!s.intersectsRect(cRasterRect(-5, -5, 0, 0)));
        TESTS_ASSERT(!s.intersectsRect(cRasterRect(3, 3, 3, 8)));
        TESTS_ASSERT(!s.intersectsRect(cRasterRect()));

        // Equality is the same pixels, whatever the construction.
        cRasterRegion halves = combined(rectRgn(0, 0, 10, 5), rectRgn(0, 5, 10, 10), RASTER_RGN_OR);
        TESTS_ASSERT(halves.equals(s));
        TESTS_ASSERT(!halves.equals(r));
        TESTS_ASSERT(halves.getType() == RASTER_SIMPLEREGION);

        // Value semantics: a copy does not follow later changes.
        cRasterRegion copy = s;
        s.offset(5, 5);
        TESTS_ASSERT(copy.containsPoint(0, 0));
        TESTS_ASSERT(!s.containsPoint(0, 0));
        s.setEmpty();
        TESTS_ASSERT(s.getType() == RASTER_NULLREGION);
        TESTS_ASSERT(copy.containsPoint(5, 5));
    }

    // Hand grids: the centre of a pixel must be inside or on the ellipse.
    void test_ellipses()
    {
        cRasterRegion r;
        // 4 x 4: circle of radius 2. Rows 0 and 3 keep the two middle columns.
        r.setEllipse(0, 0, 4, 4);
        int32 e4[] = {0, 1, 1, 1, 3,
                      1, 3, 1, 0, 4,
                      3, 4, 1, 1, 3};
        EXPECT_REGION(r, RASTER_COMPLEXREGION, e4);
        // 6 x 6: circle of radius 3.
        r.setEllipse(0, 0, 6, 6);
        int32 e6[] = {0, 1, 1, 1, 5,
                      1, 5, 1, 0, 6,
                      5, 6, 1, 1, 5};
        EXPECT_REGION(r, RASTER_COMPLEXREGION, e6);
        // One pixel, and a 2 x 2 box (its four centres are inside).
        r.setEllipse(0, 0, 1, 1);
        int32 one[] = {0, 1, 1, 0, 1};
        EXPECT_REGION(r, RASTER_SIMPLEREGION, one);
        r.setEllipse(0, 0, 2, 2);
        int32 two[] = {0, 2, 1, 0, 2};
        EXPECT_REGION(r, RASTER_SIMPLEREGION, two);
        // Moved box: the same bands, shifted.
        r.setEllipse(10, 20, 14, 24);
        int32 moved[] = {20, 21, 1, 11, 13,
                         21, 23, 1, 10, 14,
                         23, 24, 1, 11, 13};
        EXPECT_REGION(r, RASTER_COMPLEXREGION, moved);
        // The model agrees on a set of sizes, odd and even.
        for (int32 w = 1; w <= 9; w++)
            for (int32 h = 1; h <= 9; h++)
            {
                cModel m;
                m.clear();
                for (int32 y = -2; y < h + 2; y++)
                    for (int32 x = -2; x < w + 2; x++)
                        m.set(x, y, refEllipse(x, y, 0, 0, w, h));
                cRasterRegion e;
                e.setEllipse(0, 0, w, h);
                checkAgainstModel(e, m, (uint32)(w * 100 + h));
            }
    }

    void test_roundRects()
    {
        cRasterRegion r;
        // 8 x 6 with 4 x 4 corners: the corner pixel (0, 0) of the corner
        // ellipse is outside, (1, 0) inside, so rows 0 and 5 start at column 1.
        r.setRoundRect(0, 0, 8, 6, 4, 4);
        int32 rr[] = {0, 1, 1, 1, 7,
                      1, 5, 1, 0, 8,
                      5, 6, 1, 1, 7};
        EXPECT_REGION(r, RASTER_COMPLEXREGION, rr);
        // Corner diameters of zero or one: a plain rectangle.
        r.setRoundRect(0, 0, 6, 6, 0, 0);
        int32 plain[] = {0, 6, 1, 0, 6};
        EXPECT_REGION(r, RASTER_SIMPLEREGION, plain);
        r.setRoundRect(0, 0, 6, 6, 1, 1);
        EXPECT_REGION(r, RASTER_SIMPLEREGION, plain);
        // Diameters equal to the box: the same as the ellipse.
        cRasterRegion e;
        e.setEllipse(0, 0, 6, 6);
        r.setRoundRect(0, 0, 6, 6, 6, 6);
        TESTS_ASSERT(r.equals(e));
        TESTS_ASSERT(r.isCanonical());
        // Diameters larger than the box are clamped.
        cRasterRegion big;
        big.setRoundRect(0, 0, 6, 6, 60, 60);
        TESTS_ASSERT(big.equals(e));
        // Model check on several boxes and diameters.
        for (int32 w = 1; w <= 9; w++)
            for (int32 h = 1; h <= 7; h++)
                for (int32 ew = 0; ew <= w + 1; ew += 2)
                    for (int32 eh = 0; eh <= h + 1; eh += 3)
                    {
                        cModel m;
                        m.clear();
                        for (int32 y = -2; y < h + 2; y++)
                            for (int32 x = -2; x < w + 2; x++)
                                m.set(x, y, refRoundRect(x, y, 0, 0, w, h, ew, eh));
                        cRasterRegion q;
                        q.setRoundRect(0, 0, w, h, ew, eh);
                        checkAgainstModel(q, m, (uint32)(w * 1000 + h * 100 + ew * 10 + eh));
                    }
    }

    void test_polygons()
    {
        cRasterRegion r;
        // Right triangle (0,0), (4,0), (0,4): the centres on the hypotenuse (a right/bottom
        // edge, exclusive) are outside, so a pixel is inside when x + y <= 2.
        cRasterPoint tri[3] = { cRasterPoint(0, 0), cRasterPoint(4, 0), cRasterPoint(0, 4) };
        int32 triangle[] = {0, 1, 1, 0, 3,
                            1, 2, 1, 0, 2,
                            2, 3, 1, 0, 1};
        TESTS_ASSERT_EQUAL(r.setPolygon(tri, 3, RASTER_ALTERNATE), RASTER_COMPLEXREGION);
        EXPECT_REGION(r, RASTER_COMPLEXREGION, triangle);
        TESTS_ASSERT_EQUAL(r.setPolygon(tri, 3, RASTER_WINDING), RASTER_COMPLEXREGION);
        EXPECT_REGION(r, RASTER_COMPLEXREGION, triangle);

        // A square, given with the points in either direction.
        cRasterPoint sq[4] = { cRasterPoint(0, 0), cRasterPoint(4, 0), cRasterPoint(4, 4), cRasterPoint(0, 4) };
        int32 square[] = {0, 4, 1, 0, 4};
        r.setPolygon(sq, 4, RASTER_ALTERNATE);
        EXPECT_REGION(r, RASTER_SIMPLEREGION, square);
        cRasterPoint sqr[4] = { cRasterPoint(0, 4), cRasterPoint(4, 4), cRasterPoint(4, 0), cRasterPoint(0, 0) };
        r.setPolygon(sqr, 4, RASTER_WINDING);
        EXPECT_REGION(r, RASTER_SIMPLEREGION, square);

        // The square listed twice, in the same direction: the two crossings of
        // each edge cancel in ALTERNATE (empty), add up in WINDING (the square).
        cRasterPoint twice[8] = { cRasterPoint(0, 0), cRasterPoint(4, 0), cRasterPoint(4, 4), cRasterPoint(0, 4),
                                  cRasterPoint(0, 0), cRasterPoint(4, 0), cRasterPoint(4, 4), cRasterPoint(0, 4) };
        r.setPolygon(twice, 8, RASTER_ALTERNATE);
        TESTS_ASSERT(r.getType() == RASTER_NULLREGION);
        r.setPolygon(twice, 8, RASTER_WINDING);
        EXPECT_REGION(r, RASTER_SIMPLEREGION, square);

        // L shape: the notch (2..4) x (2..4) is outside. Both modes agree.
        cRasterPoint ell[6] = { cRasterPoint(0, 0), cRasterPoint(4, 0), cRasterPoint(4, 2),
                                cRasterPoint(2, 2), cRasterPoint(2, 4), cRasterPoint(0, 4) };
        int32 lshape[] = {0, 2, 1, 0, 4,
                          2, 4, 1, 0, 2};
        r.setPolygon(ell, 6, RASTER_ALTERNATE);
        EXPECT_REGION(r, RASTER_COMPLEXREGION, lshape);
        r.setPolygon(ell, 6, RASTER_WINDING);
        EXPECT_REGION(r, RASTER_COMPLEXREGION, lshape);

        // Model check on the triangle and the L shape, both modes.
        cRasterPoint *polys[2] = { tri, ell };
        uint32 counts[2] = { 3, 6 };
        for (uint32 p = 0; p < 2; p++)
            for (int mode = 0; mode < 2; mode++)
            {
                cModel m;
                m.clear();
                for (int32 y = -2; y < 6; y++)
                    for (int32 x = -2; x < 6; x++)
                        m.set(x, y, refPolygon(x, y, polys[p], counts[p], mode == 1));
                cRasterRegion q;
                q.setPolygon(polys[p], counts[p], mode == 1 ? RASTER_WINDING : RASTER_ALTERNATE);
                checkAgainstModel(q, m, p * 10 + mode);
            }
    }

    /*
     * Randomized differential test. Each step builds a random shape, combines
     * it into the running region (sometimes with the region itself as the
     * first operand), and sometimes offsets the region. After every step the
     * region must match the per-pixel model and the surface clip list.
     */
    void test_randomDifferential()
    {
        uint32 seed = 20260;
        cRasterRegion r;
        cModel m;
        m.clear();
        for (uint32 step = 0; step < 400; step++)
        {
            cRasterRegion s;
            cModel sm;
            sm.clear();
            uint32 kind = nextRandom(seed) % 5;
            int32 l = (int32)(nextRandom(seed) % 26) - 12;
            int32 t = (int32)(nextRandom(seed) % 26) - 12;
            int32 w = (int32)(nextRandom(seed) % 15);
            int32 h = (int32)(nextRandom(seed) % 15);
            if (kind == 0)
            {
                s.setRect(l, t, l + w, t + h);
                for (int32 y = t; y < t + h; y++)
                    for (int32 x = l; x < l + w; x++)
                        sm.set(x, y, true);
            }
            else if (kind == 1)
            {
                s.setEllipse(l, t, l + w, t + h);
                for (int32 y = t - 1; y <= t + h; y++)
                    for (int32 x = l - 1; x <= l + w; x++)
                        sm.set(x, y, refEllipse(x, y, l, t, l + w, t + h));
            }
            else if (kind == 2)
            {
                int32 ew = (int32)(nextRandom(seed) % 16);
                int32 eh = (int32)(nextRandom(seed) % 16);
                s.setRoundRect(l, t, l + w, t + h, ew, eh);
                for (int32 y = t - 1; y <= t + h; y++)
                    for (int32 x = l - 1; x <= l + w; x++)
                        sm.set(x, y, refRoundRect(x, y, l, t, l + w, t + h, ew, eh));
            }
            else
            {
                uint32 n = 3 + nextRandom(seed) % 4;
                cRasterPoint pts[6];
                for (uint32 k = 0; k < n; k++)
                {
                    pts[k].x = (int32)(nextRandom(seed) % 32) - 12;
                    pts[k].y = (int32)(nextRandom(seed) % 32) - 12;
                }
                bool winding = (kind == 4);
                s.setPolygon(pts, n, winding ? RASTER_WINDING : RASTER_ALTERNATE);
                for (int32 y = -12; y < 21; y++)
                    for (int32 x = -12; x < 21; x++)
                        sm.set(x, y, refPolygon(x, y, pts, n, winding));
            }

            // Shapes of a degenerate size are empty in both models.
            checkAgainstModel(s, sm, step * 2);

            RasterRegionOp op = (RasterRegionOp)(1 + nextRandom(seed) % 5);
            if (nextRandom(seed) % 4 == 0)
            {
                // The region as its own first operand.
                r.combine(r, s, op);
            }
            else
            {
                cRasterRegion next;
                next.combine(r, s, op);
                r = next;
            }
            modelCombine(m, sm, op);
            checkAgainstModel(r, m, step * 2 + 1);

            // Offset, when the region stays inside the model grid.
            if (nextRandom(seed) % 3 == 0)
            {
                int32 dx = (int32)(nextRandom(seed) % 7) - 3;
                int32 dy = (int32)(nextRandom(seed) % 7) - 3;
                cRasterRect box = r.getBox();
                if (!r.isEmpty() && (box.left + dx >= -MODEL_ORIGIN + 1) && (box.right + dx <= MODEL_ORIGIN - 1) &&
                    (box.top + dy >= -MODEL_ORIGIN + 1) && (box.bottom + dy <= MODEL_ORIGIN - 1))
                {
                    r.offset(dx, dy);
                    modelOffset(m, dx, dy);
                    checkAgainstModel(r, m, step * 2 + 2);
                }
            }

            // The clip list of a surface draws exactly the region.
            cRasterSurface surface;
            surface.createOwned(MODEL_SIZE, MODEL_SIZE, cRasterFormat::makePalette(8));
            cArray<cRasterRect> clip = r.getRects();
            for (uint32 k = 0; k < clip.getSize(); k++)
                clip[k].offset(MODEL_ORIGIN, MODEL_ORIGIN);
            surface.setClipRects(clip.getBuffer(), clip.getSize());
            surface.fillRect(cRasterRect(0, 0, MODEL_SIZE, MODEL_SIZE), 1);
            for (int32 y = 0; y < MODEL_SIZE; y++)
                for (int32 x = 0; x < MODEL_SIZE; x++)
                {
                    pixelFormat p = 0;
                    TESTS_ASSERT(surface.peekPixel(x, y, p));
                    TESTS_ASSERT_EQUAL(p == 1, m.c[y][x] != 0);
                }
        }
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterRegion g_globalTestRasterRegion;
