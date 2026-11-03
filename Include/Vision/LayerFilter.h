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


#ifndef __TBA_STL_VISION_LAYERFILTER_H
#define __TBA_STL_VISION_LAYERFILTER_H

/*
 * LayerFilter.h
 *
 * Defines the filtering of layer objects.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/Layer.h"
#include "Vision/LayerObject.h"

/*
 * cLayerFilter
 *
 * The basic interface for all filters. A filter is a transform over one or
 * more layers which takes parameters at construction time. The result of the
 * transform is written into the output layers by 'doOperation'.
 *
 * There are several kinds of filters:
 * Uni-filter:
 *    The filter works over a single layer.
 *    The arguments can be numbers, matrix or...
 *    For example: gaussian blur, scales etc.
 *
 * Dual-filter:
 *    The filter works with two layers.
 *    For example: merge, mask...
 */
class cLayerFilter
{
public:
    /*
     * Virtual destructor.
     */
    virtual ~cLayerFilter() {}

    /*
     * Make the transform defined by the class and the parameters given at
     * construction time. The result of the operation is stored in the 'output'
     * and the 'outputMask' layers. Both output layers should have the same
     * size. The size of the output does not change, the operation is chopped
     * to the size of the output.
     *
     * output     - The output layer. The operation will be chopped according
     *              to the size of this layer.
     * outputMask - The mask of the output.
     *
     * Throws anything, according to the filter.
     */
    virtual void doOperation(cLayerObject output, cLayerObject outputMask) = 0;
};


/*
 * cUniFilter
 *
 * Transform over a single layer. The source layer is stored in the
 * 'm_sourceLayer' member, which is initialized by the constructor of the
 * inherited class.
 */
class cUniFilter : public cLayerFilter
{
public:
    /*
     * Constructor. Stores the source layer (shared, not copied).
     */
    cUniFilter(const cLayerObject& source = LAYEROBJECT_EMPTY) :
        m_sourceLayer(source)
    {
    }

protected:
    // The source layer.
    cLayerObject m_sourceLayer;
};


/*
 * cDualFilter
 *
 * Transform over two layers. The source layers are stored in the
 * 'm_source1Layer' and 'm_source2Layer' members, which are initialized by the
 * constructor of the inherited class.
 */
class cDualFilter : public cLayerFilter
{
public:
    cDualFilter(const cLayerObject source1Layer,
                const cLayerObject source2Layer) :
        m_source1Layer(source1Layer),
        m_source2Layer(source2Layer)
    {
    }

protected:
    // The source layers.
    cLayerObject m_source1Layer;
    cLayerObject m_source2Layer;
};


/*
 * PDTT
 *
 * Predefined transparency table. The table is a set of 256 elements which
 * represent the floating points:
 *   0/255, 1/255, 2/255 ... 254/255, 255/255
 *
 * The class is a singleton which prevents recalculating the table.
 */
class PDTT
{
public:
    /*
     * Return the PDTT object. There is only one object in the system.
     */
    static PDTT& getInstance();

    /*
     * The table.
     */
    double m_table[256];

private:
    /*
     * Private constructor. Calculate the table.
     */
    PDTT();

    /*
     * Prevent copying the table.
     */
    PDTT(const PDTT& other) = delete;
    PDTT& operator = (const PDTT& other) = delete;
};

#endif // __TBA_STL_VISION_LAYERFILTER_H
