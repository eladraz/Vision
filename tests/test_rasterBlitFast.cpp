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
 * test_rasterBlitFast.cpp
 *
 * Differential tests of the blit fast paths (rasterBlit.cpp). Random surfaces of
 * every supported depth (8 palette, 16 565 and 555, 24, 32 BGRA and BGRX), odd sizes,
 * and random PatBlt, BitBlt and StretchBlt jobs: solid and source ROPs (every ROP3
 * of test_rasterBlit.cpp), clip lists, mirrored and clipped rectangles, stretches up,
 * down, identity and mirrored, merging modes, a source in another format, and a source
 * that is the destination itself (overlapping self-blits).
 *
 * Each job runs once on the generic per-pixel engine (rasterBlitFastPathEnable(false),
 * scalar kernels) and then with the fast paths on at every kernel level that is
 * available (rasterKernelsForce). The whole surface must match byte for byte (the
 * pixels of every row, read back raw).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterBlit.h"
#include "Vision/raster/internal/rasterKernels.h"
#include "Vision/raster/internal/rasterInternal.h"
#include "testUtils.h"
#include "tests.h"

namespace {

// A small deterministic generator (LCG, high bits)
class cRnd
{
public:
    explicit cRnd(uint32 seed) : m_state(seed) {}
    uint32 next()
    {
        m_state = m_state * 1664525u + 1013904223u;
        return m_state >> 8;
    }
    // A value in [lo, hi]
    int32 range(int32 lo, int32 hi) { return lo + (int32)(next() % (uint32)(hi - lo + 1)); }

private:
    uint32 m_state;
};

const uint32 ROPS[] = {
    RASTER_BLACKNESS, RASTER_WHITENESS, RASTER_SRCCOPY, RASTER_SRCPAINT, RASTER_SRCAND,
    RASTER_SRCINVERT, RASTER_SRCERASE, RASTER_NOTSRCCOPY, RASTER_NOTSRCERASE,
    RASTER_MERGECOPY, RASTER_MERGEPAINT, RASTER_PATCOPY, RASTER_PATPAINT, RASTER_PATINVERT,
    RASTER_DSTINVERT
};
const uint32 ROP_COUNT = sizeof(ROPS) / sizeof(ROPS[0]);

const uint32 STRETCH_MODES[] = { RASTER_COLORONCOLOR, RASTER_COLORONCOLOR, RASTER_HALFTONE,
                                 RASTER_BLACKONWHITE, RASTER_WHITEONBLACK };
const uint32 STRETCH_COUNT = sizeof(STRETCH_MODES) / sizeof(STRETCH_MODES[0]);

// The formats: one per depth, and a second source format for conversions
cRasterFormat makeFormat(uint32 index)
{
    switch (index)
    {
    case 0: return cRasterFormat::makePalette(8);
    case 1: return cRasterFormat::makeRgb565();
    case 2: return cRasterFormat::makeRgb555();
    case 3: return cRasterFormat::makeBgr24();
    case 4: return cRasterFormat::makeBgrx32();
    default: return cRasterFormat::makeBgra32();
    }
}

const uint32 FORMAT_COUNT = 6;

// A surface of random raw pixels
void fillRandom(cRasterSurface& s, cRnd& rnd)
{
    uint32 mask = s.getFormat().pixelMask();
    for (uint32 y = 0; y < s.getHeight(); y++)
        for (uint32 x = 0; x < s.getWidth(); x++)
            s.pokePixel((int32)x, (int32)y, rnd.next() & mask);
}

// A copy of 'from' (same size and format, the same raw pixels)
void cloneSurface(const cRasterSurface& from, cRasterSurface& to)
{
    to.createOwned(from.getWidth(), from.getHeight(), from.getFormat());
    for (uint32 y = 0; y < from.getHeight(); y++)
        for (uint32 x = 0; x < from.getWidth(); x++)
        {
            pixelFormat p = 0;
            from.peekPixel((int32)x, (int32)y, p);
            to.pokePixel((int32)x, (int32)y, p);
        }
}

// True if the two surfaces have the same pixels: every row, read back raw
bool sameSurface(const cRasterSurface& a, const cRasterSurface& b)
{
    if ((a.getWidth() != b.getWidth()) || (a.getHeight() != b.getHeight()))
        return false;
    for (uint32 y = 0; y < a.getHeight(); y++)
        for (uint32 x = 0; x < a.getWidth(); x++)
        {
            pixelFormat p = 0, q = 0;
            a.peekPixel((int32)x, (int32)y, p);
            b.peekPixel((int32)x, (int32)y, q);
            if (p != q)
                return false;
        }
    return true;
}

// One drawing job, drawn from the random generator and applied to any surface pair
struct cJob
{
    uint32 kind;        // 0 PatBlt, 1 BitBlt, 2 StretchBlt
    uint32 rop;
    int32 x, y, w, h;   // destination rectangle (PatBlt: left, top, right, bottom)
    int32 sx, sy, sw, sh;
    uint32 stretchMode;
    uint32 pattern;
    uint32 clipCount;
    cRasterRect clip[2];
    bool self;          // the source is the destination
};

// The job of one iteration: random rectangles, clips, ROPs and modes
void makeJob(cRnd& rnd, uint32 dstW, uint32 dstH, uint32 srcW, uint32 srcH, cJob& job)
{
    job.kind = rnd.next() % 3;
    job.rop = ROPS[rnd.next() % ROP_COUNT];
    if (job.kind == 0 && (job.rop == RASTER_SRCCOPY))
        job.rop = RASTER_PATCOPY;
    job.pattern = rnd.next() * 2654435761u;
    job.stretchMode = STRETCH_MODES[rnd.next() % STRETCH_COUNT];
    job.self = (rnd.next() % 5) == 0;
    if (job.self)
    {
        srcW = dstW;
        srcH = dstH;
    }
    job.x = rnd.range(-4, (int32)dstW + 4);
    job.y = rnd.range(-4, (int32)dstH + 4);
    job.w = rnd.range(1, (int32)dstW + 4);
    job.h = rnd.range(1, (int32)dstH + 4);
    if (job.kind == 2)
    {
        // Mirrored destinations and sources, and stretches up and down
        if (rnd.next() % 4 == 0) job.w = -job.w;
        if (rnd.next() % 4 == 0) job.h = -job.h;
        job.sx = rnd.range(-2, (int32)srcW + 2);
        job.sy = rnd.range(-2, (int32)srcH + 2);
        job.sw = rnd.range(1, (int32)srcW + 2);
        job.sh = rnd.range(1, (int32)srcH + 2);
        if (rnd.next() % 5 == 0) job.sw = -job.sw;
        if (rnd.next() % 5 == 0) job.sh = -job.sh;
        // Identity sizes are the common case: make them likely
        if (rnd.next() % 3 == 0)
        {
            job.w = (int32)dstW;
            job.h = (int32)dstH;
            job.sw = (int32)srcW;
            job.sh = (int32)srcH;
        }
    } else
    {
        job.sx = rnd.range(-4, (int32)srcW + 4);
        job.sy = rnd.range(-4, (int32)srcH + 4);
        if (rnd.next() % 3 == 0)
        {
            job.x = 0;
            job.y = 0;
            job.w = (int32)dstW;
            job.h = (int32)dstH;
            job.sx = 0;
            job.sy = 0;
        }
        job.sw = job.w;
        job.sh = job.h;
    }
    job.clipCount = rnd.next() % 3;
    for (uint32 c = 0; c < job.clipCount && c < 2; c++)
    {
        int32 l = rnd.range(0, (int32)dstW - 1);
        int32 t = rnd.range(0, (int32)dstH - 1);
        job.clip[c] = cRasterRect(l, t, l + rnd.range(1, (int32)dstW), t + rnd.range(1, (int32)dstH));
    }
    // The rectangles of a clip list must be disjoint: move the second below the first
    if (job.clipCount == 2)
    {
        cRasterRect other = job.clip[1];
        if (other.intersect(job.clip[0]))
        {
            int32 height = job.clip[1].height();
            job.clip[1].top = job.clip[0].bottom;
            job.clip[1].bottom = job.clip[1].top + height;
        }
    }
}

// Applies the job to dst; the source is 'src' (dst itself for a self blit)
void applyJob(cRasterSurface& dst, const cRasterSurface& src, const cJob& job)
{
    if (job.clipCount == 0)
        dst.clearClip();
    else
        dst.setClipRects(job.clip, job.clipCount);

    cRasterBlit params;
    params.pattern = job.pattern;
    params.stretchMode = job.stretchMode;
    if (job.kind == 0)
    {
        dst.patBlt(params, cRasterRect(job.x, job.y, job.x + job.w, job.y + job.h), job.rop);
    } else if (job.kind == 1)
    {
        dst.blit(params, job.x, job.y, job.w, job.h, src, job.sx, job.sy, job.rop);
    } else
    {
        dst.stretchBlt(params, job.x, job.y, job.w, job.h, src, job.sx, job.sy, job.sw, job.sh,
                       job.rop);
    }
    dst.clearClip();
}

} // namespace

class cTestRasterBlitFast : public cTestObject
{
public:
    virtual void test()
    {
        const RasterSimdLevel levels[] = { RASTER_SIMD_SCALAR, RASTER_SIMD_SSE2, RASTER_SIMD_AVX2,
                                           RASTER_SIMD_NEON };
        const RasterSimdLevel original = rasterKernels().level();

        uint32 jobs = 0, comparisons = 0, mismatches = 0;
        uint32 fastLevels = 0;
        for (uint32 i = 0; i < 4; i++)
            if (rasterKernelsAvailable(levels[i]))
                fastLevels++;

        for (uint32 f = 0; f < FORMAT_COUNT; f++)
        {
            cRasterFormat format = makeFormat(f);
            for (uint32 iter = 0; iter < 160; iter++)
            {
                cRnd rnd(7919u * (f + 1) + 104729u * iter + 17u);
                uint32 dstW = 1 + rnd.next() % 67;
                uint32 dstH = 1 + rnd.next() % 41;
                uint32 srcW = 1 + rnd.next() % 67;
                uint32 srcH = 1 + rnd.next() % 41;
                // A source in another depth now and then: the conversion path
                cRasterFormat srcFormat = format;
                if (rnd.next() % 5 == 0)
                    srcFormat = makeFormat((f + 1 + rnd.next() % 4) % FORMAT_COUNT);

                cRasterSurface dstBase, srcBase;
                dstBase.createOwned(dstW, dstH, format);
                srcBase.createOwned(srcW, srcH, srcFormat);
                fillRandom(dstBase, rnd);
                fillRandom(srcBase, rnd);

                cJob job;
                makeJob(rnd, dstW, dstH, srcW, srcH, job);
                jobs++;

                // The reference: the generic engine with the scalar kernels
                rasterBlitFastPathEnable(false);
                rasterKernelsForce(RASTER_SIMD_SCALAR);
                cRasterSurface ref, refSrc;
                cloneSurface(dstBase, ref);
                cloneSurface(srcBase, refSrc);
                applyJob(ref, job.self ? ref : refSrc, job);

                // The fast paths at every available level
                for (uint32 l = 0; l < 4; l++)
                {
                    if (!rasterKernelsForce(levels[l]))
                        continue;
                    rasterBlitFastPathEnable(true);
                    cRasterSurface got, gotSrc;
                    cloneSurface(dstBase, got);
                    cloneSurface(srcBase, gotSrc);
                    applyJob(got, job.self ? got : gotSrc, job);
                    comparisons++;
                    if (!sameSurface(ref, got))
                    {
                        mismatches++;
                        cout << "rasterBlitFast: mismatch, format " << f << " iteration " << iter
                             << " kind " << job.kind << " rop " << job.rop << " level " << l
                             << endl;
                    }
                }
            }
        }
        rasterBlitFastPathEnable(true);
        rasterKernelsForce(original);

        cout << "rasterBlitFast: " << jobs << " jobs, " << comparisons << " comparisons on "
             << fastLevels << " kernel level(s), " << mismatches << " mismatches" << endl;
        TESTS_ASSERT(mismatches == 0);
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterBlitFast g_globalTestRasterBlitFast;
