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
 * fontBitmap.cpp
 *
 * cBitmapFont: the glyph table of one strike, its properties and the
 * typed getters with their fallbacks. Glyphs are
 * sorted by code in finish(); the Latin-1 index makes findGlyph O(1) below 256.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontBitmap.h"
#include "Vision/font/internal/fontInternal.h"

// Stable bottom-up merge sort by code (equal codes keep their insertion order).
static void sortGlyphs(cArray<cBitmapGlyph>& glyphs)
{
    uint32 n = glyphs.getSize();
    if (n < 2)
        return;
    cArray<cBitmapGlyph> tmp;
    tmp.changeSize(n);
    for (uint32 width = 1; width < n; width *= 2)
    {
        for (uint32 lo = 0; lo < n; lo += 2 * width)
        {
            uint32 mid = (lo + width < n) ? lo + width : n;
            uint32 hi = (lo + 2 * width < n) ? lo + 2 * width : n;
            uint32 i = lo, j = mid, k = lo;
            while (i < mid && j < hi)
            {
                if (glyphs[j].code < glyphs[i].code)
                    tmp[k++] = glyphs[j++];
                else
                    tmp[k++] = glyphs[i++];
            }
            while (i < mid)
                tmp[k++] = glyphs[i++];
            while (j < hi)
                tmp[k++] = glyphs[j++];
        }
        for (uint32 q = 0; q < n; q++)
            glyphs[q] = tmp[q];
    }
}

// Index of a name in a property name table, -1 if absent.
static int32 findName(const cArray<cString>& names, const cString& name)
{
    for (uint32 i = 0; i < names.getSize(); i++)
    {
        if (names[i] == name)
            return (int32)i;
    }
    return -1;
}

// Upper-case or lower-case ASCII letter test for the first character of a value.
static character firstLower(const cString& text)
{
    if (text.length() == 0)
        return XSTL_CHAR(' ');
    character ch = text[0];
    if (ch >= XSTL_CHAR('A') && ch <= XSTL_CHAR('Z'))
        ch = (character)(ch + (XSTL_CHAR('a') - XSTL_CHAR('A')));
    return ch;
}

static int32 nonNegative(int32 value)
{
    return (value < 0) ? 0 : value;
}

cBitmapFont::cBitmapFont() : m_bboxW(0), m_bboxH(0), m_bboxX(0), m_bboxY(0)
{
}

void cBitmapFont::clear()
{
    m_glyphs.changeSize(0);
    m_bits.changeSize(0);
    m_latin1.changeSize(0);
    m_intNames.changeSize(0);
    m_intValues.changeSize(0);
    m_strNames.changeSize(0);
    m_strValues.changeSize(0);
    m_name = cString("");
    m_bboxW = m_bboxH = m_bboxX = m_bboxY = 0;
}

void cBitmapFont::addGlyph(uint32 code, int32 advance, int32 width, int32 height,
                           int32 xoff, int32 yoff, const uint8* rows)
{
    if (width < 0 || height < 0)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    uint32 rowBytes = (uint32)((width + 7) / 8);
    uint32 size = rowBytes * (uint32)height;
    if (size != 0 && rows == NULL)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    cBitmapGlyph glyph;
    glyph.code = code;
    glyph.advance = advance;
    glyph.width = width;
    glyph.height = height;
    glyph.xoff = xoff;
    glyph.yoff = yoff;
    glyph.bitmapOffset = m_bits.getSize();
    if (size != 0)
        m_bits.insert(m_bits.getSize(), rows, size);
    m_glyphs.append(glyph);
}

void cBitmapFont::setIntProperty(const cString& name, int32 value)
{
    int32 index = findName(m_intNames, name);
    if (index >= 0)
    {
        m_intValues[(uint32)index] = value;
        return;
    }
    m_intNames.append(name);
    m_intValues.append(value);
}

void cBitmapFont::setStringProperty(const cString& name, const cString& value)
{
    int32 index = findName(m_strNames, name);
    if (index >= 0)
    {
        m_strValues[(uint32)index] = value;
        return;
    }
    m_strNames.append(name);
    m_strValues.append(value);
}

void cBitmapFont::setBoundingBox(int32 w, int32 h, int32 xoff, int32 yoff)
{
    m_bboxW = w;
    m_bboxH = h;
    m_bboxX = xoff;
    m_bboxY = yoff;
}

void cBitmapFont::finish()
{
    sortGlyphs(m_glyphs);

    // Keep the last glyph of every run of equal codes (the later addGlyph wins).
    cArray<cBitmapGlyph> unique;
    uint32 n = m_glyphs.getSize();
    for (uint32 i = 0; i < n; i++)
    {
        if (i + 1 < n && m_glyphs[i + 1].code == m_glyphs[i].code)
            continue;
        unique.append(m_glyphs[i]);
    }
    m_glyphs.swap(unique);

    m_latin1.changeSize(256, (int32)0);
    for (uint32 i = 0; i < m_glyphs.getSize(); i++)
    {
        uint32 code = m_glyphs[i].code;
        if (code < 256)
            m_latin1[code] = (int32)i + 1;
    }
}

// The properties that hold pixel values (AVERAGE_WIDTH is in tenths of a pixel).
static bool isPixelProperty(const cString& name)
{
    static const char* const kNames[] = { "FONT_ASCENT", "FONT_DESCENT", "PIXEL_SIZE",
        "UNDERLINE_POSITION", "UNDERLINE_THICKNESS", "X_HEIGHT", "AVERAGE_WIDTH" };
    for (uint32 i = 0; i < sizeof(kNames) / sizeof(kNames[0]); i++)
        if (name == cString(kNames[i]))
            return true;
    return false;
}

void cBitmapFont::setScaled(const cBitmapFont& source, int32 factor)
{
    clear();
    int32 k = (factor < 1) ? 1 : factor;
    setName(source.m_name);
    setBoundingBox(source.m_bboxW * k, source.m_bboxH * k, source.m_bboxX * k, source.m_bboxY * k);
    for (uint32 i = 0; i < source.m_intNames.getSize(); i++)
    {
        int32 value = source.m_intValues[i];
        if (isPixelProperty(source.m_intNames[i]))
            value *= k;
        setIntProperty(source.m_intNames[i], value);
    }
    for (uint32 i = 0; i < source.m_strNames.getSize(); i++)
        setStringProperty(source.m_strNames[i], source.m_strValues[i]);

    // Derived values, stored explicitly so the scaled strike does not fall back to unscaled fields.
    setIntProperty(XSTL_STRING("FONT_ASCENT"), source.getAscent() * k);
    setIntProperty(XSTL_STRING("FONT_DESCENT"), source.getDescent() * k);
    setIntProperty(XSTL_STRING("PIXEL_SIZE"), source.getPixelSize() * k);
    int32 em = source.getPixelSize();
    int32 thickness = 0;
    if (!source.getIntProperty(XSTL_STRING("UNDERLINE_THICKNESS"), thickness) || thickness < 1)
        thickness = (em / 12 > 1) ? em / 12 : 1;
    int32 position = 1;
    source.getIntProperty(XSTL_STRING("UNDERLINE_POSITION"), position);
    setIntProperty(XSTL_STRING("UNDERLINE_THICKNESS"), thickness * k);
    setIntProperty(XSTL_STRING("UNDERLINE_POSITION"), position * k);
    int32 averageWidth = 0;
    if (!source.getIntProperty(XSTL_STRING("AVERAGE_WIDTH"), averageWidth))
    {
        cString text;
        if (fontXlfdField(source.m_name, 12, text) && fontParseDecimal(text, averageWidth) && averageWidth > 0)
            setIntProperty(XSTL_STRING("AVERAGE_WIDTH"), averageWidth * k);
    }

    for (uint32 i = 0; i < source.m_glyphs.getSize(); i++)
    {
        const cBitmapGlyph& g = source.m_glyphs[i];
        int32 w = g.width * k;
        int32 h = g.height * k;
        uint32 rowBytes = (uint32)((w + 7) / 8);
        cArray<uint8> rows;
        if (w > 0 && h > 0)
        {
            rows.changeSize(rowBytes * (uint32)h, (uint8)0);
            const uint8* bits = source.getBits(g);
            for (int32 y = 0; y < g.height; y++)
                for (int32 x = 0; x < g.width; x++)
                {
                    if (((bits[y * g.rowBytes() + (x >> 3)] >> (7 - (x & 7))) & 1) == 0)
                        continue;
                    for (int32 dy = 0; dy < k; dy++)
                        for (int32 dx = 0; dx < k; dx++)
                        {
                            int32 px = x * k + dx;
                            rows[(uint32)(y * k + dy) * rowBytes + (uint32)(px >> 3)] |=
                                (uint8)(0x80 >> (px & 7));
                        }
                }
        }
        addGlyph(g.code, g.advance * k, w, h, g.xoff * k, g.yoff * k,
                 rows.getSize() ? rows.getBuffer() : NULL);
    }
    finish();
}

const cBitmapGlyph& cBitmapFont::getGlyphAt(uint32 index) const
{
    if (index >= m_glyphs.getSize())
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    return m_glyphs[index];
}

const cBitmapGlyph* cBitmapFont::findGlyph(uint32 code) const
{
    if (code < 256 && m_latin1.getSize() == 256)
    {
        int32 index = m_latin1[code];
        return (index == 0) ? NULL : &m_glyphs[(uint32)(index - 1)];
    }

    uint32 lo = 0;
    uint32 hi = m_glyphs.getSize();
    while (lo < hi)
    {
        uint32 mid = lo + (hi - lo) / 2;
        if (m_glyphs[mid].code == code)
            return &m_glyphs[mid];
        if (m_glyphs[mid].code < code)
            lo = mid + 1;
        else
            hi = mid;
    }
    return NULL;
}

const uint8* cBitmapFont::getBits(const cBitmapGlyph& glyph) const
{
    if (glyph.width == 0 || glyph.height == 0)
        return NULL;
    return m_bits.getBuffer() + glyph.bitmapOffset;
}

bool cBitmapFont::getIntProperty(const cString& name, int32& value) const
{
    int32 index = findName(m_intNames, name);
    if (index < 0)
        return false;
    value = m_intValues[(uint32)index];
    return true;
}

bool cBitmapFont::getStringProperty(const cString& name, cString& value) const
{
    int32 index = findName(m_strNames, name);
    if (index < 0)
        return false;
    value = m_strValues[(uint32)index];
    return true;
}

// A bounding box is present when any of its fields is set (PCF headers have none).
static bool hasBox(const cBitmapFont& font)
{
    return font.getBoundingWidth() != 0 || font.getBoundingHeight() != 0 ||
           font.getBoundingXOff() != 0 || font.getBoundingYOff() != 0;
}

int32 cBitmapFont::getAscent() const
{
    int32 value;
    if (getIntProperty(XSTL_STRING("FONT_ASCENT"), value))
        return nonNegative(value);
    if (hasBox(*this))
        return nonNegative(getBoundingYOff() + getBoundingHeight());
    int32 best = 0;
    for (uint32 i = 0; i < m_glyphs.getSize(); i++)
    {
        int32 top = m_glyphs[i].yoff + m_glyphs[i].height;
        if (top > best)
            best = top;
    }
    return best;
}

int32 cBitmapFont::getDescent() const
{
    int32 value;
    if (getIntProperty(XSTL_STRING("FONT_DESCENT"), value))
        return nonNegative(value);
    if (hasBox(*this))
        return nonNegative(-getBoundingYOff());
    int32 best = 0;
    for (uint32 i = 0; i < m_glyphs.getSize(); i++)
    {
        if (-m_glyphs[i].yoff > best)
            best = -m_glyphs[i].yoff;
    }
    return best;
}

int32 cBitmapFont::getPixelSize() const
{
    int32 value;
    if (getIntProperty(XSTL_STRING("PIXEL_SIZE"), value))
        return value;
    cString field;
    if (fontXlfdField(m_name, 7, field) && fontParseDecimal(field, value))
        return value;
    return getAscent() + getDescent();
}

int32 cBitmapFont::getWeight() const
{
    cString name;
    if (getStringProperty(XSTL_STRING("WEIGHT_NAME"), name))
        return fontWeightFromName(name);
    cString field;
    if (fontXlfdField(m_name, 3, field))
        return fontWeightFromName(field);
    return 400;
}

bool cBitmapFont::isItalic() const
{
    cString slant;
    if (getStringProperty(XSTL_STRING("SLANT"), slant))
    {
        character ch = firstLower(slant);
        return ch == XSTL_CHAR('i') || ch == XSTL_CHAR('o');
    }
    cString field;
    if (fontXlfdField(m_name, 4, field))
    {
        character ch = firstLower(field);
        return ch == XSTL_CHAR('i') || ch == XSTL_CHAR('o');
    }
    return false;
}

bool cBitmapFont::isFixedPitch() const
{
    cString spacing;
    if (getStringProperty(XSTL_STRING("SPACING"), spacing))
    {
        character ch = firstLower(spacing);
        return ch == XSTL_CHAR('m') || ch == XSTL_CHAR('c');
    }
    cString field;
    if (fontXlfdField(m_name, 11, field))
    {
        character ch = firstLower(field);
        return ch == XSTL_CHAR('m') || ch == XSTL_CHAR('c');
    }
    // No spacing information: fixed when every printable glyph has the same advance.
    bool found = false;
    int32 first = 0;
    for (uint32 i = 0; i < m_glyphs.getSize(); i++)
    {
        const cBitmapGlyph& glyph = m_glyphs[i];
        if (glyph.code < 33 || glyph.code > 126)
            continue;
        if (!found)
        {
            first = glyph.advance;
            found = true;
        }
        else if (glyph.advance != first)
        {
            return false;
        }
    }
    return true;
}

/////////////////////////////////////////////////////////////////////////////
// Helpers shared with the loaders and the catalog (fontInternal.h)

bool fontParseDecimal(const cString& text, int32& value)
{
    uint32 len = text.length();
    uint32 i = 0;
    bool negative = false;
    if (len > 0 && text[0] == XSTL_CHAR('-'))
    {
        negative = true;
        i = 1;
    }
    if (i >= len)
        return false;
    int64 result = 0;
    for (; i < len; i++)
    {
        character ch = text[i];
        if (ch < XSTL_CHAR('0') || ch > XSTL_CHAR('9'))
            return false;
        result = result * 10 + (ch - XSTL_CHAR('0'));
        if (result > 0x7FFFFFFF)
            return false;
    }
    value = (int32)(negative ? -result : result);
    return true;
}

bool fontXlfdField(const cString& xlfd, uint32 index, cString& field)
{
    uint32 len = xlfd.length();
    uint32 current = 0;
    cString text;
    for (uint32 i = 0; i <= len; i++)
    {
        if (i == len || xlfd[i] == XSTL_CHAR('-'))
        {
            if (current == index)
            {
                field = text;
                return true;
            }
            current++;
            text = cString("");
        }
        else
        {
            text += xlfd[i];
        }
    }
    return false;
}

int32 fontWeightFromName(const cString& name)
{
    cString word = name;
    word.makeLower();
    if (word == cString("medium") || word == cString("regular") ||
        word == cString("normal") || word == cString("book"))
        return 400;
    if (word == cString("bold"))
        return 700;
    if (word == cString("demibold") || word == cString("semibold") ||
        word == cString("demi bold"))
        return 600;
    if (word == cString("light"))
        return 300;
    if (word == cString("extralight") || word == cString("ultralight"))
        return 200;
    if (word == cString("thin"))
        return 100;
    if (word == cString("black") || word == cString("heavy") ||
        word == cString("extrabold"))
        return 900;
    return 400;
}
