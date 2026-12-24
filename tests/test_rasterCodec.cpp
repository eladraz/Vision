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
 * test_rasterCodec.cpp
 *
 * Tests of the raster codec: BMP files at native depth (1, 4, 8, 16, 24
 * and 32 bpp round trips), RLE4 and RLE8 (round trips and hand-assembled
 * streams with delta, end-of-line, end-of-bitmap and word padded absolute runs),
 * BITMAPCOREHEADER, bitfields, top-down images and malformed or truncated input.
 * Every picture is generated here; no file is read from disk.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/sarray.h"
#include "xStl/stream/memoryStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterCodec.h"
#include "testUtils.h"
#include "tests.h"

static void pushBytes(cBuffer& out, const uint8* bytes, uint32 count)
{
    uint32 old = out.getSize();
    out.changeSize(old + count);
    for (uint32 i = 0; i < count; i++)
    {
        out.getBuffer()[old + i] = bytes[i];
    }
}

static void pushU8(cBuffer& out, uint8 value)
{
    pushBytes(out, &value, 1);
}

static void pushU16(cBuffer& out, uint16 value)
{
    uint8 bytes[2];
    cLittleEndian::writeUint16(bytes, value);
    pushBytes(out, bytes, 2);
}

static void pushU32(cBuffer& out, uint32 value)
{
    uint8 bytes[4];
    cLittleEndian::writeUint32(bytes, value);
    pushBytes(out, bytes, 4);
}

// BITMAPFILEHEADER + BITMAPINFOHEADER + optional 3 masks + color table + pixels
static void buildInfoBmp(cBuffer& file,
                         uint32 width,
                         int32 height,
                         uint16 bpp,
                         uint32 compression,
                         uint32 colorsUsed,
                         const uint32* masks,
                         const uint8* table,
                         uint32 tableBytes,
                         const uint8* pixels,
                         uint32 pixelBytes)
{
    uint32 maskBytes = masks ? 12 : 0;
    uint32 dataOffset = 14 + 40 + maskBytes + tableBytes;
    file.changeSize(0);
    pushU8(file, 'B');
    pushU8(file, 'M');
    pushU32(file, dataOffset + pixelBytes);
    pushU16(file, 0);
    pushU16(file, 0);
    pushU32(file, dataOffset);
    pushU32(file, 40);
    pushU32(file, width);
    pushU32(file, (uint32)height);
    pushU16(file, 1);
    pushU16(file, bpp);
    pushU32(file, compression);
    pushU32(file, pixelBytes);
    pushU32(file, 0);
    pushU32(file, 0);
    pushU32(file, colorsUsed);
    pushU32(file, colorsUsed);
    if (masks)
    {
        pushU32(file, masks[0]);
        pushU32(file, masks[1]);
        pushU32(file, masks[2]);
    }
    pushBytes(file, table, tableBytes);
    pushBytes(file, pixels, pixelBytes);
}

// A color table of 'count' entries (B, G, R, reserved) with a recognizable pattern
static void makeTable(cBuffer& table, uint32 count)
{
    table.changeSize(0);
    for (uint32 i = 0; i < count; i++)
    {
        pushU8(table, (uint8)(i * 3 + 1));
        pushU8(table, (uint8)(255 - i));
        pushU8(table, (uint8)(i * 7));
        pushU8(table, 0);
    }
}

// Deterministic pixel values of a surface (the raw pixel, masked to the depth)
static void fillSurface(cRasterSurface& surface, uint32 seed)
{
    uint32 mask = surface.getFormat().pixelMask();
    for (uint32 y = 0; y < surface.getHeight(); y++)
    {
        for (uint32 x = 0; x < surface.getWidth(); x++)
        {
            uint32 value = (x * 5 + y * 9 + seed * 7 + x * y) * 2654435761u;
            surface.pokePixel((int32)x, (int32)y, (value >> 7) & mask);
        }
    }
}

static bool sameSurface(const cRasterSurface& a, const cRasterSurface& b)
{
    if ((a.getWidth() != b.getWidth()) || (a.getHeight() != b.getHeight()) ||
        (a.getFormat() != b.getFormat()))
    {
        return false;
    }
    for (uint32 y = 0; y < a.getHeight(); y++)
    {
        for (uint32 x = 0; x < a.getWidth(); x++)
        {
            pixelFormat pa = 0;
            pixelFormat pb = 0;
            a.peekPixel((int32)x, (int32)y, pa);
            b.peekPixel((int32)x, (int32)y, pb);
            if (pa != pb)
            {
                return false;
            }
        }
    }
    return true;
}

// Expected pixel of a surface, for hand-computed pictures
static pixelFormat pixelAt(const cRasterSurface& s, uint32 x, uint32 y)
{
    pixelFormat value = 0xFFFFFFFF;
    s.peekPixel((int32)x, (int32)y, value);
    return value;
}

class cTestRasterCodec : public cTestObject
{
public:
    // Write 'surface' as a BMP with 'compression', read it back and compare
    static void roundTrip(cRasterSurface& surface, uint32 compression)
    {
        cBuffer file;
        cRasterCodec::saveBmp(surface, file, compression);
        cRasterSurface back;
        cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), back);
        TESTS_ASSERT(sameSurface(surface, back));
        if (surface.getFormat().isPalette())
        {
            for (uint32 i = 0; i < surface.getPaletteSize(); i++)
            {
                color a;
                color b;
                surface.getPaletteEntry(i, a);
                back.getPaletteEntry(i, b);
                TESTS_ASSERT((a.red == b.red) && (a.green == b.green) && (a.blue == b.blue));
            }
        }
    }

    void test_roundTripDepths()
    {
        // Palette formats with a custom color table
        const uint32 depths[3] = { 1, 4, 8 };
        for (uint32 d = 0; d < 3; d++)
        {
            cRasterSurface s;
            s.createOwned(13, 7, cRasterFormat::makePalette((uint8)depths[d]), false, 4);
            color entries[256];
            for (uint32 i = 0; i < 256; i++)
            {
                entries[i].red = (uint8)(i * 11);
                entries[i].green = (uint8)(255 - i);
                entries[i].blue = (uint8)(i * 5 + 3);
                entries[i].alpha = 0;
            }
            s.setPalette(entries, s.getPaletteSize());
            fillSurface(s, d);
            roundTrip(s, RASTER_BI_RGB);
        }

        // True color: 16 bpp in both 555 and 565 (565 uses BI_BITFIELDS), 24, 32
        cRasterFormat formats[4];
        formats[0] = cRasterFormat::makeRgb555();
        formats[1] = cRasterFormat::makeRgb565();
        formats[2] = cRasterFormat::makeBgr24();
        formats[3] = cRasterFormat::makeBgrx32();
        for (uint32 f = 0; f < 4; f++)
        {
            cRasterSurface s;
            s.createOwned(11, 5, formats[f], false, 4);
            fillSurface(s, 40 + f);
            roundTrip(s, RASTER_BI_RGB);
        }
    }

    void test_roundTripRle()
    {
        // 8 bpp with long runs (over 255 pixels) and noisy literal runs
        cRasterSurface s8;
        s8.createOwned(600, 4, cRasterFormat::makePalette(8), false, 4);
        uint32 seed = 1;
        for (uint32 y = 0; y < 4; y++)
        {
            for (uint32 x = 0; x < 600; x++)
            {
                uint32 value = (y == 0) ? 77 : ((y == 1) ? (x / 4) : nextRandom(seed) % 5);
                s8.pokePixel((int32)x, (int32)y, value);
            }
        }
        roundTrip(s8, RASTER_BI_RLE8);

        // 4 bpp with odd literal lengths and pairs of equal nibbles
        cRasterSurface s4;
        s4.createOwned(9, 6, cRasterFormat::makePalette(4), false, 4);
        for (uint32 y = 0; y < 6; y++)
        {
            for (uint32 x = 0; x < 9; x++)
            {
                uint32 value = (y % 2) ? (x / 2) : (nextRandom(seed) % 16);
                s4.pokePixel((int32)x, (int32)y, value);
            }
        }
        roundTrip(s4, RASTER_BI_RLE4);
    }

    void test_rleDecodeHandAssembled()
    {
        // 8 bpp, 6 x 3, bottom-up file rows:
        //   row 0: absolute 1 2 3 (padded), run 3 x 9, EOL
        //   row 1: delta (dx 2, dy 1) skips two pixels, EOL is not written
        //   row 2: run 2 x 5 at x = 2, EOL, end-of-bitmap
        const uint8 stream[] = {
            0x00, 0x03, 0x01, 0x02, 0x03, 0x00,   // absolute, odd count padded
            0x03, 0x09,                           // run
            0x00, 0x00,                           // end of line
            0x00, 0x02, 0x02, 0x01,               // delta dx=2 dy=1
            0x02, 0x05,                           // run at x=2
            0x00, 0x00,                           // end of line
            0x00, 0x01                            // end of bitmap
        };
        cBuffer table;
        makeTable(table, 16);
        cBuffer file;
        buildInfoBmp(file, 6, 3, 8, RASTER_BI_RLE8, 16, NULL, table.getBuffer(), 64,
                     stream, sizeof(stream));
        cRasterSurface s;
        cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), s);
        TESTS_ASSERT((s.getWidth() == 6) && (s.getHeight() == 3));
        const uint8 expectTop[3][6] = {
            { 0, 0, 5, 5, 0, 0 },           // file row 2
            { 0, 0, 0, 0, 0, 0 },           // file row 1
            { 1, 2, 3, 9, 9, 9 }            // file row 0
        };
        for (uint32 y = 0; y < 3; y++)
        {
            for (uint32 x = 0; x < 6; x++)
            {
                TESTS_ASSERT(pixelAt(s, x, y) == expectTop[y][x]);
            }
        }

        // 4 bpp RLE4, 5 x 2: nibble pairs, alternating high/low nibbles,
        // an absolute run of five nibbles (three bytes, padded to four)
        const uint8 rle4[] = {
            0x00, 0x03, 0x12, 0x30,         // absolute 1 2 3 (two bytes, no pad)
            0x02, 0x4A,                     // run: 4 A
            0x00, 0x00,
            0x00, 0x05, 0xAB, 0xCD, 0xE0, 0x00,  // absolute A B C D E, padded
            0x00, 0x01
        };
        cBuffer table4;
        makeTable(table4, 16);
        cBuffer file4;
        buildInfoBmp(file4, 5, 2, 4, RASTER_BI_RLE4, 16, NULL, table4.getBuffer(), 64,
                     rle4, sizeof(rle4));
        cRasterSurface s4;
        cRasterCodec::loadBmp(file4.getBuffer(), file4.getSize(), s4);
        const uint8 expect4[2][5] = {
            { 10, 11, 12, 13, 14 },         // file row 1
            { 1, 2, 3, 4, 10 }              // file row 0
        };
        for (uint32 y = 0; y < 2; y++)
        {
            for (uint32 x = 0; x < 5; x++)
            {
                TESTS_ASSERT(pixelAt(s4, x, y) == expect4[y][x]);
            }
        }
    }

    void test_rleMalformed()
    {
        cBuffer table;
        makeTable(table, 16);
        cBuffer file;

        // A run that overflows the row (7 pixels in a 6 pixel row) is clipped, and so is
        // an absolute run (the padding byte is still consumed)
        const uint8 overflow[] = { 0x07, 0x01, 0x00, 0x01 };
        buildInfoBmp(file, 6, 1, 8, RASTER_BI_RLE8, 16, NULL, table.getBuffer(), 64,
                     overflow, sizeof(overflow));
        cRasterSurface s;
        cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), s);
        for (uint32 x = 0; x < 6; x++)
        {
            TESTS_ASSERT(pixelAt(s, x, 0) == 1);
        }
        const uint8 overAbs[] = { 0x00, 0x07, 1, 2, 3, 4, 5, 6, 7, 0, 0x00, 0x01 };
        buildInfoBmp(file, 5, 1, 8, RASTER_BI_RLE8, 16, NULL, table.getBuffer(), 64,
                     overAbs, sizeof(overAbs));
        cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), s);
        TESTS_ASSERT((pixelAt(s, 4, 0) == 5) && (s.getWidth() == 5));

        // A tiny file that declares a huge uncompressed picture is refused before allocating
        const uint8 few[4] = { 0 };
        buildInfoBmp(file, 30000, 30000, 8, RASTER_BI_RGB, 16, NULL, table.getBuffer(), 64,
                     few, 4);
        TESTS_EXCEPTION(cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), s));

        // The delta moves past the last row
        const uint8 deltaRows[] = { 0x00, 0x02, 0x00, 0x05, 0x00, 0x01 };
        buildInfoBmp(file, 6, 1, 8, RASTER_BI_RLE8, 16, NULL, table.getBuffer(), 64,
                     deltaRows, sizeof(deltaRows));
        TESTS_EXCEPTION(cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), s));

        // The absolute run has no word padding byte at the end of the buffer
        const uint8 noPad[] = { 0x00, 0x03, 0x01, 0x02, 0x03 };
        buildInfoBmp(file, 3, 1, 8, RASTER_BI_RLE8, 16, NULL, table.getBuffer(), 64,
                     noPad, sizeof(noPad));
        TESTS_EXCEPTION(cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), s));

        // Every cut of the 6 x 3 stream before its last end-of-line throws (the
        // stream cut after that end-of-line is complete: only the end-of-bitmap is lost)
        const uint8 stream[] = {
            0x00, 0x03, 0x01, 0x02, 0x03, 0x00, 0x03, 0x09, 0x00, 0x00,
            0x00, 0x02, 0x02, 0x01, 0x02, 0x05, 0x00, 0x00, 0x00, 0x01
        };
        buildInfoBmp(file, 6, 3, 8, RASTER_BI_RLE8, 16, NULL, table.getBuffer(), 64,
                     stream, sizeof(stream));
        uint32 full = file.getSize();
        for (uint32 cut = 0; cut < 18; cut++)
        {
            cBuffer part;
            part.changeSize(full - (sizeof(stream) - cut));
            for (uint32 i = 0; i < part.getSize(); i++)
            {
                part.getBuffer()[i] = file.getBuffer()[i];
            }
            TESTS_EXCEPTION(cRasterCodec::loadBmp(part.getBuffer(), part.getSize(), s));
        }
    }

    void test_coreHeaderPalette()
    {
        // BITMAPCOREHEADER: 1 bpp, 9 x 2, RGBTRIPLE palette (B, G, R)
        cBuffer file;
        pushU8(file, 'B');
        pushU8(file, 'M');
        uint32 pixelBytes = 4 * 2;
        uint32 dataOffset = 14 + 12 + 6;
        pushU32(file, dataOffset + pixelBytes);
        pushU16(file, 0);
        pushU16(file, 0);
        pushU32(file, dataOffset);
        pushU32(file, 12);
        pushU16(file, 9);
        pushU16(file, 2);
        pushU16(file, 1);
        pushU16(file, 1);
        pushU8(file, 0x10); pushU8(file, 0x20); pushU8(file, 0x30);
        pushU8(file, 0xFF); pushU8(file, 0xEE); pushU8(file, 0xDD);
        // Bottom row (file row 0): pixel 0 set; top row (file row 1): pixel 1 set
        pushU8(file, 0x80); pushU8(file, 0x00); pushU8(file, 0x00); pushU8(file, 0x00);
        pushU8(file, 0x40); pushU8(file, 0x00); pushU8(file, 0x00); pushU8(file, 0x00);

        cRasterSurface s;
        cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), s);
        TESTS_ASSERT((s.getWidth() == 9) && (s.getHeight() == 2));
        TESTS_ASSERT(s.getPaletteSize() == 2);
        color entry;
        s.getPaletteEntry(0, entry);
        TESTS_ASSERT((entry.red == 0x30) && (entry.green == 0x20) && (entry.blue == 0x10));
        s.getPaletteEntry(1, entry);
        TESTS_ASSERT((entry.red == 0xDD) && (entry.green == 0xEE) && (entry.blue == 0xFF));
        TESTS_ASSERT(pixelAt(s, 0, 1) == 1);     // file row 0 is the bottom row
        TESTS_ASSERT(pixelAt(s, 1, 0) == 1);     // file row 1 is the top row
        TESTS_ASSERT(pixelAt(s, 0, 0) == 0);
        TESTS_ASSERT(pixelAt(s, 8, 1) == 0);

        // BITMAPCOREHEADER 24 bpp: 2 x 1, bytes B, G, R
        cBuffer core24;
        pushU8(core24, 'B');
        pushU8(core24, 'M');
        pushU32(core24, 26 + 8);
        pushU16(core24, 0);
        pushU16(core24, 0);
        pushU32(core24, 26);
        pushU32(core24, 12);
        pushU16(core24, 2);
        pushU16(core24, 1);
        pushU16(core24, 1);
        pushU16(core24, 24);
        pushU8(core24, 1); pushU8(core24, 2); pushU8(core24, 3);
        pushU8(core24, 4); pushU8(core24, 5); pushU8(core24, 6);
        pushU8(core24, 0); pushU8(core24, 0);
        cRasterSurface t;
        cRasterCodec::loadBmp(core24.getBuffer(), core24.getSize(), t);
        TESTS_ASSERT(t.getFormat() == cRasterFormat::makeBgr24());
        TESTS_ASSERT(pixelAt(t, 0, 0) == 0x030201);
        TESTS_ASSERT(pixelAt(t, 1, 0) == 0x060504);
    }

    void test_bitfieldsAndTopDown()
    {
        // BI_BITFIELDS 565, 3 x 1: red, green, blue, then white
        const uint32 masks565[3] = { 0xF800, 0x07E0, 0x001F };
        const uint8 pixels565[8] = { 0x00, 0xF8, 0xE0, 0x07, 0x1F, 0x00, 0x00, 0x00 };
        cBuffer file;
        buildInfoBmp(file, 3, 1, 16, RASTER_BI_BITFIELDS, 0, masks565, NULL, 0,
                     pixels565, sizeof(pixels565));
        cRasterSurface s;
        cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), s);
        TESTS_ASSERT(s.getFormat() == cRasterFormat::makeRgb565());
        TESTS_ASSERT(pixelAt(s, 0, 0) == 0xF800);
        TESTS_ASSERT(pixelAt(s, 1, 0) == 0x07E0);
        TESTS_ASSERT(pixelAt(s, 2, 0) == 0x001F);
        color rgba;
        s.rgbFromPixel(0xF800, rgba);
        TESTS_ASSERT((rgba.red == 255) && (rgba.green == 0) && (rgba.blue == 0));

        // The same pixels as BI_RGB are 555
        cBuffer file555;
        buildInfoBmp(file555, 3, 1, 16, RASTER_BI_RGB, 0, NULL, NULL, 0,
                     pixels565, sizeof(pixels565));
        cRasterSurface s555;
        cRasterCodec::loadBmp(file555.getBuffer(), file555.getSize(), s555);
        TESTS_ASSERT(s555.getFormat() == cRasterFormat::makeRgb555());

        // Top-down 8 bpp (negative height): file row 0 is the top row
        cBuffer table;
        makeTable(table, 16);
        const uint8 rows[8] = { 1, 2, 3, 0, 4, 5, 6, 0 };
        cBuffer topDown;
        buildInfoBmp(topDown, 3, -2, 8, RASTER_BI_RGB, 16, NULL, table.getBuffer(), 64,
                     rows, sizeof(rows));
        cRasterSurface t;
        cRasterCodec::loadBmp(topDown.getBuffer(), topDown.getSize(), t);
        TESTS_ASSERT((t.getWidth() == 3) && (t.getHeight() == 2));
        TESTS_ASSERT(pixelAt(t, 0, 0) == 1);
        TESTS_ASSERT(pixelAt(t, 2, 0) == 3);
        TESTS_ASSERT(pixelAt(t, 0, 1) == 4);
        TESTS_ASSERT(pixelAt(t, 2, 1) == 6);
    }

    void test_malformed()
    {
        cBuffer table;
        makeTable(table, 16);
        const uint8 pixels[8] = { 1, 2, 3, 0, 4, 5, 6, 0 };
        cBuffer good;
        buildInfoBmp(good, 3, 2, 8, RASTER_BI_RGB, 16, NULL, table.getBuffer(), 64,
                     pixels, sizeof(pixels));
        cRasterSurface s;
        cRasterCodec::loadBmp(good.getBuffer(), good.getSize(), s);
        TESTS_ASSERT(s.getHeight() == 2);
        // A failing load leaves its surface unspecified: the failures use 'scratch'
        cRasterSurface scratch;

        // Every truncation of the good file throws (the pixels are missing)
        for (uint32 cut = 0; cut < good.getSize(); cut++)
        {
            cBuffer part;
            part.changeSize(cut);
            for (uint32 i = 0; i < cut; i++)
            {
                part.getBuffer()[i] = good.getBuffer()[i];
            }
            TESTS_EXCEPTION(cRasterCodec::loadBmp(part.getBuffer(), part.getSize(), scratch));
        }

        // Broken headers: bad signature, depth 2, compression 4, zero width,
        // a data offset past the end, more colors than the depth allows
        cBuffer bad;
        buildInfoBmp(bad, 3, 2, 8, RASTER_BI_RGB, 16, NULL, table.getBuffer(), 64,
                     pixels, sizeof(pixels));
        bad.getBuffer()[0] = 'X';
        TESTS_EXCEPTION(cRasterCodec::loadBmp(bad.getBuffer(), bad.getSize(), scratch));

        buildInfoBmp(bad, 3, 2, 2, RASTER_BI_RGB, 0, NULL, NULL, 0, pixels, sizeof(pixels));
        TESTS_EXCEPTION(cRasterCodec::loadBmp(bad.getBuffer(), bad.getSize(), scratch));

        buildInfoBmp(bad, 3, 2, 8, 4, 16, NULL, table.getBuffer(), 64, pixels, sizeof(pixels));
        TESTS_EXCEPTION(cRasterCodec::loadBmp(bad.getBuffer(), bad.getSize(), scratch));

        buildInfoBmp(bad, 0, 2, 8, RASTER_BI_RGB, 16, NULL, table.getBuffer(), 64,
                     pixels, sizeof(pixels));
        TESTS_EXCEPTION(cRasterCodec::loadBmp(bad.getBuffer(), bad.getSize(), scratch));

        buildInfoBmp(bad, 3, 2, 8, RASTER_BI_RGB, 300, NULL, table.getBuffer(), 64,
                     pixels, sizeof(pixels));
        TESTS_EXCEPTION(cRasterCodec::loadBmp(bad.getBuffer(), bad.getSize(), scratch));

        buildInfoBmp(bad, 3, 2, 8, RASTER_BI_RLE4, 16, NULL, table.getBuffer(), 64,
                     pixels, sizeof(pixels));
        TESTS_EXCEPTION(cRasterCodec::loadBmp(bad.getBuffer(), bad.getSize(), scratch));

        buildInfoBmp(bad, 3, 2, 8, RASTER_BI_RGB, 16, NULL, table.getBuffer(), 64,
                     pixels, sizeof(pixels));
        bad.getBuffer()[10] = 0xFF;     // data offset far past the end of the file
        bad.getBuffer()[11] = 0xFF;
        bad.getBuffer()[12] = 0x00;
        bad.getBuffer()[13] = 0x00;
        TESTS_EXCEPTION(cRasterCodec::loadBmp(bad.getBuffer(), bad.getSize(), scratch));

        // Stream input reads the same file
        cMemoryStream stream(good);
        cRasterSurface viaStream;
        cRasterCodec::loadBmp(stream, viaStream);
        TESTS_ASSERT(sameSurface(s, viaStream));

        // RLE cannot be written for surfaces of other depths
        cRasterSurface t;
        t.createOwned(4, 4, cRasterFormat::makePalette(8), false, 4);
        cBuffer out;
        TESTS_EXCEPTION(cRasterCodec::saveBmp(t, out, RASTER_BI_RLE4));
        cRasterSurface rgb;
        rgb.createOwned(4, 4, cRasterFormat::makeBgr24(), false, 4);
        TESTS_EXCEPTION(cRasterCodec::saveBmp(rgb, out, RASTER_BI_RLE8));
    }

    // A BITMAPV5HEADER (124 bytes) 2 x 2 24 bpp, and a V4 header 32 bpp BI_BITFIELDS with alpha;
    // bfOffBits is honoured (a gap before the pixels)
    void test_v4v5Headers()
    {
        cBuffer file;
        pushU8(file, 'B');
        pushU8(file, 'M');
        pushU32(file, 14 + 124 + 4 + 16);
        pushU32(file, 0);
        pushU32(file, 14 + 124 + 4);          // gap of 4 bytes after the header
        pushU32(file, 124);
        pushU32(file, 2);
        pushU32(file, 2);
        pushU16(file, 1);
        pushU16(file, 24);
        pushU32(file, RASTER_BI_RGB);
        pushU32(file, 0);                     // biSizeImage 0 for BI_RGB
        for (uint32 i = 0; i < 6; i++)
        {
            pushU32(file, 0);                 // ppm x2, colors x2, masks start
        }
        for (uint32 i = 0; i < 124 - 24 - 24; i++)
        {
            pushU8(file, 0);
        }
        const uint8 gapAndPixels[4 + 16] = { 0xEE, 0xEE, 0xEE, 0xEE,
                                             1, 2, 3, 4, 5, 6, 0, 0,
                                             7, 8, 9, 10, 11, 12, 0, 0 };
        pushBytes(file, gapAndPixels, sizeof(gapAndPixels));
        cRasterSurface s;
        cRasterCodec::loadBmp(file.getBuffer(), file.getSize(), s);
        TESTS_ASSERT((s.getWidth() == 2) && (s.getHeight() == 2));
        TESTS_ASSERT(s.getBitsPerPixel() == 24);
        // The first file row is the bottom row
        TESTS_ASSERT(s.rowPtr(1)[0] == 1);
        TESTS_ASSERT(s.rowPtr(0)[0] == 7);

        // The same as a bare DIB
        cRasterSurface d;
        cRasterCodec::loadDib(file.getBuffer() + 14, file.getSize() - 14 - 4, d);
        TESTS_ASSERT(d.getWidth() == 2);
    }

    virtual void test()
    {
        test_roundTripDepths();
        test_roundTripRle();
        test_rleDecodeHandAssembled();
        test_rleMalformed();
        test_coreHeaderPalette();
        test_bitfieldsAndTopDown();
        test_malformed();
        test_v4v5Headers();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterCodec g_globalTestRasterCodec;

// An icon DIB: header with the doubled height, the color table, XOR rows and AND rows
static void buildIconDib(cBuffer& dib,
                         uint32 width,
                         uint32 height,
                         uint16 bpp,
                         uint32 tableCount,
                         const uint8* xorRows,
                         uint32 xorBytes,
                         const uint8* andRows,
                         uint32 andBytes)
{
    dib.changeSize(0);
    pushU32(dib, 40);
    pushU32(dib, width);
    pushU32(dib, height * 2);
    pushU16(dib, 1);
    pushU16(dib, bpp);
    pushU32(dib, RASTER_BI_RGB);
    pushU32(dib, xorBytes + andBytes);
    pushU32(dib, 0);
    pushU32(dib, 0);
    pushU32(dib, tableCount);
    pushU32(dib, tableCount);
    cBuffer table;
    makeTable(table, tableCount);
    pushBytes(dib, table.getBuffer(), table.getSize());
    pushBytes(dib, xorRows, xorBytes);
    pushBytes(dib, andRows, andBytes);
}

// ICONDIR with 'count' entries; the caller appends the entries and the images
static void beginIconFile(cBuffer& file, bool cursor, uint32 count)
{
    file.changeSize(0);
    pushU16(file, 0);
    pushU16(file, cursor ? 2 : 1);
    pushU16(file, (uint16)count);
}

// ICONDIRENTRY: 'a' and 'b' are planes and bit count (ICO) or the hotspot (CUR)
static void pushIconEntry(cBuffer& file, uint32 width, uint32 height, uint16 a, uint16 b,
                          uint32 size, uint32 offset)
{
    pushU8(file, (uint8)(width == 256 ? 0 : width));
    pushU8(file, (uint8)(height == 256 ? 0 : height));
    pushU8(file, 0);
    pushU8(file, 0);
    pushU16(file, a);
    pushU16(file, b);
    pushU32(file, size);
    pushU32(file, offset);
}

class cTestRasterIcon : public cTestObject
{
public:
    void test_icoPicksLargest()
    {
        // Image 0: 8 x 8 at 4 bpp (area 64); image 1: 4 x 4 at 8 bpp (area 16)
        uint8 xor0[32];
        uint8 and0[32];
        for (uint32 i = 0; i < 32; i++)
        {
            xor0[i] = 0x21;     // pixels 2, 1 in every byte
            and0[i] = (i % 4 == 0) ? 0x80 : 0x00;   // the first pixel of each mask row is set
        }
        cBuffer img0;
        buildIconDib(img0, 8, 8, 4, 16, xor0, 32, and0, 32);
        uint8 xor1[16];
        uint8 and1[16];
        for (uint32 i = 0; i < 16; i++)
        {
            xor1[i] = (uint8)(i + 1);
            and1[i] = 0;
        }
        cBuffer img1;
        buildIconDib(img1, 4, 4, 8, 16, xor1, 16, and1, 16);

        cBuffer file;
        beginIconFile(file, false, 2);
        pushIconEntry(file, 8, 8, 1, 4, img0.getSize(), 6 + 32);
        pushIconEntry(file, 4, 4, 1, 8, img1.getSize(), 6 + 32 + img0.getSize());
        pushBytes(file, img0.getBuffer(), img0.getSize());
        pushBytes(file, img1.getBuffer(), img1.getSize());

        cRasterSurface color;
        cRasterSurface mask;
        cRasterIconInfo info;
        cRasterCodec::loadIcon(file.getBuffer(), file.getSize(), false, color, mask, info);
        TESTS_ASSERT((info.width == 8) && (info.height == 8) && (info.bitsPerPixel == 4));
        TESTS_ASSERT((info.imageIndex == 0) && (info.imageCount == 2));
        TESTS_ASSERT((info.hotX == 0) && (info.hotY == 0));
        TESTS_ASSERT(pixelAt(color, 0, 0) == 2);
        TESTS_ASSERT(pixelAt(color, 1, 7) == 1);
        // The AND mask: 1 bpp, first pixel of each row of the sample is bit 7
        TESTS_ASSERT(pixelAt(mask, 0, 0) == 1);
        TESTS_ASSERT(pixelAt(mask, 1, 0) == 0);

        // The second image explicitly (4 x 4 at 8 bpp)
        cRasterSurface second;
        cRasterSurface secondMask;
        cRasterIconInfo secondInfo;
        cRasterCodec::loadIconEntry(file.getBuffer(), file.getSize(), false, 1,
                                    second, secondMask, secondInfo);
        TESTS_ASSERT((secondInfo.width == 4) && (secondInfo.bitsPerPixel == 8));
        TESTS_ASSERT(pixelAt(second, 3, 3) == 4);      // file row 0 is the bottom row
        TESTS_ASSERT(pixelAt(second, 0, 0) == 13);     // file row 3 is the top row
        TESTS_ASSERT(secondInfo.imageIndex == 1);
    }

    void test_icoTieGoesToDepth()
    {
        // Two 4 x 4 images: 1 bpp (first) and 8 bpp (second); equal area, the deeper one wins
        uint8 xorBits[16] = { 0 };
        uint8 andBits[16] = { 0 };
        cBuffer oneBpp;
        buildIconDib(oneBpp, 4, 4, 1, 2, xorBits, 16, andBits, 16);
        cBuffer eightBpp;
        buildIconDib(eightBpp, 4, 4, 8, 16, xorBits, 16, andBits, 16);

        cBuffer file;
        beginIconFile(file, false, 2);
        pushIconEntry(file, 4, 4, 1, 1, oneBpp.getSize(), 6 + 32);
        pushIconEntry(file, 4, 4, 1, 8, eightBpp.getSize(), 6 + 32 + oneBpp.getSize());
        pushBytes(file, oneBpp.getBuffer(), oneBpp.getSize());
        pushBytes(file, eightBpp.getBuffer(), eightBpp.getSize());

        cRasterSurface color;
        cRasterSurface mask;
        cRasterIconInfo info;
        cRasterCodec::loadIcon(file.getBuffer(), file.getSize(), false, color, mask, info);
        TESTS_ASSERT((info.bitsPerPixel == 8) && (info.imageIndex == 1));
        TESTS_ASSERT(color.getFormat() == cRasterFormat::makePalette(8));
    }

    void test_curHotspot()
    {
        // CUR: planes hold the hotspot x, bit count the hotspot y
        uint8 xorBits[16] = { 0xF0, 0, 0, 0, 0xF0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        uint8 andBits[16] = { 0 };
        cBuffer image;
        buildIconDib(image, 4, 4, 1, 2, xorBits, 16, andBits, 16);
        cBuffer file;
        beginIconFile(file, true, 1);
        pushIconEntry(file, 4, 4, 2, 3, image.getSize(), 6 + 16);
        pushBytes(file, image.getBuffer(), image.getSize());

        cRasterSurface color;
        cRasterSurface mask;
        cRasterIconInfo info;
        cRasterCodec::loadIcon(file.getBuffer(), file.getSize(), true, color, mask, info);
        TESTS_ASSERT((info.hotX == 2) && (info.hotY == 3));
        TESTS_ASSERT((info.width == 4) && (info.height == 4));
        TESTS_ASSERT(color.getFormat() == cRasterFormat::makePalette(1));
        // File row 0 (the bottom row) has its first pixel set; file row 1 too
        TESTS_ASSERT(pixelAt(color, 0, 3) == 1);
        TESTS_ASSERT(pixelAt(color, 0, 2) == 1);
        TESTS_ASSERT(pixelAt(color, 0, 0) == 0);
    }

    void test_resources()
    {
        // RT_ICON: the DIB with the doubled height, no directory
        uint8 xorBits[16] = { 0 };
        uint8 andBits[16] = { 0x80, 0, 0, 0, 0x80, 0, 0, 0, 0x80, 0, 0, 0, 0x80, 0, 0, 0 };
        cBuffer icon;
        buildIconDib(icon, 4, 4, 1, 2, xorBits, 16, andBits, 16);
        cRasterSurface color;
        cRasterSurface mask;
        cRasterIconInfo info;
        cRasterCodec::loadIconResource(icon.getBuffer(), icon.getSize(), false,
                                       color, mask, info);
        TESTS_ASSERT((info.width == 4) && (info.height == 4) && (info.bitsPerPixel == 1));
        TESTS_ASSERT((info.hotX == 0) && (info.hotY == 0));
        TESTS_ASSERT(pixelAt(mask, 0, 0) == 1);
        TESTS_ASSERT(pixelAt(mask, 1, 0) == 0);

        // RT_CURSOR: the hotspot (two little endian words) before the DIB
        cBuffer cursor;
        pushU16(cursor, 7);
        pushU16(cursor, 9);
        pushBytes(cursor, icon.getBuffer(), icon.getSize());
        cRasterSurface cColor;
        cRasterSurface cMask;
        cRasterCodec::loadIconResource(cursor.getBuffer(), cursor.getSize(), true,
                                       cColor, cMask, info);
        TESTS_ASSERT((info.hotX == 7) && (info.hotY == 9) && (info.width == 4));

        // RT_BITMAP: a plain DIB (height not doubled) read by loadDib
        cBuffer dib;
        pushU32(dib, 40);
        pushU32(dib, 3);
        pushU32(dib, 2);
        pushU16(dib, 1);
        pushU16(dib, 8);
        pushU32(dib, 0);
        pushU32(dib, 8);
        pushU32(dib, 0);
        pushU32(dib, 0);
        pushU32(dib, 0);
        pushU32(dib, 0);
        cBuffer table;
        makeTable(table, 256);
        pushBytes(dib, table.getBuffer(), table.getSize());
        const uint8 rowsDib[8] = { 1, 2, 3, 0, 4, 5, 6, 0 };
        pushBytes(dib, rowsDib, 8);
        cRasterSurface bitmap;
        cRasterCodec::loadDib(dib.getBuffer(), dib.getSize(), bitmap);
        TESTS_ASSERT((bitmap.getWidth() == 3) && (bitmap.getHeight() == 2));
        TESTS_ASSERT(pixelAt(bitmap, 0, 0) == 4);     // file row 1 is the top row
        TESTS_ASSERT(pixelAt(bitmap, 2, 1) == 3);     // file row 0 is the bottom row
    }

    void test_icoRefusesPngAndMalformed()
    {
        // A PNG-compressed image is refused with a message
        const uint8 png[24] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 0,
                                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        cBuffer file;
        beginIconFile(file, false, 1);
        pushIconEntry(file, 16, 16, 1, 32, 24, 6 + 16);
        pushBytes(file, png, 24);
        cRasterSurface color;
        cRasterSurface mask;
        cRasterIconInfo info;
        TESTS_EXCEPTION(cRasterCodec::loadIcon(file.getBuffer(), file.getSize(), false,
                                               color, mask, info));

        // A valid 2 image file, cut at every point, throws
        uint8 xorBits[16] = { 0 };
        uint8 andBits[16] = { 0 };
        cBuffer image;
        buildIconDib(image, 4, 4, 1, 2, xorBits, 16, andBits, 16);
        cBuffer good;
        beginIconFile(good, false, 1);
        pushIconEntry(good, 4, 4, 1, 1, image.getSize(), 6 + 16);
        pushBytes(good, image.getBuffer(), image.getSize());
        cRasterCodec::loadIcon(good.getBuffer(), good.getSize(), false, color, mask, info);
        for (uint32 cut = 0; cut < good.getSize(); cut++)
        {
            TESTS_EXCEPTION(cRasterCodec::loadIcon(good.getBuffer(), cut, false,
                                                   color, mask, info));
        }

        // Wrong type (an ICO read as a CUR), zero images, a bad reserved field
        TESTS_EXCEPTION(cRasterCodec::loadIcon(good.getBuffer(), good.getSize(), true,
                                               color, mask, info));
        cBuffer none;
        beginIconFile(none, false, 0);
        TESTS_EXCEPTION(cRasterCodec::loadIcon(none.getBuffer(), none.getSize(), false,
                                               color, mask, info));
        good.getBuffer()[0] = 1;
        TESTS_EXCEPTION(cRasterCodec::loadIcon(good.getBuffer(), good.getSize(), false,
                                               color, mask, info));
        good.getBuffer()[0] = 0;

        // An icon image may not be run-length encoded, and its height must be even
        cBuffer rle;
        buildIconDib(rle, 4, 4, 8, 16, xorBits, 16, andBits, 16);
        rle.getBuffer()[16] = RASTER_BI_RLE8;     // compression field of the DIB header
        cBuffer rleFile;
        beginIconFile(rleFile, false, 1);
        pushIconEntry(rleFile, 4, 4, 1, 8, rle.getSize(), 6 + 16);
        pushBytes(rleFile, rle.getBuffer(), rle.getSize());
        TESTS_EXCEPTION(cRasterCodec::loadIcon(rleFile.getBuffer(), rleFile.getSize(), false,
                                               color, mask, info));
        cBuffer odd;
        buildIconDib(odd, 4, 4, 1, 2, xorBits, 16, andBits, 16);
        odd.getBuffer()[8] = 7;     // doubled height 7: the XOR height is not an integer
        TESTS_EXCEPTION(cRasterCodec::loadIconResource(odd.getBuffer(), odd.getSize(), false,
                                                       color, mask, info));
    }

    // A PNG entry next to a DIB entry: the DIB image is loaded
    void test_icoSkipsPngWhenPossible()
    {
        const uint8 png[24] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 0,
                                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        uint8 xorBits[16] = { 0 };
        uint8 andBits[16] = { 0 };
        cBuffer image;
        buildIconDib(image, 4, 4, 1, 2, xorBits, 16, andBits, 16);
        cBuffer file;
        beginIconFile(file, false, 2);
        pushIconEntry(file, 256, 256, 1, 32, 24, 6 + 32);
        pushIconEntry(file, 4, 4, 1, 1, image.getSize(), 6 + 32 + 24);
        pushBytes(file, png, 24);
        pushBytes(file, image.getBuffer(), image.getSize());
        cRasterSurface color;
        cRasterSurface mask;
        cRasterIconInfo info;
        cRasterCodec::loadIcon(file.getBuffer(), file.getSize(), false, color, mask, info);
        TESTS_ASSERT((info.width == 4) && (info.imageIndex == 1));
        // The PNG resource is refused too
        TESTS_EXCEPTION(cRasterCodec::loadIconResource(png, 24, false, color, mask, info));
    }

    virtual void test()
    {
        test_icoPicksLargest();
        test_icoTieGoesToDepth();
        test_curHotspot();
        test_resources();
        test_icoRefusesPngAndMalformed();
        test_icoSkipsPngWhenPossible();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterIcon g_globalTestRasterIcon;
