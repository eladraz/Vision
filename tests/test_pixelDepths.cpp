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
 * test_pixelDepths.cpp
 *
 * Test the pixel packing of every bit depth (1 to 32 bits per pixel): values
 * written with putPixel(x, y, pixelFormat) must read back the same, through
 * getPixel, the iterators and the color translation.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/sarray.h"
#include "xStl/stream/fileStream.h"
#include "Vision/image/imageSpec.h"
#include "Vision/image/image.h"
#include "Vision/image/imageBmp.h"
#include "testUtils.h"
#include "tests.h"

#define KATIE_BMP  XSTL_STRING("data/katie.bmp")

/*
 * Write pseudo-random values into a w x h image of the given depth, then read
 * them back with getPixel and with the iterators.
 */
static void checkPackingDepth(uint8 depth, uint32 w, uint32 h, uint32& seed)
{
    cImage img;
    img.createNewImage(w, h, depth, 1, true);
    uint32 maxValue = (depth >= 32) ? 0xFFFFFFFFu : ((1u << depth) - 1);
    if (depth == 24) maxValue = 0xFFFFFF;

    // Fill with pseudo random values, then check every pixel
    uint32 expected[64][64];
    for (uint32 y = 0; y < h; y++)
    {
        for (uint32 x = 0; x < w; x++)
        {
            uint32 v = ((nextRandom(seed) << 16) ^ nextRandom(seed)) & maxValue;
            expected[y][x] = v;
            img.putPixel(x, y, v);
        }
    }
    for (uint32 y = 0; y < h; y++)
    {
        for (uint32 x = 0; x < w; x++)
        {
            TESTS_ASSERT_EQUAL(img.getPixel(x, y), expected[y][x]);
        }
    }

    // Iterators must see the same values
    cImage::iterator it = img.begin();
    for (uint32 y = 0; y < h; y++)
    {
        for (uint32 x = 0; x < w; x++)
        {
            TESTS_ASSERT_EQUAL(it.value().value(), expected[y][x]);
            ++it;
        }
    }
    TESTS_ASSERT(it == img.end());
}

/*
 * Read the value of the end iterator, which must throw.
 */
static void readEndPixel(cImage& img)
{
    cImage::iterator end = img.end();
    end.value();
}

class cTestPixelDepths : public cTestObject
{
public:
    void test_packing_all_depths()
    {
        uint32 seed = 12345;
        checkPackingDepth(1, 13, 3, seed);
        checkPackingDepth(2, 13, 3, seed);
        checkPackingDepth(4, 13, 3, seed);
        checkPackingDepth(8, 13, 3, seed);
        checkPackingDepth(16, 13, 3, seed);
        checkPackingDepth(24, 13, 3, seed);
        checkPackingDepth(32, 13, 3, seed);
    }

    void test_translate()
    {
        // 16 bpp (5-6-5): every channel is scaled to 0..255
        cImage img16;
        img16.createNewImage(4, 1, 16, 1, true);
        img16.putPixel(0, 0, 0xFFFF);
        img16.putPixel(1, 0, 0xF800);
        img16.putPixel(2, 0, 0x0000);
        color c;
        img16.getPixel(0, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 255);
        TESTS_ASSERT_EQUAL(c.green, 255);
        TESTS_ASSERT_EQUAL(c.blue, 255);
        img16.getPixel(1, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 255);
        TESTS_ASSERT_EQUAL(c.green, 0);
        TESTS_ASSERT_EQUAL(c.blue, 0);
        img16.getPixel(2, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 0);
        TESTS_ASSERT_EQUAL(c.green, 0);
        TESTS_ASSERT_EQUAL(c.blue, 0);

        // 24 bpp: the packed value is 0x00RRGGBB
        cImage img24;
        img24.createNewImage(3, 1, 24, 1, true);
        img24.putPixel(0, 0, 0x00112233);
        img24.getPixel(0, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 0x11);
        TESTS_ASSERT_EQUAL(c.green, 0x22);
        TESTS_ASSERT_EQUAL(c.blue, 0x33);
        TESTS_ASSERT_EQUAL(c.alpha, 0);

        // 1 bpp palette: MSB-first packing and palette lookup
        cImage pal;
        pal.createNewImage(2, 1, 1, 1, true);
        pal.imagePalette[1].red = 9;
        pal.imagePalette[1].green = 8;
        pal.imagePalette[1].blue = 7;
        pal.putPixel(1, 0, 1);
        pal.getPixel(1, 0, c);
        TESTS_ASSERT_EQUAL(pal.getPixel(0, 0), 0u);
        TESTS_ASSERT_EQUAL(pal.getPixel(1, 0), 1u);
        TESTS_ASSERT_EQUAL(c.red, 9);
        TESTS_ASSERT_EQUAL(c.green, 8);
        TESTS_ASSERT_EQUAL(c.blue, 7);
    }

    void test_bounds_and_depth()
    {
        cImage img;
        img.createNewImage(4, 3, 8, 4, true);
        TESTS_EXCEPTION(img.getPixel(4, 0));
        TESTS_EXCEPTION(img.putPixel(0, 3, 1));
        TESTS_EXCEPTION(readEndPixel(img));
        TESTS_EXCEPTION(img.createNewImage(4, 4, 3));
    }

    void test_iterator_bottom_up()
    {
        // The iterator walks the logical rows, so a bottom-up BMP is read top
        // to bottom like getPixel
        cBMPImage img;
        cFileStream fs(KATIE_BMP);
        img.loadBMP(fs);
        uint32 count = 0;
        cImage::iterator it = img.begin();
        cImage::iterator last = img.at(img.imageWidth - 1, img.imageHeight - 1);
        for (uint32 y = 0; y < img.imageHeight; y++)
        {
            for (uint32 x = 0; x < img.imageWidth; x++)
            {
                count++;
                TESTS_ASSERT_EQUAL(it.value().value(), img.getPixel(x, y));
                ++it;
            }
        }
        TESTS_ASSERT(it == img.end());
        TESTS_ASSERT_EQUAL(count, img.imageWidth * img.imageHeight);

        // Walking backwards from the last pixel reaches the first one
        cImage::iterator back = last;
        uint32 backCount = 1;
        while (!(back == img.begin()))
        {
            back.prev();
            backCount++;
        }
        TESTS_ASSERT_EQUAL(backCount, count);
    }

    // Perform the test
    virtual void test()
    {
        test_packing_all_depths();
        test_translate();
        test_bounds_and_depth();
        test_iterator_bottom_up();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};


// Instance test object
cTestPixelDepths g_globalTestPixelDepths;
