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
 * fontMatch.cpp
 *
 * cFontCatalog matching and enumeration:
 * CreateFontIndirect's choice of the entry (face or family, then the
 * size rule of the raster fonts, then weight and slant, then the synthetic
 * bits), the realization of the chosen strike, and EnumFontFamilies' sizes.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontCatalog.h"
#include "Vision/font/internal/fontInternal.h"

// A weight class of the request or the entry: bold from 600.
static bool boldOf(int32 weight)
{
    return cFontCatalog::isBoldWeight(weight);
}

static int32 absDiff(int32 a, int32 b)
{
    return (a > b) ? a - b : b - a;
}

// Lexicographic order of the choice tuple (weightMismatch, slantMismatch, |resX - 96|,
// isUnicode, index): true when (a) is better than (b).
static bool betterChoice(const uint32* a, const uint32* b)
{
    for (uint32 i = 0; i < 5; i++)
    {
        if (a[i] != b[i])
            return a[i] < b[i];
    }
    return false;
}

bool cFontCatalog::match(const cFontLogFont& request, cFontMatch& result)
{
    if (m_entries.getSize() == 0)
        return false;

    // 1. The family the request asks for.
    cString trimmed = request.lfFaceName;
    trimmed.trim();
    cString wanted;
    cFontAlias alias;
    bool isAlias = false;
    bool exactFamily = false;
    for (uint32 i = 0; i < m_entries.getSize() && trimmed.length() != 0; i++)
    {
        if (m_entries[i].family == trimmed)     // an X family name keeps its own meaning
        {
            exactFamily = true;
            wanted = trimmed;
            break;
        }
    }
    if (!exactFamily && resolveFace(trimmed, alias))
    {
        isAlias = true;
        wanted = alias.xFamily;
    }
    else if (!exactFamily)
    {
        uint32 family = request.lfPitchAndFamily & RASTER_FF_MASK;
        if (family == RASTER_FF_ROMAN)
            wanted = cString("times");
        else if (family == RASTER_FF_SWISS)
            wanted = cString("helvetica");
        else if (family == RASTER_FF_MODERN)
            wanted = cString("courier");
        else if ((request.lfPitchAndFamily & 3) == RASTER_FIXED_PITCH)
            wanted = cString("fixed");
        else
            wanted = cString("helvetica");
    }
    bool fixedWish = isAlias ? alias.fixedPitch
                             : (wanted == cString("courier") || wanted == cString("fixed"));
    bool reqBold = (request.lfWeight >= 600) ||
                   (request.lfWeight == 0 && isAlias && alias.defaultWeight >= 600);
    bool reqItalic = request.lfItalic;

    // The family itself, else the fallback chain (the other pitch class and
    // then the built-in font). The header of every candidate is read when needed.
    static const char* const kProportional[] = { "helvetica", "times", "fixed", "courier", "vision-builtin" };
    static const char* const kFixed[] = { "fixed", "courier", "helvetica", "times", "vision-builtin" };
    static const uint32 kChainCount = 5;
    cString chosenFamily;
    bool found = false;
    for (uint32 k = 0; k <= kChainCount && !found; k++)
    {
        cString family = (k == 0) ? wanted : cString(fixedWish ? kFixed[k - 1] : kProportional[k - 1]);
        if (k > 0 && family == wanted)
            continue;
        for (uint32 i = 0; i < m_entries.getSize(); i++)
        {
            if (m_entries[i].family == family)
            {
                ensureCellHeight(i);
                if (m_entries[i].cellHeight > 0)
                    found = true;
            }
        }
        if (found)
            chosenFamily = family;
    }
    if (!found)
    {
        // No family of the chain is usable: any readable entry will do.
        for (uint32 i = 0; i < m_entries.getSize() && !found; i++)
        {
            ensureCellHeight(i);
            if (m_entries[i].cellHeight > 0)
            {
                found = true;
                chosenFamily = m_entries[i].family;
            }
        }
    }
    if (!found)
        return false;

    // 2. The size: the largest key <= target, else the smallest key > target.
    bool byCell = request.lfHeight > 0;
    int32 target = byCell ? request.lfHeight : (request.lfHeight < 0 ? -request.lfHeight : 12);
    bool haveBelow = false, haveAbove = false;
    int32 below = 0, above = 0;
    for (uint32 i = 0; i < m_entries.getSize(); i++)
    {
        const cFontEntry& e = m_entries[i];
        if (e.family != chosenFamily || e.cellHeight <= 0)
            continue;
        int32 key = byCell ? e.cellHeight : e.emHeight;
        if (key <= target)
        {
            if (!haveBelow || key > below)
                below = key;
            haveBelow = true;
        }
        else
        {
            if (!haveAbove || key < above)
                above = key;
            haveAbove = true;
        }
    }
    int32 chosenKey = haveBelow ? below : above;

    // 3. Within the size group, the best weight, slant, resolution and charset.
    uint32 best = 0;
    uint32 bestTuple[5] = { 0, 0, 0, 0, 0 };
    bool haveBest = false;
    for (uint32 i = 0; i < m_entries.getSize(); i++)
    {
        const cFontEntry& e = m_entries[i];
        if (e.family != chosenFamily || e.cellHeight <= 0)
            continue;
        if ((byCell ? e.cellHeight : e.emHeight) != chosenKey)
            continue;
        uint32 tuple[5];
        tuple[0] = (boldOf(e.weight) != reqBold) ? 1 : 0;
        tuple[1] = (e.italic != reqItalic) ? 1 : 0;
        tuple[2] = (uint32)absDiff(e.resX, 96);
        tuple[3] = e.isUnicode ? 1 : 0;
        tuple[4] = i;
        if (!haveBest || betterChoice(tuple, bestTuple))
        {
            haveBest = true;
            best = i;
            for (uint32 k = 0; k < 5; k++)
                bestTuple[k] = tuple[k];
        }
    }
    if (!haveBest)
        return false;

    // 4. The synthetic styles that the chosen entry lacks, and the names.
    const cFontEntry& chosen = m_entries[best];
    uint32 synth = RASTER_SYNTH_NONE;
    if (reqBold && !boldOf(chosen.weight))
        synth |= RASTER_SYNTH_BOLD;
    if (reqItalic && !chosen.italic)
        synth |= RASTER_SYNTH_ITALIC;
    if (request.lfUnderline)
        synth |= RASTER_SYNTH_UNDERLINE;
    if (request.lfStrikeOut)
        synth |= RASTER_SYNTH_STRIKEOUT;

    result.entryIndex = best;
    result.synth = synth;
    result.family = fontFamilyBits(chosenFamily);
    if (isAlias && chosenFamily == alias.xFamily)
        result.faceName = fontAliasSpelling(trimmed);
    else
        result.faceName = fontCanonicalName(chosenFamily);
    if (result.faceName.length() == 0)
        result.faceName = chosenFamily;
    return true;
}

// round(a / b) for positive values, halves up.
static int32 roundedRatio(int64 a, int64 b)
{
    return (int32)((2 * a + b) / (2 * b));
}

int32 cFontCatalog::integerScaleFactor(const cFontLogFont& request, const cBitmapFont& strike)
{
    int64 k = 1;
    if (request.lfHeight > 0)
    {
        int32 cell = strike.getAscent() + strike.getDescent();
        if (cell > 0)
            k = roundedRatio(request.lfHeight, cell);
    }
    else if (request.lfHeight < 0)
    {
        int32 em = strike.getPixelSize();
        if (em > 0)
            k = roundedRatio(-(int64)request.lfHeight, em);
    }
    return (k < 1) ? 1 : (int32)k;
}

cSmartPtr<cRasterFont> cFontCatalog::createFont(const cFontLogFont& request)
{
    cSmartPtr<cRasterFont> none;
    cFontMatch result;
    // A file that fails to load is marked bad and the match is run again.
    for (uint32 attempt = 0; attempt <= m_entries.getSize(); attempt++)
    {
        if (!match(request, result))
            return none;
        cSmartPtr<cBitmapFont> strike;
        XSTL_TRY
        {
            strike = loadStrike(result.entryIndex);
        }
        XSTL_CATCH_ALL
        {
            m_entries[result.entryIndex].cellHeight = -1;
            continue;
        }
        if (m_integerScaling)
        {
            int32 k = integerScaleFactor(request, *strike);
            if (k > 1)
            {
                cSmartPtr<cBitmapFont> scaled(new cBitmapFont());
                scaled->setScaled(*strike, k);
                strike = scaled;
            }
        }
        cFontAlias alias;
        uint8 charSet = RASTER_ANSI_CHARSET;
        cString trimmed = request.lfFaceName;
        trimmed.trim();
        if (resolveFace(trimmed, alias) && alias.isOem)
            charSet = RASTER_OEM_CHARSET;
        return cRasterFont::create(strike, result.synth, result.faceName, result.family, charSet);
    }
    return none;
}

void cFontCatalog::enumFonts(const cString& faceName, cArray<cFontEnumItem>& items)
{
    items.changeSize(0);
    cString trimmed = faceName;
    trimmed.trim();

    // The families and their names: one face, or every face sorted by name.
    cArray<cString> families;
    cArray<cString> names;
    if (trimmed.length() != 0)
    {
        cFontAlias alias;
        cString family;
        if (resolveFace(trimmed, alias))
            family = alias.xFamily;
        else if (trimmed == cString("Vision Builtin"))
            family = cString("vision-builtin");
        else
            return;
        families.append(family);
        cString spelled = fontAliasSpelling(trimmed);
        names.append(spelled.length() != 0 ? spelled : fontCanonicalName(family));
    }
    else
    {
        static const char* const kFaces[] = { "helvetica", "times", "courier", "fixed", "vision-builtin" };
        for (uint32 k = 0; k < sizeof(kFaces) / sizeof(kFaces[0]); k++)
        {
            cString family(kFaces[k]);
            bool present = false;
            for (uint32 i = 0; i < m_entries.getSize() && !present; i++)
                present = (m_entries[i].family == family);
            if (present)
            {
                families.append(family);
                names.append(fontCanonicalName(family));
            }
        }
        // Sort the faces by name (insertion sort on the lower-case names).
        for (uint32 i = 1; i < names.getSize(); i++)
        {
            uint32 j = i;
            while (j > 0)
            {
                cString left = names[j - 1];
                left.makeLower();
                cString right = names[j];
                right.makeLower();
                if (!(right < left))
                    break;
                cString tmpName = names[j];
                names[j] = names[j - 1];
                names[j - 1] = tmpName;
                cString tmpFamily = families[j];
                families[j] = families[j - 1];
                families[j - 1] = tmpFamily;
                j--;
            }
        }
    }

    // One item per distinct (cell height, weight, italic) of each family, in that order.
    for (uint32 f = 0; f < families.getSize(); f++)
    {
        uint32 first = items.getSize();
        for (uint32 i = 0; i < m_entries.getSize(); i++)
        {
            if (m_entries[i].family != families[f])
                continue;
            ensureCellHeight(i);
            const cFontEntry& e = m_entries[i];
            if (e.cellHeight <= 0)
                continue;

            // Position of the new item: keep the list sorted, skip duplicates.
            uint32 pos = first;
            bool duplicate = false;
            while (pos < items.getSize())
            {
                const cFontEnumItem& other = items[pos];
                if (other.logFont.lfHeight == e.cellHeight && (int32)other.logFont.lfWeight == e.weight &&
                    other.logFont.lfItalic == e.italic)
                {
                    duplicate = true;
                    break;
                }
                if (other.logFont.lfHeight > e.cellHeight ||
                    (other.logFont.lfHeight == e.cellHeight && (int32)other.logFont.lfWeight > e.weight) ||
                    (other.logFont.lfHeight == e.cellHeight && (int32)other.logFont.lfWeight == e.weight &&
                     other.logFont.lfItalic && !e.italic))
                    break;
                pos++;
            }
            if (duplicate)
                continue;

            cFontEnumItem item;
            item.logFont.lfHeight = e.cellHeight;
            item.logFont.lfWeight = (uint32)e.weight;
            item.logFont.lfItalic = e.italic;
            item.logFont.lfCharSet = RASTER_ANSI_CHARSET;
            item.logFont.lfPitchAndFamily = (uint8)(fontFamilyBits(families[f]) |
                                                    (e.fixedPitch ? RASTER_FIXED_PITCH : RASTER_VARIABLE_PITCH));
            item.logFont.lfFaceName = names[f];
            item.metrics.tmHeight = e.cellHeight;
            item.metrics.tmWeight = e.weight;
            item.metrics.tmItalic = e.italic;
            item.metrics.tmDigitizedAspectX = e.resX;
            item.metrics.tmDigitizedAspectY = e.resY;
            item.metrics.tmPitchAndFamily = (uint8)(fontFamilyBits(families[f]) | (e.fixedPitch ? 0 : RASTER_TMPF_FIXED_PITCH));
            item.metrics.tmCharSet = RASTER_ANSI_CHARSET;
            items.insert(pos, item);
        }
    }
}
