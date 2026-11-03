/*
 * Copyright (c) 2000-2007, Elad Raz. All rights reserved.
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
 * imageBmp.cpp
 *
 * Implementation of the Windows bitmap (BMP) codec for cBMPImage.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/image.h"
#include "Vision/image/imageBmp.h"

// File and info header layout
#define BMP_FILE_HEADER_SIZE    14
#define BMP_INFO_HEADER_SIZE    40
#define BMP_MAGIC               0x4D42  // 'BM'
#define BMP_COMPRESSION_RGB     0

/*
 * Read a little endian 16 bit number from the buffer
 */
static uint16 readLe16(const uint8* buffer)
{
    return cLittleEndian::readUint16(buffer);
}

/*
 * Read a little endian 32 bit number from the buffer
 */
static uint32 readLe32(const uint8* buffer)
{
    return cLittleEndian::readUint32(buffer);
}

/*
 * Skip 'count' bytes of the stream
 */
static void skipBytes(basicInput& stream, uint32 count)
{
    uint8 chunk[256];
    while (count > 0)
    {
        uint32 size = (count < sizeof(chunk)) ? count : sizeof(chunk);
        stream.pipeReadNotEos(chunk, size);
        count -= size;
    }
}

/*
 * Return the number of bytes of a single row in the BMP file. Rows are
 * aligned to a 4 bytes boundary.
 */
static uint64 calcFileBytePerLine(uint32 width, uint32 bitsPerPixel)
{
    return ((((uint64)width * bitsPerPixel) + 31) / 32) * 4;
}

cBMPImage::cBMPImage()
{
}

cBMPImage::cBMPImage(basicInput& stream)
{
    loadBMP(stream);
}

void cBMPImage::loadBMP(basicInput& stream)
{
    // The file header
    uint8 fileHeader[BMP_FILE_HEADER_SIZE];
    stream.pipeReadNotEos(fileHeader, sizeof(fileHeader));
    if (readLe16(fileHeader) != BMP_MAGIC)
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    uint32 dataOffset = readLe32(fileHeader + 10);

    // The info header (BITMAPINFOHEADER and later versions of it)
    uint8 infoHeader[BMP_INFO_HEADER_SIZE];
    stream.pipeReadNotEos(infoHeader, sizeof(infoHeader));
    uint32 infoSize = readLe32(infoHeader);
    if ((infoSize < BMP_INFO_HEADER_SIZE) || (infoSize > 0xFFFF))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    skipBytes(stream, infoSize - BMP_INFO_HEADER_SIZE);

    int32  width        = (int32)readLe32(infoHeader + 4);
    int32  height       = (int32)readLe32(infoHeader + 8);
    uint16 bitsPerPixel = readLe16(infoHeader + 14);
    uint32 compression  = readLe32(infoHeader + 16);
    uint32 colorsUsed   = readLe32(infoHeader + 32);

    if ((width <= 0) || (height == 0) || (height == (int32)0x80000000))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    bool   topDown   = (height < 0);
    uint32 absHeight = topDown ? (uint32)(-height) : (uint32)height;

    if (compression != BMP_COMPRESSION_RGB)
    {
        // Compressed and bitfield bitmaps are not supported
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    if ((bitsPerPixel != 1) && (bitsPerPixel != 4) && (bitsPerPixel != 8) &&
        (bitsPerPixel != 24) && (bitsPerPixel != 32))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }

    // Number of bytes consumed from the stream so far
    uint64 consumed = BMP_FILE_HEADER_SIZE + infoSize;

    // Palette entries (BGR + reserved, 4 bytes each)
    bool   paletted = (bitsPerPixel <= 8);
    uint32 paletteEntries = 0;
    if (paletted)
    {
        uint32 maxEntries = 1u << bitsPerPixel;
        paletteEntries = (colorsUsed == 0) ? maxEntries : colorsUsed;
        if (paletteEntries > maxEntries)
        {
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
        }
    }
    cBuffer paletteBytes;
    paletteBytes.changeSize(paletteEntries * 4);
    if (paletteEntries != 0)
    {
        stream.pipeReadNotEos(paletteBytes.getBuffer(), paletteEntries * 4);
    }
    consumed += paletteEntries * 4;

    // The pixels must start after the headers
    if ((uint64)dataOffset < consumed)
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    skipBytes(stream, (uint32)((uint64)dataOffset - consumed));

    // Build the output image. 1 and 4 bits per pixel are expanded into 8 bits.
    // Lines are aligned to 4 bytes, the same as in the file.
    cImage result;
    uint8  outputBits = (bitsPerPixel <= 8) ? 8 : (uint8)bitsPerPixel;
    result.createNewImage((uint32)width, absHeight, outputBits, 4);
    result.imageDirection = !topDown;

    if (paletted)
    {
        color* palette = result.imagePalette.getBuffer();
        for (uint32 i = 0; i < 256; i++)
        {
            palette[i].red   = 0;
            palette[i].green = 0;
            palette[i].blue  = 0;
            palette[i].alpha = 0;
        }
        const uint8* entries = paletteBytes.getBuffer();
        for (uint32 i = 0; i < paletteEntries; i++)
        {
            palette[i].blue  = entries[i * 4];
            palette[i].green = entries[i * 4 + 1];
            palette[i].red   = entries[i * 4 + 2];
            palette[i].alpha = entries[i * 4 + 3];
        }
    }

    // Read the rows. Row 'i' of the file is row 'i' of the physical buffer,
    // so the file order (bottom-up unless topDown) is preserved.
    uint32 fileBytePerLine = (uint32)calcFileBytePerLine((uint32)width, bitsPerPixel);
    cBuffer row;
    row.changeSize(fileBytePerLine);
    uint8* rowBuffer = row.getBuffer();

    for (uint32 i = 0; i < absHeight; i++)
    {
        stream.pipeReadNotEos(rowBuffer, fileBytePerLine);
        uint8* dst = result.imageBits.getBuffer() +
                     (uint64)i * result.imageBytePerLine;

        switch (bitsPerPixel)
        {
        case 1:
            for (uint32 x = 0; x < (uint32)width; x++)
            {
                dst[x] = (rowBuffer[x >> 3] >> (7 - (x & 7))) & 0x01;
            }
            break;
        case 4:
            for (uint32 x = 0; x < (uint32)width; x++)
            {
                dst[x] = (rowBuffer[x >> 1] >> ((1 - (x & 1)) * 4)) & 0x0F;
            }
            break;
        default:
            // 8, 24 and 32 bits per pixel rows are identical in both formats
            cOS::memcpy(dst, rowBuffer, result.imageBytePerLine);
            break;
        }
    }

    cImage::operator = (result);
}

void cBMPImage::saveBMP(basicOutput& stream) const
{
    if ((imageCompression != ImageCompressionNone) ||
        (imageWidth == 0) || (imageHeight == 0))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    uint32 bitsPerPixel = imageBitsPerPixel;
    if ((bitsPerPixel != 1) && (bitsPerPixel != 4) && (bitsPerPixel != 8) &&
        (bitsPerPixel != 24) && (bitsPerPixel != 32))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }

    // Palette images must have a palette, true-color images have none
    uint32 colorsUsed = 0;
    if (bitsPerPixel <= 8)
    {
        colorsUsed = imagePalette.getSize();
        if ((colorsUsed == 0) || (colorsUsed > (1u << bitsPerPixel)))
        {
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
        }
    }

    uint32 width  = imageWidth;
    uint32 height = imageHeight;
    uint64 paletteBytes = (uint64)colorsUsed * 4;
    uint64 fileBytePerLine = calcFileBytePerLine(width, bitsPerPixel);
    uint64 dataOffset = BMP_FILE_HEADER_SIZE + BMP_INFO_HEADER_SIZE + paletteBytes;
    uint64 fileSize   = dataOffset + fileBytePerLine * height;
    if (fileSize > 0xFFFFFFFF)
    {
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    }

    // File header
    uint8 fileHeader[BMP_FILE_HEADER_SIZE];
    fileHeader[0] = 'B';
    fileHeader[1] = 'M';
    cLittleEndian::writeUint32(fileHeader + 2, (uint32)fileSize);
    cLittleEndian::writeUint16(fileHeader + 6, 0);
    cLittleEndian::writeUint16(fileHeader + 8, 0);
    cLittleEndian::writeUint32(fileHeader + 10, (uint32)dataOffset);
    stream.pipeWrite(fileHeader, sizeof(fileHeader));

    // Info header (BITMAPINFOHEADER)
    uint8 infoHeader[BMP_INFO_HEADER_SIZE];
    for (uint32 i = 0; i < sizeof(infoHeader); i++)
    {
        infoHeader[i] = 0;
    }
    cLittleEndian::writeUint32(infoHeader + 0, BMP_INFO_HEADER_SIZE);
    cLittleEndian::writeUint32(infoHeader + 4, width);
    cLittleEndian::writeUint32(infoHeader + 8, height);
    cLittleEndian::writeUint16(infoHeader + 12, 1);             // Planes
    cLittleEndian::writeUint16(infoHeader + 14, (uint16)bitsPerPixel);
    cLittleEndian::writeUint32(infoHeader + 16, BMP_COMPRESSION_RGB);
    cLittleEndian::writeUint32(infoHeader + 20, (uint32)(fileBytePerLine * height));
    cLittleEndian::writeUint32(infoHeader + 32, colorsUsed);
    cLittleEndian::writeUint32(infoHeader + 36, colorsUsed);
    stream.pipeWrite(infoHeader, sizeof(infoHeader));

    // Palette (BGR + reserved), written in the same layout as loadBMP reads it
    if (colorsUsed != 0)
    {
        cBuffer palette;
        palette.changeSize((uint32)paletteBytes);
        uint8* bytes = palette.getBuffer();
        const color* entries = imagePalette.getBuffer();
        for (uint32 i = 0; i < colorsUsed; i++)
        {
            bytes[i * 4]     = entries[i].blue;
            bytes[i * 4 + 1] = entries[i].green;
            bytes[i * 4 + 2] = entries[i].red;
            bytes[i * 4 + 3] = entries[i].alpha;
        }
        stream.pipeWrite(bytes, (uint32)paletteBytes);
    }

    // Pixels, bottom row first. Each row is padded to 4 bytes.
    cBuffer row;
    row.changeSize((uint32)fileBytePerLine);
    uint8* rowBuffer = row.getBuffer();
    uint32 bytesPerLine = (uint32)(((uint64)width * bitsPerPixel + 7) / 8);

    for (uint32 i = 0; i < height; i++)
    {
        // File row 'i' is the image row 'height - 1 - i' (the top is row 0)
        const uint8* src = getLine(height - 1 - i);
        for (uint32 x = 0; x < (uint32)fileBytePerLine; x++)
        {
            rowBuffer[x] = 0;
        }
        cOS::memcpy(rowBuffer, src, bytesPerLine);
        stream.pipeWrite(rowBuffer, (uint32)fileBytePerLine);
    }
}
