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

/**
 * @file imageIco.cpp
 * @brief Decode Windows icon and cursor files.
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/imageIco.h"
#include "Vision/image/imagePng.h"
#include "Vision/image/internal/imageInput.h"
#include "xStl/utils/move.h"

namespace
{
const uint32 MAX_ENTRIES = 64; ///< Images of one file which are looked at.
const uint32 MAX_SIDE = 1024; ///< Widest and highest bitmap.

uint32 word(const uint8* p) { return (uint32)p[0] | ((uint32)p[1] << 8); }
uint32 dword(const uint8* p) { return word(p) | (word(p + 2) << 16); }

/** @brief One image of the directory. */
struct cEntry
{
    uint32 width; ///< As the directory says it.
    uint32 bits; ///< Bits per pixel, likewise.
    uint32 offset; ///< Of its data, which is within the file.
    uint32 size; ///< Of its data.
};

/** @brief How much better an image suits the width which is wanted. */
bool better(const cEntry& a, const cEntry& b, uint32 wanted)
{
    if (a.width != b.width)
    {
        const bool enough = wanted && a.width >= wanted;
        if (enough != (wanted && b.width >= wanted)) return enough;
        return enough ? a.width < b.width : a.width > b.width;
    }
    return a.bits > b.bits;
}

/**
 * @brief Decode a bitmap of an icon: a header without the file's, an optional
 *        palette, the colors bottom up and then a bit per pixel which is set
 *        where the icon is transparent.
 */
bool bitmap(const uint8* data, uint32 size, cImage& output, uint32 maxPixels)
{
    if (size < 40) return false;
    const uint32 header = dword(data);
    const uint32 width = dword(data + 4);
    // The height counts the colors and the mask.
    const uint32 height = dword(data + 8) / 2;
    const uint32 bits = word(data + 14);
    const uint32 compression = dword(data + 16);
    if (header < 40 || header > size || !width || width > MAX_SIDE || !height ||
        height > MAX_SIDE || (uint64)width * height > maxPixels || compression ||
        (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32)) return false;
    uint32 colors = 0;
    if (bits <= 8)
    {
        colors = dword(data + 32);
        if (!colors) colors = 1u << bits;
        if (colors > (1u << bits)) return false;
    }
    const uint32 stride = (width * bits + 31) / 32 * 4;
    const uint32 maskStride = (width + 31) / 32 * 4;
    const uint64 start = (uint64)header + colors * 4;
    const uint64 end = start + (uint64)stride * height;
    if (end > size) return false;
    // A 32 bit image may carry its own alpha and leave the mask out.
    const bool masked = end + (uint64)maskStride * height <= size;
    const uint8* palette = data + header;
    const uint8* pixels = data + (uint32)start;
    bool alpha = false;
    for (uint32 y = 0; bits == 32 && !alpha && y < height; ++y)
        for (uint32 x = 0; !alpha && x < width; ++x)
            alpha = pixels[y * stride + x * 4 + 3] != 0;
    if (!alpha && !masked) return false;

    cImage image;
    image.createNewImage(width, height, 32, 4);
    for (uint32 y = 0; y < height; ++y)
    {
        const uint8* row = pixels + (height - 1 - y) * stride;
        const uint8* mask = data + (uint32)end + (height - 1 - y) * maskStride;
        uint8* out = image.imageBits.getBuffer() + (size_t)y * width * 4;
        for (uint32 x = 0; x < width; ++x, out += 4)
        {
            const uint8* color;
            if (bits >= 24) color = row + x * (bits / 8);
            else
            {
                const uint32 shift = 8 - bits - (x * bits) % 8;
                const uint32 index = (row[x * bits / 8] >> shift) & ((1u << bits) - 1);
                if (index >= colors) return false;
                color = palette + index * 4;
            }
            out[0] = color[0];
            out[1] = color[1];
            out[2] = color[2];
            out[3] = alpha ? color[3] : (mask[x / 8] & (0x80 >> (x % 8))) ? 0 : 255;
        }
    }
    output.createNewImage(width, height, 32, 4, false);
    output.imageBits = XSTL_MOVE_OR_COPY(image.imageBits);
    return true;
}
} // namespace

cICOImage::cICOImage() {}

cICOImage::cICOImage(basicInput& stream, uint32 maxPixels, uint32 wanted)
{
    loadIco(stream, maxPixels, wanted);
}

void cICOImage::loadIco(basicInput& stream, uint32 maxPixels, uint32 wanted)
{
    cBuffer encoded;
    cImageStreamReader::read(stream, encoded);
    if (!decode(encoded, *this, maxPixels, wanted))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
}

bool cICOImage::matches(const cBuffer& encoded)
{
    const uint8* p = encoded.getBuffer();
    // Reserved zero, type 1 for an icon or 2 for a cursor, and a count of images.
    return encoded.getSize() >= 22 && !p[0] && !p[1] && (p[2] == 1 || p[2] == 2) && !p[3] &&
           word(p + 4);
}

bool cICOImage::decode(const cBuffer& encoded, cImage& output, uint32 maxPixels, uint32 wanted)
{
    const uint32 total = (uint32)encoded.getSize();
    if (!maxPixels || encoded.getSize() > 16 * 1024 * 1024 || !matches(encoded)) return false;
    if (maxPixels > 16000000) maxPixels = 16000000;
    XSTL_TRY
    {
        const uint8* p = encoded.getBuffer();
        uint32 count = word(p + 4);
        if (count > MAX_ENTRIES) count = MAX_ENTRIES;
        cEntry entries[MAX_ENTRIES];
        uint32 held = 0;
        for (uint32 i = 0; i < count && 6 + (i + 1) * 16 <= total; ++i)
        {
            const uint8* at = p + 6 + i * 16;
            cEntry entry;
            entry.width = at[0] ? at[0] : 256;
            // A cursor keeps its hot spot where an icon says its depth.
            entry.bits = p[2] == 1 ? word(at + 6) : 0;
            entry.size = dword(at + 8);
            entry.offset = dword(at + 12);
            if (entry.offset < 22 || entry.offset > total || entry.size > total - entry.offset ||
                entry.size < 8) continue;
            uint32 place = held++;
            for (; place && better(entry, entries[place - 1], wanted); --place)
                entries[place] = entries[place - 1];
            entries[place] = entry;
        }
        // An image which cannot be decoded gives way to the next best.
        for (uint32 i = 0; i < held && i < 4; ++i)
        {
            const uint8* data = p + entries[i].offset;
            if (data[0] == 137 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G')
            {
                if (cPNGImage::decode(cBuffer(data, entries[i].size), output, maxPixels))
                    return true;
            }
            else if (bitmap(data, entries[i].size, output, maxPixels)) return true;
        }
        return false;
    }
    XSTL_CATCH_ALL
    {
        return false;
    }
}
