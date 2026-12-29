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
 * rasterKernelsNeonBlit.cpp
 *
 * The NEON entries of the blit kernels: the ROP3 row (ropRow32) and the gather
 * (gatherRow32). The ROP3 row is the scalar rasterRop3Eval() on four lanes at a
 * time: the eight minterms of the truth table, each selected by an all-ones or
 * all-zero lane mask. The gather is a scalar loop (NEON has no gather).
 *
 * Compiled only when VISION_HAVE_NEON_KERNELS is defined and the compiler has NEON;
 * elsewhere the file is empty. The class cRasterKernelsNeon calls these functions
 * (see rasterKernels.h).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterKernels.h"

#if defined(VISION_HAVE_NEON_KERNELS) && !defined(VISION_NO_SIMD) && defined(__ARM_NEON)

#include <arm_neon.h>

namespace {

typedef uint32x4_t cVec;

const uint32 PIXELS = 4;

inline cVec ropVec(const cVec* m, cVec p, cVec s, cVec d)
{
    cVec np = vmvnq_u32(p);
    cVec ns = vmvnq_u32(s);
    cVec nd = vmvnq_u32(d);
    cVec r = vandq_u32(m[0], vandq_u32(np, vandq_u32(ns, nd)));
    r = vorrq_u32(r, vandq_u32(m[1], vandq_u32(np, vandq_u32(ns, d))));
    r = vorrq_u32(r, vandq_u32(m[2], vandq_u32(np, vandq_u32(s, nd))));
    r = vorrq_u32(r, vandq_u32(m[3], vandq_u32(np, vandq_u32(s, d))));
    r = vorrq_u32(r, vandq_u32(m[4], vandq_u32(p, vandq_u32(ns, nd))));
    r = vorrq_u32(r, vandq_u32(m[5], vandq_u32(p, vandq_u32(ns, d))));
    r = vorrq_u32(r, vandq_u32(m[6], vandq_u32(p, vandq_u32(s, nd))));
    r = vorrq_u32(r, vandq_u32(m[7], vandq_u32(p, vandq_u32(s, d))));
    return r;
}

} // namespace

void rasterKernelsNeonRopRow32(uint32* dst, const uint32* src, uint32 pattern, uint32 rop3, uint32 n)
{
    const uint32 t = rasterRop3Table(rop3);
    cVec m[8];
    for (uint32 i = 0; i < 8; i++)
        m[i] = vdupq_n_u32(0u - ((t >> i) & 1));
    cVec p = vdupq_n_u32(pattern);
    uint32 i = 0;
    for (; i + PIXELS <= n; i += PIXELS)
    {
        cVec s = vld1q_u32(src + i);
        cVec d = vld1q_u32(dst + i);
        vst1q_u32(dst + i, ropVec(m, p, s, d));
    }
    for (; i < n; i++)
        dst[i] = rasterRop3Eval(rop3, pattern, src[i], dst[i]);
}

void rasterKernelsNeonGatherRow32(uint32* dst, const uint32* src, const uint32* idx, uint32 n)
{
    for (uint32 i = 0; i < n; i++)
        dst[i] = src[idx[i]];
}

#endif // VISION_HAVE_NEON_KERNELS and NEON
