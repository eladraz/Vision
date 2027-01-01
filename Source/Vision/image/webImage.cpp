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

/**
 * @file webImage.cpp
 * @brief Detect and decode web images.
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/webImage.h"
#include "Vision/image/imagePng.h"
#include "Vision/image/imageJpeg.h"
#include "Vision/image/imageWebP.h"
#include "Vision/image/imageGif.h"
#include "Vision/image/imageIco.h"
#include "Vision/image/imageSvg.h"
#include "xStl/utils/move.h"

void cWebImage::flatten(cImage& image)
    {
        uint8* pixel = image.imageBits.getBuffer();
        for (uint32 i = 0; i < image.imageWidth * image.imageHeight; ++i, pixel += 4)
        {
            uint32 alpha = pixel[3];
            if (alpha == 255) continue;
            for (uint32 channel = 0; channel < 3; ++channel)
                pixel[channel] = uint8(255 - alpha + (pixel[channel] * alpha + 127) / 255);
            pixel[3] = 255;
        }
    }

bool cWebImage::decode(const cBuffer& encoded, cImage& output, uint32 maxPixels)
{
    if (!maxPixels || encoded.getSize() < 12 || encoded.getSize() > 16 * 1024 * 1024)
        return false;
    if (maxPixels > 16000000) maxPixels = 16000000;
    XSTL_TRY
    {
        cImage decoded;
        const uint8* p = encoded.getBuffer();
        bool success = false;
        if (p[0] == 137 && p[1] == 'P' && p[2] == 'N' && p[3] == 'G')
            success = cPNGImage::decode(encoded, decoded, maxPixels);
        else if (p[0] == 255 && p[1] == 216) success = cJPEGImage::decode(encoded, decoded, maxPixels);
        else if (p[0] == 'R' && p[1] == 'I' && p[2] == 'F' && p[3] == 'F' &&
                 p[8] == 'W' && p[9] == 'E' && p[10] == 'B' && p[11] == 'P')
            success = cWebPImage::decode(encoded, decoded, maxPixels);
        else if (p[0] == 'G' && p[1] == 'I' && p[2] == 'F' && p[3] == '8' &&
                 (p[4] == '7' || p[4] == '9') && p[5] == 'a')
            success = cGIFImage::decode(encoded, decoded, maxPixels);
        else if (cICOImage::matches(encoded))
            success = cICOImage::decode(encoded, decoded, maxPixels);
        else if (p[0] == '<' || p[0] <= ' ')
            success = cSVGImage::decode(encoded, decoded, maxPixels);
        if (!success) return false;
        flatten(decoded);
        output.createNewImage(decoded.imageWidth, decoded.imageHeight, 32, 4, false);
        output.imageBits = XSTL_MOVE_OR_COPY(decoded.imageBits);
        return true;
    }
    XSTL_CATCH_ALL
    {
        return false;
    }
}
