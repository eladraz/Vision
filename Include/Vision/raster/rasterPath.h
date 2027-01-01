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

#ifndef __TBA_STL_VISION_RASTER_RASTERPATH_H
#define __TBA_STL_VISION_RASTER_RASTERPATH_H

/*
 * rasterPath.h
 *
 * Paths of lines and curves in device space.
 *
 * A path is built from user space coordinates through a cRasterMatrix. Curves are flattened
 * as they are added, so that no chord is further than RASTER_PATH_FLATNESS pixels from its
 * curve. The rules of the calls are those of the path of an HTML canvas: a line or a curve
 * with no current point starts at its first point, coordinates which are not finite are
 * ignored, and close() starts a new subpath where the closed one began.
 *
 * A path holds at most MAX_POINTS points. Later ones are dropped without an error, so that
 * a hostile path cannot take unbounded memory.
 *
 * The points of all subpaths lie in one array; a subpath is a range of it.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterPolygon.h"

// Largest distance in pixels of a chord from its curve. The chords of a whole circle are within
// it while the device radius is at most 169988 pixels: with 4096 chords the
// sagitta is r (1 - cos(pi / 4096)), which is 0.05 at r = 169988.7. For a curve, the
// chords are within it while the second differences of its control points (in pixels) are at
// most 1.1e6: the chords are then 0.75 bend / n^2 deep, with n = 4096.
// Beyond either limit the count of chords is capped at 4096, and the chords are deeper.
const double RASTER_PATH_FLATNESS = 0.05;

// An affine transform: x' = a x + c y + e, y' = b x + d y + f.
class cRasterMatrix
{
public:
    cRasterMatrix() : a(1), b(0), c(0), d(1), e(0), f(0) {}
    cRasterMatrix(double pa, double pb, double pc, double pd, double pe, double pf)
        : a(pa), b(pb), c(pc), d(pd), e(pe), f(pf) {}

    // The transform which applies 'inner' first and this one after it.
    cRasterMatrix multiply(const cRasterMatrix& inner) const;

    // Inverts, or returns false for a transform which collapses the plane.
    bool invert(cRasterMatrix& result) const;

    void apply(double x, double y, double& rx, double& ry) const
    {
        rx = a * x + c * y + e;
        ry = b * x + d * y + f;
    }

    // The largest length which a unit vector can become.
    double scale() const;

    double a, b, c, d, e, f;
};

// A point in device space.
class cRasterPathPoint
{
public:
    cRasterPathPoint() : x(0), y(0) {}
    cRasterPathPoint(double px, double py) : x(px), y(py) {}
    double x, y;
};

// A run of straight segments: 'count' points of the path from 'first' on.
class cRasterSubpath
{
public:
    cRasterSubpath() : first(0), count(0), closed(false) {}
    uint32 first, count;
    bool closed;
};

class cRasterPath
{
public:
    enum { MAX_POINTS = 1 << 20 };

    cRasterPath();

    void clear();
    bool isEmpty() const { return m_subpaths.getSize() == 0; }

    void moveTo(const cRasterMatrix& m, double x, double y);
    void lineTo(const cRasterMatrix& m, double x, double y);
    void quadraticTo(const cRasterMatrix& m, double cx, double cy, double x, double y);
    void bezierTo(const cRasterMatrix& m, double c1x, double c1y, double c2x, double c2y,
                  double x, double y);
    void close();
    // Ends the current subpath without closing it, so that what is added next starts a new one.
    // A subpath with no point yet takes the first point that follows.
    void breakSubpath();
    void rect(const cRasterMatrix& m, double x, double y, double w, double h);

    // The radii are x and y of the top left, top right, bottom right and bottom left corner.
    // Radii which do not fit are scaled down together. Negative sizes mirror the rectangle.
    void roundRect(const cRasterMatrix& m, double x, double y, double w, double h,
                   const double radii[8]);
    void ellipse(const cRasterMatrix& m, double x, double y, double rx, double ry,
                 double rotation, double start, double end, bool counterclockwise);
    void arcTo(const cRasterMatrix& m, double x1, double y1, double x2, double y2, double radius);

    // Appends SVG path data, up to its first error.
    void svg(const cRasterMatrix& m, const char* data, uint32 length);

    // Appends another path through a transform.
    void add(const cRasterPath& other, const cRasterMatrix& m);

    // Appends a closed subpath of 'count' points which are already in device space. A polygon
    // with a point which is not finite is not added. One which does not fit is cut off at
    // MAX_POINTS, as lineTo() does.
    void polygon(const cRasterPathPoint* points, uint32 count);

    uint32 getSubpathCount() const { return m_subpaths.getSize(); }
    const cRasterSubpath& getSubpath(uint32 index) const { return m_subpaths[index]; }
    uint32 getPointCount() const { return m_count; }
    const cRasterPathPoint& getPoint(uint32 index) const { return m_points[index]; }

    // The smallest whole pixel rectangle which holds every point of a subpath of two points
    // or more, within 'limit'. Empty when there is none.
    cRasterRect getBounds(const cRasterRect& limit) const;

    // Adds the edges to a polygon, each subpath closed. The polygon is not reset or closed.
    void addTo(cRasterPolygonCoverage& polygon) const;

    // Whether a device space point is inside. A point of an edge is.
    bool contains(double x, double y, RasterPolyFillMode rule) const;

    // The number of chords which keep an arc within RASTER_PATH_FLATNESS, 1..4096.
    static uint32 segments(double radius, double sweep);

private:
    void point(double x, double y);
    void flatten(const cRasterPathPoint& p0, const cRasterPathPoint& p1,
                 const cRasterPathPoint& p2, const cRasterPathPoint& p3);

    cArray<cRasterSubpath> m_subpaths;
    cArray<cRasterPathPoint> m_points;   // grown by doubling: m_count of them are used
    uint32 m_count;
};

#endif // __TBA_STL_VISION_RASTER_RASTERPATH_H
