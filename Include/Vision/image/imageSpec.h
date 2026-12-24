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


#ifndef __TBA_STL_VISION_IMAGE_SPECIFICATION_H
#define __TBA_STL_VISION_IMAGE_SPECIFICATION_H

/*
 * imageSpec.h
 *
 * Declares the global format for all the pictures available.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/data/sarray.h"

/*
 * The maximum packing format of a single pixel within the image. This is a 32
 * bit value. This typedef can be changed when there are images where each
 * channel is bigger than 8bit, for example images with 4 channels of 16bit
 * per pixel.
 */
typedef uint32 pixelFormat;

/*
 * The channel typedef.
 */
typedef uint8 channelFormat;

/*
 * Four channels for the image. Can be used as 3 basic colors: (RGB, CMY,
 * YCbCr) or any other format. The names are the recommended use.
 */
typedef struct {
    channelFormat blue;
    channelFormat green;
    channelFormat red;
    channelFormat alpha;
} color;


/*
 * cImageSpec
 *
 * Declaration of the global picture data structure. All the parameters needed
 * to describe the content of all available (non-compressed and compressed)
 * pictures.
 */
class cImageSpec
{
public:
    /*
     * imageCompression
     * The format of the image compression ('imageBits').
     * TODO: So far there is no support for compression.
     */
    typedef enum {
        // There is no compression. The bits are normally coded.
        ImageCompressionNone = 0,
        // There is RLE compression
        ImageCompressionRLE = 1,
        // There is JPG compression
        ImageCompressionJPG = 2,
        // There is LZW compression
        ImageCompressionLZW = 3
    } CompressionFormat;
    CompressionFormat imageCompression;

    // Image attributes
    uint32 imageWidth;           /* Number of pixels per line  */
    uint32 imageHeight;          /* Number of lines in picture */
    uint8  imageDepth;           /* Number of bits per pixel   */
    bool   imageDirection;       /* The direction of the lines (true = bottom-up) */

    /*
     * Number of bytes for a line. 0 for compressed images.
     * For non-compressed images this value contains the alignment bytes as well.
     */
    uint32 imageBytePerLine;

    /*
     * Number of bits per pixel. 0 for compressed images.
     */
    uint8 imageBitsPerPixel;

    /*
     * For TRUE-COLOR only (16bpp+) images with a STD-COLORMAP: the image has
     * no palette table, the value of each color is packed as several bits.
     * For example:
     *   24bit picture packed as:  0x00RRGGBB (in memory: B,G,R bytes).
     *   16bit pictures can be packed as: 5 bit red channel, 6 bit green channel
     *   and 5 bit blue channel.
     */
    uint32 palRedMask;    uint8 palRedShrCount;
    uint32 palGreenMask;  uint8 palGreenShrCount;
    uint32 palBlueMask;   uint8 palBlueShrCount;
    uint32 palAlphaMask;  uint8 palAlphaShrCount;

    /*
     * The pixels in one big chunk. This array can be compressed at any of the
     * imageCompression values.
     * The format of the uncompressed buffer is an array of 'imageHeight' lines
     * of 'imageBytePerLine' bytes each. Each pixel has 'imageDepth' bits.
     * The value of the pixel is an index into the palette table or the packed
     * RGB value of the pixel.
     */
    cBuffer imageBits;

    /*
     * Extra data for compression, comments, thumbnails etc. Usually this
     * information is used to save all the meta-data of the original image.
     */
    cBuffer imageExtraData;

    /*
     * The colormap for the picture. Can be empty. For non-true color images
     * the table has 2^imageDepth entries. The palette table only exists for
     * 1,2,4,8 bits per pixel images. Other formats use TRUE-COLOR pixel packing.
     */
    cSArray<color> imagePalette;
};

#endif // __TBA_STL_VISION_IMAGE_SPECIFICATION_H
