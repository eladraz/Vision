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
 * test_layer.cpp
 *
 * Test the cLayer class: the iterator over the whole layer, its order and its
 * bounds.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "Vision/Layer.h"
#include "tests.h"

class cTestLayer : public cTestObject
{
public:
    void test_layer_iterator()
    {
        cLayer layer(5, 4);
        uint8 v = 0;
        for (cLayer::iterator it = layer.begin(); it != layer.end(); ++it)
        {
            *it = v++;
        }

        uint32 count = 0;
        bool ordered = true;
        for (cLayer::iterator it = layer.begin(); it != layer.end(); ++it, count++)
        {
            if (*it != count)
            {
                ordered = false;
            }
        }
        TESTS_ASSERT_EQUAL(count, 20u);
        TESTS_ASSERT(ordered);

        // The end position cannot be dereferenced
        TESTS_EXCEPTION((void)*layer.end());

        // Stepping back from the end reaches the last pixel
        cLayer::iterator back = layer.end();
        back.prev();
        TESTS_ASSERT_EQUAL(*back, 19);
    }

    // Perform the test
    virtual void test()
    {
        test_layer_iterator();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};


// Instance test object
cTestLayer g_globalTestLayer;
