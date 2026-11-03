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


#ifndef __TBA_STL_VISION_IMAGE_BMP_H
#define __TBA_STL_VISION_IMAGE_BMP_H

/*
 * imageBmp.h
 *
 * Declares the class cBMPImage, which is the Vision image representation of
 * the Windows bitmap (BMP) file format.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/stream/basicIO.h"
#include "Vision/image/image.h"

/*
 * class cBMPImage
 *
 * Load and save uncompressed (BI_RGB) Windows bitmap files. The files are
 * always little endian.
 *
 * Loading supports 1, 4, 8, 24 and 32 bits per pixel. 1 and 4 bits per pixel
 * images are expanded into 8 bits per pixel palette images. The image keeps
 * the bottom-up order of the file (imageDirection is true), unless the file is
 * a top-down bitmap (negative height).
 *
 * Saving supports 1, 4, 8, 24 and 32 bits per pixel images (the 8 bits per
 * pixel and smaller images must have a palette table). The file is always
 * written bottom-up.
 */
class cBMPImage : public cImage
{
public:
    /*
     * Empty constructor. Creates an empty (0x0) image.
     */
    cBMPImage();

    /*
     * Construct an image from a BMP stream. See 'loadBMP'.
     *
     * stream - The stream positioned at the beginning of the BMP file.
     *
     * Throws exception in case of failure or unsupported format.
     */
    explicit cBMPImage(basicInput& stream);

    /*
     * Read a BMP file from the stream into this image.
     *
     * stream - The stream positioned at the beginning of the BMP file.
     *
     * Throws exception in case of failure or unsupported format.
     */
    void loadBMP(basicInput& stream);

    /*
     * Write the image as a BMP file into the stream.
     *
     * stream - The stream to write the BMP file into.
     *
     * Throws exception in case of failure or unsupported format.
     */
    void saveBMP(basicOutput& stream) const;
};

#endif // __TBA_STL_VISION_IMAGE_BMP_H
