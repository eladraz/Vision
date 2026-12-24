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


#ifndef __TBA_STL_VISION_RASTER_RASTERCODEC_H
#define __TBA_STL_VISION_RASTER_RASTERCODEC_H

/*
 * rasterCodec.h
 *
 * The raster-level image codecs: Windows bitmap (BMP) files,
 * bare DIB buffers (RT_BITMAP resources) and icon/cursor images (ICO/CUR files
 * and RT_ICON/RT_CURSOR resources). Everything is read into and written from a
 * cRasterSurface at the native depth of the file: 1, 4, 8, 16, 24 and 32 bits
 * per pixel are never expanded. The codecs work on in-memory buffers; the stream
 * overloads read the whole stream first.
 *
 * All the readers validate every offset and size against the buffer they are
 * given and throw cException (EXCEPTION_FORMAT_ERROR, or EXCEPTION_OUT_OF_RANGE
 * for sizes past 2 GiB) on malformed or truncated input; they never read outside
 * the buffer. After a throw the output surface is unspecified (it may already
 * hold the new, empty picture): discard it.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/sarray.h"
#include "xStl/stream/basicIO.h"
#include "Vision/raster/rasterSurface.h"

// BITMAPINFOHEADER.biCompression values
#define RASTER_BI_RGB        0
#define RASTER_BI_RLE8      1
#define RASTER_BI_RLE4      2
#define RASTER_BI_BITFIELDS 3

/*
 * cRasterIconInfo
 *
 * Describes one icon or cursor image that was loaded. The sizes are the size of
 * the XOR (color) image; the AND mask has the same size. For cursors the hotspot
 * comes from the directory entry (CUR) or the resource prefix (RT_CURSOR); for
 * icons it is zero.
 */
struct cRasterIconInfo
{
    uint32 width;           // Image width in pixels
    uint32 height;          // Image height in pixels (the doubled DIB height / 2)
    uint32 bitsPerPixel;    // Depth of the XOR (color) image
    uint32 hotX;            // Cursor hotspot (x)
    uint32 hotY;            // Cursor hotspot (y)
    uint32 imageIndex;      // Index of the loaded image in the directory
    uint32 imageCount;      // Number of images in the directory
};

/*
 * class cRasterCodec
 *
 * Static codec functions. Surfaces passed to the loaders are (re)created with
 * cRasterSurface::createOwned() and hold the pixels exactly as in the file (the
 * palette of 1, 4 and 8 bpp images is set from the file color table). The
 * surfaces are top-down in memory (row 0 is the top row of the picture).
 *
 * Masks: an AND mask is a 1 bpp palette surface with the bits as stored in the
 * file (1 = transparent where the XOR pixel is shown as is, 0 = opaque).
 *
 * 32 bpp images without bitfields use BGRX (the top byte is not interpreted, alpha
 * is not loaded). BI_BITFIELDS images keep their masks, the alpha mask is only
 * available from V4 headers.
 */
class cRasterCodec
{
public:
    ////////////////////////////////////////////////////////////////////////
    // BMP files (BITMAPFILEHEADER + DIB)

    /*
     * Load a BMP file from memory. Supports BITMAPCOREHEADER (OS/2 1.x, palette
     * of RGBTRIPLE), BITMAPINFOHEADER and later headers, bottom-up and top-down
     * (negative height) images, BI_RGB, BI_RLE4 (4 bpp), BI_RLE8 (8 bpp) and
     * BI_BITFIELDS (16 and 32 bpp).
     *
     * data, size - The file bytes.
     * surface    - Receives the picture at its native depth.
     */
    static void loadBmp(const uint8* data, uint32 size, cRasterSurface& surface);

    // Stream variant of loadBmp(): reads the whole stream first.
    static void loadBmp(basicInput& stream, cRasterSurface& surface);

    /*
     * Write a BMP file into 'file'. Rows are written bottom-up, 4 byte aligned.
     * Palette formats (1, 4, 8 bpp) write the full color table; 16 bpp writes
     * BI_RGB for 555 and BI_BITFIELDS for any other mask set; 24 bpp requires the
     * BGR format; 32 bpp writes BI_RGB for BGRX/BGRA and BI_BITFIELDS (RGB masks
     * only) otherwise.
     *
     * compression - RASTER_BI_RGB, RASTER_BI_RLE8 (8 bpp surfaces only) or
     *               RASTER_BI_RLE4 (4 bpp surfaces only). Other values throw.
     *
     * Throws EXCEPTION_FORMAT_ERROR for surfaces that cannot be represented.
     */
    static void saveBmp(const cRasterSurface& surface,
                        cBuffer& file,
                        uint32 compression = RASTER_BI_RGB);

    // Stream variant of saveBmp().
    static void saveBmp(const cRasterSurface& surface,
                        basicOutput& stream,
                        uint32 compression = RASTER_BI_RGB);

    ////////////////////////////////////////////////////////////////////////
    // Bare DIBs (no BITMAPFILEHEADER), as stored in RT_BITMAP resources

    /*
     * Load a DIB: a BITMAPINFOHEADER (or BITMAPCOREHEADER) followed by the color
     * table and the pixels, exactly as the file body of loadBmp() without the
     * file header. The height is the picture height (not doubled).
     */
    static void loadDib(const uint8* data, uint32 size, cRasterSurface& surface);

    // Write the DIB (header, color table and pixels) without a file header.
    static void saveDib(const cRasterSurface& surface,
                        cBuffer& dib,
                        uint32 compression = RASTER_BI_RGB);

    ////////////////////////////////////////////////////////////////////////
    // Icons and cursors

    /*
     * Load the best image of an ICO (isCursor == false) or CUR (isCursor == true)
     * file: the largest image by area, then the deepest one (the first wins a
     * tie). 'mask' receives the AND mask as a 1 bpp surface. 'info' is filled.
     *
     * A PNG-compressed image (Windows Vista and later) is refused with an
     * EXCEPTION_FORMAT_ERROR that names the format.
     */
    static void loadIcon(const uint8* data,
                         uint32 size,
                         bool isCursor,
                         cRasterSurface& color,
                         cRasterSurface& mask,
                         cRasterIconInfo& info);

    // Load the image 'index' of the directory (same rules as loadIcon()).
    static void loadIconEntry(const uint8* data,
                              uint32 size,
                              bool isCursor,
                              uint32 index,
                              cRasterSurface& color,
                              cRasterSurface& mask,
                              cRasterIconInfo& info);

    /*
     * Load an RT_ICON or RT_CURSOR resource. There is no directory: the buffer is
     * a DIB with the doubled height (XOR image followed by the AND mask). An RT_CURSOR
     * resource starts with the two little endian 16 bit hotspot coordinates.
     */
    static void loadIconResource(const uint8* data,
                                 uint32 size,
                                 bool isCursor,
                                 cRasterSurface& color,
                                 cRasterSurface& mask,
                                 cRasterIconInfo& info);
};

#endif // __TBA_STL_VISION_RASTER_RASTERCODEC_H
