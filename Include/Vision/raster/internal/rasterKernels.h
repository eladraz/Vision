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


#ifndef __TBA_STL_VISION_RASTER_INTERNAL_RASTERKERNELS_H
#define __TBA_STL_VISION_RASTER_INTERNAL_RASTERKERNELS_H

/*
 * rasterKernels.h
 *
 * Row kernels of the compositing engine (private to Vision). A kernel works on a
 * row of n pixels in the 32 bit 0xAARRGGBB layout (the bytes B, G, R, A in memory
 * on little endian, as A8R8G8B8). The arithmetic of every kernel is the Porter-Duff
 * combiner of rasterCompositePixel(), pixel by pixel; the specialised kernels are
 * the same arithmetic with the constants folded, and must give the same bits.
 *
 * Aliasing: a row is either identical to another row or does not overlap it.
 * Partial overlap is not allowed. The caller guarantees it.
 *
 * Classes: cRasterKernels is the interface. cRasterKernelsScalar implements every
 * method and is always present. A SIMD class derives from it, overrides what it
 * accelerates and is local to its own file; its accessor (rasterKernelsSse2(),
 * rasterKernelsAvx2(), rasterKernelsNeon()) is declared here when its macro is defined
 * (VISION_HAVE_SSE2_KERNELS, VISION_HAVE_AVX2_KERNELS, VISION_HAVE_NEON_KERNELS) and
 * not VISION_NO_SIMD.
 * rasterKernels() returns the table chosen once for the process (see
 * rasterKernels.cpp for the VISION_SIMD_LEVEL environment variable).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/raster/rasterComposite.h"

enum RasterSimdLevel
{
    RASTER_SIMD_SCALAR = 0,
    RASTER_SIMD_SSE2   = 1,
    RASTER_SIMD_AVX2   = 2,
    RASTER_SIMD_NEON   = 3
};

// The row kernels of one SIMD level.
class cRasterKernels
{
public:
    virtual ~cRasterKernels();

    // The level of these kernels.
    virtual RasterSimdLevel level() const = 0;

    // Porter-Duff operators (op < RASTER_PICT_OP_COUNT) over a row of n pixels:
    // dst[i] = op(src[i], mask[i], dst[i]). mask may be NULL (no mask). With
    // maskPerChannel the mask pixel's channels are the per-channel masks, else only
    // its alpha byte is used. dst is read and written in place.
    virtual void composeRow(RasterPictOp op, uint32* dst, const uint32* src, const uint32* mask,
                            bool maskPerChannel, uint32 n) const = 0;

    // OVER with a solid premultiplied source and no mask: dst[i] = solid OVER dst[i].
    virtual void overSolidRow(uint32* dst, uint32 solid, uint32 n) const = 0;

    // OVER with a source row and no mask: dst[i] = src[i] OVER dst[i].
    virtual void overRow(uint32* dst, const uint32* src, uint32 n) const = 0;

    // OVER with a solid premultiplied source and a unified mask given as one alpha
    // byte per pixel: dst[i] = (solid * mask[i]) OVER dst[i].
    virtual void overMaskSolidRow(uint32* dst, uint32 solid, const uint8* mask, uint32 n) const = 0;

    // Store the constant value in every pixel of the row (SRC of a solid, CLEAR, fills).
    virtual void fillRow32(uint32* dst, uint32 value, uint32 n) const = 0;

    // Copy n pixels with memmove semantics (overlap allowed, src and dst may be equal).
    virtual void copyRow32(uint32* dst, const uint32* src, uint32 n) const = 0;

    // ROP3 over a row of 32 bit raw pixels: dst[i] = rasterRop3Eval(rop3, pattern, src[i],
    // dst[i]). pattern is already masked. When the ROP does not use the source, src may be
    // any readable row of n pixels (the caller passes dst): its values are not used. src
    // and dst are equal or do not overlap.
    virtual void ropRow32(uint32* dst, const uint32* src, uint32 pattern, uint32 rop3,
                          uint32 n) const = 0;

    // Gather: dst[i] = src[idx[i]] for i < n. dst and src do not overlap.
    virtual void gatherRow32(uint32* dst, const uint32* src, const uint32* idx, uint32 n) const = 0;

    // OVER with a source row and a unified mask given as one alpha byte per pixel:
    // dst[i] = (src[i] * mask[i]) OVER dst[i]. The mask bytes are read in place.
    virtual void overMaskRow(uint32* dst, const uint32* src, const uint8* mask, uint32 n) const = 0;

    // A8 rows as alpha-only pixels: dst[i] = a8[i] << 24, and the reverse: a8[i] = src[i] >> 24.
    virtual void expandA8Row(uint32* dst, const uint8* a8, uint32 n) const = 0;
    virtual void packA8Row(uint8* a8, const uint32* src, uint32 n) const = 0;

    // A1 rows: pixel i is bit (bit0 + i) of the bytes at 'bits' (LSB first, bit0 in 0..7).
    // expand gives 0xFF000000 for a set bit and 0 otherwise. pack sets the bit when the
    // alpha of the pixel is at least 0x80 and clears it otherwise; the other bits of the
    // bytes are not written.
    virtual void expandA1Row(uint32* dst, const uint8* bits, uint32 bit0, uint32 n) const = 0;
    virtual void packA1Row(uint8* bits, uint32 bit0, const uint32* src, uint32 n) const = 0;
    // Run scans of the flood fill (rasterFill.cpp). A pixel stops the scan when
    // ((v & mask) == target) != wantEqual. findRunEnd returns the index of the first
    // stopping element in [0, n), or n. findRunStartLeft returns how many elements,
    // counted from the end of the row backwards, come before the first stopping one
    // (0 .. n). The 8 bit variants read bytes and require mask <= 0xFF and
    // target <= 0xFF. Reads stay inside the n elements.
    virtual uint32 findRunEnd32(const uint32* row, uint32 n, uint32 target, uint32 mask,
                                bool wantEqual) const = 0;
    virtual uint32 findRunStartLeft32(const uint32* row, uint32 n, uint32 target, uint32 mask,
                                      bool wantEqual) const = 0;
    virtual uint32 findRunEnd8(const uint8* row, uint32 n, uint32 target, uint32 mask,
                               bool wantEqual) const = 0;
    virtual uint32 findRunStartLeft8(const uint8* row, uint32 n, uint32 target, uint32 mask,
                                     bool wantEqual) const = 0;

    // The square root of the radial gradient for n values, in place: v[i] = gradientSqrt(v[i])
    // of rasterComposite.cpp, that is rasterGradientSqrt() (exact build) or
    // rasterGradientSqrtFast() (VISION_FAST_MATH). The SIMD classes run the same iteration in
    // vector lanes, so the bits are those of the scalar call.
    virtual void gradientSqrtRow(double* v, uint32 n) const = 0;
};

// The portable kernels: every method, without vector instructions. The SIMD classes
// derive from it and override what they accelerate.
class cRasterKernelsScalar : public cRasterKernels
{
public:
    virtual ~cRasterKernelsScalar();

    virtual RasterSimdLevel level() const override;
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

// The scalar kernels (always available).
const cRasterKernels& rasterKernelsScalar();

#if defined(VISION_HAVE_SSE2_KERNELS) && !defined(VISION_NO_SIMD)
const cRasterKernels& rasterKernelsSse2();
#endif
#if defined(VISION_HAVE_AVX2_KERNELS) && !defined(VISION_NO_SIMD)
const cRasterKernels& rasterKernelsAvx2();
#endif
#if defined(VISION_HAVE_NEON_KERNELS) && !defined(VISION_NO_SIMD)
const cRasterKernels& rasterKernelsNeon();
// The NEON blit kernels (rasterKernelsNeonBlit.cpp), for the NEON class.
void rasterKernelsNeonRopRow32(uint32* dst, const uint32* src, uint32 pattern, uint32 rop3,
                               uint32 n);
void rasterKernelsNeonGatherRow32(uint32* dst, const uint32* src, const uint32* idx, uint32 n);
// The NEON mask and A8/A1 row kernels (rasterKernelsNeonMask.cpp): called by
// the methods of the same names of the NEON class.
void rasterKernelsNeonOverMaskRow(uint32* dst, const uint32* src, const uint8* mask, uint32 n);
void rasterKernelsNeonExpandA8Row(uint32* dst, const uint8* a8, uint32 n);
void rasterKernelsNeonPackA8Row(uint8* a8, const uint32* src, uint32 n);
void rasterKernelsNeonExpandA1Row(uint32* dst, const uint8* bits, uint32 bit0, uint32 n);
void rasterKernelsNeonPackA1Row(uint8* bits, uint32 bit0, const uint32* src, uint32 n);
#endif

// The table selected for this process (computed on the first call).
const cRasterKernels& rasterKernels();

// The table of a level, or NULL when that level is not compiled in.
const cRasterKernels* rasterKernelsTable(RasterSimdLevel level);

// True when the level is compiled in and the host CPU supports it.
bool rasterKernelsAvailable(RasterSimdLevel level);

// Test hook: switches the table returned by rasterKernels(). False (and no change)
// when the level is not available.
bool rasterKernelsForce(RasterSimdLevel level);

// The Porter-Duff combiner of one pixel (op < RASTER_PICT_OP_COUNT), the arithmetic
// of composeRow(). s is the source, d the destination, hasMask/m the mask pixel.
uint32 rasterKernelCombinePixel(RasterPictOp op, uint32 s, uint32 d, bool hasMask, uint32 m,
                                bool maskPerChannel);

#endif // __TBA_STL_VISION_RASTER_INTERNAL_RASTERKERNELS_H
