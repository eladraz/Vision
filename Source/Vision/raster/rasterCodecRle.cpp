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
 * rasterCodecRle.cpp
 *
 * BI_RLE4 and BI_RLE8 for the BMP codec. The decoder validates every
 * run, delta and absolute run against the picture and the buffer, so a
 * malformed stream throws instead of writing outside the picture. The encoder
 * writes bottom-up streams with absolute runs of at least three pixels, padded
 * to a word as the format requires.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterCodec.h"
#include "Vision/raster/internal/rasterCodecInternal.h"

#define CODEC_FAIL() XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR)

// Escape codes of the first byte of a run pair (second byte of the pair)
#define RLE_ESCAPE_EOL     0
#define RLE_ESCAPE_EOB     1
#define RLE_ESCAPE_DELTA   2

// Absolute runs of fewer pixels are written as single-pixel runs
#define RLE_MIN_ABSOLUTE   3

void codecDecodeRle(const uint8* data,
                    uint64 size,
                    uint64 offset,
                    uint32 width,
                    uint32 height,
                    uint32 bitsPerPixel,
                    cBuffer& indexes)
{
    bool rle4 = (bitsPerPixel == 4);
    uint64 total = (uint64)width * height;
    indexes.changeSize((uint32)total);
    for (uint64 i = 0; i < total; i++)
    {
        indexes.getBuffer()[i] = 0;
    }
    uint8* out = indexes.getBuffer();

    uint64 pos = offset;
    uint64 x = 0;
    uint64 row = 0;
    bool   done = false;
    while (!done)
    {
        if (pos == size)
        {
            // The stream ends without an end-of-bitmap: accepted only after the last pixel
            if ((row >= height) || ((row + 1 == height) && (x == width)))
            {
                break;
            }
            CODEC_FAIL();
        }
        codecCheckRange(pos, 2, size);
        uint8 count = data[pos];
        uint8 value = data[pos + 1];
        pos += 2;

        if (count != 0)
        {
            // Encoded run: 'count' pixels of 'value' (RLE4: alternating nibbles, high first)
            if (row >= height)
            {
                CODEC_FAIL();
            }
            // A run that crosses the row end is clipped at the row end
            uint32 visible = (uint32)((x + count > width) ? (width - x) : count);
            uint8* dst = out + row * width + x;
            for (uint32 i = 0; i < visible; i++)
            {
                if (rle4)
                {
                    dst[i] = (i & 1) ? (value & 0x0F) : (value >> 4);
                }
                else
                {
                    dst[i] = value;
                }
            }
            x += visible;
            continue;
        }

        switch (value)
        {
        case RLE_ESCAPE_EOL:
            row++;
            x = 0;
            if (row > height)
            {
                CODEC_FAIL();
            }
            break;
        case RLE_ESCAPE_EOB:
            done = true;
            break;
        case RLE_ESCAPE_DELTA:
        {
            codecCheckRange(pos, 2, size);
            uint64 dx = data[pos];
            uint64 dy = data[pos + 1];
            pos += 2;
            x += dx;
            row += dy;
            if ((x > width) || (row > height))
            {
                CODEC_FAIL();
            }
            break;
        }
        default:
        {
            // Absolute run of 'value' pixels, padded to a word
            uint32 n = value;
            if (row >= height)
            {
                CODEC_FAIL();
            }
            // The whole run is consumed, only the pixels inside the row are stored
            uint32 visible = (uint32)((x + n > width) ? (width - x) : n);
            uint8* dst = out + row * width + x;
            uint64 bytes = rle4 ? ((n + 1) / 2) : n;
            codecCheckRange(pos, bytes, size);
            const uint8* src = data + pos;
            for (uint32 i = 0; i < visible; i++)
            {
                if (rle4)
                {
                    dst[i] = (i & 1) ? (src[i / 2] & 0x0F) : (src[i / 2] >> 4);
                }
                else
                {
                    dst[i] = src[i];
                }
            }
            pos += bytes;
            if (bytes & 1)
            {
                codecCheckRange(pos, 1, size);
                pos++;
            }
            x += visible;
            break;
        }
        }
    }
}

/*
 * Writer state: the output is reserved up front (the worst case is one
 * single-pixel run per pixel plus the line and end escapes), so no push needs to
 * grow the buffer.
 */
class cRleWriter
{
public:
    cRleWriter(cBuffer& buffer, uint32 width, uint32 height) :
        m_buffer(buffer), m_pos(0)
    {
        m_buffer.changeSize((uint32)(2 * (uint64)width * height + 2 * (uint64)height + 2));
    }

    void put(uint8 byte)
    {
        m_buffer.getBuffer()[m_pos++] = byte;
    }

    uint32 finish()
    {
        m_buffer.changeSize(m_pos);
        return m_pos;
    }

    // A run of 'count' pixels of 'value' (RLE4 value = two nibbles)
    void run(uint32 count, uint8 value)
    {
        put((uint8)count);
        put(value);
    }

    // An absolute run of 'count' (>= 3) pixels from 'pixels'
    void absolute(const uint32* pixels, uint32 count, bool rle4)
    {
        put(0);
        put((uint8)count);
        if (rle4)
        {
            for (uint32 i = 0; i < count; i += 2)
            {
                uint8 high = (uint8)(pixels[i] & 0x0F);
                uint8 low = (i + 1 < count) ? (uint8)(pixels[i + 1] & 0x0F) : 0;
                put((uint8)((high << 4) | low));
            }
            if (((count + 1) / 2) & 1)
            {
                put(0);
            }
        }
        else
        {
            for (uint32 i = 0; i < count; i++)
            {
                put((uint8)pixels[i]);
            }
            if (count & 1)
            {
                put(0);
            }
        }
    }

private:
    cBuffer& m_buffer;
    uint32   m_pos;
};

void codecEncodeRle(const cRasterSurface& surface, uint32 compression, cBuffer& stream)
{
    uint32 width = surface.getWidth();
    uint32 height = surface.getHeight();
    bool rle4 = (compression == RASTER_BI_RLE4);
    if (rle4 ? (surface.getBitsPerPixel() != 4) : (surface.getBitsPerPixel() != 8))
    {
        CODEC_FAIL();
    }

    cSArray<uint32> values;
    values.changeSize(width);
    cRleWriter writer(stream, width, height);
    uint32* v = values.getBuffer();

    for (uint32 i = 0; i < height; i++)
    {
        // File row i is the surface row (height - 1 - i)
        if (!surface.readSpan(0, (int32)(height - 1 - i), width, v))
        {
            CODEC_FAIL();
        }
        uint32 x = 0;
        while (x < width)
        {
            uint32 r = 1;
            while ((x + r < width) && (r < 255) && (v[x + r] == v[x]))
            {
                r++;
            }
            if (r >= 2)
            {
                uint8 value = (uint8)v[x];
                writer.run(r, rle4 ? (uint8)((value << 4) | value) : value);
                x += r;
                continue;
            }

            // A literal: pixels up to the start of the next run of two
            uint32 m = 1;
            while ((x + m < width) && (m < 255))
            {
                if ((x + m + 1 < width) && (v[x + m] == v[x + m + 1]))
                {
                    break;
                }
                m++;
            }
            if (m < RLE_MIN_ABSOLUTE)
            {
                for (uint32 k = 0; k < m; k++)
                {
                    uint8 value = (uint8)v[x + k];
                    writer.run(1, rle4 ? (uint8)(value << 4) : value);
                }
            }
            else
            {
                writer.absolute(v + x, m, rle4);
            }
            x += m;
        }
        // End of line: the escape pair 0, 0
        writer.put(0);
        writer.put(RLE_ESCAPE_EOL);
    }
    writer.put(0);
    writer.put(RLE_ESCAPE_EOB);
    writer.finish();
}
