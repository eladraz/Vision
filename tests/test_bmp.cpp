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
 * test_bmp.cpp
 *
 * Test the BMP codec (cBMPImage): save/load round trips in memory, the real
 * sample pictures shipped with the tests, the checksums of their pixels, and
 * the rejection of corrupted files.
 *
 * The test binary runs with the tests directory as the working directory, so
 * the sample files are found in data/.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/data/sarray.h"
#include "xStl/stream/basicIO.h"
#include "xStl/stream/fileStream.h"
#include "xStl/stream/memoryStream.h"
#include "Vision/image/imageSpec.h"
#include "Vision/image/image.h"
#include "Vision/image/imageBmp.h"
#include "testUtils.h"
#include "tests.h"

#define KATIE_BMP  XSTL_STRING("data/katie.bmp")
#define MAIN_BMP   XSTL_STRING("data/main.bmp")
#define MAIN_GIF   XSTL_STRING("data/main.gif")

// Checksums of the pixels (see checksumPicture), computed from ImageMagick
// RGB dumps of the sample pictures. main.gif has the same checksum.
#define KATIE_CHECKSUM  0xE42FA447u
#define MAIN_CHECKSUM   0x4192BACEu

// Offsets of the header fields inside a BMP file written by cBMPImage::saveBMP
#define OFFSET_FILE_SIZE    2
#define OFFSET_DATA_OFFSET  10
#define OFFSET_INFO_SIZE    14
#define OFFSET_WIDTH        18
#define OFFSET_HEIGHT       22
#define OFFSET_BPP          28
#define OFFSET_COMPRESSION  30
#define OFFSET_CLR_USED     46

/*
 * Read a little endian 32 bit value from a buffer
 */
static uint32 readLe32(const cBuffer& bytes, uint32 offset)
{
    const uint8* p = bytes.getBuffer() + offset;
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32)p[3] << 24);
}

/*
 * Save an image as a BMP file into 'bytes'
 */
static void saveToBuffer(const cImage& image, cBuffer& bytes)
{
    // The codec writes the picture held by a cBMPImage
    cBMPImage bmp;
    static_cast<cImage&>(bmp) = image;
    cMemoryStream stream;
    bmp.saveBMP(stream);
    uint length = stream.length();
    cBufferPtr data = stream.getStream();
    bytes.changeSize(length);
    cOS::memcpy(bytes.getBuffer(), data->getBuffer(), length);
}

/*
 * Load a BMP file from 'bytes' into 'image'
 */
static void loadFromBuffer(const cBuffer& bytes, cBMPImage& image)
{
    // An empty buffer is loaded through an empty stream
    if (bytes.getSize() == 0)
    {
        cMemoryStream empty;
        image.loadBMP(empty);
        return;
    }
    cMemoryStream stream(bytes);
    image.loadBMP(stream);
}

/*
 * Copy the first 'length' bytes of 'source' into 'target'
 */
static void copyPrefix(const cBuffer& source, uint length, cBuffer& target)
{
    target.changeSize(length);
    if (length != 0)
    {
        cOS::memcpy(target.getBuffer(), source.getBuffer(), length);
    }
}

/*
 * Compare the dimensions, format, palette and every pixel of two images
 */
static void compareImages(const cImage& a, const cImage& b)
{
    TESTS_ASSERT_EQUAL(a.imageWidth, b.imageWidth);
    TESTS_ASSERT_EQUAL(a.imageHeight, b.imageHeight);
    TESTS_ASSERT_EQUAL(a.imageBitsPerPixel, b.imageBitsPerPixel);
    TESTS_ASSERT_EQUAL(a.imagePalette.getSize(), b.imagePalette.getSize());
    for (uint32 i = 0; i < a.imagePalette.getSize(); i++)
    {
        const color& ea = a.imagePalette.getBuffer()[i];
        const color& eb = b.imagePalette.getBuffer()[i];
        TESTS_ASSERT_EQUAL(ea.red, eb.red);
        TESTS_ASSERT_EQUAL(ea.green, eb.green);
        TESTS_ASSERT_EQUAL(ea.blue, eb.blue);
    }
    for (uint32 y = 0; y < a.imageHeight; y++)
    {
        for (uint32 x = 0; x < a.imageWidth; x++)
        {
            color ca, cb;
            a.getPixel(x, y, ca);
            b.getPixel(x, y, cb);
            TESTS_ASSERT_EQUAL(ca.red, cb.red);
            TESTS_ASSERT_EQUAL(ca.green, cb.green);
            TESTS_ASSERT_EQUAL(ca.blue, cb.blue);
        }
    }
}

class cTestBmp : public cTestObject
{
public:
    void test_roundtrip_8bpp()
    {
        // Width 7 is not a multiple of 4, so the rows are padded in the file
        cImage source;
        source.createNewImage(7, 5, 8, 4);
        color* palette = source.imagePalette.getBuffer();
        for (uint32 i = 0; i < 256; i++)
        {
            palette[i].red   = (channelFormat)i;
            palette[i].green = (channelFormat)(255 - i);
            palette[i].blue  = (channelFormat)((i * 3) & 0xFF);
            palette[i].alpha = 0;
        }
        for (uint32 y = 0; y < 5; y++)
        {
            for (uint32 x = 0; x < 7; x++)
            {
                source.getLine(y)[x] = (uint8)(x + 7 * y + 1);
            }
        }

        cBuffer bytes;
        saveToBuffer(source, bytes);
        // 14 (file header) + 40 (info) + 256 * 4 (palette) + 5 rows of 8 bytes
        TESTS_ASSERT_EQUAL(bytes.getSize(), 1118u);

        cBMPImage loaded;
        loadFromBuffer(bytes, loaded);
        TESTS_ASSERT(loaded.imageDirection);   // BMP files are bottom-up
        compareImages(source, loaded);
    }

    void test_roundtrip_24bpp()
    {
        cImage source;
        source.createNewImage(7, 5, 24, 4);
        for (uint32 y = 0; y < 5; y++)
        {
            for (uint32 x = 0; x < 7; x++)
            {
                source.putPixel(x, y, makeColor((channelFormat)(x * 30 + y),
                                                (channelFormat)(y * 50 + 1),
                                                (channelFormat)(x * 7 + 200)));
            }
        }

        cBuffer bytes;
        saveToBuffer(source, bytes);
        // 54 (headers) + 5 rows of 24 bytes
        TESTS_ASSERT_EQUAL(bytes.getSize(), 174u);

        cBMPImage loaded;
        loadFromBuffer(bytes, loaded);
        TESTS_ASSERT_EQUAL(loaded.imageBytePerLine, 24u);
        compareImages(source, loaded);

        // Smallest image: one pixel, one padded row
        cImage tiny;
        tiny.createNewImage(1, 1, 24, 4);
        tiny.putPixel(0, 0, makeColor(1, 2, 3));
        saveToBuffer(tiny, bytes);
        TESTS_ASSERT_EQUAL(bytes.getSize(), 58u);
        cBMPImage tinyLoaded;
        loadFromBuffer(bytes, tinyLoaded);
        compareImages(tiny, tinyLoaded);
    }

    void test_roundtrip_32bpp()
    {
        cImage source;
        source.createNewImage(3, 2, 32, 4);
        source.putPixel(0, 0, makeColor(1, 2, 3));
        source.putPixel(2, 1, makeColor(250, 128, 7));

        cBuffer bytes;
        saveToBuffer(source, bytes);
        // 54 (headers) + 2 rows of 12 bytes
        TESTS_ASSERT_EQUAL(bytes.getSize(), 78u);

        cBMPImage loaded;
        loadFromBuffer(bytes, loaded);
        TESTS_ASSERT_EQUAL(loaded.imageBitsPerPixel, 32u);
        compareImages(source, loaded);
    }

    void test_file_layout()
    {
        cImage source;
        source.createNewImage(7, 5, 24, 4);
        source.putPixel(0, 4, makeColor(0x11, 0x22, 0x33));   // bottom-left pixel
        source.putPixel(0, 0, makeColor(0x44, 0x55, 0x66));   // top-left pixel

        cBuffer bytes;
        saveToBuffer(source, bytes);
        TESTS_ASSERT_EQUAL(bytes.getBuffer()[0], 'B');
        TESTS_ASSERT_EQUAL(bytes.getBuffer()[1], 'M');
        TESTS_ASSERT_EQUAL(readLe32(bytes, OFFSET_FILE_SIZE), bytes.getSize());
        TESTS_ASSERT_EQUAL(readLe32(bytes, OFFSET_DATA_OFFSET), 54u);
        TESTS_ASSERT_EQUAL(readLe32(bytes, OFFSET_INFO_SIZE), 40u);
        TESTS_ASSERT_EQUAL(readLe32(bytes, OFFSET_WIDTH), 7u);
        TESTS_ASSERT_EQUAL(readLe32(bytes, OFFSET_HEIGHT), 5u);

        // Files are bottom-up: the first stored row is the bottom row of the
        // image. Pixels are stored as B, G, R.
        TESTS_ASSERT_EQUAL(bytes.getBuffer()[54], 0x33);
        TESTS_ASSERT_EQUAL(bytes.getBuffer()[55], 0x22);
        TESTS_ASSERT_EQUAL(bytes.getBuffer()[56], 0x11);
        // The top-left pixel is in the last stored row
        TESTS_ASSERT_EQUAL(bytes.getBuffer()[54 + 4 * 24], 0x66);
        TESTS_ASSERT_EQUAL(bytes.getBuffer()[54 + 4 * 24 + 1], 0x55);
        TESTS_ASSERT_EQUAL(bytes.getBuffer()[54 + 4 * 24 + 2], 0x44);
    }

    void test_file_layout_8bpp()
    {
        cImage source;
        source.createNewImage(7, 5, 8, 4);

        cBuffer bytes;
        saveToBuffer(source, bytes);
        TESTS_ASSERT_EQUAL(readLe32(bytes, OFFSET_DATA_OFFSET), 14u + 40u + 1024u);
        TESTS_ASSERT_EQUAL(readLe32(bytes, OFFSET_CLR_USED), 256u);
        TESTS_ASSERT_EQUAL(bytes.getSize(), 1118u);
    }

    void test_save_rejects_unsupported()
    {
        cBuffer bytes;

        // Only 1, 4, 8, 24 and 32 bits per pixel can be written
        cImage rgb565;
        rgb565.createNewImage(4, 4, 16, 4);
        TESTS_EXCEPTION(saveToBuffer(rgb565, bytes));

        // Empty image
        cImage empty;
        TESTS_EXCEPTION(saveToBuffer(empty, bytes));

        // Palette image without a palette
        cImage noPalette;
        noPalette.createNewImage(4, 4, 8, 4);
        noPalette.imagePalette.changeSize(0);
        TESTS_EXCEPTION(saveToBuffer(noPalette, bytes));
    }

    void test_load_katie()
    {
        cFileStream file(KATIE_BMP);
        cBMPImage image;
        image.loadBMP(file);
        TESTS_ASSERT_EQUAL(image.imageWidth, 300u);
        TESTS_ASSERT_EQUAL(image.imageHeight, 411u);
        TESTS_ASSERT_EQUAL(image.imageBitsPerPixel, 24u);
        TESTS_ASSERT_EQUAL(image.imageBytePerLine, 900u);
        TESTS_ASSERT(image.imageDirection);
        TESTS_ASSERT_EQUAL(image.imagePalette.getSize(), 0u);
    }

    void test_load_main_bmp()
    {
        cFileStream file(MAIN_BMP);
        cBMPImage image;
        image.loadBMP(file);
        TESTS_ASSERT_EQUAL(image.imageWidth, 800u);
        TESTS_ASSERT_EQUAL(image.imageHeight, 600u);
        TESTS_ASSERT_EQUAL(image.imageBitsPerPixel, 8u);
        TESTS_ASSERT_EQUAL(image.imageBytePerLine, 800u);
        TESTS_ASSERT(image.imageDirection);
        TESTS_ASSERT_EQUAL(image.imagePalette.getSize(), 256u);
    }

    void test_katie_pixels_checksum()
    {
        // The decoded pixels must equal the ImageMagick decode of the file
        cFileStream file(KATIE_BMP);
        cBMPImage image;
        image.loadBMP(file);
        TESTS_ASSERT_EQUAL(checksumPicture(image), KATIE_CHECKSUM);
    }

    void test_main_bmp_pixels_checksum()
    {
        cFileStream file(MAIN_BMP);
        cBMPImage image;
        image.loadBMP(file);
        TESTS_ASSERT_EQUAL(checksumPicture(image), MAIN_CHECKSUM);
    }

    void test_real_katie_pixels_identical()
    {
        // Loading and saving the sample file must reproduce its pixel data
        cBuffer original;
        readWholeFile(KATIE_BMP, original);

        cFileStream file(KATIE_BMP);
        cBMPImage image;
        image.loadBMP(file);
        cBuffer saved;
        saveToBuffer(image, saved);

        TESTS_ASSERT_EQUAL(saved.getSize(), original.getSize());
        for (uint32 i = 54; i < original.getSize(); i++)
        {
            TESTS_ASSERT_EQUAL(saved.getBuffer()[i], original.getBuffer()[i]);
        }
    }

    void test_real_main_bmp_identical()
    {
        // The palette and the pixels of main.bmp are written unchanged. The
        // sample file has two trailing bytes which are not part of the image.
        cBuffer original;
        readWholeFile(MAIN_BMP, original);

        cFileStream file(MAIN_BMP);
        cBMPImage image;
        image.loadBMP(file);
        cBuffer saved;
        saveToBuffer(image, saved);

        TESTS_ASSERT(saved.getSize() <= original.getSize());
        for (uint32 i = 54; i < saved.getSize(); i++)
        {
            TESTS_ASSERT_EQUAL(saved.getBuffer()[i], original.getBuffer()[i]);
        }
    }

    void test_reload_after_save()
    {
        // Saving and loading again keeps every pixel of both sample pictures
        const cString files[] = { KATIE_BMP, MAIN_BMP };
        for (uint32 i = 0; i < 2; i++)
        {
            cFileStream file(files[i]);
            cBMPImage image;
            image.loadBMP(file);
            cBuffer saved;
            saveToBuffer(image, saved);

            cBMPImage again;
            loadFromBuffer(saved, again);
            compareImages(image, again);
        }
    }

    void test_corrupted_header_throws()
    {
        cBuffer valid;
        cImage source;
        source.createNewImage(4, 3, 24, 4);
        saveToBuffer(source, valid);

        cBuffer bad;
        cBMPImage image;

        // Wrong magic
        copyPrefix(valid, valid.getSize(), bad);
        bad.getBuffer()[0] = 'X';
        TESTS_EXCEPTION(loadFromBuffer(bad, image));

        // Unsupported bits per pixel
        copyPrefix(valid, valid.getSize(), bad);
        bad.getBuffer()[OFFSET_BPP] = 16;
        TESTS_EXCEPTION(loadFromBuffer(bad, image));

        // Compressed (BI_RLE8) bitmaps are not supported
        copyPrefix(valid, valid.getSize(), bad);
        bad.getBuffer()[OFFSET_COMPRESSION] = 1;
        TESTS_EXCEPTION(loadFromBuffer(bad, image));

        // Info header smaller than BITMAPINFOHEADER
        copyPrefix(valid, valid.getSize(), bad);
        bad.getBuffer()[OFFSET_INFO_SIZE] = 20;
        TESTS_EXCEPTION(loadFromBuffer(bad, image));

        // Pixels cannot start inside the headers
        copyPrefix(valid, valid.getSize(), bad);
        bad.getBuffer()[OFFSET_DATA_OFFSET] = 10;
        TESTS_EXCEPTION(loadFromBuffer(bad, image));

        // Zero height
        copyPrefix(valid, valid.getSize(), bad);
        bad.getBuffer()[OFFSET_HEIGHT] = 0;
        bad.getBuffer()[OFFSET_HEIGHT + 1] = 0;
        bad.getBuffer()[OFFSET_HEIGHT + 2] = 0;
        bad.getBuffer()[OFFSET_HEIGHT + 3] = 0;
        TESTS_EXCEPTION(loadFromBuffer(bad, image));

        // The valid file still loads
        loadFromBuffer(valid, image);
        TESTS_ASSERT_EQUAL(image.imageWidth, 4u);
    }

    void test_truncated_throws()
    {
        cBuffer valid;
        cImage source;
        source.createNewImage(4, 3, 24, 4);
        saveToBuffer(source, valid);

        cBuffer prefix;
        cBMPImage image;
        uint32 size = (uint32)valid.getSize();
        uint32 lengths[] = {0, 10, 30, 54, 60, size - 1};
        for (uint32 i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++)
        {
            copyPrefix(valid, lengths[i], prefix);
            TESTS_EXCEPTION(loadFromBuffer(prefix, image));
        }
    }

    void test_garbage_throws()
    {
        cBuffer zeros;
        zeros.changeSize(100);
        for (uint32 i = 0; i < 100; i++)
        {
            zeros.getBuffer()[i] = 0;
        }
        cBMPImage image;
        TESTS_EXCEPTION(loadFromBuffer(zeros, image));

        // A GIF picture is not a BMP file
        cFileStream gif(MAIN_GIF);
        cBMPImage notBmp;
        TESTS_EXCEPTION(notBmp.loadBMP(gif));
    }

    // Perform the test
    virtual void test()
    {
        test_roundtrip_8bpp();
        test_roundtrip_24bpp();
        test_roundtrip_32bpp();
        test_file_layout();
        test_file_layout_8bpp();
        test_save_rejects_unsupported();
        test_load_katie();
        test_load_main_bmp();
        test_katie_pixels_checksum();
        test_main_bmp_pixels_checksum();
        test_real_katie_pixels_identical();
        test_real_main_bmp_identical();
        test_reload_after_save();
        test_corrupted_header_throws();
        test_truncated_throws();
        test_garbage_throws();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};


// Instance test object
cTestBmp g_globalTestBmp;
