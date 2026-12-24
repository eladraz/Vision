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
 * test_rasterOps.cpp
 *
 * Tests of the drawing functions of cRasterSurface: the ROP2 pixel,
 * span, line and rectangle functions and the ROP3 patBlt/bitBlt functions. The
 * fast functions are compared pixel by pixel with a reference loop written with
 * peekPixel/pokePixel and the ROP evaluators. The expected values are hand
 * computed. The last test prints timings only.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "testUtils.h"
#include "tests.h"

class cTestRasterOps : public cTestObject
{
public:
    // The eight formats of the surface
    static cRasterFormat formatAt(uint32 index)
    {
        switch (index)
        {
        case 0: return cRasterFormat::makePalette(1);
        case 1: return cRasterFormat::makePalette(4);
        case 2: return cRasterFormat::makePalette(8);
        case 3: return cRasterFormat::makeRgb555();
        case 4: return cRasterFormat::makeRgb565();
        case 5: return cRasterFormat::makeBgr24();
        case 6: return cRasterFormat::makeBgrx32();
        default: return cRasterFormat::makeBgra32();
        }
    }

    // Fill the whole surface with pseudo-random raw pixels
    static void fillRandom(cRasterSurface& s, uint32& seed)
    {
        uint32 mask = s.getFormat().pixelMask();
        for (uint32 y = 0; y < s.getHeight(); y++)
            for (uint32 x = 0; x < s.getWidth(); x++)
                s.pokePixel(x, y, ((nextRandom(seed) << 16) ^ nextRandom(seed)) & mask);
    }

    // Compare two surfaces of the same size pixel by pixel
    static void assertSame(const cRasterSurface& a, const cRasterSurface& b)
    {
        TESTS_ASSERT_EQUAL(a.getWidth(), b.getWidth());
        TESTS_ASSERT_EQUAL(a.getHeight(), b.getHeight());
        for (uint32 y = 0; y < a.getHeight(); y++)
        {
            for (uint32 x = 0; x < a.getWidth(); x++)
            {
                pixelFormat va = 0, vb = 0;
                TESTS_ASSERT(a.peekPixel(x, y, va));
                TESTS_ASSERT(b.peekPixel(x, y, vb));
                TESTS_ASSERT_EQUAL(va, vb);
            }
        }
    }

    // The value of one pixel
    static pixelFormat at(const cRasterSurface& s, uint32 x, uint32 y)
    {
        pixelFormat v = 0;
        TESTS_ASSERT(s.peekPixel(x, y, v));
        return v;
    }

    void test_rop2()
    {
        cRasterSurface s;
        for (uint32 f = 0; f < 8; f++)
        {
            cRasterFormat format = formatAt(f);
            uint32 mask = format.pixelMask();
            uint32 values[4] = { 0, mask, 0xA5A5A5A5u & mask, 0x3C3C3C3Cu & mask };
            s.createOwned(2, 1, format);
            for (uint32 rop = RASTER_R2_BLACK; rop <= RASTER_R2_WHITE; rop++)
            {
                for (uint32 p = 0; p < 4; p++)
                {
                    for (uint32 d = 0; d < 4; d++)
                    {
                        s.pokePixel(0, 0, values[d]);
                        uint32 dst = at(s, 0, 0);
                        s.setPixel(0, 0, values[p], rop);
                        TESTS_ASSERT_EQUAL(at(s, 0, 0), rasterRop2Eval(rop, values[p], dst) & mask);
                    }
                }
            }
        }

        // 1 bpp truth table spot checks
        s.createOwned(1, 1, cRasterFormat::makePalette(1));
        s.pokePixel(0, 0, 1);
        s.setPixel(0, 0, 1, RASTER_R2_XORPEN);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 0u);
        s.pokePixel(0, 0, 0);
        s.setPixel(0, 0, 0, RASTER_R2_NOT);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 1u);
        s.setPixel(0, 0, 0, RASTER_R2_WHITE);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 1u);
        s.setPixel(0, 0, 1, RASTER_R2_BLACK);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 0u);
        s.pokePixel(0, 0, 1);
        s.setPixel(0, 0, 1, RASTER_R2_MASKPEN);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 1u);
        s.setPixel(0, 0, 0, RASTER_R2_MASKPEN);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 0u);
    }

    void test_hline()
    {
        const int32 W = 40;
        cRasterSurface s1;
        cRasterSurface s2;
        for (uint32 f = 0; f < 8; f++)
        {
            cRasterFormat format = formatAt(f);
            uint32 mask = format.pixelMask();
            s1.createOwned(W, 1, format);
            s2.createOwned(W, 1, format);
            uint32 seed = 99 + f;
            cSArray<pixelFormat> pattern;
            pattern.changeSize(W, false);
            for (int32 x = 0; x < W; x++)
            {
                pattern[x] = ((nextRandom(seed) << 16) ^ nextRandom(seed)) & mask;
            }
            for (int32 x0 = -3; x0 <= W + 5; x0++)
            {
                for (int32 x1 = x0 - 1; x1 <= W + 5; x1++)
                {
                    const uint32 ropList[2] = { RASTER_R2_COPYPEN, RASTER_R2_XORPEN };
                    for (uint32 k = 0; k < 2; k++)
                    {
                        uint32 rop = ropList[k];
                        uint32 pen = (x0 * 31 + x1 * 17 + 5) & mask;
                        for (int32 x = 0; x < W; x++)
                        {
                            s1.pokePixel(x, 0, pattern[x]);
                            s2.pokePixel(x, 0, pattern[x]);
                        }
                        s1.hline(x0, x1, 0, pen, rop);
                        for (int32 x = x0; x < x1; x++)
                        {
                            if ((x < 0) || (x >= W))
                                continue;
                            pixelFormat d = at(s2, x, 0);
                            s2.pokePixel(x, 0, rasterRop2Eval(rop, pen, d) & mask);
                        }
                        assertSame(s1, s2);
                    }
                    // XOR twice restores the line
                    for (int32 x = 0; x < W; x++)
                        s1.pokePixel(x, 0, pattern[x]);
                    s1.hline(x0, x1, 0, 0x5A & mask, RASTER_R2_XORPEN);
                    s1.hline(x0, x1, 0, 0x5A & mask, RASTER_R2_XORPEN);
                    for (int32 x = 0; x < W; x++)
                        TESTS_ASSERT_EQUAL(at(s1, x, 0), pattern[x]);
                }
            }
        }
    }

    // The 2-rectangle clip of the surface used by the vline and fillRect tests
    static bool inClip(int32 x, int32 y)
    {
        static const cRasterRect clip[2] = { cRasterRect(1, 1, 6, 9), cRasterRect(6, 0, 11, 10) };
        return clip[0].contains(x, y) || clip[1].contains(x, y);
    }

    void test_vlineFillRect()
    {
        const uint32 W = 12;
        const uint32 H = 10;
        cRasterSurface s1;
        cRasterSurface s2;
        cRasterRect clip[2] = { cRasterRect(1, 1, 6, 9), cRasterRect(6, 0, 11, 10) };
        uint32 seed = 4242;
        for (uint32 f = 0; f < 8; f++)
        {
            cRasterFormat format = formatAt(f);
            uint32 mask = format.pixelMask();
            s1.createOwned(W, H, format);
            s2.createOwned(W, H, format);
            s1.setClipRects(clip, 2);
            s2.setClipRects(clip, 2);

            // vline
            for (int32 x = -2; x <= (int32)W + 1; x++)
            {
                for (int32 y0 = -2; y0 <= (int32)H + 1; y0++)
                {
                    for (int32 y1 = y0 - 1; y1 <= (int32)H + 1; y1 += 2)
                    {
                        uint32 rop = (x & 1) ? RASTER_R2_XORPEN : RASTER_R2_COPYPEN;
                        fillRandom(s1, seed);
                        for (uint32 yy = 0; yy < H; yy++)
                            for (uint32 xx = 0; xx < W; xx++)
                                s2.pokePixel(xx, yy, at(s1, xx, yy));
                        s1.vline(x, y0, y1, 0x9 & mask, rop);
                        for (int32 y = y0; y < y1; y++)
                        {
                            if ((x < 0) || (y < 0) || (x >= (int32)W) || (y >= (int32)H))
                                continue;
                            if (!inClip(x, y))
                                continue;
                            pixelFormat d = at(s2, x, y);
                            s2.pokePixel(x, y, rasterRop2Eval(rop, 0x9 & mask, d) & mask);
                        }
                        assertSame(s1, s2);
                    }
                }
            }

            // fillRect with random rectangles, partly outside, empty or negative
            for (uint32 i = 0; i < 1500; i++)
            {
                int32 l = (int32)(nextRandom(seed) % 17) - 3;
                int32 t = (int32)(nextRandom(seed) % 15) - 3;
                int32 r = l + (int32)(nextRandom(seed) % 17) - 1;
                int32 b = t + (int32)(nextRandom(seed) % 15) - 1;
                uint32 rop = (i & 1) ? RASTER_R2_XORPEN : RASTER_R2_MERGEPEN;
                cRasterRect rect(l, t, r, b);
                fillRandom(s1, seed);
                for (uint32 yy = 0; yy < H; yy++)
                    for (uint32 xx = 0; xx < W; xx++)
                        s2.pokePixel(xx, yy, at(s1, xx, yy));
                s1.fillRect(rect, 0x6 & mask, rop);
                for (int32 y = 0; y < (int32)H; y++)
                {
                    for (int32 x = 0; x < (int32)W; x++)
                    {
                        if (!rect.contains(x, y) || !inClip(x, y))
                            continue;
                        pixelFormat d = at(s2, x, y);
                        s2.pokePixel(x, y, rasterRop2Eval(rop, 0x6 & mask, d) & mask);
                    }
                }
                assertSame(s1, s2);
            }
        }
    }

    void test_writeSpan()
    {
        cRasterSurface s;
        s.createOwned(8, 1, cRasterFormat::makePalette(8));
        pixelFormat src[4] = { 1, 2, 3, 4 };

        s.fillAll(0x10);
        s.writeSpan(-2, 0, 4, src);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 3u);
        TESTS_ASSERT_EQUAL(at(s, 1, 0), 4u);
        TESTS_ASSERT_EQUAL(at(s, 2, 0), 0x10u);
        TESTS_ASSERT_EQUAL(at(s, 7, 0), 0x10u);

        s.fillAll(0x10);
        s.writeSpan(6, 0, 4, src, RASTER_R2_COPYPEN);
        TESTS_ASSERT_EQUAL(at(s, 5, 0), 0x10u);
        TESTS_ASSERT_EQUAL(at(s, 6, 0), 1u);
        TESTS_ASSERT_EQUAL(at(s, 7, 0), 2u);

        s.fillAll(0x10);
        s.writeSpan(0, 0, 4, src, RASTER_R2_XORPEN);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 0x11u);
        TESTS_ASSERT_EQUAL(at(s, 1, 0), 0x12u);
        TESTS_ASSERT_EQUAL(at(s, 2, 0), 0x13u);
        TESTS_ASSERT_EQUAL(at(s, 3, 0), 0x14u);
        TESTS_ASSERT_EQUAL(at(s, 4, 0), 0x10u);

        s.fillAll(0x10);
        s.writeSpan(0, 0, 0, src);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 0x10u);
    }

    void test_patBlt()
    {
        cRasterSurface s;
        s.createOwned(8, 1, cRasterFormat::makePalette(8));
        s.fillAll(0x77);
        s.patBlt(cRasterRect(1, 0, 4, 1), RASTER_PATCOPY, 0x3C);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 0x77u);
        TESTS_ASSERT_EQUAL(at(s, 1, 0), 0x3Cu);
        TESTS_ASSERT_EQUAL(at(s, 3, 0), 0x3Cu);
        TESTS_ASSERT_EQUAL(at(s, 4, 0), 0x77u);

        s.createOwned(2, 1, cRasterFormat::makePalette(8));
        s.fillAll(0x0F);
        s.patBlt(cRasterRect(0, 0, 2, 1), RASTER_PATINVERT, 0xFF);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 0xF0u);

        s.createOwned(2, 1, cRasterFormat::makePalette(4));
        s.fillAll(0x3);
        s.patBlt(cRasterRect(0, 0, 2, 1), RASTER_DSTINVERT);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 0xCu);

        s.createOwned(2, 1, cRasterFormat::makeRgb565());
        s.fillAll(0x1234);
        s.patBlt(cRasterRect(0, 0, 2, 1), RASTER_DSTINVERT);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 0xEDCBu);

        // BLACKNESS is 0 and WHITENESS is the all ones value, for every depth
        const uint32 whites[6] = { 0x1, 0xF, 0xFF, 0xFFFF, 0xFFFFFF, 0xFFFFFFFF };
        for (uint32 i = 0; i < 6; i++)
        {
            cRasterFormat format = (i == 0) ? cRasterFormat::makePalette(1) :
                                   (i == 1) ? cRasterFormat::makePalette(4) :
                                   (i == 2) ? cRasterFormat::makePalette(8) :
                                   (i == 3) ? cRasterFormat::makeRgb565() :
                                   (i == 4) ? cRasterFormat::makeBgr24() :
                                              cRasterFormat::makeBgrx32();
            s.createOwned(1, 1, format);
            s.fillAll(format.pixelMask());
            s.patBlt(cRasterRect(0, 0, 1, 1), RASTER_WHITENESS);
            TESTS_ASSERT_EQUAL(at(s, 0, 0), whites[i]);
            s.patBlt(cRasterRect(0, 0, 1, 1), RASTER_BLACKNESS);
            TESTS_ASSERT_EQUAL(at(s, 0, 0), 0u);
        }

        // Every named ROP3 against the evaluator, every depth
        const uint32 named[15] = {
            RASTER_SRCCOPY, RASTER_SRCPAINT, RASTER_SRCAND, RASTER_SRCINVERT,
            RASTER_SRCERASE, RASTER_NOTSRCCOPY, RASTER_NOTSRCERASE, RASTER_MERGECOPY,
            RASTER_MERGEPAINT, RASTER_PATCOPY, RASTER_PATPAINT, RASTER_PATINVERT,
            RASTER_DSTINVERT, RASTER_BLACKNESS, RASTER_WHITENESS };
        uint32 seed = 5;
        for (uint32 f = 0; f < 8; f++)
        {
            cRasterFormat format = formatAt(f);
            uint32 mask = format.pixelMask();
            s.createOwned(5, 3, format);
            for (uint32 c = 0; c < 15; c++)
            {
                fillRandom(s, seed);
                cRasterSurface before;
                before.createOwned(5, 3, format);
                for (uint32 y = 0; y < 3; y++)
                    for (uint32 x = 0; x < 5; x++)
                        before.pokePixel(x, y, at(s, x, y));
                uint32 pattern = 0xAC & mask;
                s.patBlt(cRasterRect(0, 0, 5, 3), named[c], pattern);
                for (uint32 y = 0; y < 3; y++)
                    for (uint32 x = 0; x < 5; x++)
                        TESTS_ASSERT_EQUAL(at(s, x, y), rasterRop3Eval(named[c], pattern, 0, at(before, x, y)) & mask);
            }
        }
    }

    // A copy of the rectangle (sx, sy, w, h) of 'src' onto 'dst' at (dx, dy) with
    // SRCCOPY is checked pixel by pixel; the other pixels of 'dst' are unchanged.
    static void checkBlock(const cRasterSurface& src, cRasterSurface& dst,
                           int32 dx, int32 dy, int32 w, int32 h, int32 sx, int32 sy)
    {
        cRasterSurface before;
        before.createOwned(dst.getWidth(), dst.getHeight(), dst.getFormat());
        for (uint32 y = 0; y < dst.getHeight(); y++)
            for (uint32 x = 0; x < dst.getWidth(); x++)
                before.pokePixel(x, y, at(dst, x, y));

        dst.bitBlt(dx, dy, w, h, src, sx, sy, RASTER_SRCCOPY);

        for (int32 y = 0; y < (int32)dst.getHeight(); y++)
        {
            for (int32 x = 0; x < (int32)dst.getWidth(); x++)
            {
                bool inside = (x >= dx) && (x < dx + w) && (y >= dy) && (y < dy + h);
                pixelFormat expected = inside ? at(src, sx + x - dx, sy + y - dy)
                                              : at(before, x, y);
                TESTS_ASSERT_EQUAL(at(dst, x, y), expected);
            }
        }
    }

    void test_bitBltSame()
    {
        uint32 seed = 31;
        for (uint32 f = 0; f < 8; f++)
        {
            cRasterFormat format = formatAt(f);
            for (uint32 orient = 0; orient < 2; orient++)
            {
                cRasterSurface src;
                cRasterSurface dst;
                src.createOwned(13, 9, format, orient == 0);
                dst.createOwned(20, 12, format, orient != 0);
                fillRandom(src, seed);
                fillRandom(dst, seed);
                checkBlock(src, dst, 5, 4, 7, 5, 3, 2);
                checkBlock(src, dst, 0, 0, 13, 9, 0, 0);
            }
        }
    }

    void test_bitBltOverlap()
    {
        cRasterSurface s;
        s.createOwned(8, 1, cRasterFormat::makePalette(8));
        for (uint32 x = 0; x < 8; x++) s.pokePixel(x, 0, x + 1);
        s.bitBlt(1, 0, 7, 1, s, 0, 0);
        uint32 right[8] = { 1, 1, 2, 3, 4, 5, 6, 7 };
        for (uint32 x = 0; x < 8; x++) TESTS_ASSERT_EQUAL(at(s, x, 0), right[x]);

        for (uint32 x = 0; x < 8; x++) s.pokePixel(x, 0, x + 1);
        s.bitBlt(0, 0, 7, 1, s, 1, 0);
        uint32 left[8] = { 2, 3, 4, 5, 6, 7, 8, 8 };
        for (uint32 x = 0; x < 8; x++) TESTS_ASSERT_EQUAL(at(s, x, 0), left[x]);

        cRasterSurface column;
        column.createOwned(1, 4, cRasterFormat::makePalette(8));
        for (uint32 y = 0; y < 4; y++) column.pokePixel(0, y, y + 1);
        column.bitBlt(0, 1, 1, 3, column, 0, 0);
        uint32 down[4] = { 1, 1, 2, 3 };
        for (uint32 y = 0; y < 4; y++) TESTS_ASSERT_EQUAL(at(column, 0, y), down[y]);

        for (uint32 y = 0; y < 4; y++) column.pokePixel(0, y, y + 1);
        column.bitBlt(0, 0, 1, 3, column, 0, 1);
        uint32 up[4] = { 2, 3, 4, 4 };
        for (uint32 y = 0; y < 4; y++) TESTS_ASSERT_EQUAL(at(column, 0, y), up[y]);
    }

    void test_bitBltSource()
    {
        cRasterSurface src;
        src.createOwned(8, 1, cRasterFormat::makePalette(8));
        for (uint32 x = 0; x < 8; x++) src.pokePixel(x, 0, x + 1);

        cRasterSurface dst;
        dst.createOwned(8, 1, cRasterFormat::makePalette(8));

        dst.fillAll(0x40);
        dst.bitBlt(0, 0, 4, 1, src, -2, 0);
        uint32 a[8] = { 0x40, 0x40, 1, 2, 0x40, 0x40, 0x40, 0x40 };
        for (uint32 x = 0; x < 8; x++) TESTS_ASSERT_EQUAL(at(dst, x, 0), a[x]);

        dst.fillAll(0x40);
        dst.bitBlt(6, 0, 4, 1, src, 6, 0);
        uint32 b[8] = { 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 7, 8 };
        for (uint32 x = 0; x < 8; x++) TESTS_ASSERT_EQUAL(at(dst, x, 0), b[x]);

        dst.fillAll(0x40);
        dst.bitBlt(0, 0, 0, 1, src, 0, 0);
        dst.bitBlt(0, 0, 1, 0, src, 0, 0);
        for (uint32 x = 0; x < 8; x++) TESTS_ASSERT_EQUAL(at(dst, x, 0), 0x40u);

        dst.fillAll(0x40);
        dst.bitBlt(-2, 0, 4, 1, src, 0, 0);
        TESTS_ASSERT_EQUAL(at(dst, 0, 0), 3u);
        TESTS_ASSERT_EQUAL(at(dst, 1, 0), 4u);
        TESTS_ASSERT_EQUAL(at(dst, 2, 0), 0x40u);

        dst.fillAll(0x40);
        cRasterRect clipOne(0, 0, 3, 1);
        dst.setClipRects(&clipOne, 1);
        dst.bitBlt(0, 0, 8, 1, src, 0, 0);
        TESTS_ASSERT_EQUAL(at(dst, 2, 0), 3u);
        TESTS_ASSERT_EQUAL(at(dst, 3, 0), 0x40u);
        dst.clearClip();
    }

    void test_bitBltRops()
    {
        cRasterSurface src;
        cRasterSurface dst;
        src.createOwned(1, 1, cRasterFormat::makePalette(8));
        dst.createOwned(1, 1, cRasterFormat::makePalette(8));
        const uint32 S = 0x5B;
        const uint32 P = 0xAC;
        const uint32 D = 0x66;
        src.pokePixel(0, 0, S);
        // The 15 named codes and every one of the 256 truth tables
        for (uint32 t = 0; t < 256; t++)
        {
            uint32 code = t << 16;
            dst.pokePixel(0, 0, D);
            dst.bitBlt(0, 0, 1, 1, src, 0, 0, code, P);
            TESTS_ASSERT_EQUAL(at(dst, 0, 0), rasterRop3Eval(code, P, S, D) & 0xFF);
        }
        const uint32 named[3] = { RASTER_SRCCOPY, RASTER_SRCINVERT, RASTER_MERGECOPY };
        for (uint32 c = 0; c < 3; c++)
        {
            dst.pokePixel(0, 0, D);
            dst.bitBlt(0, 0, 1, 1, src, 0, 0, named[c], P);
            TESTS_ASSERT_EQUAL(at(dst, 0, 0), rasterRop3Eval(named[c], P, S, D) & 0xFF);
        }

        // A source-less ROP never touches the source, even an empty one
        cRasterSurface empty;
        dst.pokePixel(0, 0, D);
        dst.bitBlt(0, 0, 1, 1, empty, 0, 0, RASTER_PATCOPY, 0x3C);
        TESTS_ASSERT_EQUAL(at(dst, 0, 0), 0x3Cu);
        TESTS_ASSERT_EQUAL(empty.getWidth(), 0u);
        TESTS_ASSERT(empty.bits() == NULL);
    }

    void test_convert()
    {
        cRasterSurface src;
        cRasterSurface dst;

        src.createOwned(1, 1, cRasterFormat::makeBgr24());
        src.pokePixel(0, 0, 0x00FF0000);
        dst.createOwned(1, 1, cRasterFormat::makeRgb565());
        dst.bitBlt(0, 0, 1, 1, src, 0, 0);
        TESTS_ASSERT_EQUAL(at(dst, 0, 0), 0xF800u);

        dst.createOwned(1, 1, cRasterFormat::makePalette(8));
        color pal[2];
        pal[0].red = 0; pal[0].green = 0; pal[0].blue = 0; pal[0].alpha = 0;
        pal[1].red = 255; pal[1].green = 0; pal[1].blue = 0; pal[1].alpha = 0;
        dst.setPalette(pal, 2);
        dst.bitBlt(0, 0, 1, 1, src, 0, 0);
        TESTS_ASSERT_EQUAL(at(dst, 0, 0), 1u);

        cRasterSurface one;
        one.createOwned(2, 1, cRasterFormat::makePalette(1));
        color two[2];
        two[0].red = 255; two[0].green = 0; two[0].blue = 0; two[0].alpha = 0;
        two[1].red = 0; two[1].green = 0; two[1].blue = 255; two[1].alpha = 0;
        one.setPalette(two, 2);
        one.pokePixel(0, 0, 0);
        one.pokePixel(1, 0, 1);
        cRasterSurface rgb;
        rgb.createOwned(2, 1, cRasterFormat::makeBgr24());
        rgb.bitBlt(0, 0, 2, 1, one, 0, 0);
        TESTS_ASSERT_EQUAL(at(rgb, 0, 0), 0x00FF0000u);
        TESTS_ASSERT_EQUAL(at(rgb, 1, 0), 0x000000FFu);

        cRasterSurface white;
        white.createOwned(1, 1, cRasterFormat::makeRgb565());
        white.pokePixel(0, 0, 0xFFFF);
        cRasterSurface bgra;
        bgra.createOwned(1, 1, cRasterFormat::makeBgra32());
        bgra.bitBlt(0, 0, 1, 1, white, 0, 0);
        TESTS_ASSERT_EQUAL(at(bgra, 0, 0), 0xFFFFFFFFu);
    }

    void test_clipDraw()
    {
        cRasterSurface s;
        s.createOwned(8, 2, cRasterFormat::makePalette(8));
        cRasterRect rects[2] = { cRasterRect(0, 0, 2, 2), cRasterRect(4, 0, 6, 2) };
        s.setClipRects(rects, 2);
        s.fillAll(0);
        s.hline(0, 8, 0, 1);
        TESTS_ASSERT_EQUAL(at(s, 0, 0), 1u);
        TESTS_ASSERT_EQUAL(at(s, 1, 0), 1u);
        TESTS_ASSERT_EQUAL(at(s, 2, 0), 0u);
        TESTS_ASSERT_EQUAL(at(s, 3, 0), 0u);
        TESTS_ASSERT_EQUAL(at(s, 4, 0), 1u);
        TESTS_ASSERT_EQUAL(at(s, 5, 0), 1u);
        TESTS_ASSERT_EQUAL(at(s, 6, 0), 0u);

        s.setPixel(2, 0, 9);
        TESTS_ASSERT_EQUAL(at(s, 2, 0), 0u);

        s.setClipRects(NULL, 0);
        s.hline(0, 8, 1, 2);
        for (uint32 x = 0; x < 8; x++)
            TESTS_ASSERT_EQUAL(at(s, x, 1), 0u);

        s.clearClip();
        s.hline(0, 8, 1, 2);
        for (uint32 x = 0; x < 8; x++)
            TESTS_ASSERT_EQUAL(at(s, x, 1), 2u);
    }

    void test_dirtyDraw()
    {
        cRasterSurface s;
        s.createOwned(8, 4, cRasterFormat::makePalette(8));
        TESTS_ASSERT(s.getDirty().isEmpty());
        s.fillRect(cRasterRect(2, 1, 5, 3), 7);
        TESTS_ASSERT(s.getDirty() == cRasterRect(2, 1, 5, 3));
        s.setPixel(7, 0, 7);
        TESTS_ASSERT(s.getDirty() == cRasterRect(2, 0, 8, 3));
        s.clearDirty();
        s.fillRect(cRasterRect(20, 20, 25, 25), 7);
        TESTS_ASSERT(s.getDirty().isEmpty());
    }

    // The fill and copy fast paths against the per-pixel path (the same
    // operation done pixel by pixel with pokePixel / peekPixel), for every
    // format, orientation, an unaligned external buffer and a clip list
    void test_fastPaths()
    {
        for (uint32 f = 0; f < 8; f++)
        {
            cRasterFormat format = formatAt(f);
            uint32 mask = format.pixelMask();
            for (uint32 variant = 0; variant < 4; variant++)
            {
                bool bottomUp = (variant & 1) != 0;
                bool clipped = (variant & 2) != 0;
                uint32 seed = 77 + f * 5 + variant;
                cRasterSurface a, ref, src;
                // 'a' is an external buffer at an odd address with a larger stride
                uint32 stride = rasterBytesPerLine(37, format.bitsPerPixel, 1) + 5;
                cSArray<uint8> raw;
                raw.changeSize(stride * 9 + 3, false);
                for (uint32 i = 0; i < raw.getSize(); i++)
                    raw[i] = 0xEE;
                a.attachExternal(raw.getBuffer() + 1, 37, 9, format, stride, bottomUp);
                ref.createOwned(37, 9, format, bottomUp);
                src.createOwned(37, 9, format, !bottomUp);
                fillRandom(src, seed);
                for (uint32 y = 0; y < 9; y++)
                    for (uint32 x = 0; x < 37; x++)
                    {
                        pixelFormat v = 0;
                        src.peekPixel(x, y, v);
                        a.pokePixel(x, y, v ^ 0x15);
                        ref.pokePixel(x, y, v ^ 0x15);
                    }
                if (clipped)
                {
                    cRasterRect clip[2] = { cRasterRect(2, 1, 9, 8), cRasterRect(11, 0, 30, 4) };
                    a.setClipRects(clip, 2);
                    ref.setClipRects(clip, 2);
                }
                // fill (COPYPEN), partly outside
                cRasterRect fr(-4, 2, 33, 7);
                pixelFormat pen = 0xA5C3E1u & mask;
                a.fillRect(fr, pen, RASTER_R2_COPYPEN);
                for (int32 y = 0; y < 9; y++)
                    for (int32 x = 0; x < 37; x++)
                    {
                        bool inside = (x >= fr.left) && (x < fr.right) && (y >= fr.top) && (y < fr.bottom);
                        if (inside && (!clipped ||
                            (x >= 2 && x < 9 && y >= 1 && y < 8) ||
                            (x >= 11 && x < 30 && y >= 0 && y < 4)))
                            ref.pokePixel(x, y, pen);
                    }
                assertSame(a, ref);
                // copy (SRCCOPY) from a surface of the other orientation
                a.bitBlt(-3, 1, 30, 20, src, 2, -1, RASTER_SRCCOPY);
                for (int32 y = 0; y < 9; y++)
                    for (int32 x = 0; x < 37; x++)
                    {
                        // source (2,-1) moves to (-3,1): the clipped top row
                        // puts source row 0 on destination row 2
                        int32 sx = x + 5;
                        int32 sy = y - 2;
                        bool inside = (x >= 0) && (x < 27) && (y >= 2) && (y < 9);
                        if (inside && (!clipped ||
                            (x >= 2 && x < 9 && y >= 1 && y < 8) ||
                            (x >= 11 && x < 30 && y >= 0 && y < 4)))
                        {
                            pixelFormat v = 0;
                            src.peekPixel(sx, sy, v);
                            ref.pokePixel(x, y, v);
                        }
                    }
                assertSame(a, ref);
                // the bytes outside the 37x9 area of the external buffer are intact
                TESTS_ASSERT_EQUAL((uint32)raw[0], 0xEEu);
                TESTS_ASSERT_EQUAL((uint32)raw[raw.getSize() - 1], 0xEEu);
            }
        }
    }

    // Coordinates near the 32 bit limits must not wrap around
    void test_hugeCoordinates()
    {
        cRasterSurface a, b;
        a.createOwned(8, 8, cRasterFormat::makePalette(8));
        b.createOwned(8, 8, cRasterFormat::makePalette(8));
        b.fillAll(9);
        a.setPixel(0x7FFFFFFF, 0, 5);
        a.hline(0x7FFFFFF0, 0x7FFFFFFF, 0, 5);
        a.vline(0x7FFFFFFF, 0, 8, 5);
        a.fillRect(cRasterRect(-0x7FFFFFFF - 1, -0x7FFFFFFF - 1, 0x7FFFFFFF, 0x7FFFFFFF), 6, RASTER_R2_COPYPEN);
        pixelFormat v = 0;
        for (int32 y = 0; y < 8; y++)
            for (int32 x = 0; x < 8; x++)
            {
                a.peekPixel(x, y, v);
                TESTS_ASSERT_EQUAL(v, 6u);
            }
        a.clearDirty();
        a.bitBlt(0x7FFFFFFF, 0, 0x7FFFFFFF, 8, b, 0, 0, RASTER_SRCCOPY);
        a.bitBlt(0, 0, 0x7FFFFFFF, 0x7FFFFFFF, b, 0x7FFFFFFF, 0, RASTER_SRCCOPY);
        a.bitBlt(-0x7FFFFFFF, 0, 0x7FFFFFFF, 8, b, 0, 0, RASTER_SRCCOPY);
        a.bitBlt(0, 0, 0x7FFFFFFF, 0x7FFFFFFF, b, -0x7FFFFFFF, -0x7FFFFFFF, RASTER_SRCCOPY);
        a.patBlt(cRasterRect(-0x7FFFFFFF - 1, 0, 0x7FFFFFFF, 1), RASTER_PATCOPY, 1);
        a.peekPixel(7, 0, v);
        TESTS_ASSERT_EQUAL(v, 1u);
        a.peekPixel(7, 1, v);
        TESTS_ASSERT_EQUAL(v, 6u);
        // same surface, whole-surface rectangle
        a.bitBlt(1, 1, 0x7FFFFFFF, 0x7FFFFFFF, a, 0, 0, RASTER_SRCCOPY);
        a.peekPixel(7, 7, v);
        TESTS_ASSERT_EQUAL(v, 6u);
    }

    // Two 8 bpp surfaces with different palettes: the copy goes through the colors
    void test_palettesDiffer()
    {
        cRasterSurface a, b;
        a.createOwned(2, 1, cRasterFormat::makePalette(8));
        b.createOwned(2, 1, cRasterFormat::makePalette(8));
        color pa[2], pb[2];
        pa[0].red = 255; pa[0].green = 0; pa[0].blue = 0; pa[0].alpha = 0;
        pa[1].red = 0; pa[1].green = 0; pa[1].blue = 255; pa[1].alpha = 0;
        pb[0] = pa[1];
        pb[1] = pa[0];
        a.setPalette(pa, 2);
        b.setPalette(pb, 2);
        b.pokePixel(0, 0, 0);   // blue in b
        b.pokePixel(1, 0, 1);   // red in b
        a.bitBlt(0, 0, 2, 1, b, 0, 0, RASTER_SRCCOPY);
        pixelFormat v = 0;
        a.peekPixel(0, 0, v);
        TESTS_ASSERT_EQUAL(v, 1u);   // blue is index 1 in a
        a.peekPixel(1, 0, v);
        TESTS_ASSERT_EQUAL(v, 0u);
    }

    void test_timing()
    {
        // Timings only (no assertion)
        cRasterSurface a;
        cRasterSurface b;
        a.createOwned(1024, 768, cRasterFormat::makeBgrx32());
        b.createOwned(1024, 768, cRasterFormat::makeBgrx32());
        uint64 t0 = cOS::getTickMilliseconds();
        for (uint32 i = 0; i < 100; i++)
            a.bitBlt(0, 0, 1024, 768, b, 0, 0, RASTER_SRCCOPY);
        uint64 t1 = cOS::getTickMilliseconds();
        for (uint32 i = 0; i < 100; i++)
            a.fillRect(cRasterRect(0, 0, 1024, 768), 0x55, RASTER_R2_XORPEN);
        uint64 t2 = cOS::getTickMilliseconds();
        for (uint32 i = 0; i < 100; i++)
            a.fillRect(cRasterRect(0, 0, 1024, 768), 0x55, RASTER_R2_COPYPEN);
        uint64 t3 = cOS::getTickMilliseconds();
        cRasterSurface p;
        p.createOwned(1024, 768, cRasterFormat::makePalette(8));
        for (uint32 i = 0; i < 100; i++)
            for (int32 y = 0; y < 768; y++)
                p.hline(0, 1024, y, 3, RASTER_R2_XORPEN);
        uint64 t4 = cOS::getTickMilliseconds();
        cout << endl << "timing ms: bitBlt x100 " << (uint32)(t1 - t0)
             << ", fillRect XOR x100 " << (uint32)(t2 - t1)
             << ", fillRect COPYPEN x100 " << (uint32)(t3 - t2)
             << ", hline 8bpp XOR x100 " << (uint32)(t4 - t3) << endl;
    }

    virtual void test()
    {
        test_rop2();
        test_hline();
        test_vlineFillRect();
        test_writeSpan();
        test_patBlt();
        test_bitBltSame();
        test_bitBltOverlap();
        test_bitBltSource();
        test_bitBltRops();
        test_convert();
        test_clipDraw();
        test_dirtyDraw();
        test_fastPaths();
        test_hugeCoordinates();
        test_palettesDiffer();
        test_timing();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterOps g_globalTestRasterOps;
