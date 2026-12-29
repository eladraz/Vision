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
 * test_rasterPolygon.cpp
 *
 * Tests of cRasterPolygonCoverage: the coverage of unit squares at fractional
 * offsets, the fill rules, random triangles, clipping, degenerate input, use of the
 * mask by rasterComposite, and the time of a full-screen fill. The expected values
 * are computed here from the geometry, not from the rasterizer.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/os/os.h"
#include "xStl/stream/ioStream.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterPolygon.h"
#include "tests.h"

namespace {

// An A8 mask over its own byte buffer, filled with 'fill'.
class cPolyMask
{
public:
    cPolyMask(uint32 width, uint32 height, uint8 fill = 0) : m_width(width), m_height(height)
    {
        m_buf.changeSize(width * height, fill);
        m_image = cRasterCompImage::makeImage(m_buf.getBuffer(), width, height,
                                              (int32)width, RASTER_COMP_A8);
    }

    cRasterCompImage& image() { return m_image; }

    uint32 get(uint32 x, uint32 y) const { return m_buf[y * m_width + x]; }

    void set(uint32 x, uint32 y, uint8 v) { m_buf[y * m_width + x] = v; }

    uint64 sum() const
    {
        uint64 s = 0;
        for (uint32 i = 0; i < m_width * m_height; i++)
            s += m_buf[i];
        return s;
    }

private:
    uint32 m_width;
    uint32 m_height;
    cArray<uint8> m_buf;
    cRasterCompImage m_image;
};

// The 8-bit value of an analytic coverage c, as the rasterizer rounds it.
int32 expectedByte(double c)
{
    return (int32)(c * 255.0 + 0.5);
}

// The coverage of pixel (x, y) must be the analytic value, up to one level of rounding.
void checkCoverage(const cPolyMask& m, uint32 x, uint32 y, double c)
{
    int32 got = (int32)m.get(x, y);
    int32 want = expectedByte(c);
    TESTS_ASSERT(got >= want - 1 && got <= want + 1);
}

// Adds the four edges of an axis-aligned rectangle.
void addRect(cRasterPolygonCoverage& p, double l, double t, double r, double b)
{
    p.addEdge(l, t, r, t);
    p.addEdge(r, t, r, b);
    p.addEdge(r, b, l, b);
    p.addEdge(l, b, l, t);
}

// A pseudo-random generator (the LCG of the C library's rand), reproducible.
uint32 nextRandom(uint32& state)
{
    state = state * 1103515245u + 12345u;
    return (state >> 16) & 0x7FFF;
}

// The five edges of a pentagram centred on (16, 16) with outer radius 10: the points
// v0..v4 are the five tips, starting at the top and going clockwise, and the path
// visits them as v0, v2, v4, v1, v3 (every second tip). Coordinates are written out.
void addPentagram(cRasterPolygonCoverage& p)
{
    const double vx[5] = { 16.0, 25.5106, 21.8779, 10.1221, 6.4894 };
    const double vy[5] = { 6.0, 12.9098, 24.0902, 24.0902, 12.9098 };
    const int32 path[6] = { 0, 2, 4, 1, 3, 0 };
    for (int32 i = 0; i < 5; i++)
        p.addEdge(vx[path[i]], vy[path[i]], vx[path[i + 1]], vy[path[i + 1]]);
}

// Unit squares at fractional offsets: every pixel equals its analytic overlap.
void test_fractional_square()
{
    // [0.25, 2.5) x [0.5, 1.5) over a 4 x 3 mask.
    cPolyMask m(4, 3);
    cRasterPolygonCoverage p;
    p.reset(cRasterRect(0, 0, 4, 3));
    addRect(p, 0.25, 0.5, 2.5, 1.5);
    p.close();
    p.render(RASTER_WINDING, m.image());

    const double cx[4] = { 0.75, 1.0, 0.5, 0.0 };
    const double cy[3] = { 0.5, 0.5, 0.0 };
    uint64 covered = 0;
    for (uint32 y = 0; y < 3; y++)
        for (uint32 x = 0; x < 4; x++)
        {
            checkCoverage(m, x, y, cx[x] * cy[y]);
            covered += m.get(x, y);
        }
    // The coverage sums to the area 2.25 (in 8-bit levels, within the rounding of 12 pixels).
    double area = (double)covered / 255.0;
    TESTS_ASSERT(area > 2.25 - 12.0 / 255.0 && area < 2.25 + 12.0 / 255.0);

    // A square with both offsets fractional over a larger area: [1.3, 3.6) x [0.7, 2.2).
    cPolyMask n(5, 4);
    p.reset(cRasterRect(0, 0, 5, 4));
    addRect(p, 1.3, 0.7, 3.6, 2.2);
    p.close();
    p.render(RASTER_ALTERNATE, n.image());
    const double nx[5] = { 0.0, 0.7, 1.0, 0.6, 0.0 };
    const double ny[4] = { 0.3, 1.0, 0.2, 0.0 };
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 5; x++)
            checkCoverage(n, x, y, nx[x] * ny[y]);
}

// A pentagram: the centre has winding 2, so even-odd leaves it empty and non-zero fills it.
void test_star_fill_rules()
{
    cPolyMask nz(32, 32);
    cPolyMask eo(32, 32);
    cRasterPolygonCoverage p;

    p.reset(cRasterRect(0, 0, 32, 32));
    addPentagram(p);
    p.close();
    p.render(RASTER_WINDING, nz.image());

    p.reset(cRasterRect(0, 0, 32, 32));
    addPentagram(p);
    p.close();
    p.render(RASTER_ALTERNATE, eo.image());

    // The centre is inside the inner pentagon (winding 2): differs between the rules.
    TESTS_ASSERT(nz.get(15, 15) == 255 && nz.get(16, 16) == 255);
    TESTS_ASSERT(eo.get(15, 15) == 0 && eo.get(16, 16) == 0);
    // (15, 10) and (16, 10) lie inside the top point only (winding 1): filled by both rules.
    TESTS_ASSERT(nz.get(15, 10) == 255 && nz.get(16, 10) == 255);
    TESTS_ASSERT(eo.get(15, 10) == 255 && eo.get(16, 10) == 255);
    // Outside the star nothing is written.
    TESTS_ASSERT(nz.get(0, 0) == 0 && eo.get(31, 31) == 0);
    // Even-odd never covers more than non-zero.
    for (uint32 y = 0; y < 32; y++)
        for (uint32 x = 0; x < 32; x++)
            TESTS_ASSERT(eo.get(x, y) <= nz.get(x, y));
    TESTS_ASSERT(nz.sum() > eo.sum());
}

// Two identical squares: non-zero covers them (winding 2 counts as full), even-odd cancels them.
void test_double_contour()
{
    cPolyMask nz(4, 4);
    cPolyMask eo(4, 4);
    cRasterPolygonCoverage p;
    p.reset(cRasterRect(0, 0, 4, 4));
    addRect(p, 1.0, 1.0, 3.0, 3.0);
    addRect(p, 1.0, 1.0, 3.0, 3.0);
    p.close();
    p.render(RASTER_WINDING, nz.image());
    p.reset(cRasterRect(0, 0, 4, 4));
    addRect(p, 1.0, 1.0, 3.0, 3.0);
    addRect(p, 1.0, 1.0, 3.0, 3.0);
    p.close();
    p.render(RASTER_ALTERNATE, eo.image());
    TESTS_ASSERT(nz.get(1, 1) == 255 && nz.get(2, 2) == 255 && nz.get(0, 0) == 0);
    TESTS_ASSERT(eo.sum() == 0);
}

// Random triangles (seeded LCG): each one's coverage sums to its analytic area.
void test_random_triangles()
{
    const uint32 size = 48;
    cPolyMask m(size, size);
    cPolyMask zero(size, size);
    cRasterPolygonCoverage p;
    uint32 state = 2026;
    for (uint32 i = 0; i < 10000; i++)
    {
        double x[3], y[3];
        for (uint32 k = 0; k < 3; k++)
        {
            x[k] = 2.0 + 42.0 * (double)nextRandom(state) / 32768.0;
            y[k] = 2.0 + 42.0 * (double)nextRandom(state) / 32768.0;
        }
        double area2 = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (area2 < 0)
            area2 = -area2;
        const double area = area2 / 2.0;

        // The pixels of the bounding box are the ones that can be touched.
        double minX = x[0], maxX = x[0], minY = y[0], maxY = y[0];
        for (uint32 k = 1; k < 3; k++)
        {
            if (x[k] < minX) minX = x[k];
            if (x[k] > maxX) maxX = x[k];
            if (y[k] < minY) minY = y[k];
            if (y[k] > maxY) maxY = y[k];
        }
        const double touched = ((double)((int32)maxX + 1) - (double)(int32)minX) *
                               ((double)((int32)maxY + 1) - (double)(int32)minY);

        p.reset(cRasterRect(0, 0, size, size));
        p.addEdge(x[0], y[0], x[1], y[1]);
        p.addEdge(x[1], y[1], x[2], y[2]);
        p.addEdge(x[2], y[2], x[0], y[0]);
        p.close();
        p.render(RASTER_WINDING, m.image());

        const double covered = (double)m.sum() / 255.0;
        TESTS_ASSERT(covered > area - touched / 255.0 && covered < area + touched / 255.0);
    }
    cout << "rasterPolygon: 10000 random triangles checked" << endl;
}

// Clipping: edges and pixels outside the clip are handled.
void test_clipping()
{
    // A square over the mask edges: the clip is (0, 0, 4, 4) of a 6 x 6 mask.
    // Pixels outside the clip keep their sentinel value.
    cPolyMask m(6, 6, 77);
    cRasterPolygonCoverage p;
    p.reset(cRasterRect(0, 0, 4, 4));
    addRect(p, -3.5, -2.0, 5.25, 2.5);
    p.close();
    p.render(RASTER_WINDING, m.image());
    for (uint32 y = 0; y < 6; y++)
        for (uint32 x = 0; x < 6; x++)
        {
            if (x >= 4 || y >= 4)
            {
                TESTS_ASSERT(m.get(x, y) == 77);
                continue;
            }
            double cy = (y < 2) ? 1.0 : (y == 2 ? 0.5 : 0.0);
            checkCoverage(m, x, y, cy);
        }

    // A triangle with a vertex far left of the clip: its part right of x = 0 is the
    // region 0 <= x <= 2, 0 <= y <= 4, and the edge that leaves the clip on the left
    // must still count (the region has full height in columns 0 and 1).
    cPolyMask t(4, 4);
    p.reset(cRasterRect(0, 0, 4, 4));
    p.addEdge(-4.0, 0.0, 2.0, 0.0);
    p.addEdge(2.0, 0.0, 2.0, 6.0);
    p.addEdge(2.0, 6.0, -4.0, 0.0);
    p.close();
    p.render(RASTER_WINDING, t.image());
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 4; x++)
            checkCoverage(t, x, y, x < 2 ? 1.0 : 0.0);

    // A clip that is the whole mask gives the same result as a clip of the mask size.
    cPolyMask w(4, 4);
    p.reset(cRasterRect(-10, -10, 10, 10));
    p.addEdge(-4.0, 0.0, 2.0, 0.0);
    p.addEdge(2.0, 0.0, 2.0, 6.0);
    p.addEdge(2.0, 6.0, -4.0, 0.0);
    p.close();
    p.render(RASTER_WINDING, w.image());
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 4; x++)
            TESTS_ASSERT(w.get(x, y) == t.get(x, y));
}

// Degenerate input draws nothing: no edges, an empty clip, collinear and non-finite edges.
void test_degenerate()
{
    cPolyMask m(4, 4);
    cRasterPolygonCoverage p;
    p.reset(cRasterRect(0, 0, 4, 4));
    p.close();
    p.render(RASTER_WINDING, m.image());
    TESTS_ASSERT(m.sum() == 0);

    p.reset(cRasterRect(0, 0, 0, 0));
    addRect(p, 0.0, 0.0, 3.0, 3.0);
    p.close();
    p.render(RASTER_ALTERNATE, m.image());
    TESTS_ASSERT(m.sum() == 0);

    // Collinear points: a zero-area outline.
    p.reset(cRasterRect(0, 0, 4, 4));
    p.addEdge(0.0, 0.0, 3.0, 3.0);
    p.addEdge(3.0, 3.0, 0.0, 0.0);
    p.addEdge(0.0, 0.0, 1.0, 2.0);
    p.addEdge(1.0, 2.0, 0.0, 0.0);
    p.close();
    p.render(RASTER_WINDING, m.image());
    TESTS_ASSERT(m.sum() == 0);

    // NaN and infinite coordinates are ignored.
    // (computed at run time: MSVC rejects a constant division by zero)
    volatile double zero = 0.0;
    const double nan = zero / zero;
    const double inf = 1.0 / zero;
    p.reset(cRasterRect(0, 0, 4, 4));
    p.addEdge(nan, 0.0, 3.0, 3.0);
    p.addEdge(3.0, 3.0, inf, 0.0);
    p.addEdge(inf, 0.0, 0.0, 3.0);
    p.close();
    p.render(RASTER_WINDING, m.image());
    TESTS_ASSERT(m.sum() == 0);
    TESTS_ASSERT(p.getBounds().isEmpty());

    // The output is an 8-bit A8 mask only.
    cArray<uint8> bytes;
    bytes.changeSize(4, (uint8)0);
    cRasterCompImage solid = cRasterCompImage::makeSolid(0xFF000000);
    TESTS_EXCEPTION(p.render(RASTER_WINDING, solid));
    cRasterCompImage a1 = cRasterCompImage::makeImage(bytes.getBuffer(), 4, 1, 4, RASTER_COMP_A1);
    TESTS_EXCEPTION(p.render(RASTER_WINDING, a1));
}

// The mask feeds rasterComposite: Over with an opaque source gives destination alpha = coverage.
void test_composite()
{
    cPolyMask m(4, 3);
    cRasterPolygonCoverage p;
    p.reset(cRasterRect(0, 0, 4, 3));
    addRect(p, 0.25, 0.5, 2.5, 1.5);
    p.close();
    p.render(RASTER_WINDING, m.image());

    cArray<uint8> dstBytes;
    dstBytes.changeSize(4 * 3 * 4, (uint8)0);
    cRasterCompImage dst = cRasterCompImage::makeImage(dstBytes.getBuffer(), 4, 3, 4 * 4,
                                                       RASTER_COMP_A8R8G8B8);
    rasterComposite(RASTER_PICT_OVER, cRasterCompImage::makeSolid(0xFF00FF00), 0, 0,
                    &m.image(), 0, 0, dst, 0, 0, 4, 3);
    for (uint32 y = 0; y < 3; y++)
        for (uint32 x = 0; x < 4; x++)
        {
            // The alpha byte of pixel (x, y) is the mask value, over a transparent destination.
            int32 alpha = (int32)dstBytes[(y * 4 + x) * 4 + 3];
            int32 want = (int32)m.get(x, y);
            TESTS_ASSERT(alpha >= want - 1 && alpha <= want + 1);
        }
}

// A full-screen polygon fill of 1024 x 768 is bounded in time (the bound applies to optimized builds).
void test_fullscreen_timing()
{
    const uint32 w = 1024;
    const uint32 h = 768;
    cPolyMask m(w, h);
    cRasterPolygonCoverage p;
    p.reset(cRasterRect(0, 0, (int32)w, (int32)h));
    addRect(p, 0.25, 0.25, (double)w - 0.25, (double)h - 0.25);

    uint64 start = cOS::getMonotonicNanoseconds();
    p.close();
    p.render(RASTER_WINDING, m.image());
    uint64 elapsed = cOS::getMonotonicNanoseconds() - start;
    uint64 ms = elapsed / 1000000;
    cout << "rasterPolygon: 1024x768 full-screen fill took " << (uint32)ms << " ms" << endl;

    checkCoverage(m, 0, 0, 0.75 * 0.75);
    TESTS_ASSERT(m.get(w / 2, h / 2) == 255);
    checkCoverage(m, w - 1, h - 1, 0.75 * 0.75);
#ifndef _DEBUG
    // Only optimized builds are held to the time bound.
    TESTS_ASSERT(ms < 100);
#endif
}

} // namespace

class cTestRasterPolygon : public cTestObject
{
public:
    virtual void test()
    {
        test_fractional_square();
        test_star_fill_rules();
        test_double_contour();
        test_random_triangles();
        test_clipping();
        test_degenerate();
        test_composite();
        test_fullscreen_timing();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterPolygon g_globalTestRasterPolygon;
