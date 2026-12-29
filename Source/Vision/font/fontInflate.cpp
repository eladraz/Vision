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
 * @file fontInflate.cpp
 * @brief Read a single gzip font member and verify its CRC-32 and output size.
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/font/fontLoader.h"
#include "Vision/internal/inflate.h"

/** @brief Cursor over one gzip header. */
class cFontGzipHeader
{
    const uint8* data;
    uint32 size;
    uint32 pos;

    /** @brief Skip a NUL-terminated optional header field. */
    void skipString()
    {
        while (pos < size && data[pos] != 0)
            pos++;
        if (pos >= size)
            cVisionInflate::fail();
        pos++;
    }

public:
    /** @brief Bind a cursor to the encoded member. */
    cFontGzipHeader(const uint8* input, uint32 length) : data(input), size(length), pos(0) {}

    /** @brief Read the header and return the offset of the DEFLATE stream. */
    uint32 read()
    {
        if (size < 10 || data[0] != 0x1F || data[1] != 0x8B || data[2] != 8)
            cVisionInflate::fail();
        uint8 flags = data[3];
        if (flags & 0xE0)
            cVisionInflate::fail();
        pos = 10;
        if (flags & 4) // FEXTRA
        {
            if (pos + 2 > size)
                cVisionInflate::fail();
            uint32 xlen = data[pos] | ((uint32)data[pos + 1] << 8);
            pos += 2 + xlen;
            if (pos > size)
                cVisionInflate::fail();
        }
        if (flags & 8) skipString(); // FNAME
        if (flags & 16) skipString(); // FCOMMENT
        if (flags & 2) // FHCRC: skipped, not verified
        {
            pos += 2;
            if (pos > size)
                cVisionInflate::fail();
        }
        return pos;
    }
};

void cFontLoader::gunzip(cArray<uint8>& out, const uint8* data, uint32 size, uint32 maxOutput)
{
    cFontGzipHeader header(data, size);
    uint32 pos = header.read();

    cArray<uint8> result;
    pos += cVisionInflate::decode(result, data + pos, size - pos, maxOutput);

    // The trailer starts at the next unread byte; the bit buffer holds only padding.
    if (size - pos < 8)
        cVisionInflate::fail();
    const uint8* t = data + pos;
    uint32 crc = (uint32)t[0] | ((uint32)t[1] << 8) | ((uint32)t[2] << 16) | ((uint32)t[3] << 24);
    uint32 isize = (uint32)t[4] | ((uint32)t[5] << 8) | ((uint32)t[6] << 16) | ((uint32)t[7] << 24);
    if (crc != cVisionInflate::crc32(result.getBuffer(), result.getSize()) || isize != result.getSize())
        cVisionInflate::fail();

    out = result;
}
