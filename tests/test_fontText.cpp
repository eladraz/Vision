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
 * test_fontText.cpp
 *
 * Unit tests of the text functions:
 * extents, the partial extents, character widths and ABC widths, and the
 * code page variant. The drawing tests are added with the drawing functions.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/font/fontLoader.h"
#include "Vision/font/fontText.h"
#include "tests.h"

// A state whose font is the vtest strike with the given synthetic styles.
static void selectFont(cRasterTextState& state, uint32 synth)
{
    cSmartPtr<cBitmapFont> strike(new cBitmapFont());
    cString path("data/vtest.bdf");
    cFontLoader::loadFile(*strike, path);
    state.font = cRasterFont::create(strike, synth, XSTL_STRING("vtest"), 0);
}

// Extent of a plain ASCII string.
static void extentOf(const cRasterTextState& state, const char* text, int32& width, int32& height)
{
    cArray<char16> units;
    uint32 n = 0;
    while (text[n] != '\0')
        n++;
    units.changeSize(n, (char16)0);
    for (uint32 i = 0; i < n; i++)
        units[i] = (char16)(uint8)text[i];
    TESTS_ASSERT(rasterGetTextExtent(state, n ? units.getBuffer() : NULL, n, width, height));
}

static void test_extents()
{
    cRasterTextState state;
    selectFont(state, RASTER_SYNTH_NONE);
    int32 w = 0, h = 0;
    extentOf(state, "", w, h);
    TESTS_ASSERT(w == 0 && h == 8);
    extentOf(state, "A", w, h);
    TESTS_ASSERT(w == 7 && h == 8);
    extentOf(state, "AB", w, h);
    TESTS_ASSERT(w == 14 && h == 8);
    extentOf(state, "A B", w, h);
    TESTS_ASSERT(w == 18 && h == 8);
    extentOf(state, "Z", w, h);
    TESTS_ASSERT(w == 6 && h == 8);

    // A surrogate pair is one character with the default glyph's advance.
    char16 pair[2] = { 0xD83D, 0xDE00 };
    TESTS_ASSERT(rasterGetTextExtent(state, pair, 2, w, h) && w == 6 && h == 8);

    // The ANSI variant: CP1252 bytes, 0xE9 (e acute) is not in the font: the default glyph.
    const uint8 ansi[] = { 'A', 'B' };
    TESTS_ASSERT(rasterGetTextExtentA(state, ansi, 2, cCodePage::CP1252, w, h) && w == 14 && h == 8);
    const uint8 euro[] = { 0xE9 };
    TESTS_ASSERT(rasterGetTextExtentA(state, euro, 1, cCodePage::CP1252, w, h) && w == 6 && h == 8);

    // charExtra is added to every character; bold adds one pixel to every advance.
    state.charExtra = 1;
    extentOf(state, "AB", w, h);
    TESTS_ASSERT(w == 16);
    state.charExtra = 0;
    cRasterTextState bold;
    selectFont(bold, RASTER_SYNTH_BOLD);
    extentOf(bold, "AB", w, h);
    TESTS_ASSERT(w == 16);

    // Justification: 5 extra pixels on the one space, or spread over two spaces (3 on the first).
    state.breakExtra = 5;
    state.breakCount = 1;
    extentOf(state, "A B", w, h);
    TESTS_ASSERT(w == 23);
    state.breakCount = 2;
    extentOf(state, "A B", w, h);
    TESTS_ASSERT(w == 21);
    state.breakExtra = 0;
    state.breakCount = 0;

    // A state without a font measures nothing.
    cRasterTextState none;
    TESTS_ASSERT(!rasterGetTextExtent(none, pair, 2, w, h) && w == 0 && h == 0);
}

static void test_partialExtents()
{
    cRasterTextState state;
    selectFont(state, RASTER_SYNTH_NONE);
    cArray<char16> units;
    units.changeSize(3, (char16)0);
    units[0] = 'A';
    units[1] = ' ';
    units[2] = 'B';
    int32 partial[3] = { 0, 0, 0 };
    uint32 fit = 0;
    int32 w = 0, h = 0;

    TESTS_ASSERT(rasterGetTextExtentEx(state, units.getBuffer(), 3, 12, fit, partial, w, h));
    TESTS_ASSERT(partial[0] == 7 && partial[1] == 11 && partial[2] == 18);
    TESTS_ASSERT(fit == 2 && w == 18 && h == 8);
    TESTS_ASSERT(rasterGetTextExtentEx(state, units.getBuffer(), 3, 6, fit, NULL, w, h) && fit == 0);
    TESTS_ASSERT(rasterGetTextExtentEx(state, units.getBuffer(), 3, -1, fit, NULL, w, h) && fit == 3);
    TESTS_ASSERT(rasterGetTextExtentEx(state, units.getBuffer(), 3, 7, fit, NULL, w, h) && fit == 1);
}

static void test_charWidths()
{
    cRasterTextState state;
    selectFont(state, RASTER_SYNTH_NONE);
    int32 widths[2] = { 0, 0 };
    TESTS_ASSERT(rasterGetCharWidths(*state.font, 65, 66, widths));
    TESTS_ASSERT(widths[0] == 7 && widths[1] == 7);
    int32 space = 0;
    TESTS_ASSERT(rasterGetCharWidths(*state.font, 32, 32, &space) && space == 4);
    TESTS_ASSERT(!rasterGetCharWidths(*state.font, 66, 65, widths));

    cFontABC abc[1];
    TESTS_ASSERT(rasterGetCharABC(*state.font, 65, 65, abc));
    TESTS_ASSERT(abc[0].abcA == 0 && abc[0].abcB == 7 && abc[0].abcC == 0);
}


// UTF-16 units of an ASCII literal (the test texts are plain characters).
static cArray<char16> wideText(const char* text)
{
    cArray<char16> units;
    uint32 n = 0;
    while (text[n] != '\0')
        n++;
    units.changeSize(n, (char16)0);
    for (uint32 i = 0; i < n; i++)
        units[i] = (char16)(uint8)text[i];
    return units;
}

// A 48 x 40 surface of 32 bpp pixels, filled with green (the background of the draw tests).
static void makeGreen(cRasterSurface& s, uint32 bpp = 32)
{
    if (bpp == 32)
        s.createOwned(48, 40, cRasterFormat::makeMasks(32, 0xFF0000, 0xFF00, 0xFF, 0));
    else
        s.createOwned(48, 40, cRasterFormat::makeMasks(24, 0xFF0000, 0xFF00, 0xFF, 0));
    s.fillAll(s.pixelFromRGB(0, 255, 0));
}

static bool pixelIs(const cRasterSurface& s, uint32 x, uint32 y, pixelFormat p)
{
    pixelFormat v = 0;
    s.peekPixel(x, y, v);
    return v == p;
}

static uint32 countPixels(const cRasterSurface& s, pixelFormat p)
{
    uint32 n = 0;
    for (uint32 y = 0; y < s.getHeight(); y++)
        for (uint32 x = 0; x < s.getWidth(); x++)
            if (pixelIs(s, x, y, p))
                n++;
    return n;
}

// Every pixel of the segments {y, x0, x1} (inclusive) has the pixel, and nothing else does.
static void expectSegments(const cRasterSurface& s, pixelFormat p, const int32 (*segments)[3], uint32 n)
{
    uint32 total = 0;
    for (uint32 i = 0; i < n; i++)
    {
        for (int32 x = segments[i][1]; x <= segments[i][2]; x++)
            TESTS_ASSERT(pixelIs(s, (uint32)x, (uint32)segments[i][0], p));
        total += (uint32)(segments[i][2] - segments[i][1] + 1);
    }
    TESTS_ASSERT(countPixels(s, p) == total);
}

static bool sameSurface(const cRasterSurface& a, const cRasterSurface& b)
{
    for (uint32 y = 0; y < a.getHeight(); y++)
        for (uint32 x = 0; x < a.getWidth(); x++)
        {
            pixelFormat pa = 0, pb = 0;
            a.peekPixel(x, y, pa);
            b.peekPixel(x, y, pb);
            if (pa != pb)
                return false;
        }
    return true;
}

// The red pixels of 'B' drawn at (10, 20) (T1), in segments {y, x0, x1}.
static const int32 kRedB[][3] = {
    { 20, 10, 14 }, { 21, 10, 10 }, { 21, 15, 15 }, { 22, 10, 14 },
    { 23, 10, 10 }, { 23, 15, 15 }, { 24, 10, 10 }, { 24, 15, 15 }, { 25, 10, 14 } };

// The state of the draw tests: red text, blue background, the font, top left alignment.
static void prepareState(cRasterTextState& state, const cRasterSurface& s, uint32 synth = RASTER_SYNTH_NONE)
{
    selectFont(state, synth);
    state.textPixel = s.pixelFromRGB(255, 0, 0);
    state.bkPixel = s.pixelFromRGB(0, 0, 255);
    state.bkMode = RASTER_TEXT_TRANSPARENT;
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP;
    state.charExtra = 0;
    state.breakExtra = 0;
    state.breakCount = 0;
    state.curX = 0;
    state.curY = 0;
}

static void test_drawing()
{
    cRasterSurface s;
    makeGreen(s);
    cRasterTextState state;
    prepareState(state, s);
    pixelFormat red = state.textPixel, blue = state.bkPixel, green = s.pixelFromRGB(0, 255, 0);

    // T1: transparent, top left.
    TESTS_ASSERT(rasterTextOut(s, state, 10, 20, wideText("B").getBuffer(), 1));
    expectSegments(s, red, kRedB, 9);
    TESTS_ASSERT(countPixels(s, blue) == 0);
    TESTS_ASSERT(countPixels(s, green) == 48 * 40 - 21);

    // T3: the other alignments place the same picture.
    cRasterSurface other;
    makeGreen(other);
    state.align = RASTER_TA_LEFT | RASTER_TA_BASELINE;
    rasterTextOut(other, state, 10, 26, wideText("B").getBuffer(), 1);
    TESTS_ASSERT(sameSurface(s, other));
    makeGreen(other);
    state.align = RASTER_TA_LEFT | RASTER_TA_BOTTOM;
    rasterTextOut(other, state, 10, 28, wideText("B").getBuffer(), 1);
    TESTS_ASSERT(sameSurface(s, other));
    makeGreen(other);
    state.align = RASTER_TA_RIGHT | RASTER_TA_TOP;
    rasterTextOut(other, state, 17, 20, wideText("B").getBuffer(), 1);
    TESTS_ASSERT(sameSurface(s, other));
    makeGreen(other);
    state.align = RASTER_TA_CENTER | RASTER_TA_TOP;
    rasterTextOut(other, state, 13, 20, wideText("B").getBuffer(), 1);
    TESTS_ASSERT(sameSurface(s, other));
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP;

    // T2: opaque background fills the text box [10,17) x [20,28) around the ink.
    makeGreen(other);
    state.bkMode = RASTER_TEXT_OPAQUE;
    rasterTextOut(other, state, 10, 20, wideText("B").getBuffer(), 1);
    TESTS_ASSERT(countPixels(other, red) == 21);
    TESTS_ASSERT(countPixels(other, blue) == 35);
    TESTS_ASSERT(countPixels(other, green) == 48 * 40 - 56);
    state.bkMode = RASTER_TEXT_TRANSPARENT;

    // T4: the descender 'g' at the origin.
    makeGreen(other);
    static const int32 kRedG[][3] = {
        { 2, 1, 4 }, { 3, 0, 0 }, { 3, 4, 4 }, { 4, 1, 4 }, { 5, 4, 4 }, { 6, 0, 0 }, { 6, 4, 4 }, { 7, 1, 3 } };
    rasterTextOut(other, state, 0, 0, wideText("g").getBuffer(), 1);
    expectSegments(other, red, kRedG, 8);

    // T5: ETO_CLIPPED to the rectangle (12,21,15,24) leaves only the row y22 x12..14.
    makeGreen(other);
    cRasterRect clip(12, 21, 15, 24);
    rasterExtTextOut(other, state, 10, 20, RASTER_ETO_CLIPPED, &clip,
                     wideText("B").getBuffer(), 1, NULL);
    TESTS_ASSERT(countPixels(other, red) == 3);
    // ETO_OPAQUE with a rectangle fills it (144 pixels) before the text.
    makeGreen(other);
    cRasterRect box(8, 18, 20, 30);
    rasterExtTextOut(other, state, 10, 20, RASTER_ETO_OPAQUE, &box, wideText("B").getBuffer(), 1, NULL);
    TESTS_ASSERT(countPixels(other, blue) == 123 && countPixels(other, red) == 21);
    // ETO_OPAQUE without a rectangle is ignored.
    makeGreen(other);
    rasterExtTextOut(other, state, 10, 20, RASTER_ETO_OPAQUE, NULL, wideText("B").getBuffer(), 1, NULL);
    expectSegments(other, red, kRedB, 9);
    // ETO_OPAQUE with an empty string still fills the rectangle, whatever the background mode.
    makeGreen(other);
    state.bkMode = RASTER_TEXT_TRANSPARENT;
    rasterExtTextOut(other, state, 10, 20, RASTER_ETO_OPAQUE, &box, NULL, 0, NULL);
    TESTS_ASSERT(countPixels(other, blue) == 144 && countPixels(other, red) == 0);
    state.bkMode = RASTER_TEXT_OPAQUE;

    // T6: a surface clip list {(12,0,48,40)} hides the left part; an empty list hides all.
    makeGreen(other);
    cRasterRect part(12, 0, 48, 40);
    other.setClipRects(&part, 1);
    rasterTextOut(other, state, 10, 20, wideText("B").getBuffer(), 1);
    TESTS_ASSERT(countPixels(other, red) == 12);
    other.setClipRects(NULL, 0);
    makeGreen(other);
    other.setClipRects(NULL, 0);
    rasterTextOut(other, state, 10, 20, wideText("B").getBuffer(), 1);
    TESTS_ASSERT(countPixels(other, red) == 0);
    other.clearClip();

    // T7: the current position replaces x and y; the position moves afterwards.
    cRasterSurface ref;
    makeGreen(ref);
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP;
    rasterTextOut(ref, state, 5, 3, wideText("AB").getBuffer(), 2);
    makeGreen(other);
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP | RASTER_TA_UPDATECP;
    state.curX = 5;
    state.curY = 3;
    rasterTextOut(other, state, 30, 30, wideText("AB").getBuffer(), 2);
    TESTS_ASSERT(sameSurface(ref, other) && state.curX == 19 && state.curY == 3);
    makeGreen(ref);
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP;
    rasterTextOut(ref, state, 6, 3, wideText("AB").getBuffer(), 2);
    makeGreen(other);
    state.align = RASTER_TA_RIGHT | RASTER_TA_TOP | RASTER_TA_UPDATECP;
    state.curX = 20;
    state.curY = 3;
    rasterTextOut(other, state, 0, 0, wideText("AB").getBuffer(), 2);
    TESTS_ASSERT(sameSurface(ref, other) && state.curX == 6);
    makeGreen(ref);
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP;
    rasterTextOut(ref, state, 13, 3, wideText("AB").getBuffer(), 2);
    makeGreen(other);
    state.align = RASTER_TA_CENTER | RASTER_TA_TOP | RASTER_TA_UPDATECP;
    state.curX = 20;
    state.curY = 3;
    rasterTextOut(other, state, 0, 0, wideText("AB").getBuffer(), 2);
    TESTS_ASSERT(sameSurface(ref, other) && state.curX == 27);
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP;

    // T10: no font, empty text: nothing changes.
    cRasterTextState none;
    makeGreen(other);
    TESTS_ASSERT(!rasterTextOut(other, none, 10, 20, wideText("B").getBuffer(), 1));
    TESTS_ASSERT(countPixels(other, green) == 48 * 40);
    makeGreen(other);
    TESTS_ASSERT(rasterTextOut(other, state, 10, 20, wideText("B").getBuffer(), 0));
    TESTS_ASSERT(countPixels(other, red) == 0);
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP | RASTER_TA_UPDATECP;
    state.curX = 7;
    TESTS_ASSERT(rasterTextOut(other, state, 10, 20, wideText("B").getBuffer(), 0) && state.curX == 7);
    state.align = RASTER_TA_LEFT | RASTER_TA_TOP;

    // T11: CP1252 bytes draw like the UTF-16 call; the euro sign has no glyph (default '?').
    makeGreen(other);
    const uint8 ab[] = { 'A', 'B' };
    rasterTextOutA(other, state, 10, 20, ab, 2, cCodePage::CP1252);
    makeGreen(ref);
    rasterTextOut(ref, state, 10, 20, wideText("AB").getBuffer(), 2);
    TESTS_ASSERT(sameSurface(ref, other));
    makeGreen(other);
    const uint8 euro[] = { 0x80 };
    rasterTextOutA(other, state, 10, 20, euro, 1, cCodePage::CP1252);
    makeGreen(ref);
    rasterTextOut(ref, state, 10, 20, wideText("?").getBuffer(), 1);
    TESTS_ASSERT(sameSurface(ref, other));

    // T8: charExtra 2 moves the second glyph to pen 9; dx = {10, 3} moves it to 10.
    makeGreen(other);
    state.charExtra = 2;
    rasterTextOut(other, state, 0, 0, wideText("AB").getBuffer(), 2);
    static const int32 kRowZero[][3] = { { 0, 1, 4 }, { 0, 9, 13 } };
    TESTS_ASSERT(countPixels(other, red) == 18 + 21);
    TESTS_ASSERT(pixelIs(other, 9, 0, red) && pixelIs(other, 13, 0, red) && !pixelIs(other, 14, 0, red));
    int32 widthRaw = 0, heightRaw = 0;
    rasterGetTextExtent(state, wideText("AB").getBuffer(), 2, widthRaw, heightRaw);
    TESTS_ASSERT(widthRaw == 18);
    (void)kRowZero;
    makeGreen(other);
    state.charExtra = 0;
    state.bkMode = RASTER_TEXT_OPAQUE;
    int32 dx[2] = { 10, 3 };
    rasterExtTextOut(other, state, 0, 0, 0, NULL, wideText("AB").getBuffer(), 2, dx);
    TESTS_ASSERT(pixelIs(other, 10, 0, red) && pixelIs(other, 14, 0, red) && !pixelIs(other, 15, 0, red));
    // The box is 13 x 8; the red pixels inside it are 18 of A and 12 of B (B reaches x = 14).
    TESTS_ASSERT(countPixels(other, blue) == 13 * 8 - 30);
    state.bkMode = RASTER_TEXT_TRANSPARENT;

    // T9: the same red pixels on a 24 bpp surface.
    cRasterSurface deep;
    makeGreen(deep, 24);
    cRasterTextState deepState = state;
    deepState.textPixel = deep.pixelFromRGB(255, 0, 0);
    deepState.bkPixel = deep.pixelFromRGB(0, 0, 255);
    rasterTextOut(deep, deepState, 10, 20, wideText("B").getBuffer(), 1);
    expectSegments(deep, deepState.textPixel, kRedB, 9);
}

// Synthetic styles on the 'B' at (10, 20).
static void test_styles()
{
    cRasterSurface s;
    makeGreen(s);
    cRasterTextState state;
    prepareState(state, s, RASTER_SYNTH_BOLD);
    pixelFormat red = state.textPixel, blue = state.bkPixel;

    // Bold: every run gets one more pixel on the right; the advance is 8.
    static const int32 kBold[][3] = {
        { 20, 10, 15 }, { 21, 10, 11 }, { 21, 15, 16 }, { 22, 10, 15 }, { 23, 10, 11 },
        { 23, 15, 16 }, { 24, 10, 11 }, { 24, 15, 16 }, { 25, 10, 15 } };
    TESTS_ASSERT(rasterTextOut(s, state, 10, 20, wideText("B").getBuffer(), 1));
    expectSegments(s, red, kBold, 9);
    int32 width = 0, height = 0;
    TESTS_ASSERT(rasterGetTextExtent(state, wideText("B").getBuffer(), 1, width, height) && width == 8);

    // Italic: the rows 0..1 above the baseline move right by one pixel.
    prepareState(state, s, RASTER_SYNTH_ITALIC);
    makeGreen(s);
    static const int32 kItalic[][3] = {
        { 20, 11, 15 }, { 21, 11, 11 }, { 21, 16, 16 }, { 22, 10, 14 }, { 23, 10, 10 },
        { 23, 15, 15 }, { 24, 10, 10 }, { 24, 15, 15 }, { 25, 10, 14 } };
    rasterTextOut(s, state, 10, 20, wideText("B").getBuffer(), 1);
    expectSegments(s, red, kItalic, 9);

    // Underline: the T1 picture and the row 27 over the whole box x10..16.
    prepareState(state, s, RASTER_SYNTH_UNDERLINE);
    makeGreen(s);
    static const int32 kUnderline[][3] = {
        { 20, 10, 14 }, { 21, 10, 10 }, { 21, 15, 15 }, { 22, 10, 14 }, { 23, 10, 10 },
        { 23, 15, 15 }, { 24, 10, 10 }, { 24, 15, 15 }, { 25, 10, 14 }, { 27, 10, 16 } };
    rasterTextOut(s, state, 10, 20, wideText("B").getBuffer(), 1);
    expectSegments(s, red, kUnderline, 10);

    // Strikeout: row 23 over the box x10..16 (the glyph pixels there are part of it).
    prepareState(state, s, RASTER_SYNTH_STRIKEOUT);
    makeGreen(s);
    static const int32 kStrike[][3] = {
        { 20, 10, 14 }, { 21, 10, 10 }, { 21, 15, 15 }, { 22, 10, 14 }, { 23, 10, 16 },
        { 24, 10, 10 }, { 24, 15, 15 }, { 25, 10, 14 } };
    rasterTextOut(s, state, 10, 20, wideText("B").getBuffer(), 1);
    expectSegments(s, red, kStrike, 8);

    // Underline and strikeout together: 33 pixels.
    prepareState(state, s, RASTER_SYNTH_UNDERLINE | RASTER_SYNTH_STRIKEOUT);
    makeGreen(s);
    static const int32 kBoth[][3] = {
        { 20, 10, 14 }, { 21, 10, 10 }, { 21, 15, 15 }, { 22, 10, 14 }, { 23, 10, 16 },
        { 24, 10, 10 }, { 24, 15, 15 }, { 25, 10, 14 }, { 27, 10, 16 } };
    rasterTextOut(s, state, 10, 20, wideText("B").getBuffer(), 1);
    expectSegments(s, red, kBoth, 9);

    // Opaque background with an underline: the underline is red over the blue box.
    prepareState(state, s, RASTER_SYNTH_UNDERLINE);
    makeGreen(s);
    state.bkMode = RASTER_TEXT_OPAQUE;
    rasterTextOut(s, state, 10, 20, wideText("B").getBuffer(), 1);
    TESTS_ASSERT(countPixels(s, red) == 28 && countPixels(s, blue) == 28);
    TESTS_ASSERT(pixelIs(s, 16, 27, red) && pixelIs(s, 10, 27, red));

    // Bold and italic: shear first, then the extra pixel (row y20 is x11..16).
    prepareState(state, s, RASTER_SYNTH_BOLD | RASTER_SYNTH_ITALIC);
    makeGreen(s);
    static const int32 kBoldItalic[][3] = {
        { 20, 11, 16 }, { 21, 11, 12 }, { 21, 16, 17 }, { 22, 10, 15 }, { 23, 10, 11 },
        { 23, 15, 16 }, { 24, 10, 11 }, { 24, 15, 16 }, { 25, 10, 15 } };
    rasterTextOut(s, state, 10, 20, wideText("B").getBuffer(), 1);
    expectSegments(s, red, kBoldItalic, 9);
}

// DrawText on the 48 x 40 surface; the expected pictures are TextOut pictures.
static void test_drawText()
{
    cRasterSurface s;
    makeGreen(s);
    cRasterTextState state;
    prepareState(state, s);
    pixelFormat red = state.textPixel, blue = state.bkPixel, green = s.pixelFromRGB(0, 255, 0);

    // Two lines, the second one 8 rows lower; the return is the height.
    cRasterRect rect(0, 0, 40, 40);
    TESTS_ASSERT(rasterDrawText(s, state, wideText("AB\nA").getBuffer(), 4, rect, 0) == 16);
    TESTS_ASSERT(countPixels(s, red) == 18 + 21 + 18);
    TESTS_ASSERT(pixelIs(s, 2, 8, red) && pixelIs(s, 2, 0, red));
    TESTS_ASSERT(rect.left == 0 && rect.top == 0);

    // CALCRECT: the size of the text, nothing drawn; the width is the widest line.
    makeGreen(s);
    cRasterRect calc(0, 0, 100, 100);
    TESTS_ASSERT(rasterDrawText(s, state, wideText("AB\nA B").getBuffer(), 6, calc,
                                RASTER_DT_CALCRECT) == 16);
    TESTS_ASSERT(calc.left == 0 && calc.top == 0 && calc.right == 18 && calc.bottom == 16);
    TESTS_ASSERT(countPixels(s, red) == 0);

    // CALCRECT with WORDBREAK keeps the rectangle width.
    cRasterRect wrapCalc(0, 0, 20, 100);
    TESTS_ASSERT(rasterDrawText(s, state, wideText("A B A").getBuffer(), 5, wrapCalc,
                                RASTER_DT_CALCRECT | RASTER_DT_WORDBREAK) == 16);
    TESTS_ASSERT(wrapCalc.right == 20 && wrapCalc.bottom == 16);

    // Single line placement: centre, right, and bottom with the vertical centre.
    makeGreen(s);
    cRasterRect centre(0, 0, 30, 20);
    rasterDrawText(s, state, wideText("A").getBuffer(), 1, centre,
                   RASTER_DT_SINGLELINE | RASTER_DT_VCENTER | RASTER_DT_CENTER);
    TESTS_ASSERT(countPixels(s, red) == 18 && pixelIs(s, 12, 6, red) && !pixelIs(s, 11, 6, red));
    makeGreen(s);
    cRasterRect right(0, 0, 30, 20);
    rasterDrawText(s, state, wideText("A").getBuffer(), 1, right, RASTER_DT_SINGLELINE | RASTER_DT_RIGHT);
    TESTS_ASSERT(pixelIs(s, 24, 0, red) && countPixels(s, red) == 18);
    makeGreen(s);
    cRasterRect bottom(0, 0, 30, 20);
    rasterDrawText(s, state, wideText("A").getBuffer(), 1, bottom, RASTER_DT_SINGLELINE | RASTER_DT_BOTTOM);
    TESTS_ASSERT(pixelIs(s, 1, 12, red) && countPixels(s, red) == 18);

    // The prefix: '&A' underlines the A (row 7, x0..6); '&&' is one '&' (the default glyph).
    makeGreen(s);
    cRasterRect prefix(0, 0, 40, 40);
    rasterDrawText(s, state, wideText("&A").getBuffer(), 2, prefix, 0);
    TESTS_ASSERT(countPixels(s, red) == 18 + 7 && pixelIs(s, 0, 7, red) && pixelIs(s, 6, 7, red));
    TESTS_ASSERT(!pixelIs(s, 7, 7, red));
    makeGreen(s);
    rasterDrawText(s, state, wideText("A&&B").getBuffer(), 4, prefix, 0);
    cRasterSurface expected;
    makeGreen(expected);
    rasterTextOut(expected, state, 0, 0, wideText("A?B").getBuffer(), 3);
    TESTS_ASSERT(sameSurface(s, expected));
    makeGreen(s);
    rasterDrawText(s, state, wideText("&A").getBuffer(), 2, prefix, RASTER_DT_NOPREFIX);
    makeGreen(expected);
    rasterTextOut(expected, state, 0, 0, wideText("?A").getBuffer(), 2);
    TESTS_ASSERT(sameSurface(s, expected));

    // Word wrap: 18 pixels fit "A B"; 17 do not.
    makeGreen(s);
    cRasterRect wrap18(0, 0, 18, 100);
    TESTS_ASSERT(rasterDrawText(s, state, wideText("A B A").getBuffer(), 5, wrap18, RASTER_DT_WORDBREAK) == 16);
    cRasterRect wrap17(0, 0, 17, 100);
    TESTS_ASSERT(rasterDrawText(s, state, wideText("A B A").getBuffer(), 5, wrap17, RASTER_DT_WORDBREAK) == 24);

    // Tabs: the eight character tab (8 * 5 pixels) puts the B at x 40.
    makeGreen(s);
    cRasterRect tab(0, 0, 100, 40);
    rasterDrawText(s, state, wideText("A\tB").getBuffer(), 3, tab, RASTER_DT_EXPANDTABS);
    makeGreen(expected);
    rasterTextOut(expected, state, 0, 0, wideText("A").getBuffer(), 1);
    rasterTextOut(expected, state, 40, 0, wideText("B").getBuffer(), 1);
    TESTS_ASSERT(sameSurface(s, expected));

    // OPAQUE: each line's box is filled, the rest of the rectangle is untouched.
    makeGreen(s);
    state.bkMode = RASTER_TEXT_OPAQUE;
    cRasterRect opaque(0, 0, 40, 40);
    rasterDrawText(s, state, wideText("A\nA").getBuffer(), 3, opaque, 0);
    TESTS_ASSERT(countPixels(s, red) == 36 && countPixels(s, blue) == 2 * 56 - 36);
    TESTS_ASSERT(countPixels(s, green) == 48 * 40 - 112);
    state.bkMode = RASTER_TEXT_TRANSPARENT;

    // Empty text and no font: nothing, height 0.
    makeGreen(s);
    cRasterRect none(0, 0, 40, 40);
    TESTS_ASSERT(rasterDrawText(s, state, wideText("").getBuffer(), 0, none, 0) == 0);
    cRasterTextState noFont;
    TESTS_ASSERT(rasterDrawText(s, noFont, wideText("A").getBuffer(), 1, none, 0) == 0);
    TESTS_ASSERT(countPixels(s, green) == 48 * 40);
}

// Ellipsis: the shortened line is compared with the picture of its text.
static void test_ellipsis()
{
    cRasterSurface s;
    makeGreen(s);
    cRasterTextState state;
    prepareState(state, s);
    cRasterSurface expected;

    // END: "AAAA" (28 wide) in 20 pixels keeps "A" and the dots: "A..." is 16 pixels.
    cRasterRect rect(0, 0, 20, 8);
    cString16 modified;
    int32 h = rasterDrawText(s, state, wideText("AAAA").getBuffer(), 4, rect,
                             RASTER_DT_SINGLELINE | RASTER_DT_END_ELLIPSIS | RASTER_DT_MODIFYSTRING,
                             &modified);
    TESTS_ASSERT(h == 8);
    TESTS_ASSERT(modified.length() == 4 && modified == cString16(wideText("A...").getBuffer(), 4));
    makeGreen(expected);
    rasterTextOut(expected, state, 0, 0, wideText("A...").getBuffer(), 4);
    TESTS_ASSERT(sameSurface(s, expected));

    // Only two dots fit in 8 pixels (three need 9).
    makeGreen(s);
    cRasterRect narrow(0, 0, 8, 8);
    rasterDrawText(s, state, wideText("AAAA").getBuffer(), 4, narrow,
                   RASTER_DT_SINGLELINE | RASTER_DT_END_ELLIPSIS);
    makeGreen(expected);
    rasterTextOut(expected, state, 0, 0, wideText("..").getBuffer(), 2);
    TESTS_ASSERT(sameSurface(s, expected));

    // PATH: "AAAA\B" in 24 pixels keeps the tail "\B" (13 pixels) and drops the head: "...\B".
    makeGreen(s);
    cRasterRect path(0, 0, 24, 8);
    rasterDrawText(s, state, wideText("AAAA\\B").getBuffer(), 6, path,
                   RASTER_DT_SINGLELINE | RASTER_DT_PATH_ELLIPSIS | RASTER_DT_MODIFYSTRING, &modified);
    TESTS_ASSERT(modified == cString16(wideText("...\\B").getBuffer(), 5));
    makeGreen(expected);
    rasterTextOut(expected, state, 0, 0, wideText("...\\B").getBuffer(), 5);
    TESTS_ASSERT(sameSurface(s, expected));

    // WORD: "A A A" (27) in 20 pixels is cut at the word start: "A..." (16), not "A ..." (19).
    makeGreen(s);
    cRasterRect word(0, 0, 20, 8);
    rasterDrawText(s, state, wideText("A A A").getBuffer(), 5, word,
                   RASTER_DT_SINGLELINE | RASTER_DT_WORD_ELLIPSIS | RASTER_DT_MODIFYSTRING, &modified);
    TESTS_ASSERT(modified == cString16(wideText("A...").getBuffer(), 4));
    makeGreen(expected);
    rasterTextOut(expected, state, 0, 0, wideText("A...").getBuffer(), 4);
    TESTS_ASSERT(sameSurface(s, expected));
    makeGreen(s);
    cRasterRect endCut(0, 0, 20, 8);
    rasterDrawText(s, state, wideText("A A A").getBuffer(), 5, endCut,
                   RASTER_DT_SINGLELINE | RASTER_DT_END_ELLIPSIS | RASTER_DT_MODIFYSTRING, &modified);
    // END cuts at any character: "A " (11) and the dots (9) are 20 pixels.
    TESTS_ASSERT(modified == cString16(wideText("A ...").getBuffer(), 5));

    // A line that fits is not touched.
    makeGreen(s);
    cRasterRect wide(0, 0, 40, 8);
    rasterDrawText(s, state, wideText("A").getBuffer(), 1, wide,
                   RASTER_DT_SINGLELINE | RASTER_DT_END_ELLIPSIS | RASTER_DT_MODIFYSTRING, &modified);
    TESTS_ASSERT(modified == cString16(wideText("A").getBuffer(), 1));
}

class cTestFontText : public cTestObject
{
public:
    virtual void test()
    {
        test_extents();
        test_partialExtents();
        test_charWidths();
        test_drawing();
        test_styles();
        test_drawText();
        test_ellipsis();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestFontText g_globalTestFontText;
