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

#ifndef __TBA_STL_VISION_FONT_FONTCATALOG_H
#define __TBA_STL_VISION_FONT_FONTCATALOG_H

/*
 * fontCatalog.h
 *
 * The font catalog: the list of the available bitmap fonts (one cFontEntry per
 * file), the Win32 face-name aliases ("MS Sans Serif", "Arial", ...), the
 * LOGFONT matching rules (CreateFontIndirect) and the enumeration for
 * EnumFontFamilies. Entries come from X font directories (the fonts.dir index
 * of each directory, so nothing is opened until a font is selected), from
 * single files, from the built-in fallback font, or are added by hand (tests).
 * The catalog loads and caches strikes on demand. Matching rules, the alias table
 * and the search path are described in the member comments below.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/data/string.h"
#include "xStl/data/smartptr.h"
#include "Vision/font/fontTypes.h"
#include "Vision/font/fontBitmap.h"
#include "Vision/font/fontInstance.h"

/*
 * class cFontEntry
 * What the catalog knows about one font file without loading it. For the
 * entries of a fonts.dir file everything comes from the XLFD name; cellHeight is
 * 0 until the font header was read (lazily, only when a request asks for a
 * cell height or an enumeration needs it). Fill every field when adding by hand.
 */
class cFontEntry
{
public:
    cFontEntry() : weight(400), italic(false), fixedPitch(false), emHeight(0),
        cellHeight(0), avgWidth(0), resX(75), resY(75), charSet(RASTER_ANSI_CHARSET),
        isUnicode(false), isBuiltin(false) {}

    cString file;           // full path ("" for the built-in font and for a test entry)
    cString xlfd;           // the XLFD name ("" if unknown)
    cString foundry;        // lower case, e.g. "adobe", "misc"
    cString family;         // lower case X family: "helvetica", "times", "courier", "fixed"
    int32 weight;           // 100..900, from the XLFD weight name
    bool italic;            // slant i or o
    bool fixedPitch;        // spacing m or c
    int32 emHeight;         // XLFD pixel size (PIXEL_SIZE), > 0
    int32 cellHeight;       // FONT_ASCENT + FONT_DESCENT, 0 = not read yet
    int32 avgWidth;         // XLFD average width in tenths of a pixel, 0 = unknown
    int32 resX, resY;       // XLFD resolution (75 or 100 for the X.org fonts)
    uint8 charSet;          // RasterFontCharSet (always ANSI for the supported encodings)
    bool isUnicode;         // iso10646-1 (false: iso8859-1)
    bool isBuiltin;         // the generated fallback font
};

/*
 * class cFontMatch
 * The result of matching a request.
 */
class cFontMatch
{
public:
    cFontMatch() : entryIndex(0), synth(RASTER_SYNTH_NONE), family(RASTER_FF_DONTCARE) {}

    uint32 entryIndex;      // index into the catalog
    uint32 synth;           // RasterFontSynth bits to apply (bold/italic from the request;
                            // underline/strikeout copied from the request)
    uint32 family;          // RASTER_FF_* of the chosen family
    cString faceName;       // the name GetTextFace reports
};

/*
 * class cFontAlias
 * One row of the face-name table.
 */
class cFontAlias
{
public:
    cFontAlias() : fixedPitch(false), family(RASTER_FF_DONTCARE), defaultWeight(0), isOem(false) {}
    cString xFamily;        // the X family it maps to ("helvetica", "times", "courier", "fixed")
    bool fixedPitch;
    uint32 family;          // RASTER_FF_*
    uint32 defaultWeight;   // used when lfWeight is 0 (700 for "System", else 0 = 400)
    bool isOem;             // "Terminal", "Fixedsys": OEM character set
};

/*
 * class cFontEnumItem
 * One row of EnumFontFamilies: a (face, size, style) the catalog can provide.
 */
class cFontEnumItem
{
public:
    cFontEnumItem() : fontType(RASTER_RASTER_FONTTYPE) {}
    cFontLogFont logFont;   // lfHeight = cell height, lfWeight, lfItalic, lfFaceName, pitch/family
    cFontMetrics metrics;   // the metrics of that size (what the callback's TEXTMETRIC shows)
    uint32 fontType;        // RASTER_RASTER_FONTTYPE
};

/*
 * class cFontCatalog
 */
class cFontCatalog
{
public:
    cFontCatalog();

    ////////////////////////////////////////////////////////////////////////
    // Filling the catalog

    // Add one entry (no I/O). Returns its index.
    uint32 addEntry(const cFontEntry& entry);

    // Add the generated fallback font (family "vision-builtin"; also the last
    // resort of every match). Idempotent. Returns its index.
    uint32 addBuiltin();

    /*
     * Add the fonts listed in "<dir>/fonts.dir" (the X font index: first line
     * the count, then "<file> <xlfd>"). Only iso8859-1 and iso10646-1 bitmap
     * entries (pixel size > 0) with a .bdf/.pcf/.bdf.gz/.pcf.gz file are taken.
     * A missing or unreadable fonts.dir adds nothing (no exception). Returns
     * the number of entries added.
     */
    uint32 addXFontDirectory(const cString& dir);

    // Add one font file: its header is read (properties only) to build the
    // entry; the XLFD comes from the font name. Throws on a malformed file.
    uint32 addFontFile(const cString& path);

    /*
     * Add every directory of a search path: entries separated by ':' (';'
     * on Windows), each given to addXFontDirectory(). Returns the entry count added.
     */
    uint32 addSearchPath(const cString& path);

    /*
     * The configurable font path: the environment variable VISION_FONT_PATH
     * (a search path) when it is set; otherwise the default directories of the
     * platform: on Linux the Xorg directories /usr/share/fonts/X11/misc,
     * /usr/share/fonts/X11/75dpi and /usr/share/fonts/X11/100dpi, on macOS the
     * macOS X11 directories under /opt/X11/share/fonts, on Windows none. Then the built-in font is added in every
     * case, so the catalog is never empty. Returns the number of entries added
     * from directories.
     */
    uint32 addDefaults();

    ////////////////////////////////////////////////////////////////////////
    // Queries

    uint32 getCount() const { return m_entries.getSize(); }
    // Throws EXCEPTION_OUT_OF_RANGE.
    const cFontEntry& getEntry(uint32 index) const;

    /*
     * The alias table lookup (case-insensitive). Returns false for a name that is
     * not an alias and not an X family present in the catalog.
     */
    bool resolveFace(const cString& faceName, cFontAlias& alias) const;

    ////////////////////////////////////////////////////////////////////////
    // Matching (CreateFontIndirect)

    /*
     * Choose the entry for a request by these rules: face and
     * family, then size, then weight and slant, then the synthesis bits.
     * Reads the font header of candidate entries whose cellHeight is 0 (and may
     * throw for a corrupt file; such an entry is skipped, not fatal).
     * Returns false only when the catalog is empty.
     */
    bool match(const cFontLogFont& request, cFontMatch& result);

    /*
     * match() + load the strike (cached per entry) + cRasterFont::create().
     * Falls back to the built-in font when the chosen file cannot be loaded.
     * Returns a NULL smart pointer only when the catalog is empty.
     */
    cSmartPtr<cRasterFont> createFont(const cFontLogFont& request);

    // The strike of an entry (loaded on the first call, then cached). Throws
    // on a corrupt file.
    cSmartPtr<cBitmapFont> loadStrike(uint32 index);

    /*
     * Integer scaling of the bitmap strikes (default OFF; then createFont draws
     * the native strike). When ON, createFont draws the matched strike scaled by
     * k = integerScaleFactor(request, strike): every pixel becomes a k x k block
     * and the metrics scale with it. The match itself is unchanged, so a native
     * size always wins over scaling. Only createFont is affected.
     */
    void setIntegerScaling(bool enable) { m_integerScaling = enable; }
    bool getIntegerScaling() const { return m_integerScaling; }

    /*
     * k = round(requested height / strike height), at least 1. A positive
     * lfHeight is compared with the cell height (ascent + descent), a negative
     * one with the character height (the pixel size); 0 gives 1.
     */
    static int32 integerScaleFactor(const cFontLogFont& request, const cBitmapFont& strike);

    ////////////////////////////////////////////////////////////////////////
    // Enumeration (EnumFontFamilies / EnumFonts)

    /*
     * The faces: with 'aliases' false the four canonical names ("Arial", "Times
     * New Roman", "Courier New", "Fixedsys"), with true also "MS Sans Serif",
     * "System" and "Terminal" - each only when its X family is in the catalog.
     * Sorted by name, case-insensitive, no duplicates. 'names' is replaced.
     */
    void enumFaces(cArray<cString>& names, bool aliases) const;

    /*
     * The sizes of one face (EnumFontFamilies with a face name) or of every
     * face (empty 'faceName'): one item per distinct (X family, cell height,
     * weight class, italic) of the matching entries, ordered by face name, then
     * cell height, weight, italic. Reads the headers that are not read yet.
     * 'items' is replaced.
     */
    void enumFonts(const cString& faceName, cArray<cFontEnumItem>& items);

    ////////////////////////////////////////////////////////////////////////
    // Pure helpers (public so that the tests can check them)

    // Parse an XLFD name. Returns false for a malformed
    // name, a scalable (pixel size 0) font or an unsupported encoding.
    static bool parseXlfd(const cString& xlfd, cFontEntry& entry);

    // Weight class used by matching: >= 600 is bold (true), else regular.
    static bool isBoldWeight(int32 weight) { return weight >= 600; }

private:
    // A cell height of every entry is read the first time it is needed.
    void ensureCellHeight(uint32 index);

    cArray<cFontEntry> m_entries;
    cArray< cSmartPtr<cBitmapFont> > m_strikes;     // parallel to m_entries, NULL = not loaded
    bool m_integerScaling;                          // setIntegerScaling()
};

#endif // __TBA_STL_VISION_FONT_FONTCATALOG_H
