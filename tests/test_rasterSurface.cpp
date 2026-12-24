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
 * test_rasterSurface.cpp
 *
 * Tests of cRasterSurface: geometry and alignment of the owned and
 * external buffers, the byte layout of the six depths, the round trip of raw
 * pixels, the orientation, the cImage bridge, the palette and the RGB
 * conversion, the clip list state, the dirty rectangle of the raw functions and
 * createConverted(). The expected values are hand computed.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "testUtils.h"
#include "tests.h"

class cTestRasterSurface : public cTestObject
{
public:
    // The eight formats that have a raw layout
    static cRasterFormat formatAt(uint32 index)
    {
        switch (index)
        {
        case 0: return cRasterFormat::makePalette(1);
        case 1: return cRasterFormat::makePalette(4);
        case 2: return cRasterFormat::makePalette(8);
        case 3: return cRasterFormat::makeRgb555();
        case 4: return cRasterFormat::makeRgb565();
        case 5: return cRasterFormat::makeBgr24();
        case 6: return cRasterFormat::makeBgrx32();
        default: return cRasterFormat::makeBgra32();
        }
    }

    void test_geometry()
    {
        cRasterSurface s;
        s.createOwned(5, 3, cRasterFormat::makePalette(1));
        TESTS_ASSERT_EQUAL(s.getBytesPerLine(), 4u);
        TESTS_ASSERT_EQUAL(s.getBufferSize(), 12u);
        TESTS_ASSERT(s.isOwned());
        TESTS_ASSERT(s.bits() != NULL);

        s.createOwned(9, 2, cRasterFormat::makePalette(4));
        TESTS_ASSERT_EQUAL(s.getBytesPerLine(), 8u);

        s.createOwned(3, 2, cRasterFormat::makeBgr24());
        TESTS_ASSERT_EQUAL(s.getBytesPerLine(), 12u);

        s.createOwned(5, 2, cRasterFormat::makeBgr24(), false, 1);
        TESTS_ASSERT_EQUAL(s.getBytesPerLine(), 15u);

        s.createOwned(0, 0, cRasterFormat::makeBgrx32());
        TESTS_ASSERT(s.bits() == NULL);
        TESTS_ASSERT_EQUAL(s.getBufferSize(), 0u);

        TESTS_EXCEPTION(s.createOwned(3, 2, cRasterFormat()));
        TESTS_EXCEPTION(s.createOwned(3, 2, cRasterFormat::makeBgrx32(), false, 3));
        TESTS_EXCEPTION(s.createOwned(70000, 70000, cRasterFormat::makeBgrx32()));
    }

    void test_layout()
    {
        cRasterSurface s;
        pixelFormat v = 0;

        s.createOwned(8, 2, cRasterFormat::makePalette(1));
        s.pokePixel(0, 0, 1);
        TESTS_ASSERT_EQUAL(s.bits()[0], 0x80);
        s.pokePixel(7, 0, 1);
        TESTS_ASSERT_EQUAL(s.bits()[0], 0x81);

        s.createOwned(8, 2, cRasterFormat::makePalette(4));
        s.pokePixel(0, 0, 0xA);
        s.pokePixel(1, 0, 5);
        TESTS_ASSERT_EQUAL(s.bits()[0], 0xA5);
        s.pokePixel(0, 0, 0x1F);
        TESTS_ASSERT(s.peekPixel(0, 0, v));
        TESTS_ASSERT_EQUAL(v, 0xFu);

        s.createOwned(2, 1, cRasterFormat::makeRgb565());
        s.pokePixel(0, 0, 0xF800);
        TESTS_ASSERT_EQUAL(s.bits()[0], 0x00);
        TESTS_ASSERT_EQUAL(s.bits()[1], 0xF8);

        s.createOwned(1, 1, cRasterFormat::makeBgr24());
        s.pokePixel(0, 0, 0x00112233);
        TESTS_ASSERT_EQUAL(s.bits()[0], 0x33);
        TESTS_ASSERT_EQUAL(s.bits()[1], 0x22);
        TESTS_ASSERT_EQUAL(s.bits()[2], 0x11);

        s.createOwned(1, 1, cRasterFormat::makeBgrx32());
        s.pokePixel(0, 0, 0xAABBCCDD);
        TESTS_ASSERT_EQUAL(s.bits()[0], 0xDD);
        TESTS_ASSERT_EQUAL(s.bits()[1], 0xCC);
        TESTS_ASSERT_EQUAL(s.bits()[2], 0xBB);
        TESTS_ASSERT_EQUAL(s.bits()[3], 0xAA);
    }

    void test_roundTrip()
    {
        const uint32 W = 13;
        const uint32 H = 7;
        uint32 seed = 1234;
        for (uint32 f = 0; f < 8; f++)
        {
            cRasterFormat format = formatAt(f);
            uint32 mask = format.pixelMask();
            cRasterSurface s;
            s.createOwned(W, H, format);

            cSArray<pixelFormat> values;
            values.changeSize(W * H, false);
            for (uint32 y = 0; y < H; y++)
            {
                for (uint32 x = 0; x < W; x++)
                {
                    uint32 v = ((nextRandom(seed) << 16) ^ nextRandom(seed)) & mask;
                    values[y * W + x] = v;
                    TESTS_ASSERT(s.pokePixel(x, y, v));
                }
            }
            for (uint32 y = 0; y < H; y++)
            {
                pixelFormat row[W];
                TESTS_ASSERT(s.readSpan(0, y, W, row));
                for (uint32 x = 0; x < W; x++)
                {
                    pixelFormat v = 0;
                    TESTS_ASSERT(s.peekPixel(x, y, v));
                    TESTS_ASSERT_EQUAL(v, values[y * W + x]);
                    TESTS_ASSERT_EQUAL(row[x], values[y * W + x]);
                }
            }
        }
    }

    void test_orientation()
    {
        cRasterSurface s;
        s.createOwned(4, 3, cRasterFormat::makePalette(8), true, 4);
        s.pokePixel(0, 0, 7);
        TESTS_ASSERT_EQUAL(s.bits()[2 * 4 + 0], 7);
        TESTS_ASSERT(s.rowPtr(0) == s.bits() + 8);
        TESTS_ASSERT(s.rowPtr(2) == s.bits());
        TESTS_ASSERT(s.rowPtr(3) == NULL);
        TESTS_ASSERT(s.isBottomUp());

        s.createOwned(4, 3, cRasterFormat::makePalette(8), false, 4);
        s.pokePixel(0, 0, 7);
        TESTS_ASSERT_EQUAL(s.bits()[0], 7);
        TESTS_ASSERT(s.rowPtr(0) == s.bits());
        TESTS_ASSERT(!s.isBottomUp());
    }

    void test_external()
    {
        uint8 array[40];
        for (uint32 i = 0; i < 40; i++)
            array[i] = 0xEE;

        cRasterSurface s;
        s.attachExternal(array + 1, 3, 2, cRasterFormat::makePalette(8), 6, true);
        TESTS_ASSERT(!s.isOwned());
        s.pokePixel(1, 0, 0x11);
        // Top row is the last row in memory: array[1 + 6 + 1]
        TESTS_ASSERT_EQUAL(array[1 + 6 + 1], 0x11);
        for (uint32 i = 0; i < 40; i++)
        {
            if (i != 1 + 6 + 1)
                TESTS_ASSERT_EQUAL(array[i], 0xEE);
        }
        {
            cRasterSurface t;
            t.attachExternal(array + 1, 3, 2, cRasterFormat::makePalette(8), 6, true);
        }
        TESTS_ASSERT_EQUAL(array[1 + 6 + 1], 0x11);

        TESTS_EXCEPTION(s.attachExternal(NULL, 3, 2, cRasterFormat::makePalette(8), 6, true));
        TESTS_EXCEPTION(s.attachExternal(array, 3, 2, cRasterFormat::makePalette(8), 2, true));
        TESTS_EXCEPTION(s.attachExternal(array, 3, 2, cRasterFormat::makePalette(2), 6, true));
    }

    void test_image()
    {
        cImage image;
        image.createNewImage(5, 2, 8, 4);
        image.imageDirection = true;
        image.putPixel(1, 0, 9);

        cRasterSurface s;
        s.attachImage(image);
        pixelFormat v = 0;
        TESTS_ASSERT(s.peekPixel(1, 0, v));
        TESTS_ASSERT_EQUAL(v, 9u);
        s.pokePixel(2, 1, 4);
        TESTS_ASSERT_EQUAL(image.getPixel(2, 1), 4u);

        cImage twoBits;
        twoBits.createNewImage(4, 2, 2, 4);
        TESTS_EXCEPTION(s.attachImage(twoBits));

        cImage compressed;
        compressed.createNewImage(4, 2, 8, 4);
        compressed.imageCompression = cImageSpec::ImageCompressionRLE;
        TESTS_EXCEPTION(s.attachImage(compressed));
    }

    void test_imageCopy()
    {
        // 8 bpp with a palette: createFromImage, then toImage into a BMP image
        cImage source;
        source.createNewImage(5, 2, 8, 4);
        source.imageDirection = true;
        uint32 seed = 77;
        for (uint32 y = 0; y < 2; y++)
            for (uint32 x = 0; x < 5; x++)
                source.putPixel(x, y, nextRandom(seed) & 0xFF);

        cRasterSurface s;
        s.createFromImage(source);
        TESTS_ASSERT(s.isBottomUp());
        cBMPImage copy8;
        s.toImage(copy8);
        for (uint32 y = 0; y < 2; y++)
            for (uint32 x = 0; x < 5; x++)
                TESTS_ASSERT_EQUAL(copy8.getPixel(x, y), source.getPixel(x, y));
        TESTS_ASSERT_EQUAL(copy8.imagePalette.getSize(), 256u);
        for (uint32 i = 0; i < 256; i++)
        {
            TESTS_ASSERT_EQUAL(copy8.imagePalette[i].red, source.imagePalette[i].red);
        }

        // 24 bpp: the bytes of every line are equal
        cImage source24;
        source24.createNewImage(5, 2, 24, 4);
        for (uint32 y = 0; y < 2; y++)
            for (uint32 x = 0; x < 5; x++)
                source24.putPixel(x, y, nextRandom(seed) << 8 ^ nextRandom(seed));
        cRasterSurface s24;
        s24.createFromImage(source24);
        cBMPImage copy24;
        s24.toImage(copy24);
        for (uint32 y = 0; y < 2; y++)
        {
            for (uint32 i = 0; i < 15; i++)
            {
                TESTS_ASSERT_EQUAL(copy24.getLine(y)[i], source24.getLine(y)[i]);
            }
        }
    }

    // Windows GDI expansion: (v << 3) | (v >> 2) for 5 bits, (v << 2) | (v >> 4)
    // for 6 bits, truncation back (hand computed values)
    void test_gdiExpansion()
    {
        cRasterSurface s;
        color rgb;
        s.createOwned(1, 1, cRasterFormat::makeRgb565());
        // red 3 -> 0x18 (rounding would give 25), green 1 -> 4, blue 31 -> 255
        s.rgbFromPixel((3u << 11) | (1u << 5) | 31u, rgb);
        TESTS_ASSERT_EQUAL((uint32)rgb.red, 0x18u);
        TESTS_ASSERT_EQUAL((uint32)rgb.green, 0x04u);
        TESTS_ASSERT_EQUAL((uint32)rgb.blue, 0xFFu);
        // green 63 -> 255, 32 -> 0x82
        s.rgbFromPixel(63u << 5, rgb);
        TESTS_ASSERT_EQUAL((uint32)rgb.green, 0xFFu);
        s.rgbFromPixel(32u << 5, rgb);
        TESTS_ASSERT_EQUAL((uint32)rgb.green, 0x82u);
        // 8 -> 5 bits truncates: 7 -> 0, 8 -> 1, 255 -> 31, 247 -> 30
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(7, 0, 0), 0u);
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(8, 0, 0), 1u << 11);
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(247, 0, 0), 30u << 11);
        // every 5 bit value survives the round trip
        for (uint32 v = 0; v < 32; v++)
        {
            s.rgbFromPixel(v << 11, rgb);
            TESTS_ASSERT_EQUAL(s.pixelFromRGB(rgb.red, 0, 0), v << 11);
        }
    }

    void test_colors()
    {
        cRasterSurface s;
        s.createOwned(1, 1, cRasterFormat::makeRgb565());
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(255, 0, 0), 0xF800u);
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(0, 255, 0), 0x07E0u);
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(0, 0, 255), 0x001Fu);
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(128, 128, 128), 0x8410u);
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(255, 255, 255), 0xFFFFu);
        color rgb;
        s.rgbFromPixel(0xF800, rgb);
        TESTS_ASSERT_EQUAL(rgb.red, 255);
        TESTS_ASSERT_EQUAL(rgb.green, 0);
        TESTS_ASSERT_EQUAL(rgb.blue, 0);
        s.rgbFromPixel(0x001F, rgb);
        TESTS_ASSERT_EQUAL(rgb.blue, 255);

        s.createOwned(1, 1, cRasterFormat::makeRgb555());
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(255, 255, 255), 0x7FFFu);

        s.createOwned(1, 1, cRasterFormat::makeBgr24());
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(1, 2, 3), 0x00010203u);

        s.createOwned(1, 1, cRasterFormat::makeBgrx32());
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(1, 2, 3), 0x00010203u);

        s.createOwned(1, 1, cRasterFormat::makeBgra32());
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(1, 2, 3), 0xFF010203u);
        s.rgbFromPixel(0xFF010203, rgb);
        TESTS_ASSERT_EQUAL(rgb.alpha, 255);

        // 1 bpp: the default palette is black and white
        s.createOwned(1, 1, cRasterFormat::makePalette(1));
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(127, 127, 127), 0u);
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(128, 128, 128), 1u);

        // 8 bpp: gray ramp
        s.createOwned(1, 1, cRasterFormat::makePalette(8));
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(100, 100, 100), 100u);
        color ramp;
        s.getPaletteEntry(100, ramp);
        TESTS_ASSERT_EQUAL(ramp.red, 100);

        // Custom palette, the rest black
        color custom[3];
        custom[0].red = 255; custom[0].green = 0;   custom[0].blue = 0;   custom[0].alpha = 0;
        custom[1].red = 0;   custom[1].green = 255; custom[1].blue = 0;   custom[1].alpha = 0;
        custom[2].red = 0;   custom[2].green = 0;   custom[2].blue = 255; custom[2].alpha = 0;
        s.setPalette(custom, 3);
        TESTS_ASSERT_EQUAL(s.pixelFromRGB(250, 10, 10), 0u);
        s.getPaletteEntry(2, ramp);
        TESTS_ASSERT_EQUAL(ramp.blue, 255);
        s.getPaletteEntry(255, ramp);
        TESTS_ASSERT_EQUAL(ramp.red, 0);
        TESTS_ASSERT_EQUAL(ramp.blue, 0);
        TESTS_EXCEPTION(s.getPaletteEntry(256, ramp));
        TESTS_EXCEPTION(s.setPalette(custom, 257));

        s.createOwned(1, 1, cRasterFormat::makeRgb565());
        TESTS_EXCEPTION(s.getPaletteEntry(0, ramp));
        TESTS_EXCEPTION(s.setPalette(custom, 1));
    }

    void test_clip()
    {
        cRasterSurface s;
        s.createOwned(8, 2, cRasterFormat::makePalette(8));
        TESTS_ASSERT(!s.hasClip());
        TESTS_ASSERT(s.getClipBounds() == cRasterRect(0, 0, 8, 2));

        cRasterRect rects[2];
        rects[0] = cRasterRect(0, 0, 2, 2);
        rects[1] = cRasterRect(4, 0, 6, 2);
        s.setClipRects(rects, 2);
        TESTS_ASSERT(s.hasClip());
        TESTS_ASSERT_EQUAL(s.getClipCount(), 2u);
        TESTS_ASSERT(s.getClipBounds() == cRasterRect(0, 0, 6, 2));

        // A rectangle partly outside the surface is cut to it
        cRasterRect outside(-5, -5, 3, 1);
        s.setClipRects(&outside, 1);
        TESTS_ASSERT_EQUAL(s.getClipCount(), 1u);
        TESTS_ASSERT(s.getClipRect(0) == cRasterRect(0, 0, 3, 1));

        // Empty rectangles are dropped
        cRasterRect mixed[2];
        mixed[0] = cRasterRect(3, 3, 3, 5);
        mixed[1] = cRasterRect(0, 0, 1, 1);
        s.setClipRects(mixed, 2);
        TESTS_ASSERT_EQUAL(s.getClipCount(), 1u);

        // The empty clip: a clip that exists but has no rectangle
        s.setClipRects(NULL, 0);
        TESTS_ASSERT(s.hasClip());
        TESTS_ASSERT_EQUAL(s.getClipCount(), 0u);
        TESTS_ASSERT(s.getClipBounds().isEmpty());
        TESTS_EXCEPTION(s.getClipRect(0));

        s.clearClip();
        TESTS_ASSERT(!s.hasClip());
        TESTS_ASSERT_EQUAL(s.getClipCount(), 0u);
        TESTS_ASSERT(s.getClipBounds() == cRasterRect(0, 0, 8, 2));
    }

    void test_dirty()
    {
        cRasterSurface s;
        s.createOwned(8, 4, cRasterFormat::makePalette(8));
        TESTS_ASSERT(s.getDirty().isEmpty());

        s.markDirty(cRasterRect(-3, -3, 2, 2));
        TESTS_ASSERT(s.getDirty() == cRasterRect(0, 0, 2, 2));
        s.clearDirty();
        TESTS_ASSERT(s.getDirty().isEmpty());

        s.markDirty(cRasterRect(10, 10, 12, 12));
        TESTS_ASSERT(s.getDirty().isEmpty());

        s.pokePixel(7, 0, 1);
        TESTS_ASSERT(s.getDirty() == cRasterRect(7, 0, 8, 1));
        s.pokePixel(2, 1, 1);
        TESTS_ASSERT(s.getDirty() == cRasterRect(2, 0, 8, 2));
        TESTS_ASSERT(!s.pokePixel(8, 0, 1));
        s.clearDirty();

        s.fillAll(3);
        TESTS_ASSERT(s.getDirty() == s.getBounds());
    }

    void test_convert()
    {
        cRasterSurface src;
        src.createOwned(2, 1, cRasterFormat::makeBgr24());
        src.pokePixel(0, 0, 0x00FF0000);
        src.pokePixel(1, 0, 0x000000FF);

        cRasterSurface dst;
        cRasterSurface::createConverted(dst, src, cRasterFormat::makeRgb565());
        pixelFormat v = 0;
        TESTS_ASSERT(dst.peekPixel(0, 0, v));
        TESTS_ASSERT_EQUAL(v, 0xF800u);
        TESTS_ASSERT(dst.peekPixel(1, 0, v));
        TESTS_ASSERT_EQUAL(v, 0x001Fu);

        color palette[3];
        palette[0].red = 0;   palette[0].green = 0;   palette[0].blue = 0;   palette[0].alpha = 0;
        palette[1].red = 255; palette[1].green = 0;   palette[1].blue = 0;   palette[1].alpha = 0;
        palette[2].red = 0;   palette[2].green = 0;   palette[2].blue = 255; palette[2].alpha = 0;
        cRasterSurface::createConverted(dst, src, cRasterFormat::makePalette(8), palette, 3);
        TESTS_ASSERT(dst.peekPixel(0, 0, v));
        TESTS_ASSERT_EQUAL(v, 1u);
        TESTS_ASSERT(dst.peekPixel(1, 0, v));
        TESTS_ASSERT_EQUAL(v, 2u);

        cRasterSurface::createConverted(dst, src, cRasterFormat::makePalette(1));
        TESTS_ASSERT(dst.peekPixel(0, 0, v));
        TESTS_ASSERT_EQUAL(v, 0u);
        TESTS_ASSERT(dst.peekPixel(1, 0, v));
        TESTS_ASSERT_EQUAL(v, 0u);

        cRasterSurface white;
        white.createOwned(1, 1, cRasterFormat::makeRgb565());
        white.pokePixel(0, 0, 0xFFFF);
        cRasterSurface::createConverted(dst, white, cRasterFormat::makeBgr24(), NULL, 0, true);
        TESTS_ASSERT(dst.isBottomUp());
        TESTS_ASSERT(dst.peekPixel(0, 0, v));
        TESTS_ASSERT_EQUAL(v, 0x00FFFFFFu);
        TESTS_ASSERT(white.peekPixel(0, 0, v));
        TESTS_ASSERT_EQUAL(v, 0xFFFFu);
    }

    virtual void test()
    {
        test_geometry();
        test_layout();
        test_roundTrip();
        test_orientation();
        test_external();
        test_image();
        test_imageCopy();
        test_gdiExpansion();
        test_colors();
        test_clip();
        test_dirty();
        test_convert();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterSurface g_globalTestRasterSurface;
