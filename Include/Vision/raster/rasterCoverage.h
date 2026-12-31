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


#ifndef __TBA_STL_VISION_RASTER_RASTERCOVERAGE_H
#define __TBA_STL_VISION_RASTER_RASTERCOVERAGE_H

/*
 * rasterCoverage.h
 *
 * A coverage mask that is used as a clip: an 8-bit coverage per pixel over a
 * rectangle of device space, 0 outside it. A new mask covers its rectangle fully.
 * Every intersect() multiplies the coverage it holds by another one (the rounding of
 * rasterMulUn8), so a clip by a rectangle, by the antialiased coverage of a polygon
 * (cRasterPolygonCoverage) and by the alpha of an image all combine, and the soft
 * edges of two clips multiply.
 *
 * A mask that is still a plain rectangle holds no pixel buffer, and the rectangle
 * of a mask only shrinks. The class is a value type: a copy has its own pixels.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterPolygon.h"

class cRasterCoverageMask
{
public:
    // The empty mask.
    cRasterCoverageMask();

    // Full coverage of 'bounds'.
    explicit cRasterCoverageMask(const cRasterRect& bounds);

    // Replaces the mask with the full coverage of 'bounds'.
    void reset(const cRasterRect& bounds);

    // The rectangle outside of which the coverage is zero.
    const cRasterRect& getBounds() const { return m_bounds; }

    bool isEmpty() const { return m_bounds.isEmpty(); }

    // True when every pixel of getBounds() is fully covered.
    bool isRectangle() const { return m_bits.getSize() == 0; }

    // The coverage of the device pixel (x, y).
    uint8 getCoverage(int32 x, int32 y) const;

    // Intersects with the pixels of 'rect'.
    void intersect(const cRasterRect& rect);

    // Intersects with the coverage of 'polygon' under 'rule'. The polygon's own clip
    // applies too, so it is normally reset() to getBounds().
    void intersect(cRasterPolygonCoverage& polygon, RasterPolyFillMode rule);

    // Intersects with the alpha of 'image' sampled at the device pixels: its transform
    // (device space to image space), filter and repeat apply, as for a mask of
    // rasterComposite(). A solid image multiplies by its alpha.
    void intersect(const cRasterCompImage& image);

    // Multiplies the n coverage values that stand for the device pixels (x, y) ..
    // (x + n - 1, y) by the coverage of the mask.
    void apply(uint8* coverage, int32 x, int32 y, uint32 n) const;

private:
    // Gives the pixel buffer its values when the mask is still a plain rectangle.
    void materialize();

    // Multiplies the whole buffer by 'other', a buffer of the same rectangle.
    void multiply(const cArray<uint8>& other);

    cRasterRect m_bounds;
    cArray<uint8> m_bits;   // width x height of m_bounds, or empty for a rectangle
};

#endif // __TBA_STL_VISION_RASTER_RASTERCOVERAGE_H
