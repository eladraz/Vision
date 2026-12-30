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
 * test_fontCatalog.cpp
 *
 * Unit tests of cFontCatalog: the
 * XLFD parser and its rejects, the fonts.dir text, the directories that have no
 * index, the face aliases, the enumeration of the faces, the built-in entry and
 * the file entries.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/font/fontCatalog.h"
#include "Vision/font/internal/fontInternal.h"
#include "Vision/font/fontText.h"
#include "tests.h"

// A catalog entry of a family for the mock catalogs (no file, cell height set).
static cFontEntry mockEntry(const char* family, int32 weight, bool italic, bool fixed, int32 em, int32 cell)
{
    cFontEntry e;
    e.family = cString(family);
    e.weight = weight;
    e.italic = italic;
    e.fixedPitch = fixed;
    e.emHeight = em;
    e.cellHeight = cell;
    return e;
}

static void test_parseXlfd()
{
    cFontEntry e;
    TESTS_ASSERT(cFontCatalog::parseXlfd(
        cString("-misc-fixed-medium-r-semicondensed--13-120-75-75-c-60-iso8859-1"), e));
    TESTS_ASSERT(e.foundry == cString("misc") && e.family == cString("fixed"));
    TESTS_ASSERT(e.weight == 400 && !e.italic && e.fixedPitch);
    TESTS_ASSERT(e.emHeight == 13 && e.avgWidth == 60 && e.resX == 75 && e.resY == 75);
    TESTS_ASSERT(!e.isUnicode && e.charSet == RASTER_ANSI_CHARSET);

    TESTS_ASSERT(cFontCatalog::parseXlfd(cString("-x-y-bold-r-normal--13-120-75-75-p-60-iso8859-1"), e));
    TESTS_ASSERT(e.weight == 700 && !e.fixedPitch);
    TESTS_ASSERT(cFontCatalog::parseXlfd(cString("-x-y-demibold-r-normal--13-120-75-75-p-60-iso8859-1"), e));
    TESTS_ASSERT(e.weight == 600);
    TESTS_ASSERT(cFontCatalog::parseXlfd(cString("-x-y-light-r-normal--13-120-75-75-p-60-iso8859-1"), e));
    TESTS_ASSERT(e.weight == 300);
    TESTS_ASSERT(cFontCatalog::parseXlfd(cString("-x-y-medium-o-normal--13-120-75-75-p-60-iso8859-1"), e));
    TESTS_ASSERT(e.italic);
    TESTS_ASSERT(cFontCatalog::parseXlfd(cString("-x-y-medium-i-normal--13-120-75-75-p-60-iso8859-1"), e));
    TESTS_ASSERT(e.italic);
    TESTS_ASSERT(cFontCatalog::parseXlfd(cString("-x-y-medium-ot-normal--13-120-75-75-p-60-iso8859-1"), e));
    TESTS_ASSERT(!e.italic);
    TESTS_ASSERT(cFontCatalog::parseXlfd(cString("-x-y-medium-r-normal--13-120-75-75-p-0-iso10646-1"), e));
    TESTS_ASSERT(e.isUnicode && e.avgWidth == 0);

    // Rejected: scalable, unknown encodings, too few fields, too many, empty.
    TESTS_ASSERT(!cFontCatalog::parseXlfd(cString("-adobe-times-medium-r-normal--0-0-0-0-p-0-iso8859-1"), e));
    TESTS_ASSERT(!cFontCatalog::parseXlfd(cString("-misc-fixed-medium-r-normal--13-120-75-75-c-60-koi8-r"), e));
    TESTS_ASSERT(!cFontCatalog::parseXlfd(cString("-misc-fixed-medium-r-normal--13-120-75-75-c-60-iso8859"), e));
    TESTS_ASSERT(!cFontCatalog::parseXlfd(cString("-misc-fixed-medium-r-normal--13-120-75-75-c-60"), e));
    TESTS_ASSERT(!cFontCatalog::parseXlfd(cString("-misc-fixed-medium-r-normal--13-120-75-75-c-60-iso8859-1-x"), e));
    TESTS_ASSERT(!cFontCatalog::parseXlfd(cString(""), e));
}

static void test_fontsDir()
{
    static const char kText[] =
        "3\nfixed.pcf.gz -misc-fixed-medium-r-normal--13-120-75-75-c-70-iso8859-1\n"
        "note.txt x\n6x13.pcf -misc-fixed-medium-r-semicondensed--13-120-75-75-c-60-iso10646-1\n";
    cArray<uint8> text;
    for (uint32 i = 0; kText[i] != '\0'; i++)
        text.append((uint8)kText[i]);
    cArray<cFontEntry> entries;
    TESTS_ASSERT(fontParseFontsDir(text, cString("fonts"), entries) == 2);
    TESTS_ASSERT(entries.getSize() == 2);
    TESTS_ASSERT(entries[0].avgWidth == 70 && !entries[0].isUnicode);
    TESTS_ASSERT(entries[0].file == cString("fonts/fixed.pcf.gz"));
    TESTS_ASSERT(entries[1].isUnicode && entries[1].file == cString("fonts/6x13.pcf"));

    // A directory without an index adds nothing, and so does a missing one.
    cFontCatalog catalog;
    TESTS_ASSERT(catalog.addXFontDirectory(cString("data")) == 0);
    TESTS_ASSERT(catalog.addXFontDirectory(cString("data/no-such-directory")) == 0);
    TESTS_ASSERT(catalog.addSearchPath(cString("data/no-such-directory:data")) == 0);
    TESTS_ASSERT(catalog.getCount() == 0);
}

static void test_aliases()
{
    cFontCatalog catalog;
    catalog.addEntry(mockEntry("helvetica", 400, false, false, 12, 14));
    cFontAlias alias;
    TESTS_ASSERT(catalog.resolveFace(cString("Arial"), alias));
    TESTS_ASSERT(alias.xFamily == cString("helvetica") && alias.family == RASTER_FF_SWISS);
    TESTS_ASSERT(alias.defaultWeight == 0 && !alias.isOem);
    TESTS_ASSERT(catalog.resolveFace(cString("  ms SANS serif "), alias));   // case and blanks ignored
    TESTS_ASSERT(catalog.resolveFace(cString(" MS Sans Serif "), alias));
    TESTS_ASSERT(catalog.resolveFace(cString("System"), alias) && alias.defaultWeight == 700);
    TESTS_ASSERT(catalog.resolveFace(cString("helvetica"), alias));
    TESTS_ASSERT(!catalog.resolveFace(cString("Symbol"), alias));
    TESTS_ASSERT(!catalog.resolveFace(cString("Wingdings"), alias));
    TESTS_ASSERT(!catalog.resolveFace(cString(""), alias));
    TESTS_ASSERT(catalog.resolveFace(cString("times"), alias) && alias.xFamily == cString("times"));   // "Times" is an alias too
    TESTS_ASSERT(!catalog.resolveFace(cString("vision-builtin"), alias));   // not an alias, not in the catalog
    TESTS_ASSERT(catalog.resolveFace(cString("Terminal"), alias) && alias.isOem);
    TESTS_ASSERT(catalog.resolveFace(cString("Fixedsys"), alias) && !alias.isOem);
    TESTS_ASSERT(alias.family == RASTER_FF_MODERN && alias.fixedPitch);
}

static void test_enumFaces()
{
    cFontCatalog catalog;
    catalog.addEntry(mockEntry("helvetica", 400, false, false, 12, 14));
    catalog.addEntry(mockEntry("times", 400, false, false, 12, 14));
    catalog.addEntry(mockEntry("courier", 400, false, true, 12, 14));
    catalog.addEntry(mockEntry("fixed", 400, false, true, 13, 13));
    cArray<cString> names;
    catalog.enumFaces(names, false);
    TESTS_ASSERT(names.getSize() == 4);
    TESTS_ASSERT(names[0] == cString("Arial") && names[1] == cString("Courier New"));
    TESTS_ASSERT(names[2] == cString("Fixedsys") && names[3] == cString("Times New Roman"));
    catalog.enumFaces(names, true);
    TESTS_ASSERT(names.getSize() == 7);
    TESTS_ASSERT(names[3] == cString("MS Sans Serif") && names[4] == cString("System"));
    TESTS_ASSERT(names[5] == cString("Terminal") && names[6] == cString("Times New Roman"));
}

static void test_builtinAndFiles()
{
    cFontCatalog catalog;
    uint32 first = catalog.addBuiltin();
    TESTS_ASSERT(catalog.addBuiltin() == first && catalog.getCount() == 1);
    TESTS_ASSERT(catalog.getEntry(first).isBuiltin && catalog.getEntry(first).family == cString("vision-builtin"));
    cSmartPtr<cBitmapFont> strike = catalog.loadStrike(first);
    TESTS_ASSERT(strike->getGlyphCount() == 99);
    TESTS_EXCEPTION(catalog.getEntry(7));

    uint32 file = catalog.addFontFile(cString("data/vtest.bdf"));
    const cFontEntry& e = catalog.getEntry(file);
    TESTS_ASSERT(e.family == cString("vtest") && e.emHeight == 7 && e.cellHeight == 8);
    TESTS_ASSERT(e.weight == 400 && !e.italic && !e.fixedPitch);
    TESTS_ASSERT(e.file == cString("data/vtest.bdf"));
    TESTS_ASSERT(catalog.addFontFile(cString("data/vtest_bi.bdf")) != file);
    TESTS_ASSERT(catalog.getEntry(catalog.getCount() - 1).fixedPitch);
    TESTS_ASSERT(catalog.loadStrike(file)->getGlyphCount() == 8);
    TESTS_ALL_EXCEPTION(catalog.addFontFile(cString("data/no-such-file.bdf")));
}

// The twelve entries (family, weight, italic, fixed, em, cell, resX).
static cFontCatalog makeMockCatalog()
{
    static const struct { const char* family; int32 weight; bool italic; bool fixed; int32 em; int32 cell; int32 resX; }
        rows[] =
    {
        { "helvetica", 400, false, false, 10, 12, 75 },
        { "helvetica", 400, false, false, 12, 14, 75 },
        { "helvetica", 700, false, false, 12, 14, 75 },
        { "helvetica", 400, false, false, 11, 13, 100 },
        { "helvetica", 400, false, false, 14, 17, 75 },
        { "times", 400, false, false, 12, 14, 75 },
        { "times", 400, true, false, 12, 14, 75 },
        { "courier", 400, false, true, 12, 14, 75 },
        { "fixed", 400, false, true, 13, 13, 75 },
        { "fixed", 700, false, true, 13, 13, 75 },
        { "helvetica", 400, false, false, 20, 24, 75 },
        { "helvetica", 400, false, false, 20, 24, 100 },
    };
    cFontCatalog catalog;
    for (uint32 i = 0; i < sizeof(rows) / sizeof(rows[0]); i++)
    {
        cFontEntry e = mockEntry(rows[i].family, rows[i].weight, rows[i].italic, rows[i].fixed,
                                 rows[i].em, rows[i].cell);
        e.resX = rows[i].resX;
        catalog.addEntry(e);
    }
    return catalog;
}

static cFontLogFont request(const char* face, int32 height, uint32 weight = 0, bool italic = false,
                            uint8 pitchFamily = 0)
{
    cFontLogFont r;
    r.lfFaceName = cString(face);
    r.lfHeight = height;
    r.lfWeight = weight;
    r.lfItalic = italic;
    r.lfPitchAndFamily = pitchFamily;
    return r;
}

// The entry, synthesis and face name of a request.
static void expectMatch(cFontCatalog& catalog, const cFontLogFont& r, uint32 entry, uint32 synth,
                        const char* face)
{
    cFontMatch m;
    TESTS_ASSERT(catalog.match(r, m));
    TESTS_ASSERT(m.entryIndex == entry);
    TESTS_ASSERT(m.synth == synth);
    TESTS_ASSERT(m.faceName == cString(face));
}

static void test_matching()
{
    cFontCatalog c = makeMockCatalog();
    expectMatch(c, request("Arial", -12, 400), 1, 0, "Arial");
    expectMatch(c, request("Arial", -12, 700), 2, 0, "Arial");
    expectMatch(c, request("Arial", -14, 700), 4, RASTER_SYNTH_BOLD, "Arial");
    expectMatch(c, request("MS Sans Serif", 13), 3, 0, "MS Sans Serif");
    expectMatch(c, request("MS Sans Serif", -13), 1, 0, "MS Sans Serif");
    expectMatch(c, request("Arial", -9), 0, 0, "Arial");
    expectMatch(c, request("Times New Roman", -12, 0, true), 6, 0, "Times New Roman");
    expectMatch(c, request("Times New Roman", -12), 5, 0, "Times New Roman");
    expectMatch(c, request("Arial", -12, 0, true), 1, RASTER_SYNTH_ITALIC, "Arial");
    expectMatch(c, request("Courier New", -12), 7, 0, "Courier New");
    expectMatch(c, request("Fixedsys", 0), 8, 0, "Fixedsys");
    expectMatch(c, request("Fixedsys", 0, 700), 9, 0, "Fixedsys");
    expectMatch(c, request("Nonexistent", -13, 0, false, RASTER_FIXED_PITCH), 8, 0, "Fixedsys");
    expectMatch(c, request("Nonexistent", -12, 0, false, RASTER_FF_ROMAN), 5, 0, "Times New Roman");
    expectMatch(c, request("System", -12, 0), 2, 0, "System");
    expectMatch(c, request("Arial", 0), 1, 0, "Arial");
    expectMatch(c, request("Arial", 14), 1, 0, "Arial");
    expectMatch(c, request("Arial", -100), 11, 0, "Arial");
    cFontLogFont lines = request("Arial", -12, 400);
    lines.lfUnderline = true;
    lines.lfStrikeOut = true;
    expectMatch(c, lines, 1, RASTER_SYNTH_UNDERLINE | RASTER_SYNTH_STRIKEOUT, "Arial");
    expectMatch(c, request("helvetica", -12), 1, 0, "Arial");
    expectMatch(c, request("Terminal", -13), 8, 0, "Terminal");
    expectMatch(c, request("", -12, 0, false, 0), 1, 0, "Arial");
    expectMatch(c, request("Arial", -12, 600), 2, 0, "Arial");
    expectMatch(c, request("Arial", -12, 599), 1, 0, "Arial");

    // Only the times entries: the proportional chain goes helvetica, then times.
    cFontCatalog times;
    cFontEntry t5 = mockEntry("times", 400, false, false, 12, 14);
    cFontEntry t6 = mockEntry("times", 400, true, false, 12, 14);
    times.addEntry(t5);
    times.addEntry(t6);
    expectMatch(times, request("Arial", -12), 0, 0, "Times New Roman");

    // Only the built-in font: every request gets it.
    cFontCatalog builtin;
    builtin.addBuiltin();
    expectMatch(builtin, request("Arial", -12, 700), 0, RASTER_SYNTH_BOLD, "Vision Builtin");

    // An empty catalog matches nothing and creates no font.
    cFontCatalog empty;
    cFontMatch m;
    TESTS_ASSERT(!empty.match(request("Arial", -12), m));
    cSmartPtr<cRasterFont> none = empty.createFont(request("Arial", -12));
    TESTS_ASSERT(none.isEmpty());
}

static void test_enumFontsSizes()
{
    cFontCatalog c = makeMockCatalog();
    cArray<cFontEnumItem> items;
    c.enumFonts(cString("Arial"), items);
    static const int32 arial[][2] = { { 12, 400 }, { 13, 400 }, { 14, 400 }, { 14, 700 }, { 17, 400 }, { 24, 400 } };
    TESTS_ASSERT(items.getSize() == 6);
    for (uint32 i = 0; i < 6; i++)
    {
        TESTS_ASSERT(items[i].logFont.lfHeight == arial[i][0]);
        TESTS_ASSERT((int32)items[i].logFont.lfWeight == arial[i][1]);
        TESTS_ASSERT(items[i].logFont.lfFaceName == cString("Arial"));
        TESTS_ASSERT(items[i].fontType == RASTER_RASTER_FONTTYPE);
    }

    c.enumFonts(cString(""), items);
    TESTS_ASSERT(items.getSize() == 11);
    TESTS_ASSERT(items[6].logFont.lfFaceName == cString("Courier New"));
    TESTS_ASSERT(items[7].logFont.lfFaceName == cString("Fixedsys") && items[7].logFont.lfHeight == 13);
    TESTS_ASSERT(items[9].logFont.lfFaceName == cString("Times New Roman") && !items[9].logFont.lfItalic);
    TESTS_ASSERT(items[10].logFont.lfItalic);

    c.enumFonts(cString("MS Sans Serif"), items);
    TESTS_ASSERT(items.getSize() == 6 && items[0].logFont.lfFaceName == cString("MS Sans Serif"));
    c.enumFonts(cString("Symbol"), items);
    TESTS_ASSERT(items.getSize() == 0);
}

static void test_createFontFromFile()
{
    cFontCatalog catalog;
    uint32 index = catalog.addFontFile(cString("data/vtest.bdf"));
    cSmartPtr<cRasterFont> first = catalog.createFont(request("vtest", 8));
    TESTS_ASSERT(!first.isEmpty());
    const cFontMetrics& m = first->getMetrics();
    TESTS_ASSERT(m.tmHeight == 8 && m.tmAscent == 6 && m.tmAveCharWidth == 5 && m.tmMaxCharWidth == 7);
    cSmartPtr<cRasterFont> second = catalog.createFont(request("vtest", 8));
    TESTS_ASSERT(first->getStrike().getPointer() == second->getStrike().getPointer());
    TESTS_ASSERT(catalog.loadStrike(index).getPointer() == first->getStrike().getPointer());
}

// The cell height (ascent + descent) of the strike of an entry.
static int32 cellOf(cFontCatalog& catalog, uint32 index)
{
    cSmartPtr<cBitmapFont> strike = catalog.loadStrike(index);
    return strike->getAscent() + strike->getDescent();
}

static cFontLogFont sizedRequest(const char* face, int32 height, bool underline, uint32 weight)
{
    cFontLogFont r = request(face, height, weight);
    r.lfUnderline = underline;
    return r;
}

static void test_scaleFactor()
{
    cFontCatalog catalog;
    uint32 index = catalog.addFontFile(cString("data/vtest.bdf"));
    cSmartPtr<cBitmapFont> strike = catalog.loadStrike(index);
    TESTS_ASSERT(strike->getAscent() + strike->getDescent() == 8);
    // Cell height 8: k = round(h / 8), halves up, never below 1.
    static const struct { int32 height; int32 k; } cells[] =
        { { 0, 1 }, { 4, 1 }, { 8, 1 }, { 11, 1 }, { 12, 2 }, { 16, 2 }, { 20, 3 }, { 24, 3 }, { 28, 4 } };
    for (uint32 i = 0; i < sizeof(cells) / sizeof(cells[0]); i++)
        TESTS_ASSERT(cFontCatalog::integerScaleFactor(request("vtest", cells[i].height), *strike) == cells[i].k);
    // Negative heights are character (pixel size 7) heights.
    TESTS_ASSERT(cFontCatalog::integerScaleFactor(request("vtest", -7), *strike) == 1);
    TESTS_ASSERT(cFontCatalog::integerScaleFactor(request("vtest", -14), *strike) == 2);
    TESTS_ASSERT(cFontCatalog::integerScaleFactor(request("vtest", -21), *strike) == 3);
}

// The metrics, advances and glyph boxes of the 2x and 3x font are the native ones times k.
static void checkScaledMetrics(cFontCatalog& catalog, uint32 index, const char* face)
{
    int32 cell = cellOf(catalog, index);
    catalog.setIntegerScaling(false);
    cSmartPtr<cRasterFont> native = catalog.createFont(sizedRequest(face, cell, false, 0));
    TESTS_ASSERT(!native.isEmpty());
    catalog.setIntegerScaling(true);
    const cFontMetrics& m = native->getMetrics();
    for (int32 k = 2; k <= 3; k++)
    {
        cSmartPtr<cRasterFont> big = catalog.createFont(sizedRequest(face, cell * k, false, 0));
        TESTS_ASSERT(!big.isEmpty() && big->getStrike().getPointer() != native->getStrike().getPointer());
        TESTS_ASSERT(big->getStrike()->getGlyphCount() == native->getStrike()->getGlyphCount());
        const cFontMetrics& b = big->getMetrics();
        TESTS_ASSERT(b.tmHeight == k * m.tmHeight && b.tmAscent == k * m.tmAscent && b.tmDescent == k * m.tmDescent);
        TESTS_ASSERT(b.tmInternalLeading == k * m.tmInternalLeading);
        TESTS_ASSERT(b.tmMaxCharWidth == k * m.tmMaxCharWidth && b.tmWeight == m.tmWeight && b.tmOverhang == 0);
        // The rounded lowercase mean of the scaled advances is within a pixel of k times the native one.
        TESTS_ASSERT(b.tmAveCharWidth - k * m.tmAveCharWidth <= 1 && k * m.tmAveCharWidth - b.tmAveCharWidth <= 1);
        TESTS_ASSERT(big->getUnderlineTop() == k * native->getUnderlineTop());
        TESTS_ASSERT(big->getLineThickness() == k * native->getLineThickness());
        static const char kChars[] = "Hilxg ";
        for (uint32 i = 0; i + 1 < sizeof(kChars); i++)
        {
            uint32 c = (uint8)kChars[i];
            const cBitmapGlyph* gn = native->mapChar(c);
            const cBitmapGlyph* gb = big->mapChar(c);
            TESTS_ASSERT(gn != NULL && gb != NULL);
            TESTS_ASSERT(big->getAdvance(c) == k * native->getAdvance(c));
            TESTS_ASSERT(gb->width == k * gn->width && gb->height == k * gn->height);
            TESTS_ASSERT(gb->xoff == k * gn->xoff && gb->yoff == k * gn->yoff);
        }
    }
}

// The red pixels of a surface.
static uint32 countPixels(const cRasterSurface& s, pixelFormat red)
{
    uint32 n = 0;
    for (uint32 y = 0; y < s.getHeight(); y++)
        for (uint32 x = 0; x < s.getWidth(); x++)
        {
            pixelFormat v = 0;
            s.peekPixel(x, y, v);
            if (v == red)
                n++;
        }
    return n;
}

// A green surface of w x h pixels.
static void blankSurface(cRasterSurface& s, uint32 w, uint32 h)
{
    s.createOwned(w, h, cRasterFormat::makeMasks(32, 0xFF0000, 0xFF00, 0xFF, 0));
    s.fillAll(s.pixelFromRGB(0, 255, 0));
}

// Draw an ASCII string with the font in red on the green surface, transparent, top left at (x, y).
static void drawAscii(cRasterSurface& s, const cSmartPtr<cRasterFont>& font, int32 x, int32 y, const char* text)
{
    cRasterTextState state;
    state.font = font;
    state.textPixel = s.pixelFromRGB(255, 0, 0);
    state.bkMode = RASTER_TEXT_TRANSPARENT;
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP;
    cArray<char16> units;
    for (const char* p = text; *p != 0; p++)
        units.append((char16)(uint8)*p);
    TESTS_ASSERT(rasterTextOut(s, state, x, y, units.getBuffer(), units.getSize()));
}

// The native drawing at (x, y) scaled by k: every native red pixel is a k x k red block of the
// scaled drawing, which has no other red pixel.
static void expectBlockScaled(const cRasterSurface& native, const cRasterSurface& scaled, uint32 k)
{
    pixelFormat red = native.pixelFromRGB(255, 0, 0);
    uint32 lit = 0;
    for (uint32 y = 0; y < native.getHeight(); y++)
        for (uint32 x = 0; x < native.getWidth(); x++)
        {
            pixelFormat v = 0;
            native.peekPixel(x, y, v);
            bool isRed = (v == red);
            if (isRed)
                lit++;
            for (uint32 dy = 0; dy < k; dy++)
                for (uint32 dx = 0; dx < k; dx++)
                {
                    pixelFormat w = 0;
                    scaled.peekPixel(k * x + dx, k * y + dy, w);
                    TESTS_ASSERT((w == red) == isRed);
                }
        }
    TESTS_ASSERT(lit > 0);
    TESTS_ASSERT(countPixels(scaled, red) == k * k * lit);
}

// Renders "Hi" natively at (4, 4) and scaled by k at (4k, 4k): the drawings are block-equal.
static void checkScaledRendering(cFontCatalog& catalog, uint32 index, const char* face, bool underline)
{
    int32 cell = cellOf(catalog, index);
    catalog.setIntegerScaling(false);
    cSmartPtr<cRasterFont> native = catalog.createFont(sizedRequest(face, cell, underline, 0));
    catalog.setIntegerScaling(true);
    for (uint32 k = 2; k <= 3; k++)
    {
        cSmartPtr<cRasterFont> big = catalog.createFont(sizedRequest(face, cell * (int32)k, underline, 0));
        TESTS_ASSERT(!big.isEmpty());
        cRasterSurface s1, s2;
        blankSurface(s1, 40, 24);
        blankSurface(s2, 40 * k, 24 * k);
        drawAscii(s1, native, 4, 4, "Hi");
        drawAscii(s2, big, 4 * (int32)k, 4 * (int32)k, "Hi");
        expectBlockScaled(s1, s2, k);
    }
}

// Bold synthesis on a scaled strike: one device pixel more per advance, as on the native strike.
static void checkScaledBold(cFontCatalog& catalog, uint32 index, const char* face)
{
    int32 cell = cellOf(catalog, index);
    catalog.setIntegerScaling(false);
    cSmartPtr<cRasterFont> native = catalog.createFont(sizedRequest(face, cell, false, RASTER_FW_BOLD));
    TESTS_ASSERT(!native.isEmpty() && (native->getSynth() & RASTER_SYNTH_BOLD) != 0);
    catalog.setIntegerScaling(true);
    for (int32 k = 2; k <= 3; k++)
    {
        cSmartPtr<cRasterFont> big = catalog.createFont(sizedRequest(face, cell * k, false, RASTER_FW_BOLD));
        TESTS_ASSERT(!big.isEmpty() && (big->getSynth() & RASTER_SYNTH_BOLD) != 0);
        TESTS_ASSERT(big->getMetrics().tmOverhang == 1 && big->getMetrics().tmWeight == RASTER_FW_BOLD);
        TESTS_ASSERT(big->getMetrics().tmMaxCharWidth == k * (native->getMetrics().tmMaxCharWidth - 1) + 1);
        TESTS_ASSERT(big->getAdvance('H') - 1 == k * (native->getAdvance('H') - 1));
        TESTS_ASSERT(big->getAdvance('i') - 1 == k * (native->getAdvance('i') - 1));
    }
}

// With the option off (the default) the font is the native strike and draws its bytes, at any height.
static void checkScalingOff(cFontCatalog& catalog, uint32 index, const char* face)
{
    TESTS_ASSERT(!catalog.getIntegerScaling());
    int32 cell = cellOf(catalog, index);
    static const int32 heights[] = { 6, 10, 12, 16, 24, 2 };
    for (uint32 i = 0; i < sizeof(heights) / sizeof(heights[0]) + 1; i++)
    {
        int32 height = (i < sizeof(heights) / sizeof(heights[0])) ? heights[i] : cell;
        cSmartPtr<cRasterFont> font = catalog.createFont(sizedRequest(face, height, false, 0));
        TESTS_ASSERT(!font.isEmpty());
        TESTS_ASSERT(font->getStrike().getPointer() == catalog.loadStrike(index).getPointer());
        cSmartPtr<cRasterFont> reference = cRasterFont::create(catalog.loadStrike(index), 0,
                                                               cString(face), 0);
        cRasterSurface s1, s2;
        blankSurface(s1, 40, 24);
        blankSurface(s2, 40, 24);
        drawAscii(s1, font, 4, 4, "Hi");
        drawAscii(s2, reference, 4, 4, "Hi");
        TESTS_ASSERT(countPixels(s1, s1.pixelFromRGB(255, 0, 0)) > 0);
        for (uint32 y = 0; y < s1.getHeight(); y++)
            for (uint32 x = 0; x < s1.getWidth(); x++)
            {
                pixelFormat a = 0, b = 0;
                s1.peekPixel(x, y, a);
                s2.peekPixel(x, y, b);
                TESTS_ASSERT(a == b);
            }
    }
}

// Scaling checks on every kind of strike: built-in, PCF file and BDF file.
static void test_scaledStrikes()
{
    static const char* const kFiles[] = { "data/vtest.bdf", "data/vtest_le.pcf" };
    for (uint32 i = 0; i < sizeof(kFiles) / sizeof(kFiles[0]); i++)
    {
        cFontCatalog catalog;
        uint32 index = catalog.addFontFile(cString(kFiles[i]));
        checkScalingOff(catalog, index, "");
        checkScaledMetrics(catalog, index, "");
        checkScaledRendering(catalog, index, "", false);
        checkScaledRendering(catalog, index, "", true);
        checkScaledBold(catalog, index, "");
    }
    cFontCatalog builtin;
    uint32 index = builtin.addBuiltin();
    checkScalingOff(builtin, index, "");
    checkScaledMetrics(builtin, index, "");
    checkScaledRendering(builtin, index, "", false);
    checkScaledRendering(builtin, index, "", true);
    checkScaledBold(builtin, index, "");
}

class cTestFontCatalog : public cTestObject
{
public:
    virtual void test()
    {
        test_parseXlfd();
        test_fontsDir();
        test_aliases();
        test_enumFaces();
        test_builtinAndFiles();
        test_matching();
        test_enumFontsSizes();
        test_createFontFromFile();
        test_scaleFactor();
        test_scaledStrikes();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestFontCatalog g_globalTestFontCatalog;
