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
 * rasterCodecBmp.cpp
 *
 * The BMP and DIB codec of the raster engine: the file header, the
 * BITMAPCOREHEADER / BITMAPINFOHEADER parser, the native-depth loader (BI_RGB,
 * BI_BITFIELDS, top-down, RLE through rasterCodecRle.cpp) and the writer.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterCodec.h"
#include "Vision/raster/internal/rasterCodecInternal.h"

// The largest DIB header accepted (BITMAPV5HEADER is 124 bytes).
#define CODEC_MAX_HEADER_SIZE    0x1000
// The largest colors used count of a true color image.
#define CODEC_MAX_TRUECOLOR_COLORS 256

#define CODEC_FAIL() XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR)

void codecCheckRange(uint64 offset, uint64 count, uint64 size)
{
    if ((offset > size) || (count > size - offset))
    {
        CODEC_FAIL();
    }
}

uint16 codecReadU16(const uint8* data, uint64 size, uint64 offset)
{
    codecCheckRange(offset, 2, size);
    return cLittleEndian::readUint16(data + offset);
}

uint32 codecReadU32(const uint8* data, uint64 size, uint64 offset)
{
    codecCheckRange(offset, 4, size);
    return cLittleEndian::readUint32(data + offset);
}

void codecParseDib(const uint8* data, uint64 size, cDibHeader& h)
{
    h.isCore = false;
    h.topDown = false;
    h.compression = RASTER_BI_RGB;
    h.paletteCount = 0;
    h.paletteOffset = 0;
    h.paletteEntrySize = 4;
    for (uint32 i = 0; i < 4; i++)
    {
        h.masks[i] = 0;
    }

    h.headerSize = codecReadU32(data, size, 0);
    if (h.headerSize == CODEC_CORE_HEADER_SIZE)
    {
        // BITMAPCOREHEADER: 16 bit unsigned sizes, no compression, RGBTRIPLE table
        h.isCore = true;
        h.width = codecReadU16(data, size, 4);
        h.height = codecReadU16(data, size, 6);
        h.bitsPerPixel = codecReadU16(data, size, 10);
        if ((h.width == 0) || (h.height == 0))
        {
            CODEC_FAIL();
        }
        if ((h.bitsPerPixel != 1) && (h.bitsPerPixel != 4) &&
            (h.bitsPerPixel != 8) && (h.bitsPerPixel != 24))
        {
            CODEC_FAIL();
        }
        h.paletteEntrySize = 3;
        h.paletteOffset = CODEC_CORE_HEADER_SIZE;
        h.paletteCount = (h.bitsPerPixel <= 8) ? (1u << h.bitsPerPixel) : 0;
        h.bodyEnd = h.paletteOffset + (uint64)h.paletteCount * h.paletteEntrySize;
        codecCheckRange(0, h.bodyEnd, size);
        return;
    }

    // BITMAPINFOHEADER and the later versions that extend it
    if ((h.headerSize < CODEC_INFO_HEADER_SIZE) || (h.headerSize > CODEC_MAX_HEADER_SIZE))
    {
        CODEC_FAIL();
    }
    codecCheckRange(0, CODEC_INFO_HEADER_SIZE, size);

    int32 width = (int32)codecReadU32(data, size, 4);
    int32 height = (int32)codecReadU32(data, size, 8);
    uint16 bitsPerPixel = codecReadU16(data, size, 14);
    uint32 compression = codecReadU32(data, size, 16);
    uint32 colorsUsed = codecReadU32(data, size, 32);

    if ((width <= 0) || (height == 0) || (height == (int32)0x80000000))
    {
        CODEC_FAIL();
    }
    h.width = (uint32)width;
    h.topDown = (height < 0);
    h.height = h.topDown ? (uint32)(-height) : (uint32)height;
    h.bitsPerPixel = bitsPerPixel;
    h.compression = compression;

    if ((bitsPerPixel != 1) && (bitsPerPixel != 4) && (bitsPerPixel != 8) &&
        (bitsPerPixel != 16) && (bitsPerPixel != 24) && (bitsPerPixel != 32))
    {
        CODEC_FAIL();
    }

    h.bodyEnd = h.headerSize;
    switch (compression)
    {
    case RASTER_BI_RGB:
        break;
    case RASTER_BI_RLE8:
        // RLE8 is an 8 bpp format, bottom-up only
        if ((bitsPerPixel != 8) || h.topDown)
        {
            CODEC_FAIL();
        }
        break;
    case RASTER_BI_RLE4:
        // RLE4 is a 4 bpp format, bottom-up only
        if ((bitsPerPixel != 4) || h.topDown)
        {
            CODEC_FAIL();
        }
        break;
    case RASTER_BI_BITFIELDS:
        // The masks follow a 40 byte header, or sit inside the V4/V5 header
        if ((bitsPerPixel != 16) && (bitsPerPixel != 32))
        {
            CODEC_FAIL();
        }
        if (h.headerSize == CODEC_INFO_HEADER_SIZE)
        {
            codecCheckRange(0, 52, size);
            h.masks[0] = codecReadU32(data, size, 40);
            h.masks[1] = codecReadU32(data, size, 44);
            h.masks[2] = codecReadU32(data, size, 48);
            h.bodyEnd = 52;
        }
        else if (h.headerSize >= 52)
        {
            h.masks[0] = codecReadU32(data, size, 40);
            h.masks[1] = codecReadU32(data, size, 44);
            h.masks[2] = codecReadU32(data, size, 48);
            if (h.headerSize >= 56)
            {
                h.masks[3] = codecReadU32(data, size, 52);
            }
        }
        else
        {
            CODEC_FAIL();
        }
        break;
    default:
        CODEC_FAIL();
    }

    // The color table: palette formats always have 2^bpp entries when colorsUsed is zero
    if (h.bitsPerPixel <= 8)
    {
        uint32 maxEntries = 1u << h.bitsPerPixel;
        h.paletteCount = (colorsUsed == 0) ? maxEntries : colorsUsed;
        if (h.paletteCount > maxEntries)
        {
            CODEC_FAIL();
        }
    }
    else
    {
        // A true color image may carry a color table; it is skipped, not used
        if (colorsUsed > CODEC_MAX_TRUECOLOR_COLORS)
        {
            CODEC_FAIL();
        }
        h.paletteCount = colorsUsed;
    }
    h.paletteOffset = (uint32)h.bodyEnd;
    h.paletteEntrySize = 4;
    h.bodyEnd += (uint64)h.paletteCount * 4;
    codecCheckRange(0, h.bodyEnd, size);
}

cRasterFormat codecFormatOf(const cDibHeader& h)
{
    cRasterFormat format;
    if (h.bitsPerPixel <= 8)
    {
        format = cRasterFormat::makePalette((uint8)h.bitsPerPixel);
    }
    else if (h.compression == RASTER_BI_BITFIELDS)
    {
        format = cRasterFormat::makeMasks((uint8)h.bitsPerPixel,
                                          h.masks[0], h.masks[1], h.masks[2], h.masks[3]);
    }
    else if (h.bitsPerPixel == 16)
    {
        format = cRasterFormat::makeRgb555();
    }
    else if (h.bitsPerPixel == 24)
    {
        format = cRasterFormat::makeBgr24();
    }
    else
    {
        format = cRasterFormat::makeBgrx32();
    }
    if (!format.isValid())
    {
        CODEC_FAIL();
    }
    return format;
}

void codecPackIndexRow(const uint8* indexes, uint32 width, uint32 bitsPerPixel, uint8* row)
{
    uint32 bytes = rasterBytesPerLine(width, bitsPerPixel, 1);
    for (uint32 i = 0; i < bytes; i++)
    {
        row[i] = 0;
    }
    for (uint32 x = 0; x < width; x++)
    {
        uint32 value = indexes[x];
        switch (bitsPerPixel)
        {
        case 1:
            row[x >> 3] |= (uint8)((value & 1) << (7 - (x & 7)));
            break;
        case 4:
            row[x >> 1] |= (uint8)((value & 0xF) << ((x & 1) ? 0 : 4));
            break;
        default:
            row[x] = (uint8)value;
            break;
        }
    }
}

void codecLoadPicture(const uint8* data,
                      uint64 size,
                      const cDibHeader& h,
                      uint64 pixelOffset,
                      uint32 rows,
                      cRasterSurface& surface)
{
    cRasterFormat format = codecFormatOf(h);
    bool rle = (h.compression == RASTER_BI_RLE4) || (h.compression == RASTER_BI_RLE8);
    if (!rle)
    {
        // Check the pixel data before allocating: a tiny file must not reserve gigabytes
        uint64 stride = ((((uint64)h.width * h.bitsPerPixel) + 31) / 32) * 4;
        codecCheckRange(pixelOffset, stride * rows, size);
    }
    surface.createOwned(h.width, rows, format, false, 4);

    if (format.isPalette())
    {
        uint32 count = h.paletteCount;
        if (count > format.paletteSize())
        {
            CODEC_FAIL();
        }
        if (count != 0)
        {
            cSArray<color> palette;
            palette.changeSize(count);
            for (uint32 i = 0; i < count; i++)
            {
                uint64 entry = h.paletteOffset + (uint64)i * h.paletteEntrySize;
                codecCheckRange(entry, 3, size);
                palette.getBuffer()[i].blue = data[entry];
                palette.getBuffer()[i].green = data[entry + 1];
                palette.getBuffer()[i].red = data[entry + 2];
                palette.getBuffer()[i].alpha = 0;
            }
            surface.setPalette(palette.getBuffer(), count);
        }
    }

    uint32 width = h.width;
    if (rle)
    {
        cBuffer indexes;
        codecDecodeRle(data, size, pixelOffset, width, rows, h.bitsPerPixel, indexes);
        for (uint32 i = 0; i < rows; i++)
        {
            // RLE is bottom-up only: file row i is the row (rows - 1 - i)
            codecPackIndexRow(indexes.getBuffer() + (uint64)i * width, width,
                              h.bitsPerPixel, surface.rowPtr(rows - 1 - i));
        }
        return;
    }

    // Uncompressed rows, 4 byte aligned in the file
    uint64 stride = ((((uint64)width * h.bitsPerPixel) + 31) / 32) * 4;
    uint32 used = rasterBytesPerLine(width, h.bitsPerPixel, 1);
    codecCheckRange(pixelOffset, stride * rows, size);
    for (uint32 i = 0; i < rows; i++)
    {
        uint32 y = h.topDown ? i : (rows - 1 - i);
        cOS::memcpy(surface.rowPtr(y), data + pixelOffset + i * stride, used);
    }
}

void cRasterCodec::loadBmp(const uint8* data, uint32 size, cRasterSurface& surface)
{
    codecCheckRange(0, CODEC_FILE_HEADER_SIZE, size);
    if (cLittleEndian::readUint16(data) != CODEC_BITMAP_SIGNATURE)
    {
        CODEC_FAIL();
    }
    uint64 dataOffset = codecReadU32(data, size, 10);
    cDibHeader header;
    codecParseDib(data + CODEC_FILE_HEADER_SIZE, size - CODEC_FILE_HEADER_SIZE, header);
    if (dataOffset < CODEC_FILE_HEADER_SIZE + header.bodyEnd)
    {
        CODEC_FAIL();
    }
    codecLoadPicture(data + CODEC_FILE_HEADER_SIZE, size - CODEC_FILE_HEADER_SIZE,
                     header, dataOffset - CODEC_FILE_HEADER_SIZE, header.height, surface);
}

void cRasterCodec::loadDib(const uint8* data, uint32 size, cRasterSurface& surface)
{
    cDibHeader header;
    codecParseDib(data, size, header);
    codecLoadPicture(data, size, header, header.bodyEnd, header.height, surface);
}

void cRasterCodec::loadBmp(basicInput& stream, cRasterSurface& surface)
{
    cBuffer file;
    uint32 used = 0;
    const uint32 chunk = 65536;
    for (;;)
    {
        file.changeSize(used + chunk);
        uint32 count = stream.read(file.getBuffer() + used, chunk);
        if (count == 0)
        {
            break;
        }
        used += count;
    }
    file.changeSize(used);
    loadBmp(file.getBuffer(), used, surface);
}

