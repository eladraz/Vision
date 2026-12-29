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
 * fontDrawText.cpp
 *
 * DrawText on a raster surface (without the
 * ellipsis of fontDrawText's second part): line breaks, the '&' prefix with the
 * underline of the next character, tabs, word wrap, horizontal and vertical
 * placement, clipping, the OPAQUE background of each line, and DT_CALCRECT.
 * A line is drawn as runs of text between the tabs, each run through
 * rasterExtTextOut() with a copy of the state that has top left alignment.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontText.h"
#include "Vision/font/internal/fontInternal.h"

// One line of the processed text: [start, end) in units.
struct drawLineRange
{
    uint32 start;
    uint32 end;
};

// DT_CALCRECT with DT_WORDBREAK keeps the width of the rectangle (not verified against Windows). The
// alternative, a shrink to the widest line, is one change in this function.
static bool calcRectKeepsWidth()
{
    return true;
}

// The '&' prefix, the line breaks and the characters of the text: 'units' and 'marks'
// (1 for the character drawn underlined) and 'breaks' (the end of every line).
static void preprocess(const char16* text, uint32 count, uint32 format,
                       cArray<char16>& units, cArray<uint8>& marks, cArray<uint32>& breaks)
{
    bool prefix = (format & RASTER_DT_NOPREFIX) == 0;
    bool singleLine = (format & RASTER_DT_SINGLELINE) != 0;
    bool endsWithBreak = false;
    uint32 i = 0;
    while (i < count)
    {
        char16 c = text[i];
        endsWithBreak = false;
        if (c == '\r' || c == '\n')
        {
            if (c == '\r' && i + 1 < count && text[i + 1] == '\n')
                i++;
            if (!singleLine)
                breaks.append(units.getSize());
            endsWithBreak = true;
            i++;
            continue;
        }
        if (prefix && c == '&')
        {
            if (i + 1 < count && text[i + 1] != '\r' && text[i + 1] != '\n')
            {
                if (text[i + 1] == '&')
                {
                    units.append((char16)'&');
                    marks.append(0);
                }
                else
                {
                    units.append(text[i + 1]);
                    marks.append(1);
                }
                i += 2;
            }
            else
            {
                i++;        // a lone '&' at the end is dropped
            }
            continue;
        }
        units.append(c);
        marks.append(0);
        i++;
    }
    if (!endsWithBreak)
        breaks.append(units.getSize());
}

// The width of [start, end) (relative to start). Tabs advance to the next stop when 'expand'.
static int32 rangeWidth(const cRasterTextState& state, const cArray<char16>& units,
                        uint32 start, uint32 end, bool expand, int32 tabWidth)
{
    const cRasterFont& font = *state.font;
    int32 pen = 0;
    uint32 pos = start;
    while (pos < end)
    {
        uint32 n = 0;
        uint32 code = fontCharacterAt(units.getBuffer(), end, pos, n);
        if (expand && code == '\t')
            pen = (pen / tabWidth + 1) * tabWidth;
        else
            pen += font.getAdvance(code) + state.charExtra;
        pos += n;
    }
    return pen;
}

// The largest prefix of [start, end) that fits in maxWidth; at least one character.
static uint32 fitting(const cRasterTextState& state, const cArray<char16>& units,
                      uint32 start, uint32 end, int32 maxWidth)
{
    uint32 pos = start;
    uint32 cut = start;
    while (pos < end)
    {
        uint32 n = 0;
        fontCharacterAt(units.getBuffer(), end, pos, n);
        pos += n;
        if (cut != start && rangeWidth(state, units, start, pos, false, 1) > maxWidth)
            break;
        cut = pos;
    }
    return (cut == start) ? start + 1 : cut;
}

// Word wrap of [start, end): whole words on each line, the space that would overflow is
// dropped at the break; a word wider than the line is split between characters.
static void wrapRange(const cRasterTextState& state, const cArray<char16>& units,
                      uint32 start, uint32 end, int32 maxWidth, cArray<drawLineRange>& out)
{
    uint32 lineStart = start;
    while (lineStart < end)
    {
        uint32 ws = lineStart;
        while (ws < end && units[ws] == ' ')
            ws++;
        if (ws >= end)
        {
            drawLineRange rest;
            rest.start = lineStart;
            rest.end = end;
            out.append(rest);
            return;
        }
        uint32 we = ws;
        while (we < end && units[we] != ' ')
            we++;
        if (rangeWidth(state, units, ws, we, false, 1) > maxWidth)
        {
            // A word wider than the line: split it between characters.
            uint32 cut = fitting(state, units, ws, we, maxWidth);
            drawLineRange line;
            line.start = lineStart;
            line.end = cut;
            out.append(line);
            lineStart = cut;
            continue;
        }
        uint32 lineEnd = we;
        uint32 scan = we;
        while (true)
        {
            uint32 nextWs = scan;
            while (nextWs < end && units[nextWs] == ' ')
                nextWs++;
            if (nextWs >= end)
                break;
            uint32 nextWe = nextWs;
            while (nextWe < end && units[nextWe] != ' ')
                nextWe++;
            if (rangeWidth(state, units, lineStart, nextWe, false, 1) > maxWidth)
                break;
            lineEnd = nextWe;
            scan = nextWe;
        }
        drawLineRange line;
        line.start = lineStart;
        line.end = lineEnd;
        out.append(line);
        lineStart = lineEnd;
        while (lineStart < end && units[lineStart] == ' ')
            lineStart++;
    }
}

// A horizontal run of a line, clipped to the rectangle when 'clip'.
static void hlineIn(cRasterSurface& dst, int32 x0, int32 x1, int32 y, pixelFormat pixel,
                    const cRasterRect& rect, bool clip)
{
    if (clip)
    {
        if (y < rect.top || y >= rect.bottom)
            return;
        if (x0 < rect.left)
            x0 = rect.left;
        if (x1 > rect.right)
            x1 = rect.right;
    }
    if (x0 < x1)
        dst.hline(x0, x1, y, pixel);
}

// Draw [start, end) of the processed text at (x, y): runs between the tabs, and the
// underline rows of the '&' characters. 'draw' has top left alignment.
static void drawLineText(cRasterSurface& dst, cRasterTextState& draw, const cArray<char16>& units,
                         const cArray<uint8>& marks, uint32 start, uint32 end, int32 x, int32 y,
                         bool expand, int32 tabWidth, const cRasterRect& rect, bool clip)
{
    const cRasterFont& font = *draw.font;
    const cRasterRect* clipRect = clip ? &rect : NULL;
    int32 pen = 0;
    int32 runX = 0;
    uint32 runStart = start;
    uint32 pos = start;
    while (pos < end)
    {
        uint32 n = 0;
        uint32 code = fontCharacterAt(units.getBuffer(), end, pos, n);
        if (expand && code == '\t')
        {
            if (runStart < pos)
                rasterExtTextOut(dst, draw, x + runX, y, clip ? RASTER_ETO_CLIPPED : 0, clipRect,
                                 units.getBuffer() + runStart, pos - runStart, NULL);
            pen = (pen / tabWidth + 1) * tabWidth;
            runX = pen;
            runStart = pos + n;
        }
        else
        {
            int32 advance = font.getAdvance(code);
            if (marks[pos])
            {
                for (int32 t = 0; t < font.getLineThickness(); t++)
                    hlineIn(dst, x + pen, x + pen + advance, y + font.getUnderlineTop() + t,
                            draw.textPixel, rect, clip);
            }
            pen += advance + draw.charExtra;
        }
        pos += n;
    }
    if (runStart < end)
        rasterExtTextOut(dst, draw, x + runX, y, clip ? RASTER_ETO_CLIPPED : 0, clipRect,
                         units.getBuffer() + runStart, end - runStart, NULL);
}

// The ellipsis: 'outU' and 'outM' receive the shortened line. The text is
// cut from the end (END), at a word start (WORD), or before the last path element (PATH).
// The dots are drawn as many as fit when even "..." does not fit.
static void appendDots(cArray<char16>& units, cArray<uint8>& marks, uint32 dots)
{
    for (uint32 i = 0; i < dots; i++)
    {
        units.append((char16)'.');
        marks.append(0);
    }
}

static void shortenLine(const cRasterTextState& state, const cArray<char16>& units, const cArray<uint8>& marks,
                        uint32 start, uint32 end, int32 maxWidth, uint32 format,
                        cArray<char16>& outUnits, cArray<uint8>& outMarks)
{
    const cRasterFont& font = *state.font;
    int32 dotWidth = font.getAdvance('.') + state.charExtra;
    int32 dotsWidth = 3 * dotWidth;
    bool path = (format & RASTER_DT_PATH_ELLIPSIS) != 0;
    bool word = !path && (format & RASTER_DT_WORD_ELLIPSIS) != 0;

    // The part kept at the end (PATH) and the part that may be cut.
    uint32 tail = end;
    if (path)
    {
        for (uint32 i = start; i < end; i++)
            if (units[i] == '\\' || units[i] == '/')
                tail = i;
        if (tail == end)
            path = false;
    }
    int32 tailWidth = (tail < end) ? rangeWidth(state, units, tail, end, false, 1) : 0;
    if (path && tailWidth + dotsWidth > maxWidth)
        path = false;               // not enough room for the tail: END on the whole line
    uint32 headEnd = path ? tail : end;

    // The longest head that fits with the dots (and the tail) is kept.
    bool found = false;
    uint32 keep = start;
    for (uint32 k = headEnd; !found; k--)
    {
        bool wordStart = (k == start) || (k > start && units[k - 1] == ' ');
        if (!word || wordStart)     // WORD: cut at a word start only
        {
            uint32 kept = k;
            if (word)
                while (kept > start && units[kept - 1] == ' ')
                    kept--;
            int32 w = rangeWidth(state, units, start, kept, false, 1) + dotsWidth + tailWidth;
            if (w <= maxWidth)
            {
                keep = kept;
                found = true;
            }
        }
        if (k == start)
            break;
    }
    if (!found)
    {
        // Nothing fits: as many dots as fit, nothing else.
        uint32 dots = 0;
        while (dots < 3 && dotWidth * (int32)(dots + 1) <= maxWidth)
            dots++;
        appendDots(outUnits, outMarks, dots);
        return;
    }
    for (uint32 i = start; i < keep; i++)
    {
        outUnits.append(units[i]);
        outMarks.append(marks[i]);
    }
    appendDots(outUnits, outMarks, 3);
    for (uint32 i = tail; path && i < end; i++)
    {
        outUnits.append(units[i]);
        outMarks.append(marks[i]);
    }
}

int32 rasterDrawText(cRasterSurface& dst, cRasterTextState& state,
                     const char16* text, uint32 count, cRasterRect& rect,
                     uint32 format, cString16* modified)
{
    bool ellipsisFlags = (format & (RASTER_DT_END_ELLIPSIS | RASTER_DT_PATH_ELLIPSIS | RASTER_DT_WORD_ELLIPSIS)) != 0;
    if (state.font.isEmpty() || count == 0)
    {
        if (format & RASTER_DT_CALCRECT)
            rect = cRasterRect(rect.left, rect.top, rect.left, rect.top);
        return 0;
    }

    const cFontMetrics& m = state.font->getMetrics();
    int32 lineHeight = m.tmHeight + ((format & RASTER_DT_EXTERNALLEADING) ? m.tmExternalLeading : 0);
    bool singleLine = (format & RASTER_DT_SINGLELINE) != 0;
    bool wordBreak = (format & RASTER_DT_WORDBREAK) != 0 && !singleLine;
    bool expand = (format & RASTER_DT_EXPANDTABS) != 0;
    int32 tabChars = ((format & RASTER_DT_TABSTOP) && ((format >> 8) & 0xFF) != 0) ? (int32)((format >> 8) & 0xFF) : 8;
    int32 tabWidth = tabChars * m.tmAveCharWidth;
    if (tabWidth <= 0)
        tabWidth = 1;
    bool clip = (format & RASTER_DT_NOCLIP) == 0;

    // The lines: breaks, then word wrap.
    cArray<char16> units;
    cArray<uint8> marks;
    cArray<uint32> breaks;
    preprocess(text, count, format, units, marks, breaks);
    cArray<drawLineRange> lines;
    uint32 first = 0;
    for (uint32 k = 0; k < breaks.getSize(); k++)
    {
        if (wordBreak)
            wrapRange(state, units, first, breaks[k], rect.width(), lines);
        else
        {
            drawLineRange line;
            line.start = first;
            line.end = breaks[k];
            lines.append(line);
        }
        first = breaks[k];
    }
    uint32 lineCount = lines.getSize();
    if (lineCount == 0)
        return 0;

    int32 textHeight = (int32)lineCount * lineHeight;
    int32 widest = 0;
    cArray<int32> widths;
    for (uint32 k = 0; k < lineCount; k++)
    {
        int32 w = rangeWidth(state, units, lines[k].start, lines[k].end, expand, tabWidth);
        widths.append(w);
        if (w > widest)
            widest = w;
    }

    if (format & RASTER_DT_CALCRECT)
    {
        rect.bottom = rect.top + textHeight;
        if (wordBreak && calcRectKeepsWidth())
        {
            int32 keep = rect.width();
            rect.right = rect.left + ((widest > keep) ? widest : keep);
        }
        else
        {
            rect.right = rect.left + widest;
        }
        return textHeight;
    }

    // The block: vertical placement only for single lines.
    int32 top = rect.top;
    if (singleLine && (format & RASTER_DT_VCENTER))
        top = rect.top + (rect.height() - textHeight) / 2;
    else if (singleLine && (format & RASTER_DT_BOTTOM))
        top = rect.bottom - textHeight;

    // The drawing state: top left aligned, transparent runs; the background is drawn per line.
    cRasterTextState draw = state;
    draw.align = RASTER_TA_LEFT | RASTER_TA_TOP;
    draw.bkMode = RASTER_TEXT_TRANSPARENT;
    draw.breakCount = 0;
    draw.breakExtra = 0;
    bool opaque = (state.bkMode == RASTER_TEXT_OPAQUE);

    cArray<char16> shortUnits;
    cArray<uint8> shortMarks;
    bool modifiedSet = false;
    for (uint32 k = 0; k < lineCount; k++)
    {
        int32 y = top + (int32)k * lineHeight;
        if (clip && y >= rect.bottom)
            break;
        int32 w = widths[k];
        const cArray<char16>* lineUnits = &units;
        const cArray<uint8>* lineMarks = &marks;
        uint32 lineStart = lines[k].start;
        uint32 lineEnd = lines[k].end;
        if (ellipsisFlags && !wordBreak && w > rect.width())
        {
            // The line is shortened: draw the shortened copy (its own units and marks).
            shortUnits.changeSize(0);
            shortMarks.changeSize(0);
            shortenLine(state, units, marks, lineStart, lineEnd, rect.width(), format, shortUnits, shortMarks);
            lineUnits = &shortUnits;
            lineMarks = &shortMarks;
            lineStart = 0;
            lineEnd = shortUnits.getSize();
            w = rangeWidth(state, shortUnits, 0, shortUnits.getSize(), expand, tabWidth);
            if (modified != NULL && (format & RASTER_DT_MODIFYSTRING))
            {
                *modified = cString16(shortUnits.getBuffer(), shortUnits.getSize());
                modifiedSet = true;
            }
        }
        int32 x = rect.left;
        uint32 horizontal = format & (RASTER_DT_CENTER | RASTER_DT_RIGHT);
        if (horizontal == RASTER_DT_CENTER)
            x = rect.left + (rect.width() - w) / 2;
        else if (horizontal == RASTER_DT_RIGHT)
            x = rect.right - w;
        if (opaque && w > 0)
        {
            cRasterRect box(x, y, x + w, y + lineHeight);
            if (clip)
                box = cRasterRect((box.left > rect.left) ? box.left : rect.left,
                                  (box.top > rect.top) ? box.top : rect.top,
                                  (box.right < rect.right) ? box.right : rect.right,
                                  (box.bottom < rect.bottom) ? box.bottom : rect.bottom);
            if (!box.isEmpty())
                dst.fillRect(box, state.bkPixel);
        }
        drawLineText(dst, draw, *lineUnits, *lineMarks, lineStart, lineEnd, x, y, expand, tabWidth,
                     rect, clip);
    }
    if (modified != NULL && (format & RASTER_DT_MODIFYSTRING) && ellipsisFlags && !modifiedSet)
        *modified = cString16(units.getBuffer(), units.getSize());
    return textHeight;
}
