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


#ifndef __TBA_STL_VISION_RASTER_RASTERGLYPH_H
#define __TBA_STL_VISION_RASTER_RASTERGLYPH_H

/*
 * rasterGlyph.h
 *
 * Glyph sets and the CompositeGlyphs walk of the Vision raster engine. They are
 * the glyph operations of the X Rendering Extension (CreateGlyphSet, AddGlyphs,
 * FreeGlyphs, CompositeGlyphs8/16/32). The walk is written from the RENDER protocol
 * (renderproto.h) and from the rules below; the protocol framing (the 8, 16 and 32 bit
 * id runs, the request fields) is the caller's concern. Ids are 32 bits here.
 *
 * Glyph sets.
 *   A set has one format: RASTER_COMP_A1, RASTER_COMP_A8 or RASTER_COMP_A8R8G8B8
 *   (RENDER's A1, A8 and ARGB32). Any other format throws EXCEPTION_FORMAT_ERROR.
 *   Each glyph has an id, a width and height, the origin offset (x, y) and the advance
 *   (xOff, yOff). Its pixels are stored packed (see cRasterCompImage): A1 rows are
 *   (width + 7) / 8 bytes with bit (x & 7) of byte (x >> 3), A8 rows are width bytes,
 *   ARGB32 rows are 4 * width bytes. Rows of the caller's data may be padded: the
 *   stride given to addGlyph() is in bytes and may be larger (RENDER pads to 32 bits).
 *   addGlyph() with an existing id replaces that glyph. freeGlyphs() frees all the ids
 *   or, when one id is missing, none of them and returns false (the caller maps this
 *   to BadGlyph).
 *
 * The walk (rasterCompositeGlyphs). The request is a list of elements, each one either
 *   - a glyph element: the pen moves by (deltaX, deltaY) relative to its current
 *     position, then each id of the run is drawn at the pen and the pen advances by
 *     the glyph's (xOff, yOff). The pen starts at (dstX, dstY). RENDER's request has no
 *     destination point, so the caller passes (0, 0) there;
 *   - a switch element: the glyph set used by the following glyph elements becomes the
 *     given set (NULL: the following glyphs are skipped). The pen is not moved.
 *   The set in force before the first element is 'glyphSet' (NULL: all glyphs are
 *   skipped).
 * A glyph at pen (px, py) is drawn with its top-left pixel at (px - x, py - y), so
 * the origin offset (x, y) is the position of the pen inside the glyph image. Negative
 * offsets are allowed. A glyph id that is not in the current set is skipped: nothing is
 * drawn, the pen does not advance and the walk goes on (there is no error in the middle
 * of a walk; the caller checks the ids it cares about). Zero-size glyphs draw nothing
 * and advance the pen.
 *
 * Source: as in rasterComposite(), the source pixel for destination pixel (x, y) is
 * (x - dstX + srcX, y - dstY + srcY), with (dstX, dstY) the pen start. Every glyph
 * image is a mask with repeat NONE, so the pixels outside a glyph are not drawn.
 *
 * Two ways to draw (both are per pixel exact, see the header of rasterComposite.h):
 *   maskFormat == NULL (direct): each glyph in order is composited on its own, with
 *     rasterComposite(op, src, ..., glyphMask, ..., dst). With overlapping glyphs a
 *     later glyph sees the result of the earlier ones, and with an operator other than
 *     Over the glyph's own rectangle is written even where its coverage is zero (Src
 *     clears it, as RENDER does). A glyph in an ARGB32 set is a component-alpha mask.
 *   maskFormat != NULL (accumulated): the glyphs are first added with PictOp Add into
 *     one temporary mask of the union of the glyph rectangles, in the given format (A8,
 *     A1 or A8R8G8B8; X8R8G8B8 throws). Then the mask is composited once with op and
 *     the source, in the destination's clip. The mask is component-alpha only when it
 *     is A8R8G8B8 and every glyph drawn comes from an ARGB32 set; otherwise its alpha is
 *     unified. A1 accumulation is thresholded at each add, as writes to an A1 image are.
 *     The union is clipped only by the destination, so Src clears the union rectangle
 *     (where the mask is zero) and nothing outside it.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterComposite.h"

// One glyph of a cRasterGlyphSet: metrics and packed pixels (see the header comment).
class cRasterGlyph
{
public:
    cRasterGlyph();

    uint32 getId() const { return m_id; }
    uint32 getWidth() const { return m_width; }
    uint32 getHeight() const { return m_height; }
    int32 getOriginX() const { return m_x; }
    int32 getOriginY() const { return m_y; }
    int32 getAdvanceX() const { return m_xOff; }
    int32 getAdvanceY() const { return m_yOff; }

    // The packed pixels: row y starts at getBits() + y * getStride().
    const uint8* getBits() const { return m_bits.getBuffer(); }
    uint32 getStride() const { return m_stride; }

private:
    friend class cRasterGlyphSet;

    uint32 m_id;
    uint32 m_width;
    uint32 m_height;
    int32 m_x;
    int32 m_y;
    int32 m_xOff;
    int32 m_yOff;
    uint32 m_stride;
    cArray<uint8> m_bits;
};

/*
 * A glyph set: its glyphs, sorted by id. The class owns the pixels.
 */
class cRasterGlyphSet
{
public:
    // The format is RASTER_COMP_A1, RASTER_COMP_A8 or RASTER_COMP_A8R8G8B8.
    explicit cRasterGlyphSet(RasterCompFormat format);

    RasterCompFormat getFormat() const { return m_format; }
    uint32 getCount() const { return m_glyphs.getSize(); }

    /*
     * AddGlyphs for one glyph. 'data' is the first row of the glyph image and 'stride'
     * the bytes between rows (at least the packed row size). An existing id is
     * replaced. Throws EXCEPTION_FORMAT_ERROR for a NULL 'data' with a non-empty glyph
     * or a stride below the packed row size.
     */
    void addGlyph(uint32 id, uint32 width, uint32 height,
                  int32 originX, int32 originY, int32 advanceX, int32 advanceY,
                  const uint8* data, uint32 stride);

    /*
     * FreeGlyphs. Returns false, and frees nothing, when one of the ids is not in the
     * set. Returns true when all of them were removed.
     */
    bool freeGlyphs(const uint32* ids, uint32 count);

    // The glyph with this id, or NULL. The pointer is valid until the set changes.
    const cRasterGlyph* findGlyph(uint32 id) const;

private:
    // Index of the first glyph whose id is >= id.
    uint32 lowerBound(uint32 id) const;

    RasterCompFormat m_format;
    cArray<cRasterGlyph> m_glyphs;
};

/*
 * One element of a CompositeGlyphs request. Use the factories below.
 */
struct RasterGlyphElt
{
    bool isSwitch;                 // a glyphset switch (set, no glyphs)
    const cRasterGlyphSet* set;    // the set of a switch element
    int32 deltaX;                  // a glyph element: the pen moves by this first
    int32 deltaY;
    const uint32* ids;             // a glyph element: 'count' ids
    uint32 count;

    static RasterGlyphElt makeGlyphs(int32 dx, int32 dy, const uint32* glyphIds, uint32 n)
    {
        RasterGlyphElt e = { false, NULL, dx, dy, glyphIds, n };
        return e;
    }
    static RasterGlyphElt makeSwitch(const cRasterGlyphSet* newSet)
    {
        RasterGlyphElt e = { true, newSet, 0, 0, NULL, 0 };
        return e;
    }
};

/*
 * The CompositeGlyphs walk (see the header comment). Returns the number of glyphs
 * drawn. Throws EXCEPTION_FORMAT_ERROR for an operator outside 0..13, a solid
 * destination, a mask format that is not A8, A1 or A8R8G8B8, or a NULL 'elts' with a
 * non-zero count.
 */
uint32 rasterCompositeGlyphs(RasterPictOp op,
                             const cRasterCompImage& src, int32 srcX, int32 srcY,
                             cRasterCompImage& dst, int32 dstX, int32 dstY,
                             const cRasterGlyphSet* glyphSet,
                             const RasterCompFormat* maskFormat,
                             const RasterGlyphElt* elts, uint32 eltCount);

#endif // __TBA_STL_VISION_RASTER_RASTERGLYPH_H
