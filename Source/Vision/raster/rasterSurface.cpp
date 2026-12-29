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
 * rasterSurface.cpp
 *
 * Implementation of cRasterSurface: creation and attachment of the
 * pixel memory, the palette, the RGB conversion, raw pixel access, the clip
 * list, the dirty rectangle and createConverted(). The drawing functions are in
 * rasterDraw.cpp.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterInternal.h"

// The largest number of bytes of a surface (the same limit as cImage)
static const uint64 RASTER_MAX_BYTES = 0x7FFFFFFF;

// Black, the default of every palette entry that is not given
static color makeBlack()
{
    color c;
    c.red = c.green = c.blue = c.alpha = 0;
    return c;
}

// The default palette of a palette format (same as cImage::createNewImage)
static void setDefaultPalette(cSArray<color>& palette, const cRasterFormat& format)
{
    if (!format.isPalette())
    {
        palette.changeSize(0, false);
        return;
    }
    uint32 entries = format.paletteSize();
    palette.changeSize(entries, false);
    color* p = palette.getBuffer();
    for (uint32 i = 0; i < entries; i++)
    {
        channelFormat gray = (channelFormat)((i * 255) / (entries - 1));
        p[i].red   = gray;
        p[i].green = gray;
        p[i].blue  = gray;
        p[i].alpha = 0;
    }
}

// The channel of 'value' under 'mask' widened to 8 bits the way Windows GDI
// does it: the high bits are replicated into the low bits, so 5 bits give
// (v << 3) | (v >> 2) and 6 bits give (v << 2) | (v >> 4); a channel wider
// than 8 bits keeps its top 8 bits.
static channelFormat channelToByte(uint32 value, uint32 mask)
{
    uint32 bits = rasterMaskBits(mask);
    if (bits == 0)
        return 0;
    uint32 channel = (value & mask) >> rasterMaskShift(mask);
    if (bits >= 8)
        return (channelFormat)(channel >> (bits - 8));
    uint32 result = 0;
    for (int32 pos = 8; pos > 0; pos -= (int32)bits)
    {
        int32 shift = pos - (int32)bits;
        result |= (shift >= 0) ? (channel << shift) : (channel >> -shift);
    }
    return (channelFormat)(result & 0xFF);
}

// The packed bits of an 8 bit channel in the width of 'mask' (the top bits are
// kept, i.e. truncation, as GDI does; a mask wider than 8 bits replicates)
static uint32 byteToChannel(channelFormat channel, uint32 mask)
{
    uint32 bits = rasterMaskBits(mask);
    if (bits == 0)
        return 0;
    uint32 scaled = 0;
    if (bits <= 8)
    {
        scaled = (uint32)channel >> (8 - bits);
    } else
    {
        for (int32 pos = (int32)bits; pos > 0; pos -= 8)
        {
            int32 shift = pos - 8;
            scaled |= (shift >= 0) ? ((uint32)channel << shift)
                                   : ((uint32)channel >> -shift);
        }
    }
    return (scaled << rasterMaskShift(mask)) & mask;
}

// The raw format of a cImage (throws for the depths and compression that
// a surface cannot represent)
static cRasterFormat formatOfImage(const cImage& image)
{
    if (image.imageCompression != cImageSpec::ImageCompressionNone)
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    uint8 bpp = image.imageBitsPerPixel;
    cRasterFormat format;
    switch (bpp)
    {
    case 1:
    case 4:
    case 8:
        return cRasterFormat::makePalette(bpp);
    case 16:
    case 24:
    case 32:
        if ((image.palRedMask | image.palGreenMask |
             image.palBlueMask | image.palAlphaMask) == 0)
        {
            // The defaults: RGB565, BGR and BGRX
            if (bpp == 16) return cRasterFormat::makeRgb565();
            if (bpp == 24) return cRasterFormat::makeBgr24();
            return cRasterFormat::makeBgrx32();
        }
        format = cRasterFormat::makeMasks(bpp, image.palRedMask,
                                          image.palGreenMask,
                                          image.palBlueMask,
                                          image.palAlphaMask);
        break;
    default:
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    if (!format.isValid())
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    return format;
}

// Copy the palette of a cImage into a palette surface (the missing entries
// stay black)
static void copyImagePalette(cRasterSurface& surface, const cImage& image)
{
    if (!surface.getFormat().isPalette())
        return;
    uint32 count = image.imagePalette.getSize();
    if (count > surface.getPaletteSize())
        count = surface.getPaletteSize();
    if (count > 0)
        surface.setPalette(image.imagePalette.getBuffer(), count);
}

cRasterSurface::cRasterSurface() :
    m_format(),
    m_width(0),
    m_height(0),
    m_bits(NULL),
    m_bytesPerLine(0),
    m_bufferSize(0),
    m_bottomUp(false),
    m_owned(false),
    m_storage(),
    m_palette(),
    m_hasClip(false),
    m_clip(),
    m_dirty()
{
}

cRasterSurface::~cRasterSurface()
{
    // The owned buffer is freed by m_storage; an external one is not touched.
}

void cRasterSurface::createOwned(uint32 width,
                                 uint32 height,
                                 const cRasterFormat& format,
                                 bool bottomUp,
                                 uint32 alignBytes)
{
    if (!format.isValid())
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if ((alignBytes == 0) || (alignBytes & (alignBytes - 1)))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    uint32 bytesPerLine = rasterBytesPerLine(width, format.bitsPerPixel, alignBytes);
    if ((width > 0) && (bytesPerLine == 0))
        XSTL_THROW(cException, EXCEPTION_OUT_OF_MEM);
    uint64 total = (uint64)bytesPerLine * height;
    if (total > RASTER_MAX_BYTES)
        XSTL_THROW(cException, EXCEPTION_OUT_OF_MEM);

    detach();

    m_format       = format;
    m_width        = width;
    m_height       = height;
    m_bottomUp     = bottomUp;
    m_bytesPerLine = bytesPerLine;
    m_bufferSize   = (uint32)total;
    m_owned        = true;

    if (total > 0)
    {
        m_storage.changeSize((uint32)total, false);
        m_bits = m_storage.getBuffer();
        for (uint64 i = 0; i < total; i++)
            m_bits[i] = 0;
    } else
    {
        m_storage.changeSize(0, false);
        m_bits = NULL;
    }
    setDefaultPalette(m_palette, format);
}

void cRasterSurface::attachExternal(uint8* bits,
                                    uint32 width,
                                    uint32 height,
                                    const cRasterFormat& format,
                                    uint32 bytesPerLine,
                                    bool bottomUp)
{
    if (!format.isValid())
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    bool empty = (width == 0) || (height == 0);
    if (!empty)
    {
        if (bits == NULL)
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
        if (bytesPerLine < rasterBytesPerLine(width, format.bitsPerPixel, 1))
            XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
        if ((uint64)bytesPerLine * height > RASTER_MAX_BYTES)
            XSTL_THROW(cException, EXCEPTION_OUT_OF_MEM);
    }

    detach();

    m_format       = format;
    m_width        = width;
    m_height       = height;
    m_bottomUp     = bottomUp;
    m_bits         = bits;
    if (empty)
        m_bits = NULL;
    m_bytesPerLine = bytesPerLine;
    m_bufferSize   = empty ? 0 : (uint32)((uint64)bytesPerLine * height);
    m_owned        = false;
    setDefaultPalette(m_palette, format);
}

void cRasterSurface::attachImage(cImage& image)
{
    cRasterFormat format = formatOfImage(image);
    attachExternal(image.imageBits.getBuffer(),
                   image.imageWidth,
                   image.imageHeight,
                   format,
                   image.imageBytePerLine,
                   image.imageDirection);
    copyImagePalette(*this, image);
}

void cRasterSurface::createFromImage(const cImage& image)
{
    cRasterFormat format = formatOfImage(image);
    uint32 width  = image.imageWidth;
    uint32 height = image.imageHeight;
    createOwned(width, height, format, image.imageDirection, 4);

    uint32 bytes = rasterBytesPerLine(width, format.bitsPerPixel, 1);
    for (uint32 y = 0; y < height; y++)
    {
        cOS::memcpy(rowPtr(y), image.getLine(y), bytes);
    }
    copyImagePalette(*this, image);
}

void cRasterSurface::toImage(cImage& image) const
{
    if (!m_format.isValid())
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    image.createNewImage(m_width, m_height, m_format.bitsPerPixel, 4, true);
    image.imageDirection = m_bottomUp;

    if (m_format.isPalette())
    {
        image.imagePalette.changeSize(m_palette.getSize(), false);
        color* entries = image.imagePalette.getBuffer();
        for (uint32 i = 0; i < m_palette.getSize(); i++)
            entries[i] = m_palette[i];
    } else
    {
        image.imagePalette.changeSize(0, false);
    }
    image.palRedMask        = m_format.redMask;
    image.palRedShrCount    = (uint8)rasterMaskShift(m_format.redMask);
    image.palGreenMask      = m_format.greenMask;
    image.palGreenShrCount  = (uint8)rasterMaskShift(m_format.greenMask);
    image.palBlueMask       = m_format.blueMask;
    image.palBlueShrCount   = (uint8)rasterMaskShift(m_format.blueMask);
    image.palAlphaMask      = m_format.alphaMask;
    image.palAlphaShrCount  = (uint8)rasterMaskShift(m_format.alphaMask);

    uint32 bytes = rasterBytesPerLine(m_width, m_format.bitsPerPixel, 1);
    for (uint32 y = 0; y < m_height; y++)
    {
        cOS::memcpy(image.getLine(y), rowPtr(y), bytes);
    }
}

void cRasterSurface::detach()
{
    m_storage.changeSize(0, false);
    m_bits         = NULL;
    m_width        = 0;
    m_height       = 0;
    m_bytesPerLine = 0;
    m_bufferSize   = 0;
    m_bottomUp     = false;
    m_owned        = false;
    m_format       = cRasterFormat();
    m_palette.changeSize(0, false);
    m_hasClip      = false;
    m_clip.changeSize(0);
    m_dirty        = cRasterRect();
}

void cRasterSurface::createConverted(cRasterSurface& dst,
                                     const cRasterSurface& src,
                                     const cRasterFormat& format,
                                     const color* palette,
                                     uint32 paletteCount,
                                     bool bottomUp)
{
    if (&dst == &src)
        XSTL_THROW(cException, EXCEPTION_VIOLATION);

    dst.createOwned(src.getWidth(), src.getHeight(), format, bottomUp, 4);
    if (format.isPalette() && (palette != NULL) && (paletteCount > 0))
        dst.setPalette(palette, paletteCount);

    for (uint32 y = 0; y < src.getHeight(); y++)
    {
        for (uint32 x = 0; x < src.getWidth(); x++)
        {
            pixelFormat value = 0;
            src.peekPixel((int32)x, (int32)y, value);
            dst.pokePixel((int32)x, (int32)y, rasterConvertPixel(src, value, dst));
        }
    }
}

uint8* cRasterSurface::rowPtr(uint32 y)
{
    if ((y >= m_height) || (m_bits == NULL))
        return NULL;
    uint32 row = m_bottomUp ? (m_height - 1 - y) : y;
    return m_bits + (uint64)row * m_bytesPerLine;
}

const uint8* cRasterSurface::rowPtr(uint32 y) const
{
    if ((y >= m_height) || (m_bits == NULL))
        return NULL;
    uint32 row = m_bottomUp ? (m_height - 1 - y) : y;
    return m_bits + (uint64)row * m_bytesPerLine;
}

void cRasterSurface::setPalette(const color* entries, uint32 count)
{
    if (!m_format.isPalette())
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if (count > m_palette.getSize())
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    if ((count > 0) && (entries == NULL))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    for (uint32 i = 0; i < m_palette.getSize(); i++)
    {
        m_palette[i] = (i < count) ? entries[i] : makeBlack();
    }
}

void cRasterSurface::getPaletteEntry(uint32 index, color& entry) const
{
    if (!m_format.isPalette() || (index >= m_palette.getSize()))
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    entry = m_palette[index];
    entry.alpha = 0;
}

pixelFormat cRasterSurface::pixelFromRGB(channelFormat red,
                                         channelFormat green,
                                         channelFormat blue,
                                         channelFormat alpha) const
{
    if (!m_format.isValid())
        return 0;

    if (m_format.isPalette())
    {
        uint32 best = 0;
        uint64 bestDistance = 0;
        for (uint32 i = 0; i < m_palette.getSize(); i++)
        {
            int dr = (int)red   - (int)m_palette[i].red;
            int dg = (int)green - (int)m_palette[i].green;
            int db = (int)blue  - (int)m_palette[i].blue;
            uint64 distance = (uint64)(dr * dr + dg * dg + db * db);
            if ((i == 0) || (distance < bestDistance))
            {
                best = i;
                bestDistance = distance;
            }
        }
        return (pixelFormat)best;
    }

    pixelFormat value = byteToChannel(red,   m_format.redMask) |
                        byteToChannel(green, m_format.greenMask) |
                        byteToChannel(blue,  m_format.blueMask);
    if (m_format.alphaMask != 0)
        value |= byteToChannel(alpha, m_format.alphaMask);
    return value;
}

void cRasterSurface::rgbFromPixel(pixelFormat pixel, color& rgba) const
{
    rgba.red = rgba.green = rgba.blue = rgba.alpha = 0;
    if (!m_format.isValid())
        return;

    if (m_format.isPalette())
    {
        if (pixel < m_palette.getSize())
            rgba = m_palette[pixel];
        return;
    }

    rgba.red   = channelToByte(pixel, m_format.redMask);
    rgba.green = channelToByte(pixel, m_format.greenMask);
    rgba.blue  = channelToByte(pixel, m_format.blueMask);
    rgba.alpha = (m_format.alphaMask != 0) ? channelToByte(pixel, m_format.alphaMask) : 0;
}

// True if (x, y) is a pixel of the surface
static bool insideSurface(const cRasterSurface& s, int32 x, int32 y)
{
    return (x >= 0) && (y >= 0) &&
           ((uint32)x < s.getWidth()) && ((uint32)y < s.getHeight());
}

bool cRasterSurface::peekPixel(int32 x, int32 y, pixelFormat& pixel) const
{
    if (!insideSurface(*this, x, y))
        return false;
    pixel = rasterGetRaw(rowPtr((uint32)y), (uint32)x, m_format);
    return true;
}

bool cRasterSurface::pokePixel(int32 x, int32 y, pixelFormat pixel)
{
    if (!insideSurface(*this, x, y))
        return false;
    rasterSetRaw(rowPtr((uint32)y), (uint32)x, m_format, pixel & m_format.pixelMask());
    markDirty(cRasterRect(x, y, x + 1, y + 1));
    return true;
}

bool cRasterSurface::readSpan(int32 x, int32 y, uint32 count, pixelFormat* out) const
{
    if (!insideSurface(*this, x, y) || (x < 0) ||
        ((uint64)(uint32)x + count > m_width))
        return false;
    const uint8* row = rowPtr((uint32)y);
    for (uint32 i = 0; i < count; i++)
    {
        out[i] = rasterGetRaw(row, (uint32)x + i, m_format);
    }
    return true;
}

void cRasterSurface::fillAll(pixelFormat pixel)
{
    if ((m_width == 0) || (m_height == 0))
        return;
    pixel &= m_format.pixelMask();
    uint32 bpp = m_format.bitsPerPixel;
    for (uint32 y = 0; y < m_height; y++)
    {
        uint8* row = rowPtr(y);
        if (bpp >= 8)
        {
            rasterFillPixels(row, 0, m_width, pixel, bpp);
            continue;
        }
        for (uint32 x = 0; x < m_width; x++)
        {
            rasterSetRaw(row, x, m_format, pixel);
        }
    }
    markDirty(getBounds());
}

void cRasterSurface::setClipRects(const cRasterRect* rects, uint32 count)
{
    if ((count > 0) && (rects == NULL))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    m_clip.changeSize(0);
    m_hasClip = true;
    cRasterRect bounds = getBounds();
    for (uint32 i = 0; i < count; i++)
    {
        cRasterRect r = rects[i];
        if (r.intersect(bounds))
            m_clip.append(r);
    }

#ifdef DEBUG
    // The clip rectangles must not overlap (an overlap applies a ROP twice)
    for (uint32 i = 0; i < m_clip.getSize(); i++)
    {
        for (uint32 j = i + 1; j < m_clip.getSize(); j++)
        {
            const cRasterRect& a = m_clip[i];
            const cRasterRect& b = m_clip[j];
            bool overlap = (a.left < b.right) && (b.left < a.right) &&
                           (a.top < b.bottom) && (b.top < a.bottom);
            ASSERT(!overlap);
        }
    }
#endif
}

void cRasterSurface::clearClip()
{
    m_hasClip = false;
    m_clip.changeSize(0);
}

const cRasterRect& cRasterSurface::getClipRect(uint32 index) const
{
    if (index >= m_clip.getSize())
        XSTL_THROW(cException, EXCEPTION_OUT_OF_RANGE);
    return m_clip[index];
}

cRasterRect cRasterSurface::getClipBounds() const
{
    if (!m_hasClip)
        return getBounds();
    cRasterRect box;
    for (uint32 i = 0; i < m_clip.getSize(); i++)
    {
        box.unite(m_clip[i]);
    }
    return box;
}

void cRasterSurface::markDirty(const cRasterRect& rect)
{
    cRasterRect r = rect;
    if (r.intersect(getBounds()))
        m_dirty.unite(r);
}
