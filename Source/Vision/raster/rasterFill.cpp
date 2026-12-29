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
 * ExtFloodFill. The algorithm is the classic span (scanline) flood fill with an
 * explicit stack of seeds:
 *
 *  1. A seed (x, y) is popped. If the pixel is still a candidate, the span
 *     [l, r] around it on row y is found: the run of candidates is walked left
 *     and right, using run scans of the pixel colours and word operations on
 *     the blocked bit grid.
 *  2. The span is marked blocked and painted with the brush (rasterBrushFillSpan,
 *     R2_COPYPEN, so a hatch or pattern is aligned on the brush origin).
 *  3. The rows y-1 and y+1 are scanned over [l, r]; the first pixel of each run of
 *     candidates is pushed as a new seed. 4-connected: no diagonal steps.
 *
 * A candidate is a pixel that is inside the clip list, not blocked, and whose
 * colour is not the border colour (BORDER) or is the given colour (SURFACE). A
 * pixel is blocked when it is outside the clip list or when it was painted by an
 * earlier span. The blocked bit grid guarantees that every pixel is painted at
 * most once, so the fill terminates even when the brush colour equals the target
 * colour. The seed stack is a heap array, so there is no recursion and the memory
 * is bounded by the number of spans (not by the depth of the fill).
 *
 * Colours are compared in the native format: the masked raw value, the colour
 * bits only (no alpha, no unused top byte). The per-format work is in the pixel
 * policies (cPixel1 .. cPixel32, cPixelGeneric): the whole fill is a template on
 * the policy, so the format is decided once per call and the loops read the row
 * directly. The run scans are free function templates (findRunEnd,
 * findRunStartLeft) in one place. The 8 bit and 32 bit policies run the same scans
 * through the kernel table (findRunEnd8 and friends, see rasterKernels.h).
 *
 * Working memory: one bit grid over the bounding box of the clip, one bit per
 * pixel, rows padded to whole 32 bit words. A 4000 x 4000 fill uses 2 MB.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterInternal.h"
#include "Vision/raster/internal/rasterKernels.h"
#include "Vision/raster/rasterFill.h"

namespace {

// A seed of the explicit stack
struct cFillSeed
{
    int32 x;
    int32 y;
};

// Index of the lowest set bit (x != 0)
static inline uint32 lowestBit(uint32 x)
{
    uint32 n = 0;
    if ((x & 0xFFFFu) == 0) { n += 16; x >>= 16; }
    if ((x & 0xFFu) == 0) { n += 8; x >>= 8; }
    if ((x & 0xFu) == 0) { n += 4; x >>= 4; }
    if ((x & 0x3u) == 0) { n += 2; x >>= 2; }
    if ((x & 0x1u) == 0) n += 1;
    return n;
}

// Index of the highest set bit (x != 0)
static inline uint32 highestBit(uint32 x)
{
    uint32 n = 0;
    if (x & 0xFFFF0000u) { n += 16; x >>= 16; }
    if (x & 0xFF00u) { n += 8; x >>= 8; }
    if (x & 0xF0u) { n += 4; x >>= 4; }
    if (x & 0xCu) { n += 2; x >>= 2; }
    if (x & 0x2u) n += 1;
    return n;
}

/*
 * A bit per pixel of a rectangle of width x height. Every row starts on a new
 * 32 bit word, so the bit operations below work on whole words. Coordinates are
 * local to the rectangle (0 .. width, 0 .. height).
 */
class cFillBits
{
public:
    cFillBits() : m_stride(0) {}

    // Allocate the grid, all bits set to 'value'
    void create(uint32 width, uint32 height, bool value)
    {
        uint32 stride = (width + 31) / 32;
        uint64 words = (uint64)stride * height;
        if (words > 0x7FFFFFFFu)
            XSTL_THROW(cException, EXCEPTION_OUT_OF_MEM);
        m_stride = stride;
        m_bits.changeSize((uint)words, false);
        uint32* b = m_bits.getBuffer();
        uint32 fill = value ? 0xFFFFFFFFu : 0;
        for (uint32 i = 0; i < (uint32)words; i++)
            b[i] = fill;
    }

    bool get(uint32 x, uint32 y) const
    {
        return ((row(y)[x >> 5] >> (x & 31)) & 1) != 0;
    }

    // Set (value true) or clear the bits [from, to) of row y
    void fill(uint32 y, uint32 from, uint32 to, bool value)
    {
        if (from >= to)
            return;
        uint32* r = row(y);
        uint32 first = from >> 5;
        uint32 last = (to - 1) >> 5;
        uint32 head = 0xFFFFFFFFu << (from & 31);
        uint32 tail = 0xFFFFFFFFu >> (31 - ((to - 1) & 31));
        if (first == last)
        {
            applyWord(r[first], head & tail, value);
            return;
        }
        applyWord(r[first], head, value);
        for (uint32 w = first + 1; w < last; w++)
            applyWord(r[w], 0xFFFFFFFFu, value);
        applyWord(r[last], tail, value);
    }

    // The first x in [from, to) whose bit equals 'value', or 'to' if there is none
    uint32 find(uint32 y, uint32 from, uint32 to, bool value) const
    {
        if (from >= to)
            return to;
        const uint32* r = row(y);
        uint32 first = from >> 5;
        uint32 last = (to - 1) >> 5;
        for (uint32 w = first; w <= last; w++)
        {
            uint32 bits = value ? r[w] : ~r[w];
            if (w == first)
                bits &= 0xFFFFFFFFu << (from & 31);
            if (bits != 0)
            {
                uint32 x = (w << 5) + lowestBit(bits);
                return (x < to) ? x : to;
            }
        }
        return to;
    }

    // The smallest L in [lo, end] such that the bits [L, end) are all clear
    uint32 clearRunLeft(uint32 y, uint32 lo, uint32 end) const
    {
        if (lo >= end)
            return end;
        const uint32* r = row(y);
        uint32 last = end - 1;
        uint32 w = last >> 5;
        uint32 wlo = lo >> 5;
        uint32 tail = 0xFFFFFFFFu >> (31 - (last & 31));
        for (;;)
        {
            uint32 bits = r[w];
            if (w == (last >> 5))
                bits &= tail;
            if (w == wlo)
                bits &= 0xFFFFFFFFu << (lo & 31);
            if (bits != 0)
                return (w << 5) + highestBit(bits) + 1;
            if (w == wlo)
                return lo;
            w--;
        }
    }

private:
    static void applyWord(uint32& word, uint32 mask, bool value)
    {
        if (value)
            word |= mask;
        else
            word &= ~mask;
    }

    uint32* row(uint32 y) { return m_bits.getBuffer() + (uint32)(y * m_stride); }
    const uint32* row(uint32 y) const { return m_bits.getBuffer() + (uint32)(y * m_stride); }

    cArray<uint32> m_bits;
    uint32 m_stride;
};

/*
 * The pixel policies: get(row, x) returns the raw value of pixel x of the row
 * (not masked). One per bit depth, selected once per fill. cPixelGeneric calls
 * rasterGetRaw for any other depth, so it matches the library for every format.
 */
struct cPixel1
{
    uint32 get(const uint8* row, uint32 x) const
    {
        return (row[x >> 3] >> (7 - (x & 7))) & 1;
    }
};

struct cPixel4
{
    uint32 get(const uint8* row, uint32 x) const
    {
        return (x & 1) ? (row[x >> 1] & 0x0F) : (row[x >> 1] >> 4);
    }
};

struct cPixel8
{
    uint32 get(const uint8* row, uint32 x) const
    {
        return row[x];
    }
};

struct cPixel16
{
    uint32 get(const uint8* row, uint32 x) const
    {
        const uint8* p = row + x * 2;
        return (uint32)p[0] | ((uint32)p[1] << 8);
    }
};

struct cPixel24
{
    uint32 get(const uint8* row, uint32 x) const
    {
        const uint8* p = row + x * 3;
        return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16);
    }
};

struct cPixel32
{
    uint32 get(const uint8* row, uint32 x) const
    {
        const uint8* p = row + x * 4;
        return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) |
               ((uint32)p[3] << 24);
    }
};

struct cPixelGeneric
{
    cRasterFormat format;

    uint32 get(const uint8* row, uint32 x) const
    {
        return rasterGetRaw(row, x, format);
    }
};

/*
 * The run scans. A pixel "matches" when ((raw & mask) == target) equals
 * wantEqual. The scans return the first pixel that does not match (findRunEnd,
 * searching from x up to limit) or the smallest start of the matching run that
 * ends at end (findRunStartLeft, searching down to lo). A scan that finds no
 * such pixel returns the limit. The kernel overloads below give the same results.
 */

// The first x in [x, limit) that does not match, or limit
template <class Px>
int32 findRunEnd(const Px& px, const uint8* row, int32 x, int32 limit,
                 uint32 target, uint32 mask, bool wantEqual)
{
    for (; x < limit; x++)
    {
        if ((((px.get(row, (uint32)x)) & mask) == target) != wantEqual)
            break;
    }
    return x;
}

// The smallest L in [lo, end] such that every pixel of [L, end) matches
template <class Px>
int32 findRunStartLeft(const Px& px, const uint8* row, int32 lo, int32 end,
                       uint32 target, uint32 mask, bool wantEqual)
{
    int32 x = end;
    while (x > lo)
    {
        if ((((px.get(row, (uint32)(x - 1))) & mask) == target) != wantEqual)
            break;
        x--;
    }
    return x;
}

// The 8 bit (palette) and 32 bit policies run their scans through the kernel table. A
// 32 bit pixel is read as a native uint32, which is the cPixel32 value on a little endian
// host only; the 8 bit kernels need the masks in one byte. Otherwise the templates above
// (the reference) run.
bool littleEndianHost()
{
    const uint32 one = 1;
    return *(const uint8*)&one == 1;
}

int32 findRunEnd(const cPixel8& px, const uint8* row, int32 x, int32 limit, uint32 target,
                 uint32 mask, bool wantEqual)
{
    if (limit <= x)
        return x;
    if ((target > 0xFF) || (mask > 0xFF))
        return findRunEnd<cPixel8>(px, row, x, limit, target, mask, wantEqual);
    return x + (int32)rasterKernels().findRunEnd8(row + x, (uint32)(limit - x), target, mask,
                                                  wantEqual);
}

int32 findRunEnd(const cPixel32& px, const uint8* row, int32 x, int32 limit, uint32 target,
                 uint32 mask, bool wantEqual)
{
    if (limit <= x)
        return x;
    if (!littleEndianHost())
        return findRunEnd<cPixel32>(px, row, x, limit, target, mask, wantEqual);
    const uint32* words = (const uint32*)row;
    return x + (int32)rasterKernels().findRunEnd32(words + x, (uint32)(limit - x), target, mask,
                                                   wantEqual);
}

int32 findRunStartLeft(const cPixel8& px, const uint8* row, int32 lo, int32 end, uint32 target,
                       uint32 mask, bool wantEqual)
{
    if (lo >= end)
        return end;
    if ((target > 0xFF) || (mask > 0xFF))
        return findRunStartLeft<cPixel8>(px, row, lo, end, target, mask, wantEqual);
    uint32 k = rasterKernels().findRunStartLeft8(row + lo, (uint32)(end - lo), target, mask,
                                                 wantEqual);
    return end - (int32)k;
}

int32 findRunStartLeft(const cPixel32& px, const uint8* row, int32 lo, int32 end, uint32 target,
                       uint32 mask, bool wantEqual)
{
    if (lo >= end)
        return end;
    if (!littleEndianHost())
        return findRunStartLeft<cPixel32>(px, row, lo, end, target, mask, wantEqual);
    const uint32* words = (const uint32*)row;
    uint32 k = rasterKernels().findRunStartLeft32(words + lo, (uint32)(end - lo), target, mask,
                                                  wantEqual);
    return end - (int32)k;
}

// The state of one fill call over the bounding box of the clip
template <class Px>
class cFloodScan
{
public:
    cFloodScan(cRasterSurface& dst, const cRasterBlit& blit, const Px& px,
               pixelFormat target, pixelFormat mask, bool wantEqual,
               const cRasterRect& box)
        : m_dst(dst), m_blit(blit), m_px(px), m_target(target), m_mask(mask),
          m_wantEqual(wantEqual), m_box(box)
    {
    }

    // Allocate the blocked grid: outside the clip list, or nothing when there is no clip
    void setup()
    {
        bool clipped = m_dst.hasClip();
        m_blocked.create((uint32)m_box.width(), (uint32)m_box.height(), clipped);
        if (!clipped)
            return;
        for (uint32 i = 0; i < m_dst.getClipCount(); i++)
        {
            cRasterRect r = m_dst.getClipRect(i);
            if (!r.intersect(m_box))
                continue;
            for (int32 y = r.top; y < r.bottom; y++)
                m_blocked.fill((uint32)(y - m_box.top), (uint32)(r.left - m_box.left),
                               (uint32)(r.right - m_box.left), false);
        }
    }

    // true if (x, y), inside the box, may be painted now
    bool candidate(int32 x, int32 y) const
    {
        if (m_blocked.get((uint32)(x - m_box.left), (uint32)(y - m_box.top)))
            return false;
        const uint8* row = m_dst.rowPtr((uint32)y);
        return ((m_px.get(row, (uint32)x) & m_mask) == m_target) == m_wantEqual;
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

            const uint8* row = m_dst.rowPtr((uint32)s.y);
            int32 ly = s.y - m_box.top;

            // The span is the run from s.x that is not blocked and matches the colour.
            // The colour is scanned only up to the first blocked pixel, so a
            // pixel of an earlier span is never read as a candidate.
            int32 right = findRunEnd(m_px, row, s.x, nextBlocked(ly, s.x, m_box.right),
                                     m_target, m_mask, m_wantEqual);
            int32 left = findRunStartLeft(m_px, row, clearLeft(ly, m_box.left, s.x + 1),
                                          s.x + 1, m_target, m_mask, m_wantEqual);

            m_blocked.fill((uint32)ly, (uint32)(left - m_box.left),
                           (uint32)(right - m_box.left), true);
            rasterBrushFillSpan(m_dst, m_blit, left, right, s.y, RASTER_R2_COPYPEN);

            scanRow(stack, left, right, s.y - 1);
            scanRow(stack, left, right, s.y + 1);
        }
    }

private:
    // The first blocked pixel in [x, hi), or hi
    int32 nextBlocked(int32 ly, int32 x, int32 hi) const
    {
        return (int32)m_blocked.find((uint32)ly, (uint32)(x - m_box.left),
                                     (uint32)(hi - m_box.left), true) + m_box.left;
    }

    // The first pixel in [x, hi) that is not blocked, or hi
    int32 nextFree(int32 ly, int32 x, int32 hi) const
    {
        return (int32)m_blocked.find((uint32)ly, (uint32)(x - m_box.left),
                                     (uint32)(hi - m_box.left), false) + m_box.left;
    }

    // The smallest L in [lo, end] such that no pixel of [L, end) is blocked
    int32 clearLeft(int32 ly, int32 lo, int32 end) const
    {
        return (int32)m_blocked.clearRunLeft((uint32)ly, (uint32)(lo - m_box.left),
                                             (uint32)(end - m_box.left)) + m_box.left;
    }

    // Push the first pixel of every run of candidates in [left, right) of row y
    void scanRow(cArray<cFillSeed>& stack, int32 left, int32 right, int32 y)
    {
        if ((y < m_box.top) || (y >= m_box.bottom))
            return;
        const uint8* row = m_dst.rowPtr((uint32)y);
        int32 ly = y - m_box.top;
        int32 x = left;
        for (;;)
        {
            // The first pixel of the colour, then the first of it that is not blocked
            int32 a = findRunEnd(m_px, row, x, right, m_target, m_mask, !m_wantEqual);
            if (a >= right)
                break;
            int32 b = nextFree(ly, a, right);
            if (b != a)
            {
                x = b;
                continue;
            }
            cFillSeed seed = { a, y };
            stack.append(seed);
            x = findRunEnd(m_px, row, a, nextBlocked(ly, a, right), m_target, m_mask,
                           m_wantEqual);
        }
    }

    cRasterSurface& m_dst;
    const cRasterBlit& m_blit;
    Px m_px;
    pixelFormat m_target;
    pixelFormat m_mask;
    bool m_wantEqual;
    cRasterRect m_box;
    cFillBits m_blocked;
};

// Fill from (x, y) with the pixel policy of the surface format
template <class Px>
bool floodFrom(const Px& px, cRasterSurface& dst, const cRasterBlit& blit,
               int32 x, int32 y, pixelFormat target, pixelFormat mask,
               bool wantEqual, const cRasterRect& box)
{
    cFloodScan<Px> fill(dst, blit, px, target, mask, wantEqual, box);
    fill.setup();
    // The start point can be inside the bounding box but outside a complex clip
    if (!fill.candidate(x, y))
        return false;
    fill.run(x, y);
    return true;
}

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

    // BORDER paints the pixels that do not match the target, SURFACE the ones that do
    bool wantEqual = (fillType == RASTER_FLOODFILLSURFACE);
    switch (fmt.bitsPerPixel)
    {
    case 1:
        return floodFrom(cPixel1(), dst, blit, x, y, target, mask, wantEqual, box);
    case 4:
        return floodFrom(cPixel4(), dst, blit, x, y, target, mask, wantEqual, box);
    case 8:
        return floodFrom(cPixel8(), dst, blit, x, y, target, mask, wantEqual, box);
    case 16:
        return floodFrom(cPixel16(), dst, blit, x, y, target, mask, wantEqual, box);
    case 24:
        return floodFrom(cPixel24(), dst, blit, x, y, target, mask, wantEqual, box);
    case 32:
        return floodFrom(cPixel32(), dst, blit, x, y, target, mask, wantEqual, box);
    default:
        {
            cPixelGeneric generic;
            generic.format = fmt;
            return floodFrom(generic, dst, blit, x, y, target, mask, wantEqual, box);
        }
    }
}
