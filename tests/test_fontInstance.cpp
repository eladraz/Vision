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
 * test_fontInstance.cpp
 *
 * Unit tests of cRasterFont: the TEXTMETRIC
 * of the fixtures, the synthetic styles, the line geometry and the glyph mapping.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/font/fontLoader.h"
#include "Vision/font/fontInstance.h"
#include "Vision/font/internal/fontInternal.h"
#include "tests.h"

// The strike of a fixture file.
static cSmartPtr<cBitmapFont> loadStrike(const char* name)
{
    cSmartPtr<cBitmapFont> strike(new cBitmapFont());
    cString path(name);
    cFontLoader::loadFile(*strike, path);
    return strike;
}

static void test_vtestMetrics()
{
    cSmartPtr<cBitmapFont> strike = loadStrike("data/vtest.bdf");
    cSmartPtr<cRasterFont> font = cRasterFont::create(strike, RASTER_SYNTH_NONE, XSTL_STRING("vtest"), 0);
    const cFontMetrics& m = font->getMetrics();
    TESTS_ASSERT(m.tmHeight == 8 && m.tmAscent == 6 && m.tmDescent == 2);
    TESTS_ASSERT(m.tmInternalLeading == 1 && m.tmExternalLeading == 0);
    TESTS_ASSERT(m.tmAveCharWidth == 5 && m.tmMaxCharWidth == 7);
    TESTS_ASSERT(m.tmWeight == 400 && m.tmOverhang == 0);
    TESTS_ASSERT(m.tmDigitizedAspectX == 75 && m.tmDigitizedAspectY == 75);
    TESTS_ASSERT(m.tmFirstChar == 32 && m.tmLastChar == 120 && m.tmDefaultChar == 63);
    TESTS_ASSERT(m.tmBreakChar == 32 && !m.tmItalic && !m.tmUnderlined && !m.tmStruckOut);
    TESTS_ASSERT(m.tmPitchAndFamily == 0x01 && m.tmCharSet == 0);
    TESTS_ASSERT(font->getFaceName() == cString("vtest") && font->getSynth() == 0);

    cSmartPtr<cRasterFont> swiss = cRasterFont::create(strike, RASTER_SYNTH_NONE, XSTL_STRING("x"), RASTER_FF_SWISS);
    TESTS_ASSERT(swiss->getMetrics().tmPitchAndFamily == 0x21);

    // Geometry: underline at row 7 (one row), strikeout at row 3.
    TESTS_ASSERT(font->getLineThickness() == 1);
    TESTS_ASSERT(font->getUnderlineTop() == 7);
    TESTS_ASSERT(font->getStrikeTop() == 3);

    // Character mapping and widths.
    cFontABC abc;
    font->getABC('A', abc);
    TESTS_ASSERT(abc.abcA == 0 && abc.abcB == 7 && abc.abcC == 0);
    TESTS_ASSERT(font->mapChar('Z') != NULL && font->mapChar('Z')->code == 63);
    TESTS_ASSERT(font->mapChar(0x1F600) != NULL && font->mapChar(0x1F600)->advance == 6);
    TESTS_ASSERT(font->getAdvance(0x20AC) == 6);
    TESTS_ASSERT(font->mapChar('A')->code == 65);
}

static void test_synthesis()
{
    cSmartPtr<cBitmapFont> strike = loadStrike("data/vtest.bdf");

    cSmartPtr<cRasterFont> bold = cRasterFont::create(strike, RASTER_SYNTH_BOLD, XSTL_STRING("vtest"), 0);
    const cFontMetrics& b = bold->getMetrics();
    TESTS_ASSERT(b.tmMaxCharWidth == 8 && b.tmAveCharWidth == 6);
    TESTS_ASSERT(b.tmWeight == 700 && b.tmOverhang == 1);
    TESTS_ASSERT(bold->getAdvance('A') == 8);
    cFontABC abc;
    bold->getABC('A', abc);
    TESTS_ASSERT(abc.abcA == 0 && abc.abcB == 8 && abc.abcC == 0);

    cSmartPtr<cRasterFont> italic = cRasterFont::create(strike, RASTER_SYNTH_ITALIC, XSTL_STRING("vtest"), 0);
    TESTS_ASSERT(italic->getMetrics().tmItalic && italic->getSynth() == RASTER_SYNTH_ITALIC);
    TESTS_ASSERT(italic->getMetrics().tmMaxCharWidth == 7);

    cSmartPtr<cRasterFont> lines = cRasterFont::create(strike,
        RASTER_SYNTH_UNDERLINE | RASTER_SYNTH_STRIKEOUT, XSTL_STRING("vtest"), 0);
    TESTS_ASSERT(lines->getMetrics().tmUnderlined && lines->getMetrics().tmStruckOut);
    TESTS_ASSERT(lines->getSynth() == (RASTER_SYNTH_UNDERLINE | RASTER_SYNTH_STRIKEOUT));

    // The bold fixture is bold and italic already: the synthetic bits are dropped.
    cSmartPtr<cBitmapFont> boldStrike = loadStrike("data/vtest_bi.bdf");
    cSmartPtr<cRasterFont> none = cRasterFont::create(boldStrike,
        RASTER_SYNTH_BOLD | RASTER_SYNTH_ITALIC, XSTL_STRING("x"), 0);
    TESTS_ASSERT(none->getSynth() == 0);
    TESTS_ASSERT(none->getMetrics().tmWeight == 700 && none->getMetrics().tmOverhang == 0);
}

static void test_boldFixture()
{
    cSmartPtr<cBitmapFont> strike = loadStrike("data/vtest_bi.bdf");
    cSmartPtr<cRasterFont> font = cRasterFont::create(strike, RASTER_SYNTH_NONE, XSTL_STRING("x"), 0);
    const cFontMetrics& m = font->getMetrics();
    TESTS_ASSERT(m.tmHeight == 8 && m.tmAscent == 6 && m.tmDescent == 2);
    TESTS_ASSERT(m.tmInternalLeading == 0 && m.tmAveCharWidth == 5);
    TESTS_ASSERT(m.tmMaxCharWidth == 5 && m.tmWeight == 700 && m.tmItalic);
    TESTS_ASSERT(m.tmPitchAndFamily == 0);
    TESTS_ASSERT(m.tmFirstChar == 32 && m.tmLastChar == 65 && m.tmDefaultChar == 32);
}

static void test_emptyStrike()
{
    cSmartPtr<cBitmapFont> empty(new cBitmapFont());
    empty->finish();
    TESTS_EXCEPTION(cRasterFont::create(empty, RASTER_SYNTH_NONE, XSTL_STRING("x"), 0));
}

static void test_builtinFont()
{
    cSmartPtr<cBitmapFont> strike(new cBitmapFont());
    visionBuiltinFont(*strike);
    TESTS_ASSERT(strike->getGlyphCount() == 99);
    cSmartPtr<cRasterFont> font = cRasterFont::create(strike, RASTER_SYNTH_NONE,
                                                      XSTL_STRING("Vision Builtin"), RASTER_FF_MODERN);
    const cFontMetrics& m = font->getMetrics();
    TESTS_ASSERT(m.tmHeight == 9 && m.tmAscent == 7 && m.tmDescent == 2 && m.tmInternalLeading == 0);
    TESTS_ASSERT(m.tmAveCharWidth == 6 && m.tmMaxCharWidth == 6);
    TESTS_ASSERT(m.tmFirstChar == 32 && m.tmLastChar == 247 && m.tmDefaultChar == 63);
    TESTS_ASSERT(m.tmPitchAndFamily == 0x30);

    // "Hello" is five advances of 6.
    int32 width = 0;
    const char* text = "Hello";
    for (uint32 i = 0; i < 5; i++)
        width += font->getAdvance((uint8)text[i]);
    TESTS_ASSERT(width == 30);

    // Every printable character has pixels except the space; 'l' and 'I' differ.
    for (uint32 code = 33; code <= 126; code++)
    {
        const cBitmapGlyph* g = font->mapChar(code);
        TESTS_ASSERT(g != NULL && g->code == code && g->width == 5);
        const bool descender = code == 'g' || code == 'j' || code == 'p' || code == 'q' || code == 'y';
        TESTS_ASSERT(g->height == (descender ? 9 : 7) && g->yoff == (descender ? -2 : 0));
        const uint8* bits = font->getStrike()->getBits(*g);
        uint32 ink = 0;
        for (int32 r = 0; r < g->height; r++)
            ink |= bits[r];
        TESTS_ASSERT(ink != 0);
        // A descender has ink in both rows below the baseline, and starts where the other small letters do
        if (descender)
            TESTS_ASSERT(bits[7] != 0 && bits[8] != 0 && (code == 'j' || (bits[1] == 0 && bits[2] != 0)));
    }
    TESTS_ASSERT(font->mapChar(' ')->width == 5);
    const cBitmapGlyph* l = font->mapChar('l');
    const cBitmapGlyph* upper = font->mapChar('I');
    bool differs = false;
    for (uint32 r = 0; r < 7; r++)
        differs = differs || (font->getStrike()->getBits(*l)[r] != font->getStrike()->getBits(*upper)[r]);
    TESTS_ASSERT(differs);
}

class cTestFontInstance : public cTestObject
{
public:
    virtual void test()
    {
        test_vtestMetrics();
        test_synthesis();
        test_boldFixture();
        test_emptyStrike();
        test_builtinFont();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestFontInstance g_globalTestFontInstance;
