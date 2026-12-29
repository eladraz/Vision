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
 * @file imageGif.cpp
 * @brief Decode GIF frames using variable-width LZW codes packed low bit first.
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/image.h"
#include "Vision/image/imageGif.h"
#include "xStl/stream/memoryStream.h"
#include "xStl/utils/move.h"

// Block introducers and the header signatures
#define GIF_EXTENSION_INTRODUCER    0x21
#define GIF_IMAGE_SEPARATOR         0x2C
#define GIF_LZW_MAX_CODE_SIZE       12
#define GIF_LZW_TABLE_SIZE          (1 << GIF_LZW_MAX_CODE_SIZE)

/** @brief Operations used to read and expand a GIF frame. */
class cGIFFrameReader
{
    basicInput& stream;
public:
    /** @brief Bind the cursor to an input stream. */
    explicit cGIFFrameReader(basicInput& input) : stream(input) {}
    /**
     * @brief Read a single byte from the stream
     */
    uint8 readByte()
    {
        uint8 byte;
        stream.pipeReadNotEos(&byte, 1);
        return byte;
    }

    /**
     * @brief Read a little endian 16 bit number from the stream
     */
    uint32 readLe16()
    {
        uint8 buffer[2];
        stream.pipeReadNotEos(buffer, sizeof(buffer));
        return cLittleEndian::readUint16(buffer);
    }

    /**
     * @brief Skip the data sub-blocks, which end with a zero size block
     */
    void skipSubBlocks()
    {
        uint8 chunk[256];
        uint8 size = readByte();
        while (size != 0)
        {
            stream.pipeReadNotEos(chunk, size);
            size = readByte();
        }
    }

    /**
     * @brief Concatenate the data sub-blocks into 'data'. Returns the number of bytes.
     */
    uint32 readDataSubBlocks(cBuffer& data)
    {
        uint32 total = 0;
        data.setPageSize(4096);
        uint8 size = readByte();
        while (size != 0)
        {
            data.changeSize(total + size);
            stream.pipeReadNotEos(data.getBuffer() + total, size);
            total += size;
            size = readByte();
        }
        return total;
    }

    /**
     * @brief Fill the 256 entries palette. The first 'count' entries are read from the
     * RGB table. The rest of the entries are either black, or a gray-scale ramp
     * when there is no table at all ('table' is NULL).
     */
    static void fillPalette(color* palette,
                            const uint8* table,
                            uint32 count)
    {
        for (uint32 i = 0; i < 256; i++)
        {
            if (i < count)
            {
                palette[i].red   = table[i * 3];
                palette[i].green = table[i * 3 + 1];
                palette[i].blue  = table[i * 3 + 2];
            } else if (table == NULL)
            {
                palette[i].red   = (channelFormat)i;
                palette[i].green = (channelFormat)i;
                palette[i].blue  = (channelFormat)i;
            } else
            {
                palette[i].red   = 0;
                palette[i].green = 0;
                palette[i].blue  = 0;
            }
            palette[i].alpha = 0;
        }
    }

    /**
     * @brief Expand the LZW dictionary string of 'code' into 'stack' (the last byte of
     * the string is the first byte of the output). Returns the length of the
     * string, or 0 if the code is invalid.
     */
    static uint32 expandCode(uint32 code,
                             uint32 clearCode,
                             const uint16* prefix,
                             const uint8* suffix,
                             uint8* stack)
    {
        uint32 length = 0;
        // Dictionary entries start after the end-of-information code
        while (code > clearCode + 1)
        {
            if (length >= GIF_LZW_TABLE_SIZE)
            {
                return 0;
            }
            stack[length++] = suffix[code];
            code = prefix[code];
        }
        // The root of every string is a literal (single byte) code
        if (code >= clearCode)
        {
            return 0;
        }
        stack[length++] = (uint8)code;
        return length;
    }

    /**
     * @brief Decode GIF LZW compressed data into 'out'. The decoding stops when the
     * output is full, the end-of-information code is found or the data ends.
     *
     * data        - The LZW compressed data (sub-blocks concatenated)
     * dataSize    - The number of bytes in 'data'
     * minCodeSize - The LZW minimum code size from the image descriptor
     * out         - The output indexes (one byte per pixel)
     * outSize     - The number of pixels to decode
     */
    static bool decodeLzw(const uint8* data,
                          uint32 dataSize,
                          uint32 minCodeSize,
                          uint8* out,
                          uint32 outSize)
    {
        if ((minCodeSize < 1) || (minCodeSize > 8))
        {
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
        }

        uint32 clearCode = 1 << minCodeSize;
        uint32 endCode   = clearCode + 1;
        uint32 codeSize  = minCodeSize + 1;
        uint32 nextCode  = endCode + 1;
        bool   havePrev  = false;
        uint32 prevCode  = 0;

        uint16 prefix[GIF_LZW_TABLE_SIZE];
        uint8  suffix[GIF_LZW_TABLE_SIZE];
        uint8  stack[GIF_LZW_TABLE_SIZE];

        uint32 bitBuffer = 0;
        uint32 bitCount  = 0;
        uint32 position  = 0;
        uint32 outPos    = 0;

        for (;;)
        {
            // Read the next code (LSB first)
            while (bitCount < codeSize)
            {
                if (position >= dataSize)
                {
                    return false;
                }
                bitBuffer |= (uint32)data[position++] << bitCount;
                bitCount += 8;
            }
            uint32 code = bitBuffer & ((1u << codeSize) - 1);
            bitBuffer >>= codeSize;
            bitCount  -= codeSize;

            if (code == clearCode)
            {
                codeSize = minCodeSize + 1;
                nextCode = endCode + 1;
                havePrev = false;
                continue;
            }
            if (code == endCode) return outPos == outSize;
            if (outPos >= outSize) return false;

            // Either a known code, or the one which is about to be added
            // ("KwKwK" case: the string is the previous string plus its first
            // character).
            bool   kwkwk = (code == nextCode);
            uint32 length;
            if (code < nextCode)
            {
                length = expandCode(code, clearCode, prefix, suffix, stack);
            } else if (kwkwk && havePrev)
            {
                length = expandCode(prevCode, clearCode, prefix, suffix, stack);
            } else
            {
                // Corrupted stream
                return false;
            }
            if (length == 0)
            {
                return false;
            }

            uint8 first = stack[length - 1];
            for (uint32 i = length; i > 0; i--)
            {
                if (outPos < outSize)
                {
                    out[outPos] = stack[i - 1];
                }
                outPos++;
            }
            if (kwkwk)
            {
                if (outPos < outSize)
                {
                    out[outPos] = first;
                }
                outPos++;
            }

            // Add the new dictionary entry
            if (havePrev && (nextCode < GIF_LZW_TABLE_SIZE))
            {
                prefix[nextCode] = (uint16)prevCode;
                suffix[nextCode] = first;
                nextCode++;
                if ((nextCode == (1u << codeSize)) && (codeSize < GIF_LZW_MAX_CODE_SIZE))
                {
                    codeSize++;
                }
            }

            prevCode = code;
            havePrev = true;
        }
    }

    /**
     * @brief Build the row order of an interlaced frame. Entry 'i' of 'rows' is the
     * frame row which is stored at the i-th row of the compressed data.
     */
    static void buildInterlaceRows(cSArray<uint32>& rows, uint32 height)
    {
        // The four passes: first row and row step
        static const uint32 passStart[4] = { 0, 4, 2, 1 };
        static const uint32 passStep[4]  = { 8, 8, 4, 2 };

        uint32 index = 0;
        for (uint32 pass = 0; pass < 4; pass++)
        {
            for (uint32 y = passStart[pass]; y < height; y += passStep[pass])
            {
                rows[index++] = y;
            }
        }
    }

};

cGIFImage::cGIFImage()
{
}

cGIFImage::cGIFImage(basicInput& stream, uint32 imageNumber /* = 0*/)
{
    loadGif(stream, imageNumber);
}

// A non-zero budget selects the strict first-frame BGRA path.
void cGIFImage::readFrame(basicInput& stream, uint32 imageNumber, cImage& output, uint32 budget)
{
    cGIFFrameReader reader(stream);
    // Signature: "GIF87a" or "GIF89a"
    uint8 signature[6];
    stream.pipeReadNotEos(signature, sizeof(signature));
    if ((signature[0] != 'G') || (signature[1] != 'I') || (signature[2] != 'F') ||
        (signature[3] != '8') || (signature[5] != 'a') ||
        ((signature[4] != '7') && (signature[4] != '9')))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }

    // Logical screen descriptor
    uint32 screenWidth  = reader.readLe16();
    uint32 screenHeight = reader.readLe16();
    uint8  screenPacked = reader.readByte();
    uint8  background   = reader.readByte();
    reader.readByte();   // Pixel aspect ratio, unused

    bool   hasGlobalTable = (screenPacked & 0x80) != 0;
    uint32 globalEntries  = 2u << (screenPacked & 0x07);
    cBuffer globalTable;
    if (hasGlobalTable)
    {
        globalTable.changeSize(globalEntries * 3);
        stream.pipeReadNotEos(globalTable.getBuffer(), globalEntries * 3);
    }

    // Skip the extensions and the frames before the requested frame. The
    // descriptor of the requested frame is kept for the decoding below.
    uint32 frameLeft   = 0;
    uint32 frameTop    = 0;
    uint32 frameWidth  = 0;
    uint32 frameHeight = 0;
    bool   interlaced  = false;
    bool   hasLocalTable = false;
    uint32 localEntries  = 0;
    uint8  minCodeSize   = 0;
    cBuffer localTable;
    cBuffer compressed;
    uint32 compressedSize = 0;

    int transparent = -1;
    uint32 frameIndex = 0;
    for (;;)
    {
        uint8 introducer = reader.readByte();
        if (introducer == GIF_EXTENSION_INTRODUCER)
        {
            uint8 label = reader.readByte();
            if (budget && label == 0xF9)
            {
                if (reader.readByte() != 4) XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
                uint8 flags = reader.readByte();
                reader.readLe16(); // Delay
                uint8 index = reader.readByte();
                transparent = (flags & 1) ? int(index) : -1;
                if (reader.readByte()) XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            }
            else reader.skipSubBlocks();
            continue;
        }
        if (introducer != GIF_IMAGE_SEPARATOR)
        {
            // Trailer, or garbage, before the requested frame
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
        }

        // Image descriptor of the frame
        frameLeft   = reader.readLe16();
        frameTop    = reader.readLe16();
        frameWidth  = reader.readLe16();
        frameHeight = reader.readLe16();
        uint8 framePacked = reader.readByte();

        hasLocalTable = (framePacked & 0x80) != 0;
        interlaced    = (framePacked & 0x40) != 0;
        localEntries  = 2u << (framePacked & 0x07);
        if (hasLocalTable)
        {
            localTable.changeSize(localEntries * 3);
            stream.pipeReadNotEos(localTable.getBuffer(), localEntries * 3);
        }

        // The LZW data of the frame
        minCodeSize = reader.readByte();
        if (frameIndex == imageNumber)
        {
            compressedSize = reader.readDataSubBlocks(compressed);
            break;
        }
        reader.skipSubBlocks();
        frameIndex++;
    }

    // The palette of the frame: local table, global table or gray-scale
    const uint8* table = NULL;
    uint32 tableEntries = 0;
    if (hasLocalTable)
    {
        table = localTable.getBuffer();
        tableEntries = localEntries;
    } else if (hasGlobalTable)
    {
        table = globalTable.getBuffer();
        tableEntries = globalEntries;
    }

    if (budget && (!table || !screenWidth || !screenHeight ||
        screenWidth > 16384 || screenHeight > 16384 || screenWidth * screenHeight > budget ||
        !frameWidth || !frameHeight || frameLeft + frameWidth > screenWidth ||
        frameTop + frameHeight > screenHeight || !compressedSize || minCodeSize < 2))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    // A broken logical screen size is replaced by the size of the frame
    if (screenWidth == 0)
    {
        screenWidth = frameLeft + frameWidth;
    }
    if (screenHeight == 0)
    {
        screenHeight = frameTop + frameHeight;
    }
    if ((screenWidth == 0) || (screenHeight == 0))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }

    // The output image is the size of the logical screen. The frame is drawn
    // on top of the background color.
    cImage result;
    result.createNewImage(screenWidth, screenHeight, budget ? 32 : 8);
    result.imageDirection = false;
    if (!budget) cGIFFrameReader::fillPalette(result.imagePalette.getBuffer(), table, tableEntries);

    uint8 backgroundIndex = hasGlobalTable ? background : 0;
    uint8* bits = result.imageBits.getBuffer();
    for (uint32 i = 0; i < result.imageBits.getSize(); i++)
    {
        bits[i] = budget ? 0 : backgroundIndex;
    }

    uint64 framePixels = (uint64)frameWidth * frameHeight;
    if (framePixels > 0x7FFFFFFF)
    {
        XSTL_THROW(cException, EXCEPTION_OUT_OF_MEM);
    }
    if (framePixels != 0)
    {
        // Decode into the frame indexes (in the compressed data order)
        cBuffer indexes;
        indexes.changeSize((uint32)framePixels);
        uint8* frameBits = indexes.getBuffer();
        for (uint32 i = 0; i < (uint32)framePixels; i++)
        {
            frameBits[i] = 0;
        }
        if (!cGIFFrameReader::decodeLzw(compressed.getBuffer(), compressedSize, minCodeSize,
                       frameBits, (uint32)framePixels) && budget)
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

        // Place the rows on the screen (interlaced frames are reordered)
        cSArray<uint32> rows(interlaced ? frameHeight : 0);
        if (interlaced)
        {
            cGIFFrameReader::buildInterlaceRows(rows, frameHeight);
        }

        for (uint32 r = 0; r < frameHeight; r++)
        {
            uint32 y       = interlaced ? rows[r] : r;
            uint32 screenY = frameTop + y;
            if (screenY >= screenHeight)
            {
                continue;
            }
            uint8*       dst = result.getLine(screenY);
            const uint8* src = frameBits + (uint64)r * frameWidth;
            for (uint32 x = 0; x < frameWidth; x++)
            {
                uint32 screenX = frameLeft + x;
                if (budget)
                {
                    uint32 index = src[x];
                    if (index >= tableEntries) XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
                    uint8* pixel = dst + 4 * screenX;
                    pixel[0] = table[3 * index + 2];
                    pixel[1] = table[3 * index + 1];
                    pixel[2] = table[3 * index];
                    pixel[3] = int(index) == transparent ? 0 : 255;
                }
                else if (screenX < screenWidth)
                {
                    dst[screenX] = src[x];
                }
            }
        }
    }

    if (!budget) output = result;
    else
    {
        output.createNewImage(screenWidth, screenHeight, 32, 4, false);
        output.imageBits = XSTL_MOVE_OR_COPY(result.imageBits);
    }
}

void cGIFImage::loadGif(basicInput& stream, uint32 imageNumber)
{
    readFrame(stream, imageNumber, *this, 0);
}

bool cGIFImage::decode(const cBuffer& encoded, cImage& output, uint32 maxPixels)
{
    if (!maxPixels || !encoded.getSize() || encoded.getSize() > 16 * 1024 * 1024) return false;
    XSTL_TRY
    {
        cMemoryStream stream(encoded);
        readFrame(stream, 0, output, maxPixels > 16000000 ? 16000000 : maxPixels);
        return true;
    }
    XSTL_CATCH_ALL { return false; }
}
