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
 * test_rasterPath.cpp
 *
 * Tests of rasterPath.h, in the exact and in the VISION_FAST_MATH build. The expected
 * points are computed here from the geometry (the circle, the Bezier formulas, the
 * centres of the arcs), not read back from the path. The geometric tolerance is 1e-9 in the
 * exact build and 1e-6 in the fast one, which only changes the trigonometry.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterPolygon.h"
#include "Vision/raster/rasterPath.h"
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

double dist(double ax, double ay, double bx, double by)
{
    const double dx = ax - bx, dy = ay - by;
    return rasterSqrt(dx * dx + dy * dy);
}

// Distance from (px, py) to the segment a-b.
double segmentDist(double px, double py, const cRasterPathPoint& a, const cRasterPathPoint& b)
{
    const double vx = b.x - a.x, vy = b.y - a.y;
    const double len2 = vx * vx + vy * vy;
    double t = len2 > 0 ? ((px - a.x) * vx + (py - a.y) * vy) / len2 : 0;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return dist(px, py, a.x + t * vx, a.y + t * vy);
}

uint32 textLength(const char* s)
{
    uint32 n = 0;
    while (s[n])
        n++;
    return n;
}

cRasterPath svgPath(const char* s, const cRasterMatrix& m = cRasterMatrix())
{
    cRasterPath p;
    p.svg(m, s, textLength(s));
    return p;
}

// The two paths have the same subpaths, closed flags and points (within tol).
bool samePath(const cRasterPath& a, const cRasterPath& b, double tol)
{
    if (a.getSubpathCount() != b.getSubpathCount() || a.getPointCount() != b.getPointCount())
        return false;
    for (uint32 s = 0; s < a.getSubpathCount(); s++)
    {
        const cRasterSubpath& sa = a.getSubpath(s);
        const cRasterSubpath& sb = b.getSubpath(s);
        if (sa.count != sb.count || sa.closed != sb.closed)
            return false;
        for (uint32 i = 0; i < sa.count; i++)
        {
            const cRasterPathPoint& pa = a.getPoint(sa.first + i);
            const cRasterPathPoint& pb = b.getPoint(sb.first + i);
            if (rasterAbs(pa.x - pb.x) > tol || rasterAbs(pa.y - pb.y) > tol)
                return false;
        }
    }
    return true;
}

// The points of a path of one subpath, all finite.
bool allFinite(const cRasterPath& p)
{
    for (uint32 i = 0; i < p.getPointCount(); i++)
        if (!rasterFinite(p.getPoint(i).x) || !rasterFinite(p.getPoint(i).y))
            return false;
    return true;
}

// The point list of a path of one subpath which begins with a moveTo at P0. Each cubic
// (or quadratic, given as a cubic with the same control polygon) point i is the formula at
// t = i / n, and every chord of the polyline stays within RASTER_PATH_FLATNESS of the curve.
void checkCubic(const cRasterPath& p, const cRasterPathPoint& p0, const cRasterPathPoint& p1,
                const cRasterPathPoint& p2, const cRasterPathPoint& p3, uint32 maxChords = 1024)
{
    TESTS_ASSERT(p.getSubpathCount() == 1);
    const uint32 n = p.getPointCount() - 1;
    TESTS_ASSERT(n >= 1 && n <= maxChords);
    TESTS_ASSERT(rasterAbs(p.getPoint(0).x - p0.x) <= geomTol());
    TESTS_ASSERT(rasterAbs(p.getPoint(0).y - p0.y) <= geomTol());
    for (uint32 i = 1; i <= n; i++)
    {
        const double t = (double)i / n, u = 1 - t;
        const double w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
        const double ex = w0 * p0.x + w1 * p1.x + w2 * p2.x + w3 * p3.x;
        const double ey = w0 * p0.y + w1 * p1.y + w2 * p2.y + w3 * p3.y;
        TESTS_ASSERT(rasterAbs(p.getPoint(i).x - ex) <= geomTol() * 10);
        TESTS_ASSERT(rasterAbs(p.getPoint(i).y - ey) <= geomTol() * 10);
    }
    // The chords, sampled densely, stay within the flatness of the formula.
    for (uint32 k = 0; k <= 2000; k++)
    {
        const double t = k / 2000.0, u = 1 - t;
        const double w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
        const double cx = w0 * p0.x + w1 * p1.x + w2 * p2.x + w3 * p3.x;
        const double cy = w0 * p0.y + w1 * p1.y + w2 * p2.y + w3 * p3.y;
        double best = 1e300;
        for (uint32 i = 0; i < n; i++)
        {
            const double d = segmentDist(cx, cy, p.getPoint(i), p.getPoint(i + 1));
            if (d < best) best = d;
        }
        TESTS_ASSERT(best <= RASTER_PATH_FLATNESS + 1e-9);
    }
}

// A unit circle and the chords of its flattening.
void test_circle()
{
    const double radii[2] = {1, 7.5};
    for (uint32 k = 0; k < 2; k++)
    {
        const double r = radii[k];
        cRasterPath p;
        p.ellipse(cRasterMatrix(), 10, -4, r, r, 0, 0, 2 * RASTER_PI, false);
        TESTS_ASSERT(p.getSubpathCount() == 1);
        const uint32 n = p.getPointCount();
        TESTS_ASSERT(n >= 8);
        for (uint32 i = 0; i < n; i++)
            TESTS_ASSERT(rasterAbs(dist(p.getPoint(i).x, p.getPoint(i).y, 10, -4) - r) <= geomTol());
        // The midpoint of every chord lies inside the circle by at most the flatness.
        for (uint32 i = 0; i + 1 < n; i++)
        {
            const double mx = (p.getPoint(i).x + p.getPoint(i + 1).x) / 2;
            const double my = (p.getPoint(i).y + p.getPoint(i + 1).y) / 2;
            const double d = dist(mx, my, 10, -4);
            TESTS_ASSERT(d <= r + geomTol());
            TESTS_ASSERT(r - d <= RASTER_PATH_FLATNESS + geomTol());
        }
        // The matrix is applied to the circle: the radius doubles.
        cRasterPath q;
        q.ellipse(cRasterMatrix(2, 0, 0, 2, 0, 0), 0, 0, r, r, 0, 0, 2 * RASTER_PI, false);
        for (uint32 i = 0; i < q.getPointCount(); i++)
            TESTS_ASSERT(rasterAbs(dist(q.getPoint(i).x, q.getPoint(i).y, 0, 0) - 2 * r) <=
                         2 * geomTol());
    }
    // The number of chords, from the rule of the flatness.
    TESTS_ASSERT(cRasterPath::segments(1, 2 * RASTER_PI) == 10);
    TESTS_ASSERT(cRasterPath::segments(0, 0) == 1);
    TESTS_ASSERT(cRasterPath::segments(1e9, 1e9) == 4096);
    TESTS_ASSERT(cRasterPath::segments(1e300, 1e300) == 4096);
}

// The cubic and the quadratic, with the current point given by a moveTo (also under a matrix).
void test_bezier()
{
    const cRasterMatrix id;
    cRasterPath p;
    p.moveTo(id, 0, 0);
    p.bezierTo(id, 10, 30, 40, -20, 60, 10);
    checkCubic(p, cRasterPathPoint(0, 0), cRasterPathPoint(10, 30), cRasterPathPoint(40, -20),
               cRasterPathPoint(60, 10));

    // A transform applies to the control points before the formula.
    const cRasterMatrix m(2, 0, 0, 3, 5, -1);
    cRasterPath q;
    q.moveTo(m, 1, 1);
    q.bezierTo(m, 10, 30, 40, -20, 60, 10);
    checkCubic(q, cRasterPathPoint(7, 2), cRasterPathPoint(25, 89), cRasterPathPoint(85, -61),
               cRasterPathPoint(125, 29));

    // A quadratic is the cubic with control points two thirds of the way to the control.
    cRasterPath r;
    r.moveTo(id, 3, 4);
    r.quadraticTo(id, 20, 50, 30, 4);
    const cRasterPathPoint q0(3, 4), qc(20, 50), q2(30, 4);
    checkCubic(r, q0,
               cRasterPathPoint(q0.x + (qc.x - q0.x) * 2 / 3, q0.y + (qc.y - q0.y) * 2 / 3),
               cRasterPathPoint(q2.x + (qc.x - q2.x) * 2 / 3, q2.y + (qc.y - q2.y) * 2 / 3), q2);
    // The quadratic formula itself: Q(t) = (1 - t)^2 P0 + 2 (1 - t) t C + t^2 P2.
    const uint32 qn = r.getPointCount() - 1;
    TESTS_ASSERT(qn >= 1 && qn <= 1024);
    for (uint32 i = 1; i <= qn; i++)
    {
        const double t = (double)i / qn, u = 1 - t;
        const double ex = u * u * q0.x + 2 * u * t * qc.x + t * t * q2.x;
        const double ey = u * u * q0.y + 2 * u * t * qc.y + t * t * q2.y;
        TESTS_ASSERT(rasterAbs(r.getPoint(i).x - ex) <= geomTol() * 10);
        TESTS_ASSERT(rasterAbs(r.getPoint(i).y - ey) <= geomTol() * 10);
    }
}

// Every SVG command, absolute and relative, against the same path built by calls.
void test_svg_equals_calls()
{
    const cRasterMatrix id;
    // Absolute moves, lines, horizontal and vertical lines, and closing.
    {
        cRasterPath a;
        a.moveTo(id, 10, 20); a.lineTo(id, 30, 40); a.lineTo(id, 50, 40);
        a.lineTo(id, 50, 60); a.close();
        TESTS_ASSERT(samePath(a, svgPath("M10 20 L30 40 H50 V60 Z"), 0));
    }
    // Relative forms of the same figure.
    {
        cRasterPath a;
        a.moveTo(id, 10, 10); a.lineTo(id, 20, 10); a.lineTo(id, 20, 20); a.close();
        TESTS_ASSERT(samePath(a, svgPath("m10 10 l10 0 l0 10 z"), 0));
        TESTS_ASSERT(samePath(a, svgPath("M10 10 l10 0 0 10 Z"), 0));
        TESTS_ASSERT(samePath(a, svgPath("M10,10 L20,10,20,20 Z"), 0));
    }
    // Relative horizontal and vertical lines, and implicit lines after a move.
    {
        cRasterPath a;
        a.moveTo(id, 5, 5); a.lineTo(id, 15, 5); a.lineTo(id, 15, 25); a.lineTo(id, 10, 25);
        TESTS_ASSERT(samePath(a, svgPath("M5 5 h10 v20 H10"), 0));
        TESTS_ASSERT(samePath(a, svgPath("m5 5 10 0 0 20 h-5"), 0));
        TESTS_ASSERT(samePath(a, svgPath("M5 5 15 5 15 25 10 25"), 0));
    }
    // After z the next moveTo replaces the lone point which z opened.
    {
        cRasterPath a;
        a.moveTo(id, 0, 0); a.lineTo(id, 10, 0); a.close(); a.moveTo(id, 5, 5); a.lineTo(id, 6, 6);
        TESTS_ASSERT(samePath(a, svgPath("M0 0 L10 0 z M5 5 L6 6"), 0));
        TESTS_ASSERT(a.getSubpathCount() == 2);
        TESTS_ASSERT(a.getSubpath(0).closed && !a.getSubpath(1).closed);
    }
    // Curves: S and T reflect the previous control point; the reflection is of a curve only
    // when the previous command was of the same kind.
    {
        cRasterPath a;
        a.moveTo(id, 0, 0);
        a.bezierTo(id, 10, 0, 20, 10, 30, 10);
        a.bezierTo(id, 40, 10, 50, 30, 60, 30);
        a.quadraticTo(id, 70, 30, 80, 10);
        a.quadraticTo(id, 90, -10, 100, 10);
        TESTS_ASSERT(samePath(a, svgPath("M0 0 C10 0 20 10 30 10 S50 30 60 30 Q70 30 80 10 T100 10"),
                              0));
        cRasterPath b;
        b.moveTo(id, 0, 0);
        b.bezierTo(id, 10, 0, 20, 10, 30, 10);
        b.bezierTo(id, 40, 10, 50, 30, 60, 30);
        // The reflection of 's' is the previous control point, after a curve.
        TESTS_ASSERT(samePath(b, svgPath("M0 0 c10 0 20 10 30 10 s20 20 30 20"), 0));
        cRasterPath c;
        c.moveTo(id, 30, 10);
        c.bezierTo(id, 40, 10, 50, 30, 60, 30);
        TESTS_ASSERT(samePath(c, svgPath("M30 10 c10 0 20 20 30 20"), 0));
        TESTS_ASSERT(samePath(c, svgPath("M30 10 C40 10 50 30 60 30"), 0));
        cRasterPath d;
        d.moveTo(id, 0, 0);
        d.quadraticTo(id, 10, 20, 20, 0);
        d.quadraticTo(id, 30, -20, 40, 0);
        TESTS_ASSERT(samePath(d, svgPath("M0 0 q10 20 20 0 t20 0"), 0));
        cRasterPath e;
        e.moveTo(id, 0, 0);
        e.lineTo(id, 5, 5);
        // 't' after a line has no reflected control point: the control is the current point.
        e.quadraticTo(id, 5, 5, 15, 5);
        TESTS_ASSERT(samePath(e, svgPath("M0 0 l5 5 t10 0"), 0));
    }
    // Relative curves against absolute ones, from a current point which is not the origin.
    {
        cRasterPath a;
        a.moveTo(id, 30, 10);
        a.bezierTo(id, 40, 10, 50, 30, 60, 30);
        a.quadraticTo(id, 70, 50, 80, 30);
        cRasterPath b = svgPath("M30 10 c10 0 20 20 30 20 q10 20 20 0");
        TESTS_ASSERT(samePath(a, b, 0));
    }
    // A matrix applies to every command.
    {
        const cRasterMatrix m(2, 0, 0, 3, 1, 1);
        cRasterPath a;
        a.moveTo(m, 1, 2); a.lineTo(m, 3, 4); a.lineTo(m, 5, 6); a.close();
        TESTS_ASSERT(samePath(a, svgPath("M1 2 L3 4 5 6 z", m), 0));
    }
    // Zero-length and relative zero moves.
    {
        cRasterPath a = svgPath("M0 0 l0 0 z z");
        TESTS_ASSERT(a.getSubpathCount() >= 1);
        TESTS_ASSERT(allFinite(a));
    }
}

// Arcs: the four combinations of the flags give the four arcs from (0, 0) to (10, 0) with
// radius 10, whose centres are (5, -h) and (5, h). Every point lies on the circle of its arc,
// and the signed sweep between the points is the arc's.
void test_svg_arc_flags()
{
    const char* paths[4] = {"M0 0 A10 10 0 0 0 10 0", "M0 0 A10 10 0 0 1 10 0",
                            "M0 0 A10 10 0 1 0 10 0", "M0 0 A10 10 0 1 1 10 0"};
    const bool large[4] = {false, false, true, true};
    const bool sweep[4] = {false, true, false, true};
    const double h = rasterSqrt(75);
    for (uint32 k = 0; k < 4; k++)
    {
        cRasterPath p = svgPath(paths[k]);
        TESTS_ASSERT(p.getSubpathCount() == 1);
        // Centres: the same side as the sweep flag when the arc is the large one.
        const bool upper = large[k] != sweep[k];
        const double cy = upper ? h : -h;
        const double span = (sweep[k] ? 1 : -1) * (large[k] ? 300 : 60) * RASTER_PI / 180;
        const uint32 n = p.getPointCount();
        TESTS_ASSERT(n >= 3);
        for (uint32 i = 0; i < n; i++)
            TESTS_ASSERT(rasterAbs(dist(p.getPoint(i).x, p.getPoint(i).y, 5, cy) - 10) <=
                         geomTol() * 10);
        TESTS_ASSERT(rasterAbs(p.getPoint(n - 1).x - 10) <= geomTol() * 10);
        TESTS_ASSERT(rasterAbs(p.getPoint(n - 1).y) <= geomTol() * 10);
        double total = 0;
        for (uint32 i = 1; i < n; i++)
        {
            const double ux = p.getPoint(i - 1).x - 5, uy = p.getPoint(i - 1).y - cy;
            const double vx = p.getPoint(i).x - 5, vy = p.getPoint(i).y - cy;
            total += rasterAtan2(ux * vy - uy * vx, ux * vx + uy * vy);
        }
        TESTS_ASSERT(rasterAbs(total - span) <= geomTol() * 100);
    }
    // Packed flags and numbers are the same path as the spaced ones.
    TESTS_ASSERT(samePath(svgPath("M0 0A10 10 0 1010 0"), svgPath("M0 0 A10 10 0 1 0 10 0"), 0));
    TESTS_ASSERT(samePath(svgPath("M0 0a10,10,0,0,1,10,0"), svgPath("M0 0 A10 10 0 0 1 10 0"), 0));
    // A zero radius is a straight line, and an arc to the current point draws nothing.
    {
        cRasterPath a = svgPath("M0 0 A0 5 0 0 0 10 0");
        TESTS_ASSERT(a.getPointCount() == 2);
        TESTS_ASSERT(a.getPoint(1).x == 10 && a.getPoint(1).y == 0);
        cRasterPath b = svgPath("M0 0 A5 5 0 0 0 0 0");
        TESTS_ASSERT(b.getPointCount() == 1);
    }
    // A rotated ellipse still ends where its command says.
    {
        cRasterPath a = svgPath("M0 0 A10 5 90 0 1 0 10");
        TESTS_ASSERT(a.getPointCount() >= 3);
        TESTS_ASSERT(rasterAbs(a.getPoint(a.getPointCount() - 1).x) <= geomTol() * 10);
        TESTS_ASSERT(rasterAbs(a.getPoint(a.getPointCount() - 1).y - 10) <= geomTol() * 10);
    }
}

// Numbers packed into one another, and the error in the middle of the data.
void test_svg_numbers_and_errors()
{
    // "1-2.5.5e1" is 1, -2.5, 5 in SVG: the second point of the line is (5, 3).
    cRasterPath a = svgPath("M1-2.5.5e1 3");
    TESTS_ASSERT(a.getPointCount() == 2);
    TESTS_ASSERT(a.getPoint(0).x == 1 && a.getPoint(0).y == -2.5);
    TESTS_ASSERT(a.getPoint(1).x == 5 && a.getPoint(1).y == 3);

    // An error stops the data, and what came before it stays.
    cRasterPath b = svgPath("M0 0 L10 10 L20 x L30 30");
    TESTS_ASSERT(b.getPointCount() == 2);
    cRasterPath c = svgPath("M0 0 L10 10 L20 30 L");
    TESTS_ASSERT(c.getPointCount() == 3);
    cRasterPath d = svgPath("M0 0 Q1 1");
    TESTS_ASSERT(d.getPointCount() == 1);
    cRasterPath e = svgPath("M0 0 X5 5 L1 1");
    TESTS_ASSERT(e.getPointCount() == 1);
    // The path must begin with a move, and a number without a command is an error.
    TESTS_ASSERT(svgPath("L10 10").getPointCount() == 0);
    TESTS_ASSERT(svgPath("10 10").getPointCount() == 0);
    TESTS_ASSERT(svgPath("").getPointCount() == 0);
    TESTS_ASSERT(svgPath("   ").getPointCount() == 0);
    // Extra numbers after a full set are read as the next command's pairs, as SVG does.
    cRasterPath f = svgPath("M0 0 10 0 10 10");
    TESTS_ASSERT(f.getPointCount() == 3);
    TESTS_ASSERT(f.getPoint(2).x == 10 && f.getPoint(2).y == 10);
    // A number which is not finite is an error, and 'nan' is not a number.
    TESTS_ASSERT(svgPath("M0 0 L1e309 0").getPointCount() == 1);
    TESTS_ASSERT(svgPath("M0 0 L1e999999999 0").getPointCount() == 1);
    TESTS_ASSERT(svgPath("M0 0 Lnan 0").getPointCount() == 1);
    TESTS_ASSERT(svgPath("M0 0 L1. 1").getPointCount() == 2);
    TESTS_ASSERT(svgPath("M0 0 L. 1").getPointCount() == 1);
}

// The decimal reader: the value of the literal, to a relative error below 1e-14.
void checkNumber(const char* text, double want)
{
    cRasterPath p = svgPath(text);
    TESTS_ASSERT(p.getPointCount() == 1);
    const double got = p.getPoint(0).x;
    const double scale = want < 0 ? -want : want;
    TESTS_ASSERT(rasterAbs(got - want) <= 1e-14 * scale);
}

void test_decimal_reader()
{
    checkNumber("M0.1 0", 0.1);
    checkNumber("M3.14159265358979323846264338327950288 0", 3.14159265358979323846);
    checkNumber("M123456789012345678901234567890 0", 1.2345678901234567890e29);
    checkNumber("M-0.000000000000000000000000000001234 0", -1.234e-30);
    checkNumber("M1.0000000000000000000000001 0", 1.0);
    checkNumber("M2.5E2 0", 250);
    checkNumber("M1e-5 0", 1e-5);
    checkNumber("M1e308 0", 1e308);
    checkNumber("M1.7976931348623e308 0", 1.7976931348623e308);
    checkNumber("M00000000000000000000000000012.5e+1 0", 125);
    checkNumber("M999999999999999999999999 0", 1e24);
    checkNumber("M0.99999999999999999999 0", 1.0);
    checkNumber("M0e999999999 0", 0);
    checkNumber("M1e-999999999 0", 0);
    // Exponents of any length, and a number which is not finite.
    checkNumber("M1e0000000000000000000000000000000000000000000000000000000000000002 0", 100);
    checkNumber("M12345678901234567890e-20000000000000000000 0", 0);
    TESTS_ASSERT(svgPath("M1.8e308 0").getPointCount() == 0);
    TESTS_ASSERT(svgPath("M1e400 0").getPointCount() == 0);
}

// roundRect with radii too large for the sides, and with negative sizes.
void test_round_rect()
{
    const cRasterMatrix id;
    // Radii of 100 on a 20 by 10 rectangle are scaled to 5: the corners are cut by 5.
    const double big[8] = {100, 100, 100, 100, 100, 100, 100, 100};
    cRasterPath p;
    p.roundRect(id, 0, 0, 20, 10, big);
    TESTS_ASSERT(!p.isEmpty());
    TESTS_ASSERT(allFinite(p));
    const cRasterRect all = p.getBounds(cRasterRect(-100, -100, 100, 100));
    TESTS_ASSERT(all == cRasterRect(0, 0, 20, 10));
    TESTS_ASSERT(!p.contains(0.5, 0.5, RASTER_WINDING));
    TESTS_ASSERT(!p.contains(1, 1, RASTER_WINDING));
    TESTS_ASSERT(p.contains(2, 2, RASTER_WINDING));
    TESTS_ASSERT(p.contains(10, 5, RASTER_WINDING));
    TESTS_ASSERT(p.contains(19, 9, RASTER_WINDING) == false);
    // Radii which fit are kept as they are.
    const double radii2[8] = {2, 2, 2, 2, 2, 2, 2, 2};
    cRasterPath q;
    q.roundRect(id, 0, 0, 20, 10, radii2);
    TESTS_ASSERT(q.contains(0.2, 0.2, RASTER_WINDING) == false);
    TESTS_ASSERT(q.contains(2.5, 2.5, RASTER_WINDING));
    // The subpath after the rounded rectangle starts at its corner (x, y), not at the end of
    // its first rounded corner.
    cRasterPath after;
    const double radius5[8] = {5, 5, 5, 5, 5, 5, 5, 5};
    after.roundRect(id, 10, 20, 30, 40, radius5);
    const cRasterSubpath& last = after.getSubpath(after.getSubpathCount() - 1);
    TESTS_ASSERT(after.getSubpathCount() == 2 && last.count == 1);
    TESTS_ASSERT(after.getPoint(last.first).x == 10 && after.getPoint(last.first).y == 20);
    // A radius which is not finite ignores the whole call.
    const double inf = 1e308 * 10;
    const double odd[8] = {inf, 0, 0, 0, 0, 0, 0, 0};
    cRasterPath r;
    r.roundRect(id, 0, 0, 20, 10, odd);
    TESTS_ASSERT(r.isEmpty());
    const double nan = inf - inf;
    const double odd2[8] = {1, 1, 1, nan, 1, 1, 1, 1};
    cRasterPath r2;
    r2.roundRect(id, 0, 0, 20, 10, odd2);
    TESTS_ASSERT(r2.isEmpty());

    // Negative width mirrors the rectangle and its corners: the radii of the top left move to
    // the top right. Compared on a grid with the same shape built from the mirrored numbers.
    const double rad[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    const double mirroredW[8] = {rad[2], rad[3], rad[0], rad[1], rad[6], rad[7], rad[4], rad[5]};
    const double mirroredH[8] = {rad[6], rad[7], rad[4], rad[5], rad[2], rad[3], rad[0], rad[1]};
    cRasterPath mw, nw, mh, nh;
    mw.roundRect(id, 0, 0, -20, 10, rad);
    nw.roundRect(id, -20, 0, 20, 10, mirroredW);
    mh.roundRect(id, 0, 0, 10, -20, rad);
    nh.roundRect(id, 0, -20, 10, 20, mirroredH);
    for (int32 y = -22; y <= 22; y++)
        for (int32 x = -22; x <= 22; x++)
        {
            const double px = x * 0.5 + 0.25, py = y * 0.5 + 0.25;
            TESTS_ASSERT(mw.contains(px, py, RASTER_WINDING) == nw.contains(px, py, RASTER_WINDING));
            TESTS_ASSERT(mh.contains(px, py, RASTER_WINDING) == nh.contains(px, py, RASTER_WINDING));
        }
    TESTS_ASSERT(mw.getBounds(cRasterRect(-100, -100, 100, 100)) == cRasterRect(-20, 0, 0, 10));
    TESTS_ASSERT(mh.getBounds(cRasterRect(-100, -100, 100, 100)) == cRasterRect(0, -20, 10, 0));

    // A zero size and huge sizes must not loop or overflow.
    cRasterPath z, huge;
    z.roundRect(id, 0, 0, 0, 10, big);
    huge.roundRect(id, -1e300, 0, 2e300, 1e300, big);
    TESTS_ASSERT(allFinite(z) && allFinite(huge));
    TESTS_ASSERT(huge.getPointCount() <= 40 * 4096);
}

// arcTo: the corner of two lines is rounded with the given radius.
void test_arc_to()
{
    const cRasterMatrix id;
    // The corner (10, 0) between the line from (0, 0) and the line down to (10, 10), radius 5:
    // the arc runs from (5, 0) to (10, 5) round the centre (5, 5).
    cRasterPath a;
    a.moveTo(id, 0, 0);
    a.arcTo(id, 10, 0, 10, 10, 5);
    TESTS_ASSERT(a.getPointCount() >= 4);
    TESTS_ASSERT(rasterAbs(a.getPoint(1).x - 5) <= geomTol() && rasterAbs(a.getPoint(1).y) <= geomTol());
    const cRasterPathPoint last = a.getPoint(a.getPointCount() - 1);
    TESTS_ASSERT(rasterAbs(last.x - 10) <= geomTol() * 10 && rasterAbs(last.y - 5) <= geomTol() * 10);
    for (uint32 i = 1; i < a.getPointCount(); i++)
        TESTS_ASSERT(rasterAbs(dist(a.getPoint(i).x, a.getPoint(i).y, 5, 5) - 5) <= geomTol() * 10);
    // A zero radius, or collinear points, is a straight line to the corner.
    cRasterPath b;
    b.moveTo(id, 0, 0);
    b.arcTo(id, 10, 0, 10, 10, 0);
    TESTS_ASSERT(b.getPointCount() == 2 && b.getPoint(1).x == 10 && b.getPoint(1).y == 0);
    cRasterPath c;
    c.moveTo(id, 0, 0);
    c.arcTo(id, 10, 0, 20, 0, 5);
    TESTS_ASSERT(c.getPointCount() == 2 && c.getPoint(1).x == 10 && c.getPoint(1).y == 0);
    // Without a current point the arc starts at its first point.
    cRasterPath d;
    d.arcTo(id, 10, 0, 10, 10, 5);
    TESTS_ASSERT(d.getPointCount() >= 1 && d.getPoint(0).x == 10 && d.getPoint(0).y == 0);
    // A negative radius or a non-finite point is ignored.
    cRasterPath e;
    e.moveTo(id, 0, 0);
    e.arcTo(id, 10, 0, 10, 10, -1);
    TESTS_ASSERT(e.getPointCount() == 1);
    e.arcTo(id, 1e308 * 10, 0, 10, 10, 5);
    TESTS_ASSERT(e.getPointCount() == 1);
}

// contains() with both rules, and a point of an edge.
void test_contains()
{
    const cRasterMatrix id;
    cRasterPath p;
    p.rect(id, 0, 0, 10, 10);
    p.rect(id, 2, 2, 6, 6);
    // Two squares with the same direction: the inner one has winding 2.
    TESTS_ASSERT(p.contains(5, 5, RASTER_WINDING));
    TESTS_ASSERT(!p.contains(5, 5, RASTER_ALTERNATE));
    TESTS_ASSERT(p.contains(1, 1, RASTER_WINDING) && p.contains(1, 1, RASTER_ALTERNATE));
    TESTS_ASSERT(!p.contains(-1, 5, RASTER_WINDING) && !p.contains(11, 11, RASTER_ALTERNATE));
    // A point of an edge is inside, for both rules: the outer edge, the inner edge and a corner.
    TESTS_ASSERT(p.contains(10, 5, RASTER_WINDING) && p.contains(10, 5, RASTER_ALTERNATE));
    TESTS_ASSERT(p.contains(2, 5, RASTER_WINDING) && p.contains(2, 5, RASTER_ALTERNATE));
    TESTS_ASSERT(p.contains(8, 8, RASTER_WINDING) && p.contains(8, 8, RASTER_ALTERNATE));
    // Opposite directions cancel under the non-zero rule.
    cRasterPath q;
    q.moveTo(id, 0, 0); q.lineTo(id, 0, 10); q.lineTo(id, 10, 10); q.lineTo(id, 10, 0);
    q.close();
    q.rect(id, 0, 0, 10, 10);
    TESTS_ASSERT(!q.contains(5, 5, RASTER_WINDING));
    TESTS_ASSERT(!q.contains(5, 5, RASTER_ALTERNATE));
    // An empty path, and a lone point, contain nothing.
    cRasterPath empty;
    TESTS_ASSERT(!empty.contains(0, 0, RASTER_WINDING));
    cRasterPath lone;
    lone.moveTo(id, 5, 5);
    TESTS_ASSERT(!lone.contains(5, 5, RASTER_WINDING));
    // A huge coordinate is a point outside, not an error.
    TESTS_ASSERT(!p.contains(1e300, -1e300, RASTER_WINDING));
}

// add() through a transform: the copied subpaths keep their closed flags.
void test_add()
{
    const cRasterMatrix id;
    cRasterPath other;
    other.rect(id, 0, 0, 1, 1);
    TESTS_ASSERT(other.getSubpathCount() == 2);
    cRasterPath p;
    p.add(other, cRasterMatrix(10, 0, 0, 10, 5, 5));
    TESTS_ASSERT(p.getSubpathCount() == 2);
    TESTS_ASSERT(p.getSubpath(0).closed && !p.getSubpath(1).closed);
    TESTS_ASSERT(p.getPointCount() == 5);
    TESTS_ASSERT(p.getPoint(0).x == 5 && p.getPoint(0).y == 5);
    TESTS_ASSERT(p.getPoint(1).x == 15 && p.getPoint(1).y == 5);
    TESTS_ASSERT(p.getPoint(2).x == 15 && p.getPoint(2).y == 15);
    TESTS_ASSERT(p.getPoint(3).x == 5 && p.getPoint(3).y == 15);
    TESTS_ASSERT(p.getPoint(4).x == 5 && p.getPoint(4).y == 5);
    // A rotation of a quarter turn.
    cRasterPath r;
    cRasterPath line;
    line.moveTo(id, 1, 0);
    line.lineTo(id, 2, 0);
    r.add(line, cRasterMatrix(0, 1, -1, 0, 0, 0));
    TESTS_ASSERT(r.getPointCount() == 2 && r.getPoint(0).x == 0 && r.getPoint(0).y == 1);
    TESTS_ASSERT(r.getPoint(1).x == 0 && r.getPoint(1).y == 2);
    // Points which leave the plane are dropped, and the subpath stays.
    cRasterPath distant;
    distant.add(line, cRasterMatrix(1e308 * 10, 0, 0, 1, 0, 0));
    TESTS_ASSERT(distant.getPointCount() == 0);
    // A path added to itself doubles its subpaths, and keeps its points.
    cRasterPath self;
    self.rect(id, 0, 0, 2, 2);
    self.add(self, id);
    TESTS_ASSERT(self.getSubpathCount() == 4 && self.getPointCount() == 10);
    TESTS_ASSERT(self.getPoint(5).x == 0 && self.getPoint(5).y == 0);
}

// The coverage of a rectangle path, through addTo(), gives the analytic overlaps.
class cPathMask
{
public:
    cPathMask(uint32 width, uint32 height) : m_width(width)
    {
        m_buf.changeSize(width * height, (uint8)0);
        m_image = cRasterCompImage::makeImage(m_buf.getBuffer(), width, height,
                                              (int32)width, RASTER_COMP_A8);
    }

    cRasterCompImage& image() { return m_image; }

    uint32 get(uint32 x, uint32 y) const { return m_buf[y * m_width + x]; }

private:
    uint32 m_width;
    cArray<uint8> m_buf;
    cRasterCompImage m_image;
};

void test_fill_rect_path()
{
    const cRasterMatrix id;
    // [0.25, 2.5) x [0.5, 1.5) over a 4 x 3 mask. The closing point of the rectangle is a
    // subpath of one point, which adds no edge.
    cRasterPath p;
    p.rect(id, 0.25, 0.5, 2.25, 1.0);
    cPathMask m(4, 3);
    cRasterPolygonCoverage polygon;
    polygon.reset(cRasterRect(0, 0, 4, 3));
    p.addTo(polygon);
    polygon.close();
    polygon.render(RASTER_WINDING, m.image());
    const double cx[4] = {0.75, 1.0, 0.5, 0.0};
    const double cy[3] = {0.5, 0.5, 0.0};
    for (uint32 y = 0; y < 3; y++)
        for (uint32 x = 0; x < 4; x++)
        {
            const int32 want = (int32)(cx[x] * cy[y] * 255.0 + 0.5);
            const int32 got = (int32)m.get(x, y);
            TESTS_ASSERT(got >= want - 1 && got <= want + 1);
        }
    // A path of a clipped rectangle: the bounds come from the path, and the clip cuts them.
    cRasterPath big;
    big.rect(id, -5, -5, 20, 20);
    TESTS_ASSERT(big.getBounds(cRasterRect(0, 0, 10, 10)) == cRasterRect(0, 0, 10, 10));
    TESTS_ASSERT(big.getBounds(cRasterRect(-100, -100, 100, 100)) == cRasterRect(-5, -5, 15, 15));
}

// getBounds: the whole pixels of the points of subpaths with two points or more.
void test_bounds()
{
    const cRasterMatrix id;
    cRasterPath p;
    p.moveTo(id, 10, 20); p.lineTo(id, 30, 5); p.lineTo(id, -4, 7);
    p.moveTo(id, 100, 100);
    // The lone moveTo is not a subpath which counts.
    TESTS_ASSERT(p.getBounds(cRasterRect(-100, -100, 200, 200)) == cRasterRect(-4, 5, 30, 20));
    TESTS_ASSERT(p.getBounds(cRasterRect(0, 0, 200, 200)) == cRasterRect(0, 5, 30, 20));
    TESTS_ASSERT(p.getBounds(cRasterRect(0, 0, 0, 0)).isEmpty());
    TESTS_ASSERT(p.getBounds(cRasterRect(50, 50, 60, 60)).isEmpty());
    cRasterPath f;
    f.moveTo(id, 0.5, 0.5); f.lineTo(id, 2.5, 2.5);
    TESTS_ASSERT(f.getBounds(cRasterRect(-10, -10, 10, 10)) == cRasterRect(0, 0, 3, 3));
    // Coordinates far outside are clamped before they become integers.
    cRasterPath h;
    h.moveTo(id, -1e300, -1e300); h.lineTo(id, 1e300, 1e300);
    TESTS_ASSERT(h.getBounds(cRasterRect(-5, -6, 15, 16)) == cRasterRect(-5, -6, 15, 16));
    cRasterPath empty;
    TESTS_ASSERT(empty.getBounds(cRasterRect(-5, -6, 15, 16)).isEmpty());
    TESTS_ASSERT(empty.isEmpty());
    empty.moveTo(id, 1, 1);
    TESTS_ASSERT(!empty.isEmpty() && empty.getBounds(cRasterRect(0, 0, 9, 9)).isEmpty());
    empty.clear();
    TESTS_ASSERT(empty.isEmpty() && empty.getPointCount() == 0);
}

// NaN, infinities and 1e300 are ignored or clipped, never turned into points.
void test_hostile_numbers()
{
    const cRasterMatrix id;
    const double inf = 1e308 * 10, nan = inf - inf;
    cRasterPath p;
    p.moveTo(id, nan, 0);
    p.lineTo(id, inf, 0);
    p.moveTo(id, 0, -inf);
    p.ellipse(id, 0, 0, nan, 1, 0, 0, 1, false);
    p.ellipse(id, 0, 0, 1, inf, 0, 0, 1, false);
    p.ellipse(id, 0, 0, 1, 1, inf, 0, 1, false);
    p.arcTo(id, nan, 0, 1, 1, 1);
    p.arcTo(id, 0, 0, 1, 1, inf);
    p.rect(id, 0, 0, inf, 1);
    TESTS_ASSERT(p.getPointCount() == 0 && p.isEmpty());

    // A curve with a control point which overflows is dropped whole.
    cRasterPath q;
    q.moveTo(id, -1e308, 0);
    q.quadraticTo(id, 1e308, 0, 1e308, 0);
    TESTS_ASSERT(q.getPointCount() == 1);
    TESTS_ASSERT(allFinite(q));

    // 1e300 is a finite number: the points are finite, and the counts stay bounded.
    cRasterPath r;
    r.moveTo(id, 1e300, 1e300);
    r.lineTo(id, -1e300, 1e300);
    r.bezierTo(id, 1e300, -1e300, -1e300, 1e300, 1e300, 0);
    r.quadraticTo(id, 1e300, 1e300, -1e300, -1e300);
    r.ellipse(id, 1e300, 1e300, 1e300, 1e300, 1e300, -1e300, 1e300, true);
    TESTS_ASSERT(allFinite(r));
    TESTS_ASSERT(r.getPointCount() <= 1 + 2 + 4096 + 4096 + 4097);
    cRasterPath s = svgPath("M1e300 1e300 L-1e300 1e300 C1e300 -1e300 -1e300 1e300 1e300 0 "
                            "A1e300 1e300 1e300 1 0 -1e300 -1e300");
    TESTS_ASSERT(allFinite(s));
    // The SVG numbers which are not finite end the data.
    TESTS_ASSERT(svgPath("M0 0 L1e308 1e308 L1e309 0").getPointCount() == 2);
    TESTS_ASSERT(svgPath("M0 0 A1e999999999 1 0 0 0 5 5").getPointCount() == 1);
    // Bounds and containment of huge points.
    const cRasterRect clipped = r.getBounds(cRasterRect(-3, -4, 5, 6));
    TESTS_ASSERT(!clipped.isEmpty());
    TESTS_ASSERT(clipped.left >= -3 && clipped.top >= -4 && clipped.right <= 5 &&
                 clipped.bottom <= 6);
}

// MAX_POINTS drops the points after the limit, without an error.
void test_max_points()
{
    const cRasterMatrix id;
    const uint32 limit = cRasterPath::MAX_POINTS;
    cRasterPath p;
    p.moveTo(id, 0, 0);
    for (uint32 i = 0; i < limit + 100; i++)
        p.lineTo(id, (double)i, 1);
    TESTS_ASSERT(p.getPointCount() == limit);
    // The last point which was kept is the one before the limit.
    TESTS_ASSERT(p.getPoint(limit - 1).x == (double)(limit - 2));
    p.moveTo(id, 7, 7);
    p.close();
    TESTS_ASSERT(p.getPointCount() == limit);
    // The same through the SVG reader, which stops at the limit.
    const uint32 pairs = limit + 10;
    cArray<char> text;
    text.changeSize(pairs * 5 + 1, 'L');
    for (uint32 i = 0; i < pairs; i++)
    {
        text[5 * i] = 'L'; text[5 * i + 1] = '1'; text[5 * i + 2] = ' '; text[5 * i + 3] = '1';
        text[5 * i + 4] = ' ';
    }
    text[0] = 'M';
    text[1] = '0'; text[2] = ' '; text[3] = '0'; text[4] = ' ';
    cRasterPath s;
    s.svg(id, text.getBuffer(), text.getSize());
    TESTS_ASSERT(s.getPointCount() == limit);
}

// "M0 0z" many times: each z opens a subpath, so the subpath list grows at its end. The
// growth is by doubling, so this takes time proportional to its length.
void test_close_repeated()
{
    const uint32 repeats = 1000000;
    cArray<char> text;
    text.changeSize(repeats * 5, 'z');
    for (uint32 i = 0; i < repeats; i++)
    {
        text[5 * i] = 'M'; text[5 * i + 1] = '0'; text[5 * i + 2] = ' '; text[5 * i + 3] = '0';
    }
    cRasterPath p;
    p.svg(cRasterMatrix(), text.getBuffer(), text.getSize());
    TESTS_ASSERT(p.getSubpathCount() == repeats + 1);
    TESTS_ASSERT(p.getPointCount() == repeats + 1);
    TESTS_ASSERT(p.getSubpath(0).closed && p.getSubpath(repeats - 1).closed);
    TESTS_ASSERT(!p.getSubpath(repeats).closed);
}

// Clearing keeps the path usable, and an empty path is empty in every call.
void test_segments_and_empty()
{
    cRasterPath p;
    TESTS_ASSERT(p.isEmpty() && p.getSubpathCount() == 0 && p.getPointCount() == 0);
    p.close();
    TESTS_ASSERT(p.isEmpty());
    p.lineTo(cRasterMatrix(), 1, 1);
    TESTS_ASSERT(!p.isEmpty() && p.getPointCount() == 1);
    p.rect(cRasterMatrix(), 0, 0, 1, 1);
    TESTS_ASSERT(!p.isEmpty());
    p.clear();
    TESTS_ASSERT(p.isEmpty());
    p.moveTo(cRasterMatrix(), 2, 3);
    TESTS_ASSERT(p.getPointCount() == 1 && p.getPoint(0).x == 2 && p.getPoint(0).y == 3);
}


// The distance from (px, py) to the ellipse of semi-axes a and b at the origin: a coarse sampling
// of the curve, then a fine one around its nearest sample, so that large ellipses are exact enough.
double ellipseDist(double px, double py, double a, double b)
{
    const uint32 coarse = 40000;
    double best = 1e300, bestT = 0;
    for (uint32 k = 0; k < coarse; k++)
    {
        const double t = 2 * RASTER_PI * k / coarse;
        const double d = dist(px, py, a * rasterCos(t), b * rasterSin(t));
        if (d < best) { best = d; bestT = t; }
    }
    const double h = 4 * RASTER_PI / coarse;
    for (uint32 k = 0; k <= 2000; k++)
    {
        const double t = bestT - h + 2 * h * k / 2000;
        const double d = dist(px, py, a * rasterCos(t), b * rasterSin(t));
        if (d < best) best = d;
    }
    return best;
}

// The signed sum of the angles between the points from 'first' to 'last' round (cx, cy).
double signedSweep(const cRasterPath& p, uint32 first, uint32 last, double cx, double cy)
{
    double total = 0;
    for (uint32 i = first + 1; i <= last; i++)
    {
        const double ux = p.getPoint(i - 1).x - cx, uy = p.getPoint(i - 1).y - cy;
        const double vx = p.getPoint(i).x - cx, vy = p.getPoint(i).y - cy;
        total += rasterAtan2(ux * vy - uy * vx, ux * vx + uy * vy);
    }
    return total;
}

// The chord midpoints of a polyline are inside a circle of radius r, by at most the flatness.
void checkCircleChords(const cRasterPath& p, double cx, double cy, double r)
{
    for (uint32 i = 0; i + 1 < p.getPointCount(); i++)
    {
        const double mx = (p.getPoint(i).x + p.getPoint(i + 1).x) / 2;
        const double my = (p.getPoint(i).y + p.getPoint(i + 1).y) / 2;
        const double d = dist(mx, my, cx, cy);
        TESTS_ASSERT(d <= r + geomTol() * r);
        TESTS_ASSERT(r - d <= RASTER_PATH_FLATNESS + geomTol() * r);
    }
}

// The chord midpoints of an ellipse centred at the origin are within the flatness of it.
void checkEllipseChords(const cRasterPath& p, double a, double b)
{
    for (uint32 i = 0; i + 1 < p.getPointCount(); i++)
    {
        const double mx = (p.getPoint(i).x + p.getPoint(i + 1).x) / 2;
        const double my = (p.getPoint(i).y + p.getPoint(i + 1).y) / 2;
        TESTS_ASSERT(ellipseDist(mx, my, a, b) <= RASTER_PATH_FLATNESS + 1e-9);
    }
}

// The end of an arc written in SVG lands exactly on its end point, for large radii too.
void test_arc_end_large()
{
    const double radii[2] = {1e7, 1e8};
    for (uint32 k = 0; k < 2; k++)
    {
        cRasterPath p = svgPath(k == 0 ? "M500 0 A1e7 1e7 0 0 1 117 924" : "M500 0 A1e8 1e8 0 0 1 117 924");
        TESTS_ASSERT(radii[k] > 0 && p.getPointCount() > 2);
        const cRasterPathPoint last = p.getPoint(p.getPointCount() - 1);
        TESTS_ASSERT(last.x == 117 && last.y == 924);
        TESTS_ASSERT(p.getPoint(0).x == 500 && p.getPoint(0).y == 0);
    }
}

// Bounds: the clamp comes before any conversion, and negative coordinates floor away from zero.
void test_bounds_clamp()
{
    const cRasterMatrix id;
    cRasterPath distant;
    distant.moveTo(id, 1e300, 0);
    distant.lineTo(id, 1e300, 5);
    TESTS_ASSERT(distant.getBounds(cRasterRect(0, 0, 64, 64)).isEmpty());
    TESTS_ASSERT(distant.getBounds(cRasterRect(0, 0, 64, 64)) == cRasterRect());
    cRasterPath farNeg;
    farNeg.moveTo(id, -1e300, -1e300);
    farNeg.lineTo(id, -1e299, -1e299);
    TESTS_ASSERT(farNeg.getBounds(cRasterRect(0, 0, 64, 64)) == cRasterRect());
    cRasterPath neg;
    neg.moveTo(id, -0.5, -0.5);
    neg.lineTo(id, 5, 5);
    TESTS_ASSERT(neg.getBounds(cRasterRect(-10, -10, 10, 10)) == cRasterRect(-1, -1, 5, 5));
    cRasterPath negX;
    negX.moveTo(id, -0.25, 1.5);
    negX.lineTo(id, 2.5, 3.25);
    TESTS_ASSERT(negX.getBounds(cRasterRect(-10, -10, 10, 10)) == cRasterRect(-1, 1, 3, 4));
}

// add(): a subpath opens only at its first point which survives the transform, and a source
// of subpaths with no such point adds nothing, so the subpaths stay bounded by the points.
void test_add_lazy()
{
    const cRasterMatrix id;
    // The first point overflows, the second does not: the subpath holds the second and third.
    cRasterPath other;
    other.moveTo(id, 1e300, 0);
    other.lineTo(id, 1, 0);
    other.lineTo(id, 2, 0);
    cRasterPath p;
    p.add(other, cRasterMatrix(1e10, 0, 0, 1, 0, 0));
    TESTS_ASSERT(p.getSubpathCount() == 1 && p.getPointCount() == 2);
    TESTS_ASSERT(p.getPoint(0).x == 1e10 && p.getPoint(1).x == 2e10);
    // A long source of subpaths which all overflow: nothing is added and nothing grows.
    cArray<char> text;
    const uint32 subs = 5000;
    const char piece[] = "M1e300 0L1e300 5";
    const uint32 len = sizeof(piece) - 1;
    text.changeSize(subs * len, ' ');
    for (uint32 i = 0; i < subs; i++)
        for (uint32 k = 0; k < len; k++)
            text[len * i + k] = piece[k];
    cRasterPath big;
    big.svg(id, text.getBuffer(), text.getSize());
    TESTS_ASSERT(big.getSubpathCount() > 0);
    cRasterPath none;
    none.add(big, cRasterMatrix(1e10, 0, 0, 1, 0, 0));
    TESTS_ASSERT(none.isEmpty() && none.getPointCount() == 0);
    // add() onto the same path copies its subpaths once, not the copies it makes.
    cRasterPath self = svgPath("M0 0 L1 1");
    self.add(self, id);
    TESTS_ASSERT(self.getSubpathCount() == 2 && self.getPointCount() == 4);
    // The subpaths never outnumber the points, even for a source of lone points.
    cRasterPath lone;
    lone.svg(id, "M0 0z", 5);
    cRasterPath copy;
    for (uint32 i = 0; i < 100; i++)
        copy.add(lone, id);
    TESTS_ASSERT(copy.getSubpathCount() <= copy.getPointCount());
    TESTS_ASSERT(copy.getSubpathCount() == 200 && copy.getPointCount() == 200);
}

// The flatness: at the limit of the radius (a circle of 4088 chords), and beyond it the cap.
void test_flatness_limits()
{
    const cRasterMatrix id;
    const double r = 169988.0;
    cRasterPath a;
    a.ellipse(id, 0, 0, r, r, 0, 0, 2 * RASTER_PI, false);
    TESTS_ASSERT(a.getPointCount() - 1 <= 4096);
    checkCircleChords(a, 0, 0, r);
    // Just beyond the limit the count is capped: 4096 chords, and the chords are deeper.
    cRasterPath b;
    b.ellipse(id, 0, 0, 2e5, 2e5, 0, 0, 2 * RASTER_PI, false);
    TESTS_ASSERT(b.getPointCount() == 4097);
    // The bend limit: a curve of second differences 1.1e6 needs 4062 chords, within the cap.
    cRasterPathPoint z0(0, 0), z1(0, 0), z2(-1.1e6, 0), z3(-1.1e6, 0);
    cRasterPath c;
    c.moveTo(id, 0, 0);
    c.bezierTo(id, 0, 0, -1.1e6, 0, -1.1e6, 0);
    checkCubic(c, z0, z1, z2, z3, 4096);
    // Beyond it the cap of 4096 chords is the count.
    cRasterPath d;
    d.moveTo(id, 0, 0);
    d.bezierTo(id, 0, 0, -2e6, 0, -2e6, 0);
    TESTS_ASSERT(d.getPointCount() == 4097);
}

// Ellipses under a scaling matrix, and with very different radii: the chords hold the flatness.
void test_ellipse_flatness()
{
    // The device ellipse is 100 by 1 pixels: its chords are within the flatness of it.
    cRasterPath a;
    a.ellipse(cRasterMatrix(), 0, 0, 100, 1, 0, 0, 2 * RASTER_PI, false);
    checkEllipseChords(a, 100, 1);
    // One very small and one very large radius, the other way round.
    cRasterPath b;
    b.ellipse(cRasterMatrix(), 0, 0, 1, 100, 0, 0, 2 * RASTER_PI, false);
    checkEllipseChords(b, 1, 100);
    // A matrix which scales x by 3: the device radius is 3000, and the count follows it.
    cRasterPath c;
    c.ellipse(cRasterMatrix(3, 0, 0, 1, 0, 0), 0, 0, 1000, 1000, 0, 0, 2 * RASTER_PI, false);
    TESTS_ASSERT(c.getPointCount() == cRasterPath::segments(3000, 2 * RASTER_PI) + 1);
    checkEllipseChords(c, 3000, 1000);
}

// Ellipses with a negative radius draw nothing, and a counter-clockwise sweep follows the
// standard: a sweep of -2 pi is a whole turn, and one beyond it is taken modulo a turn.
void test_ellipse_sweeps()
{
    cRasterPath n;
    n.ellipse(cRasterMatrix(), 0, 0, -5, 5, 0, 0, 1, false);
    TESTS_ASSERT(n.isEmpty());
    cRasterPath full;
    full.ellipse(cRasterMatrix(), 0, 0, 10, 10, 0, 0, -2 * RASTER_PI, true);
    TESTS_ASSERT(full.getPointCount() > 4);
    TESTS_ASSERT(rasterAbs(signedSweep(full, 0, full.getPointCount() - 1, 0, 0) + 2 * RASTER_PI) <=
                 1e-9);
    // Anticlockwise from 0 to 2.5 pi is a sweep of -1.5 pi: the sweep is taken modulo a turn.
    cRasterPath beyond;
    beyond.ellipse(cRasterMatrix(), 0, 0, 10, 10, 0, 0, 2.5 * RASTER_PI, true);
    TESTS_ASSERT(rasterAbs(signedSweep(beyond, 0, beyond.getPointCount() - 1, 0, 0) +
                           1.5 * RASTER_PI) <= 1e-9);
    // A whole turn or more anticlockwise is a full ellipse, as the canvas has it.
    cRasterPath over;
    over.ellipse(cRasterMatrix(), 0, 0, 10, 10, 0, 0, -3.5 * RASTER_PI, true);
    TESTS_ASSERT(rasterAbs(signedSweep(over, 0, over.getPointCount() - 1, 0, 0) + 2 * RASTER_PI) <=
                 1e-9);
    // The last point of the sweep is where its angle says.
    const cRasterPathPoint last = beyond.getPoint(beyond.getPointCount() - 1);
    TESTS_ASSERT(rasterAbs(last.x) <= 1e-9 && rasterAbs(last.y - 10) <= 1e-9);
}

} // namespace

// A break ends a subpath, and what follows starts a new one; a break of an empty path does nothing.
void test_break_subpath()
{
    cRasterPath empty;
    empty.breakSubpath();
    TESTS_ASSERT(empty.isEmpty() && empty.getPointCount() == 0);
    cRasterPath row;
    row.moveTo(cRasterMatrix(), 1, 1);
    for (uint32 i = 0; i < 1000; i++)
        row.breakSubpath();
    TESTS_ASSERT(row.getSubpathCount() == 2);
    cRasterPath p;
    p.moveTo(cRasterMatrix(), 0, 0);
    p.lineTo(cRasterMatrix(), 10, 0);
    p.breakSubpath();
    p.lineTo(cRasterMatrix(), 20, 20);
    TESTS_ASSERT(p.getSubpathCount() == 2);
    TESTS_ASSERT(p.getSubpath(0).count == 2 && !p.getSubpath(0).closed);
    TESTS_ASSERT(p.getSubpath(1).count == 1);
    TESTS_ASSERT(p.getPoint(2).x == 20 && p.getPoint(2).y == 20);
    // A close leaves a subpath which starts where the closed one did; a break after it leaves
    // that one empty, and a moveTo then starts at its own point.
    p.close();
    TESTS_ASSERT(p.getSubpathCount() == 3 && p.getSubpath(2).count == 1);
    p.breakSubpath();
    p.moveTo(cRasterMatrix(), 5, 5);
    TESTS_ASSERT(p.getSubpathCount() == 5 && p.getSubpath(4).count == 1);
    TESTS_ASSERT(p.getPoint(p.getPointCount() - 1).x == 5);
}

// What earlier tests did not notice: matrices, path commands, arcs, numbers, contains, limits.
void test_gaps()
{
    // The long way round between two ends which nearly meet is the whole circle.
    cRasterPath circle;
    const char* nearly = "M0 0 A50 50 0 1 1 1e-15 0";
    circle.svg(cRasterMatrix(), nearly, 25);
    const cRasterRect round = circle.getBounds(cRasterRect(-200, -200, 200, 200));
    TESTS_ASSERT(circle.getPointCount() > 50 && round.width() >= 100 && round.height() >= 100);
    const cRasterMatrix id;
    // Matrices: the translation of a product, and the scale of a non-uniform one.
    const cRasterMatrix outer(2, 1, 0, 3, 10, 20), inner(1, 0, 0, 1, 5, 7);
    const cRasterMatrix both = outer.multiply(inner);
    double px, py;
    both.apply(0, 0, px, py);
    TESTS_ASSERT(rasterAbs(px - 20) <= 1e-12 && rasterAbs(py - 46) <= 1e-12);
    TESTS_ASSERT(rasterAbs(both.e - 20) <= 1e-12 && rasterAbs(both.f - 46) <= 1e-12);
    TESTS_ASSERT(rasterAbs(cRasterMatrix(3, 0, 0, 1, 0, 0).scale() - 3) <= 1e-12);
    TESTS_ASSERT(rasterAbs(cRasterMatrix(0, 2, -2, 0, 0, 0).scale() - 2) <= 1e-12);
    TESTS_ASSERT(rasterAbs(cRasterMatrix(2, 0, 0, 2, 0, 0).multiply(cRasterMatrix(3, 0, 0, 3, 0, 0)).a -
                           6) <= 1e-12);

    // After z the current point is the start of the closed subpath, so a relative command
    // from there starts a new subpath at that point.
    cRasterPath z = svgPath("M0 0 L10 0 L10 10 z l5 0");
    TESTS_ASSERT(z.getSubpathCount() == 2 && z.getPointCount() == 5);
    TESTS_ASSERT(z.getPoint(3).x == 0 && z.getPoint(3).y == 0);
    TESTS_ASSERT(z.getPoint(4).x == 5 && z.getPoint(4).y == 0);
    // z followed by a number is an error: the data stops at z.
    TESTS_ASSERT(samePath(svgPath("M0 0 L10 0 z 5 5"), svgPath("M0 0 L10 0 z"), geomTol()));
    // After z the current point is the start of the closed subpath: a relative line goes on from it.
    const cRasterPath zRel = svgPath("M10 10 L20 10 L20 20 z l5 0");
    TESTS_ASSERT(zRel.getPointCount() == 5 && zRel.getPoint(4).x == 15 && zRel.getPoint(4).y == 10);
    // After z the next subpath starts where the closed one began, here the M at (10, 10).
    const cRasterPath zStart = svgPath("M10 10 L20 10 L20 20 z");
    TESTS_ASSERT(zStart.getPointCount() == 4 && zStart.getPoint(3).x == 10 && zStart.getPoint(3).y == 10);
    // A moveTo which follows a point, then a relative one.
    cRasterPath m = svgPath("M10 10 L20 10 m5 5 l1 0");
    TESTS_ASSERT(m.getSubpathCount() == 2 && m.getPointCount() == 4);
    TESTS_ASSERT(m.getPoint(2).x == 25 && m.getPoint(2).y == 15);
    TESTS_ASSERT(m.getPoint(3).x == 26 && m.getPoint(3).y == 15);
    // A vertical line, relative: v10 from (5, 5) ends at (5, 15).
    cRasterPath v = svgPath("M5 5 v10");
    TESTS_ASSERT(v.getPointCount() == 2 && v.getPoint(1).x == 5 && v.getPoint(1).y == 15);

    // Smooth curves: S reflects the second control point of a curve or a smooth curve, and
    // uses the current point when the previous command is neither.
    const cRasterPath sAfterC = svgPath("M0 0 C0 10 10 10 10 0 S 20 -10 20 0");
    TESTS_ASSERT(samePath(sAfterC, svgPath("M0 0 C0 10 10 10 10 0 C10 -10 20 -10 20 0"), geomTol()));
    const cRasterPath sAfterS = svgPath("M0 0 S 10 10 20 0 S 30 10 40 0");
    TESTS_ASSERT(samePath(sAfterS, svgPath("M0 0 C0 0 10 10 20 0 C30 -10 30 10 40 0"), geomTol()));
    const cRasterPath sAfterQ = svgPath("M0 0 Q5 10 10 0 S 20 10 30 0");
    TESTS_ASSERT(samePath(sAfterQ, svgPath("M0 0 Q5 10 10 0 C10 0 20 10 30 0"), geomTol()));
    // T reflects the control point of a quadratic or a smooth quadratic.
    const cRasterPath tAfterT = svgPath("M0 0 T10 10 T20 0");
    TESTS_ASSERT(samePath(tAfterT, svgPath("M0 0 Q0 0 10 10 Q20 20 20 0"), geomTol()));

    // Arcs: a radius too small for its chord is made large enough (a half circle here), a
    // negative radius is its absolute value, and a rotation beyond a whole turn is the same.
    cRasterPath shortArc = svgPath("M0 0 A1 1 0 0 1 100 0");
    TESTS_ASSERT(shortArc.getPoint(shortArc.getPointCount() - 1).x == 100);
    TESTS_ASSERT(shortArc.getPoint(shortArc.getPointCount() - 1).y == 0);
    for (uint32 i = 0; i < shortArc.getPointCount(); i++)
        TESTS_ASSERT(rasterAbs(dist(shortArc.getPoint(i).x, shortArc.getPoint(i).y, 50, 0) - 50) <=
                     1e-6);
    TESTS_ASSERT(samePath(svgPath("M0 0 A-5 -5 0 0 1 100 0"), svgPath("M0 0 A5 5 0 0 1 100 0"),
                          geomTol()));
    TESTS_ASSERT(samePath(svgPath("M0 0 A-50 -25 0 0 1 60 40"), svgPath("M0 0 A50 25 0 0 1 60 40"),
                          geomTol()));
    TESTS_ASSERT(samePath(svgPath("M0 0 A50 25 400 0 1 60 40"), svgPath("M0 0 A50 25 40 0 1 60 40"),
                          geomTol()));

    // An arc rotated a quarter turn: its ellipse has semi-axes 10 in x and 20 in y, centred at (0, 20).
    const cRasterPath quarter = svgPath("M0 0 A20 10 90 0 1 0 40");
    TESTS_ASSERT(quarter.getPointCount() > 2);
    for (uint32 i = 0; i < quarter.getPointCount(); i++)
    {
        const double x = quarter.getPoint(i).x, y = quarter.getPoint(i).y;
        TESTS_ASSERT(rasterAbs(x * x / 100 + (y - 20) * (y - 20) / 400 - 1) <= 1e-6);
    }
    // With radii which leave the centre free, an arc rotated a quarter turn is on the ellipse
    // centred at (-sqrt(75), 20): its semi-axes are 10 in x and 40 in y.
    const cRasterPath offFit = svgPath("M0 0 A40 10 90 0 1 0 40");
    TESTS_ASSERT(offFit.getPointCount() > 2);
    for (uint32 i = 0; i < offFit.getPointCount(); i++)
    {
        const double x = offFit.getPoint(i).x + 8.660254037844386, y = offFit.getPoint(i).y;
        TESTS_ASSERT(rasterAbs(x * x / 100 + (y - 20) * (y - 20) / 1600 - 1) <= 1e-6);
    }
    // A rotation beyond the float precision of a radian is still reduced to its degrees.
    TESTS_ASSERT(samePath(svgPath("M0 0 A50 25 1e12 0 1 60 40"), svgPath("M0 0 A50 25 280 0 1 60 40"),
                          geomTol()));

    // arcTo at a nearly flat corner, and at a corner which is the current point, draws a line.
    cRasterPath flat;
    flat.moveTo(id, 0, 0);
    flat.arcTo(id, 10, 0, 20, 1e-12, 5);
    TESTS_ASSERT(flat.getPointCount() == 2);
    cRasterPath nearCorner, nearRef;
    nearCorner.moveTo(id, 0, 0);
    nearCorner.arcTo(id, 1e-10, 0, 10, 10, 5);
    nearRef.moveTo(id, 0, 0);
    nearRef.lineTo(id, 1e-10, 0);
    TESTS_ASSERT(nearCorner.getPointCount() == nearRef.getPointCount());
    cRasterPath same, sameRef;
    same.moveTo(id, 0, 0);
    same.arcTo(id, 0, 0, 10, 10, 5);
    sameRef.moveTo(id, 0, 0);
    sameRef.lineTo(id, 0, 0);
    TESTS_ASSERT(same.getPointCount() == sameRef.getPointCount());

    // Numbers: tab, carriage return, form feed and a leading plus are separators or signs.
    cRasterPath ws = svgPath("M0\t0\rL10\t5\fL+3+4");
    TESTS_ASSERT(ws.getPointCount() == 3);
    TESTS_ASSERT(ws.getPoint(1).x == 10 && ws.getPoint(1).y == 5);
    TESTS_ASSERT(ws.getPoint(2).x == 3 && ws.getPoint(2).y == 4);
    // Huge exponents: a number which is not finite is an error, as the original reader has it, so
    // the data stops there; a tiny one is zero.
    cRasterPath huge = svgPath("M0 0 L1e999999999999 2 L3 4");
    TESTS_ASSERT(huge.getPointCount() == 1 && huge.getPoint(0).x == 0 && huge.getPoint(0).y == 0);
    TESTS_ASSERT(svgPath("M0 0 L1e400 2").getPointCount() == 1);
    // An exponent with many digits saturates instead of wrapping round to a finite value.
    TESTS_ASSERT(svgPath("M0 0 L1e99999999999999999999999 2").getPointCount() == 1);
    // The digits of the exponent wrap a 64-bit count at 2^64 + 5: that must not read as 1e5.
    TESTS_ASSERT(svgPath("M0 0 L1e18446744073709551621 2").getPointCount() == 1);
    // A subnormal number is read in two steps, so that the division does not underflow.
    cRasterPath sub = svgPath("M0 0 L1e-310 0");
    TESTS_ASSERT(sub.getPointCount() == 2 && sub.getPoint(1).x > 1e-311 && sub.getPoint(1).x < 1e-309);
    cRasterPath tiny = svgPath("M0 0 L1e-400 1");
    TESTS_ASSERT(tiny.getPointCount() == 2 && tiny.getPoint(1).x == 0 && tiny.getPoint(1).y == 1);

    // invert() refuses a transform whose determinant is below 1e-12 in magnitude.
    cRasterMatrix inv;
    TESTS_ASSERT(!cRasterMatrix(1e-7, 0, 0, 1e-7, 0, 0).invert(inv));
    TESTS_ASSERT(cRasterMatrix(1e-6, 0, 0, 1e-5, 0, 0).invert(inv));
    // The bend of a curve is the larger of its two second differences: here only the second.
    cRasterPath bent;
    bent.moveTo(id, 0, 0);
    bent.bezierTo(id, 0, 0, 0, 0, 1000, 0);
    TESTS_ASSERT(bent.getPointCount() - 1 >= 100 && bent.getPointCount() - 1 <= 200);
    // Beyond 1024 chords a curve still gets them, up to the cap of 4096.
    cRasterPath wide;
    wide.moveTo(id, 0, 0);
    wide.bezierTo(id, 0, 0, 0, 0, 1.1e6, 0);
    TESTS_ASSERT(wide.getPointCount() - 1 >= 4000 && wide.getPointCount() - 1 <= 4096);
    // contains(): a point on the line of an edge, but beyond its end, is outside.
    cRasterPath tri;
    tri.moveTo(id, 0, 0);
    tri.lineTo(id, 10, 0);
    tri.lineTo(id, 10, 10);
    tri.close();
    TESTS_ASSERT(!tri.contains(12, 0, RASTER_WINDING));
    TESTS_ASSERT(!tri.contains(12, 12, RASTER_WINDING));
    TESTS_ASSERT(tri.contains(10, 10, RASTER_WINDING));
    TESTS_ASSERT(tri.contains(5, 0, RASTER_WINDING));

    // A curve with a point which is not finite adds nothing to an empty path.
    cRasterPath infinite;
    infinite.bezierTo(id, 1, 2, 3, 4, 1e308 * 10, 0);
    TESTS_ASSERT(infinite.isEmpty());
    // close() and bezierTo() on an empty path: close does nothing, a curve starts at its
    // first control point.
    cRasterPath e;
    e.close();
    TESTS_ASSERT(e.isEmpty() && e.getPointCount() == 0);
    e.bezierTo(id, 1, 2, 3, 4, 5, 6);
    TESTS_ASSERT(e.getSubpathCount() == 1);
    TESTS_ASSERT(e.getPoint(0).x == 1 && e.getPoint(0).y == 2);
    TESTS_ASSERT(e.getPoint(e.getPointCount() - 1).x == 5 && e.getPoint(e.getPointCount() - 1).y == 6);

    // moveTo at the point limit: it adds nothing.
    cRasterPath full;
    full.moveTo(id, 0, 0);
    for (uint32 i = 0; i < cRasterPath::MAX_POINTS + 10; i++)
        full.lineTo(id, (double)i, 2);
    const uint32 subs = full.getSubpathCount();
    full.moveTo(id, 9, 9);
    TESTS_ASSERT(full.getPointCount() == cRasterPath::MAX_POINTS);
    TESTS_ASSERT(full.getSubpathCount() == subs);
    // close() at the limit closes the subpath but opens none.
    full.close();
    TESTS_ASSERT(full.getPointCount() == cRasterPath::MAX_POINTS);
    TESTS_ASSERT(full.getSubpathCount() == subs);
}

class cTestRasterPath : public cTestObject
{
public:
    virtual void test()
    {
        test_circle();
        test_bezier();
        test_svg_equals_calls();
        test_svg_arc_flags();
        test_svg_numbers_and_errors();
        test_decimal_reader();
        test_round_rect();
        test_arc_to();
        test_contains();
        test_add();
        test_fill_rect_path();
        test_bounds();
        test_hostile_numbers();
        test_max_points();
        test_close_repeated();
        test_segments_and_empty();
        test_break_subpath();
        test_arc_end_large();
        test_bounds_clamp();
        test_add_lazy();
        test_flatness_limits();
        test_ellipse_flatness();
        test_ellipse_sweeps();
        test_gaps();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterPath g_globalTestRasterPath;
