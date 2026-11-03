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
 * Layer.cpp
 *
 * Implementation of the single channel layer (cLayer).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/Layer.h"

// The largest number of pixels a single layer may contain
static const uint64 LAYER_MAX_PIXELS = 0x7FFFFFFF;

cLayer::cLayer(unsigned int width  /* = 0 */,
               unsigned int height /* = 0 */,
               unsigned int imagePageSize /* = DEFAULT_PAGE_SIZE */) :
    m_width(0),
    m_height(0),
    m_data()
{
    // Not 'm_data(0, imagePageSize)': GCC treats the constant 0 as a null
    // pointer too, which makes the cSArray constructor call ambiguous. The
    // array is empty, so changing its page size is safe.
    m_data.setPageSize(imagePageSize);
    reformatImage(width, height);
}

cLayer::cLayer(const cLayer& other) :
    m_width(other.m_width),
    m_height(other.m_height),
    m_data(other.m_data)
{
}

unsigned int cLayer::getWidth() const
{
    return m_width;
}

unsigned int cLayer::getHeight() const
{
    return m_height;
}

const cBuffer& cLayer::getData() const
{
    return m_data;
}

cBuffer& cLayer::getData()
{
    return m_data;
}

void cLayer::reformatImage(unsigned int newWidth, unsigned int newHeight)
{
    uint64 pixels = (uint64)newWidth * newHeight;
    if (pixels > LAYER_MAX_PIXELS)
    {
        XSTL_THROW(cException, EXCEPTION_OUT_OF_MEM);
    }

    // Keep the existing bytes and zero the bytes which were added, so a new
    // layer never exposes uninitialized memory.
    uint32 oldSize = m_data.getSize();
    m_data.changeSize((uint32)pixels);
    uint8* data = m_data.getBuffer();
    for (uint32 i = oldSize; i < (uint32)pixels; i++)
    {
        data[i] = 0;
    }

    m_width  = newWidth;
    m_height = newHeight;
}

void cLayer::fill(BYTE value)
{
    uint8* data = m_data.getBuffer();
    for (uint32 i = 0; i < m_data.getSize(); i++)
    {
        data[i] = value;
    }
}

cLayer& cLayer::operator = (const cLayer& other)
{
    if (this != &other)
    {
        m_data   = other.m_data;
        m_width  = other.m_width;
        m_height = other.m_height;
    }

    return *this;
}

cLayer::iterator cLayer::begin()
{
    return cLayer::iterator(this, 0, 0);
}

cLayer::iterator cLayer::end()
{
    return cLayer::iterator(this, 0, m_height);
}

cLayer::iterator cLayer::at(unsigned int x, unsigned int y)
{
    return cLayer::iterator(this, x, y);
}


////////////////////////////////////////////////////
/////
//   cLayer::iterator implementation.

cLayer::iterator::iterator(cLayer* image, unsigned int x, unsigned int y) :
    m_image(image),
    m_x(x),
    m_y(y)
{
    ASSERT(image != NULL);
}

cLayer::iterator::iterator(const iterator& other) :
    m_image(other.m_image),
    m_x(other.m_x),
    m_y(other.m_y)
{
}

void cLayer::iterator::next()
{
    if (m_x + 1 < m_image->m_width)
    {
        m_x++;
    } else
    {
        // Move to the first pixel of the next line
        m_x = 0;
        m_y++;
    }
}

void cLayer::iterator::prev()
{
    if (m_x > 0)
    {
        m_x--;
    } else
    {
        // Move to the last pixel of the previous line
        CHECK(m_y > 0);
        CHECK(m_image->m_width > 0);
        m_x = m_image->m_width - 1;
        m_y--;
    }
}

bool cLayer::iterator::hasNext()
{
    return (m_x < m_image->m_width) && (m_y < m_image->m_height);
}

BYTE& cLayer::iterator::operator *()
{
    CHECK((m_x < m_image->m_width) && (m_y < m_image->m_height));
    return m_image->m_data.getBuffer()[m_y * m_image->m_width + m_x];
}

bool cLayer::iterator::operator == (const cLayer::iterator& other) const
{
    return (m_image == other.m_image) &&
           (m_x == other.m_x) &&
           (m_y == other.m_y);
}

cLayer::iterator& cLayer::iterator::operator = (const cLayer::iterator& other)
{
    if (this != &other)
    {
        m_image = other.m_image;
        m_x     = other.m_x;
        m_y     = other.m_y;
    }
    return *this;
}

bool cLayer::iterator::operator < (const cLayer::iterator& other) const
{
    return (m_image == other.m_image) &&
           ((m_y < other.m_y) || ((m_y == other.m_y) && (m_x < other.m_x)));
}
