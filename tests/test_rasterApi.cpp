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
 * test_rasterApi.cpp
 *
 * Compile and inline-logic test of the raster headers: rectangles, the
 * pixel format descriptor, the DIB line size, the 16 ROP2 and the ROP3 codes and
 * their evaluators. It does not need the raster surface implementation, it only
 * checks that Vision/raster/rasterSurface.h compiles with the rest of Vision.
 * The surface tests are in test_rasterSurface.cpp and the files next to it.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "testUtils.h"
#include "tests.h"

// Pseudo-random operand words
static const uint32 P_WORD = 0xF0F0AA55u;
static const uint32 S_WORD = 0xCCCC33F0u;
static const uint32 D_WORD = 0xAAAA0FF0u;

class cTestRasterApi : public cTestObject
{
public:
    void test_rect()
    {
        cRasterRect r(2, 3, 10, 8);
        TESTS_ASSERT_EQUAL(r.width(), 8);
        TESTS_ASSERT_EQUAL(r.height(), 5);
        TESTS_ASSERT(r.contains(2, 3));
        TESTS_ASSERT(r.contains(9, 7));
        TESTS_ASSERT(!r.contains(10, 7));
        TESTS_ASSERT(!r.contains(9, 8));
        TESTS_ASSERT(cRasterRect().isEmpty());
        TESTS_ASSERT(cRasterRect(5, 5, 5, 9).isEmpty());
        TESTS_ASSERT_EQUAL(cRasterRect(7, 0, 3, 4).width(), 0);

        cRasterRect a(0, 0, 10, 10);
        TESTS_ASSERT(a.intersect(cRasterRect(5, 5, 20, 20)));
        TESTS_ASSERT(a == cRasterRect(5, 5, 10, 10));
        TESTS_ASSERT(!a.intersect(cRasterRect(10, 0, 12, 12)));
        TESTS_ASSERT(a == cRasterRect(0, 0, 0, 0));

        cRasterRect u;
        u.unite(cRasterRect(4, 4, 6, 6));
        TESTS_ASSERT(u == cRasterRect(4, 4, 6, 6));
        u.unite(cRasterRect(0, 5, 2, 9));
        TESTS_ASSERT(u == cRasterRect(0, 4, 6, 9));
        u.unite(cRasterRect(3, 3, 3, 9));   // empty: ignored
        TESTS_ASSERT(u == cRasterRect(0, 4, 6, 9));
        u.offset(-1, 2);
        TESTS_ASSERT(u == cRasterRect(-1, 6, 5, 11));
    }

    void test_format()
    {
        TESTS_ASSERT(!cRasterFormat().isValid());
        TESTS_ASSERT(cRasterFormat::makePalette(1).isPalette());
        TESTS_ASSERT(cRasterFormat::makePalette(4).isValid());
        TESTS_ASSERT(cRasterFormat::makePalette(8).isValid());
        TESTS_ASSERT(!cRasterFormat::makePalette(2).isValid());
        TESTS_ASSERT_EQUAL(cRasterFormat::makePalette(4).paletteSize(), 16);
        TESTS_ASSERT_EQUAL(cRasterFormat::makePalette(8).pixelMask(), 0xFF);
        TESTS_ASSERT_EQUAL(cRasterFormat::makePalette(1).pixelMask(), 1);

        TESTS_ASSERT(cRasterFormat::makeRgb555().isTrueColor());
        TESTS_ASSERT(cRasterFormat::makeRgb565().isTrueColor());
        TESTS_ASSERT(cRasterFormat::makeBgr24().isTrueColor());
        TESTS_ASSERT(cRasterFormat::makeBgrx32().isTrueColor());
        TESTS_ASSERT(cRasterFormat::makeBgra32().isTrueColor());
        TESTS_ASSERT_EQUAL(cRasterFormat::makeRgb565().pixelMask(), 0xFFFF);
        TESTS_ASSERT_EQUAL(cRasterFormat::makeBgr24().pixelMask(), 0xFFFFFF);
        TESTS_ASSERT_EQUAL(cRasterFormat::makeBgrx32().pixelMask(), 0xFFFFFFFFu);
        TESTS_ASSERT_EQUAL(cRasterFormat::makeBgrx32().paletteSize(), 0);
        TESTS_ASSERT(cRasterFormat::makeBgrx32() != cRasterFormat::makeBgra32());
        TESTS_ASSERT(cRasterFormat::makeRgb565() == cRasterFormat::makeMasks(16, 0xF800, 0x07E0, 0x001F, 0));
        // Overlapping masks, empty masks and masks wider than the pixel
        TESTS_ASSERT(!cRasterFormat::makeMasks(16, 0xF800, 0xF800, 0x001F, 0).isValid());
        TESTS_ASSERT(!cRasterFormat::makeMasks(16, 0xF800, 0x07E0, 0, 0).isValid());
        TESTS_ASSERT(!cRasterFormat::makeMasks(16, 0x1F800, 0x07E0, 0x001F, 0).isValid());
        TESTS_ASSERT(!cRasterFormat::makeMasks(24, 0xFF0000, 0x00FF00, 0x00FF00, 0).isValid());
        TESTS_ASSERT(!cRasterFormat::makeMasks(24, 0xFF0000, 0x00FF00, 0x0000FF, 0x0000FF).isValid());
    }

    void test_bytesPerLine()
    {
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(1, 1, 4), 4);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(32, 1, 4), 4);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(33, 1, 4), 8);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(5, 4, 4), 4);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(9, 4, 1), 5);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(5, 8, 4), 8);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(3, 16, 4), 8);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(3, 24, 4), 12);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(5, 24, 4), 16);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(5, 32, 4), 20);
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(0, 32, 4), 0);
        // Overflow past 31 bits gives 0
        TESTS_ASSERT_EQUAL(rasterBytesPerLine(0x40000000u, 32, 4), 0);
    }

    void test_rop2()
    {
        // Win32 numeric values
        TESTS_ASSERT_EQUAL((int)RASTER_R2_BLACK, 1);
        TESTS_ASSERT_EQUAL((int)RASTER_R2_COPYPEN, 13);
        TESTS_ASSERT_EQUAL((int)RASTER_R2_NOP, 11);
        TESTS_ASSERT_EQUAL((int)RASTER_R2_WHITE, 16);

        const uint32 p = P_WORD, d = D_WORD;
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_BLACK, p, d), 0u);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_NOTMERGEPEN, p, d), ~(d | p));
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_MASKNOTPEN, p, d), ~p & d);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_NOTCOPYPEN, p, d), ~p);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_MASKPENNOT, p, d), p & ~d);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_NOT, p, d), ~d);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_XORPEN, p, d), p ^ d);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_NOTMASKPEN, p, d), ~(p & d));
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_MASKPEN, p, d), p & d);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_NOTXORPEN, p, d), ~(p ^ d));
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_NOP, p, d), d);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_MERGENOTPEN, p, d), ~p | d);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_COPYPEN, p, d), p);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_MERGEPENNOT, p, d), p | ~d);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_MERGEPEN, p, d), p | d);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(RASTER_R2_WHITE, p, d), 0xFFFFFFFFu);
        // Invalid codes behave as COPYPEN
        TESTS_ASSERT_EQUAL(rasterRop2Eval(0, p, d), p);
        TESTS_ASSERT_EQUAL(rasterRop2Eval(17, p, d), p);
    }

    void test_rop3()
    {
        const uint32 p = P_WORD, s = S_WORD, d = D_WORD;
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_SRCCOPY, p, s, d), s);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_SRCPAINT, p, s, d), s | d);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_SRCAND, p, s, d), s & d);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_SRCINVERT, p, s, d), s ^ d);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_SRCERASE, p, s, d), s & ~d);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_NOTSRCCOPY, p, s, d), ~s);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_NOTSRCERASE, p, s, d), ~(s | d));
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_MERGECOPY, p, s, d), p & s);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_MERGEPAINT, p, s, d), ~s | d);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_PATCOPY, p, s, d), p);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_PATPAINT, p, s, d), d | p | ~s);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_PATINVERT, p, s, d), p ^ d);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_DSTINVERT, p, s, d), ~d);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_BLACKNESS, p, s, d), 0u);
        TESTS_ASSERT_EQUAL(rasterRop3Eval(RASTER_WHITENESS, p, s, d), 0xFFFFFFFFu);

        // Dependency analysis
        TESTS_ASSERT(rasterRop3UsesSource(RASTER_SRCCOPY));
        TESTS_ASSERT(!rasterRop3UsesSource(RASTER_PATCOPY));
        TESTS_ASSERT(!rasterRop3UsesSource(RASTER_DSTINVERT));
        TESTS_ASSERT(!rasterRop3UsesSource(RASTER_BLACKNESS));
        TESTS_ASSERT(rasterRop3UsesSource(RASTER_PATPAINT));
        TESTS_ASSERT(rasterRop3UsesPattern(RASTER_PATCOPY));
        TESTS_ASSERT(rasterRop3UsesPattern(RASTER_MERGECOPY));
        TESTS_ASSERT(!rasterRop3UsesPattern(RASTER_SRCCOPY));
        TESTS_ASSERT(rasterRop3UsesDest(RASTER_SRCINVERT));
        TESTS_ASSERT(rasterRop3UsesDest(RASTER_DSTINVERT));
        TESTS_ASSERT(!rasterRop3UsesDest(RASTER_SRCCOPY));
        TESTS_ASSERT(!rasterRop3UsesDest(RASTER_WHITENESS));

        // All 256 tables: the evaluator agrees with the table bit by bit
        for (uint32 t = 0; t < 256; t++)
        {
            uint32 code = t << 16;
            for (uint32 i = 0; i < 8; i++)
            {
                uint32 pp = (i & 4) ? 1u : 0u;
                uint32 ss = (i & 2) ? 1u : 0u;
                uint32 dd = (i & 1) ? 1u : 0u;
                uint32 expected = (t >> i) & 1;
                TESTS_ASSERT_EQUAL(rasterRop3Eval(code, pp, ss, dd) & 1, expected);
            }
        }
    }

    void test_surfaceHeader()
    {
        // The class is declared, not instantiated here (no implementation yet)
        TESTS_ASSERT(sizeof(cRasterSurface) > sizeof(cRasterFormat));
    }

    virtual void test()
    {
        test_rect();
        test_format();
        test_bytesPerLine();
        test_rop2();
        test_rop3();
        test_surfaceHeader();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterApi g_globalTestRasterApi;
