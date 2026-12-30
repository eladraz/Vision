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

#ifndef __TBA_STL_VISION_IMAGE_SVG_H
#define __TBA_STL_VISION_IMAGE_SVG_H

/**
 * @addtogroup vision_codecs Image and compression codecs
 * @{
 */

/**
 * @file imageSvg.h
 * @brief Decode bounded static SVG images.
 * @author Elad Raz
 */

#include "xStl/types.h"
#include "xStl/stream/basicIO.h"
#include "Vision/image/image.h"

/** @brief Image loaded from bounded static SVG images. */
class cSVGImage : public cImage
{
public:
    /** @brief Construct an empty image. */
    cSVGImage();

    /** @brief Read an image from the current position through EOF.
     * @param stream Finite input stream.
     * @param maxPixels Maximum accepted decoded pixel count.
     * @throws cException If input is invalid or the stream stalls.
     */
    explicit cSVGImage(basicInput& stream, uint32 maxPixels = 16000000);

    /** @brief Read and decode a finite image stream.
     * @param stream Input positioned at the image.
     * @param maxPixels Maximum accepted decoded pixel count.
     * @throws cException If input is invalid or the stream stalls.
     */
    void loadSVG(basicInput& stream, uint32 maxPixels = 16000000);

    /** @brief Decode to a top-down BGRA image.
     * @param encoded Complete encoded image.
     * @param output Destination, unchanged on failure.
     * @param maxPixels Maximum accepted decoded pixel count.
     * @return True on success, false for invalid or unsupported input.
     */
    static bool decode(const cBuffer& encoded, cImage& output, uint32 maxPixels);
private:
    /** @brief Read one bounded integer attribute. */
    static int32 number(const cString& tag, const char* name, int32 fallback);
    /** @brief Parse a bounded integer viewBox. */
    static bool viewBox(const cString& tag, int32& x, int32& y, int32& width, int32& height);
    /** @brief Map a coordinate through meet scaling. */
    static int32 map(int32 value, int32 origin, uint32 scale, uint32 offset);
    /** @brief Scale a positive shape dimension safely. */
    static int32 size(int32 value, uint32 scale);
    /** @brief Read a simple six digit hex paint. */
    static uint32 color(const cString& tag);
    /** @brief Find an exact XML attribute name at a whitespace boundary. */
    static bool attribute(const cString& tag, const char* name, uint& value);
};

/** @} */

#endif // __TBA_STL_VISION_IMAGE_SVG_H
