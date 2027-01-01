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
 * rasterPath.cpp
 *
 * Paths of lines and curves (see rasterPath.h). Curves and arcs are flattened with the
 * functions of rasterMath.h; the SVG path data is read with a decimal reader of our own.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterPath.h"
#include "Vision/raster/internal/rasterMath.h"
#include "xStl/data/char.h"
#include "xStl/utils/algorithm.h"
#include "xStl/os/os.h"

namespace {

bool finitePoint(double x, double y) { return rasterFinite(x) && rasterFinite(y); }

// The angle from u to v, from -pi to pi.
double turnAngle(double ux, double uy, double vx, double vy)
{
    return rasterAtan2(ux * vy - uy * vx, ux * vx + uy * vy);
}

// Appends a subpath which begins at point 'first' of the path, with no points yet.
void openSubpath(cArray<cRasterSubpath>& subpaths, uint32 first)
{
    // Doubling, so that a long run of subpaths copies the array a logarithmic number of times.
    if (subpaths.getSize() == subpaths.getCapacity())
    {
        uint32 capacity = 2 * subpaths.getCapacity();
        if (capacity < 16)
            capacity = 16;
        subpaths.reserve(capacity);
    }
    cRasterSubpath subpath;
    subpath.first = first;
    subpaths.append(subpath);
}

// 10^n by squaring. Each product rounds once, so the error is a few ulp for n up to 400.
double powerOfTen(uint32 n)
{
    double result = 1, base = 10;
    while (n)
    {
        if (n & 1)
            result *= base;
        n >>= 1;
        if (n)
            base *= base;
    }
    return result;
}

// mantissa * 10^power, within 1e-14 relative for any mantissa of at most 18 digits. A huge
// power gives an infinity and a tiny one gives zero, whatever the mantissa.
double decimalValue(uint64 mantissa, int64 power)
{
    if (mantissa == 0)
        return 0;
    const double digits = (double)mantissa;
    if (power >= 0)
        return digits * powerOfTen(power > 400 ? 400 : (uint32)power);
    const uint32 n = power < -400 ? 400 : (uint32)(-power);
    // Below 10^-300 the divisor would overflow, so the division is made in two steps.
    return (n > 300) ? digits / powerOfTen(n - 300) / powerOfTen(300) : digits / powerOfTen(n);
}

/**
 * @brief Reader of SVG path data.
 *
 * A number is a sign, digits with at most one point, and an optional exponent, as in
 * the SVG grammar. Separators are spaces, commas and line breaks, and may be absent.
 */
struct cPathData
{
    const char* p;
    const char* end;

    void space()
    {
        while (p < end && (*p == ' ' || *p == ',' || *p == '\t' || *p == '\n' || *p == '\r' ||
                           *p == '\f'))
            ++p;
    }

    bool number(double& value)
    {
        space();
        const char* at = p;
        bool negative = false;
        if (at < end && (*at == '+' || *at == '-'))
        {
            negative = *at == '-';
            ++at;
        }
        // The first 18 significant digits form the mantissa. Each digit after them raises
        // the power of ten by one; each digit of the fraction lowers it by one.
        uint64 mantissa = 0;
        uint32 significant = 0;
        int64 power = 0;
        bool digits = false, dot = false;
        while (at < end && ((*at >= '0' && *at <= '9') || (*at == '.' && !dot)))
        {
            if (*at == '.')
            {
                dot = true;
                ++at;
                continue;
            }
            const uint32 digit = (uint32)(*at - '0');
            digits = true;
            if (dot)
                --power;
            if (significant < 18)
            {
                if (significant > 0 || digit != 0)
                {
                    mantissa = mantissa * 10 + digit;
                    ++significant;
                }
            }
            else
                ++power;
            ++at;
        }
        if (!digits)
            return false;
        if (at < end && (*at == 'e' || *at == 'E'))
        {
            const char* e = at + 1;
            bool negativeExponent = false;
            if (e < end && (*e == '+' || *e == '-'))
            {
                negativeExponent = *e == '-';
                ++e;
            }
            if (e < end && *e >= '0' && *e <= '9')
            {
                // Saturates well beyond any exponent that matters, so it never overflows.
                int64 exponent = 0;
                for (; e < end && *e >= '0' && *e <= '9'; ++e)
                    if (exponent < 100000000)
                        exponent = exponent * 10 + (*e - '0');
                power += negativeExponent ? -exponent : exponent;
                at = e;
            }
        }
        const double v = decimalValue(mantissa, power);
        value = negative ? -v : v;
        p = at;
        return rasterFinite(value);
    }

    bool flag(bool& value)
    {
        space();
        if (p >= end || (*p != '0' && *p != '1'))
            return false;
        value = *p++ == '1';
        return true;
    }
};

} // namespace

cRasterMatrix cRasterMatrix::multiply(const cRasterMatrix& m) const
{
    return cRasterMatrix(a * m.a + c * m.b, b * m.a + d * m.b, a * m.c + c * m.d,
                         b * m.c + d * m.d, a * m.e + c * m.f + e, b * m.e + d * m.f + f);
}

bool cRasterMatrix::invert(cRasterMatrix& result) const
{
    const double det = a * d - b * c;
    if (!rasterFinite(det) || rasterAbs(det) < 1e-12)
        return false;
    result = cRasterMatrix(d / det, -b / det, -c / det, a / det,
                           (c * f - d * e) / det, (b * e - a * f) / det);
    return true;
}

double cRasterMatrix::scale() const
{
    // The larger singular value.
    const double s = a * a + b * b + c * c + d * d, det = a * d - b * c;
    const double root = s * s - 4 * det * det;
    return rasterSqrt((s + rasterSqrt(root > 0 ? root : 0)) / 2);
}

cRasterPath::cRasterPath() : m_count(0)
{
}

void cRasterPath::clear()
{
    // Keeps the memory, which is what a canvas reuses from one path to the next.
    m_subpaths.changeSize(0);
    m_count = 0;
}

uint32 cRasterPath::segments(double radius, double sweep)
{
    // A step of zero (a radius beyond the flatness limit) gives an infinite count, which the
    // cap takes.
    double step = radius > RASTER_PATH_FLATNESS ?
                  2 * rasterAcos(1 - RASTER_PATH_FLATNESS / radius) : RASTER_PI / 2;
    const double count = rasterCeil(rasterAbs(sweep) / step);
    return !(count >= 1) ? 1 : count > 4096 ? 4096 : (uint32)count;
}

void cRasterPath::point(double x, double y)
{
    if ((m_count >= MAX_POINTS) || m_subpaths.isEmpty())
        return;
    // Doubling, as the subpaths do. The points are used only up to m_count.
    if (m_count == m_points.getSize())
    {
        uint32 size = 2 * m_points.getSize();
        if (size < 64)
            size = 64;
        if (size > (uint32)MAX_POINTS)
            size = (uint32)MAX_POINTS;
        m_points.changeSize(size);
    }
    m_points[m_count] = cRasterPathPoint(x, y);
    ++m_count;
    ++m_subpaths[m_subpaths.getSize() - 1].count;
}

void cRasterPath::moveTo(const cRasterMatrix& m, double x, double y)
{
    double px, py;
    m.apply(x, y, px, py);
    if (!finitePoint(px, py) || m_count >= MAX_POINTS)
        return;
    const uint32 n = m_subpaths.getSize();
    if (n == 0 || m_subpaths[n - 1].count != 1 || m_subpaths[n - 1].closed)
        openSubpath(m_subpaths, m_count);
    else
    {
        // A moveTo which follows a lone moveTo replaces its point.
        m_subpaths[n - 1].count = 0;
        --m_count;
    }
    point(px, py);
}

void cRasterPath::lineTo(const cRasterMatrix& m, double x, double y)
{
    double px, py;
    m.apply(x, y, px, py);
    if (!finitePoint(px, py))
        return;
    if (m_subpaths.isEmpty())
    {
        moveTo(m, x, y);
        return;
    }
    point(px, py);
}

void cRasterPath::flatten(const cRasterPathPoint& p0, const cRasterPathPoint& p1,
                          const cRasterPathPoint& p2, const cRasterPathPoint& p3)
{
    // The second differences bound how far the curve leaves its chords.
    const double ax = p0.x - 2 * p1.x + p2.x, ay = p0.y - 2 * p1.y + p2.y;
    const double bx = p1.x - 2 * p2.x + p3.x, by = p1.y - 2 * p2.y + p3.y;
    const double bend = rasterSqrt(rasterMax(ax * ax + ay * ay, bx * bx + by * by));
    // An infinite curve gets the most chords, as the ceiling of an infinity does.
    const double q = 0.75 * bend / RASTER_PATH_FLATNESS;
    const double wanted = rasterFinite(q) ? rasterCeil(rasterSqrt(q)) : 4096;
    const uint32 count = !(wanted >= 1) ? 1 : wanted > 4096 ? 4096 : (uint32)wanted;
    for (uint32 i = 1; i <= count; ++i)
    {
        const double t = (double)i / count, u = 1 - t;
        const double w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
        point(w0 * p0.x + w1 * p1.x + w2 * p2.x + w3 * p3.x,
              w0 * p0.y + w1 * p1.y + w2 * p2.y + w3 * p3.y);
    }
}

void cRasterPath::bezierTo(const cRasterMatrix& m, double c1x, double c1y, double c2x, double c2y,
                           double x, double y)
{
    cRasterPathPoint p1, p2, p3;
    m.apply(c1x, c1y, p1.x, p1.y);
    m.apply(c2x, c2y, p2.x, p2.y);
    m.apply(x, y, p3.x, p3.y);
    if (!finitePoint(p1.x, p1.y) || !finitePoint(p2.x, p2.y) || !finitePoint(p3.x, p3.y))
        return;
    if (m_subpaths.isEmpty())
        moveTo(m, c1x, c1y);
    if (m_subpaths.isEmpty() || m_subpaths[m_subpaths.getSize() - 1].count == 0)
        return;
    const cRasterPathPoint p0 = m_points[m_count - 1];
    flatten(p0, p1, p2, p3);
}

void cRasterPath::quadraticTo(const cRasterMatrix& m, double cx, double cy, double x, double y)
{
    cRasterPathPoint q, p3;
    m.apply(cx, cy, q.x, q.y);
    m.apply(x, y, p3.x, p3.y);
    if (!finitePoint(q.x, q.y) || !finitePoint(p3.x, p3.y))
        return;
    if (m_subpaths.isEmpty())
        moveTo(m, cx, cy);
    if (m_subpaths.isEmpty() || m_subpaths[m_subpaths.getSize() - 1].count == 0)
        return;
    const cRasterPathPoint p0 = m_points[m_count - 1];
    const cRasterPathPoint p1(p0.x + (q.x - p0.x) * 2 / 3, p0.y + (q.y - p0.y) * 2 / 3);
    const cRasterPathPoint p2(p3.x + (q.x - p3.x) * 2 / 3, p3.y + (q.y - p3.y) * 2 / 3);
    // The control points of a huge curve may overflow; such a curve is ignored.
    if (!finitePoint(p1.x, p1.y) || !finitePoint(p2.x, p2.y))
        return;
    flatten(p0, p1, p2, p3);
}

void cRasterPath::close()
{
    if (m_subpaths.isEmpty())
        return;
    cRasterSubpath& last = m_subpaths[m_subpaths.getSize() - 1];
    if (last.count == 0)
        return;
    last.closed = true;
    const cRasterPathPoint start = m_points[last.first];
    // What follows begins where the closed subpath began. 'last' may not be used after this.
    if (m_count >= MAX_POINTS)
        return;
    openSubpath(m_subpaths, m_count);
    point(start.x, start.y);
}

void cRasterPath::breakSubpath()
{
    // A subpath without a point is a new start already, so a row of breaks takes no memory.
    if (m_subpaths.isEmpty() || m_subpaths[m_subpaths.getSize() - 1].count == 0)
        return;
    openSubpath(m_subpaths, m_count);
}

void cRasterPath::rect(const cRasterMatrix& m, double x, double y, double w, double h)
{
    if (!finitePoint(x, y) || !finitePoint(w, h))
        return;
    moveTo(m, x, y);
    lineTo(m, x + w, y);
    lineTo(m, x + w, y + h);
    lineTo(m, x, y + h);
    close();
}

void cRasterPath::ellipse(const cRasterMatrix& m, double x, double y, double rx, double ry,
                          double rotation, double start, double end, bool counterclockwise)
{
    if (!finitePoint(x, y) || !finitePoint(rx, ry) || !finitePoint(start, end) ||
        !rasterFinite(rotation) || rx < 0 || ry < 0)
        return;
    // The sweep which the standard describes: a whole turn or what is left of one.
    double sweep = end - start;
    if (!counterclockwise)
    {
        if (sweep >= 2 * RASTER_PI)
            sweep = 2 * RASTER_PI;
        else
        {
            sweep = rasterFmod(sweep, 2 * RASTER_PI);
            if (sweep < 0)
                sweep += 2 * RASTER_PI;
        }
    }
    else
    {
        if (sweep <= -2 * RASTER_PI)
            sweep = -2 * RASTER_PI;
        else
        {
            sweep = rasterFmod(sweep, 2 * RASTER_PI);
            if (sweep > 0)
                sweep -= 2 * RASTER_PI;
        }
    }
    double sn, cs;
    rasterSinCos(rotation, sn, cs);
    const uint32 count = segments(rasterMax(rx, ry) * m.scale(), sweep);
    for (uint32 i = 0; i <= count; ++i)
    {
        double s, c;
        rasterSinCos(start + sweep * i / count, s, c);
        const double ex = rx * c, ey = ry * s;
        lineTo(m, x + cs * ex - sn * ey, y + sn * ex + cs * ey);
    }
}

void cRasterPath::arcTo(const cRasterMatrix& m, double x1, double y1, double x2, double y2,
                        double radius)
{
    if (!finitePoint(x1, y1) || !finitePoint(x2, y2) || !rasterFinite(radius) || radius < 0)
        return;
    if (m_subpaths.isEmpty())
        moveTo(m, x1, y1);
    cRasterMatrix inverse;
    if (m_subpaths.isEmpty() || m_subpaths[m_subpaths.getSize() - 1].count == 0 ||
        !m.invert(inverse))
        return;
    double x0, y0;
    inverse.apply(m_points[m_count - 1].x, m_points[m_count - 1].y, x0, y0);
    double ax = x0 - x1, ay = y0 - y1, bx = x2 - x1, by = y2 - y1;
    const double al = rasterSqrt(ax * ax + ay * ay), bl = rasterSqrt(bx * bx + by * by);
    // A point which is too far for its length is a straight line, as is a degenerate corner.
    if (!rasterFinite(al) || !rasterFinite(bl) || al < 1e-9 || bl < 1e-9 || radius == 0)
    {
        lineTo(m, x1, y1);
        return;
    }
    ax /= al; ay /= al; bx /= bl; by /= bl;
    const double cross = ax * by - ay * bx;
    if (rasterAbs(cross) < 1e-9)
    {
        lineTo(m, x1, y1);
        return;
    }
    const double angle = rasterAcos(ax * bx + ay * by);
    const double halfSin = rasterSin(angle / 2), halfCos = rasterCos(angle / 2);
    // The tangent points and the centre lie at infinity for a corner which is flat, so the
    // line is drawn to the corner instead. The divisions below then have a positive divisor.
    if (!(halfSin > 0) || !(halfCos > 0))
    {
        lineTo(m, x1, y1);
        return;
    }
    const double along = radius * halfCos / halfSin;
    const double mx = ax + bx, my = ay + by, ml = rasterSqrt(mx * mx + my * my);
    const double distance = radius / halfSin;
    const double cx = x1 + mx / ml * distance, cy = y1 + my / ml * distance;
    const double start = rasterAtan2(y1 + ay * along - cy, x1 + ax * along - cx);
    const double end = rasterAtan2(y1 + by * along - cy, x1 + bx * along - cx);
    lineTo(m, x1 + ax * along, y1 + ay * along);
    ellipse(m, cx, cy, radius, radius, 0, start, end, cross > 0);
}

void cRasterPath::roundRect(const cRasterMatrix& m, double x, double y, double w, double h,
                            const double radii[8])
{
    if (!finitePoint(x, y) || !finitePoint(w, h))
        return;
    // A radius which is not finite ignores the whole call.
    for (uint32 i = 0; i < 8; ++i)
        if (!rasterFinite(radii[i]))
            return;
    const double startX = x, startY = y;
    double r[8];
    for (uint32 i = 0; i < 8; ++i)
        r[i] = radii[i];
    // Negative sizes mirror the rectangle and its corners.
    if (w < 0)
    {
        x += w; w = -w;
        t_swap(r[0], r[2]); t_swap(r[1], r[3]); t_swap(r[4], r[6]); t_swap(r[5], r[7]);
    }
    if (h < 0)
    {
        y += h; h = -h;
        t_swap(r[0], r[6]); t_swap(r[1], r[7]); t_swap(r[2], r[4]); t_swap(r[3], r[5]);
    }
    // Radii on one side must fit in it; all of them are scaled by the same factor.
    const double sums[4] = {r[0] + r[2], r[6] + r[4], r[1] + r[7], r[3] + r[5]};
    const double sides[4] = {w, w, h, h};
    double factor = 1;
    for (uint32 i = 0; i < 4; ++i)
        if (sums[i] > 0)
            factor = rasterMin(factor, sides[i] / sums[i]);
    for (uint32 i = 0; i < 8; ++i)
        r[i] *= factor;
    moveTo(m, x + r[0], y);
    lineTo(m, x + w - r[2], y);
    ellipse(m, x + w - r[2], y + r[3], r[2], r[3], 0, -RASTER_PI / 2, 0, false);
    lineTo(m, x + w, y + h - r[5]);
    ellipse(m, x + w - r[4], y + h - r[5], r[4], r[5], 0, 0, RASTER_PI / 2, false);
    lineTo(m, x + r[6], y + h);
    ellipse(m, x + r[6], y + h - r[7], r[6], r[7], 0, RASTER_PI / 2, RASTER_PI, false);
    lineTo(m, x, y + r[1]);
    ellipse(m, x + r[0], y + r[1], r[0], r[1], 0, RASTER_PI, RASTER_PI * 3 / 2, false);
    close();
    // As the canvas does it, the subpath which follows starts at the corner (x, y), not at the
    // end of the first rounded corner. close() left one point there, which is replaced.
    double sx, sy;
    m.apply(startX, startY, sx, sy);
    if (finitePoint(sx, sy) && m_subpaths.getSize() > 0 &&
        m_subpaths[m_subpaths.getSize() - 1].count == 1)
        m_points[m_count - 1] = cRasterPathPoint(sx, sy);
}

void cRasterPath::add(const cRasterPath& other, const cRasterMatrix& m)
{
    // The count is taken first: when 'other' is this path, the subpaths appended below are
    // not copied again, and the points are read by index, since the array may grow.
    const uint32 count = other.m_subpaths.getSize();
    for (uint32 s = 0; s < count; ++s)
    {
        const cRasterSubpath sub = other.m_subpaths[s];
        // A subpath opens at its first point which survives the transform, so that no subpath
        // is ever empty: the subpaths are then at most as many as the points.
        bool open = false;
        for (uint32 i = 0; i < sub.count && m_count < MAX_POINTS; ++i)
        {
            const cRasterPathPoint p = other.m_points[sub.first + i];
            double x, y;
            m.apply(p.x, p.y, x, y);
            if (!finitePoint(x, y))
                continue;
            if (!open)
            {
                openSubpath(m_subpaths, m_count);
                open = true;
            }
            point(x, y);
        }
        if (open)
            m_subpaths[m_subpaths.getSize() - 1].closed = sub.closed;
    }
}

void cRasterPath::polygon(const cRasterPathPoint* points, uint32 count)
{
    if (count == 0 || m_count >= MAX_POINTS)
        return;
    for (uint32 i = 0; i < count; i++)
        if (!finitePoint(points[i].x, points[i].y))
            return;
    const uint32 n = m_subpaths.getSize();
    if (n == 0 || m_subpaths[n - 1].count != 1 || m_subpaths[n - 1].closed)
        openSubpath(m_subpaths, m_count);
    else
    {
        // A lone moveTo is replaced, as moveTo() does.
        m_subpaths[n - 1].count = 0;
        --m_count;
    }
    if (count > MAX_POINTS - m_count)
        count = MAX_POINTS - m_count;
    if (m_count + count > m_points.getSize())
    {
        uint32 size = 2 * m_points.getSize();
        if (size < m_count + count)
            size = m_count + count;
        if (size > (uint32)MAX_POINTS)
            size = (uint32)MAX_POINTS;
        m_points.changeSize(size);
    }
    cOS::memcpy(m_points.getBuffer() + m_count, points, count * sizeof(cRasterPathPoint));
    m_count += count;
    m_subpaths[m_subpaths.getSize() - 1].count = count;
    close();
}

void cRasterPath::svg(const cRasterMatrix& m, const char* data, uint32 length)
{
    cPathData in = {data, data + length};
    double x = 0, y = 0, startX = 0, startY = 0, cx = 0, cy = 0;
    char command = 0, previous = 0;
    bool first = true;
    while (m_count < MAX_POINTS)
    {
        in.space();
        if (in.p >= in.end)
            return;
        const char c = *in.p;
        if (cChar::isLetter(c))
        {
            command = c;
            ++in.p;
        }
        else if (!command || command == 'z' || command == 'Z')
            return;
        const char kind = (char)(command | 32);
        // Path data starts with a move.
        if (first && kind != 'm')
            return;
        first = false;
        const bool relative = command == kind;
        const double ox = relative ? x : 0, oy = relative ? y : 0;
        double v[6];
        const uint32 wanted = kind == 'm' || kind == 'l' || kind == 't' ? 2 :
                              kind == 'h' || kind == 'v' ? 1 : kind == 'c' ? 6 :
                              kind == 's' || kind == 'q' ? 4 : 0;
        for (uint32 i = 0; i < wanted; ++i)
            if (!in.number(v[i]))
                return;
        if (kind == 'm')
        {
            x = ox + v[0]; y = oy + v[1];
            moveTo(m, x, y);
            startX = x; startY = y;
            // Further pairs are lines.
            command = relative ? 'l' : 'L';
        }
        else if (kind == 'l')
            lineTo(m, x = ox + v[0], y = oy + v[1]);
        else if (kind == 'h')
            lineTo(m, x = ox + v[0], y);
        else if (kind == 'v')
            lineTo(m, x, y = oy + v[0]);
        else if (kind == 'c' || kind == 's')
        {
            const bool smooth = kind == 's';
            const double x1 = !smooth ? ox + v[0] :
                              previous == 'c' || previous == 's' ? 2 * x - cx : x;
            const double y1 = !smooth ? oy + v[1] :
                              previous == 'c' || previous == 's' ? 2 * y - cy : y;
            const uint32 k = smooth ? 0 : 2;
            cx = ox + v[k]; cy = oy + v[k + 1];
            x = ox + v[k + 2]; y = oy + v[k + 3];
            bezierTo(m, x1, y1, cx, cy, x, y);
        }
        else if (kind == 'q' || kind == 't')
        {
            if (kind == 'q')
            {
                cx = ox + v[0]; cy = oy + v[1];
                x = ox + v[2]; y = oy + v[3];
            }
            else
            {
                cx = previous == 'q' || previous == 't' ? 2 * x - cx : x;
                cy = previous == 'q' || previous == 't' ? 2 * y - cy : y;
                x = ox + v[0]; y = oy + v[1];
            }
            quadraticTo(m, cx, cy, x, y);
        }
        else if (kind == 'a')
        {
            double rx, ry, rotation, nx, ny;
            bool large, sweep;
            if (!in.number(rx) || !in.number(ry) || !in.number(rotation) || !in.flag(large) ||
                !in.flag(sweep) || !in.number(nx) || !in.number(ny))
                return;
            nx += ox; ny += oy;
            rx = rasterAbs(rx); ry = rasterAbs(ry);
            if (rx < 1e-9 || ry < 1e-9)
                lineTo(m, nx, ny);
            else if (nx != x || ny != y)
            {
                // From end points to a centre, as the SVG specification does it. The angle is
                // reduced before the conversion, which keeps the sine and cosine exact in range.
                const double phi = rasterFmod(rotation, 360) * RASTER_PI / 180;
                const double cs = rasterCos(phi), sn = rasterSin(phi);
                const double hx = (x - nx) / 2, hy = (y - ny) / 2;
                const double px = cs * hx + sn * hy, py = -sn * hx + cs * hy;
                const double lambda = px * px / (rx * rx) + py * py / (ry * ry);
                if (lambda > 1)
                {
                    rx *= rasterSqrt(lambda);
                    ry *= rasterSqrt(lambda);
                }
                const double num = rx * rx * ry * ry - rx * rx * py * py - ry * ry * px * px;
                const double den = rx * rx * py * py + ry * ry * px * px;
                double k = den > 0 && num > 0 ? rasterSqrt(num / den) : 0;
                if (large == sweep)
                    k = -k;
                const double qx = k * rx * py / ry, qy = -k * ry * px / rx;
                const double mx = cs * qx - sn * qy + (x + nx) / 2;
                const double my = sn * qx + cs * qy + (y + ny) / 2;
                const double start = turnAngle(1, 0, (px - qx) / rx, (py - qy) / ry);
                double turn = turnAngle((px - qx) / rx, (py - qy) / ry,
                                        (-px - qx) / rx, (-py - qy) / ry);
                // Made to run the way of the flags here, before it is added to the start: the turn
                // between ends which nearly meet is lost in that sum, and with it the whole circle.
                if (!sweep && turn > 0)
                    turn -= 2 * RASTER_PI;
                if (sweep && turn < 0)
                    turn += 2 * RASTER_PI;
                const uint32 before = m_count;
                ellipse(m, mx, my, rx, ry, phi, start, start + turn, !sweep);
                // The last chord ends exactly at the end point, whatever the rounding of the sine of
                // a large radius.
                double ex, ey;
                m.apply(nx, ny, ex, ey);
                if (m_count > before && finitePoint(ex, ey))
                    m_points[m_count - 1] = cRasterPathPoint(ex, ey);
            }
            x = nx; y = ny;
        }
        else if (kind == 'z')
        {
            close();
            x = startX; y = startY;
        }
        else
            return;
        previous = kind;
    }
}

void cRasterPath::addTo(cRasterPolygonCoverage& polygon) const
{
    for (uint32 s = 0; s < m_subpaths.getSize(); ++s)
    {
        const cRasterSubpath& sub = m_subpaths[s];
        if (sub.count < 2)
            continue;
        for (uint32 i = 0; i < sub.count; ++i)
        {
            const cRasterPathPoint& a = m_points[sub.first + i];
            const cRasterPathPoint& b = m_points[sub.first + (i + 1 < sub.count ? i + 1 : 0)];
            polygon.addEdge(a.x, a.y, b.x, b.y);
        }
    }
}

cRasterRect cRasterPath::getBounds(const cRasterRect& limit) const
{
    bool any = false;
    double minX = 0, maxX = 0, minY = 0, maxY = 0;
    for (uint32 s = 0; s < m_subpaths.getSize(); ++s)
    {
        const cRasterSubpath& sub = m_subpaths[s];
        if (sub.count < 2)
            continue;
        for (uint32 i = 0; i < sub.count; ++i)
        {
            const cRasterPathPoint& p = m_points[sub.first + i];
            if (!any)
            {
                minX = maxX = p.x;
                minY = maxY = p.y;
                any = true;
            }
            minX = rasterMin(minX, p.x); maxX = rasterMax(maxX, p.x);
            minY = rasterMin(minY, p.y); maxY = rasterMax(maxY, p.y);
        }
    }
    if (!any)
        return cRasterRect();
    // Clamped to the limit in doubles. Once the clamped box is not empty, each side lies
    // within the limit, so the conversion to int32 cannot overflow.
    const double left = rasterMax(rasterFloor(minX), (double)limit.left);
    const double top = rasterMax(rasterFloor(minY), (double)limit.top);
    const double right = rasterMin(rasterCeil(maxX), (double)limit.right);
    const double bottom = rasterMin(rasterCeil(maxY), (double)limit.bottom);
    if (!(left < right) || !(top < bottom))
        return cRasterRect();
    return cRasterRect((int32)left, (int32)top, (int32)right, (int32)bottom);
}

bool cRasterPath::contains(double x, double y, RasterPolyFillMode rule) const
{
    int32 winding = 0;
    for (uint32 s = 0; s < m_subpaths.getSize(); ++s)
    {
        const cRasterSubpath& sub = m_subpaths[s];
        if (sub.count < 2)
            continue;
        for (uint32 i = 0; i < sub.count; ++i)
        {
            const cRasterPathPoint& a = m_points[sub.first + i];
            const cRasterPathPoint& b = m_points[sub.first + (i + 1 < sub.count ? i + 1 : 0)];
            const double side = (b.x - a.x) * (y - a.y) - (x - a.x) * (b.y - a.y);
            // A point of an edge is inside.
            if (rasterAbs(side) < 1e-9 && x >= rasterMin(a.x, b.x) && x <= rasterMax(a.x, b.x) &&
                y >= rasterMin(a.y, b.y) && y <= rasterMax(a.y, b.y))
                return true;
            if (a.y <= y && b.y > y && side > 0)
                ++winding;
            else if (a.y > y && b.y <= y && side < 0)
                --winding;
        }
    }
    return (rule == RASTER_ALTERNATE) ? (winding & 1) != 0 : winding != 0;
}
