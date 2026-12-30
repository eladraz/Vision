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
 * rasterKernels.cpp
 *
 * The scalar row kernels, the Porter-Duff combiner they share with
 * rasterComposite(), and the dispatch of the kernel tables.
 *
 * Dispatch. rasterKernels() picks the table on its first call:
 *   - VISION_SIMD_LEVEL = scalar | sse2 | avx2 | neon names a level. A level that
 *     is not compiled in or not supported by the CPU falls back to the best lower
 *     level that is (avx2 -> sse2 -> scalar, neon -> scalar).
 *   - auto, an unknown value, or no variable: the best available level, in the order
 *     avx2, neon, sse2, scalar.
 *   - VISION_NO_SIMD (CMake option VISION_SIMD=OFF): only the scalar class exists.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterKernels.h"
#include "Vision/raster/internal/rasterFastMath.h"
#include "Vision/raster/internal/rasterGradient.h"
#include "xStl/os/os.h"
#include "xStl/os/processorFeatures.h"
#include "xStl/data/sarray.h"

// The build setting of the blend approximations (see rasterFastMath.h).
bool rasterFastMathEnabled()
{
#if VISION_FAST_MATH
    return true;
#else
    return false;
#endif
}

namespace {

// Channel c of a 0xAARRGGBB value: 0 = blue, 1 = green, 2 = red, 3 = alpha.
inline uint32 channelOf(uint32 v, uint32 c)
{
    return (v >> (8 * c)) & 0xFF;
}

// One channel of a Porter-Duff operator. sp = masked source channel, sa = masked
// source alpha of this channel, dc = destination channel, da = destination alpha.
uint32 combineChannel(RasterPictOp op, uint32 sp, uint32 sa, uint32 dc, uint32 da)
{
    switch (op)
    {
    case RASTER_PICT_CLEAR:
        return 0;
    case RASTER_PICT_SRC:
        return sp;
    case RASTER_PICT_DST:
        return dc;
    case RASTER_PICT_OVER:
        return rasterAddUn8(sp, rasterMulUn8(dc, 255 - sa));
    case RASTER_PICT_OVER_REVERSE:
        return rasterAddUn8(rasterMulUn8(sp, 255 - da), dc);
    case RASTER_PICT_IN:
        return rasterMulUn8(sp, da);
    case RASTER_PICT_IN_REVERSE:
        return rasterMulUn8(dc, sa);
    case RASTER_PICT_OUT:
        return rasterMulUn8(sp, 255 - da);
    case RASTER_PICT_OUT_REVERSE:
        return rasterMulUn8(dc, 255 - sa);
    case RASTER_PICT_ATOP:
        return rasterAddUn8(rasterMulUn8(sp, da), rasterMulUn8(dc, 255 - sa));
    case RASTER_PICT_ATOP_REVERSE:
        return rasterAddUn8(rasterMulUn8(sp, 255 - da), rasterMulUn8(dc, sa));
    case RASTER_PICT_XOR:
        return rasterAddUn8(rasterMulUn8(sp, 255 - da), rasterMulUn8(dc, 255 - sa));
    case RASTER_PICT_ADD:
        return rasterAddUn8(sp, dc);
    case RASTER_PICT_SATURATE:
        {
            uint32 free = 255 - da;
            uint32 scaled = sp;
            if (sa > free)
                scaled = rasterMulUn8(sp, rasterDivUn8(free, sa));
            return rasterAddUn8(scaled, dc);
        }
    default:
        break;
    }
    return 0;
}

// OVER of a premultiplied source pixel with the unified mask 'mc' per channel (or 255).
// The source channels are masked first, then the destination is attenuated by the
// masked alpha, exactly as the per-pixel combiner does.
inline uint32 overMasked(uint32 s, uint32 mc, uint32 d)
{
    uint32 sa0 = channelOf(s, 3);
    uint32 sa = rasterMulUn8(sa0, mc);
    uint32 result = 0;
    for (uint32 c = 0; c < 4; c++)
    {
        uint32 sp = rasterMulUn8(channelOf(s, c), mc);
        uint32 dc = channelOf(d, c);
        result |= rasterAddUn8(sp, rasterMulUn8(dc, 255 - sa)) << (8 * c);
    }
    return result;
}

// A flood fill run scan stops at a pixel for which ((v & mask) == target) != wantEqual.
inline bool runStops(uint32 v, uint32 target, uint32 mask, bool wantEqual)
{
    return (((v & mask) == target) != wantEqual);
}

template <class T>
uint32 scalarFindRunEnd(const T* row, uint32 n, uint32 target, uint32 mask, bool wantEqual)
{
    uint32 i = 0;
    while ((i < n) && !runStops(row[i], target, mask, wantEqual))
        i++;
    return i;
}

template <class T>
uint32 scalarFindRunStartLeft(const T* row, uint32 n, uint32 target, uint32 mask, bool wantEqual)
{
    uint32 k = 0;
    while ((k < n) && !runStops(row[n - 1 - k], target, mask, wantEqual))
        k++;
    return k;
}

// Whether the level is compiled in and the CPU runs it.
bool supportedByCpu(RasterSimdLevel level)
{
    switch (level)
    {
    case RASTER_SIMD_SCALAR:
        return true;
    case RASTER_SIMD_SSE2:
        return cProcessorFeatures::isSupported(cProcessorFeatures::X86_SSE2);
    case RASTER_SIMD_AVX2:
        return cProcessorFeatures::isSupported(cProcessorFeatures::X86_AVX2);
    case RASTER_SIMD_NEON:
        return cProcessorFeatures::isSupported(cProcessorFeatures::ARM64_ASIMD);
    }
    return false;
}

bool sameAscii(const char* a, const char* b)
{
    while ((*a != 0) && (*a == *b))
    {
        a++;
        b++;
    }
    return *a == *b;
}

// The level named by VISION_SIMD_LEVEL. 'requested' is false for auto, unset and unknown.
// Only this function reads the environment.
bool readRequestedLevel(RasterSimdLevel& requested)
{
    cString value;
    if (!cOS::getEnvironmentVariable("VISION_SIMD_LEVEL", value))
        return false;
    cSArray<char> ascii = value.getASCIIstring();
    const char* s = ascii.getBuffer();
    if (sameAscii(s, "scalar"))
        requested = RASTER_SIMD_SCALAR;
    else if (sameAscii(s, "sse2"))
        requested = RASTER_SIMD_SSE2;
    else if (sameAscii(s, "avx2"))
        requested = RASTER_SIMD_AVX2;
    else if (sameAscii(s, "neon"))
        requested = RASTER_SIMD_NEON;
    else
        return false;
    return true;
}

// The table chosen at start-up: the requested level and then the lower levels it can
// fall back to, or the automatic order.
const cRasterKernels* selectTable()
{
    static const RasterSimdLevel autoOrder[] = {
        RASTER_SIMD_AVX2, RASTER_SIMD_NEON, RASTER_SIMD_SSE2, RASTER_SIMD_SCALAR };
    static const RasterSimdLevel avx2Order[] = {
        RASTER_SIMD_AVX2, RASTER_SIMD_SSE2, RASTER_SIMD_SCALAR };
    static const RasterSimdLevel sse2Order[] = { RASTER_SIMD_SSE2, RASTER_SIMD_SCALAR };
    static const RasterSimdLevel neonOrder[] = { RASTER_SIMD_NEON, RASTER_SIMD_SCALAR };
    static const RasterSimdLevel scalarOrder[] = { RASTER_SIMD_SCALAR };

    const RasterSimdLevel* order = autoOrder;
    uint32 count = sizeof(autoOrder) / sizeof(autoOrder[0]);
    RasterSimdLevel requested = RASTER_SIMD_SCALAR;
    if (readRequestedLevel(requested))
    {
        switch (requested)
        {
        case RASTER_SIMD_SCALAR: order = scalarOrder; count = 1; break;
        case RASTER_SIMD_SSE2:   order = sse2Order;   count = 2; break;
        case RASTER_SIMD_AVX2:   order = avx2Order;   count = 3; break;
        case RASTER_SIMD_NEON:   order = neonOrder;   count = 2; break;
        }
    }
    for (uint32 i = 0; i < count; i++)
    {
        if (rasterKernelsAvailable(order[i]))
            return rasterKernelsTable(order[i]);
    }
    return &rasterKernelsScalar();
}

// The active table. Initialised once; rasterKernelsForce() replaces it (tests only).
const cRasterKernels*& activeTable()
{
    static const cRasterKernels* active = selectTable();
    return active;
}

} // namespace

cRasterKernels::~cRasterKernels()
{
}

cRasterKernelsScalar::~cRasterKernelsScalar()
{
}

RasterSimdLevel cRasterKernelsScalar::level() const
{
    return RASTER_SIMD_SCALAR;
}

// The scalar row kernel of any Porter-Duff operator.
void cRasterKernelsScalar::composeRow(RasterPictOp op, uint32* dst, const uint32* src,
                                      const uint32* mask, bool maskPerChannel, uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
    {
        uint32 m = (mask != NULL) ? mask[i] : 0;
        dst[i] = rasterKernelCombinePixel(op, src[i], dst[i], mask != NULL, m, maskPerChannel);
    }
}

void cRasterKernelsScalar::overSolidRow(uint32* dst, uint32 solid, uint32 n) const
{
    // The masked terms are constant: they are computed once with the mask 255.
    uint32 sp[4];
    uint32 sa0 = channelOf(solid, 3);
    uint32 sa = rasterMulUn8(sa0, 255);
    for (uint32 c = 0; c < 4; c++)
        sp[c] = rasterMulUn8(channelOf(solid, c), 255);
    for (uint32 i = 0; i < n; i++)
    {
        uint32 d = dst[i];
        uint32 result = 0;
        for (uint32 c = 0; c < 4; c++)
            result |= rasterAddUn8(sp[c], rasterMulUn8(channelOf(d, c), 255 - sa)) << (8 * c);
        dst[i] = result;
    }
}

void cRasterKernelsScalar::overRow(uint32* dst, const uint32* src, uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
        dst[i] = overMasked(src[i], 255, dst[i]);
}

void cRasterKernelsScalar::overMaskSolidRow(uint32* dst, uint32 solid, const uint8* mask,
                                            uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
        dst[i] = overMasked(solid, mask[i], dst[i]);
}

void cRasterKernelsScalar::fillRow32(uint32* dst, uint32 value, uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
        dst[i] = value;
}

void cRasterKernelsScalar::copyRow32(uint32* dst, const uint32* src, uint32 n) const
{
    if (dst == src)
        return;
    if (dst < src)
    {
        for (uint32 i = 0; i < n; i++)
            dst[i] = src[i];
    }
    else
    {
        for (uint32 i = n; i > 0; i--)
            dst[i - 1] = src[i - 1];
    }
}

void cRasterKernelsScalar::ropRow32(uint32* dst, const uint32* src, uint32 pattern, uint32 rop3,
                                    uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
        dst[i] = rasterRop3Eval(rop3, pattern, src[i], dst[i]);
}

void cRasterKernelsScalar::gatherRow32(uint32* dst, const uint32* src, const uint32* idx,
                                       uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
        dst[i] = src[idx[i]];
}

void cRasterKernelsScalar::overMaskRow(uint32* dst, const uint32* src, const uint8* mask,
                                       uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
        dst[i] = overMasked(src[i], mask[i], dst[i]);
}

void cRasterKernelsScalar::expandA8Row(uint32* dst, const uint8* a8, uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
        dst[i] = (uint32)a8[i] << 24;
}

void cRasterKernelsScalar::packA8Row(uint8* a8, const uint32* src, uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
        a8[i] = (uint8)(src[i] >> 24);
}

void cRasterKernelsScalar::expandA1Row(uint32* dst, const uint8* bits, uint32 bit0, uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
    {
        const uint32 b = bit0 + i;
        dst[i] = ((bits[b >> 3] >> (b & 7)) & 1) ? 0xFF000000u : 0;
    }
}

void cRasterKernelsScalar::packA1Row(uint8* bits, uint32 bit0, const uint32* src, uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
    {
        const uint32 b = bit0 + i;
        const uint8 bit = (uint8)(1u << (b & 7));
        if ((src[i] >> 24) >= 0x80)
            bits[b >> 3] |= bit;
        else
            bits[b >> 3] &= (uint8)~bit;
    }
}

uint32 cRasterKernelsScalar::findRunEnd32(const uint32* row, uint32 n, uint32 target, uint32 mask,
                                          bool wantEqual) const
{
    return scalarFindRunEnd(row, n, target, mask, wantEqual);
}

uint32 cRasterKernelsScalar::findRunStartLeft32(const uint32* row, uint32 n, uint32 target,
                                                uint32 mask, bool wantEqual) const
{
    return scalarFindRunStartLeft(row, n, target, mask, wantEqual);
}

uint32 cRasterKernelsScalar::findRunEnd8(const uint8* row, uint32 n, uint32 target, uint32 mask,
                                         bool wantEqual) const
{
    return scalarFindRunEnd(row, n, target, mask, wantEqual);
}

uint32 cRasterKernelsScalar::findRunStartLeft8(const uint8* row, uint32 n, uint32 target,
                                               uint32 mask, bool wantEqual) const
{
    return scalarFindRunStartLeft(row, n, target, mask, wantEqual);
}

// The square root of the radial gradient, one value at a time (see gradientSqrtRow).
void cRasterKernelsScalar::gradientSqrtRow(double* v, uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
#if VISION_FAST_MATH
        v[i] = rasterGradientSqrtFast(v[i]);
#else
        v[i] = rasterGradientSqrt(v[i]);
#endif
}

const cRasterKernels& rasterKernelsScalar()
{
    static cRasterKernelsScalar kernels;
    return kernels;
}

uint32 rasterKernelCombinePixel(RasterPictOp op, uint32 s, uint32 d, bool hasMask, uint32 m,
                                bool maskPerChannel)
{
    uint32 sa0 = channelOf(s, 3);
    uint32 da = channelOf(d, 3);
    uint32 result = 0;
    for (uint32 c = 0; c < 4; c++)
    {
        uint32 mc = 255;
        if (hasMask)
            mc = maskPerChannel ? channelOf(m, c) : channelOf(m, 3);
        uint32 sp = rasterMulUn8(channelOf(s, c), mc);
        uint32 sa = rasterMulUn8(sa0, mc);
        uint32 dc = channelOf(d, c);
        result |= combineChannel(op, sp, sa, dc, da) << (8 * c);
    }
    return result;
}

const cRasterKernels* rasterKernelsTable(RasterSimdLevel level)
{
    switch (level)
    {
    case RASTER_SIMD_SCALAR:
        return &rasterKernelsScalar();
#if defined(VISION_HAVE_SSE2_KERNELS) && !defined(VISION_NO_SIMD)
    case RASTER_SIMD_SSE2:
        return &rasterKernelsSse2();
#endif
#if defined(VISION_HAVE_AVX2_KERNELS) && !defined(VISION_NO_SIMD)
    case RASTER_SIMD_AVX2:
        return &rasterKernelsAvx2();
#endif
#if defined(VISION_HAVE_NEON_KERNELS) && !defined(VISION_NO_SIMD)
    case RASTER_SIMD_NEON:
        return &rasterKernelsNeon();
#endif
    default:
        break;
    }
    return NULL;
}

bool rasterKernelsAvailable(RasterSimdLevel level)
{
    return (rasterKernelsTable(level) != NULL) && supportedByCpu(level);
}

bool rasterKernelsForce(RasterSimdLevel level)
{
    if (!rasterKernelsAvailable(level))
        return false;
    activeTable() = rasterKernelsTable(level);
    return true;
}

const cRasterKernels& rasterKernels()
{
    return *activeTable();
}
