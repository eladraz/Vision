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
 * test_rasterPathStroke.cpp
 *
 * Tests of rasterPathStroke.h, in the exact and in the VISION_FAST_MATH build. The expected
 * areas and points come from the geometry (a butt cap has no curve, a round cap is a fan of
 * the chords which cRasterPath::segments() gives), and the probes are decided with
 * cRasterPath::contains(). The rasterised areas are within 0.4 of the geometry, because each
 * boundary pixel is stored in 8 bits.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterPolygon.h"
#include "Vision/raster/rasterPath.h"
#include "Vision/raster/rasterPathStroke.h"
#include "Vision/raster/internal/rasterMath.h"
#include "Vision/raster/internal/rasterFastMath.h"
#include "tests.h"

namespace {

// The tolerance of the geometry: tight in the exact build, looser when the sine and arc
// tangent are approximated (see rasterFastMath.h).
double geomTol()
{
    return rasterFastMathEnabled() ? 1e-6 : 1e-9;
}

bool nearValue(double a, double b, double tol)
{
    return rasterAbs(a - b) <= tol;
}

// An A8 mask over its own byte buffer, cleared to zero.
class cStrokeMask
{
public:
    cStrokeMask(uint32 width, uint32 height) : m_width(width), m_height(height)
    {
        m_buf.changeSize(width * height, (uint8)0);
        m_image = cRasterCompImage::makeImage(m_buf.getBuffer(), width, height, (int32)width,
                                              RASTER_COMP_A8);
    }

    cRasterCompImage& image() { return m_image; }

    uint32 get(uint32 x, uint32 y) const { return m_buf[y * m_width + x]; }

    // The covered area in pixels, from the 8-bit coverage.
    double area() const
    {
        uint64 s = 0;
        for (uint32 i = 0; i < m_width * m_height; i++)
            s += m_buf[i];
        return s / 255.0;
    }

private:
    uint32 m_width;
    uint32 m_height;
    cArray<uint8> m_buf;
    cRasterCompImage m_image;
};

// The area of the outline, filled with the winding rule inside a 'width' x 'height' image.
double areaOf(const cRasterPath& outline, uint32 width, uint32 height)
{
    cStrokeMask mask(width, height);
    cRasterPolygonCoverage polygon;
    polygon.reset(cRasterRect(0, 0, (int32)width, (int32)height));
    outline.addTo(polygon);
    polygon.close();
    polygon.render(RASTER_WINDING, mask.image());
    return mask.area();
}

cRasterStroke makePen(double width, RasterPathCap cap = RASTER_CAP_BUTT,
                      RasterPathJoin join = RASTER_JOIN_MITER, double limit = 10)
{
    cRasterStroke pen;
    pen.width = width;
    pen.cap = cap;
    pen.join = join;
    pen.miterLimit = limit;
    return pen;
}

// An open polyline through the points xy[0..2n), built under m.
cRasterPath polyline(const cRasterMatrix& m, const double* xy, uint32 n)
{
    cRasterPath p;
    p.moveTo(m, xy[0], xy[1]);
    for (uint32 i = 1; i < n; i++)
        p.lineTo(m, xy[2 * i], xy[2 * i + 1]);
    return p;
}

// The outline of a path, with the identity transform and no dashes unless given.
cRasterPath outlineOf(const cRasterPath& path, const cRasterStroke& pen,
                      const cRasterMatrix& m = cRasterMatrix())
{
    cRasterPath out;
    pen.outline(path, m, out);
    return out;
}

// Counts the subpaths of two points or more.
uint32 polygonCount(const cRasterPath& p)
{
    uint32 n = 0;
    for (uint32 s = 0; s < p.getSubpathCount(); s++)
        if (p.getSubpath(s).count >= 2)
            n++;
    return n;
}

// A round cap of radius r on a straight line: the fan of the chords which the path gives it.
// The chords of a half turn, each of angle pi / n, sum to n / 2 r^2 sin(pi / n).
double roundCapArea(double r)
{
    const uint32 n = cRasterPath::segments(r, RASTER_PI);
    return (n / 2.0) * r * r * rasterSin(RASTER_PI / n);
}

// The butt line, the square caps and the round caps: areas and bounds.
void test_caps()
{
    const double xy[4] = {10, 20, 50, 20};
    const cRasterPath path = polyline(cRasterMatrix(), xy, 2);

    cRasterPath butt = outlineOf(path, makePen(4, RASTER_CAP_BUTT));
    TESTS_ASSERT(nearValue(areaOf(butt, 64, 64), 160, 0.4));
    cRasterRect b = butt.getBounds(cRasterRect(0, 0, 64, 64));
    TESTS_ASSERT(b.left == 10 && b.top == 18 && b.right == 50 && b.bottom == 22);

    cRasterPath square = outlineOf(path, makePen(4, RASTER_CAP_SQUARE));
    TESTS_ASSERT(nearValue(areaOf(square, 64, 64), 176, 0.4));
    b = square.getBounds(cRasterRect(0, 0, 64, 64));
    TESTS_ASSERT(b.left == 8 && b.top == 18 && b.right == 52 && b.bottom == 22);

    // Two half discs of radius 2, each a fan of chords, added to the 40 x 4 body.
    cRasterPath round = outlineOf(path, makePen(4, RASTER_CAP_ROUND));
    TESTS_ASSERT(nearValue(areaOf(round, 64, 64), 160 + 2 * roundCapArea(2), 0.4));
    TESTS_ASSERT(nearValue(roundCapArea(2), RASTER_PI * 4 / 2, 0.2));
    b = round.getBounds(cRasterRect(0, 0, 64, 64));
    TESTS_ASSERT(b.left == 8 && b.right >= 52 && b.right <= 53);
}

// A right angle and a sharp corner, each with the miter limit below and above its ratio.
void test_joins()
{
    // Right angle: the miter length is sqrt(2) of the width, so the limit sqrt(2) decides.
    const double corner[6] = {10, 10, 50, 10, 50, 50};
    const cRasterPath path = polyline(cRasterMatrix(), corner, 3);
    // The L has an outer square corner of 2 x 2 beyond the bevel's cut of 2: 320 with the
    // miter and 318 with the bevel.
    TESTS_ASSERT(nearValue(areaOf(outlineOf(path, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_MITER, 1.415)),
                             64, 64), 320, 0.4));
    TESTS_ASSERT(nearValue(areaOf(outlineOf(path, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_MITER, 1.41)),
                             64, 64), 318, 0.4));
    TESTS_ASSERT(nearValue(areaOf(outlineOf(path, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_BEVEL, 10)),
                             64, 64), 318, 0.4));
    // The round join is the quarter disc of the corner, less the bevel's triangle of area 2.
    const uint32 n = cRasterPath::segments(2, RASTER_PI / 2);
    const double quarter = (n / 2.0) * 4 * rasterSin(RASTER_PI / 2 / n);
    TESTS_ASSERT(nearValue(areaOf(outlineOf(path, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_ROUND)),
                             64, 64), 318 + quarter - 2, 0.4));

    // Sharp corner: a turn of 160 degrees, so the interior angle is 20 degrees. With a width of 4
    // the miter reaches 2 / sin(10 degrees) = 11.5 from the corner, and its limit is 5.76.
    const double v0 = 50, v1 = 0;
    const double ex = rasterCos(160 * RASTER_PI / 180), ey = rasterSin(160 * RASTER_PI / 180);
    const double sharp[6] = {0, 0, v0, v1, v0 + 50 * ex, v1 + 50 * ey};
    const cRasterPath turn = polyline(cRasterMatrix(), sharp, 3);
    // Outward bisector of the corner: the sum of the two outer normals, normalised.
    const double n1x = 0, n1y = -1, n2x = ey, n2y = -ex;
    const double bl = rasterSqrt((n1x + n2x) * (n1x + n2x) + (n1y + n2y) * (n1y + n2y));
    const double bx = (n1x + n2x) / bl, by = (n1y + n2y) / bl;
    const double farX = v0 + 9 * bx, farY = v1 + 9 * by;
    const double nearX = v0 + 5 * bx, nearY = v1 + 5 * by;
    cRasterPath miter6 = outlineOf(turn, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_MITER, 6));
    cRasterPath miter5 = outlineOf(turn, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_MITER, 5));
    TESTS_ASSERT(miter6.contains(farX, farY, RASTER_WINDING));
    TESTS_ASSERT(miter6.contains(nearX, nearY, RASTER_WINDING));
    TESTS_ASSERT(!miter5.contains(farX, farY, RASTER_WINDING));
    TESTS_ASSERT(!miter5.contains(nearX, nearY, RASTER_WINDING));
    cRasterPath round = outlineOf(turn, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_ROUND));
    TESTS_ASSERT(round.contains(v0 + 1.9 * bx, v1 + 1.9 * by, RASTER_WINDING));
    TESTS_ASSERT(!outlineOf(turn, makePen(2, RASTER_CAP_BUTT, RASTER_JOIN_BEVEL))
                     .contains(v0 + 1.9 * bx, v1 + 1.9 * by, RASTER_WINDING));
}

// A closed rectangle: two polygons, no caps, one point per join on each side.
void test_closed_rect()
{
    cRasterPath rectangle;
    rectangle.rect(cRasterMatrix(), 10, 10, 10, 6);
    const cRasterPath out = outlineOf(rectangle, makePen(2));
    TESTS_ASSERT(polygonCount(out) == 2);
    for (uint32 s = 0; s < out.getSubpathCount(); s++)
        if (out.getSubpath(s).count >= 2)
        {
            // Four sides of two points each, and one point for each of the four joins.
            TESTS_ASSERT(out.getSubpath(s).count == 12);
            TESTS_ASSERT(out.getSubpath(s).closed);
        }
    // The ring is 12 x 8 outside and 8 x 4 inside.
    TESTS_ASSERT(nearValue(areaOf(out, 32, 32), 96 - 32, 0.4));
    TESTS_ASSERT(!out.contains(15, 13, RASTER_WINDING));
    TESTS_ASSERT(out.contains(10, 13, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(8.5, 13, RASTER_WINDING));
}

// A zero-length subpath draws nothing with any cap, as the original stroker does.
void test_zero_length()
{
    const cRasterMatrix id;
    const cRasterStroke caps[3] = {makePen(4, RASTER_CAP_BUTT), makePen(4, RASTER_CAP_ROUND),
                                   makePen(4, RASTER_CAP_SQUARE)};
    for (uint32 c = 0; c < 3; c++)
    {
        cRasterPath same;
        same.moveTo(id, 10, 10);
        same.lineTo(id, 10, 10);
        TESTS_ASSERT(outlineOf(same, caps[c]).isEmpty());
        cRasterPath alone;
        alone.moveTo(id, 10, 10);
        TESTS_ASSERT(outlineOf(alone, caps[c]).isEmpty());
        // Beside a real line, the line alone is drawn.
        cRasterPath both;
        both.moveTo(id, 10, 10);
        both.lineTo(id, 10, 10);
        both.moveTo(id, 0, 30);
        both.lineTo(id, 20, 30);
        const cRasterPath out = outlineOf(both, caps[c]);
        TESTS_ASSERT(polygonCount(out) == 1);
    }
}

// Dashes at known places: the offset, the negative and the huge offset, the odd count, a
// corner and a closed path.
void test_dashes()
{
    const double xy[4] = {0, 0, 100, 0};
    const cRasterPath line = polyline(cRasterMatrix(), xy, 2);
    cRasterStroke pen = makePen(2);
    pen.dash.changeSize(2);
    pen.dash[0] = 10;
    pen.dash[1] = 10;
    cRasterPath out = outlineOf(line, pen);
    TESTS_ASSERT(out.contains(5, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(15, 0, RASTER_WINDING));
    TESTS_ASSERT(out.contains(25, 0, RASTER_WINDING));
    TESTS_ASSERT(out.contains(85, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(95, 0, RASTER_WINDING));

    // An offset of 5 starts 5 into the first dash. -15 is the same, since the period is 20.
    const double offsets[3] = {5, -15, 1e6 + 5};
    for (uint32 k = 0; k < 3; k++)
    {
        pen.dashOffset = offsets[k];
        out = outlineOf(line, pen);
        TESTS_ASSERT(out.contains(2, 0, RASTER_WINDING));
        TESTS_ASSERT(!out.contains(7, 0, RASTER_WINDING));
        TESTS_ASSERT(out.contains(17, 0, RASTER_WINDING));
    }
    pen.dashOffset = 0;

    // Odd count: [10, 5, 10] is repeated: on 0-10, off 10-15, on 15-25, off 25-35, on 35-40.
    pen.dash.changeSize(3);
    pen.dash[0] = 10;
    pen.dash[1] = 5;
    pen.dash[2] = 10;
    out = outlineOf(line, pen);
    TESTS_ASSERT(out.contains(5, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(12, 0, RASTER_WINDING));
    TESTS_ASSERT(out.contains(20, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(30, 0, RASTER_WINDING));
    TESTS_ASSERT(out.contains(37, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(45, 0, RASTER_WINDING));

    // Across a corner: the dash of 25 runs over the corner at (20, 0) and its join is drawn.
    const double bent[6] = {0, 0, 20, 0, 20, 20};
    const cRasterPath corner = polyline(cRasterMatrix(), bent, 3);
    cRasterStroke cornerPen = makePen(2);
    cornerPen.dash.changeSize(2);
    cornerPen.dash[0] = 25;
    cornerPen.dash[1] = 5;
    out = outlineOf(corner, cornerPen);
    TESTS_ASSERT(out.contains(20.5, -0.5, RASTER_WINDING));
    TESTS_ASSERT(out.contains(20, 3, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(20, 6, RASTER_WINDING));

    // Closed: the dashes run round the square, and its sides alternate.
    cRasterPath square;
    square.rect(cRasterMatrix(), 0, 0, 10, 10);
    cRasterStroke squarePen = makePen(2);
    squarePen.dash.changeSize(2);
    squarePen.dash[0] = 10;
    squarePen.dash[1] = 10;
    out = outlineOf(square, squarePen);
    TESTS_ASSERT(out.contains(5, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(10, 5, RASTER_WINDING));
    TESTS_ASSERT(out.contains(5, 10, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(0, 5, RASTER_WINDING));

    // The dash which wraps the closing corner has butt ends there, as the original: the corner
    // notch at (0, 0) is not drawn. (A canvas would join the two ends.)
    squarePen.dash[0] = 40;
    squarePen.dash[1] = 10;
    out = outlineOf(square, squarePen);
    TESTS_ASSERT(out.contains(5, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(-0.5, -0.5, RASTER_WINDING));
}

// Two overlapping pieces which run opposite ways are both filled: the winding rule does not
// cancel them.
void test_opposite_pieces()
{
    const double there[4] = {0, 4, 20, 4};
    const double back[4] = {20, 4, 0, 4};
    cRasterPath path = polyline(cRasterMatrix(), there, 2);
    path.add(polyline(cRasterMatrix(), back, 2), cRasterMatrix());
    const cRasterPath out = outlineOf(path, makePen(2));
    TESTS_ASSERT(polygonCount(out) == 2);
    TESTS_ASSERT(out.contains(10, 4.5, RASTER_WINDING));
    // The line is 20 by 2 whichever way it runs: the pieces are not added or cancelled.
    TESTS_ASSERT(nearValue(areaOf(out, 32, 8), 40, 0.4));
}

// A mirrored transform gives the same figure as the mirror image of the device path.
void test_mirror()
{
    const double xy[6] = {10, 20, 50, 20, 50, 60};
    const cRasterMatrix mirror(-1, 0, 0, 1, 100, 0);
    const cRasterMatrix id;
    const cRasterPath under = polyline(mirror, xy, 3);
    cRasterPath mirrored;
    mirrored.moveTo(id, 90, 20);
    mirrored.lineTo(id, 50, 20);
    mirrored.lineTo(id, 50, 60);
    const cRasterStroke pen = makePen(4, RASTER_CAP_ROUND, RASTER_JOIN_ROUND);
    const cRasterPath a = outlineOf(under, pen, mirror);
    const cRasterPath b = outlineOf(mirrored, pen);
    TESTS_ASSERT(nearValue(areaOf(a, 128, 128), areaOf(b, 128, 128), 0.01));
    for (uint32 y = 0; y < 64; y += 3)
        for (uint32 x = 0; x < 128; x += 3)
        {
            const double px = x + 0.5, py = y + 0.5;
            TESTS_ASSERT(a.contains(px, py, RASTER_WINDING) == b.contains(px, py, RASTER_WINDING));
        }
    // A negative scale is a mirror too. Its pen is 8 wide on the device, so the same figure
    // is the identity stroke of width 8 through the device points (20, 60), (100, 60), (100, -20).
    const cRasterMatrix flip(2, 0, 0, -2, 0, 100);
    const cRasterPath c = outlineOf(polyline(flip, xy, 3), makePen(4, RASTER_CAP_ROUND,
                                                                    RASTER_JOIN_ROUND), flip);
    const double devXY[6] = {20, 60, 100, 60, 100, -20};
    const cRasterPath d = outlineOf(polyline(id, devXY, 3), makePen(8, RASTER_CAP_ROUND,
                                                                    RASTER_JOIN_ROUND));
    for (uint32 y = 0; y < 100; y += 3)
        for (uint32 x = 0; x < 128; x += 3)
        {
            const double px = x + 0.5, py = y - 30 + 0.5;
            TESTS_ASSERT(c.contains(px, py, RASTER_WINDING) == d.contains(px, py, RASTER_WINDING));
        }
}

// A transform with different scales gives an elliptic pen: the round cap is a half ellipse.
void test_elliptic_pen()
{
    const cRasterMatrix m(3, 0, 0, 1, 0, 0);
    const double xy[4] = {0, 0, 10, 0};
    const cRasterPath path = polyline(m, xy, 2);
    const cRasterPath out = outlineOf(path, makePen(2, RASTER_CAP_ROUND), m);
    // The half ellipse has semi-axes 3 and 1; the chords stay inside it.
    TESTS_ASSERT(out.contains(-2.45, 0.5, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(-2.75, 0.5, RASTER_WINDING));
    TESTS_ASSERT(out.contains(0, 0.95, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(0, 1.05, RASTER_WINDING));
}

// Round joins: the chords of the arc stay within RASTER_PATH_FLATNESS inside the circle of
// half the width around the corner.
void test_round_join_circle()
{
    const double bent[6] = {0, 0, 20, 0, 20, 20};
    const cRasterPath corner = polyline(cRasterMatrix(), bent, 3);
    const double half = 5;
    const cRasterPath out = outlineOf(corner, makePen(2 * half, RASTER_CAP_BUTT, RASTER_JOIN_ROUND));
    uint32 onCircle = 0;
    for (uint32 s = 0; s < out.getSubpathCount(); s++)
    {
        const cRasterSubpath& sub = out.getSubpath(s);
        for (uint32 i = 0; i + 1 < sub.count; i++)
        {
            const cRasterPathPoint& a = out.getPoint(sub.first + i);
            const cRasterPathPoint& b = out.getPoint(sub.first + i + 1);
            const double da = rasterSqrt((a.x - 20) * (a.x - 20) + a.y * a.y);
            const double db = rasterSqrt((b.x - 20) * (b.x - 20) + b.y * b.y);
            if (rasterAbs(da - half) > geomTol() || rasterAbs(db - half) > geomTol())
                continue;
            // The chord between two points of the circle.
            const double mx = (a.x + b.x) / 2 - 20, my = (a.y + b.y) / 2;
            const double dm = rasterSqrt(mx * mx + my * my);
            TESTS_ASSERT(dm <= half + geomTol());
            TESTS_ASSERT(dm >= half - RASTER_PATH_FLATNESS - geomTol());
            onCircle++;
        }
    }
    // A quarter turn has at least three chords.
    TESTS_ASSERT(onCircle >= 3);
}

// The coverage of a stroke rasterised: the full rows, and the partial rows at 0.75.
void test_coverage()
{
    const double xy[4] = {10, 20, 50, 20};
    const cRasterPath path = polyline(cRasterMatrix(), xy, 2);
    cRasterPath out = outlineOf(path, makePen(3.5));
    cStrokeMask mask(64, 40);
    cRasterPolygonCoverage polygon;
    polygon.reset(cRasterRect(0, 0, 64, 40));
    out.addTo(polygon);
    polygon.close();
    polygon.render(RASTER_WINDING, mask.image());
    // y from 18.25 to 21.75: rows 18 and 21 are a quarter uncovered.
    TESTS_ASSERT(rasterAbs((double)mask.get(30, 18) - 191.25) <= 1);
    TESTS_ASSERT(rasterAbs((double)mask.get(30, 21) - 191.25) <= 1);
    TESTS_ASSERT(mask.get(30, 19) == 255);
    TESTS_ASSERT(mask.get(30, 20) == 255);
    TESTS_ASSERT(mask.get(30, 17) == 0);
    TESTS_ASSERT(mask.get(30, 22) == 0);
    TESTS_ASSERT(mask.get(9, 19) == 0);
    TESTS_ASSERT(mask.get(10, 19) == 255);
}

// Shapes outside the image, and a clip: the clip holds the stroke to its rectangle.
void test_outside_and_clip()
{
    const double xy[4] = {-50, 5, -10, 5};
    cRasterPath off = polyline(cRasterMatrix(), xy, 2);
    TESTS_ASSERT(nearValue(areaOf(outlineOf(off, makePen(2)), 20, 20), 0, 0.01));
    const double crossing[4] = {-10, 5, 10, 5};
    cRasterPath cross = polyline(cRasterMatrix(), crossing, 2);
    // Only the part from x = 0 to 10 lies in the 20 x 20 image: 10 by 2.
    TESTS_ASSERT(nearValue(areaOf(outlineOf(cross, makePen(2)), 20, 20), 20, 0.4));
}

// The outline is appended to what it already holds.
void test_appends()
{
    cRasterPath out;
    out.rect(cRasterMatrix(), 0, 0, 5, 5);
    const uint32 before = out.getSubpathCount();
    const double xy[4] = {10, 10, 20, 10};
    const cRasterPath path = polyline(cRasterMatrix(), xy, 2);
    makePen(2).outline(path, cRasterMatrix(), out);
    TESTS_ASSERT(out.getSubpathCount() > before);
    TESTS_ASSERT(out.getSubpath(0).count == 4);
}

// Hostile input: widths which are not positive, a transform which collapses, lengths which
// are negative or not finite, too many lengths, huge numbers and a dash over an enormous
// number of periods.
void test_hostile()
{
    const double xy[4] = {0, 0, 50, 0};
    const cRasterPath path = polyline(cRasterMatrix(), xy, 2);
    const double inf = 1e308 * 10, nan = inf - inf;
    const double widths[4] = {0, -1, inf, nan};
    for (uint32 k = 0; k < 4; k++)
        TESTS_ASSERT(outlineOf(path, makePen(widths[k])).isEmpty());
    // A transform which cannot be inverted draws nothing.
    TESTS_ASSERT(outlineOf(path, makePen(2), cRasterMatrix(0, 0, 0, 0, 0, 0)).isEmpty());
    // An empty path draws nothing.
    TESTS_ASSERT(outlineOf(cRasterPath(), makePen(2)).isEmpty());

    // Negative, not finite or all-zero lengths make the pen solid.
    const double bad[4] = {-1, inf, nan, 0};
    for (uint32 k = 0; k < 4; k++)
    {
        cRasterStroke pen = makePen(2);
        pen.dash.changeSize(2);
        pen.dash[0] = bad[k];
        pen.dash[1] = 10;
        if (k == 3)
            pen.dash[1] = 0;
        const cRasterPath out = outlineOf(path, pen);
        TESTS_ASSERT(out.contains(15, 0, RASTER_WINDING));
    }
    // Two huge lengths sum to an infinity: solid as well.
    cRasterStroke huge = makePen(2);
    huge.dash.changeSize(2);
    huge.dash[0] = 1e308;
    huge.dash[1] = 1e308;
    TESTS_ASSERT(outlineOf(path, huge).contains(15, 0, RASTER_WINDING));

    // A dash offset which is not a number is no offset.
    cRasterStroke nanOffset = makePen(2);
    nanOffset.dash.changeSize(2);
    nanOffset.dash[0] = 10;
    nanOffset.dash[1] = 10;
    nanOffset.dashOffset = nan;
    const cRasterPath withOffset = outlineOf(path, nanOffset);
    TESTS_ASSERT(withOffset.contains(5, 0, RASTER_WINDING));
    TESTS_ASSERT(!withOffset.contains(15, 0, RASTER_WINDING));

    // Beyond MAX_DASHES the lengths are ignored: 200 ones make a pattern of 64 lengths.
    cRasterStroke many = makePen(2);
    many.dash.changeSize(200);
    for (uint32 i = 0; i < 200; i++)
        many.dash[i] = 1;
    const cRasterPath manyOut = outlineOf(path, many);
    TESTS_ASSERT(manyOut.contains(0.5, 0, RASTER_WINDING));
    TESTS_ASSERT(!manyOut.contains(1.5, 0, RASTER_WINDING));
    TESTS_ASSERT(manyOut.getPointCount() <= cRasterPath::MAX_POINTS);

    // A dash far smaller than a pixel on a very long line finishes, within the cut budget.
    const double longXY[4] = {0, 0, 1e6, 0};
    cRasterStroke tiny = makePen(2);
    tiny.dash.changeSize(2);
    tiny.dash[0] = 1e-6;
    tiny.dash[1] = 1e-6;
    const cRasterPath tinyOut = outlineOf(polyline(cRasterMatrix(), longXY, 2), tiny);
    TESTS_ASSERT(tinyOut.getPointCount() <= cRasterPath::MAX_POINTS);

    // Huge coordinates, and a huge width, stay within the outline and do not fail.
    const double hugeXY[4] = {1e300, 0, -1e300, 1e300};
    const cRasterPath hugePath = polyline(cRasterMatrix(), hugeXY, 2);
    TESTS_ASSERT(outlineOf(hugePath, makePen(1)).getPointCount() <= cRasterPath::MAX_POINTS);
    TESTS_ASSERT(outlineOf(path, makePen(1e300)).getPointCount() <= cRasterPath::MAX_POINTS);

    // A miter limit which is not a number makes every miter a bevel.
    const cRasterPath nanLimit = outlineOf(path, makePen(2, RASTER_CAP_BUTT, RASTER_JOIN_MITER,
                                                         nan));
    TESTS_ASSERT(!nanLimit.isEmpty());
}


// A dash offset beyond the first dash starts the pattern in the gap that follows it.
void test_offset_beyond_first()
{
    const double xy[4] = {0, 0, 40, 0};
    cRasterStroke pen = makePen(2);
    pen.dash.changeSize(2);
    pen.dash[0] = 10;
    pen.dash[1] = 10;
    pen.dashOffset = 12;
    const cRasterPath out = outlineOf(polyline(cRasterMatrix(), xy, 2), pen);
    TESTS_ASSERT(!out.contains(4, 0, RASTER_WINDING));
    TESTS_ASSERT(out.contains(12, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(20, 0, RASTER_WINDING));
}

// The closing segment of a dashed closed path is dashed too: a dash of 35 covers its first 5.
void test_closing_segment_dashed()
{
    cRasterPath square;
    square.rect(cRasterMatrix(), 0, 0, 10, 10);
    cRasterStroke pen = makePen(2);
    pen.dash.changeSize(2);
    pen.dash[0] = 35;
    pen.dash[1] = 5;
    const cRasterPath out = outlineOf(square, pen);
    // The closing side runs from (0, 10) down to (0, 0), at distances 30 to 40.
    TESTS_ASSERT(out.contains(0, 9, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(0, 3, RASTER_WINDING));
}

// A round join at the far end of a reversal: A to B and back to A.
void test_reversal_round()
{
    const double xy[6] = {0, 0, 20, 0, 0, 0};
    const cRasterPath path = polyline(cRasterMatrix(), xy, 3);
    const cRasterPath round = outlineOf(path, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_ROUND));
    TESTS_ASSERT(round.contains(21, 0, RASTER_WINDING));
    TESTS_ASSERT(round.contains(20.5, 1.5, RASTER_WINDING));
    const cRasterPath bevel = outlineOf(path, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_BEVEL));
    TESTS_ASSERT(!bevel.contains(21, 0, RASTER_WINDING));
}

// The right angle of the L at a miter limit of exactly sqrt(2): the miter is kept.
void test_limit_exactly_sqrt2()
{
    const double corner[6] = {10, 10, 50, 10, 50, 50};
    const cRasterPath path = polyline(cRasterMatrix(), corner, 3);
    // The miter corner is the square from (50, 8) to (52, 10), beyond the bevel line y = x - 42.
    const cRasterPath atLimit = outlineOf(path, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_MITER,
                                                        rasterSqrt(2.0)));
    TESTS_ASSERT(atLimit.contains(51.5, 8.3, RASTER_WINDING));
    const cRasterPath below = outlineOf(path, makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_MITER, 1.41));
    TESTS_ASSERT(!below.contains(51.5, 8.3, RASTER_WINDING));
}

// The inner side of a sharp turn: the vertex itself is on the outline, where the two offsets
// of the inner side cross over.
void test_inner_side_sharp()
{
    const double v0 = 50, v1 = 0;
    const double ex = rasterCos(160 * RASTER_PI / 180), ey = rasterSin(160 * RASTER_PI / 180);
    const double sharp[6] = {0, 0, v0, v1, v0 + 50 * ex, v1 + 50 * ey};
    const cRasterPath out = outlineOf(polyline(cRasterMatrix(), sharp, 3), makePen(4));
    bool vertex = false;
    for (uint32 s = 0; s < out.getSubpathCount(); s++)
        for (uint32 i = 0; i < out.getSubpath(s).count; i++)
        {
            const cRasterPathPoint& p = out.getPoint(out.getSubpath(s).first + i);
            if (rasterAbs(p.x - v0) <= geomTol() && rasterAbs(p.y - v1) <= geomTol())
                vertex = true;
        }
    TESTS_ASSERT(vertex);
}

// A turn which crosses the angle pi: the round join goes the short way, on either side.
void test_turn_across_pi()
{
    const double up[6] = {50, 0, 0, 0, -10, -1};
    const double down[6] = {50, 0, 0, 0, -10, 1};
    const cRasterStroke pen = makePen(4, RASTER_CAP_BUTT, RASTER_JOIN_ROUND);
    const cRasterPath a = outlineOf(polyline(cRasterMatrix(), up, 3), pen);
    TESTS_ASSERT(a.contains(-0.01, 1.9, RASTER_WINDING));
    const cRasterPath b = outlineOf(polyline(cRasterMatrix(), down, 3), pen);
    TESTS_ASSERT(b.contains(-0.01, -1.9, RASTER_WINDING));
}

// Dashes beyond MAX_DASHES are ignored: the 65th length (2 here) must not change the pattern.
void test_dash_limit_65()
{
    const double xy[4] = {0, 0, 100, 0};
    cRasterStroke pen = makePen(2);
    pen.dash.changeSize(65);
    for (uint32 i = 0; i < 64; i++)
        pen.dash[i] = 1;
    pen.dash[64] = 2;
    const cRasterPath out = outlineOf(polyline(cRasterMatrix(), xy, 2), pen);
    TESTS_ASSERT(out.contains(0.5, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(1.5, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(65.5, 0, RASTER_WINDING));
}

// A dash total which overflows is no period: the pen is solid, even beyond the first length.
void test_dash_total_overflow()
{
    const double xy[4] = {0, 0, 50, 0};
    cRasterStroke pen = makePen(2);
    pen.dash.changeSize(2);
    pen.dash[0] = 1e308;
    pen.dash[1] = 1e308;
    pen.dashOffset = 1.5e308;
    TESTS_ASSERT(outlineOf(polyline(cRasterMatrix(), xy, 2), pen).contains(15, 0, RASTER_WINDING));
}

// A stroke whose outline overflows in device space draws nothing: no polygon with a point
// which is not finite is drawn.
void test_device_overflow()
{
    const double xy[4] = {0, 0, 1, 0};
    const cRasterMatrix m(1e100, 0, 0, 1e100, 0, 0);
    const cRasterPath path = polyline(m, xy, 2);
    TESTS_ASSERT(outlineOf(path, makePen(1e300), m).isEmpty());
}

// Round caps stay within the flatness of their circle under a scale: the pen is 20 pixels.
void test_round_cap_scaled()
{
    const cRasterMatrix m(20, 0, 0, 20, 0, 0);
    const double xy[4] = {0, 0, 10, 0};
    const cRasterPath out = outlineOf(polyline(m, xy, 2), makePen(2, RASTER_CAP_ROUND), m);
    const double r = 20;
    for (uint32 s = 0; s < out.getSubpathCount(); s++)
    {
        const cRasterSubpath& sub = out.getSubpath(s);
        for (uint32 i = 0; i + 1 < sub.count; i++)
        {
            const cRasterPathPoint& a = out.getPoint(sub.first + i);
            const cRasterPathPoint& b = out.getPoint(sub.first + i + 1);
            const double da = rasterSqrt(a.x * a.x + a.y * a.y), db = rasterSqrt(b.x * b.x + b.y * b.y);
            if (rasterAbs(da - r) > 1e-6 || rasterAbs(db - r) > 1e-6)
                continue;
            const double mx = (a.x + b.x) / 2, my = (a.y + b.y) / 2;
            TESTS_ASSERT(rasterSqrt(mx * mx + my * my) >= r - RASTER_PATH_FLATNESS - 1e-6);
        }
    }
}

// A closed polyline which ends on its start: the closing side is the segment back to the start.
void test_closed_ends_on_start()
{
    const double xy[8] = {0, 0, 20, 0, 20, 20, 0, 0};
    cRasterPath path = polyline(cRasterMatrix(), xy, 4);
    path.close();
    const cRasterPath out = outlineOf(path, makePen(2));
    TESTS_ASSERT(out.contains(10.7, 9.3, RASTER_WINDING));
    // The inside of the closed figure is not drawn.
    TESTS_ASSERT(!out.contains(8, 2, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(12, 7, RASTER_WINDING));
}

// Dots: a dash of no length shows its caps, along the line. Butt caps draw nothing.
void test_dots()
{
    const double xy[4] = {0, 0, 30, 0};
    cRasterStroke pen = makePen(4, RASTER_CAP_ROUND);
    pen.dash.changeSize(2);
    pen.dash[0] = 0;
    pen.dash[1] = 10;
    const cRasterPath round = outlineOf(polyline(cRasterMatrix(), xy, 2), pen);
    TESTS_ASSERT(round.contains(-1.5, 0, RASTER_WINDING));
    TESTS_ASSERT(round.contains(10, 0, RASTER_WINDING));
    TESTS_ASSERT(round.contains(11.5, 0, RASTER_WINDING));
    TESTS_ASSERT(round.contains(20, 1.5, RASTER_WINDING));
    TESTS_ASSERT(!round.contains(5, 0, RASTER_WINDING));
    // None at the very end: a dash which starts there is not drawn.
    TESTS_ASSERT(!round.contains(30.5, 0, RASTER_WINDING));

    // A square dot is turned along the line, which is not at 45 degrees: the square extends 2
    // beyond the dot along the line, and not beyond it across the line.
    const double diag[4] = {0, 0, 30, 10};
    cRasterStroke square = makePen(4, RASTER_CAP_SQUARE);
    square.dash.changeSize(2);
    square.dash[0] = 0;
    square.dash[1] = 10;
    const cRasterPath sq = outlineOf(polyline(cRasterMatrix(), diag, 2), square);
    const double len = rasterSqrt(1000.0), ux = 30 / len, uy = 10 / len;
    const double cx = 10 * ux, cy = 10 * uy;
    TESTS_ASSERT(sq.contains(cx + 1.9 * ux, cy + 1.9 * uy, RASTER_WINDING));
    TESTS_ASSERT(!sq.contains(cx + 2.5 * ux, cy + 2.5 * uy, RASTER_WINDING));
    cRasterStroke butt = pen;
    butt.cap = RASTER_CAP_BUTT;
    TESTS_ASSERT(outlineOf(polyline(cRasterMatrix(), xy, 2), butt).isEmpty());
}

// A one-point subpath, closed or dashed, draws nothing.
void test_one_point_subpaths()
{
    cRasterPath closed;
    closed.moveTo(cRasterMatrix(), 5, 5);
    closed.close();
    TESTS_ASSERT(outlineOf(closed, makePen(4, RASTER_CAP_ROUND)).isEmpty());
    cRasterPath alone;
    alone.moveTo(cRasterMatrix(), 5, 5);
    cRasterStroke pen = makePen(4, RASTER_CAP_ROUND);
    pen.dash.changeSize(2);
    pen.dash[0] = 0;
    pen.dash[1] = 3;
    TESTS_ASSERT(outlineOf(alone, pen).isEmpty());
}

// cRasterPath::polygon(): a closed subpath of the points; a non-finite point adds nothing; a
// lone moveTo before it is replaced; the points which do not fit are cut off at MAX_POINTS.
void test_polygon()
{
    const cRasterPathPoint square[4] = {cRasterPathPoint(0, 0), cRasterPathPoint(10, 0),
                                        cRasterPathPoint(10, 10), cRasterPathPoint(0, 10)};
    cRasterPath p;
    p.moveTo(cRasterMatrix(), 50, 50);
    p.polygon(square, 4);
    TESTS_ASSERT(p.getSubpath(0).count == 4 && p.getSubpath(0).closed && p.getSubpath(0).first == 0);
    TESTS_ASSERT(nearValue(areaOf(p, 16, 16), 100, 0.01));

    const double inf = 1e308 * 10;
    const cRasterPathPoint bad[3] = {cRasterPathPoint(0, 0), cRasterPathPoint(inf, 1),
                                     cRasterPathPoint(2, 2)};
    cRasterPath q;
    q.polygon(bad, 3);
    q.polygon(square, 0);
    TESTS_ASSERT(q.isEmpty());

    cRasterPath full;
    full.moveTo(cRasterMatrix(), 0, 0);
    while (full.getPointCount() < cRasterPath::MAX_POINTS - 2)
        full.lineTo(cRasterMatrix(), 1, 1);
    full.polygon(square, 4);
    TESTS_ASSERT(full.getPointCount() == cRasterPath::MAX_POINTS);
}

// The limits. A zigzag of 200000 vertices is drawn as far as the points allow.
void test_limit_zigzag()
{
    cRasterPath path;
    for (uint32 i = 0; i < 200000; i++)
        if (i == 0)
            path.moveTo(cRasterMatrix(), 0, 0);
        else
            path.lineTo(cRasterMatrix(), (double)i, (i & 1) ? 20.0 : 0.0);
    const cRasterPath out = outlineOf(path, makePen(2, RASTER_CAP_BUTT, RASTER_JOIN_ROUND));
    TESTS_ASSERT(!out.isEmpty());
    TESTS_ASSERT(out.contains(0.5, 10, RASTER_WINDING));
    TESTS_ASSERT(out.contains(30000.5, 10, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(199990.5, 10, RASTER_WINDING));
    TESTS_ASSERT(out.getPointCount() <= cRasterPath::MAX_POINTS);
}

// A closed polygon of 200000 points is cut off as an open line: it is not a filled disc.
void test_limit_closed()
{
    cRasterPath path;
    const double pi2 = 2 * RASTER_PI;
    for (uint32 i = 0; i < 200000; i++)
    {
        const double t = pi2 * i / 200000;
        const double x = 1000 * rasterCos(t), y = 1000 * rasterSin(t);
        if (i == 0)
            path.moveTo(cRasterMatrix(), x, y);
        else
            path.lineTo(cRasterMatrix(), x, y);
    }
    path.close();
    const cRasterPath out = outlineOf(path, makePen(2));
    TESTS_ASSERT(!out.isEmpty());
    TESTS_ASSERT(out.contains(999.5, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(0, 0, RASTER_WINDING));
}

// The cuts of a call: 17 dashed lines of 16000 with two cuts per dash period of 2 (4 cuts a
// period); the cuts run out inside the 17th line, at x = 6144. Each line is visible at x = 1.5.
void test_limit_cuts()
{
    cRasterStroke pen = makePen(2);
    pen.dash.changeSize(4);
    pen.dash[0] = 0;
    pen.dash[1] = 1;
    pen.dash[2] = 1;
    pen.dash[3] = 0;
    cRasterPath path;
    for (uint32 k = 0; k < 17; k++)
    {
        path.moveTo(cRasterMatrix(), 0, 10.0 * k);
        path.lineTo(cRasterMatrix(), 16000, 10.0 * k);
    }
    const cRasterPath out = outlineOf(path, pen);
    TESTS_ASSERT(out.contains(1.5, 150, RASTER_WINDING));
    TESTS_ASSERT(out.contains(10001.5, 150, RASTER_WINDING));
    TESTS_ASSERT(out.contains(3001.5, 160, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(10001.5, 160, RASTER_WINDING));
}

// The cuts of one subpath are limited to MAX_CUTS (65536 here): after them the rest of the
// subpath is drawn as one piece, as in Chevron. The dashes of [1, 1] are cut at x = 1, 2, ...;
// the cut budget runs out at x = 65536, and the pattern beyond is solid.
void test_limit_subpath_cuts()
{
    cRasterStroke pen = makePen(2);
    pen.dash.changeSize(2);
    pen.dash[0] = 1;
    pen.dash[1] = 1;
    const double xy[4] = {0, 0, 140000, 0};
    const cRasterPath out = outlineOf(polyline(cRasterMatrix(), xy, 2), pen);
    TESTS_ASSERT(out.contains(0.5, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(1.5, 0, RASTER_WINDING));
    TESTS_ASSERT(out.contains(65000.5, 0, RASTER_WINDING));
    TESTS_ASSERT(out.contains(65537.5, 0, RASTER_WINDING));
}

// 600 dashed lines of 1000 pixels: the first is drawn, and the last is not.
void test_limit_many_lines()
{
    cRasterStroke pen = makePen(2);
    pen.dash.changeSize(2);
    pen.dash[0] = 1;
    pen.dash[1] = 1;
    cRasterPath path;
    for (uint32 k = 0; k < 600; k++)
    {
        path.moveTo(cRasterMatrix(), 0, 10.0 * k);
        path.lineTo(cRasterMatrix(), 1000, 10.0 * k);
    }
    const cRasterPath out = outlineOf(path, pen);
    TESTS_ASSERT(out.contains(0.5, 0, RASTER_WINDING));
    TESTS_ASSERT(!out.contains(0.5, 5990, RASTER_WINDING));
    TESTS_ASSERT(out.getPointCount() <= cRasterPath::MAX_POINTS);
}

} // namespace

class cTestRasterPathStroke : public cTestObject
{
public:
    virtual void test()
    {
        test_caps();
        test_joins();
        test_closed_rect();
        test_zero_length();
        test_dashes();
        test_opposite_pieces();
        test_mirror();
        test_elliptic_pen();
        test_round_join_circle();
        test_coverage();
        test_outside_and_clip();
        test_appends();
        test_hostile();
        test_offset_beyond_first();
        test_closing_segment_dashed();
        test_reversal_round();
        test_limit_exactly_sqrt2();
        test_inner_side_sharp();
        test_turn_across_pi();
        test_dash_limit_65();
        test_dash_total_overflow();
        test_device_overflow();
        test_round_cap_scaled();
        test_closed_ends_on_start();
        test_dots();
        test_one_point_subpaths();
        test_polygon();
        test_limit_zigzag();
        test_limit_closed();
        test_limit_cuts();
        test_limit_many_lines();
        test_limit_subpath_cuts();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterPathStroke g_globalTestRasterPathStroke;
