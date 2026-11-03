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
 * test_gif.cpp
 *
 * Test the GIF decoder (cGIFImage). The sample picture main.gif is the same
 * picture as main.bmp, which is used as the reference. Corrupted and
 * truncated files must throw an exception and must not crash.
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
#include "Vision/image/imageGif.h"
#include "testUtils.h"
#include "tests.h"

#define MAIN_GIF   XSTL_STRING("data/main.gif")
#define MAIN_BMP   XSTL_STRING("data/main.bmp")
#define KATIE_BMP  XSTL_STRING("data/katie.bmp")

// Checksum of the pixels of main.gif (see checksumPicture). Same as main.bmp.
#define MAIN_CHECKSUM  0x4192BACEu

/*
 * Decode the first 'length' bytes of 'data' as a GIF file
 */
static void loadPrefix(const cBuffer& data, uint length, cGIFImage& image)
{
    // An empty prefix is decoded from an empty stream
    if (length == 0)
    {
        cMemoryStream empty;
        image.loadGif(empty);
        return;
    }
    cBuffer prefix;
    prefix.changeSize(length);
    cOS::memcpy(prefix.getBuffer(), data.getBuffer(), length);
    cMemoryStream stream(prefix);
    image.loadGif(stream);
}

class cTestGif : public cTestObject
{
public:
    void test_load_main_gif()
    {
        cFileStream file(MAIN_GIF);
        cGIFImage image;
        image.loadGif(file);
        TESTS_ASSERT_EQUAL(image.imageWidth, 800u);
        TESTS_ASSERT_EQUAL(image.imageHeight, 600u);
        TESTS_ASSERT_EQUAL(image.imageBitsPerPixel, 8u);
        TESTS_ASSERT_EQUAL(image.imageBytePerLine, 800u);
        // GIF files are top-down
        TESTS_ASSERT(!image.imageDirection);
    }

    void test_main_gif_checksum()
    {
        // The decoded pixels must equal the ImageMagick decode of the file
        cFileStream file(MAIN_GIF);
        cGIFImage image;
        image.loadGif(file);
        TESTS_ASSERT_EQUAL(checksumPicture(image), MAIN_CHECKSUM);
    }

    void test_same_picture_as_bmp()
    {
        cFileStream gifFile(MAIN_GIF);
        cGIFImage gif;
        gif.loadGif(gifFile);

        cFileStream bmpFile(MAIN_BMP);
        cBMPImage bmp;
        bmp.loadBMP(bmpFile);

        TESTS_ASSERT_EQUAL(gif.imageWidth, bmp.imageWidth);
        TESTS_ASSERT_EQUAL(gif.imageHeight, bmp.imageHeight);

        // Every pixel of the two decoders must be the same color. getPixel()
        // resolves the row order and the palette of both files.
        for (uint32 y = 0; y < gif.imageHeight; y++)
        {
            for (uint32 x = 0; x < gif.imageWidth; x++)
            {
                color g, b;
                gif.getPixel(x, y, g);
                bmp.getPixel(x, y, b);
                TESTS_ASSERT_EQUAL(g.red, b.red);
                TESTS_ASSERT_EQUAL(g.green, b.green);
                TESTS_ASSERT_EQUAL(g.blue, b.blue);
            }
        }
    }

    void test_frame_missing_throws()
    {
        // main.gif has a single frame, so frame 1 does not exist
        cFileStream file(MAIN_GIF);
        cGIFImage image;
        TESTS_EXCEPTION(image.loadGif(file, 1));
    }

    void test_truncated_throws()
    {
        cBuffer data;
        readWholeFile(MAIN_GIF, data);
        uint32 size = data.getSize();
        TESTS_ASSERT(size > 1000);

        // Cut in the signature, the logical screen descriptor, the global
        // color table, the image descriptor and the LZW data.
        uint32 lengths[] = {0, 3, 6, 13, 20, 100, 1000, size / 2, size - 20};
        cGIFImage image;
        for (uint32 i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++)
        {
            TESTS_EXCEPTION(loadPrefix(data, lengths[i], image));
        }

        // Only the trailer byte is missing. The decoder has all the pixels
        // at that point, so the picture is still complete.
        loadPrefix(data, size - 1, image);
        TESTS_ASSERT_EQUAL(image.imageWidth, 800u);
        TESTS_ASSERT_EQUAL(image.imageHeight, 600u);
    }

    void test_garbage_throws()
    {
        cBuffer zeros;
        zeros.changeSize(256);
        for (uint32 i = 0; i < 256; i++)
        {
            zeros.getBuffer()[i] = 0;
        }
        cGIFImage image;
        TESTS_EXCEPTION(loadPrefix(zeros, zeros.getSize(), image));

        // Text is not a GIF signature
        cBuffer text;
        text.changeSize(64);
        const char* message = "This is not a GIF file, it is plain text";
        for (uint32 i = 0; i < 64; i++)
        {
            text.getBuffer()[i] = (i < 40) ? (uint8)message[i] : 0;
        }
        TESTS_EXCEPTION(loadPrefix(text, text.getSize(), image));

        // A BMP picture is not a GIF file
        cFileStream bmp(KATIE_BMP);
        cGIFImage notGif;
        TESTS_EXCEPTION(notGif.loadGif(bmp));
    }

    // Perform the test
    virtual void test()
    {
        test_load_main_gif();
        test_main_gif_checksum();
        test_same_picture_as_bmp();
        test_frame_missing_throws();
        test_truncated_throws();
        test_garbage_throws();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};


// Instance test object
cTestGif g_globalTestGif;
