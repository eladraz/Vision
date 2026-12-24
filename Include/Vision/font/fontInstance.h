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

#ifndef __TBA_STL_VISION_FONT_FONTINSTANCE_H
#define __TBA_STL_VISION_FONT_FONTINSTANCE_H

/*
 * fontInstance.h
 *
 * cRasterFont: a "realized" font, what SelectObject(hdc, hfont) selects and
 * what GetTextMetrics describes: one cBitmapFont strike plus the styles that
 * are synthesized on top of it (bold, italic, underline, strikeout) and the
 * Win32 metrics derived from the strike properties. Immutable after create(),
 * shared between device contexts through cSmartPtr.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/string.h"
#include "xStl/data/smartptr.h"
#include "Vision/font/fontTypes.h"
#include "Vision/font/fontBitmap.h"

class cRasterFont
{
public:
    /*
     * Realize a strike.
     *
     * strike       - A finished strike with at least one glyph (else throws
     *                EXCEPTION_FORMAT_ERROR).
     * synth        - RasterFontSynth bits. RASTER_SYNTH_BOLD is honored only
     *                when the strike weight is below 600 (a bold strike is
     *                never smeared again) and RASTER_SYNTH_ITALIC only when the
     *                strike is not italic; the ignored bits are cleared in
     *                getSynth(). Underline and strikeout are always honored.
     * faceName     - What GetTextFace returns.
     * family       - A RASTER_FF_* value for tmPitchAndFamily.
     * charSet      - tmCharSet (RASTER_ANSI_CHARSET or RASTER_OEM_CHARSET).
     */
    static cSmartPtr<cRasterFont> create(const cSmartPtr<cBitmapFont>& strike,
                                         uint32 synth,
                                         const cString& faceName,
                                         uint32 family,
                                         uint8 charSet = RASTER_ANSI_CHARSET);

    // The TEXTMETRIC.
    const cFontMetrics& getMetrics() const { return m_metrics; }
    const cString& getFaceName() const { return m_faceName; }
    uint32 getSynth() const { return m_synth; }
    const cSmartPtr<cBitmapFont>& getStrike() const { return m_strike; }

    /*
     * The glyph drawn for a Unicode value: the strike glyph, else the glyph of
     * tmDefaultChar, else NULL (a font without both draws nothing and has
     * advance 0). Never throws.
     */
    const cBitmapGlyph* mapChar(uint32 unicode) const;

    // Pen advance of a character in pixels: glyph advance + 1 for synthetic bold.
    int32 getAdvance(uint32 unicode) const;

    // GetCharABCWidths: a = 0, b = getAdvance(), c = 0.
    void getABC(uint32 unicode, cFontABC& abc) const;

    // Row (from the top of the cell, 0 = top) of the first underline row and of the
    // first strikeout row; both lines are lineThickness() rows tall.
    int32 getUnderlineTop() const { return m_underlineTop; }
    int32 getStrikeTop() const { return m_strikeTop; }
    int32 getLineThickness() const { return m_lineThickness; }

    // Italic shear: how many pixels a bitmap row moves right when it is
    // 'rowsAboveBaseline' rows above the baseline (0 = the row just above the
    // baseline, -1 = the first row below). floor(rowsAboveBaseline / 4).
    static int32 italicShift(int32 rowsAboveBaseline)
    {
        return (rowsAboveBaseline >= 0) ? (rowsAboveBaseline / 4)
                                        : -((3 - rowsAboveBaseline) / 4);
    }

private:
    cRasterFont();

    cSmartPtr<cBitmapFont> m_strike;
    cString m_faceName;
    uint32 m_synth;
    cFontMetrics m_metrics;
    int32 m_underlineTop;
    int32 m_strikeTop;
    int32 m_lineThickness;
};

#endif // __TBA_STL_VISION_FONT_FONTINSTANCE_H
