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
 * the reference's integer combiners. It implements the operators of the X Rendering Extension and is
 * written from the formulas below.
 *
 * Formats (all pixels are premultiplied ARGB, as in the reference):
 *   RASTER_COMP_A8R8G8B8  little endian dword 0xAARRGGBB (bytes B,G,R,A).
 *   RASTER_COMP_X8R8G8B8  the same dword, the top byte is unused: it is read as
 *                         0xFF and never written (the stored byte is preserved).
 *   RASTER_COMP_A8        one byte per pixel, the alpha. The colour is 0 on read
 *                         and ignored on write.
 *   RASTER_COMP_A1        one bit per pixel, bit (x & 7) of byte (x >> 3), least
 *                         significant bit first (the reference's layout on little endian).
 *                         It reads as 0x00 or 0xFF. It writes 1 when the result
 *                         alpha is >= 0x80, else 0 (the reference's 8-bit path).
 * A row of an image is 'bits + y * stride' (stride in bytes, may be negative for
 * bottom-up buffers). Source and mask images may use any of the four formats.
 *
 * Arithmetic (the reference's integer macros, as written here; agreement with the reference's own
 * output is checked against the reference, not by this module):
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
 *   SATURATE    (the reference's disjoint saturate) let f = 255 if Sa <= 255 - Da,
 *               else f = DIV(255 - Da, Sa); r = ADD(MUL(sp, f), dc)
 * These are the Porter-Duff factors (Fa, Fb) of RENDER: result = ADD(MUL(sp, Fa),
 * MUL(dc, Fb)), with Fa/Fb = Clear 0,0; Src 1,0; Dst 0,1; Over 1,1-Sa; OverReverse
 * 1-Da,1; In Da,0; InReverse 0,Sa; Out 1-Da,0; OutReverse 0,1-Sa; Atop Da,1-Sa;
 * AtopReverse 1-Da,Sa; Xor 1-Da,1-Sa; Add 1,1. Factor 255 and factor 0 are the
 * identity and zero of MUL, so they are not multiplied.
 * On an alpha-only destination (A8, A1) only r[3] is stored. The alpha of a
 * component-alpha mask is then used as mc[3].
 *
 * Coordinates (the reference's convention): for destination pixel (x, y) of the operation
 * rectangle the source pixel is (x - dstX + srcX, y - dstY + srcY), the mask pixel
 * is (x - dstX + maskX, y - dstY + maskY). A source or mask coordinate outside its
 * image is handled by its repeat mode:
 *   NONE     the pixel is 0x00000000 (transparent)
 *   NORMAL   coordinate modulo the size (wraps)
 *   PAD      coordinate clamped to the edge
 *   REFLECT  mirrored with period 2 * size (0 1 2 2 1 0 0 1 ...)
 * A solid source (cRasterCompImage::makeSolid) is the same colour at every pixel.
 *
 * Transforms, filters and gradients. A source or mask may carry a
 * projective transform (setTransform), a filter (setFilter) and be a gradient
 * (makeLinearGradient, makeRadialGradient, makeConicalGradient). A source without
 * them is sampled exactly as above. The rules of the sampling (all implemented here,
 * written from the formulas):
 *   Point:       the destination pixel (x, y) gives the source point
 *                (x - dstX + srcX + 0.5, y - dstY + srcY + 0.5), as the reference samples
 *                pixel centres. In 16.16 fixed point this is p = (ix << 16) + 0x8000.
 *   Transform:   T is 3x3 16.16 and row-major, the point (p.x, p.y, 1.0) maps to
 *                X = m00*x + m01*y + m02, Y = m10*x + m11*y + m12, W = m20*x + m21*y + m22
 *                (each product is taken as a 64 bit 16.16 product, shifted right by
 *                16). W == 0 gives no sample: the pixel is 0x00000000 (transparent).
 *                Otherwise the source point is (X * 65536 / W, Y * 65536 / W), the
 *                division truncating toward zero. When W == 1.0 the division is skipped
 *                (the affine fast path), with the same result. A singular transform
 *                (its 3x3 determinant is zero, computed in double) samples transparent
 *                everywhere: a source draws nothing, a mask masks everything.
 *   NEAREST:     the source pixel is floor(X) and floor(Y) of the 16.16 point, repeat
 *                applied to the integer coordinates as above.
 *   BILINEAR:    let x1 = X - 0.5 and y1 = Y - 0.5 (16.16). The four pixels are
 *                (floor(x1), floor(y1)) and its right, lower and lower-right
 *                neighbours, each with the repeat mode applied (NONE: transparent
 *                outside, so edges fade). The weights are 7 bit: distx = (x1 >> 9) & 127,
 *                disty likewise, and the weight of each pixel is the product of its
 *                horizontal and vertical weights, (128 - distx) or distx, times
 *                (128 - disty) or disty. The four weights sum to 128 * 128 = 16384 and
 *                each channel is (sum of weight * channel) >> 14, truncated. The
 *                interpolation runs on the premultiplied 8 bit channels, as the other
 *                pixel arithmetic does. FAST and GOOD/BEST filters of X map to NEAREST
 *                and BILINEAR (the X server's choice); a gradient ignores the filter.
 *   Gradients:   the point is the transformed (and centre-sampled) point in gradient
 *                space. The gradient parameter t is a 16.16 value (ONE = 65536):
 *                LINEAR  t = ((p - p1) . (p2 - p1)) / |p2 - p1|^2, computed as the
 *                        reference does: the 64 bit dot product a = (p - p1).(p2 - p1),
 *                        multiplied in double by 65536 / b with b = |p2 - p1|^2 in 32.32,
 *                        and truncated towards zero (a zero-length gradient, b == 0, uses
 *                        t = 0).
 *                RADIAL  the roots s of |p - c(s)| = r(s), where c(s) = c1 + s (c2 - c1)
 *                        and r(s) = r1 + s (r2 - r1): the roots of A s^2 - 2 B s + C = 0
 *                        (A = |c2-c1|^2 - dr^2, B = (p-c1).(c2-c1) + r1 dr,
 *                        C = |p-c1|^2 - r1^2), larger first. The first root with
 *                        r(s) >= 0 whose parameter is accepted by the repeat mode is used:
 *                        with NONE that is a root in [0, 1], so a larger root outside
 *                        [0, 1] falls back to the smaller one. Computed in double and
 *                        t = floor(s * 65536). No accepted root gives transparent. This is
 *                        not the reference's fixed-point solver: a colour may differ from
 *                        it by one step.
 *                CONICAL t = fraction of the counter-clockwise (on screen) angle of (p - c),
 *                        atan2(-dy, dx) with dy = p.y - c.y, in turns, minus the start
 *                        angle / 360, taken modulo 1. So the point below the centre (dy > 0,
 *                        dx = 0) with start 0 is t = 3/4, and the point above it is t = 1/4.
 *                        Computed in double. The repeat mode has no effect (t is always
 *                        one turn).
 *                The repeat mode acts on t for LINEAR and RADIAL: NONE is transparent
 *                outside [0, 1], PAD clamps (an end switched off by setGradientExtend()
 *                is transparent beyond it, as with NONE), NORMAL takes t modulo 1, REFLECT mirrors
 *                with period 2.
 *                Colour at t: the stops are sorted by position (16.16, 0..65536). Each
 *                colour is 16 bits per channel, non-premultiplied, read as c / 257 (0..255).
 *                A t in the segment of stops k and k+1 (the first stop above t ends the
 *                segment) is blended in straight alpha in single-precision floats, as the
 *                reference's gradient walker does: slope and offset per channel from the
 *                two ends, alpha = 255 * (a_s * y + a_b), each colour channel =
 *                alpha * (c_s * y + c_b) with y = t / 65536, every result rounded half up
 *                to 8 bits. The result is premultiplied. Beyond the first and the last
 *                stop the end colours apply (PAD, REFLECT), the list wraps with the last
 *                stop one turn earlier and the first one turn later (NORMAL), or the colour
 *                is transparent (NONE). A hard stop (equal positions) takes the later
 *                colour. Zero stops: transparent.
 *                Positions and coordinates are 16.16; the arithmetic is exact for
 *                coordinates below 2^15 pixels.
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
    RASTER_PICT_SATURATE     = 13,
    // Blend modes (PictOpMultiply..PictOpHSLLuminosity, 0x30..0x3e): the separable modes first, the four
    // non-separable ones (hue, saturation, color, luminosity) last. Their formulas are in rasterComposite.cpp.
    RASTER_PICT_MULTIPLY        = 0x30,
    RASTER_PICT_SCREEN          = 0x31,
    RASTER_PICT_OVERLAY         = 0x32,
    RASTER_PICT_DARKEN          = 0x33,
    RASTER_PICT_LIGHTEN         = 0x34,
    RASTER_PICT_COLOR_DODGE     = 0x35,
    RASTER_PICT_COLOR_BURN      = 0x36,
    RASTER_PICT_HARD_LIGHT      = 0x37,
    RASTER_PICT_SOFT_LIGHT      = 0x38,
    RASTER_PICT_DIFFERENCE      = 0x39,
    RASTER_PICT_EXCLUSION       = 0x3a,
    RASTER_PICT_HSL_HUE         = 0x3b,
    RASTER_PICT_HSL_SATURATION  = 0x3c,
    RASTER_PICT_HSL_COLOR       = 0x3d,
    RASTER_PICT_HSL_LUMINOSITY  = 0x3e
};

// The number of Porter-Duff operators (0..13).
#define RASTER_PICT_OP_COUNT 14

// The first and last blend mode (the values of RasterPictOp above).
#define RASTER_PICT_BLEND_FIRST 0x30
#define RASTER_PICT_BLEND_LAST  0x3e

// True for the operators the compositing engine computes: the Porter-Duff set and the blend modes.
inline bool rasterPictOpSupported(uint32 op)
{
    return (op < RASTER_PICT_OP_COUNT) || (op >= RASTER_PICT_BLEND_FIRST && op <= RASTER_PICT_BLEND_LAST);
}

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

// Sampling filters of a source or mask (see the header comment).
enum RasterCompFilter
{
    RASTER_COMP_FILTER_NEAREST  = 0,
    RASTER_COMP_FILTER_BILINEAR = 1
};

// Gradient kinds of a cRasterCompImage (RASTER_COMP_GRADIENT_NONE for bitmaps).
enum RasterCompGradient
{
    RASTER_COMP_GRADIENT_NONE     = 0,
    RASTER_COMP_GRADIENT_LINEAR   = 1,
    RASTER_COMP_GRADIENT_RADIAL   = 2,
    RASTER_COMP_GRADIENT_CONICAL  = 3
};

// A projective transform in 16.16 fixed point, row-major, as the reference transform type. It
// maps a destination point to a source point (see the header comment).
struct RasterTransform
{
    int32 m[3][3];
};

// A gradient stop: the position in 16.16 (0..65536) and the non-premultiplied colour
// with 16 bits per channel (the RENDER colour).
struct RasterGradientStop
{
    int32 position;
    uint16 red;
    uint16 green;
    uint16 blue;
    uint16 alpha;
};

/*
 * The reference integer macros (see the header comment). They are public so that
 * code that converts colours can use the same rounding.
 */
inline uint32 rasterMulUn8Exact(uint32 a, uint32 b)
{
    uint32 t = a * b + 0x80;
    return (((t >> 8) + t) >> 8) & 0xFF;
}

#if VISION_FAST_MATH
// VISION_FAST_MATH: a single shift. The error bound and identities are in rasterFastMath.h.
inline uint32 rasterMulUn8(uint32 a, uint32 b)
{
    return ((a * b) + 0xFF) >> 8;
}
#else
inline uint32 rasterMulUn8(uint32 a, uint32 b)
{
    return rasterMulUn8Exact(a, b);
}
#endif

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

    /*
     * Gradients (infinite images, like a solid). Coordinates and radii are 16.16 in
     * gradient space. stops are sorted by position; count 0 is transparent and count 1
     * is a solid colour. The repeat mode acts on the gradient parameter (LINEAR and
     * RADIAL; CONICAL acts on the colours beyond its first and last stop).
     *   makeLinearGradient:   the parameter is 0 at (x1, y1) and 1 at (x2, y2).
     *   makeRadialGradient:   inner circle (innerX, innerY, innerRadius) at parameter 0,
     *                         outer circle at parameter 1. Radii must be >= 0.
     *   makeConicalGradient:  centre (centerX, centerY), start angle in 16.16 degrees.
     */
    static cRasterCompImage makeLinearGradient(int32 x1, int32 y1, int32 x2, int32 y2,
                                               const RasterGradientStop* stops, uint32 count,
                                               RasterCompRepeat repeat);
    static cRasterCompImage makeRadialGradient(int32 innerX, int32 innerY, int32 innerRadius,
                                               int32 outerX, int32 outerY, int32 outerRadius,
                                               const RasterGradientStop* stops, uint32 count,
                                               RasterCompRepeat repeat);
    static cRasterCompImage makeConicalGradient(int32 centerX, int32 centerY, int32 angle,
                                                const RasterGradientStop* stops, uint32 count,
                                                RasterCompRepeat repeat);

    // Sets the projective transform of a source or mask (destination to source space).
    // A singular transform samples transparent everywhere.
    void setTransform(const RasterTransform& transform);

    // For a LINEAR or RADIAL gradient with repeat PAD: whether the end colours are drawn
    // before parameter 0 and after parameter 1 (both true by default). Where an end is not
    // drawn, the pixels beyond it are transparent, and a radial pixel takes its other root.
    // Unlike repeat NONE, the colours inside [0, 1] are those of PAD, so stops that do not
    // reach 0 or 1 extend their colour to the ends.
    void setGradientExtend(bool before, bool after)
    {
        m_extendBefore = before;
        m_extendAfter = after;
    }
    bool isGradientExtendedBefore() const { return m_extendBefore; }
    bool isGradientExtendedAfter() const { return m_extendAfter; }

    // Sets the sampling filter (used when the image is transformed or is a bitmap).
    void setFilter(RasterCompFilter filter) { m_filter = filter; }

    // The sampling filter, transform and gradient accessors.
    RasterCompFilter getFilter() const { return m_filter; }
    bool hasTransform() const { return m_hasTransform; }
    bool isSingular() const { return m_singular; }
    const RasterTransform& getTransform() const { return m_transform; }
    uint32 getGradient() const { return m_gradient; }
    const int32* getGeometry() const { return m_geom; }
    const cArray<RasterGradientStop>& getStops() const { return m_stops; }

    // Replace the clip list of a destination (copied; rectangles must be disjoint).
    // count == 0 is the empty clip.
    void setClip(const cRasterRect* rects, uint32 count);

    // Remove the clip list: the whole image is the destination.
    void clearClip();

    // Marks the image as a component-alpha mask (the format must be A8R8G8B8).
    void setComponentAlpha(bool enabled) { m_componentAlpha = enabled; }

    // A buffer may wrap along only one axis. Gradients use the first mode for their parameter.
    void setRepeat(RasterCompRepeat repeat) { m_repeat = m_repeatY = repeat; }
    void setRepeat(RasterCompRepeat x, RasterCompRepeat y) { m_repeat = x; m_repeatY = y; }

    // Sample a buffer at a source point in 16.16, after mapping to image space.
    // Applies the filter and repeat modes, without a second transform.
    uint32 sampleBuffer(int32 x, int32 y) const;

    bool isSolid() const { return m_solid; }
    bool isComponentAlpha() const { return m_componentAlpha; }
    bool hasClip() const { return m_hasClip; }
    uint32 getWidth() const { return m_width; }
    uint32 getHeight() const { return m_height; }
    RasterCompFormat getFormat() const { return m_format; }
    RasterCompRepeat getRepeat() const { return m_repeat; }
    RasterCompRepeat getRepeatY() const { return m_repeatY; }

    // The clip rectangle list (valid when hasClip()).
    const cArray<cRasterRect>& getClip() const { return m_clip; }

    // Internal: the raw pixel access used by rasterComposite().
    uint8* getBits() const { return m_bits; }
    int32 getStride() const { return m_stride; }
    uint32 getSolid() const { return m_solidValue; }

private:
    void setStops(const RasterGradientStop* stops, uint32 count);

    bool m_solid;
    bool m_componentAlpha;
    bool m_hasClip;
    bool m_hasTransform;
    bool m_singular;
    uint8* m_bits;
    uint32 m_width;
    uint32 m_height;
    int32 m_stride;
    uint32 m_solidValue;
    RasterCompFormat m_format;
    RasterCompRepeat m_repeat, m_repeatY;
    RasterCompFilter m_filter;
    RasterCompGradient m_gradient;
    bool m_extendBefore;
    bool m_extendAfter;
    int32 m_geom[6];
    RasterTransform m_transform;
    cArray<RasterGradientStop> m_stops;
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
