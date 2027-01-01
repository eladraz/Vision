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

#ifndef VISION_IMAGE_ICO_H
#define VISION_IMAGE_ICO_H

/**
 * @addtogroup vision_codecs Image and compression codecs
 * @{
 */

/**
 * @file imageIco.h
 * @brief Decode Windows icon and cursor files.
 * @author Elad Raz
 */

#include "xStl/types.h"
#include "xStl/stream/basicIO.h"
#include "Vision/image/image.h"

/** @brief One image of an ICO or CUR file, with its transparency. */
class cICOImage : public cImage
{
public:
    /** @brief Construct an empty image. */
    cICOImage();

    /** @brief Read an image from the current position through EOF.
     * @param stream Finite input stream.
     * @param maxPixels Maximum accepted decoded pixel count.
     * @param wanted Width asked for, as decode() takes it.
     * @throws cException If input is invalid or the stream stalls.
     */
    explicit cICOImage(basicInput& stream, uint32 maxPixels = 16000000, uint32 wanted = 0);

    /** @brief Read and decode a finite icon or cursor stream.
     * @param stream Input positioned at the file's start.
     * @param maxPixels Maximum accepted decoded pixel count.
     * @param wanted Width asked for, as decode() takes it.
     * @throws cException If input is invalid or the stream stalls.
     */
    void loadIco(basicInput& stream, uint32 maxPixels = 16000000, uint32 wanted = 0);

    /**
     * @brief Whether a buffer starts as an icon or cursor file does.
     * @param encoded Complete file.
     */
    static bool matches(const cBuffer& encoded);

    /**
     * @brief Decode to a top-down BGRA image with its transparency.
     *
     * A file holds the same icon in several sizes, each a PNG file or a bitmap
     * with a mask of transparent pixels. Of those which can be decoded, the
     * smallest which is at least as wide as wanted is taken, else the largest,
     * and of one width the one with the most bits per pixel.
     *
     * @param encoded Complete file, at most 16 MiB.
     * @param output Destination, unchanged on failure.
     * @param maxPixels Maximum accepted decoded pixel count.
     * @param wanted Width asked for, or zero for the largest.
     * @return True if one of its images was decoded.
     */
    static bool decode(const cBuffer& encoded, cImage& output, uint32 maxPixels,
                       uint32 wanted = 0);
};

/** @} */

#endif // VISION_IMAGE_ICO_H
