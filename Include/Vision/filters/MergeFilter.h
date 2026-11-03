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


#ifndef __TBA_STL_VISION_FILTERS_MERGE_H
#define __TBA_STL_VISION_FILTERS_MERGE_H

/*
 * MergeFilter.h
 *
 * Merge (paste) one layer over another one, which gives a single layer.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/Layer.h"
#include "Vision/LayerObject.h"
#include "Vision/LayerFilter.h"

/*
 * cMergeFilter
 *
 * Merge two layers into a single layer. The destination (foreground) layer is
 * composited over the source (background) layer, the way the "over" operator
 * works:
 *
 *   da  = destMask * transparent     (the alpha of the destination)
 *   sw  = sourceMask * (255 - da)    (the weight of the source below it)
 *   out = (dest * da + source * sw) / (da + sw)
 *   outMask = da + sw
 *
 * A mask of an empty (0x0) layer means "fully opaque" everywhere. A pixel
 * outside of a layer has no contribution from that layer. An empty destination
 * layer contributes nothing, so the output is the source (and its mask).
 * With a destination mask of 0 the output is the source, and with a
 * destination mask of 255 (and transparent 1.0) the output is the destination.
 */
class cMergeFilter : public cDualFilter
{
public:
    /*
     * Constructor.
     *
     * source      - The source layer (the background).
     * sourceMask  - The visible parts of the source layer.
     * dest        - The destination layer (the foreground) which is pasted on
     *               the source.
     * destMask    - The mask of the destination layer.
     * transparent - Multiplication factor of the destination alpha.
     */
    cMergeFilter(const cLayerObject source,                           // The layer
                 const cLayerObject sourceMask = LAYEROBJECT_EMPTY,   // The layer mask
                 const cLayerObject dest       = LAYEROBJECT_EMPTY,   // The layer to paste
                 const cLayerObject destMask   = LAYEROBJECT_EMPTY,   // The mask of dest
                 double transparent = 1.0);

    /*
     * Paste the destination layer over the source layer into the output. The
     * output (and its mask) are computed over the whole size of the output.
     */
    virtual void doOperation(cLayerObject output, cLayerObject outputMask);

private:
    cLayerObject m_source1Mask;
    cLayerObject m_source2Mask;
    double       m_transparent;
};

#endif // __TBA_STL_VISION_FILTERS_MERGE_H
