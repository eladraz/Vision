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
 * rasterKernelsNeonMask.cpp
 *
 * The NEON entries of the mask and A8/A1 row kernels: overMaskRow, expandA8Row,
 * packA8Row, expandA1Row and packA1Row (see cRasterKernels in rasterKernels.h).
 * They are exposed as plain functions; the NEON class cRasterKernelsNeon calls them
 * in its last five entries.
 *
 * Eight pixels per step. vld4 splits the pixels into the B, G, R and A planes, so every
 * channel is a register of eight 16 bit lanes and the arithmetic is the scalar one of
 * rasterKernels.cpp: rasterMulUn8 as (t + (t >> 8)) >> 8 with t = a * b + 128, and
 * rasterAddUn8 as a minimum with 255. Tails use rasterKernelCombinePixel().
 *
 * Compiled only when VISION_HAVE_NEON_KERNELS is defined and the compiler has NEON;
 * elsewhere the file is empty. It has not been run on NEON hardware by the author of the
 * x86 build; it is tested on the arm64 host.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterKernels.h"

#if defined(VISION_HAVE_NEON_KERNELS) && !defined(VISION_NO_SIMD) && defined(__ARM_NEON)

#include <arm_neon.h>

namespace {

// rasterMulUn8() on 16 bit lanes, operands in 0..255.
inline uint16x8_t mulUn8(uint16x8_t a, uint16x8_t b)
{
#if VISION_FAST_MATH
    // The VISION_FAST_MATH formula of rasterMulUn8(): (a * b + 255) >> 8.
    return vshrq_n_u16(vaddq_u16(vmulq_u16(a, b), vdupq_n_u16(0xFF)), 8);
#else
    uint16x8_t t = vaddq_u16(vmulq_u16(a, b), vdupq_n_u16(0x80));
    return vshrq_n_u16(vaddq_u16(vshrq_n_u16(t, 8), t), 8);
#endif
}

// rasterAddUn8() on 16 bit lanes: the sum is at most 510, so the saturation is a minimum.
inline uint16x8_t addUn8(uint16x8_t x, uint16x8_t y)
{
    return vminq_u16(vaddq_u16(x, y), vdupq_n_u16(255));
}

// 255 - a on 16 bit lanes in 0..255.
inline uint16x8_t invLanes(uint16x8_t a)
{
    return vsubq_u16(vdupq_n_u16(255), a);
}

// The bits of a block, as in the SSE2 and AVX2 files (the byte after the first is read only
// when the block is not byte aligned, and then it holds bits of the block).
inline uint32 a1Byte(const uint8* bits, uint32 b)
{
    const uint32 q = b >> 3;
    const uint32 s = b & 7;
    uint32 w = bits[q];
    if (s != 0)
        w |= (uint32)bits[q + 1] << 8;
    return (w >> s) & 0xFF;
}

} // namespace

void rasterKernelsNeonOverMaskRow(uint32* dst, const uint32* src, const uint8* mask, uint32 n)
{
    uint32 i = 0;
    for (; i + 8 <= n; i += 8)
    {
        uint8x8x4_t s = vld4_u8((const uint8*)(src + i));
        uint8x8x4_t d = vld4_u8((const uint8*)(dst + i));
        uint16x8_t m = vmovl_u8(vld1_u8(mask + i));
        uint16x8_t sa = vmovl_u8(s.val[3]);
        // sp = s * m per channel, sa = s alpha * m; the destination is attenuated by 255 - sa.
        uint16x8_t spB = mulUn8(vmovl_u8(s.val[0]), m);
        uint16x8_t spG = mulUn8(vmovl_u8(s.val[1]), m);
        uint16x8_t spR = mulUn8(vmovl_u8(s.val[2]), m);
        uint16x8_t spA = mulUn8(sa, m);
        uint16x8_t ia = invLanes(mulUn8(sa, m));
        uint8x8x4_t r;
        r.val[0] = vmovn_u16(addUn8(spB, mulUn8(vmovl_u8(d.val[0]), ia)));
        r.val[1] = vmovn_u16(addUn8(spG, mulUn8(vmovl_u8(d.val[1]), ia)));
        r.val[2] = vmovn_u16(addUn8(spR, mulUn8(vmovl_u8(d.val[2]), ia)));
        r.val[3] = vmovn_u16(addUn8(spA, mulUn8(vmovl_u8(d.val[3]), ia)));
        vst4_u8((uint8*)(dst + i), r);
    }
    for (; i < n; i++)
        dst[i] = rasterKernelCombinePixel(RASTER_PICT_OVER, src[i], dst[i], true, (uint32)mask[i] << 24, false);
}

void rasterKernelsNeonExpandA8Row(uint32* dst, const uint8* a8, uint32 n)
{
    uint32 i = 0;
    for (; i + 8 <= n; i += 8)
    {
        uint16x8_t w = vmovl_u8(vld1_u8(a8 + i));
        vst1q_u32(dst + i, vshlq_n_u32(vmovl_u16(vget_low_u16(w)), 24));
        vst1q_u32(dst + i + 4, vshlq_n_u32(vmovl_u16(vget_high_u16(w)), 24));
    }
    for (; i < n; i++)
        dst[i] = (uint32)a8[i] << 24;
}

void rasterKernelsNeonPackA8Row(uint8* a8, const uint32* src, uint32 n)
{
    uint32 i = 0;
    for (; i + 8 <= n; i += 8)
    {
        uint32x4_t lo = vshrq_n_u32(vld1q_u32(src + i), 24);
        uint32x4_t hi = vshrq_n_u32(vld1q_u32(src + i + 4), 24);
        vst1_u8(a8 + i, vmovn_u16(vcombine_u16(vmovn_u32(lo), vmovn_u32(hi))));
    }
    for (; i < n; i++)
        a8[i] = (uint8)(src[i] >> 24);
}

void rasterKernelsNeonExpandA1Row(uint32* dst, const uint8* bits, uint32 bit0, uint32 n)
{
    const uint32x4_t bitsLo = { 1, 2, 4, 8 };
    const uint32x4_t bitsHi = { 16, 32, 64, 128 };
    const uint32x4_t top = vdupq_n_u32(0xFF000000u);
    uint32 i = 0;
    for (; i + 8 <= n; i += 8)
    {
        uint32 m = a1Byte(bits, bit0 + i);
        uint32x4_t v = vdupq_n_u32(m);
        vst1q_u32(dst + i, vandq_u32(vtstq_u32(v, bitsLo), top));
        vst1q_u32(dst + i + 4, vandq_u32(vtstq_u32(v, bitsHi), top));
    }
    for (; i < n; i++)
    {
        const uint32 b = bit0 + i;
        dst[i] = ((bits[b >> 3] >> (b & 7)) & 1) ? 0xFF000000u : 0;
    }
}

void rasterKernelsNeonPackA1Row(uint8* bits, uint32 bit0, const uint32* src, uint32 n)
{
    const uint32x4_t weightsLo = { 1, 2, 4, 8 };
    const uint32x4_t weightsHi = { 16, 32, 64, 128 };
    uint32 i = 0;
    for (; i + 8 <= n; i += 8)
    {
        // The alpha sign bit of each pixel, weighted by its bit position and summed.
        uint32x4_t lo = vshrq_n_u32(vld1q_u32(src + i), 31);
        uint32x4_t hi = vshrq_n_u32(vld1q_u32(src + i + 4), 31);
        const uint32 m = vaddvq_u32(vmulq_u32(lo, weightsLo)) + vaddvq_u32(vmulq_u32(hi, weightsHi));
        const uint32 b = bit0 + i;
        const uint32 q = b >> 3;
        const uint32 s = b & 7;
        if (s == 0)
        {
            bits[q] = (uint8)m;
            continue;
        }
        bits[q] = (uint8)((bits[q] & ~(0xFF << s)) | (m << s));
        bits[q + 1] = (uint8)((bits[q + 1] & ~(0xFF >> (8 - s))) | (m >> (8 - s)));
    }
    for (; i < n; i++)
    {
        const uint32 b = bit0 + i;
        const uint8 bit = (uint8)(1u << (b & 7));
        if ((src[i] >> 24) >= 0x80)
            bits[b >> 3] |= bit;
        else
            bits[b >> 3] &= (uint8)~bit;
    }
}

#endif // VISION_HAVE_NEON_KERNELS and NEON
