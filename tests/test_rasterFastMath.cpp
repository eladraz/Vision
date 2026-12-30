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
 * test_rasterFastMath.cpp
 *
 * The VISION_FAST_MATH approximations against their exact references, measured over
 * the whole input domain or random inputs, and checked against the bounds of
 * Include/Vision/raster/internal/rasterFastMath.h. The file is compiled in both
 * configurations:
 *   - the setting of the library must equal the setting of this build
 *     (rasterFastMathEnabled() against the macro): otherwise the run fails at once;
 *   - OFF: the exact arithmetic is exact (the blend reference and the anchors);
 *   - ON: the measured maximum errors are printed and asserted within the stated bounds.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/internal/rasterFastMath.h"
#include "Vision/raster/internal/rasterGradient.h"
#include "tests.h"
#include <math.h>

namespace {

#if VISION_FAST_MATH
const bool EXPECT_FAST = true;
#else
const bool EXPECT_FAST = false;
#endif

// The setting of the library and of this build must agree.
void test_setting()
{
    TESTS_ASSERT(rasterFastMathEnabled() == EXPECT_FAST);
}

// The exact product, as the reference of every approximation: its anchors are the
// hand computed values of the exact arithmetic, in both configurations.
void test_exact_anchors()
{
    TESTS_ASSERT(rasterMulUn8Exact(0x80, 0x80) == 0x40);
    TESTS_ASSERT(rasterMulUn8Exact(0xFF, 0x7F) == 0x7F);
    TESTS_ASSERT(rasterMulUn8Exact(0x7F, 0x80) == 0x40);
    TESTS_ASSERT(rasterMulUn8Exact(0xFF, 0xFF) == 0xFF);
    TESTS_ASSERT(rasterMulUn8Exact(0x12, 0x00) == 0x00);
}

// Over all 65536 operand pairs: the exact reference is the rounded product, the one of
// the scalar kernels. OFF: rasterMulUn8() is that reference bit for bit.
// ON: rasterMulUn8() is within RASTER_FAST_MUL_MAX_ERROR of it, and the identities hold.
void test_mul_exhaustive()
{
    uint32 maxError = 0;
    uint32 countDiffering = 0;
    for (uint32 a = 0; a < 256; a++)
    {
        for (uint32 b = 0; b < 256; b++)
        {
            uint32 exact = rasterMulUn8Exact(a, b);
            uint32 got = rasterMulUn8(a, b);
            uint32 err = (got > exact) ? (got - exact) : (exact - got);
            if (err != 0)
                countDiffering++;
            if (err > maxError)
                maxError = err;
            if (!EXPECT_FAST)
                TESTS_ASSERT(got == exact);
        }
    }
    cout << "rasterFastMath: blend max |fast - exact| = " << maxError << " level(s), "
         << countDiffering << " of 65536 products differ" << endl;
    TESTS_ASSERT(maxError <= (EXPECT_FAST ? RASTER_FAST_MUL_MAX_ERROR : 0));

    // Identities that the opaque and transparent shortcuts depend on: exact in both.
    for (uint32 x = 0; x < 256; x++)
    {
        TESTS_ASSERT(rasterMulUn8(x, 255) == x);
        TESTS_ASSERT(rasterMulUn8(255, x) == x);
        TESTS_ASSERT(rasterMulUn8(x, 0) == 0);
        TESTS_ASSERT(rasterMulUn8(0, x) == 0);
    }
    TESTS_ASSERT(rasterMulUn8(255, 255) == 255);
}

// Deterministic 64 bit generator (xorshift) for the random inputs of the numeric checks.
uint64 nextWord(uint64& state)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

// A double in [-scale, scale): 53 random bits, signed.
double randomValue(uint64& state, double scale)
{
    uint64 w = nextWord(state);
    int64 m = (int64)(w >> 11) - ((int64)1 << 52);
    return ((double)m / (double)((int64)1 << 52)) * scale;
}

// The gradient numeric helpers: the hardware square root against the exact iteration, and
// the eight-term arc tangent against the 40-term series, in turns. Measured and asserted
// only when the approximations are on.
void test_gradient_helpers()
{
    uint64 state = 0x9E3779B97F4A7C15ull;
    const double TWO_PI = 6.28318530717958647692;
    double maxRelSqrt = 0.0;
    double maxTurns = 0.0;
    const uint32 SAMPLES = 200000;
    for (uint32 i = 0; i < SAMPLES; i++)
    {
        // The radicands of the radial sampler are discriminants: any non-negative value.
        double v = randomValue(state, 1.0e6);
        if (v < 0.0)
            v = -v;
        double exact = rasterGradientSqrt(v);
        double fast = rasterGradientSqrtFast(v);
        if (exact > 0.0)
        {
            double rel = fabs(fast - exact) / exact;
            if (rel > maxRelSqrt)
                maxRelSqrt = rel;
        }

        double y = randomValue(state, 4.0);
        double x = randomValue(state, 4.0);
        if ((i % 16) == 0)
            x = 0.0;
        if ((i % 16) == 1)
            y = 0.0;
        double da = fabs(rasterGradientAtan2Fast(y, x) - rasterGradientAtan2(y, x));
        double turns = da / TWO_PI;
        if (turns > maxTurns)
            maxTurns = turns;
    }
    // Zero and sign cases: both return 0 at the origin, and the quadrants agree exactly with
    // the reference.
    TESTS_ASSERT(rasterGradientSqrtFast(0.0) == 0.0);
    TESTS_ASSERT(rasterGradientSqrtFast(-1.0) == 0.0);
    TESTS_ASSERT(rasterGradientAtan2Fast(0.0, 0.0) == 0.0);
    TESTS_ASSERT(rasterGradientAtan2Fast(1.0, 0.0) > 1.5 && rasterGradientAtan2Fast(1.0, 0.0) < 1.6);
    // The stream has no floating point output: the measured values are printed scaled.
    cout << "rasterFastMath: sqrt max relative error " << (uint64)(maxRelSqrt * 1.0e18)
         << " e-18; atan2 max error " << (uint64)(maxTurns * 1.0e12) << " e-12 turns = "
         << (uint64)(maxTurns * 65536.0 * 1.0e6) << " e-6 units of t; " << SAMPLES << " samples" << endl;
    if (EXPECT_FAST)
    {
        TESTS_ASSERT(maxRelSqrt <= 1.0e-15);
        TESTS_ASSERT(maxTurns <= RASTER_FAST_ATAN_MAX_ERROR_TURNS);
        TESTS_ASSERT(maxTurns * 65536.0 <= RASTER_FAST_ATAN_MAX_ERROR_T);
    }
}

class cTestRasterFastMath : public cTestObject
{
public:
    virtual void test()
    {
        test_setting();
        test_exact_anchors();
        test_mul_exhaustive();
        test_gradient_helpers();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

} // namespace

// Instance test object
cTestRasterFastMath g_globalTestRasterFastMath;
