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


#ifndef __TBA_STL_VISION_FILTERS_GAUSSIAN_H
#define __TBA_STL_VISION_FILTERS_GAUSSIAN_H

/*
 * GaussianFilter.h
 *
 * Gaussian blur of a single layer.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/Layer.h"
#include "Vision/LayerObject.h"
#include "Vision/LayerFilter.h"

/*
 * cGaussianFilter
 *
 * Blurs the source layer with a normalized 5x5 Gaussian kernel. The kernel is
 * the separable product of the binomial row (1, 4, 6, 4, 1), so it is computed
 * with integer arithmetic only: the sum of the weights is 256 and the result
 * is rounded. Pixels outside of the source layer are taken from the nearest
 * border pixel (clamped borders).
 *
 * The output mask is 255 for every pixel written by the filter and 0 for the
 * rest of the output mask.
 */
class cGaussianFilter : public cUniFilter
{
public:
    /*
     * Constructor. Copy the source layer (the layer content is copied).
     *
     * source - The layer to blur.
     */
    cGaussianFilter(const cLayer& source);

    /*
     * Blur the source layer into 'output'. The operation is chopped to the
     * size of the output layer.
     *
     * Throws out of memory exception.
     */
    virtual void doOperation(cLayerObject output, cLayerObject outputMask);
};

#endif // __TBA_STL_VISION_FILTERS_GAUSSIAN_H
