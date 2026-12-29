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

#ifndef VISION_INTERNAL_INFLATE_H
#define VISION_INTERNAL_INFLATE_H

/**
 * @addtogroup vision_codecs Image and compression codecs
 * @{
 */

/**
 * @file inflate.h
 * @brief Shared RFC 1951 reader for compressed fonts and images.
 * @author Elad Raz
 */

#include "xStl/types.h"
#include "xStl/data/array.h"

/** @brief Decode bounded raw DEFLATE streams and compute CRC-32. */
class cVisionInflate
{
public:
    /** @brief Raise a format error for invalid compressed input.
     * @throws cException Always.
     */
    static void fail();

    /** @brief Decode a raw DEFLATE stream into an empty buffer.
     * @param result Empty output buffer receiving decompressed bytes.
     * @param data Encoded input bytes.
     * @param size Input size in bytes.
     * @param maxOutput Maximum number of output bytes.
     * @return Offset of the first unread input byte.
     * @throws cException If the stream is invalid or exceeds the limit.
     */
    static uint32 decode(cArray<uint8>& result, const uint8* data, uint32 size, uint32 maxOutput);

    /** @brief Compute the CRC-32 of a byte sequence.
     * @param data Input bytes.
     * @param size Number of input bytes.
     * @return CRC-32 checksum.
     */
    static uint32 crc32(const uint8* data, uint32 size);
};

/** @} */

#endif // VISION_INTERNAL_INFLATE_H
