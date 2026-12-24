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
 * rasterComposite.cpp
 *
 * Porter-Duff compositing. The formulas are those of
 * rasterComposite.h. The implementation is one pass per destination pixel:
 *
 *  1. The source and the mask pixels are fetched for the destination pixel (the
 *     origin offsets and the repeat modes map the coordinates). A pixel outside
 *     a NONE-repeat image is 0x00000000.
 *  2. The destination pixel is read in its own format (an X8R8G8B8 alpha is 0xFF,
 *     an A8 colour is 0, an A1 pixel is 0x00 or 0xFF).
 *  3. combine() computes the four channels with pixman's integer macros. Its
 *     switch is written operator by operator, so it does not share code with the
 *     table of factors used by the tests.
 *  4. The result is written in the destination format. An A1 destination keeps
 *     bit (x & 7) of byte (x >> 3), set when the result alpha is >= 0x80.
 *
 * The clip list is applied per rectangle: the operation rectangle is clipped by the
 * image bounds, then each clip rectangle is intersected with it.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterComposite.h"

namespace {

// Channel c of a 0xAARRGGBB value: 0 = blue, 1 = green, 2 = red, 3 = alpha.
inline uint32 channelOf(uint32 v, uint32 c)
{
    return (v >> (8 * c)) & 0xFF;
}

// Map a coordinate of an image of 'size' pixels. Returns false for a transparent
// pixel (NONE outside the image).
bool mapCoordinate(int64 v, uint32 size, RasterCompRepeat repeat, uint32& out)
{
    int64 n = size;
    if (n == 0)
        return false;
    switch (repeat)
    {
    case RASTER_COMP_REPEAT_NONE:
        if ((v < 0) || (v >= n))
            return false;
        out = (uint32)v;
        return true;
    case RASTER_COMP_REPEAT_NORMAL:
        v %= n;
        if (v < 0)
            v += n;
        out = (uint32)v;
        return true;
    case RASTER_COMP_REPEAT_PAD:
        if (v < 0)
            v = 0;
        if (v >= n)
            v = n - 1;
        out = (uint32)v;
        return true;
    case RASTER_COMP_REPEAT_REFLECT:
        {
            int64 period = 2 * n;
            v %= period;
            if (v < 0)
                v += period;
            if (v >= n)
                v = period - 1 - v;
            out = (uint32)v;
            return true;
        }
    }
    return false;
}

// The 0xAARRGGBB value of pixel (x, y) of a buffer image. The coordinates are inside.
uint32 readImage(const cRasterCompImage& img, uint32 x, uint32 y)
{
    const uint8* row = img.getBits() + (int64)y * img.getStride();
    switch (img.getFormat())
    {
    case RASTER_COMP_A8R8G8B8:
        {
            const uint8* p = row + 4 * (int64)x;
            return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24);
        }
    case RASTER_COMP_X8R8G8B8:
        {
            const uint8* p = row + 4 * (int64)x;
            return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | 0xFF000000u;
        }
    case RASTER_COMP_A8:
        return (uint32)row[x] << 24;
    case RASTER_COMP_A1:
        return ((row[x >> 3] >> (x & 7)) & 1) ? 0xFF000000u : 0;
    }
    return 0;
}

// The value of a source or mask pixel at image coordinates (x, y), repeat applied.
uint32 fetch(const cRasterCompImage& img, int64 x, int64 y)
{
    if (img.isSolid())
        return img.getSolid();
    uint32 ix = 0;
    uint32 iy = 0;
    if (!mapCoordinate(x, img.getWidth(), img.getRepeat(), ix))
        return 0;
    if (!mapCoordinate(y, img.getHeight(), img.getRepeat(), iy))
        return 0;
    return readImage(img, ix, iy);
}

// Store the 0xAARRGGBB value 'v' at pixel (x, y) of a buffer destination.
void writePixel(cRasterCompImage& dst, uint32 x, uint32 y, uint32 v)
{
    uint8* row = dst.getBits() + (int64)y * dst.getStride();
    switch (dst.getFormat())
    {
    case RASTER_COMP_A8R8G8B8:
        {
            uint8* p = row + 4 * (int64)x;
            p[0] = (uint8)v;
            p[1] = (uint8)(v >> 8);
            p[2] = (uint8)(v >> 16);
            p[3] = (uint8)(v >> 24);
        }
        break;
    case RASTER_COMP_X8R8G8B8:
        {
            // The unused top byte is preserved.
            uint8* p = row + 4 * (int64)x;
            p[0] = (uint8)v;
            p[1] = (uint8)(v >> 8);
            p[2] = (uint8)(v >> 16);
        }
        break;
    case RASTER_COMP_A8:
        row[x] = (uint8)(v >> 24);
        break;
    case RASTER_COMP_A1:
        {
            uint8 bit = (uint8)(1u << (x & 7));
            if ((v >> 24) >= 0x80)
                row[x >> 3] |= bit;
            else
                row[x >> 3] &= (uint8)~bit;
        }
        break;
    }
}

// One channel of the operator. sp = masked source channel, sa = masked source
// alpha of this channel, dc = destination channel, da = destination alpha.
uint32 combineChannel(RasterPictOp op, uint32 sp, uint32 sa, uint32 dc, uint32 da)
{
    switch (op)
    {
    case RASTER_PICT_CLEAR:
        return 0;
    case RASTER_PICT_SRC:
        return sp;
    case RASTER_PICT_DST:
        return dc;
    case RASTER_PICT_OVER:
        return rasterAddUn8(sp, rasterMulUn8(dc, 255 - sa));
    case RASTER_PICT_OVER_REVERSE:
        return rasterAddUn8(rasterMulUn8(sp, 255 - da), dc);
    case RASTER_PICT_IN:
        return rasterMulUn8(sp, da);
    case RASTER_PICT_IN_REVERSE:
        return rasterMulUn8(dc, sa);
    case RASTER_PICT_OUT:
        return rasterMulUn8(sp, 255 - da);
    case RASTER_PICT_OUT_REVERSE:
        return rasterMulUn8(dc, 255 - sa);
    case RASTER_PICT_ATOP:
        return rasterAddUn8(rasterMulUn8(sp, da), rasterMulUn8(dc, 255 - sa));
    case RASTER_PICT_ATOP_REVERSE:
        return rasterAddUn8(rasterMulUn8(sp, 255 - da), rasterMulUn8(dc, sa));
    case RASTER_PICT_XOR:
        return rasterAddUn8(rasterMulUn8(sp, 255 - da), rasterMulUn8(dc, 255 - sa));
    case RASTER_PICT_ADD:
        return rasterAddUn8(sp, dc);
    case RASTER_PICT_SATURATE:
        {
            uint32 free = 255 - da;
            uint32 scaled = sp;
            if (sa > free)
                scaled = rasterMulUn8(sp, rasterDivUn8(free, sa));
            return rasterAddUn8(scaled, dc);
        }
    }
    return 0;
}

// The whole pixel: masks, then the four channels. 'mask' is the mask pixel (only
// read when hasMask). perChannel selects a component-alpha mask.
uint32 combine(RasterPictOp op, uint32 s, uint32 d, bool hasMask, uint32 mask, bool perChannel)
{
    uint32 sa0 = channelOf(s, 3);
    uint32 da = channelOf(d, 3);
    uint32 result = 0;
    for (uint32 c = 0; c < 4; c++)
    {
        uint32 mc = 255;
        if (hasMask)
            mc = perChannel ? channelOf(mask, c) : channelOf(mask, 3);
        uint32 sp = rasterMulUn8(channelOf(s, c), mc);
        uint32 sa = rasterMulUn8(sa0, mc);
        uint32 dc = channelOf(d, c);
        result |= combineChannel(op, sp, sa, dc, da) << (8 * c);
    }
    return result;
}

} // namespace

////////////////////////////////////////////////////////////////////////////
// cRasterCompImage

cRasterCompImage::cRasterCompImage() :
    m_solid(false),
    m_componentAlpha(false),
    m_hasClip(false),
    m_bits(NULL),
    m_width(0),
    m_height(0),
    m_stride(0),
    m_solidValue(0),
    m_format(RASTER_COMP_A8R8G8B8),
    m_repeat(RASTER_COMP_REPEAT_NONE)
{
}

cRasterCompImage cRasterCompImage::makeSolid(uint32 argb)
{
    cRasterCompImage img;
    img.m_solid = true;
    img.m_solidValue = argb;
    img.m_repeat = RASTER_COMP_REPEAT_NORMAL;
    return img;
}

cRasterCompImage cRasterCompImage::makeImage(uint8* bits,
                                             uint32 width,
                                             uint32 height,
                                             int32 stride,
                                             RasterCompFormat format,
                                             RasterCompRepeat repeat)
{
    if (((format != RASTER_COMP_A8R8G8B8) && (format != RASTER_COMP_X8R8G8B8) &&
         (format != RASTER_COMP_A8) && (format != RASTER_COMP_A1)) ||
        ((repeat != RASTER_COMP_REPEAT_NONE) && (repeat != RASTER_COMP_REPEAT_NORMAL) &&
         (repeat != RASTER_COMP_REPEAT_PAD) && (repeat != RASTER_COMP_REPEAT_REFLECT)))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    if ((width != 0) && (height != 0) && (bits == NULL))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if ((height > 1) && (stride == 0))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    cRasterCompImage img;
    img.m_bits = bits;
    img.m_width = width;
    img.m_height = height;
    img.m_stride = stride;
    img.m_format = format;
    img.m_repeat = repeat;
    return img;
}

cRasterCompImage cRasterCompImage::fromSurface(cRasterSurface& surface)
{
    const cRasterFormat& f = surface.getFormat();
    if ((f.bitsPerPixel != 32) || (f.redMask != 0x00FF0000) ||
        (f.greenMask != 0x0000FF00) || (f.blueMask != 0x000000FF))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    RasterCompFormat format = RASTER_COMP_A8R8G8B8;
    if (f.alphaMask == 0)
        format = RASTER_COMP_X8R8G8B8;
    else if (f.alphaMask != 0xFF000000)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    // Row 0 is the first row in memory for a top-down surface, the last one for a
    // bottom-up surface, where the stride is negative.
    uint32 pitch = surface.getBytesPerLine();
    int32 stride = surface.isBottomUp() ? -(int32)pitch : (int32)pitch;
    uint8* bits = NULL;
    if ((surface.getWidth() != 0) && (surface.getHeight() != 0))
        bits = surface.rowPtr(0);

    cRasterCompImage img = makeImage(bits, surface.getWidth(), surface.getHeight(),
                                     stride, format, RASTER_COMP_REPEAT_NONE);
    if (surface.hasClip())
    {
        uint32 count = surface.getClipCount();
        cArray<cRasterRect> rects;
        rects.changeSize(count);
        for (uint32 i = 0; i < count; i++)
            rects[i] = surface.getClipRect(i);
        img.setClip(rects.getBuffer(), count);
    }
    return img;
}

void cRasterCompImage::setClip(const cRasterRect* rects, uint32 count)
{
    m_clip.changeSize(count);
    for (uint32 i = 0; i < count; i++)
        m_clip[i] = rects[i];
    m_hasClip = true;
}

void cRasterCompImage::clearClip()
{
    m_clip.changeSize(0);
    m_hasClip = false;
}

////////////////////////////////////////////////////////////////////////////
// Compositing

uint32 rasterCompositePixel(RasterPictOp op, uint32 s, bool hasMask, uint32 m,
                            bool maskPerChannel, uint32 d)
{
    return combine(op, s, d, hasMask, m, maskPerChannel);
}

void rasterComposite(RasterPictOp op,
                     const cRasterCompImage& src, int32 srcX, int32 srcY,
                     const cRasterCompImage* mask, int32 maskX, int32 maskY,
                     cRasterCompImage& dst, int32 dstX, int32 dstY,
                     uint32 width, uint32 height)
{
    if (((uint32)op >= RASTER_PICT_OP_COUNT) || dst.isSolid())
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    const bool hasMask = (mask != NULL);
    const bool perChannel = hasMask && mask->isComponentAlpha() &&
                            (mask->getFormat() == RASTER_COMP_A8R8G8B8);

    // The operation rectangle, limited to the destination bounds.
    cRasterRect area(dstX, dstY, dstX + (int32)width, dstY + (int32)height);
    if (!area.intersect(cRasterRect(0, 0, (int32)dst.getWidth(), (int32)dst.getHeight())))
        return;

    // The pieces to composite: the clip rectangles intersected with the operation,
    // or the operation itself when there is no clip.
    cArray<cRasterRect> pieces;
    if (dst.hasClip())
    {
        const cArray<cRasterRect>& clip = dst.getClip();
        for (uint32 i = 0; i < clip.getSize(); i++)
        {
            cRasterRect piece = clip[i];
            if (piece.intersect(area))
                pieces.append(piece);
        }
    }
    else
    {
        pieces.append(area);
    }

    for (uint32 k = 0; k < pieces.getSize(); k++)
    {
        const cRasterRect part = pieces[k];
        for (int32 y = part.top; y < part.bottom; y++)
        {
            for (int32 x = part.left; x < part.right; x++)
            {
                int64 sx = (int64)x - dstX + srcX;
                int64 sy = (int64)y - dstY + srcY;
                uint32 s = fetch(src, sx, sy);
                uint32 m = 0;
                if (hasMask)
                {
                    int64 mx = (int64)x - dstX + maskX;
                    int64 my = (int64)y - dstY + maskY;
                    m = fetch(*mask, mx, my);
                }
                uint32 d = readImage(dst, (uint32)x, (uint32)y);
                writePixel(dst, (uint32)x, (uint32)y,
                           combine(op, s, d, hasMask, m, perChannel));
            }
        }
    }
}
