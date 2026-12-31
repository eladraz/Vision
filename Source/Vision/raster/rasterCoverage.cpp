/*
 * Copyright (c) 2000-2026, Elad Raz. All rights reserved.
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
 * rasterCoverage.cpp
 *
 * The coverage mask used as a clip (see rasterCoverage.h). Every operand is first
 * rendered into a plane of the mask's rectangle, then the planes are multiplied.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterCoverage.h"

cRasterCoverageMask::cRasterCoverageMask()
{
}

cRasterCoverageMask::cRasterCoverageMask(const cRasterRect& bounds)
{
    reset(bounds);
}

void cRasterCoverageMask::reset(const cRasterRect& bounds)
{
    m_bounds = bounds.isEmpty() ? cRasterRect() : bounds;
    m_bits.changeSize(0);
}

uint8 cRasterCoverageMask::getCoverage(int32 x, int32 y) const
{
    if (!m_bounds.contains(x, y))
        return 0;
    if (isRectangle())
        return 0xFF;
    return m_bits[(uint32)(y - m_bounds.top) * (uint32)m_bounds.width() + (uint32)(x - m_bounds.left)];
}

void cRasterCoverageMask::intersect(const cRasterRect& rect)
{
    const cRasterRect old = m_bounds;
    m_bounds.intersect(rect);
    if (isRectangle() || (m_bounds.width() == old.width() && m_bounds.height() == old.height()))
        return;
    if (m_bounds.isEmpty())
    {
        m_bits.changeSize(0);
        return;
    }

    // Crop the buffer. Every value moves towards the start, so it is done in place.
    const uint32 width = (uint32)m_bounds.width();
    const uint32 height = (uint32)m_bounds.height();
    uint8* bits = m_bits.getBuffer();
    for (uint32 y = 0; y < height; y++)
    {
        const uint8* from = bits + (uint32)(m_bounds.top - old.top + (int32)y) * (uint32)old.width() +
                            (uint32)(m_bounds.left - old.left);
        for (uint32 x = 0; x < width; x++)
            bits[y * width + x] = from[x];
    }
    m_bits.changeSize(width * height);
}

void cRasterCoverageMask::intersect(cRasterPolygonCoverage& polygon, RasterPolyFillMode rule)
{
    polygon.close();
    intersect(polygon.getBounds());
    if (m_bounds.isEmpty())
        return;

    const uint32 width = (uint32)m_bounds.width();
    const uint32 height = (uint32)m_bounds.height();
    cArray<uint8> plane(width * height);
    for (uint32 i = 0; i < width * height; i++)
        plane[i] = 0;
    cRasterCompImage image = cRasterCompImage::makeImage(plane.getBuffer(), width, height, (int32)width,
                                                         RASTER_COMP_A8);
    polygon.render(rule, image, m_bounds.left, m_bounds.top);
    multiply(plane);
}

void cRasterCoverageMask::intersect(const cRasterCompImage& source)
{
    if (m_bounds.isEmpty())
        return;

    const uint32 width = (uint32)m_bounds.width();
    const uint32 height = (uint32)m_bounds.height();
    cArray<uint8> plane(width * height);
    cRasterCompImage image = cRasterCompImage::makeImage(plane.getBuffer(), width, height, (int32)width,
                                                         RASTER_COMP_A8);
    rasterComposite(RASTER_PICT_SRC, source, m_bounds.left, m_bounds.top, NULL, 0, 0, image, 0, 0,
                    width, height);
    multiply(plane);
}

void cRasterCoverageMask::apply(uint8* coverage, int32 x, int32 y, uint32 n) const
{
    const bool inRows = (y >= m_bounds.top) && (y < m_bounds.bottom);
    const uint8* row = (inRows && !isRectangle()) ?
        m_bits.getBuffer() + (uint32)(y - m_bounds.top) * (uint32)m_bounds.width() : NULL;
    for (uint32 i = 0; i < n; i++)
    {
        const int32 column = x + (int32)i;
        if (!inRows || (column < m_bounds.left) || (column >= m_bounds.right))
            coverage[i] = 0;
        else if (row != NULL)
            coverage[i] = (uint8)rasterMulUn8(coverage[i], row[column - m_bounds.left]);
    }
}

void cRasterCoverageMask::materialize()
{
    if (!isRectangle() || m_bounds.isEmpty())
        return;
    const uint32 size = (uint32)m_bounds.width() * (uint32)m_bounds.height();
    m_bits.changeSize(size);
    for (uint32 i = 0; i < size; i++)
        m_bits[i] = 0xFF;
}

void cRasterCoverageMask::multiply(const cArray<uint8>& other)
{
    materialize();
    for (uint32 i = 0; i < m_bits.getSize(); i++)
        m_bits[i] = (uint8)rasterMulUn8(m_bits[i], other[i]);
}
