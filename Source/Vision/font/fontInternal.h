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
 * fontInternal.h
 *
 * Private declarations shared by the font sources and their tests. Not
 * part of the public API: nothing in Include/ includes this header.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#ifndef __TBA_STL_VISION_FONT_FONTINTERNAL_H
#define __TBA_STL_VISION_FONT_FONTINTERNAL_H

#include "xStl/types.h"
#include "xStl/data/string.h"
#include "xStl/data/utf16.h"
#include "xStl/data/array.h"
#include "Vision/font/fontBitmap.h"
#include "Vision/font/fontCatalog.h"

// Decimal number of a whole string (optional leading '-'); false if it is not one.
bool fontParseDecimal(const cString& text, int32& value);

// Field 'index' of an XLFD name. Field 0 is the empty text before the first '-',
// field 1 is the foundry, ..., field 7 the pixel size, field 14 the encoding.
bool fontXlfdField(const cString& xlfd, uint32 index, cString& field);

// Weight class of a WEIGHT_NAME / XLFD weight word (case-insensitive); 400 if unknown.
int32 fontWeightFromName(const cString& name);

// The built-in strike (fontBuiltin.cpp): adds the 95 printable glyphs and the properties.
void visionBuiltinFont(cBitmapFont& out);

// The table spelling of an alias ("ms sans serif" -> "MS Sans Serif"); "" if not an alias.
cString fontAliasSpelling(const cString& faceName);

// Face name of an X family for GetTextFace ("helvetica" -> "Arial"); "" if unknown.
cString fontCanonicalName(const cString& xFamily);

// RASTER_FF_* class of an X family (helvetica SWISS, times ROMAN, courier and fixed MODERN).
uint32 fontFamilyBits(const cString& xFamily);

// Entries of the text of a fonts.dir file: the count line is skipped,
// lines are "<file> <xlfd>", only .pcf, .pcf.gz, .bdf and .bdf.gz files of parsable XLFD
// names are taken, and the file names are joined with 'dir'. Returns the entries added.
uint32 fontParseFontsDir(const cArray<uint8>& text, const cString& dir, cArray<cFontEntry>& entries);

// The character that starts at 'pos' (of a text of 'count' units): its Unicode value and
// the units it uses; a surrogate pair is one character.
static inline uint32 fontCharacterAt(const char16* text, uint32 count, uint32 pos, uint32& units)
{
    char16 first = text[pos];
    if (first >= 0xD800 && first <= 0xDBFF && pos + 1 < count &&
        text[pos + 1] >= 0xDC00 && text[pos + 1] <= 0xDFFF)
    {
        units = 2;
        return 0x10000 + (((uint32)first - 0xD800) << 10) + ((uint32)text[pos + 1] - 0xDC00);
    }
    units = 1;
    return first;
}


#endif // __TBA_STL_VISION_FONT_FONTINTERNAL_H
