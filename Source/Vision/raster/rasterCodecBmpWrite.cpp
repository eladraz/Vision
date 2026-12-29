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
 * rasterCodecBmpWrite.cpp
 *
 * The writer of the BMP and DIB codec: BITMAPFILEHEADER, BITMAPINFOHEADER
 * with the BI_BITFIELDS masks, the color table and the bottom-up pixel rows at
 * native depth; BI_RLE4 and BI_RLE8 through rasterCodecRle.cpp.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterCodec.h"
#include "Vision/raster/internal/rasterCodecInternal.h"

#define CODEC_FAIL() XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR)

void codecSaveDib(const cRasterSurface& surface,
                  cBuffer& out,
                  uint32 compression,
                  bool fileHeader)
{
    uint32 width = surface.getWidth();
    uint32 height = surface.getHeight();
    uint32 bpp = surface.getBitsPerPixel();
    cRasterFormat format = surface.getFormat();
    if ((width == 0) || (height == 0) || !format.isValid())
    {
        CODEC_FAIL();
    }

    // Choose the BMP compression and the color table / masks to write
    uint32 bmpCompression = RASTER_BI_RGB;
    bool   bitfields = false;
    switch (compression)
    {
    case RASTER_BI_RGB:
        break;
    case RASTER_BI_RLE8:
        if (bpp != 8)
        {
            CODEC_FAIL();
        }
        bmpCompression = RASTER_BI_RLE8;
        break;
    case RASTER_BI_RLE4:
        if (bpp != 4)
        {
            CODEC_FAIL();
        }
        bmpCompression = RASTER_BI_RLE4;
        break;
    default:
        CODEC_FAIL();
    }
    if (format.isPalette())
    {
        // Palette formats write the full color table
    }
    else if (bpp == 16)
    {
        if (compression != RASTER_BI_RGB)
        {
            CODEC_FAIL();
        }
        if (format != cRasterFormat::makeRgb555())
        {
            bitfields = true;
            bmpCompression = RASTER_BI_BITFIELDS;
        }
    }
    else if (bpp == 24)
    {
        if ((compression != RASTER_BI_RGB) || (format != cRasterFormat::makeBgr24()))
        {
            CODEC_FAIL();
        }
    }
    else
    {
        // 32 bpp: BGRX and BGRA are BI_RGB (alpha is not stored), other masks need bitfields
        if (compression != RASTER_BI_RGB)
        {
            CODEC_FAIL();
        }
        if ((format.redMask != 0x00FF0000) || (format.greenMask != 0x0000FF00) ||
            (format.blueMask != 0x000000FF))
        {
            bitfields = true;
            bmpCompression = RASTER_BI_BITFIELDS;
        }
    }

    uint32 colorsUsed = format.isPalette() ? format.paletteSize() : 0;
    uint64 headerBytes = (fileHeader ? CODEC_FILE_HEADER_SIZE : 0) + CODEC_INFO_HEADER_SIZE +
                         (bitfields ? 12 : 0) + (uint64)colorsUsed * 4;
    cBuffer pixels;
    if ((bmpCompression == RASTER_BI_RLE4) || (bmpCompression == RASTER_BI_RLE8))
    {
        codecEncodeRle(surface, bmpCompression, pixels);
    }
    else
    {
        uint32 stride = rasterBytesPerLine(width, bpp, 4);
        uint32 used = rasterBytesPerLine(width, bpp, 1);
        if (((uint64)stride * height) > 0x7FFFFFFFu)
        {
            XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
        }
        pixels.changeSize(stride * height);
        for (uint32 i = 0; i < stride * height; i++)
        {
            pixels.getBuffer()[i] = 0;
        }
        for (uint32 i = 0; i < height; i++)
        {
            // File row i is the surface row (height - 1 - i)
            cOS::memcpy(pixels.getBuffer() + (uint64)i * stride,
                        surface.rowPtr(height - 1 - i), used);
        }
    }

    uint64 total = headerBytes + pixels.getSize();
    if (total > 0x7FFFFFFFu)
    {
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    }
    out.changeSize((uint32)total);
    uint8* p = out.getBuffer();
    uint32 pos = 0;

    if (fileHeader)
    {
        p[0] = 'B';
        p[1] = 'M';
        cLittleEndian::writeUint32(p + 2, (uint32)total);
        cLittleEndian::writeUint16(p + 6, 0);
        cLittleEndian::writeUint16(p + 8, 0);
        cLittleEndian::writeUint32(p + 10, (uint32)headerBytes);
        pos = CODEC_FILE_HEADER_SIZE;
    }

    // BITMAPINFOHEADER (always bottom-up, so the height is positive)
    uint8* info = p + pos;
    for (uint32 i = 0; i < CODEC_INFO_HEADER_SIZE; i++)
    {
        info[i] = 0;
    }
    cLittleEndian::writeUint32(info + 0, CODEC_INFO_HEADER_SIZE);
    cLittleEndian::writeUint32(info + 4, width);
    cLittleEndian::writeUint32(info + 8, height);
    cLittleEndian::writeUint16(info + 12, 1);
    cLittleEndian::writeUint16(info + 14, (uint16)bpp);
    cLittleEndian::writeUint32(info + 16, bmpCompression);
    cLittleEndian::writeUint32(info + 20, (uint32)pixels.getSize());
    cLittleEndian::writeUint32(info + 32, colorsUsed);
    cLittleEndian::writeUint32(info + 36, colorsUsed);
    pos += CODEC_INFO_HEADER_SIZE;

    if (bitfields)
    {
        cLittleEndian::writeUint32(p + pos, format.redMask);
        cLittleEndian::writeUint32(p + pos + 4, format.greenMask);
        cLittleEndian::writeUint32(p + pos + 8, format.blueMask);
        pos += 12;
    }
    for (uint32 i = 0; i < colorsUsed; i++)
    {
        color entry;
        surface.getPaletteEntry(i, entry);
        p[pos++] = entry.blue;
        p[pos++] = entry.green;
        p[pos++] = entry.red;
        p[pos++] = 0;
    }
    cOS::memcpy(p + pos, pixels.getBuffer(), pixels.getSize());
}

void cRasterCodec::saveDib(const cRasterSurface& surface, cBuffer& dib, uint32 compression)
{
    codecSaveDib(surface, dib, compression, false);
}

void cRasterCodec::saveBmp(const cRasterSurface& surface, cBuffer& file, uint32 compression)
{
    codecSaveDib(surface, file, compression, true);
}

void cRasterCodec::saveBmp(const cRasterSurface& surface, basicOutput& stream, uint32 compression)
{
    cBuffer file;
    saveBmp(surface, file, compression);
    stream.pipeWrite(file.getBuffer(), file.getSize());
}
