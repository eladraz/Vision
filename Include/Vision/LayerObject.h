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


#ifndef __TBA_STL_VISION_LAYEROBJECT_H
#define __TBA_STL_VISION_LAYEROBJECT_H

/*
 * LayerObject.h
 *
 * This class provides a reference count interface for the cLayer objects.
 * This way object manipulation is easier to use.
 * TODO: The class should support a copy-on-write interface.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/smartptr.h"
#include "xStl/data/sarray.h"
#include "Vision/Layer.h"

/*
 * class cLayerObject
 *
 * Reference count for layers. Stores a single layer in a reference object.
 * All functions are proxies to the cLayer interface. See cLayer for more
 * information. Copying a cLayerObject shares the layer; use the cLayer copy
 * constructor to duplicate the content.
 */
class cLayerObject
{
public:
    // Constructors
    cLayerObject(unsigned int width  = 0,
                 unsigned int height = 0);
    cLayerObject(const cLayer& object);
    cLayerObject(const cLayerObject& object);
    cLayerObject& operator = (const cLayerObject& object);
    ~cLayerObject();


    /* Proxy functions */
    inline unsigned int getWidth()  const { return m_referenceCountObject->getWidth();  };
    inline unsigned int getHeight() const { return m_referenceCountObject->getHeight(); };
    inline cBuffer&     getData()         { return m_referenceCountObject->getData();   };
    inline const cBuffer& getData() const { return m_referenceCountObject->getData();   };

    inline void reformatImage(unsigned int newWidth, unsigned int newHeight) { m_referenceCountObject->reformatImage(newWidth, newHeight); }
    inline void fill(BYTE value) { m_referenceCountObject->fill(value); };

    // Iterators
    inline cLayer::iterator begin() { return m_referenceCountObject->begin(); };
    inline cLayer::iterator end()   { return m_referenceCountObject->end();   };
    inline cLayer::iterator at(unsigned int x, unsigned int y) { return m_referenceCountObject->at(x, y); };

    // Operators
    bool operator == (const cLayerObject& other) const;

private:
    // The reference counted layer.
    cSmartPtr<cLayer> m_referenceCountObject;
};

/*
 * The empty layer (0x0).
 */
extern const cLayerObject LAYEROBJECT_EMPTY;

#endif // __TBA_STL_VISION_LAYEROBJECT_H
