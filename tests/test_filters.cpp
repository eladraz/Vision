/*
 * Copyright (c) 2000-2007, Elad Raz. All rights reserved.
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
 * test_filters.cpp
 *
 * Test the layer filters: the Gaussian blur (cGaussianFilter) and the merge
 * of two layers (cMergeFilter), including the edge sizes.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "Vision/Layer.h"
#include "Vision/LayerObject.h"
#include "Vision/LayerFilter.h"
#include "Vision/filters/GaussianFilter.h"
#include "Vision/filters/MergeFilter.h"
#include "testUtils.h"
#include "tests.h"

class cTestFilters : public cTestObject
{
public:
    void test_gaussian_constant()
    {
        cLayer src(100, 80);
        src.fill(77);
        cLayerObject out(100, 80), mask(100, 80);
        cGaussianFilter filter(src);
        filter.doOperation(out, mask);
        for (uint32 i = 0; i < 100 * 80; i++)
        {
            TESTS_ASSERT_EQUAL(out.getData().getBuffer()[i], 77);
            TESTS_ASSERT_EQUAL(mask.getData().getBuffer()[i], 255);
        }
    }

    void test_gaussian_reference()
    {
        // The filter matches a plain integer 5x5 binomial reference, with the
        // border pixels clamped to the edge of the layer
        static const uint32 K[5] = { 1, 4, 6, 4, 1 };
        const uint32 W = 37, H = 23;
        uint32 seed = 12345;
        cLayer src(W, H);
        for (uint32 i = 0; i < W * H; i++)
        {
            src.getData().getBuffer()[i] = (uint8)nextRandom(seed);
        }
        cLayerObject out(W, H), mask(W, H);
        cGaussianFilter filter(src);
        filter.doOperation(out, mask);
        for (int y = 0; y < (int)H; y++)
        {
            for (int x = 0; x < (int)W; x++)
            {
                uint32 sum = 0;
                for (int l = 0; l < 5; l++)
                {
                    for (int k = 0; k < 5; k++)
                    {
                        int sy = y + l - 2; if (sy < 0) sy = 0; if (sy >= (int)H) sy = H - 1;
                        int sx = x + k - 2; if (sx < 0) sx = 0; if (sx >= (int)W) sx = W - 1;
                        sum += K[l] * K[k] * src.getData().getBuffer()[sy * W + sx];
                    }
                }
                TESTS_ASSERT_EQUAL(out.getData().getBuffer()[y * W + x], (sum + 128) >> 8);
            }
        }
    }

    void test_gaussian_impulse()
    {
        // A single 255 pixel in the middle of a black layer. Center = 36*255/256
        cLayer src(9, 9);
        src.getData().getBuffer()[4 * 9 + 4] = 255;
        cLayerObject out(9, 9), mask(9, 9);
        cGaussianFilter filter(src);
        filter.doOperation(out, mask);
        TESTS_ASSERT_EQUAL(out.getData().getBuffer()[4 * 9 + 4], 36);
        TESTS_ASSERT_EQUAL(out.getData().getBuffer()[4 * 9 + 5], 24);
        TESTS_ASSERT_EQUAL(out.getData().getBuffer()[4 * 9 + 6], 6);
    }

    void test_gaussian_chopped()
    {
        cLayer src(10, 10);
        src.fill(200);
        cLayerObject out(4, 3), mask(4, 3);
        cGaussianFilter filter(src);
        filter.doOperation(out, mask);
        for (uint32 i = 0; i < 12; i++)
        {
            TESTS_ASSERT_EQUAL(out.getData().getBuffer()[i], 200);
            TESTS_ASSERT_EQUAL(mask.getData().getBuffer()[i], 255);
        }
    }

    void test_merge()
    {
        const uint32 W = 16, H = 16;
        uint32 seed = 12345;
        cLayer s(W, H), d(W, H), sm(W, H), dm(W, H);
        for (uint32 i = 0; i < W * H; i++)
        {
            s.getData().getBuffer()[i]  = (uint8)nextRandom(seed);
            d.getData().getBuffer()[i]  = (uint8)nextRandom(seed);
            sm.getData().getBuffer()[i] = 255;
            dm.getData().getBuffer()[i] = 0;
        }
        cLayerObject so(s), dob(d), smo(sm), dmo(dm);

        // Destination alpha 0 -> output is the source (value and mask)
        cLayerObject out(W, H), om(W, H);
        cMergeFilter(so, smo, dob, dmo, 1.0).doOperation(out, om);
        for (uint32 i = 0; i < W * H; i++)
        {
            TESTS_ASSERT_EQUAL(out.getData().getBuffer()[i], s.getData().getBuffer()[i]);
            TESTS_ASSERT_EQUAL(om.getData().getBuffer()[i], 255);
        }

        // Destination alpha 255 (transparency 1) -> output is the destination
        cLayer fullMask(W, H);
        fullMask.fill(255);
        cLayerObject fmo(fullMask);
        cMergeFilter(so, smo, dob, fmo, 1.0).doOperation(out, om);
        for (uint32 i = 0; i < W * H; i++)
        {
            TESTS_ASSERT_EQUAL(out.getData().getBuffer()[i], d.getData().getBuffer()[i]);
            TESTS_ASSERT_EQUAL(om.getData().getBuffer()[i], 255);
        }

        // Transparency 0 -> output is the source
        cMergeFilter(so, smo, dob, fmo, 0.0).doOperation(out, om);
        for (uint32 i = 0; i < W * H; i++)
        {
            TESTS_ASSERT_EQUAL(out.getData().getBuffer()[i], s.getData().getBuffer()[i]);
        }

        // Source alpha 0 and no destination -> nothing visible: value 0, mask 0
        cLayer zero(W, H);
        cLayerObject zmo(zero);
        cMergeFilter(so, zmo, LAYEROBJECT_EMPTY, LAYEROBJECT_EMPTY, 1.0).doOperation(out, om);
        for (uint32 i = 0; i < W * H; i++)
        {
            TESTS_ASSERT_EQUAL(out.getData().getBuffer()[i], 0);
            TESTS_ASSERT_EQUAL(om.getData().getBuffer()[i], 0);
        }

        // Half alpha, no overflow: the values stay in range and the mask is the sum
        cLayer half(W, H);
        half.fill(128);
        cLayerObject hmo(half);
        cLayer src255(W, H);
        src255.fill(255);
        cLayer dst255(W, H);
        dst255.fill(255);
        cMergeFilter(cLayerObject(src255), hmo, cLayerObject(dst255), hmo, 2.0).doOperation(out, om);
        for (uint32 i = 0; i < W * H; i++)
        {
            TESTS_ASSERT_EQUAL(out.getData().getBuffer()[i], 255);
        }
    }

    void test_edge_sizes()
    {
        // Empty and one pixel layers are filtered without touching memory
        cLayer empty(0, 0);
        cLayerObject eo(0, 0), em(0, 0);
        cGaussianFilter(empty).doOperation(eo, em);

        cLayerObject o1(1, 1), m1(1, 1);
        cLayer one(1, 1);
        one.fill(42);
        cGaussianFilter(one).doOperation(o1, m1);
        TESTS_ASSERT_EQUAL(o1.getData().getBuffer()[0], 42);
    }

    // Perform the test
    virtual void test()
    {
        test_gaussian_constant();
        test_gaussian_reference();
        test_gaussian_impulse();
        test_gaussian_chopped();
        test_merge();
        test_edge_sizes();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};


// Instance test object
cTestFilters g_globalTestFilters;
