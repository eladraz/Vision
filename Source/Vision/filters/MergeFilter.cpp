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
 * MergeFilter.cpp
 *
 * Implementation of the merge filter (cMergeFilter).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/Layer.h"
#include "Vision/LayerObject.h"
#include "Vision/LayerFilter.h"
#include "Vision/filters/MergeFilter.h"

/*
 * Return the value of 'layer' at (x,y), or 0 if the layer doesn't cover the
 * pixel.
 */
static uint32 layerValue(cLayerObject& layer, unsigned int x, unsigned int y)
{
    if ((x >= layer.getWidth()) || (y >= layer.getHeight()))
    {
        return 0;
    }
    return layer.getData().getBuffer()[(uint64)y * layer.getWidth() + x];
}

/*
 * Return the alpha of 'layer' (which has the mask 'mask') at (x,y), in the
 * range 0..255. An empty mask is fully opaque.
 */
static uint32 maskAlpha(cLayerObject& layer, cLayerObject& mask,
                        unsigned int x, unsigned int y)
{
    if ((x >= layer.getWidth()) || (y >= layer.getHeight()))
    {
        return 0;
    }
    if ((mask.getWidth() == 0) || (mask.getHeight() == 0))
    {
        return 255;
    }
    return layerValue(mask, x, y);
}

cMergeFilter::cMergeFilter(const cLayerObject source,
                           const cLayerObject sourceMask /* = LAYEROBJECT_EMPTY*/,
                           const cLayerObject dest       /* = LAYEROBJECT_EMPTY*/,
                           const cLayerObject destMask   /* = LAYEROBJECT_EMPTY*/,
                           double transparent /* = 1.0*/) :
    cDualFilter(source, dest),
    m_source1Mask(sourceMask),
    m_source2Mask(destMask),
    m_transparent(transparent)
{
}

void cMergeFilter::doOperation(cLayerObject output, cLayerObject outputMask)
{
    CHECK(output.getWidth() == outputMask.getWidth());
    CHECK(output.getHeight() == outputMask.getHeight());

    unsigned int width  = output.getWidth();
    unsigned int height = output.getHeight();
    uint8* out     = output.getData().getBuffer();
    uint8* outMask = outputMask.getData().getBuffer();

    for (unsigned int y = 0; y < height; y++)
    {
        for (unsigned int x = 0; x < width; x++)
        {
            // Source (background) sample and its alpha
            uint32 sourceValue = layerValue(m_source1Layer, x, y);
            uint32 sourceAlpha = maskAlpha(m_source1Layer, m_source1Mask, x, y);

            // Destination (foreground) sample and its alpha, scaled by the
            // transparency factor (clamped to 0..255)
            uint32 destValue = 0;
            uint32 destAlpha = 0;
            if ((m_source2Layer.getWidth() != 0) && (m_source2Layer.getHeight() != 0))
            {
                destValue = layerValue(m_source2Layer, x, y);
                destAlpha = maskAlpha(m_source2Layer, m_source2Mask, x, y);
            }
            double scaled = (double)destAlpha * m_transparent;
            if (scaled < 0.0)
            {
                scaled = 0.0;
            }
            if (scaled > 255.0)
            {
                scaled = 255.0;
            }
            destAlpha = (uint32)(scaled + 0.5);

            // The "over" operator. The source is visible only where the
            // destination is transparent. All values are at most 255*255, so
            // no overflow is possible.
            uint32 sourceWeight = (sourceAlpha * (255 - destAlpha) + 127) / 255;
            uint32 outAlpha     = destAlpha + sourceWeight;   // <= 255
            uint32 value = 0;
            if (outAlpha != 0)
            {
                uint32 sum = destValue * destAlpha + sourceValue * sourceWeight;
                value = (sum + outAlpha / 2) / outAlpha;
                if (value > 255)
                {
                    value = 255;
                }
            }

            uint64 index = (uint64)y * width + x;
            out[index]     = (uint8)value;
            outMask[index] = (uint8)outAlpha;
        }
    }
}
