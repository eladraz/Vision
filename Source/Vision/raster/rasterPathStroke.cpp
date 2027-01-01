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
 * rasterPathStroke.cpp
 *
 * The outline of a stroked path (see rasterPathStroke.h). The outline is built the way Chevron's
 * stroker built it: each polyline gives one closed polygon, made of its left side going forward
 * and its right side coming back, with the joins and caps between. All the pieces run the same
 * way round, so a mirrored transform turns them all over and the winding rule fills the same
 * pixels. A closed subpath gives two polygons, one for each side, which run opposite ways.
 *
 * The limits. The points of the outline are counted: a polyline which does not fit is drawn as
 * an open line up to its last vertex which fits, and nothing after it is drawn. The dash cuts of
 * one call are counted too: when they are used up, nothing more is drawn. A polygon with a point
 * which is not finite is not drawn.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterPathStroke.h"
#include "Vision/raster/internal/rasterMath.h"

namespace {

// Two points closer than this are one point, and a dash of this length or less is a dot.
const double SAME_POINT = 1e-9;

// Finite, found without a call: an infinity or a NaN gives NaN for x - x.
inline bool finitePoint(double x, double y) { return (x - x) == 0 && (y - y) == 0; }

inline cRasterPathPoint along(const cRasterPathPoint& p, double x, double y, double k)
{
    return cRasterPathPoint(p.x + x * k, p.y + y * k);
}

// Points of a polyline or a polygon, grown by doubling. Only the first count are used.
class cPointList
{
public:
    cPointList() : m_data(0), m_count(0), m_size(0) {}

    void clear() { m_count = 0; }
    void pop() { --m_count; }
    void resize(uint32 count) { m_count = count; }
    uint32 getCount() const { return m_count; }
    const cRasterPathPoint& operator[](uint32 i) const { return m_data[i]; }
    const cRasterPathPoint* data() const { return m_data; }

    void push(const cRasterPathPoint& p)
    {
        if (m_count == m_size)
            grow();
        m_data[m_count] = p;
        ++m_count;
    }

private:
    // Doubling, so that a long polyline copies its points a logarithmic number of times.
    void grow()
    {
        m_size = m_size < 32 ? 64 : 2 * m_size;
        m_points.changeSize(m_size);
        m_data = m_points.getBuffer();
    }

    cArray<cRasterPathPoint> m_points;
    cRasterPathPoint* m_data;
    uint32 m_count, m_size;
};

// The dash pattern as the stroker uses it: the first MAX_DASHES lengths, doubled when their
// number is odd, so that the pattern alternates drawn and skipped lengths. A length which is
// negative or not finite makes the pen solid, as does a pattern with no length above 0.
struct cDashPattern
{
    double lengths[2 * cRasterStroke::MAX_DASHES];
    uint32 count;        // 0 for a solid pen
    double total;        // the length of one period
    uint32 startIndex;   // the length which the pattern is in at the start of a subpath
    double startLeft;    // what is left of that length there

    void load(const cArray<double>& dash)
    {
        count = dash.getSize() < cRasterStroke::MAX_DASHES ? dash.getSize() : cRasterStroke::MAX_DASHES;
        for (uint32 i = 0; i < count; ++i)
            if (!rasterFinite(dash[i]) || dash[i] < 0)
            {
                count = 0;
                return;
            }
        for (uint32 i = 0; i < count; ++i)
            lengths[i] = dash[i];
        if (count & 1)
        {
            for (uint32 i = 0; i < count; ++i)
                lengths[count + i] = dash[i];
            count *= 2;
        }
        total = 0;
        for (uint32 i = 0; i < count; ++i)
            total += lengths[i];
        if (!rasterFinite(total) || !(total > 0))
            count = 0;
    }

    // Where the pattern stands at the start of a subpath: dashOffset into it, taken modulo the
    // period. An offset which is not a number is no offset.
    void start(double dashOffset)
    {
        double offset = rasterFinite(dashOffset) ? rasterFmod(dashOffset, total) : 0;
        if (offset < 0)
            offset += total;
        startIndex = 0;
        // With an offset of zero a zero length at the start is a dash of its own, so it stays.
        while (offset > 0 && offset >= lengths[startIndex])
        {
            offset -= lengths[startIndex];
            startIndex = (startIndex + 1) % count;
        }
        startLeft = lengths[startIndex] - offset;
    }
};

// Builds the outline of one path, polyline after polyline. Points are in user space; the
// polygons are given to cRasterPath with the device points, which are the transform of them.
class cStroker
{
public:
    cStroker(const cRasterStroke& pen, const cRasterMatrix& m, cRasterPath& out)
        : m_pen(pen), m_m(m), m_out(out), m_half(pen.width / 2), m_scale(m.scale()),
          m_budget(cRasterPath::MAX_POINTS - out.getPointCount()),
          m_cuts(cRasterPath::MAX_POINTS / 2), m_stop(false), m_bad(false), m_begin(0),
          m_ranges(0) {}

    // True once a limit is reached: the outline takes nothing more.
    bool stopped() const { return m_stop; }

    void polyline(const cPointList& points, bool closed)
    {
        if (m_stop)
            return;
        m_line.clear();
        for (uint32 i = 0; i < points.getCount(); ++i)
        {
            if (m_line.getCount() == 0)
            {
                m_line.push(points[i]);
                continue;
            }
            const cRasterPathPoint back = m_line[m_line.getCount() - 1];
            if (rasterAbs(points[i].x - back.x) > SAME_POINT ||
                rasterAbs(points[i].y - back.y) > SAME_POINT)
                m_line.push(points[i]);
        }
        if (closed && m_line.getCount() > 1)
        {
            const cRasterPathPoint first = m_line[0];
            const cRasterPathPoint back = m_line[m_line.getCount() - 1];
            if (rasterAbs(first.x - back.x) <= SAME_POINT && rasterAbs(first.y - back.y) <= SAME_POINT)
                m_line.pop();
        }
        const uint32 n = m_line.getCount();
        if (n < 2)
            return;
        const uint32 saved = m_budget;
        if (build(n, closed))
        {
            commit();
            return;
        }
        // Too many points: the longest open prefix which fits is drawn, and nothing after it.
        uint32 lo = 2, hi = n - 1;
        while (lo < hi)
        {
            const uint32 mid = lo + (hi - lo + 1) / 2;
            m_budget = saved;
            m_stop = false;
            if (build(mid, false))
                lo = mid;
            else
                hi = mid - 1;
        }
        m_budget = saved;
        m_stop = false;
        if (build(lo, false))
            commit();
        m_stop = true;
    }

    // Cuts a subpath into its dashes, each drawn as a polyline of its own, or as a dot.
    void dashes(const cPointList& points, bool closed, const cDashPattern& pattern)
    {
        m_dashed.clear();
        for (uint32 i = 0; i < points.getCount(); ++i)
            m_dashed.push(points[i]);
        if (closed && points.getCount() > 0)
            m_dashed.push(points[0]);
        if (m_dashed.getCount() < 2)
            return polyline(points, closed);
        const uint32 n = pattern.count;
        uint32 index = pattern.startIndex;
        double left = pattern.startLeft;
        m_run.clear();
        if (!(index & 1))
            m_run.push(m_dashed[0]);
        // The cuts of one subpath are limited: what follows the last cut is drawn as one piece.
        uint32 budget = cRasterStroke::MAX_CUTS;
        for (uint32 i = 0; i + 1 < m_dashed.getCount(); ++i)
        {
            const cRasterPathPoint a = m_dashed[i], b = m_dashed[i + 1];
            const double dx = b.x - a.x, dy = b.y - a.y;
            const double length = rasterSqrt(dx * dx + dy * dy);
            double at = 0;
            while (length - at > left && budget && !m_stop)
            {
                if (m_cuts == 0)
                {
                    // The cuts of the call are used up: nothing more is drawn.
                    m_stop = true;
                    break;
                }
                --budget;
                --m_cuts;
                at += left;
                const cRasterPathPoint cut = along(a, dx, dy, at / length);
                m_run.push(cut);
                if (!(index & 1))
                {
                    if (pattern.lengths[index] > SAME_POINT)
                        polyline(m_run, false);
                    else
                        dot(cut, dx / length, dy / length);
                }
                m_run.clear();
                index = (index + 1) % n;
                left = pattern.lengths[index];
                if (!(index & 1))
                    m_run.push(cut);
            }
            left -= length - at;
            if (!(index & 1))
                m_run.push(b);
        }
        if (!(index & 1))
            polyline(m_run, false);
    }

private:
    // A dash of no length shows its two caps, turned along the line. Butt caps add nothing.
    void dot(const cRasterPathPoint& at, double dx, double dy)
    {
        m_staged.clear();
        m_ranges = 0;
        begin();
        cap(along(at, dx, dy, -1), at);
        cap(along(at, dx, dy, 1), at);
        finish();
        if (!m_stop)
            commit();
        m_staged.clear();
        m_ranges = 0;
    }

    // Builds the polygons of the first k points of m_line, open or closed, into m_staged. Returns
    // false when the budget ran out; the polygons are then not to be drawn.
    bool build(uint32 k, bool closed)
    {
        m_staged.clear();
        m_ranges = 0;
        m_back.clear();
        for (uint32 i = k; i-- > 0;)
            m_back.push(m_line[i]);
        if (closed)
        {
            begin(); side(m_line, k, true); finish();
            begin(); side(m_back, k, true); finish();
        }
        else
        {
            begin();
            side(m_line, k, false);
            cap(m_line[k - 2], m_line[k - 1]);
            side(m_back, k, false);
            cap(m_line[1], m_line[0]);
            finish();
        }
        return !m_stop;
    }

    // Draws the polygons which build() left, in order.
    void commit()
    {
        for (uint32 r = 0; r < m_ranges; ++r)
            m_out.polygon(m_staged.data() + m_from[r], m_to[r] - m_from[r]);
    }

    // The points of a polygon go to m_staged, as device points, from m_begin on. A polygon with
    // a point which is not finite in device space is left out.
    void begin()
    {
        m_begin = m_staged.getCount();
        m_bad = false;
    }

    void emit(const cRasterPathPoint& p)
    {
        if (m_stop || m_bad)
            return;
        if (m_budget == 0)
        {
            m_stop = true;
            return;
        }
        --m_budget;
        double rx, ry;
        m_m.apply(p.x, p.y, rx, ry);
        if (!finitePoint(rx, ry))
        {
            m_bad = true;
            return;
        }
        m_staged.push(cRasterPathPoint(rx, ry));
    }

    void finish()
    {
        if (m_bad || m_staged.getCount() - m_begin < 2)
        {
            m_staged.resize(m_begin);
            return;
        }
        m_from[m_ranges] = m_begin;
        m_to[m_ranges] = m_staged.getCount();
        ++m_ranges;
    }

    static void unit(const cRasterPathPoint& a, const cRasterPathPoint& b, double& x, double& y)
    {
        x = b.x - a.x;
        y = b.y - a.y;
        const double length = rasterSqrt(x * x + y * y);
        x /= length;
        y /= length;
    }

    void arc(const cRasterPathPoint& centre, double from, double turn)
    {
        if (m_stop || m_bad)
            return;
        const uint32 count = cRasterPath::segments(m_half * m_scale, turn);
        for (uint32 i = 0; i <= count; ++i)
        {
            const double t = from + turn * i / count;
            double sn, cs;
            rasterSinCos(t, sn, cs);
            emit(along(centre, cs, sn, m_half));
        }
    }

    // One offset side of the first n points of a polyline, whose normal is (-dy, dx).
    void side(const cPointList& p, uint32 n, bool closed)
    {
        const uint32 lines = closed ? n : n - 1;
        // The direction of each line is found once. The join after a line needs the next one,
        // which is kept for the next line.
        double dx, dy, ex, ey;
        unit(p[0], p[1], ex, ey);
        for (uint32 i = 0; i < lines; ++i)
        {
            if (m_stop || m_bad)
                return;
            dx = ex;
            dy = ey;
            emit(along(p[i], -dy, dx, m_half));
            emit(along(p[(i + 1) % n], -dy, dx, m_half));
            if (i + 1 == lines && !closed)
                break;
            unit(p[(i + 1) % n], p[(i + 2) % n], ex, ey);
            join(p[(i + 1) % n], -dy, dx, -ey, ex, ex, ey);
        }
    }

    void join(const cRasterPathPoint& v, double ax, double ay, double bx, double by,
              double nextX, double nextY)
    {
        if (m_stop || m_bad)
            return;
        // Turning away from this side leaves a gap on it, which the join fills.
        const double away = ax * nextX + ay * nextY;
        if (away > 1e-12)
        {
            emit(v);
            return;
        }
        const double dot = ax * bx + ay * by;
        if (m_pen.join == RASTER_JOIN_ROUND)
        {
            const double from = rasterAtan2(ay, ax);
            double turn = rasterAtan2(by, bx) - from;
            while (turn > RASTER_PI)
                turn -= 2 * RASTER_PI;
            while (turn < -RASTER_PI)
                turn += 2 * RASTER_PI;
            // A reversal goes round the far end.
            if (dot < -0.999999)
                turn = -RASTER_PI;
            arc(v, from, turn);
        }
        else if (m_pen.join == RASTER_JOIN_MITER && 1 + dot > 1e-9 &&
                 rasterSqrt(2 / (1 + dot)) <= m_pen.miterLimit)
            emit(along(v, ax + bx, ay + by, m_half / (1 + dot)));
        // A bevel, or a miter over the limit, adds nothing: the two offsets are joined by a line.
    }

    // Closes the end of an open line which runs from 'before' to 'end'.
    void cap(const cRasterPathPoint& before, const cRasterPathPoint& end)
    {
        if (m_stop || m_bad)
            return;
        double dx, dy;
        unit(before, end, dx, dy);
        if (m_pen.cap == RASTER_CAP_ROUND)
            arc(end, rasterAtan2(dx, -dy), -RASTER_PI);
        else if (m_pen.cap == RASTER_CAP_SQUARE)
        {
            emit(along(along(end, -dy, dx, m_half), dx, dy, m_half));
            emit(along(along(end, dy, -dx, m_half), dx, dy, m_half));
        }
    }

    const cRasterStroke& m_pen;
    const cRasterMatrix& m_m;
    cRasterPath& m_out;
    double m_half;
    double m_scale;
    uint32 m_budget;   // points which may still be emitted
    uint32 m_cuts;     // dash cuts which may still be made
    bool m_stop;
    bool m_bad;

    cPointList m_line, m_back, m_staged, m_dashed, m_run;
    uint32 m_begin;        // where the polygon being built starts in m_staged
    uint32 m_from[2], m_to[2];   // the polygons which are to be drawn, in m_staged
    uint32 m_ranges;
};

} // namespace

void cRasterStroke::outline(const cRasterPath& path, const cRasterMatrix& m, cRasterPath& out) const
{
    // A pen which is not a positive number draws nothing, and so does a transform which collapses.
    if (!rasterFinite(width) || !(width > 0))
        return;
    cRasterMatrix inverse;
    if (!m.invert(inverse))
        return;
    cDashPattern pattern;
    pattern.load(dash);
    if (pattern.count)
        pattern.start(dashOffset);
    cStroker stroker(*this, m, out);
    cPointList user;
    for (uint32 s = 0; s < path.getSubpathCount() && !stroker.stopped(); ++s)
    {
        // The pen has its shape in user space: the points are taken back through the transform.
        const cRasterSubpath& sub = path.getSubpath(s);
        user.clear();
        for (uint32 i = 0; i < sub.count; ++i)
        {
            const cRasterPathPoint& p = path.getPoint(sub.first + i);
            cRasterPathPoint q;
            inverse.apply(p.x, p.y, q.x, q.y);
            user.push(q);
        }
        if (pattern.count == 0)
            stroker.polyline(user, sub.closed);
        else
            stroker.dashes(user, sub.closed, pattern);
    }
}
