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


#ifndef __TBA_STL_VISION_RASTER_RASTERREGION_H
#define __TBA_STL_VISION_RASTER_RASTERREGION_H

/*
 * rasterRegion.h
 *
 * Regions of the Vision raster engine. A region is a set
 * of pixels stored as a Y-X banded rectangle list, the representation of the
 * Win32 HRGN and the X11 Region: the pixels are grouped in bands of rows with
 * equal top and bottom edges, each band holds the sorted, non-touching
 * horizontal spans of its rows. The Win32 result codes and combine modes keep
 * their numeric values. The whole class uses only xStl containers (cArray).
 *
 * The region is always kept canonical (see isCanonical()): after every
 * operation, bands are sorted and disjoint, empty bands are dropped, spans of a
 * band are sorted and separated by at least one pixel, and two vertically
 * adjacent bands with identical spans are merged. Two regions contain the same
 * pixels if and only if they are equal (equals()).
 *
 * Shapes follow the pixel model of the raster engine: a pixel (x, y) is inside
 * a shape when its centre (x + 0.5, y + 0.5) is inside it, and the right and
 * bottom edges of every rectangle are exclusive.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"

// Result codes of the region functions (the Win32 values of the same names).
enum RasterRegionType
{
    RASTER_REGION_ERROR   = 0,  // the operation failed, the region is empty
    RASTER_NULLREGION     = 1,  // the region contains no pixel
    RASTER_SIMPLEREGION   = 2,  // the region is one rectangle
    RASTER_COMPLEXREGION  = 3   // the region is more than one rectangle
};

// Combine modes of cRasterRegion::combine (CombineRgn), Win32 values.
enum RasterRegionOp
{
    RASTER_RGN_AND  = 1,        // a intersected with b
    RASTER_RGN_OR   = 2,        // a united with b
    RASTER_RGN_XOR  = 3,        // pixels in exactly one of a and b
    RASTER_RGN_DIFF = 4,        // a without b
    RASTER_RGN_COPY = 5         // a (b is ignored)
};

// Largest width or height of an ellipse, round rectangle or polygon region
// coordinate span accepted by the shape functions.
#define RASTER_REGION_MAX_SHAPE 32767

// Polygon fill modes of cRasterRegion::setPolygon (Win32 values).
enum RasterPolyFillMode
{
    RASTER_ALTERNATE = 1,       // odd-even rule
    RASTER_WINDING   = 2        // non-zero winding rule
};

/*
 * class cRasterSpan
 *
 * One horizontal run of pixels of a band: the columns x with left <= x < right.
 * Spans of a band are never empty and never touch each other.
 */
class cRasterSpan
{
public:
    cRasterSpan() : left(0), right(0) {}
    cRasterSpan(int32 l, int32 r) : left(l), right(r) {}
    bool operator == (const cRasterSpan& o) const
    {
        return (left == o.left) && (right == o.right);
    }
    bool operator != (const cRasterSpan& o) const { return !(*this == o); }
    int32 left;
    int32 right;
};

/*
 * class cRasterBand
 *
 * The rows top <= y < bottom, all with the same spans. A band is never empty
 * (top < bottom, spans not empty). Bands of a region are sorted by top and do
 * not overlap; two bands may be separated by rows that are not in the region.
 */
class cRasterBand
{
public:
    cRasterBand() : top(0), bottom(0) {}
    int32 top;
    int32 bottom;
    cArray<cRasterSpan> spans;
};

/*
 * class cRasterRegion
 *
 * A set of pixels. Every function that builds a region replaces the previous
 * content of the object. The class is a value type: copy it freely.
 *
 * Coordinates are signed 32 bit. Shape functions (ellipse, round rectangle,
 * polygon, the polygon extents) work with sizes up to RASTER_REGION_MAX_SHAPE (exceeding it returns
 * RASTER_REGION_ERROR and leaves the region empty); the combine, offset and box
 * functions accept any int32 coordinates that do not overflow.
 */
class cRasterRegion
{
public:
    // Constructor: the empty region (type RASTER_NULLREGION).
    cRasterRegion();

    ////////////////////////////////////////////////////////////////////////
    // Building a region (each function replaces the content)

    /*
     * The rectangle [left, right) x [top, bottom) (CreateRectRgn). Inverted
     * coordinates are normalized (as Win32 does; also for the ellipse and the
     * round rectangle). A zero width or height gives the empty region. Returns the
     * type of the result.
     */
    int setRect(int32 left, int32 top, int32 right, int32 bottom);
    int setRect(const cRasterRect& rect);

    /*
     * The ellipse inscribed in the bounding rectangle (CreateEllipticRgn).
     * A pixel is inside when its centre lies inside or on the ellipse
     * (X^2 * H^2 + Y^2 * W^2 <= W^2 * H^2 with X, Y the doubled offsets of the
     * centre from the centre of the box). Width or height zero or negative gives
     * the empty region. Returns RASTER_REGION_ERROR if a size exceeds
     * RASTER_REGION_MAX_SHAPE.
     */
    int setEllipse(int32 left, int32 top, int32 right, int32 bottom);

    /*
     * The rectangle with its four corners replaced by quarter ellipses of
     * diameters ellipseWidth x ellipseHeight (CreateRoundRectRgn). The diameters
     * are clamped to the box size; a value <= 1 gives square corners. A corner
     * pixel is tested with the ellipse of the corner box, the other pixels are
     * inside. With ellipseWidth == width and ellipseHeight == height the result
     * is setEllipse() of the same box.
     */
    int setRoundRect(int32 left, int32 top, int32 right, int32 bottom,
                     int32 ellipseWidth, int32 ellipseHeight);

    /*
     * The polygon given by 'count' vertices, closed implicitly (CreatePolygonRgn).
     * A pixel is inside when its centre is inside under the fill mode; edges are
     * sampled at the pixel-centre row y + 0.5 with the half-open rule
     * min(y1, y2) <= y < max(y1, y2), horizontal edges are ignored.
     * count < 3 gives RASTER_REGION_ERROR; coordinates whose absolute value is
     * above 2^29 give RASTER_REGION_ERROR.
     */
    int setPolygon(const cRasterPoint* points, uint32 count, RasterPolyFillMode mode);
    // PolyPolygon: 'polyCount' contours, contour c has counts[c] points,
    // consecutive in 'points'. Contours with fewer than 3 points are ignored.
    // Shares the scan conversion of setPolygon, so the two agree pixel for pixel.
    int setPolyPolygon(const cRasterPoint* points, const uint32* counts,
                       uint32 polyCount, RasterPolyFillMode mode);

    /*
     * this = a (op) b (CombineRgn). 'a' and 'b' may be this object. For
     * RASTER_RGN_COPY the result is a and b is ignored. Returns the type of the
     * result (never RASTER_REGION_ERROR for valid operation codes; an unknown
     * operation gives RASTER_REGION_ERROR and an empty region).
     */
    int combine(const cRasterRegion& a, const cRasterRegion& b, RasterRegionOp op);

    /*
     * Move every pixel by (dx, dy) (OffsetRgn). Returns the type of the region,
     * or RASTER_REGION_ERROR (region unchanged) if a coordinate would overflow int32.
     */
    int offset(int32 dx, int32 dy);

    // Make the region empty.
    void setEmpty();

    ////////////////////////////////////////////////////////////////////////
    // Queries

    // RASTER_NULLREGION, RASTER_SIMPLEREGION or RASTER_COMPLEXREGION.
    int getType() const;

    // True if the region contains no pixel.
    bool isEmpty() const { return m_bands.isEmpty(); }

    // The bounding rectangle (GetRgnBox); (0, 0, 0, 0) for the empty region.
    cRasterRect getBox() const { return m_extents; }

    // True if the pixel (x, y) is in the region (PtInRegion).
    bool containsPoint(int32 x, int32 y) const;

    // True if at least one pixel of 'rect' is in the region (RectInRegion).
    // An empty rectangle gives false.
    bool intersectsRect(const cRasterRect& rect) const;

    // True if both regions contain the same pixels (EqualRgn).
    bool equals(const cRasterRegion& other) const;

    // Check every invariant listed in the header comment (used by the tests).
    bool isCanonical() const;

    // Number of bands, and band 'index' (index must be below the count).
    uint32 getBandCount() const { return m_bands.getSize(); }
    const cRasterBand& getBand(uint32 index) const { return m_bands[index]; }

    // Number of rectangles of getRects().
    uint32 getRectCount() const;

    /*
     * The region as disjoint rectangles in Y-X order: one rectangle per span,
     * with the top and bottom of its band. This is the clip list accepted by
     * cRasterSurface::setClipRects (pass getBuffer() and getSize()).
     */
    cArray<cRasterRect> getRects() const;

private:
    // Recompute m_extents from the bands.
    void updateExtents();

    // Append the rows [top, bottom) with 'spans', merging with the last band.
    static void appendBand(cArray<cRasterBand>& bands, int32 top, int32 bottom,
                           const cArray<cRasterSpan>& spans);

    // Replace the content with 'bands' (already canonical) and update the box.
    void assignBands(cArray<cRasterBand>& bands);

    // Bands in Y-X order, canonical.
    cArray<cRasterBand> m_bands;
    // Bounding box of the bands.
    cRasterRect m_extents;
};

#endif
