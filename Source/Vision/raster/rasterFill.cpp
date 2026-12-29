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
 * rasterFill.cpp
 *
 * ExtFloodFill. The algorithm is the classic span (scanline)
 * flood fill with an explicit stack of seeds:
 *
 *  1. A seed (x, y) is popped. If the pixel is still a candidate, the span
 *     [l, r] around it on row y is found by walking left and right.
 *  2. The span is marked visited and painted with the brush (rasterBrushFillSpan,
 *     R2_COPYPEN, so a hatch or pattern is aligned on the brush origin).
 *  3. The rows y-1 and y+1 are scanned over [l, r]; the first pixel of each run of
 *     candidates is pushed as a new seed. 4-connected: no diagonal steps.
 *
 * A candidate is a pixel that is inside the clip list, not visited yet, and whose
 * colour is not the border colour (BORDER) or is the given colour (SURFACE). The
 * visited bit grid guarantees that every pixel is painted at most once, so the
 * fill terminates even when the brush colour equals the target colour, and each
 * pixel is pushed at most once per row scan. Pixels are compared in the native
 * format: the masked raw value, the colour bits only (no alpha, no unused top
 * byte). The seed stack is a heap array, so there is no recursion and the memory
 * is bounded by the number of spans (not by the depth of the fill).
 *
 * Working memory: two bit grids over the bounding box of the clip (two bits per
 * pixel). A 4000 x 4000 fill uses 4 MB.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterInternal.h"
#include "Vision/raster/rasterFill.h"

namespace {

// A seed of the explicit stack
struct cFillSeed
{
    int32 x;
    int32 y;
};

// A bit per pixel of a rectangle (the bits of row y start at (y * width))
class cFillBits
{
public:
    cFillBits() : m_width(0) {}

    // Allocate width x height bits, all set to 'value'
    void create(uint32 width, uint32 height, bool value)
    {
        uint64 words = ((uint64)width * height + 31) / 32;
        if (words > 0x7FFFFFFFu)
            XSTL_THROW(cException, EXCEPTION_OUT_OF_MEM);
        m_width = width;
        m_bits.changeSize((uint)words, false);
        uint32 fill = value ? 0xFFFFFFFFu : 0;
        for (uint32 i = 0; i < (uint32)words; i++)
            m_bits[i] = fill;
    }

    bool get(uint32 x, uint32 y) const
    {
        uint64 i = (uint64)y * m_width + x;
        return ((m_bits[(uint)(i >> 5)] >> (i & 31)) & 1) != 0;
    }

    void set(uint32 x, uint32 y)
    {
        uint64 i = (uint64)y * m_width + x;
        m_bits[(uint)(i >> 5)] |= (uint32)1 << (i & 31);
    }

private:
    cArray<uint32> m_bits;
    uint32 m_width;
};

// The state of one fill call
class cFloodFill
{
public:
    cFloodFill(cRasterSurface& dst, const cRasterBlit& blit, uint32 fillType,
               pixelFormat target, pixelFormat colorMask)
        : m_dst(dst), m_blit(blit), m_fillType(fillType), m_target(target),
          m_mask(colorMask), m_fmt(dst.getFormat()), m_hasClip(dst.hasClip())
    {
    }

    // Allocate the bit grids over the bounding box of the clip
    void setup(const cRasterRect& box)
    {
        m_box = box;
        uint32 w = (uint32)box.width();
        uint32 h = (uint32)box.height();
        m_allowed.create(w, h, !m_hasClip);
        m_visited.create(w, h, false);
        if (m_hasClip)
        {
            for (uint32 i = 0; i < m_dst.getClipCount(); i++)
            {
                cRasterRect r = m_dst.getClipRect(i);
                if (!r.intersect(box))
                    continue;
                for (int32 y = r.top; y < r.bottom; y++)
                    for (int32 x = r.left; x < r.right; x++)
                        m_allowed.set((uint32)(x - box.left), (uint32)(y - box.top));
            }
        }
    }

    // The raw colour (masked) of pixel (x, y), which must be inside the box
    pixelFormat colorAt(int32 x, int32 y) const
    {
        return rasterGetRaw(m_dst.rowPtr((uint32)y), (uint32)x, m_fmt) & m_mask;
    }

    // true if (x, y) is a pixel the fill may paint now
    bool candidate(int32 x, int32 y) const
    {
        if (!m_box.contains(x, y))
            return false;
        uint32 lx = (uint32)(x - m_box.left);
        uint32 ly = (uint32)(y - m_box.top);
        if (!m_allowed.get(lx, ly) || m_visited.get(lx, ly))
            return false;
        pixelFormat p = colorAt(x, y);
        return (m_fillType == RASTER_FLOODFILLBORDER) ? (p != m_target) : (p == m_target);
    }

    // The flood itself, from a start pixel that is already known to be valid
    void run(int32 startX, int32 startY)
    {
        cArray<cFillSeed> stack;
        cFillSeed seed = { startX, startY };
        stack.append(seed);
        while (!stack.isEmpty())
        {
            cFillSeed s = stack[stack.getSize() - 1];
            stack.remove(stack.getSize() - 1, 1);
            if (!candidate(s.x, s.y))
                continue;

            int32 left = s.x;
            int32 right = s.x;
            while (candidate(left - 1, s.y))
                left--;
            while (candidate(right + 1, s.y))
                right++;

            for (int32 x = left; x <= right; x++)
                m_visited.set((uint32)(x - m_box.left), (uint32)(s.y - m_box.top));
            rasterBrushFillSpan(m_dst, m_blit, left, right + 1, s.y, RASTER_R2_COPYPEN);

            scanRow(stack, left, right, s.y - 1);
            scanRow(stack, left, right, s.y + 1);
        }
    }

private:
    // Push the first pixel of every run of candidates in [left, right] of row y
    void scanRow(cArray<cFillSeed>& stack, int32 left, int32 right, int32 y)
    {
        if ((y < m_box.top) || (y >= m_box.bottom))
            return;
        int32 x = left;
        while (x <= right)
        {
            if (!candidate(x, y))
            {
                x++;
                continue;
            }
            cFillSeed seed = { x, y };
            stack.append(seed);
            while ((x <= right) && candidate(x, y))
                x++;
        }
    }

    cRasterSurface& m_dst;
    const cRasterBlit& m_blit;
    uint32 m_fillType;
    pixelFormat m_target;
    pixelFormat m_mask;
    cRasterFormat m_fmt;
    bool m_hasClip;
    cRasterRect m_box;
    cFillBits m_allowed;
    cFillBits m_visited;
};

} // anonymous namespace

bool rasterExtFloodFill(cRasterSurface& dst, const cRasterBlit& blit,
                        int32 x, int32 y, const color& rgb, uint32 fillType)
{
    if ((fillType != RASTER_FLOODFILLBORDER) && (fillType != RASTER_FLOODFILLSURFACE))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    const cRasterFormat& fmt = dst.getFormat();
    if (!fmt.isValid())
        return false;

    // The start point must be inside the clip (which is inside the surface)
    cRasterRect box = dst.getClipBounds();
    if (!box.contains(x, y))
        return false;

    // Only the colour bits take part in the comparison
    pixelFormat mask = fmt.isPalette() ? fmt.pixelMask()
                                       : (fmt.redMask | fmt.greenMask | fmt.blueMask);
    pixelFormat target = dst.pixelFromRGB(rgb.red, rgb.green, rgb.blue) & mask;
    pixelFormat start = rasterGetRaw(dst.rowPtr((uint32)y), (uint32)x, fmt) & mask;
    if (fillType == RASTER_FLOODFILLBORDER)
    {
        if (start == target)
            return false;
    } else
    {
        if (start != target)
            return false;
    }

    cFloodFill fill(dst, blit, fillType, target, mask);
    fill.setup(box);
    // The start point can be inside the bounding box but outside a complex clip
    if (!fill.candidate(x, y))
        return false;
    fill.run(x, y);
    return true;
}
