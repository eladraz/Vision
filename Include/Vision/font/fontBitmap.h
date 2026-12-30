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

#ifndef __TBA_STL_VISION_FONT_FONTBITMAP_H
#define __TBA_STL_VISION_FONT_FONTBITMAP_H

/*
 * fontBitmap.h
 *
 * The in-memory form of one bitmap font file (one size, one style): a "strike".
 * Glyphs are 1 bit per pixel, rows padded to whole bytes, most significant bit
 * first (the BDF layout; the PCF loader normalizes to it). Glyphs are indexed by
 * UNICODE value: an iso8859-1 font stores the Latin-1 code (equal to Unicode),
 * an iso10646-1 font stores Unicode. The font properties of BDF/PCF
 * (FONT_ASCENT, PIXEL_SIZE, WEIGHT_NAME ...) are kept by name, the engine
 * reads them through the typed getters. Filled by cFontLoader (fontLoader.h),
 * consumed by cRasterFont (fontInstance.h).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/data/string.h"
#include "Vision/font/fontTypes.h"

/*
 * class cBitmapGlyph
 * One glyph. The black pixel (x, y) of the bitmap, with x in [0, width) and
 * y in [0, height) from the top row, is at the offset (xoff + x) from the pen
 * position and at (yoff + height - 1 - y) rows ABOVE the baseline (BDF BBX
 * semantics: yoff is the bottom of the box relative to the baseline, negative
 * for descenders). 'advance' is the DWIDTH x (pen movement).
 */
class cBitmapGlyph
{
public:
    cBitmapGlyph() : code(0), advance(0), width(0), height(0), xoff(0), yoff(0),
        bitmapOffset(0) {}

    uint32 code;            // Unicode value
    int32 advance;          // DWIDTH x, pixels (may be 0)
    int32 width;            // BBX width (0 for blank glyphs such as the space)
    int32 height;           // BBX height
    int32 xoff;             // BBX x offset
    int32 yoff;             // BBX y offset
    uint32 bitmapOffset;    // byte offset into cBitmapFont::getBits()
    // Bytes per bitmap row.
    uint32 rowBytes() const { return (uint32)((width + 7) / 8); }
};

/*
 * class cBitmapFont
 * An immutable (after finish()) bitmap strike. Shared through cSmartPtr between
 * the catalog cache and the realized fonts.
 */
class cBitmapFont
{
public:
    cBitmapFont();

    ////////////////////////////////////////////////////////////////////////
    // Building (used by the loaders and by the built-in font)

    // Drop everything.
    void clear();

    /*
     * Append a glyph. 'rows' is the bitmap: height rows of rowBytes bytes (it
     * is copied; may be NULL when width or height is 0). A second glyph with
     * the same code replaces the first one at finish().
     */
    void addGlyph(uint32 code, int32 advance, int32 width, int32 height,
                  int32 xoff, int32 yoff, const uint8* rows);

    // Set (or replace) an integer property, e.g. "FONT_ASCENT".
    void setIntProperty(const cString& name, int32 value);

    // Set (or replace) a string property, e.g. "FAMILY_NAME" (no quotes).
    void setStringProperty(const cString& name, const cString& value);

    // The font name of the file (BDF FONT line / the FONT property): the XLFD.
    void setName(const cString& xlfd) { m_name = xlfd; }

    // The FONTBOUNDINGBOX (width, height, xoff, yoff); the fallback of the properties.
    void setBoundingBox(int32 w, int32 h, int32 xoff, int32 yoff);

    // Sort the glyph table by code, drop duplicates (the last one wins) and
    // build the Latin-1 index. Call once after the last addGlyph().
    void finish();

    /*
     * Replace the content with 'source' scaled by the integer 'factor' (>= 1):
     * every source pixel becomes a factor x factor block. Advances, glyph boxes
     * and offsets and the bounding box are multiplied; so are the pixel-valued
     * properties (FONT_ASCENT, FONT_DESCENT, PIXEL_SIZE, UNDERLINE_POSITION,
     * UNDERLINE_THICKNESS, X_HEIGHT, AVERAGE_WIDTH). The values that the getters
     * derive from fallbacks are stored explicitly, so the scaled strike reports
     * the scaled metrics exactly. Other properties are copied. Calls finish().
     */
    void setScaled(const cBitmapFont& source, int32 factor);

    ////////////////////////////////////////////////////////////////////////
    // Queries

    const cString& getName() const { return m_name; }
    uint32 getGlyphCount() const { return m_glyphs.getSize(); }
    // Glyph by position in the table sorted by code. Throws EXCEPTION_OUT_OF_RANGE.
    const cBitmapGlyph& getGlyphAt(uint32 index) const;

    // The glyph of a Unicode value, or NULL. O(1) for codes < 256, else a binary search.
    const cBitmapGlyph* findGlyph(uint32 code) const;

    // The bitmap rows of a glyph: glyph.height rows of glyph.rowBytes() bytes, MSB first.
    const uint8* getBits(const cBitmapGlyph& glyph) const;

    // true / value of an integer property (false and 'value' untouched when absent).
    bool getIntProperty(const cString& name, int32& value) const;
    // true / value of a string property.
    bool getStringProperty(const cString& name, cString& value) const;

    int32 getBoundingWidth() const { return m_bboxW; }
    int32 getBoundingHeight() const { return m_bboxH; }
    int32 getBoundingXOff() const { return m_bboxX; }
    int32 getBoundingYOff() const { return m_bboxY; }

    ////////////////////////////////////////////////////////////////////////
    // Typed properties with their fallbacks

    // FONT_ASCENT, else bbox yoff + height.
    int32 getAscent() const;
    // FONT_DESCENT, else -bbox yoff (never negative).
    int32 getDescent() const;
    // PIXEL_SIZE, else the XLFD field 7 of the name, else ascent + descent.
    int32 getPixelSize() const;
    // 100..900 from WEIGHT_NAME (medium/regular/normal 400, bold 700, demibold/semibold 600,
    // light 300, extralight 200, black/heavy 900); 400 if absent.
    int32 getWeight() const;
    // SLANT 'I' or 'O' (case-insensitive).
    bool isItalic() const;
    // SPACING 'M' or 'C' (the XLFD field 11 of the name as a fallback), else the
    // advances of the glyphs 'i' and 'W' are equal.
    bool isFixedPitch() const;

private:
    cArray<cBitmapGlyph> m_glyphs;
    cArray<uint8> m_bits;
    cArray<int32> m_latin1;                     // glyph index + 1 per code < 256, 0 = none
    cArray<cString> m_intNames;
    cArray<int32> m_intValues;
    cArray<cString> m_strNames;
    cArray<cString> m_strValues;
    cString m_name;
    int32 m_bboxW, m_bboxH, m_bboxX, m_bboxY;
};

#endif // __TBA_STL_VISION_FONT_FONTBITMAP_H
