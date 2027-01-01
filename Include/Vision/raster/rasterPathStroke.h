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

#ifndef __TBA_STL_VISION_RASTER_RASTERPATHSTROKE_H
#define __TBA_STL_VISION_RASTER_RASTERPATHSTROKE_H

/*
 * rasterPathStroke.h
 *
 * The outline of a stroked path, to be filled with the winding rule (RASTER_WINDING).
 *
 * The pen has its shape in user space: the points of the path are taken back through the
 * transform, offset by half the width there, and the outline goes through the transform
 * again. Joins, caps, the miter limit and dashes are those of an HTML canvas.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterPath.h"

enum RasterPathCap
{
    RASTER_CAP_BUTT = 0,
    RASTER_CAP_ROUND = 1,
    RASTER_CAP_SQUARE = 2
};

enum RasterPathJoin
{
    RASTER_JOIN_MITER = 0,
    RASTER_JOIN_ROUND = 1,
    RASTER_JOIN_BEVEL = 2
};

class cRasterStroke
{
public:
    enum { MAX_DASHES = 64 };                           // Later lengths are ignored.
    enum { MAX_CUTS = cRasterPath::MAX_POINTS / 16 };   // Cuts of one subpath into dashes.

    cRasterStroke()
        : width(1), miterLimit(10), dashOffset(0), cap(RASTER_CAP_BUTT), join(RASTER_JOIN_MITER) {}

    double width;
    double miterLimit;
    double dashOffset;
    RasterPathCap cap;
    RasterPathJoin join;
    cArray<double> dash;   // Lengths drawn and skipped by turns. Empty, or none above 0: solid.

    // Appends the outline of 'path', which was built under 'm', to 'outline'. A transform
    // which cannot be inverted draws nothing.
    void outline(const cRasterPath& path, const cRasterMatrix& m, cRasterPath& outline) const;
};

#endif // __TBA_STL_VISION_RASTER_RASTERPATHSTROKE_H
