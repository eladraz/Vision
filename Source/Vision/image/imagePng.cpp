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

/**
 * @file imagePng.cpp
 * @brief Decode PNG images.
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/imagePng.h"
#include "xStl/utils/move.h"
#include "Vision/image/internal/imageInput.h"
#include "Vision/internal/inflate.h"

namespace
{
    /** @brief PNG sample, chunk and compressed scanline operations. */
    class cPNGScanData
    {
    public:
        /** @brief Read a big-endian chunk value. */
        static uint32 be32(const uint8* p)
        {
            return ((uint32)p[0] << 24) | ((uint32)p[1] << 16) | ((uint32)p[2] << 8) | p[3];
        }
        /** @brief Read a sample at the specified bit depth. */
        static uint32 sampleAt(const uint8* row, uint32 index, uint8 depth)
        {
            if (depth == 16) return ((uint32)row[index * 2] << 8) | row[index * 2 + 1];
            if (depth == 8) return row[index];
            uint32 bit = index * depth, shift = 8 - depth - (bit & 7), mask = (1u << depth) - 1;
            return (row[bit >> 3] >> shift) & mask;
        }
        /** @brief Scale a sample to eight bits. */
        static uint8 scaleSample(uint32 v, uint8 depth)
        {
            uint32 max = (depth == 16) ? 65535 : ((1u << depth) - 1);
            return (uint8)((v * 255 + max / 2) / max);
        }
        // PNG IDAT chunks form one zlib stream. Verify the wrapper, exact
        // decoded size, DEFLATE consumption and Adler-32 before applying filters.
        /** @brief Inflate scanlines and verify the zlib checksum. */
        static bool readPixels(const cBuffer& compressed, cArray<uint8>& raw, uint32 size)
        {
            uint32 count = compressed.getSize();
            const uint8* in = compressed.getBuffer();
            if (count < 6 || (in[0] & 15) != 8 || (in[0] >> 4) > 7 || (uint32(in[0]) * 256 + in[1]) % 31 ||
                (in[1] & 32))
                return false;
            raw.reserve(size);
            if (cVisionInflate::decode(raw, in + 2, count - 6, size) != count - 6 || raw.getSize() != size)
                return false;
            uint32 low = 1, high = 0;
            for (uint32 i = 0; i < size; ++i)
            {
                low = (low + raw[i]) % 65521;
                high = (high + low) % 65521;
            }
            return ((high << 16) | low) == be32(in + count - 4);
        }

    };

    /** @brief Origin and sample spacing for a plain or Adam7 pass. */
    struct cScan
    {
        uint32 left, top, stepX, stepY;
        /** @brief Count samples in a pass row for this image width. */
        uint32 columns(uint32 width) const { return (width + stepX - 1 - left) / stepX; }
        /** @brief Count pass rows for this image height. */
        uint32 rows(uint32 height) const { return (height + stepY - 1 - top) / stepY; }
    };
    static const cScan scans[] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                                  {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}, {0, 0, 1, 1}};
} // namespace

cPNGImage::cPNGImage() {}

cPNGImage::cPNGImage(basicInput& stream, uint32 maxPixels)
{
    loadPng(stream, maxPixels);
}

void cPNGImage::loadPng(basicInput& stream, uint32 maxPixels)
{
    cImageStreamReader::load(stream, *this, maxPixels);
}

bool cPNGImage::decode(const cBuffer& input, cImage& output, uint32 maxPixels)
{
    const uint32 n = input.getSize();
    if (!maxPixels || n < 8 || n > 16 * 1024 * 1024) return false;
    XSTL_TRY
    {
        const uint8* p = input.getBuffer();
        static const uint8 sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
        for (uint32 i = 0; i < 8; i++)
            if (p[i] != sig[i]) return false;
        uint32 w = 0, h = 0;
        uint8 depth = 0, type = 0;
        bool interlace = false;
        bool gotHeader = false, gotEnd = false, gotData = false, dataEnded = false;
        cBuffer compressed, palette, trans;
        compressed.setPageSize(65536);
        bool havePalette = false, haveTransparency = false;
        uint32 at = 8;
        while (at < n)
        {
            if (n - at < 12) return false;
            uint32 len = cPNGScanData::be32(p + at);
            if (len > n - at - 12) return false;
            const uint8* name = p + at + 4;
            const uint8* data = name + 4;
            uint32 crc = cPNGScanData::be32(data + len);
            if (cVisionInflate::crc32(name, len + 4) != crc) return false;
            bool imageData = name[0] == 'I' && name[1] == 'D' && name[2] == 'A' && name[3] == 'T';
            if (gotData && !imageData) dataEnded = true;
            if (name[0] == 'I' && name[1] == 'H' && name[2] == 'D' && name[3] == 'R')
            {
                if (gotHeader || at != 8 || len != 13) return false;
                w = cPNGScanData::be32(data);
                h = cPNGScanData::be32(data + 4);
                depth = data[8];
                type = data[9];
                bool validDepth =
                    (type == 0 &&
                     (depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) ||
                    (type == 2 && (depth == 8 || depth == 16)) ||
                    (type == 3 && (depth == 1 || depth == 2 || depth == 4 || depth == 8)) ||
                    ((type == 4 || type == 6) && (depth == 8 || depth == 16));
                if (!w || !h || w > 16384 || h > 16384 || (uint64)w * h > maxPixels ||
                    (uint64)w * h > 16000000 || !validDepth || data[10] || data[11] || data[12] > 1)
                    return false;
                interlace = data[12] != 0;
                gotHeader = true;
            }
            else if (name[0] == 'P' && name[1] == 'L' && name[2] == 'T' && name[3] == 'E')
            {
                if (!gotHeader || gotData || havePalette || haveTransparency ||
                    (type == 3 && len > 3u * (1u << depth)) || (type != 2 && type != 3 && type != 6) ||
                    !len || len > 768 || len % 3)
                    return false;
                havePalette = true;
                palette.changeSize(len);
                for (uint32 i = 0; i < len; i++)
                    palette[i] = data[i];
            }
            else if (name[0] == 't' && name[1] == 'R' && name[2] == 'N' && name[3] == 'S')
            {
                if (!gotHeader || gotData || haveTransparency || type == 4 || type == 6 ||
                    ((type == 0 && len != 2) || (type == 2 && len != 6) ||
                     (type == 3 && (!havePalette || !len || len > palette.getSize() / 3))))
                    return false;
                haveTransparency = true;
                trans.changeSize(len);
                for (uint32 i = 0; i < len; i++)
                    trans[i] = data[i];
            }
            else if (imageData)
            {
                if (!gotHeader || dataEnded) return false;
                gotData = true;
                uint32 old = compressed.getSize();
                if (len > 16 * 1024 * 1024 - old) return false;
                compressed.changeSize(old + len);
                for (uint32 i = 0; i < len; i++)
                    compressed[old + i] = data[i];
            }
            else if (name[0] == 'I' && name[1] == 'E' && name[2] == 'N' && name[3] == 'D')
            {
                if (len || !gotData) return false;
                gotEnd = true;
                if (at + 12 != n) return false;
                break;
            }
            else if ((name[0] & 32) == 0)
                return false;
            at += len + 12;
        }
        if (!gotHeader || !gotData || !gotEnd || (type == 3 && !palette.getSize())) return false;
        uint32 channels = (type == 6) ? 4 : (type == 2) ? 3 : (type == 4) ? 2 : 1;
        const uint32 first = interlace ? 0 : 7, end = interlace ? 7 : 8;
        uint32 rawSize = 0;
        const uint32 bpp = (channels * depth + 7) / 8;
        for (uint32 pass = first; pass < end; ++pass)
        {
            uint32 columns = scans[pass].columns(w);
            if (columns) rawSize += scans[pass].rows(h) * (1 + (columns * channels * depth + 7) / 8);
        }
        cArray<uint8> raw;
        if (!cPNGScanData::readPixels(compressed, raw, rawSize)) return false;
        cImage result;
        result.createNewImage(w, h, 32, 4);
        uint32 offset = 0;
        for (uint32 pass = first; pass < end; ++pass)
        {
            const cScan& scan = scans[pass];
            uint32 columns = scan.columns(w);
            if (!columns) continue;
            uint32 rowBytes = (columns * channels * depth + 7) / 8, srcStride = rowBytes + 1;
            for (uint32 y = 0; y < scan.rows(h); y++)
            {
                uint8* row = raw.getBuffer() + offset;
                offset += srcStride;
                uint8 filter = *row++;
                uint8* dst = result.getLine(scan.top + y * scan.stepY);
                if (filter > 4) return false;
                for (uint32 x = 0; x < rowBytes; x++)
                {
                    uint32 left = x >= bpp ? row[x - bpp] : 0, above = y ? (row - srcStride)[x] : 0,
                           ul = (y && x >= bpp) ? (row - srcStride)[x - bpp] : 0, v = row[x];
                    if (filter == 1)
                        v += left;
                    else if (filter == 2)
                        v += above;
                    else if (filter == 3)
                        v += (left + above) >> 1;
                    else if (filter == 4)
                    {
                        int32 q = (int32)left + (int32)above - (int32)ul,
                              pa = q > (int32)left ? q - (int32)left : (int32)left - q,
                              pb = q > (int32)above ? q - (int32)above : (int32)above - q,
                              pc = q > (int32)ul ? q - (int32)ul : (int32)ul - q;
                        v += pa <= pb && pa <= pc ? left : pb <= pc ? above : ul;
                    }
                    row[x] = (uint8)v;
                }
                for (uint32 x = 0; x < columns; x++)
                {
                    uint32 r = 0, g = 0, b = 0, a = 255, s0 = cPNGScanData::sampleAt(row, x * channels, depth),
                           s1 = channels > 1 ? cPNGScanData::sampleAt(row, x * channels + 1, depth) : 0,
                           s2 = channels > 2 ? cPNGScanData::sampleAt(row, x * channels + 2, depth) : 0,
                           s3 = channels > 3 ? cPNGScanData::sampleAt(row, x * channels + 3, depth) : 0;
                    if (type == 6)
                    {
                        r = cPNGScanData::scaleSample(s0, depth);
                        g = cPNGScanData::scaleSample(s1, depth);
                        b = cPNGScanData::scaleSample(s2, depth);
                        a = cPNGScanData::scaleSample(s3, depth);
                    }
                    else if (type == 2)
                    {
                        r = cPNGScanData::scaleSample(s0, depth);
                        g = cPNGScanData::scaleSample(s1, depth);
                        b = cPNGScanData::scaleSample(s2, depth);
                        if (trans.getSize() && s0 == ((uint32)trans[0] << 8 | trans[1]) &&
                            s1 == ((uint32)trans[2] << 8 | trans[3]) &&
                            s2 == ((uint32)trans[4] << 8 | trans[5]))
                            a = 0;
                    }
                    else if (type == 3)
                    {
                        uint32 ix = s0;
                        if (ix * 3 + 2 >= palette.getSize()) return false;
                        r = palette[ix * 3];
                        g = palette[ix * 3 + 1];
                        b = palette[ix * 3 + 2];
                        if (ix < trans.getSize()) a = trans[ix];
                    }
                    else if (type == 4)
                    {
                        r = g = b = cPNGScanData::scaleSample(s0, depth);
                        a = cPNGScanData::scaleSample(s1, depth);
                    }
                    else
                    {
                        r = g = b = cPNGScanData::scaleSample(s0, depth);
                        if (trans.getSize() && s0 == ((uint32)trans[0] << 8 | trans[1])) a = 0;
                    }
                    dst[(scan.left + x * scan.stepX) * 4] = b;
                    dst[(scan.left + x * scan.stepX) * 4 + 1] = g;
                    dst[(scan.left + x * scan.stepX) * 4 + 2] = r;
                    dst[(scan.left + x * scan.stepX) * 4 + 3] = a;
                }
            }
        }
        output.createNewImage(w, h, 32, 4, false);
        output.imageBits = XSTL_MOVE_OR_COPY(result.imageBits);
        return true;
    }
    XSTL_CATCH_ALL
    {
        return false;
    }
}
