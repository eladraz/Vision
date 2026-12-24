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

#ifndef __TBA_STL_VISION_FONT_FONTTYPES_H
#define __TBA_STL_VISION_FONT_FONTTYPES_H

/*
 * fontTypes.h
 *
 * Plain types and Win32 constants of the Vision font engine: the
 * LOGFONT-like request, the TEXTMETRIC-like metrics, the ABC width
 * triple and the flag values of gdi32 text (weights, charsets, pitch/family,
 * text alignment, ExtTextOut and DrawText flags). The numeric values are the
 * Win32 ones, so Win32-compatible values can be used unchanged. No code, no
 * dependency but xStl.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/string.h"

// Font weights (LOGFONT.lfWeight)
enum RasterFontWeight
{
    RASTER_FW_DONTCARE   = 0,
    RASTER_FW_THIN       = 100,
    RASTER_FW_EXTRALIGHT = 200,
    RASTER_FW_LIGHT      = 300,
    RASTER_FW_NORMAL     = 400,
    RASTER_FW_MEDIUM     = 500,
    RASTER_FW_SEMIBOLD   = 600,
    RASTER_FW_BOLD       = 700,
    RASTER_FW_EXTRABOLD  = 800,
    RASTER_FW_HEAVY      = 900
};

// Character sets (LOGFONT.lfCharSet, TEXTMETRIC.tmCharSet)
enum RasterFontCharSet
{
    RASTER_ANSI_CHARSET    = 0,     // Windows-1252 text; X fonts iso8859-1 and iso10646-1
    RASTER_DEFAULT_CHARSET = 1,     // "any": treated as ANSI
    RASTER_SYMBOL_CHARSET  = 2,     // not provided; the request is served by the ANSI font
    RASTER_OEM_CHARSET     = 255    // CP437 text; served by an ANSI font through the code page table
};

// lfPitchAndFamily / tmPitchAndFamily. The low two bits are the pitch request
// (LOGFONT) and, in TEXTMETRIC, TMPF_FIXED_PITCH is set for a VARIABLE pitch
// font (the historical Win32 inversion).
enum RasterFontPitchFamily
{
    RASTER_DEFAULT_PITCH  = 0,
    RASTER_FIXED_PITCH    = 1,
    RASTER_VARIABLE_PITCH = 2,
    RASTER_TMPF_FIXED_PITCH = 0x01, // TEXTMETRIC: set means variable pitch
    RASTER_TMPF_VECTOR      = 0x02, // never set (bitmap fonts)
    RASTER_TMPF_TRUETYPE    = 0x04, // never set
    RASTER_TMPF_DEVICE      = 0x08, // never set
    RASTER_FF_DONTCARE   = 0x00,
    RASTER_FF_ROMAN      = 0x10,    // serif (times)
    RASTER_FF_SWISS      = 0x20,    // sans serif (helvetica)
    RASTER_FF_MODERN     = 0x30,    // fixed pitch (courier, fixed)
    RASTER_FF_SCRIPT     = 0x40,
    RASTER_FF_DECORATIVE = 0x50,
    RASTER_FF_MASK       = 0xF0
};

// Font types reported to the EnumFontFamilies callback.
enum RasterFontType
{
    RASTER_RASTER_FONTTYPE   = 0x0001,  // what every bitmap font reports
    RASTER_DEVICE_FONTTYPE   = 0x0002,
    RASTER_TRUETYPE_FONTTYPE = 0x0004   // never reported
};

// SetTextAlign values
enum RasterTextAlign
{
    RASTER_TA_NOUPDATECP = 0,
    RASTER_TA_UPDATECP   = 1,
    RASTER_TA_LEFT       = 0,
    RASTER_TA_RIGHT      = 2,
    RASTER_TA_CENTER     = 6,
    RASTER_TA_HORZ_MASK  = 6,
    RASTER_TA_TOP        = 0,
    RASTER_TA_BOTTOM     = 8,
    RASTER_TA_BASELINE   = 24,
    RASTER_TA_VERT_MASK  = 24,
    RASTER_TA_RTLREADING = 256          // accepted and ignored
};

// ExtTextOut options
enum RasterExtTextOutFlags
{
    RASTER_ETO_OPAQUE  = 0x0002,        // fill the rectangle with the background color
    RASTER_ETO_CLIPPED = 0x0004,        // clip the text to the rectangle
    RASTER_ETO_GLYPH_INDEX = 0x0010,    // not supported: the call fails
    RASTER_ETO_RTLREADING  = 0x0080,    // ignored
    RASTER_ETO_PDY         = 0x2000     // not supported
};

// Background mode of text (the values of Win32 SetBkMode). Named apart from
// RasterBkMode of rasterLine.h so that both headers can be included.
enum RasterTextBkMode
{
    RASTER_TEXT_TRANSPARENT = 1,
    RASTER_TEXT_OPAQUE      = 2
};

// DrawText formats
enum RasterDrawTextFlags
{
    RASTER_DT_TOP            = 0x00000000,
    RASTER_DT_LEFT           = 0x00000000,
    RASTER_DT_CENTER         = 0x00000001,
    RASTER_DT_RIGHT          = 0x00000002,
    RASTER_DT_VCENTER        = 0x00000004,
    RASTER_DT_BOTTOM         = 0x00000008,
    RASTER_DT_WORDBREAK      = 0x00000010,
    RASTER_DT_SINGLELINE     = 0x00000020,
    RASTER_DT_EXPANDTABS     = 0x00000040,
    RASTER_DT_TABSTOP        = 0x00000080,  // bits 8..15 of the format: tab size in characters
    RASTER_DT_NOCLIP         = 0x00000100,
    RASTER_DT_EXTERNALLEADING= 0x00000200,
    RASTER_DT_CALCRECT       = 0x00000400,
    RASTER_DT_NOPREFIX       = 0x00000800,
    RASTER_DT_INTERNAL       = 0x00001000,
    RASTER_DT_EDITCONTROL    = 0x00002000,
    RASTER_DT_PATH_ELLIPSIS  = 0x00004000,
    RASTER_DT_END_ELLIPSIS   = 0x00008000,
    RASTER_DT_MODIFYSTRING   = 0x00010000,
    RASTER_DT_RTLREADING     = 0x00020000,  // ignored
    RASTER_DT_WORD_ELLIPSIS  = 0x00040000
};

// Bits of cRasterFont::create(): the styles added on top of the strike.
enum RasterFontSynth
{
    RASTER_SYNTH_NONE      = 0,
    RASTER_SYNTH_BOLD      = 1,     // smear one pixel right, advance + 1, tmOverhang = 1
    RASTER_SYNTH_ITALIC    = 2,     // shear: rows move right by floor(rowsAboveBaseline / 4)
    RASTER_SYNTH_UNDERLINE = 4,
    RASTER_SYNTH_STRIKEOUT = 8
};

/*
 * class cFontLogFont
 * The font request: LOGFONT without lfEscapement/lfOrientation (rotated text
 * is not supported, they are ignored), lfWidth (ignored: bitmap fonts are
 * not stretched) and lfOutPrecision/lfClipPrecision/lfQuality (ignored).
 * lfHeight > 0 is the CELL height (tmHeight), lfHeight < 0 the CHARACTER
 * height (the em: tmHeight - tmInternalLeading), 0 the default size.
 */
class cFontLogFont
{
public:
    cFontLogFont() : lfHeight(0), lfWeight(RASTER_FW_DONTCARE), lfItalic(false),
        lfUnderline(false), lfStrikeOut(false), lfCharSet(RASTER_ANSI_CHARSET),
        lfPitchAndFamily(0) {}

    int32 lfHeight;
    uint32 lfWeight;            // RasterFontWeight value, 0 = don't care
    bool lfItalic;
    bool lfUnderline;
    bool lfStrikeOut;
    uint8 lfCharSet;            // RasterFontCharSet
    uint8 lfPitchAndFamily;     // RasterFontPitchFamily: pitch | family
    cString lfFaceName;         // case-insensitive, may be empty
};

/*
 * class cFontMetrics
 * The TEXTMETRIC of a realized font, in pixels. Field names and meaning are
 * the Win32 ones; the values are derived from the BDF/PCF properties.
 */
class cFontMetrics
{
public:
    cFontMetrics() : tmHeight(0), tmAscent(0), tmDescent(0), tmInternalLeading(0),
        tmExternalLeading(0), tmAveCharWidth(0), tmMaxCharWidth(0), tmWeight(400),
        tmOverhang(0), tmDigitizedAspectX(96), tmDigitizedAspectY(96),
        tmFirstChar(0), tmLastChar(0), tmDefaultChar(0), tmBreakChar(32),
        tmItalic(false), tmUnderlined(false), tmStruckOut(false),
        tmPitchAndFamily(0), tmCharSet(RASTER_ANSI_CHARSET) {}

    int32 tmHeight;             // tmAscent + tmDescent (the cell height)
    int32 tmAscent;             // rows above the baseline, the baseline row included
    int32 tmDescent;            // rows below the baseline
    int32 tmInternalLeading;    // tmHeight - emHeight, never negative
    int32 tmExternalLeading;    // always 0
    int32 tmAveCharWidth;       // mean advance of the lowercase letters
    int32 tmMaxCharWidth;       // widest advance (including the synthetic bold pixel)
    int32 tmWeight;             // 100..900
    int32 tmOverhang;           // 1 for synthetic bold, else 0
    int32 tmDigitizedAspectX;
    int32 tmDigitizedAspectY;
    uint16 tmFirstChar;         // first and last Unicode value (<= 255) of the font
    uint16 tmLastChar;
    uint16 tmDefaultChar;       // drawn for characters the font lacks
    uint16 tmBreakChar;         // 32
    bool tmItalic;
    bool tmUnderlined;
    bool tmStruckOut;
    uint8 tmPitchAndFamily;     // see RasterFontPitchFamily
    uint8 tmCharSet;
};

/*
 * class cFontABC
 * GetCharABCWidths: a = left side bearing, b = black width, c = right side
 * bearing. The engine reports a = 0, b = advance, c = 0.
 */
class cFontABC
{
public:
    cFontABC() : abcA(0), abcB(0), abcC(0) {}
    int32 abcA;
    uint32 abcB;
    int32 abcC;
};

#endif // __TBA_STL_VISION_FONT_FONTTYPES_H
