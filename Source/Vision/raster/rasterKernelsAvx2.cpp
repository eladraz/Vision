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
 * rasterKernelsAvx2.cpp
 *
 * The AVX2 row kernels of the compositing engine: cRasterKernelsAvx2, every method of
 * cRasterKernels for eight pixels per vector. The arithmetic is the scalar arithmetic
 * of rasterKernels.cpp carried out in 16 bit lanes, so the results are bit identical:
 *   - rasterMulUn8(a, b) with a, b in 0..255: the product fits 16 bits, so it is a
 *     mullo, plus 128, then (t + (t >> 8)) >> 8 with a logical shift;
 *   - rasterAddUn8(x, y) = min(x + y, 255): a signed minimum of 16 bit lanes (x + y is
 *     at most 510).
 * A group of eight pixels is two registers of sixteen lanes. The AVX2 unpack works
 * within each 128 bit half, so 'lo' holds pixels 0, 1, 4, 5 and 'hi' holds 2, 3, 6, 7
 * (four lanes per pixel, channels B, G, R, A); packPixels() undoes the order. Every
 * lane-wise operation pairs a source, mask and destination pixel with the same lane,
 * so the order does not change the result.
 * SATURATE (its per-lane division) is delegated to the scalar kernel, and so are the
 * tails of a row (fewer than eight pixels), through rasterKernelCombinePixel().
 *
 * This is the only file compiled with AVX2 code. Its functions are in an anonymous
 * namespace, and it calls no inline function of a shared header, so no AVX2 copy of a
 * shared function can be picked by the linker for a caller that runs without AVX2.
 * The table is selected by rasterKernels() only when the CPU reports AVX2.
 *
 * Compiled only for x86 (the architecture macros below); elsewhere the file is empty.
 * The build adds -mavx2 (GCC, Clang) or /arch:AVX2 (MSVC) for this file alone.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterKernels.h"

#if defined(VISION_HAVE_AVX2_KERNELS) && !defined(VISION_NO_SIMD) && \
    (defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86))

#include <immintrin.h>

namespace {

// The AVX2 kernels.
class cRasterKernelsAvx2 final : public cRasterKernelsScalar
{
public:
    virtual RasterSimdLevel level() const override
    {
        return RASTER_SIMD_AVX2;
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
};

typedef __m256i cVec;

// Pixels per group: one register of eight 0xAARRGGBB values.
const uint32 PIXELS = 8;

inline cVec loadPixels(const uint32* p)
{
    return _mm256_loadu_si256((const cVec*)p);
}

inline void storePixels(uint32* p, cVec v)
{
    _mm256_storeu_si256((cVec*)p, v);
}

// The eight pixels of a register as 16 bit lanes: lo = pixels 0, 1, 4, 5; hi = 2, 3, 6, 7.
inline void unpackPixels(cVec raw, cVec& lo, cVec& hi)
{
    const cVec zero = _mm256_setzero_si256();
    lo = _mm256_unpacklo_epi8(raw, zero);
    hi = _mm256_unpackhi_epi8(raw, zero);
}

// The inverse of unpackPixels(): natural pixel order again.
inline cVec packPixels(cVec lo, cVec hi)
{
    return _mm256_packus_epi16(lo, hi);
}

// The alpha of each pixel broadcast over its four lanes (per 128 bit half, as the shuffles are).
inline cVec alphaLanes(cVec x)
{
    return _mm256_shufflehi_epi16(_mm256_shufflelo_epi16(x, 0xFF), 0xFF);
}

// rasterMulUn8() on 16 bit lanes, operands in 0..255.
inline cVec mulUn8(cVec a, cVec b)
{
    cVec t = _mm256_add_epi16(_mm256_mullo_epi16(a, b), _mm256_set1_epi16(0x80));
    return _mm256_srli_epi16(_mm256_add_epi16(_mm256_srli_epi16(t, 8), t), 8);
}

// rasterAddUn8() on 16 bit lanes: the sum is at most 510, so the saturation is a minimum.
inline cVec addUn8(cVec x, cVec y)
{
    return _mm256_min_epi16(_mm256_add_epi16(x, y), _mm256_set1_epi16(255));
}

// 255 - a on 16 bit lanes in 0..255.
inline cVec invLanes(cVec a)
{
    return _mm256_sub_epi16(_mm256_set1_epi16(255), a);
}

// The Porter-Duff operator on lanes, the arithmetic of combineChannel() in rasterKernels.cpp.
// sp: masked source channel, sa: masked source alpha, dc: destination channel, da:
// destination alpha. SATURATE is not here (it is delegated).
template <RasterPictOp OP>
inline cVec combineLanes(cVec sp, cVec sa, cVec dc, cVec da)
{
    if (OP == RASTER_PICT_CLEAR)
        return _mm256_setzero_si256();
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
    return _mm256_setzero_si256();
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

// The alpha bytes of eight mask bytes as eight alpha-only pixels (the alpha in the top byte).
inline cVec maskPixels8(const uint8* p)
{
    cVec bytes = _mm256_cvtepu8_epi32(_mm_loadl_epi64((const __m128i*)p));
    return _mm256_slli_epi32(bytes, 24);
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

void cRasterKernelsAvx2::composeRow(RasterPictOp op, uint32* dst, const uint32* src,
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

void cRasterKernelsAvx2::fillRow32(uint32* dst, uint32 value, uint32 n) const
{
    const cVec v = _mm256_set1_epi32((int)value);
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
        storePixels(dst + i, v);
    for (; i < n; i++)
        dst[i] = value;
}

void cRasterKernelsAvx2::overSolidRow(uint32* dst, uint32 solid, uint32 n) const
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
    unpackPixels(_mm256_set1_epi32((int)solid), sLo, sHi);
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

void cRasterKernelsAvx2::overRow(uint32* dst, const uint32* src, uint32 n) const
{
    const cVec alphaMask = _mm256_set1_epi32((int)0xFF000000u);
    const cVec zero = _mm256_setzero_si256();
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec s = loadPixels(src + i);
        // Opaque sources replace the destination; all-zero sources leave it alone (a
        // transparent pixel with colour bits still adds its colour, so only zero skips).
        cVec alpha = _mm256_and_si256(s, alphaMask);
        if (_mm256_movemask_epi8(_mm256_cmpeq_epi32(alpha, alphaMask)) == -1)
        {
            storePixels(dst + i, s);
            continue;
        }
        if (_mm256_movemask_epi8(_mm256_cmpeq_epi32(s, zero)) == -1)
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

void cRasterKernelsAvx2::overMaskSolidRow(uint32* dst, uint32 solid, const uint8* mask,
                                          uint32 n) const
{
    // A zero solid adds nothing, and a zero mask leaves the destination alone.
    if (solid == 0)
        return;
    cVec sLo, sHi;
    unpackPixels(_mm256_set1_epi32((int)solid), sLo, sHi);
    const cVec saLo = alphaLanes(sLo);
    const cVec saHi = alphaLanes(sHi);
    const cVec zero = _mm256_setzero_si256();
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec m = maskPixels8(mask + i);
        if (_mm256_movemask_epi8(_mm256_cmpeq_epi32(m, zero)) == -1)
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
void cRasterKernelsAvx2::copyRow32(uint32* dst, const uint32* src, uint32 n) const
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

// ROP3 of a row, eight pixels per vector. m[i] is all ones when minterm i is in the truth
// table; the minterm of index i takes P, S, D where bit 2, 1, 0 of i is set, else complements.
inline cVec ropVec(const cVec* m, cVec p, cVec s, cVec d)
{
    const cVec ones = _mm256_set1_epi32(-1);
    const cVec np = _mm256_xor_si256(p, ones);
    const cVec ns = _mm256_xor_si256(s, ones);
    const cVec nd = _mm256_xor_si256(d, ones);
    cVec r = _mm256_and_si256(m[0], _mm256_and_si256(np, _mm256_and_si256(ns, nd)));
    r = _mm256_or_si256(r, _mm256_and_si256(m[1], _mm256_and_si256(np, _mm256_and_si256(ns, d))));
    r = _mm256_or_si256(r, _mm256_and_si256(m[2], _mm256_and_si256(np, _mm256_and_si256(s, nd))));
    r = _mm256_or_si256(r, _mm256_and_si256(m[3], _mm256_and_si256(np, _mm256_and_si256(s, d))));
    r = _mm256_or_si256(r, _mm256_and_si256(m[4], _mm256_and_si256(p, _mm256_and_si256(ns, nd))));
    r = _mm256_or_si256(r, _mm256_and_si256(m[5], _mm256_and_si256(p, _mm256_and_si256(ns, d))));
    r = _mm256_or_si256(r, _mm256_and_si256(m[6], _mm256_and_si256(p, _mm256_and_si256(s, nd))));
    r = _mm256_or_si256(r, _mm256_and_si256(m[7], _mm256_and_si256(p, _mm256_and_si256(s, d))));
    return r;
}

void cRasterKernelsAvx2::ropRow32(uint32* dst, const uint32* src, uint32 pattern, uint32 rop3,
                                  uint32 n) const
{
    const uint32 t = rasterRop3Table(rop3);
    cVec m[8];
    for (uint32 i = 0; i < 8; i++)
        m[i] = _mm256_set1_epi32(-(int)((t >> i) & 1));
    const cVec p = _mm256_set1_epi32((int)pattern);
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

// Gather with 32 bit indices (vpgatherdd), eight pixels per vector.
void cRasterKernelsAvx2::gatherRow32(uint32* dst, const uint32* src, const uint32* idx,
                                     uint32 n) const
{
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec index = _mm256_loadu_si256((const cVec*)(idx + i));
        cVec g = _mm256_i32gather_epi32((const int*)src, index, 4);
        storePixels(dst + i, g);
    }
    for (; i < n; i++)
        dst[i] = src[idx[i]];
}

} // namespace

const cRasterKernels& rasterKernelsAvx2()
{
    static cRasterKernelsAvx2 kernels;
    return kernels;
}

#endif // x86 and VISION_HAVE_AVX2_KERNELS
