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
 * test_rasterRamp.cpp
 *
 * Tests of rasterRamp.h in both builds. The expected values come from the geometry and from
 * oracles written here (the premultiplied mixing in double precision, rounded once; the two
 * circles by their own inverse), not from what the code printed. The table of the fast build
 * is checked against the oracle with RASTER_FAST_RAMP_MAX_LEVELS, and its edges and seams
 * against the exact colours bit for bit.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterPath.h"
#include "Vision/raster/rasterRamp.h"
#include "Vision/raster/internal/rasterMath.h"
#include "Vision/raster/internal/rasterFastMath.h"
#include "tests.h"
#include "testUtils.h"

namespace {

double channel(uint32 argb, uint32 shift)
{
    return (double)((argb >> shift) & 255);
}

// The value rounded half up, for the non-negative values of the oracles.
uint32 roundUp(double v)
{
    return (uint32)(v + 0.5);
}

// Premultiplied reals of an entry: blue, green, red and alpha, in 0..255.
void realOf(uint32 argb, double* v)
{
    const double a = channel(argb, 24);
    v[0] = channel(argb, 0) * a / 255;
    v[1] = channel(argb, 8) * a / 255;
    v[2] = channel(argb, 16) * a / 255;
    v[3] = a;
}

// The premultiplied pixel of the oracle: the mix of the two entries, each channel rounded once.
uint32 premulOf(const double* v)
{
    uint32 result = roundUp(v[3]) << 24;
    for (uint32 s = 0; s < 3; ++s)
        result |= roundUp(v[s]) << (8 * s);
    return result;
}

// The premultiplied colour at a place, by the entries of the ramp (the oracle of row()).
uint32 premulRef(const cRasterRamp& ramp, double t)
{
    const cArray<cRasterRampEntry>& e = ramp.getEntries();
    if (!(t == t) || !e.getSize())
        return 0;
    // The last entry at or before t, found by a scan.
    bool found = false;
    uint32 index = 0;
    for (uint32 i = 0; i < e.getSize(); ++i)
        if (e[i].at <= t)
        {
            index = i;
            found = true;
        }
    if (!found)
        index = 0;
    double v[4];
    if (found && index + 1 < e.getSize() && t > e[index].at)
    {
        const double u = (t - e[index].at) / (e[index + 1].at - e[index].at);
        double a[4], b[4];
        realOf(e[index].argb, a);
        realOf(e[index + 1].argb, b);
        for (uint32 s = 0; s < 4; ++s)
            v[s] = a[s] + (b[s] - a[s]) * u;
    }
    else
        realOf(e[index].argb, v);
    return premulOf(v);
}

// The largest channel difference of two ARGB values.
uint32 maxDiff(uint32 a, uint32 b)
{
    return nearPixelDiff(a, b);
}

uint32 argbOf(uint32 a, uint32 r, uint32 g, uint32 b)
{
    return (a << 24) | (r << 16) | (g << 8) | b;
}

// A random unit from the generator (0..1).
double unitOf(uint32& seed)
{
    return (double)nextRandom(seed) / 32767.0;
}

// A gradient of a random kind, with up to six stops, some at equal places, some transparent.
void randomRamp(cRasterRamp& ramp, uint32& seed)
{
    ramp.kind = (RasterRampKind)(nextRandom(seed) % 4);
    ramp.x = (double)((int32)(nextRandom(seed) % 300) - 75);
    ramp.y = (double)((int32)(nextRandom(seed) % 300) - 75);
    const uint32 shape = nextRandom(seed) % 8;
    ramp.x1 = (shape == 0) ? ramp.x : ramp.x + (double)((int32)(nextRandom(seed) % 200) - 100);
    ramp.y1 = (shape == 1) ? ramp.y : ramp.y + (double)((int32)(nextRandom(seed) % 200) - 100);
    if (shape == 2)
    {
        ramp.x1 = ramp.x;
        ramp.y1 = ramp.y;
    }
    ramp.rx = 1 + (double)(nextRandom(seed) % 120);
    ramp.ry = 1 + (double)(nextRandom(seed) % 120);
    ramp.r0 = (double)(nextRandom(seed) % 60);
    ramp.r1 = (double)(nextRandom(seed) % 60);
    ramp.from = (double)((int32)(nextRandom(seed) % 1440) - 720);

    const uint32 count = 1 + nextRandom(seed) % 6;
    cRasterRampEntry entries[6];
    for (uint32 i = 0; i < count; ++i)
    {
        double at = (double)(nextRandom(seed) % 1001) / 1000;
        if (i && nextRandom(seed) % 4 == 0)
            at = entries[i - 1].at;
        uint32 argb = 0;
        for (uint32 s = 0; s < 32; s += 8)
            argb |= (uint32)(nextRandom(seed) % 256) << s;
        if (nextRandom(seed) % 5 == 0)
            argb &= 0x00FFFFFF;
        entries[i] = cRasterRampEntry(at, argb);
    }
    for (uint32 i = 1; i < count; ++i)
        for (uint32 j = i; j > 0 && entries[j].at < entries[j - 1].at; --j)
        {
            const cRasterRampEntry swap = entries[j];
            entries[j] = entries[j - 1];
            entries[j - 1] = swap;
        }
    ramp.setEntries(entries, count);
}

// A random transform with a determinant away from zero.
cRasterMatrix randomMatrix(uint32& seed)
{
    for (;;)
    {
        const cRasterMatrix m(2 * unitOf(seed) - 1, 2 * unitOf(seed) - 1, 2 * unitOf(seed) - 1,
                              2 * unitOf(seed) - 1, 200 * unitOf(seed) - 100, 200 * unitOf(seed) - 100);
        const double det = m.a * m.d - m.b * m.c;
        if (det > 0.2 || det < -0.2)
            return m;
    }
}

// The inverse of an affine transform, written here for the oracle.
void inversePoint(const cRasterMatrix& m, double X, double Y, double& x, double& y)
{
    const double det = m.a * m.d - m.b * m.c;
    x = (m.d * (X - m.e) - m.c * (Y - m.f)) / det;
    y = (-m.b * (X - m.e) + m.a * (Y - m.f)) / det;
}

// The pixel dword of an A8R8G8B8 image.
uint32 dwordAt(const uint8* bits, uint32 width, uint32 x, uint32 y)
{
    const uint8* p = bits + (y * width + x) * 4;
    return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24);
}

// The tolerances: the fast build's table, and the table with the compositing of paint().
const uint32 RAMP_TOL = fastTolerance(RASTER_FAST_RAMP_MAX_LEVELS);
const uint32 PAINT_TOL = fastTolerance(RASTER_FAST_RAMP_MAX_LEVELS + RASTER_FAST_COMPOSITE_MAX_ERROR);

// A two-stop ramp, opaque red at 0 and opaque blue at 1.
void redToBlue(cRasterRamp& ramp, double width)
{
    cRasterRampEntry stops[2] = {cRasterRampEntry(0, argbOf(255, 255, 0, 0)),
                                 cRasterRampEntry(1, argbOf(255, 0, 0, 255))};
    ramp.setEntries(stops, 2);
    ramp.kind = RASTER_RAMP_LINEAR;
    ramp.x = 0;
    ramp.y = 0;
    ramp.x1 = width;
    ramp.y1 = 0;
}

void test_places()
{
    cRasterRamp ramp;
    ramp.kind = RASTER_RAMP_LINEAR;
    ramp.x = 0; ramp.y = 0; ramp.x1 = 0; ramp.y1 = 100;
    TESTS_ASSERT(rasterAbs(ramp.place(0.5, 0.5) - 0.005) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(7, 50) - 0.5) < 1e-12);
    TESTS_ASSERT(ramp.place(0, 200) == 1 && ramp.place(0, -50) == 0);
    ramp.x1 = 100; ramp.y1 = 100;
    TESTS_ASSERT(rasterAbs(ramp.place(100, 0) - 0.5) < 1e-12);
    ramp.x1 = 0; ramp.y1 = 0;
    TESTS_ASSERT(ramp.place(3, 4) == 1);

    // Radial with rx != ry: the ellipse of radii 30 and 10 at (50, 50).
    ramp.kind = RASTER_RAMP_RADIAL;
    ramp.x = 50; ramp.y = 50; ramp.rx = 30; ramp.ry = 10;
    TESTS_ASSERT(rasterAbs(ramp.place(80, 50) - 1) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(50, 60) - 1) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(65, 50) - 0.5) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(50, 55) - 0.5) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(65, 55) - 0.7071067811865476) < 1e-12);
    TESTS_ASSERT(ramp.place(50, 50) == 0 && ramp.place(900, -900) == 1);

    // Conic at (0, 0): clockwise from the top on screen, y grows downwards.
    ramp.kind = RASTER_RAMP_CONIC;
    ramp.x = 0; ramp.y = 0; ramp.from = 0;
    TESTS_ASSERT(rasterAbs(ramp.place(0, -10)) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(10, 0) - 0.25) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(0, 10) - 0.5) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(-10, 0) - 0.75) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(10, -10) - 0.125) < 1e-12);
    ramp.from = 90;
    TESTS_ASSERT(rasterAbs(ramp.place(10, 0)) < 1e-12);
    TESTS_ASSERT(rasterAbs(ramp.place(0, 10) - 0.25) < 1e-12);
    ramp.from = -90;
    TESTS_ASSERT(rasterAbs(ramp.place(0, -10) - 0.25) < 1e-12);
    ramp.from = 720 + 45;
    TESTS_ASSERT(rasterAbs(ramp.place(10, -10)) < 1e-12);
    ramp.from = -3600 + 45;
    TESTS_ASSERT(rasterAbs(ramp.place(10, -10)) < 1e-12);
    ramp.from = 0;
    TESTS_ASSERT(rasterAbs(ramp.place(0, 0)) < 1e-12);

    // Hostile geometry: a place from 0 to 1, or NaN where there is none.
    const double inf = 1e308 * 10;
    const double nan = inf - inf;
    ramp.kind = RASTER_RAMP_RADIAL;
    ramp.x = nan; ramp.y = inf; ramp.rx = 0; ramp.ry = -1;
    double p = ramp.place(1, 1);
    TESTS_ASSERT(p != p || (p >= 0 && p <= 1));
    ramp.kind = RASTER_RAMP_CONIC;
    ramp.x = 1; ramp.y = 1; ramp.from = nan;
    p = ramp.place(3, 4);
    TESTS_ASSERT(p != p || (p >= 0 && p <= 1));
    ramp.kind = RASTER_RAMP_LINEAR;
    ramp.x = 0; ramp.y = 0; ramp.x1 = 1e300; ramp.y1 = 1e300;
    p = ramp.place(1e300, 1e300);
    TESTS_ASSERT(p != p || (p >= 0 && p <= 1));
}

// Two circles, as a canvas draws them: the centre and radius at t = 0 and at t = 1.
void test_circles()
{
    cRasterRamp ramp;
    ramp.kind = RASTER_RAMP_CIRCLES;
    // Concentric, growing: a point at 15 from the centre lies on the circle of t = 0.5.
    ramp.x = 0; ramp.y = 0; ramp.r0 = 10; ramp.x1 = 0; ramp.y1 = 0; ramp.r1 = 20;
    TESTS_ASSERT(rasterAbs(ramp.place(15, 0) - 0.5) < 1e-12);
    // Beyond the last circle, and inside the first: the end colours.
    TESTS_ASSERT(ramp.place(25, 0) == 1 && ramp.place(5, 0) == 0);
    // Shrinking: the same point, the same place.
    ramp.r0 = 20; ramp.r1 = 10;
    TESTS_ASSERT(rasterAbs(ramp.place(15, 0) - 0.5) < 1e-12);

    // Concentric, from a point: a radius of 0 at t = 0 grows to 10; at t = -0.5 the radius would be
    // -5, so the largest t whose radius is not negative (0.5) is the one taken.
    ramp.r0 = 0; ramp.r1 = 10;
    TESTS_ASSERT(rasterAbs(ramp.place(5, 0) - 0.5) < 1e-12);

    // Apart, of radius 0: the points of the axis. The circle at t is at (10 t, 0).
    ramp.x = 0; ramp.y = 0; ramp.r0 = 0; ramp.x1 = 10; ramp.y1 = 0; ramp.r1 = 0;
    TESTS_ASSERT(rasterAbs(ramp.place(5, 0) - 0.5) < 1e-12);
    TESTS_ASSERT(ramp.place(5, 1) != ramp.place(5, 1));  // Off the axis: no circle holds it.

    // Touching at equal radii: the points at distance 5 from both centres are the touching ones.
    ramp.x = 0; ramp.y = 0; ramp.r0 = 5; ramp.x1 = 10; ramp.y1 = 0; ramp.r1 = 5;
    TESTS_ASSERT(ramp.place(5, 0) == 1);          // On both circles: the larger t.
    TESTS_ASSERT(rasterAbs(ramp.place(0, 0) - 0.5) < 1e-12);  // t = 0.5 and -0.5: 0.5.

    // Equal circles draw nothing: no place, whatever the point.
    ramp.x1 = 0; ramp.y1 = 0; ramp.r1 = 5;
    TESTS_ASSERT(ramp.place(3, 4) != ramp.place(3, 4));
    ramp.r0 = 0; ramp.r1 = 0;
    TESTS_ASSERT(ramp.place(3, 4) != ramp.place(3, 4));

    // A cone translated by a fractional amount still has just one root. At (90, 45)
    // relative to its tip, the circle has centre and radius (90^2 + 45^2) / 180.
    ramp.x = 917.86; ramp.x1 = ramp.x + 135; ramp.r1 = 135;
    TESTS_ASSERT(rasterAbs(ramp.place(ramp.x + 90, 45) - 56.25 / 135) < 1e-12);
    ramp.x1 += 0.000001;
    TESTS_ASSERT(ramp.place(ramp.x + 90, 45) == 1);
}

void test_entries_and_setup()
{
    cRasterRamp ramp;
    TESTS_ASSERT(ramp.color(0.5) == 0);
    TESTS_ASSERT(ramp.getEntries().getSize() == 0);

    cRasterRampEntry ok[2] = {cRasterRampEntry(0, 0), cRasterRampEntry(0.5, 0)};
    TESTS_EXCEPTION(ramp.setEntries(ok, 0));
    TESTS_EXCEPTION(ramp.setEntries(NULL, 1));
    cRasterRampEntry falling[2] = {cRasterRampEntry(0.7, 0), cRasterRampEntry(0.2, 0)};
    TESTS_EXCEPTION(ramp.setEntries(falling, 2));
    cRasterRampEntry nanned[1] = {cRasterRampEntry(0, 0)};
    nanned[0].at = 0.0 * (1e308 * 10);
    TESTS_EXCEPTION(ramp.setEntries(nanned, 1));
    cRasterRampEntry infinite[1] = {cRasterRampEntry(0, 0)};
    infinite[0].at = 1e308 * 10;
    TESTS_EXCEPTION(ramp.setEntries(infinite, 1));
    TESTS_ASSERT(ramp.getEntries().getSize() == 0);

    cArray<cRasterRampEntry> many(cRasterRamp::MAX_ENTRIES + 1);
    for (uint32 i = 0; i < many.getSize(); ++i)
        many[i] = cRasterRampEntry(0, 0);
    TESTS_EXCEPTION(ramp.setEntries(many.getBuffer(), many.getSize()));
    ramp.setEntries(many.getBuffer(), cRasterRamp::MAX_ENTRIES);
    TESTS_ASSERT(ramp.getEntries().getSize() == cRasterRamp::MAX_ENTRIES);

    // Equal places are allowed; the last of them counts.
    cRasterRampEntry stops[3] = {cRasterRampEntry(0, argbOf(255, 255, 0, 0)),
                                 cRasterRampEntry(0.5, argbOf(255, 0, 255, 0)),
                                 cRasterRampEntry(0.5, argbOf(255, 0, 0, 255))};
    ramp.setEntries(stops, 3);
    TESTS_ASSERT(ramp.color(0.5) == argbOf(255, 0, 0, 255));
    // Half way from red to green (the last entry at 0.5 is blue, but the one before it is green).
    TESTS_ASSERT(maxDiff(ramp.color(0.25), argbOf(255, 128, 128, 0)) <= 1);
    TESTS_ASSERT(ramp.color(0.75) == argbOf(255, 0, 0, 255));
}

// The colours at the entries, and between them mixed premultiplied, with a transparent entry.
void test_color()
{
    cRasterRamp ramp;
    cRasterRampEntry stops[3] = {cRasterRampEntry(0, argbOf(255, 255, 0, 0)),
                                 cRasterRampEntry(0.5, argbOf(128, 0, 0, 255)),
                                 cRasterRampEntry(1, argbOf(255, 0, 255, 0))};
    ramp.setEntries(stops, 3);
    TESTS_ASSERT(ramp.color(0) == argbOf(255, 255, 0, 0));
    TESTS_ASSERT(ramp.color(0.5) == argbOf(128, 0, 0, 255));
    TESTS_ASSERT(ramp.color(1) == argbOf(255, 0, 255, 0));
    TESTS_ASSERT(ramp.color(-1) == argbOf(255, 255, 0, 0));
    TESTS_ASSERT(ramp.color(2) == argbOf(255, 0, 255, 0));

    // A transparent entry with colour: at its own place the colour is the entry's, not a mix.
    cRasterRampEntry clear[2] = {cRasterRampEntry(0.2, argbOf(0, 255, 128, 64)),
                                 cRasterRampEntry(0.6, argbOf(255, 0, 0, 0))};
    ramp.setEntries(clear, 2);
    TESTS_ASSERT(ramp.color(0.2) == argbOf(0, 255, 128, 64));
    TESTS_ASSERT(ramp.color(0.19) == argbOf(0, 255, 128, 64));
    // Between a transparent and an opaque entry the colour is the opaque one's (premultiplied).
    TESTS_ASSERT(channel(ramp.color(0.4), 24) == 128 || channel(ramp.color(0.4), 24) == 127);
    TESTS_ASSERT(maxDiff(ramp.color(0.6), argbOf(255, 0, 0, 0)) == 0);

    // Between entries with different alpha: premultiplied mixing, from the oracle in doubles.
    for (uint32 k = 1; k < 10; ++k)
    {
        const double at = 0.2 + 0.04 * k;
        const double u = (at - 0.2) / 0.4;
        double a[4], b[4], v[4];
        realOf(argbOf(0, 255, 128, 64), a);
        realOf(argbOf(255, 0, 0, 0), b);
        for (uint32 s = 0; s < 4; ++s)
            v[s] = a[s] + (b[s] - a[s]) * u;
        const double alpha = v[3];
        uint32 expected = 0;
        if (roundUp(alpha))
        {
            expected = roundUp(alpha) << 24;
            expected |= roundUp(v[2] * 255 / alpha) << 16;
            expected |= roundUp(v[1] * 255 / alpha) << 8;
            expected |= roundUp(v[0] * 255 / alpha);
        }
        TESTS_ASSERT(maxDiff(ramp.color(at), expected) <= 1);
    }
}

// row() against the oracle of color(place()), for random gradients, kinds and transforms.
void test_row_random()
{
    uint32 seed = 12345;
    for (uint32 g = 0; g < 400; ++g)
    {
        cRasterRamp ramp;
        randomRamp(ramp, seed);
        if (g % 3 == 0)
            ramp.setTransform(randomMatrix(seed));
        for (uint32 k = 0; k < 6; ++k)
        {
            const int32 px = (int32)(nextRandom(seed) % 400) - 100;
            const int32 py = (int32)(nextRandom(seed) % 400) - 100;
            const uint32 n = 1 + nextRandom(seed) % 40;
            cArray<uint32> row(n);
            ramp.row(px, py, n, row.getBuffer());
            for (uint32 i = 0; i < n; ++i)
            {
                const double at = ramp.place((double)px + i + 0.5, (double)py + 0.5);
                TESTS_ASSERT(maxDiff(row[i], premulRef(ramp, at)) <= RAMP_TOL);
            }
        }
    }
}

// Transforms: place() of a point is the untransformed place of its inverse point; a singular
// transform has no place.
void test_transforms()
{
    uint32 seed = 31;
    for (uint32 g = 0; g < 200; ++g)
    {
        cRasterRamp ramp;
        randomRamp(ramp, seed);
        const cRasterMatrix m = randomMatrix(seed);
        cRasterRamp plain = ramp;
        ramp.setTransform(m);
        for (uint32 k = 0; k < 10; ++k)
        {
            const double X = 200 * unitOf(seed) - 50, Y = 200 * unitOf(seed) - 50;
            double x, y;
            inversePoint(m, X, Y, x, y);
            const double expected = plain.place(x, y);
            const double got = ramp.place(X, Y);
            if (expected != expected)
            {
                TESTS_ASSERT(got != got);
            }
            else
            {
                TESTS_ASSERT(rasterAbs(got - expected) < 1e-9);
            }
        }
    }

    // Rotation by a quarter turn of a vertical linear gradient: it runs across.
    cRasterRampEntry stops[2] = {cRasterRampEntry(0, argbOf(255, 0, 0, 0)),
                                 cRasterRampEntry(1, argbOf(255, 255, 255, 255))};
    cRasterRamp rot;
    rot.setEntries(stops, 2);
    rot.kind = RASTER_RAMP_LINEAR;
    rot.x = 0; rot.y = 0; rot.x1 = 0; rot.y1 = 100;
    rot.setTransform(cRasterMatrix(0, 1, -1, 0, 0, 0));    // (x, y) -> (-y, x)
    // Device (X, Y) = (-gy, gx): the device point (-30, 10) is the gradient point (10, 30).
    TESTS_ASSERT(rasterAbs(rot.place(-30, 10) - 0.3) < 1e-12);
    TESTS_ASSERT(rasterAbs(rot.place(-60, 50) - 0.6) < 1e-12);

    // A singular transform: no colour anywhere.
    cRasterRamp flat;
    flat.setEntries(stops, 2);
    flat.kind = RASTER_RAMP_RADIAL;
    flat.rx = flat.ry = 10;
    flat.setTransform(cRasterMatrix(1, 0, 0, 0, 0, 0));
    TESTS_ASSERT(flat.place(3, 4) != flat.place(3, 4));
    uint32 out[4];
    flat.row(0, 0, 4, out);
    for (uint32 i = 0; i < 4; ++i)
        TESTS_ASSERT(out[i] == 0);
    cArray<uint8> bits(8 * 8 * 4);
    for (uint32 i = 0; i < 8 * 8 * 4; ++i)
        bits[i] = 0;
    cRasterCompImage dst = cRasterCompImage::makeImage(bits.getBuffer(), 8, 8, 32,
                                                       RASTER_COMP_A8R8G8B8);
    flat.paint(dst, cRasterRect(0, 0, 8, 8), 0, 0);
    for (uint32 i = 0; i < 8 * 8 * 4; ++i)
        TESTS_ASSERT(bits[i] == 0);
}

// paint() of a whole image against the oracle, with clip, offset and opacity.
void test_paint()
{
    uint32 seed = 777;
    for (uint32 g = 0; g < 60; ++g)
    {
        cRasterRamp ramp;
        randomRamp(ramp, seed);
        if (g % 4 == 1)
            ramp.setTransform(randomMatrix(seed));
        const uint32 W = 180, H = 140;
        cArray<uint8> bits(W * H * 4);
        for (uint32 i = 0; i < W * H * 4; ++i)
            bits[i] = 0;
        cRasterCompImage dst = cRasterCompImage::makeImage(bits.getBuffer(), W, H, (int32)(W * 4),
                                                           RASTER_COMP_A8R8G8B8);
        const int32 originX = (int32)(nextRandom(seed) % 60) - 20;
        const int32 originY = (int32)(nextRandom(seed) % 60) - 20;
        const cRasterRect area(10, 5, 170, 125);
        const uint32 alpha = (g % 3 == 0) ? 255 : 1 + nextRandom(seed) % 254;
        ramp.paint(dst, area, originX, originY, alpha);
        for (uint32 y = 0; y < H; ++y)
            for (uint32 x = 0; x < W; ++x)
            {
                const uint32 got = dwordAt(bits.getBuffer(), W, x, y);
                if (!area.contains((int32)x, (int32)y))
                {
                    TESTS_ASSERT(got == 0);
                    continue;
                }
                const double at = ramp.place((double)((int32)x - originX) + 0.5,
                                             (double)((int32)y - originY) + 0.5);
                uint32 expected = premulRef(ramp, at);
                if (alpha < 255)
                {
                    uint32 scaled = 0;
                    for (uint32 shift = 0; shift < 32; shift += 8)
                        scaled |= roundUp(channel(expected, shift) * alpha / 255) << shift;
                    expected = scaled;
                }
                TESTS_ASSERT(maxDiff(got, expected) <= PAINT_TOL);
            }
    }
}

// Two clip rectangles: each is drawn, the pixels right of the first are drawn from the second.
void test_clip_two_rectangles()
{
    const uint32 W = 60, H = 30;
    cArray<uint8> bits(W * H * 4);
    for (uint32 i = 0; i < W * H * 4; ++i)
        bits[i] = 0;
    cRasterCompImage dst = cRasterCompImage::makeImage(bits.getBuffer(), W, H, (int32)(W * 4),
                                                       RASTER_COMP_A8R8G8B8);
    cRasterRect clip[2] = {cRasterRect(2, 3, 10, 20), cRasterRect(30, 5, 50, 25)};
    dst.setClip(clip, 2);
    cRasterRamp ramp;
    redToBlue(ramp, W);
    ramp.paint(dst, cRasterRect(0, 0, (int32)W, (int32)H), 0, 0);
    for (uint32 y = 0; y < H; ++y)
        for (uint32 x = 0; x < W; ++x)
        {
            const bool inside = clip[0].contains((int32)x, (int32)y) ||
                                clip[1].contains((int32)x, (int32)y);
            const uint32 got = dwordAt(bits.getBuffer(), W, x, y);
            if (!inside)
            {
                TESTS_ASSERT(got == 0);
            }
            else
            {
                TESTS_ASSERT(maxDiff(got, premulRef(ramp, ramp.place((double)x + 0.5, (double)y + 0.5))) <= RAMP_TOL);
            }
        }
    // Pixels of the second rectangle beyond the first one's right side are drawn.
    TESTS_ASSERT(dwordAt(bits.getBuffer(), W, 45, 10) != 0);
    TESTS_ASSERT(dwordAt(bits.getBuffer(), W, 20, 10) == 0);
}

// Whole, in strips and by single pixels: the same bits, in any order, in both builds.
void test_seam()
{
    uint32 seed = 5150;
    for (uint32 g = 0; g < 40; ++g)
    {
        cRasterRamp ramp;
        randomRamp(ramp, seed);
        if (g % 2)
            ramp.setTransform(randomMatrix(seed));
        const uint32 W = 120, H = 90;
        cArray<uint8> whole(W * H * 4), strips(W * H * 4), pixels(W * H * 4), reverse(W * H * 4);
        for (uint32 i = 0; i < W * H * 4; ++i)
            whole[i] = strips[i] = pixels[i] = reverse[i] = 0;
        cRasterCompImage a = cRasterCompImage::makeImage(whole.getBuffer(), W, H, (int32)(W * 4),
                                                         RASTER_COMP_A8R8G8B8);
        ramp.paint(a, cRasterRect(0, 0, (int32)W, (int32)H), 3, -2);
        cRasterCompImage b = cRasterCompImage::makeImage(strips.getBuffer(), W, H, (int32)(W * 4),
                                                         RASTER_COMP_A8R8G8B8);
        for (uint32 y = 0; y < H; y += 7)
            ramp.paint(b, cRasterRect(0, (int32)y, (int32)W, (int32)(y + 7 < H ? y + 7 : H)), 3, -2);
        cRasterCompImage c = cRasterCompImage::makeImage(pixels.getBuffer(), W, H, (int32)(W * 4),
                                                         RASTER_COMP_A8R8G8B8);
        for (uint32 y = 0; y < H; ++y)
            for (uint32 x = 0; x < W; ++x)
                ramp.paint(c, cRasterRect((int32)x, (int32)y, (int32)x + 1, (int32)y + 1), 3, -2);
        cRasterCompImage d = cRasterCompImage::makeImage(reverse.getBuffer(), W, H, (int32)(W * 4),
                                                         RASTER_COMP_A8R8G8B8);
        for (uint32 y = H; y-- > 0;)
            ramp.paint(d, cRasterRect(0, (int32)y, (int32)W, (int32)y + 1), 3, -2);
        for (uint32 i = 0; i < W * H * 4; ++i)
            TESTS_ASSERT(whole[i] == strips[i] && whole[i] == pixels[i] && whole[i] == reverse[i]);
    }
}

// Steep segments are exact: a change of more than a level per cell is not read from the table.
// A segment of one level per cell is within the bound.
void test_steep_and_slope()
{
    const uint32 W = 400, H = 4;
    cArray<uint8> bits(W * H * 4);
    for (uint32 g = 0; g < 2; ++g)
    {
        // Black to white across 255 / 4 cells (four levels per cell) and across 255 cells.
        // Four levels per cell is steep; one level per cell is the bound.
        const double span = g ? (255.0 / 4) / 2048 : 255.0 / 2048;
        cRasterRampEntry stops[2] = {cRasterRampEntry(0.3, argbOf(255, 0, 0, 0)),
                                     cRasterRampEntry(0.3 + span, argbOf(255, 255, 255, 255))};
        cRasterRamp ramp;
        ramp.setEntries(stops, 2);
        ramp.kind = RASTER_RAMP_LINEAR;
        ramp.x = 0; ramp.y = 0; ramp.x1 = W; ramp.y1 = 0;
        for (uint32 i = 0; i < W * H * 4; ++i)
            bits[i] = 0;
        cRasterCompImage dst = cRasterCompImage::makeImage(bits.getBuffer(), W, H, (int32)(W * 4),
                                                           RASTER_COMP_A8R8G8B8);
        ramp.paint(dst, cRasterRect(0, 0, (int32)W, (int32)H), 0, 0);
        for (uint32 y = 0; y < H; ++y)
            for (uint32 x = 0; x < W; ++x)
            {
                const uint32 expected = premulRef(ramp, ramp.place((double)x + 0.5, (double)y + 0.5));
                const uint32 tol = g ? 0 : RAMP_TOL;
                TESTS_ASSERT(maxDiff(dwordAt(bits.getBuffer(), W, x, y), expected) <= tol);
            }
    }
}

// Rows of one colour: across (the same in every row) and down (one colour in a row).
void test_paint_straight()
{
    const uint32 W = 64, H = 40;
    cArray<uint8> bits(W * H * 4);
    cRasterRampEntry stops[2] = {cRasterRampEntry(0, argbOf(255, 10, 20, 30)),
                                 cRasterRampEntry(1, argbOf(255, 200, 100, 50))};
    cRasterRamp across;
    across.setEntries(stops, 2);
    across.kind = RASTER_RAMP_LINEAR;
    across.x = 0; across.y = 0; across.x1 = 64; across.y1 = 0;
    for (uint32 i = 0; i < W * H * 4; ++i)
        bits[i] = 0;
    cRasterCompImage dst = cRasterCompImage::makeImage(bits.getBuffer(), W, H, (int32)(W * 4),
                                                       RASTER_COMP_A8R8G8B8);
    across.paint(dst, cRasterRect(0, 0, (int32)W, (int32)H), 0, 0);
    for (uint32 y = 1; y < H; ++y)
        for (uint32 x = 0; x < W; ++x)
            TESTS_ASSERT(dwordAt(bits.getBuffer(), W, x, y) == dwordAt(bits.getBuffer(), W, x, 0));

    cRasterRamp down = across;
    down.x1 = 0; down.y1 = 40;
    for (uint32 i = 0; i < W * H * 4; ++i)
        bits[i] = 0;
    down.paint(dst, cRasterRect(0, 0, (int32)W, (int32)H), 0, 0);
    for (uint32 y = 0; y < H; ++y)
        for (uint32 x = 1; x < W; ++x)
            TESTS_ASSERT(dwordAt(bits.getBuffer(), W, x, y) == dwordAt(bits.getBuffer(), W, 0, y));
}

// A hard edge stays where it is, to the pixel, in both builds.
void test_hard_edges()
{
    const uint32 W = 200, H = 20;
    cArray<uint8> bits(W * H * 4);
    for (uint32 i = 0; i < W * H * 4; ++i)
        bits[i] = 0;
    cRasterCompImage dst = cRasterCompImage::makeImage(bits.getBuffer(), W, H, (int32)(W * 4),
                                                       RASTER_COMP_A8R8G8B8);
    cRasterRampEntry stops[3] = {cRasterRampEntry(0, argbOf(255, 255, 0, 0)),
                                 cRasterRampEntry(0.5, argbOf(255, 255, 0, 0)),
                                 cRasterRampEntry(0.5 + 1e-9, argbOf(255, 0, 0, 255))};
    cRasterRamp ramp;
    ramp.setEntries(stops, 3);
    ramp.kind = RASTER_RAMP_LINEAR;
    ramp.x = 0; ramp.y = 0; ramp.x1 = W; ramp.y1 = 0;
    ramp.paint(dst, cRasterRect(0, 0, (int32)W, (int32)H), 0, 0);
    for (uint32 y = 0; y < H; ++y)
    {
        TESTS_ASSERT(dwordAt(bits.getBuffer(), W, 99, y) == argbOf(255, 255, 0, 0));
        TESTS_ASSERT(dwordAt(bits.getBuffer(), W, 100, y) == argbOf(255, 0, 0, 255));
    }

    // A transition of about one pixel is a steep segment: exact to the pixel.
    for (uint32 g = 0; g < 2; ++g)
    {
        const double gap = g ? 3.0 / 2048 : 40.0 / 2048;
        cRasterRampEntry closeStops[3] = {cRasterRampEntry(0.25, argbOf(255, 255, 0, 0)),
                                    cRasterRampEntry(0.5, argbOf(255, 255, 0, 0)),
                                    cRasterRampEntry(0.5 + gap, argbOf(128, 0, 0, 255))};
        cRasterRamp steep;
        steep.setEntries(closeStops, 3);
        steep.kind = RASTER_RAMP_LINEAR;
        steep.x = 0; steep.y = 0; steep.x1 = W; steep.y1 = 0;
        for (uint32 i = 0; i < W * H * 4; ++i)
            bits[i] = 0;
        steep.paint(dst, cRasterRect(0, 0, (int32)W, (int32)H), 0, 0);
        for (uint32 y = 0; y < H; ++y)
            for (uint32 x = 0; x < W; ++x)
            {
                const double at = steep.place((double)x + 0.5, (double)y + 0.5);
                TESTS_ASSERT(maxDiff(dwordAt(bits.getBuffer(), W, x, y), premulRef(steep, at)) <= RAMP_TOL);
            }
    }
}

// Formats, clip and origin.
void test_paint_formats_and_origin()
{
    const uint32 W = 40, H = 30;
    cRasterRampEntry stops[2] = {cRasterRampEntry(0, argbOf(255, 255, 0, 0)),
                                 cRasterRampEntry(1, argbOf(255, 0, 0, 255))};
    cRasterRamp ramp;
    ramp.setEntries(stops, 2);
    ramp.kind = RASTER_RAMP_LINEAR;
    ramp.x = 0; ramp.y = 0; ramp.x1 = W; ramp.y1 = 0;

    // X8R8G8B8: the top byte of the destination is not written.
    cArray<uint8> bits(W * H * 4);
    for (uint32 i = 0; i < W * H * 4; ++i)
        bits[i] = (i % 4 == 3) ? 0x55 : 0;
    cRasterCompImage dst = cRasterCompImage::makeImage(bits.getBuffer(), W, H, (int32)(W * 4),
                                                       RASTER_COMP_X8R8G8B8);
    cRasterRect clip[1] = {cRasterRect(5, 2, 30, 20)};
    dst.setClip(clip, 1);
    ramp.paint(dst, cRasterRect(0, 0, (int32)W, (int32)H), 0, 0);
    for (uint32 y = 0; y < H; ++y)
        for (uint32 x = 0; x < W; ++x)
        {
            const uint8* p = bits.getBuffer() + (y * W + x) * 4;
            TESTS_ASSERT(p[3] == 0x55);
            if (!clip[0].contains((int32)x, (int32)y))
            {
                TESTS_ASSERT(p[0] == 0 && p[1] == 0 && p[2] == 0);
                continue;
            }
            const uint32 expected = premulRef(ramp, ramp.place((double)x + 0.5, (double)y + 0.5));
            TESTS_ASSERT(maxDiff(dwordAt(bits.getBuffer(), W, x, y) & 0xFFFFFF, expected & 0xFFFFFF) <= RAMP_TOL);
        }

    // A8: only the alpha is stored.
    cArray<uint8> alphaBits(W * H);
    for (uint32 i = 0; i < W * H; ++i)
        alphaBits[i] = 0;
    cRasterCompImage a8 = cRasterCompImage::makeImage(alphaBits.getBuffer(), W, H, (int32)W,
                                                      RASTER_COMP_A8);
    ramp.paint(a8, cRasterRect(0, 0, (int32)W, (int32)H), 0, 0, 128);
    TESTS_ASSERT(alphaBits[3 * W + 3] >= 127 && alphaBits[3 * W + 3] <= 129);
    TESTS_ASSERT(alphaBits[W * H - 1] >= 127 && alphaBits[W * H - 1] <= 129);

    // The origin: the gradient starts at image pixel (10, 4); the area is cut to the image.
    cArray<uint8> offBits(W * H * 4);
    for (uint32 i = 0; i < W * H * 4; ++i)
        offBits[i] = 0;
    cRasterCompImage off = cRasterCompImage::makeImage(offBits.getBuffer(), W, H, (int32)(W * 4),
                                                       RASTER_COMP_A8R8G8B8);
    ramp.paint(off, cRasterRect(-3, -3, 1000, 1000), 10, 4);
    TESTS_ASSERT(dwordAt(offBits.getBuffer(), W, 0, 0) == argbOf(255, 255, 0, 0));
    TESTS_ASSERT(dwordAt(offBits.getBuffer(), W, 9, 20) == argbOf(255, 255, 0, 0));
    const uint32 last = premulRef(ramp, ramp.place(29.5, 25.5));
    TESTS_ASSERT(maxDiff(dwordAt(offBits.getBuffer(), W, W - 1, H - 1), last) <= RAMP_TOL);
}

void test_paint_outside_and_extreme()
{
    const uint32 W = 8, H = 8;
    cArray<uint8> bits(W * H * 4);
    for (uint32 i = 0; i < W * H * 4; ++i)
        bits[i] = 0;
    cRasterCompImage dst = cRasterCompImage::makeImage(bits.getBuffer(), W, H, (int32)(W * 4),
                                                       RASTER_COMP_A8R8G8B8);
    cRasterRamp ramp;
    redToBlue(ramp, 8);
    ramp.paint(dst, cRasterRect(100, 100, 200, 200), 0, 0);
    ramp.paint(dst, cRasterRect(-200, -200, -100, -100), 0, 0);
    ramp.paint(dst, cRasterRect(3, 3, 3, 9), 0, 0);
    ramp.paint(dst, cRasterRect(5, 5, 2, 2), 0, 0);
    ramp.paint(dst, cRasterRect(0, 0, 8, 8), 0, 0, 0);
    for (uint32 i = 0; i < W * H * 4; ++i)
        TESTS_ASSERT(bits[i] == 0);

    const cRasterRect huge(-2147483647 - 1, -2147483647 - 1, 2147483647, 2147483647);
    ramp.paint(dst, huge, -2147483647 - 1, -2147483647 - 1);
    ramp.paint(dst, huge, 2147483647, 2147483647);
    ramp.paint(dst, huge, 0, 0, 255);
    for (uint32 i = 0; i < W * H * 4; ++i)
        bits[i] = 0;
    ramp.paint(dst, huge, 2147483647, 2147483647);
    TESTS_ASSERT(dwordAt(bits.getBuffer(), W, 3, 5) == argbOf(255, 255, 0, 0));
    for (uint32 i = 0; i < W * H * 4; ++i)
        bits[i] = 0;
    ramp.paint(dst, huge, -2147483647 - 1, -2147483647 - 1);
    TESTS_ASSERT(dwordAt(bits.getBuffer(), W, 3, 5) == argbOf(255, 0, 0, 255));
}

// Hostile geometry and entries: no crash, and colours from the stops or none.
void test_hostile()
{
    const double inf = 1e308 * 10;
    const double nan = inf - inf;
    uint32 seed = 99;
    cRasterRamp ramp;
    cRasterRampEntry stops[2] = {cRasterRampEntry(0, argbOf(255, 1, 2, 3)),
                                 cRasterRampEntry(1, argbOf(255, 4, 5, 6))};
    ramp.setEntries(stops, 2);
    const double values[6] = {nan, inf, -inf, 1e300, -1e300, 0};
    for (uint32 i = 0; i < 6; ++i)
        for (uint32 k = 0; k < 4; ++k)
        {
            ramp.kind = (RasterRampKind)k;
            ramp.x = values[i]; ramp.y = values[(i + 1) % 6];
            ramp.x1 = values[(i + 2) % 6]; ramp.y1 = values[(i + 3) % 6];
            ramp.rx = values[(i + 4) % 6]; ramp.ry = values[(i + 5) % 6];
            ramp.r0 = values[(i + 2) % 6]; ramp.r1 = values[(i + 3) % 6];
            ramp.from = values[i];
            const double p = ramp.place(values[(i + 2) % 6], values[i]);
            TESTS_ASSERT(p != p || (p >= 0 && p <= 1));
            uint32 out[5];
            ramp.row(2147483647, -2147483647 - 1, 5, out);
            ramp.row(-2147483647 - 1, 2147483647, 5, out);
        }
    cArray<uint8> bits(4 * 4 * 4);
    cRasterCompImage dst = cRasterCompImage::makeImage(bits.getBuffer(), 4, 4, 16,
                                                       RASTER_COMP_A8R8G8B8);
    ramp.kind = RASTER_RAMP_RADIAL;
    ramp.x = nan; ramp.y = nan; ramp.rx = 1; ramp.ry = 1;
    ramp.paint(dst, cRasterRect(-2147483647 - 1, -2147483647 - 1, 2147483647, 2147483647), 0, 0);
    ramp.kind = RASTER_RAMP_CONIC;
    ramp.x = 2; ramp.y = 2; ramp.from = nan;
    ramp.paint(dst, cRasterRect(-2147483647 - 1, -2147483647 - 1, 2147483647, 2147483647), 0, 0);
    for (uint32 g = 0; g < 200; ++g)
    {
        randomRamp(ramp, seed);
        ramp.x = (double)(nextRandom(seed) % 100000) * 1e20 - 5e24;
        ramp.rx = (nextRandom(seed) % 2) ? 1e-300 : 1e300;
        if (g % 5 == 0)
            ramp.setTransform(cRasterMatrix(1e300, 1e300, 1e300, 1e300, 0, 0));
        ramp.paint(dst, cRasterRect(-5, -5, 9, 9), (int32)nextRandom(seed) - 16000, 7,
                   1 + nextRandom(seed) % 255);
    }
}

}

class cTestRasterRamp : public cTestObject
{
public:
    virtual void test()
    {
        test_places();
        test_circles();
        test_entries_and_setup();
        test_color();
        test_row_random();
        test_transforms();
        test_paint();
        test_clip_two_rectangles();
        test_seam();
        test_steep_and_slope();
        test_paint_straight();
        test_hard_edges();
        test_paint_formats_and_origin();
        test_paint_outside_and_extreme();
        test_hostile();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterRamp g_globalTestRasterRamp;
