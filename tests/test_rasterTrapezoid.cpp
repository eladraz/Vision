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
 * test_rasterTrapezoid.cpp
 *
 * Tests of the RENDER trapezoid and triangle coverage rasterizer. The table
 * values are our own output, and they were checked against the reference AddTraps output
 * (the reference's rasterizer) when the model was calibrated: the 45-degree triangle table,
 * the half-pixel values, the saturation sums and the A1 rows are exact there.
 *
 * Coverage:
 *  - whole-pixel boxes give 0xFF inside and 0 outside, with an origin offset;
 *  - half-pixel edges give the partial values 120 (left edge at 1.5) and 135 (right
 *    edge at 5.5), 255 between them;
 *  - a 45-degree triangle, row by row (the diagonal is 128);
 *  - degenerate shapes (zero height, zero width, crossed edges, collinear and
 *    horizontal triangles) add nothing;
 *  - AddTraps saturation (195 = 135 + 60, then 255);
 *  - A1 masks: the row-centre sample rule, OR-ed bits;
 *  - triangle strips and fans equal the explicit triangle list;
 *  - rasterCompositeTrapezoids (mask = coverage, Over onto a zero destination, and
 *    the source offset of RENDER's Trapezoids);
 *  - the time of 1000 random trapezoids in a 64 x 64 mask (reported, not asserted).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterTrapezoid.h"
#include "Vision/raster/internal/rasterFastMath.h"
#include "testUtils.h"
#include "tests.h"

namespace {

const int32 ONE = 65536;

// A mask of format A8 or A1 over its own byte buffer.
class cTrapMask
{
public:
    cTrapMask(RasterCompFormat format, uint32 width, uint32 height) :
        m_format(format), m_width(width), m_height(height)
    {
        m_stride = (format == RASTER_COMP_A1) ? (width + 7) / 8 : width;
        m_buf.changeSize(m_stride * height, (uint8)0);
        m_image = cRasterCompImage::makeImage(m_buf.getBuffer(), width, height,
                                              (int32)m_stride, format);
    }

    cRasterCompImage& image() { return m_image; }

    // The coverage of pixel (x, y): the byte for A8, 0xFF or 0x00 for A1.
    uint32 get(uint32 x, uint32 y) const
    {
        if (m_format == RASTER_COMP_A1)
            return ((m_buf[y * m_stride + (x >> 3)] >> (x & 7)) & 1) ? 0xFF : 0x00;
        return m_buf[y * m_stride + x];
    }

    // Compares the whole mask with 'expected' (width * height values, row by row).
    bool equals(const uint32* expected) const
    {
        for (uint32 y = 0; y < m_height; y++)
            for (uint32 x = 0; x < m_width; x++)
                if (get(x, y) != expected[y * m_width + x])
                    return false;
        return true;
    }

    bool sameAs(const cTrapMask& other) const
    {
        if (m_stride != other.m_stride || m_height != other.m_height)
            return false;
        for (uint32 i = 0; i < m_stride * m_height; i++)
            if (m_buf[i] != other.m_buf[i])
                return false;
        return true;
    }

private:
    RasterCompFormat m_format;
    uint32 m_width;
    uint32 m_height;
    uint32 m_stride;
    cArray<uint8> m_buf;
    cRasterCompImage m_image;
};

// A trapezoid whose edges run from (lxt, top) to (lxb, bottom) and (rxt, top) to
// (rxb, bottom). All values are 16.16.
cRasterFixedTrapezoid makeTrap(int32 top, int32 bottom, int32 lxt, int32 lxb, int32 rxt, int32 rxb)
{
    cRasterFixedTrapezoid t;
    t.top = top;
    t.bottom = bottom;
    t.left = cRasterFixedLine(cRasterFixedPoint(lxt, top), cRasterFixedPoint(lxb, bottom));
    t.right = cRasterFixedLine(cRasterFixedPoint(rxt, top), cRasterFixedPoint(rxb, bottom));
    return t;
}

// A pseudo-random generator (the LCG of the C library's rand), reproducible.
uint32 nextRandom(uint32& state)
{
    state = state * 1103515245u + 12345u;
    return (state >> 16) & 0x7FFF;
}

// A 16.16 value in [lo, hi) pixels with a random fraction.
int32 randomFixed(uint32& state, int32 lo, int32 hi)
{
    const uint32 span = (uint32)(hi - lo) * ONE;
    const uint32 r = (nextRandom(state) << 15 | nextRandom(state)) % span;
    return (int32)(lo * ONE + (int32)r);
}

void test_full_pixels()
{
    // A box of whole pixels: 0xFF inside, 0 outside.
    cTrapMask m(RASTER_COMP_A8, 8, 8);
    cRasterFixedTrapezoid box = makeTrap(0, 4 * ONE, 0, 0, 4 * ONE, 4 * ONE);
    rasterAddTrapezoids(m.image(), 0, 0, &box, 1);
    uint32 want[64];
    for (uint32 y = 0; y < 8; y++)
        for (uint32 x = 0; x < 8; x++)
            want[y * 8 + x] = (x < 4 && y < 4) ? 0xFF : 0;
    TESTS_ASSERT(m.equals(want));

    // The origin offset (2, 1) moves the box to columns 2..5 and rows 1..4.
    cTrapMask o(RASTER_COMP_A8, 8, 8);
    rasterAddTrapezoids(o.image(), 2, 1, &box, 1);
    for (uint32 y = 0; y < 8; y++)
        for (uint32 x = 0; x < 8; x++)
            want[y * 8 + x] = (x >= 2 && x < 6 && y >= 1 && y < 5) ? 0xFF : 0;
    TESTS_ASSERT(o.equals(want));
}

void test_half_pixels()
{
    // Left edge at 1.5 (column 1 gets 15 * 8 = 120), right edge at 5.5 (column 5
    // gets 15 * 9 = 135), whole pixels between them, rows 0 and 1 only.
    cTrapMask m(RASTER_COMP_A8, 8, 8);
    cRasterFixedTrapezoid t = makeTrap(0, 2 * ONE, 98304, 98304, 360448, 360448);
    rasterAddTrapezoids(m.image(), 0, 0, &t, 1);
    const uint32 row[8] = { 0, 120, 255, 255, 255, 135, 0, 0 };
    uint32 want[64];
    for (uint32 y = 0; y < 8; y++)
        for (uint32 x = 0; x < 8; x++)
            want[y * 8 + x] = (y < 2) ? row[x] : 0;
    TESTS_ASSERT(m.equals(want));
}

void test_triangle_table()
{
    // The 45-degree triangle (0,0), (6,6), (0,6): row r has 255 in the columns left
    // of the diagonal and 128 on it (values from the reference output).
    static const uint32 table[64] = {
        128,   0,   0,   0,   0,   0,   0,   0,
        255, 128,   0,   0,   0,   0,   0,   0,
        255, 255, 128,   0,   0,   0,   0,   0,
        255, 255, 255, 128,   0,   0,   0,   0,
        255, 255, 255, 255, 128,   0,   0,   0,
        255, 255, 255, 255, 255, 128,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0,
          0,   0,   0,   0,   0,   0,   0,   0
    };
    cTrapMask m(RASTER_COMP_A8, 8, 8);
    cRasterFixedTriangle tri(cRasterFixedPoint(0, 0), cRasterFixedPoint(6 * ONE, 6 * ONE),
                             cRasterFixedPoint(0, 6 * ONE));
    rasterAddTriangles(m.image(), 0, 0, &tri, 1);
    TESTS_ASSERT(m.equals(table));

    // The split of the same triangle: one upper trapezoid, nothing below the middle vertex.
    cRasterFixedTrapezoid parts[2];
    TESTS_ASSERT(rasterTriangleToTrapezoids(tri, parts) == 1);
    TESTS_ASSERT(parts[0].top == 0 && parts[0].bottom == 6 * ONE);
}

void test_degenerate()
{
    uint32 zero[64] = { 0 };
    cRasterFixedTrapezoid list[3];
    list[0] = makeTrap(2 * ONE, 2 * ONE, 0, 0, 4 * ONE, 4 * ONE);           // zero height
    list[1] = makeTrap(0, 4 * ONE, 2 * ONE, 2 * ONE, 2 * ONE, 2 * ONE);      // zero width
    list[2] = makeTrap(0, 4 * ONE, 4 * ONE, 4 * ONE, 1 * ONE, 1 * ONE);      // crossed edges
    cTrapMask n(RASTER_COMP_A8, 8, 8);
    rasterAddTrapezoids(n.image(), 0, 0, list, 3);
    TESTS_ASSERT(n.equals(zero));
    cTrapMask a1(RASTER_COMP_A1, 8, 8);
    rasterAddTrapezoids(a1.image(), 0, 0, list, 3);
    TESTS_ASSERT(a1.equals(zero));

    // Collinear and horizontal triangles add nothing.
    cTrapMask t(RASTER_COMP_A8, 8, 8);
    cRasterFixedTriangle flat[2] = {
        cRasterFixedTriangle(cRasterFixedPoint(0, 0), cRasterFixedPoint(2 * ONE, 2 * ONE),
                             cRasterFixedPoint(4 * ONE, 4 * ONE)),
        cRasterFixedTriangle(cRasterFixedPoint(0, 0), cRasterFixedPoint(4 * ONE, 0),
                             cRasterFixedPoint(2 * ONE, 0)) };
    rasterAddTriangles(t.image(), 0, 0, flat, 2);
    TESTS_ASSERT(t.equals(zero));
    cRasterFixedTrapezoid parts[2];
    TESTS_ASSERT(rasterTriangleToTrapezoids(flat[0], parts) == 0);
}

void test_saturation()
{
    // A: right edge at 0.5 (135 per row), B: right edge at 0.25 (60 per row). The
    // sum 195 is not saturated; a full pixel added on top saturates to 255.
    cTrapMask m(RASTER_COMP_A8, 4, 2);
    cRasterFixedTrapezoid a = makeTrap(0, 2 * ONE, 0, 0, 32768, 32768);
    cRasterFixedTrapezoid b = makeTrap(0, 2 * ONE, 0, 0, 16384, 16384);
    cRasterFixedTrapezoid c = makeTrap(0, 2 * ONE, 0, 0, ONE, ONE);
    rasterAddTrapezoids(m.image(), 0, 0, &a, 1);
    TESTS_ASSERT((m.get(0, 0) == 135) && (m.get(0, 1) == 135) && (m.get(1, 0) == 0));
    rasterAddTrapezoids(m.image(), 0, 0, &b, 1);
    TESTS_ASSERT((m.get(0, 0) == 195) && (m.get(0, 1) == 195));
    rasterAddTrapezoids(m.image(), 0, 0, &c, 1);
    TESTS_ASSERT((m.get(0, 0) == 255) && (m.get(0, 1) == 255) && (m.get(1, 1) == 0));

    // One call with a list gives the same sums.
    cTrapMask l(RASTER_COMP_A8, 4, 2);
    cRasterFixedTrapezoid list[3] = { a, b, c };
    rasterAddTrapezoids(l.image(), 0, 0, list, 3);
    TESTS_ASSERT((l.get(0, 0) == 255) && (l.get(0, 1) == 255) && (l.get(1, 0) == 0));
}

void test_a1()
{
    // Rows 0 and 1. The left edge at 1.25 and the right edge at 3.75 contain the
    // centres 1.5, 2.5 and 3.5; a second trapezoid sets the centre 4.5 (OR).
    cTrapMask m(RASTER_COMP_A1, 8, 8);
    cRasterFixedTrapezoid t1 = makeTrap(0, 2 * ONE, 81920, 81920, 245760, 245760);
    cRasterFixedTrapezoid t2 = makeTrap(0, 2 * ONE, 278528, 278528, 344064, 344064);
    rasterAddTrapezoids(m.image(), 0, 0, &t1, 1);
    rasterAddTrapezoids(m.image(), 0, 0, &t2, 1);
    const uint32 row[8] = { 0, 255, 255, 255, 255, 0, 0, 0 };
    uint32 want[64] = { 0 };
    for (uint32 y = 0; y < 2; y++)
        for (uint32 x = 0; x < 8; x++)
            want[y * 8 + x] = row[x];
    TESTS_ASSERT(m.equals(want));

    // A shape with 40% coverage in each of two pixels sets neither bit: the sample
    // is the row centre, and the pixel centres 0.5 and 1.5 are outside [0.6, 1.4).
    cTrapMask s(RASTER_COMP_A1, 8, 2);
    cRasterFixedTrapezoid thin = makeTrap(0, 2 * ONE, 39322, 39322, 91750, 91750);
    rasterAddTrapezoids(s.image(), 0, 0, &thin, 1);
    uint32 zero[16] = { 0 };
    TESTS_ASSERT(s.equals(zero));
}

// A triangle is rasterized as its split trapezoids: rasterAddTriangles equals
// rasterTriangleToTrapezoids followed by rasterAddTrapezoids, for triangles whose middle
// vertex lies on either side, with fractional coordinates, and for every vertex order.
void test_triangle_split()
{
    const cRasterFixedPoint cases[2][3] = {
        // middle vertex (by y) on the right of the long edge
        { cRasterFixedPoint(ONE / 4, ONE / 2), cRasterFixedPoint(13 * ONE / 2, 13 * ONE / 4),
          cRasterFixedPoint(7 * ONE / 4, 7 * ONE) },
        // middle vertex on the left of the long edge
        { cRasterFixedPoint(7 * ONE, ONE), cRasterFixedPoint(ONE / 2, 9 * ONE / 2),
          cRasterFixedPoint(3 * ONE, 27 * ONE / 4) } };

    for (uint32 k = 0; k < 2; k++)
    {
        const cRasterFixedPoint* p = cases[k];
        cRasterFixedTriangle tri(p[0], p[1], p[2]);
        cTrapMask direct(RASTER_COMP_A8, 10, 10);
        rasterAddTriangles(direct.image(), 0, 0, &tri, 1);

        cRasterFixedTrapezoid parts[2];
        uint32 n = rasterTriangleToTrapezoids(tri, parts);
        TESTS_ASSERT(n == 2);
        cTrapMask split(RASTER_COMP_A8, 10, 10);
        rasterAddTrapezoids(split.image(), 0, 0, parts, n);
        TESTS_ASSERT(direct.sameAs(split));

        // The vertex order does not change the coverage.
        cRasterFixedTriangle orders[5] = {
            cRasterFixedTriangle(p[1], p[2], p[0]), cRasterFixedTriangle(p[2], p[0], p[1]),
            cRasterFixedTriangle(p[0], p[2], p[1]), cRasterFixedTriangle(p[2], p[1], p[0]),
            cRasterFixedTriangle(p[1], p[0], p[2]) };
        for (uint32 o = 0; o < 5; o++)
        {
            cTrapMask again(RASTER_COMP_A8, 10, 10);
            rasterAddTriangles(again.image(), 0, 0, &orders[o], 1);
            TESTS_ASSERT(again.sameAs(direct));
        }
    }
}

void test_strip_fan()
{
    // Five points; the strip and the fan are compared with the explicit triangles.
    const cRasterFixedPoint p[5] = {
        cRasterFixedPoint(0, 0), cRasterFixedPoint(6 * ONE, ONE),
        cRasterFixedPoint(ONE, 5 * ONE), cRasterFixedPoint(7 * ONE, 6 * ONE),
        cRasterFixedPoint(2 * ONE, 7 * ONE) };

    cTrapMask strip(RASTER_COMP_A8, 8, 8);
    rasterAddTriStrip(strip.image(), 0, 0, p, 5);
    cRasterFixedTriangle sl[3] = {
        cRasterFixedTriangle(p[0], p[1], p[2]),
        cRasterFixedTriangle(p[1], p[2], p[3]),
        cRasterFixedTriangle(p[2], p[3], p[4]) };
    cTrapMask strip2(RASTER_COMP_A8, 8, 8);
    rasterAddTriangles(strip2.image(), 0, 0, sl, 3);
    TESTS_ASSERT(strip.sameAs(strip2));

    cTrapMask fan(RASTER_COMP_A8, 8, 8);
    rasterAddTriFan(fan.image(), 0, 0, p, 5);
    cRasterFixedTriangle fl[3] = {
        cRasterFixedTriangle(p[0], p[1], p[2]),
        cRasterFixedTriangle(p[0], p[2], p[3]),
        cRasterFixedTriangle(p[0], p[3], p[4]) };
    cTrapMask fan2(RASTER_COMP_A8, 8, 8);
    rasterAddTriangles(fan2.image(), 0, 0, fl, 3);
    TESTS_ASSERT(fan.sameAs(fan2));

    // Fewer than three points add nothing.
    cTrapMask few(RASTER_COMP_A8, 8, 8);
    rasterAddTriStrip(few.image(), 0, 0, p, 2);
    rasterAddTriFan(few.image(), 0, 0, p, 2);
    uint32 zero[64] = { 0 };
    TESTS_ASSERT(few.equals(zero));
}

void test_composite()
{
    // Over a zero A8R8G8B8 destination, with a white solid source: the alpha of each
    // destination pixel is the coverage of the trapezoid.
    uint32 bits[8 * 8];
    for (uint32 i = 0; i < 64; i++)
        bits[i] = 0;
    cRasterCompImage dst = cRasterCompImage::makeImage((uint8*)bits, 8, 8, 32,
                                                       RASTER_COMP_A8R8G8B8);
    cRasterCompImage src = cRasterCompImage::makeSolid(0xFFFFFFFF);
    cRasterFixedTrapezoid t = makeTrap(0, 2 * ONE, 98304, 98304, 360448, 360448);
    rasterCompositeTrapezoids(RASTER_PICT_OVER, src, 0, 0, dst, RASTER_COMP_A8, &t, 1);
    const uint32 row[8] = { 0, 120, 255, 255, 255, 135, 0, 0 };
    for (uint32 y = 0; y < 8; y++)
        for (uint32 x = 0; x < 8; x++)
        {
            const uint32 alpha = (bits[y * 8 + x] >> 24) & 0xFF;
            TESTS_ASSERT(alpha == ((y < 2) ? row[x] : 0));
        }

    // An A1 mask gives 0x00 or 0xFF alpha at the row-centre rule.
    uint32 bits1[8 * 8];
    for (uint32 i = 0; i < 64; i++)
        bits1[i] = 0;
    cRasterCompImage dst1 = cRasterCompImage::makeImage((uint8*)bits1, 8, 8, 32,
                                                        RASTER_COMP_A8R8G8B8);
    rasterCompositeTrapezoids(RASTER_PICT_OVER, src, 0, 0, dst1, RASTER_COMP_A1, &t, 1);
    for (uint32 x = 0; x < 8; x++)
    {
        const uint32 alpha = (bits1[x] >> 24) & 0xFF;
        const uint32 want = (x >= 1 && x <= 4) ? 0xFF : 0;
        TESTS_ASSERT(alpha == want);
    }
}

void test_composite_source_offset()
{
    // SRC through a whole-pixel box at x 2..4, y 1..3. The source pixel of destination
    // (x, y) is (x - 2 + srcX, y - 1 + srcY), so with srcX = srcY = 0 the box shows the
    // top-left 3 x 3 source pixels.
    uint32 sbits[16];
    for (uint32 i = 0; i < 16; i++)
        sbits[i] = 0xFF000000u | i;
    cRasterCompImage src = cRasterCompImage::makeImage((uint8*)sbits, 4, 4, 16,
                                                       RASTER_COMP_A8R8G8B8);
    uint32 dbits[8 * 8];
    for (uint32 i = 0; i < 64; i++)
        dbits[i] = 0;
    cRasterCompImage dst = cRasterCompImage::makeImage((uint8*)dbits, 8, 8, 32,
                                                       RASTER_COMP_A8R8G8B8);
    cRasterFixedTrapezoid box = makeTrap(ONE, 4 * ONE, 2 * ONE, 2 * ONE, 5 * ONE, 5 * ONE);
    rasterCompositeTrapezoids(RASTER_PICT_SRC, src, 0, 0, dst, RASTER_COMP_A8, &box, 1);
    for (uint32 y = 0; y < 3; y++)
        for (uint32 x = 0; x < 3; x++)
            TESTS_ASSERT(dbits[(y + 1) * 8 + (x + 2)] == sbits[y * 4 + x]);
    TESTS_ASSERT(dbits[0] == 0 && dbits[7 * 8 + 7] == 0 && dbits[1 * 8 + 5] == 0);
}

void test_timing()
{
    // 1000 random trapezoids, 64 x 64 each, into one 64 x 64 A8 mask.
    cTrapMask m(RASTER_COMP_A8, 64, 64);
    cArray<cRasterFixedTrapezoid> traps;
    traps.changeSize(1000);
    uint32 state = 12345;
    for (uint32 i = 0; i < 1000; i++)
    {
        const int32 top = randomFixed(state, -8, 72);
        const int32 bottom = top + randomFixed(state, 1, 40);
        const int32 lxt = randomFixed(state, -8, 72);
        const int32 lxb = randomFixed(state, -8, 72);
        const int32 rxt = lxt + randomFixed(state, 0, 40);
        const int32 rxb = lxb + randomFixed(state, 0, 40);
        traps[i] = makeTrap(top, bottom, lxt, lxb, rxt, rxb);
    }
    uint64 start = cOS::getMonotonicNanoseconds();
    rasterAddTrapezoids(m.image(), 0, 0, &traps[0], 1000);
    uint64 elapsed = cOS::getMonotonicNanoseconds() - start;
    uint32 sum = 0;
    for (uint32 y = 0; y < 64; y++)
        for (uint32 x = 0; x < 64; x++)
            sum += m.get(x, y);
    cout << "rasterTrapezoid: 1000 random trapezoids 64x64 took " << (uint32)(elapsed / 1000000)
         << " ms (coverage sum " << sum << ")" << endl;
    TESTS_ASSERT(sum > 0);
}

} // namespace

// A rotated square whose corners sit on 0.793 and 13.207 (three sloped trapezoids). The coverage values are what the
// reference rasteriser's edge walk (an error term per sample row) gives; an exact evaluation of the edge at each sample
// row differs by two levels in the two corner pixels.
void test_edge_walk()
{
    const int32 a = 51968, b = 144640, c = 772864, d = 865536;
    cRasterFixedTrapezoid t[3];
    t[0].top = a;
    t[0].bottom = b;
    t[0].left = cRasterFixedLine(cRasterFixedPoint(b, a), cRasterFixedPoint(a, b));
    t[0].right = cRasterFixedLine(cRasterFixedPoint(b, a), cRasterFixedPoint(d, c));
    t[1].top = b;
    t[1].bottom = c;
    t[1].left = cRasterFixedLine(cRasterFixedPoint(a, b), cRasterFixedPoint(c, d));
    t[1].right = cRasterFixedLine(cRasterFixedPoint(b, a), cRasterFixedPoint(d, c));
    t[2].top = c;
    t[2].bottom = d;
    t[2].left = cRasterFixedLine(cRasterFixedPoint(a, b), cRasterFixedPoint(c, d));
    t[2].right = cRasterFixedLine(cRasterFixedPoint(d, c), cRasterFixedPoint(c, d));
    cTrapMask m(RASTER_COMP_A8, 14, 14);
    rasterAddTrapezoids(m.image(), 0, 0, t, 3);
    uint32 want[14 * 14];
    for (uint32 i = 0; i < 14 * 14; i++)
        want[i] = 0;
    for (uint32 y = 0; y < 14; y++)
    {
        for (uint32 x = 0; x < 14; x++)
        {
            int32 dd = (int32)x - (int32)y;
            uint32 v = 0;
            if (dd == 0)
                v = 255;
            else if (dd == 1 || dd == -1)
                v = 212;
            else if (dd == 2 || dd == -2)
                v = 21;
            want[y * 14 + x] = v;
        }
    }
    // The ends of the diagonal and the corner pixels next to them.
    want[0 * 14 + 0] = 0;
    want[0 * 14 + 1] = 0;
    want[0 * 14 + 2] = 9;
    want[1 * 14 + 0] = 0;
    want[1 * 14 + 1] = 127;
    want[2 * 14 + 0] = 12;
    want[2 * 14 + 2] = 255;
    want[3 * 14 + 12] = 0;
    want[11 * 14 + 13] = 12;
    want[12 * 14 + 12] = 128;
    want[12 * 14 + 13] = 0;
    want[13 * 14 + 11] = 9;
    want[13 * 14 + 12] = 0;
    want[13 * 14 + 13] = 0;
    TESTS_ASSERT(m.equals(want));
}

// A trapezoid whose left line starts below its top: the line's first point is at y = 6 and the trapezoid's top at
// y = 4, so the edge is extrapolated up to the first sample rows (the negative step of the edge walk). Top 4,
// bottom 20, left (10, 6) - (14, 30), right (18, 4) - (18, 20). The expected coverage is that of pixman 0.40's
// pixman_rasterize_trapezoid for the same trapezoid. Per row 4..19: the left pixel and its coverage; the pixels
// after it up to 17 are full, the others are empty.
void test_edge_walk_below_top()
{
    const int32 W = 24;
    const int32 H = 24;
    cRasterFixedTrapezoid t;
    t.top = 4 * ONE;
    t.bottom = 20 * ONE;
    t.left = cRasterFixedLine(cRasterFixedPoint(10 * ONE, 6 * ONE), cRasterFixedPoint(14 * ONE, 30 * ONE));
    t.right = cRasterFixedLine(cRasterFixedPoint(18 * ONE, 4 * ONE), cRasterFixedPoint(18 * ONE, 20 * ONE));
    const uint32 leftX[16] = { 9, 9, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 12, 12 };
    const uint32 leftV[16] = { 63, 21, 234, 192, 149, 106, 63, 21, 234, 192, 149, 106, 63, 21, 234, 192 };
    uint32 want[24 * 24];
    for (int32 y = 0; y < H; y++)
        for (int32 x = 0; x < W; x++)
        {
            uint32 v = 0;
            if ((y >= 4) && (y < 20))
            {
                const uint32 xl = leftX[y - 4];
                if ((uint32)x == xl)
                    v = leftV[y - 4];
                else if (((uint32)x > xl) && (x <= 17))
                    v = 255;
            }
            want[y * W + x] = v;
        }
    cTrapMask m(RASTER_COMP_A8, W, H);
    rasterAddTrapezoids(m.image(), 0, 0, &t, 1);
    TESTS_ASSERT(m.equals(want));
}

class cTestRasterTrapezoid : public cTestObject
{
public:
    virtual void test()
    {
        test_full_pixels();
        test_half_pixels();
        test_edge_walk();
        test_edge_walk_below_top();
        test_triangle_table();
        test_degenerate();
        test_saturation();
        test_a1();
        test_strip_fan();
        test_triangle_split();
        test_composite();
        test_composite_source_offset();
        test_timing();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterTrapezoid g_globalTestRasterTrapezoid;
