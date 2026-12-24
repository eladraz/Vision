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



#ifndef __TBA_STL_VISION_RASTER_RASTERTYPES_H
#define __TBA_STL_VISION_RASTER_RASTERTYPES_H

/*
 * rasterTypes.h
 *
 * Basic types of the Vision raster engine: rectangles,
 * the packed pixel format descriptor, the 16 binary raster operations (ROP2)
 * and the ternary raster operations (ROP3) with their word-parallel
 * evaluators. The numeric values of the ROP2/ROP3 enums are the Win32 ones, so
 * Win32 values can be used unchanged. Everything in this
 * file is inline: there is no matching .cpp file.
 *
 * The raster engine is the base of the GDI emulation.
 * It never expands pixels to a wider format: a pixel is always handled as the
 * raw packed value 'pixelFormat' (uint32) of the surface it belongs to, i.e. the
 * palette index for 1/4/8 bits per pixel images and the packed channels for
 * 16/24/32 bits per pixel images.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/image/imageSpec.h"

/*
 * class cRasterRect
 *
 * A half-open integer rectangle: the pixels (x, y) with left <= x < right and
 * top <= y < bottom. A rectangle with right <= left or bottom <= top is empty.
 * It has the same convention as the Win32 RECT, so the right and bottom edges
 * are exclusive. Coordinates are signed, so rectangles may lie partly (or fully)
 * outside the surface; every drawing function clips them.
 */
class cRasterRect
{
public:
    // Constructor: the empty rectangle (0, 0, 0, 0).
    cRasterRect() : left(0), top(0), right(0), bottom(0) {}

    // Constructor: the rectangle [l, r) x [t, b).
    cRasterRect(int32 l, int32 t, int32 r, int32 b) :
        left(l), top(t), right(r), bottom(b) {}

    // Number of columns, zero for an empty rectangle.
    int32 width() const  { return (right > left) ? (right - left) : 0; }

    // Number of rows, zero for an empty rectangle.
    int32 height() const { return (bottom > top) ? (bottom - top) : 0; }

    // True if the rectangle contains no pixel.
    bool isEmpty() const { return (right <= left) || (bottom <= top); }

    // True if the pixel (x, y) is inside the rectangle.
    bool contains(int32 x, int32 y) const
    {
        return (x >= left) && (x < right) && (y >= top) && (y < bottom);
    }

    /*
     * Intersect this rectangle with 'other'. The result is normalized to
     * (0, 0, 0, 0) when the rectangles do not overlap. Returns true when the
     * result is not empty.
     */
    bool intersect(const cRasterRect& other)
    {
        if (left < other.left)     left = other.left;
        if (top < other.top)       top = other.top;
        if (right > other.right)   right = other.right;
        if (bottom > other.bottom) bottom = other.bottom;
        if (isEmpty())
        {
            left = top = right = bottom = 0;
            return false;
        }
        return true;
    }

    /*
     * Grow this rectangle to the bounding box of itself and 'other'. An empty
     * rectangle is ignored (uniting with it changes nothing).
     */
    void unite(const cRasterRect& other)
    {
        if (other.isEmpty())
            return;
        if (isEmpty())
        {
            *this = other;
            return;
        }
        if (other.left < left)     left = other.left;
        if (other.top < top)       top = other.top;
        if (other.right > right)   right = other.right;
        if (other.bottom > bottom) bottom = other.bottom;
    }

    // Move the rectangle by (dx, dy).
    void offset(int32 dx, int32 dy)
    {
        left += dx; right += dx; top += dy; bottom += dy;
    }

    // Exact comparison of the four edges.
    bool operator == (const cRasterRect& other) const
    {
        return (left == other.left) && (top == other.top) &&
               (right == other.right) && (bottom == other.bottom);
    }
    bool operator != (const cRasterRect& other) const
    {
        return !(*this == other);
    }

    // The edges (public, like the Win32 RECT).
    int32 left;
    int32 top;
    int32 right;
    int32 bottom;
};

/*
 * class cRasterPoint
 *
 * An integer point (signed 32 bit, like the Win32 POINT). Shared by the line,
 * region and shape APIs; defined once, here.
 */
class cRasterPoint
{
public:
    cRasterPoint() : x(0), y(0) {}
    cRasterPoint(int32 px, int32 py) : x(px), y(py) {}

    int32 x;
    int32 y;
};

/*
 * class cRasterFormat
 *
 * Describes how one pixel is packed in memory. The memory layout is exactly the
 * one of a Windows DIB (and of BMP files), so the pixel memory of a DIB section
 * can be used as it is:
 *
 *   1 bpp   palette, first pixel in the MOST significant bit of the byte.
 *   4 bpp   palette, first pixel in the HIGH nibble.
 *   8 bpp   palette, one byte per pixel.
 *   16 bpp  little endian word, channels selected by the masks. The usual
 *           layouts are RGB555 (0x7C00,0x03E0,0x001F) and RGB565 (0xF800,
 *           0x07E0,0x001F), any other BI_BITFIELDS mask set is accepted.
 *   24 bpp  bytes B, G, R. As a little endian 24 bit value the masks are
 *           0xFF0000, 0x00FF00, 0x0000FF.
 *   32 bpp  little endian dword. BGRX: masks 0x00FF0000, 0x0000FF00, 0x000000FF,
 *           alpha mask 0 (the top byte is unused). BGRA: the same, alpha mask
 *           0xFF000000. The top byte is stored and written back verbatim by
 *           the raw operations, and is a normal operand of the ROPs.
 *
 * 2 bits per pixel does not exist in this engine (GDI has no such format; use
 * cImage for it). The class is a plain value type: copy it freely.
 */
class cRasterFormat
{
public:
    // Constructor: the invalid format (0 bits per pixel).
    cRasterFormat() :
        bitsPerPixel(0), redMask(0), greenMask(0), blueMask(0), alphaMask(0) {}

    // Palette format: 'bpp' must be 1, 4 or 8.
    static cRasterFormat makePalette(uint8 bpp)
    {
        cRasterFormat f; f.bitsPerPixel = bpp; return f;
    }

    // 16 bpp, 5-5-5 (the unused top bit is not interpreted).
    static cRasterFormat makeRgb555()
    {
        return makeMasks(16, 0x7C00, 0x03E0, 0x001F, 0);
    }

    // 16 bpp, 5-6-5.
    static cRasterFormat makeRgb565()
    {
        return makeMasks(16, 0xF800, 0x07E0, 0x001F, 0);
    }

    // 24 bpp, bytes B, G, R.
    static cRasterFormat makeBgr24()
    {
        return makeMasks(24, 0xFF0000, 0x00FF00, 0x0000FF, 0);
    }

    // 32 bpp, BGRX (the top byte is unused).
    static cRasterFormat makeBgrx32()
    {
        return makeMasks(32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0);
    }

    // 32 bpp, BGRA (the top byte is the alpha channel).
    static cRasterFormat makeBgra32()
    {
        return makeMasks(32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
    }

    // A true-color format with arbitrary masks (16, 24 or 32 bpp).
    static cRasterFormat makeMasks(uint8 bpp, uint32 r, uint32 g, uint32 b, uint32 a)
    {
        cRasterFormat f;
        f.bitsPerPixel = bpp;
        f.redMask = r; f.greenMask = g; f.blueMask = b; f.alphaMask = a;
        return f;
    }

    // True for 1, 4 and 8 bits per pixel (the pixel is a palette index).
    bool isPalette() const
    {
        return (bitsPerPixel == 1) || (bitsPerPixel == 4) || (bitsPerPixel == 8);
    }

    // True for 16, 24 and 32 bits per pixel with non-empty, non-overlapping
    // red, green and blue masks that fit in the pixel.
    bool isTrueColor() const
    {
        if ((bitsPerPixel != 16) && (bitsPerPixel != 24) && (bitsPerPixel != 32))
            return false;
        uint32 all = (bitsPerPixel == 32) ? 0xFFFFFFFFu :
                     ((1u << bitsPerPixel) - 1);
        if ((redMask == 0) || (greenMask == 0) || (blueMask == 0))
            return false;
        if ((redMask & greenMask) || (redMask & blueMask) ||
            (greenMask & blueMask))
            return false;
        if ((redMask | greenMask | blueMask | alphaMask) & ~all)
            return false;
        if ((alphaMask & (redMask | greenMask | blueMask)) != 0)
            return false;
        return true;
    }

    // True if this is a supported format (isPalette() or isTrueColor()).
    bool isValid() const { return isPalette() || isTrueColor(); }

    // The value of every bit of a pixel: (1 << bpp) - 1, 0xFFFFFFFF for 32.
    uint32 pixelMask() const
    {
        return (bitsPerPixel >= 32) ? 0xFFFFFFFFu : ((1u << bitsPerPixel) - 1);
    }

    // Number of palette entries (2^bpp) of a palette format, zero otherwise.
    uint32 paletteSize() const { return isPalette() ? (1u << bitsPerPixel) : 0; }

    // Same bits per pixel and same masks.
    bool operator == (const cRasterFormat& o) const
    {
        return (bitsPerPixel == o.bitsPerPixel) && (redMask == o.redMask) &&
               (greenMask == o.greenMask) && (blueMask == o.blueMask) &&
               (alphaMask == o.alphaMask);
    }
    bool operator != (const cRasterFormat& o) const { return !(*this == o); }

    // Bits per pixel: 1, 4, 8, 16, 24 or 32 (0 = invalid format).
    uint8  bitsPerPixel;
    // Channel masks inside the pixel value (zero for the palette formats).
    uint32 redMask;
    uint32 greenMask;
    uint32 blueMask;
    uint32 alphaMask;
};

/*
 * The smallest byte count of a line of 'width' pixels at 'bitsPerPixel', rounded
 * up to a multiple of 'alignBytes' (a power of two; 4 is the DIB alignment).
 * Returns 0 if the result does not fit into 31 bits.
 */
inline uint32 rasterBytesPerLine(uint32 width, uint32 bitsPerPixel, uint32 alignBytes)
{
    uint64 bits = (uint64)width * bitsPerPixel;
    uint64 bytes = (bits + 7) / 8;
    if (alignBytes > 1)
        bytes = (bytes + alignBytes - 1) & ~(uint64)(alignBytes - 1);
    return (bytes > 0x7FFFFFFFu) ? 0 : (uint32)bytes;
}

/*
 * The 16 binary raster operations (ROP2) of Win32 (R2_*), with the Win32
 * numeric values. P is the "pen" (the source pixel value passed to a drawing
 * function) and D the destination pixel. The operation is applied to every bit
 * of the pixel value independently, on the packed value of the surface (so on
 * the palette INDEX of a palette surface, exactly as GDI does).
 *
 * Useful property: bit i of the 4-bit truth table is the result for the input
 * (P,D) = (i>>1, i&1), and the table of RASTER_R2_x is (value - 1).
 */
enum RasterRop2
{
    RASTER_R2_BLACK       = 1,   // 0
    RASTER_R2_NOTMERGEPEN = 2,   // ~(D | P)
    RASTER_R2_MASKNOTPEN  = 3,   // ~P & D
    RASTER_R2_NOTCOPYPEN  = 4,   // ~P
    RASTER_R2_MASKPENNOT  = 5,   // P & ~D
    RASTER_R2_NOT         = 6,   // ~D
    RASTER_R2_XORPEN      = 7,   // P ^ D
    RASTER_R2_NOTMASKPEN  = 8,   // ~(P & D)
    RASTER_R2_MASKPEN     = 9,   // P & D
    RASTER_R2_NOTXORPEN   = 10,  // ~(P ^ D)
    RASTER_R2_NOP         = 11,  // D
    RASTER_R2_MERGENOTPEN = 12,  // ~P | D
    RASTER_R2_COPYPEN     = 13,  // P
    RASTER_R2_MERGEPENNOT = 14,  // P | ~D
    RASTER_R2_MERGEPEN    = 15,  // P | D
    RASTER_R2_WHITE       = 16   // ~0
};

/*
 * Evaluate a ROP2 on 32 bit words, bit by bit (word-parallel).
 *
 * rop2 - A RasterRop2 value. Any other value is treated as RASTER_R2_COPYPEN.
 * pen  - The P operand.
 * dst  - The D operand.
 *
 * The result is NOT masked to the pixel width: the caller masks with
 * cRasterFormat::pixelMask().
 */
inline uint32 rasterRop2Eval(uint32 rop2, uint32 pen, uint32 dst)
{
    if ((rop2 < RASTER_R2_BLACK) || (rop2 > RASTER_R2_WHITE))
        return pen;
    uint32 t = rop2 - 1;
    uint32 r = 0;
    if (t & 1) r |= ~pen & ~dst;
    if (t & 2) r |= ~pen &  dst;
    if (t & 4) r |=  pen & ~dst;
    if (t & 8) r |=  pen &  dst;
    return r;
}

/*
 * Ternary raster operations (ROP3). The 32 bit codes are the Win32 ones
 * (BitBlt/PatBlt "dwRop"). Bits 16..23 of a code are the 8 entry truth table:
 * bit i is the result for (P, S, D) = ((i>>2)&1, (i>>1)&1, i&1), P being the
 * pattern (brush) pixel, S the source pixel and D the destination pixel. The low
 * 16 bits are Microsoft's reverse-Polish operation index and are ignored by
 * this engine: any 32 bit value whose table byte is in bits 16..23 is a valid
 * code, so all 256 ternary operations are available through the generic path.
 */
enum RasterRop3
{
    RASTER_SRCCOPY     = 0x00CC0020,  // S
    RASTER_SRCPAINT    = 0x00EE0086,  // S | D
    RASTER_SRCAND      = 0x008800C6,  // S & D
    RASTER_SRCINVERT   = 0x00660046,  // S ^ D
    RASTER_SRCERASE    = 0x00440328,  // S & ~D
    RASTER_NOTSRCCOPY  = 0x00330008,  // ~S
    RASTER_NOTSRCERASE = 0x001100A6,  // ~(S | D)
    RASTER_MERGECOPY   = 0x00C000CA,  // P & S
    RASTER_MERGEPAINT  = 0x00BB0226,  // ~S | D
    RASTER_PATCOPY     = 0x00F00021,  // P
    RASTER_PATPAINT    = 0x00FB0A09,  // D | P | ~S
    RASTER_PATINVERT   = 0x005A0049,  // P ^ D
    RASTER_DSTINVERT   = 0x00550009,  // ~D
    RASTER_BLACKNESS   = 0x00000042,  // 0
    RASTER_WHITENESS   = 0x00FF0062   // ~0
};

// The 8 bit truth table of a ROP3 code.
inline uint32 rasterRop3Table(uint32 rop3) { return (rop3 >> 16) & 0xFF; }

/*
 * Evaluate a ROP3 on 32 bit words, bit by bit (word-parallel). The result is
 * not masked to the pixel width.
 */
inline uint32 rasterRop3Eval(uint32 rop3, uint32 p, uint32 s, uint32 d)
{
    uint32 t = rasterRop3Table(rop3);
    uint32 r = 0;
    for (uint32 i = 0; i < 8; i++)
    {
        if ((t >> i) & 1)
        {
            r |= (((i & 4) ? p : ~p) & ((i & 2) ? s : ~s) & ((i & 1) ? d : ~d));
        }
    }
    return r;
}

// True if the result of the ROP3 depends on the source S.
inline bool rasterRop3UsesSource(uint32 rop3)
{
    uint32 t = rasterRop3Table(rop3);
    return (((t >> 2) ^ t) & 0x33) != 0;
}

// True if the result of the ROP3 depends on the pattern P.
inline bool rasterRop3UsesPattern(uint32 rop3)
{
    uint32 t = rasterRop3Table(rop3);
    return (((t >> 4) ^ t) & 0x0F) != 0;
}

// True if the result of the ROP3 depends on the destination D.
inline bool rasterRop3UsesDest(uint32 rop3)
{
    uint32 t = rasterRop3Table(rop3);
    return (((t >> 1) ^ t) & 0x55) != 0;
}

#endif // __TBA_STL_VISION_RASTER_RASTERTYPES_H
