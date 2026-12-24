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
 * test_rasterShape.cpp
 *
 * Tests of the shapes (rasterShape.h): hand-computed pixel grids for the
 * small cases of Rectangle, Ellipse, Arc, Chord, Pie, Polygon, PolyPolygon and
 * PolyBezier; the degenerate boxes (zero width, one pixel wide or high, inverted
 * coordinates); the NULL brush and
 * NULL pen rules; ROP2 fills drawn once per pixel (XOR, NOT), PS_INSIDEFRAME,
 * equal radials; the ellipse interior against cRasterRegion::setEllipse, and the
 * polygon fill against cRasterRegion::setPolygon / setPolyPolygon pixel by pixel;
 * the Bezier flattening. The expected grids are worked out from the rules of the shape functions
 * (coordinates are in the surface, rows are written top to
 * bottom, one digit per pixel).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterLine.h"
#include "Vision/raster/rasterRegion.h"
#include "Vision/raster/rasterShape.h"
#include "testUtils.h"
#include "tests.h"

// Compare every pixel of the surface with one digit per pixel of 'rows'.
static void expectRows(const cRasterSurface& s, const char* const* rows, uint32 height)
{
    TESTS_ASSERT(s.getHeight() == height);
    for (uint32 y = 0; y < height; y++)
    {
        for (uint32 x = 0; x < s.getWidth(); x++)
        {
            pixelFormat p = 0;
            TESTS_ASSERT(s.peekPixel((int32)x, (int32)y, p));
            TESTS_ASSERT(p == (pixelFormat)(rows[y][x] - '0'));
        }
    }
}

static void expectPixel(const cRasterSurface& s, int32 x, int32 y, pixelFormat value)
{
    pixelFormat p = 0;
    TESTS_ASSERT(s.peekPixel(x, y, p));
    TESTS_ASSERT(p == value);
}

// A 6x5 palette surface, all zero.
static void makeSurface(cRasterSurface& s, uint32 w = 6, uint32 h = 5)
{
    s.createOwned(w, h, cRasterFormat::makePalette(8));
}

// Rectangle with a 1-pixel cosmetic pen (pixel 2) and a brush (pixel 1).
static void test_rectangle()
{
    cRasterSurface s;
    makeSurface(s);
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    cRasterPen pen = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 2);
    cRasterShapeStyle st;
    st.brush = &brush;
    st.pen = &pen;

    // [1,4) x [1,4): the outline covers [1,3] x [1,3], the centre keeps the brush.
    rasterRectangle(s, st, 1, 1, 4, 4);
    static const char* const a[] = { "000000", "022200", "021200", "022200", "000000" };
    expectRows(s, a, 5);

    // Inverted coordinates are normalized.
    cRasterSurface t;
    makeSurface(t);
    rasterRectangle(t, st, 4, 4, 1, 1);
    expectRows(t, a, 5);

    // NULL brush: outline only, the centre stays 0.
    cRasterSurface u;
    makeSurface(u);
    cRasterShapeStyle outlineOnly = st;
    outlineOnly.brush = NULL;
    rasterRectangle(u, outlineOnly, 1, 1, 4, 4);
    static const char* const b[] = { "000000", "022200", "020200", "022200", "000000" };
    expectRows(u, b, 5);

    // NULL pen: fill only, one pixel smaller in width and height (Win32
    // Rectangle remarks). A PS_NULL pen is the same as no pen.
    cRasterSurface v;
    makeSurface(v);
    cRasterShapeStyle fillOnly = st;
    fillOnly.pen = NULL;
    rasterRectangle(v, fillOnly, 1, 1, 4, 4);
    static const char* const c[] = { "000000", "011000", "011000", "000000", "000000" };
    expectRows(v, c, 5);
    cRasterSurface vn;
    makeSurface(vn);
    cRasterPen nullPen = cRasterPen::makeCosmetic(RASTER_PS_NULL, 2);
    cRasterShapeStyle nullPenStyle = st;
    nullPenStyle.pen = &nullPen;
    rasterRectangle(vn, nullPenStyle, 1, 1, 4, 4);
    expectRows(vn, c, 5);

    // Zero width draws nothing; a box one pixel wide is a column of pen pixels.
    cRasterSurface w;
    makeSurface(w);
    rasterRectangle(w, st, 2, 1, 2, 4);
    static const char* const zero[] = { "000000", "000000", "000000", "000000", "000000" };
    expectRows(w, zero, 5);
    rasterRectangle(w, st, 2, 1, 3, 4);
    static const char* const col[] = { "000000", "002000", "002000", "002000", "000000" };
    expectRows(w, col, 5);

    // One pixel high: the row of pen pixels.
    cRasterSurface h;
    makeSurface(h);
    rasterRectangle(h, st, 1, 2, 4, 3);
    static const char* const row[] = { "000000", "000000", "022200", "000000", "000000" };
    expectRows(h, row, 5);

    // Both brush and pen NULL: nothing.
    cRasterSurface n;
    makeSurface(n);
    cRasterShapeStyle none;
    rasterRectangle(n, none, 0, 0, 5, 5);
    expectRows(n, zero, 5);
}

// The ROP2 applies to the fill and to the outline, and every pixel is drawn
// once: the interior excludes the outline pixels.
static void test_fillThenOutlineXor()
{
    cRasterSurface s;
    makeSurface(s);
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    cRasterPen pen = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 2);
    cRasterShapeStyle st;
    st.brush = &brush;
    st.pen = &pen;
    st.rop2 = RASTER_R2_XORPEN;
    rasterRectangle(s, st, 1, 1, 4, 4);
    // Outline pixels: 0 xor 2. The centre is only filled: 0 xor 1.
    static const char* const a[] = { "000000", "022200", "021200", "022200", "000000" };
    expectRows(s, a, 5);

    // Drawn twice, XOR restores the background (rubber-banding).
    rasterRectangle(s, st, 1, 1, 4, 4);
    static const char* const zero[] = { "000000", "000000", "000000", "000000", "000000" };
    expectRows(s, zero, 5);

    // R2_NOT inverts the whole rectangle, interior included (solid brush).
    cRasterSurface t;
    makeSurface(t);
    t.fillAll(5);
    cRasterShapeStyle inv = st;
    inv.rop2 = RASTER_R2_NOT;
    rasterRectangle(t, inv, 1, 1, 4, 4);
    for (int32 y = 0; y < 5; y++)
        for (int32 x = 0; x < 6; x++)
            expectPixel(t, x, y, ((x >= 1) && (x < 4) && (y >= 1) && (y < 4)) ? 250 : 5);

    // NULL pen with a ROP2: the brush alone, the smaller rectangle.
    cRasterSurface u;
    makeSurface(u);
    u.fillAll(5);
    inv.pen = NULL;
    rasterRectangle(u, inv, 1, 1, 4, 4);
    for (int32 y = 0; y < 5; y++)
        for (int32 x = 0; x < 6; x++)
            expectPixel(u, x, y, ((x >= 1) && (x < 3) && (y >= 1) && (y < 3)) ? 250 : 5);
}

// Every shape with a brush (1) and a pen (2) under R2_XORPEN on a zero surface:
// no pixel gets both (no 3), for cosmetic, dashed and wide pens. Drawing the
// shape twice restores the zero surface.
static void test_xorEachPixelOnce()
{
    cRasterPen pens[4] = {
        cRasterPen::makeCosmetic(RASTER_PS_SOLID, 2),
        cRasterPen::makeCosmetic(RASTER_PS_DASH, 2),
        cRasterPen::makeGeometric(RASTER_PS_SOLID | RASTER_PS_JOIN_MITER, 3, 2),
        cRasterPen::makeGeometric(RASTER_PS_SOLID, 4, 2) };
    cRasterPoint poly[5] = { cRasterPoint(3, 3), cRasterPoint(20, 5), cRasterPoint(8, 9),
                             cRasterPoint(22, 20), cRasterPoint(4, 18) };
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    for (uint32 p = 0; p < 4; p++)
    {
        for (uint32 shape = 0; shape < 7; shape++)
        {
            cRasterSurface s;
            s.createOwned(26, 26, cRasterFormat::makePalette(8));
            cRasterShapeStyle st;
            st.brush = &brush;
            st.pen = &pens[p];
            st.rop2 = RASTER_R2_XORPEN;
            for (uint32 pass = 0; pass < 2; pass++)
            {
                switch (shape)
                {
                case 0: rasterRectangle(s, st, 4, 5, 21, 19); break;
                case 1: rasterEllipse(s, st, 3, 4, 22, 21); break;
                case 2: rasterRoundRect(s, st, 3, 4, 22, 21, 9, 7); break;
                case 3: rasterChord(s, st, 3, 4, 22, 21, 22, 4, 3, 21); break;
                case 4: rasterPie(s, st, 3, 4, 22, 21, 22, 4, 3, 12); break;
                case 5: rasterPolygon(s, st, poly, 5, RASTER_WINDING); break;
                default: rasterPolygon(s, st, poly, 5, RASTER_ALTERNATE); break;
                }
                uint32 brushCount = 0;
                for (int32 y = 0; y < 26; y++)
                {
                    for (int32 x = 0; x < 26; x++)
                    {
                        pixelFormat v = 0;
                        TESTS_ASSERT(s.peekPixel(x, y, v));
                        if (pass == 0)
                        {
                            TESTS_ASSERT(v <= 2);
                            if (v == 1)
                                brushCount++;
                        }
                        else
                        {
                            TESTS_ASSERT(v == 0);
                        }
                    }
                }
                if (pass == 0)
                    TESTS_ASSERT(brushCount > 0);
            }
        }
    }
}

// PS_INSIDEFRAME with a wide pen: the outline of Rectangle and Ellipse stays
// inside the box and touches its four sides.
static void test_insideFrame()
{
    for (uint32 width = 2; width <= 5; width++)
    {
        cRasterPen pen = cRasterPen::makeGeometric(RASTER_PS_INSIDEFRAME | RASTER_PS_JOIN_MITER,
                                                   width, 2);
        cRasterShapeStyle st;
        st.pen = &pen;
        for (uint32 shape = 0; shape < 2; shape++)
        {
            cRasterSurface s;
            s.createOwned(24, 24, cRasterFormat::makePalette(8));
            if (shape == 0)
                rasterRectangle(s, st, 4, 5, 19, 20);
            else
                rasterEllipse(s, st, 4, 5, 19, 20);
            int32 minX = 99, minY = 99, maxX = -1, maxY = -1;
            for (int32 y = 0; y < 24; y++)
            {
                for (int32 x = 0; x < 24; x++)
                {
                    pixelFormat v = 0;
                    TESTS_ASSERT(s.peekPixel(x, y, v));
                    if (v == 0)
                        continue;
                    if (x < minX) minX = x;
                    if (y < minY) minY = y;
                    if (x > maxX) maxX = x;
                    if (y > maxY) maxY = y;
                }
            }
            TESTS_ASSERT((minX == 4) && (minY == 5) && (maxX == 18) && (maxY == 19));
        }
    }
}

// Equal radials: Chord and Pie draw the complete ellipse (filled); a radial
// in the same direction but at another distance is the same radial.
static void test_equalRadials()
{
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    cRasterPen pen = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 2);
    cRasterShapeStyle st;
    st.brush = &brush;
    st.pen = &pen;
    for (uint32 shape = 0; shape < 2; shape++)
    {
        cRasterSurface s;
        s.createOwned(12, 12, cRasterFormat::makePalette(8));
        if (shape == 0)
            rasterChord(s, st, 0, 0, 10, 10, 10, 5, 20, 5);
        else
            rasterPie(s, st, 0, 0, 10, 10, 10, 5, 20, 5);
        expectPixel(s, 2, 5, 1);        // interior, left of the centre
        expectPixel(s, 5, 2, 1);        // interior, above the centre
        expectPixel(s, 0, 5, 2);        // the ellipse outline, left
        expectPixel(s, 5, 0, 2);        // the ellipse outline, top
    }
    // Arc with radials in the same direction: the complete ring.
    cRasterSurface a;
    a.createOwned(12, 12, cRasterFormat::makePalette(8));
    cRasterShapeStyle penOnly;
    penOnly.pen = &pen;
    rasterArc(a, penOnly, 0, 0, 10, 10, 10, 5, 20, 5);
    expectPixel(a, 0, 5, 2);
    expectPixel(a, 5, 0, 2);
    expectPixel(a, 9, 5, 2);
    expectPixel(a, 5, 9, 2);
}

// RoundRect corner sizes are taken as absolute values.
static void test_roundRectNegativeCorner()
{
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    cRasterPen pen = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 2);
    cRasterShapeStyle st;
    st.brush = &brush;
    st.pen = &pen;
    cRasterSurface a;
    a.createOwned(16, 16, cRasterFormat::makePalette(8));
    rasterRoundRect(a, st, 1, 1, 15, 14, 6, 5);
    cRasterSurface b;
    b.createOwned(16, 16, cRasterFormat::makePalette(8));
    rasterRoundRect(b, st, 1, 1, 15, 14, -6, -5);
    expectPixel(a, 1, 1, 0);     // a rounded corner
    for (int32 y = 0; y < 16; y++)
    {
        for (int32 x = 0; x < 16; x++)
        {
            pixelFormat v = 0;
            TESTS_ASSERT(a.peekPixel(x, y, v));
            expectPixel(b, x, y, v);
        }
    }
}

// PolyPolygon argument validation: NULL counts, and a point total beyond 32
// bits, are refused without reading the points.
static void test_polyPolygonValidation()
{
    cRasterPoint pts[4] = { cRasterPoint(0, 0), cRasterPoint(3, 0),
                            cRasterPoint(3, 3), cRasterPoint(0, 3) };
    cRasterRegion region;
    TESTS_ASSERT(region.setPolyPolygon(pts, NULL, 1, RASTER_ALTERNATE) == RASTER_REGION_ERROR);
    uint32 counts[2] = { 0xFFFFFFFFU, 4 };
    TESTS_ASSERT(region.setPolyPolygon(pts, counts, 2, RASTER_ALTERNATE) == RASTER_REGION_ERROR);
    cRasterSurface s;
    makeSurface(s);
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    cRasterShapeStyle st;
    st.brush = &brush;
    rasterPolyPolygon(s, st, pts, counts, 2, RASTER_ALTERNATE);
    static const char* const zero[] = { "000000", "000000", "000000", "000000", "000000" };
    expectRows(s, zero, 5);
}

// Ellipse 4x4: the interior of the region is ".XX." / "XXXX" / "XXXX" / ".XX.".
static void test_ellipse()
{
    cRasterSurface s;
    makeSurface(s);
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    cRasterShapeStyle fill;
    fill.brush = &brush;
    rasterEllipse(s, fill, 0, 0, 4, 4);
    static const char* const a[] = { "011000", "111100", "111100", "011000", "000000" };
    expectRows(s, a, 5);

    // With a 1-pixel pen the outline is the ring of 8 boundary pixels.
    cRasterSurface t;
    makeSurface(t);
    cRasterPen pen = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 2);
    cRasterShapeStyle both = fill;
    both.pen = &pen;
    rasterEllipse(t, both, 0, 0, 4, 4);
    static const char* const b[] = { "022000", "211200", "211200", "022000", "000000" };
    expectRows(t, b, 5);
}

// The fill of Ellipse is exactly the interior of cRasterRegion::setEllipse for
// every box up to 9x9 (documented: Windows may differ by edge pixels).
static void test_ellipseMatchesRegion()
{
    for (int32 w = 1; w <= 9; w++)
    {
        for (int32 h = 1; h <= 9; h++)
        {
            cRasterSurface s;
            s.createOwned(12, 12, cRasterFormat::makePalette(8));
            cRasterBrush brush = cRasterBrush::makeSolid(1);
            cRasterShapeStyle fill;
            fill.brush = &brush;
            rasterEllipse(s, fill, 1, 2, 1 + w, 2 + h);

            cRasterRegion region;
            region.setEllipse(1, 2, 1 + w, 2 + h);
            for (int32 y = 0; y < 12; y++)
            {
                for (int32 x = 0; x < 12; x++)
                    expectPixel(s, x, y, region.containsPoint(x, y) ? 1 : 0);
            }
        }
    }
}

// Arc from the right radial (4,2) to the top-left radial (2,0), counterclockwise:
// the loop points from (3,2) through (3,1), (2,0) to the end (1,0), end excluded.
// Clockwise: (3,2), (2,3), (1,3), (0,2), (0,1), end (1,0) excluded.
// Equal radials: the complete ring of boundary pixels.
static void test_arc()
{
    cRasterSurface s;
    makeSurface(s);
    cRasterPen pen = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 2);
    cRasterShapeStyle st;
    st.pen = &pen;
    rasterArc(s, st, 0, 0, 4, 4, 4, 2, 2, 0);
    static const char* const ccw[] = { "002000", "000200", "000200", "000000", "000000" };
    expectRows(s, ccw, 5);

    cRasterSurface t;
    makeSurface(t);
    rasterArc(t, st, 0, 0, 4, 4, 4, 2, 2, 0, RASTER_AD_CLOCKWISE);
    static const char* const cw[] = { "000000", "200000", "200200", "022000", "000000" };
    expectRows(t, cw, 5);

    cRasterSurface u;
    makeSurface(u);
    rasterArc(u, st, 0, 0, 4, 4, 4, 2, 4, 2);
    static const char* const ring[] = { "022000", "200200", "200200", "022000", "000000" };
    expectRows(u, ring, 5);
}

// Chord: the arc (3,2), (3,1), (2,0), (1,0) closed by the chord back to (3,2).
// The chord outline pixels are (3,2), (3,1), (2,0), (1,0) and the chord (2,1).
static void test_chord()
{
    cRasterPen pen = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 2);
    cRasterShapeStyle st;
    st.pen = &pen;
    cRasterSurface t;
    makeSurface(t);
    rasterChord(t, st, 0, 0, 4, 4, 4, 2, 2, 0);
    static const char* const e2[] = { "022000", "002200", "000200", "000000", "000000" };
    expectRows(t, e2, 5);
}

// Pie: the outline starts and ends at the centre (2,2); the centre is a pen pixel.
static void test_pie()
{
    cRasterSurface s;
    makeSurface(s);
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    cRasterPen pen = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 2);
    cRasterShapeStyle st;
    st.brush = &brush;
    st.pen = &pen;
    rasterPie(s, st, 0, 0, 4, 4, 4, 2, 2, 0);
    expectPixel(s, 2, 2, 2);   // closure of the outline at the centre
    expectPixel(s, 3, 2, 2);   // start of the arc
    expectPixel(s, 3, 1, 2);
    expectPixel(s, 2, 0, 2);
    expectPixel(s, 0, 4 - 1, 0);   // outside the pie, below the box
    expectPixel(s, 5, 4, 0);
    expectPixel(s, 0, 3, 0);
}

// A rectangle polygon filled with the brush: [0,3) x [0,2).
static void test_polygonRectangle()
{
    cRasterSurface s;
    makeSurface(s);
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    cRasterShapeStyle st;
    st.brush = &brush;
    cRasterPoint pts[4] = { cRasterPoint(0, 0), cRasterPoint(3, 0),
                            cRasterPoint(3, 2), cRasterPoint(0, 2) };
    rasterPolygon(s, st, pts, 4);
    static const char* const a[] = { "111000", "111000", "000000", "000000", "000000" };
    expectRows(s, a, 5);
}

// Polygon fill and polygon region agree pixel by pixel, both fill modes, for a
// triangle and a self-intersecting pentagram-like polygon.
static void test_polygonMatchesRegion()
{
    cRasterPoint tri[3] = { cRasterPoint(0, 0), cRasterPoint(5, 1), cRasterPoint(1, 4) };
    cRasterPoint star[5] = { cRasterPoint(4, 0), cRasterPoint(7, 6), cRasterPoint(0, 2),
                             cRasterPoint(8, 2), cRasterPoint(1, 6) };
    for (uint32 mode = RASTER_ALTERNATE; mode <= RASTER_WINDING; mode++)
    {
        for (uint32 shape = 0; shape < 2; shape++)
        {
            const cRasterPoint* pts = (shape == 0) ? tri : star;
            uint32 count = (shape == 0) ? 3 : 5;
            cRasterSurface s;
            s.createOwned(9, 7, cRasterFormat::makePalette(8));
            cRasterBrush brush = cRasterBrush::makeSolid(1);
            cRasterShapeStyle st;
            st.brush = &brush;
            rasterPolygon(s, st, pts, count, (RasterPolyFillMode)mode);

            cRasterRegion region;
            region.setPolygon(pts, count, (RasterPolyFillMode)mode);
            for (int32 y = 0; y < 7; y++)
            {
                for (int32 x = 0; x < 9; x++)
                    expectPixel(s, x, y, region.containsPoint(x, y) ? 1 : 0);
            }
        }
    }
}

// Two overlapping squares of the same orientation: the overlap is 2 in the
// winding sense (filled with WINDING) and 0 in the parity sense (ALTERNATE).
static void test_polyPolygonModes()
{
    cRasterPoint pts[8] = {
        cRasterPoint(0, 0), cRasterPoint(3, 0), cRasterPoint(3, 3), cRasterPoint(0, 3),
        cRasterPoint(1, 1), cRasterPoint(4, 1), cRasterPoint(4, 4), cRasterPoint(1, 4) };
    uint32 counts[2] = { 4, 4 };
    cRasterBrush brush = cRasterBrush::makeSolid(1);
    cRasterShapeStyle st;
    st.brush = &brush;

    cRasterSurface alt;
    alt.createOwned(5, 5, cRasterFormat::makePalette(8));
    rasterPolyPolygon(alt, st, pts, counts, 2, RASTER_ALTERNATE);
    expectPixel(alt, 0, 0, 1);
    expectPixel(alt, 1, 1, 0);
    expectPixel(alt, 2, 2, 0);
    expectPixel(alt, 3, 3, 1);

    cRasterSurface wind;
    wind.createOwned(5, 5, cRasterFormat::makePalette(8));
    rasterPolyPolygon(wind, st, pts, counts, 2, RASTER_WINDING);
    expectPixel(wind, 0, 0, 1);
    expectPixel(wind, 1, 1, 1);
    expectPixel(wind, 2, 2, 1);
    expectPixel(wind, 3, 3, 1);

    // The PolyPolygon fill is the region of setPolyPolygon, pixel by pixel.
    cRasterRegion region;
    region.setPolyPolygon(pts, counts, 2, RASTER_WINDING);
    for (int32 y = 0; y < 5; y++)
    {
        for (int32 x = 0; x < 5; x++)
            expectPixel(wind, x, y, region.containsPoint(x, y) ? 1 : 0);
    }
}

// The flattening of a straight cubic is exact and hand-computable: the points
// are the parameter steps of the line 0..24, four segments of 6 pixels.
static void test_bezierFlatten()
{
    cArray<cRasterPoint> out;
    TESTS_ASSERT(rasterFlattenBezier(cRasterPoint(0, 0), cRasterPoint(8, 0),
                                     cRasterPoint(16, 0), cRasterPoint(24, 0), out));
    TESTS_ASSERT(out.getSize() == 4);
    TESTS_ASSERT(out[0].x == 6 && out[0].y == 0);
    TESTS_ASSERT(out[1].x == 12 && out[1].y == 0);
    TESTS_ASSERT(out[2].x == 18 && out[2].y == 0);
    TESTS_ASSERT(out[3].x == 24 && out[3].y == 0);

    // Deterministic: the same input gives the same points.
    cArray<cRasterPoint> first;
    TESTS_ASSERT(rasterFlattenBezier(cRasterPoint(3, 7), cRasterPoint(-9, 40),
                                     cRasterPoint(30, -12), cRasterPoint(11, 5), first));
    cArray<cRasterPoint> again;
    TESTS_ASSERT(rasterFlattenBezier(cRasterPoint(3, 7), cRasterPoint(-9, 40),
                                     cRasterPoint(30, -12), cRasterPoint(11, 5), again));
    TESTS_ASSERT(first.getSize() == again.getSize());
    for (uint32 k = 0; k < first.getSize(); k++)
    {
        TESTS_ASSERT(first[k].x == again[k].x);
        TESTS_ASSERT(first[k].y == again[k].y);
    }
    // Coordinates beyond the limit are refused.
    cArray<cRasterPoint> none;
    TESTS_ASSERT(!rasterFlattenBezier(cRasterPoint(0, 0), cRasterPoint(1 << 21, 0),
                                      cRasterPoint(0, 0), cRasterPoint(0, 0), none));
}

// PolyBezier draws the flattened curve; the last point is excluded (the line rule).
// PolyBezierTo starts at the current position and moves it to the end point.
static void test_polyBezier()
{
    cRasterSurface s;
    s.createOwned(26, 2, cRasterFormat::makePalette(8));
    cRasterPen pen = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 1);
    cRasterShapeStyle st;
    st.pen = &pen;
    cRasterPoint curve[4] = { cRasterPoint(0, 0), cRasterPoint(8, 0),
                              cRasterPoint(16, 0), cRasterPoint(24, 0) };
    rasterPolyBezier(s, st, curve, 4);
    for (int32 x = 0; x < 26; x++)
        expectPixel(s, x, 0, (x < 24) ? 1 : 0);
    expectPixel(s, 0, 1, 0);

    cRasterSurface t;
    t.createOwned(26, 2, cRasterFormat::makePalette(8));
    cRasterLineState state;
    state.moveTo(0, 0);
    cRasterPoint to[3] = { cRasterPoint(8, 0), cRasterPoint(16, 0), cRasterPoint(24, 0) };
    rasterPolyBezierTo(t, state, st, to, 3);
    TESTS_ASSERT(state.getX() == 24 && state.getY() == 0);
    for (int32 x = 0; x < 26; x++)
        expectPixel(t, x, 0, (x < 24) ? 1 : 0);
}

class cTestRasterShape : public cTestObject
{
public:
    virtual void test()
    {
        test_rectangle();
        test_fillThenOutlineXor();
        test_xorEachPixelOnce();
        test_insideFrame();
        test_equalRadials();
        test_roundRectNegativeCorner();
        test_polyPolygonValidation();
        test_ellipse();
        test_ellipseMatchesRegion();
        test_arc();
        test_chord();
        test_pie();
        test_polygonRectangle();
        test_polygonMatchesRegion();
        test_polyPolygonModes();
        test_bezierFlatten();
        test_polyBezier();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterShape g_globalTestRasterShape;
