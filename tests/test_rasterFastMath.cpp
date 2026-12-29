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
#include "tests.h"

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

class cTestRasterFastMath : public cTestObject
{
public:
    virtual void test()
    {
        test_setting();
        test_exact_anchors();
        test_mul_exhaustive();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

} // namespace

// Instance test object
cTestRasterFastMath g_globalTestRasterFastMath;
