/*
 * Copyright (c) 2000-2007, Elad Raz. All rights reserved.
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
 * image.cpp
 *
 * Implementation of the image class (cImage), its iterator and its pixel.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/image.h"

// The largest number of bytes an image buffer may use
static const uint64 IMAGE_MAX_BYTES = 0x7FFFFFFF;

/*
 * Return the number of set bits in 'value'.
 */
static uint32 countBits(uint32 value)
{
    uint32 count = 0;
    while (value != 0)
    {
        count += value & 1;
        value >>= 1;
    }
    return count;
}

/*
 * Read the packed value of a pixel. 'p' points to the byte which contains the
 * first bit of the pixel, 'bit' is the position of that bit (0 is the MSB).
 */
static pixelFormat readPixel(const uint8* p, uint32 bit, uint32 bitsPerPixel)
{
    switch (bitsPerPixel)
    {
    case 1:
    case 2:
    case 4:
        return (pixelFormat)((p[0] >> (8 - bit - bitsPerPixel)) &
                             ((1u << bitsPerPixel) - 1));
    case 8:
        return p[0];
    case 16:
        return (pixelFormat)p[0] | ((pixelFormat)p[1] << 8);
    case 24:
        return (pixelFormat)p[0] | ((pixelFormat)p[1] << 8) |
               ((pixelFormat)p[2] << 16);
    case 32:
        return (pixelFormat)p[0] | ((pixelFormat)p[1] << 8) |
               ((pixelFormat)p[2] << 16) | ((pixelFormat)p[3] << 24);
    default:
        TRACE(TRACE_VERY_HIGH, XSTL_STRING("cImage - bit depth is not supported!"));
        CHECK_FAIL();
    }
    return 0;
}

/*
 * Write the packed value of a pixel. The arguments are the same as readPixel.
 * Bits of the image which are not part of the pixel are preserved.
 */
static void writePixel(uint8* p, uint32 bit, uint32 bitsPerPixel,
                       pixelFormat value)
{
    switch (bitsPerPixel)
    {
    case 1:
    case 2:
    case 4:
        {
            uint32 mask  = (1u << bitsPerPixel) - 1;
            uint32 shift = 8 - bit - bitsPerPixel;
            p[0] = (uint8)((p[0] & ~(mask << shift)) | ((value & mask) << shift));
        }
        break;
    case 8:
        p[0] = (uint8)value;
        break;
    case 16:
    case 24:
    case 32:
        {
            uint32 bytes = bitsPerPixel / 8;
            for (uint32 i = 0; i < bytes; i++)
            {
                p[i] = (uint8)(value >> (8 * i));
            }
        }
        break;
    default:
        TRACE(TRACE_VERY_HIGH, XSTL_STRING("cImage - bit depth is not supported!"));
        CHECK_FAIL();
    }
}

/*
 * Extract a color channel from a packed true-color pixel and scale it to the
 * range 0..255 (for example 5 bits of red are scaled by 255/31).
 */
static channelFormat extractChannel(pixelFormat value, uint32 mask, uint8 shr)
{
    uint32 bits = countBits(mask >> shr);
    if (bits == 0)
    {
        return 0;
    }
    uint64 maxValue = ((uint64)1 << bits) - 1;
    uint64 channel  = ((uint64)(value & mask)) >> shr;
    return (channelFormat)((channel * 255 + maxValue / 2) / maxValue);
}

/*
 * Inverse of extractChannel: scale a 0..255 channel to the bits selected by
 * 'mask' and return them at their position inside the pixel.
 */
static pixelFormat packChannel(channelFormat channel, uint32 mask, uint8 shr)
{
    uint32 bits = countBits(mask >> shr);
    if (bits == 0)
    {
        return 0;
    }
    uint64 maxValue = ((uint64)1 << bits) - 1;
    uint64 scaled   = ((uint64)channel * maxValue + 127) / 255;
    return (pixelFormat)((scaled << shr) & mask);
}

/*
 * Return the index of the palette entry nearest to 'rgba', by the squared
 * distance of the red, green and blue channels. The first entry wins a tie.
 */
static pixelFormat findNearestPaletteEntry(const cSArray<color>& palette,
                                           const color& rgba)
{
    CHECK(palette.getSize() > 0);
    const color* entries = palette.getBuffer();
    uint32 best = 0;
    uint64 bestDistance = 0;
    for (uint32 i = 0; i < palette.getSize(); i++)
    {
        int dr = (int)rgba.red   - (int)entries[i].red;
        int dg = (int)rgba.green - (int)entries[i].green;
        int db = (int)rgba.blue  - (int)entries[i].blue;
        uint64 distance = (uint64)(dr * dr + dg * dg + db * db);
        if ((i == 0) || (distance < bestDistance))
        {
            best = i;
            bestDistance = distance;
        }
    }
    return (pixelFormat)best;
}

cImage::cImage()
{
    imageWidth        = 0;
    imageHeight       = 0;
    imageDepth        = 0;
    imageBitsPerPixel = 0;
    imageCompression  = GwsImageSpec::ImageCompressionNone;
    imageBytePerLine  = 0;
    imageDirection    = false;
    palRedMask        = 0;   palRedShrCount   = 0;
    palGreenMask      = 0;   palGreenShrCount = 0;
    palBlueMask       = 0;   palBlueShrCount  = 0;
    palAlphaMask      = 0;   palAlphaShrCount = 0;
}

uint8* cImage::getLine(uint32 y)
{
    CHECK(y < imageHeight);
    uint32 row = imageDirection ? (imageHeight - 1 - y) : y;
    return imageBits.getBuffer() + (uint64)row * imageBytePerLine;
}

const uint8* cImage::getLine(uint32 y) const
{
    CHECK(y < imageHeight);
    uint32 row = imageDirection ? (imageHeight - 1 - y) : y;
    return imageBits.getBuffer() + (uint64)row * imageBytePerLine;
}

pixelFormat cImage::getPixel(uint32 x, uint32 y) const
{
    CHECK(this->imageCompression == GwsImageSpec::ImageCompressionNone);
    CHECK(x < imageWidth);
    CHECK(y < imageHeight);

    uint64 bitOffset = (uint64)x * imageBitsPerPixel;
    return readPixel(getLine(y) + bitOffset / 8,
                     (uint32)(bitOffset % 8),
                     imageBitsPerPixel);
}

void cImage::getPixel(uint32 x, uint32 y, color& rgba) const
{
    translatePixel(getPixel(x, y), rgba);
}

void cImage::translatePixel(pixelFormat value, color& rgba) const
{
    switch (imageBitsPerPixel)
    {
    case 1:
    case 2:
    case 4:
    case 8:
        CHECK(value < imagePalette.getSize());
        rgba = imagePalette[value];
        break;
    case 16:
    case 24:
    case 32:
        rgba.alpha = extractChannel(value, palAlphaMask, palAlphaShrCount);
        rgba.blue  = extractChannel(value, palBlueMask,  palBlueShrCount);
        rgba.green = extractChannel(value, palGreenMask, palGreenShrCount);
        rgba.red   = extractChannel(value, palRedMask,   palRedShrCount);
        break;
    default:
        TRACE(TRACE_VERY_HIGH, XSTL_STRING("cImage::translatePixel invalid pixel value!"));
        CHECK_FAIL();
    }
}

void cImage::putPixel(uint32 x, uint32 y, pixelFormat value)
{
    CHECK(this->imageCompression == GwsImageSpec::ImageCompressionNone);
    CHECK(x < imageWidth);
    CHECK(y < imageHeight);

    uint64 bitOffset = (uint64)x * imageBitsPerPixel;
    writePixel(getLine(y) + bitOffset / 8,
               (uint32)(bitOffset % 8),
               imageBitsPerPixel,
               value);
}

void cImage::putPixel(uint32 x, uint32 y, const color& rgba)
{
    switch (imageBitsPerPixel)
    {
    case 1:
    case 2:
    case 4:
    case 8:
        putPixel(x, y, findNearestPaletteEntry(imagePalette, rgba));
        break;
    case 16:
    case 24:
    case 32:
        {
            pixelFormat value = packChannel(rgba.red,   palRedMask,   palRedShrCount) |
                                packChannel(rgba.green, palGreenMask, palGreenShrCount) |
                                packChannel(rgba.blue,  palBlueMask,  palBlueShrCount) |
                                packChannel(rgba.alpha, palAlphaMask, palAlphaShrCount);
            putPixel(x, y, value);
        }
        break;
    default:
        TRACE(TRACE_VERY_HIGH, XSTL_STRING("cImage::putPixel invalid bit depth!"));
        CHECK_FAIL();
    }
}

void cImage::resize(uint32 newWidth, uint32 newHeight)
{
    CHECK(imageCompression == GwsImageSpec::ImageCompressionNone);
    CHECK(imageBitsPerPixel != 0);
    CHECK((newWidth == 0) || (newHeight == 0) ||
          ((imageWidth > 0) && (imageHeight > 0)));

    // Build the new picture in a temporary image, then replace this one
    cImage temp;
    temp.createNewImage(newWidth, newHeight, imageBitsPerPixel, 4);
    temp.imageDirection = imageDirection;
    temp.imagePalette   = imagePalette;
    temp.palRedMask     = palRedMask;     temp.palRedShrCount   = palRedShrCount;
    temp.palGreenMask   = palGreenMask;   temp.palGreenShrCount = palGreenShrCount;
    temp.palBlueMask    = palBlueMask;    temp.palBlueShrCount  = palBlueShrCount;
    temp.palAlphaMask   = palAlphaMask;   temp.palAlphaShrCount = palAlphaShrCount;

    // Every destination pixel copies the source pixel at the scaled position
    for (uint32 y = 0; y < newHeight; y++)
    {
        uint32 srcY = (uint32)(((uint64)y * imageHeight) / newHeight);
        for (uint32 x = 0; x < newWidth; x++)
        {
            uint32 srcX = (uint32)(((uint64)x * imageWidth) / newWidth);
            temp.putPixel(x, y, getPixel(srcX, srcY));
        }
    }

    *this = temp;
}

cImage& cImage::operator = (const cImage& other)
{
    if (this != &other)
    {
        this->imageCompression  = other.imageCompression;
        this->imageWidth        = other.imageWidth;
        this->imageHeight       = other.imageHeight;
        this->imageDepth        = other.imageDepth;
        this->imageBitsPerPixel = other.imageBitsPerPixel;
        this->imageBytePerLine  = other.imageBytePerLine;
        this->imageDirection    = other.imageDirection;
        this->imageBits         = other.imageBits;
        this->imageExtraData    = other.imageExtraData;
        this->imagePalette      = other.imagePalette;
        this->palRedMask        = other.palRedMask;
        this->palRedShrCount    = other.palRedShrCount;
        this->palGreenMask      = other.palGreenMask;
        this->palGreenShrCount  = other.palGreenShrCount;
        this->palBlueMask       = other.palBlueMask;
        this->palBlueShrCount   = other.palBlueShrCount;
        this->palAlphaMask      = other.palAlphaMask;
        this->palAlphaShrCount  = other.palAlphaShrCount;
    }

    return *this;
}

void cImage::createNewImage(uint32 width, uint32 height, uint8 depth,
                            uint8 align /* = 1*/,
                            bool  initData /* = true*/)
{
    if ((depth != 1) && (depth != 2) && (depth != 4) && (depth != 8) &&
        (depth != 16) && (depth != 24) && (depth != 32))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    if (align == 0)
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }

    // Line size in bytes, rounded up to the alignment
    uint64 bytePerLine = (((uint64)width * depth + 7) / 8 + align - 1) / align * align;
    uint64 totalBytes  = bytePerLine * height;
    if ((bytePerLine > IMAGE_MAX_BYTES) || (totalBytes > IMAGE_MAX_BYTES))
    {
        XSTL_THROW(cException, EXCEPTION_OUT_OF_MEM);
    }

    this->imageWidth        = width;
    this->imageHeight       = height;
    this->imageDepth        = depth;
    this->imageBitsPerPixel = depth;
    this->imageCompression  = GwsImageSpec::ImageCompressionNone;
    this->imageBytePerLine  = (uint32)bytePerLine;

    // Assume normal direction. Only DIB pictures have this convention!
    this->imageDirection = false;
    this->imageExtraData.changeSize(0);

    // Change the bits only if we were asked to do so.
    if (initData)
    {
        this->imageBits.changeSize((uint32)totalBytes, false);
        uint8* bits = this->imageBits.getBuffer();
        for (uint64 i = 0; i < totalBytes; i++)
        {
            bits[i] = 0;
        }
    } else
    {
        this->imageBits.changeSize(0);
    }

    // Set the palette (1,2,4,8 bits) or the true-color masks (16,24,32 bits)
    this->palRedMask = 0;   this->palRedShrCount   = 0;
    this->palGreenMask = 0; this->palGreenShrCount = 0;
    this->palBlueMask = 0;  this->palBlueShrCount  = 0;
    this->palAlphaMask = 0; this->palAlphaShrCount = 0;
    switch (depth)
    {
    case 1:
    case 2:
    case 4:
    case 8:
        if (initData)
        {
            // Gray-scale palette
            uint32 entries = 1u << depth;
            this->imagePalette.changeSize(entries);
            color* palette = this->imagePalette.getBuffer();
            for (uint32 i = 0; i < entries; i++)
            {
                channelFormat gray = (channelFormat)((i * 255) / (entries - 1));
                palette[i].red   = gray;
                palette[i].green = gray;
                palette[i].blue  = gray;
                palette[i].alpha = 0;
            }
        } else
        {
            this->imagePalette.changeSize(0);
        }
        break;
    case 16:
        this->imagePalette.changeSize(0);
        this->palRedMask   = 0xF800;  this->palRedShrCount   = 11;
        this->palGreenMask = 0x07E0;  this->palGreenShrCount =  5;
        this->palBlueMask  = 0x001F;  this->palBlueShrCount  =  0;
        break;
    case 24:
        this->imagePalette.changeSize(0);
        this->palRedMask   = 0x00FF0000;  this->palRedShrCount   = 16;
        this->palGreenMask = 0x0000FF00;  this->palGreenShrCount =  8;
        this->palBlueMask  = 0x000000FF;  this->palBlueShrCount  =  0;
        break;
    case 32:
        this->imagePalette.changeSize(0);
        this->palAlphaMask = 0xFF000000;  this->palAlphaShrCount = 24;
        this->palRedMask   = 0x00FF0000;  this->palRedShrCount   = 16;
        this->palGreenMask = 0x0000FF00;  this->palGreenShrCount =  8;
        this->palBlueMask  = 0x000000FF;  this->palBlueShrCount  =  0;
        break;
    }
}

cImage::iterator cImage::begin()
{
    return cImage::iterator(this, 0, 0);
}

cImage::iterator cImage::end()
{
    return cImage::iterator(this, this->imageHeight, 0);
}

cImage::iterator cImage::at(uint32 x, uint32 y)
{
    CHECK(x < this->imageWidth);
    CHECK(y < this->imageHeight);
    return cImage::iterator(this, y, x);
}


////////////////////////////////////////////////////
/////
//   cImage::iterator implementation.

cImage::iterator::iterator(cImage* image, uint32 row, uint32 column) :
    m_image(image),
    m_row(row),
    m_column(column)
{
}

cImage::iterator::iterator(const cImage::iterator& other) :
    m_image(other.m_image),
    m_row(other.m_row),
    m_column(other.m_column)
{
}

void cImage::iterator::next()
{
    m_column++;
    if (m_column >= m_image->imageWidth)
    {
        // Move to the first pixel of the next line
        m_column = 0;
        m_row++;
    }
}

void cImage::iterator::prev()
{
    if (m_column > 0)
    {
        m_column--;
    } else
    {
        // Move to the last pixel of the previous line
        CHECK(m_row > 0);
        CHECK(m_image->imageWidth > 0);
        m_column = m_image->imageWidth - 1;
        m_row--;
    }
}

bool cImage::iterator::operator == (const cImage::iterator& other) const
{
    return (m_image == other.m_image) &&
           (m_row == other.m_row) &&
           (m_column == other.m_column);
}

cImage::iterator& cImage::iterator::operator = (const cImage::iterator& other)
{
    if (this != &other)
    {
        this->m_image  = other.m_image;
        this->m_row    = other.m_row;
        this->m_column = other.m_column;
    }
    return *this;
}

bool cImage::iterator::operator < (const cImage::iterator& other) const
{
    if (m_image != other.m_image)
    {
        return false;
    }
    return (m_row < other.m_row) ||
           ((m_row == other.m_row) && (m_column < other.m_column));
}

cImage::pixel cImage::iterator::value()
{
    return cImage::pixel(m_image, m_row, m_column);
}


////////////////////////////////////////////////////
/////
//   cImage::pixel implementation.

cImage::pixel::pixel(cImage* image, uint32 row, uint32 column) :
    m_position(0),
    m_bitPosition(0),
    m_image(image)
{
    CHECK(row < image->imageHeight);
    CHECK(column < image->imageWidth);

    uint64 bitOffset = (uint64)column * image->imageBitsPerPixel;
    m_position    = image->getLine(row) + bitOffset / 8;
    m_bitPosition = (uint8)(bitOffset % 8);
}

cImage::pixel& cImage::pixel::operator = (pixelFormat pixelValue)
{
    writePixel(m_position, m_bitPosition, m_image->imageBitsPerPixel, pixelValue);
    return *this;
}

pixelFormat cImage::pixel::value() const
{
    return readPixel(m_position, m_bitPosition, m_image->imageBitsPerPixel);
}

void cImage::pixel::rgba(color& rgba) const
{
    // Translate the color.
    m_image->translatePixel(value(), rgba);
}
