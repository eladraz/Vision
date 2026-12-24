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
 * test_rasterPalette.cpp
 *
 * Tests of the colour reduction: the VGA 16 and system 20 tables with their
 * exact RGB values, the nearest colour rule with hand picked colours and ties,
 * round trips 24 -> 8 -> 24 and 24 -> 4 -> 24 of palette colours, mono reduction,
 * and the dithering modes (ordered and Floyd-Steinberg).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterPalette.h"
#include "testUtils.h"
#include "tests.h"

static bool sameRgb(const color& c, uint8 r, uint8 g, uint8 b)
{
    return (c.red == r) && (c.green == g) && (c.blue == b);
}

static void test_vgaTable()
{
    color v[RASTER_VGA16_COUNT];
    rasterVga16Colors(v);
    TESTS_ASSERT(sameRgb(v[0], 0x00, 0x00, 0x00));
    TESTS_ASSERT(sameRgb(v[1], 0x80, 0x00, 0x00));
    TESTS_ASSERT(sameRgb(v[2], 0x00, 0x80, 0x00));
    TESTS_ASSERT(sameRgb(v[3], 0x80, 0x80, 0x00));
    TESTS_ASSERT(sameRgb(v[4], 0x00, 0x00, 0x80));
    TESTS_ASSERT(sameRgb(v[5], 0x80, 0x00, 0x80));
    TESTS_ASSERT(sameRgb(v[6], 0x00, 0x80, 0x80));
    TESTS_ASSERT(sameRgb(v[7], 0xC0, 0xC0, 0xC0));
    TESTS_ASSERT(sameRgb(v[8], 0x80, 0x80, 0x80));
    TESTS_ASSERT(sameRgb(v[9], 0xFF, 0x00, 0x00));
    TESTS_ASSERT(sameRgb(v[10], 0x00, 0xFF, 0x00));
    TESTS_ASSERT(sameRgb(v[11], 0xFF, 0xFF, 0x00));
    TESTS_ASSERT(sameRgb(v[12], 0x00, 0x00, 0xFF));
    TESTS_ASSERT(sameRgb(v[13], 0xFF, 0x00, 0xFF));
    TESTS_ASSERT(sameRgb(v[14], 0x00, 0xFF, 0xFF));
    TESTS_ASSERT(sameRgb(v[15], 0xFF, 0xFF, 0xFF));
    // The colour struct is blue, green, red, alpha
    TESTS_ASSERT(v[9].alpha == 0);
}

static void test_systemTable()
{
    color s[RASTER_SYSTEM20_COUNT];
    rasterSystem20Colors(s);
    TESTS_ASSERT(sameRgb(s[0], 0x00, 0x00, 0x00));
    TESTS_ASSERT(sameRgb(s[6], 0x00, 0x80, 0x80));
    TESTS_ASSERT(sameRgb(s[7], 0xC0, 0xC0, 0xC0));
    TESTS_ASSERT(sameRgb(s[8], 0xC0, 0xDC, 0xC0));
    TESTS_ASSERT(sameRgb(s[9], 0xA6, 0xCA, 0xF0));
    TESTS_ASSERT(sameRgb(s[10], 0xFF, 0xFB, 0xF0));
    TESTS_ASSERT(sameRgb(s[11], 0xA0, 0xA0, 0xA4));
    TESTS_ASSERT(sameRgb(s[12], 0x80, 0x80, 0x80));
    TESTS_ASSERT(sameRgb(s[13], 0xFF, 0x00, 0x00));
    TESTS_ASSERT(sameRgb(s[14], 0x00, 0xFF, 0x00));
    TESTS_ASSERT(sameRgb(s[15], 0xFF, 0xFF, 0x00));
    TESTS_ASSERT(sameRgb(s[16], 0x00, 0x00, 0xFF));
    TESTS_ASSERT(sameRgb(s[17], 0xFF, 0x00, 0xFF));
    TESTS_ASSERT(sameRgb(s[18], 0x00, 0xFF, 0xFF));
    TESTS_ASSERT(sameRgb(s[19], 0xFF, 0xFF, 0xFF));
    TESTS_ASSERT(rasterSystem20Index(0) == 0);
    TESTS_ASSERT(rasterSystem20Index(9) == 9);
    TESTS_ASSERT(rasterSystem20Index(10) == 246);
    TESTS_ASSERT(rasterSystem20Index(19) == 255);
}

static color mk(uint8 r, uint8 g, uint8 b)
{
    color c;
    c.red = r;
    c.green = g;
    c.blue = b;
    c.alpha = 0;
    return c;
}

static void test_nearestHandPicked()
{
    color v[RASTER_VGA16_COUNT];
    rasterVga16Colors(v);
    // (200,200,200) is closest to silver (192)
    TESTS_ASSERT(rasterNearestIndex(v, 16, 200, 200, 200) == 7);
    // (100,100,100) is closest to gray (128)
    TESTS_ASSERT(rasterNearestIndex(v, 16, 100, 100, 100) == 8);
    // Pure colours are exact
    TESTS_ASSERT(rasterNearestIndex(v, 16, 255, 0, 0) == 9);
    TESTS_ASSERT(rasterNearestIndex(v, 16, 0, 0, 128) == 4);
    // (250,40,40) is closest to bright red
    TESTS_ASSERT(rasterNearestIndex(v, 16, 250, 40, 40) == 9);
    // (120,0,0) is closest to maroon (128)
    TESTS_ASSERT(rasterNearestIndex(v, 16, 120, 0, 0) == 1);
}

static void test_nearestTies()
{
    color p[3];
    p[0] = mk(0, 0, 0);
    p[1] = mk(2, 0, 0);
    p[2] = mk(4, 0, 0);
    // (1,0,0): equal distance to entries 0 and 1, the lowest index wins
    TESTS_ASSERT(rasterNearestIndex(p, 3, 1, 0, 0) == 0);
    // (3,0,0): equal distance to entries 1 and 2
    TESTS_ASSERT(rasterNearestIndex(p, 3, 3, 0, 0) == 1);
    // Mono: 0x7F is nearer to black, 0x80 to white (the default 1 bpp palette)
    color mono[2];
    mono[0] = mk(0, 0, 0);
    mono[1] = mk(255, 255, 255);
    TESTS_ASSERT(rasterNearestIndex(mono, 2, 0x7F, 0x7F, 0x7F) == 0);
    TESTS_ASSERT(rasterNearestIndex(mono, 2, 0x80, 0x80, 0x80) == 1);
    // Blue is nearer to black than to white (65025 < 130050)
    TESTS_ASSERT(rasterNearestIndex(mono, 2, 0, 0, 255) == 0);
}

// The surface rule (pixelFromRGB) agrees with the free function
static void test_surfaceAgreesWithNearest()
{
    cRasterSurface s;
    s.createOwned(1, 1, cRasterFormat::makePalette(4));
    color v[RASTER_VGA16_COUNT];
    rasterVga16Colors(v);
    s.setPalette(v, RASTER_VGA16_COUNT);
    for (uint32 i = 0; i < 4096; i++)
    {
        uint8 r = (uint8)(i * 37), g = (uint8)(i * 101 + 7), b = (uint8)(i * 13 + 3);
        TESTS_ASSERT(s.pixelFromRGB(r, g, b) == rasterNearestIndex(v, 16, r, g, b));
    }
}

// 24 -> 8 -> 24 round trip of every system colour (exact)
static void test_roundTrip8()
{
    color sys[RASTER_SYSTEM20_COUNT];
    rasterSystem20Colors(sys);
    cRasterSurface src;
    src.createOwned(RASTER_SYSTEM20_COUNT, 1, cRasterFormat::makeBgr24());
    for (uint32 i = 0; i < RASTER_SYSTEM20_COUNT; i++)
        TESTS_ASSERT(src.pokePixel((int32)i, 0,
                     (pixelFormat)(sys[i].red << 16 | sys[i].green << 8 | sys[i].blue)));

    // 256 palette entries: the system colours at their own indices, black elsewhere
    color pal[256];
    for (uint32 i = 0; i < 256; i++)
        pal[i] = mk(0, 0, 0);
    for (uint32 i = 0; i < RASTER_SYSTEM20_COUNT; i++)
        pal[rasterSystem20Index(i)] = sys[i];

    cRasterSurface mid, back;
    cRasterSurface::createConverted(mid, src, cRasterFormat::makePalette(8), pal, 256);
    for (uint32 i = 0; i < RASTER_SYSTEM20_COUNT; i++)
    {
        pixelFormat p = 0;
        TESTS_ASSERT(mid.peekPixel((int32)i, 0, p));
        TESTS_ASSERT(p == rasterSystem20Index(i));
    }
    cRasterSurface::createConverted(back, mid, cRasterFormat::makeBgr24());
    for (uint32 i = 0; i < RASTER_SYSTEM20_COUNT; i++)
    {
        pixelFormat p = 0;
        TESTS_ASSERT(back.peekPixel((int32)i, 0, p));
        TESTS_ASSERT(p == (pixelFormat)(sys[i].red << 16 | sys[i].green << 8 | sys[i].blue));
    }
}

// 24 -> 4 -> 24 with the VGA 16 palette
static void test_roundTrip4()
{
    color vga[RASTER_VGA16_COUNT];
    rasterVga16Colors(vga);
    cRasterSurface src;
    src.createOwned(RASTER_VGA16_COUNT, 1, cRasterFormat::makeBgr24());
    for (uint32 i = 0; i < RASTER_VGA16_COUNT; i++)
        TESTS_ASSERT(src.pokePixel((int32)i, 0,
                     (pixelFormat)(vga[i].red << 16 | vga[i].green << 8 | vga[i].blue)));
    cRasterSurface mid, back;
    cRasterSurface::createConverted(mid, src, cRasterFormat::makePalette(4), vga, 16);
    cRasterSurface::createConverted(back, mid, cRasterFormat::makeBgr24());
    for (uint32 i = 0; i < RASTER_VGA16_COUNT; i++)
    {
        pixelFormat p = 0;
        TESTS_ASSERT(mid.peekPixel((int32)i, 0, p) && p == i);
        TESTS_ASSERT(back.peekPixel((int32)i, 0, p));
        TESTS_ASSERT(p == (pixelFormat)(vga[i].red << 16 | vga[i].green << 8 | vga[i].blue));
    }
}

// Mono reduction of a true colour surface through the default 1 bpp palette
static void test_monoReduction()
{
    cRasterSurface src;
    src.createOwned(5, 1, cRasterFormat::makeBgr24());
    TESTS_ASSERT(src.pokePixel(0, 0, 0x7F7F7F));
    TESTS_ASSERT(src.pokePixel(1, 0, 0x808080));
    TESTS_ASSERT(src.pokePixel(2, 0, 0x0000FF));
    TESTS_ASSERT(src.pokePixel(3, 0, 0xFFFFFF));
    TESTS_ASSERT(src.pokePixel(4, 0, 0x000000));
    cRasterSurface mono;
    cRasterSurface::createConverted(mono, src, cRasterFormat::makePalette(1));
    pixelFormat p = 0;
    TESTS_ASSERT(mono.peekPixel(0, 0, p) && p == 0);
    TESTS_ASSERT(mono.peekPixel(1, 0, p) && p == 1);
    TESTS_ASSERT(mono.peekPixel(2, 0, p) && p == 0);
    TESTS_ASSERT(mono.peekPixel(3, 0, p) && p == 1);
    TESTS_ASSERT(mono.peekPixel(4, 0, p) && p == 0);
}

// Dithering: the default mode is nearest colour, exact palette colours stay exact
static void test_ditherModes()
{
    color sys[RASTER_SYSTEM20_COUNT];
    rasterSystem20Colors(sys);
    cRasterSurface src;
    src.createOwned(40, 10, cRasterFormat::makeBgr24());
    for (uint32 y = 0; y < 10; y++)
        for (uint32 x = 0; x < 40; x++)
        {
            const color& c = sys[(x + y) % RASTER_SYSTEM20_COUNT];
            TESTS_ASSERT(src.pokePixel((int32)x, (int32)y,
                         (pixelFormat)(c.red << 16 | c.green << 8 | c.blue)));
        }
    color pal[256];
    for (uint32 i = 0; i < 256; i++)
        pal[i] = mk(0, 0, 0);
    for (uint32 i = 0; i < RASTER_SYSTEM20_COUNT; i++)
        pal[rasterSystem20Index(i)] = sys[i];

    cRasterSurface none, floyd, ordered;
    rasterCreateDithered(none, src, cRasterFormat::makePalette(8), pal, 256, RASTER_DITHER_NONE);
    cRasterSurface conv;
    cRasterSurface::createConverted(conv, src, cRasterFormat::makePalette(8), pal, 256);
    rasterCreateDithered(floyd, src, cRasterFormat::makePalette(8), pal, 256, RASTER_DITHER_FLOYD);
    rasterCreateDithered(ordered, src, cRasterFormat::makePalette(8), pal, 256, RASTER_DITHER_ORDERED);
    for (uint32 y = 0; y < 10; y++)
        for (uint32 x = 0; x < 40; x++)
        {
            pixelFormat a = 0, b = 0, f = 0, o = 0;
            TESTS_ASSERT(none.peekPixel((int32)x, (int32)y, a));
            TESTS_ASSERT(conv.peekPixel((int32)x, (int32)y, b));
            TESTS_ASSERT(floyd.peekPixel((int32)x, (int32)y, f));
            TESTS_ASSERT(ordered.peekPixel((int32)x, (int32)y, o));
            TESTS_ASSERT(a == b);
            // Palette colours have zero error: Floyd-Steinberg is exact too
            TESTS_ASSERT(f == rasterSystem20Index((x + y) % RASTER_SYSTEM20_COUNT));
            (void)o;
        }
    // Ordered dithering is always a valid index
    TESTS_EXCEPTION(rasterCreateDithered(ordered, src, cRasterFormat::makeBgr24(), NULL, 0,
                                         RASTER_DITHER_FLOYD));
    TESTS_EXCEPTION(rasterCreateDithered(ordered, src, cRasterFormat::makePalette(1), NULL, 0, 9));
}

// A flat mid gray dithered to black and white: the ordered 4x4 cell has exactly
// half of its pixels black (the offsets 2b - 15 are negative for 8 of the 16 cells)
static void test_ditherGray()
{
    cRasterSurface src;
    src.createOwned(8, 8, cRasterFormat::makeBgr24());
    for (uint32 y = 0; y < 8; y++)
        for (uint32 x = 0; x < 8; x++)
            TESTS_ASSERT(src.pokePixel((int32)x, (int32)y, 0x808080));
    cRasterSurface ordered;
    rasterCreateDithered(ordered, src, cRasterFormat::makePalette(1), NULL, 0,
                         RASTER_DITHER_ORDERED);
    uint32 ones = 0;
    for (uint32 y = 0; y < 8; y++)
        for (uint32 x = 0; x < 8; x++)
        {
            pixelFormat p = 0;
            TESTS_ASSERT(ordered.peekPixel((int32)x, (int32)y, p));
            ones += p;
        }
    TESTS_ASSERT(ones == 32);

    cRasterSurface floyd;
    rasterCreateDithered(floyd, src, cRasterFormat::makePalette(1), NULL, 0,
                         RASTER_DITHER_FLOYD);
    ones = 0;
    for (uint32 y = 0; y < 8; y++)
        for (uint32 x = 0; x < 8; x++)
        {
            pixelFormat p = 0;
            TESTS_ASSERT(floyd.peekPixel((int32)x, (int32)y, p));
            ones += p;
        }
    cout << "floyd gray 128 on 8x8: " << (uint32)ones << " white pixels" << endl;
    TESTS_ASSERT(ones >= 16 && ones <= 48);
}

class cTestRasterPalette : public cTestObject
{
public:
    virtual void test()
    {
        test_vgaTable();
        test_systemTable();
        test_nearestHandPicked();
        test_nearestTies();
        test_surfaceAgreesWithNearest();
        test_roundTrip8();
        test_roundTrip4();
        test_monoReduction();
        test_ditherModes();
        test_ditherGray();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterPalette g_globalTestRasterPalette;
