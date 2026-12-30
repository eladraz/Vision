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
 * rasterKernelsNeon.cpp
 *
 * The arm64 NEON row kernels of the compositing engine (see rasterKernels.h). The
 * class is compiled only when VISION_HAVE_NEON_KERNELS is defined (CMake: VISION_SIMD
 * on an arm64 target); on other targets this file is empty.
 *
 * A vector holds four pixels: the 16 bytes lane 4p + c is channel c (B, G, R, A) of
 * pixel p, the memory order of 0xAARRGGBB on little endian. The arithmetic is the
 * scalar arithmetic lane by lane:
 *   - rasterMulUn8(a, b) = (t + (t >> 8)) >> 8 with t = a * b + 128, computed in
 *     16-bit lanes (a * b + 128 <= 65153 fits, and t + (t >> 8) <= 65407 fits).
 *   - rasterAddUn8 is the unsigned saturating byte add (vqaddq_u8).
 *   - 255 - x is the bitwise complement (vmvnq_u8).
 * Two identities of the multiply, checked for every byte value, let the kernels skip
 * the multiply by a full mask: mul(x, 255) == x and mul(x, 0) == 0.
 * SATURATE needs a per-lane division and is left to the scalar kernel. Row tails
 * (fewer than four pixels) are also left to the scalar kernel.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterKernels.h"

#if defined(VISION_HAVE_NEON_KERNELS) && !defined(VISION_NO_SIMD) && (defined(__aarch64__) || defined(_M_ARM64))

#if defined(_MSC_VER)
#include <arm64_neon.h>
#else
#include <arm_neon.h>
#endif

namespace {

// The NEON kernels.
class cRasterKernelsNeon final : public cRasterKernelsScalar
{
public:
    virtual RasterSimdLevel level() const override
    {
        return RASTER_SIMD_NEON;
    }

    virtual void composeRow(RasterPictOp op, uint32* dst, const uint32* src, const uint32* mask,
                            bool maskPerChannel, uint32 n) const override;
    virtual void overSolidRow(uint32* dst, uint32 solid, uint32 n) const override;
    virtual void overRow(uint32* dst, const uint32* src, uint32 n) const override;
    virtual void overMaskSolidRow(uint32* dst, uint32 solid, const uint8* mask,
                                  uint32 n) const override;
    virtual void fillRow32(uint32* dst, uint32 value, uint32 n) const override;
    virtual void copyRow32(uint32* dst, const uint32* src, uint32 n) const override;
    virtual void ropRow32(uint32* dst, const uint32* src, uint32 pattern, uint32 rop3,
                          uint32 n) const override
    {
        rasterKernelsNeonRopRow32(dst, src, pattern, rop3, n);
    }
    virtual void gatherRow32(uint32* dst, const uint32* src, const uint32* idx,
                             uint32 n) const override
    {
        rasterKernelsNeonGatherRow32(dst, src, idx, n);
    }
    virtual void overMaskRow(uint32* dst, const uint32* src, const uint8* mask,
                             uint32 n) const override
    {
        rasterKernelsNeonOverMaskRow(dst, src, mask, n);
    }
    virtual void expandA8Row(uint32* dst, const uint8* a8, uint32 n) const override
    {
        rasterKernelsNeonExpandA8Row(dst, a8, n);
    }
    virtual void packA8Row(uint8* a8, const uint32* src, uint32 n) const override
    {
        rasterKernelsNeonPackA8Row(a8, src, n);
    }
    virtual void expandA1Row(uint32* dst, const uint8* bits, uint32 bit0, uint32 n) const override
    {
        rasterKernelsNeonExpandA1Row(dst, bits, bit0, n);
    }
    virtual void packA1Row(uint8* bits, uint32 bit0, const uint32* src, uint32 n) const override
    {
        rasterKernelsNeonPackA1Row(bits, bit0, src, n);
    }
    virtual uint32 findRunEnd32(const uint32* row, uint32 n, uint32 target, uint32 mask,
                                bool wantEqual) const override;
    virtual uint32 findRunStartLeft32(const uint32* row, uint32 n, uint32 target, uint32 mask,
                                      bool wantEqual) const override;
    virtual uint32 findRunEnd8(const uint8* row, uint32 n, uint32 target, uint32 mask,
                               bool wantEqual) const override;
    virtual uint32 findRunStartLeft8(const uint8* row, uint32 n, uint32 target, uint32 mask,
                                     bool wantEqual) const override;
    virtual void gradientSqrtRow(double* v, uint32 n) const override;
};

// The mask kinds of the composite kernels.
enum {
    NEON_MASK_NONE      = 0,
    NEON_MASK_ALPHA     = 1,    // one alpha byte per pixel, broadcast to its four channels
    NEON_MASK_COMPONENT = 2     // one mask channel per source channel
};

// Lane indices that broadcast the alpha byte of each pixel to its four lanes.
inline uint8x16_t alphaIndex()
{
    static const uint8 index[16] = { 3, 3, 3, 3, 7, 7, 7, 7, 11, 11, 11, 11, 15, 15, 15, 15 };
    return vld1q_u8(index);
}

// Lane indices that broadcast byte p of a 32 bit word to the four lanes of pixel p.
inline uint8x16_t byteToPixelIndex()
{
    static const uint8 index[16] = { 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3 };
    return vld1q_u8(index);
}

inline uint8x16_t loadPixels(const uint32* p)
{
    return vreinterpretq_u8_u32(vld1q_u32(p));
}

inline void storePixels(uint32* p, uint8x16_t v)
{
    vst1q_u32(p, vreinterpretq_u32_u8(v));
}

// rasterMulUn8 on sixteen lanes.
inline uint8x16_t mulUn8(uint8x16_t a, uint8x16_t b)
{
#if VISION_FAST_MATH
    // The VISION_FAST_MATH formula of rasterMulUn8(): (a * b + 255) >> 8.
    const uint16x8_t round = vdupq_n_u16(0xFF);
    uint16x8_t lo = vshrq_n_u16(vaddq_u16(vmull_u8(vget_low_u8(a), vget_low_u8(b)), round), 8);
    uint16x8_t hi = vshrq_n_u16(vaddq_u16(vmull_u8(vget_high_u8(a), vget_high_u8(b)), round), 8);
#else
    const uint16x8_t round = vdupq_n_u16(0x80);
    uint16x8_t lo = vaddq_u16(vmull_u8(vget_low_u8(a), vget_low_u8(b)), round);
    uint16x8_t hi = vaddq_u16(vmull_u8(vget_high_u8(a), vget_high_u8(b)), round);
    lo = vshrq_n_u16(vaddq_u16(lo, vshrq_n_u16(lo, 8)), 8);
    hi = vshrq_n_u16(vaddq_u16(hi, vshrq_n_u16(hi, 8)), 8);
#endif
    return vcombine_u8(vmovn_u16(lo), vmovn_u16(hi));
}

// One Porter-Duff operator on sixteen lanes (the lanes of combineChannel()). sp and sa
// are the masked source channel and masked source alpha, dc the destination channel and
// da the destination alpha of the lane. OP is a RasterPictOp below RASTER_PICT_SATURATE.
template <int OP>
inline uint8x16_t combineVec(uint8x16_t sp, uint8x16_t sa, uint8x16_t dc, uint8x16_t da)
{
    switch (OP)
    {
    case RASTER_PICT_CLEAR:
        return vdupq_n_u8(0);
    case RASTER_PICT_SRC:
        return sp;
    case RASTER_PICT_DST:
        return dc;
    case RASTER_PICT_OVER:
        return vqaddq_u8(sp, mulUn8(dc, vmvnq_u8(sa)));
    case RASTER_PICT_OVER_REVERSE:
        return vqaddq_u8(mulUn8(sp, vmvnq_u8(da)), dc);
    case RASTER_PICT_IN:
        return mulUn8(sp, da);
    case RASTER_PICT_IN_REVERSE:
        return mulUn8(dc, sa);
    case RASTER_PICT_OUT:
        return mulUn8(sp, vmvnq_u8(da));
    case RASTER_PICT_OUT_REVERSE:
        return mulUn8(dc, vmvnq_u8(sa));
    case RASTER_PICT_ATOP:
        return vqaddq_u8(mulUn8(sp, da), mulUn8(dc, vmvnq_u8(sa)));
    case RASTER_PICT_ATOP_REVERSE:
        return vqaddq_u8(mulUn8(sp, vmvnq_u8(da)), mulUn8(dc, sa));
    case RASTER_PICT_XOR:
        return vqaddq_u8(mulUn8(sp, vmvnq_u8(da)), mulUn8(dc, vmvnq_u8(sa)));
    case RASTER_PICT_ADD:
        return vqaddq_u8(sp, dc);
    default:
        break;
    }
    return vdupq_n_u8(0);
}

// dst[i] = op(src[i], mask[i], dst[i]) for the four pixels of each step. mask is NULL
// for NEON_MASK_NONE. The tail goes through the scalar kernel.
template <int OP, int MASK>
void composeRowT(uint32* dst, const uint32* src, const uint32* mask, uint32 n)
{
    uint32 i = 0;
    for (; i + 4 <= n; i += 4)
    {
        uint8x16_t s = loadPixels(src + i);
        uint8x16_t d = loadPixels(dst + i);
        uint8x16_t sa = vqtbl1q_u8(s, alphaIndex());
        uint8x16_t da = vqtbl1q_u8(d, alphaIndex());
        if (OP == RASTER_PICT_OVER && MASK == NEON_MASK_NONE)
        {
            // Opaque source: the result is the source. Transparent source (colour bits
            // included): the result is the destination.
            if (vminvq_u8(sa) == 255)
            {
                storePixels(dst + i, s);
                continue;
            }
            if (vmaxvq_u8(s) == 0)
                continue;
        }
        uint8x16_t sp = s;
        uint8x16_t sm = sa;
        if (MASK != NEON_MASK_NONE)
        {
            uint8x16_t m = loadPixels(mask + i);
            if (MASK == NEON_MASK_ALPHA)
                m = vqtbl1q_u8(m, alphaIndex());
            sp = mulUn8(s, m);
            sm = mulUn8(sa, m);
        }
        storePixels(dst + i, combineVec<OP>(sp, sm, d, da));
    }
    if (i < n)
    {
        rasterKernelsScalar().composeRow(static_cast<RasterPictOp>(OP), dst + i, src + i,
                                         (MASK == NEON_MASK_NONE) ? NULL : mask + i,
                                         MASK == NEON_MASK_COMPONENT, n - i);
    }
}

// The operators of one mask kind. Operators the vector code does not cover (SATURATE and
// the blend modes) run on the scalar kernel for the whole row.
template <int MASK>
void composeRowForMask(RasterPictOp op, uint32* dst, const uint32* src, const uint32* mask, uint32 n)
{
    switch (op)
    {
    case RASTER_PICT_CLEAR:         composeRowT<RASTER_PICT_CLEAR, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_SRC:           composeRowT<RASTER_PICT_SRC, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_DST:           composeRowT<RASTER_PICT_DST, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_OVER:          composeRowT<RASTER_PICT_OVER, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_OVER_REVERSE:  composeRowT<RASTER_PICT_OVER_REVERSE, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_IN:            composeRowT<RASTER_PICT_IN, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_IN_REVERSE:    composeRowT<RASTER_PICT_IN_REVERSE, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_OUT:           composeRowT<RASTER_PICT_OUT, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_OUT_REVERSE:   composeRowT<RASTER_PICT_OUT_REVERSE, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_ATOP:          composeRowT<RASTER_PICT_ATOP, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_ATOP_REVERSE:  composeRowT<RASTER_PICT_ATOP_REVERSE, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_XOR:           composeRowT<RASTER_PICT_XOR, MASK>(dst, src, mask, n); return;
    case RASTER_PICT_ADD:           composeRowT<RASTER_PICT_ADD, MASK>(dst, src, mask, n); return;
    default:
        break;
    }
    rasterKernelsScalar().composeRow(op, dst, src, (MASK == NEON_MASK_NONE) ? NULL : mask,
                                     MASK == NEON_MASK_COMPONENT, n);
}

void cRasterKernelsNeon::composeRow(RasterPictOp op, uint32* dst, const uint32* src,
                                    const uint32* mask, bool maskPerChannel, uint32 n) const
{
    if (mask == NULL)
        composeRowForMask<NEON_MASK_NONE>(op, dst, src, NULL, n);
    else if (maskPerChannel)
        composeRowForMask<NEON_MASK_COMPONENT>(op, dst, src, mask, n);
    else
        composeRowForMask<NEON_MASK_ALPHA>(op, dst, src, mask, n);
}

void cRasterKernelsNeon::overRow(uint32* dst, const uint32* src, uint32 n) const
{
    composeRowT<RASTER_PICT_OVER, NEON_MASK_NONE>(dst, src, NULL, n);
}

void cRasterKernelsNeon::overSolidRow(uint32* dst, uint32 solid, uint32 n) const
{
    // A solid source is the same colour in every pixel: the vector of one pixel repeated.
    uint8x16_t s = vreinterpretq_u8_u32(vdupq_n_u32(solid));
    uint8x16_t sa = vqtbl1q_u8(s, alphaIndex());
    uint32 i = 0;
    if (vminvq_u8(sa) == 255)
    {
        for (; i + 4 <= n; i += 4)
            storePixels(dst + i, s);
    }
    else if (vmaxvq_u8(s) == 0)
    {
        // Transparent and without colour bits: the destination is unchanged.
        return;
    }
    else
    {
        uint8x16_t sn = vmvnq_u8(sa);
        for (; i + 4 <= n; i += 4)
        {
            uint8x16_t d = loadPixels(dst + i);
            storePixels(dst + i, vqaddq_u8(s, mulUn8(d, sn)));
        }
    }
    if (i < n)
        cRasterKernelsScalar::overSolidRow(dst + i, solid, n - i);
}

void cRasterKernelsNeon::overMaskSolidRow(uint32* dst, uint32 solid, const uint8* mask,
                                          uint32 n) const
{
    uint8x16_t s = vreinterpretq_u8_u32(vdupq_n_u32(solid));
    uint8x16_t sa = vqtbl1q_u8(s, alphaIndex());
    uint32 i = 0;
    for (; i + 4 <= n; i += 4)
    {
        uint32 packed = (uint32)mask[i] | ((uint32)mask[i + 1] << 8) |
                        ((uint32)mask[i + 2] << 16) | ((uint32)mask[i + 3] << 24);
        if (packed == 0)
            continue;
        uint8x16_t m = vqtbl1q_u8(vreinterpretq_u8_u32(vdupq_n_u32(packed)), byteToPixelIndex());
        uint8x16_t d = loadPixels(dst + i);
        uint8x16_t sp = mulUn8(s, m);
        uint8x16_t sm = mulUn8(sa, m);
        storePixels(dst + i, combineVec<RASTER_PICT_OVER>(sp, sm, d, d));
    }
    if (i < n)
        cRasterKernelsScalar::overMaskSolidRow(dst + i, solid, mask + i, n - i);
}

void cRasterKernelsNeon::fillRow32(uint32* dst, uint32 value, uint32 n) const
{
    uint32x4_t v = vdupq_n_u32(value);
    uint32 i = 0;
    for (; i + 4 <= n; i += 4)
        vst1q_u32(dst + i, v);
    if (i < n)
        cRasterKernelsScalar::fillRow32(dst + i, value, n - i);
}

void cRasterKernelsNeon::copyRow32(uint32* dst, const uint32* src, uint32 n) const
{
    if (dst == src)
        return;
    if (dst < src)
    {
        // Forward: each chunk is loaded before its store, and a store only reaches
        // source words that were already loaded.
        uint32 i = 0;
        for (; i + 4 <= n; i += 4)
            vst1q_u32(dst + i, vld1q_u32(src + i));
        if (i < n)
            cRasterKernelsScalar::copyRow32(dst + i, src + i, n - i);
    }
    else
    {
        // Backward: the chunks at the end first, then the scalar copy of the head.
        uint32 k = n;
        while (k >= 4)
        {
            k -= 4;
            vst1q_u32(dst + k, vld1q_u32(src + k));
        }
        if (k > 0)
            cRasterKernelsScalar::copyRow32(dst, src, k);
    }
}

// Run scans (see cRasterKernels). NEON has no movemask: vmaxvq tests whether any lane
// stops (the early exit), and the lanes of that vector are then searched in order.
// 'stop' lanes are all ones when they stop, zero when they do not.
inline uint32x4_t stopLanes32(uint32x4_t v, uint32x4_t vm, uint32x4_t vt, bool wantEqual)
{
    uint32x4_t eq = vceqq_u32(vandq_u32(v, vm), vt);
    return wantEqual ? vmvnq_u32(eq) : eq;
}

inline uint8x16_t stopLanes8(uint8x16_t v, uint8x16_t vm, uint8x16_t vt, bool wantEqual)
{
    uint8x16_t eq = vceqq_u8(vandq_u8(v, vm), vt);
    return wantEqual ? vmvnq_u8(eq) : eq;
}

uint32 cRasterKernelsNeon::findRunEnd32(const uint32* row, uint32 n, uint32 target, uint32 mask,
                                        bool wantEqual) const
{
    const uint32x4_t vm = vdupq_n_u32(mask);
    const uint32x4_t vt = vdupq_n_u32(target);
    uint32 i = 0;
    for (; i + 4 <= n; i += 4)
    {
        uint32x4_t stop = stopLanes32(vld1q_u32(row + i), vm, vt, wantEqual);
        if (vmaxvq_u32(stop) != 0)
        {
            uint32 lanes[4];
            vst1q_u32(lanes, stop);
            for (uint32 k = 0; k < 4; k++)
            {
                if (lanes[k] != 0)
                    return i + k;
            }
        }
    }
    for (; i < n; i++)
    {
        if ((((row[i] & mask) == target) != wantEqual))
            return i;
    }
    return n;
}

uint32 cRasterKernelsNeon::findRunStartLeft32(const uint32* row, uint32 n, uint32 target,
                                              uint32 mask, bool wantEqual) const
{
    const uint32x4_t vm = vdupq_n_u32(mask);
    const uint32x4_t vt = vdupq_n_u32(target);
    uint32 end = n;
    for (; end >= 4; end -= 4)
    {
        uint32 s = end - 4;
        uint32x4_t stop = stopLanes32(vld1q_u32(row + s), vm, vt, wantEqual);
        if (vmaxvq_u32(stop) != 0)
        {
            uint32 lanes[4];
            vst1q_u32(lanes, stop);
            for (uint32 k = 4; k > 0; k--)
            {
                if (lanes[k - 1] != 0)
                    return n - (s + k);
            }
        }
    }
    for (uint32 i = end; i > 0; i--)
    {
        if ((((row[i - 1] & mask) == target) != wantEqual))
            return n - i;
    }
    return n;
}

uint32 cRasterKernelsNeon::findRunEnd8(const uint8* row, uint32 n, uint32 target, uint32 mask,
                                       bool wantEqual) const
{
    const uint8x16_t vm = vdupq_n_u8((uint8)mask);
    const uint8x16_t vt = vdupq_n_u8((uint8)target);
    uint32 i = 0;
    for (; i + 16 <= n; i += 16)
    {
        uint8x16_t stop = stopLanes8(vld1q_u8(row + i), vm, vt, wantEqual);
        if (vmaxvq_u8(stop) != 0)
        {
            uint8 lanes[16];
            vst1q_u8(lanes, stop);
            for (uint32 k = 0; k < 16; k++)
            {
                if (lanes[k] != 0)
                    return i + k;
            }
        }
    }
    for (; i < n; i++)
    {
        if ((((row[i] & mask) == target) != wantEqual))
            return i;
    }
    return n;
}

uint32 cRasterKernelsNeon::findRunStartLeft8(const uint8* row, uint32 n, uint32 target, uint32 mask,
                                             bool wantEqual) const
{
    const uint8x16_t vm = vdupq_n_u8((uint8)mask);
    const uint8x16_t vt = vdupq_n_u8((uint8)target);
    uint32 end = n;
    for (; end >= 16; end -= 16)
    {
        uint32 s = end - 16;
        uint8x16_t stop = stopLanes8(vld1q_u8(row + s), vm, vt, wantEqual);
        if (vmaxvq_u8(stop) != 0)
        {
            uint8 lanes[16];
            vst1q_u8(lanes, stop);
            for (uint32 k = 16; k > 0; k--)
            {
                if (lanes[k - 1] != 0)
                    return n - (s + k);
            }
        }
    }
    for (uint32 i = end; i > 0; i--)
    {
        if ((((row[i - 1] & mask) == target) != wantEqual))
            return n - i;
    }
    return n;
}

// The square root of the radial gradient (gradientSqrtRow), computed by the same iteration as
// the scalar helper of rasterGradient.cpp. The exact build runs rasterGradientSqrt() in lanes
// with the same operations: divide, add, multiply by 0.5 and ordered compares, no fused
// operations. A lane that has finished keeps its value (the early exit of the scalar loop); a
// block ends when all its lanes have finished. A NaN lane never finishes, as in scalar. The
// chains of a block are stepped together, so their divisions overlap.
// Not-less-or-equal as a mask (true for NaN lanes too).
inline uint64x2_t cmpNlePd(float64x2_t a, float64x2_t b)
{
    return veorq_u64(vcleq_f64(a, b), vdupq_n_u64(~(uint64)0));
}

#if !VISION_FAST_MATH
struct cSqrtChain
{
    float64x2_t v, x, xPrev, result;
    uint64x2_t active;
};

void sqrtChainStart(cSqrtChain& c, float64x2_t v)
{
    const float64x2_t zero = vdupq_n_f64(0.0);
    const float64x2_t one = vdupq_n_f64(1.0);
    c.v = v;
    c.active = cmpNlePd(v, zero);
    c.x = vbslq_f64(vcgtq_f64(v, one), v, one);
    c.xPrev = zero;
    c.result = zero;
}

// One step of the scalar loop at index k (see rasterGradientSqrt()), for the active lanes.
void sqrtChainStep(cSqrtChain& c, int k)
{
    const float64x2_t half = vdupq_n_f64(0.5);
    float64x2_t next = vmulq_f64(half, vaddq_f64(c.x, vdivq_f64(c.v, c.x)));
    uint64x2_t eqX = vceqq_f64(next, c.x);
    uint64x2_t done = vandq_u64(c.active, eqX);
    c.result = vbslq_f64(done, c.x, c.result);
    if (k > 0)
    {
        // The two-cycle of the scalar loop, with the parity of its step k.
        uint64x2_t eqPrev = vandq_u64(c.active, vbicq_u64(vceqq_f64(next, c.xPrev), eqX));
        float64x2_t cycle = (((80 - (k - 1)) % 2) == 0) ? c.xPrev : c.x;
        c.result = vbslq_f64(eqPrev, cycle, c.result);
        done = vorrq_u64(done, eqPrev);
    }
    c.active = vbicq_u64(c.active, done);
    c.xPrev = vbslq_f64(c.active, c.x, c.xPrev);
    c.x = vbslq_f64(c.active, next, c.x);
}

// The values of one block (CHAINS chains of 2 lanes), in place.
void sqrtBlock(double* v)
{
    const int CHAINS = 4;
    cSqrtChain c[CHAINS];
    for (int j = 0; j < CHAINS; j++)
        sqrtChainStart(c[j], vld1q_f64(v + 2 * j));
    for (int k = 0; k < 80; k++)
    {
        uint64x2_t any = c[0].active;
        for (int j = 1; j < CHAINS; j++)
            any = vorrq_u64(any, c[j].active);
        if ((vgetq_lane_u64(any, 0) | vgetq_lane_u64(any, 1)) == 0)
            break;
        for (int j = 0; j < CHAINS; j++)
            sqrtChainStep(c[j], k);
    }
    // The lanes that ran all 80 steps hold x, as the scalar loop returns it.
    for (int j = 0; j < CHAINS; j++)
        vst1q_f64(v + 2 * j, vbslq_f64(c[j].active, c[j].x, c[j].result));
}
#else
// rasterGradientSqrtFast(): 0 for v <= 0 (and for -0), else the hardware square root.
void sqrtBlock(double* v)
{
    const int CHAINS = 4;
    for (int j = 0; j < CHAINS; j++)
    {
        float64x2_t x = vld1q_f64(v + 2 * j);
        vst1q_f64(v + 2 * j, vbslq_f64(cmpNlePd(x, vdupq_n_f64(0.0)), vsqrtq_f64(x), vdupq_n_f64(0.0)));
    }
}
#endif

// v[i] = gradientSqrt(v[i]) for i < n, in blocks of eight; the last block is padded with 1.0.
void cRasterKernelsNeon::gradientSqrtRow(double* v, uint32 n) const
{
    const uint32 BLOCK = 8;
    uint32 i = 0;
    for (; i + BLOCK <= n; i += BLOCK)
        sqrtBlock(v + i);
    if (i < n)
    {
        double tail[BLOCK];
        for (uint32 j = 0; j < BLOCK; j++)
            tail[j] = (i + j < n) ? v[i + j] : 1.0;
        sqrtBlock(tail);
        for (uint32 j = i; j < n; j++)
            v[j] = tail[j - i];
    }
}

} // namespace

const cRasterKernels& rasterKernelsNeon()
{
    static cRasterKernelsNeon kernels;
    return kernels;
}

#endif // VISION_HAVE_NEON_KERNELS && !VISION_NO_SIMD && arm64
