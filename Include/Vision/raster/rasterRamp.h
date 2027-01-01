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

#ifndef __TBA_STL_VISION_RASTER_RASTERRAMP_H
#define __TBA_STL_VISION_RASTER_RASTERRAMP_H

/*
 * rasterRamp.h
 *
 * Gradients of many colours, sampled in double precision: linear, elliptical radial and conic,
 * and the one between two circles which an HTML canvas has.
 *
 * The gradients of rasterComposite.h place their stops in 16.16 and follow X RENDER. These
 * take up to MAX_ENTRIES colours, as a CSS gradient in a wide colour space is broken into,
 * and an ellipse without a transform.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterPath.h"

enum RasterRampKind
{
    RASTER_RAMP_LINEAR = 0,
    RASTER_RAMP_RADIAL = 1,
    RASTER_RAMP_CONIC = 2,
    RASTER_RAMP_CIRCLES = 3
};

// One colour of a ramp, 0xAARRGGBB and not premultiplied, at a place from 0 to 1.
class cRasterRampEntry
{
public:
    cRasterRampEntry() : at(0), argb(0) {}
    cRasterRampEntry(double place, uint32 color) : at(place), argb(color) {}
    double at;
    uint32 argb;
};

class cRasterRamp
{
public:
    enum { MAX_ENTRIES = 4096 };

    cRasterRamp();

    RasterRampKind kind;
    double x, y;      // The start of a linear gradient, the centre, or that of the first circle.
    double x1, y1;    // The end of a linear gradient (equal to the start: the last colour), or
                      // the centre of the second circle.
    double rx, ry;    // Radii of the ellipse at the end of a radial one, above 0.
    double r0, r1;    // Radii of the two circles, 0 or more.
    double from;      // Degrees clockwise from the top at which a conic one starts.

    // Replaces the colours. Places must not fall. Throws EXCEPTION_OUT_OF_RANGE for none, for
    // more than MAX_ENTRIES and for places which fall.
    void setEntries(const cRasterRampEntry* entries, uint32 count);
    const cArray<cRasterRampEntry>& getEntries() const { return m_entries; }

    // Draws the gradient through a transform: the members above are coordinates before it.
    // Under one which cannot be inverted there is no colour.
    void setTransform(const cRasterMatrix& transform);

    // The place of a point, 0 to 1. Pixel (px, py) is sampled at px + 0.5, py + 0.5. Of the
    // circles which pass through the point the one furthest along counts whose radius is not
    // negative. NaN where there is none, and where the transform has no inverse.
    double place(double px, double py) const;

    // The colour at a place, 0xAARRGGBB, not premultiplied. Colours between two entries are
    // mixed premultiplied. Of equal places the last counts. Transparent for NaN.
    uint32 color(double place) const;

    // The colours of n pixels of a row from (px, py) on, premultiplied. The whole of the
    // drawing goes through here, so this is what has to be fast. A pixel has the same colour
    // whichever row() or paint() draws it, or a page repainted in pieces would show their edges.
    // The fast build keeps the colours which it has computed in the object, so that one object
    // must not serve two threads at the same time.
    void row(int32 px, int32 py, uint32 n, uint32* argb) const;

    // Composites the gradient with OVER onto the pixels of 'area' of an image, its origin at
    // (originX, originY) of the image. 'alpha' (0..255) is the opacity of the whole.
    void paint(cRasterCompImage& dst, const cRasterRect& area, int32 originX, int32 originY,
               uint32 alpha = 255) const;

private:
    cArray<cRasterRampEntry> m_entries;
    cRasterMatrix m_inverse;             // From the pixels to the coordinates of the members.
    bool m_transformed, m_singular;
    mutable cArray<uint32> m_table;      // Of the fast build, filled as places are met.
    mutable cArray<uint8> m_known;       // What m_table holds for each of its places.
};

#endif // __TBA_STL_VISION_RASTER_RASTERRAMP_H
