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
 * GaussianFilter.cpp
 *
 * Implementation of the gaussian blur filter (cGaussianFilter).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/Layer.h"
#include "Vision/LayerObject.h"
#include "Vision/LayerFilter.h"
#include "Vision/filters/GaussianFilter.h"

// The 1D binomial kernel (1,4,6,4,1) with a sum of 16. The 2D kernel is the
// product of two of them, so its sum is 256 and the normalization is >> 8.
static const uint32 GAUSSIAN_KERNEL[5] = { 1, 4, 6, 4, 1 };
static const int    GAUSSIAN_RADIUS    = 2;

// The largest number of pixels a horizontal pass buffer may contain
static const uint64 GAUSSIAN_MAX_PIXELS = 0x7FFFFFFF;

/*
 * Clamp 'value' into the range [0, max].
 */
static int clampCoordinate(int value, int max)
{
    if (value < 0)
    {
        return 0;
    }
    if (value > max)
    {
        return max;
    }
    return value;
}

cGaussianFilter::cGaussianFilter(const cLayer& source) :
    cUniFilter(cLayerObject(source))
{
}

void cGaussianFilter::doOperation(cLayerObject output, cLayerObject outputMask)
{
    CHECK(output.getWidth() == outputMask.getWidth());
    CHECK(output.getHeight() == outputMask.getHeight());

    unsigned int srcWidth  = m_sourceLayer.getWidth();
    unsigned int srcHeight = m_sourceLayer.getHeight();
    unsigned int outWidth  = output.getWidth();
    unsigned int outHeight = output.getHeight();

    // The part of the output which is written
    unsigned int width  = (srcWidth < outWidth) ? srcWidth : outWidth;
    unsigned int height = (srcHeight < outHeight) ? srcHeight : outHeight;

    outputMask.fill(0);
    if ((width == 0) || (height == 0))
    {
        return;
    }

    // The horizontal pass is computed for all the rows of the source, since
    // the vertical pass needs the rows above and below the output. The
    // values are at most 16*255, which fits in 32 bits.
    CHECK((uint64)width * srcHeight <= GAUSSIAN_MAX_PIXELS);
    cSArray<uint32> horizontal((uint32)((uint64)width * srcHeight));
    const uint8* in = m_sourceLayer.getData().getBuffer();
    for (int y = 0; y < (int)srcHeight; y++)
    {
        for (int x = 0; x < (int)width; x++)
        {
            uint32 sum = 0;
            for (int k = 0; k < 2 * GAUSSIAN_RADIUS + 1; k++)
            {
                int sx = clampCoordinate(x + k - GAUSSIAN_RADIUS, srcWidth - 1);
                sum += GAUSSIAN_KERNEL[k] * in[(uint64)y * srcWidth + sx];
            }
            horizontal[(uint32)((uint64)y * width + x)] = sum;
        }
    }

    // The vertical pass writes into the output. The output and the source may
    // share the same storage, which is safe since the source is no longer read.
    uint8* out     = output.getData().getBuffer();
    uint8* outMask = outputMask.getData().getBuffer();
    for (int y = 0; y < (int)height; y++)
    {
        for (int x = 0; x < (int)width; x++)
        {
            uint32 sum = 0;
            for (int k = 0; k < 2 * GAUSSIAN_RADIUS + 1; k++)
            {
                int sy = clampCoordinate(y + k - GAUSSIAN_RADIUS, srcHeight - 1);
                sum += GAUSSIAN_KERNEL[k] * horizontal[(uint32)((uint64)sy * width + x)];
            }
            // sum <= 256*255, so the result always fits in a byte
            uint64 index = (uint64)y * outWidth + x;
            out[index]     = (uint8)((sum + 128) >> 8);
            outMask[index] = 255;
        }
    }
}
