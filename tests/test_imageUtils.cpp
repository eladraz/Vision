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
 * test_imageUtils.cpp
 *
 * Test cImageUtilities: the grayscale and RGB images built from layers, and
 * the conversion of any image into a 24 or 32 bpp true-color image
 * (convertImage).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/sarray.h"
#include "Vision/Layer.h"
#include "Vision/LayerObject.h"
#include "Vision/ImageUtils.h"
#include "Vision/image/imageSpec.h"
#include "Vision/image/image.h"
#include "testUtils.h"
#include "tests.h"

/*
 * Pattern used by the bottom-up source image: pixel (x,y) of the logical
 * picture has these channels.
 */
static void patternOf(uint32 x, uint32 y,
                      channelFormat& red,
                      channelFormat& green,
                      channelFormat& blue)
{
    red   = (channelFormat)(x * 50 + y * 7);
    green = (channelFormat)(100 + x * 3 + y);
    blue  = (channelFormat)(200 - y * 10 - x);
}

class cTestImageUtils : public cTestObject
{
public:
    void test_greyscale_and_rgb_from_layers()
    {
        cLayer r(7, 5), g(7, 5), b(7, 5);
        for (uint32 i = 0; i < 35; i++)
        {
            r.getData().getBuffer()[i] = (uint8)(i * 3);
            g.getData().getBuffer()[i] = (uint8)(i * 5);
            b.getData().getBuffer()[i] = (uint8)(255 - i);
        }
        cLayerObject lr(r), lg(g), lb(b), lgrey(r);
        cImage grey, rgb;
        cImageUtilities::buildGreyscaleImage(lgrey, grey);
        cImageUtilities::buildRgbImage(lr, lg, lb, rgb);
        for (uint32 y = 0; y < 5; y++)
        {
            for (uint32 x = 0; x < 7; x++)
            {
                color c;
                rgb.getPixel(x, y, c);
                TESTS_ASSERT_EQUAL(grey.getPixel(x, y), r.getData().getBuffer()[y * 7 + x]);
                TESTS_ASSERT_EQUAL(c.red, r.getData().getBuffer()[y * 7 + x]);
                TESTS_ASSERT_EQUAL(c.green, g.getData().getBuffer()[y * 7 + x]);
                TESTS_ASSERT_EQUAL(c.blue, b.getData().getBuffer()[y * 7 + x]);
            }
        }
    }

    void test_convert_to_32bpp()
    {
        // A bottom-up 24 bpp image: the converted image is top-down and
        // every pixel keeps its logical position and color
        cImage image;
        image.createNewImage(3, 2, 24, 4);
        image.imageDirection = true;
        for (uint32 y = 0; y < 2; y++)
        {
            for (uint32 x = 0; x < 3; x++)
            {
                channelFormat r, g, b;
                patternOf(x, y, r, g, b);
                image.putPixel(x, y, makeColor(r, g, b));
            }
        }

        cImage converted;
        cImageUtilities::convertImage(image, converted, 32);
        TESTS_ASSERT_EQUAL(converted.imageBitsPerPixel, 32u);
        TESTS_ASSERT_EQUAL(converted.imageBytePerLine, 12u);
        TESTS_ASSERT_EQUAL(converted.imageWidth, 3u);
        TESTS_ASSERT_EQUAL(converted.imageHeight, 2u);
        TESTS_ASSERT(!converted.imageDirection);
        for (uint32 y = 0; y < 2; y++)
        {
            for (uint32 x = 0; x < 3; x++)
            {
                channelFormat er, eg, eb;
                patternOf(x, y, er, eg, eb);
                color c;
                converted.getPixel(x, y, c);
                TESTS_ASSERT_EQUAL(c.red, er);
                TESTS_ASSERT_EQUAL(c.green, eg);
                TESTS_ASSERT_EQUAL(c.blue, eb);
            }
        }
    }

    void test_convert_byte_layout()
    {
        // 24 bpp rows are padded to 4 bytes; the pixels are stored B, G, R
        cImage image;
        image.createNewImage(1, 1, 24, 4);
        image.putPixel(0, 0, makeColor(1, 2, 3));

        cImage converted;
        cImageUtilities::convertImage(image, converted, 24);
        TESTS_ASSERT_EQUAL(converted.imageBytePerLine, 4u);
        TESTS_ASSERT_EQUAL(converted.imageBits.getSize(), 4u);
        const uint8* line = converted.getLine(0);
        TESTS_ASSERT_EQUAL(line[0], 3);
        TESTS_ASSERT_EQUAL(line[1], 2);
        TESTS_ASSERT_EQUAL(line[2], 1);

        // A 32 bpp result stores the alpha after the three colors
        cImageUtilities::convertImage(image, converted, 32);
        TESTS_ASSERT_EQUAL(converted.imageBytePerLine, 4u);
        TESTS_ASSERT_EQUAL(converted.getLine(0)[3], 0);
    }

    void test_convert_palette_to_32bpp()
    {
        cImage image;
        image.createNewImage(2, 1, 8, 4);
        color* palette = image.imagePalette.getBuffer();
        palette[10].red = 1;
        palette[10].green = 2;
        palette[10].blue = 3;
        image.getLine(0)[1] = 10;

        cImage converted;
        cImageUtilities::convertImage(image, converted, 32);
        TESTS_ASSERT_EQUAL(converted.imageBitsPerPixel, 32u);
        color c;
        converted.getPixel(1, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 1);
        TESTS_ASSERT_EQUAL(c.green, 2);
        TESTS_ASSERT_EQUAL(c.blue, 3);
    }

    void test_convert_16bpp_scales_channels()
    {
        // 5-6-5 pixels are scaled to 0..255 by getPixel, then stored as 24 bpp
        cImage image;
        image.createNewImage(4, 1, 16, 4);
        image.putPixel(0, 0, 0xF800);
        image.putPixel(1, 0, 0x07E0);
        image.putPixel(2, 0, 0x001F);
        image.putPixel(3, 0, 0xFFFF);

        cImage converted;
        cImageUtilities::convertImage(image, converted, 24);
        color c;
        converted.getPixel(0, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 255);
        TESTS_ASSERT_EQUAL(c.green, 0);
        TESTS_ASSERT_EQUAL(c.blue, 0);
        converted.getPixel(1, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 0);
        TESTS_ASSERT_EQUAL(c.green, 255);
        TESTS_ASSERT_EQUAL(c.blue, 0);
        converted.getPixel(2, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 0);
        TESTS_ASSERT_EQUAL(c.green, 0);
        TESTS_ASSERT_EQUAL(c.blue, 255);
        converted.getPixel(3, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 255);
        TESTS_ASSERT_EQUAL(c.green, 255);
        TESTS_ASSERT_EQUAL(c.blue, 255);
    }

    void test_convert_32bpp_is_noop()
    {
        // Converting a 32 bpp picture to 32 bpp in place keeps every pixel
        cImage image;
        image.createNewImage(2, 2, 32, 4);
        image.putPixel(1, 1, makeColor(9, 8, 7));
        cImageUtilities::convertImage(image, image, 32);
        TESTS_ASSERT_EQUAL(image.imageBitsPerPixel, 32u);
        color c;
        image.getPixel(1, 1, c);
        TESTS_ASSERT_EQUAL(c.red, 9);
        TESTS_ASSERT_EQUAL(c.green, 8);
        TESTS_ASSERT_EQUAL(c.blue, 7);
    }

    void test_convert_rejects_other_depths()
    {
        cImage image;
        image.createNewImage(2, 2, 8, 4);
        cImage converted;
        TESTS_EXCEPTION(cImageUtilities::convertImage(image, converted, 8));
        TESTS_EXCEPTION(cImageUtilities::convertImage(image, converted, 16));
        TESTS_EXCEPTION(cImageUtilities::convertImage(image, converted, 1));
        TESTS_EXCEPTION(cImageUtilities::convertImage(image, converted, 0));
    }

    // Perform the test
    virtual void test()
    {
        test_greyscale_and_rgb_from_layers();
        test_convert_to_32bpp();
        test_convert_byte_layout();
        test_convert_palette_to_32bpp();
        test_convert_16bpp_scales_channels();
        test_convert_32bpp_is_noop();
        test_convert_rejects_other_depths();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};


// Instance test object
cTestImageUtils g_globalTestImageUtils;
