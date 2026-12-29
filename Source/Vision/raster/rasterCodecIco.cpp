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
 * rasterCodecIco.cpp
 *
 * ICO and CUR files and the RT_ICON / RT_CURSOR resources. An icon image
 * is a DIB whose height is doubled: the XOR (color) bitmap, followed by the 1 bpp
 * AND mask. Directory entries (ICO) or the resource prefix (RT_CURSOR, hotspot)
 * are validated before the image they point to is parsed.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterCodec.h"
#include "Vision/raster/internal/rasterCodecInternal.h"

#define CODEC_FAIL() XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR)

// ICONDIR and ICONDIRENTRY sizes
#define ICO_DIR_HEADER_SIZE   6
#define ICO_DIR_ENTRY_SIZE    16
#define ICO_TYPE_ICON         1
#define ICO_TYPE_CURSOR       2

// Resource prefix of RT_CURSOR (hotspot x, hotspot y)
#define CURSOR_RESOURCE_PREFIX 4

// The first bytes of a PNG file: an image in this form is refused
static const uint8 PNG_SIGNATURE[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };

static bool isPngImage(const uint8* image, uint64 size)
{
    if (size < sizeof(PNG_SIGNATURE))
    {
        return false;
    }
    for (uint32 i = 0; i < sizeof(PNG_SIGNATURE); i++)
    {
        if (image[i] != PNG_SIGNATURE[i])
        {
            return false;
        }
    }
    return true;
}

static void throwPng()
{
    XSTL_THROW(cException, XSTL_STRING("PNG-compressed icon images are not supported"),
               EXCEPTION_FORMAT_ERROR);
}

// Load one image: the DIB at data[0, size) with the doubled height.
static void loadIconDib(const uint8* data,
                        uint64 size,
                        cRasterSurface& color,
                        cRasterSurface& mask,
                        cRasterIconInfo& info)
{
    cDibHeader header;
    codecParseDib(data, size, header);
    if (header.compression == RASTER_BI_RLE4 || header.compression == RASTER_BI_RLE8)
    {
        // Icon images are never run-length encoded
        CODEC_FAIL();
    }
    if ((header.height & 1) || (header.height == 0) || header.topDown)
    {
        CODEC_FAIL();
    }
    uint32 rows = header.height / 2;

    // The XOR image: the same layout as a DIB of the half height
    codecLoadPicture(data, size, header, header.bodyEnd, rows, color);

    // The AND mask follows the XOR rows: 1 bpp, 4 byte aligned, bottom-up
    uint64 maskOffset = header.bodyEnd +
                        (uint64)rows * rasterBytesPerLine(header.width,
                                                          header.bitsPerPixel, 4);
    cDibHeader maskHeader = header;
    maskHeader.bitsPerPixel = 1;
    maskHeader.compression = RASTER_BI_RGB;
    maskHeader.paletteCount = 0;
    maskHeader.topDown = false;
    codecLoadPicture(data, size, maskHeader, maskOffset, rows, mask);

    info.width = header.width;
    info.height = rows;
    info.bitsPerPixel = header.bitsPerPixel;
}

// Directory entry fields that drive the selection
struct cIconEntry
{
    uint32 width;
    uint32 height;
    uint32 bitsPerPixel;
    uint32 hotX;
    uint32 hotY;
    uint32 size;
    uint32 offset;
    bool   isPng;
};

// Read directory entry 'index' and validate the image it points to.
static void readIconEntry(const uint8* data,
                          uint64 size,
                          bool isCursor,
                          uint32 index,
                          cIconEntry& entry)
{
    uint64 base = ICO_DIR_HEADER_SIZE + (uint64)index * ICO_DIR_ENTRY_SIZE;
    codecCheckRange(base, ICO_DIR_ENTRY_SIZE, size);
    const uint8* e = data + base;
    entry.width = e[0] ? e[0] : 256;
    entry.height = e[1] ? e[1] : 256;
    if (isCursor)
    {
        // CUR: the planes and bit count fields hold the hotspot
        entry.hotX = cLittleEndian::readUint16(e + 4);
        entry.hotY = cLittleEndian::readUint16(e + 6);
        entry.bitsPerPixel = 0;
    }
    else
    {
        entry.hotX = 0;
        entry.hotY = 0;
        entry.bitsPerPixel = cLittleEndian::readUint16(e + 6);
    }
    entry.size = cLittleEndian::readUint32(e + 8);
    entry.offset = cLittleEndian::readUint32(e + 12);

    // The image must lie inside the file
    codecCheckRange(entry.offset, entry.size, size);
    if (entry.size < CODEC_CORE_HEADER_SIZE)
    {
        CODEC_FAIL();
    }
    entry.isPng = isPngImage(data + entry.offset, entry.size);
}

// Read the directory header; returns the number of images.
static uint32 readIconDirectory(const uint8* data, uint64 size, bool isCursor)
{
    codecCheckRange(0, ICO_DIR_HEADER_SIZE, size);
    uint16 reserved = cLittleEndian::readUint16(data);
    uint16 type = cLittleEndian::readUint16(data + 2);
    uint16 count = cLittleEndian::readUint16(data + 4);
    uint16 expected = isCursor ? ICO_TYPE_CURSOR : ICO_TYPE_ICON;
    if ((reserved != 0) || (type != expected) || (count == 0))
    {
        CODEC_FAIL();
    }
    codecCheckRange(ICO_DIR_HEADER_SIZE, (uint64)count * ICO_DIR_ENTRY_SIZE, size);
    return count;
}

// Load the image with the given entry, filling the info fields of the entry.
static void loadEntry(const uint8* data,
                      const cIconEntry& entry,
                      cRasterSurface& color,
                      cRasterSurface& mask,
                      cRasterIconInfo& info)
{
    if (entry.isPng)
    {
        throwPng();
    }
    loadIconDib(data + entry.offset, entry.size, color, mask, info);
    info.hotX = entry.hotX;
    info.hotY = entry.hotY;
}

void cRasterCodec::loadIconEntry(const uint8* data,
                                 uint32 size,
                                 bool isCursor,
                                 uint32 index,
                                 cRasterSurface& color,
                                 cRasterSurface& mask,
                                 cRasterIconInfo& info)
{
    uint32 count = readIconDirectory(data, size, isCursor);
    if (index >= count)
    {
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    }
    cIconEntry entry;
    readIconEntry(data, size, isCursor, index, entry);
    loadEntry(data, entry, color, mask, info);
    info.imageIndex = index;
    info.imageCount = count;
}

void cRasterCodec::loadIcon(const uint8* data,
                            uint32 size,
                            bool isCursor,
                            cRasterSurface& color,
                            cRasterSurface& mask,
                            cRasterIconInfo& info)
{
    uint32 count = readIconDirectory(data, size, isCursor);
    uint32 best = 0;
    bool found = false;
    uint64 bestArea = 0;
    uint32 bestDepth = 0;
    for (uint32 i = 0; i < count; i++)
    {
        cIconEntry entry;
        readIconEntry(data, size, isCursor, i, entry);
        if (entry.isPng)
        {
            // Skipped: a file with a PNG Vista icon and smaller DIB images still loads
            continue;
        }
        // The DIB header gives the real depth (cursor entries have no bit count)
        cDibHeader header;
        codecParseDib(data + entry.offset, entry.size, header);
        uint64 area = (uint64)entry.width * entry.height;
        if (!found || (area > bestArea) ||
            ((area == bestArea) && (header.bitsPerPixel > bestDepth)))
        {
            found = true;
            best = i;
            bestArea = area;
            bestDepth = header.bitsPerPixel;
        }
    }
    if (!found)
    {
        throwPng();
    }
    loadIconEntry(data, size, isCursor, best, color, mask, info);
}

void cRasterCodec::loadIconResource(const uint8* data,
                                    uint32 size,
                                    bool isCursor,
                                    cRasterSurface& color,
                                    cRasterSurface& mask,
                                    cRasterIconInfo& info)
{
    uint64 offset = 0;
    info.hotX = 0;
    info.hotY = 0;
    if (isCursor)
    {
        codecCheckRange(0, CURSOR_RESOURCE_PREFIX, size);
        info.hotX = cLittleEndian::readUint16(data);
        info.hotY = cLittleEndian::readUint16(data + 2);
        offset = CURSOR_RESOURCE_PREFIX;
    }
    if (isPngImage(data + offset, size - offset))
    {
        throwPng();
    }
    loadIconDib(data + offset, size - offset, color, mask, info);
    info.imageIndex = 0;
    info.imageCount = 1;
}
