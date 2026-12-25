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

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterShape.h"
#include "Vision/raster/rasterBlit.h"
#include "Vision/raster/rasterRegion.h"
#include "testUtils.h"
#include "tests.h"

static void expectPixel(const cRasterSurface& s, int32 x, int32 y, pixelFormat value)
{
    pixelFormat p = 0;
    TESTS_ASSERT(s.peekPixel(x, y, p));
    TESTS_ASSERT(p == value);
}

// One digit per pixel: the palette index of every pixel of the surface
static void expectDigits(const cRasterSurface& s, const char* const* rows)
{
    for (uint32 y = 0; y < s.getHeight(); y++)
        for (uint32 x = 0; x < s.getWidth(); x++)
            expectPixel(s, (int32)x, (int32)y, (pixelFormat)(rows[y][x] - '0'));
}

// A row of raw values
static void expectRow(const cRasterSurface& s, int32 y, const uint32* values)
{
    for (uint32 x = 0; x < s.getWidth(); x++)
        expectPixel(s, (int32)x, y, values[x]);
}

// The truth table of a reverse-Polish name over (P, S, D): bit i is the result
// for P = (i>>2)&1, S = (i>>1)&1, D = i&1. P, S, D are the columns 0xF0, 0xCC, 0xAA.
static uint32 rpnTable(const char* name)
{
    uint32 stack[16];
    uint32 sp = 0;
    for (const char* c = name; *c != 0; c++)
    {
        switch (*c)
        {
        case 'P': stack[sp++] = 0xF0; break;
        case 'S': stack[sp++] = 0xCC; break;
        case 'D': stack[sp++] = 0xAA; break;
        case '0': stack[sp++] = 0x00; break;
        case '1': stack[sp++] = 0xFF; break;
        case 'a': sp--; stack[sp - 1] &= stack[sp]; break;
        case 'o': sp--; stack[sp - 1] |= stack[sp]; break;
        case 'x': sp--; stack[sp - 1] ^= stack[sp]; break;
        case 'n': stack[sp - 1] = ~stack[sp - 1]; break;
        default: TESTS_ASSERT(false);
        }
    }
    TESTS_ASSERT(sp == 1);
    return stack[0] & 0xFF;
}

struct cNamedRop
{
    const char* name;
    uint32 code;
    const char* rpn;
};

static const cNamedRop namedRops[15] = {
    { "SRCCOPY",     RASTER_SRCCOPY,     "S" },
    { "SRCPAINT",    RASTER_SRCPAINT,    "DSo" },
    { "SRCAND",      RASTER_SRCAND,      "DSa" },
    { "SRCINVERT",   RASTER_SRCINVERT,   "DSx" },
    { "SRCERASE",    RASTER_SRCERASE,    "SDna" },
    { "NOTSRCCOPY",  RASTER_NOTSRCCOPY,  "Sn" },
    { "NOTSRCERASE", RASTER_NOTSRCERASE, "DSon" },
    { "MERGECOPY",   RASTER_MERGECOPY,   "PSa" },
    { "MERGEPAINT",  RASTER_MERGEPAINT,  "DSno" },
    { "PATCOPY",     RASTER_PATCOPY,     "P" },
    { "PATPAINT",    RASTER_PATPAINT,    "DPSnoo" },
    { "PATINVERT",   RASTER_PATINVERT,   "DPx" },
    { "DSTINVERT",   RASTER_DSTINVERT,   "Dn" },
    { "BLACKNESS",   RASTER_BLACKNESS,   "0" },
    { "WHITENESS",   RASTER_WHITENESS,   "1" }
};

// The 15 named codes are the RPN tables, and each acts as its name on 1 bit
// pixels for all 8 (P, S, D) combinations.
static void test_namedRop3()
{
    for (uint32 i = 0; i < 15; i++)
    {
        const cNamedRop& op = namedRops[i];
        TESTS_ASSERT(rasterRop3Table(op.code) == rpnTable(op.rpn));
        for (uint32 combo = 0; combo < 8; combo++)
        {
            uint32 p = (combo >> 2) & 1, s = (combo >> 1) & 1, d = combo & 1;
            cRasterSurface dst, src;
            dst.createOwned(1, 1, cRasterFormat::makePalette(1));
            src.createOwned(1, 1, cRasterFormat::makePalette(1));
            dst.pokePixel(0, 0, d);
            src.pokePixel(0, 0, s);
            cRasterBrush brush = cRasterBrush::makeSolid(p);
            cRasterBlit params;
            params.brush = &brush;
            dst.blit(params, 0, 0, 1, 1, src, 0, 0, op.code);
            expectPixel(dst, 0, 0, (rpnTable(op.rpn) >> combo) & 1);
        }
    }
}

// All 256 ternary operations: the generic path equals the bit definition.
static void test_allRop3Tables()
{
    uint32 seed = 12345;
    for (uint32 t = 0; t < 256; t++)
    {
        uint32 code = rasterRop3FromTable(t);
        TESTS_ASSERT(rasterRop3Table(code) == t);
        for (uint32 r = 0; r < 4; r++)
        {
            uint32 v[3];
            for (uint32 k = 0; k < 3; k++)
            {
                seed = seed * 1664525u + 1013904223u;
                v[k] = seed;
            }
            uint32 expected = 0;
            for (uint32 b = 0; b < 32; b++)
            {
                uint32 idx = (((v[0] >> b) & 1) << 2) | (((v[1] >> b) & 1) << 1) | ((v[2] >> b) & 1);
                expected |= ((t >> idx) & 1) << b;
            }
            TESTS_ASSERT(rasterRop3Eval(code, v[0], v[1], v[2]) == expected);
        }
        bool dependsOnS = false;
        for (uint32 idx = 0; idx < 8; idx++)
            if (((t >> idx) & 1) != ((t >> (idx | 2)) & 1))
                dependsOnS = true;
        TESTS_ASSERT(rasterRop3UsesSource(code) == dependsOnS);
    }
}

// Hand grids of the six hatch styles, 1 = foreground, 2 = background (opaque).
// Origin (0,0) and origin (3,5): row y uses tile row (y - oy) mod 8.
static const char* const hatch0_0_0[8] = {"22222222", "22222222", "22222222", "11111111", "22222222", "22222222", "22222222", "22222222"};
static const char* const hatch0_3_5[8] = {"11111111", "22222222", "22222222", "22222222", "22222222", "22222222", "22222222", "22222222"};
static const char* const hatch1_0_0[8] = {"22221222", "22221222", "22221222", "22221222", "22221222", "22221222", "22221222", "22221222"};
static const char* const hatch1_3_5[8] = {"22222221", "22222221", "22222221", "22222221", "22222221", "22222221", "22222221", "22222221"};
static const char* const hatch2_0_0[8] = {"12222222", "21222222", "22122222", "22212222", "22221222", "22222122", "22222212", "22222221"};
static const char* const hatch2_3_5[8] = {"22222212", "22222221", "12222222", "21222222", "22122222", "22212222", "22221222", "22222122"};
static const char* const hatch3_0_0[8] = {"22222221", "22222212", "22222122", "22221222", "22212222", "22122222", "21222222", "12222222"};
static const char* const hatch3_3_5[8] = {"22222221", "22222212", "22222122", "22221222", "22212222", "22122222", "21222222", "12222222"};
static const char* const hatch4_0_0[8] = {"22221222", "22221222", "22221222", "11111111", "22221222", "22221222", "22221222", "22221222"};
static const char* const hatch4_3_5[8] = {"11111111", "22222221", "22222221", "22222221", "22222221", "22222221", "22222221", "22222221"};
static const char* const hatch5_0_0[8] = {"12222221", "21222212", "22122122", "22211222", "22211222", "22122122", "21222212", "12222221"};
static const char* const hatch5_3_5[8] = {"22222211", "22222211", "12222122", "21221222", "22112222", "22112222", "21221222", "12222122"};
struct cHatchCase { uint32 style; const char* const* origin0; const char* const* origin35; };
static const cHatchCase hatchCases[6] = {
    { RASTER_HS_HORIZONTAL, hatch0_0_0, hatch0_3_5 },
    { RASTER_HS_VERTICAL, hatch1_0_0, hatch1_3_5 },
    { RASTER_HS_FDIAGONAL, hatch2_0_0, hatch2_3_5 },
    { RASTER_HS_BDIAGONAL, hatch3_0_0, hatch3_3_5 },
    { RASTER_HS_CROSS, hatch4_0_0, hatch4_3_5 },
    { RASTER_HS_DIAGCROSS, hatch5_0_0, hatch5_3_5 },
};

// Hatch brushes on an 8x8 surface: PatCopy of the brush, opaque and transparent
static void test_hatchGrids()
{
    for (uint32 t = 0; t < 6; t++)
    {
        cRasterBrush brush = cRasterBrush::makeHatch(hatchCases[t].style, 1);
        cRasterBlit params;
        params.brush = &brush;
        params.bkColor = 2;
        params.bkMode = RASTER_OPAQUE;

        cRasterSurface s;
        s.createOwned(8, 8, cRasterFormat::makePalette(8));
        s.patBlt(params, cRasterRect(0, 0, 8, 8), RASTER_PATCOPY);
        expectDigits(s, hatchCases[t].origin0);

        params.brushOriginX = 3;
        params.brushOriginY = 5;
        s.patBlt(params, cRasterRect(0, 0, 8, 8), RASTER_PATCOPY);
        expectDigits(s, hatchCases[t].origin35);

        // TRANSPARENT: the background pixels keep the old value (7)
        s.fillAll(7);
        params.bkMode = RASTER_TRANSPARENT;
        s.patBlt(params, cRasterRect(0, 0, 8, 8), RASTER_PATCOPY);
        for (uint32 y = 0; y < 8; y++)
            for (uint32 x = 0; x < 8; x++)
                expectPixel(s, (int32)x, (int32)y,
                            (hatchCases[t].origin35[y][x] == '1') ? 1 : 7);
    }
}

// A mono tile: 1 bits are the background, 0 bits the text pixel
static void test_monoPatternBrush()
{
    const uint8 bits[4] = { 1, 0, 0, 1 };
    cRasterBrush brush = cRasterBrush::makeMonoPattern(2, 2, bits);
    cRasterBlit params;
    params.brush = &brush;
    params.textColor = 5;
    params.bkColor = 9;

    cRasterSurface s;
    s.createOwned(4, 2, cRasterFormat::makePalette(8));
    s.patBlt(params, cRasterRect(0, 0, 4, 2), RASTER_PATCOPY);
    const uint32 row0[4] = { 9, 5, 9, 5 };
    const uint32 row1[4] = { 5, 9, 5, 9 };
    expectRow(s, 0, row0);
    expectRow(s, 1, row1);

    // Origin (1,0) shifts the tile one column to the right
    params.brushOriginX = 1;
    s.patBlt(params, cRasterRect(0, 0, 4, 2), RASTER_PATCOPY);
    const uint32 shift0[4] = { 5, 9, 5, 9 };
    const uint32 shift1[4] = { 9, 5, 9, 5 };
    expectRow(s, 0, shift0);
    expectRow(s, 1, shift1);
}

// The mono to color and color to mono rules, both directions
static void test_monoColorRules()
{
    // 1 bit source to an 8 bit destination: 1 -> background, 0 -> text
    cRasterSurface mono, dst8;
    mono.createOwned(4, 1, cRasterFormat::makePalette(1));
    mono.pokePixel(0, 0, 1);
    mono.pokePixel(2, 0, 1);
    dst8.createOwned(4, 1, cRasterFormat::makePalette(8));
    cRasterBlit params;
    params.textColor = 5;
    params.bkColor = 9;
    dst8.blit(params, 0, 0, 4, 1, mono, 0, 0, RASTER_SRCCOPY);
    const uint32 expectMono[4] = { 9, 5, 9, 5 };
    expectRow(dst8, 0, expectMono);

    // The same into a 24 bit destination
    cRasterSurface dst24;
    dst24.createOwned(4, 1, cRasterFormat::makeBgr24());
    params.textColor = 0x000000FF;
    params.bkColor = 0x00FFFFFF;
    dst24.blit(params, 0, 0, 4, 1, mono, 0, 0, RASTER_SRCCOPY);
    expectPixel(dst24, 0, 0, 0x00FFFFFF);
    expectPixel(dst24, 1, 0, 0x000000FF);
    expectPixel(dst24, 2, 0, 0x00FFFFFF);
    expectPixel(dst24, 3, 0, 0x000000FF);

    // Color source (8 bit, palette) to mono: pixels equal to the source
    // background color are 1
    cRasterSurface pal, mono2;
    pal.createOwned(4, 1, cRasterFormat::makePalette(8));
    color entries[8];
    for (uint32 i = 0; i < 8; i++)
        entries[i] = makeColor(0, 0, 0);
    entries[3] = makeColor(255, 0, 0);
    entries[7] = makeColor(0, 255, 0);
    pal.setPalette(entries, 8);
    pal.pokePixel(0, 0, 3);
    pal.pokePixel(1, 0, 7);
    pal.pokePixel(2, 0, 3);
    pal.pokePixel(3, 0, 0);
    mono2.createOwned(4, 1, cRasterFormat::makePalette(1));
    params.srcBkColor = makeColor(255, 0, 0);
    mono2.blit(params, 0, 0, 4, 1, pal, 0, 0, RASTER_SRCCOPY);
    const uint32 expectBk[4] = { 1, 0, 1, 0 };
    expectRow(mono2, 0, expectBk);

    // The same from a 24 bit source
    cRasterSurface rgb, mono3;
    rgb.createOwned(4, 1, cRasterFormat::makeBgr24());
    rgb.pokePixel(0, 0, 0x00FF0000);     // red
    rgb.pokePixel(1, 0, 0x0000FF00);     // green
    rgb.pokePixel(2, 0, 0x00FF0000);     // red
    rgb.pokePixel(3, 0, 0x00000000);     // black
    mono3.createOwned(4, 1, cRasterFormat::makePalette(1));
    mono3.blit(params, 0, 0, 4, 1, rgb, 0, 0, RASTER_SRCCOPY);
    expectRow(mono3, 0, expectBk);
}

// StretchBlt 2x up: every mode gives the same pixels (no block is merged)
static void test_stretchUp()
{
    cRasterSurface src, dst;
    src.createOwned(2, 2, cRasterFormat::makePalette(8));
    src.pokePixel(0, 0, 1);
    src.pokePixel(1, 0, 2);
    src.pokePixel(0, 1, 3);
    src.pokePixel(1, 1, 4);
    const char* const expect[4] = { "1122", "1122", "3344", "3344" };
    const uint32 modes[4] = { RASTER_BLACKONWHITE, RASTER_WHITEONBLACK,
                              RASTER_COLORONCOLOR, RASTER_HALFTONE };
    for (uint32 m = 0; m < 4; m++)
    {
        dst.createOwned(4, 4, cRasterFormat::makePalette(8));
        cRasterBlit params;
        params.stretchMode = modes[m];
        dst.stretchBlt(params, 0, 0, 4, 4, src, 0, 0, 2, 2, RASTER_SRCCOPY);
        expectDigits(dst, expect);
    }
}

// StretchBlt 2x down: COLORONCOLOR takes the corner, the merging modes combine
// each 2x2 block (AND, OR, average)
static void test_stretchDown()
{
    static const uint32 source[4][4] = {
        { 0x0F, 0x0E, 0x3C, 0x30 },
        { 0x0C, 0x07, 0x03, 0x00 },
        { 0xF0, 0xF1, 0x11, 0x22 },
        { 0x0A, 0x0B, 0x44, 0x55 }
    };
    cRasterSurface src, dst;
    src.createOwned(4, 4, cRasterFormat::makePalette(8));
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 4; x++)
            src.pokePixel(x, y, source[y][x]);

    const uint32 modes[4] = { RASTER_COLORONCOLOR, RASTER_BLACKONWHITE,
                              RASTER_WHITEONBLACK, RASTER_HALFTONE };
    const uint32 expect[4][4] = {
        { 0x0F, 0x3C, 0xF0, 0x11 },   // COLORONCOLOR
        { 0x04, 0x00, 0x00, 0x00 },   // BLACKONWHITE (AND)
        { 0x0F, 0x3F, 0xFB, 0x77 },   // WHITEONBLACK (OR)
        { 0x0C, 0x1C, 0x7E, 0x33 }    // HALFTONE (average, half up)
    };
    for (uint32 m = 0; m < 4; m++)
    {
        dst.createOwned(2, 2, cRasterFormat::makePalette(8));
        cRasterBlit params;
        params.stretchMode = modes[m];
        dst.stretchBlt(params, 0, 0, 2, 2, src, 0, 0, 4, 4, RASTER_SRCCOPY);
        expectPixel(dst, 0, 0, expect[m][0]);
        expectPixel(dst, 1, 0, expect[m][1]);
        expectPixel(dst, 0, 1, expect[m][2]);
        expectPixel(dst, 1, 1, expect[m][3]);
    }
}

// Negative extents mirror: the destination k-th pixel of |dw| is at dx - k for
// dw < 0, and a negative source width reads the source backwards
static void test_stretchMirror()
{
    cRasterSurface src, dst;
    src.createOwned(4, 1, cRasterFormat::makePalette(8));
    for (uint32 x = 0; x < 4; x++)
        src.pokePixel(x, 0, x + 1);
    const uint32 mirrored[4] = { 4, 3, 2, 1 };
    cRasterBlit params;

    dst.createOwned(4, 1, cRasterFormat::makePalette(8));
    dst.stretchBlt(params, 3, 0, -4, 1, src, 0, 0, 4, 1, RASTER_SRCCOPY);
    expectRow(dst, 0, mirrored);

    dst.fillAll(0);
    dst.stretchBlt(params, 0, 0, 4, 1, src, 3, 0, -4, 1, RASTER_SRCCOPY);
    expectRow(dst, 0, mirrored);

    // A vertical mirror of a 1x2 column
    cRasterSurface col, col2;
    col.createOwned(1, 2, cRasterFormat::makePalette(8));
    col.pokePixel(0, 0, 1);
    col.pokePixel(0, 1, 2);
    col2.createOwned(1, 2, cRasterFormat::makePalette(8));
    col2.stretchBlt(params, 0, 1, 1, -2, col, 0, 0, 1, 2, RASTER_SRCCOPY);
    expectPixel(col2, 0, 1, 1);
    expectPixel(col2, 0, 0, 2);
}

// BitBlt with a source that is the destination, in all four directions, against
// a copy-first reference
static void test_overlapBlit()
{
    const int32 offsets[4][2] = { { 2, 0 }, { -2, 0 }, { 0, 2 }, { 0, -2 } };
    for (uint32 k = 0; k < 4; k++)
    {
        cRasterSurface s;
        s.createOwned(8, 8, cRasterFormat::makePalette(8));
        uint32 ref[64];
        for (uint32 y = 0; y < 8; y++)
            for (uint32 x = 0; x < 8; x++)
            {
                uint32 v = (x * 7 + y * 13) & 0xFF;
                s.pokePixel(x, y, v);
                ref[y * 8 + x] = v;
            }
        uint32 block[16];
        for (uint32 j = 0; j < 4; j++)
            for (uint32 i = 0; i < 4; i++)
                block[j * 4 + i] = ref[(2 + j) * 8 + (2 + i)];
        for (uint32 j = 0; j < 4; j++)
            for (uint32 i = 0; i < 4; i++)
                ref[(2 + j + offsets[k][1]) * 8 + (2 + i + offsets[k][0])] = block[j * 4 + i];

        cRasterBlit params;
        s.blit(params, 2 + offsets[k][0], 2 + offsets[k][1], 4, 4, s, 2, 2, RASTER_SRCCOPY);
        for (uint32 y = 0; y < 8; y++)
            for (uint32 x = 0; x < 8; x++)
                expectPixel(s, x, y, ref[y * 8 + x]);
    }
}

// MaskBlt: the mask's 1 bits use SRCCOPY, the 0 bits DSTINVERT (MAKEROP4)
static void test_maskBlt()
{
    cRasterSurface src, dst, mask;
    src.createOwned(4, 1, cRasterFormat::makePalette(8));
    dst.createOwned(4, 1, cRasterFormat::makePalette(8));
    mask.createOwned(4, 1, cRasterFormat::makePalette(1));
    for (uint32 x = 0; x < 4; x++)
    {
        src.pokePixel(x, 0, 5 + x);
        dst.pokePixel(x, 0, 1 + x);
    }
    mask.pokePixel(0, 0, 1);
    mask.pokePixel(2, 0, 1);
    uint32 rop4 = ((RASTER_DSTINVERT >> 16) & 0xFF) << 24 | RASTER_SRCCOPY;   // MAKEROP4
    TESTS_ASSERT(rasterRop3Table(rasterRop4Foreground(rop4)) == rasterRop3Table(RASTER_SRCCOPY));
    TESTS_ASSERT(rasterRop3Table(rasterRop4Background(rop4)) == rasterRop3Table(RASTER_DSTINVERT));
    cRasterBlit params;
    dst.maskBlt(params, 0, 0, 4, 1, src, 0, 0, mask, 0, 0, rop4);
    const uint32 expect[4] = { 5, 0xFD, 7, 0xFB };
    expectRow(dst, 0, expect);
}

// TransparentBlt: the source pixels equal to the key are not copied
static void test_transparentBlt()
{
    cRasterSurface src, dst;
    src.createOwned(4, 1, cRasterFormat::makePalette(8));
    src.pokePixel(0, 0, 1);
    src.pokePixel(1, 0, 2);
    src.pokePixel(2, 0, 1);
    src.pokePixel(3, 0, 3);
    dst.createOwned(4, 1, cRasterFormat::makePalette(8));
    dst.fillAll(9);
    cRasterBlit params;
    // The default palette is the gray ramp: index 2 is (2,2,2)
    dst.transparentBlt(params, 0, 0, 4, 1, src, 0, 0, 4, 1, makeColor(2, 2, 2));
    const uint32 expect[4] = { 1, 9, 1, 3 };
    expectRow(dst, 0, expect);
}

// A mono pattern brush on a color surface, PatCopy over 4x2
// (see test_monoPatternBrush for the origin); here a solid brush and a
// raw pattern pixel are both checked
static void test_rawPatternAndSolid()
{
    cRasterSurface s;
    s.createOwned(4, 2, cRasterFormat::makePalette(8));
    cRasterBlit params;
    params.pattern = 6;
    s.patBlt(params, cRasterRect(0, 0, 4, 2), RASTER_PATCOPY);
    expectPixel(s, 3, 1, 6);
    cRasterBrush solid = cRasterBrush::makeSolid(4);
    params.brush = &solid;
    s.patBlt(params, cRasterRect(1, 0, 3, 1), RASTER_PATINVERT);
    expectPixel(s, 0, 0, 6);
    expectPixel(s, 1, 0, 6 ^ 4);
    expectPixel(s, 2, 0, 6 ^ 4);
    expectPixel(s, 3, 0, 6);
}

// Shapes and regions with a hatch brush: a Rectangle with a null pen fills one
// pixel less (its right and bottom columns stay), and a region fill follows the
// spans of the region
static void test_shapesWithBrushes()
{
    cRasterBrush brush = cRasterBrush::makeHatch(RASTER_HS_CROSS, 1);
    cRasterShapeStyle style;
    style.brush = &brush;
    style.bkMode = RASTER_OPAQUE;
    style.bkPixel = 2;
    for (uint32 origin = 0; origin < 2; origin++)
    {
        const char* const* grid = (origin == 0) ? hatchCases[4].origin0 : hatchCases[4].origin35;
        style.brushOriginX = (origin == 0) ? 0 : 3;
        style.brushOriginY = (origin == 0) ? 0 : 5;
        cRasterSurface s;
        s.createOwned(8, 8, cRasterFormat::makePalette(8));
        rasterRectangle(s, style, 0, 0, 8, 8);
        for (uint32 y = 0; y < 8; y++)
            for (uint32 x = 0; x < 8; x++)
                expectPixel(s, (int32)x, (int32)y,
                            (x < 7 && y < 7) ? (pixelFormat)(grid[y][x] - '0') : 0);
    }

    cRasterRegion region;
    region.setRect(2, 0, 6, 3);
    cRasterBrush vertical = cRasterBrush::makeHatch(RASTER_HS_VERTICAL, 1);
    cRasterBlit blit;
    blit.brush = &vertical;
    blit.bkColor = 2;
    blit.bkMode = RASTER_OPAQUE;
    cRasterSurface s;
    s.createOwned(8, 4, cRasterFormat::makePalette(8));
    rasterBrushFillRegion(s, blit, region, RASTER_R2_COPYPEN);
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 8; x++)
        {
            bool inside = (x >= 2) && (x < 6) && (y < 3);
            pixelFormat expect = 0;
            if (inside)
                expect = (x == 4) ? 1 : 2;
            expectPixel(s, (int32)x, (int32)y, expect);
        }
}

static void test_perfStretch()
{
    cRasterSurface src, dst;
    src.createOwned(640, 480, cRasterFormat::makeBgr24());
    dst.createOwned(1024, 768, cRasterFormat::makeBgr24());
    cRasterBlit params;
    uint64 t0 = cOS::getTickMilliseconds();
    dst.stretchBlt(params, 0, 0, 1024, 768, src, 0, 0, 640, 480, RASTER_SRCCOPY);
    dst.blit(params, 0, 0, 640, 480, src, 0, 0, RASTER_SRCCOPY);
    uint64 ms = cOS::getTickMilliseconds() - t0;
    cout << "stretch 1024x768 + blit 640x480: " << (uint32)ms << " ms" << endl;
#ifndef _DEBUG
    // Only optimized builds are held to the time bound: unoptimized code
    // on a shared machine is too slow and too noisy for a wall-clock limit.
    TESTS_ASSERT(ms < 200);
#endif
}

class cTestRasterBlit : public cTestObject
{
public:
    virtual void test()
    {
        test_namedRop3();
        test_allRop3Tables();
        test_hatchGrids();
        test_monoPatternBrush();
        test_monoColorRules();
        test_stretchUp();
        test_stretchDown();
        test_stretchMirror();
        test_overlapBlit();
        test_maskBlt();
        test_transparentBlt();
        test_rawPatternAndSolid();
        test_shapesWithBrushes();
        test_perfStretch();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterBlit g_globalTestRasterBlit;
