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
 * test_rasterGlyphFast.cpp
 *
 * Differential tests of the lean glyph path (rasterGlyph.cpp). Random glyph sets of A8, A1
 * and ARGB glyphs (empty glyphs, missing ids, switches, overlapping placements), every
 * mask format or none (the accumulated path and the direct path), solid and image sources,
 * the destinations A8R8G8B8, X8R8G8B8, A8 and A1 (one with an unaligned row, which takes the
 * full path), clip rectangle lists, and the operators OVER (the lean case), SRC, ADD, XOR
 * and two blend modes. Each call runs the full per-placement path (rasterGlyphFastPathEnable
 * (false)) and the lean path, and the two destinations and their draw counts must match byte
 * for byte, at every available kernel level.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterGlyph.h"
#include "Vision/raster/internal/rasterKernels.h"
#include "Vision/raster/internal/rasterInternal.h"
#include "testUtils.h"

#include "tests.h"

namespace {

// A small deterministic generator (LCG, high bits).
class cRnd
{
public:
    explicit cRnd(uint32 seed) : m_state(seed) {}
    uint32 next()
    {
        m_state = m_state * 1664525u + 1013904223u;
        return m_state >> 8;
    }
    // A value in [lo, hi].
    int32 range(int32 lo, int32 hi) { return lo + (int32)(next() % (uint32)(hi - lo + 1)); }

private:
    uint32 m_state;
};

const RasterPictOp OPS[] = {
    RASTER_PICT_OVER, RASTER_PICT_OVER, RASTER_PICT_OVER, RASTER_PICT_SRC, RASTER_PICT_ADD,
    RASTER_PICT_XOR, RASTER_PICT_MULTIPLY, RASTER_PICT_SOFT_LIGHT
};
const uint32 OP_COUNT = sizeof(OPS) / sizeof(OPS[0]);

const RasterSimdLevel LEVELS[] = { RASTER_SIMD_SCALAR, RASTER_SIMD_SSE2, RASTER_SIMD_AVX2, RASTER_SIMD_NEON };
const uint32 LEVEL_COUNT = sizeof(LEVELS) / sizeof(LEVELS[0]);

const uint32 GLYPH_IDS = 14;

// A destination of random bytes in a format, with an optional offset of its first row (an
// unaligned row takes the full path, which must give the same bytes).
class cSurface
{
public:
    void make(RasterCompFormat fmt, uint32 w, uint32 h, uint32 offset, cRnd& rnd)
    {
        m_fmt = fmt;
        m_w = w;
        m_h = h;
        m_stride = (fmt == RASTER_COMP_A8R8G8B8 || fmt == RASTER_COMP_X8R8G8B8) ? 4 * w
                 : (fmt == RASTER_COMP_A8 ? w : (w + 7) / 8);
        m_stride += (rnd.next() % 2) * ((fmt == RASTER_COMP_A8R8G8B8) ? 4 : 1);
        m_offset = offset;
        m_bytes.changeSize(m_stride * h + 8);
        for (uint32 i = 0; i < m_bytes.getSize(); i++)
            m_bytes[i] = (uint8)rnd.next();
    }

    void copyFrom(const cSurface& o)
    {
        m_fmt = o.m_fmt;
        m_w = o.m_w;
        m_h = o.m_h;
        m_stride = o.m_stride;
        m_offset = o.m_offset;
        m_bytes.changeSize(o.m_bytes.getSize());
        for (uint32 i = 0; i < o.m_bytes.getSize(); i++)
            m_bytes[i] = o.m_bytes[i];
    }

    bool same(const cSurface& o) const
    {
        if (m_bytes.getSize() != o.m_bytes.getSize())
            return false;
        for (uint32 i = 0; i < m_bytes.getSize(); i++)
            if (m_bytes[i] != o.m_bytes[i])
                return false;
        return true;
    }

    cRasterCompImage image() { return cRasterCompImage::makeImage(m_bytes.getBuffer() + m_offset, m_w, m_h, (int32)m_stride, m_fmt, RASTER_COMP_REPEAT_NONE); }

private:
    cArray<uint8> m_bytes;
    RasterCompFormat m_fmt;
    uint32 m_w;
    uint32 m_h;
    uint32 m_stride;
    uint32 m_offset;
};

// A glyph set of one format: random glyphs, some empty, origins and advances random.
void fillSet(cRasterGlyphSet& set, RasterCompFormat fmt, cRnd& rnd)
{
    for (uint32 id = 0; id < GLYPH_IDS; id++)
    {
        uint32 w = rnd.next() % 10;
        uint32 h = rnd.next() % 10;
        if (rnd.next() % 8 == 0)
            w = 0;
        uint32 rowBytes = (fmt == RASTER_COMP_A1) ? (w + 7) / 8 : ((fmt == RASTER_COMP_A8) ? w : 4 * w);
        uint32 stride = rowBytes + (rnd.next() % 2) * 2;
        cArray<uint8> bits;
        bits.changeSize(stride * h + 1);
        for (uint32 i = 0; i < bits.getSize(); i++)
            bits[i] = (uint8)rnd.next();
        set.addGlyph(id, w, h, rnd.range(-3, 3), rnd.range(-3, 3), rnd.range(-2, 12), rnd.range(-2, 3),
                     bits.getBuffer(), stride);
    }
}

// One call: random ops, glyph elements (with switches, missing ids and overlaps), a solid or
// an image source, a mask format or none, a destination with clip rectangles. The full path
// (rasterGlyphFastPathEnable(false)) is compared with the lean path, byte for byte.
uint32 runCase(cRnd& rnd, cRasterGlyphSet& setA8, cRasterGlyphSet& setA1, cRasterGlyphSet& setArgb,
               bool& differs)
{
    const RasterPictOp op = OPS[rnd.next() % OP_COUNT];
    const uint32 dstW = 1 + rnd.next() % 40;
    const uint32 dstH = 1 + rnd.next() % 30;
    const RasterCompFormat dstFmts[] = { RASTER_COMP_A8R8G8B8, RASTER_COMP_X8R8G8B8, RASTER_COMP_A8, RASTER_COMP_A1 };
    const RasterCompFormat dstFmt = dstFmts[rnd.next() % 4];
    cSurface dst;
    dst.make(dstFmt, dstW, dstH, (rnd.next() % 6 == 0) ? 1 : 0, rnd);

    // The source: solid (most cases), or an A8R8G8B8 image.
    cRasterCompImage src;
    cSurface srcBuf;
    if (rnd.next() % 4 != 0)
    {
        src = cRasterCompImage::makeSolid((rnd.next() & 1) ? 0xFF203040u : rnd.next());
    }
    else
    {
        srcBuf.make(RASTER_COMP_A8R8G8B8, dstW + 4, dstH + 4, 0, rnd);
        src = srcBuf.image();
    }

    // The mask format: none, or an accumulated A8, A1 or ARGB mask.
    const RasterCompFormat maskFmts[] = { RASTER_COMP_A8, RASTER_COMP_A1, RASTER_COMP_A8R8G8B8 };
    const bool accumulate = (rnd.next() % 2) == 0;
    const RasterCompFormat maskFormat = maskFmts[rnd.next() % 3];

    // The clip rectangles of the destination (sometimes none).
    cArray<cRasterRect> clip;
    const bool hasClip = (rnd.next() % 2) == 0;
    if (hasClip)
    {
        uint32 n = rnd.next() % 4;
        clip.changeSize(n);
        for (uint32 i = 0; i < n; i++)
        {
            int32 l = rnd.range(-3, (int32)dstW);
            int32 t = rnd.range(-3, (int32)dstH);
            clip[i] = cRasterRect(l, t, l + rnd.range(0, 25), t + rnd.range(0, 20));
        }
    }

    // The glyph elements.
    cArray<RasterGlyphElt> elts;
    cArray<uint32> ids;
    ids.changeSize(64);
    for (uint32 i = 0; i < ids.getSize(); i++)
        ids[i] = rnd.next() % (GLYPH_IDS + 3);
    cRasterGlyphSet* sets[3] = { &setA8, &setA1, &setArgb };
    const uint32 eltCount = 1 + rnd.next() % 5;
    uint32 used = 0;
    for (uint32 e = 0; e < eltCount; e++)
    {
        if (rnd.next() % 4 == 0)
        {
            elts.append(RasterGlyphElt::makeSwitch(sets[rnd.next() % 3]));
            continue;
        }
        uint32 count = 1 + rnd.next() % 8;
        if (used + count > ids.getSize())
            break;
        elts.append(RasterGlyphElt::makeGlyphs(rnd.range(-5, 5), rnd.range(-4, 4), ids.getBuffer() + used, count));
        used += count;
    }
    // The initial set: the A8 one (or none, sometimes).
    cRasterGlyphSet* first = (rnd.next() % 8 == 0) ? NULL : sets[rnd.next() % 3];
    const int32 dstX = rnd.range(-4, 4);
    const int32 dstY = rnd.range(-3, 3);
    const int32 srcX = rnd.range(-6, 6);
    const int32 srcY = rnd.range(-6, 6);

    cSurface ref;
    ref.copyFrom(dst);
    cSurface lean;
    lean.copyFrom(dst);

    // Reference: the full path.
    rasterGlyphFastPathEnable(false);
    cRasterCompImage refDst = ref.image();
    if (hasClip)
        refDst.setClip(clip.getBuffer(), clip.getSize());
    uint32 refDrawn = rasterCompositeGlyphs(op, src, srcX, srcY, refDst, dstX, dstY, first,
                                            accumulate ? &maskFormat : NULL,
                                            elts.getBuffer(), elts.getSize());
    // Lean path.
    rasterGlyphFastPathEnable(true);
    cRasterCompImage leanDst = lean.image();
    if (hasClip)
        leanDst.setClip(clip.getBuffer(), clip.getSize());
    uint32 leanDrawn = rasterCompositeGlyphs(op, src, srcX, srcY, leanDst, dstX, dstY, first,
                                             accumulate ? &maskFormat : NULL,
                                             elts.getBuffer(), elts.getSize());
    if ((refDrawn != leanDrawn) || !ref.same(lean))
    {
        differs = true;
    }
    return refDrawn;
}

class cTestRasterGlyphFast : public cTestObject
{
public:
    virtual void test()
    {
        const RasterSimdLevel original = rasterKernels().level();
        cRnd rnd(0x61F7);
        uint32 cases = 0;
        uint32 mismatches = 0;
        uint32 levelsTested = 0;
        uint32 drawn = 0;
        for (uint32 l = 0; l < LEVEL_COUNT; l++)
        {
            if (!rasterKernelsForce(LEVELS[l]))
                continue;
            levelsTested++;
            for (uint32 iter = 0; iter < 2500; iter++)
            {
                cRasterGlyphSet setA8(RASTER_COMP_A8);
                cRasterGlyphSet setA1(RASTER_COMP_A1);
                cRasterGlyphSet setArgb(RASTER_COMP_A8R8G8B8);
                fillSet(setA8, RASTER_COMP_A8, rnd);
                fillSet(setA1, RASTER_COMP_A1, rnd);
                fillSet(setArgb, RASTER_COMP_A8R8G8B8, rnd);
                bool differs = false;
                drawn += runCase(rnd, setA8, setA1, setArgb, differs);
                cases++;
                if (differs)
                {
                    mismatches++;
                    cout << "rasterGlyphFast: mismatch at level " << l << " case " << iter << endl;
                }
            }
        }
        rasterGlyphFastPathEnable(true);
        rasterKernelsForce(original);
        cout << "rasterGlyphFast: " << cases << " cases, " << drawn << " glyphs drawn on "
             << levelsTested << " kernel level(s), " << mismatches << " mismatches" << endl;
        TESTS_ASSERT(levelsTested >= 1);
        TESTS_ASSERT(mismatches == 0);
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterGlyphFast g_globalTestRasterGlyphFast;

} // namespace
