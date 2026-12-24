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

#ifndef __TBA_STL_VISION_FONT_FONTTEXT_H
#define __TBA_STL_VISION_FONT_FONTTEXT_H

/*
 * fontText.h
 *
 * Text output and measurement on a raster surface: TextOut/ExtTextOut,
 * GetTextExtentPoint32/ExPoint, GetCharWidth/ABC, DrawText. The functions are
 * free functions over a cRasterSurface and a cRasterTextState (the text part of
 * a device context: font, colors, background mode, alignment, extra spacing,
 * current position), in the style of rasterLine.h. Glyphs are drawn with
 * cRasterSurface::hline() runs in the text pixel with RASTER_R2_COPYPEN:
 * GDI text ignores the ROP2 of the device context, so no ROP2 parameter
 * exists. Everything is clipped by the surface bounds and clip list (and, with
 * ETO_CLIPPED, additionally by the rectangle). Nothing throws on coordinates.
 * The text arrives as UTF-16 (char16) or as bytes of a code page (CP1252 for
 * the ANSI "A" entry points, CP437 for OEM).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/data/string.h"
#include "xStl/data/utf16.h"
#include "xStl/data/codepage.h"
#include "xStl/data/smartptr.h"
#include "Vision/image/imageSpec.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/font/fontTypes.h"
#include "Vision/font/fontInstance.h"

/*
 * class cRasterTextState
 * The text attributes of a device context. A plain value (copyable; the font is
 * shared). The colors are RAW SURFACE PIXELS (pixelFromRGB of the COLORREF,
 * converted by the caller when the text or bk color or the target surface
 * changes), exactly like the pen of cRasterLineState.
 */
class cRasterTextState
{
public:
    // No font, text pixel 0, bk pixel 0 (white is the caller's job), OPAQUE background
    // as in a fresh Win32 DC, TA_LEFT | TA_TOP, no extra spacing, position (0, 0).
    cRasterTextState() : textPixel(0), bkPixel(0), bkMode(RASTER_TEXT_OPAQUE),
        align(RASTER_TA_LEFT | RASTER_TA_TOP), charExtra(0), breakExtra(0),
        breakCount(0), curX(0), curY(0) {}

    cSmartPtr<cRasterFont> font;    // the selected font (NULL: every call fails / measures 0)
    pixelFormat textPixel;          // SetTextColor
    pixelFormat bkPixel;            // SetBkColor
    uint32 bkMode;                  // RasterTextBkMode (SetBkMode)
    uint32 align;                   // RasterTextAlign bits (SetTextAlign)
    int32 charExtra;                // SetTextCharacterExtra: added to every advance
    int32 breakExtra;               // SetTextJustification: total extra, spread over breakCount spaces
    int32 breakCount;
    int32 curX;                     // current position (TA_UPDATECP, MoveToEx shares it in a DC)
    int32 curY;
};

////////////////////////////////////////////////////////////////////////
// Measuring

/*
 * GetTextExtentPoint32: the width of the string (the sum of the advances, plus
 * charExtra per character, plus the justification of the spaces) and the height
 * tmHeight. No kerning, no tab or control processing (every unit is a glyph).
 * 'count' is in UTF-16 units; a surrogate pair is one character that draws the
 * default glyph. Returns false (width = height = 0) when the state has no font.
 */
bool rasterGetTextExtent(const cRasterTextState& state, const char16* text, uint32 count,
                         int32& width, int32& height);
bool rasterGetTextExtentA(const cRasterTextState& state, const uint8* text, uint32 count,
                          cCodePage::Id codePage, int32& width, int32& height);

/*
 * GetTextExtentExPoint: 'fit' = the number of characters that fit in maxWidth
 * (the largest n with partial[n-1] <= maxWidth; maxWidth < 0 means no limit),
 * 'partial' (may be NULL) receives the running widths: partial[i] is the width
 * of the first i + 1 characters; it is filled for all 'count' characters.
 */
bool rasterGetTextExtentEx(const cRasterTextState& state, const char16* text, uint32 count,
                           int32 maxWidth, uint32& fit, int32* partial,
                           int32& width, int32& height);

/*
 * GetCharWidth32 / GetCharABCWidths for the Unicode values first..last
 * (inclusive, last - first < 65536). out[i] / abc[i] for first + i. The widths
 * do not include charExtra (GDI behavior); ABC is 0 / advance / 0.
 */
bool rasterGetCharWidths(const cRasterFont& font, uint32 first, uint32 last, int32* widths);
bool rasterGetCharABC(const cRasterFont& font, uint32 first, uint32 last, cFontABC* abc);

////////////////////////////////////////////////////////////////////////
// Drawing

/*
 * ExtTextOut. The reference point is (x, y), or the current position
 * (state.curX/curY, x and y ignored) when align has TA_UPDATECP. The text box
 * is [left, left + width) x [top, top + tmHeight) where, with W = the extent:
 *   TA_LEFT: left = x; TA_RIGHT: left = x - W; TA_CENTER: left = x - W / 2
 *   (integer division, toward zero)
 *   TA_TOP: top = y; TA_BOTTOM: top = y - tmHeight; TA_BASELINE: top = y - tmAscent.
 * Order of operations (the contract):
 *  1. ETO_OPAQUE with a rectangle: fill the rectangle with bkPixel (any bkMode).
 *  2. bkMode OPAQUE: fill the text box with bkPixel.
 *  3. The glyphs in textPixel (ETO_CLIPPED with a rectangle: only inside it).
 *  4. Underline and strikeout rows over the full width of the text box.
 *  5. TA_UPDATECP: the position moves (left: x + W; right: x - W; center: x + W / 2).
 * 'dx' (may be NULL) holds one advance per character; it replaces the glyph
 * advances (and charExtra) of the box width and of the glyph pen movement.
 * A NULL 'rect' ignores ETO_OPAQUE/ETO_CLIPPED. ETO_GLYPH_INDEX / ETO_PDY make
 * the call return false. Returns false also for a missing font; true otherwise
 * (also when everything is clipped or count is 0).
 */
bool rasterExtTextOut(cRasterSurface& dst, cRasterTextState& state, int32 x, int32 y,
                      uint32 options, const cRasterRect* rect,
                      const char16* text, uint32 count, const int32* dx = NULL);
bool rasterExtTextOutA(cRasterSurface& dst, cRasterTextState& state, int32 x, int32 y,
                       uint32 options, const cRasterRect* rect,
                       const uint8* text, uint32 count, cCodePage::Id codePage,
                       const int32* dx = NULL);

// TextOut: ExtTextOut with options 0, no rectangle and no dx.
bool rasterTextOut(cRasterSurface& dst, cRasterTextState& state, int32 x, int32 y,
                   const char16* text, uint32 count);
bool rasterTextOutA(cRasterSurface& dst, cRasterTextState& state, int32 x, int32 y,
                    const uint8* text, uint32 count, cCodePage::Id codePage);

/*
 * DrawText(Ex): format a string in a rectangle with RASTER_DT_* flags (lines, WORDBREAK, SINGLELINE, EXPANDTABS/TABSTOP,
 * NOPREFIX '&' handling with the underline of the next character, VCENTER/
 * BOTTOM, END/PATH/WORD_ELLIPSIS, CALCRECT, NOCLIP, EXTERNALLEADING).
 * DrawText ignores TA_* of the state (it draws left/top aligned lines itself),
 * honors bkMode/bkPixel (OPAQUE fills the text boxes of the lines, not the rest
 * of 'rect') and charExtra. With DT_CALCRECT nothing is drawn and 'rect' is
 * updated (the top-left stays; right/bottom become the needed size; with
 * WORDBREAK the width is kept and only the bottom changes).
 * lineHeight: tmHeight, plus tmExternalLeading (0) with DT_EXTERNALLEADING.
 * Returns the height of the text in pixels (0 for an empty string or no font).
 * 'count' < 0 is not accepted: the caller passes the length (the wrapper
 * computes it for NUL-terminated strings). 'modified' (may be NULL) gets
 * the shortened text of DT_MODIFYSTRING | *_ELLIPSIS.
 */
int32 rasterDrawText(cRasterSurface& dst, cRasterTextState& state,
                     const char16* text, uint32 count, cRasterRect& rect,
                     uint32 format, cString16* modified = NULL);
int32 rasterDrawTextA(cRasterSurface& dst, cRasterTextState& state,
                      const uint8* text, uint32 count, cCodePage::Id codePage,
                      cRasterRect& rect, uint32 format);

#endif // __TBA_STL_VISION_FONT_FONTTEXT_H
