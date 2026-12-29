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

#ifndef __TBA_STL_VISION_IMAGE_GIF_H
#define __TBA_STL_VISION_IMAGE_GIF_H

/**
 * @addtogroup vision_codecs Image and compression codecs
 * @{
 */

/**
 * @file imageGif.h
 * @brief Decode GIF frames.
 * @author Elad Raz
 */

#include "xStl/types.h"
#include "xStl/stream/basicIO.h"
#include "Vision/image/image.h"

/** @brief Decode GIF87a and GIF89a images.
 * Stream loading returns a top-down palette image on the logical screen;
 * transparency and animation are ignored by that interface.
 */
class cGIFImage : public cImage
{
public:
    /** @brief Construct an empty image. */
    cGIFImage();

    /** @brief Read a selected GIF frame.
     * @param stream Input positioned at the start of the GIF.
     * @param imageNumber Zero-based frame index.
     * @throws cException If the file is invalid or the frame is unavailable.
     */
    explicit cGIFImage(basicInput& stream, uint32 imageNumber = 0);

    /** @brief Read a selected GIF frame into this image.
     * @param stream Input positioned at the start of the GIF.
     * @param imageNumber Zero-based frame index.
     * @throws cException If the file is invalid or the frame is unavailable.
     */
    void loadGif(basicInput& stream, uint32 imageNumber = 0);

    /** @brief Decode the first frame to top-down BGRA with transparency.
     * @param encoded Complete encoded GIF.
     * @param output Destination, unchanged on failure.
     * @param maxPixels Maximum accepted decoded pixel count.
     * @return True on success, false for invalid or unsupported input.
     */
    static bool decode(const cBuffer& encoded, cImage& output, uint32 maxPixels);
private:
    /** @brief Read a frame, optionally using the bounded BGRA path.
     * @param stream Input GIF stream.
     * @param imageNumber Zero-based frame index.
     * @param output Destination image.
     * @param budget Maximum pixels, or zero for the legacy palette path.
     */
    static void readFrame(basicInput& stream, uint32 imageNumber, cImage& output, uint32 budget);
};

/** @} */

#endif // __TBA_STL_VISION_IMAGE_GIF_H
