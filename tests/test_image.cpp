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
 * test_image.cpp
 *
 * Test the cImage class: creation, the row layout (top-down and bottom-up),
 * pixel access by index and by color, resizing and the color packing of
 * putPixel for every depth.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/sarray.h"
#include "Vision/image/imageSpec.h"
#include "Vision/image/image.h"
#include "testUtils.h"
#include "tests.h"

/*
 * Deterministic test pattern. The values are different for every pixel and
 * every channel, so a wrong byte order or row is always visible.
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

class cTestImage : public cTestObject
{
public:
    void test_create_8bpp()
    {
        cImage image;
        image.createNewImage(10, 5, 8, 4);
        TESTS_ASSERT_EQUAL(image.imageWidth, 10u);
        TESTS_ASSERT_EQUAL(image.imageHeight, 5u);
        TESTS_ASSERT_EQUAL(image.imageBitsPerPixel, 8u);
        // 10 bytes per row are padded to a multiple of 4
        TESTS_ASSERT_EQUAL(image.imageBytePerLine, 12u);
        TESTS_ASSERT_EQUAL(image.imageBits.getSize(), 60u);
        TESTS_ASSERT(!image.imageDirection);

        // 8 bits per pixel images get a gray-scale palette
        TESTS_ASSERT_EQUAL(image.imagePalette.getSize(), 256u);
        const color* palette = image.imagePalette.getBuffer();
        for (uint32 i = 0; i < 256; i++)
        {
            TESTS_ASSERT_EQUAL(palette[i].red, i);
            TESTS_ASSERT_EQUAL(palette[i].green, i);
            TESTS_ASSERT_EQUAL(palette[i].blue, i);
        }

        // Pixels are cleared to zero
        for (uint32 i = 0; i < 60; i++)
        {
            TESTS_ASSERT_EQUAL(image.imageBits.getBuffer()[i], 0);
        }
    }

    void test_create_24_32bpp()
    {
        cImage rgb;
        rgb.createNewImage(3, 2, 24, 4);
        // 9 bytes per row are padded to 12
        TESTS_ASSERT_EQUAL(rgb.imageBytePerLine, 12u);
        TESTS_ASSERT_EQUAL(rgb.imageBits.getSize(), 24u);
        TESTS_ASSERT_EQUAL(rgb.imagePalette.getSize(), 0u);

        cImage exact;
        exact.createNewImage(4, 2, 24, 4);
        // Already a multiple of 4: no padding
        TESTS_ASSERT_EQUAL(exact.imageBytePerLine, 12u);

        cImage argb;
        argb.createNewImage(3, 2, 32, 4);
        TESTS_ASSERT_EQUAL(argb.imageBytePerLine, 12u);
        TESTS_ASSERT_EQUAL(argb.imageBits.getSize(), 24u);
        TESTS_ASSERT_EQUAL(argb.imagePalette.getSize(), 0u);
    }

    void test_create_invalid_format()
    {
        cImage image;
        TESTS_EXCEPTION(image.createNewImage(10, 10, 15));
        TESTS_EXCEPTION(image.createNewImage(10, 10, 3));
        TESTS_EXCEPTION(image.createNewImage(10, 10, 12));
        TESTS_EXCEPTION(image.createNewImage(10, 10, 0));
        TESTS_EXCEPTION(image.createNewImage(10, 10, 8, 0));

        // Every supported bit count is accepted
        static const uint8 depths[] = {1, 2, 4, 8, 16, 24, 32};
        for (uint32 i = 0; i < sizeof(depths) / sizeof(depths[0]); i++)
        {
            image.createNewImage(10, 10, depths[i]);
            TESTS_ASSERT_EQUAL(image.imageBitsPerPixel, (uint32)depths[i]);
        }
    }

    void test_create_empty()
    {
        cImage none;
        TESTS_ASSERT_EQUAL(none.imageWidth, 0u);
        TESTS_ASSERT_EQUAL(none.imageHeight, 0u);
        TESTS_ASSERT_EQUAL(none.imageBits.getSize(), 0u);

        cImage empty;
        empty.createNewImage(0, 0, 24);
        TESTS_ASSERT_EQUAL(empty.imageBits.getSize(), 0u);
        TESTS_ASSERT_EQUAL(empty.imageBytePerLine, 0u);
    }

    void test_line_direction()
    {
        cImage image;
        image.createNewImage(4, 3, 24, 4);
        uint8* base = image.imageBits.getBuffer();

        // Top-down: row 0 is the first row in memory
        TESTS_ASSERT(image.getLine(0) == base);
        TESTS_ASSERT(image.getLine(2) == base + 24);

        // Bottom-up: row 0 is the last row in memory
        image.imageDirection = true;
        TESTS_ASSERT(image.getLine(0) == base + 24);
        TESTS_ASSERT(image.getLine(2) == base);

        // A pixel at logical (1,0) lands in the last row in memory
        image.putPixel(1, 0, makeColor(0x80, 0x40, 0x20));
        TESTS_ASSERT_EQUAL(base[24 + 3], 0x20);   // B
        TESTS_ASSERT_EQUAL(base[24 + 4], 0x40);   // G
        TESTS_ASSERT_EQUAL(base[24 + 5], 0x80);   // R
        color c;
        image.getPixel(1, 0, c);
        TESTS_ASSERT_EQUAL(c.red, 0x80);
        TESTS_ASSERT_EQUAL(c.green, 0x40);
        TESTS_ASSERT_EQUAL(c.blue, 0x20);

        // Rows past the image height are rejected
        TESTS_EXCEPTION(image.getLine(3));
    }

    void test_pixel_24bpp()
    {
        cImage image;
        image.createNewImage(4, 3, 24, 4);

        // Byte order in memory is B, G, R
        image.putPixel(0, 0, makeColor(0x11, 0x22, 0x33));
        uint8* row = image.getLine(0);
        TESTS_ASSERT_EQUAL(row[0], 0x33);
        TESTS_ASSERT_EQUAL(row[1], 0x22);
        TESTS_ASSERT_EQUAL(row[2], 0x11);

        // Round trip of several colors, every pixel must stay independent
        static const channelFormat colors[][3] = {
            {0, 0, 0}, {255, 255, 255}, {1, 2, 3}, {255, 0, 128}, {10, 200, 30}};
        for (uint32 c = 0; c < sizeof(colors) / sizeof(colors[0]); c++)
        {
            for (uint32 y = 0; y < 3; y++)
            {
                for (uint32 x = 0; x < 4; x++)
                {
                    image.putPixel(x, y, makeColor(colors[c][0], colors[c][1], colors[c][2]));
                    color rgba;
                    image.getPixel(x, y, rgba);
                    TESTS_ASSERT_EQUAL(rgba.red, colors[c][0]);
                    TESTS_ASSERT_EQUAL(rgba.green, colors[c][1]);
                    TESTS_ASSERT_EQUAL(rgba.blue, colors[c][2]);
                }
            }
        }
    }

    void test_pixel_32bpp()
    {
        cImage image;
        image.createNewImage(3, 2, 32, 4);
        image.putPixel(2, 1, makeColor(0xAA, 0xBB, 0xCC));

        const uint8* line = image.getLine(1);
        TESTS_ASSERT_EQUAL(line[8], 0xCC);   // B
        TESTS_ASSERT_EQUAL(line[9], 0xBB);   // G
        TESTS_ASSERT_EQUAL(line[10], 0xAA);  // R
        TESTS_ASSERT_EQUAL(line[11], 0);     // alpha stays zero

        color rgba;
        image.getPixel(2, 1, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 0xAA);
        TESTS_ASSERT_EQUAL(rgba.green, 0xBB);
        TESTS_ASSERT_EQUAL(rgba.blue, 0xCC);

        image.getPixel(0, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 0);
        TESTS_ASSERT_EQUAL(rgba.green, 0);
        TESTS_ASSERT_EQUAL(rgba.blue, 0);
    }

    void test_pixel_8bpp()
    {
        cImage image;
        image.createNewImage(4, 2, 8, 4);

        // The default palette is gray, so a gray pixel maps to its own index
        image.putPixel(0, 0, makeColor(200, 200, 200));
        TESTS_ASSERT_EQUAL(image.getLine(0)[0], 200);
        color rgba;
        image.getPixel(0, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 200);
        TESTS_ASSERT_EQUAL(rgba.green, 200);
        TESTS_ASSERT_EQUAL(rgba.blue, 200);

        // Pure red is closest to gray 85: minimizes (255-g)^2 + 2*g^2
        image.putPixel(1, 0, makeColor(255, 0, 0));
        image.getPixel(1, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 85);
        TESTS_ASSERT_EQUAL(rgba.green, 85);
        TESTS_ASSERT_EQUAL(rgba.blue, 85);

        // A custom palette entry is chosen when it is the closest one
        color* palette = image.imagePalette.getBuffer();
        palette[7].red = 255;
        palette[7].green = 0;
        palette[7].blue = 0;
        image.putPixel(2, 0, makeColor(250, 5, 5));
        TESTS_ASSERT_EQUAL(image.getLine(0)[2], 7);
        image.getPixel(2, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 255);
        TESTS_ASSERT_EQUAL(rgba.green, 0);
        TESTS_ASSERT_EQUAL(rgba.blue, 0);
    }

    void test_pixel_bounds()
    {
        cImage image;
        image.createNewImage(4, 3, 24, 4);
        color rgba;
        TESTS_EXCEPTION(image.getPixel(4, 0, rgba));
        TESTS_EXCEPTION(image.getPixel(0, 3, rgba));
        TESTS_EXCEPTION(image.putPixel(4, 0, makeColor(1, 2, 3)));
        TESTS_EXCEPTION(image.putPixel(0, 3, makeColor(1, 2, 3)));
    }

    void test_putpixel_16bpp_packing()
    {
        // 5-6-5 packing: the channels are scaled to the bits of each mask
        cImage image;
        image.createNewImage(4, 1, 16, 4);
        image.putPixel(0, 0, makeColor(255, 255, 255));
        image.putPixel(1, 0, makeColor(255, 0, 0));
        image.putPixel(2, 0, makeColor(0, 255, 0));
        image.putPixel(3, 0, makeColor(0, 0, 255));
        TESTS_ASSERT_EQUAL(image.getPixel(0, 0), 0xFFFFu);
        TESTS_ASSERT_EQUAL(image.getPixel(1, 0), 0xF800u);
        TESTS_ASSERT_EQUAL(image.getPixel(2, 0), 0x07E0u);
        TESTS_ASSERT_EQUAL(image.getPixel(3, 0), 0x001Fu);

        color rgba;
        image.getPixel(2, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 0);
        TESTS_ASSERT_EQUAL(rgba.green, 255);
        TESTS_ASSERT_EQUAL(rgba.blue, 0);
    }

    void test_putpixel_32bpp_alpha()
    {
        cImage image;
        image.createNewImage(2, 1, 32, 4);
        color rgba = makeColor(0x12, 0x34, 0x56);
        rgba.alpha = 0x80;
        image.putPixel(1, 0, rgba);

        // Pixel 1 occupies bytes 4..7 as B, G, R, A
        const uint8* line = image.getLine(0);
        TESTS_ASSERT_EQUAL(line[4], 0x56);
        TESTS_ASSERT_EQUAL(line[5], 0x34);
        TESTS_ASSERT_EQUAL(line[6], 0x12);
        TESTS_ASSERT_EQUAL(line[7], 0x80);

        image.getPixel(1, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 0x12);
        TESTS_ASSERT_EQUAL(rgba.green, 0x34);
        TESTS_ASSERT_EQUAL(rgba.blue, 0x56);
        TESTS_ASSERT_EQUAL(rgba.alpha, 0x80);
    }

    void test_putpixel_palette_depths()
    {
        // 1 bit per pixel: the default palette is black and white
        cImage image;
        image.createNewImage(4, 1, 1, 4);
        image.putPixel(0, 0, makeColor(200, 200, 200));
        image.putPixel(1, 0, makeColor(10, 10, 10));
        TESTS_ASSERT_EQUAL(image.getPixel(0, 0), 1u);
        TESTS_ASSERT_EQUAL(image.getPixel(1, 0), 0u);

        // Two identical palette entries: the first one wins the tie
        color* palette = image.imagePalette.getBuffer();
        palette[0] = makeColor(100, 100, 100);
        palette[1] = makeColor(100, 100, 100);
        image.putPixel(2, 0, makeColor(100, 100, 100));
        TESTS_ASSERT_EQUAL(image.getPixel(2, 0), 0u);

        // A palette image without a palette cannot store a color
        cImage noPalette;
        noPalette.createNewImage(2, 1, 8, 4, false);
        TESTS_EXCEPTION(noPalette.putPixel(0, 0, makeColor(1, 2, 3)));
    }

    void test_pixel_iterator_color()
    {
        // The iterator reads the same pixels as getPixel(x, y, color&)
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
        cImage::iterator it = image.begin();
        for (uint32 y = 0; y < 2; y++)
        {
            for (uint32 x = 0; x < 3; x++)
            {
                color rgba;
                image.getPixel(x, y, rgba);
                TESTS_ASSERT_EQUAL(it.value().value(), (pixelFormat)((rgba.red << 16) |
                                                      (rgba.green << 8) | rgba.blue));
                ++it;
            }
        }
    }

    void test_resize_upscale()
    {
        // 2x2 -> 4x4, nearest neighbor: every source pixel becomes a 2x2 block
        cImage image;
        image.createNewImage(2, 2, 24, 4);
        image.putPixel(0, 0, makeColor(10, 0, 0));
        image.putPixel(1, 0, makeColor(20, 0, 0));
        image.putPixel(0, 1, makeColor(30, 0, 0));
        image.putPixel(1, 1, makeColor(40, 0, 0));

        image.resize(4, 4);
        TESTS_ASSERT_EQUAL(image.imageWidth, 4u);
        TESTS_ASSERT_EQUAL(image.imageHeight, 4u);
        TESTS_ASSERT_EQUAL(image.imageBytePerLine, 12u);
        TESTS_ASSERT_EQUAL(image.imageBits.getSize(), 48u);

        color rgba;
        image.getPixel(0, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 10);
        image.getPixel(1, 1, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 10);
        image.getPixel(2, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 20);
        image.getPixel(3, 1, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 20);
        image.getPixel(0, 2, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 30);
        image.getPixel(1, 3, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 30);
        image.getPixel(2, 2, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 40);
        image.getPixel(3, 3, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 40);
    }

    void test_resize_downscale()
    {
        // 4x4 -> 2x2: destination (x,y) samples source (2x,2y)
        cImage image;
        image.createNewImage(4, 4, 24, 4);
        for (uint32 y = 0; y < 4; y++)
        {
            for (uint32 x = 0; x < 4; x++)
            {
                image.putPixel(x, y, makeColor((channelFormat)(16 * y + x), 0, 0));
            }
        }

        image.resize(2, 2);
        TESTS_ASSERT_EQUAL(image.imageWidth, 2u);
        TESTS_ASSERT_EQUAL(image.imageHeight, 2u);

        color rgba;
        image.getPixel(0, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 0);
        image.getPixel(1, 0, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 2);
        image.getPixel(0, 1, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 32);
        image.getPixel(1, 1, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 34);
    }

    void test_resize_keeps_direction_and_palette()
    {
        cImage image;
        image.createNewImage(2, 2, 24, 4);
        image.imageDirection = true;
        image.putPixel(0, 0, makeColor(10, 0, 0));
        image.putPixel(1, 0, makeColor(20, 0, 0));
        image.putPixel(0, 1, makeColor(30, 0, 0));
        image.putPixel(1, 1, makeColor(40, 0, 0));

        image.resize(4, 4);
        TESTS_ASSERT(image.imageDirection);
        color rgba;
        image.getPixel(1, 1, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 10);
        image.getPixel(3, 3, rgba);
        TESTS_ASSERT_EQUAL(rgba.red, 40);

        // Palette images keep their palette
        cImage gray;
        gray.createNewImage(2, 2, 8, 4);
        gray.resize(5, 3);
        TESTS_ASSERT_EQUAL(gray.imageBitsPerPixel, 8u);
        TESTS_ASSERT_EQUAL(gray.imagePalette.getSize(), 256u);
        TESTS_ASSERT_EQUAL(gray.imageBytePerLine, 8u);
    }

    void test_resize_keeps_masks()
    {
        // The 5-6-5 masks of a 16 bpp image survive the resize
        cImage image;
        image.createNewImage(2, 1, 16, 4);
        image.putPixel(1, 0, makeColor(255, 0, 0));
        image.resize(3, 2);
        TESTS_ASSERT_EQUAL(image.imageBitsPerPixel, 16u);
        TESTS_ASSERT_EQUAL(image.palRedMask, 0xF800u);
        TESTS_ASSERT_EQUAL(image.palRedShrCount, 11);
        TESTS_ASSERT_EQUAL(image.getPixel(2, 1), 0xF800u);
    }

    void test_resize_identity()
    {
        cImage image;
        image.createNewImage(3, 3, 24, 4);
        for (uint32 y = 0; y < 3; y++)
        {
            for (uint32 x = 0; x < 3; x++)
            {
                channelFormat r, g, b;
                patternOf(x, y, r, g, b);
                image.putPixel(x, y, makeColor(r, g, b));
            }
        }
        image.resize(3, 3);
        for (uint32 y = 0; y < 3; y++)
        {
            for (uint32 x = 0; x < 3; x++)
            {
                color rgba;
                channelFormat er, eg, eb;
                patternOf(x, y, er, eg, eb);
                image.getPixel(x, y, rgba);
                TESTS_ASSERT_EQUAL(rgba.red, er);
                TESTS_ASSERT_EQUAL(rgba.green, eg);
                TESTS_ASSERT_EQUAL(rgba.blue, eb);
            }
        }
    }

    void test_resize_edge_cases()
    {
        // An empty picture cannot be scaled up
        cImage empty;
        empty.createNewImage(0, 0, 24, 4);
        TESTS_EXCEPTION(empty.resize(2, 2));

        // Scaling down to nothing is allowed
        cImage image;
        image.createNewImage(2, 2, 24, 4);
        image.resize(0, 0);
        TESTS_ASSERT_EQUAL(image.imageWidth, 0u);
        TESTS_ASSERT_EQUAL(image.imageBits.getSize(), 0u);
    }

    // Perform the test
    virtual void test()
    {
        test_create_8bpp();
        test_create_24_32bpp();
        test_create_invalid_format();
        test_create_empty();
        test_line_direction();
        test_pixel_24bpp();
        test_pixel_32bpp();
        test_pixel_8bpp();
        test_pixel_bounds();
        test_putpixel_16bpp_packing();
        test_putpixel_32bpp_alpha();
        test_putpixel_palette_depths();
        test_pixel_iterator_color();
        test_resize_upscale();
        test_resize_downscale();
        test_resize_keeps_direction_and_palette();
        test_resize_keeps_masks();
        test_resize_identity();
        test_resize_edge_cases();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};


// Instance test object
cTestImage g_globalTestImage;
