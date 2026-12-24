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
 * test_fontBitmap.cpp
 *
 * Unit tests of cBitmapFont: glyph table,
 * sorting and duplicates, the Latin-1 index, properties and typed fallbacks.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/font/fontBitmap.h"
#include "tests.h"

static const uint8 kRowsA[] = { 0x78, 0x84, 0x84, 0xFC, 0x84, 0x84 };

// A small strike built by hand: 'B', 'A' (added later, glyph order must be by code) and U+20AC.
static void buildStrike(cBitmapFont& font)
{
    static const uint8 rowsEuro[] = { 0x3E, 0x20, 0xF8, 0x20, 0x3E };
    font.addGlyph(66, 7, 6, 6, 0, 0, kRowsA);          // 'B' reuses the 'A' bits for the test
    font.addGlyph(65, 7, 6, 6, 0, 0, kRowsA);
    font.addGlyph(0x20AC, 6, 5, 5, 0, 0, rowsEuro);
    font.addGlyph(32, 4, 0, 0, 0, 0, NULL);
    font.finish();
}

static void test_glyphTable()
{
    cBitmapFont font;
    buildStrike(font);
    TESTS_ASSERT(font.getGlyphCount() == 4);
    TESTS_ASSERT(font.getGlyphAt(0).code == 32);
    TESTS_ASSERT(font.getGlyphAt(1).code == 65);
    TESTS_ASSERT(font.getGlyphAt(2).code == 66);
    TESTS_ASSERT(font.getGlyphAt(3).code == 0x20AC);
    TESTS_EXCEPTION(font.getGlyphAt(font.getGlyphCount()));

    // Lookup by code: Latin-1 index and binary search path.
    const cBitmapGlyph* a = font.findGlyph(65);
    TESTS_ASSERT(a != NULL && a->code == 65);
    TESTS_ASSERT(font.findGlyph(0x20AC) != NULL && font.findGlyph(0x20AC)->width == 5);
    TESTS_ASSERT(font.findGlyph(64) == NULL);
    TESTS_ASSERT(font.findGlyph(0x1F600) == NULL);

    // Rows of 'A': MSB first, row 0 is 0x78.
    const uint8* bits = font.getBits(*a);
    TESTS_ASSERT(bits != NULL && bits[0] == 0x78 && bits[3] == 0xFC && bits[5] == 0x84);
    TESTS_ASSERT(font.getBits(*font.findGlyph(32)) == NULL);
}

static void test_duplicates()
{
    cBitmapFont font;
    uint8 rows[] = { 0x80 };
    font.addGlyph(70, 3, 1, 1, 0, 0, rows);
    font.addGlyph(70, 9, 1, 1, 0, 0, rows);   // the later one wins
    font.finish();
    TESTS_ASSERT(font.getGlyphCount() == 1);
    TESTS_ASSERT(font.findGlyph(70)->advance == 9);
}

static void test_properties()
{
    cBitmapFont font;
    buildStrike(font);
    int32 value = -7;
    TESTS_ASSERT(!font.getIntProperty(XSTL_STRING("FONT_ASCENT"), value));
    TESTS_ASSERT(value == -7);
    font.setIntProperty(XSTL_STRING("FONT_ASCENT"), 6);
    TESTS_ASSERT(font.getIntProperty(XSTL_STRING("FONT_ASCENT"), value) && value == 6);
    font.setIntProperty(XSTL_STRING("FONT_ASCENT"), 5);   // replace, not append
    TESTS_ASSERT(font.getIntProperty(XSTL_STRING("FONT_ASCENT"), value) && value == 5);
    font.setStringProperty(XSTL_STRING("FAMILY_NAME"), XSTL_STRING("vtest"));
    cString text;
    TESTS_ASSERT(font.getStringProperty(XSTL_STRING("FAMILY_NAME"), text) && text == cString("vtest"));
    TESTS_ASSERT(!font.getStringProperty(XSTL_STRING("NOPE"), text));
}

static void test_typedFallbacks()
{
    cBitmapFont font;
    buildStrike(font);
    // No property and no bbox: ascent and descent from the glyphs (none has yoff < 0 here).
    TESTS_ASSERT(font.getAscent() == 6);
    TESTS_ASSERT(font.getDescent() == 0);

    // Bounding box (5, 8, 0, -2): ascent = -2 + 8 = 6, descent = 2.
    cBitmapFont boxed;
    boxed.setBoundingBox(5, 8, 0, -2);
    boxed.finish();
    TESTS_ASSERT(boxed.getAscent() == 6);
    TESTS_ASSERT(boxed.getDescent() == 2);

    // Properties win over the bbox.
    boxed.setIntProperty(XSTL_STRING("FONT_DESCENT"), 3);
    TESTS_ASSERT(boxed.getDescent() == 3);

    // Pixel size from the XLFD name when the property is absent.
    cBitmapFont named;
    named.setName(XSTL_STRING("-vision-vtest-medium-r-normal--9-90-75-75-c-60-iso8859-1"));
    named.finish();
    TESTS_ASSERT(named.getPixelSize() == 9);
    named.setIntProperty(XSTL_STRING("PIXEL_SIZE"), 11);
    TESTS_ASSERT(named.getPixelSize() == 11);
}

static void test_weightSlantSpacing()
{
    static const char* const weights[][2] = {
        { "Bold", "700" }, { "DemiBold", "600" }, { "Light", "300" },
        { "Black", "900" }, { "Foo", "400" }, { "Medium", "400" } };
    for (uint32 i = 0; i < sizeof(weights) / sizeof(weights[0]); i++)
    {
        cBitmapFont font;
        font.setStringProperty(XSTL_STRING("WEIGHT_NAME"), cString(weights[i][0]));
        font.finish();
        TESTS_ASSERT(font.getWeight() == (int32)(weights[i][1][0] - '0') * 100 +
                                         (int32)(weights[i][1][1] - '0') * 10 +
                                         (int32)(weights[i][1][2] - '0'));
    }
    cBitmapFont absent;
    absent.finish();
    TESTS_ASSERT(absent.getWeight() == 400);

    cBitmapFont slant;
    slant.setStringProperty(XSTL_STRING("SLANT"), XSTL_STRING("o"));
    TESTS_ASSERT(slant.isItalic());
    cBitmapFont upright;
    upright.setStringProperty(XSTL_STRING("SLANT"), XSTL_STRING("R"));
    TESTS_ASSERT(!upright.isItalic());

    cBitmapFont mono;
    mono.setStringProperty(XSTL_STRING("SPACING"), XSTL_STRING("C"));
    TESTS_ASSERT(mono.isFixedPitch());
    cBitmapFont prop;
    prop.setStringProperty(XSTL_STRING("SPACING"), XSTL_STRING("P"));
    TESTS_ASSERT(!prop.isFixedPitch());

    // No SPACING: fixed when the glyphs 'i' and 'W' have the same advance.
    cBitmapFont guessed;
    uint8 bits[] = { 0x80 };
    guessed.addGlyph('i', 3, 1, 1, 0, 0, bits);
    guessed.addGlyph('W', 3, 1, 1, 0, 0, bits);
    guessed.finish();
    TESTS_ASSERT(guessed.isFixedPitch());
    cBitmapFont varied;
    varied.addGlyph('i', 3, 1, 1, 0, 0, bits);
    varied.addGlyph('W', 7, 1, 1, 0, 0, bits);
    varied.finish();
    TESTS_ASSERT(!varied.isFixedPitch());
}

class cTestFontBitmap : public cTestObject
{
public:
    virtual void test()
    {
        test_glyphTable();
        test_duplicates();
        test_properties();
        test_typedFallbacks();
        test_weightSlantSpacing();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestFontBitmap g_globalTestFontBitmap;
