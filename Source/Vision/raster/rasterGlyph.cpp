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
 * rasterGlyph.cpp
 *
 * Glyph sets and the CompositeGlyphs walk. The rules are in
 * rasterGlyph.h. The walk first turns the request into a list of placements (the
 * pen arithmetic, the origin offsets and the missing ids), then draws the placements
 * either one by one (direct) or through one accumulated mask (maskFormat given). All
 * the pixel arithmetic is rasterComposite()'s.
 *
 * The lean path (rasterGlyphFastPathEnable) does the same placements with the same row
 * kernels, without the per-placement setup of rasterComposite(): one set of rows per call,
 * the clip pieces taken as rasterComposite() takes them. It covers a solid OVER of an A8 or
 * A1 glyph onto an aligned A8R8G8B8 destination, and the accumulation of A8, A1 or ARGB
 * glyphs into an A8 or A1 mask. Every other case is the full path.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/rasterGlyph.h"
#include "Vision/raster/internal/rasterKernels.h"
#include "Vision/raster/internal/rasterInternal.h"

namespace {

// The lean glyph path (rasterGlyphFastPathEnable). On by default.
bool gGlyphFastPath = true;

// The packed bytes of one row of 'width' pixels in 'format' (0 for other formats).
uint32 packedRowBytes(RasterCompFormat format, uint32 width)
{
    switch (format)
    {
    case RASTER_COMP_A1:
        return (width + 7) / 8;
    case RASTER_COMP_A8:
        return width;
    case RASTER_COMP_A8R8G8B8:
        return 4 * width;
    default:
        return 0;
    }
}

bool isGlyphFormat(RasterCompFormat format)
{
    return (format == RASTER_COMP_A1) || (format == RASTER_COMP_A8) ||
           (format == RASTER_COMP_A8R8G8B8);
}

// A glyph as a mask (or a source) image with repeat NONE. Only read by the compositor,
// so the constness of the glyph's pixels is cast away here.
cRasterCompImage glyphImage(const cRasterGlyph& glyph, RasterCompFormat format, bool componentAlpha)
{
    cRasterCompImage img = cRasterCompImage::makeImage(const_cast<uint8*>(glyph.getBits()),
                                                       glyph.getWidth(), glyph.getHeight(),
                                                       (int32)glyph.getStride(), format,
                                                       RASTER_COMP_REPEAT_NONE);
    img.setComponentAlpha(componentAlpha);
    return img;
}

// A glyph that is drawn: its format and the top-left pixel in the destination.
struct cPlacement
{
    const cRasterGlyph* glyph;
    RasterCompFormat format;
    int32 left;
    int32 top;
};

cRasterRect placementRect(const cPlacement& p)
{
    return cRasterRect(p.left, p.top, p.left + (int32)p.glyph->getWidth(),
                       p.top + (int32)p.glyph->getHeight());
}

// The rows of the lean path. Allocated once per call and reused by every placement.
struct cLeanRows
{
    cArray<uint32> src;
    cArray<uint32> dst;
    cArray<uint8> alpha;
    cArray<cRasterRect> pieces;
};

bool hostLittleEndian()
{
    const uint32 one = 1;
    return *(const uint8*)&one == 1;
}

// The lean path for a solid OVER of a glyph onto an A8R8G8B8 destination, one placement:
// the clip pieces in order (as rasterComposite() takes them), each row composed in place
// with overMaskSolidRow(), the kernel the full path uses for the same case. An A8 glyph is
// its own alpha row; an A1 glyph is expanded to alpha bytes (0 or 255, as expandA1Row()).
void compositeSolidPlacement(cRasterCompImage& dst, uint32 solid, const cPlacement& p,
                             cLeanRows& rows, const cRasterKernels& kernels)
{
    cRasterRect area = placementRect(p);
    if (!area.intersect(cRasterRect(0, 0, (int32)dst.getWidth(), (int32)dst.getHeight())))
        return;
    rows.pieces.changeSize(0);
    if (dst.hasClip())
    {
        const cArray<cRasterRect>& clip = dst.getClip();
        for (uint32 i = 0; i < clip.getSize(); i++)
        {
            cRasterRect piece = clip[i];
            if (piece.intersect(area))
                rows.pieces.append(piece);
        }
    }
    else
    {
        rows.pieces.append(area);
    }
    const cRasterGlyph& glyph = *p.glyph;
    const uint32 gstride = glyph.getStride();
    const uint8* gbits = glyph.getBits();
    for (uint32 k = 0; k < rows.pieces.getSize(); k++)
    {
        const cRasterRect part = rows.pieces[k];
        const uint32 w = (uint32)(part.right - part.left);
        if (w == 0)
            continue;
        uint8* alpha = rows.alpha.getBuffer();
        for (int32 y = part.top; y < part.bottom; y++)
        {
            const uint8* grow = gbits + (uint64)gstride * (uint32)(y - p.top);
            const uint8* mask = NULL;
            if (p.format == RASTER_COMP_A8)
            {
                mask = grow + (part.left - p.left);
            }
            else
            {
                const uint32 first = (uint32)(part.left - p.left);
                for (uint32 i = 0; i < w; i++)
                {
                    const uint32 bit = first + i;
                    alpha[i] = ((grow[bit >> 3] >> (bit & 7)) & 1) ? 0xFF : 0;
                }
                mask = alpha;
            }
            uint32* d = (uint32*)(dst.getBits() + (int64)y * dst.getStride() + 4 * (int64)part.left);
            kernels.overMaskSolidRow(d, solid, mask, w);
        }
    }
}

// The lean path for one glyph added into an A8 or A1 accumulated mask: the rows are
// expanded into the reused rows, composed with the ADD kernel and packed back, which is the
// full path's arithmetic for the same placement (rasterComposite() with ADD, no mask).
// ox, oy: the placement origin in the accumulated mask.
void accumulateGlyph(cRasterCompImage& acc, const cPlacement& p, int32 ox, int32 oy,
                     cLeanRows& rows, const cRasterKernels& kernels)
{
    const cRasterGlyph& glyph = *p.glyph;
    const uint32 w = glyph.getWidth();
    const uint32 h = glyph.getHeight();
    const uint32 gstride = glyph.getStride();
    const uint8* gbits = glyph.getBits();
    const bool a1 = (acc.getFormat() == RASTER_COMP_A1);
    const int32 astride = acc.getStride();
    uint8* abits = acc.getBits();
    for (uint32 y = 0; y < h; y++)
    {
        const uint8* grow = gbits + (uint64)gstride * y;
        uint32* s = rows.src.getBuffer();
        switch (p.format)
        {
        case RASTER_COMP_A8:
            kernels.expandA8Row(s, grow, w);
            break;
        case RASTER_COMP_A1:
            kernels.expandA1Row(s, grow, 0, w);
            break;
        default:
            for (uint32 i = 0; i < w; i++)
            {
                const uint8* q = grow + 4 * (uint64)i;
                s[i] = (uint32)q[0] | ((uint32)q[1] << 8) | ((uint32)q[2] << 16) | ((uint32)q[3] << 24);
            }
            break;
        }
        uint8* arow = abits + (int64)(oy + (int32)y) * astride;
        uint32* d = rows.dst.getBuffer();
        if (a1)
        {
            kernels.expandA1Row(d, arow + (ox >> 3), (uint32)(ox & 7), w);
            kernels.composeRow(RASTER_PICT_ADD, d, s, NULL, false, w);
            kernels.packA1Row(arow + (ox >> 3), (uint32)(ox & 7), d, w);
        }
        else
        {
            kernels.expandA8Row(d, arow + ox, w);
            kernels.composeRow(RASTER_PICT_ADD, d, s, NULL, false, w);
            kernels.packA8Row(arow + ox, d, w);
        }
    }
}

} // namespace

void rasterGlyphFastPathEnable(bool enable)
{
    gGlyphFastPath = enable;
}

////////////////////////////////////////////////////////////////////////////
// cRasterGlyph

cRasterGlyph::cRasterGlyph() :
    m_id(0),
    m_width(0),
    m_height(0),
    m_x(0),
    m_y(0),
    m_xOff(0),
    m_yOff(0),
    m_stride(0)
{
}

////////////////////////////////////////////////////////////////////////////
// cRasterGlyphSet

cRasterGlyphSet::cRasterGlyphSet(RasterCompFormat format) :
    m_format(format)
{
    if (!isGlyphFormat(format))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
}

uint32 cRasterGlyphSet::lowerBound(uint32 id) const
{
    uint32 lo = 0;
    uint32 hi = m_glyphs.getSize();
    while (lo < hi)
    {
        uint32 mid = lo + (hi - lo) / 2;
        if (m_glyphs[mid].getId() < id)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

void cRasterGlyphSet::addGlyph(uint32 id, uint32 width, uint32 height,
                               int32 originX, int32 originY, int32 advanceX, int32 advanceY,
                               const uint8* data, uint32 stride)
{
    const uint32 rowBytes = packedRowBytes(m_format, width);
    const bool empty = (width == 0) || (height == 0);
    if (!empty && ((data == NULL) || (stride < rowBytes)))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    cRasterGlyph glyph;
    glyph.m_id = id;
    glyph.m_width = width;
    glyph.m_height = height;
    glyph.m_x = originX;
    glyph.m_y = originY;
    glyph.m_xOff = advanceX;
    glyph.m_yOff = advanceY;
    glyph.m_stride = rowBytes;
    if (!empty)
    {
        // Copy the rows without their padding.
        glyph.m_bits.changeSize(rowBytes * height);
        uint8* bits = glyph.m_bits.getBuffer();
        for (uint32 y = 0; y < height; y++)
            cOS::memcpy(bits + (uint64)rowBytes * y, data + (uint64)stride * y, rowBytes);
    }

    uint32 i = lowerBound(id);
    if ((i < m_glyphs.getSize()) && (m_glyphs[i].getId() == id))
        m_glyphs[i] = glyph;
    else
        m_glyphs.insert(i, glyph);
}

bool cRasterGlyphSet::freeGlyphs(const uint32* ids, uint32 count)
{
    for (uint32 i = 0; i < count; i++)
    {
        if (findGlyph(ids[i]) == NULL)
            return false;
    }
    for (uint32 i = 0; i < count; i++)
    {
        uint32 k = lowerBound(ids[i]);
        // A repeated id in the list is already gone the second time.
        if ((k < m_glyphs.getSize()) && (m_glyphs[k].getId() == ids[i]))
            m_glyphs.remove(k);
    }
    return true;
}

const cRasterGlyph* cRasterGlyphSet::findGlyph(uint32 id) const
{
    uint32 i = lowerBound(id);
    if ((i < m_glyphs.getSize()) && (m_glyphs[i].getId() == id))
        return &m_glyphs[i];
    return NULL;
}

////////////////////////////////////////////////////////////////////////////
// CompositeGlyphs

uint32 rasterCompositeGlyphs(RasterPictOp op,
                             const cRasterCompImage& src, int32 srcX, int32 srcY,
                             cRasterCompImage& dst, int32 dstX, int32 dstY,
                             const cRasterGlyphSet* glyphSet,
                             const RasterCompFormat* maskFormat,
                             const RasterGlyphElt* elts, uint32 eltCount)
{
    if (!rasterPictOpSupported((uint32)op) || dst.isSolid())
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    if ((maskFormat != NULL) && (*maskFormat != RASTER_COMP_A8) &&
        (*maskFormat != RASTER_COMP_A1) && (*maskFormat != RASTER_COMP_A8R8G8B8))
    {
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);
    }
    if ((elts == NULL) && (eltCount != 0))
        XSTL_THROW(cException, EXCEPTION_FORMAT_ERROR);

    // Pass 1: the pen walk. A missing id draws nothing and does not move the pen.
    cArray<cPlacement> placements;
    const cRasterGlyphSet* set = glyphSet;
    int32 penX = dstX;
    int32 penY = dstY;
    for (uint32 e = 0; e < eltCount; e++)
    {
        const RasterGlyphElt& elt = elts[e];
        if (elt.isSwitch)
        {
            set = elt.set;
            continue;
        }
        penX += elt.deltaX;
        penY += elt.deltaY;
        for (uint32 i = 0; i < elt.count; i++)
        {
            const cRasterGlyph* glyph = (set != NULL) ? set->findGlyph(elt.ids[i]) : NULL;
            if (glyph == NULL)
                continue;
            cPlacement p;
            p.glyph = glyph;
            p.format = set->getFormat();
            p.left = penX - glyph->getOriginX();
            p.top = penY - glyph->getOriginY();
            // Zero-size glyphs draw nothing but still advance the pen below.
            if ((glyph->getWidth() != 0) && (glyph->getHeight() != 0))
                placements.append(p);
            penX += glyph->getAdvanceX();
            penY += glyph->getAdvanceY();
        }
    }

    // Pass 2a: direct. Each glyph is its own mask, composited in order. The lean path takes
    // a solid OVER onto an aligned A8R8G8B8 destination, for the A8 and A1 glyphs.
    if (maskFormat == NULL)
    {
        const bool lean = gGlyphFastPath && (op == RASTER_PICT_OVER) && src.isSolid() &&
                          (dst.getFormat() == RASTER_COMP_A8R8G8B8) && hostLittleEndian() &&
                          (dst.getBits() != NULL) && (((uint64)dst.getBits() & 3) == 0) &&
                          ((dst.getStride() & 3) == 0);
        cLeanRows rows;
        const cRasterKernels& kernels = rasterKernels();
        if (lean)
        {
            uint32 maxWidth = 0;
            for (uint32 k = 0; k < placements.getSize(); k++)
                if (placements[k].glyph->getWidth() > maxWidth)
                    maxWidth = placements[k].glyph->getWidth();
            rows.alpha.changeSize(maxWidth);
        }
        for (uint32 k = 0; k < placements.getSize(); k++)
        {
            const cPlacement& p = placements[k];
            if (lean && (p.format != RASTER_COMP_A8R8G8B8))
            {
                compositeSolidPlacement(dst, src.getSolid(), p, rows, kernels);
                continue;
            }
            const bool argb = (p.format == RASTER_COMP_A8R8G8B8);
            cRasterCompImage mask = glyphImage(*p.glyph, p.format, argb);
            rasterComposite(op, src, srcX - dstX + p.left, srcY - dstY + p.top,
                            &mask, 0, 0, dst, p.left, p.top,
                            p.glyph->getWidth(), p.glyph->getHeight());
        }
        return placements.getSize();
    }

    // Pass 2b: accumulated. The glyphs are added into one mask of the union bounds,
    // which is then composited once.
    if (placements.getSize() == 0)
        return 0;
    cRasterRect area = placementRect(placements[0]);
    bool allArgb = true;
    for (uint32 k = 0; k < placements.getSize(); k++)
    {
        area.unite(placementRect(placements[k]));
        if (placements[k].format != RASTER_COMP_A8R8G8B8)
            allArgb = false;
    }
    const RasterCompFormat format = *maskFormat;
    const uint32 width = (uint32)(area.right - area.left);
    const uint32 height = (uint32)(area.bottom - area.top);
    const uint32 stride = packedRowBytes(format, width);
    cArray<uint8> buffer;
    buffer.changeSize(stride * height);
    uint8* bits = buffer.getBuffer();
    for (uint32 i = 0; i < stride * height; i++)
        bits[i] = 0;
    cRasterCompImage accumulated = cRasterCompImage::makeImage(bits, width, height,
                                                               (int32)stride, format,
                                                               RASTER_COMP_REPEAT_NONE);
    if (gGlyphFastPath && ((format == RASTER_COMP_A8) || (format == RASTER_COMP_A1)))
    {
        // The lean path: one set of rows for the whole call.
        cLeanRows rows;
        uint32 maxWidth = 0;
        for (uint32 k = 0; k < placements.getSize(); k++)
            if (placements[k].glyph->getWidth() > maxWidth)
                maxWidth = placements[k].glyph->getWidth();
        rows.src.changeSize(maxWidth);
        rows.dst.changeSize(maxWidth);
        const cRasterKernels& kernels = rasterKernels();
        for (uint32 k = 0; k < placements.getSize(); k++)
        {
            const cPlacement& p = placements[k];
            accumulateGlyph(accumulated, p, p.left - area.left, p.top - area.top, rows, kernels);
        }
    }
    else
    {
        for (uint32 k = 0; k < placements.getSize(); k++)
        {
            const cPlacement& p = placements[k];
            cRasterCompImage glyph = glyphImage(*p.glyph, p.format, false);
            rasterComposite(RASTER_PICT_ADD, glyph, 0, 0, NULL, 0, 0,
                            accumulated, p.left - area.left, p.top - area.top,
                            p.glyph->getWidth(), p.glyph->getHeight());
        }
    }

    // Component alpha only when the mask is ARGB and every glyph has its own channels.
    accumulated.setComponentAlpha((format == RASTER_COMP_A8R8G8B8) && allArgb);
    rasterComposite(op, src, srcX - dstX + area.left, srcY - dstY + area.top,
                    &accumulated, 0, 0, dst, area.left, area.top, width, height);
    return placements.getSize();
}
