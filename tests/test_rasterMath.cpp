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
 * test_rasterMath.cpp
 *
 * Tests of rasterMath.h, in the exact and in the VISION_FAST_MATH build.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "Vision/raster/internal/rasterMath.h"
#include "tests.h"

namespace {

// Known values, and the identities which tie the sine to the cosine.
void test_sine()
{
    const double tol = RASTER_MATH_MAX_ERROR;
    const double angles[] = {0, RASTER_PI / 6, RASTER_PI / 4, RASTER_PI / 2, RASTER_PI,
                             -RASTER_PI / 6, 13 * RASTER_PI / 6, 100 * RASTER_PI + RASTER_PI / 6};
    const double sines[] = {0, 0.5, 0.70710678118654752440, 1, 0, -0.5, 0.5, 0.5};
    for (uint32 i = 0; i < sizeof(angles) / sizeof(angles[0]); i++)
        TESTS_ASSERT(rasterAbs(rasterSin(angles[i]) - sines[i]) <= tol);
    for (int32 i = -5000; i <= 5000; i++)
    {
        const double a = i * 0.0137, b = 0.7;
        const double s = rasterSin(a), c = rasterCos(a);
        TESTS_ASSERT(rasterAbs(s * s + c * c - 1) <= 4 * tol);
        TESTS_ASSERT(rasterAbs(rasterSin(a + b) - (s * rasterCos(b) + c * rasterSin(b))) <= 4 * tol);
    }
    TESTS_ASSERT(rasterAbs(rasterSin(1e300)) <= 1 && rasterSin(1e308 * 10) == 0);
}

// The bits of a double, so that -0 and +0 are told apart.
bool sameBits(double a, double b)
{
    uint64 x, y;
    cOS::memcpy(&x, &a, sizeof(x));
    cOS::memcpy(&y, &b, sizeof(y));
    return x == y;
}

// rasterSinCos() is rasterSin() and rasterCos(), to the bit, for every angle.
void test_sincos_bits()
{
    for (int32 i = -20000; i <= 20000; i++)
    {
        const double a = i * 0.0137;
        double s, c;
        rasterSinCos(a, s, c);
        TESTS_ASSERT(sameBits(s, rasterSin(a)) && sameBits(c, rasterCos(a)));
    }
    const double inf = 1e308 * 10;
    const double angles[] = {1e6, 1e6 + 0.5, -3e7, 1e300, -1e300, 0, -0.0, inf, -inf, inf - inf,
                             RASTER_PI / 2, RASTER_PI / 4, 1e-300, 2.5e15};
    for (uint32 i = 0; i < sizeof(angles) / sizeof(angles[0]); i++)
    {
        double s, c;
        rasterSinCos(angles[i], s, c);
        TESTS_ASSERT(sameBits(s, rasterSin(angles[i])) && sameBits(c, rasterCos(angles[i])));
    }
}

void test_rounding()
{
    TESTS_ASSERT(rasterFloor(1.5) == 1 && rasterFloor(-1.5) == -2 && rasterFloor(-2) == -2);
    TESTS_ASSERT(rasterCeil(1.5) == 2 && rasterCeil(-1.5) == -1 && rasterCeil(3) == 3);
    TESTS_ASSERT(rasterFloor(1e300) == 1e300 && rasterCeil(-1e300) == -1e300);
    TESTS_ASSERT(rasterFmod(7.5, 2) == 1.5 && rasterFmod(-7.5, 2) == -1.5 && rasterFmod(1, 2) == 1);
    TESTS_ASSERT(rasterFmod(9007199254740993.0 * 4, 3) < 3 && rasterFmod(1e300, 360) < 360);
    TESTS_ASSERT(rasterFmod(1, 0) == 0);
    const double inf = 1e308 * 10;
    TESTS_ASSERT(rasterFinite(1e308) && !rasterFinite(inf) && !rasterFinite(-inf) &&
                 !rasterFinite(inf - inf));
}

void test_arcs()
{
    const double tol = RASTER_MATH_MAX_ERROR;
    TESTS_ASSERT(rasterAbs(rasterAtan2(1, 1) - RASTER_PI / 4) <= tol);
    TESTS_ASSERT(rasterAbs(rasterAtan2(1, -1) - 3 * RASTER_PI / 4) <= tol);
    TESTS_ASSERT(rasterAbs(rasterAtan2(-1, 0) + RASTER_PI / 2) <= tol);
    TESTS_ASSERT(rasterAbs(rasterAcos(0.5) - RASTER_PI / 3) <= tol);
    TESTS_ASSERT(rasterAcos(2) == 0 && rasterAbs(rasterAcos(-3) - RASTER_PI) <= tol);
    TESTS_ASSERT(rasterSqrt(144) == 12 && rasterSqrt(-1) == 0);
    const double inf = 1e308 * 10;
    TESTS_ASSERT(rasterSqrt(inf) == inf && rasterSqrt(1e300) == 1e150);
    // Correctly rounded: the root of an exact square is exact.
    for (uint32 i = 1; i < 90000000; i += 7919)
        TESTS_ASSERT(rasterSqrt((double)i * i) == i);
}

} // namespace

class cTestRasterMath : public cTestObject
{
public:
    virtual void test()
    {
        test_sine();
        test_sincos_bits();
        test_rounding();
        test_arcs();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterMath g_globalTestRasterMath;
