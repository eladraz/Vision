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


#ifndef __TBA_STL_VISION_IMAGE_GIF_H
#define __TBA_STL_VISION_IMAGE_GIF_H

/*
 * imageGif.h
 *
 * Declares the class cGIFImage, which is the Vision image representation of
 * the GIF (Graphics Interchange Format) files.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/stream/basicIO.h"
#include "Vision/image/image.h"

/*
 * class cGIFImage
 *
 * Decodes a frame of a GIF87a or GIF89a file. GIF images can store several
 * frames together. The frame is placed on the logical screen of the file
 * (the background is the background color of the file), and the result is an
 * 8 bits per pixel palette image in top-down order. Transparency and
 * animation are ignored.
 */
class cGIFImage : public cImage
{
public:
    /*
     * Empty constructor. Creates an empty (0x0) image.
     */
    cGIFImage();

    /*
     * Construct an image from a GIF stream. See 'loadGif'.
     *
     * stream      - The stream positioned at the beginning of the GIF file.
     * imageNumber - The index of the frame inside the file (0 is the first).
     *
     * Throws exception in case of failure or unsupported format.
     */
    explicit cGIFImage(basicInput& stream, uint32 imageNumber = 0);

    /*
     * Read a frame of a GIF file from the stream into this image.
     *
     * stream      - The stream positioned at the beginning of the GIF file.
     * imageNumber - The index of the frame inside the file (0 is the first).
     *               Throws exception if the file has no such frame.
     *
     * Throws exception in case of failure or corrupted files.
     */
    void loadGif(basicInput& stream, uint32 imageNumber = 0);
};

#endif // __TBA_STL_VISION_IMAGE_GIF_H
