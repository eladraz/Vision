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
 * @file inflate.cpp
 * @brief Decode bounded DEFLATE streams.
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/internal/inflate.h"

// A canonical Huffman code: the number of codes of each length and the symbols sorted by code.
struct cInflateHuffman
{
    uint16 count[16];
    uint16 symbol[320];
    /** @brief Build canonical codes from n code lengths. Returns 1 for an incomplete code. */
    int build(const uint8* length, uint32 n);
};

// The bit reader and the output of one member.
struct cInflateState
{
    const uint8* in;
    uint32 inSize;
    uint32 inPos;
    uint32 bitBuf;
    uint32 bitCnt;
    cArray<uint8>* out;
    uint32 maxOutput;
    /** @brief Read n least-significant-first bits. */
    uint32 getBits(uint32 n);
    /** @brief Decode a symbol using the supplied canonical table. */
    uint32 decodeSymbol(const cInflateHuffman& h);
    /** @brief Append a byte within the output limit. */
    void emit(uint8 value);
    /** @brief Decode literals and back-references using the supplied tables. */
    void inflateCodes(const cInflateHuffman& lit, const cInflateHuffman& dist);
    /** @brief Read the dynamic literal and distance tables. */
    void readDynamicCodes(cInflateHuffman& lit, cInflateHuffman& dist);
    /** @brief Read an uncompressed block. */
    void storedBlock();
    /** @brief Construct the fixed literal and distance tables. */
    static void fixedCodes(cInflateHuffman& lit, cInflateHuffman& dist);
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

void cVisionInflate::fail()
{
    XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
}

// Read n bits, least significant first.
uint32 cInflateState::getBits(uint32 n)
{
    while (bitCnt < n)
    {
        if (inPos >= inSize)
            cVisionInflate::fail();
        bitBuf |= (uint32)in[inPos++] << bitCnt;
        bitCnt += 8;
    }
    uint32 value = bitBuf & ((1u << n) - 1);
    bitBuf >>= n;
    bitCnt -= n;
    return value;
}

// Build the canonical code. Returns 0 for a complete code, 1 for an incomplete one,
// and fails on an over-subscribed one.
int cInflateHuffman::build(const uint8* length, uint32 n)
{
    for (uint32 len = 0; len < 16; len++)
        count[len] = 0;
    for (uint32 i = 0; i < n; i++)
        count[length[i]]++;
    if (count[0] == n)
        return 0;     // no codes: decoding fails
    int32 left = 1;
    for (uint32 len = 1; len < 16; len++)
    {
        left <<= 1;
        left -= count[len];
        if (left < 0)
            cVisionInflate::fail();
    }
    uint16 offs[16];
    offs[1] = 0;
    for (uint32 len = 1; len < 15; len++)
        offs[len + 1] = (uint16)(offs[len] + count[len]);
    for (uint32 i = 0; i < n; i++)
    {
        if (length[i] != 0)
            symbol[offs[length[i]]++] = (uint16)i;
    }
    return (left > 0) ? 1 : 0;
}

// Decode one symbol, reading the code one bit at a time.
uint32 cInflateState::decodeSymbol(const cInflateHuffman& h)
{
    int32 code = 0;
    int32 first = 0;
    int32 index = 0;
    for (uint32 len = 1; len < 16; len++)
    {
        code |= (int32)getBits(1);
        int32 count = h.count[len];
        if (code - count < first)
            return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    cVisionInflate::fail();
    return 0;
}

// Append one byte to the output, bounded by maxOutput.
void cInflateState::emit(uint8 value)
{
    if (out->getSize() >= maxOutput)
        cVisionInflate::fail();
    out->append(value);
}

// The literal, length and distance codes of one compressed block.
void cInflateState::inflateCodes(const cInflateHuffman& lit, const cInflateHuffman& dist)
{
    while (true)
    {
        uint32 symbol = decodeSymbol(lit);
        if (symbol < 256)
        {
            emit((uint8)symbol);
            continue;
        }
        if (symbol == 256)
            return;
        symbol -= 257;
        if (symbol >= 29)
            cVisionInflate::fail();
        uint32 length = kLengthBase[symbol] + getBits(kLengthExtra[symbol]);

        uint32 dsym = decodeSymbol(dist);
        if (dsym >= 30)
            cVisionInflate::fail();
        uint32 distance = kDistBase[dsym] + getBits(kDistExtra[dsym]);
        if (distance > out->getSize())
            cVisionInflate::fail();
        uint32 from = out->getSize() - distance;
        for (uint32 i = 0; i < length; i++)
        {
            uint8 value = (*out)[from + i];
            emit(value);
        }
    }
}

// The code lengths of a dynamic block (symbols 16, 17, 18 repeat or zero-fill).
void cInflateState::readDynamicCodes(cInflateHuffman& lit, cInflateHuffman& dist)
{
    uint32 nlen = getBits(5) + 257;
    uint32 ndist = getBits(5) + 1;
    uint32 ncode = getBits(4) + 4;
    if (nlen > 286 || ndist > 30)
        cVisionInflate::fail();

    uint8 lengths[320];
    for (uint32 i = 0; i < 19; i++)
        lengths[i] = 0;
    for (uint32 i = 0; i < ncode; i++)
        lengths[kCodeLengthOrder[i]] = (uint8)getBits(3);
    cInflateHuffman codes;
    if (codes.build(lengths, 19) != 0 && (19 - codes.count[0]) != 1)
        cVisionInflate::fail();

    uint32 index = 0;
    uint32 total = nlen + ndist;
    while (index < total)
    {
        uint32 symbol = decodeSymbol(codes);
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
                cVisionInflate::fail();
            value = lengths[index - 1];
            repeat = 3 + getBits(2);
        }
        else if (symbol == 17)
        {
            repeat = 3 + getBits(3);
        }
        else
        {
            repeat = 11 + getBits(7);
        }
        if (index + repeat > total)
            cVisionInflate::fail();
        while (repeat-- > 0)
            lengths[index++] = value;
    }
    if (lengths[256] == 0)
        cVisionInflate::fail();

    if (lit.build(lengths, nlen) != 0 && (nlen - lit.count[0]) != 1)
        cVisionInflate::fail();
    if (dist.build(lengths + nlen, ndist) != 0 && (ndist - dist.count[0]) != 1)
        cVisionInflate::fail();
}

// The fixed Huffman codes of block type 1.
void cInflateState::fixedCodes(cInflateHuffman& lit, cInflateHuffman& dist)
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
    lit.build(lengths, 288);
    for (i = 0; i < 30; i++)
        lengths[i] = 5;
    dist.build(lengths, 30);
}

// Stored block: skip to a byte boundary, LEN and NLEN, then the byte
void cInflateState::storedBlock()
{
    bitBuf = 0;
    bitCnt = 0;
    if (inSize - inPos < 4)
        cVisionInflate::fail();
    uint32 len = in[inPos] | ((uint32)in[inPos + 1] << 8);
    uint32 nlen = in[inPos + 2] | ((uint32)in[inPos + 3] << 8);
    if (nlen != (~len & 0xFFFF))
        cVisionInflate::fail();
    inPos += 4;
    if (inSize - inPos < len)
        cVisionInflate::fail();
    for (uint32 i = 0; i < len; i++)
        emit(in[inPos + i]);
    inPos += len;
}

// CRC-32 (polynomial 0xEDB88320) of a buffer.
uint32 cVisionInflate::crc32(const uint8* data, uint32 size)
{
    uint32 crc = 0xFFFFFFFF;
    for (uint32 i = 0; i < size; i++)
    {
        crc ^= data[i];
        for (uint32 bit = 0; bit < 8; bit++)
            crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : (crc >> 1);
    }
    return ~crc;
}

uint32 cVisionInflate::decode(cArray<uint8>& result, const uint8* data, uint32 size, uint32 maxOutput)
{
    if (result.getSize()) cVisionInflate::fail();
    cInflateState s;
    s.in = data;
    s.inSize = size;
    s.inPos = 0;
    s.bitBuf = 0;
    s.bitCnt = 0;
    s.out = &result;
    s.maxOutput = maxOutput;

    uint32 last = 0;
    do
    {
        last = s.getBits(1);
        uint32 type = s.getBits(2);
        if (type == 0)
        {
            s.storedBlock();
        }
        else if (type == 1)
        {
            cInflateHuffman lit, dist;
            cInflateState::fixedCodes(lit, dist);
            s.inflateCodes(lit, dist);
        }
        else if (type == 2)
        {
            cInflateHuffman lit, dist;
            s.readDynamicCodes(lit, dist);
            s.inflateCodes(lit, dist);
        }
        else
        {
            cVisionInflate::fail();
        }
    } while (last == 0);

    return s.inPos;
}
