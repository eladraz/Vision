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
 * rasterKernelsSse2.cpp
 *
 * The SSE2 row kernels of the compositing engine: cRasterKernelsSse2, every method of
 * cRasterKernels for four pixels per vector. The arithmetic is the scalar arithmetic
 * of rasterKernels.cpp carried out in 16 bit lanes, so the results are bit identical:
 *   - rasterMulUn8(a, b) with a, b in 0..255: the product fits 16 bits, so it is a
 *     mullo, plus 128, then (t + (t >> 8)) >> 8 with a logical shift;
 *   - rasterAddUn8(x, y) = min(x + y, 255): a signed minimum of 16 bit lanes (x + y is
 *     at most 510).
 * A group of four pixels is two registers of eight lanes, pixels 0 and 1 in 'lo' and
 * 2 and 3 in 'hi'; lane 4k + c is channel c (B, G, R, A) of pixel k of the register.
 * SATURATE (its per-lane division) is delegated to the scalar kernel, and so are the
 * tails of a row (fewer than four pixels), through rasterKernelCombinePixel().
 *
 * Compiled only for x86 (the architecture macros below); elsewhere the file is empty.
 * It is built with the baseline flags of x86-64; on 32-bit x86 the build adds -msse2.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterKernels.h"

#if defined(VISION_HAVE_SSE2_KERNELS) && !defined(VISION_NO_SIMD) && \
    (defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86))

#include <emmintrin.h>

namespace {

// The SSE2 kernels.
class cRasterKernelsSse2 final : public cRasterKernelsScalar
{
public:
    virtual RasterSimdLevel level() const override
    {
        return RASTER_SIMD_SSE2;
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
                          uint32 n) const override;
    virtual void gatherRow32(uint32* dst, const uint32* src, const uint32* idx,
                             uint32 n) const override;
    virtual void overMaskRow(uint32* dst, const uint32* src, const uint8* mask,
                             uint32 n) const override;
    virtual void expandA8Row(uint32* dst, const uint8* a8, uint32 n) const override;
    virtual void packA8Row(uint8* a8, const uint32* src, uint32 n) const override;
    virtual void expandA1Row(uint32* dst, const uint8* bits, uint32 bit0, uint32 n) const override;
    virtual void packA1Row(uint8* bits, uint32 bit0, const uint32* src, uint32 n) const override;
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

typedef __m128i cVec;

// Pixels per group: one register of four 0xAARRGGBB values.
const uint32 PIXELS = 4;

inline cVec loadPixels(const uint32* p)
{
    return _mm_loadu_si128((const cVec*)p);
}

inline void storePixels(uint32* p, cVec v)
{
    _mm_storeu_si128((cVec*)p, v);
}

// The four pixels of a register as 16 bit lanes: lo = pixels 0 and 1, hi = pixels 2 and 3.
inline void unpackPixels(cVec raw, cVec& lo, cVec& hi)
{
    const cVec zero = _mm_setzero_si128();
    lo = _mm_unpacklo_epi8(raw, zero);
    hi = _mm_unpackhi_epi8(raw, zero);
}

inline cVec packPixels(cVec lo, cVec hi)
{
    return _mm_packus_epi16(lo, hi);
}

// The alpha of each pixel broadcast over its four lanes (lanes 3 and 7 to the others).
inline cVec alphaLanes(cVec x)
{
    return _mm_shufflehi_epi16(_mm_shufflelo_epi16(x, 0xFF), 0xFF);
}

// rasterMulUn8() on 16 bit lanes, operands in 0..255.
inline cVec mulUn8(cVec a, cVec b)
{
#if VISION_FAST_MATH
    // The VISION_FAST_MATH formula of rasterMulUn8(): (a * b + 255) >> 8, at most 65280.
    return _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(a, b), _mm_set1_epi16(0xFF)), 8);
#else
    cVec t = _mm_add_epi16(_mm_mullo_epi16(a, b), _mm_set1_epi16(0x80));
    return _mm_srli_epi16(_mm_add_epi16(_mm_srli_epi16(t, 8), t), 8);
#endif
}

// rasterAddUn8() on 16 bit lanes: the sum is at most 510, so the saturation is a minimum.
inline cVec addUn8(cVec x, cVec y)
{
    return _mm_min_epi16(_mm_add_epi16(x, y), _mm_set1_epi16(255));
}

// 255 - a on 16 bit lanes in 0..255.
inline cVec invLanes(cVec a)
{
    return _mm_sub_epi16(_mm_set1_epi16(255), a);
}

// The Porter-Duff operator on lanes, the arithmetic of combineChannel() in rasterKernels.cpp.
// sp: masked source channel, sa: masked source alpha, dc: destination channel, da:
// destination alpha. SATURATE is not here (it is delegated).
template <RasterPictOp OP>
inline cVec combineLanes(cVec sp, cVec sa, cVec dc, cVec da)
{
    if (OP == RASTER_PICT_CLEAR)
        return _mm_setzero_si128();
    if (OP == RASTER_PICT_SRC)
        return sp;
    if (OP == RASTER_PICT_DST)
        return dc;
    if (OP == RASTER_PICT_OVER)
        return addUn8(sp, mulUn8(dc, invLanes(sa)));
    if (OP == RASTER_PICT_OVER_REVERSE)
        return addUn8(mulUn8(sp, invLanes(da)), dc);
    if (OP == RASTER_PICT_IN)
        return mulUn8(sp, da);
    if (OP == RASTER_PICT_IN_REVERSE)
        return mulUn8(dc, sa);
    if (OP == RASTER_PICT_OUT)
        return mulUn8(sp, invLanes(da));
    if (OP == RASTER_PICT_OUT_REVERSE)
        return mulUn8(dc, invLanes(sa));
    if (OP == RASTER_PICT_ATOP)
        return addUn8(mulUn8(sp, da), mulUn8(dc, invLanes(sa)));
    if (OP == RASTER_PICT_ATOP_REVERSE)
        return addUn8(mulUn8(sp, invLanes(da)), mulUn8(dc, sa));
    if (OP == RASTER_PICT_XOR)
        return addUn8(mulUn8(sp, invLanes(da)), mulUn8(dc, invLanes(sa)));
    if (OP == RASTER_PICT_ADD)
        return addUn8(sp, dc);
    return _mm_setzero_si128();
}

// One register of the operator for a source s and destination d (lanes). When HAS_MASK
// the mask lanes m are per channel (component) or the mask alpha broadcast (unified).
template <RasterPictOp OP, bool HAS_MASK>
inline cVec composeLanes(cVec s, cVec d, cVec m)
{
    cVec sp = s;
    cVec sa = alphaLanes(s);
    if (HAS_MASK)
    {
        sp = mulUn8(s, m);
        sa = mulUn8(sa, m);
    }
    return combineLanes<OP>(sp, sa, d, alphaLanes(d));
}

// The alpha bytes of four mask bytes as four alpha-only pixels (0x000000AA, the alpha in the top byte).
inline cVec maskPixels4(const uint8* p)
{
    const uint32 v = (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24);
    cVec bytes = _mm_cvtsi32_si128((int)v);
    cVec words = _mm_unpacklo_epi8(bytes, _mm_setzero_si128());
    cVec dwords = _mm_unpacklo_epi16(words, _mm_setzero_si128());
    return _mm_slli_epi32(dwords, 24);
}

// composeRow for one operator. MODE: 0 no mask, 1 unified mask (alpha of the mask
// pixel), 2 component mask (per channel).
template <RasterPictOp OP, int MODE>
void composeLoop(uint32* dst, const uint32* src, const uint32* mask, uint32 n)
{
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec sLo, sHi, dLo, dHi;
        unpackPixels(loadPixels(src + i), sLo, sHi);
        unpackPixels(loadPixels(dst + i), dLo, dHi);
        cVec rLo, rHi;
        if (MODE == 0)
        {
            rLo = composeLanes<OP, false>(sLo, dLo, sLo);
            rHi = composeLanes<OP, false>(sHi, dHi, sHi);
        }
        else
        {
            cVec mLo, mHi;
            unpackPixels(loadPixels(mask + i), mLo, mHi);
            if (MODE == 1)
            {
                mLo = alphaLanes(mLo);
                mHi = alphaLanes(mHi);
            }
            rLo = composeLanes<OP, true>(sLo, dLo, mLo);
            rHi = composeLanes<OP, true>(sHi, dHi, mHi);
        }
        storePixels(dst + i, packPixels(rLo, rHi));
    }
    for (; i < n; i++)
    {
        uint32 m = (MODE != 0) ? mask[i] : 0;
        dst[i] = rasterKernelCombinePixel(OP, src[i], dst[i], MODE != 0, m, MODE == 2);
    }
}

template <RasterPictOp OP>
void composeRowOp(uint32* dst, const uint32* src, const uint32* mask, bool maskPerChannel, uint32 n)
{
    if (mask == NULL)
        composeLoop<OP, 0>(dst, src, NULL, n);
    else if (maskPerChannel)
        composeLoop<OP, 2>(dst, src, mask, n);
    else
        composeLoop<OP, 1>(dst, src, mask, n);
}

void cRasterKernelsSse2::composeRow(RasterPictOp op, uint32* dst, const uint32* src,
                                    const uint32* mask, bool maskPerChannel, uint32 n) const
{
    switch (op)
    {
    case RASTER_PICT_CLEAR:          composeRowOp<RASTER_PICT_CLEAR>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_SRC:            composeRowOp<RASTER_PICT_SRC>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_DST:            composeRowOp<RASTER_PICT_DST>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_OVER:           composeRowOp<RASTER_PICT_OVER>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_OVER_REVERSE:   composeRowOp<RASTER_PICT_OVER_REVERSE>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_IN:             composeRowOp<RASTER_PICT_IN>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_IN_REVERSE:     composeRowOp<RASTER_PICT_IN_REVERSE>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_OUT:            composeRowOp<RASTER_PICT_OUT>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_OUT_REVERSE:    composeRowOp<RASTER_PICT_OUT_REVERSE>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_ATOP:           composeRowOp<RASTER_PICT_ATOP>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_ATOP_REVERSE:   composeRowOp<RASTER_PICT_ATOP_REVERSE>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_XOR:            composeRowOp<RASTER_PICT_XOR>(dst, src, mask, maskPerChannel, n); break;
    case RASTER_PICT_ADD:            composeRowOp<RASTER_PICT_ADD>(dst, src, mask, maskPerChannel, n); break;
    default:
        // SATURATE and anything else: the scalar kernel.
        cRasterKernelsScalar::composeRow(op, dst, src, mask, maskPerChannel, n);
        break;
    }
}

void cRasterKernelsSse2::fillRow32(uint32* dst, uint32 value, uint32 n) const
{
    const cVec v = _mm_set1_epi32((int)value);
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
        storePixels(dst + i, v);
    for (; i < n; i++)
        dst[i] = value;
}

void cRasterKernelsSse2::overSolidRow(uint32* dst, uint32 solid, uint32 n) const
{
    // An opaque solid replaces the destination; a zero solid leaves it alone.
    if ((solid >> 24) == 0xFF)
    {
        fillRow32(dst, solid, n);
        return;
    }
    if (solid == 0)
        return;
    cVec sLo, sHi;
    unpackPixels(_mm_set1_epi32((int)solid), sLo, sHi);
    const cVec saLo = alphaLanes(sLo);
    const cVec saHi = alphaLanes(sHi);
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec dLo, dHi;
        unpackPixels(loadPixels(dst + i), dLo, dHi);
        cVec rLo = combineLanes<RASTER_PICT_OVER>(sLo, saLo, dLo, dLo);
        cVec rHi = combineLanes<RASTER_PICT_OVER>(sHi, saHi, dHi, dHi);
        storePixels(dst + i, packPixels(rLo, rHi));
    }
    for (; i < n; i++)
        dst[i] = rasterKernelCombinePixel(RASTER_PICT_OVER, solid, dst[i], false, 0, false);
}

void cRasterKernelsSse2::overRow(uint32* dst, const uint32* src, uint32 n) const
{
    const cVec alphaMask = _mm_set1_epi32((int)0xFF000000u);
    const cVec zero = _mm_setzero_si128();
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec s = loadPixels(src + i);
        // Opaque sources replace the destination; fully transparent (zero) sources leave it.
        cVec alpha = _mm_and_si128(s, alphaMask);
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(alpha, alphaMask)) == 0xFFFF)
        {
            storePixels(dst + i, s);
            continue;
        }
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(s, zero)) == 0xFFFF)
            continue;
        cVec sLo, sHi, dLo, dHi;
        unpackPixels(s, sLo, sHi);
        unpackPixels(loadPixels(dst + i), dLo, dHi);
        cVec rLo = composeLanes<RASTER_PICT_OVER, false>(sLo, dLo, sLo);
        cVec rHi = composeLanes<RASTER_PICT_OVER, false>(sHi, dHi, sHi);
        storePixels(dst + i, packPixels(rLo, rHi));
    }
    for (; i < n; i++)
        dst[i] = rasterKernelCombinePixel(RASTER_PICT_OVER, src[i], dst[i], false, 0, false);
}

void cRasterKernelsSse2::overMaskSolidRow(uint32* dst, uint32 solid, const uint8* mask,
                                          uint32 n) const
{
    if (solid == 0)
        return;
    cVec sLo, sHi;
    unpackPixels(_mm_set1_epi32((int)solid), sLo, sHi);
    const cVec saLo = alphaLanes(sLo);
    const cVec saHi = alphaLanes(sHi);
    const cVec zero = _mm_setzero_si128();
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec m = maskPixels4(mask + i);
        // A zero mask leaves the destination alone.
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(m, zero)) == 0xFFFF)
            continue;
        cVec mLo, mHi, dLo, dHi;
        unpackPixels(m, mLo, mHi);
        mLo = alphaLanes(mLo);
        mHi = alphaLanes(mHi);
        unpackPixels(loadPixels(dst + i), dLo, dHi);
        cVec rLo = combineLanes<RASTER_PICT_OVER>(mulUn8(sLo, mLo), mulUn8(saLo, mLo), dLo, dLo);
        cVec rHi = combineLanes<RASTER_PICT_OVER>(mulUn8(sHi, mHi), mulUn8(saHi, mHi), dHi, dHi);
        storePixels(dst + i, packPixels(rLo, rHi));
    }
    for (; i < n; i++)
        dst[i] = rasterKernelCombinePixel(RASTER_PICT_OVER, solid, dst[i], true, (uint32)mask[i] << 24, false);
}

// copyRow32 with memmove semantics. A forward copy is safe when dst < src (a store never
// reaches a source word that is still to be read); otherwise the copy runs backwards.
// Each vector is loaded before it is stored.
void cRasterKernelsSse2::copyRow32(uint32* dst, const uint32* src, uint32 n) const
{
    if (dst == src)
        return;
    uint32 i = 0;
    if (dst < src)
    {
        for (; i + PIXELS <= n; i += PIXELS)
            storePixels(dst + i, loadPixels(src + i));
        for (; i < n; i++)
            dst[i] = src[i];
    }
    else
    {
        i = n;
        while (i >= PIXELS)
        {
            i -= PIXELS;
            storePixels(dst + i, loadPixels(src + i));
        }
        while (i > 0)
        {
            i--;
            dst[i] = src[i];
        }
    }
}

// ROP3 of a row. The truth table t selects the minterms of (P, S, D); m[i] is all ones when
// minterm i is in the result. The minterm of index i uses P, S, D when bit 2, 1, 0 of i is set,
// else their complements (the same order as rasterRop3Eval()).
inline cVec ropVec(const cVec* m, cVec p, cVec s, cVec d)
{
    const cVec ones = _mm_set1_epi32(-1);
    const cVec np = _mm_xor_si128(p, ones);
    const cVec ns = _mm_xor_si128(s, ones);
    const cVec nd = _mm_xor_si128(d, ones);
    cVec r = _mm_and_si128(m[0], _mm_and_si128(np, _mm_and_si128(ns, nd)));
    r = _mm_or_si128(r, _mm_and_si128(m[1], _mm_and_si128(np, _mm_and_si128(ns, d))));
    r = _mm_or_si128(r, _mm_and_si128(m[2], _mm_and_si128(np, _mm_and_si128(s, nd))));
    r = _mm_or_si128(r, _mm_and_si128(m[3], _mm_and_si128(np, _mm_and_si128(s, d))));
    r = _mm_or_si128(r, _mm_and_si128(m[4], _mm_and_si128(p, _mm_and_si128(ns, nd))));
    r = _mm_or_si128(r, _mm_and_si128(m[5], _mm_and_si128(p, _mm_and_si128(ns, d))));
    r = _mm_or_si128(r, _mm_and_si128(m[6], _mm_and_si128(p, _mm_and_si128(s, nd))));
    r = _mm_or_si128(r, _mm_and_si128(m[7], _mm_and_si128(p, _mm_and_si128(s, d))));
    return r;
}

void cRasterKernelsSse2::ropRow32(uint32* dst, const uint32* src, uint32 pattern, uint32 rop3,
                                  uint32 n) const
{
    const uint32 t = rasterRop3Table(rop3);
    cVec m[8];
    for (uint32 i = 0; i < 8; i++)
        m[i] = _mm_set1_epi32(-(int)((t >> i) & 1));
    const cVec p = _mm_set1_epi32((int)pattern);
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec s = loadPixels(src + i);
        cVec d = loadPixels(dst + i);
        storePixels(dst + i, ropVec(m, p, s, d));
    }
    for (; i < n; i++)
        dst[i] = rasterRop3Eval(rop3, pattern, src[i], dst[i]);
}

// SSE2 has no gather instruction: the loads are scalar, the loop is the same.
void cRasterKernelsSse2::gatherRow32(uint32* dst, const uint32* src, const uint32* idx,
                                     uint32 n) const
{
    for (uint32 i = 0; i < n; i++)
        dst[i] = src[idx[i]];
}

// OVER of a source row with a unified mask byte per pixel: the composeLoop MODE 1 arithmetic
// with the mask bytes read in place (four at a time).
void cRasterKernelsSse2::overMaskRow(uint32* dst, const uint32* src, const uint8* mask,
                                     uint32 n) const
{
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec sLo, sHi, dLo, dHi, mLo, mHi;
        unpackPixels(loadPixels(src + i), sLo, sHi);
        unpackPixels(loadPixels(dst + i), dLo, dHi);
        unpackPixels(maskPixels4(mask + i), mLo, mHi);
        mLo = alphaLanes(mLo);
        mHi = alphaLanes(mHi);
        cVec rLo = composeLanes<RASTER_PICT_OVER, true>(sLo, dLo, mLo);
        cVec rHi = composeLanes<RASTER_PICT_OVER, true>(sHi, dHi, mHi);
        storePixels(dst + i, packPixels(rLo, rHi));
    }
    for (; i < n; i++)
        dst[i] = rasterKernelCombinePixel(RASTER_PICT_OVER, src[i], dst[i], true, (uint32)mask[i] << 24, false);
}

// A8 to alpha-only pixels: 16 bytes per iteration, zero-extended by unpacks.
void cRasterKernelsSse2::expandA8Row(uint32* dst, const uint8* a8, uint32 n) const
{
    const cVec zero = _mm_setzero_si128();
    uint32 i = 0;
    for (; i + 16 <= n; i += 16)
    {
        cVec x = _mm_loadu_si128((const cVec*)(a8 + i));
        cVec lo8 = _mm_unpacklo_epi8(zero, x);
        cVec hi8 = _mm_unpackhi_epi8(zero, x);
        storePixels(dst + i, _mm_unpacklo_epi16(zero, lo8));
        storePixels(dst + i + 4, _mm_unpackhi_epi16(zero, lo8));
        storePixels(dst + i + 8, _mm_unpacklo_epi16(zero, hi8));
        storePixels(dst + i + 12, _mm_unpackhi_epi16(zero, hi8));
    }
    for (; i < n; i++)
        dst[i] = (uint32)a8[i] << 24;
}

// The top bytes of 16 pixels as 16 bytes: the arithmetic shift of each dword is a logical
// one (the values are 0..255), then two saturating packs with values in range (no change).
void cRasterKernelsSse2::packA8Row(uint8* a8, const uint32* src, uint32 n) const
{
    uint32 i = 0;
    for (; i + 16 <= n; i += 16)
    {
        cVec v0 = _mm_srli_epi32(loadPixels(src + i), 24);
        cVec v1 = _mm_srli_epi32(loadPixels(src + i + 4), 24);
        cVec v2 = _mm_srli_epi32(loadPixels(src + i + 8), 24);
        cVec v3 = _mm_srli_epi32(loadPixels(src + i + 12), 24);
        cVec w0 = _mm_packs_epi32(v0, v1);
        cVec w1 = _mm_packs_epi32(v2, v3);
        _mm_storeu_si128((cVec*)(a8 + i), _mm_packus_epi16(w0, w1));
    }
    for (; i < n; i++)
        a8[i] = (uint8)(src[i] >> 24);
}

// The eight bits starting at bit index b of 'bits' (LSB first); the byte after the
// first one is read only when b is not byte aligned, and only for whole blocks.
inline uint32 a1Byte(const uint8* bits, uint32 b)
{
    const uint32 q = b >> 3;
    const uint32 s = b & 7;
    uint32 w = bits[q];
    if (s != 0)
        w |= (uint32)bits[q + 1] << 8;
    return (w >> s) & 0xFF;
}

// A1 to alpha-only pixels, eight pixels per block: the block's bit byte is broadcast and
// each lane tests its own bit.
void cRasterKernelsSse2::expandA1Row(uint32* dst, const uint8* bits, uint32 bit0, uint32 n) const
{
    const cVec laneBits0 = _mm_setr_epi32(1, 2, 4, 8);
    const cVec laneBits1 = _mm_setr_epi32(16, 32, 64, 128);
    const cVec top = _mm_set1_epi32((int)0xFF000000u);
    uint32 i = 0;
    for (; i + 8 <= n; i += 8)
    {
        const uint32 m = a1Byte(bits, bit0 + i);
        const cVec v = _mm_set1_epi32((int)m);
        cVec lo = _mm_cmpeq_epi32(_mm_and_si128(v, laneBits0), laneBits0);
        cVec hi = _mm_cmpeq_epi32(_mm_and_si128(v, laneBits1), laneBits1);
        storePixels(dst + i, _mm_and_si128(lo, top));
        storePixels(dst + i + 4, _mm_and_si128(hi, top));
    }
    for (; i < n; i++)
    {
        const uint32 b = bit0 + i;
        dst[i] = ((bits[b >> 3] >> (b & 7)) & 1) ? 0xFF000000u : 0;
    }
}

// The alpha sign bits of eight pixels as one byte, merged into the bits of a whole block
// (the bits outside the block are kept).
void cRasterKernelsSse2::packA1Row(uint8* bits, uint32 bit0, const uint32* src, uint32 n) const
{
    uint32 i = 0;
    for (; i + 8 <= n; i += 8)
    {
        const uint32 m = (uint32)_mm_movemask_ps(_mm_castsi128_ps(loadPixels(src + i))) |
                         ((uint32)_mm_movemask_ps(_mm_castsi128_ps(loadPixels(src + i + 4))) << 4);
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

// Run scans (see cRasterKernels). 'stop' holds one bit per lane: set when the lane stops.
// movemask gives the lanes that match; the stop bits are the complement when wantEqual.
inline uint32 stopBits(uint32 matchBits, uint32 laneMask, bool wantEqual)
{
    return wantEqual ? (~matchBits & laneMask) : matchBits;
}

// Index of the lowest set bit (x != 0)
inline uint32 lowestSetBit(uint32 x)
{
    uint32 k = 0;
    while ((x & 1) == 0)
    {
        x >>= 1;
        k++;
    }
    return k;
}

// Index of the highest set bit (x != 0)
inline uint32 highestSetBit(uint32 x)
{
    uint32 k = 31;
    while (((x >> k) & 1) == 0)
        k--;
    return k;
}

uint32 cRasterKernelsSse2::findRunEnd32(const uint32* row, uint32 n, uint32 target, uint32 mask,
                                        bool wantEqual) const
{
    const cVec vm = _mm_set1_epi32((int)mask);
    const cVec vt = _mm_set1_epi32((int)target);
    uint32 i = 0;
    for (; i + 4 <= n; i += 4)
    {
        cVec eq = _mm_cmpeq_epi32(_mm_and_si128(loadPixels(row + i), vm), vt);
        uint32 stop = stopBits((uint32)_mm_movemask_ps(_mm_castsi128_ps(eq)), 0xF, wantEqual);
        if (stop != 0)
            return i + lowestSetBit(stop);
    }
    for (; i < n; i++)
    {
        if ((((row[i] & mask) == target) != wantEqual))
            return i;
    }
    return n;
}

uint32 cRasterKernelsSse2::findRunStartLeft32(const uint32* row, uint32 n, uint32 target,
                                              uint32 mask, bool wantEqual) const
{
    const cVec vm = _mm_set1_epi32((int)mask);
    const cVec vt = _mm_set1_epi32((int)target);
    // Elements [end, n) are known to match
    uint32 end = n;
    for (; end >= 4; end -= 4)
    {
        uint32 s = end - 4;
        cVec eq = _mm_cmpeq_epi32(_mm_and_si128(loadPixels(row + s), vm), vt);
        uint32 stop = stopBits((uint32)_mm_movemask_ps(_mm_castsi128_ps(eq)), 0xF, wantEqual);
        if (stop != 0)
            return n - (s + highestSetBit(stop) + 1);
    }
    for (uint32 i = end; i > 0; i--)
    {
        if ((((row[i - 1] & mask) == target) != wantEqual))
            return n - i;
    }
    return n;
}

uint32 cRasterKernelsSse2::findRunEnd8(const uint8* row, uint32 n, uint32 target, uint32 mask,
                                       bool wantEqual) const
{
    const cVec vm = _mm_set1_epi8((char)mask);
    const cVec vt = _mm_set1_epi8((char)target);
    uint32 i = 0;
    for (; i + 16 <= n; i += 16)
    {
        cVec v = _mm_loadu_si128((const cVec*)(row + i));
        cVec eq = _mm_cmpeq_epi8(_mm_and_si128(v, vm), vt);
        uint32 stop = stopBits((uint32)_mm_movemask_epi8(eq), 0xFFFF, wantEqual);
        if (stop != 0)
            return i + lowestSetBit(stop);
    }
    for (; i < n; i++)
    {
        if ((((row[i] & mask) == target) != wantEqual))
            return i;
    }
    return n;
}

uint32 cRasterKernelsSse2::findRunStartLeft8(const uint8* row, uint32 n, uint32 target, uint32 mask,
                                             bool wantEqual) const
{
    const cVec vm = _mm_set1_epi8((char)mask);
    const cVec vt = _mm_set1_epi8((char)target);
    uint32 end = n;
    for (; end >= 16; end -= 16)
    {
        uint32 s = end - 16;
        cVec v = _mm_loadu_si128((const cVec*)(row + s));
        cVec eq = _mm_cmpeq_epi8(_mm_and_si128(v, vm), vt);
        uint32 stop = stopBits((uint32)_mm_movemask_epi8(eq), 0xFFFF, wantEqual);
        if (stop != 0)
            return n - (s + highestSetBit(stop) + 1);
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
inline __m128d cmpNlePd(__m128d a, __m128d b)
{
    return _mm_cmpnle_pd(a, b);
}

#if !VISION_FAST_MATH
inline __m128d selectPd(__m128d mask, __m128d a, __m128d b)
{
    return _mm_or_pd(_mm_and_pd(mask, a), _mm_andnot_pd(mask, b));
}

inline __m128d cmpGtPd(__m128d a, __m128d b)
{
    return _mm_cmpgt_pd(a, b);
}

inline __m128d cmpEqPd(__m128d a, __m128d b)
{
    return _mm_cmpeq_pd(a, b);
}

struct cSqrtChain
{
    __m128d v, x, xPrev, active, result;
};

void sqrtChainStart(cSqrtChain& c, __m128d v)
{
    const __m128d zero = _mm_setzero_pd();
    const __m128d one = _mm_set1_pd(1.0);
    c.v = v;
    c.active = cmpNlePd(v, zero);
    c.x = selectPd(cmpGtPd(v, one), v, one);
    c.xPrev = zero;
    c.result = zero;
}

// One step of the scalar loop at index k (see rasterGradientSqrt()), for the active lanes.
void sqrtChainStep(cSqrtChain& c, int k)
{
    const __m128d half = _mm_set1_pd(0.5);
    __m128d next = _mm_mul_pd(half, _mm_add_pd(c.x, _mm_div_pd(c.v, c.x)));
    __m128d eqX = cmpEqPd(next, c.x);
    __m128d done = _mm_and_pd(c.active, eqX);
    c.result = selectPd(done, c.x, c.result);
    if (k > 0)
    {
        // The two-cycle of the scalar loop, with the parity of its step k.
        __m128d eqPrev = _mm_and_pd(c.active, _mm_andnot_pd(eqX, cmpEqPd(next, c.xPrev)));
        __m128d cycle = (((80 - (k - 1)) % 2) == 0) ? c.xPrev : c.x;
        c.result = selectPd(eqPrev, cycle, c.result);
        done = _mm_or_pd(done, eqPrev);
    }
    c.active = _mm_andnot_pd(done, c.active);
    c.xPrev = selectPd(c.active, c.x, c.xPrev);
    c.x = selectPd(c.active, next, c.x);
}

// The values of one block (CHAINS chains of 2 lanes), in place.
void sqrtBlock(double* v)
{
    const int CHAINS = 2;
    cSqrtChain c[CHAINS];
    for (int j = 0; j < CHAINS; j++)
        sqrtChainStart(c[j], _mm_loadu_pd(v + 2 * j));
    for (int k = 0; k < 80; k++)
    {
        __m128d any = c[0].active;
        for (int j = 1; j < CHAINS; j++)
            any = _mm_or_pd(any, c[j].active);
        if (_mm_movemask_pd(any) == 0)
            break;
        for (int j = 0; j < CHAINS; j++)
            sqrtChainStep(c[j], k);
    }
    // The lanes that ran all 80 steps hold x, as the scalar loop returns it.
    for (int j = 0; j < CHAINS; j++)
        _mm_storeu_pd(v + 2 * j, selectPd(c[j].active, c[j].x, c[j].result));
}
#else
// rasterGradientSqrtFast(): 0 for v <= 0 (and for -0), else the hardware square root.
void sqrtBlock(double* v)
{
    const int CHAINS = 2;
    for (int j = 0; j < CHAINS; j++)
    {
        __m128d x = _mm_loadu_pd(v + 2 * j);
        _mm_storeu_pd(v + 2 * j, _mm_and_pd(cmpNlePd(x, _mm_setzero_pd()), _mm_sqrt_pd(x)));
    }
}
#endif

// v[i] = gradientSqrt(v[i]) for i < n, in blocks; the last block is padded with 1.0.
void cRasterKernelsSse2::gradientSqrtRow(double* v, uint32 n) const
{
    const uint32 BLOCK = 2 * 2;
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

const cRasterKernels& rasterKernelsSse2()
{
    static cRasterKernelsSse2 kernels;
    return kernels;
}

#endif // x86 and VISION_HAVE_SSE2_KERNELS
