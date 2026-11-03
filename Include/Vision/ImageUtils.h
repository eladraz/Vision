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


#ifndef __TBA_STL_VISION_IMAGEUTILS_H
#define __TBA_STL_VISION_IMAGEUTILS_H

/*
 * ImageUtils.h
 *
 * Defines utility functions used to convert layers to images and back.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/Layer.h"
#include "Vision/LayerObject.h"
#include "Vision/image/imageSpec.h"
#include "Vision/image/image.h"

/*
 * cImageUtilities
 *
 * Defines global utilities over images and layers, and the link between these
 * two important data structures.
 */
class cImageUtilities
{
public:
    /*
     * Creates a new image with 256 grayscale colors representing the layer.
     *
     * layer  - The source layer which is used as the source of the new
     *          grayscale image.
     * output - The new generated image.
     *
     * Throws out-of-mem exception
     */
    static void buildGreyscaleImage(cLayerObject& layer,
                                    cImage&       output);

    /*
     * Creates a true-color image with 24 bits of data, combining the three
     * channels of red, green and blue together.
     *
     * r      - The red channel layer
     * g      - The green channel layer
     * b      - The blue channel layer
     * output - The new generated image.
     *
     * All three layers must have the same size.
     * Throws out-of-mem exception
     */
    static void buildRgbImage(cLayerObject& r,
                              cLayerObject& g,
                              cLayerObject& b,
                              cImage&       output);

    /*
     * Converts any image into a true-color image of 24 or 32 bits per pixel.
     * Every pixel is read with cImage::getPixel(x, y, color&), so palette
     * images are translated through their palette and 16 bpp images are
     * scaled to 0..255. The result is top-down, and its rows are aligned to
     * 4 bytes. The pixels are stored as B, G, R (and A for 32 bpp), the same
     * as BMP files. The alpha channel of the result is the alpha reported by
     * getPixel, which is zero for images without alpha.
     *
     * source      - The image to convert. It is not modified.
     * destination - The new image. It may be the same object as 'source'.
     * depth       - The bit count of the result, 24 or 32.
     *
     * Throws an exception if 'depth' is neither 24 nor 32, or if the source
     * image is compressed. Throws out-of-mem exception.
     */
    static void convertImage(const cImage& source,
                             cImage&       destination,
                             uint8         depth);
};

#endif // __TBA_STL_VISION_IMAGEUTILS_H
