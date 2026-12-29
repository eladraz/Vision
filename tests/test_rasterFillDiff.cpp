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
 * test_rasterFillDiff.cpp
 *
 * Differential test of ExtFloodFill. A deliberately simple reference fill (a
 * 4-connected breadth first search, one pixel at a time through peekPixel with
 * the same colour mask rules) decides the region; the brush is then painted per
 * run of the region with rasterBrushFillSpan. The whole surface after
 * rasterExtFloodFill must equal the reference surface, pixel for pixel (the raw
 * values, unused bits included), and the return values must agree.
 *
 * The cases are generated from fixed seeds (an LCG): random noise with 2 to 4
 * colours at several densities, maze-like images, all pixel formats of
 * cRasterFormat (palette 1/4/8 bpp, 16/24/32 bpp with several channel masks,
 * unused and alpha bits filled with junk), SURFACE and BORDER, no clip, one clip
 * rectangle and several disjoint clip rectangles, and solid, hatch, mono pattern
 * and raw pattern brushes with random origins. The start points are random
 * (inside and outside the clip), and the fill colour is often the colour of a
 * pixel of the image, so both the start tests and the brush == target case are
 * exercised.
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
#include "Vision/raster/rasterShape.h"
#include "Vision/raster/rasterFill.h"
#include "testUtils.h"
#include "tests.h"

namespace {

// A fixed-seed linear congruential generator (the same sequence on every host)
class cRandom
{
public:
    cRandom(uint32 seed) : m_state(seed) {}

    uint32 next()
    {
        m_state = m_state * 1664525u + 1013904223u;
        return m_state >> 8;
    }

    // A value in [0, n), n > 0
    uint32 below(uint32 n)
    {
        return next() % n;
    }

    // A full 32 bit value
    uint32 next32()
    {
        return (next() << 8) ^ next();
    }

private:
    uint32 m_state;
};

const uint32 FORMAT_COUNT = 12;

// The pixel formats of the test (every family cRasterFormat makes, and more masks)
cRasterFormat makeFormat(uint32 index)
{
    switch (index)
    {
    case 0: return cRasterFormat::makePalette(1);
    case 1: return cRasterFormat::makePalette(4);
    case 2: return cRasterFormat::makePalette(8);
    case 3: return cRasterFormat::makeRgb555();
    case 4: return cRasterFormat::makeRgb565();
    case 5: return cRasterFormat::makeBgr24();
    case 6: return cRasterFormat::makeBgrx32();
    case 7: return cRasterFormat::makeBgra32();
    case 8: return cRasterFormat::makeMasks(16, 0x0F00, 0x00F0, 0x000F, 0xF000);
    case 9: return cRasterFormat::makeMasks(24, 0x0000FF, 0x00FF00, 0xFF0000, 0);
    case 10: return cRasterFormat::makeMasks(32, 0xFF000000, 0x00FF0000, 0x0000FF00, 0x000000FF);
    default: return cRasterFormat::makeMasks(16, 0x7C00, 0x03E0, 0x001F, 0x8000);
    }
}

// The sizes: 1x1, thin strips, and widths that are not multiples of 4, 8 or 32
const uint32 SIZE_COUNT = 8;
const uint32 sizeWidth[SIZE_COUNT]  = { 1, 1, 17, 7, 33, 100, 37, 5 };
const uint32 sizeHeight[SIZE_COUNT] = { 1, 17, 1, 5, 31, 90, 3, 64 };

// The image kinds: noise with 2, 3 or 4 colours at a density, or a maze
const uint32 KIND_COUNT = 5;
struct cKind { uint32 colors; uint32 density; bool maze; };
const cKind kinds[KIND_COUNT] = {
    { 2, 30, false }, { 2, 70, false }, { 3, 50, false }, { 4, 60, false }, { 3, 0, true }
};

// The colours of an image: pixel values, and the colours they stand for
struct cPalette
{
    uint32 count;
    pixelFormat value[4];
};

// Store the raw pixel 'value' at (x, y). Truecolour: 'junk' fills the unused bits.
void putPixel(cRasterSurface& s, int32 x, int32 y, pixelFormat value, uint32 junk)
{
    uint32 bpp = s.getFormat().bitsPerPixel;
    if (bpp < 16)
    {
        TESTS_ASSERT(s.pokePixel(x, y, value));
        return;
    }
    uint8* row = s.rowPtr((uint32)y);
    uint32 bytes = bpp / 8;
    uint32 raw = value | junk;
    for (uint32 i = 0; i < bytes; i++)
        row[(uint32)x * bytes + i] = (uint8)(raw >> (8 * i));
}

// Create the image described by (format, size, kind, seed). The same arguments
// always give the same surface (palette, pixels and junk bits).
void buildImage(cRasterSurface& s, uint32 formatIndex, uint32 w, uint32 h,
                uint32 kindIndex, uint32 seed, cPalette& pal)
{
    cRasterFormat fmt = makeFormat(formatIndex);
    s.createOwned(w, h, fmt);
    cRandom rnd(seed);
    const cKind& kind = kinds[kindIndex];

    uint32 colourMask = fmt.redMask | fmt.greenMask | fmt.blueMask;
    uint32 bitsMask = (fmt.bitsPerPixel >= 32) ? 0xFFFFFFFFu : ((1u << fmt.bitsPerPixel) - 1);
    uint32 junkMask = bitsMask & ~colourMask;

    pal.count = 0;
    if (fmt.isPalette())
    {
        // A random palette; the image uses the first 'count' entries
        uint32 n = s.getPaletteSize();
        color entries[256];
        for (uint32 i = 0; i < n; i++)
        {
            entries[i].red = (uint8)rnd.below(256);
            entries[i].green = (uint8)rnd.below(256);
            entries[i].blue = (uint8)rnd.below(256);
            entries[i].alpha = 0;
        }
        s.setPalette(entries, n);
        pal.count = (kind.colors < n) ? kind.colors : n;
        for (uint32 k = 0; k < pal.count; k++)
            pal.value[k] = k;
    } else
    {
        pal.count = kind.colors;
        for (uint32 k = 0; k < pal.count; k++)
            pal.value[k] = s.pixelFromRGB((uint8)rnd.below(256), (uint8)rnd.below(256),
                                          (uint8)rnd.below(256));
    }
    uint32 K = pal.count;
    uint32 junk = 0;

    if (!kind.maze || (w < 3) || (h < 3))
    {
        for (uint32 y = 0; y < h; y++)
            for (uint32 x = 0; x < w; x++)
            {
                uint32 k = 0;
                if (rnd.below(100) < kind.density)
                    k = 1 + rnd.below(K - 1);
                junk = rnd.next32() & junkMask;
                putPixel(s, (int32)x, (int32)y, pal.value[k], junk);
            }
        return;
    }

    // Maze: walls (colour 1) with passages carved between the odd cells by a
    // depth first search over an explicit stack, then some extra openings
    for (uint32 y = 0; y < h; y++)
        for (uint32 x = 0; x < w; x++)
            putPixel(s, (int32)x, (int32)y, pal.value[1], rnd.next32() & junkMask);
    uint32 cw = (w - 1) / 2;
    uint32 ch = (h - 1) / 2;
    cArray<uint8> visited;
    visited.changeSize(cw * ch, true);
    for (uint32 i = 0; i < cw * ch; i++)
        visited[i] = 0;
    cArray<uint32> stack;
    stack.append(0);
    visited[0] = 1;
    putPixel(s, 1, 1, pal.value[0], rnd.next32() & junkMask);
    while (!stack.isEmpty())
    {
        uint32 cell = stack[stack.getSize() - 1];
        int32 cx = (int32)(cell % cw);
        int32 cy = (int32)(cell / cw);
        int32 dirs[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
        uint32 options[4];
        uint32 count = 0;
        for (uint32 d = 0; d < 4; d++)
        {
            int32 nx = cx + dirs[d][0];
            int32 ny = cy + dirs[d][1];
            if ((nx < 0) || (ny < 0) || (nx >= (int32)cw) || (ny >= (int32)ch))
                continue;
            if (!visited[(uint32)(ny * (int32)cw + nx)])
                options[count++] = d;
        }
        if (count == 0)
        {
            stack.remove(stack.getSize() - 1, 1);
            continue;
        }
        uint32 d = options[rnd.below(count)];
        int32 nx = cx + dirs[d][0];
        int32 ny = cy + dirs[d][1];
        uint32 next = (uint32)(ny * (int32)cw + nx);
        visited[next] = 1;
        // carve the wall between the two cells, and the cell itself
        putPixel(s, 2 * nx + 1, 2 * ny + 1, pal.value[0], rnd.next32() & junkMask);
        putPixel(s, cx * 2 + 1 + dirs[d][0], cy * 2 + 1 + dirs[d][1],
                 pal.value[0], rnd.next32() & junkMask);
        stack.append(next);
    }
    // Extra openings make cycles, and a third colour marks some passages
    for (uint32 y = 1; y < h; y++)
        for (uint32 x = 1; x < w; x++)
        {
            uint32 roll = rnd.below(100);
            if ((roll < 3) && (K > 2))
                putPixel(s, (int32)x, (int32)y, pal.value[2], rnd.next32() & junkMask);
            else if ((roll < 5) && ((x + y) % 2 == 0))
                putPixel(s, (int32)x, (int32)y, pal.value[0], rnd.next32() & junkMask);
        }
}

// The clip list of a variant: 0 none, 1 one rectangle, 2 several disjoint rectangles
void makeClip(uint32 variant, uint32 w, uint32 h, uint32 seed, cArray<cRasterRect>& clip)
{
    clip.changeSize(0, false);
    if (variant == 0)
        return;
    cRandom rnd(seed);
    uint32 want = (variant == 1) ? 1 : 2 + rnd.below(3);
    for (uint32 attempt = 0; (attempt < 40) && (clip.getSize() < want); attempt++)
    {
        int32 left = (int32)rnd.below(w);
        int32 top = (int32)rnd.below(h);
        int32 right = left + 1 + (int32)rnd.below(w - (uint32)left);
        int32 bottom = top + 1 + (int32)rnd.below(h - (uint32)top);
        cRasterRect r(left, top, right, bottom);
        bool overlaps = false;
        for (uint32 i = 0; i < clip.getSize(); i++)
        {
            const cRasterRect& o = clip[i];
            if ((left < o.right) && (o.left < right) && (top < o.bottom) && (o.top < bottom))
                overlaps = true;
        }
        if (!overlaps)
        {
            clip.changeSize(clip.getSize() + 1, true);
            clip[clip.getSize() - 1] = r;
        }
    }
}

// The reference: a 4-connected breadth first search over the original colours,
// then the brush painted per run of the region. Only peekPixel and the clip list.
bool inClipList(const cRasterSurface& s, int32 x, int32 y)
{
    const cRasterRect bounds = s.getBounds();
    if (!bounds.contains(x, y))
        return false;
    if (!s.hasClip())
        return true;
    for (uint32 i = 0; i < s.getClipCount(); i++)
    {
        if (s.getClipRect(i).contains(x, y))
            return true;
    }
    return false;
}

bool referenceFill(cRasterSurface& s, const cRasterBlit& blit, int32 sx, int32 sy,
                   const color& rgb, uint32 fillType)
{
    const cRasterFormat fmt = s.getFormat();
    if (!fmt.isValid())
        return false;
    pixelFormat mask = fmt.isPalette() ? fmt.pixelMask()
                                       : (fmt.redMask | fmt.greenMask | fmt.blueMask);
    pixelFormat target = s.pixelFromRGB(rgb.red, rgb.green, rgb.blue) & mask;
    if (!inClipList(s, sx, sy))
        return false;
    pixelFormat start = 0;
    TESTS_ASSERT(s.peekPixel(sx, sy, start));
    start &= mask;
    if (fillType == RASTER_FLOODFILLBORDER)
    {
        if (start == target)
            return false;
    } else
    {
        if (start != target)
            return false;
    }

    int32 w = (int32)s.getWidth();
    int32 h = (int32)s.getHeight();
    cArray<uint8> region;
    region.changeSize((uint)(w * h), true);
    for (int32 i = 0; i < w * h; i++)
        region[(uint)i] = 0;
    cArray<int32> queue;
    queue.changeSize((uint)(w * h), true);
    uint32 head = 0;
    uint32 tail = 0;
    queue[tail++] = sy * w + sx;
    region[(uint)(sy * w + sx)] = 1;
    while (head < tail)
    {
        int32 p = queue[head++];
        int32 x = p % w;
        int32 y = p / w;
        const int32 nx[4] = { x + 1, x - 1, x, x };
        const int32 ny[4] = { y, y, y + 1, y - 1 };
        for (uint32 d = 0; d < 4; d++)
        {
            if (!inClipList(s, nx[d], ny[d]))
                continue;
            if (region[(uint)(ny[d] * w + nx[d])])
                continue;
            pixelFormat p2 = 0;
            TESTS_ASSERT(s.peekPixel(nx[d], ny[d], p2));
            bool equal = ((p2 & mask) == target);
            bool wanted = (fillType == RASTER_FLOODFILLSURFACE) ? equal : !equal;
            if (!wanted)
                continue;
            region[(uint)(ny[d] * w + nx[d])] = 1;
            queue[tail++] = ny[d] * w + nx[d];
        }
    }

    // Paint each maximal run of the region (the brush is aligned on its origin)
    for (int32 y = 0; y < h; y++)
    {
        int32 x = 0;
        while (x < w)
        {
            if (!region[(uint)(y * w + x)])
            {
                x++;
                continue;
            }
            int32 x0 = x;
            while ((x < w) && region[(uint)(y * w + x)])
                x++;
            rasterBrushFillSpan(s, blit, x0, x, y, RASTER_R2_COPYPEN);
        }
    }
    return true;
}

// Compare two surfaces pixel for pixel, raw values included
bool sameSurface(const cRasterSurface& a, const cRasterSurface& b)
{
    for (uint32 y = 0; y < a.getHeight(); y++)
        for (uint32 x = 0; x < a.getWidth(); x++)
        {
            pixelFormat pa = 0;
            pixelFormat pb = 0;
            TESTS_ASSERT(a.peekPixel((int32)x, (int32)y, pa));
            TESTS_ASSERT(b.peekPixel((int32)x, (int32)y, pb));
            if (pa != pb)
            {
                cout << "pixel (" << x << ", " << y << ") differs" << endl;
                return false;
            }
        }
    return true;
}

// The brushes of a variant. The colours come from the image or the fill colour.
// Variant 0: no brush (raw pattern), 1: solid, 2: hatch, 3: mono pattern.
struct cBrushes
{
    cRasterBrush solid;
    cRasterBrush hatch;
    cRasterBrush mono;
};

void makeBlit(uint32 variant, uint32 seed, const cPalette& pal, pixelFormat targetPixel,
              cBrushes& brushes, cRasterBlit& blit)
{
    cRandom rnd(seed);
    blit = cRasterBlit();
    blit.brushOriginX = (int32)rnd.below(8);
    blit.brushOriginY = (int32)rnd.below(8);
    blit.bkMode = rnd.below(2) ? RASTER_OPAQUE : RASTER_TRANSPARENT;
    blit.bkColor = pal.value[rnd.below(pal.count)];
    blit.textColor = pal.value[rnd.below(pal.count)];
    // Half of the brush colours are the fill target (brush colour equal to target)
    pixelFormat colour = (rnd.below(2) == 0) ? targetPixel : pal.value[rnd.below(pal.count)];
    switch (variant)
    {
    case 0:
        blit.brush = NULL;
        blit.pattern = colour;
        break;
    case 1:
        brushes.solid = cRasterBrush::makeSolid(colour);
        blit.brush = &brushes.solid;
        break;
    case 2:
        brushes.hatch = cRasterBrush::makeHatch(rnd.below(6), colour);
        blit.brush = &brushes.hatch;
        break;
    default:
        {
            uint32 mw = 2 + rnd.below(3);
            uint32 mh = 2 + rnd.below(3);
            uint8 bits[16];
            for (uint32 i = 0; i < mw * mh; i++)
                bits[i] = (uint8)rnd.below(2);
            brushes.mono = cRasterBrush::makeMonoPattern(mw, mh, bits);
            blit.brush = &brushes.mono;
        }
        break;
    }
}

// One case: build the same image twice, fill one with ExtFloodFill and the other
// with the reference, then compare the return values and the surfaces.
// Returns true if the fill drew something.
bool runCase(uint32 formatIndex, uint32 sizeIndex, uint32 kindIndex, uint32 fillType,
             uint32 clipVariant, uint32 brushVariant, uint32 startIndex)
{
    uint32 w = sizeWidth[sizeIndex];
    uint32 h = sizeHeight[sizeIndex];
    uint32 seed = 7919u * formatIndex + 104729u * sizeIndex + 1299709u * kindIndex + 1u;

    cRasterSurface a;
    cRasterSurface b;
    cPalette pal;
    cPalette palB;
    buildImage(a, formatIndex, w, h, kindIndex, seed, pal);
    buildImage(b, formatIndex, w, h, kindIndex, seed, palB);

    // The clip list, the same on both surfaces
    cArray<cRasterRect> clip;
    makeClip(clipVariant, w, h, seed * 3 + clipVariant + 17u, clip);
    if (clip.getSize() > 0)
    {
        a.setClipRects(&clip[0], clip.getSize());
        b.setClipRects(&clip[0], clip.getSize());
    }

    // The start point (the corner for startIndex 1, sometimes outside the surface)
    cRandom rnd(seed * 31u + fillType * 7u + clipVariant * 3u + brushVariant * 5u + startIndex * 11u + 1u);
    int32 sx = (int32)rnd.below(w);
    int32 sy = (int32)rnd.below(h);
    if (startIndex == 1)
    {
        sx = (rnd.below(2) == 0) ? 0 : (int32)w - 1;
        sy = (rnd.below(2) == 0) ? 0 : (int32)h - 1;
    }
    if (rnd.below(8) == 0)
    {
        sx = (int32)rnd.below(w + 2) - 1;
        sy = (int32)rnd.below(h + 2) - 1;
    }

    // The fill colour: often the colour of an image pixel, else a random colour
    color rgb;
    if (rnd.below(4) == 0)
    {
        rgb.red = (uint8)rnd.below(256);
        rgb.green = (uint8)rnd.below(256);
        rgb.blue = (uint8)rnd.below(256);
        rgb.alpha = (uint8)rnd.below(256);
    } else
    {
        a.rgbFromPixel(pal.value[rnd.below(pal.count)], rgb);
        rgb.alpha = (uint8)rnd.below(256);
    }
    pixelFormat targetPixel = a.pixelFromRGB(rgb.red, rgb.green, rgb.blue);

    cBrushes brushes;
    cRasterBlit blit;
    makeBlit(brushVariant, seed * 5u + brushVariant, pal, targetPixel, brushes, blit);

    bool drawnNew = rasterExtFloodFill(a, blit, sx, sy, rgb, fillType);
    bool drawnRef = referenceFill(b, blit, sx, sy, rgb, fillType);
    if ((drawnNew != drawnRef) || !sameSurface(a, b))
    {
        cout << endl << "flood diff: format " << formatIndex << " size " << w << "x" << h
             << " kind " << kindIndex << " fill " << fillType << " clip " << clipVariant
             << " brush " << brushVariant << " start " << sx << "," << sy
             << " (new " << (drawnNew ? 1 : 0) << ", reference " << (drawnRef ? 1 : 0) << ")" << endl;
        TESTS_ASSERT(false);
    }
    return drawnNew;
}

class cTestRasterFillDiff : public cTestObject
{
public:
    virtual void test()
    {
        uint32 cases = 0;
        uint32 drawn = 0;
        for (uint32 f = 0; f < FORMAT_COUNT; f++)
            for (uint32 s = 0; s < SIZE_COUNT; s++)
                for (uint32 k = 0; k < KIND_COUNT; k++)
                    for (uint32 fill = 0; fill < 2; fill++)
                        for (uint32 c = 0; c < 3; c++)
                            for (uint32 br = 0; br < 4; br++)
                                for (uint32 st = 0; st < 3; st++)
                                {
                                    cases++;
                                    if (runCase(f, s, k, fill, c, br, st))
                                        drawn++;
                                }
        cout << "flood diff: " << cases << " cases, " << drawn << " filled, all equal"
             << endl;
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

} // anonymous namespace

// Instance test object
cTestRasterFillDiff g_globalTestRasterFillDiff;
