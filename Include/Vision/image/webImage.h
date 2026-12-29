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

#ifndef VISION_IMAGE_WEB_IMAGE_H
#define VISION_IMAGE_WEB_IMAGE_H

/**
 * @addtogroup vision_codecs Image and compression codecs
 * @{
 */

/**
 * @file webImage.h
 * @brief Decode static web images.
 * @author Elad Raz
 */

#include "xStl/types.h"
#include "Vision/image/image.h"

/** @brief Detect and decode a static web image. */
class cWebImage
{
public:
    /** @brief Decode to top-down opaque BGRA, composited over white.
     * Input is limited to 16 MiB, dimensions to 16384 per side, and output
     * to 16 megapixels or the caller's lower budget.
     * @param encoded Complete encoded image.
     * @param output Destination, unchanged on failure.
     * @param maxPixels Maximum accepted decoded pixel count.
     * @return True if decoding succeeded; false otherwise.
     */
    static bool decode(const cBuffer& encoded, cImage& output, uint32 maxPixels);
private:
    /** @brief Composite the decoded image over white in place. */
    static void flatten(cImage& image);
};

/** @} */

#endif // VISION_IMAGE_WEB_IMAGE_H
