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

#ifndef __TBA_STL_VISION_FONT_FONTLOADER_H
#define __TBA_STL_VISION_FONT_FONTLOADER_H

/*
 * fontLoader.h
 *
 * Reads X11 bitmap font files into a cBitmapFont: BDF text, PCF binary (every
 * byte order, bit order, glyph padding and scan unit of the format), and the
 * gzip wrapper of both (the usual fonts are installed as *.pcf.gz): the loader
 * contains its own small inflate, so there is no zlib dependency. The format
 * is detected from the content, never from the file name. All functions throw
 * cException (EXCEPTION_FORMAT_ERROR) on malformed input (every offset and
 * count is bounds-checked; a hostile file may fail but never reads outside the
 * buffer) and the file overload throws the cFile exceptions for I/O errors.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/data/string.h"
#include "Vision/font/fontBitmap.h"

/*
 * class cFontLoader
 */
class cFontLoader
{
public:
    // What the container of a buffer is.
    enum Format
    {
        FORMAT_UNKNOWN = 0,
        FORMAT_BDF     = 1,     // starts with "STARTFONT"
        FORMAT_PCF     = 2,     // starts with 01 'f' 'c' 'p'
        FORMAT_GZIP    = 3      // starts with 1F 8B (the payload is BDF or PCF)
    };

    // Detect the format from the first bytes of a buffer.
    static Format detect(const uint8* data, uint32 size);

    /*
     * Load a font from memory (BDF, PCF or gzip of either).
     * 'headerOnly': read only the properties and the bounding box (no glyph
     * bitmaps): enough for the metrics that the catalog needs to match a
     * request (ascent, descent, pixel size, weight). The strike then has no glyphs.
     */
    static void load(cBitmapFont& out, const uint8* data, uint32 size,
                     bool headerOnly = false);

    // Load from a file (the whole file is read into memory first).
    static void loadFile(cBitmapFont& out, const cString& path, bool headerOnly = false);

    // The individual parsers (throw when the buffer is not of that format).
    static void loadBdf(cBitmapFont& out, const uint8* data, uint32 size, bool headerOnly);
    static void loadPcf(cBitmapFont& out, const uint8* data, uint32 size, bool headerOnly);

    /*
     * Inflate a gzip member (RFC 1952 header, RFC 1951 deflate stored/fixed/
     * dynamic blocks, CRC32 and ISIZE verified). 'maxOutput' bounds the result
     * (default 64 MiB, protects against decompression bombs). Appends nothing
     * and throws on error.
     */
    static void gunzip(cArray<uint8>& out, const uint8* data, uint32 size,
                       uint32 maxOutput = 64u * 1024u * 1024u);
};

#endif // __TBA_STL_VISION_FONT_FONTLOADER_H
