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


/*
 * ImageUtils.cpp
 *
 * Implementation of the conversion between layers and images.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/ImageUtils.h"

void cImageUtilities::buildGreyscaleImage(cLayerObject& layer,
                                          cImage&       output)
{
    unsigned int width  = layer.getWidth();
    unsigned int height = layer.getHeight();

    // Rows are aligned to 4 bytes, the same as BMP files
    output.createNewImage(width, height, 8, 4);

    // The layer is stored row after row, without padding
    const uint8* src = layer.getData().getBuffer();
    for (uint32 y = 0; y < height; y++)
    {
        cOS::memcpy(output.getLine(y), src + (uint64)y * width, width);
    }

    // Greyscale palette
    color* palette = output.imagePalette.getBuffer();
    for (uint32 i = 0; i < 256; i++)
    {
        palette[i].red   = (channelFormat)i;
        palette[i].green = (channelFormat)i;
        palette[i].blue  = (channelFormat)i;
        palette[i].alpha = 0;
    }
}

void cImageUtilities::buildRgbImage(cLayerObject& r,
                                    cLayerObject& g,
                                    cLayerObject& b,
                                    cImage&       output)
{
    unsigned int width  = r.getWidth();
    unsigned int height = r.getHeight();
    CHECK((g.getWidth() == width) && (g.getHeight() == height));
    CHECK((b.getWidth() == width) && (b.getHeight() == height));

    // Pixels are stored as B,G,R bytes (the same as BMP files)
    output.createNewImage(width, height, 24, 4);

    const uint8* rData = r.getData().getBuffer();
    const uint8* gData = g.getData().getBuffer();
    const uint8* bData = b.getData().getBuffer();
    for (uint32 y = 0; y < height; y++)
    {
        uint8* dst = output.getLine(y);
        for (uint32 x = 0; x < width; x++)
        {
            uint64 index = (uint64)y * width + x;
            dst[x * 3]     = bData[index];
            dst[x * 3 + 1] = gData[index];
            dst[x * 3 + 2] = rData[index];
        }
    }
}

void cImageUtilities::convertImage(const cImage& source,
                                   cImage&       destination,
                                   uint8         depth)
{
    if ((depth != 24) && (depth != 32))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }

    // Build the result aside, so 'source' and 'destination' may be the same
    cImage result;
    result.createNewImage(source.imageWidth, source.imageHeight, depth, 4);
    uint32 bytesPerPixel = depth / 8;

    for (uint32 y = 0; y < source.imageHeight; y++)
    {
        uint8* dst = result.getLine(y);
        for (uint32 x = 0; x < source.imageWidth; x++)
        {
            color rgba;
            source.getPixel(x, y, rgba);
            uint8* pixel = dst + x * bytesPerPixel;
            pixel[0] = rgba.blue;
            pixel[1] = rgba.green;
            pixel[2] = rgba.red;
            if (bytesPerPixel == 4)
            {
                pixel[3] = rgba.alpha;
            }
        }
    }

    destination = result;
}
