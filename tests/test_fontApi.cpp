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
 * test_fontApi.cpp
 *
 * Compile and inline-logic test of the font headers (the headers under Vision/font): all
 * five headers compile together with the raster headers, the Win32 constants
 * have their Win32 values, the plain types have the documented defaults, and
 * the inline italic shear function matches the documented table.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/font/fontTypes.h"
#include "Vision/font/fontBitmap.h"
#include "Vision/font/fontLoader.h"
#include "Vision/font/fontInstance.h"
#include "Vision/font/fontCatalog.h"
#include "Vision/font/fontText.h"
#include "testUtils.h"
#include "tests.h"

class cTestFontApi : public cTestObject
{
public:
    void test_constants()
    {
        TESTS_ASSERT_EQUAL((int)RASTER_FW_NORMAL, 400);
        TESTS_ASSERT_EQUAL((int)RASTER_FW_BOLD, 700);
        TESTS_ASSERT_EQUAL((int)RASTER_OEM_CHARSET, 255);
        TESTS_ASSERT_EQUAL((int)RASTER_FF_SWISS, 0x20);
        TESTS_ASSERT_EQUAL((int)RASTER_FF_MODERN, 0x30);
        TESTS_ASSERT_EQUAL((int)RASTER_TA_CENTER, 6);
        TESTS_ASSERT_EQUAL((int)RASTER_TA_BASELINE, 24);
        TESTS_ASSERT_EQUAL((int)RASTER_TA_UPDATECP, 1);
        TESTS_ASSERT_EQUAL((int)RASTER_ETO_OPAQUE, 2);
        TESTS_ASSERT_EQUAL((int)RASTER_ETO_CLIPPED, 4);
        TESTS_ASSERT_EQUAL((int)RASTER_DT_CALCRECT, 0x400);
        TESTS_ASSERT_EQUAL((int)RASTER_DT_END_ELLIPSIS, 0x8000);
        TESTS_ASSERT_EQUAL((int)RASTER_DT_WORD_ELLIPSIS, 0x40000);
        TESTS_ASSERT_EQUAL((int)RASTER_TEXT_OPAQUE, 2);
        TESTS_ASSERT_EQUAL((int)RASTER_TEXT_TRANSPARENT, 1);
    }

    void test_defaults()
    {
        cFontLogFont lf;
        TESTS_ASSERT_EQUAL(lf.lfHeight, 0);
        TESTS_ASSERT_EQUAL(lf.lfWeight, 0u);
        TESTS_ASSERT(!lf.lfItalic);
        TESTS_ASSERT(lf.lfFaceName.length() == 0);

        cFontMetrics tm;
        TESTS_ASSERT_EQUAL(tm.tmWeight, 400);
        TESTS_ASSERT_EQUAL(tm.tmBreakChar, 32);
        TESTS_ASSERT_EQUAL(tm.tmExternalLeading, 0);

        cFontABC abc;
        TESTS_ASSERT_EQUAL(abc.abcA, 0);
        TESTS_ASSERT_EQUAL(abc.abcB, 0u);

        cRasterTextState st;
        TESTS_ASSERT_EQUAL(st.bkMode, (uint32)RASTER_TEXT_OPAQUE);
        TESTS_ASSERT_EQUAL(st.align, (uint32)(RASTER_TA_LEFT | RASTER_TA_TOP));
        TESTS_ASSERT(st.font.isEmpty());

        cFontEntry e;
        TESTS_ASSERT_EQUAL(e.cellHeight, 0);
        TESTS_ASSERT_EQUAL(e.weight, 400);
        TESTS_ASSERT(cFontCatalog::isBoldWeight(600));
        TESTS_ASSERT(!cFontCatalog::isBoldWeight(599));

        cBitmapGlyph g;
        g.width = 9;
        TESTS_ASSERT_EQUAL(g.rowBytes(), 2u);
        g.width = 8;
        TESTS_ASSERT_EQUAL(g.rowBytes(), 1u);
        g.width = 0;
        TESTS_ASSERT_EQUAL(g.rowBytes(), 0u);
    }

    void test_italicShift()
    {
        // italic shear: floor(rowsAboveBaseline / 4)
        TESTS_ASSERT_EQUAL(cRasterFont::italicShift(0), 0);
        TESTS_ASSERT_EQUAL(cRasterFont::italicShift(3), 0);
        TESTS_ASSERT_EQUAL(cRasterFont::italicShift(4), 1);
        TESTS_ASSERT_EQUAL(cRasterFont::italicShift(11), 2);
        TESTS_ASSERT_EQUAL(cRasterFont::italicShift(-1), -1);
        TESTS_ASSERT_EQUAL(cRasterFont::italicShift(-4), -1);
        TESTS_ASSERT_EQUAL(cRasterFont::italicShift(-5), -2);
    }

    virtual void test()
    {
        test_constants();
        test_defaults();
        test_italicShift();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestFontApi g_globalTestFontApi;
