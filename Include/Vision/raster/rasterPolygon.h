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

#ifndef __TBA_STL_VISION_RASTER_RASTERPOLYGON_H
#define __TBA_STL_VISION_RASTER_RASTERPOLYGON_H

/*
 * rasterPolygon.h
 *
 * Antialiased coverage of a polygon: a generic polygon fill for vector graphics.
 * The outline is given as edges in device space (x to the right, y down), added one
 * at a time. Every contour must be closed (its last edge ends where its first edge
 * starts). Each edge also adds its signed area to the rows it crosses, so a pixel
 * receives the exact area of the polygon inside it, weighted by the winding:
 *  - RASTER_WINDING (non-zero): coverage = min(1, |sum|);
 *  - RASTER_ALTERNATE (even-odd): coverage = the triangle wave of |sum| with period 2,
 *    so a region crossed twice is empty.
 * The sum is exact when no two edges of one pixel overlap in that pixel; where two
 * contours overlap inside a single pixel the coverage is the usual signed-area
 * approximation. Edges are clipped to the rectangle of reset(): an edge left of the
 * clip contributes its full effect to the visible columns (it is moved onto the clip
 * boundary), and rows outside the clip are skipped. Edges with a non-finite
 * coordinate, and edges flatter than 1e-9 pixel in y, add nothing.
 *
 * The output is an 8-bit coverage mask (RASTER_COMP_A8, the same mask type that
 * rasterComposite consumes), value = round(255 * coverage). The mask origin is the
 * device origin: pixel (x, y) of the polygon lands on mask pixel (x, y). Pixels of the
 * mask inside the clip are written (zero outside the polygon), pixels outside the
 * clip are left untouched.
 *
 * Usage: reset(clip); addEdge(...) for every edge; close(); render(rule, mask).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterRegion.h"

/*
 * One edge after clipping, with the top endpoint first (top.y < bottom.y). 'dir' is
 * +1 when the original edge goes down (y increases) and -1 when it goes up.
 */
class cRasterPolygonEdge
{
public:
    cRasterPolygonEdge() : dir(0) {}

    double topX;
    double topY;
    double bottomX;
    double bottomY;
    int32 dir;
};

/*
 * class cRasterPolygonCoverage
 *
 * Builds a polygon from its edges and renders its coverage. The object is reusable:
 * reset() starts a new polygon. It owns its edge list and its accumulation buffer.
 */
class cRasterPolygonCoverage
{
public:
    cRasterPolygonCoverage();

    // Starts a new polygon clipped to 'clip'. An empty clip draws nothing.
    void reset(const cRasterRect& clip);

    // Adds an edge from (x0, y0) to (x1, y1) in device space. Throws EXCEPTION_VIOLATION
    // after close() until the next reset().
    void addEdge(double x0, double y0, double x1, double y1);

    // Ends the edge list and computes the bounds of the visible edges. Idempotent.
    void close();

    // Writes the coverage of the polygon into 'out', which must be an A8 mask (not
    // solid); throws EXCEPTION_FORMAT_ERROR otherwise, or for a rule other than
    // RASTER_ALTERNATE and RASTER_WINDING. Calls close() when it has not been called.
    void render(RasterPolyFillMode rule, cRasterCompImage& out);

    // As render(), with the mask placed at (originX, originY) of device space: pixel (x, y)
    // of the polygon lands on mask pixel (x - originX, y - originY). A mask that covers only
    // a part of the device is rendered this way.
    void render(RasterPolyFillMode rule, cRasterCompImage& out, int32 originX, int32 originY);

    // The visible bounds of the edges (inside the clip), after close().
    const cRasterRect& getBounds() const { return m_bounds; }

private:
    cRasterRect m_clip;
    cRasterRect m_bounds;
    bool m_closed;
    cArray<cRasterPolygonEdge> m_edges;
    cArray<float> m_acc;
};

#endif // __TBA_STL_VISION_RASTER_RASTERPOLYGON_H
