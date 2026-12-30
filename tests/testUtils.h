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
 * testUtils.h
 *
 * Helpers shared by the Vision unit-tests: colors, a read-whole-file helper,
 * a deterministic checksum of an image and the pseudo-random generator used
 * by the layer tests.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#ifndef __TBA_STL_VISION_TESTS_UTILS_H
#define __TBA_STL_VISION_TESTS_UTILS_H

#include "xStl/types.h"
#include "xStl/data/sarray.h"
#include "xStl/stream/basicIO.h"
#include "xStl/stream/fileStream.h"
#include "Vision/image/imageSpec.h"
#include "Vision/image/image.h"
#include "Vision/raster/internal/rasterFastMath.h"

/*
 * Build a color with the given channels. The alpha channel is zero.
 */
static inline color makeColor(channelFormat red,
                              channelFormat green,
                              channelFormat blue)
{
    color rgba;
    rgba.red   = red;
    rgba.green = green;
    rgba.blue  = blue;
    rgba.alpha = 0;
    return rgba;
}

/*
 * Read a whole file into 'bytes'.
 */
static inline void readWholeFile(const cString& name, cBuffer& bytes)
{
    cFileStream file(name);
    uint length = file.length();
    bytes.changeSize(length);
    file.pipeReadNotEos(bytes.getBuffer(), length);
}

/*
 * FNV-1a checksum of the picture, read row by row from the top, three bytes
 * (red, green, blue) per pixel. The reference values in the tests were
 * computed the same way from ImageMagick RGB dumps of the sample pictures.
 */
static inline uint32 checksumPicture(const cImage& image)
{
    uint32 hash = 2166136261u;
    color rgba;
    for (uint32 y = 0; y < image.imageHeight; y++)
    {
        for (uint32 x = 0; x < image.imageWidth; x++)
        {
            image.getPixel(x, y, rgba);
            const uint8 bytes[3] = { rgba.red, rgba.green, rgba.blue };
            for (uint32 i = 0; i < 3; i++)
            {
                hash ^= bytes[i];
                hash *= 16777619u;
            }
        }
    }
    return hash;
}

/*
 * Largest per channel difference of two 0xAARRGGBB pixels, in levels.
 */
static inline uint32 nearPixelDiff(uint32 a, uint32 b)
{
    uint32 maxDiff = 0;
    for (uint32 c = 0; c < 4; c++)
    {
        int32 da = (int32)((a >> (8 * c)) & 0xFF);
        int32 db = (int32)((b >> (8 * c)) & 0xFF);
        int32 d = (da > db) ? (da - db) : (db - da);
        if ((uint32)d > maxDiff)
            maxDiff = (uint32)d;
    }
    return maxDiff;
}

/*
 * Per channel comparison of two 0xAARRGGBB pixels: true when no channel differs by more
 * than tol levels. Used where the VISION_FAST_MATH approximations change a result.
 */
static inline bool nearPixel(uint32 a, uint32 b, uint32 tol)
{
    return nearPixelDiff(a, b) <= tol;
}

// Two values (an 8 bit channel or a coverage) that differ by at most tol.
static inline bool nearValue(uint32 a, uint32 b, uint32 tol)
{
    uint32 d = (a > b) ? (a - b) : (b - a);
    return d <= tol;
}

// TESTS_ASSERT_NEAR_PIXEL(a, b, tol): nearPixel() as a test assertion (tests.h must be included).
#define TESTS_ASSERT_NEAR_PIXEL(a, b, tol) TESTS_ASSERT(nearPixel((a), (b), (tol)))

/*
 * The tolerance (in levels) of a comparison against an exact oracle: fastTol when the library
 * was built with VISION_FAST_MATH, 0 (exact) otherwise. The default build runs exact tests.
 */
static inline uint32 fastTolerance(uint32 fastTol)
{
    return rasterFastMathEnabled() ? fastTol : 0;
}

/*
 * Pseudo-random numbers with a fixed seed, so the layer tests are repeatable.
 */
static inline uint32 nextRandom(uint32& seed)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 16) & 0x7FFF;
}

#endif // __TBA_STL_VISION_TESTS_UTILS_H
