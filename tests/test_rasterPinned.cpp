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
 * test_rasterPinned.cpp
 *
 * Pins the exact output of the floating point paths: every blend mode, and the
 * radial and conical gradients. The expected values are FNV-1a checksums of the
 * results over fixed inputs. They must be the same on every processor and
 * compiler, so a build that contracts multiply-adds or keeps excess precision
 * fails here.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/data/string.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "tests.h"

// The checksums are exact-build values: the VISION_FAST_MATH build (the default) is bounded,
// not bit identical, so the test only runs in the exact build.
#if !VISION_FAST_MATH

namespace {

const uint32 FNV_BASIS = 0x811C9DC5u;

uint32 hashPixel(uint32 h, uint32 v)
{
    for (uint32 i = 0; i < 4; i++)
        h = (h ^ ((v >> (8 * i)) & 0xFF)) * 0x01000193u;
    return h;
}

uint32 nextRandom(uint32& state)
{
    state = state * 1664525u + 1013904223u;
    return (state >> 16) | (state << 16);
}

// A premultiplied pixel. Some have an opaque or zero alpha, where the branches of
// the blend formulas are.
uint32 randomPixel(uint32& state)
{
    uint32 v = nextRandom(state);
    uint32 kind = nextRandom(state) & 7;
    uint32 a = (kind < 3) ? 255 : ((kind == 3) ? 0 : (v >> 24));
    uint32 r = ((v >> 16) & 0xFF) * a / 255;
    uint32 g = ((v >> 8) & 0xFF) * a / 255;
    uint32 b = (v & 0xFF) * a / 255;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

uint32 blendChecksum(RasterPictOp op)
{
    uint32 state = 0x13572468u + (uint32)op;
    uint32 h = FNV_BASIS;
    for (uint32 i = 0; i < 200000; i++)
    {
        uint32 s = randomPixel(state);
        uint32 d = randomPixel(state);
        uint32 m = nextRandom(state);
        uint32 mode = i % 4;
        h = hashPixel(h, rasterCompositePixel(op, s, mode >= 2, m, mode == 3, d));
    }
    // Every source and destination level of one channel, both opaque.
    for (uint32 sc = 0; sc < 256; sc++)
    {
        for (uint32 dc = 0; dc < 256; dc++)
        {
            uint32 s = 0xFF000000u | (sc << 16) | ((255 - sc) << 8) | (sc / 2);
            uint32 d = 0xFF000000u | (dc << 16) | ((dc / 3) << 8) | (255 - dc);
            h = hashPixel(h, rasterCompositePixel(op, s, false, 0, false, d));
        }
    }
    return h;
}

uint32 gradientChecksum(const cRasterCompImage& source)
{
    const uint32 width = 257;
    const uint32 height = 193;
    cArray<uint32> bits;
    bits.changeSize(width * height, false);
    for (uint32 i = 0; i < width * height; i++)
        bits[i] = 0;
    cRasterCompImage dst = cRasterCompImage::makeImage((uint8*)bits.getBuffer(), width, height,
                                                      width * 4, RASTER_COMP_A8R8G8B8);
    rasterComposite(RASTER_PICT_SRC, source, 0, 0, NULL, 0, 0, dst, 0, 0, width, height);
    uint32 h = FNV_BASIS;
    for (uint32 i = 0; i < width * height; i++)
        h = hashPixel(h, bits[i]);
    return h;
}

void printChecksum(uint32 v)
{
    for (uint32 i = 0; i < 8; i++)
    {
        uint32 n = (v >> (28 - 4 * i)) & 0xF;
        cout << (char)((n < 10) ? ('0' + n) : ('a' + n - 10));
    }
}

struct cPinned
{
    RasterPictOp op;
    uint32 checksum;
};

const cPinned gBlend[] = {
    { RASTER_PICT_MULTIPLY, 0xfe45d0d4u },
    { RASTER_PICT_SCREEN, 0x42b62389u },
    { RASTER_PICT_OVERLAY, 0xb6b60c47u },
    { RASTER_PICT_DARKEN, 0xddffe152u },
    { RASTER_PICT_LIGHTEN, 0x375acee6u },
    { RASTER_PICT_COLOR_DODGE, 0x73b05c7bu },
    { RASTER_PICT_COLOR_BURN, 0x31c8e6feu },
    { RASTER_PICT_HARD_LIGHT, 0x52123f48u },
    { RASTER_PICT_SOFT_LIGHT, 0xa39e6460u },
    { RASTER_PICT_DIFFERENCE, 0x7e1e55dau },
    { RASTER_PICT_EXCLUSION, 0x680003beu },
    { RASTER_PICT_HSL_HUE, 0x2c2c5de1u },
    { RASTER_PICT_HSL_SATURATION, 0x827f6005u },
    { RASTER_PICT_HSL_COLOR, 0xc2663766u },
    { RASTER_PICT_HSL_LUMINOSITY, 0xe9c037f4u },
};

const uint32 RADIAL_CHECKSUM = 0x5d64dc7cu;
const uint32 CONICAL_CHECKSUM = 0x2061f1e5u;

void testBlend()
{
    bool failed = false;
    for (uint32 i = 0; i < sizeof(gBlend) / sizeof(gBlend[0]); i++)
    {
        uint32 got = blendChecksum(gBlend[i].op);
        if (got != gBlend[i].checksum)
        {
            cout << "blend mode " << (uint32)gBlend[i].op << " checksum ";
            printChecksum(got);
            cout << endl;
            failed = true;
        }
    }
    TESTS_ASSERT(!failed);
}

void testGradients()
{
    RasterGradientStop stops[3];
    for (uint32 i = 0; i < 3; i++)
    {
        stops[i].position = (int32)(i * 32768);
        stops[i].red = (uint16)((i == 0) ? 0xFFFF : 0x1234);
        stops[i].green = (uint16)((i == 1) ? 0xFFFF : 0x4321);
        stops[i].blue = (uint16)((i == 2) ? 0xFFFF : 0x0777);
        stops[i].alpha = (uint16)((i == 1) ? 0x8000 : 0xFFFF);
    }
    cRasterCompImage radial = cRasterCompImage::makeRadialGradient(
        70 << 16, 60 << 16, 3 << 16, 131 << 16, 97 << 16, 143 << 16,
        stops, 3, RASTER_COMP_REPEAT_REFLECT);
    cRasterCompImage conical = cRasterCompImage::makeConicalGradient(
        128 << 16, 96 << 16, 33 << 16, stops, 3, RASTER_COMP_REPEAT_PAD);
    uint32 r = gradientChecksum(radial);
    uint32 c = gradientChecksum(conical);
    if ((r != RADIAL_CHECKSUM) || (c != CONICAL_CHECKSUM))
    {
        cout << "gradient checksums ";
        printChecksum(r);
        cout << " ";
        printChecksum(c);
        cout << endl;
    }
    TESTS_ASSERT_EQUAL(r, RADIAL_CHECKSUM);
    TESTS_ASSERT_EQUAL(c, CONICAL_CHECKSUM);
}

} // namespace

class cTestRasterPinned : public cTestObject
{
public:
    virtual void test()
    {
        testBlend();
        testGradients();
    }
    virtual cString getName() { return __FILE__; }
};

#else // VISION_FAST_MATH

class cTestRasterPinned : public cTestObject
{
public:
    virtual void test()
    {
        cout << "SKIP: exact checksums (VISION_FAST_MATH) ";
    }
    virtual cString getName() { return __FILE__; }
};

#endif // VISION_FAST_MATH

cTestRasterPinned g_globalTestRasterPinned;
