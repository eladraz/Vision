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
 * test_fontReal.cpp
 *
 * Tests against the real X bitmap fonts.
 * The fonts come only from the directories of VISION_FONT_PATH (the test never
 * guesses a path); without the variable the test prints SKIP and passes.
 * Fonts are not part of the repository.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "Vision/font/fontCatalog.h"
#include "Vision/font/fontText.h"
#include "tests.h"

static cFontLogFont realRequest(const char* face, int32 height, uint32 weight = 0)
{
    cFontLogFont r;
    r.lfFaceName = cString(face);
    r.lfHeight = height;
    r.lfWeight = weight;
    return r;
}

static void test_realFonts()
{
    cString path;
    if (!cOS::getEnvironmentVariable("VISION_FONT_PATH", path) || path.length() == 0)
    {
        cout << "SKIP: VISION_FONT_PATH not set ";
        return;
    }
    cFontCatalog catalog;
    TESTS_ASSERT(catalog.addSearchPath(path) >= 1);

    cArray<cString> faces;
    catalog.enumFaces(faces, false);
    bool hasFixed = false, hasHelvetica = false;
    for (uint32 i = 0; i < faces.getSize(); i++)
    {
        hasFixed = hasFixed || (faces[i] == cString("Fixedsys"));
        hasHelvetica = hasHelvetica || (faces[i] == cString("Arial"));
    }

    if (hasFixed)
    {
        // Fixedsys -13 is the 6x13 misc font: a fixed pitch strike of 13 rows.
        cSmartPtr<cRasterFont> font = catalog.createFont(realRequest("Fixedsys", -13));
        TESTS_ASSERT(!font.isEmpty());
        const cFontMetrics& m = font->getMetrics();
        TESTS_ASSERT(m.tmHeight == 13 && m.tmAveCharWidth == 6 && m.tmMaxCharWidth == 6);
        TESTS_ASSERT((m.tmPitchAndFamily & 1) == 0);
        cRasterTextState state;
        state.font = font;
        cArray<char16> hello;
        const char* text = "Hello";
        for (uint32 i = 0; i < 5; i++)
            hello.append((char16)(uint8)text[i]);
        int32 w = 0, h = 0;
        TESTS_ASSERT(rasterGetTextExtent(state, hello.getBuffer(), 5, w, h) && w == 30 && h == 13);
    }

    if (hasHelvetica)
    {
        cSmartPtr<cRasterFont> font = catalog.createFont(realRequest("MS Sans Serif", -12));
        TESTS_ASSERT(!font.isEmpty());
        TESTS_ASSERT(font->getMetrics().tmHeight > 0 && font->getMetrics().tmInternalLeading >= 0);
        cRasterTextState state;
        state.font = font;
        cArray<char16> wide, narrow;
        for (uint32 i = 0; i < 4; i++)
        {
            wide.append((char16)'W');
            narrow.append((char16)'i');
        }
        int32 ww = 0, wh = 0, nw = 0, nh = 0;
        TESTS_ASSERT(rasterGetTextExtent(state, wide.getBuffer(), 4, ww, wh));
        TESTS_ASSERT(rasterGetTextExtent(state, narrow.getBuffer(), 4, nw, nh));
        TESTS_ASSERT(ww > nw);
    }

    // Every size of Arial loads and draws; the sizes grow strictly.
    cArray<cFontEnumItem> items;
    catalog.enumFonts(cString("Arial"), items);
    if (hasHelvetica)
    {
        TESTS_ASSERT(items.getSize() > 0);
        // Strictly increasing in (size, weight, italic): one size may have several styles.
        for (uint32 i = 1; i < items.getSize(); i++)
        {
            const cFontLogFont& a = items[i - 1].logFont;
            const cFontLogFont& b = items[i].logFont;
            bool later = b.lfHeight > a.lfHeight ||
                         (b.lfHeight == a.lfHeight && (b.lfWeight > a.lfWeight ||
                          (b.lfWeight == a.lfWeight && b.lfItalic && !a.lfItalic)));
            TESTS_ASSERT(later);
        }
    }
    for (uint32 i = 0; i < items.getSize(); i++)
    {
        cSmartPtr<cRasterFont> font = catalog.createFont(realRequest("Arial", items[i].logFont.lfHeight,
                                                                    items[i].logFont.lfWeight));
        TESTS_ASSERT(!font.isEmpty());
        cRasterSurface s;
        s.createOwned(200, 40, cRasterFormat::makeMasks(32, 0xFF0000, 0xFF00, 0xFF, 0));
        pixelFormat white = s.pixelFromRGB(255, 255, 255);
        s.fillAll(white);
        cRasterTextState state;
        state.font = font;
        state.textPixel = s.pixelFromRGB(0, 0, 0);
        state.bkPixel = white;
        cArray<char16> sentence;
        const char* text = "The quick brown fox";
        uint32 n = 0;
        while (text[n] != '\0')
            sentence.append((char16)(uint8)text[n++]);
        TESTS_ASSERT(rasterTextOut(s, state, 2, 2, sentence.getBuffer(), n));
        uint32 ink = 0;
        for (uint32 y = 0; y < s.getHeight(); y++)
            for (uint32 x = 0; x < s.getWidth(); x++)
            {
                pixelFormat p = 0;
                s.peekPixel(x, y, p);
                if (p != white)
                    ink++;
            }
        TESTS_ASSERT(ink > 0);
    }
}

class cTestFontReal : public cTestObject
{
public:
    virtual void test()
    {
        test_realFonts();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestFontReal g_globalTestFontReal;
