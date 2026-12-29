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
 * fontPcf.cpp
 *
 * The PCF reader of cFontLoader: the
 * table of contents, the properties, the metrics, the bitmaps (normalized to
 * MSB-first rows with the one formula of the document) and the encodings.
 * Every table is read through bounds-checked accessors relative to the table
 * start, so a corrupt offset or count throws EXCEPTION_FORMAT_ERROR.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontLoader.h"
#include "Vision/font/internal/fontInternal.h"

// Table types (PCF_*) and format bits used by the reader.
static const uint32 kTableProperties = 1;
static const uint32 kTableMetrics = 4;
static const uint32 kTableBitmaps = 8;
static const uint32 kTableEncodings = 32;
static const uint32 kFormatByteMask = 4;
static const uint32 kFormatBitMask = 8;
static const uint32 kFormatCompressed = 0x100;

// One table of the file: its format word and its bytes.
struct pcfTable
{
    bool found;
    uint32 format;
    const uint8* data;
    uint32 size;
};

// One metric record (already decoded from the compressed or the plain form).
struct pcfMetric
{
    int32 lsb;
    int32 rsb;
    int32 width;
    int32 ascent;
    int32 descent;
};

static void fail()
{
    XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
}

static uint32 readLe32(const uint8* p)
{
    return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24);
}

// Bounds-checked reads relative to the start of a table.
static uint8 rd8(const pcfTable& t, uint64 at)
{
    if (at + 1 > t.size)
        fail();
    return t.data[at];
}

static uint32 rd16(const pcfTable& t, uint64 at, bool big)
{
    if (at + 2 > t.size)
        fail();
    const uint8* p = t.data + at;
    return big ? (((uint32)p[0] << 8) | p[1]) : (((uint32)p[1] << 8) | p[0]);
}

static uint32 rd32(const pcfTable& t, uint64 at, bool big)
{
    if (at + 4 > t.size)
        fail();
    const uint8* p = t.data + at;
    return big ? (((uint32)p[0] << 24) | ((uint32)p[1] << 16) | ((uint32)p[2] << 8) | p[3])
               : readLe32(p);
}

// A NUL terminated string of the string area of a properties table.
static cString stringAt(const pcfTable& t, uint64 base, uint32 strSize, uint32 offset)
{
    if (offset >= strSize)
        fail();
    cString text;
    uint64 at = base + offset;
    uint64 end = base + strSize;
    while (true)
    {
        if (at >= end || at >= t.size)
            fail();
        uint8 ch = t.data[at];
        if (ch == 0)
            break;
        text += (character)ch;
        at++;
    }
    return text;
}

// Properties: nprops, the packed 9 byte entries, padding to 4 bytes, the string area.
static void readProperties(cBitmapFont& out, const pcfTable& t)
{
    bool big = (t.format & kFormatByteMask) != 0;
    uint32 count = rd32(t, 4, big);
    uint64 entriesEnd = 8 + 9 * (uint64)count;
    if (entriesEnd > t.size)
        fail();
    uint64 sizeAt = (entriesEnd + 3) & ~(uint64)3;
    uint32 strSize = rd32(t, sizeAt, big);
    uint64 base = sizeAt + 4;
    if (base + strSize > t.size)
        fail();
    for (uint32 i = 0; i < count; i++)
    {
        uint64 entry = 8 + 9 * (uint64)i;
        cString name = stringAt(t, base, strSize, rd32(t, entry, big));
        bool isString = rd8(t, entry + 4) != 0;
        uint32 value = rd32(t, entry + 5, big);
        if (isString)
        {
            cString text = stringAt(t, base, strSize, value);
            out.setStringProperty(name, text);
            if (name == cString("FONT"))
                out.setName(text);
        }
        else
        {
            out.setIntProperty(name, (int32)value);
        }
    }
}

// Metrics: compressed (5 bytes per glyph, biased by 0x80) or plain (12 bytes).
static void readMetrics(cArray<pcfMetric>& metrics, const pcfTable& t)
{
    bool big = (t.format & kFormatByteMask) != 0;
    bool compressed = (t.format & kFormatCompressed) != 0;
    metrics.changeSize(0);
    if (compressed)
    {
        int32 count = (int16)rd16(t, 4, big);
        if (count < 0)
            fail();
        for (int32 i = 0; i < count; i++)
        {
            uint64 at = 6 + 5 * (uint64)i;
            pcfMetric m;
            m.lsb = (int32)rd8(t, at) - 0x80;
            m.rsb = (int32)rd8(t, at + 1) - 0x80;
            m.width = (int32)rd8(t, at + 2) - 0x80;
            m.ascent = (int32)rd8(t, at + 3) - 0x80;
            m.descent = (int32)rd8(t, at + 4) - 0x80;
            metrics.append(m);
        }
    }
    else
    {
        uint32 count = rd32(t, 4, big);
        for (uint32 i = 0; i < count; i++)
        {
            uint64 at = 8 + 12 * (uint64)i;
            pcfMetric m;
            m.lsb = (int16)rd16(t, at, big);
            m.rsb = (int16)rd16(t, at + 2, big);
            m.width = (int16)rd16(t, at + 4, big);
            m.ascent = (int16)rd16(t, at + 6, big);
            m.descent = (int16)rd16(t, at + 8, big);
            metrics.append(m);
        }
    }
}

// The bitmap of one glyph, normalized to MSB-first rows.
static void decodeGlyph(const pcfTable& bitmaps, uint32 dataStart, uint32 dataSize,
                        uint32 offset, const pcfMetric& m, cArray<uint8>& bits)
{
    bool big = (bitmaps.format & kFormatByteMask) != 0;
    bool msbFirst = (bitmaps.format & kFormatBitMask) != 0;
    uint32 padBytes = (uint32)1 << (bitmaps.format & 3);
    uint32 unitBytes = (uint32)1 << ((bitmaps.format >> 4) & 3);
    uint32 unitBits = unitBytes * 8;
    int32 width = m.rsb - m.lsb;
    int32 height = m.ascent + m.descent;
    if (width < 0 || height < 0 || width > 1024 || height > 1024)
        fail();
    uint32 rowBytes = (uint32)((width + 7) / 8);
    uint32 padded = (uint32)((width + 8 * padBytes - 1) / (8 * padBytes)) * padBytes;
    if ((uint64)offset + (uint64)height * padded > dataSize)
        fail();
    // The buffer is reused between glyphs: clear the rows that are OR-ed below.
    bits.changeSize(rowBytes * (uint32)height, (uint8)0);
    for (uint32 i = 0; i < bits.getSize(); i++)
        bits[i] = 0;
    for (int32 row = 0; row < height; row++)
    {
        uint64 rowAt = dataStart + offset + (uint64)row * padded;
        for (int32 p = 0; p < width; p++)
        {
            uint32 unit = (uint32)p / unitBits;
            uint32 bit = (uint32)p % unitBits;
            uint64 unitAt = unit * (uint64)unitBytes;
            if (unitAt + unitBytes > padded)
                fail();
            uint64 value = 0;
            for (uint32 b = 0; b < unitBytes; b++)
            {
                // Big-endian unit bytes in order, little-endian in reverse.
                uint64 byte = rd8(bitmaps, rowAt + unitAt + (big ? b : (unitBytes - 1 - b)));
                value = (value << 8) | byte;
            }
            uint32 shift = msbFirst ? (unitBits - 1 - bit) : bit;
            if ((value >> shift) & 1)
                bits[(uint32)row * rowBytes + (uint32)p / 8] |= (uint8)(0x80 >> (p % 8));
        }
    }
}

// The entries of the encodings table: every encoded code maps to a glyph index.
static void readEncodings(cBitmapFont& out, const pcfTable& enc, const pcfTable& bitmaps,
                          const cArray<pcfMetric>& metrics, uint32 glyphCount,
                          uint32 dataStart, uint32 dataSize)
{
    bool big = (enc.format & kFormatByteMask) != 0;
    uint32 minByte2 = rd16(enc, 4, big);
    uint32 maxByte2 = rd16(enc, 6, big);
    uint32 minByte1 = rd16(enc, 8, big);
    uint32 maxByte1 = rd16(enc, 10, big);
    uint32 defaultChar = rd16(enc, 12, big);
    if (maxByte2 < minByte2 || maxByte1 < minByte1 || maxByte2 > 255 || maxByte1 > 255)
        fail();
    uint32 cols = maxByte2 - minByte2 + 1;
    uint32 rows = maxByte1 - minByte1 + 1;
    if ((uint64)rows * cols * 2 + 14 > enc.size)
        fail();
    int32 unused;
    if (!out.getIntProperty(XSTL_STRING("DEFAULT_CHAR"), unused))
        out.setIntProperty(XSTL_STRING("DEFAULT_CHAR"), (int32)defaultChar);

    cArray<uint8> bits;
    for (uint32 r = 0; r < rows; r++)
    {
        for (uint32 c = 0; c < cols; c++)
        {
            uint32 index = rd16(enc, 14 + 2 * ((uint64)r * cols + c), big);
            if (index == 0xFFFF)
                continue;
            if (index >= glyphCount)
                fail();
            uint32 code = (minByte1 + r) * 256 + (minByte2 + c);
            bool bitmapBig = (bitmaps.format & kFormatByteMask) != 0;
            uint32 glyphOffset = rd32(bitmaps, 8 + 4 * (uint64)index, bitmapBig);
            const pcfMetric& m = metrics[index];
            decodeGlyph(bitmaps, dataStart, dataSize, glyphOffset, m, bits);
            out.addGlyph(code, m.width, m.rsb - m.lsb, m.ascent + m.descent, m.lsb, -m.descent,
                         bits.getSize() ? bits.getBuffer() : NULL);
        }
    }
}

// The bitmaps table header: glyph count, offsets, sizes; returns the data start.
static uint32 bitmapDataStart(const pcfTable& bitmaps, uint32& glyphCount, uint32& dataSize)
{
    bool big = (bitmaps.format & kFormatByteMask) != 0;
    glyphCount = rd32(bitmaps, 4, big);
    uint64 sizesAt = 8 + 4 * (uint64)glyphCount;
    uint32 padLog = bitmaps.format & 3;
    dataSize = rd32(bitmaps, sizesAt + 4 * padLog, big);
    uint64 start = sizesAt + 16;
    if (start + dataSize > bitmaps.size)
        fail();
    return (uint32)start;
}

// Header only: FONT_ASCENT / FONT_DESCENT from the metrics when the properties lack them.
static void fillVerticalMetrics(cBitmapFont& out, const cArray<pcfMetric>& metrics)
{
    int32 ascent = 0;
    int32 descent = 0;
    for (uint32 i = 0; i < metrics.getSize(); i++)
    {
        if (metrics[i].ascent > ascent)
            ascent = metrics[i].ascent;
        if (metrics[i].descent > descent)
            descent = metrics[i].descent;
    }
    int32 value;
    if (!out.getIntProperty(XSTL_STRING("FONT_ASCENT"), value))
        out.setIntProperty(XSTL_STRING("FONT_ASCENT"), ascent);
    if (!out.getIntProperty(XSTL_STRING("FONT_DESCENT"), value))
        out.setIntProperty(XSTL_STRING("FONT_DESCENT"), descent);
}

void cFontLoader::loadPcf(cBitmapFont& out, const uint8* data, uint32 size, bool headerOnly)
{
    out.clear();
    if (size < 8 || data[0] != 1 || data[1] != 'f' || data[2] != 'c' || data[3] != 'p')
        fail();
    uint32 count = readLe32(data + 4);
    if (count < 1 || count > 64 || 8 + 16 * (uint64)count > size)
        fail();

    pcfTable tables[4];
    for (uint32 i = 0; i < 4; i++)
        tables[i].found = false;
    uint32 types[4] = { kTableProperties, kTableMetrics, kTableBitmaps, kTableEncodings };
    for (uint32 i = 0; i < count; i++)
    {
        const uint8* entry = data + 8 + 16 * (uint64)i;
        uint32 type = readLe32(entry);
        uint32 tableSize = readLe32(entry + 8);
        uint32 offset = readLe32(entry + 12);
        // Only the four tables that are read are checked; the others are skipped whole
        // (a real font may carry an ignored table that runs past the end of the file).
        for (uint32 k = 0; k < 4; k++)
        {
            if (type != types[k] || tables[k].found)
                continue;
            if ((uint64)offset + tableSize > size || tableSize < 4)
                fail();
            // The format word is the first int32 of the table itself.
            tables[k].found = true;
            tables[k].format = readLe32(data + offset);
            tables[k].data = data + offset;
            tables[k].size = tableSize;
        }
    }
    const pcfTable& props = tables[0];
    const pcfTable& metricsTable = tables[1];
    const pcfTable& bitmaps = tables[2];
    const pcfTable& encodings = tables[3];

    if (props.found)
        readProperties(out, props);

    cArray<pcfMetric> metrics;
    if (headerOnly)
    {
        if (metricsTable.found)
        {
            readMetrics(metrics, metricsTable);
            fillVerticalMetrics(out, metrics);
        }
        out.finish();
        return;
    }

    if (!metricsTable.found || !bitmaps.found || !encodings.found)
        fail();
    readMetrics(metrics, metricsTable);
    uint32 glyphCount = 0;
    uint32 dataSize = 0;
    uint32 dataStart = bitmapDataStart(bitmaps, glyphCount, dataSize);
    if (glyphCount != metrics.getSize())
        fail();
    readEncodings(out, encodings, bitmaps, metrics, glyphCount, dataStart, dataSize);
    out.finish();
}
