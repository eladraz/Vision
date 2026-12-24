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
 * fontInflate.cpp
 *
 * cFontLoader::gunzip: one gzip member
 * (RFC 1952) around a deflate stream (RFC 1951). Stored, fixed and dynamic
 * Huffman blocks; the CRC-32 and the size of the output are verified. The
 * decoder is the classic "puff" structure (code counts and symbols per code
 * length), with bounds checks on every read. No zlib: the installed X fonts
 * are *.pcf.gz and the loader must stay free of external code.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontLoader.h"

// A canonical Huffman code: the number of codes of each length and the symbols sorted by code.
struct inflateHuffman
{
    uint16 count[16];
    uint16 symbol[320];
};

// The bit reader and the output of one member.
struct inflateState
{
    const uint8* in;
    uint32 inSize;
    uint32 inPos;
    uint32 bitBuf;
    uint32 bitCnt;
    cArray<uint8>* out;
    uint32 maxOutput;
};

static const uint16 kLengthBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8 kLengthExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16 kDistBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                      257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
                                      8193, 12289, 16385, 24577 };
static const uint8 kDistExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                      7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
static const uint8 kCodeLengthOrder[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2,
                                            14, 1, 15 };

static void inflateFail()
{
    XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
}

// Read n bits, least significant first.
static uint32 getBits(inflateState& s, uint32 n)
{
    while (s.bitCnt < n)
    {
        if (s.inPos >= s.inSize)
            inflateFail();
        s.bitBuf |= (uint32)s.in[s.inPos++] << s.bitCnt;
        s.bitCnt += 8;
    }
    uint32 value = s.bitBuf & ((1u << n) - 1);
    s.bitBuf >>= n;
    s.bitCnt -= n;
    return value;
}

// Build the canonical code. Returns 0 for a complete code, 1 for an incomplete one,
// and fails on an over-subscribed one.
static int buildHuffman(inflateHuffman& h, const uint8* length, uint32 n)
{
    for (uint32 len = 0; len < 16; len++)
        h.count[len] = 0;
    for (uint32 i = 0; i < n; i++)
        h.count[length[i]]++;
    if (h.count[0] == n)
        return 0;     // no codes: decoding fails
    int32 left = 1;
    for (uint32 len = 1; len < 16; len++)
    {
        left <<= 1;
        left -= h.count[len];
        if (left < 0)
            inflateFail();
    }
    uint16 offs[16];
    offs[1] = 0;
    for (uint32 len = 1; len < 15; len++)
        offs[len + 1] = (uint16)(offs[len] + h.count[len]);
    for (uint32 i = 0; i < n; i++)
    {
        if (length[i] != 0)
            h.symbol[offs[length[i]]++] = (uint16)i;
    }
    return (left > 0) ? 1 : 0;
}

// Decode one symbol, reading the code one bit at a time.
static uint32 decodeSymbol(inflateState& s, const inflateHuffman& h)
{
    int32 code = 0;
    int32 first = 0;
    int32 index = 0;
    for (uint32 len = 1; len < 16; len++)
    {
        code |= (int32)getBits(s, 1);
        int32 count = h.count[len];
        if (code - count < first)
            return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    inflateFail();
    return 0;
}

// Append one byte to the output, bounded by maxOutput.
static void emit(inflateState& s, uint8 value)
{
    if (s.out->getSize() >= s.maxOutput)
        inflateFail();
    s.out->append(value);
}

// The literal, length and distance codes of one compressed block.
static void inflateCodes(inflateState& s, const inflateHuffman& lit, const inflateHuffman& dist)
{
    while (true)
    {
        uint32 symbol = decodeSymbol(s, lit);
        if (symbol < 256)
        {
            emit(s, (uint8)symbol);
            continue;
        }
        if (symbol == 256)
            return;
        symbol -= 257;
        if (symbol >= 29)
            inflateFail();
        uint32 length = kLengthBase[symbol] + getBits(s, kLengthExtra[symbol]);

        uint32 dsym = decodeSymbol(s, dist);
        if (dsym >= 30)
            inflateFail();
        uint32 distance = kDistBase[dsym] + getBits(s, kDistExtra[dsym]);
        if (distance > s.out->getSize())
            inflateFail();
        uint32 from = s.out->getSize() - distance;
        for (uint32 i = 0; i < length; i++)
        {
            uint8 value = (*s.out)[from + i];
            emit(s, value);
        }
    }
}

// The code lengths of a dynamic block (symbols 16, 17, 18 repeat or zero-fill).
static void readDynamicCodes(inflateState& s, inflateHuffman& lit, inflateHuffman& dist)
{
    uint32 nlen = getBits(s, 5) + 257;
    uint32 ndist = getBits(s, 5) + 1;
    uint32 ncode = getBits(s, 4) + 4;
    if (nlen > 286 || ndist > 30)
        inflateFail();

    uint8 lengths[320];
    for (uint32 i = 0; i < 19; i++)
        lengths[i] = 0;
    for (uint32 i = 0; i < ncode; i++)
        lengths[kCodeLengthOrder[i]] = (uint8)getBits(s, 3);
    inflateHuffman codes;
    if (buildHuffman(codes, lengths, 19) != 0 && (19 - codes.count[0]) != 1)
        inflateFail();

    uint32 index = 0;
    uint32 total = nlen + ndist;
    while (index < total)
    {
        uint32 symbol = decodeSymbol(s, codes);
        if (symbol < 16)
        {
            lengths[index++] = (uint8)symbol;
            continue;
        }
        uint8 value = 0;
        uint32 repeat;
        if (symbol == 16)
        {
            if (index == 0)
                inflateFail();
            value = lengths[index - 1];
            repeat = 3 + getBits(s, 2);
        }
        else if (symbol == 17)
        {
            repeat = 3 + getBits(s, 3);
        }
        else
        {
            repeat = 11 + getBits(s, 7);
        }
        if (index + repeat > total)
            inflateFail();
        while (repeat-- > 0)
            lengths[index++] = value;
    }
    if (lengths[256] == 0)
        inflateFail();

    if (buildHuffman(lit, lengths, nlen) != 0 && (nlen - lit.count[0]) != 1)
        inflateFail();
    if (buildHuffman(dist, lengths + nlen, ndist) != 0 && (ndist - dist.count[0]) != 1)
        inflateFail();
}

// The fixed Huffman codes of block type 1.
static void fixedCodes(inflateHuffman& lit, inflateHuffman& dist)
{
    uint8 lengths[320];
    uint32 i = 0;
    for (; i < 144; i++)
        lengths[i] = 8;
    for (; i < 256; i++)
        lengths[i] = 9;
    for (; i < 280; i++)
        lengths[i] = 7;
    for (; i < 288; i++)
        lengths[i] = 8;
    buildHuffman(lit, lengths, 288);
    for (i = 0; i < 30; i++)
        lengths[i] = 5;
    buildHuffman(dist, lengths, 30);
}

// Stored block: skip to a byte boundary, LEN and NLEN, then the bytes.
static void storedBlock(inflateState& s)
{
    s.bitBuf = 0;
    s.bitCnt = 0;
    if (s.inPos + 4 > s.inSize)
        inflateFail();
    uint32 len = s.in[s.inPos] | ((uint32)s.in[s.inPos + 1] << 8);
    uint32 nlen = s.in[s.inPos + 2] | ((uint32)s.in[s.inPos + 3] << 8);
    if (nlen != (~len & 0xFFFF))
        inflateFail();
    s.inPos += 4;
    if (s.inPos + len > s.inSize)
        inflateFail();
    for (uint32 i = 0; i < len; i++)
        emit(s, s.in[s.inPos + i]);
    s.inPos += len;
}

// CRC-32 (polynomial 0xEDB88320) of a buffer.
static uint32 crc32Of(const cArray<uint8>& data)
{
    uint32 crc = 0xFFFFFFFF;
    for (uint32 i = 0; i < data.getSize(); i++)
    {
        crc ^= data[i];
        for (uint32 bit = 0; bit < 8; bit++)
            crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : (crc >> 1);
    }
    return ~crc;
}

// Skip a NUL terminated field of the header.
static void skipString(const uint8* data, uint32 size, uint32& pos)
{
    while (pos < size && data[pos] != 0)
        pos++;
    if (pos >= size)
        inflateFail();
    pos++;
}

void cFontLoader::gunzip(cArray<uint8>& out, const uint8* data, uint32 size, uint32 maxOutput)
{
    if (size < 10 || data[0] != 0x1F || data[1] != 0x8B || data[2] != 8)
        inflateFail();
    uint8 flags = data[3];
    if (flags & 0xE0)
        inflateFail();
    uint32 pos = 10;
    if (flags & 4)     // FEXTRA
    {
        if (pos + 2 > size)
            inflateFail();
        uint32 xlen = data[pos] | ((uint32)data[pos + 1] << 8);
        pos += 2 + xlen;
        if (pos > size)
            inflateFail();
    }
    if (flags & 8)     // FNAME
        skipString(data, size, pos);
    if (flags & 16)    // FCOMMENT
        skipString(data, size, pos);
    if (flags & 2)     // FHCRC: skipped, not verified
    {
        pos += 2;
        if (pos > size)
            inflateFail();
    }

    cArray<uint8> result;
    inflateState s;
    s.in = data;
    s.inSize = size;
    s.inPos = pos;
    s.bitBuf = 0;
    s.bitCnt = 0;
    s.out = &result;
    s.maxOutput = maxOutput;

    uint32 last = 0;
    do
    {
        last = getBits(s, 1);
        uint32 type = getBits(s, 2);
        if (type == 0)
        {
            storedBlock(s);
        }
        else if (type == 1)
        {
            inflateHuffman lit, dist;
            fixedCodes(lit, dist);
            inflateCodes(s, lit, dist);
        }
        else if (type == 2)
        {
            inflateHuffman lit, dist;
            readDynamicCodes(s, lit, dist);
            inflateCodes(s, lit, dist);
        }
        else
        {
            inflateFail();
        }
    } while (last == 0);

    // The trailer starts at the next unread byte; the bit buffer holds only padding.
    if (s.inPos + 8 > size)
        inflateFail();
    const uint8* t = data + s.inPos;
    uint32 crc = (uint32)t[0] | ((uint32)t[1] << 8) | ((uint32)t[2] << 16) | ((uint32)t[3] << 24);
    uint32 isize = (uint32)t[4] | ((uint32)t[5] << 8) | ((uint32)t[6] << 16) | ((uint32)t[7] << 24);
    if (crc != crc32Of(result) || isize != result.getSize())
        inflateFail();

    out = result;
}
