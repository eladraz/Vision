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
 * test_fontLoader.cpp
 *
 * Unit tests of cFontLoader: detection,
 * the BDF reader on the committed fixtures, the malformed inputs and the line
 * ending variants. The PCF and gzip tests are added with their readers.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/font/fontLoader.h"
#include "xStl/stream/fileStream.h"
#include "tests.h"

// Length of a NUL terminated literal (no libc in the tests either).
static uint32 textLength(const char* text)
{
    uint32 n = 0;
    while (text[n] != '\0')
        n++;
    return n;
}

// Load a font given as text; returns false when the loader throws.
static bool loadText(cBitmapFont& font, const char* text, bool headerOnly = false)
{
    try
    {
        cFontLoader::load(font, (const uint8*)text, textLength(text), headerOnly);
    }
    catch (cException&)
    {
        return false;
    }
    return true;
}

// A minimal valid font: one 1x1 glyph 'a'.
static const char kMinimal[] =
    "STARTFONT 2.1\nFONT minimal\nFONTBOUNDINGBOX 1 1 0 0\n"
    "STARTCHAR a\nENCODING 97\nSWIDTH 1000 0\nDWIDTH 1 0\nBBX 1 1 0 0\nBITMAP\n80\nENDCHAR\n"
    "ENDFONT\n";

static void test_detect()
{
    TESTS_ASSERT(cFontLoader::detect((const uint8*)"STARTFONT 2.1\n", 14) == cFontLoader::FORMAT_BDF);
    static const uint8 pcf[] = { 0x01, 'f', 'c', 'p', 0, 0, 0, 0 };
    TESTS_ASSERT(cFontLoader::detect(pcf, sizeof(pcf)) == cFontLoader::FORMAT_PCF);
    static const uint8 gz[] = { 0x1F, 0x8B, 0x08, 0 };
    TESTS_ASSERT(cFontLoader::detect(gz, sizeof(gz)) == cFontLoader::FORMAT_GZIP);
    TESTS_ASSERT(cFontLoader::detect((const uint8*)"hello", 5) == cFontLoader::FORMAT_UNKNOWN);
    TESTS_ASSERT(cFontLoader::detect((const uint8*)"STA", 3) == cFontLoader::FORMAT_UNKNOWN);
    cBitmapFont none;
    TESTS_ASSERT(!loadText(none, "hello"));
}

static void test_bdfFixture()
{
    cBitmapFont font;
    cFontLoader::loadFile(font, XSTL_STRING("data/vtest.bdf"));
    TESTS_ASSERT(font.getGlyphCount() == 8);
    TESTS_ASSERT(font.getName() == cString("-vision-vtest-medium-r-normal--7-70-75-75-p-60-iso8859-1"));

    const cBitmapGlyph* a = font.findGlyph(65);
    TESTS_ASSERT(a != NULL && a->advance == 7 && a->width == 6 && a->height == 6);
    TESTS_ASSERT(a->xoff == 0 && a->yoff == 0);
    const uint8* bits = font.getBits(*a);
    static const uint8 rowsA[] = { 0x78, 0x84, 0x84, 0xFC, 0x84, 0x84 };
    for (uint32 i = 0; i < 6; i++)
        TESTS_ASSERT(bits[i] == rowsA[i]);

    const cBitmapGlyph* g = font.findGlyph(103);
    TESTS_ASSERT(g != NULL && g->yoff == -2);
    const cBitmapGlyph* space = font.findGlyph(32);
    TESTS_ASSERT(space != NULL && space->width == 0 && space->advance == 4);

    int32 value = 0;
    TESTS_ASSERT(font.getIntProperty(XSTL_STRING("FONT_ASCENT"), value) && value == 6);
    cString family;
    TESTS_ASSERT(font.getStringProperty(XSTL_STRING("FAMILY_NAME"), family) && family == cString("vtest"));
    TESTS_ASSERT(font.getWeight() == 400);
    TESTS_ASSERT(font.getPixelSize() == 7);
    TESTS_ASSERT(!font.isItalic());
    TESTS_ASSERT(!font.isFixedPitch());

    cBitmapFont header;
    cFontLoader::loadFile(header, XSTL_STRING("data/vtest.bdf"), true);
    TESTS_ASSERT(header.getGlyphCount() == 0);
    TESTS_ASSERT(header.getAscent() == 6);

    cBitmapFont bold;
    cFontLoader::loadFile(bold, XSTL_STRING("data/vtest_bi.bdf"));
    TESTS_ASSERT(bold.getAscent() == 6);
    TESTS_ASSERT(bold.getDescent() == 2);
    TESTS_ASSERT(bold.getPixelSize() == 8);
    TESTS_ASSERT(bold.getWeight() == 700);
    TESTS_ASSERT(bold.isItalic());
    TESTS_ASSERT(bold.isFixedPitch());
}

static void test_bdfMalformed()
{
    cBitmapFont font;
    TESTS_ASSERT(!loadText(font, ""));
    TESTS_ASSERT(!loadText(font, "XTARTFONT 2.1\nFONT x\nENDFONT\n"));

    static const char kOddDigits[] =
        "STARTFONT 2.1\nFONT x\nFONTBOUNDINGBOX 6 6 0 0\nSTARTCHAR a\nENCODING 97\nDWIDTH 6 0\n"
        "BBX 6 1 0 0\nBITMAP\n7\nENDCHAR\nENDFONT\n";
    TESTS_ASSERT(!loadText(font, kOddDigits));
    static const char kShortBbx[] =
        "STARTFONT 2.1\nFONT x\nFONTBOUNDINGBOX 6 6 0 0\nSTARTCHAR a\nENCODING 97\nDWIDTH 6 0\n"
        "BBX 6 6\nBITMAP\nENDCHAR\nENDFONT\n";
    TESTS_ASSERT(!loadText(font, kShortBbx));
    static const char kHuge[] =
        "STARTFONT 2.1\nFONT x\nFONTBOUNDINGBOX 1 1 0 0\nSTARTCHAR a\nENCODING 97\nDWIDTH 1 0\n"
        "BBX 2000 1 0 0\nBITMAP\nENDCHAR\nENDFONT\n";
    TESTS_ASSERT(!loadText(font, kHuge));
    static const char kNoDwidth[] =
        "STARTFONT 2.1\nFONT x\nFONTBOUNDINGBOX 1 1 0 0\nSTARTCHAR a\nENCODING 97\n"
        "BBX 1 1 0 0\nBITMAP\n80\nENDCHAR\nENDFONT\n";
    TESTS_ASSERT(!loadText(font, kNoDwidth));
    static const char kNoEnd[] =
        "STARTFONT 2.1\nFONT x\nFONTBOUNDINGBOX 1 1 0 0\nSTARTCHAR a\nENCODING 97\nDWIDTH 1 0\n"
        "BBX 1 1 0 0\nBITMAP\n80\nENDCHAR\n";
    TESTS_ASSERT(!loadText(font, kNoEnd));

    // ENCODING -1 is skipped, not an error.
    static const char kUnencoded[] =
        "STARTFONT 2.1\nFONT x\nFONTBOUNDINGBOX 1 1 0 0\n"
        "STARTCHAR u\nENCODING -1\nDWIDTH 1 0\nBBX 1 1 0 0\nBITMAP\n80\nENDCHAR\n"
        "STARTCHAR a\nENCODING 97\nDWIDTH 1 0\nBBX 1 1 0 0\nBITMAP\n80\nENDCHAR\nENDFONT\n";
    cBitmapFont unencoded;
    TESTS_ASSERT(loadText(unencoded, kUnencoded));
    TESTS_ASSERT(unencoded.getGlyphCount() == 1);

    // Every line ending the same: CRLF loads the same glyphs.
    static const char kCrlf[] =
        "STARTFONT 2.1\r\nFONT minimal\r\nFONTBOUNDINGBOX 1 1 0 0\r\n"
        "STARTCHAR a\r\nENCODING 97\r\nDWIDTH 1 0\r\nBBX 1 1 0 0\r\nBITMAP\r\n80\r\nENDCHAR\r\n"
        "ENDFONT\r\n";
    cBitmapFont crlf;
    TESTS_ASSERT(loadText(crlf, kCrlf));
    TESTS_ASSERT(crlf.getGlyphCount() == 1 && crlf.findGlyph(97) != NULL);
    cBitmapFont lf;
    TESTS_ASSERT(loadText(lf, kMinimal));
    TESTS_ASSERT(lf.getName() == cString("minimal") && crlf.getName() == cString("minimal"));
    TESTS_ASSERT(lf.getBits(*lf.findGlyph(97))[0] == 0x80);
}

// Read a whole fixture file.
static void readFixture(const char* name, cArray<uint8>& bytes)
{
    cString path(name);
    cFileStream file(path);
    uint length = file.length();
    bytes.changeSize(length, (uint8)0);
    if (length != 0)
        file.pipeReadNotEos(bytes.getBuffer(), length);
}

// Load a font from an in-memory copy of a file.
static bool loadBytes(cBitmapFont& font, const cArray<uint8>& bytes)
{
    try
    {
        cFontLoader::load(font, bytes.getBuffer(), bytes.getSize());
    }
    catch (cException&)
    {
        return false;
    }
    return true;
}

// Two strikes are identical: glyphs, bitmaps, name and the properties of the sample.
static void expectSameStrike(const cBitmapFont& a, const cBitmapFont& b)
{
    TESTS_ASSERT(a.getGlyphCount() == b.getGlyphCount());
    TESTS_ASSERT(a.getName() == b.getName());
    for (uint32 i = 0; i < a.getGlyphCount(); i++)
    {
        const cBitmapGlyph& ga = a.getGlyphAt(i);
        const cBitmapGlyph& gb = b.getGlyphAt(i);
        TESTS_ASSERT(ga.code == gb.code && ga.advance == gb.advance && ga.width == gb.width);
        TESTS_ASSERT(ga.height == gb.height && ga.xoff == gb.xoff && ga.yoff == gb.yoff);
        for (int32 r = 0; r < ga.height; r++)
            for (uint32 k = 0; k < ga.rowBytes(); k++)
                TESTS_ASSERT(a.getBits(ga)[r * ga.rowBytes() + k] == b.getBits(gb)[r * gb.rowBytes() + k]);
    }
    static const char* const ints[] = { "FONT_ASCENT", "FONT_DESCENT", "PIXEL_SIZE", "AVERAGE_WIDTH",
                                        "DEFAULT_CHAR", "X_HEIGHT", "RESOLUTION_X" };
    for (uint32 i = 0; i < sizeof(ints) / sizeof(ints[0]); i++)
    {
        int32 va = 0, vb = 0;
        TESTS_ASSERT(a.getIntProperty(cString(ints[i]), va));
        TESTS_ASSERT(b.getIntProperty(cString(ints[i]), vb) && va == vb);
    }
    cString sa, sb;
    TESTS_ASSERT(a.getStringProperty(XSTL_STRING("WEIGHT_NAME"), sa));
    TESTS_ASSERT(b.getStringProperty(XSTL_STRING("WEIGHT_NAME"), sb) && sa == sb);
    TESTS_ASSERT(a.getStringProperty(XSTL_STRING("FAMILY_NAME"), sa));
    TESTS_ASSERT(b.getStringProperty(XSTL_STRING("FAMILY_NAME"), sb) && sa == sb);
}

static void test_pcfFixtures()
{
    cBitmapFont bdf;
    cFontLoader::loadFile(bdf, XSTL_STRING("data/vtest.bdf"));
    static const char* const files[] = { "data/vtest_be.pcf", "data/vtest_le.pcf", "data/vtest_mix.pcf" };
    for (uint32 i = 0; i < sizeof(files) / sizeof(files[0]); i++)
    {
        cBitmapFont pcf;
        cString path(files[i]);
        cFontLoader::loadFile(pcf, path);
        expectSameStrike(bdf, pcf);
    }
    cBitmapFont header;
    cFontLoader::loadFile(header, XSTL_STRING("data/vtest_le.pcf"), true);
    TESTS_ASSERT(header.getGlyphCount() == 0 && header.getAscent() == 6);
    TESTS_ASSERT(header.getName() == bdf.getName());
}

// Position of the table of a type in the table of contents, 0xFFFFFFFF if absent.
static uint32 tableOffset(const cArray<uint8>& d, uint32 type)
{
    uint32 count = d[4] | (d[5] << 8) | (d[6] << 16) | ((uint32)d[7] << 24);
    for (uint32 i = 0; i < count; i++)
    {
        uint32 at = 8 + 16 * i;
        uint32 t = d[at] | (d[at + 1] << 8) | (d[at + 2] << 16) | ((uint32)d[at + 3] << 24);
        if (t == type)
            return d[at + 12] | (d[at + 13] << 8) | (d[at + 14] << 16) | ((uint32)d[at + 15] << 24);
    }
    return 0xFFFFFFFF;
}

// Write a value of n bytes in the byte order of the table (big endian when 'big').
static void putValue(cArray<uint8>& d, uint32 at, uint32 value, uint32 n, bool big)
{
    for (uint32 i = 0; i < n; i++)
    {
        uint32 shift = big ? (n - 1 - i) * 8 : i * 8;
        d[at + i] = (uint8)(value >> shift);
    }
}

static void test_pcfCorruption()
{
    cArray<uint8> good;
    readFixture("data/vtest_be.pcf", good);
    cBitmapFont font;
    TESTS_ASSERT(loadBytes(font, good));

    // Every strict prefix of the file fails cleanly; the short ones always throw.
    for (uint32 len = 0; len < good.getSize(); len++)
    {
        cArray<uint8> part;
        part.changeSize(len, (uint8)0);
        for (uint32 i = 0; i < len; i++)
            part[i] = good[i];
        cBitmapFont partial;
        bool ok = loadBytes(partial, part);
        if (len < 100)
            TESTS_ASSERT(!ok);
    }

    cArray<uint8> bad = good;
    bad[0] = 0;
    cBitmapFont f1;
    TESTS_ASSERT(!loadBytes(f1, bad));

    bad = good;
    putValue(bad, 8 + 12, good.getSize() + 1000, 4, false);   // offset of the first table
    cBitmapFont f2;
    TESTS_ASSERT(!loadBytes(f2, bad));

    const bool big = (good[tableOffset(good, 8)] & 4) != 0;
    bad = good;
    putValue(bad, tableOffset(good, 8) + 4, 7, 4, big);       // glyph_count of the bitmaps
    cBitmapFont f3;
    TESTS_ASSERT(!loadBytes(f3, bad));

    bad = good;
    putValue(bad, tableOffset(good, 32) + 14, 9, 2, big);     // code 32 -> glyph 9 (only 8)
    cBitmapFont f4;
    TESTS_ASSERT(!loadBytes(f4, bad));

    bad = good;
    putValue(bad, tableOffset(good, 1) + 8, 0x00100000, 4, big);   // property name past the strings
    cBitmapFont f5;
    TESTS_ASSERT(!loadBytes(f5, bad));
}

// Bytes of a hex string (blanks ignored).
static void hexBytes(const char* hex, cArray<uint8>& bytes)
{
    bytes.changeSize(0);
    int32 high = -1;
    for (uint32 i = 0; hex[i] != '\0'; i++)
    {
        char ch = hex[i];
        int32 value;
        if (ch >= '0' && ch <= '9') value = ch - '0';
        else if (ch >= 'a' && ch <= 'f') value = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') value = ch - 'A' + 10;
        else continue;
        if (high < 0)
        {
            high = value;
        }
        else
        {
            bytes.append((uint8)(high * 16 + value));
            high = -1;
        }
    }
}

// gunzip of a buffer; false when it throws.
static bool gunzipBytes(const cArray<uint8>& in, cArray<uint8>& out, uint32 maxOutput = 64u * 1024u * 1024u)
{
    try
    {
        cFontLoader::gunzip(out, in.getBuffer(), in.getSize(), maxOutput);
    }
    catch (cException&)
    {
        return false;
    }
    return true;
}

static void test_gunzip()
{
    cArray<uint8> in, out;

    // (a) stored block, (b) fixed Huffman with a copy, (c) FNAME header, (d) dynamic block.
    hexBytes("1f8b0800 00000000 0003 01 0500 faff 68656c6c6f 86a61036 05000000", in);
    TESTS_ASSERT(gunzipBytes(in, out));
    TESTS_ASSERT(out.getSize() == 5 && out[0] == 'h' && out[4] == 'o');

    cArray<uint8> fixed;
    hexBytes("1f8b08000000000000034b4c4a4e842100342a6e5a0c000000", fixed);
    TESTS_ASSERT(gunzipBytes(fixed, out));
    TESTS_ASSERT(out.getSize() == 12 && out[0] == 'a' && out[11] == 'c' && out[3] == 'a');

    hexBytes("1f8b08080000000002ff782e70636600cb48cdc9c9070086a6103605000000", in);
    TESTS_ASSERT(gunzipBytes(in, out));
    TESTS_ASSERT(out.getSize() == 5 && out[0] == 'h' && out[4] == 'o');

    cArray<uint8> be, raw;
    readFixture("data/vtest_be.pcf.gz", be);
    readFixture("data/vtest_be.pcf", raw);
    TESTS_ASSERT(gunzipBytes(be, out));
    TESTS_ASSERT(out.getSize() == raw.getSize());
    for (uint32 i = 0; i < raw.getSize(); i++)
        TESTS_ASSERT(out[i] == raw[i]);

    // The gzipped PCF loads to the same strike as the BDF fixture.
    cBitmapFont bdf, gz;
    cFontLoader::loadFile(bdf, XSTL_STRING("data/vtest.bdf"));
    cString gzPath("data/vtest_be.pcf.gz");
    cFontLoader::loadFile(gz, gzPath);
    expectSameStrike(bdf, gz);

    // Errors: bad CRC, bad ISIZE, every truncation, the size bound, BTYPE 3, NLEN, a distance
    // beyond the output, reserved flags, a wrong method, and empty input.
    cArray<uint8> bad = fixed;
    bad[bad.getSize() - 8] ^= 1;
    TESTS_ASSERT(!gunzipBytes(bad, out));
    bad = fixed;
    bad[bad.getSize() - 1] ^= 1;
    TESTS_ASSERT(!gunzipBytes(bad, out));
    for (uint32 len = 0; len < fixed.getSize(); len++)
    {
        cArray<uint8> part;
        part.changeSize(len, (uint8)0);
        for (uint32 i = 0; i < len; i++)
            part[i] = fixed[i];
        TESTS_ASSERT(!gunzipBytes(part, out));
    }
    TESTS_ASSERT(!gunzipBytes(fixed, out, 5));
    TESTS_ASSERT(gunzipBytes(fixed, out, 12));

    hexBytes("1f8b0800000000000003 07 0000000000000000", in);
    TESTS_ASSERT(!gunzipBytes(in, out));
    hexBytes("1f8b0800000000000003 01 0500 0000 68656c6c6f 86a61036 05000000", in);
    TESTS_ASSERT(!gunzipBytes(in, out));
    hexBytes("1f8b0800000000000003 030200 00000000 00000000", in);
    TESTS_ASSERT(!gunzipBytes(in, out));
    hexBytes("1f8be800000000000003 4b4c4a4e842100342a6e5a0c000000", in);
    TESTS_ASSERT(!gunzipBytes(in, out));
    hexBytes("1f8b0900000000000003 4b4c4a4e842100342a6e5a0c000000", in);
    TESTS_ASSERT(!gunzipBytes(in, out));
    in.changeSize(0);
    TESTS_ASSERT(!gunzipBytes(in, out));
}

class cTestFontLoader : public cTestObject
{
public:
    virtual void test()
    {
        test_detect();
        test_bdfFixture();
        test_bdfMalformed();
        test_pcfFixtures();
        test_pcfCorruption();
        test_gunzip();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestFontLoader g_globalTestFontLoader;
