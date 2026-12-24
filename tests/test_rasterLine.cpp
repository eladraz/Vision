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
 * test_rasterLine.cpp
 *
 * Tests of the lines (rasterLine.h): hand-computed pixel grids for the
 * octants, horizontal, vertical and diagonal lines, the single pixel and zero
 * length cases, the last pixel exclusion, the tie rule, the dash patterns across
 * polyline segments, the background of OPAQUE gaps, clipping against the surface
 * and against a clip list, and the XOR round trip. The expected grids are worked
 * out from the rules of the line functions, not taken from another implementation.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterLine.h"
#include "testUtils.h"
#include "tests.h"

// Print a surface as '#' (non zero) and '.' (zero), for the failure messages.
static void dumpSurface(const cRasterSurface& s)
{
    for (uint32 y = 0; y < s.getHeight(); y++)
    {
        for (uint32 x = 0; x < s.getWidth(); x++)
        {
            pixelFormat p = 0;
            s.peekPixel(x, y, p);
            cout << ((p != 0) ? '#' : '.');
        }
        cout << endl;
    }
}

// The surface equals the rows: '#' is a non zero pixel, '.' a zero pixel.
static void expectRows(const cRasterSurface& s, const char* const* rows, uint32 height)
{
    TESTS_ASSERT(s.getHeight() == height);
    for (uint32 y = 0; y < height; y++)
    {
        for (uint32 x = 0; x < s.getWidth(); x++)
        {
            pixelFormat p = 0;
            s.peekPixel(x, y, p);
            bool want = rows[y][x] == '#';
            if (want != (p != 0))
            {
                cout << endl << "grid mismatch at (" << x << ", " << y << ")" << endl;
                dumpSurface(s);
                TESTS_ASSERT(false);
            }
        }
    }
}

// Exactly the listed pixels are non zero (pts: x,y pairs).
static void expectPoints(const cRasterSurface& s, const int32* pts, uint32 count)
{
    uint32 nonZero = 0;
    for (uint32 y = 0; y < s.getHeight(); y++)
    {
        for (uint32 x = 0; x < s.getWidth(); x++)
        {
            pixelFormat p = 0;
            s.peekPixel(x, y, p);
            if (p != 0)
                nonZero++;
        }
    }
    if (nonZero != count)
    {
        cout << endl << "pixel count " << nonZero << " expected " << count << endl;
        dumpSurface(s);
        TESTS_ASSERT(false);
    }
    for (uint32 i = 0; i < count; i++)
    {
        pixelFormat p = 0;
        s.peekPixel(pts[2 * i], pts[2 * i + 1], p);
        if (p == 0)
        {
            cout << endl << "missing pixel (" << pts[2 * i] << ", " << pts[2 * i + 1] << ")" << endl;
            dumpSurface(s);
            TESTS_ASSERT(false);
        }
    }
}

// Exact pixel values, row major.
static void expectValues(const cRasterSurface& s, const pixelFormat* values)
{
    for (uint32 y = 0; y < s.getHeight(); y++)
    {
        for (uint32 x = 0; x < s.getWidth(); x++)
        {
            pixelFormat p = 0;
            s.peekPixel(x, y, p);
            if (p != values[y * s.getWidth() + x])
            {
                cout << endl << "value mismatch at (" << x << ", " << y << ") got "
                     << p << endl;
                dumpSurface(s);
                TESTS_ASSERT(false);
            }
        }
    }
}

// A solid pixel-1 cosmetic line from (x0,y0) to (x1,y1) on a fresh state.
static void solidLine(cRasterSurface& s, int32 x0, int32 y0, int32 x1, int32 y1)
{
    cRasterLineState st;
    st.moveTo(x0, y0);
    rasterLineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_SOLID, 1), x1, y1);
}

// Octants from (3,3) on a 7x7 surface: the target and the three pixels drawn
// (the start and the two intermediate pixels; the target is not drawn).
static void test_octants()
{
    static const int32 kCases[][8] =
    {
        // target     pixel 0    pixel 1    pixel 2
        { 6, 4,       3, 3,      4, 3,      5, 4 },
        { 6, 5,       3, 3,      4, 4,      5, 4 },
        { 6, 6,       3, 3,      4, 4,      5, 5 },
        { 5, 6,       3, 3,      4, 4,      4, 5 },
        { 3, 6,       3, 3,      3, 4,      3, 5 },
        { 1, 6,       3, 3,      2, 4,      2, 5 },
        { 0, 6,       3, 3,      2, 4,      1, 5 },
        { 0, 5,       3, 3,      2, 4,      1, 4 },
        { 0, 4,       3, 3,      2, 3,      1, 4 },
        { 0, 2,       3, 3,      2, 3,      1, 2 },
        { 0, 1,       3, 3,      2, 2,      1, 2 },
        { 0, 0,       3, 3,      2, 2,      1, 1 },
        { 1, 0,       3, 3,      2, 2,      2, 1 },
        { 3, 0,       3, 3,      3, 2,      3, 1 },
        { 5, 0,       3, 3,      4, 2,      4, 1 },
        { 6, 1,       3, 3,      4, 2,      5, 2 },
        { 6, 2,       3, 3,      4, 3,      5, 2 }
    };
    for (uint32 c = 0; c < sizeof(kCases) / sizeof(kCases[0]); c++)
    {
        cRasterSurface s;
        s.createOwned(7, 7, cRasterFormat::makePalette(8));
        solidLine(s, 3, 3, kCases[c][0], kCases[c][1]);
        expectPoints(s, &kCases[c][2], 3);
    }
}

// Horizontal, vertical, diagonal, the last pixel exclusion, the single pixel and
// the zero length line.
static void test_axisAndSingle()
{
    {
        cRasterSurface s;
        s.createOwned(7, 5, cRasterFormat::makePalette(8));
        solidLine(s, 1, 2, 5, 2);
        static const char* const rows[] = { ".......", ".......", ".####..", ".......", "......." };
        expectRows(s, rows, 5);
    }
    {
        cRasterSurface s;
        s.createOwned(5, 5, cRasterFormat::makePalette(8));
        solidLine(s, 2, 0, 2, 4);
        static const char* const rows[] = { "..#..", "..#..", "..#..", "..#..", "....." };
        expectRows(s, rows, 5);
    }
    {
        cRasterSurface s;
        s.createOwned(4, 4, cRasterFormat::makePalette(8));
        solidLine(s, 0, 0, 3, 3);
        static const char* const rows[] = { "#...", ".#..", "..#.", "...." };
        expectRows(s, rows, 4);
    }
    {
        // Right to left and bottom to top (every step is exact)
        cRasterSurface s;
        s.createOwned(4, 4, cRasterFormat::makePalette(8));
        solidLine(s, 3, 3, 0, 0);
        // Reverse diagonal: the start (3,3) and the steps (2,2), (1,1)
        static const char* const rows[] = { "....", ".#..", "..#.", "...#" };
        expectRows(s, rows, 4);
    }
    {
        // Last pixel excluded: (0,0)-(3,0) draws x = 0..2 only
        cRasterSurface s;
        s.createOwned(4, 1, cRasterFormat::makePalette(8));
        solidLine(s, 0, 0, 3, 0);
        static const char* const rows[] = { "###." };
        expectRows(s, rows, 1);
    }
    {
        // Single pixel: the one step line draws its start
        cRasterSurface s;
        s.createOwned(4, 4, cRasterFormat::makePalette(8));
        solidLine(s, 2, 2, 3, 2);
        static const char* const rows[] = { "....", "....", "..#.", "...." };
        expectRows(s, rows, 4);
    }
    {
        // Zero length: nothing, but the position moves to the end
        cRasterSurface s;
        s.createOwned(3, 3, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(1, 1);
        rasterLineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_SOLID, 1), 1, 1);
        static const char* const rows[] = { "...", "...", "..." };
        expectRows(s, rows, 3);
        TESTS_ASSERT(st.getX() == 1 && st.getY() == 1);
    }
}

// The tie rule (the GIQ table of the Windows DDK "Cosmetic Lines"):
// an exact half step lights the top pixel of an x-major line and the left
// pixel of a y-major line, whatever the direction. The forward and the reverse
// line therefore share their interior pixels and differ only at the ends (the
// start is drawn, the end is not).
static void test_ties()
{
    {
        // (0,0) -> (4,2): i=1 (y 0.5 -> 0), i=2 (1.0), i=3 (1.5 -> 1)
        cRasterSurface s;
        s.createOwned(5, 3, cRasterFormat::makePalette(8));
        solidLine(s, 0, 0, 4, 2);
        static const char* const rows[] = { "##...", "..##.", "....." };
        expectRows(s, rows, 3);
    }
    {
        // (4,2) -> (0,0): i=1 (x=3, y 1.5 -> 1), i=2 (x=2, 1.0), i=3 (x=1, 0.5 -> 0)
        cRasterSurface s;
        s.createOwned(5, 3, cRasterFormat::makePalette(8));
        solidLine(s, 4, 2, 0, 0);
        static const char* const rows[] = { ".#...", "..##.", "....#" };
        expectRows(s, rows, 3);
    }
    {
        // (0,2) -> (4,0), rising: y 1.5 -> 1 at x=1, 0.5 -> 0 at x=3
        cRasterSurface s;
        s.createOwned(5, 3, cRasterFormat::makePalette(8));
        solidLine(s, 0, 2, 4, 0);
        static const char* const rows[] = { "...#.", ".##..", "#...." };
        expectRows(s, rows, 3);
    }
    {
        // y-major (0,0) -> (2,4): x 0.5 -> 0 at y=1, 1.5 -> 1 at y=3
        cRasterSurface s;
        s.createOwned(3, 5, cRasterFormat::makePalette(8));
        solidLine(s, 0, 0, 2, 4);
        static const char* const rows[] = { "#..", "#..", ".#.", ".#.", "..." };
        expectRows(s, rows, 5);
    }
    {
        // y-major reversed (2,4) -> (0,0): the same interior, the other end
        cRasterSurface s;
        s.createOwned(3, 5, cRasterFormat::makePalette(8));
        solidLine(s, 2, 4, 0, 0);
        static const char* const rows[] = { "...", "#..", ".#.", ".#.", "..#" };
        expectRows(s, rows, 5);
    }
}

// Styled cosmetic pens: the runs of the pattern on one line and across the
// segments of a polyline (the phase continues), TRANSPARENT and OPAQUE gaps.
static void test_styles()
{
    {
        // PS_DASH on a line of 30 pixels: 18 on, 6 off, 6 on (the end excluded)
        cRasterSurface s;
        s.createOwned(31, 1, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(0, 0);
        rasterLineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_DASH, 1), 30, 0);
        static const char* const rows[] = { "##################......######." };
        expectRows(s, rows, 1);
    }
    {
        // The same dash line in two segments: the second one continues the phase
        cRasterSurface s;
        s.createOwned(31, 1, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(0, 0);
        cRasterPoint pts[2] = { cRasterPoint(10, 0), cRasterPoint(30, 0) };
        rasterPolylineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_DASH, 1), pts, 2);
        static const char* const rows[] = { "##################......######." };
        expectRows(s, rows, 1);
    }
    {
        // PS_DOT: 3 on, 3 off. Segment 2 starts at phase 4 (4 pixels were drawn)
        cRasterSurface s;
        s.createOwned(9, 1, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(0, 0);
        cRasterPoint pts[2] = { cRasterPoint(4, 0), cRasterPoint(8, 0) };
        rasterPolylineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_DOT, 1), pts, 2);
        static const char* const rows[] = { "###...##." };
        expectRows(s, rows, 1);
        TESTS_ASSERT(st.getX() == 8 && st.getY() == 0);
    }
    {
        // The same dots with an OPAQUE background 2: the gaps are 2, the end is 0
        cRasterSurface s;
        s.createOwned(9, 1, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.setBackground(RASTER_OPAQUE, 2);
        st.moveTo(0, 0);
        cRasterPoint pts[2] = { cRasterPoint(4, 0), cRasterPoint(8, 0) };
        rasterPolylineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_DOT, 1), pts, 2);
        static const pixelFormat values[] = { 1, 1, 1, 2, 2, 2, 1, 1, 0 };
        expectValues(s, values);
    }
    {
        // Per call restart: a second LineTo starts its pattern at phase 0
        cRasterSurface s;
        s.createOwned(7, 1, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(0, 0);
        rasterLineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_DOT, 1), 3, 0);
        rasterLineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_DOT, 1), 6, 0);
        static const char* const rows[] = { "######." };
        expectRows(s, rows, 1);
    }
    {
        // PS_ALTERNATE across two segments: 1 on, 1 off (the phase 1 after 3 pixels)
        cRasterSurface s;
        s.createOwned(7, 1, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(0, 0);
        cRasterPoint pts[2] = { cRasterPoint(3, 0), cRasterPoint(6, 0) };
        rasterPolylineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_ALTERNATE, 1), pts, 2);
        static const char* const rows[] = { "#.#.#.." };
        expectRows(s, rows, 1);
    }
    {
        // PS_DASHDOT: 9 on, 6 off, 3 on, 6 off; PS_DASHDOTDOT: 9, 3, 3, 3, 3, 3
        cRasterSurface s;
        s.createOwned(25, 1, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(0, 0);
        rasterLineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_DASHDOT, 1), 24, 0);
        static const char* const rows[] = { "#########......###......." };
        expectRows(s, rows, 1);
    }
    {
        cRasterSurface s;
        s.createOwned(25, 1, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(0, 0);
        rasterLineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_DASHDOTDOT, 1), 24, 0);
        static const char* const rows[] = { "#########...###...###...." };
        expectRows(s, rows, 1);
    }
    {
        // PS_NULL draws nothing and moves the position
        cRasterSurface s;
        s.createOwned(5, 5, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(0, 0);
        rasterLineTo(s, st, cRasterPen::makeCosmetic(RASTER_PS_NULL, 1), 4, 4);
        static const char* const rows[] = { ".....", ".....", ".....", ".....", "....." };
        expectRows(s, rows, 5);
        TESTS_ASSERT(st.getX() == 4 && st.getY() == 4);
    }
    {
        // Polyline neither uses nor moves the current position (Win32 rule);
        // count 1 draws nothing
        cRasterSurface s;
        s.createOwned(5, 1, cRasterFormat::makePalette(8));
        cRasterLineState st;
        st.moveTo(3, 7);
        cRasterPoint pts[2] = { cRasterPoint(0, 0), cRasterPoint(4, 0) };
        rasterPolyline(s, st, cRasterPen::makeCosmetic(RASTER_PS_SOLID, 1), pts, 1);
        TESTS_ASSERT(st.getX() == 3 && st.getY() == 7);
        rasterPolyline(s, st, cRasterPen::makeCosmetic(RASTER_PS_SOLID, 1), pts, 2);
        static const char* const rows[] = { "####." };
        expectRows(s, rows, 1);
        TESTS_ASSERT(st.getX() == 3 && st.getY() == 7);
    }
}

// Lines that leave the surface are the same as the crop of a larger surface on
// which the same lines are drawn unclipped (offset so that they fit).
static void drawCase(cRasterSurface& s, uint32 style, const int32* pts, uint32 count,
                     int32 ox, int32 oy)
{
    cRasterLineState st;
    st.setBackground(RASTER_OPAQUE, 2);
    TESTS_ASSERT(count <= 8);
    cRasterPoint p[8];
    for (uint32 i = 0; i < count; i++)
        p[i] = cRasterPoint(pts[2 * i] + ox, pts[2 * i + 1] + oy);
    rasterPolyline(s, st, cRasterPen::makeCosmetic(style, 1), p, count);
}

static void test_clipping()
{
    static const int32 kLines[][10] =
    {
        { 5, 2, -7, 2, 9, -3, 0, 0, 0, 0 },     // mixed, partly outside both ends
        { 1, 1, -3, -9, 12, 11, 0, 0, 0, 0 },   // steep diagonal
        { 2, 2, 6, -20, -20, 6, 0, 0, 0, 0 },   // reversed slope
        { 2, 2, 2, -6, 2, 9, 0, 0, 0, 0 },      // vertical
        { 3, 3, 15, 1, 3, 3, 0, 0, 0, 0 }       // there and back
    };
    static const uint32 kStyles[] = { RASTER_PS_SOLID, RASTER_PS_DASH, RASTER_PS_DOT,
                                      RASTER_PS_DASHDOT, RASTER_PS_ALTERNATE };
    for (uint32 l = 0; l < sizeof(kLines) / sizeof(kLines[0]); l++)
    {
        for (uint32 st = 0; st < sizeof(kStyles) / sizeof(kStyles[0]); st++)
        {
            cRasterSurface tiny, big;
            tiny.createOwned(5, 5, cRasterFormat::makePalette(8));
            big.createOwned(41, 41, cRasterFormat::makePalette(8));
            drawCase(tiny, kStyles[st], kLines[l], 3, 0, 0);
            drawCase(big, kStyles[st], kLines[l], 3, 20, 20);
            for (uint32 y = 0; y < 5; y++)
            {
                for (uint32 x = 0; x < 5; x++)
                {
                    pixelFormat a = 0, b = 0;
                    tiny.peekPixel(x, y, a);
                    big.peekPixel(x + 20, y + 20, b);
                    TESTS_ASSERT(a == b);
                }
            }
        }
    }
    // A line far outside the 32 bit range of the walk: the diagonal of 5x5
    cRasterSurface s;
    s.createOwned(5, 5, cRasterFormat::makePalette(8));
    solidLine(s, -100000, -100000, 100000, 100000);
    static const char* const rows[] = { "#....", ".#...", "..#..", "...#.", "....#" };
    expectRows(s, rows, 5);

    // The full int32 range: 2^32 - 1 steps, no overflow in the walk
    {
        cRasterSurface t;
        t.createOwned(5, 5, cRasterFormat::makePalette(8));
        solidLine(t, (int32)0x80000000, (int32)0x80000000, 0x7FFFFFFF, 0x7FFFFFFF);
        expectRows(t, rows, 5);
    }
    {
        // Shallow: at x = 0..4 the exact y is 2 + a tiny fraction
        cRasterSurface t;
        t.createOwned(5, 5, cRasterFormat::makePalette(8));
        solidLine(t, (int32)0x80000000, 0, 0x7FFFFFFF, 4);
        static const char* const flat[] = { ".....", ".....", "#####", ".....", "....." };
        expectRows(t, flat, 5);
    }
}

// Clip list: the result is the unclipped drawing, with every pixel outside the
// clip rectangles left at zero.
static void test_clipList()
{
    cRasterRect clip[2] = { cRasterRect(1, 1, 4, 5), cRasterRect(6, 0, 9, 3) };
    cRasterSurface clipped, open;
    clipped.createOwned(9, 6, cRasterFormat::makePalette(8));
    open.createOwned(9, 6, cRasterFormat::makePalette(8));
    clipped.setClipRects(clip, 2);

    cRasterPoint p[4] = { cRasterPoint(0, 0), cRasterPoint(8, 5), cRasterPoint(8, 0), cRasterPoint(0, 5) };
    cRasterLineState st1, st2;
    rasterPolyline(clipped, st1, cRasterPen::makeCosmetic(RASTER_PS_SOLID, 1), p, 4);
    rasterPolyline(open, st2, cRasterPen::makeCosmetic(RASTER_PS_SOLID, 1), p, 4);

    for (uint32 y = 0; y < 6; y++)
    {
        for (uint32 x = 0; x < 9; x++)
        {
            bool inside = clip[0].contains((int32)x, (int32)y) || clip[1].contains((int32)x, (int32)y);
            pixelFormat a = 0, b = 0;
            clipped.peekPixel(x, y, a);
            open.peekPixel(x, y, b);
            TESTS_ASSERT(a == (inside ? b : 0));
        }
    }
}

// R2_XORPEN drawn twice restores the surface (every pixel is XORed twice).
static void test_xorRoundTrip()
{
    cRasterSurface s;
    s.createOwned(9, 7, cRasterFormat::makePalette(8));
    for (uint32 y = 0; y < 7; y++)
        for (uint32 x = 0; x < 9; x++)
            s.pokePixel(x, y, (x * 29 + y * 17 + 5) & 0xFF);

    cRasterPoint p[3] = { cRasterPoint(-2, 1), cRasterPoint(10, 5), cRasterPoint(3, -4) };
    cRasterPen dash = cRasterPen::makeCosmetic(RASTER_PS_DASH, 0x5A);
    cRasterPen solid = cRasterPen::makeCosmetic(RASTER_PS_SOLID, 0x5A);

    // Copy of the start values
    uint8 before[9 * 7];
    for (uint32 y = 0; y < 7; y++)
        for (uint32 x = 0; x < 9; x++)
        {
            pixelFormat v = 0;
            s.peekPixel(x, y, v);
            before[y * 9 + x] = (uint8)v;
        }

    for (uint32 pass = 0; pass < 2; pass++)
    {
        cRasterLineState st;
        st.setBackground(RASTER_OPAQUE, 0x33);
        rasterPolyline(s, st, dash, p, 3, RASTER_R2_XORPEN);
        rasterPolyline(s, st, solid, p, 2, RASTER_R2_XORPEN);
        if (pass == 0)
        {
            // After one pass the surface differs from the start
            bool changed = false;
            for (uint32 y = 0; y < 7; y++)
                for (uint32 x = 0; x < 9; x++)
                {
                    pixelFormat v = 0;
                    s.peekPixel(x, y, v);
                    if (v != before[y * 9 + x])
                        changed = true;
                }
            TESTS_ASSERT(changed);
        }
    }
    for (uint32 y = 0; y < 7; y++)
        for (uint32 x = 0; x < 9; x++)
        {
            pixelFormat v = 0;
            s.peekPixel(x, y, v);
            TESTS_ASSERT(v == before[y * 9 + x]);
        }
}

// Wide geometric pens (rasterStroke.cpp): the expected grids are the coverage of
// the pieces with the half open sampling of the stroke rules.

static const uint32 kGeoFlatMiter  = RASTER_PS_GEOMETRIC | RASTER_PS_ENDCAP_FLAT | RASTER_PS_JOIN_MITER;
static const uint32 kGeoSquareMiter = RASTER_PS_GEOMETRIC | RASTER_PS_ENDCAP_SQUARE | RASTER_PS_JOIN_MITER;
static const uint32 kGeoRoundRound = RASTER_PS_GEOMETRIC | RASTER_PS_ENDCAP_ROUND | RASTER_PS_JOIN_ROUND;
static const uint32 kGeoFlatBevel = RASTER_PS_GEOMETRIC | RASTER_PS_ENDCAP_FLAT | RASTER_PS_JOIN_BEVEL;

// Draw the polyline (pts: x,y pairs, count points) with the pen, offset (ox, oy)
static void drawWide(cRasterSurface& s, const cRasterPen& pen, const int32* pts,
                     uint32 count, int32 ox, int32 oy, uint32 rop2 = RASTER_R2_COPYPEN)
{
    TESTS_ASSERT(count <= 8);
    cRasterPoint p[8];
    for (uint32 i = 0; i < count; i++)
        p[i] = cRasterPoint(pts[2 * i] + ox, pts[2 * i + 1] + oy);
    cRasterLineState st;
    rasterPolyline(s, st, pen, p, count, rop2);
}

static void test_wideCaps()
{
    static const int32 kLine[] = { 1, 2, 5, 2 };
    static const int32 kLine4[] = { 2, 2, 6, 2 };
    static const int32 kVert[] = { 2, 1, 2, 4 };
    {
        // Flat ends: rows 1..3, columns 1..4 (the end column 5 is excluded)
        cRasterSurface s;
        s.createOwned(7, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoFlatMiter, 3, 1), kLine, 2, 0, 0);
        static const char* const rows[] = { ".......", ".####..", ".####..", ".####..", "......." };
        expectRows(s, rows, 5);
    }
    {
        // Square ends extend by half the width: columns 0..6
        cRasterSurface s;
        s.createOwned(7, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoSquareMiter, 3, 1), kLine, 2, 0, 0);
        static const char* const rows[] = { ".......", "#######", "#######", "#######", "......." };
        expectRows(s, rows, 5);
    }
    {
        // Round ends of width 4 (discs of radius 2 at (2,2) and (6,2))
        cRasterSurface s;
        s.createOwned(9, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoRoundRound, 4, 1), kLine4, 2, 0, 0);
        static const char* const rows[] = { "..#####..", ".#######.", "#########", ".#######.", "..#...#.." };
        expectRows(s, rows, 5);
    }
    {
        // Flat ends of width 4: rows 0..3, columns 2..5
        cRasterSurface s;
        s.createOwned(9, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoFlatMiter, 4, 1), kLine4, 2, 0, 0);
        static const char* const rows[] = { "..####...", "..####...", "..####...", "..####...", "........." };
        expectRows(s, rows, 5);
    }
    {
        // Vertical width 2, flat: columns 1..2, rows 1..3
        cRasterSurface s;
        s.createOwned(5, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoFlatBevel, 2, 1), kVert, 2, 0, 0);
        static const char* const rows[] = { ".....", ".##..", ".##..", ".##..", "....." };
        expectRows(s, rows, 5);
    }
    {
        // Vertical width 2, square ends: the extension adds row 0 and row 4
        cRasterSurface s;
        s.createOwned(5, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoSquareMiter, 2, 1), kVert, 2, 0, 0);
        static const char* const rows[] = { ".##..", ".##..", ".##..", ".##..", ".##.." };
        expectRows(s, rows, 5);
    }
    {
        // Vertical width 2, round ends: discs add (2,0), (1,4), (3,4) and (3,1)
        cRasterSurface s;
        s.createOwned(5, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoRoundRound, 2, 1), kVert, 2, 0, 0);
        static const char* const rows[] = { "..#..", ".###.", ".##..", ".##..", ".###." };
        expectRows(s, rows, 5);
    }
}

static void test_wideJoins()
{
    // (1,1) -> (5,1) -> (5,5), width 3: a right angle, the outer corner is (6.5,-0.5)
    static const int32 kCorner[] = { 1, 1, 5, 1, 5, 5 };
    static const char* const miterRows[] = { ".######", ".######", ".######", "....###", "....###" };
    static const char* const bevelRows[] = { ".#####.", ".######", ".######", "....###", "....###" };
    {
        cRasterSurface s;
        s.createOwned(7, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoFlatMiter, 3, 1, 10.0f), kCorner, 3, 0, 0);
        expectRows(s, miterRows, 5);
    }
    {
        // The bevel cuts the corner
        cRasterSurface s;
        s.createOwned(7, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoFlatBevel, 3, 1), kCorner, 3, 0, 0);
        expectRows(s, bevelRows, 5);
    }
    {
        // A round join of width 3 covers the same corner pixels as the miter
        cRasterSurface s;
        s.createOwned(7, 5, cRasterFormat::makePalette(8));
        uint32 style = RASTER_PS_GEOMETRIC | RASTER_PS_ENDCAP_FLAT | RASTER_PS_JOIN_ROUND;
        drawWide(s, cRasterPen::makeGeometric(style, 3, 1), kCorner, 3, 0, 0);
        expectRows(s, miterRows, 5);
    }
    {
        // A miter longer than the limit (1.0 < sqrt 2) becomes a bevel
        cRasterSurface s;
        s.createOwned(7, 5, cRasterFormat::makePalette(8));
        drawWide(s, cRasterPen::makeGeometric(kGeoFlatMiter, 3, 1, 1.0f), kCorner, 3, 0, 0);
        expectRows(s, bevelRows, 5);
    }
}

static void test_wideNullAndXor()
{
    {
        // PS_GEOMETRIC | PS_NULL draws nothing
        cRasterSurface s;
        s.createOwned(5, 5, cRasterFormat::makePalette(8));
        static const int32 kLine[] = { 0, 0, 4, 4 };
        drawWide(s, cRasterPen::makeGeometric(RASTER_PS_GEOMETRIC | RASTER_PS_NULL, 3, 1), kLine, 2, 0, 0);
        static const char* const rows[] = { ".....", ".....", ".....", ".....", "....." };
        expectRows(s, rows, 5);
    }
    {
        // A zero length wide line draws nothing
        cRasterSurface s;
        s.createOwned(5, 5, cRasterFormat::makePalette(8));
        static const int32 kPoint[] = { 2, 2, 2, 2 };
        drawWide(s, cRasterPen::makeGeometric(kGeoSquareMiter, 3, 1), kPoint, 2, 0, 0);
        static const char* const rows[] = { ".....", ".....", ".....", ".....", "....." };
        expectRows(s, rows, 5);
    }
    {
        // Overlapping pieces: XOR once per pixel, twice restores the surface
        cRasterSurface s;
        s.createOwned(9, 7, cRasterFormat::makePalette(8));
        for (uint32 y = 0; y < 7; y++)
            for (uint32 x = 0; x < 9; x++)
                s.pokePixel(x, y, (x * 13 + y * 7 + 1) & 0xFF);
        static const int32 kZig[] = { 0, 0, 6, 5, 2, 6, 8, 1 };
        cRasterPen pen = cRasterPen::makeGeometric(kGeoRoundRound, 4, 0x5A, 10.0f);
        uint8 before[9 * 7];
        for (uint32 i = 0; i < 9 * 7; i++)
        {
            pixelFormat v = 0;
            s.peekPixel(i % 9, i / 9, v);
            before[i] = (uint8)v;
        }
        drawWide(s, pen, kZig, 4, 0, 0, RASTER_R2_XORPEN);
        drawWide(s, pen, kZig, 4, 0, 0, RASTER_R2_XORPEN);
        for (uint32 i = 0; i < 9 * 7; i++)
        {
            pixelFormat v = 0;
            s.peekPixel(i % 9, i / 9, v);
            TESTS_ASSERT(v == before[i]);
        }
    }
    {
        // One XOR of the overlapping pieces toggles each pixel exactly once: on
        // a zero surface it equals the COPYPEN drawing (no joint is toggled back)
        cRasterSurface x, c;
        x.createOwned(9, 7, cRasterFormat::makePalette(8));
        c.createOwned(9, 7, cRasterFormat::makePalette(8));
        static const int32 kZig[] = { 0, 0, 6, 5, 2, 6, 8, 1 };
        cRasterPen pen = cRasterPen::makeGeometric(kGeoRoundRound, 4, 0x5A, 10.0f);
        drawWide(x, pen, kZig, 4, 0, 0, RASTER_R2_XORPEN);
        drawWide(c, pen, kZig, 4, 0, 0, RASTER_R2_COPYPEN);
        uint32 covered = 0;
        for (uint32 i = 0; i < 9 * 7; i++)
        {
            pixelFormat a = 0, b = 0;
            x.peekPixel(i % 9, i / 9, a);
            c.peekPixel(i % 9, i / 9, b);
            TESTS_ASSERT(a == b);
            if (b != 0)
                covered++;
        }
        TESTS_ASSERT(covered > 20);
    }
    {
        // The CreatePen form of a wide pen (PS_DASH, width 3: geometric, round
        // caps and joins) is drawn solid
        cRasterSurface d, o;
        d.createOwned(9, 7, cRasterFormat::makePalette(8));
        o.createOwned(9, 7, cRasterFormat::makePalette(8));
        static const int32 kBend[] = { 0, 1, 8, 1, 8, 6 };
        drawWide(d, cRasterPen::makeGeometric(RASTER_PS_DASH, 3, 1), kBend, 3, 0, 0);
        drawWide(o, cRasterPen::makeGeometric(RASTER_PS_SOLID, 3, 1), kBend, 3, 0, 0);
        for (uint32 i = 0; i < 9 * 7; i++)
        {
            pixelFormat a = 0, b = 0;
            d.peekPixel(i % 9, i / 9, a);
            o.peekPixel(i % 9, i / 9, b);
            TESTS_ASSERT(a == b);
        }
    }
    {
        // Points at the ends of the int32 range: the relative geometry does not
        // overflow (flat ends, width 3: rows 1..3 across the whole surface)
        cRasterSurface s;
        s.createOwned(5, 5, cRasterFormat::makePalette(8));
        static const int32 kFar[] = { (int32)0x80000000, 2, 0x7FFFFFFF, 2 };
        drawWide(s, cRasterPen::makeGeometric(kGeoFlatMiter, 3, 1), kFar, 2, 0, 0);
        static const char* const rows[] = { ".....", "#####", "#####", "#####", "....." };
        expectRows(s, rows, 5);
    }
    {
        // A far start and a round end cap at (2,2), radius 1.5
        cRasterSurface s;
        s.createOwned(5, 5, cRasterFormat::makePalette(8));
        static const int32 kFar[] = { (int32)0x80000000, 2, 2, 2 };
        drawWide(s, cRasterPen::makeGeometric(kGeoRoundRound, 3, 1), kFar, 2, 0, 0);
        static const char* const rows[] = { ".....", "####.", "####.", "####.", "....." };
        expectRows(s, rows, 5);
    }
}

// Lines that leave a 5x5 surface: wide pens equal the crop of the unclipped
// 41x41 drawing (offset 20).
static void test_wideClipping()
{
    static const int32 kLines[][8] =
    {
        { 5, 2, -7, 2, 9, -3, 0, 0 },
        { 1, 1, -3, -9, 12, 11, 0, 0 },
        { 2, 2, 6, -20, -20, 6, 0, 0 },
        { 2, 2, 2, -6, 2, 9, 0, 0 }
    };
    static const cRasterPen kPens[] =
    {
        cRasterPen::makeGeometric(kGeoRoundRound, 5, 1),
        cRasterPen::makeGeometric(kGeoSquareMiter, 4, 1, 10.0f),
        cRasterPen::makeGeometric(kGeoFlatBevel, 3, 1),
        cRasterPen::makeGeometric(RASTER_PS_GEOMETRIC | RASTER_PS_ENDCAP_SQUARE | RASTER_PS_JOIN_BEVEL, 2, 1)
    };
    for (uint32 l = 0; l < sizeof(kLines) / sizeof(kLines[0]); l++)
    {
        for (uint32 p = 0; p < sizeof(kPens) / sizeof(kPens[0]); p++)
        {
            cRasterSurface tiny, big;
            tiny.createOwned(5, 5, cRasterFormat::makePalette(8));
            big.createOwned(41, 41, cRasterFormat::makePalette(8));
            drawWide(tiny, kPens[p], kLines[l], 3, 0, 0);
            drawWide(big, kPens[p], kLines[l], 3, 20, 20);
            for (uint32 y = 0; y < 5; y++)
                for (uint32 x = 0; x < 5; x++)
                {
                    pixelFormat a = 0, b = 0;
                    tiny.peekPixel(x, y, a);
                    big.peekPixel(x + 20, y + 20, b);
                    TESTS_ASSERT(a == b);
                }
        }
    }
}

// The clip list applies to wide pens like to cosmetic lines.
static void test_wideClipList()
{
    cRasterRect clip[2] = { cRasterRect(1, 1, 4, 5), cRasterRect(6, 0, 9, 3) };
    cRasterSurface clipped, open;
    clipped.createOwned(9, 6, cRasterFormat::makePalette(8));
    open.createOwned(9, 6, cRasterFormat::makePalette(8));
    clipped.setClipRects(clip, 2);
    static const int32 kLine[] = { 0, 0, 8, 5, 8, 0 };
    cRasterPen pen = cRasterPen::makeGeometric(kGeoRoundRound, 3, 1);
    drawWide(clipped, pen, kLine, 3, 0, 0);
    drawWide(open, pen, kLine, 3, 0, 0);
    for (uint32 y = 0; y < 6; y++)
        for (uint32 x = 0; x < 9; x++)
        {
            bool inside = clip[0].contains((int32)x, (int32)y) || clip[1].contains((int32)x, (int32)y);
            pixelFormat a = 0, b = 0;
            clipped.peekPixel(x, y, a);
            open.peekPixel(x, y, b);
            TESTS_ASSERT(a == (inside ? b : 0));
        }
}

class cTestRasterLine : public cTestObject
{
public:
    virtual void test()
    {
        test_octants();
        test_axisAndSingle();
        test_ties();
        test_styles();
        test_clipping();
        test_clipList();
        test_xorRoundTrip();
        test_wideCaps();
        test_wideJoins();
        test_wideNullAndXor();
        test_wideClipping();
        test_wideClipList();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterLine g_globalTestRasterLine;
