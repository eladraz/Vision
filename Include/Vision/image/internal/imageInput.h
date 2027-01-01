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

#ifndef VISION_INTERNAL_IMAGE_INPUT_H
#define VISION_INTERNAL_IMAGE_INPUT_H

/**
 * @addtogroup vision_codecs Image and compression codecs
 * @{
 */

/**
 * @file imageInput.h
 * @brief Read one bounded image from the current stream position through EOF.
 * @author Elad Raz
 */

#include "xStl/types.h"
#include "xStl/stream/basicIO.h"

/** @brief Read a bounded image stream using its format decoder. */
class cImageStreamReader
{
public:
    /** @brief Read through EOF, throwing if the input is too large or stalls.
     * @param stream Source positioned at the image.
     * @param encoded Empty buffer which receives the bytes.
     * @param limit Maximum encoded byte count for the codec.
     * @throws cException If input is too large, or stalls.
     */
    static void read(basicInput& stream, cBuffer& encoded, uint32 limit = 16 * 1024 * 1024)
    {
        if (limit > 16 * 1024 * 1024) limit = 16 * 1024 * 1024;
        encoded.setPageSize(65536);
        while (!stream.isEOS())
        {
            uint32 start = encoded.getSize();
            uint32 count = limit - start + 1;
            if (count > 65536) count = 65536;
            encoded.changeSize(start + count);
            uint32 read = stream.read(encoded.getBuffer() + start, count);
            if (read > limit - start || (!read && !stream.isEOS()))
                XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
            encoded.changeSize(start + read);
        }
    }

    /** @brief Read through EOF and decode, throwing on malformed or stalled input.
     * @tparam T Image type providing a static decode method.
     * @param stream Source positioned at the image.
     * @param output Image to receive the decoded pixels.
     * @param maxPixels Maximum permitted number of pixels.
     * @param limit Maximum encoded byte count for the codec.
     * @throws cException If input is invalid, too large, or stalls.
     */
    template<class T>
    static void load(basicInput& stream, T& output, uint32 maxPixels, uint32 limit = 16 * 1024 * 1024)
    {
        cBuffer encoded;
        read(stream, encoded, limit);
        if (!T::decode(encoded, output, maxPixels))
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
};

/** @} */

#endif // VISION_INTERNAL_IMAGE_INPUT_H
