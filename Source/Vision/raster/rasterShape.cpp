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
 * rasterShape.cpp
 *
 * Implementation of the shapes (see rasterShape.h).
 *
 * Interior: cRasterRegion. Outline: the polyline functions on the
 * integer path of the shape. Fill and outline use the ROP2; the fill excludes
 * the outline pixels, so every pixel is drawn once.
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterShape.h"
#include "Vision/raster/rasterBlit.h"


// Coordinates beyond this magnitude are refused by the Bezier flattening.
#define RASTER_BEZIER_MAX_COORD (1 << 20)

// Maximum number of segments of one flattened cubic.
#define RASTER_BEZIER_MAX_SEGMENTS 64

static int64 floorDiv64(int64 a, int64 b)
{
    int64 q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0)))
        q--;
    return q;
}

static bool samePoint(const cRasterPoint& a, const cRasterPoint& b)
{
    return (a.x == b.x) && (a.y == b.y);
}

// True if the style has a brush (solid, hatch or pattern).
static bool hasBrush(const cRasterShapeStyle& style)
{
    return style.brush != NULL;
}

// The brush of the style as a blit parameter block
static cRasterBlit shapeBlit(const cRasterShapeStyle& style)
{
    cRasterBlit blit;
    blit.brush = style.brush;
    blit.brushOriginX = style.brushOriginX;
    blit.brushOriginY = style.brushOriginY;
    blit.textColor = style.textPixel;
    blit.bkColor = style.bkPixel;
    blit.bkMode = style.bkMode;
    return blit;
}

// True if the style has a pen that draws (a PS_NULL pen is the same as no pen).
static bool hasPen(const cRasterShapeStyle& style)
{
    return (style.pen != NULL) &&
           ((style.pen->style & RASTER_PS_STYLE_MASK) != RASTER_PS_NULL);
}

// True if the ROP2 result does not depend on the destination (values out of
// range are COPYPEN, as in rasterRop2Eval).
static bool ropIgnoresDst(uint32 rop2)
{
    return (rop2 == RASTER_R2_BLACK) || (rop2 == RASTER_R2_NOTCOPYPEN) ||
           (rop2 == RASTER_R2_COPYPEN) || (rop2 == RASTER_R2_WHITE) ||
           (rop2 < RASTER_R2_BLACK) || (rop2 > RASTER_R2_WHITE);
}

/*
 * One outline path of a shape: integer points, closed or open. A shape has
 * one path (Polygon has one per contour).
 */
class cShapePath
{
public:
    cShapePath() : closed(false) {}
    cArray<cRasterPoint> points;
    bool closed;
};

// Fill every pixel of the region with the brush, combined by the ROP2.
static void fillRegion(cRasterSurface& dst, const cRasterShapeStyle& style,
                       const cRasterRegion& region)
{
    rasterBrushFillRegion(dst, shapeBlit(style), region, style.rop2);
}

// Degenerate outlines (a shape at most 2 pixels wide or high): every pixel of
// the region is on the boundary, so each is drawn once with the pen colour.
static void strokeRegionPixels(cRasterSurface& dst, const cRasterShapeStyle& style,
                               const cRasterRegion& region)
{
    for (uint32 b = 0; b < region.getBandCount(); b++)
    {
        const cRasterBand& band = region.getBand(b);
        for (int32 y = band.top; y < band.bottom; y++)
        {
            for (uint32 s = 0; s < band.spans.getSize(); s++)
                dst.hline(band.spans[s].left, band.spans[s].right, y,
                          style.pen->color, style.rop2);
        }
    }
}

/*
 * Stroke an integer path, moved by (dx, dy), with 'pen'. Consecutive equal
 * points are removed first: a zero length segment draws nothing, which would
 * drop the joint pixel. A closed path gets its first point appended, so it
 * returns to its start (the polyline excludes the end pixel of each
 * segment).
 */
static void strokePath(cRasterSurface& dst, const cRasterPen& pen, uint32 rop2,
                       uint32 bkMode, pixelFormat bkPixel,
                       const cShapePath& path, int32 dx, int32 dy)
{
    cArray<cRasterPoint> pts;
    for (uint32 k = 0; k < path.points.getSize(); k++)
    {
        cRasterPoint p(path.points[k].x + dx, path.points[k].y + dy);
        if ((pts.getSize() == 0) || !samePoint(pts[pts.getSize() - 1], p))
            pts.append(p);
    }
    if (path.closed && (pts.getSize() > 1) && samePoint(pts[pts.getSize() - 1], pts[0]))
        pts.changeSize(pts.getSize() - 1);
    if (path.closed && (pts.getSize() > 1))
        pts.append(pts[0]);
    if (pts.getSize() < 2)
        return;

    cRasterLineState state;
    state.setBackground(bkMode, bkPixel);
    rasterPolyline(dst, state, pen, &pts[0], pts.getSize(), rop2);
}

/*
 * Fill the pixels of the region that the outline does not cover. The outline
 * is stroked with a solid copy of the pen (the gaps of a styled pen belong to
 * the outline too) into an 8 bpp mask over the region box clipped to the
 * surface clip box, so every pixel of the shape gets the ROP2 exactly once.
 * The coordinates of the paths are bounded by the region limits (2^29), so the
 * move into the mask does not overflow.
 */
static void fillRegionOutside(cRasterSurface& dst, const cRasterShapeStyle& style,
                              const cRasterRegion& region, const cArray<cShapePath>& paths)
{
    cRasterRect box = region.getBox();
    if (!box.intersect(dst.getClipBounds()))
        return;
    cRasterSurface mask;
    mask.createOwned((uint32)(box.right - box.left), (uint32)(box.bottom - box.top),
                     cRasterFormat::makePalette(8));
    cRasterPen solid = *style.pen;
    solid.style = (solid.style & ~(uint32)RASTER_PS_STYLE_MASK) | RASTER_PS_SOLID;
    solid.color = 1;
    for (uint32 k = 0; k < paths.getSize(); k++)
        strokePath(mask, solid, RASTER_R2_COPYPEN, RASTER_TRANSPARENT, 0, paths[k],
                   -box.left, -box.top);

    cRasterBlit blit = shapeBlit(style);
    for (uint32 b = 0; b < region.getBandCount(); b++)
    {
        const cRasterBand& band = region.getBand(b);
        int32 y0 = (band.top > box.top) ? band.top : box.top;
        int32 y1 = (band.bottom < box.bottom) ? band.bottom : box.bottom;
        for (int32 y = y0; y < y1; y++)
        {
            const uint8* row = mask.rowPtr((uint32)(y - box.top));
            for (uint32 s = 0; s < band.spans.getSize(); s++)
            {
                int32 a = (band.spans[s].left > box.left) ? band.spans[s].left : box.left;
                int32 e = (band.spans[s].right < box.right) ? band.spans[s].right : box.right;
                int32 x = a;
                while (x < e)
                {
                    if (row[x - box.left] != 0)
                    {
                        x++;
                        continue;
                    }
                    int32 start = x;
                    while ((x < e) && (row[x - box.left] == 0))
                        x++;
                    rasterBrushFillSpan(dst, blit, start, x, y, style.rop2);
                }
            }
        }
    }
}

/*
 * Draw a shape: the interior with the brush, then the outline with the pen,
 * both with the ROP2 of the style. Every pixel is drawn once: when a pen is
 * present the interior excludes the outline pixels (for the ROP2s that do not
 * read the destination, fill-then-outline gives the same pixels and needs no
 * mask). 'degenerate' means every pixel of 'interior' is on the outline.
 */
static void drawShape(cRasterSurface& dst, const cRasterShapeStyle& style,
                      const cRasterRegion& interior, const cArray<cShapePath>& paths,
                      bool degenerate)
{
    bool pen = hasPen(style);
    if (hasBrush(style) && !(pen && degenerate))
    {
        if (!pen || ropIgnoresDst(style.rop2))
            fillRegion(dst, style, interior);
        else
            fillRegionOutside(dst, style, interior, paths);
    }
    if (!pen)
        return;
    if (degenerate)
    {
        strokeRegionPixels(dst, style, interior);
        return;
    }
    for (uint32 k = 0; k < paths.getSize(); k++)
        strokePath(dst, *style.pen, style.rop2, style.bkMode, style.bkPixel, paths[k], 0, 0);
}

/*
 * PS_INSIDEFRAME with a wide geometric pen: the box of the figure shrinks so
 * that the centred stroke stays inside the original box (the stroke of width
 * w covers the columns x - w/2 .. x + (w+1)/2 - 1 of a path column x). A box
 * narrower than the pen is not shrunk (the stroke is centred).
 */
static void insideFrame(const cRasterShapeStyle& style,
                        int32& l, int32& t, int32& r, int32& b)
{
    if (!hasPen(style) || !style.pen->isWide() ||
        ((style.pen->style & RASTER_PS_STYLE_MASK) != RASTER_PS_INSIDEFRAME))
        return;
    int64 w = style.pen->width;
    int64 nl = (int64)l + w / 2;
    int64 nt = (int64)t + w / 2;
    int64 nr = (int64)r - (w - 1) / 2;
    int64 nb = (int64)b - (w - 1) / 2;
    if ((nr - nl < 1) || (nb - nt < 1))
        return;
    l = (int32)nl;
    t = (int32)nt;
    r = (int32)nr;
    b = (int32)nb;
}

/*
 * The boundary of a region with one span per row (ellipse, round rectangle):
 * the left end of every row going down, then the right end of every row going
 * up. Visually this is counterclockwise, the direction of RASTER_AD_COUNTERCLOCKWISE.
 */
static void regionLoop(const cRasterRegion& region, cArray<cRasterPoint>& loop)
{
    cArray<cRasterPoint> rights;
    for (uint32 b = 0; b < region.getBandCount(); b++)
    {
        const cRasterBand& band = region.getBand(b);
        if (band.spans.getSize() == 0)
            continue;
        const cRasterSpan& first = band.spans[0];
        const cRasterSpan& last = band.spans[band.spans.getSize() - 1];
        for (int32 y = band.top; y < band.bottom; y++)
        {
            loop.append(cRasterPoint(first.left, y));
            rights.append(cRasterPoint(last.right - 1, y));
        }
    }
    for (uint32 k = rights.getSize(); k > 0; k--)
        loop.append(rights[k - 1]);
}

/*
 * Pseudo angle of the vector (x, y) in math orientation (y up), in [0, 4):
 * monotone in the polar angle, computed with IEEE basic operations only.
 */
static double pseudoAngle(double x, double y)
{
    double ax = (x < 0) ? -x : x;
    double ay = (y < 0) ? -y : y;
    double d = ax + ay;
    if (d == 0)
        return 0.0;
    double r = y / d;
    if (x >= 0)
        return (r < 0) ? (4.0 + r) : r;
    return 2.0 - r;
}

/*
 * Angle of a screen-space vector (y grows downwards). The loop order is
 * increasing in this angle, so counterclockwise on the screen.
 */
static double screenAngle(double dx, double dy)
{
    return pseudoAngle(dx, -dy);
}

/*
 * Index of the loop point whose direction from the box centre is closest to the
 * pseudo angle 'target'. Centre and points are doubled so that they stay
 * integers: the centre is ((l+r), (t+b)), a pixel centre is (2x+1, 2y+1). Ties
 * keep the first index.
 */
static uint32 radialIndex(const cArray<cRasterPoint>& loop, int64 cx2, int64 cy2,
                          double target)
{
    uint32 best = 0;
    double bestDist = 5.0;
    for (uint32 k = 0; k < loop.getSize(); k++)
    {
        double a = screenAngle((double)(2 * (int64)loop[k].x + 1 - cx2),
                               (double)(2 * (int64)loop[k].y + 1 - cy2));
        double d = (a > target) ? (a - target) : (target - a);
        if (d > 2.0)
            d = 4.0 - d;
        if (d < bestDist)
        {
            bestDist = d;
            best = k;
        }
    }
    return best;
}

/*
 * The arc of the loop from index 'ks' to index 'ke' in the given direction.
 * 'full' takes every loop point once, starting at 'ks'.
 */
static void arcPath(const cArray<cRasterPoint>& loop, uint32 ks, uint32 ke,
                    bool ccw, bool full, cArray<cRasterPoint>& out)
{
    uint32 n = loop.getSize();
    if (n == 0)
        return;
    uint32 k = ks;
    out.append(loop[k]);
    if (full)
    {
        for (uint32 i = 1; i < n; i++)
        {
            k = ccw ? ((k + 1) % n) : ((k + n - 1) % n);
            out.append(loop[k]);
        }
        return;
    }
    while (k != ke)
    {
        k = ccw ? ((k + 1) % n) : ((k + n - 1) % n);
        out.append(loop[k]);
    }
}

// Normalize a box (GDI accepts inverted coordinates).
static void normalizeBox(int32& l, int32& t, int32& r, int32& b)
{
    if (l > r)
    {
        int32 tmp = l;
        l = r;
        r = tmp;
    }
    if (t > b)
    {
        int32 tmp = t;
        t = b;
        b = tmp;
    }
}

// A closed path made of the loop.
static void loopPaths(const cArray<cRasterPoint>& loop, cArray<cShapePath>& paths)
{
    cShapePath path;
    path.points = loop;
    path.closed = true;
    paths.append(path);
}

////////////////////////////////////////////////////////////////////////////
// Rectangle, RoundRect, Ellipse

void rasterRectangle(cRasterSurface& dst, const cRasterShapeStyle& style,
                     int32 left, int32 top, int32 right, int32 bottom)
{
    normalizeBox(left, top, right, bottom);
    if ((right <= left) || (bottom <= top))
        return;

    if (!hasPen(style))
    {
        // Null pen: the filled rectangle is one pixel smaller in width and
        // height (documented in the Win32 Rectangle remarks).
        if (hasBrush(style))
            rasterBrushFillRect(dst, shapeBlit(style),
                                cRasterRect(left, top, right - 1, bottom - 1), style.rop2);
        return;
    }

    insideFrame(style, left, top, right, bottom);
    if (((right - left) == 1) || ((bottom - top) == 1))
    {
        // One pixel wide or high: every pixel is on the outline (no fill).
        for (int32 y = top; y < bottom; y++)
            dst.hline(left, right, y, style.pen->color, style.rop2);
        return;
    }

    // The interior excludes the outline: a stroke of width w on the path
    // column x covers x - w/2 .. x + (w+1)/2 - 1 (the stroke rules of rasterStroke.cpp), the same
    // for rows; a cosmetic pen is 1 wide.
    if (hasBrush(style))
    {
        int64 w = style.pen->isWide() ? (int64)style.pen->width : 1;
        int64 il = (int64)left + (w + 1) / 2;
        int64 it = (int64)top + (w + 1) / 2;
        int64 ir = (int64)right - 1 - w / 2;
        int64 ib = (int64)bottom - 1 - w / 2;
        if ((il < ir) && (it < ib))
            rasterBrushFillRect(dst, shapeBlit(style),
                                cRasterRect((int32)il, (int32)it, (int32)ir, (int32)ib),
                                style.rop2);
    }

    cShapePath path;
    path.closed = true;
    path.points.append(cRasterPoint(left, top));
    path.points.append(cRasterPoint(right - 1, top));
    path.points.append(cRasterPoint(right - 1, bottom - 1));
    path.points.append(cRasterPoint(left, bottom - 1));
    strokePath(dst, *style.pen, style.rop2, style.bkMode, style.bkPixel, path, 0, 0);
}

void rasterRoundRect(cRasterSurface& dst, const cRasterShapeStyle& style,
                     int32 left, int32 top, int32 right, int32 bottom,
                     int32 ellipseWidth, int32 ellipseHeight)
{
    normalizeBox(left, top, right, bottom);
    if ((right <= left) || (bottom <= top))
        return;
    insideFrame(style, left, top, right, bottom);
    // Negative corner sizes are their absolute values (the box limits them).
    int64 ew = (ellipseWidth < 0) ? -(int64)ellipseWidth : (int64)ellipseWidth;
    int64 eh = (ellipseHeight < 0) ? -(int64)ellipseHeight : (int64)ellipseHeight;
    if (ew > 0x7FFFFFFF)
        ew = 0x7FFFFFFF;
    if (eh > 0x7FFFFFFF)
        eh = 0x7FFFFFFF;
    cRasterRegion region;
    int type = region.setRoundRect(left, top, right, bottom, (int32)ew, (int32)eh);
    if ((type == RASTER_NULLREGION) || (type == RASTER_REGION_ERROR))
        return;

    bool degenerate = ((right - left) <= 2) || ((bottom - top) <= 2);
    cArray<cShapePath> paths;
    if (!degenerate)
    {
        cArray<cRasterPoint> loop;
        regionLoop(region, loop);
        loopPaths(loop, paths);
    }
    drawShape(dst, style, region, paths, degenerate);
}

void rasterEllipse(cRasterSurface& dst, const cRasterShapeStyle& style,
                   int32 left, int32 top, int32 right, int32 bottom)
{
    normalizeBox(left, top, right, bottom);
    if ((right <= left) || (bottom <= top))
        return;
    insideFrame(style, left, top, right, bottom);
    cRasterRegion region;
    int type = region.setEllipse(left, top, right, bottom);
    if ((type == RASTER_NULLREGION) || (type == RASTER_REGION_ERROR))
        return;

    bool degenerate = ((right - left) <= 2) || ((bottom - top) <= 2);
    cArray<cShapePath> paths;
    if (!degenerate)
    {
        cArray<cRasterPoint> loop;
        regionLoop(region, loop);
        loopPaths(loop, paths);
    }
    drawShape(dst, style, region, paths, degenerate);
}

////////////////////////////////////////////////////////////////////////////
// Arc, Chord, Pie

/*
 * Common part of Arc/Chord/Pie: the ellipse region of the (normalized) box,
 * and the arc points between the two radials. Returns false if nothing is
 * drawn. 'full' is set when the arc is the whole ellipse: the two radials have
 * the same direction, or they select the same loop point and the arc in
 * 'direction' from the start radial to the end radial is longer than half a
 * turn. 'insideFrameBox' applies PS_INSIDEFRAME (Chord, Pie).
 */
static bool arcOf(const cRasterShapeStyle& style, bool insideFrameBox,
                  cRasterRegion& region, cArray<cRasterPoint>& arc,
                  bool& degenerate, bool& full,
                  int32& left, int32& top, int32& right, int32& bottom,
                  int32 xStart, int32 yStart, int32 xEnd, int32 yEnd,
                  uint32 direction)
{
    normalizeBox(left, top, right, bottom);
    if ((right <= left) || (bottom <= top))
        return false;
    if (insideFrameBox)
        insideFrame(style, left, top, right, bottom);
    int type = region.setEllipse(left, top, right, bottom);
    if ((type == RASTER_NULLREGION) || (type == RASTER_REGION_ERROR))
        return false;
    degenerate = ((right - left) <= 2) || ((bottom - top) <= 2);
    full = false;
    if (degenerate)
        return true;

    cArray<cRasterPoint> loop;
    regionLoop(region, loop);
    int64 cx2 = (int64)left + right;
    int64 cy2 = (int64)top + bottom;
    double as = screenAngle((double)(2 * (int64)xStart - cx2), (double)(2 * (int64)yStart - cy2));
    double ae = screenAngle((double)(2 * (int64)xEnd - cx2), (double)(2 * (int64)yEnd - cy2));
    bool ccw = (direction != RASTER_AD_CLOCKWISE);
    uint32 ks = radialIndex(loop, cx2, cy2, as);
    uint32 ke = radialIndex(loop, cx2, cy2, ae);
    full = (as == ae);
    if (!full && (ks == ke))
    {
        double sweep = ccw ? (ae - as) : (as - ae);
        if (sweep < 0)
            sweep += 4.0;
        full = (sweep > 2.0);
    }
    arcPath(loop, ks, ke, ccw, full, arc);
    return true;
}

void rasterArc(cRasterSurface& dst, const cRasterShapeStyle& style,
               int32 left, int32 top, int32 right, int32 bottom,
               int32 xStart, int32 yStart, int32 xEnd, int32 yEnd,
               uint32 direction)
{
    if (!hasPen(style))
        return;
    cRasterRegion region;
    cArray<cRasterPoint> arc;
    bool degenerate = false;
    bool full = false;
    if (!arcOf(style, false, region, arc, degenerate, full, left, top, right, bottom,
               xStart, yStart, xEnd, yEnd, direction))
        return;
    if (degenerate)
    {
        strokeRegionPixels(dst, style, region);
        return;
    }
    cShapePath path;
    path.points = arc;
    path.closed = full;
    strokePath(dst, *style.pen, style.rop2, style.bkMode, style.bkPixel, path, 0, 0);
}

void rasterChord(cRasterSurface& dst, const cRasterShapeStyle& style,
                 int32 left, int32 top, int32 right, int32 bottom,
                 int32 xStart, int32 yStart, int32 xEnd, int32 yEnd,
                 uint32 direction)
{
    cRasterRegion region;
    cArray<cRasterPoint> arc;
    bool degenerate = false;
    bool full = false;
    if (!arcOf(style, true, region, arc, degenerate, full, left, top, right, bottom,
               xStart, yStart, xEnd, yEnd, direction))
        return;
    cArray<cShapePath> paths;
    if (degenerate)
    {
        // Every pixel of a 1 or 2 pixel figure is on its outline.
        drawShape(dst, style, region, paths, true);
        return;
    }

    // The interior is the polygon of the arc points (closed by the chord);
    // equal radials give the complete ellipse.
    cRasterRegion piece;
    if ((arc.getSize() < 3) ||
        (piece.setPolygon(&arc[0], arc.getSize(), RASTER_ALTERNATE) == RASTER_REGION_ERROR))
        piece.setEmpty();
    cShapePath path;
    path.points = arc;
    path.closed = true;
    paths.append(path);
    drawShape(dst, style, piece, paths, false);
}

void rasterPie(cRasterSurface& dst, const cRasterShapeStyle& style,
               int32 left, int32 top, int32 right, int32 bottom,
               int32 xStart, int32 yStart, int32 xEnd, int32 yEnd,
               uint32 direction)
{
    cRasterRegion region;
    cArray<cRasterPoint> arc;
    bool degenerate = false;
    bool full = false;
    if (!arcOf(style, true, region, arc, degenerate, full, left, top, right, bottom,
               xStart, yStart, xEnd, yEnd, direction))
        return;
    cArray<cShapePath> paths;
    if (degenerate)
    {
        drawShape(dst, style, region, paths, true);
        return;
    }

    // The centre of the (normalized, inside-frame) box: floor((l+r)/2), floor((t+b)/2).
    cRasterPoint centre((int32)floorDiv64((int64)left + right, 2),
                        (int32)floorDiv64((int64)top + bottom, 2));

    // Outline: centre -> arc -> centre. Equal radials: the complete ellipse
    // and the radial to the start point.
    cShapePath path;
    path.points.append(centre);
    for (uint32 k = 0; k < arc.getSize(); k++)
        path.points.append(arc[k]);
    if (full)
        path.points.append(arc[0]);
    path.points.append(centre);
    path.closed = false;

    cRasterRegion piece;
    if ((path.points.getSize() < 4) ||
        (piece.setPolygon(&path.points[0], path.points.getSize() - 1, RASTER_ALTERNATE) ==
         RASTER_REGION_ERROR))
        piece.setEmpty();
    paths.append(path);
    drawShape(dst, style, piece, paths, false);
}

////////////////////////////////////////////////////////////////////////////
// Polygons

void rasterPolygon(cRasterSurface& dst, const cRasterShapeStyle& style,
                   const cRasterPoint* points, uint32 count, RasterPolyFillMode mode)
{
    if ((points == NULL) || (count < 3))
        return;
    uint32 contour = count;
    rasterPolyPolygon(dst, style, points, &contour, 1, mode);
}

void rasterPolyPolygon(cRasterSurface& dst, const cRasterShapeStyle& style,
                       const cRasterPoint* points, const uint32* counts,
                       uint32 polyCount, RasterPolyFillMode mode)
{
    if ((points == NULL) || (counts == NULL) || (polyCount == 0))
        return;

    // setPolyPolygon refuses a point total that does not fit 32 bits, so the
    // offsets below do not wrap.
    cRasterRegion region;
    if (region.setPolyPolygon(points, counts, polyCount, mode) == RASTER_REGION_ERROR)
        return;

    cArray<cShapePath> paths;
    uint32 base = 0;
    for (uint32 c = 0; c < polyCount; c++)
    {
        uint32 n = counts[c];
        if (n >= 3)
        {
            cShapePath path;
            path.closed = true;
            for (uint32 k = 0; k < n; k++)
                path.points.append(points[base + k]);
            paths.append(path);
        }
        base += n;
    }
    drawShape(dst, style, region, paths, false);
}

////////////////////////////////////////////////////////////////////////////
// Bezier curves

bool rasterFlattenBezier(const cRasterPoint& p0, const cRasterPoint& p1,
                         const cRasterPoint& p2, const cRasterPoint& p3,
                         cArray<cRasterPoint>& out)
{
    const cRasterPoint* p[4] = { &p0, &p1, &p2, &p3 };
    for (uint32 k = 0; k < 4; k++)
    {
        if ((p[k]->x > RASTER_BEZIER_MAX_COORD) || (p[k]->x < -RASTER_BEZIER_MAX_COORD) ||
            (p[k]->y > RASTER_BEZIER_MAX_COORD) || (p[k]->y < -RASTER_BEZIER_MAX_COORD))
            return false;
    }

    int64 len = 0;
    for (uint32 k = 0; k < 3; k++)
    {
        int64 dx = (int64)p[k + 1]->x - p[k]->x;
        int64 dy = (int64)p[k + 1]->y - p[k]->y;
        len += (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
    }
    int64 n = 1 + len / 8;
    if (n > RASTER_BEZIER_MAX_SEGMENTS)
        n = RASTER_BEZIER_MAX_SEGMENTS;

    // B(i/n) = (w0 P0 + w1 P1 + w2 P2 + w3 P3) / n^3 with integer weights.
    int64 d = n * n * n;
    for (int64 i = 1; i <= n; i++)
    {
        int64 u = n - i;
        int64 v = i;
        int64 w[4] = { u * u * u, 3 * u * u * v, 3 * u * v * v, v * v * v };
        int64 xs = 0;
        int64 ys = 0;
        for (uint32 k = 0; k < 4; k++)
        {
            xs += w[k] * p[k]->x;
            ys += w[k] * p[k]->y;
        }
        int32 x = (int32)floorDiv64(xs + d / 2, d);
        int32 y = (int32)floorDiv64(ys + d / 2, d);
        out.append(cRasterPoint(x, y));
    }
    return true;
}

void rasterPolyBezier(cRasterSurface& dst, const cRasterShapeStyle& style,
                      const cRasterPoint* points, uint32 count)
{
    if ((points == NULL) || (count < 4) || (((count - 1) % 3) != 0) || !hasPen(style))
        return;
    cShapePath path;
    path.points.append(points[0]);
    for (uint32 k = 1; k + 2 < count; k += 3)
    {
        if (!rasterFlattenBezier(points[k - 1], points[k], points[k + 1], points[k + 2],
                                 path.points))
            return;
    }
    strokePath(dst, *style.pen, style.rop2, style.bkMode, style.bkPixel, path, 0, 0);
}

void rasterPolyBezierTo(cRasterSurface& dst, cRasterLineState& state,
                        const cRasterShapeStyle& style,
                        const cRasterPoint* points, uint32 count)
{
    if ((points == NULL) || (count < 3) || ((count % 3) != 0))
        return;
    cRasterPoint start(state.getX(), state.getY());
    cArray<cRasterPoint> path;
    for (uint32 k = 0; k + 2 < count; k += 3)
    {
        const cRasterPoint& p0 = (k == 0) ? start : points[k - 1];
        if (!rasterFlattenBezier(p0, points[k], points[k + 1], points[k + 2], path))
            return;
    }
    if (path.getSize() == 0)
        return;
    if (style.pen == NULL)
    {
        // Null pen: nothing is drawn, the current position still moves.
        state.moveTo(path[path.getSize() - 1].x, path[path.getSize() - 1].y);
        return;
    }
    rasterPolylineTo(dst, state, *style.pen, &path[0], path.getSize(), style.rop2);
}
