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
 * fontCatalog.cpp
 *
 * cFontCatalog: the list of the available bitmap fonts, the Win32 face
 * aliases, the XLFD parser, the
 * fonts.dir index of an X font directory, the search path and the
 * default font path, and the lazily loaded strikes. Matching and enumeration of
 * sizes are in fontMatch.cpp.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontCatalog.h"
#include "Vision/font/fontLoader.h"
#include "xStl/stream/fileStream.h"
#include "Vision/font/internal/fontInternal.h"

// One row of the face-name table.
struct catalogAliasRow
{
    const char* name;
    const char* xFamily;
    uint32 family;
    bool fixedPitch;
    uint32 defaultWeight;
    bool isOem;
};

static const catalogAliasRow kAliasRows[] =
{
    { "MS Sans Serif", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "MS Shell Dlg", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "MS Shell Dlg 2", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "Microsoft Sans Serif", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "Tahoma", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "Arial", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "Helv", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "Helvetica", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "Verdana", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "Segoe UI", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "Small Fonts", "helvetica", RASTER_FF_SWISS, false, 0, false },
    { "System", "helvetica", RASTER_FF_SWISS, false, 700, false },
    { "Times New Roman", "times", RASTER_FF_ROMAN, false, 0, false },
    { "Times", "times", RASTER_FF_ROMAN, false, 0, false },
    { "Tms Rmn", "times", RASTER_FF_ROMAN, false, 0, false },
    { "MS Serif", "times", RASTER_FF_ROMAN, false, 0, false },
    { "Georgia", "times", RASTER_FF_ROMAN, false, 0, false },
    { "Courier New", "courier", RASTER_FF_MODERN, true, 0, false },
    { "Courier", "courier", RASTER_FF_MODERN, true, 0, false },
    { "Lucida Console", "courier", RASTER_FF_MODERN, true, 0, false },
    { "Fixedsys", "fixed", RASTER_FF_MODERN, true, 0, false },
    { "Terminal", "fixed", RASTER_FF_MODERN, true, 0, true }
};

// The default font directories of the platform, as a search path.
#if defined(XSTL_WINDOWS)
// Windows has no X font directories: only the built-in font is available
// unless VISION_FONT_PATH is set.
static const char kDefaultFontPath[] = "";
#elif defined(XSTL_MACOSX)
// macOS X11 font directories
static const char kDefaultFontPath[] =
    "/opt/X11/share/fonts/misc:/opt/X11/share/fonts/75dpi:/opt/X11/share/fonts/100dpi";
#else
// Xorg
static const char kDefaultFontPath[] =
    "/usr/share/fonts/X11/misc:/usr/share/fonts/X11/75dpi:/usr/share/fonts/X11/100dpi";
#endif

// The X families with a canonical face name, and the built-in face.
static const char kCanonicalFamily[][16] = { "helvetica", "times", "courier", "fixed", "vision-builtin" };
static const char kCanonicalName[][16] = { "Arial", "Times New Roman", "Courier New", "Fixedsys", "Vision Builtin" };

static cString lowerOf(const cString& text)
{
    cString copy = text;
    copy.makeLower();
    return copy;
}

static cString trimmedLowerOf(const cString& text)
{
    cString copy = text;
    copy.trim();
    copy.makeLower();
    return copy;
}

// The text of bytes [from, to) of a buffer.
static cString textOf(const cArray<uint8>& bytes, uint32 from, uint32 to)
{
    cString text;
    for (uint32 i = from; i < to; i++)
        text += (character)bytes[i];
    return text;
}

static bool endsWith(const cString& text, const char* suffix)
{
    cString tail(suffix);
    return text.length() >= tail.length() && text.right((int)tail.length()) == tail;
}

// The spelling of an alias in the table (case-insensitive, trimmed match); "" if not an alias.
cString fontAliasSpelling(const cString& faceName)
{
    cString key = trimmedLowerOf(faceName);
    for (uint32 i = 0; i < sizeof(kAliasRows) / sizeof(kAliasRows[0]); i++)
    {
        if (trimmedLowerOf(cString(kAliasRows[i].name)) == key)
            return cString(kAliasRows[i].name);
    }
    return cString("");
}

cString fontCanonicalName(const cString& xFamily)
{
    for (uint32 i = 0; i < sizeof(kCanonicalFamily) / sizeof(kCanonicalFamily[0]); i++)
    {
        if (xFamily == cString(kCanonicalFamily[i]))
            return cString(kCanonicalName[i]);
    }
    return cString("");
}

uint32 fontFamilyBits(const cString& xFamily)
{
    if (xFamily == cString("helvetica"))
        return RASTER_FF_SWISS;
    if (xFamily == cString("times"))
        return RASTER_FF_ROMAN;
    if (xFamily == cString("courier") || xFamily == cString("fixed") ||
        xFamily == cString("vision-builtin"))
        return RASTER_FF_MODERN;
    return RASTER_FF_DONTCARE;
}

uint32 fontParseFontsDir(const cArray<uint8>& text, const cString& dir, cArray<cFontEntry>& entries)
{
    uint32 added = 0;
    uint32 size = text.getSize();
    uint32 pos = 0;
    bool countLine = true;
    while (pos < size)
    {
        uint32 start = pos;
        while (pos < size && text[pos] != '\n')
            pos++;
        uint32 end = pos;
        if (pos < size)
            pos++;
        if (end > start && text[end - 1] == '\r')
            end--;
        if (countLine)
        {
            countLine = false;
            continue;
        }

        // The file name is everything up to the first blank; the XLFD is the rest.
        uint32 nameEnd = start;
        while (nameEnd < end && text[nameEnd] != ' ' && text[nameEnd] != '\t')
            nameEnd++;
        uint32 xlfdStart = nameEnd;
        while (xlfdStart < end && (text[xlfdStart] == ' ' || text[xlfdStart] == '\t'))
            xlfdStart++;
        while (end > xlfdStart && text[end - 1] == ' ')
            end--;
        if (nameEnd == start || xlfdStart >= end)
            continue;

        cString file = textOf(text, start, nameEnd);
        cString lower = lowerOf(file);
        if (!endsWith(lower, ".pcf") && !endsWith(lower, ".pcf.gz") &&
            !endsWith(lower, ".bdf") && !endsWith(lower, ".bdf.gz"))
            continue;

        cFontEntry entry;
        if (!cFontCatalog::parseXlfd(textOf(text, xlfdStart, end), entry))
            continue;
        entry.file = dir + cString("/") + file;
        entries.append(entry);
        added++;
    }
    return added;
}

cFontCatalog::cFontCatalog() : m_integerScaling(false)
{
}

uint32 cFontCatalog::addEntry(const cFontEntry& entry)
{
    m_entries.append(entry);
    m_strikes.append(cSmartPtr<cBitmapFont>());
    return m_entries.getSize() - 1;
}

uint32 cFontCatalog::addBuiltin()
{
    for (uint32 i = 0; i < m_entries.getSize(); i++)
    {
        if (m_entries[i].isBuiltin)
            return i;
    }
    cFontEntry entry;
    entry.xlfd = cString("-vision-builtin-medium-r-normal--9-90-75-75-c-60-iso8859-1");
    entry.foundry = cString("vision");
    entry.family = cString("vision-builtin");
    entry.weight = 400;
    entry.italic = false;
    entry.fixedPitch = true;
    entry.emHeight = 9;
    entry.cellHeight = 9;
    entry.avgWidth = 60;
    entry.charSet = RASTER_ANSI_CHARSET;
    entry.isUnicode = false;
    entry.isBuiltin = true;
    return addEntry(entry);
}

bool cFontCatalog::parseXlfd(const cString& xlfd, cFontEntry& entry)
{
    cString field;
    // A leading '-' and exactly fourteen more fields.
    if (!fontXlfdField(xlfd, 0, field) || field.length() != 0)
        return false;
    if (!fontXlfdField(xlfd, 14, field) || fontXlfdField(xlfd, 15, field))
        return false;

    cString foundry, family, weight, slant, pixel, resX, resY, spacing, avg, registry, encoding;
    fontXlfdField(xlfd, 1, foundry);
    fontXlfdField(xlfd, 2, family);
    fontXlfdField(xlfd, 3, weight);
    fontXlfdField(xlfd, 4, slant);
    fontXlfdField(xlfd, 7, pixel);
    fontXlfdField(xlfd, 9, resX);
    fontXlfdField(xlfd, 10, resY);
    fontXlfdField(xlfd, 11, spacing);
    fontXlfdField(xlfd, 12, avg);
    fontXlfdField(xlfd, 13, registry);
    fontXlfdField(xlfd, 14, encoding);

    int32 em = 0;
    if (!fontParseDecimal(pixel, em) || em <= 0)
        return false;     // scalable (pixel size 0) or not a number
    cString lowerRegistry = lowerOf(registry);
    cString lowerEncoding = lowerOf(encoding);
    bool isUnicode = false;
    if (lowerRegistry == cString("iso8859") && lowerEncoding == cString("1"))
        isUnicode = false;
    else if (lowerRegistry == cString("iso10646") && lowerEncoding == cString("1"))
        isUnicode = true;
    else
        return false;

    cString lowerSlant = lowerOf(slant);
    cString lowerSpacing = lowerOf(spacing);
    int32 value = 0;
    entry.xlfd = xlfd;
    entry.foundry = lowerOf(foundry);
    entry.family = lowerOf(family);
    entry.weight = fontWeightFromName(weight);
    entry.italic = (lowerSlant == cString("i") || lowerSlant == cString("o"));
    entry.fixedPitch = (lowerSpacing == cString("m") || lowerSpacing == cString("c"));
    entry.emHeight = em;
    entry.avgWidth = (fontParseDecimal(avg, value) && value > 0) ? value : 0;
    entry.resX = (fontParseDecimal(resX, value) && value > 0) ? value : 75;
    entry.resY = (fontParseDecimal(resY, value) && value > 0) ? value : 75;
    entry.charSet = RASTER_ANSI_CHARSET;
    entry.isUnicode = isUnicode;
    entry.isBuiltin = false;
    entry.cellHeight = 0;
    return true;
}

uint32 cFontCatalog::addXFontDirectory(const cString& dir)
{
    cArray<uint8> text;
    XSTL_TRY
    {
        cString path = dir + cString("/fonts.dir");
        cFileStream file(path);
        uint length = file.length();
        text.changeSize(length, (uint8)0);
        if (length != 0)
            file.pipeReadNotEos(text.getBuffer(), length);
    }
    XSTL_CATCH_ALL
    {
        return 0;     // no index: nothing to add
    }

    cArray<cFontEntry> found;
    fontParseFontsDir(text, dir, found);
    for (uint32 i = 0; i < found.getSize(); i++)
        addEntry(found[i]);
    return found.getSize();
}

uint32 cFontCatalog::addFontFile(const cString& path)
{
    // The header only: the entry needs the metrics, not the glyphs.
    cBitmapFont header;
    cFontLoader::loadFile(header, path, true);

    cFontEntry entry;
    if (!parseXlfd(header.getName(), entry))
    {
        // Not an XLFD name: the properties describe the font.
        cString family;
        header.getStringProperty(XSTL_STRING("FAMILY_NAME"), family);
        entry.xlfd = header.getName();
        entry.family = lowerOf(family);
        entry.emHeight = header.getPixelSize();
        entry.weight = header.getWeight();
        entry.italic = header.isItalic();
        entry.fixedPitch = header.isFixedPitch();
        entry.charSet = RASTER_ANSI_CHARSET;
    }
    entry.file = path;
    entry.cellHeight = header.getAscent() + header.getDescent();
    return addEntry(entry);
}

uint32 cFontCatalog::addSearchPath(const cString& path)
{
#ifdef XSTL_WINDOWS
    static const character kSeparator = XSTL_CHAR(';');
#else
    static const character kSeparator = XSTL_CHAR(':');
#endif
    uint32 total = 0;
    cString current;
    for (uint32 i = 0; i <= path.length(); i++)
    {
        if (i == path.length() || path[i] == kSeparator)
        {
            if (current.length() != 0)
                total += addXFontDirectory(current);
            current = cString("");
        }
        else
        {
            current += path[i];
        }
    }
    return total;
}

uint32 cFontCatalog::addDefaults()
{
    cString path;
    uint32 total = 0;
    if (cOS::getEnvironmentVariable("VISION_FONT_PATH", path))
        total = addSearchPath(path);
    else
        total = addSearchPath(cString(kDefaultFontPath));
    addBuiltin();
    return total;
}

const cFontEntry& cFontCatalog::getEntry(uint32 index) const
{
    if (index >= m_entries.getSize())
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    return m_entries[index];
}

bool cFontCatalog::resolveFace(const cString& faceName, cFontAlias& alias) const
{
    cString key = trimmedLowerOf(faceName);
    for (uint32 i = 0; i < sizeof(kAliasRows) / sizeof(kAliasRows[0]); i++)
    {
        if (trimmedLowerOf(cString(kAliasRows[i].name)) == key)
        {
            alias.xFamily = cString(kAliasRows[i].xFamily);
            alias.fixedPitch = kAliasRows[i].fixedPitch;
            alias.family = kAliasRows[i].family;
            alias.defaultWeight = kAliasRows[i].defaultWeight;
            alias.isOem = kAliasRows[i].isOem;
            return true;
        }
    }
    // An X family of the catalog is a face name too.
    for (uint32 i = 0; i < m_entries.getSize(); i++)
    {
        if (m_entries[i].family == key && key.length() != 0)
        {
            alias.xFamily = key;
            alias.fixedPitch = m_entries[i].fixedPitch;
            alias.family = fontFamilyBits(key);
            alias.defaultWeight = 0;
            alias.isOem = false;
            return true;
        }
    }
    return false;
}

cSmartPtr<cBitmapFont> cFontCatalog::loadStrike(uint32 index)
{
    if (index >= m_entries.getSize())
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    if (!m_strikes[index].isEmpty())
        return m_strikes[index];

    cSmartPtr<cBitmapFont> strike(new cBitmapFont());
    if (m_entries[index].isBuiltin)
    {
        visionBuiltinFont(*strike);
    }
    else
    {
        if (m_entries[index].file.length() == 0)
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
        cFontLoader::loadFile(*strike, m_entries[index].file);
    }
    m_strikes[index] = strike;
    return strike;
}

void cFontCatalog::ensureCellHeight(uint32 index)
{
    cFontEntry& entry = m_entries[index];
    if (entry.cellHeight != 0)
        return;
    if (entry.isBuiltin)
    {
        entry.cellHeight = 9;
        return;
    }
    // -1: the file cannot be read, so the entry is never a candidate again.
    entry.cellHeight = -1;
    XSTL_TRY
    {
        cBitmapFont header;
        cFontLoader::loadFile(header, entry.file, true);
        int32 height = header.getAscent() + header.getDescent();
        if (height > 0)
            entry.cellHeight = height;
    }
    XSTL_CATCH_ALL
    {
    }
}

void cFontCatalog::enumFaces(cArray<cString>& names, bool aliases) const
{
    names.changeSize(0);
    // Whether an X family is in the catalog.
    cArray<cString> families;
    for (uint32 i = 0; i < m_entries.getSize(); i++)
        families.append(m_entries[i].family);
    cArray<cString> candidates;
    for (uint32 i = 0; i < sizeof(kCanonicalFamily) / sizeof(kCanonicalFamily[0]); i++)
    {
        bool has = false;
        for (uint32 k = 0; k < families.getSize(); k++)
            has = has || (families[k] == cString(kCanonicalFamily[i]));
        if (has)
            candidates.append(cString(kCanonicalName[i]));
    }
    if (aliases)
    {
        bool helvetica = false, fixed = false;
        for (uint32 k = 0; k < families.getSize(); k++)
        {
            helvetica = helvetica || (families[k] == cString("helvetica"));
            fixed = fixed || (families[k] == cString("fixed"));
        }
        if (helvetica)
        {
            candidates.append(cString("MS Sans Serif"));
            candidates.append(cString("System"));
        }
        if (fixed)
            candidates.append(cString("Terminal"));
    }

    // Sorted by name, case-insensitive (insertion sort: the list is short).
    for (uint32 i = 0; i < candidates.getSize(); i++)
    {
        cString item = candidates[i];
        uint32 j = names.getSize();
        names.append(item);
        while (j > 0 && lowerOf(names[j - 1]) > lowerOf(item))
        {
            names[j] = names[j - 1];
            j--;
        }
        names[j] = item;
    }
}
