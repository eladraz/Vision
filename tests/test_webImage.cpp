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
 * test_webImage.cpp
 *
 * Web image format, color, alpha and size checks.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/webImage.h"
#include "testUtils.h"
#include "tests.h"
#include "xStl/stream/memoryStream.h"
#include "Vision/image/imagePng.h"
#include "Vision/image/imageJpeg.h"
#include "Vision/image/imageWebP.h"
#include "Vision/image/imageSvg.h"
#include "Vision/image/imageIco.h"
#include "pngFixture.h"
#include "jpegFixture.h"
#include "webpFixture.h"

class cTestWebImage : public cTestObject
{
public:
    void check(const cBuffer& bytes, bool alpha)
    {
        cImage result;
        TESTS_ASSERT(cWebImage::decode(bytes, result, 2));
        TESTS_ASSERT(result.imageWidth == 1 && result.imageHeight == 2);
        TESTS_ASSERT(result.imageBitsPerPixel == 32 && !result.imageDirection);
        const uint8* red = result.getLine(0);
        TESTS_ASSERT(red[0] < 4 && red[1] < 4 && red[2] > 250 && red[3] == 255);
        if (alpha)
        {
            const uint8* blue = result.getLine(1);
            TESTS_ASSERT(blue[0] == 255 && blue[1] == 127 && blue[2] == 127 && blue[3] == 255);
        }
        TESTS_ASSERT(!cWebImage::decode(bytes, result, 1));
        TESTS_ASSERT(!cWebImage::decode(cBuffer(bytes.getBuffer(), bytes.getSize() / 2), result, 2));
        TESTS_ASSERT(result.imageWidth == 1 && result.imageHeight == 2);
    }

    /** @brief Append a number of a little endian file. */
    static void put(cBuffer& file, uint32 value, uint size)
    {
        for (uint i = 0; i < size; ++i)
        {
            const uint at = file.getSize();
            file.changeSize(at + 1);
            file.getBuffer()[at] = (uint8)(value >> (8 * i));
        }
    }

    /** @brief A square bitmap of an icon, red, with its first column masked out. */
    static cBuffer bitmap(uint32 side, uint32 bits)
    {
        cBuffer data;
        put(data, 40, 4);
        put(data, side, 4);
        put(data, side * 2, 4);
        put(data, 1, 2);
        put(data, bits, 2);
        for (uint i = 0; i < 6; ++i) put(data, 0, 4);
        if (bits <= 8)
            for (uint i = 0; i < (1u << bits); ++i) put(data, i == 1 ? 0x00ff0000 : 0, 4);
        for (uint32 y = 0; y < side; ++y)
        {
            const uint32 stride = (side * bits + 31) / 32 * 4;
            const uint32 end = data.getSize() + stride;
            if (bits == 24)
                for (uint32 x = 0; x < side; ++x) put(data, 0xff0000, 3);
            else if (bits == 32)
                for (uint32 x = 0; x < side; ++x) put(data, x ? 0xffff0000 : 0x00ff0000, 4);
            else if (bits == 8)
                for (uint32 x = 0; x < side; ++x) put(data, 1, 1);
            else
                for (uint32 x = 0; x < stride; ++x) put(data, bits == 4 ? 0x11 : 0xff, 1);
            while (data.getSize() < end) put(data, 0, 1);
        }
        for (uint32 y = 0; y < side; ++y)
        {
            put(data, 0x80, 1);
            for (uint32 x = 1; x < (side + 31) / 32 * 4; ++x) put(data, 0, 1);
        }
        return data;
    }

    /** @brief A file of the given images. */
    static cBuffer icon(const cBuffer* images, const uint32* sides, const uint32* bits, uint count)
    {
        cBuffer file;
        put(file, 0, 2);
        put(file, 1, 2);
        put(file, count, 2);
        uint32 offset = 6 + count * 16;
        for (uint i = 0; i < count; ++i)
        {
            put(file, sides[i], 1);
            put(file, sides[i], 1);
            put(file, 0, 4);
            put(file, bits[i], 2);
            put(file, images[i].getSize(), 4);
            put(file, offset, 4);
            offset += images[i].getSize();
        }
        for (uint i = 0; i < count; ++i)
        {
            const uint at = file.getSize();
            file.changeSize(at + images[i].getSize());
            cOS::memcpy(file.getBuffer() + at, images[i].getBuffer(), images[i].getSize());
        }
        return file;
    }

    void testIcons()
    {
        const uint32 depths[] = {1, 4, 8, 24, 32};
        for (uint d = 0; d < 5; ++d)
        {
            const cBuffer data = bitmap(16, depths[d]);
            const uint32 side = 16;
            const cBuffer file = icon(&data, &side, &depths[d], 1);
            cImage image;
            TESTS_ASSERT(cICOImage::decode(file, image, 256));
            TESTS_ASSERT(image.imageWidth == 16 && image.imageHeight == 16);
            const uint8* row = image.getLine(0);
            TESTS_ASSERT(!row[3] && row[7] == 255 && row[6] == 255 && !row[4] && !row[5]);
            TESTS_ASSERT(cWebImage::decode(file, image, 256));
            TESTS_ASSERT(image.getLine(0)[0] == 255 && image.getLine(0)[3] == 255);
            TESTS_ASSERT(!cICOImage::decode(file, image, 255));
            // Every cut of the file is refused or stays within it.
            for (uint32 size = 0; size < file.getSize(); ++size)
                cICOImage::decode(cBuffer(file.getBuffer(), size), image, 256);
        }
        // The smallest image which is wide enough, else the largest.
        const cBuffer images[] = {bitmap(16, 32), bitmap(48, 32), bitmap(32, 32)};
        const uint32 sides[] = {16, 48, 32}, bits[] = {32, 32, 32};
        cBuffer file = icon(images, sides, bits, 3);
        cImage image;
        TESTS_ASSERT(cICOImage::decode(file, image, 65536) && image.imageWidth == 48);
        TESTS_ASSERT(cICOImage::decode(file, image, 65536, 20) && image.imageWidth == 32);
        TESTS_ASSERT(cICOImage::decode(file, image, 65536, 100) && image.imageWidth == 48);
        // A stream is read as those of the other formats, and the object is the image.
        cMemoryStream stream(file);
        cICOImage direct(stream);
        TESTS_ASSERT(direct.imageWidth == 48 && direct.imageHeight == 48 && !direct.getLine(0)[3] &&
                     direct.getLine(0)[7] == 255);
        cMemoryStream again(file);
        direct.loadIco(again, 65536, 20);
        TESTS_ASSERT(direct.imageWidth == 32);
        cMemoryStream limited(file);
        TESTS_EXCEPTION(direct.loadIco(limited, 255));
        TESTS_ASSERT(direct.imageWidth == 32);
        cMemoryStream cut(cBuffer(file.getBuffer(), 40));
        TESTS_EXCEPTION(direct.loadIco(cut));
        // One whose data is not where it says is passed over.
        file.getBuffer()[6 + 16 + 12 + 3] = 0x7f;
        TESTS_ASSERT(cICOImage::decode(file, image, 65536) && image.imageWidth == 32);
        // A PNG file is an image of an icon too.
        const cBuffer png(pngFixture, sizeof(pngFixture));
        const uint32 one = 1, depth = 32;
        TESTS_ASSERT(cICOImage::decode(icon(&png, &one, &depth, 1), image, 2));
        TESTS_ASSERT(image.imageWidth == 1 && image.imageHeight == 2);
    }

    // A 17 x 19 red VP8 frame with the same alpha gradient in both encodings.
    void checkAlpha(const cBuffer& encoded)
    {
        cImage image;
        TESTS_ASSERT(cWebPImage::decode(encoded, image, 323));
        TESTS_ASSERT(image.imageWidth == 17 && image.imageHeight == 19);
        for (uint y = 0; y < 19; ++y)
            for (uint x = 0; x < 17; ++x)
            {
                const uint8* pixel = image.getLine(y) + 4 * x;
                TESTS_ASSERT(pixel[3] == uint8(13 * x + 7 * y));
                TESTS_ASSERT(pixel[2] > 240 && pixel[1] < 10 && pixel[0] < 10);
            }
        TESTS_ASSERT(!cWebPImage::decode(encoded, image, 322));
        TESTS_ASSERT(cWebImage::decode(encoded, image, 323));
        TESTS_ASSERT(image.getLine(0)[0] == 255 && image.getLine(0)[3] == 255);
    }

    void checkFilters()
    {
        cImage image;
        cBuffer gradient(vp8Fixture, sizeof(vp8Fixture));
        TESTS_ASSERT(cWebPImage::decode(gradient, image, 323));
        TESTS_ASSERT(image.imageWidth == 17 && image.imageHeight == 19);
        const uint8* corner = image.getLine(18) + 16 * 4;
        TESTS_ASSERT(corner[0] >= 197 && corner[0] <= 199 && corner[1] >= 158 &&
                     corner[1] <= 160 && corner[2] >= 117 && corner[2] <= 119 && corner[3] == 255);
        gradient[23] = 0; // Invalid keyframe signature
        TESTS_ASSERT(!cWebPImage::decode(gradient, image, 323));

        cBuffer compressed(compressedAlpha, sizeof(compressedAlpha));
        checkAlpha(compressed);
        compressed[20] |= 0xc1; // Reserved VP8X bits
        compressed[21] = 1;
        compressed[38] |= 0xc0; // Reserved ALPH bits
        checkAlpha(compressed);
        for (uint filter = 0; filter < 4; ++filter)
        {
            cBuffer encoded(rawAlpha, sizeof(rawAlpha));
            encoded[38] = uint8(filter << 2);
            for (int y = 18; y >= 0; --y)
                for (int x = 16; x >= 0; --x)
                {
                    int pos = 39 + y * 17 + x;
                    if (!filter || (!x && !y)) continue;
                    int prediction;
                    if (!y || (filter == 1 && x)) prediction = encoded[pos - 1];
                    else if (!x || filter == 2) prediction = encoded[pos - 17];
                    else
                    {
                        prediction = encoded[pos - 1] + encoded[pos - 17] - encoded[pos - 18];
                        if (prediction < 0) prediction = 0;
                        if (prediction > 255) prediction = 255;
                    }
                    encoded[pos] = uint8(encoded[pos] - prediction);
                }
            checkAlpha(encoded);
        }
    }

    void checkStreams()
    {
        cMemoryStream png(cBuffer(interlacedPng, sizeof(interlacedPng)));
        cPNGImage image(png, 81);
        TESTS_ASSERT(image.imageWidth == 9 && image.imageHeight == 9);
        for (uint y = 0; y < 9; ++y)
            for (uint x = 0; x < 9; ++x)
            {
                uint index = (x + 2 * y) % 4;
                const uint8* pixel = image.getLine(y) + x * 4;
                TESTS_ASSERT(pixel[2] == index * 80 && pixel[3] == index * 85);
            }
        cBuffer damaged(pngFixture, sizeof(pngFixture));
        damaged[43] ^= 1;
        TESTS_ASSERT(!cPNGImage::decode(damaged, image, 81) && image.imageWidth == 9);

        cMemoryStream jpeg(cBuffer(jpegSubsampledFixture, sizeof(jpegSubsampledFixture)));
        cJPEGImage photo(jpeg);
        TESTS_ASSERT(photo.imageWidth == 17 && photo.imageHeight == 19);
        TESTS_ASSERT(photo.getLine(18)[16 * 4 + 2] > 245);

        cImage baseline, progressive;
        TESTS_ASSERT(cJPEGImage::decode(cBuffer(sequentialJpeg, sizeof(sequentialJpeg)), baseline, 323));
        TESTS_ASSERT(cJPEGImage::decode(cBuffer(progressiveJpeg, sizeof(progressiveJpeg)), progressive, 323));
        TESTS_ASSERT(progressive.imageWidth == 17 && progressive.imageHeight == 19);
        TESTS_ASSERT(progressive.imageBits.getSize() == baseline.imageBits.getSize());
        for (uint i = 0; i < baseline.imageBits.getSize(); ++i)
            TESTS_ASSERT(progressive.imageBits[i] == baseline.imageBits[i]);
        TESTS_ASSERT(!cJPEGImage::decode(cBuffer(progressiveJpeg, sizeof(progressiveJpeg) - 2),
                                         progressive, 323));

        cBuffer plain(webpFixture, sizeof(webpFixture));
        cMemoryStream webp(plain);
        cWebPImage lossless(webp);
        TESTS_ASSERT(lossless.getLine(1)[0] == 255 && lossless.getLine(1)[3] == 128);
        for (uint i = 1; i < plain.getSize(); ++i)
            TESTS_ASSERT(!cWebPImage::decode(cBuffer(plain.getBuffer(), i), lossless, 2));

        // A static extended WebP container with a matching canvas.
        const uint8 header[] = {'V','P','8','X',10,0,0,0,0x10,0,0,0,0,0,0,1,0,0};
        cBuffer extended(plain.getSize() + sizeof(header));
        for (uint i = 0; i < 12; ++i) extended[i] = plain[i];
        for (uint i = 0; i < sizeof(header); ++i) extended[12+i] = header[i];
        for (uint i = 12; i < plain.getSize(); ++i) extended[i + sizeof(header)] = plain[i];
        extended[4] = uint8(extended.getSize() - 8);
        TESTS_ASSERT(cWebPImage::decode(extended, lossless, 2));
        extended[20] |= 2;
        TESTS_ASSERT(!cWebPImage::decode(extended, lossless, 2));
    }

    /** @brief Exercise SVG detection, limits, colors, contours and centering. */
    void checkSvg()
    {
        const char svgText[] = "<svg width='8' height='6'><rect x='1' y='1' width='4' height='3' fill='#ff0000'/><rect x='5' y='1' width='2' height='3' fill='#808080'/></svg>";
        cBuffer svgData;
        for (uint i = 0; i < sizeof(svgText) - 1; ++i) svgData.append((uint8)svgText[i]);
        cImage svgImage;
        TESTS_ASSERT(cWebImage::decode(svgData, svgImage, 48));
        TESTS_ASSERT(svgImage.imageWidth == 8 && svgImage.imageHeight == 6);
        TESTS_ASSERT(!svgImage.imageDirection && svgImage.imageBitsPerPixel == 32);
        cMemoryStream stream(svgData);
        cSVGImage direct(stream, 48);
        TESTS_ASSERT(stream.isEOS() && direct.imageWidth == 8 && direct.imageHeight == 6);
        TESTS_ASSERT(direct.getLine(2)[11] == 255 && direct.getLine(2)[10] == 255);
        cMemoryStream limited(svgData);
        TESTS_EXCEPTION(direct.loadSVG(limited, 47));
        TESTS_ASSERT(direct.imageWidth == 8 && direct.imageHeight == 6);
        cBuffer oversized(512 * 1024 + 1);
        cMemoryStream tooLarge(oversized);
        TESTS_EXCEPTION(direct.loadSVG(tooLarge));
        TESTS_ASSERT(direct.imageWidth == 8 && direct.imageHeight == 6);
        color pixel;
        svgImage.getPixel(2, 2, pixel);
        TESTS_ASSERT(pixel.red == 255 && pixel.green == 0 && pixel.blue == 0);
        svgImage.getPixel(5, 2, pixel);
        TESTS_ASSERT(pixel.red == 128 && pixel.green == 128 && pixel.blue == 128);
        TESTS_ASSERT(!cWebImage::decode(svgData, svgImage, 47));
        const char viewSvg[] = "<svg width='8' height='6' viewBox='10 20 100 100'><rect x='10' y='20' width='100' height='100' fill='#00ff00'/></svg>";
        cBuffer viewData;
        for (uint i = 0; i < sizeof(viewSvg) - 1; ++i) viewData.append((uint8)viewSvg[i]);
        cImage viewImage;
        TESTS_ASSERT(cWebImage::decode(viewData, viewImage, 48));
        TESTS_ASSERT(viewImage.imageWidth == 8 && viewImage.imageHeight == 6);
        viewImage.getPixel(2, 2, pixel);
        TESTS_ASSERT(pixel.red == 0 && pixel.green == 255 && pixel.blue == 0);
        const char paths[] = "<svg width='24' height='20' viewBox='0 0 12 10'>"
            "<path fill='#ff0000' fill-rule='evenodd' d='M1,1 H9 V9 H1 Z m2 2 h4 v4 h-4z'/>"
            "<path fill='#0000ff' d='M9.5 1 12 1 L12 9 9.5 9z'/>"
            "<path d='M0 0 L12 0 L12 10 Q invalid'/><path fill='none' d='M0 0H12V10H0Z'/></svg>";
        cBuffer pathData;
        for (uint i = 0; i < sizeof(paths) - 1; ++i) pathData.append((uint8)paths[i]);
        cImage pathsImage;
        TESTS_ASSERT(cWebImage::decode(pathData, pathsImage, 480));
        pathsImage.getPixel(4, 4, pixel);
        TESTS_ASSERT(pixel.red == 255 && pixel.green == 0 && pixel.blue == 0);
        pathsImage.getPixel(10, 10, pixel);
        TESTS_ASSERT(pixel.red == 255 && pixel.green == 255 && pixel.blue == 255);
        pathsImage.getPixel(21, 12, pixel);
        TESTS_ASSERT(pixel.red == 0 && pixel.green == 0 && pixel.blue == 255);
        const char extremeSvg[] = "<svg width='4' height='4'><rect x='1000000' y='-1000000' width='1000000' height='1000000'/></svg>";
        cBuffer extremeData;
        for (uint i = 0; i < sizeof(extremeSvg) - 1; ++i) extremeData.append((uint8)extremeSvg[i]);
        TESTS_ASSERT(cWebImage::decode(extremeData, svgImage, 16));
        const char badSvg[] = "<svg width='4' height='4' viewBox='0 0 999999999999 4'></svg>";
        cBuffer badData;
        for (uint i = 0; i < sizeof(badSvg) - 1; ++i) badData.append((uint8)badSvg[i]);
        TESTS_ASSERT(!cWebImage::decode(badData, svgImage, 16));
        const char truncatedSvg[] = "<svg width='4' height='4'><rect x='0'";
        cBuffer truncatedData;
        for (uint i = 0; i < sizeof(truncatedSvg) - 1; ++i) truncatedData.append((uint8)truncatedSvg[i]);
        TESTS_ASSERT(!cWebImage::decode(truncatedData, svgImage, 16));
        TESTS_ASSERT(svgImage.imageWidth == 4 && svgImage.imageHeight == 4);
        const char html[] = "<html><svg width='4' height='4'></svg></html>";
        const char fake[] = "<svg-other width='4' height='4'></svg>";
        TESTS_ASSERT(!cWebImage::decode(cBuffer((const uint8*)html, sizeof(html)-1), svgImage, 16));
        TESTS_ASSERT(!cWebImage::decode(cBuffer((const uint8*)fake, sizeof(fake)-1), svgImage, 16));
    }

    virtual void test()
    {
        checkSvg();
        checkStreams();
        checkFilters();
        const uint8 rgba[] = {255, 0, 0, 255, 0, 0, 255, 128};
        testIcons();
        check(cBuffer(pngFixture, sizeof(pngFixture)), true);
        cBuffer lossless(webpFixture, sizeof(webpFixture));
        check(lossless, true);
        check(cBuffer(jpegFixture, sizeof(jpegFixture)), false);

        const uint8 gif[] = {'G','I','F','8','9','a',1,0,2,0,128,0,0,255,0,0,0,0,255,
                             44,0,0,0,0,1,0,2,0,0,2,2,0x44,0x0a,0,59};
        cBuffer indexed(gif, sizeof(gif));
        check(indexed, false);
        cImage result;
        const uint8 transparent[] = {'G','I','F','8','9','a',1,0,2,0,128,0,0,255,0,0,0,0,255,
                                     33,249,4,1,0,0,1,0,
                                     44,0,0,0,0,1,0,2,0,0,2,2,0x44,0x0a,0,59};
        TESTS_ASSERT(cWebImage::decode(cBuffer(transparent, sizeof(transparent)), result, 2));
        TESTS_ASSERT(result.getLine(1)[0] == 255 && result.getLine(1)[1] == 255 &&
                     result.getLine(1)[2] == 255 && result.getLine(1)[3] == 255);
        indexed[32] = 0; // No end-of-information code.
        TESTS_ASSERT(!cWebImage::decode(indexed, result, 2));
        indexed[32] = 0x0a;
        indexed[31] = 0x84; // Second pixel refers to missing palette entry 2.
        TESTS_ASSERT(!cWebImage::decode(indexed, result, 2));
        indexed[31] = 0x44;
        indexed[24] = 255; // Frame extends past the canvas.
        TESTS_ASSERT(!cWebImage::decode(indexed, result, 2));
        indexed[6] = indexed[7] = 255;
        TESTS_ASSERT(!cWebImage::decode(indexed, result, 0xffffffffu));
        TESTS_ASSERT(!cWebImage::decode(cBuffer(), result, 2));
        TESTS_ASSERT(!cWebImage::decode(lossless, result, 0));
        TESTS_ASSERT(!cWebImage::decode(cBuffer(rgba, sizeof(rgba)), result, 2));
    }

    virtual cString getName() { return __FILE__; }
};

cTestWebImage g_globalTestWebImage;
