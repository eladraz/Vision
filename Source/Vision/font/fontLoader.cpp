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
 * fontLoader.cpp
 *
 * cFontLoader: format detection, the dispatch to the BDF, PCF and gzip
 * readers, and the file overload. This file holds the BDF reader; the PCF reader is in fontPcf.cpp and gzip in
 * fontInflate.cpp.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontLoader.h"
#include "xStl/stream/fileStream.h"
#include "Vision/font/internal/fontInternal.h"

// One line of the input, without its line terminator.
struct bdfLine
{
    const uint8* p;
    uint32 n;
};

// One blank-separated word of a line.
struct bdfWord
{
    const uint8* p;
    uint32 n;
};

static bool isBlank(uint8 ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r';
}

// Line reader: '\n' or '\r\n' terminated lines.
class bdfText
{
public:
    bdfText(const uint8* data, uint32 size) : m_p(data), m_end(data + size) {}

    bool next(bdfLine& line)
    {
        if (m_p >= m_end)
            return false;
        const uint8* start = m_p;
        while (m_p < m_end && *m_p != '\n')
            m_p++;
        uint32 n = (uint32)(m_p - start);
        if (m_p < m_end)
            m_p++;
        if (n > 0 && start[n - 1] == '\r')
            n--;
        line.p = start;
        line.n = n;
        return true;
    }

private:
    const uint8* m_p;
    const uint8* m_end;
};

// Split a line into words; returns the number of words (only 'max' are stored).
static uint32 splitWords(const bdfLine& line, bdfWord* words, uint32 max)
{
    uint32 count = 0;
    uint32 i = 0;
    while (i < line.n)
    {
        while (i < line.n && isBlank(line.p[i]))
            i++;
        if (i >= line.n)
            break;
        uint32 start = i;
        while (i < line.n && !isBlank(line.p[i]))
            i++;
        if (count < max)
        {
            words[count].p = line.p + start;
            words[count].n = i - start;
        }
        count++;
    }
    return count;
}

// Keyword comparison (upper case keywords, no libc).
static bool wordIs(const bdfWord& word, const char* keyword)
{
    uint32 i = 0;
    while (keyword[i] != '\0')
    {
        if (i >= word.n || word.p[i] != (uint8)keyword[i])
            return false;
        i++;
    }
    return i == word.n;
}

// Signed decimal word; false if it is not a number or is out of range.
static bool wordInt(const bdfWord& word, int32& value)
{
    uint32 i = 0;
    bool negative = false;
    if (word.n > 0 && word.p[0] == '-')
    {
        negative = true;
        i = 1;
    }
    if (i >= word.n || word.n - i > 9)
        return false;
    int32 result = 0;
    for (; i < word.n; i++)
    {
        if (word.p[i] < '0' || word.p[i] > '9')
            return false;
        result = result * 10 + (int32)(word.p[i] - '0');
    }
    value = negative ? -result : result;
    return true;
}

static int32 hexValue(uint8 ch)
{
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

// A cString of raw bytes (one character per byte).
static cString textOf(const uint8* p, uint32 n)
{
    cString text;
    for (uint32 i = 0; i < n; i++)
        text += (character)p[i];
    return text;
}

// The rest of a line after 'word', with the blanks around it removed.
static cString restOf(const bdfLine& line, const bdfWord& word)
{
    const uint8* p = word.p + word.n;
    const uint8* end = line.p + line.n;
    while (p < end && isBlank(*p))
        p++;
    while (end > p && isBlank(end[-1]))
        end--;
    return textOf(p, (uint32)(end - p));
}

// Properties: "NAME value" lines until ENDPROPERTIES.
static void readProperties(bdfText& text, cBitmapFont& out)
{
    bdfLine line;
    bdfWord words[2];
    while (true)
    {
        if (!text.next(line))
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
        uint32 count = splitWords(line, words, 2);
        if (count == 0)
            continue;
        if (wordIs(words[0], "ENDPROPERTIES"))
            return;
        if (count < 2)
            continue;
        cString name = textOf(words[0].p, words[0].n);
        cString value = restOf(line, words[0]);
        if (value.length() >= 2 && value[0] == XSTL_CHAR('"'))
        {
            // A quoted string; "" inside stands for one quote.
            cString unquoted;
            uint32 len = value.length();
            for (uint32 i = 1; i < len; i++)
            {
                character ch = value[i];
                if (ch == XSTL_CHAR('"'))
                {
                    if (i + 1 < len && value[i + 1] == XSTL_CHAR('"'))
                    {
                        unquoted += ch;
                        i++;
                        continue;
                    }
                    break;
                }
                unquoted += ch;
            }
            out.setStringProperty(name, unquoted);
        }
        else
        {
            int32 number;
            if (wordInt(words[1], number))
                out.setIntProperty(name, number);
        }
    }
}

// One glyph: from STARTCHAR (already read) to ENDCHAR.
static void readGlyph(bdfText& text, cBitmapFont& out)
{
    bool haveEncoding = false, haveWidth = false, haveBox = false;
    int32 encoding = -1, dwidth = 0, bw = 0, bh = 0, bx = 0, by = 0;
    bool haveBitmap = false;
    cArray<uint8> bits;
    bdfLine line;
    bdfWord words[6];
    while (true)
    {
        if (!text.next(line))
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
        uint32 count = splitWords(line, words, 6);
        if (count == 0)
            continue;
        if (wordIs(words[0], "ENDCHAR"))
            break;
        if (wordIs(words[0], "ENCODING"))
        {
            if (count < 2 || !wordInt(words[1], encoding))
                XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            haveEncoding = true;
        }
        else if (wordIs(words[0], "DWIDTH"))
        {
            if (count < 3 || !wordInt(words[1], dwidth))
                XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            haveWidth = true;
        }
        else if (wordIs(words[0], "BBX"))
        {
            if (count < 5 || !wordInt(words[1], bw) || !wordInt(words[2], bh) ||
                !wordInt(words[3], bx) || !wordInt(words[4], by))
                XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            if (bw < 0 || bh < 0 || bw > 1024 || bh > 1024)
                XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            haveBox = true;
        }
        else if (wordIs(words[0], "BITMAP"))
        {
            if (!haveBox || haveBitmap)
                XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            haveBitmap = true;
            uint32 rowBytes = (uint32)((bw + 7) / 8);
            for (int32 row = 0; row < bh; row++)
            {
                if (!text.next(line))
                    XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
                count = splitWords(line, words, 6);
                uint32 digits = 2 * rowBytes;
                if (digits == 0 && count == 0)
                    continue;
                if (count != 1 || words[0].n != digits)
                    XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
                for (uint32 i = 0; i < rowBytes; i++)
                {
                    int32 high = hexValue(words[0].p[2 * i]);
                    int32 low = hexValue(words[0].p[2 * i + 1]);
                    if (high < 0 || low < 0)
                        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
                    bits.append((uint8)((high << 4) | low));
                }
            }
        }
        // SWIDTH and any other keyword are ignored.
    }
    if (!haveEncoding || !haveWidth || !haveBox || (bh > 0 && !haveBitmap))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if (encoding < 0)
        return;     // unencoded glyph: skipped
    out.addGlyph((uint32)encoding, dwidth, bw, bh, bx, by,
                 bits.getSize() ? bits.getBuffer() : NULL);
}

// The BDF reader; 'headerOnly' stops at the first glyph.
static void parseBdf(cBitmapFont& out, const uint8* data, uint32 size, bool headerOnly)
{
    out.clear();
    bdfText text(data, size);
    bdfLine line;
    bdfWord words[6];
    bool started = false;
    bool ended = false;
    while (text.next(line))
    {
        uint32 count = splitWords(line, words, 6);
        if (count == 0)
            continue;
        if (!started)
        {
            if (!wordIs(words[0], "STARTFONT"))
                XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            started = true;
        }
        else if (wordIs(words[0], "FONT"))
        {
            out.setName(restOf(line, words[0]));
        }
        else if (wordIs(words[0], "FONTBOUNDINGBOX"))
        {
            int32 w, h, x, y;
            if (count < 5 || !wordInt(words[1], w) || !wordInt(words[2], h) ||
                !wordInt(words[3], x) || !wordInt(words[4], y))
                XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            out.setBoundingBox(w, h, x, y);
        }
        else if (wordIs(words[0], "STARTPROPERTIES"))
        {
            readProperties(text, out);
        }
        else if (wordIs(words[0], "CHARS") || wordIs(words[0], "STARTCHAR"))
        {
            if (headerOnly)
                break;
            if (wordIs(words[0], "STARTCHAR"))
                readGlyph(text, out);
        }
        else if (wordIs(words[0], "ENDFONT"))
        {
            ended = true;
            break;
        }
    }
    if (!started)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if (!headerOnly && (!ended || out.getGlyphCount() == 0))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if (out.getName().length() == 0)
    {
        cString name;
        if (out.getStringProperty(XSTL_STRING("FONT"), name))
            out.setName(name);
    }
    out.finish();
}

cFontLoader::Format cFontLoader::detect(const uint8* data, uint32 size)
{
    if (size >= 9 && data[0] == 'S' && data[1] == 'T' && data[2] == 'A' && data[3] == 'R' &&
        data[4] == 'T' && data[5] == 'F' && data[6] == 'O' && data[7] == 'N' && data[8] == 'T')
        return FORMAT_BDF;
    if (size >= 4 && data[0] == 1 && data[1] == 'f' && data[2] == 'c' && data[3] == 'p')
        return FORMAT_PCF;
    if (size >= 2 && data[0] == 0x1F && data[1] == 0x8B)
        return FORMAT_GZIP;
    return FORMAT_UNKNOWN;
}

void cFontLoader::load(cBitmapFont& out, const uint8* data, uint32 size, bool headerOnly)
{
    switch (detect(data, size))
    {
    case FORMAT_BDF:
        loadBdf(out, data, size, headerOnly);
        return;
    case FORMAT_PCF:
        loadPcf(out, data, size, headerOnly);
        return;
    case FORMAT_GZIP:
        {
            cArray<uint8> inflated;
            gunzip(inflated, data, size);
            // One level of gzip only.
            Format inner = detect(inflated.getBuffer(), inflated.getSize());
            if (inner == FORMAT_GZIP || inner == FORMAT_UNKNOWN)
                XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            load(out, inflated.getBuffer(), inflated.getSize(), headerOnly);
        }
        return;
    default:
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
}

void cFontLoader::loadFile(cBitmapFont& out, const cString& path, bool headerOnly)
{
    cFileStream file(path);
    uint length = file.length();
    cArray<uint8> bytes;
    bytes.changeSize(length, (uint8)0);
    if (length != 0)
        file.pipeReadNotEos(bytes.getBuffer(), length);
    load(out, bytes.getBuffer(), bytes.getSize(), headerOnly);
}

void cFontLoader::loadBdf(cBitmapFont& out, const uint8* data, uint32 size, bool headerOnly)
{
    parseBdf(out, data, size, headerOnly);
}
