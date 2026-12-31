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
 * test_rasterCoverage.cpp
 *
 * Tests of cRasterCoverageMask: the rectangle, polygon and image intersections, the
 * product of soft edges, cropping and apply(). The expected values are computed here
 * from the geometry and from the product of the two coverages.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/os/os.h"
#include "xStl/data/array.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterPolygon.h"
#include "Vision/raster/rasterCoverage.h"
#include "tests.h"

namespace {

// The polygon of the rectangle [x0, x1) x [y0, y1), clipped to 'clip'.
void rectanglePolygon(cRasterPolygonCoverage& polygon, const cRasterRect& clip,
                      double x0, double y0, double x1, double y1)
{
    polygon.reset(clip);
    polygon.addEdge(x0, y0, x1, y0);
    polygon.addEdge(x1, y0, x1, y1);
    polygon.addEdge(x1, y1, x0, y1);
    polygon.addEdge(x0, y1, x0, y0);
}

void test_rectangle()
{
    cRasterCoverageMask empty;
    TESTS_ASSERT(empty.isEmpty() && empty.getCoverage(0, 0) == 0);

    cRasterCoverageMask mask(cRasterRect(2, 3, 12, 13));
    TESTS_ASSERT(mask.isRectangle() && !mask.isEmpty());
    TESTS_ASSERT(mask.getCoverage(2, 3) == 255 && mask.getCoverage(11, 12) == 255);
    TESTS_ASSERT(mask.getCoverage(12, 3) == 0 && mask.getCoverage(1, 3) == 0);
    mask.intersect(cRasterRect(5, 0, 20, 8));
    TESTS_ASSERT(mask.isRectangle());
    TESTS_ASSERT(mask.getBounds().left == 5 && mask.getBounds().top == 3);
    TESTS_ASSERT(mask.getBounds().right == 12 && mask.getBounds().bottom == 8);
    mask.intersect(cRasterRect(20, 20, 30, 30));
    TESTS_ASSERT(mask.isEmpty());
}

void test_polygon_and_product()
{
    const cRasterRect all(0, 0, 16, 16);
    cRasterPolygonCoverage polygon;
    cRasterCoverageMask mask(all);
    // Left edge at x = 2.5: column 2 is half covered.
    rectanglePolygon(polygon, all, 2.5, 4, 10, 12);
    mask.intersect(polygon, RASTER_WINDING);
    TESTS_ASSERT(!mask.isRectangle());
    TESTS_ASSERT(mask.getCoverage(2, 6) == 128);
    TESTS_ASSERT(mask.getCoverage(3, 6) == 255 && mask.getCoverage(9, 11) == 255);
    TESTS_ASSERT(mask.getCoverage(1, 6) == 0 && mask.getCoverage(10, 6) == 0);
    TESTS_ASSERT(mask.getCoverage(5, 3) == 0 && mask.getCoverage(5, 12) == 0);

    // The same soft edge twice: the coverages multiply.
    rectanglePolygon(polygon, all, 2.5, 0, 16, 16);
    mask.intersect(polygon, RASTER_WINDING);
    TESTS_ASSERT(mask.getCoverage(2, 6) == (uint8)rasterMulUn8(128, 128));
    TESTS_ASSERT(mask.getCoverage(3, 6) == 255);

    // Cropping keeps each value at its pixel.
    mask.intersect(cRasterRect(2, 5, 4, 7));
    TESTS_ASSERT(mask.getCoverage(2, 5) == (uint8)rasterMulUn8(128, 128));
    TESTS_ASSERT(mask.getCoverage(3, 6) == 255);
    TESTS_ASSERT(mask.getCoverage(4, 5) == 0 && mask.getCoverage(2, 7) == 0);

    // A copy has its own pixels.
    cRasterCoverageMask copy(mask);
    copy.intersect(cRasterRect(3, 5, 4, 7));
    TESTS_ASSERT(copy.getCoverage(2, 5) == 0 && mask.getCoverage(2, 5) != 0);
}

void test_image()
{
    // A 2 x 2 alpha image placed at (4, 4) of device space, one device pixel per texel.
    uint8 texels[4] = { 0, 64, 128, 255 };
    cRasterCompImage image = cRasterCompImage::makeImage(texels, 2, 2, 2, RASTER_COMP_A8);
    RasterTransform place = { { { 65536, 0, -4 * 65536 }, { 0, 65536, -4 * 65536 }, { 0, 0, 65536 } } };
    image.setTransform(place);

    cRasterCoverageMask mask(cRasterRect(3, 3, 8, 8));
    mask.intersect(image);
    TESTS_ASSERT(mask.getCoverage(4, 4) == 0 && mask.getCoverage(5, 4) == 64);
    TESTS_ASSERT(mask.getCoverage(4, 5) == 128 && mask.getCoverage(5, 5) == 255);
    TESTS_ASSERT(mask.getCoverage(3, 4) == 0 && mask.getCoverage(6, 5) == 0);

    // A solid image scales by its alpha.
    mask.intersect(cRasterCompImage::makeSolid(0x80000000));
    TESTS_ASSERT(mask.getCoverage(5, 5) == 128);
    TESTS_ASSERT(mask.getCoverage(5, 4) == (uint8)rasterMulUn8(64, 128));
}

void test_apply()
{
    const cRasterRect all(0, 0, 8, 8);
    cRasterPolygonCoverage polygon;
    cRasterCoverageMask mask(all);
    rectanglePolygon(polygon, all, 1, 1, 4.5, 4);
    mask.intersect(polygon, RASTER_WINDING);

    uint8 row[8];
    for (uint32 i = 0; i < 8; i++)
        row[i] = 200;
    mask.apply(row, 0, 2, 8);
    TESTS_ASSERT(row[0] == 0 && row[1] == 200 && row[3] == 200);
    TESTS_ASSERT(row[4] == (uint8)rasterMulUn8(200, 128) && row[5] == 0 && row[7] == 0);

    for (uint32 i = 0; i < 8; i++)
        row[i] = 200;
    mask.apply(row, 0, 5, 8);
    for (uint32 i = 0; i < 8; i++)
        TESTS_ASSERT(row[i] == 0);

    cRasterCoverageMask rectangle(cRasterRect(2, 0, 4, 1));
    for (uint32 i = 0; i < 8; i++)
        row[i] = 7;
    rectangle.apply(row, 0, 0, 8);
    TESTS_ASSERT(row[1] == 0 && row[2] == 7 && row[3] == 7 && row[4] == 0);
}

// A polygon rendered into a mask placed away from the device origin.
void test_render_origin()
{
    const cRasterRect all(0, 0, 32, 32);
    cRasterPolygonCoverage polygon;
    rectanglePolygon(polygon, all, 10.5, 10, 14, 12);
    uint8 bits[8 * 8];
    cRasterCompImage image = cRasterCompImage::makeImage(bits, 8, 8, 8, RASTER_COMP_A8);
    polygon.render(RASTER_WINDING, image, 8, 8);
    TESTS_ASSERT(bits[2 * 8 + 2] == 128 && bits[2 * 8 + 3] == 255 && bits[3 * 8 + 5] == 255);
    TESTS_ASSERT(bits[2 * 8 + 6] == 0 && bits[4 * 8 + 3] == 0 && bits[0] == 0);
}

} // namespace

class cTestRasterCoverage : public cTestObject
{
public:
    virtual void test()
    {
        test_rectangle();
        test_polygon_and_product();
        test_image();
        test_apply();
        test_render_origin();
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterCoverage g_globalTestRasterCoverage;
