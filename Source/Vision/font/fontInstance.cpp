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
 * fontInstance.cpp
 *
 * cRasterFont: a realized font on top of one strike. The TEXTMETRIC is
 * derived from the strike properties as described in the font
 * types, with the synthetic styles and the line geometry of underline
 * and strikeout. The class is immutable after create().
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontInstance.h"
#include "Vision/font/internal/fontInternal.h"

// Mean of n values, rounded to the nearest integer (halves up).
static int32 roundedMean(int64 sum, int32 n)
{
    return (int32)((sum * 2 + n) / (2 * (int64)n));
}

// A tenths-of-a-pixel value rounded to pixels.
static int32 roundTenths(int32 value)
{
    return (value + 5) / 10;
}

// An integer property or an XLFD field, whichever is present and positive; 0 if neither.
static int32 propertyOrField(const cBitmapFont& strike, const char* name, uint32 field)
{
    int32 value = 0;
    if (strike.getIntProperty(cString(name), value) && value > 0)
        return value;
    cString text;
    if (fontXlfdField(strike.getName(), field, text) && fontParseDecimal(text, value) && value > 0)
        return value;
    return 0;
}

cRasterFont::cRasterFont() : m_synth(0), m_underlineTop(0), m_strikeTop(0), m_lineThickness(1)
{
}

cSmartPtr<cRasterFont> cRasterFont::create(const cSmartPtr<cBitmapFont>& strike, uint32 synth,
                                           const cString& faceName, uint32 family, uint8 charSet)
{
    if (strike.isEmpty() || strike->getGlyphCount() == 0)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    cSmartPtr<cRasterFont> font(new cRasterFont());
    font->m_strike = strike;
    font->m_faceName = faceName;

    // Bold is never smeared on a bold strike, italic never sheared on an italic one.
    uint32 applied = synth & (RASTER_SYNTH_UNDERLINE | RASTER_SYNTH_STRIKEOUT);
    if ((synth & RASTER_SYNTH_BOLD) && strike->getWeight() < 600)
        applied |= RASTER_SYNTH_BOLD;
    if ((synth & RASTER_SYNTH_ITALIC) && !strike->isItalic())
        applied |= RASTER_SYNTH_ITALIC;
    font->m_synth = applied;
    bool bold = (applied & RASTER_SYNTH_BOLD) != 0;
    bool italic = (applied & RASTER_SYNTH_ITALIC) != 0;
    int32 boldPixel = bold ? 1 : 0;

    cFontMetrics& m = font->m_metrics;
    m.tmAscent = strike->getAscent();
    m.tmDescent = strike->getDescent();
    m.tmHeight = m.tmAscent + m.tmDescent;
    int32 em = strike->getPixelSize();
    m.tmInternalLeading = (m.tmHeight > em) ? m.tmHeight - em : 0;
    m.tmExternalLeading = 0;
    m.tmWeight = bold ? RASTER_FW_BOLD : strike->getWeight();
    m.tmOverhang = bold ? 1 : 0;
    m.tmItalic = italic || strike->isItalic();
    m.tmUnderlined = (applied & RASTER_SYNTH_UNDERLINE) != 0;
    m.tmStruckOut = (applied & RASTER_SYNTH_STRIKEOUT) != 0;
    m.tmPitchAndFamily = (uint8)((family & RASTER_FF_MASK) | (strike->isFixedPitch() ? 0 : RASTER_TMPF_FIXED_PITCH));
    m.tmCharSet = charSet;
    m.tmBreakChar = 32;
    m.tmDigitizedAspectX = propertyOrField(*strike, "RESOLUTION_X", 9);
    m.tmDigitizedAspectY = propertyOrField(*strike, "RESOLUTION_Y", 10);
    if (m.tmDigitizedAspectX == 0)
        m.tmDigitizedAspectX = 96;
    if (m.tmDigitizedAspectY == 0)
        m.tmDigitizedAspectY = 96;

    // Glyph statistics: lowercase average, widest character, code range.
    int64 sumLower = 0, sumAll = 0;
    int32 countLower = 0, countAll = 0;
    int32 maxAdvance = 0;
    bool haveRange = false;
    for (uint32 i = 0; i < strike->getGlyphCount(); i++)
    {
        const cBitmapGlyph& g = strike->getGlyphAt(i);
        int32 advance = g.advance + boldPixel;
        sumAll += advance;
        countAll++;
        if (g.code >= 'a' && g.code <= 'z')
        {
            sumLower += advance;
            countLower++;
        }
        if (g.code <= 255)
        {
            if (advance > maxAdvance)
                maxAdvance = advance;
            if (!haveRange)
            {
                m.tmFirstChar = (uint16)g.code;
                haveRange = true;
            }
            m.tmLastChar = (uint16)g.code;
        }
    }
    m.tmMaxCharWidth = maxAdvance;

    if (countLower > 0)
    {
        m.tmAveCharWidth = roundedMean(sumLower, countLower);
    }
    else if (propertyOrField(*strike, "AVERAGE_WIDTH", 12) > 0)
    {
        m.tmAveCharWidth = roundTenths(propertyOrField(*strike, "AVERAGE_WIDTH", 12));
    }
    else if (countAll > 0)
    {
        m.tmAveCharWidth = roundedMean(sumAll, countAll);
    }
    else
    {
        m.tmAveCharWidth = 0;
    }

    // Default character: DEFAULT_CHAR if the font has it, else '?', else the first glyph.
    int32 defaultChar = 0;
    if (strike->getIntProperty(XSTL_STRING("DEFAULT_CHAR"), defaultChar) && defaultChar >= 0 &&
        defaultChar <= 255 && strike->findGlyph((uint32)defaultChar) != NULL)
        m.tmDefaultChar = (uint16)defaultChar;
    else if (strike->findGlyph('?') != NULL)
        m.tmDefaultChar = '?';
    else
        m.tmDefaultChar = (uint16)strike->getGlyphAt(0).code;

    // Line geometry: thickness, underline top, strikeout top.
    int32 thickness = 0;
    if (!strike->getIntProperty(XSTL_STRING("UNDERLINE_THICKNESS"), thickness) || thickness < 1)
        thickness = (em / 12 > 1) ? em / 12 : 1;
    int32 position = 1;
    strike->getIntProperty(XSTL_STRING("UNDERLINE_POSITION"), position);
    int32 underlineTop = m.tmAscent + position;
    if (underlineTop > m.tmHeight - thickness)
        underlineTop = m.tmHeight - thickness;
    int32 xHeight = 0;
    if (!strike->getIntProperty(XSTL_STRING("X_HEIGHT"), xHeight))
    {
        const cBitmapGlyph* x = strike->findGlyph('x');
        xHeight = x ? (x->yoff + x->height) : m.tmAscent / 2;
    }
    int32 strikeTop = m.tmAscent - (xHeight + thickness + 1) / 2;
    font->m_lineThickness = thickness;
    font->m_underlineTop = underlineTop;
    font->m_strikeTop = (strikeTop < 0) ? 0 : strikeTop;
    return font;
}

const cBitmapGlyph* cRasterFont::mapChar(uint32 unicode) const
{
    const cBitmapGlyph* glyph = m_strike->findGlyph(unicode);
    if (glyph == NULL)
        glyph = m_strike->findGlyph(m_metrics.tmDefaultChar);
    return glyph;
}

int32 cRasterFont::getAdvance(uint32 unicode) const
{
    const cBitmapGlyph* glyph = mapChar(unicode);
    if (glyph == NULL)
        return 0;
    return glyph->advance + ((m_synth & RASTER_SYNTH_BOLD) ? 1 : 0);
}

void cRasterFont::getABC(uint32 unicode, cFontABC& abc) const
{
    abc.abcA = 0;
    abc.abcB = (uint32)getAdvance(unicode);
    abc.abcC = 0;
}
