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

#ifndef __TBA_STL_VISION_RASTER_RASTERBLUR_H
#define __TBA_STL_VISION_RASTER_RASTERBLUR_H

/*
 * rasterBlur.h
 *
 * Soft shadows: a Gaussian blur of a coverage mask, made of three box blurs whose cost does
 * not depend on the radius.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/rasterRoundRect.h"

// Larger blurs are drawn as this one.
const double RASTER_BLUR_MAX_SIGMA = 128;

// The radius of each of the three box blurs which approximate a Gaussian of 'sigma'.
// Coverage spreads by three times as many pixels.
int32 rasterBlurRadius(double sigma);

// Blurs a mask of one byte per pixel in place. Outside of it the coverage is zero, so a
// caller who wants the whole blur leaves room of 3 * rasterBlurRadius(sigma) on every side.
// Each of the passes cuts at the edge of the mask, so coverage which leaves it does not come
// back: the result is the whole blur only where the coverage lies that far inside the edge.
// Throws EXCEPTION_OUT_OF_RANGE for a stride smaller than the width.
void rasterBlur(uint8* bits, uint32 width, uint32 height, uint32 stride, double sigma);

// Draws the shadow of a shape (already moved and grown) in a colour, 0xAARRGGBB and not
// premultiplied, except where 'hole' (may be NULL) lies. Only what the clip of 'dst' shows is
// computed. When sigma gives no blur (radius 0), the shadow is cRasterRoundRect::fill() of the
// shape with the hole: the shape's coverage less the hole's, so where both are the same box
// nothing shows.
void rasterShadow(cRasterCompImage& dst, const cRasterRoundRect& shape,
                  const cRasterRoundRect* hole, double sigma, uint32 argb);

// The shadow which falls into a shape from its edge: 'inner' is the (moved and shrunk) opening
// through which no shadow falls.
void rasterInnerShadow(cRasterCompImage& dst, const cRasterRoundRect& shape,
                       const cRasterRoundRect& inner, double sigma, uint32 argb);

#endif // __TBA_STL_VISION_RASTER_RASTERBLUR_H
