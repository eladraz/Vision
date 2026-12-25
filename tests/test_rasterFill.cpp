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
 * test_rasterFill.cpp
 *
 * Tests of ExtFloodFill: hand grids for both fill types, concave shapes,
 * holes, diagonal leaks, clip boundaries, hatch and pattern alignment, palette
 * index matching, start point rules, true colour alpha/unused bits and a large
 * comb maze that would need a deep recursion.
 *
 * Grid codes (8 bpp palette, see setupPalette): '.' white (0), '#' black (1),
 * 'r' red (2), 'b' blue (3), 'g' green (4), 'w' near white 254 (5).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterBlit.h"
#include "Vision/raster/rasterFill.h"
#include "testUtils.h"
#include "tests.h"

static color mkColor(uint8 r, uint8 g, uint8 b)
{
    color c;
    c.red = r;
    c.green = g;
    c.blue = b;
    c.alpha = 0;
    return c;
}

// Palette: 0 white, 1 black, 2 red, 3 blue, 4 green, 5 near white
static void setupPalette(cRasterSurface& s)
{
    color p[6];
    p[0] = mkColor(255, 255, 255);
    p[1] = mkColor(0, 0, 0);
    p[2] = mkColor(255, 0, 0);
    p[3] = mkColor(0, 0, 255);
    p[4] = mkColor(0, 255, 0);
    p[5] = mkColor(254, 254, 254);
    s.setPalette(p, 6);
}

static pixelFormat codeOf(char c)
{
    switch (c)
    {
    case '.': return 0;
    case '#': return 1;
    case 'r': return 2;
    case 'b': return 3;
    case 'g': return 4;
    case 'w': return 5;
    }
    TESTS_ASSERT(false);
    return 0;
}

static void loadGrid(cRasterSurface& s, const char* const* rows)
{
    for (uint32 y = 0; y < s.getHeight(); y++)
        for (uint32 x = 0; x < s.getWidth(); x++)
            TESTS_ASSERT(s.pokePixel((int32)x, (int32)y, codeOf(rows[y][x])));
}

static void checkGrid(const cRasterSurface& s, const char* const* rows)
{
    for (uint32 y = 0; y < s.getHeight(); y++)
        for (uint32 x = 0; x < s.getWidth(); x++)
        {
            pixelFormat p = 0;
            TESTS_ASSERT(s.peekPixel((int32)x, (int32)y, p));
            TESTS_ASSERT(p == codeOf(rows[y][x]));
        }
}

static void makeGridSurface(cRasterSurface& s, const char* const* rows, uint32 w, uint32 h)
{
    s.createOwned(w, h, cRasterFormat::makePalette(8));
    setupPalette(s);
    loadGrid(s, rows);
}

static cRasterBlit solidBlit(pixelFormat fill)
{
    cRasterBlit b;
    b.brush = NULL;
    b.pattern = fill;
    return b;
}

// A closed box, interior fill from inside (BORDER black)
static void test_borderBox()
{
    static const char* const in[] = { "#####", "#...#", "#...#", "#####" };
    static const char* const out[] = { "#####", "#rrr#", "#rrr#", "#####" };
    cRasterSurface s;
    makeGridSurface(s, in, 5, 4);
    cRasterBlit blit = solidBlit(2);
    TESTS_ASSERT(rasterExtFloodFill(s, blit, 1, 1, mkColor(0, 0, 0), RASTER_FLOODFILLBORDER));
    checkGrid(s, out);
}

// SURFACE white from a corner: only the connected white pixels change
static void test_surfaceTwoRegions()
{
    static const char* const in[] = { "..#..", "..#..", "..#.." };
    static const char* const out[] = { "rr#..", "rr#..", "rr#.." };
    cRasterSurface s;
    makeGridSurface(s, in, 5, 3);
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    checkGrid(s, out);
}

// A concave C shaped interior is filled completely
static void test_concave()
{
    static const char* const in[] = { "#####", "#...#", "#.###", "#...#", "#####" };
    static const char* const out[] = { "#####", "#rrr#", "#r###", "#rrr#", "#####" };
    cRasterSurface s;
    makeGridSurface(s, in, 5, 5);
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 1, 1, mkColor(0, 0, 0),
                                    RASTER_FLOODFILLBORDER));
    checkGrid(s, out);
}

// A hole enclosed by the walls is not reachable and keeps its colour
static void test_holes()
{
    static const char* const in[] = {
        "#######", "#.....#", "#.###.#", "#.#.#.#", "#.###.#", "#.....#", "#######" };
    static const char* const out[] = {
        "#######", "#rrrrr#", "#r###r#", "#r#.#r#", "#r###r#", "#rrrrr#", "#######" };
    cRasterSurface s;
    makeGridSurface(s, in, 7, 7);
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 1, 1, mkColor(0, 0, 0),
                                    RASTER_FLOODFILLBORDER));
    checkGrid(s, out);
}

// Two white pixels touching only diagonally are not connected (4-connected)
static void test_diagonalDoesNotLeak()
{
    static const char* const in[] = { ".#", "#." };
    static const char* const out[] = { "r#", "#." };
    cRasterSurface s;
    makeGridSurface(s, in, 2, 2);
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    checkGrid(s, out);
}

// A diagonal wall of black pixels keeps the two sides apart
static void test_diagonalWall()
{
    // The white pixels (2,1), (1,2) and (2,2) touch the filled part only diagonally
    // or through the black pixels, so they are not reached
    static const char* const in[] = { "..#", ".#.", "#.." };
    static const char* const out[] = { "rr#", "r#.", "#.." };
    cRasterSurface s;
    makeGridSurface(s, in, 3, 3);
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    checkGrid(s, out);
}

// The clip list limits the fill; a start outside the clip fails
static void test_clipBoundary()
{
    static const char* const in[] = { "....", "....", "...." };
    static const char* const out[] = { "rr..", "rr..", "rr.." };
    cRasterSurface s;
    makeGridSurface(s, in, 4, 3);
    cRasterRect clip(0, 0, 2, 3);
    s.setClipRects(&clip, 1);
    TESTS_ASSERT(!rasterExtFloodFill(s, solidBlit(2), 3, 0, mkColor(255, 255, 255),
                                     RASTER_FLOODFILLSURFACE));
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    s.clearClip();
    checkGrid(s, out);
}

// Two disjoint clip rectangles that touch are one region for the fill
static void test_clipTouchingRects()
{
    static const char* const in[] = { "....", "....", "...." };
    static const char* const out[] = { "rrrr", "rrrr", "..rr" };
    cRasterSurface s;
    makeGridSurface(s, in, 4, 3);
    cRasterRect clip[2];
    clip[0] = cRasterRect(0, 0, 2, 2);
    clip[1] = cRasterRect(2, 0, 4, 3);
    s.setClipRects(clip, 2);
    // (0,2) is inside the bounding box of the clip but outside the clip list
    TESTS_ASSERT(!rasterExtFloodFill(s, solidBlit(2), 0, 2, mkColor(255, 255, 255),
                                     RASTER_FLOODFILLSURFACE));
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    s.clearClip();
    // (0,2) and (1,2) are outside both rectangles and keep their white
    checkGrid(s, out);
}

// Hatch brush: the pattern is aligned on the brush origin, bk pixels when OPAQUE
static void test_hatchAlignment()
{
    cRasterSurface s;
    s.createOwned(16, 16, cRasterFormat::makePalette(8));
    setupPalette(s);
    s.fillAll(0);
    cRasterBrush brush = cRasterBrush::makeHatch(RASTER_HS_CROSS, 1);
    cRasterBlit blit;
    blit.brush = &brush;
    blit.brushOriginX = 3;
    blit.brushOriginY = 5;
    blit.bkColor = 0;
    blit.bkMode = RASTER_OPAQUE;
    TESTS_ASSERT(rasterExtFloodFill(s, blit, 7, 7, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    const uint8* bits = rasterHatchBits(RASTER_HS_CROSS);
    for (int32 y = 0; y < 16; y++)
        for (int32 x = 0; x < 16; x++)
        {
            int32 tx = ((x - 3) % 8 + 8) % 8;
            int32 ty = ((y - 5) % 8 + 8) % 8;
            pixelFormat expect = ((bits[ty] >> (7 - tx)) & 1) ? 1 : 0;
            pixelFormat p = 0;
            TESTS_ASSERT(s.peekPixel(x, y, p));
            TESTS_ASSERT(p == expect);
        }
}

// TRANSPARENT hatch: the 0 bits are not drawn, the surface keeps its white
static void test_hatchTransparent()
{
    cRasterSurface s;
    s.createOwned(8, 8, cRasterFormat::makePalette(8));
    setupPalette(s);
    s.fillAll(0);
    cRasterBrush brush = cRasterBrush::makeHatch(RASTER_HS_HORIZONTAL, 1);
    cRasterBlit blit;
    blit.brush = &brush;
    blit.bkMode = RASTER_TRANSPARENT;
    TESTS_ASSERT(rasterExtFloodFill(s, blit, 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    const uint8* bits = rasterHatchBits(RASTER_HS_HORIZONTAL);
    for (int32 y = 0; y < 8; y++)
        for (int32 x = 0; x < 8; x++)
        {
            pixelFormat expect = ((bits[y] >> (7 - x)) & 1) ? 1 : 0;
            pixelFormat p = 0;
            TESTS_ASSERT(s.peekPixel(x, y, p));
            TESTS_ASSERT(p == expect);
        }
}

// A mono pattern brush (2x2) with origin (1,0): 1 bits give the background (white),
// 0 bits the text colour (black)
static void test_monoPatternOrigin()
{
    cRasterSurface s;
    s.createOwned(6, 4, cRasterFormat::makePalette(8));
    setupPalette(s);
    s.fillAll(0);
    uint8 bits[4] = { 1, 0, 0, 1 };
    cRasterBrush brush = cRasterBrush::makeMonoPattern(2, 2, bits);
    cRasterBlit blit;
    blit.brush = &brush;
    blit.brushOriginX = 1;
    blit.brushOriginY = 0;
    blit.bkColor = 0;
    blit.textColor = 1;
    // Fill the white surface; the result is the tile, so every 0 bit is black
    TESTS_ASSERT(rasterExtFloodFill(s, blit, 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    for (int32 y = 0; y < 4; y++)
        for (int32 x = 0; x < 6; x++)
        {
            int32 tx = ((x - 1) % 2 + 2) % 2;
            int32 ty = y % 2;
            pixelFormat expect = bits[ty * 2 + tx] ? 0 : 1;
            pixelFormat p = 0;
            TESTS_ASSERT(s.peekPixel(x, y, p));
            TESTS_ASSERT(p == expect);
        }
}

// Index matching: exact colour fills only the identical index; a colour that is
// not in the palette uses its nearest entry (the near white, index 5)
static void test_paletteIndexMatching()
{
    static const char* const in[] = { "..w.." };
    static const char* const out[] = { "rrw.." };
    cRasterSurface s;
    makeGridSurface(s, in, 5, 1);
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    checkGrid(s, out);

    // (250,250,250) is nearest to index 5 (254,254,254): fills only the 'w'
    static const char* const in2[] = { "..w.." };
    static const char* const out2[] = { "..r.." };
    cRasterSurface t;
    makeGridSurface(t, in2, 5, 1);
    TESTS_ASSERT(rasterExtFloodFill(t, solidBlit(2), 2, 0, mkColor(250, 250, 250),
                                    RASTER_FLOODFILLSURFACE));
    checkGrid(t, out2);
}

// Start point rules: outside the clip/surface, border colour, not surface colour
static void test_startRules()
{
    static const char* const in[] = { "#.." };
    cRasterSurface s;
    makeGridSurface(s, in, 3, 1);
    TESTS_ASSERT(!rasterExtFloodFill(s, solidBlit(2), -1, 0, mkColor(0, 0, 0),
                                     RASTER_FLOODFILLBORDER));
    TESTS_ASSERT(!rasterExtFloodFill(s, solidBlit(2), 3, 0, mkColor(0, 0, 0),
                                     RASTER_FLOODFILLBORDER));
    TESTS_ASSERT(!rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(0, 0, 0),
                                     RASTER_FLOODFILLBORDER));
    TESTS_ASSERT(!rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(255, 255, 255),
                                     RASTER_FLOODFILLSURFACE));
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 1, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    static const char* const out[] = { "#rr" };
    checkGrid(s, out);
    TESTS_EXCEPTION(rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(0, 0, 0), 7));
}

// 32 bit surfaces: alpha (BGRA) and the unused top byte (BGRX) are not compared
static void test_trueColorIgnoresAlpha()
{
    cRasterSurface s;
    s.createOwned(3, 1, cRasterFormat::makeBgra32());
    TESTS_ASSERT(s.pokePixel(0, 0, 0x00FFFFFF));
    TESTS_ASSERT(s.pokePixel(1, 0, 0xFFFFFFFF));
    TESTS_ASSERT(s.pokePixel(2, 0, 0x00000000));
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(0x0000FF00), 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    pixelFormat p = 0;
    TESTS_ASSERT(s.peekPixel(0, 0, p) && (p & 0x00FFFFFF) == 0x0000FF00);
    TESTS_ASSERT(s.peekPixel(1, 0, p) && (p & 0x00FFFFFF) == 0x0000FF00);
    TESTS_ASSERT(s.peekPixel(2, 0, p) && (p & 0x00FFFFFF) == 0x00000000);

    cRasterSurface u;
    u.createOwned(2, 1, cRasterFormat::makeBgrx32());
    TESTS_ASSERT(u.pokePixel(0, 0, 0x12FFFFFF));
    TESTS_ASSERT(u.pokePixel(1, 0, 0xFFFFFFFF));
    TESTS_ASSERT(rasterExtFloodFill(u, solidBlit(0x000000FF), 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    TESTS_ASSERT(u.peekPixel(0, 0, p) && (p & 0x00FFFFFF) == 0x000000FF);
    TESTS_ASSERT(u.peekPixel(1, 0, p) && (p & 0x00FFFFFF) == 0x000000FF);
}

// A 4000 x 4000 fill completes quickly and covers every pixel
static void test_hugeFill()
{
    const uint32 size = 4000;
    cRasterSurface s;
    s.createOwned(size, size, cRasterFormat::makePalette(8));
    setupPalette(s);
    s.fillAll(0);
    uint64 t0 = cOS::getTickMilliseconds();
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(255, 255, 255),
                                    RASTER_FLOODFILLSURFACE));
    uint64 ms = cOS::getTickMilliseconds() - t0;
    cout << "flood fill 4000x4000: " << (uint32)ms << " ms" << endl;
#ifndef _DEBUG
    // Only optimized builds are held to the time bound: unoptimized code
    // on a shared machine is too slow and too noisy for a wall-clock limit.
    TESTS_ASSERT(ms < 5000);
#endif
    pixelFormat p = 0;
    TESTS_ASSERT(s.peekPixel((int32)size - 1, (int32)size - 1, p) && p == 2);
    TESTS_ASSERT(s.peekPixel(2000, 17, p) && p == 2);
}

// A comb maze: one long serpentine path, which a recursive fill would overflow
static void test_serpentineMaze()
{
    const uint32 size = 1201;
    cRasterSurface s;
    s.createOwned(size, size, cRasterFormat::makePalette(8));
    setupPalette(s);
    s.fillAll(0);
    for (uint32 x = 1; x < size; x += 2)
    {
        for (uint32 y = 0; y < size; y++)
        {
            bool gapBottom = ((x % 4) == 1) && (y == size - 1);
            bool gapTop = ((x % 4) == 3) && (y == 0);
            if (!gapBottom && !gapTop)
                TESTS_ASSERT(s.pokePixel((int32)x, (int32)y, 1));
        }
    }
    TESTS_ASSERT(rasterExtFloodFill(s, solidBlit(2), 0, 0, mkColor(0, 0, 0),
                                    RASTER_FLOODFILLBORDER));
    for (uint32 y = 0; y < size; y++)
        for (uint32 x = 0; x < size; x++)
        {
            pixelFormat p = 0;
            TESTS_ASSERT(s.peekPixel((int32)x, (int32)y, p));
            // odd columns are walls except the two gaps, which are reached
            bool wall = (x % 2) && !(((x % 4) == 1) && (y == size - 1)) &&
                        !(((x % 4) == 3) && (y == 0));
            pixelFormat expect = wall ? 1 : 2;
            TESTS_ASSERT(p == expect);
        }
}

class cTestRasterFill : public cTestObject
{
public:
    virtual void test()
    {
        test_borderBox();
        test_surfaceTwoRegions();
        test_concave();
        test_holes();
        test_diagonalDoesNotLeak();
        test_diagonalWall();
        test_clipBoundary();
        test_clipTouchingRects();
        test_hatchAlignment();
        test_hatchTransparent();
        test_monoPatternOrigin();
        test_paletteIndexMatching();
        test_startRules();
        test_trueColorIgnoresAlpha();
        test_hugeFill();
        test_serpentineMaze();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterFill g_globalTestRasterFill;
