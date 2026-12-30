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
 * bench_raster.cpp
 *
 * Benchmark of the raster and compositing engine. Every scene is fixed and
 * deterministic: the pixels come from fixed-seed generators, so each scene has
 * the same destination bytes on every run. The checksum of a scene is the FNV-1a
 * hash of the destination rows after one execution from the prepared state, which
 * shows that an optimization keeps the output bit-identical.
 *
 * Usage: vision_bench [--list] [--quick] [--dump DIR | --compare DIR] [name ...]
 *   --list         print the scene names and exit
 *   --quick        one timed run after the warm-up (instead of five)
 *   --dump DIR     write the destination pixels of each scene to DIR/<name>.raw
 *                  (DIR must exist); no timing
 *   --compare DIR  render each scene and compare it with DIR/<name>.raw: the largest
 *                  channel error and the share of differing pixels are printed, and
 *                  the exit status is 1 when a scene exceeds its tolerance (kTolerances)
 *   name           run only the scenes with this name (may be repeated)
 *
 * The approximate build (VISION_FAST_MATH=ON) is checked against the exact one: dump
 * with -DVISION_FAST_MATH=OFF, then compare with the default build.
 *
 * Every scene is prepared (untimed), run once to warm up, then timed; the best of
 * the timed runs is printed in milliseconds with the checksum.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "xStl/data/string.h"
#include "xStl/except/exception.h"
#include "xStl/stream/ioStream.h"
#include "xStl/stream/fileStream.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"
#include "Vision/raster/rasterBlit.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterFill.h"
#include "Vision/raster/rasterTrapezoid.h"
#include "Vision/raster/rasterGlyph.h"

namespace {

#define BENCH_CHECK(condition) if (!(condition)) { XSTL_THROW(cException, XSTL_STRING("Benchmark check failed")); }

const uint32 kSeed = 0x5EED1234u;
const uint32 kFnvOffset = 2166136261u;
const uint32 kFnvPrime = 16777619u;

// Pseudo-random numbers (the same generator as the layer tests), fixed seeds.
uint32 nextRandom(uint32& seed)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 16) & 0x7FFF;
}

void storeLe32(uint8* p, uint32 v)
{
    p[0] = (uint8)v;
    p[1] = (uint8)(v >> 8);
    p[2] = (uint8)(v >> 16);
    p[3] = (uint8)(v >> 24);
}

// A valid premultiplied 0xAARRGGBB value: each colour channel is at most the alpha.
uint32 randomPremultArgb(uint32& seed)
{
    uint32 a = nextRandom(seed) & 0xFF;
    uint32 r = nextRandom(seed) % (a + 1);
    uint32 g = nextRandom(seed) % (a + 1);
    uint32 b = nextRandom(seed) % (a + 1);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

void fillRandomArgb(uint8* bytes, uint32 pixels, uint32& seed)
{
    for (uint32 i = 0; i < pixels; i++)
        storeLe32(bytes + 4 * i, randomPremultArgb(seed));
}

void hashBytes(uint32& hash, const uint8* p, uint32 count)
{
    for (uint32 i = 0; i < count; i++)
    {
        hash ^= p[i];
        hash *= kFnvPrime;
    }
}

// A fixed-point coordinate (16.16) of a whole pixel plus a fraction.
int32 fixedAt(int32 pixel, uint32 fraction)
{
    return pixel * 65536 + (int32)fraction;
}

// The destination of a scene after execute(): its size, bytes per pixel and the pixel
// bytes as packed rows (no row padding).
struct cDestination
{
    uint32 width;
    uint32 height;
    uint32 bpp;
    cArray<uint8> bytes;

    void reset(uint32 w, uint32 h, uint32 bytesPerPixel)
    {
        width = w;
        height = h;
        bpp = bytesPerPixel;
        bytes.changeSize(w * h * bytesPerPixel);
    }
};

// A benchmark scene. prepare() restores the starting state (not timed), execute()
// is the timed work, readout() copies the destination out.
class cScene
{
public:
    virtual ~cScene() {}
    virtual void prepare() = 0;
    virtual void execute() = 0;
    virtual void readout(cDestination& dest) const = 0;

    uint32 checksum() const
    {
        cDestination dest;
        readout(dest);
        uint32 hash = kFnvOffset;
        hashBytes(hash, dest.bytes.getBuffer(), dest.bytes.getSize());
        return hash;
    }
};

// A 32 bit A8R8G8B8 destination in a byte buffer, restored from a copy of its start.
class cRgbaTarget
{
public:
    cRgbaTarget(uint32 w, uint32 h, uint32& seed) : m_w(w), m_h(h)
    {
        m_bytes.changeSize(4 * w * h);
        fillRandomArgb(m_bytes.getBuffer(), w * h, seed);
        m_init.changeSize(4 * w * h);
        cOS::memcpy(m_init.getBuffer(), m_bytes.getBuffer(), 4 * w * h);
        m_view = cRasterCompImage::makeImage(m_bytes.getBuffer(), w, h, (int32)(4 * w),
                                             RASTER_COMP_A8R8G8B8);
    }

    void restore()
    {
        cOS::memcpy(m_bytes.getBuffer(), m_init.getBuffer(), 4 * m_w * m_h);
    }

    cRasterCompImage& view() { return m_view; }

    void readout(cDestination& dest) const
    {
        dest.reset(m_w, m_h, 4);
        cOS::memcpy(dest.bytes.getBuffer(), m_bytes.getBuffer(), 4 * m_w * m_h);
    }

private:
    uint32 m_w;
    uint32 m_h;
    cArray<uint8> m_bytes;
    cArray<uint8> m_init;
    cRasterCompImage m_view;
};

// An A8 mask in a byte buffer (rows padded to 4 bytes), cleared before every run.
class cMaskTarget
{
public:
    cMaskTarget(uint32 w, uint32 h) : m_w(w), m_h(h), m_stride((w + 3) & ~3u)
    {
        m_bytes.changeSize(m_stride * h);
        m_view = cRasterCompImage::makeImage(m_bytes.getBuffer(), w, h, (int32)m_stride,
                                             RASTER_COMP_A8);
    }

    void restore()
    {
        for (uint32 i = 0; i < m_bytes.getSize(); i++)
            m_bytes[i] = 0;
    }

    cRasterCompImage& view() { return m_view; }

    void readout(cDestination& dest) const
    {
        dest.reset(m_w, m_h, 1);
        for (uint32 y = 0; y < m_h; y++)
            cOS::memcpy(dest.bytes.getBuffer() + y * m_w, m_bytes.getBuffer() + y * m_stride, m_w);
    }

private:
    uint32 m_w;
    uint32 m_h;
    uint32 m_stride;
    cArray<uint8> m_bytes;
    cRasterCompImage m_view;
};

// A surface destination restored from a copy of its start (all of its buffer).
class cSurfaceTarget
{
public:
    cSurfaceTarget() {}

    void capture()
    {
        m_init.changeSize(m_surface.getBufferSize());
        cOS::memcpy(m_init.getBuffer(), m_surface.bits(), m_surface.getBufferSize());
    }

    void restore()
    {
        cOS::memcpy(m_surface.bits(), m_init.getBuffer(), m_surface.getBufferSize());
    }

    // The surface holds 8 bit (palette indices) or 32 bit pixels only.
    void readout(cDestination& dest) const
    {
        uint32 bpp = m_surface.getBitsPerPixel() / 8;
        uint32 w = m_surface.getWidth();
        uint32 h = m_surface.getHeight();
        dest.reset(w, h, bpp);
        for (uint32 y = 0; y < h; y++)
            cOS::memcpy(dest.bytes.getBuffer() + y * w * bpp, m_surface.rowPtr(y), w * bpp);
    }

    cRasterSurface m_surface;

private:
    cArray<uint8> m_init;
};

// The gradient stops used by all the gradient scenes (16 bit colours, 16.16 positions).
RasterGradientStop makeStop(int32 position, uint16 r, uint16 g, uint16 b, uint16 a)
{
    RasterGradientStop s;
    s.position = position;
    s.red = r;
    s.green = g;
    s.blue = b;
    s.alpha = a;
    return s;
}

// Source kinds of a composite scene.
enum
{
    kSrcImage,
    kSrcSolid,
    kSrcLinearPad,
    kSrcLinearNormal,
    kSrcRadialPad,
    kSrcRadialNormal,
    kSrcConical
};

// Mask kinds of a composite scene.
enum
{
    kMaskNone,
    kMaskA8,
    kMaskComponent
};

// rasterComposite of a source (image, solid or gradient) and an optional mask onto
// an A8R8G8B8 destination of w x h pixels.
class cCompositeScene : public cScene
{
public:
    cCompositeScene(RasterPictOp op, uint32 src, uint32 mask, uint32 w, uint32 h)
        : m_seed(kSeed), m_op(op), m_hasMask(mask != kMaskNone), m_w(w), m_h(h),
          m_dst(w, h, m_seed)
    {
        makeSource(src);
        makeMask(mask);
    }

    virtual void prepare() { m_dst.restore(); }

    virtual void execute()
    {
        rasterComposite(m_op, m_src, 0, 0, m_hasMask ? &m_mask : NULL, 0, 0,
                        m_dst.view(), 0, 0, m_w, m_h);
    }

    virtual void readout(cDestination& dest) const { m_dst.readout(dest); }

private:
    void makeSource(uint32 src)
    {
        RasterGradientStop stops[4];
        stops[0] = makeStop(0, 65535, 0, 0, 65535);
        stops[1] = makeStop(19661, 0, 65535, 0, 40000);
        stops[2] = makeStop(45875, 0, 0, 65535, 65535);
        stops[3] = makeStop(65536, 65535, 65535, 0, 20000);
        int32 cx = (int32)(m_w << 15);
        int32 cy = (int32)(m_h << 15);
        switch (src)
        {
        case kSrcImage:
            m_srcBytes.changeSize(4 * m_w * m_h);
            fillRandomArgb(m_srcBytes.getBuffer(), m_w * m_h, m_seed);
            m_src = cRasterCompImage::makeImage(m_srcBytes.getBuffer(), m_w, m_h, (int32)(4 * m_w),
                                                RASTER_COMP_A8R8G8B8);
            break;
        case kSrcSolid:
            m_src = cRasterCompImage::makeSolid(0x80402010u);
            break;
        case kSrcLinearPad:
        case kSrcLinearNormal:
            // The parameter runs 0..2 across the image, so the repeat modes differ.
            m_src = cRasterCompImage::makeLinearGradient(
                0, 0, (int32)((m_w / 2) << 16), (int32)(m_h << 15), stops, 4,
                src == kSrcLinearPad ? RASTER_COMP_REPEAT_PAD : RASTER_COMP_REPEAT_NORMAL);
            break;
        case kSrcRadialPad:
        case kSrcRadialNormal:
            m_src = cRasterCompImage::makeRadialGradient(
                cx, cy, 0, cx, cy, (int32)(300 << 16), stops, 4,
                src == kSrcRadialPad ? RASTER_COMP_REPEAT_PAD : RASTER_COMP_REPEAT_NORMAL);
            break;
        case kSrcConical:
            m_src = cRasterCompImage::makeConicalGradient(cx, cy, (int32)(30 << 16), stops, 4,
                                                          RASTER_COMP_REPEAT_NONE);
            break;
        }
    }

    void makeMask(uint32 mask)
    {
        if (mask == kMaskA8)
        {
            uint32 stride = (m_w + 3) & ~3u;
            m_maskBytes.changeSize(stride * m_h);
            for (uint32 i = 0; i < m_maskBytes.getSize(); i++)
                m_maskBytes[i] = (uint8)nextRandom(m_seed);
            m_mask = cRasterCompImage::makeImage(m_maskBytes.getBuffer(), m_w, m_h, (int32)stride,
                                                 RASTER_COMP_A8);
        } else if (mask == kMaskComponent)
        {
            m_maskBytes.changeSize(4 * m_w * m_h);
            fillRandomArgb(m_maskBytes.getBuffer(), m_w * m_h, m_seed);
            m_mask = cRasterCompImage::makeImage(m_maskBytes.getBuffer(), m_w, m_h, (int32)(4 * m_w),
                                                 RASTER_COMP_A8R8G8B8);
            m_mask.setComponentAlpha(true);
        }
    }

    uint32 m_seed;
    RasterPictOp m_op;
    bool m_hasMask;
    uint32 m_w;
    uint32 m_h;
    cRgbaTarget m_dst;
    cArray<uint8> m_srcBytes;
    cArray<uint8> m_maskBytes;
    cRasterCompImage m_src;
    cRasterCompImage m_mask;
};

// rasterExtFloodFill of a 4000 x 4000 palette surface from the top-left corner. The
// walls are 1 pixel lines at x = 500, 1000, ... with a gap at alternating ends, so the
// fill is a serpentine and not a single span per row.
class cFloodScene : public cScene
{
public:
    explicit cFloodScene(bool walls)
    {
        const uint32 size = 4000;
        m_target.m_surface.createOwned(size, size, cRasterFormat::makePalette(8));
        color palette[3];
        palette[0].red = palette[0].green = palette[0].blue = 255;   // 0 white
        palette[1].red = palette[1].green = palette[1].blue = 0;     // 1 black
        palette[2].red = 255; palette[2].green = palette[2].blue = 0;  // 2 red
        palette[0].alpha = palette[1].alpha = palette[2].alpha = 0;
        m_target.m_surface.setPalette(palette, 3);
        m_target.m_surface.fillAll(0);
        if (walls)
        {
            for (uint32 k = 1; k <= 7; k++)
                for (uint32 y = 0; y < size; y++)
                {
                    bool gap = (k & 1) ? (y >= 3800) : (y < 200);
                    if (!gap)
                        m_target.m_surface.pokePixel((int32)(k * 500), (int32)y, 1);
                }
        }
        m_target.capture();
        m_blit.brush = NULL;
        m_blit.pattern = 2;
        m_rgb.red = m_rgb.green = m_rgb.blue = 255;
        m_rgb.alpha = 0;
    }

    virtual void prepare() { m_target.restore(); }

    virtual void execute()
    {
        BENCH_CHECK(rasterExtFloodFill(m_target.m_surface, m_blit, 0, 0, m_rgb,
                                       RASTER_FLOODFILLSURFACE));
    }

    virtual void readout(cDestination& dest) const { m_target.readout(dest); }

private:
    cSurfaceTarget m_target;
    cRasterBlit m_blit;
    color m_rgb;
};

// Surface blits: a raster operation (blit), a stretch when the source size differs
// from the destination, or a solid PATCOPY fill.
class cBlitScene : public cScene
{
public:
    cBlitScene(uint32 rop, uint32 dstW, uint32 dstH, uint32 srcW, uint32 srcH)
        : m_rop(rop), m_dstW(dstW), m_dstH(dstH), m_srcW(srcW), m_srcH(srcH)
    {
        uint32 seed = kSeed;
        m_dst.m_surface.createOwned(dstW, dstH, cRasterFormat::makeBgra32());
        m_src.m_surface.createOwned(srcW, srcH, cRasterFormat::makeBgra32());
        for (uint32 y = 0; y < srcH; y++)
            for (uint32 x = 0; x < srcW; x++)
                m_src.m_surface.pokePixel((int32)x, (int32)y, randomPremultArgb(seed));
        for (uint32 y = 0; y < dstH; y++)
            for (uint32 x = 0; x < dstW; x++)
                m_dst.m_surface.pokePixel((int32)x, (int32)y, randomPremultArgb(seed));
        m_dst.capture();
    }

    virtual void prepare() { m_dst.restore(); }

    virtual void execute()
    {
        cRasterBlit params;
        if (m_rop == RASTER_PATCOPY)
            m_dst.m_surface.patBlt(m_dst.m_surface.getBounds(), m_rop, 0xFF336699u);
        else if (m_srcW != m_dstW || m_srcH != m_dstH)
            m_dst.m_surface.stretchBlt(params, 0, 0, (int32)m_dstW, (int32)m_dstH,
                                       m_src.m_surface, 0, 0, (int32)m_srcW, (int32)m_srcH, m_rop);
        else
            m_dst.m_surface.blit(params, 0, 0, (int32)m_dstW, (int32)m_dstH,
                                 m_src.m_surface, 0, 0, m_rop);
    }

    virtual void readout(cDestination& dest) const { m_dst.readout(dest); }

private:
    uint32 m_rop;
    uint32 m_dstW;
    uint32 m_dstH;
    uint32 m_srcW;
    uint32 m_srcH;
    cSurfaceTarget m_dst;
    cSurfaceTarget m_src;
};

// The trapezoid and triangle set of a scene: 2000 shapes of 8..208 pixels wide over a
// 1024 x 768 area, from a fixed seed.
void makeTrapezoids(cArray<cRasterFixedTrapezoid>& traps, uint32 count, uint32 w, uint32 h,
                    uint32& seed)
{
    traps.changeSize(count);
    for (uint32 i = 0; i < count; i++)
    {
        int32 cx = (int32)(nextRandom(seed) % w);
        int32 width = 8 + (int32)(nextRandom(seed) % 200);
        int32 dl = (int32)(nextRandom(seed) % 7) - 3;
        int32 dr = (int32)(nextRandom(seed) % 7) - 3;
        int32 top = (int32)(nextRandom(seed) % h);
        int32 height = 4 + (int32)(nextRandom(seed) % 120);
        cRasterFixedTrapezoid& t = traps[i];
        t.top = fixedAt(top, nextRandom(seed));
        t.bottom = fixedAt(top + height, nextRandom(seed));
        cRasterFixedPoint lt(fixedAt(cx, nextRandom(seed)), t.top);
        cRasterFixedPoint lb(fixedAt(cx + dl, nextRandom(seed)), t.bottom);
        cRasterFixedPoint rt(fixedAt(cx + width, nextRandom(seed)), t.top);
        cRasterFixedPoint rb(fixedAt(cx + width + dr, nextRandom(seed)), t.bottom);
        t.left = cRasterFixedLine(lt, lb);
        t.right = cRasterFixedLine(rt, rb);
    }
}

void makeTriangles(cArray<cRasterFixedTriangle>& tris, uint32 count, uint32 w, uint32 h,
                   uint32& seed)
{
    tris.changeSize(count);
    for (uint32 i = 0; i < count; i++)
    {
        // Each triangle lies within 64 pixels of a random centre.
        int32 cx = (int32)(nextRandom(seed) % w);
        int32 cy = (int32)(nextRandom(seed) % h);
        cRasterFixedPoint p[3];
        for (uint32 k = 0; k < 3; k++)
        {
            int32 x = cx + (int32)(nextRandom(seed) % 129) - 64;
            int32 y = cy + (int32)(nextRandom(seed) % 129) - 64;
            p[k] = cRasterFixedPoint(fixedAt(x, nextRandom(seed)), fixedAt(y, nextRandom(seed)));
        }
        tris[i] = cRasterFixedTriangle(p[0], p[1], p[2]);
    }
}

// rasterAddTrapezoids (kind 0) or rasterAddTriangles (kind 1) into an A8 mask.
class cTrapMaskScene : public cScene
{
public:
    cTrapMaskScene(bool triangles) : m_triangles(triangles), m_mask(1024, 768)
    {
        uint32 seed = kSeed;
        if (triangles)
            makeTriangles(m_tris, 2000, 1024, 768, seed);
        else
            makeTrapezoids(m_traps, 2000, 1024, 768, seed);
    }

    virtual void prepare() { m_mask.restore(); }

    virtual void execute()
    {
        if (m_triangles)
            rasterAddTriangles(m_mask.view(), 0, 0, m_tris.getBuffer(), m_tris.getSize());
        else
            rasterAddTrapezoids(m_mask.view(), 0, 0, m_traps.getBuffer(), m_traps.getSize());
    }

    virtual void readout(cDestination& dest) const { m_mask.readout(dest); }

private:
    bool m_triangles;
    cMaskTarget m_mask;
    cArray<cRasterFixedTrapezoid> m_traps;
    cArray<cRasterFixedTriangle> m_tris;
};

// rasterCompositeTrapezoids: the 2000 trapezoids composite a solid colour onto a
// 1024 x 768 destination.
class cTrapCompositeScene : public cScene
{
public:
    cTrapCompositeScene() : m_seed(kSeed), m_dst(1024, 768, m_seed)
    {
        makeTrapezoids(m_traps, 2000, 1024, 768, m_seed);
        m_src = cRasterCompImage::makeSolid(0xC0304070u);
    }

    virtual void prepare() { m_dst.restore(); }

    virtual void execute()
    {
        rasterCompositeTrapezoids(RASTER_PICT_OVER, m_src, 0, 0, m_dst.view(), RASTER_COMP_A8,
                                  m_traps.getBuffer(), m_traps.getSize());
    }

    virtual void readout(cDestination& dest) const { m_dst.readout(dest); }

private:
    uint32 m_seed;
    cRgbaTarget m_dst;
    cArray<cRasterFixedTrapezoid> m_traps;
    cRasterCompImage m_src;
};

// rasterCompositeGlyphs: 95 glyphs of 12 x 16 pixels, 2048 placements in 32 lines of
// 64, a solid colour source composited onto a 1024 x 768 destination.
class cGlyphScene : public cScene
{
public:
    explicit cGlyphScene(RasterCompFormat format)
        : m_seed(kSeed), m_format(format), m_set(format), m_dst(1024, 768, m_seed)
    {
        const uint32 glyphW = 12;
        const uint32 glyphH = 16;
        const uint32 stride = (format == RASTER_COMP_A1) ? 2 : glyphW;
        cArray<uint8> bits;
        bits.changeSize(stride * glyphH);
        for (uint32 id = 32; id < 127; id++)
        {
            for (uint32 i = 0; i < bits.getSize(); i++)
                bits[i] = (uint8)nextRandom(m_seed);
            m_set.addGlyph(id, glyphW, glyphH, 0, 12, 13, 0, bits.getBuffer(), stride);
        }
        m_ids.changeSize(2048);
        for (uint32 i = 0; i < m_ids.getSize(); i++)
            m_ids[i] = 32 + nextRandom(m_seed) % 95;
        for (uint32 line = 0; line < 32; line++)
        {
            int32 dx = (line == 0) ? 20 : -64 * 13;
            int32 dy = (line == 0) ? 20 : 18;
            m_elts.append(RasterGlyphElt::makeGlyphs(dx, dy, m_ids.getBuffer() + 64 * line, 64));
        }
        m_src = cRasterCompImage::makeSolid(0xFF203040u);
    }

    virtual void prepare() { m_dst.restore(); }

    virtual void execute()
    {
        uint32 drawn = rasterCompositeGlyphs(RASTER_PICT_OVER, m_src, 0, 0, m_dst.view(), 0, 0,
                                             &m_set, &m_format, m_elts.getBuffer(), m_elts.getSize());
        BENCH_CHECK(drawn == 2048);
    }

    virtual void readout(cDestination& dest) const { m_dst.readout(dest); }

private:
    uint32 m_seed;
    RasterCompFormat m_format;
    cRasterGlyphSet m_set;
    cRgbaTarget m_dst;
    cArray<uint32> m_ids;
    cArray<RasterGlyphElt> m_elts;
    cRasterCompImage m_src;
};

// One entry of the scene table. The meaning of the fields depends on the kind:
// composite (op, src, mask, w x h), blit (op = ROP3, w x h destination, srcW x srcH
// source), mask and glyph scenes use the size only.
enum
{
    kKindComposite,
    kKindFloodPlain,
    kKindFloodWalls,
    kKindBlit,
    kKindTrapMask,
    kKindTriMask,
    kKindTrapComposite,
    kKindGlyphA8,
    kKindGlyphA1
};

struct cSceneSpec
{
    const char* name;
    uint32 kind;
    uint32 op;
    uint32 src;
    uint32 mask;
    uint32 w;
    uint32 h;
    uint32 srcW;
    uint32 srcH;
};

struct cOpName
{
    uint32 op;
    const char* name;
};

// Every Porter-Duff operator and blend mode (the ones rasterPictOpSupported accepts).
const cOpName kOpNames[] = {
    { RASTER_PICT_CLEAR,         "op_CLEAR" },
    { RASTER_PICT_SRC,           "op_SRC" },
    { RASTER_PICT_DST,           "op_DST" },
    { RASTER_PICT_OVER,          "op_OVER" },
    { RASTER_PICT_OVER_REVERSE,  "op_OVER_REVERSE" },
    { RASTER_PICT_IN,            "op_IN" },
    { RASTER_PICT_IN_REVERSE,    "op_IN_REVERSE" },
    { RASTER_PICT_OUT,           "op_OUT" },
    { RASTER_PICT_OUT_REVERSE,   "op_OUT_REVERSE" },
    { RASTER_PICT_ATOP,          "op_ATOP" },
    { RASTER_PICT_ATOP_REVERSE,  "op_ATOP_REVERSE" },
    { RASTER_PICT_XOR,           "op_XOR" },
    { RASTER_PICT_ADD,           "op_ADD" },
    { RASTER_PICT_SATURATE,      "op_SATURATE" },
    { RASTER_PICT_MULTIPLY,      "op_MULTIPLY" },
    { RASTER_PICT_SCREEN,        "op_SCREEN" },
    { RASTER_PICT_OVERLAY,       "op_OVERLAY" },
    { RASTER_PICT_DARKEN,        "op_DARKEN" },
    { RASTER_PICT_LIGHTEN,       "op_LIGHTEN" },
    { RASTER_PICT_COLOR_DODGE,   "op_COLOR_DODGE" },
    { RASTER_PICT_COLOR_BURN,    "op_COLOR_BURN" },
    { RASTER_PICT_HARD_LIGHT,    "op_HARD_LIGHT" },
    { RASTER_PICT_SOFT_LIGHT,    "op_SOFT_LIGHT" },
    { RASTER_PICT_DIFFERENCE,    "op_DIFFERENCE" },
    { RASTER_PICT_EXCLUSION,     "op_EXCLUSION" },
    { RASTER_PICT_HSL_HUE,       "op_HSL_HUE" },
    { RASTER_PICT_HSL_SATURATION,"op_HSL_SATURATION" },
    { RASTER_PICT_HSL_COLOR,     "op_HSL_COLOR" },
    { RASTER_PICT_HSL_LUMINOSITY,"op_HSL_LUMINOSITY" }
};

// The fixed scenes, in the order they are printed.
const cSceneSpec kFixedScenes[] = {
    { "over_1024x768",           kKindComposite, RASTER_PICT_OVER, kSrcImage, kMaskNone, 1024, 768, 0, 0 },
    { "over_solid",              kKindComposite, RASTER_PICT_OVER, kSrcSolid, kMaskNone, 1024, 768, 0, 0 },
    { "src_copy",                kKindComposite, RASTER_PICT_SRC,  kSrcSolid, kMaskNone, 1024, 768, 0, 0 },
    { "add",                     kKindComposite, RASTER_PICT_ADD,  kSrcSolid, kMaskNone, 1024, 768, 0, 0 },
    { "over_mask_a8",            kKindComposite, RASTER_PICT_OVER, kSrcImage, kMaskA8,   1024, 768, 0, 0 },
    { "over_mask_component",     kKindComposite, RASTER_PICT_OVER, kSrcImage, kMaskComponent, 1024, 768, 0, 0 },
    { "gradient_linear_pad",     kKindComposite, RASTER_PICT_OVER, kSrcLinearPad,    kMaskNone, 1024, 768, 0, 0 },
    { "gradient_linear_normal",  kKindComposite, RASTER_PICT_OVER, kSrcLinearNormal, kMaskNone, 1024, 768, 0, 0 },
    { "gradient_radial_pad",     kKindComposite, RASTER_PICT_OVER, kSrcRadialPad,    kMaskNone, 1024, 768, 0, 0 },
    { "gradient_radial_normal",  kKindComposite, RASTER_PICT_OVER, kSrcRadialNormal, kMaskNone, 1024, 768, 0, 0 },
    { "gradient_conical",        kKindComposite, RASTER_PICT_OVER, kSrcConical,      kMaskNone, 1024, 768, 0, 0 },
    { "flood_4000x4000",         kKindFloodPlain, 0, 0, 0, 4000, 4000, 0, 0 },
    { "flood_4000x4000_walls",   kKindFloodWalls, 0, 0, 0, 4000, 4000, 0, 0 },
    { "blit_copy",               kKindBlit, RASTER_SRCCOPY,  0, 0, 1024, 768, 1024, 768 },
    { "blit_stretch_up",         kKindBlit, RASTER_SRCCOPY,  0, 0, 1024, 768, 640, 480 },
    { "blit_stretch_down",       kKindBlit, RASTER_SRCCOPY,  0, 0, 400, 300, 1024, 768 },
    { "patblt_solid",            kKindBlit, RASTER_PATCOPY,  0, 0, 1024, 768, 0, 0 },
    { "blit_srcinvert",          kKindBlit, RASTER_SRCINVERT, 0, 0, 1024, 768, 1024, 768 },
    { "blit_srcand",             kKindBlit, RASTER_SRCAND,   0, 0, 1024, 768, 1024, 768 },
    { "trapezoid_mask_a8",       kKindTrapMask, 0, 0, 0, 1024, 768, 0, 0 },
    { "triangle_mask_a8",        kKindTriMask, 0, 0, 0, 1024, 768, 0, 0 },
    { "trapezoid_composite",     kKindTrapComposite, 0, 0, 0, 1024, 768, 0, 0 },
    { "glyph_a8",                kKindGlyphA8, 0, 0, 0, 1024, 768, 0, 0 },
    { "glyph_a1",                kKindGlyphA1, 0, 0, 0, 1024, 768, 0, 0 }
};

cScene* createScene(const cSceneSpec& s)
{
    switch (s.kind)
    {
    case kKindComposite:
        return new cCompositeScene((RasterPictOp)s.op, s.src, s.mask, s.w, s.h);
    case kKindFloodPlain:
        return new cFloodScene(false);
    case kKindFloodWalls:
        return new cFloodScene(true);
    case kKindBlit:
        return new cBlitScene(s.op, s.w, s.h, s.srcW, s.srcH);
    case kKindTrapMask:
        return new cTrapMaskScene(false);
    case kKindTriMask:
        return new cTrapMaskScene(true);
    case kKindTrapComposite:
        return new cTrapCompositeScene();
    case kKindGlyphA8:
        return new cGlyphScene(RASTER_COMP_A8);
    case kKindGlyphA1:
        return new cGlyphScene(RASTER_COMP_A1);
    }
    return NULL;
}

// The scenes of the op_<NAME> family: 512 x 384, image source, no mask.
void addOpScenes(cArray<cSceneSpec>& scenes)
{
    for (uint32 i = 0; i < sizeof(kOpNames) / sizeof(kOpNames[0]); i++)
    {
        if (!rasterPictOpSupported(kOpNames[i].op))
            continue;
        cSceneSpec spec = { kOpNames[i].name, kKindComposite, kOpNames[i].op, kSrcImage,
                            kMaskNone, 512, 384, 0, 0 };
        scenes.append(spec);
    }
}

// Best time of 'reps' runs after one warm-up run, in nanoseconds.
uint64 measure(cScene& scene, uint32 reps)
{
    scene.prepare();
    scene.execute();
    uint64 best = 0;
    for (uint32 r = 0; r < reps; r++)
    {
        scene.prepare();
        uint64 start = cOS::getMonotonicNanoseconds();
        scene.execute();
        uint64 elapsed = cOS::getMonotonicNanoseconds() - start;
        if (r == 0 || elapsed < best)
            best = elapsed;
    }
    return best;
}

// Milliseconds with two decimals, rounded.
void printMilliseconds(uint64 nanoseconds)
{
    uint64 hundredths = (nanoseconds + 5000) / 10000;
    cout << (uint32)(hundredths / 100) << '.';
    if (hundredths % 100 < 10)
        cout << '0';
    cout << (uint32)(hundredths % 100);
}

// Eight lower case hex digits.
void printChecksum(uint32 value)
{
    static const char digits[] = "0123456789abcdef";
    char text[9];
    for (uint32 i = 0; i < 8; i++)
        text[i] = digits[(value >> (28 - 4 * i)) & 0xF];
    text[8] = 0;
    cout << text;
}

// The tolerance of a scene in --compare: the largest channel error (levels, 0..255) and
// the share of differing pixels in parts per million. A scene that is not listed must
// match its dump exactly. The values are measured with the default (fast) build against
// the exact one, on x86-64 (AVX2 and scalar kernels) and on arm64 (NEON; both machines
// measure the same numbers). The shares are the measured ones rounded up to 0.1 percent.
struct cTolerance
{
    const char* name;
    uint32 maxError;
    uint32 maxPpm;
};

const cTolerance kTolerances[] = {
    { "over_1024x768", 1, 766000 },
    { "over_solid", 1, 818000 },
    { "over_mask_a8", 2, 923000 },
    { "over_mask_component", 2, 925000 },
    { "gradient_linear_pad", 1, 791000 },
    { "gradient_linear_normal", 1, 867000 },
    { "gradient_radial_pad", 1, 769000 },
    { "gradient_radial_normal", 1, 867000 },
    { "gradient_conical", 2, 860000 },
    { "trapezoid_composite", 2, 878000 },
    { "glyph_a8", 2, 461000 },
    { "op_OVER", 1, 772000 },
    { "op_OVER_REVERSE", 1, 780000 },
    { "op_IN", 1, 767000 },
    { "op_IN_REVERSE", 1, 776000 },
    { "op_OUT", 1, 780000 },
    { "op_OUT_REVERSE", 1, 772000 },
    { "op_ATOP", 2, 934000 },
    { "op_ATOP_REVERSE", 2, 936000 },
    { "op_XOR", 2, 946000 },
    { "op_SATURATE", 1, 349000 },
    // On arm64 the fast build may fuse multiply-add in the double precision blend
    // formulas, which moves a few pixels by one level.
    { "op_COLOR_DODGE", 1, 100 },
    { "op_COLOR_BURN", 1, 100 },
    { "op_SOFT_LIGHT", 1, 100 },
    { "op_HSL_HUE", 1, 100 },
    { "op_HSL_SATURATION", 1, 100 },
    { "op_HSL_COLOR", 1, 100 },
    { "op_HSL_LUMINOSITY", 1, 100 }
};

// A dump file: a header of three little endian 32 bit values (width, height, bytes per
// pixel) followed by the packed pixel bytes.
const uint32 kDumpHeaderSize = 12;

cString dumpPath(const cString& dir, const char* name)
{
    return dir + cString("/") + cString(name) + cString(".raw");
}

// Writes the whole buffer (the stream may accept fewer bytes per call).
void writeAll(cFileStream& file, const uint8* p, uint32 count)
{
    uint32 done = 0;
    while (done < count)
    {
        uint32 n = file.write(p + done, count - done);
        if (n == 0)
            XSTL_THROW(cException, XSTL_STRING("Cannot write the dump file"));
        done += n;
    }
}

// Reads exactly 'count' bytes.
void readAll(cFileStream& file, uint8* p, uint32 count)
{
    uint32 done = 0;
    while (done < count)
    {
        uint32 n = file.read(p + done, count - done);
        if (n == 0)
            XSTL_THROW(cException, XSTL_STRING("The dump file is shorter than its header says"));
        done += n;
    }
}

void writeDump(const cString& path, const cDestination& dest)
{
    cArray<uint8> header;
    header.changeSize(kDumpHeaderSize);
    storeLe32(header.getBuffer(), dest.width);
    storeLe32(header.getBuffer() + 4, dest.height);
    storeLe32(header.getBuffer() + 8, dest.bpp);
    cFileStream file(path, cFile::WRITE | cFile::CREATE);
    writeAll(file, header.getBuffer(), kDumpHeaderSize);
    writeAll(file, dest.bytes.getBuffer(), dest.bytes.getSize());
}

uint32 loadLe32(const uint8* p)
{
    return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24);
}

const cTolerance& toleranceOf(const char* name)
{
    static const cTolerance none = { "", 0, 0 };
    for (uint32 i = 0; i < sizeof(kTolerances) / sizeof(kTolerances[0]); i++)
        if (cString(kTolerances[i].name) == cString(name))
            return kTolerances[i];
    return none;
}

// Percentage with four decimals from parts per million (truncated).
void printPercent(uint32 ppm)
{
    cout << (ppm / 10000) << '.';
    uint32 fraction = ppm % 10000;
    if (fraction < 1000) cout << '0';
    if (fraction < 100) cout << '0';
    if (fraction < 10) cout << '0';
    cout << fraction << '%';
}

// True when the scene is selected: every scene when no name was given.
bool sceneWanted(const cSceneSpec& spec, const cArray<cString>& filters)
{
    if (filters.getSize() == 0)
        return true;
    for (uint32 f = 0; f < filters.getSize(); f++)
        if (cString(spec.name) == filters[f])
            return true;
    return false;
}

// Runs one scene once (no timing) and copies its destination out.
void renderScene(const cSceneSpec& spec, cDestination& dest)
{
    cScene* scene = createScene(spec);
    scene->prepare();
    scene->execute();
    scene->readout(dest);
    delete scene;
}

// Compares a rendered destination with its dump. Prints the largest channel error and
// the share of differing pixels, and returns false when the scene exceeds its tolerance.
bool compareWithDump(const cSceneSpec& spec, const cDestination& dest, const cString& dir)
{
    cFileStream file(dumpPath(dir, spec.name), cFile::READ);
    uint32 length = file.length();
    if (length < kDumpHeaderSize)
        XSTL_THROW(cException, XSTL_STRING("The dump file is too short"));
    cArray<uint8> data;
    data.changeSize(length);
    readAll(file, data.getBuffer(), length);

    cout << spec.name << ": ";
    if (loadLe32(data.getBuffer()) != dest.width || loadLe32(data.getBuffer() + 4) != dest.height ||
        loadLe32(data.getBuffer() + 8) != dest.bpp || length != kDumpHeaderSize + dest.bytes.getSize())
    {
        cout << "the layout differs from the dump  FAIL" << endl;
        return false;
    }

    const uint8* ref = data.getBuffer() + kDumpHeaderSize;
    const uint8* cur = dest.bytes.getBuffer();
    uint32 maxError = 0;
    uint32 differing = 0;
    uint32 pixels = dest.width * dest.height;
    for (uint32 p = 0; p < pixels; p++)
    {
        bool pixelDiffers = false;
        for (uint32 c = 0; c < dest.bpp; c++)
        {
            uint32 i = p * dest.bpp + c;
            uint32 error = (cur[i] > ref[i]) ? cur[i] - ref[i] : ref[i] - cur[i];
            if (error != 0)
                pixelDiffers = true;
            if (error > maxError)
                maxError = error;
        }
        if (pixelDiffers)
            differing++;
    }

    uint32 ppm = (uint32)((uint64)differing * 1000000 / pixels);
    const cTolerance& tol = toleranceOf(spec.name);
    bool pass = maxError <= tol.maxError && (uint64)differing * 1000000 <= (uint64)tol.maxPpm * pixels;
    cout << "max channel error " << maxError << ", differing pixels ";
    printPercent(ppm);
    cout << " (tolerance " << tol.maxError << ", ";
    printPercent(tol.maxPpm);
    cout << ")  " << (pass ? "ok" : "FAIL") << endl;
    return pass;
}

} // namespace

int main(const int argc, const char** argv)
{
    XSTL_TRY
    {
        bool list = false;
        uint32 reps = 5;
        enum { kModeTime, kModeDump, kModeCompare };
        uint32 mode = kModeTime;
        cString dir;
        cArray<cString> filters;
        for (int i = 1; i < argc; i++)
        {
            cString arg(argv[i]);
            if (arg == cString("--list"))
                list = true;
            else if (arg == cString("--quick"))
                reps = 1;
            else if (arg == cString("--dump") || arg == cString("--compare"))
            {
                if (mode != kModeTime || i + 1 >= argc)
                {
                    cout << "Use one of --dump DIR or --compare DIR, with a directory" << endl;
                    return RC_ERROR;
                }
                mode = (arg == cString("--dump")) ? kModeDump : kModeCompare;
                dir = cString(argv[++i]);
            } else if (arg.length() > 2 && arg[0] == '-' && arg[1] == '-')
            {
                cout << "Unknown option: " << arg << endl;
                return RC_ERROR;
            } else
                filters.append(arg);
        }

        cArray<cSceneSpec> scenes;
        for (uint32 i = 0; i < sizeof(kFixedScenes) / sizeof(kFixedScenes[0]); i++)
            scenes.append(kFixedScenes[i]);
        addOpScenes(scenes);

        if (list)
        {
            for (uint32 i = 0; i < scenes.getSize(); i++)
                cout << scenes[i].name << endl;
            return RC_OK;
        }

        // Every filter must name a scene.
        for (uint32 f = 0; f < filters.getSize(); f++)
        {
            bool found = false;
            for (uint32 i = 0; i < scenes.getSize(); i++)
                if (cString(scenes[i].name) == filters[f])
                    found = true;
            if (!found)
            {
                cout << "Unknown scene: " << filters[f] << endl;
                return RC_ERROR;
            }
        }

        if (mode != kModeTime)
        {
            uint32 failed = 0;
            for (uint32 i = 0; i < scenes.getSize(); i++)
            {
                if (!sceneWanted(scenes[i], filters))
                    continue;
                cDestination dest;
                renderScene(scenes[i], dest);
                if (mode == kModeDump)
                {
                    writeDump(dumpPath(dir, scenes[i].name), dest);
                    cout << scenes[i].name << ": dumped " << dest.width << " x " << dest.height << endl;
                } else if (!compareWithDump(scenes[i], dest, dir))
                    failed++;
            }
            if (failed > 0)
            {
                cout << failed << " scene(s) over their tolerance" << endl;
                return RC_ERROR;
            }
            return RC_OK;
        }

        cout << "vision_bench: best of " << reps << " run(s) after one warm-up" << endl;
        for (uint32 i = 0; i < scenes.getSize(); i++)
        {
            if (!sceneWanted(scenes[i], filters))
                continue;
            cScene* scene = createScene(scenes[i]);
            uint64 best = measure(*scene, reps);
            uint32 sum = scene->checksum();
            delete scene;

            cout << scenes[i].name << ": ";
            printMilliseconds(best);
            cout << " ms  checksum=";
            printChecksum(sum);
            cout << endl;
        }
        return RC_OK;
    }
    XSTL_CATCH(cException& e)
    {
        cout << "Exception: " << e.getMessage() << endl;
        return RC_ERROR;
    }
    XSTL_CATCH(...)
    {
        cout << "Unexpected error in the benchmark" << endl;
        return RC_ERROR;
    }
}
