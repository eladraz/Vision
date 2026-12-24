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


#ifndef __TBA_STL_VISION_RASTER_RASTERCOMPOSITE_H
#define __TBA_STL_VISION_RASTER_RASTERCOMPOSITE_H

/*
 * rasterComposite.h
 *
 * Porter-Duff compositing of the Vision raster engine, the
 * arithmetic of X RENDER (PictOp 0..13, the numbering of renderproto.h) and of
 * pixman's integer combiners. It implements the operators of the X Rendering Extension and is
 * written from the formulas below, not from pixman's source.
 *
 * Formats (all pixels are premultiplied ARGB, as in pixman):
 *   RASTER_COMP_A8R8G8B8  little endian dword 0xAARRGGBB (bytes B,G,R,A).
 *   RASTER_COMP_X8R8G8B8  the same dword, the top byte is unused: it is read as
 *                         0xFF and never written (the stored byte is preserved).
 *   RASTER_COMP_A8        one byte per pixel, the alpha. The colour is 0 on read
 *                         and ignored on write.
 *   RASTER_COMP_A1        one bit per pixel, bit (x & 7) of byte (x >> 3), least
 *                         significant bit first (pixman's layout on little endian).
 *                         It reads as 0x00 or 0xFF. It writes 1 when the result
 *                         alpha is >= 0x80, else 0 (pixman's 8-bit path).
 * A row of an image is 'bits + y * stride' (stride in bytes, may be negative for
 * bottom-up buffers). Source and mask images may use any of the four formats.
 *
 * Arithmetic (pixman's integer macros, as written here; agreement with pixman's own
 * output is checked by the LX12 oracle, not by this module):
 *   MUL_UN8(a,b): t = a*b + 0x80; result = (t + (t >> 8)) >> 8
 *   DIV_UN8(a,b): result = (a*255 + b/2) / b            (b != 0)
 *   ADD_UN8(x,y): t = x + y; saturate to 0xFF when t > 0xFF
 * Every channel (B, G, R, A) is computed on its own. The per-channel masks mc[c]
 * are:
 *   no mask:           mc[c] = 0xFF
 *   unified mask m:    mc[c] = m (alpha of a8, a1 or a8r8g8b8 mask pixel)
 *   component alpha:   mc[c] = channel c of an a8r8g8b8 mask pixel (only when the
 *                      mask image has componentAlpha set and its format is a8r8g8b8)
 * With s = source pixel, d = destination pixel (read in the destination format):
 *   sp[c] = MUL(s[c], mc[c])            the masked source channel
 *   Sa[c] = MUL(alpha(s), mc[c])        the masked source alpha, per channel
 *   Da    = alpha(d),  dc[c] = d[c]
 * The result r[c] of each operator (ia = 255 - x) is:
 *   CLEAR       0
 *   SRC         sp
 *   DST         dc
 *   OVER        ADD(sp, MUL(dc, 255 - Sa))
 *   OVER_REVERSE ADD(MUL(sp, 255 - Da), dc)
 *   IN          MUL(sp, Da)
 *   IN_REVERSE  MUL(dc, Sa)
 *   OUT         MUL(sp, 255 - Da)
 *   OUT_REVERSE MUL(dc, 255 - Sa)
 *   ATOP        ADD(MUL(sp, Da), MUL(dc, 255 - Sa))
 *   ATOP_REVERSE ADD(MUL(sp, 255 - Da), MUL(dc, Sa))
 *   XOR         ADD(MUL(sp, 255 - Da), MUL(dc, 255 - Sa))
 *   ADD         ADD(sp, dc)
 *   SATURATE    (pixman's disjoint saturate) let f = 255 if Sa <= 255 - Da,
 *               else f = DIV(255 - Da, Sa); r = ADD(MUL(sp, f), dc)
 * These are the Porter-Duff factors (Fa, Fb) of RENDER: result = ADD(MUL(sp, Fa),
 * MUL(dc, Fb)), with Fa/Fb = Clear 0,0; Src 1,0; Dst 0,1; Over 1,1-Sa; OverReverse
 * 1-Da,1; In Da,0; InReverse 0,Sa; Out 1-Da,0; OutReverse 0,1-Sa; Atop Da,1-Sa;
 * AtopReverse 1-Da,Sa; Xor 1-Da,1-Sa; Add 1,1. Factor 255 and factor 0 are the
 * identity and zero of MUL, so they are not multiplied.
 * On an alpha-only destination (A8, A1) only r[3] is stored. The alpha of a
 * component-alpha mask is then used as mc[3].
 *
 * Coordinates (pixman's convention): for destination pixel (x, y) of the operation
 * rectangle the source pixel is (x - dstX + srcX, y - dstY + srcY), the mask pixel
 * is (x - dstX + maskX, y - dstY + maskY). A source or mask coordinate outside its
 * image is handled by its repeat mode:
 *   NONE     the pixel is 0x00000000 (transparent)
 *   NORMAL   coordinate modulo the size (wraps)
 *   PAD      coordinate clamped to the edge
 *   REFLECT  mirrored with period 2 * size (0 1 2 2 1 0 0 1 ...)
 * A solid source (cRasterCompImage::makeSolid) is the same colour at every pixel.
 *
 * The destination clip is a list of disjoint rectangles (as cRasterSurface's
 * clip). Without a clip the whole image is drawn; with a clip only the pixels
 * inside it are written. The clip is an empty list when the clip is set with count
 * zero: nothing is written.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"

class cRasterSurface;

// PictOp numbers of RENDER (renderproto.h). Saturate is 13.
enum RasterPictOp
{
    RASTER_PICT_CLEAR        = 0,
    RASTER_PICT_SRC          = 1,
    RASTER_PICT_DST          = 2,
    RASTER_PICT_OVER         = 3,
    RASTER_PICT_OVER_REVERSE = 4,
    RASTER_PICT_IN           = 5,
    RASTER_PICT_IN_REVERSE   = 6,
    RASTER_PICT_OUT          = 7,
    RASTER_PICT_OUT_REVERSE  = 8,
    RASTER_PICT_ATOP         = 9,
    RASTER_PICT_ATOP_REVERSE = 10,
    RASTER_PICT_XOR          = 11,
    RASTER_PICT_ADD          = 12,
    RASTER_PICT_SATURATE     = 13
};

// The number of operators (0..13).
#define RASTER_PICT_OP_COUNT 14

// Pixel formats of the compositing engine (see the header comment).
enum RasterCompFormat
{
    RASTER_COMP_A8R8G8B8 = 0,
    RASTER_COMP_X8R8G8B8 = 1,
    RASTER_COMP_A8       = 2,
    RASTER_COMP_A1       = 3
};

// Repeat modes of a source or mask image (the RENDER repeat values, in order).
enum RasterCompRepeat
{
    RASTER_COMP_REPEAT_NONE    = 0,
    RASTER_COMP_REPEAT_NORMAL  = 1,
    RASTER_COMP_REPEAT_PAD     = 2,
    RASTER_COMP_REPEAT_REFLECT = 3
};

/*
 * The pixman integer macros (see the header comment). They are public so that
 * code that converts colours can use the same rounding.
 */
inline uint32 rasterMulUn8(uint32 a, uint32 b)
{
    uint32 t = a * b + 0x80;
    return (((t >> 8) + t) >> 8) & 0xFF;
}

inline uint32 rasterDivUn8(uint32 a, uint32 b)
{
    return (a * 255 + b / 2) / b;
}

inline uint32 rasterAddUn8(uint32 x, uint32 y)
{
    uint32 t = x + y;
    t |= 0 - (t >> 8);
    return t & 0xFF;
}

/*
 * class cRasterCompImage
 *
 * An image for the compositing engine: a solid colour, or a bit buffer in one of
 * the RasterCompFormat formats. A destination image also carries its clip list.
 * The class is a value type; it does not own the pixel memory, which must outlive
 * every use of the object.
 */
class cRasterCompImage
{
public:
    // The empty image (0 x 0, A8R8G8B8). Nothing is drawn into it.
    cRasterCompImage();

    /*
     * A solid colour: the premultiplied value 0xAARRGGBB, the same at every pixel.
     * Repeat is NORMAL and the image is infinite.
     */
    static cRasterCompImage makeSolid(uint32 argb);

    /*
     * An image over an existing buffer. 'bits' is the first byte of row 0, 'stride'
     * the distance in bytes between rows (negative for a bottom-up buffer, where
     * row 0 is the last row in memory). Throws EXCEPTION_FORMAT_ERROR for a NULL
     * buffer with a non-empty size, an unknown format or a zero stride with more
     * than one row.
     */
    static cRasterCompImage makeImage(uint8* bits,
                                      uint32 width,
                                      uint32 height,
                                      int32 stride,
                                      RasterCompFormat format,
                                      RasterCompRepeat repeat = RASTER_COMP_REPEAT_NONE);

    /*
     * A destination over a cRasterSurface of 32 bits per pixel with alpha mask
     * 0xFF000000 (A8R8G8B8) or with no alpha mask (X8R8G8B8). The surface clip list
     * is copied. The surface is not marked dirty: call markDirty() on it for the
     * drawn rectangle. Throws EXCEPTION_FORMAT_ERROR for any other format.
     */
    static cRasterCompImage fromSurface(cRasterSurface& surface);

    // Replace the clip list of a destination (copied; rectangles must be disjoint).
    // count == 0 is the empty clip.
    void setClip(const cRasterRect* rects, uint32 count);

    // Remove the clip list: the whole image is the destination.
    void clearClip();

    // Marks the image as a component-alpha mask (the format must be A8R8G8B8).
    void setComponentAlpha(bool enabled) { m_componentAlpha = enabled; }

    // Sets the repeat mode (sources and masks).
    void setRepeat(RasterCompRepeat repeat) { m_repeat = repeat; }

    bool isSolid() const { return m_solid; }
    bool isComponentAlpha() const { return m_componentAlpha; }
    bool hasClip() const { return m_hasClip; }
    uint32 getWidth() const { return m_width; }
    uint32 getHeight() const { return m_height; }
    RasterCompFormat getFormat() const { return m_format; }
    RasterCompRepeat getRepeat() const { return m_repeat; }

    // The clip rectangle list (valid when hasClip()).
    const cArray<cRasterRect>& getClip() const { return m_clip; }

    // Internal: the raw pixel access used by rasterComposite().
    uint8* getBits() const { return m_bits; }
    int32 getStride() const { return m_stride; }
    uint32 getSolid() const { return m_solidValue; }

private:
    bool m_solid;
    bool m_componentAlpha;
    bool m_hasClip;
    uint8* m_bits;
    uint32 m_width;
    uint32 m_height;
    int32 m_stride;
    uint32 m_solidValue;
    RasterCompFormat m_format;
    RasterCompRepeat m_repeat;
    cArray<cRasterRect> m_clip;
};

/*
 * Composite a width x height block with operator 'op'.
 *
 * src, srcX, srcY       - the source image and the origin offset of the source.
 * mask, maskX, maskY    - the optional mask (NULL: no mask). A mask in A8R8G8B8
 *                         with componentAlpha set is a component-alpha mask,
 *                         otherwise its alpha (A8, A1 or A8R8G8B8) is unified.
 * dst, dstX, dstY       - the destination image (its clip list applies) and the
 *                         top-left pixel of the operation.
 * width, height         - the size of the operation in pixels. Destination pixels
 *                         outside dst or outside its clip are not touched.
 *
 * Throws EXCEPTION_FORMAT_ERROR for an operator outside 0..13 or for a destination
 * that is solid.
 */
void rasterComposite(RasterPictOp op,
                     const cRasterCompImage& src, int32 srcX, int32 srcY,
                     const cRasterCompImage* mask, int32 maskX, int32 maskY,
                     cRasterCompImage& dst, int32 dstX, int32 dstY,
                     uint32 width, uint32 height);

/*
 * The combiner of one pixel, for tests and for code that composes single pixels.
 * s is the source pixel and d the destination pixel, both 0xAARRGGBB in the
 * destination's own read semantics (an X8R8G8B8 destination passes alpha 0xFF).
 * hasMask/m: the mask pixel (only read when hasMask). maskPerChannel selects a
 * component-alpha mask (m's channels), else m's alpha is unified. Returns the
 * 0xAARRGGBB result before it is stored in the destination format.
 */
uint32 rasterCompositePixel(RasterPictOp op, uint32 s, bool hasMask, uint32 m,
                            bool maskPerChannel, uint32 d);

#endif // __TBA_STL_VISION_RASTER_RASTERCOMPOSITE_H
