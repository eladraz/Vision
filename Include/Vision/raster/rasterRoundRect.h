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

#ifndef __TBA_STL_VISION_RASTER_RASTERROUNDRECT_H
#define __TBA_STL_VISION_RASTER_RASTERROUNDRECT_H

/*
 * rasterRoundRect.h
 *
 * Rectangles with rounded, possibly elliptical, corners: their fills, borders and dashed
 * lines, as the boxes of a web page need them.
 *
 * Edges lie on whole pixels; only the curves, and the edges of a tucked shape, are smoothed.
 * Colours are 0xAARRGGBB and NOT premultiplied. They are composited with OVER onto an image in
 * RASTER_COMP_A8R8G8B8 or RASTER_COMP_X8R8G8B8, and the clip of the image applies. Shapes may
 * lie partly or wholly outside the image.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterPath.h"

class cRasterRoundRect
{
public:
    cRasterRoundRect();

    int32 left, top, right, bottom;
    int32 rx[4];   // Radii across, of the top left corner and on clockwise.
    int32 ry[4];   // Radii down.

    bool isRounded() const;
    bool isEmpty() const { return (right <= left) || (bottom <= top); }

    // The same, each side moved outwards by 'by', its corners following.
    cRasterRoundRect grown(int32 by) const;

    // The same with radii which fit: none below 0, and all scaled down together where two of one
    // side are longer than it, as CSS does.
    cRasterRoundRect fitted() const;

    // What is within borders of these widths, as the padding box is.
    cRasterRoundRect within(int32 above, int32 toRight, int32 below, int32 toLeft) const;

    // The columns of a row which are inside, without smoothing: from up to, not including, to.
    void span(int32 row, int32& from, int32& to) const;

    // How far a corner indents a row, counted from its edge.
    static int32 indent(int32 rx, int32 ry, int32 row);

    // Appends the shape, each side moved inwards by 'moved', to a path.
    void appendTo(cRasterPath& path, double moved = 0) const;

    // Fills the shape, except where 'hole' (may be NULL) lies, which may reach out of it.
    // tucked: half a pixel smaller all round, for what an opaque border covers, so that no
    // fringe of it shows outside.
    static void fill(cRasterCompImage& dst, const cRasterRoundRect& shape,
                     const cRasterRoundRect* hole, uint32 argb, bool tucked = false);

    // Fills what lies between two shapes, each side in its own colour (top, right, bottom,
    // left), the joints slanted. No pixel is blended twice where two sides meet, and nothing
    // of what is behind shows between them. A colour of alpha 0 draws nothing.
    static void fillBorder(cRasterCompImage& dst, const cRasterRoundRect& outer,
                           const cRasterRoundRect& inner, const uint32 argb[4]);

    // Draws a dashed or dotted line along the edge of 'middle', where its middle runs.
    static void strokeDashed(cRasterCompImage& dst, const cRasterRoundRect& middle, int32 width,
                             bool dotted, uint32 argb);
};

#endif // __TBA_STL_VISION_RASTER_RASTERROUNDRECT_H
