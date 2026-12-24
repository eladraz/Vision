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



#ifndef __TBA_STL_VISION_RASTER_RASTERSURFACE_H
#define __TBA_STL_VISION_RASTER_RASTERSURFACE_H

/*
 * rasterSurface.h
 *
 * The Vision raster surface: a pixel buffer with a native
 * packed format (1/4/8 bit palette, 16 bit RGB555/RGB565/bitfields, 24 bit,
 * 32 bit BGRX/BGRA), an owned or an external buffer, any stride, bottom-up or
 * top-down rows, a clip rectangle list, and the pixel/span/fill/blit primitives
 * with the 16 binary raster operations (ROP2) and the ternary raster operations
 * (ROP3) of GDI. It is the base on which GDI lines, shapes, regions, brushes and
 * fonts are built.
 *
 * Conventions (all of them are part of the contract):
 *  - Coordinates are logical and signed: (0,0) is the top-left pixel whatever
 *    the memory direction. Rectangles are half-open (see cRasterRect).
 *  - A "pixel" is the raw packed value of the surface format (a 'pixelFormat'):
 *    the palette index (1/4/8 bpp) or the packed channels (16/24/32 bpp). Pixels
 *    are never expanded to a wider format inside the engine. Colors are
 *    converted explicitly with pixelFromRGB()/rgbFromPixel().
 *  - Drawing operations (setPixel, hline, vline, fillRect, writeSpan, patBlt,
 *    bitBlt) are clipped by the surface bounds and the clip list, never throw
 *    on coordinates (a fully clipped call is a no-op) and add the changed area to
 *    the dirty rectangle. The raw accessors (peekPixel, pokePixel, readSpan,
 *    rowPtr, bits) ignore the clip list.
 *  - Setup functions (create/attach/palette/clip) throw cException with
 *    EXCEPTION_FORMAT_ERROR for an invalid argument, EXCEPTION_OUT_OF_MEM when
 *    the allocation fails and EXCEPTION_OUT_OF_RANGE for an index outside a
 *    table.
 *  - No thread safety. The class is not copyable.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/data/sarray.h"
#include "Vision/image/imageSpec.h"
#include "Vision/image/image.h"
#include "Vision/raster/rasterTypes.h"

/*
 * class cRasterSurface
 *
 * Implemented in Source/Vision/raster/rasterSurface.cpp (and further files of the
 * same directory that add free functions or methods).
 */
class cRasterBlit;

class cRasterSurface
{
public:
    /*
     * Constructor. Creates an empty surface (zero size, invalid format). Every
     * drawing function is a no-op and every getter returns zero until one of
     * createOwned()/attachExternal()/attachImage()/createFromImage() is called.
     */
    cRasterSurface();

    /*
     * Destructor. Frees an owned buffer. An external buffer is never touched.
     */
    ~cRasterSurface();

    ////////////////////////////////////////////////////////////////////////
    // Creation

    /*
     * Allocate a new zero filled pixel buffer owned by the surface. Any
     * previous content (buffer, palette, clip, dirty rectangle) is dropped.
     * For a palette format the palette is the default one: 1 bpp black and
     * white; 4 and 8 bpp a gray ramp (same as cImage::createNewImage).
     * The clip is cleared and the dirty rectangle is empty.
     *
     * width, height - Size in pixels. Both may be zero (then bits() is NULL).
     * format        - A valid cRasterFormat.
     * bottomUp      - true: the row 0 is the LAST row in memory (BMP/DIB
     *                 orientation). false: row 0 is first in memory.
     * alignBytes    - Line alignment in bytes, a power of two (1, 2, 4, 8...).
     *                 The DIB default is 4.
     *
     * Throws on an invalid format/alignment, a size over 2 GiB, or out of memory.
     */
    void createOwned(uint32 width,
                     uint32 height,
                     const cRasterFormat& format,
                     bool bottomUp = false,
                     uint32 alignBytes = 4);

    /*
     * Use a pixel buffer that belongs to somebody else (for example the pixel
     * memory of a DIB section that lives in guest memory). The surface only
     * stores the pointer: nothing is copied, nothing is freed, the buffer must
     * outlive the surface (or the next detach()/create call) and must not be
     * moved. Any previous content of the surface is dropped, the clip is
     * cleared, the dirty rectangle is empty and the palette is the default one
     * (use setPalette() for the DIB color table).
     *
     * bits         - The lowest address of the pixel memory: the first byte of
     *                the first line IN MEMORY. For a bottom-up buffer the line
     *                at this address is the BOTTOM row of the surface.
     * width,height - Size in pixels.
     * format       - A valid cRasterFormat. Pixel bytes are read/written exactly
     *                as laid out in cRasterFormat's documentation, unaligned
     *                access safe (no alignment requirement on 'bits' or the
     *                stride, byte-wise or memcpy based access).
     * bytesPerLine - Distance between two lines in bytes (the stride, positive).
     *                Must be >= rasterBytesPerLine(width, bpp, 1).
     * bottomUp     - The orientation of the buffer, as in createOwned().
     *
     * Throws on a NULL pointer (with a non-empty size), an invalid format, a
     * stride that is too small, or a total size over 2 GiB.
     */
    void attachExternal(uint8* bits,
                        uint32 width,
                        uint32 height,
                        const cRasterFormat& format,
                        uint32 bytesPerLine,
                        bool bottomUp);

    /*
     * Use the pixels and the palette (copied) of a cImage without copying the
     * pixels. The image must outlive the surface, must not be resized or
     * reassigned meanwhile, and must be uncompressed with 1, 4, 8, 16, 24 or 32
     * bits per pixel (the channel masks of the image are used; if they are
     * zero the defaults are RGB565 for 16 bpp, BGR for 24 bpp and BGRX for 32
     * bpp; an image alpha mask makes the format BGRA) Orientation and stride are
     * taken from imageDirection and imageBytePerLine.
     *
     * Throws on a compressed image or any other depth (including 2 bpp).
     */
    void attachImage(cImage& image);

    /*
     * Create an owned copy of the pixels and the palette of a cImage (the
     * same format rules as attachImage()). The surface keeps the orientation
     * of the image.
     */
    void createFromImage(const cImage& image);

    /*
     * Copy the surface into a cImage with the same format, palette, size and
     * orientation (imageDirection = isBottomUp(), 4 byte aligned lines). The
     * image can be saved with cBMPImage when it is a cBMPImage. Existing image
     * content is replaced.
     */
    void toImage(cImage& image) const;

    /*
     * Drop the buffer (an owned buffer is freed, an external one is forgotten),
     * the palette, the clip and the dirty rectangle: back to the constructed
     * state.
     */
    void detach();

    /*
     * Create 'dst' as an owned copy of 'src' converted to 'format'. Pixels are
     * converted through their RGB values: true-color to true-color rescales each
     * channel to the new mask width like pixelFromRGB/rgbFromPixel (bit
     * replication up, truncation down, as Windows GDI); to a palette format the nearest palette color is taken (squared
     * RGB distance, the first entry wins ties); a palette source is looked up in
     * its own palette first. The new palette (palette formats only) is 'palette'
     * if given, else the default palette of createOwned().
     *
     * dst          - The destination (its previous content is dropped).
     * src          - The source surface.
     * format       - The destination format.
     * palette      - The destination palette entries, or NULL.
     * paletteCount - Number of entries of 'palette'.
     * bottomUp     - The orientation of 'dst'.
     */
    static void createConverted(cRasterSurface& dst,
                                const cRasterSurface& src,
                                const cRasterFormat& format,
                                const color* palette = NULL,
                                uint32 paletteCount = 0,
                                bool bottomUp = false);

    ////////////////////////////////////////////////////////////////////////
    // Geometry and memory

    // Width in pixels.
    uint32 getWidth() const { return m_width; }

    // Height in pixels.
    uint32 getHeight() const { return m_height; }

    // The pixel format (the invalid format for an empty surface).
    const cRasterFormat& getFormat() const { return m_format; }

    // Bits per pixel (0 for an empty surface).
    uint8 getBitsPerPixel() const { return m_format.bitsPerPixel; }

    // The whole surface as a rectangle (0, 0, width, height).
    cRasterRect getBounds() const
    {
        return cRasterRect(0, 0, (int32)m_width, (int32)m_height);
    }

    // true if row 0 is the last row in memory.
    bool isBottomUp() const { return m_bottomUp; }

    // true if the buffer is owned (createOwned/createFromImage/createConverted).
    bool isOwned() const { return m_owned; }

    // Distance between two lines in bytes (always positive).
    uint32 getBytesPerLine() const { return m_bytesPerLine; }

    // Size in bytes of the pixel memory: height * bytesPerLine.
    uint32 getBufferSize() const { return m_bufferSize; }

    // The lowest address of the pixel memory (NULL when empty).
    uint8* bits() { return m_bits; }
    const uint8* bits() const { return m_bits; }

    /*
     * Pointer to the first byte of the logical row 'y' (0 = top row). Returns
     * NULL if 'y' is outside the surface. Writing through it bypasses the clip
     * and the dirty tracking: call markDirty() afterwards if the surface is
     * presented.
     */
    uint8* rowPtr(uint32 y);
    const uint8* rowPtr(uint32 y) const;

    ////////////////////////////////////////////////////////////////////////
    // Palette and color conversion

    /*
     * Number of palette entries: 2^bpp for the palette formats (the palette
     * always has all of them), zero for the true-color formats.
     */
    uint32 getPaletteSize() const { return m_format.paletteSize(); }

    /*
     * Replace the first 'count' palette entries (copied). The remaining entries
     * are set to black. A palette change never touches the pixels. Throws if
     * the format is not a palette format or 'count' > getPaletteSize().
     */
    void setPalette(const color* entries, uint32 count);

    /*
     * Read a palette entry (the alpha channel is zero). Throws
     * EXCEPTION_OUT_OF_RANGE past the table and for the true-color formats.
     */
    void getPaletteEntry(uint32 index, color& entry) const;

    /*
     * The raw pixel value of an RGB color on this surface. True-color: every
     * channel is reduced from 8 bits to the width of its mask by truncation
     * (the top bits are kept, c >> (8 - bits), as GDI does); the alpha channel (if the format has an alpha
     * mask) is scaled from the 'alpha' argument, default opaque 255.
     * Palette: the index of the nearest palette entry by squared RGB distance,
     * the first one wins a tie (an exact match is always chosen).
     * Returns 0 for an empty surface.
     */
    pixelFormat pixelFromRGB(channelFormat red,
                             channelFormat green,
                             channelFormat blue,
                             channelFormat alpha = 255) const;

    /*
     * The RGB color of a raw pixel: the palette entry (a value past the palette
     * gives black) or the channels widened from their mask width to 8 bits by
     * replicating the high bits ((v << 3) | (v >> 2) for 5 bits). The alpha channel is the alpha bits
     * of the pixel scaled to 8 bits, or 0 if the format has no alpha mask.
     */
    void rgbFromPixel(pixelFormat pixel, color& rgba) const;

    ////////////////////////////////////////////////////////////////////////
    // Raw access (no clip list, no ROP; the surface bounds are checked)

    /*
     * Read one pixel. Returns false and leaves 'pixel' untouched if (x, y) is
     * outside the surface.
     */
    bool peekPixel(int32 x, int32 y, pixelFormat& pixel) const;

    /*
     * Write one pixel (masked to the pixel width), ignoring the clip list.
     * Updates the dirty rectangle. Returns false if (x, y) is outside.
     */
    bool pokePixel(int32 x, int32 y, pixelFormat pixel);

    /*
     * Read 'count' consecutive pixels of the row 'y' starting at 'x' into
     * 'out' (one uint32 per pixel). All the pixels must be inside the surface,
     * otherwise nothing is read and false is returned. This is the building
     * block of blits: it unpacks 1/4/8/16/24/32 bit pixels without any color
     * conversion.
     */
    bool readSpan(int32 x, int32 y, uint32 count, pixelFormat* out) const;

    /*
     * Set every pixel of the surface (ignoring the clip list). Marks the whole
     * surface dirty.
     */
    void fillAll(pixelFormat pixel);

    ////////////////////////////////////////////////////////////////////////
    // Clipping

    /*
     * Replace the clip list: drawing is restricted to the union of 'count'
     * rectangles (surface coordinates, intersected with the surface bounds).
     * The rectangles MUST NOT overlap each other (the ROPs are not idempotent:
     * an overlap would apply an XOR twice). Typical input is the Y-X banded
     * rectangle list of a region. Empty rectangles are dropped. The list
     * is copied. count == 0 (rects may be NULL) is the empty clip: nothing can
     * be drawn. Debug builds ASSERT that the rectangles are disjoint.
     */
    void setClipRects(const cRasterRect* rects, uint32 count);

    /*
     * Remove the clip list: drawing is restricted by the surface bounds only
     * (the state after creation).
     */
    void clearClip();

    // true if a clip list is set (including the empty clip).
    bool hasClip() const { return m_hasClip; }

    // Number of rectangles of the clip list (0 if no clip is set).
    uint32 getClipCount() const { return m_clip.getSize(); }

    // Rectangle 'index' of the clip list. Throws EXCEPTION_OUT_OF_RANGE.
    const cRasterRect& getClipRect(uint32 index) const;

    // The bounding box of the effective clip (clip list intersected with the
    // surface bounds). Empty if nothing can be drawn.
    cRasterRect getClipBounds() const;

    ////////////////////////////////////////////////////////////////////////
    // Pixels, spans and fills (ROP2, clipped)

    /*
     * Combine one pixel with the destination: dst = ROP2(pen, dst), masked to
     * the pixel width. Does nothing if (x, y) is clipped.
     *
     * pixel - The pen: a raw pixel value of this surface.
     * rop2  - A RasterRop2 value. RASTER_R2_COPYPEN is a plain store.
     */
    void setPixel(int32 x, int32 y, pixelFormat pixel,
                  uint32 rop2 = RASTER_R2_COPYPEN);

    /*
     * Horizontal span: the pixels x0 <= x < x1 of the row y (x1 exclusive; if
     * x1 < x0 the span is empty, no swapping). The core of the engine: all the
     * fills are expressed with it. Copy and constant-result ROPs may use memset
     * or word stores, XOR/AND/OR may work on 32/64 bit words, but the result
     * must equal the per pixel definition of rasterRop2Eval() masked to the
     * pixel width.
     */
    void hline(int32 x0, int32 x1, int32 y, pixelFormat pixel,
               uint32 rop2 = RASTER_R2_COPYPEN);

    /*
     * Vertical span: the pixels y0 <= y < y1 of the column x (y1 exclusive).
     */
    void vline(int32 x, int32 y0, int32 y1, pixelFormat pixel,
               uint32 rop2 = RASTER_R2_COPYPEN);

    /*
     * Fill a rectangle: every pixel of 'rect' is combined with 'pixel' by the
     * ROP2. rect.right/bottom are exclusive. The ROP2 is applied exactly once
     * per pixel (also at the joints of the clip rectangles).
     */
    void fillRect(const cRasterRect& rect, pixelFormat pixel,
                  uint32 rop2 = RASTER_R2_COPYPEN);

    /*
     * Combine 'count' raw source pixels (one uint32 per pixel, the surface
     * format) with the row y starting at x: dst = ROP2(src[i], dst). Clipped
     * like hline(); the source index is x-relative, so a clipped left part
     * skips the first source pixels. The building block for brushes, bitmaps
     * and text glyph runs.
     */
    void writeSpan(int32 x, int32 y, uint32 count, const pixelFormat* src,
                   uint32 rop2 = RASTER_R2_COPYPEN);

    ////////////////////////////////////////////////////////////////////////
    // Blits (ROP3, clipped)

    /*
     * PatBlt with a solid pattern: for every pixel of 'rect' dst = ROP3(P =
     * pattern, S = 0, D = dst). The ROP3 must not depend on the source (see
     * rasterRop3UsesSource()); a source dependent code is treated as with S = 0.
     * All RasterRop3 codes are accepted, as is any code of the 256 tables:
     * PATCOPY, PATINVERT, DSTINVERT, BLACKNESS, WHITENESS are the usual ones.
     * BLACKNESS stores pixel 0 and WHITENESS stores pixelMask() (all ones), as
     * GDI does on the raw bits of the surface.
     *
     * rect    - The destination rectangle (exclusive right/bottom).
     * rop3    - A ROP3 code (see RasterRop3).
     * pattern - The raw P pixel of this surface.
     */
    void patBlt(const cRasterRect& rect, uint32 rop3, pixelFormat pattern = 0);

    /*
     * BitBlt with a solid pattern: copy/combine the rectangle (sx, sy, w, h)
     * of 'src' onto (dx, dy, w, h) of this surface: dst = ROP3(P = pattern,
     * S = src pixel, D = dst).
     *
     *  - Without stretching; w and h <= 0 are no-ops.
     *  - Source pixels that lie outside 'src' are not drawn (the destination
     *    pixel is left unchanged). The clip list of 'src' is ignored.
     *  - The destination is clipped by the surface bounds and the clip list.
     *  - 'src' may be this surface and the rectangles may overlap: the result is
     *    as if the source had been copied first (use a temporary or choose the
     *    direction of the iteration).
     *  - Same format (bits per pixel and masks) and same palette are not
     *    required: when the formats differ the source pixel is converted to
     *    this format through its RGB value exactly like createConverted()
     *    (palette destination: nearest color; 1 bpp source: its palette).
     *    When the formats are equal the raw values are used and the fast paths
     *    (memcpy for SRCCOPY, word wise ROPs) are allowed.
     *  - A ROP3 that does not use the source (rasterRop3UsesSource() false)
     *    ignores 'src' (it may then be the same surface or even have a
     *    different format); this is the PatBlt case with a solid brush.
     *  - The mono/color rules of GDI (text and background color) and
     *    brushes with a pattern are NOT part of this function: rasterBlit.h adds a
     *    method taking a cRasterBlit parameter block.
     *
     * dx, dy - Destination top-left.
     * w, h   - Size of the block.
     * src    - The source surface.
     * sx, sy - Source top-left.
     * rop3   - A ROP3 code.
     * pattern- The raw P pixel of this surface.
     */
    void bitBlt(int32 dx, int32 dy, int32 w, int32 h,
                const cRasterSurface& src, int32 sx, int32 sy,
                uint32 rop3 = RASTER_SRCCOPY, pixelFormat pattern = 0);

    ////////////////////////////////////////////////////////////////////////
    // GDI blits with brushes and the mono/color rules (rasterBlit.h).
    // 'params' carries the brush or pattern pixel, its origin, the text and
    // background pixels, and the stretch mode. The source is 'src' (it may be
    // this surface: the overlap is resolved as if it were copied first).

    // PatBlt with the brush of 'params': dst = ROP3(P, 0, D) over 'rect'.
    void patBlt(const cRasterBlit& params, const cRasterRect& rect, uint32 rop3);

    // BitBlt: the block (sx, sy, w, h) of 'src' onto (dx, dy, w, h). w or h <= 0
    // draws nothing. Source pixels outside 'src' leave the destination alone.
    void blit(const cRasterBlit& params, int32 dx, int32 dy, int32 w, int32 h,
              const cRasterSurface& src, int32 sx, int32 sy, uint32 rop3);

    // StretchBlt. Negative extents mirror (dst pixel k of |dw| is the first of the
    // block for k = 0 and lies at dx, going left for dw < 0; the source is
    // mirrored by a negative sw). The merging modes of params.stretchMode apply.
    void stretchBlt(const cRasterBlit& params, int32 dx, int32 dy, int32 dw, int32 dh,
                    const cRasterSurface& src, int32 sx, int32 sy, int32 sw, int32 sh,
                    uint32 rop3);

    // MaskBlt: where the 1 bits of 'mask' (at mx, my) the foreground ROP applies,
    // elsewhere the background ROP. 'rop4' is the Win32 MAKEROP4 value.
    void maskBlt(const cRasterBlit& params, int32 dx, int32 dy, int32 w, int32 h,
                 const cRasterSurface& src, int32 sx, int32 sy,
                 const cRasterSurface& mask, int32 mx, int32 my, uint32 rop4);

    // TransparentBlt: a stretch (COLORONCOLOR) that skips the source pixels whose
    // RGB value equals 'transparent'.
    void transparentBlt(const cRasterBlit& params, int32 dx, int32 dy, int32 dw, int32 dh,
                        const cRasterSurface& src, int32 sx, int32 sy, int32 sw, int32 sh,
                        const color& transparent);

    ////////////////////////////////////////////////////////////////////////
    // Dirty rectangle (for the present step of a window surface)

    /*
     * The bounding box of everything changed by the clipped drawing functions,
     * pokePixel(), fillAll() and markDirty() since the last clearDirty(). It is
     * a conservative box (clipped pixels are not included, but a ROP that did
     * not change a pixel may be). Empty if nothing changed.
     */
    const cRasterRect& getDirty() const { return m_dirty; }

    // Reset the dirty rectangle to empty.
    void clearDirty() { m_dirty = cRasterRect(); }

    // Add a rectangle (clipped to the surface bounds) to the dirty rectangle.
    // For callers that changed the pixels through rowPtr()/bits().
    void markDirty(const cRasterRect& rect);

private:
    // Not copyable.
    cRasterSurface(const cRasterSurface&);
    cRasterSurface& operator = (const cRasterSurface&);

    // Implementation helpers (private members, free to choose) go here.

    // Members
    cRasterFormat m_format;
    uint32 m_width;
    uint32 m_height;
    // The lowest address of the pixel memory and its line distance
    uint8* m_bits;
    uint32 m_bytesPerLine;
    uint32 m_bufferSize;
    bool m_bottomUp;
    // true: m_storage owns the memory, m_bits points into it
    bool m_owned;
    cBuffer m_storage;
    // Palette (2^bpp entries for the palette formats, empty otherwise)
    cSArray<color> m_palette;
    // The clip list (disjoint rectangles inside the surface bounds)
    bool m_hasClip;
    cArray<cRasterRect> m_clip;
    // The dirty bounding box
    cRasterRect m_dirty;
};

#endif // __TBA_STL_VISION_RASTER_RASTERSURFACE_H
