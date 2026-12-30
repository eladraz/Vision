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


#ifndef __TBA_STL_VISION_RASTER_RASTERTRAPEZOID_H
#define __TBA_STL_VISION_RASTER_RASTERTRAPEZOID_H

/*
 * rasterTrapezoid.h
 *
 * Coverage rasterizer for RENDER trapezoids, triangles, triangle strips and fans
 * The sampling model is the one of the reference's 8-bit rasterizer, checked against the
 * reference AddTraps oracle (see the constants below and the test table).
 *
 * Model (8-bit coverage, A8 masks), the walk of the reference's rasteriser:
 *  - A pixel row is sampled by RASTER_TRAP_SUBLINES = 15 sub-scanlines, 4369 (1/15 of a
 *    pixel, 16.16) apart, the first at 2185 and the last row step 4370 (the rows of
 *    one pixel row end at 63351, the next row starts 4370 later). The first sample is
 *    the first sample height at or after the trapezoid's top (clamped to 0), the last
 *    is the last one at or before its bottom.
 *  - Each of the two edges is walked from its top point with an error term, not
 *    evaluated per sample: the x moves by a whole step plus one unit each time the
 *    accumulated remainder passes the edge's height, for a small step between
 *    sub-scanlines of a pixel row and a big one from the last sub-scanline to the next
 *    row. The first position is stepped from the top point to the first sample the
 *    same way.
 *  - A trapezoid with a horizontal left or right edge is not walked. It is evaluated per
 *    sample instead: at a sample height the edges are
 *        x(Y) = p1.x + floor((p2.x - p1.x) * (Y - p1.y) / (p2.y - p1.y))
 *    with p1.y < p2.y (the endpoints are swapped when needed; a horizontal line has
 *    x = p1.x), and the overlap ov (16.16) of the span with a pixel column gives
 *        ov == 65536                    -> 17
 *        only the left edge inside      -> (ov * 17 + 0x7FFF) >> 16
 *        otherwise                      -> (ov * 17 + 0x8000) >> 16
 *    (the left-edge partial rounds half down, the other partial rounds half up).
 *  - A sub-scanline with xR <= xL contributes nothing. The left x is clamped to 0 and
 *    a right x at or past the mask width becomes width - 1/65536. The span covers
 *    the pixels lxi = xL >> 16 .. rxi = xR >> 16: with lxs = (frac(xL) + 1928) / 3855
 *    and rxs = (frac(xR) + 1928) / 3855 (17 positions per pixel) the first pixel gets
 *    17 - lxs, the last gets rxs, the ones between get 17; when lxi == rxi the pixel
 *    gets rxs - lxs.
 *  - Each sub-scanline adds at most 17 per pixel, so a full pixel covered by all 15
 *    sub-scanlines has the coverage 15 * 17 = 255 = 0xFF, and the sum of one
 *    trapezoid is never above 0xFF.
 *  - AddTraps (ADD) semantics: the coverage of each trapezoid is added to the mask
 *    with saturation, mask = min(255, mask + coverage). Adding a trapezoid in one
 *    call or in several calls gives the same result.
 *  - A1 masks (one bit per pixel, a different path of the reference): one sample per pixel
 *    row, at the row centre (Y = row + 1/2 in 16.16, inside test as above). A pixel is
 *    set, OR-ed into the mask, when its centre c = px + 1/2 satisfies xL <= c < xR of
 *    that sample. This is not the A8 model thresholded (an 8-bit level of 17 on a
 *    thin shape is not set in the reference's A1 output).
 *
 * Triangles are split at the middle vertex (sorted by y) into an upper and a lower
 * trapezoid, both bounded by the long edge (top to bottom vertex) and by one short
 * edge. The split is ours; only the trapezoid rasterization is checked against the reference. Strips: triangle i is (p[i], p[i+1], p[i+2]). Fans:
 * triangle i is (p0, p[i], p[i+1]). Degenerate and crossed trapezoids add nothing.
 *
 * Coordinates are 16.16 fixed point. Every value must satisfy |v| <= 2^30 after the
 * origin offset (|v| <= 16384 pixels); larger values throw EXCEPTION_FORMAT_ERROR
 * (the 64-bit edge products are then exact).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"

// Number of sub-scanlines per pixel row (the reference's N_Y_FRAC(8)).
#define RASTER_TRAP_SUBLINES 15

// Coverage levels of one partial pixel within one sub-scanline (the reference's N_X_FRAC(8)).
#define RASTER_TRAP_XLEVELS 17

// The 16.16 limit of a coordinate after the origin offset.
#define RASTER_TRAP_LIMIT (1 << 30)

/*
 * A point in 16.16 fixed point (the RENDER POINTFIX).
 */
class cRasterFixedPoint
{
public:
    cRasterFixedPoint() : x(0), y(0) {}
    cRasterFixedPoint(int32 px, int32 py) : x(px), y(py) {}

    int32 x;
    int32 y;
};

/*
 * A line in 16.16 fixed point (the RENDER LINEFIX). The direction is irrelevant.
 */
class cRasterFixedLine
{
public:
    cRasterFixedLine() {}
    cRasterFixedLine(const cRasterFixedPoint& a, const cRasterFixedPoint& b) : p1(a), p2(b) {}

    cRasterFixedPoint p1;
    cRasterFixedPoint p2;
};

/*
 * A trapezoid (the RENDER TRAPEZOID): the rows top <= y < bottom bounded by the
 * left and right lines. The lines are evaluated at the sample heights.
 */
class cRasterFixedTrapezoid
{
public:
    cRasterFixedTrapezoid() : top(0), bottom(0) {}

    int32 top;
    int32 bottom;
    cRasterFixedLine left;
    cRasterFixedLine right;
};

/*
 * A triangle (the RENDER TRIANGLE).
 */
class cRasterFixedTriangle
{
public:
    cRasterFixedTriangle() {}
    cRasterFixedTriangle(const cRasterFixedPoint& a, const cRasterFixedPoint& b,
                         const cRasterFixedPoint& c) : p1(a), p2(b), p3(c) {}

    cRasterFixedPoint p1;
    cRasterFixedPoint p2;
    cRasterFixedPoint p3;
};

/*
 * Splits a triangle into its trapezoids (at most two; the upper one first). A
 * degenerate triangle gives 0. Returns the number of trapezoids written to 'out'.
 */
uint32 rasterTriangleToTrapezoids(const cRasterFixedTriangle& tri, cRasterFixedTrapezoid out[2]);

/*
 * Adds the coverage of 'count' trapezoids to the mask. The mask must be an A8 or an
 * A1 image and not solid (throws EXCEPTION_FORMAT_ERROR otherwise). The origin
 * offset (xOff, yOff) is in whole pixels, as in RENDER's AddTraps: a trapezoid point
 * (x, y) lands on mask coordinate (x + xOff, y + yOff). Pixels outside the mask clip
 * (or the image) are not written. The mask is updated in place with the saturating
 * add of the model.
 */
void rasterAddTrapezoids(cRasterCompImage& mask, int32 xOff, int32 yOff,
                         const cRasterFixedTrapezoid* traps, uint32 count);

// As rasterAddTrapezoids for triangles (each one split into trapezoids).
void rasterAddTriangles(cRasterCompImage& mask, int32 xOff, int32 yOff,
                        const cRasterFixedTriangle* tris, uint32 count);

// RENDER TriStrip: triangles (p[i], p[i+1], p[i+2]). Fewer than 3 points add nothing.
void rasterAddTriStrip(cRasterCompImage& mask, int32 xOff, int32 yOff,
                       const cRasterFixedPoint* points, uint32 count);

// RENDER TriFan: triangles (p0, p[i], p[i+1]). Fewer than 3 points add nothing.
void rasterAddTriFan(cRasterCompImage& mask, int32 xOff, int32 yOff,
                     const cRasterFixedPoint* points, uint32 count);

/*
 * RENDER Trapezoids: the trapezoids are rasterized into a new mask of format
 * maskFormat (RASTER_COMP_A8, or RASTER_COMP_A1), and the mask composites 'src'
 * into 'dst' with operator 'op' (mask = coverage, as in rasterComposite). The
 * coordinates are destination pixels. As in RENDER, the source pixel of destination
 * pixel (x, y) is (x - left + srcX, y - top + srcY), where (left, top) is the
 * integer top-left corner of the trapezoids' bounding box. Only the part of the
 * bounding box inside dst (and its clip) is computed. Throws EXCEPTION_FORMAT_ERROR
 * for a mask format other than A8 or A1.
 */
void rasterCompositeTrapezoids(RasterPictOp op,
                               const cRasterCompImage& src, int32 srcX, int32 srcY,
                               cRasterCompImage& dst,
                               RasterCompFormat maskFormat,
                               const cRasterFixedTrapezoid* traps, uint32 count);

#endif // __TBA_STL_VISION_RASTER_RASTERTRAPEZOID_H
