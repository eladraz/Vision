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
 * test_rasterRoundRect.cpp
 *
 * Tests of rasterRoundRect.h, in the exact and in the VISION_FAST_MATH build.
 *
 * Author: Elad Raz <e@eladraz.com>
 */
#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterRoundRect.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/internal/rasterFastMath.h"
#include "Vision/raster/internal/rasterMath.h"
#include "Vision/raster/rasterPath.h"
#include "xStl/stream/ioStream.h"
#include "tests.h"
#include "testUtils.h"

namespace {

// A picture of 0xAARRGGBB pixels, premultiplied, over which the shapes are drawn.
class cCanvas
{
public:
    cCanvas(uint32 width, uint32 height, uint32 fill = 0) : m_width(width), m_height(height)
    {
        m_pixels.changeSize(width * height);
        for (uint32 i = 0; i < width * height; i++)
            m_pixels[i] = fill;
        m_image = cRasterCompImage::makeImage((uint8*)m_pixels.getBuffer(), width, height,
                                              (int32)(width * 4), RASTER_COMP_A8R8G8B8);
    }
    cRasterCompImage& image() { return m_image; }
    uint32 at(uint32 x, uint32 y) const { return m_pixels[y * m_width + x]; }
    uint32 alpha(uint32 x, uint32 y) const { return at(x, y) >> 24; }
    uint32 width() const { return m_width; }
    uint32 height() const { return m_height; }
private:
    uint32 m_width, m_height;
    cArray<uint32> m_pixels;
    cRasterCompImage m_image;
};

cRasterRoundRect box(int32 l, int32 t, int32 r, int32 b, int32 radius = 0)
{
    cRasterRoundRect result;
    result.left = l;
    result.top = t;
    result.right = r;
    result.bottom = b;
    for (int i = 0; i < 4; i++)
        result.rx[i] = result.ry[i] = radius;
    return result;
}

// The tolerance of a comparison: a stated rounding in the exact build, a bit more in the fast one.
uint32 levels(uint32 exact, uint32 fast) { return rasterFastMathEnabled() ? fast : exact; }

// Four copies of one colour, for the sides of a border.
struct cSides
{
    explicit cSides(uint32 c) { for (int i = 0; i < 4; i++) v[i] = c; }
    operator const uint32* () const { return v; }
    uint32 v[4];
};

void test_grown_within_span_indent()
{
    // The values of Chevron's own tests: a 40 by 20 ellipse, and a 30 by 100 box whose radii
    // are made smaller together.
    cRasterRoundRect circle = box(0, 0, 40, 20);
    circle.rx[0] = circle.rx[1] = circle.rx[2] = circle.rx[3] = 20;
    circle.ry[0] = circle.ry[1] = circle.ry[2] = circle.ry[3] = 10;
    TESTS_ASSERT(circle.isRounded());
    int32 from, to;
    circle.span(0, from, to);
    TESTS_ASSERT(from > 10 && to == 40 - from);
    circle.span(10, from, to);
    TESTS_ASSERT(from == 0 && to == 40);
    cRasterRoundRect held = box(0, 0, 30, 100);
    held.rx[0] = held.rx[1] = 30;
    held.ry[0] = held.ry[1] = 30;
    held.rx[0] = held.rx[1] = 15;   // what Chevron's cornersOf makes of them
    held.ry[0] = held.ry[1] = 15;
    const cRasterRoundRect inner = held.within(4, 4, 4, 20);
    TESTS_ASSERT(inner.left == 20 && inner.rx[0] == 0 && inner.rx[1] == 11 && inner.ry[1] == 11);
    // Growing moves each side, and its corners, outwards; a corner that is square stays so.
    cRasterRoundRect grown = box(10, 10, 20, 20, 5);
    grown.rx[1] = 0;
    const cRasterRoundRect big = grown.grown(2);
    TESTS_ASSERT(big.left == 8 && big.top == 8 && big.right == 22 && big.bottom == 22);
    TESTS_ASSERT(big.rx[0] == 7 && big.ry[3] == 7 && big.rx[1] == 0);
    // Negative growth shrinks the radii and keeps them at least zero.
    const cRasterRoundRect shrunk = grown.grown(-7);
    TESTS_ASSERT(shrunk.rx[0] == 0 && shrunk.left == 17);
    // Indent: a row at the top of a quarter ellipse is further in than one near its middle.
    TESTS_ASSERT(cRasterRoundRect::indent(20, 10, 10) == 0);
    TESTS_ASSERT(cRasterRoundRect::indent(20, 10, 0) > cRasterRoundRect::indent(20, 10, 5));
    TESTS_ASSERT(cRasterRoundRect::indent(0, 10, 0) == 0 && cRasterRoundRect::indent(5, 0, 0) == 0);
}

// Hostile values: the int32 extremes, negative and huge radii, boxes inside out.
void test_hostile_geometry()
{
    const int32 lo = -2147483647 - 1, hi = 2147483647;
    cRasterRoundRect all = box(lo, lo, hi, hi, hi);
    TESTS_ASSERT(!all.isEmpty() && all.isRounded());
    const cRasterRoundRect grown = all.grown(hi);
    TESTS_ASSERT(grown.left == lo && grown.right == hi && grown.rx[0] == hi);
    int32 from, to;
    all.span(0, from, to);
    TESTS_ASSERT(from >= lo && to <= hi && from <= to);
    all.span(hi, from, to);
    TESTS_ASSERT(from >= lo && to <= hi && from <= to);
    all.span(lo, from, to);
    TESTS_ASSERT(from >= lo && to <= hi && from <= to);
    TESTS_ASSERT(cRasterRoundRect::indent(hi, hi, lo) >= 0);
    TESTS_ASSERT(cRasterRoundRect::indent(lo, lo, 0) == 0);
    // Negative radii are nothing, and radii bigger than the box are made to fit.
    cRasterRoundRect odd = box(0, 0, 10, 4, -5);
    odd.rx[2] = 50;
    odd.ry[2] = 50;
    odd.span(0, from, to);
    TESTS_ASSERT(from == 0 && to == 10);
    odd.span(2, from, to);
    TESTS_ASSERT(from >= 0 && to <= 10 && from <= to);
    // A box inside out is empty.
    const cRasterRoundRect inside = box(10, 10, 5, 5, 3);
    TESTS_ASSERT(inside.isEmpty());
    cCanvas canvas(16, 16);
    cRasterRoundRect::fill(canvas.image(), inside, NULL, 0xFF0000FF);
    TESTS_ASSERT(canvas.alpha(0, 0) == 0 && canvas.alpha(8, 8) == 0);
}

void test_fill_square_exact()
{
    cCanvas canvas(20, 20);
    cRasterRoundRect::fill(canvas.image(), box(2, 3, 12, 13), NULL, 0xFF112233);
    for (uint32 y = 0; y < 20; y++)
        for (uint32 x = 0; x < 20; x++)
        {
            const bool in = x >= 2 && x < 12 && y >= 3 && y < 13;
            TESTS_ASSERT_EQUAL(canvas.at(x, y), in ? 0xFF112233u : 0u);
        }
}

// The coverage of a circle of radius r sums to pi r^2 within the chords' sag, and is symmetric.
void test_circle_area()
{
    const int32 r = 50;
    cCanvas canvas(2 * r + 4, 2 * r + 4);
    cRasterRoundRect::fill(canvas.image(), box(2, 2, 2 * r + 2, 2 * r + 2, r), NULL, 0xFF000000);
    double area = 0;
    for (uint32 y = 0; y < canvas.height(); y++)
        for (uint32 x = 0; x < canvas.width(); x++)
            area += canvas.alpha(x, y) / 255.0;
    // A chord lies within RASTER_PATH_FLATNESS of its arc, so the error is at most the
    // perimeter times that distance, and the sum is within 1% of pi r^2 for this radius.
    const double exact = RASTER_PI * r * r;
    const double bound = 2 * RASTER_PI * r * RASTER_PATH_FLATNESS;
    TESTS_ASSERT(area > exact - bound - 2 && area < exact + bound + 2);
    for (uint32 y = 0; y < canvas.height(); y++)
        for (uint32 x = 0; x < canvas.width(); x++)
        {
            const uint32 a = canvas.alpha(x, y), m = canvas.alpha(canvas.width() - 1 - x, y);
            TESTS_ASSERT(nearValue(a, m, levels(1, 2)));
            const uint32 v = canvas.alpha(x, canvas.height() - 1 - y);
            TESTS_ASSERT(nearValue(a, v, levels(1, 2)));
        }
}

void test_hole_and_tucked()
{
    cCanvas canvas(24, 24);
    const cRasterRoundRect hole = box(5, 5, 15, 15);
    cRasterRoundRect::fill(canvas.image(), box(0, 0, 20, 20), &hole, 0xFF00FF00);
    TESTS_ASSERT(canvas.alpha(2, 2) == 255 && canvas.alpha(9, 9) == 0 && canvas.alpha(22, 2) == 0);
    // A hole which reaches out of the shape cuts it, and draws nothing of its own.
    cCanvas cut(24, 24);
    const cRasterRoundRect reach = box(-5, 2, 20, 6);
    cRasterRoundRect::fill(cut.image(), box(0, 0, 10, 10), &reach, 0xFF00FF00);
    TESTS_ASSERT(cut.alpha(3, 3) == 0 && cut.alpha(3, 0) == 255 && cut.alpha(3, 8) == 255);
    // Tucked: the edge pixels half covered, and a square corner a quarter.
    cCanvas tucked(12, 12);
    cRasterRoundRect::fill(tucked.image(), box(2, 2, 10, 10), NULL, 0xFF000000, true);
    TESTS_ASSERT(tucked.alpha(5, 5) == 255 && tucked.alpha(2, 5) == 128 && tucked.alpha(5, 2) == 128);
    TESTS_ASSERT(tucked.alpha(2, 2) == 64 && tucked.alpha(1, 5) == 0);
}

// A border of four equal colours is the fill with a hole, within a level.
void test_border_equal_colours()
{
    const uint32 same[4] = {0xFF335577, 0xFF335577, 0xFF335577, 0xFF335577};
    const cRasterRoundRect outer = box(1, 1, 40, 30, 8);
    const cRasterRoundRect inner = outer.within(2, 2, 2, 2);
    cCanvas filled(42, 32), bordered(42, 32);
    cRasterRoundRect::fill(filled.image(), outer, &inner, 0xFF335577);
    cRasterRoundRect::fillBorder(bordered.image(), outer, inner, same);
    for (uint32 y = 0; y < 32; y++)
        for (uint32 x = 0; x < 42; x++)
            TESTS_ASSERT(nearPixel(filled.at(x, y), bordered.at(x, y), 1));
}

// Four different colours: no pixel between two sides lets the background through.
void test_border_different_colours()
{
    const uint32 sides[4] = {0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFFFFF00};
    const cRasterRoundRect outer = box(0, 0, 30, 20);
    const cRasterRoundRect inner = outer.within(3, 3, 3, 3);
    cCanvas bordered(30, 20);
    cRasterRoundRect::fillBorder(bordered.image(), outer, inner, sides);
    for (uint32 y = 0; y < 20; y++)
        for (uint32 x = 0; x < 30; x++)
        {
            const bool ring = x < 3 || x >= 27 || y < 3 || y >= 17;
            TESTS_ASSERT_EQUAL(bordered.alpha(x, y), ring ? 255u : 0u);
        }
    // Rounded: the joints are where the sides meet, and each of them is covered once.
    cCanvas round(40, 40);
    const cRasterRoundRect rounded = box(0, 0, 40, 40, 12);
    cRasterRoundRect::fillBorder(round.image(), rounded, rounded.within(4, 4, 4, 4), sides);
    for (uint32 y = 14; y < 26; y++)
        for (uint32 x = 14; x < 26; x++)
            TESTS_ASSERT_EQUAL(round.alpha(x, y), 0u);
    for (uint32 y = 0; y < 4; y++)
        TESTS_ASSERT_EQUAL(round.alpha(20, y), 255u);
    for (uint32 y = 4; y < 36; y++)
        TESTS_ASSERT_EQUAL(round.alpha(20, y), 0u);
}

// Sides of width 0 draw nothing; a side of alpha 0 draws nothing.
void test_zero_width_and_alpha()
{
    const uint32 sides[4] = {0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFFFFF00};
    cCanvas zero(20, 20);
    // No top and no bottom: the left and the right sides stay.
    cRasterRoundRect::fillBorder(zero.image(), box(0, 0, 20, 20), box(0, 0, 20, 20).within(0, 2, 0, 2),
                                 sides);
    TESTS_ASSERT(zero.alpha(0, 0) == 255 && zero.alpha(1, 10) == 255 && zero.alpha(10, 0) == 0);
    TESTS_ASSERT(zero.alpha(10, 10) == 0 && zero.alpha(19, 10) == 255);
    const uint32 transparent[4] = {0x00FF0000, 0xFF00FF00, 0x00000000, 0xFFFFFF00};
    cCanvas none(20, 20);
    cRasterRoundRect::fillBorder(none.image(), box(0, 0, 20, 20), box(0, 0, 20, 20).within(3, 3, 3, 3),
                                 transparent);
    TESTS_ASSERT(none.alpha(10, 0) == 0 && none.alpha(10, 19) == 0 && none.alpha(0, 10) == 255);
    TESTS_ASSERT(none.alpha(10, 1) == 0 && none.alpha(19, 10) == 255);
}

// Alpha 128 is blended once: every pixel is the formula applied to the background one time.
void test_alpha_blends_once()
{
    cCanvas canvas(24, 24, 0xFF0000FF);
    cRasterRoundRect::fill(canvas.image(), box(2, 2, 22, 22, 6), NULL, 0x80FF0000);
    // Source premultiplied: alpha 128, red 128. Over blue: red 128, blue 255 * 127 / 255.
    const uint32 expect = 0xFF80007F;
    for (uint32 y = 8; y < 16; y++)
        for (uint32 x = 8; x < 16; x++)
            TESTS_ASSERT(nearPixel(canvas.at(x, y), expect, levels(1, 2)));
    TESTS_ASSERT(nearPixel(canvas.at(0, 0), 0xFF0000FF, 0));

    const uint32 sides[4] = {0x80FF0000, 0x8000FF00, 0x800000FF, 0x80FFFF00};
    const cRasterRoundRect outer = box(2, 2, 22, 22, 4);
    cCanvas border(24, 24), dashes(24, 24);
    cRasterRoundRect::fillBorder(border.image(), outer, outer.within(3, 3, 3, 3), sides);
    cRasterRoundRect::strokeDashed(dashes.image(), outer, 3, false, sides[0]);
    TESTS_ASSERT(border.alpha(4, 4) == 128 && dashes.alpha(8, 2) == 128);
    for (uint32 y = 0; y < 24; ++y)
        for (uint32 x = 0; x < 24; ++x)
            TESTS_ASSERT(border.alpha(x, y) <= 128 && dashes.alpha(x, y) <= 128);
}

// Dashes and dots: count by the ink of a square box, place at the top left corner, and dots
// symmetric under a half turn about the middle of the box.
void test_dashes_and_dots()
{
    // A 100 by 30 box: the dashes of a 2 pixel line are 6 long with 4 gaps; the top row starts
    // with a dash from the corner, and 26 dashes fit in its 260 pixel perimeter.
    cCanvas dashed(130, 50);
    cRasterRoundRect::strokeDashed(dashed.image(), box(10, 10, 110, 40), 2, false, 0xFF000000);
    TESTS_ASSERT(dashed.alpha(10, 10) == 255 && dashed.alpha(15, 10) == 255);
    TESTS_ASSERT(dashed.alpha(16, 10) == 0 && dashed.alpha(19, 10) == 0 && dashed.alpha(20, 10) == 255);
    double ink = 0;
    for (uint32 y = 0; y < dashed.height(); y++)
        for (uint32 x = 0; x < dashed.width(); x++)
            ink += dashed.alpha(x, y) / 255.0;
    // 26 dashes of 6 by 2 pixels around the perimeter (the last one is whole, too).
    TESTS_ASSERT(ink > 26 * 12 - 4 && ink < 26 * 12 + 4);
    // Dots of the two pixel line, one every 2 * 2 pixels of the perimeter: 70 of them.
    cCanvas dotted(130, 60);
    cRasterRoundRect::strokeDashed(dotted.image(), box(10, 10, 110, 50), 2, true, 0xFF000000);
    double dots = 0;
    for (uint32 y = 0; y < dotted.height(); y++)
        for (uint32 x = 0; x < dotted.width(); x++)
            dots += dotted.alpha(x, y) / 255.0;
    // A dot is a disc of radius 1, which is pi wide, and its polygon is a little less.
    TESTS_ASSERT(dots > 70 * 2.8 && dots < 70 * 3.2);
    // Symmetric under a half turn about the middle of the box (the perimeter is 280 pixels).
    for (uint32 y = 0; y < dotted.height(); y++)
        for (uint32 x = 0; x < dotted.width(); x++)
        {
            const uint32 rx = 119 - x, ry = 59 - y;
            if (rx < dotted.width() && ry < dotted.height())
                TESTS_ASSERT(nearValue(dotted.alpha(x, y), dotted.alpha(rx, ry), levels(1, 2)));
        }
}

void test_clip_and_outside()
{
    // Two disjoint clips: the pixels between them are left alone.
    cCanvas canvas(20, 10);
    const cRasterRect clip[2] = {cRasterRect(0, 0, 5, 10), cRasterRect(10, 0, 20, 10)};
    canvas.image().setClip(clip, 2);
    cRasterRoundRect::fill(canvas.image(), box(0, 0, 20, 10), NULL, 0xFF000000);
    TESTS_ASSERT(canvas.alpha(2, 5) == 255 && canvas.alpha(7, 5) == 0 && canvas.alpha(12, 5) == 255);
    // A box outside the image, and one partly in it, which is cut.
    cCanvas outside(16, 16);
    cRasterRoundRect::fill(outside.image(), box(100, 100, 120, 120, 6), NULL, 0xFF000000);
    cRasterRoundRect::fillBorder(outside.image(), box(-50, -50, -10, -10), box(-40, -40, -20, -20),
                                 cSides(0xFFFF0000));
    cRasterRoundRect::strokeDashed(outside.image(), box(200, 200, 220, 220), 2, false, 0xFF000000);
    for (uint32 y = 0; y < 16; y++)
        for (uint32 x = 0; x < 16; x++)
            TESTS_ASSERT_EQUAL(outside.at(x, y), 0u);
    cCanvas partly(16, 16);
    cRasterRoundRect::fill(partly.image(), box(-8, -8, 8, 8, 4), NULL, 0xFF000000);
    // The corner of the box is rounded, so its last pixel lies outside the curve.
    TESTS_ASSERT(partly.alpha(0, 0) == 255 && partly.alpha(5, 5) == 255 && partly.alpha(7, 7) == 0);
    TESTS_ASSERT(partly.alpha(9, 9) == 0);
}

void test_hostile_sizes()
{
    const int32 lo = -2147483647 - 1, hi = 2147483647;
    cCanvas canvas(16, 16);
    cRasterRoundRect::fill(canvas.image(), box(lo, lo, hi, hi), NULL, 0xFF000000);
    TESTS_ASSERT(canvas.alpha(0, 0) == 255 && canvas.alpha(15, 15) == 255);
    // Huge radii, and a stroke and a border of such a box, finish quickly.
    cCanvas huge(16, 16);
    cRasterRoundRect::fill(huge.image(), box(lo, lo, hi, hi, hi), NULL, 0xFF000000);
    cRasterRoundRect::fillBorder(huge.image(), box(lo, lo, hi, hi, hi), box(-5, -5, 5, 5, 3),
                                 cSides(0xFF000000));
    cRasterRoundRect::strokeDashed(huge.image(), box(lo, lo, hi, hi, hi), hi, true, 0xFF000000);
    cRasterRoundRect::strokeDashed(huge.image(), box(0, 0, 16, 16), 0, false, 0xFF000000);
}

} // namespace

void test_fitted()
{
    // Radius 9999 on 100 x 30: the one ratio 30 / 19998 applies to all radii, as cornersOf() does: 15.
    cRasterRoundRect big;
    big.left = 0; big.top = 0; big.right = 100; big.bottom = 30;
    for (int i = 0; i < 4; i++)
        big.rx[i] = big.ry[i] = 9999;
    const cRasterRoundRect fitBig = big.fitted();
    for (int i = 0; i < 4; i++)
        TESTS_ASSERT(fitBig.rx[i] == 15 && fitBig.ry[i] == 15);
    // Int32 extremes: the same ratio, without overflow.
    cRasterRoundRect huge = big;
    for (int i = 0; i < 4; i++)
        huge.rx[i] = huge.ry[i] = 2147483647;
    const cRasterRoundRect fitHuge = huge.fitted();
    for (int i = 0; i < 4; i++)
        TESTS_ASSERT(fitHuge.rx[i] == 15 && fitHuge.ry[i] == 15);
    // Radii 100% 0: a corner with no vertical radius is square, and none goes below 0.
    cRasterRoundRect flat = big;
    for (int i = 0; i < 4; i++)
    {
        flat.rx[i] = 100;
        flat.ry[i] = 0;
    }
    const cRasterRoundRect fitFlat = flat.fitted();
    for (int i = 0; i < 4; i++)
        TESTS_ASSERT(fitFlat.rx[i] == 0 && fitFlat.ry[i] == 0);
    cRasterRoundRect negative = big;
    negative.rx[0] = -5;
    negative.ry[0] = 7;
    TESTS_ASSERT(negative.fitted().rx[0] == 0 && negative.fitted().ry[0] == 0);
    // A shape which fits is unchanged.
    cRasterRoundRect fits = big;
    fits.rx[0] = 10; fits.ry[0] = 6; fits.rx[1] = 10; fits.ry[1] = 6;
    fits.rx[2] = 4; fits.ry[2] = 4; fits.rx[3] = 4; fits.ry[3] = 4;
    const cRasterRoundRect same = fits.fitted();
    for (int i = 0; i < 4; i++)
        TESTS_ASSERT(same.rx[i] == fits.rx[i] && same.ry[i] == fits.ry[i]);
}

// Whether the point (x, y) is inside a fitted shape: inside its box, and inside the ellipse of
// each corner which the point lies in.
bool insideFitted(const cRasterRoundRect& s, double x, double y)
{
    if (x < s.left || x > s.right || y < s.top || y > s.bottom)
        return false;
    const double l = s.left, t = s.top, r = s.right, b = s.bottom;
    const double cx[4] = {l + s.rx[0], r - s.rx[1], r - s.rx[2], l + s.rx[3]};
    const double cy[4] = {t + s.ry[0], t + s.ry[1], b - s.ry[2], b - s.ry[3]};
    const double bx0[4] = {l, r - s.rx[1], r - s.rx[2], l};
    const double by0[4] = {t, t, b - s.ry[2], b - s.ry[3]};
    for (int i = 0; i < 4; i++)
    {
        if (s.rx[i] <= 0 || s.ry[i] <= 0)
            continue;
        if (x < bx0[i] || x > bx0[i] + s.rx[i] || y < by0[i] || y > by0[i] + s.ry[i])
            continue;
        const double dx = (x - cx[i]) / s.rx[i], dy = (y - cy[i]) / s.ry[i];
        if (dx * dx + dy * dy > 1)
            return false;
    }
    return true;
}

// Whether the pixel (x, y) lies in one of the corner blocks of a fitted shape.
bool inCornerBlock(const cRasterRoundRect& s, int32 x, int32 y)
{
    return (x < s.left + s.rx[0] && y < s.top + s.ry[0]) ||
           (x >= s.right - s.rx[1] && y < s.top + s.ry[1]) ||
           (x >= s.right - s.rx[2] && y >= s.bottom - s.ry[2]) ||
           (x < s.left + s.rx[3] && y >= s.bottom - s.ry[3]);
}

// The coverage of a pixel by the supersampling oracle: 64 x 64 points on the corner blocks, where
// the curves are, and 16 x 16 points elsewhere, where the pixel is wholly in or out.
uint32 oracleAt(const cRasterRoundRect& outer, const cRasterRoundRect* hole, int32 x, int32 y)
{
    const uint32 n = inCornerBlock(outer, x, y) || (hole && inCornerBlock(*hole, x, y)) ? 64 : 16;
    uint32 hits = 0;
    for (uint32 j = 0; j < n; j++)
        for (uint32 i = 0; i < n; i++)
        {
            const double px = x + (i + 0.5) / n, py = y + (j + 0.5) / n;
            if (insideFitted(outer, px, py) && !(hole && insideFitted(*hole, px, py)))
                hits++;
        }
    return (uint32)((hits * 255.0) / (n * n) + 0.5);
}

// The tucked ellipse keeps its centre and loses half a pixel of each radius.
void test_tucked_ellipse()
{
    cCanvas canvas(24, 16);
    cRasterRoundRect ellipse = box(0, 0, 24, 16, 12);
    for (int k = 0; k < 4; ++k)
        ellipse.ry[k] = 8;
    cRasterRoundRect::fill(canvas.image(), ellipse, NULL, 0xFFFFFFFF, true);
    for (uint32 y = 0; y < 16; ++y)
        for (uint32 x = 0; x < 24; ++x)
        {
            uint32 hits = 0;
            for (int j = 0; j < 64; ++j)
                for (int i = 0; i < 64; ++i)
                {
                    const double dx = (x + (i + 0.5) / 64 - 12) / 11.5;
                    const double dy = (y + (j + 0.5) / 64 - 8) / 7.5;
                    if (dx * dx + dy * dy <= 1)
                        ++hits;
                }
            TESTS_ASSERT(nearValue(canvas.alpha(x, y), (hits * 255 + 2048) / 4096, 2));
        }
}

// Random boxes with all kinds of radii, with and without a hole, filled and compared with the
// oracle pixel by pixel. A failure prints the box, the pixel and both values.
void test_oracle_fill()
{
    uint32 seed = 12345;
    for (int n = 0; n < 60; n++)
    {
        seed = seed * 1103515245u + 12345u;
        const int32 w = 1 + (int32)((seed >> 8) % 60);
        seed = seed * 1103515245u + 12345u;
        const int32 h = 1 + (int32)((seed >> 8) % 60);
        cRasterRoundRect outer = box(2, 3, 2 + w, 3 + h);
        for (int i = 0; i < 4; i++)
        {
            seed = seed * 1103515245u + 12345u;
            outer.rx[i] = (int32)((seed >> 8) % (uint32)(2 * w + 2));
            seed = seed * 1103515245u + 12345u;
            outer.ry[i] = (int32)((seed >> 8) % (uint32)(2 * h + 2));
        }
        const cRasterRoundRect fitted = outer.fitted();
        const bool withHole = (n % 2) == 1;
        cRasterRoundRect hole = outer;
        hole.left = outer.left + (w > 6 ? 2 : 0);
        hole.top = outer.top + (h > 6 ? 2 : 0);
        hole.right = outer.right - (w > 6 ? 2 : 0);
        hole.bottom = outer.bottom - (h > 6 ? 2 : 0);
        const cRasterRoundRect fittedHole = hole.fitted();
        cCanvas canvas(72, 72);
        cRasterRoundRect::fill(canvas.image(), outer, withHole ? &hole : NULL, 0xFFFFFFFF);
        for (uint32 y = 0; y < canvas.height(); y++)
            for (uint32 x = 0; x < canvas.width(); x++)
            {
                const uint32 want = withHole ? oracleAt(fitted, &fittedHole, (int32)x, (int32)y)
                                             : oracleAt(fitted, NULL, (int32)x, (int32)y);
                const uint32 got = canvas.alpha(x, y);
                const uint32 diff = (got > want) ? got - want : want - got;
                if (diff > levels(2, 2))
                {
                    cout << "oracle: box " << outer.left << "," << outer.top << "," << outer.right
                         << "," << outer.bottom << " radii rx " << outer.rx[0] << " " << outer.rx[1]
                         << " " << outer.rx[2] << " " << outer.rx[3] << " ry " << outer.ry[0] << " "
                         << outer.ry[1] << " " << outer.ry[2] << " " << outer.ry[3] << " pixel " << x
                         << "," << y << " fill " << got << " oracle " << want << endl;
                    TESTS_ASSERT(false);
                }
            }
    }
}

// The pictures which the tests compare: a tucked fill with a hole, a border of four colours, a
// dashed line and a dotted one, each over the same box.
void drawKind(cRasterCompImage& image, int kind)
{
    const cRasterRoundRect outer = box(3, 2, 60, 50, 9);
    if (kind == 0)
    {
        const cRasterRoundRect hole = box(12, 11, 50, 40, 6);
        cRasterRoundRect::fill(image, outer, &hole, 0xFF2040C0, true);
    }
    else if (kind == 1 || kind == 4)
    {
        const uint32 sides[4] = {0xFFFF0000, 0x8000FF00, 0xFF0000FF, 0xFFFFFF00};
        const cRasterRoundRect inner = kind == 1 ? outer.within(5, 4, 6, 3) : outer.within(4, 4, 4, 4);
        cRasterRoundRect::fillBorder(image, outer, inner, sides);
    }
    else if (kind == 2)
        cRasterRoundRect::strokeDashed(image, outer, 2, false, 0xC0103050);
    else
        cRasterRoundRect::strokeDashed(image, outer, 3, true, 0x80FF8000);
}

int32 positive(int32 v)
{
    return (v > 0) ? v : 0;
}

void expectSame(const cCanvas& want, const cCanvas& got)
{
    for (uint32 y = 0; y < want.height(); y++)
        for (uint32 x = 0; x < want.width(); x++)
            TESTS_ASSERT_EQUAL(got.at(x, y), want.at(x, y));
}

// Drawn whole, in strips of 1, 7 and 64 rows, in tiles and pixel by pixel, the pictures are equal
// to the bit: a clip changes what is written, never what is written.
void test_whole_strips_tiles_pixels()
{
    const uint32 w = 66, h = 56;
    for (int kind = 0; kind < 5; kind++)
    {
        cCanvas whole(w, h);
        drawKind(whole.image(), kind);
        const uint32 heights[3] = {1, 7, 64};
        for (int s = 0; s < 3; s++)
        {
            cCanvas parts(w, h);
            for (uint32 y = 0; y < h; y += heights[s])
            {
                const uint32 bottom = (y + heights[s] < h) ? y + heights[s] : h;
                const cRasterRect strip(0, (int32)y, (int32)w, (int32)bottom);
                parts.image().setClip(&strip, 1);
                drawKind(parts.image(), kind);
            }
            expectSame(whole, parts);
        }
        cCanvas tiles(w, h);
        for (uint32 y = 0; y < h; y += 16)
            for (uint32 x = 0; x < w; x += 16)
            {
                const cRasterRect tile((int32)x, (int32)y, (int32)(x + 16 < w ? x + 16 : w),
                                       (int32)(y + 16 < h ? y + 16 : h));
                tiles.image().setClip(&tile, 1);
                drawKind(tiles.image(), kind);
            }
        expectSame(whole, tiles);
        cCanvas pixels(w, h);
        for (uint32 y = 0; y < h; y++)
            for (uint32 x = 0; x < w; x++)
            {
                const cRasterRect pixel((int32)x, (int32)y, (int32)x + 1, (int32)y + 1);
                pixels.image().setClip(&pixel, 1);
                drawKind(pixels.image(), kind);
            }
        expectSame(whole, pixels);
    }
}

// A border by its definition, on 64 x 64 points of each pixel: a point of the ring is given to the
// side nearest to it, the nearest being the least distance from the outer edge over the width of
// the side. The coverage is the share of points in the ring, and an opaque pixel is the share of
// each colour.
void test_border_definition()
{
    const uint32 sides[4] = {0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFFFFF00};
    // A diagonal through the centre divides the pixel equally between the two sides.
    const cRasterRoundRect square = box(0, 0, 20, 20);
    cCanvas corners(20, 20);
    cRasterRoundRect::fillBorder(corners.image(), square, square.within(4, 4, 4, 4), sides);
    TESTS_ASSERT_EQUAL(corners.at(1, 1), 0xFFFF8000u);
    TESTS_ASSERT_EQUAL(corners.at(18, 1), 0xFF808000u);
    TESTS_ASSERT_EQUAL(corners.at(18, 18), 0xFF008080u);
    TESTS_ASSERT_EQUAL(corners.at(1, 18), 0xFF808080u);

    const cRasterRoundRect outers[3] = {box(0, 0, 24, 20, 8), box(1, 2, 23, 19, 0),
                                        box(0, 0, 20, 12, 5)};
    const cRasterRoundRect inners[3] = {box(0, 0, 24, 20, 8).within(3, 5, 2, 4),
                                        box(1, 2, 23, 19, 0).within(0, 3, 4, 0),
                                        box(0, 0, 20, 12, 5).within(5, 5, 5, 5)};
    for (int c = 0; c < 3; c++)
    {
        const cRasterRoundRect outer = outers[c].fitted();
        const cRasterRoundRect inner = inners[c].fitted();
        const int32 width[4] = {
            positive(inner.top - outer.top), positive(outer.right - inner.right),
            positive(outer.bottom - inner.bottom), positive(inner.left - outer.left)};
        cCanvas canvas(24, 20);
        cRasterRoundRect::fillBorder(canvas.image(), outers[c], inners[c], sides);
        for (int32 y = 0; y < 20; y++)
            for (int32 x = 0; x < 24; x++)
            {
                uint32 ring = 0, share[4] = {0, 0, 0, 0};
                for (int j = 0; j < 64; j++)
                    for (int i = 0; i < 64; i++)
                    {
                        const double px = x + (i + 0.5) / 64, py = y + (j + 0.5) / 64;
                        if (!insideFitted(outer, px, py) || insideFitted(inner, px, py))
                            continue;
                        ring++;
                        const double d[4] = {py - outer.top, outer.right - px, outer.bottom - py,
                                             px - outer.left};
                        int best = -1;
                        for (int k = 0; k < 4; k++)
                            if (width[k] > 0 && (best < 0 || d[k] * width[best] <
                                                                 d[best] * width[k]))
                                best = k;
                        if (best >= 0)
                            share[best]++;
                    }
                const uint32 alpha = (ring * 255 + 2048) / 4096;
                TESTS_ASSERT(nearValue(canvas.alpha(x, y), alpha, levels(2, 2)));
                if (ring == 4096)
                {
                    // Opaque: the pixel is the share of each colour. Where two sides meet, the
                    // pixel is sampled 8 x 8 by design, so its shares may be off by one row of
                    // samples: 1/8 of the range, not the 2 levels of a pixel of one side.
                    int sides_hit = 0;
                    for (int k = 0; k < 4; k++)
                        sides_hit += share[k] > 0;
                    const uint32 tolerance = (sides_hit > 1) ? 32 : levels(2, 2);
                    for (int shift = 0; shift < 32; shift += 8)
                    {
                        uint32 sum = 0;
                        for (int k = 0; k < 4; k++)
                            sum += share[k] * ((sides[k] >> shift) & 255);
                        const uint32 want = (sum + 2048) / 4096;
                        TESTS_ASSERT(nearValue((canvas.at(x, y) >> shift) & 255, want, tolerance));
                    }
                }
            }
    }
}

// An X8R8G8B8 picture ignores alpha: a translucent red over black is red over black, and it stays
// opaque.
void test_x8r8g8b8_and_clip()
{
    uint32 pixels[16];
    for (int i = 0; i < 16; i++)
        pixels[i] = 0xFF000000;
    cRasterCompImage image = cRasterCompImage::makeImage((uint8*)pixels, 4, 4, 16,
                                                         RASTER_COMP_X8R8G8B8);
    const cRasterRect clip(1, 1, 3, 3);
    image.setClip(&clip, 1);
    cRasterRoundRect::fill(image, box(0, 0, 4, 4), NULL, 0x80FF0000);
    for (uint32 y = 0; y < 4; y++)
        for (uint32 x = 0; x < 4; x++)
        {
            const bool in = x >= 1 && x < 3 && y >= 1 && y < 3;
            TESTS_ASSERT(nearPixel(pixels[y * 4 + x], in ? 0xFF800000u : 0xFF000000u, levels(1, 2)));
        }
}

class cTestRasterRoundRect : public cTestObject
{
public:
    virtual void test()
    {
        test_grown_within_span_indent();
        test_hostile_geometry();
        test_fill_square_exact();
        test_circle_area();
        test_hole_and_tucked();
        test_border_equal_colours();
        test_border_different_colours();
        test_zero_width_and_alpha();
        test_alpha_blends_once();
        test_dashes_and_dots();
        test_clip_and_outside();
        test_hostile_sizes();
        test_fitted();
        test_oracle_fill();
        test_tucked_ellipse();
        test_whole_strips_tiles_pixels();
        test_border_definition();
        test_x8r8g8b8_and_clip();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterRoundRect g_globalTestRasterRoundRect;
