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
 * fontText.cpp
 *
 * Text measuring: GetTextExtentPoint32,
 * GetTextExtentExPoint, GetCharWidth and GetCharABCWidths of the bitmap fonts.
 * A character is a UTF-16 unit, or a surrogate pair (one character that draws
 * the default glyph). The justification (SetTextJustification) spreads
 * breakExtra over the first breakCount spaces, the first ones taking one pixel
 * more when the division has a rest.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontText.h"
#include "Vision/font/internal/fontInternal.h"

// The justification added to the 'index'-th space of a line.
static int32 breakShare(const cRasterTextState& state, uint32 index)
{
    if (state.breakCount <= 0)
        return 0;
    int32 base = state.breakExtra / state.breakCount;
    int32 rest = state.breakExtra % state.breakCount;
    return base + (((int32)index < rest) ? 1 : 0);
}

// The width of the whole string, and (when 'partial' is not NULL) the running width after
// every character. 'chars' receives the number of characters.
static int32 measure(const cRasterTextState& state, const char16* text, uint32 count,
                     int32* partial, uint32& chars)
{
    int32 total = 0;
    uint32 spaces = 0;
    chars = 0;
    uint32 pos = 0;
    while (pos < count)
    {
        uint32 units = 0;
        uint32 code = fontCharacterAt(text, count, pos, units);
        total += state.font->getAdvance(code) + state.charExtra;
        if (code == 32)
            total += breakShare(state, spaces++);
        if (partial != NULL)
            partial[chars] = total;
        chars++;
        pos += units;
    }
    return total;
}

bool rasterGetTextExtent(const cRasterTextState& state, const char16* text, uint32 count,
                         int32& width, int32& height)
{
    width = 0;
    height = 0;
    if (state.font.isEmpty())
        return false;
    uint32 chars = 0;
    width = measure(state, text, count, NULL, chars);
    height = state.font->getMetrics().tmHeight;
    return true;
}

bool rasterGetTextExtentA(const cRasterTextState& state, const uint8* text, uint32 count,
                          cCodePage::Id codePage, int32& width, int32& height)
{
    cArray<char16> wide;
    wide.changeSize(count, (char16)0);
    uint32 units = (count != 0) ? cCodePage::toUtf16(codePage, text, count, wide.getBuffer(), count) : 0;
    return rasterGetTextExtent(state, (count != 0) ? wide.getBuffer() : NULL, units, width, height);
}

bool rasterGetTextExtentEx(const cRasterTextState& state, const char16* text, uint32 count,
                           int32 maxWidth, uint32& fit, int32* partial,
                           int32& width, int32& height)
{
    fit = 0;
    width = 0;
    height = 0;
    if (state.font.isEmpty())
        return false;
    cArray<int32> running;
    running.changeSize(count + 1, (int32)0);
    uint32 chars = 0;
    width = measure(state, text, count, running.getBuffer(), chars);
    height = state.font->getMetrics().tmHeight;
    if (maxWidth < 0)
        fit = chars;
    else
    {
        // The largest n with partial[n - 1] <= maxWidth (the running widths grow).
        fit = 0;
        while (fit < chars && running[fit] <= maxWidth)
            fit++;
    }
    if (partial != NULL)
    {
        for (uint32 i = 0; i < chars; i++)
            partial[i] = running[i];
    }
    return true;
}

bool rasterGetCharWidths(const cRasterFont& font, uint32 first, uint32 last, int32* widths)
{
    if (last < first || last - first >= 65536 || widths == NULL)
        return false;
    for (uint32 code = first; code <= last; code++)
        widths[code - first] = font.getAdvance(code);
    return true;
}

bool rasterGetCharABC(const cRasterFont& font, uint32 first, uint32 last, cFontABC* abc)
{
    if (last < first || last - first >= 65536 || abc == NULL)
        return false;
    for (uint32 code = first; code <= last; code++)
        font.getABC(code, abc[code - first]);
    return true;
}

/////////////////////////////////////////////////////////////////////////////
// Drawing

// One character of a laid out string: its code, its units and its pen offset.
struct textCharacter
{
    uint32 code;
    uint32 units;
    int32 pen;      // pen position relative to the reference, before the glyph's xoff
    int32 step;     // the advance of the character (dx, or advance + charExtra) + justification
};

// Lay out the characters: pen offsets and the total width W.
static int32 layout(const cRasterTextState& state, const char16* text, uint32 count,
                    const int32* dx, cArray<textCharacter>& chars)
{
    int32 total = 0;
    uint32 spaces = 0;
    uint32 pos = 0;
    uint32 index = 0;
    while (pos < count)
    {
        textCharacter c;
        c.code = fontCharacterAt(text, count, pos, c.units);
        c.pen = total;
        int32 advance = (dx != NULL) ? dx[index] : state.font->getAdvance(c.code) + state.charExtra;
        if (c.code == 32)
            advance += breakShare(state, spaces++);
        c.step = advance;
        total += advance;
        chars.append(c);
        pos += c.units;
        index++;
    }
    return total;
}

// The rectangle common to two rectangles (empty if they do not overlap).
static cRasterRect intersectRects(const cRasterRect& a, const cRasterRect& b)
{
    cRasterRect r((a.left > b.left) ? a.left : b.left, (a.top > b.top) ? a.top : b.top,
                  (a.right < b.right) ? a.right : b.right, (a.bottom < b.bottom) ? a.bottom : b.bottom);
    return r;
}

// ETO_CLIPPED: the clip list is the intersection of the surface clip (or bounds) with the
// rectangle, for the lifetime of the guard; the surface clip is restored afterwards.
class textClipGuard
{
public:
    textClipGuard(cRasterSurface& dst, const cRasterRect& rect) : m_dst(dst), m_hadClip(dst.hasClip())
    {
        cArray<cRasterRect> clip;
        if (m_hadClip)
        {
            for (uint32 i = 0; i < dst.getClipCount(); i++)
            {
                m_saved.append(dst.getClipRect(i));
                cRasterRect part = intersectRects(dst.getClipRect(i), rect);
                if (!part.isEmpty())
                    clip.append(part);
            }
        }
        else
        {
            cRasterRect part = intersectRects(dst.getBounds(), rect);
            if (!part.isEmpty())
                clip.append(part);
        }
        dst.setClipRects(clip.getBuffer(), clip.getSize());
    }

    ~textClipGuard()
    {
        if (m_hadClip)
            m_dst.setClipRects(m_saved.getBuffer(), m_saved.getSize());
        else
            m_dst.clearClip();
    }

private:
    cRasterSurface& m_dst;
    bool m_hadClip;
    cArray<cRasterRect> m_saved;
};

// The glyph rows: runs of set bits become hline() calls in the text pixel. Synthetic
// italic shears a row by italicShift() of its height above the baseline, then bold draws
// one more pixel to the right of every run.
static void drawGlyph(cRasterSurface& dst, const cBitmapGlyph& glyph, const uint8* bits,
                      int32 penX, int32 baseline, pixelFormat pixel, uint32 synth)
{
    if (bits == NULL)
        return;
    bool bold = (synth & RASTER_SYNTH_BOLD) != 0;
    bool italic = (synth & RASTER_SYNTH_ITALIC) != 0;
    uint32 rowBytes = glyph.rowBytes();
    for (int32 r = 0; r < glyph.height; r++)
    {
        int32 y = baseline - glyph.yoff - glyph.height + r;
        int32 shift = italic ? cRasterFont::italicShift(glyph.yoff + glyph.height - 1 - r) : 0;
        const uint8* row = bits + (uint32)r * rowBytes;
        int32 runStart = -1;
        for (int32 c = 0; c <= glyph.width; c++)
        {
            bool set = (c < glyph.width) && ((row[c / 8] >> (7 - (c % 8))) & 1);
            if (set && runStart < 0)
                runStart = c;
            else if (!set && runStart >= 0)
            {
                int32 end = c + (bold ? 1 : 0);
                dst.hline(penX + glyph.xoff + runStart + shift, penX + glyph.xoff + end + shift, y, pixel);
                runStart = -1;
            }
        }
    }
}

// The drawing of one call, inside the clip of ETO_CLIPPED when there is one.
static void drawLine(cRasterSurface& dst, const cRasterTextState& state, const cArray<textCharacter>& chars,
                     int32 left, int32 top, int32 baseline, const cRasterRect& box,
                     const cRasterRect* rect, uint32 options)
{
    // ETO_OPAQUE with a rectangle, then the text box of an OPAQUE background.
    if (rect != NULL && (options & RASTER_ETO_OPAQUE) && !rect->isEmpty())
        dst.fillRect(*rect, state.bkPixel);
    if (state.bkMode == RASTER_TEXT_OPAQUE && !box.isEmpty())
        dst.fillRect(box, state.bkPixel);

    // The glyphs.
    const cRasterFont& font = *state.font;
    for (uint32 i = 0; i < chars.getSize(); i++)
    {
        const textCharacter& c = chars[i];
        const cBitmapGlyph* glyph = font.mapChar(c.code);
        if (glyph != NULL)
            drawGlyph(dst, *glyph, font.getStrike()->getBits(*glyph), left + c.pen, baseline, state.textPixel,
                      font.getSynth());
    }

    // Underline and strikeout: whole rows of the text box, after the glyphs.
    uint32 synth = font.getSynth();
    for (int32 t = 0; t < font.getLineThickness(); t++)
    {
        if ((synth & RASTER_SYNTH_UNDERLINE) && !box.isEmpty())
            dst.hline(box.left, box.right, top + font.getUnderlineTop() + t, state.textPixel);
        if ((synth & RASTER_SYNTH_STRIKEOUT) && !box.isEmpty())
            dst.hline(box.left, box.right, top + font.getStrikeTop() + t, state.textPixel);
    }
}

bool rasterExtTextOut(cRasterSurface& dst, cRasterTextState& state, int32 x, int32 y,
                      uint32 options, const cRasterRect* rect,
                      const char16* text, uint32 count, const int32* dx)
{
    if (state.font.isEmpty())
        return false;
    if (options & (RASTER_ETO_GLYPH_INDEX | RASTER_ETO_PDY))
        return false;
    if (count == 0)
    {
        // The common idiom ExtTextOut(ETO_OPAQUE, rect, NULL, 0): only the rectangle is filled.
        if (rect != NULL && (options & RASTER_ETO_OPAQUE) && !rect->isEmpty())
            dst.fillRect(*rect, state.bkPixel);
        return true;
    }

    const cFontMetrics& m = state.font->getMetrics();
    cArray<textCharacter> chars;
    int32 width = layout(state, text, count, dx, chars);

    // The reference point and the box.
    bool updateCP = (state.align & RASTER_TA_UPDATECP) != 0;
    if (updateCP)
    {
        x = state.curX;
        y = state.curY;
    }
    int32 left = x;
    uint32 horizontal = state.align & RASTER_TA_HORZ_MASK;
    if (horizontal == RASTER_TA_CENTER)
        left = x - width / 2;
    else if (horizontal == RASTER_TA_RIGHT)
        left = x - width;
    int32 top = y;
    uint32 vertical = state.align & RASTER_TA_VERT_MASK;
    if (vertical == RASTER_TA_BASELINE)
        top = y - m.tmAscent;
    else if (vertical == RASTER_TA_BOTTOM)
        top = y - m.tmHeight;
    int32 baseline = top + m.tmAscent;
    cRasterRect box(left, top, left + width, top + m.tmHeight);

    if (rect != NULL && (options & RASTER_ETO_CLIPPED))
    {
        textClipGuard guard(dst, *rect);
        drawLine(dst, state, chars, left, top, baseline, box, rect, options);
    }
    else
    {
        drawLine(dst, state, chars, left, top, baseline, box, rect, options);
    }

    // The current position moves with TA_UPDATECP.
    if (updateCP)
    {
        if (horizontal == RASTER_TA_RIGHT)
            state.curX = x - width;
        else if (horizontal == RASTER_TA_CENTER)
            state.curX = x + width / 2;
        else
            state.curX = x + width;
        state.curY = y;
    }
    return true;
}

bool rasterExtTextOutA(cRasterSurface& dst, cRasterTextState& state, int32 x, int32 y,
                       uint32 options, const cRasterRect* rect,
                       const uint8* text, uint32 count, cCodePage::Id codePage,
                       const int32* dx)
{
    cArray<char16> wide;
    wide.changeSize(count, (char16)0);
    uint32 units = (count != 0) ? cCodePage::toUtf16(codePage, text, count, wide.getBuffer(), count) : 0;
    return rasterExtTextOut(dst, state, x, y, options, rect,
                            (units != 0) ? wide.getBuffer() : NULL, units, dx);
}

bool rasterTextOut(cRasterSurface& dst, cRasterTextState& state, int32 x, int32 y,
                   const char16* text, uint32 count)
{
    return rasterExtTextOut(dst, state, x, y, 0, NULL, text, count, NULL);
}

bool rasterTextOutA(cRasterSurface& dst, cRasterTextState& state, int32 x, int32 y,
                    const uint8* text, uint32 count, cCodePage::Id codePage)
{
    return rasterExtTextOutA(dst, state, x, y, 0, NULL, text, count, codePage, NULL);
}
