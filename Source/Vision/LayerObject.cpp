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
 * LayerObject.cpp
 *
 * Implementation of the reference counted layer (cLayerObject).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/LayerObject.h"

cLayerObject::cLayerObject(const cLayer& other) :
    m_referenceCountObject(new cLayer(other), SMARTPTR_DESTRUCT_DELETE)
{
}

cLayerObject::cLayerObject(unsigned int width  /* = 0 */,
                           unsigned int height /* = 0 */) :
    m_referenceCountObject(new cLayer(width, height), SMARTPTR_DESTRUCT_DELETE)
{
}

cLayerObject::cLayerObject(const cLayerObject& object) :
    m_referenceCountObject(object.m_referenceCountObject)
{
}

cLayerObject::~cLayerObject()
{
}

cLayerObject& cLayerObject::operator = (const cLayerObject& object)
{
    if (this != &object)
    {
        m_referenceCountObject = object.m_referenceCountObject;
    }
    return *this;
}

bool cLayerObject::operator == (const cLayerObject& other) const
{
    return (static_cast<const cLayer*>(m_referenceCountObject) ==
            static_cast<const cLayer*>(other.m_referenceCountObject));
}

// Empty layer
const cLayerObject LAYEROBJECT_EMPTY(0, 0);
