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


#ifndef __TBA_STL_VISION_RASTER_RASTERCODECINTERNAL_H
#define __TBA_STL_VISION_RASTER_RASTERCODECINTERNAL_H

/*
 * rasterCodecInternal.h
 *
 * Helpers shared by the raster codec sources (rasterCodecBmp.cpp,
 * rasterCodecRle.cpp, rasterCodecIco.cpp): bounds-checked access to a memory
 * buffer, the parsed DIB header and the pixel loader. Not part of the API.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/sarray.h"
#include "Vision/raster/rasterSurface.h"

// File and header sizes
#define CODEC_FILE_HEADER_SIZE   14
#define CODEC_CORE_HEADER_SIZE   12
#define CODEC_INFO_HEADER_SIZE   40
#define CODEC_BITMAP_SIGNATURE   0x4D42   // 'BM'

// Throws EXCEPTION_FORMAT_ERROR unless [offset, offset + count) is inside 'size'.
void codecCheckRange(uint64 offset, uint64 count, uint64 size);

// Little endian reads, bounds checked.
uint16 codecReadU16(const uint8* data, uint64 size, uint64 offset);
uint32 codecReadU32(const uint8* data, uint64 size, uint64 offset);

// Parsed BITMAPCOREHEADER / BITMAPINFOHEADER (and later) of a DIB.
struct cDibHeader
{
    uint32 headerSize;       // biSize (12 for the core header)
    bool   isCore;           // BITMAPCOREHEADER: RGBTRIPLE palette, no compression
    uint32 width;            // Picture width in pixels (> 0)
    uint32 height;           // Absolute height as stored (the icon XOR height is height / 2)
    bool   topDown;          // Negative height in the file
    uint32 bitsPerPixel;     // 1, 4, 8, 16, 24 or 32
    uint32 compression;      // RASTER_BI_*
    uint32 paletteCount;    // Resolved number of color table entries (0 for true color without table)
    uint32 paletteOffset;    // Offset of the color table from the DIB start
    uint32 paletteEntrySize; // 3 (core) or 4 (info)
    uint32 masks[4];         // Red, green, blue and alpha masks of BI_BITFIELDS (0 otherwise)
    uint64 bodyEnd;          // Offset just after the header, the masks and the color table
};

// Parse the DIB header at 'data' (the first byte of the DIB). Throws on malformed headers.
void codecParseDib(const uint8* data, uint64 size, cDibHeader& header);

// The raster format of a parsed DIB. Throws for masks that do not form a format.
cRasterFormat codecFormatOf(const cDibHeader& header);

// Decode the RLE stream at data[offset, size) of the 'width' x 'height' DIB into
// one palette index per pixel, file order (row 0 = bottom row). Throws on
// malformed streams and on any access outside the buffer.
void codecDecodeRle(const uint8* data,
                    uint64 size,
                    uint64 offset,
                    uint32 width,
                    uint32 height,
                    uint32 bitsPerPixel,
                    cBuffer& indexes);

// Pack 'width' indexes (one per byte) into a row of 'bitsPerPixel' bits (1, 4, 8).
void codecPackIndexRow(const uint8* indexes, uint32 width, uint32 bitsPerPixel, uint8* row);

// Create 'surface' from a parsed DIB whose pixels are at 'pixelOffset' from 'data'.
// 'rows' is the number of pixel rows (height, or height / 2 for the XOR image of an icon).
// Sets the color table of palette formats. Throws on malformed input.
void codecLoadPicture(const uint8* data,
                      uint64 size,
                      const cDibHeader& header,
                      uint64 pixelOffset,
                      uint32 rows,
                      cRasterSurface& surface);

// Encode the pixels of 'surface' (bottom-up rows) as an RLE4 or RLE8 stream.
// The surface must be 4 bpp (RLE4) or 8 bpp (RLE8).
void codecEncodeRle(const cRasterSurface& surface, uint32 compression, cBuffer& stream);

// Write the BMP file (fileHeader == true) or the bare DIB of 'surface' into
// 'out'. Used by cRasterCodec::saveBmp() and saveDib().
void codecSaveDib(const cRasterSurface& surface,
                  cBuffer& out,
                  uint32 compression,
                  bool fileHeader);

#endif // __TBA_STL_VISION_RASTER_RASTERCODECINTERNAL_H
