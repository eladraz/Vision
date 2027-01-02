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


#ifndef __TBA_STL_VISION_RASTER_INTERNAL_RASTERFASTMATH_H
#define __TBA_STL_VISION_RASTER_INTERNAL_RASTERFASTMATH_H

/*
 * rasterFastMath.h
 *
 * The approximations of the VISION_FAST_MATH build option (CMake option of the same
 * name, which defines the macro VISION_FAST_MATH=1 for the library and for the tests).
 * With the option OFF the library is exact and none of these approximations exist.
 * With it ON, the following are used, each with the bound stated here:
 *
 *   Blending: rasterMulUn8(a, b) = (a * b + 255) >> 8 instead of the rounded
 *   (t + (t >> 8)) >> 8. Maximum error against the exact product: RASTER_FAST_MUL_MAX_ERROR
 *   level (checked over all 65536 pairs by test_rasterFastMath). The identities
 *   mul(x, 255) == x, mul(x, 0) == 0 and mul(255, 255) == 255 hold exactly, so the
 *   opaque and transparent shortcuts stay valid. Every kernel level uses the same
 *   formula, so the levels still agree bit for bit with each other.
 *
 * Gradient and composite constants follow in the sections below.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"

// Largest |fast - exact| of rasterMulUn8() over all operands in 0..255, in levels.
const uint32 RASTER_FAST_MUL_MAX_ERROR = 1;

// Gradients (rasterGradient.cpp). The square root is the hardware one, correctly rounded.
// The arc tangent series of eight terms leaves a truncation error of at most 1.9e-8 radian,
// that is RASTER_FAST_ATAN_MAX_ERROR_TURNS turns, which is at most
// RASTER_FAST_ATAN_MAX_ERROR_T in the gradient parameter t of 16.16 (t = turns * 65536).
const double RASTER_FAST_ATAN_MAX_ERROR_TURNS = 3.0e-9;
const double RASTER_FAST_ATAN_MAX_ERROR_T = 0.0002;
// Colour of a gradient: largest per channel |fast - exact| in levels, for stops at least
// RASTER_FAST_GRADIENT_MIN_SPAN units of t apart (a closer pair is a hard edge, see
// test_rasterFastMath). Measured, not analytic: the premultiplication is one fast product
// (1 level) and a step of t moves the colour by at most 255 / span levels.
const uint32 RASTER_FAST_GRADIENT_MAX_LEVELS = 2;
const int64 RASTER_FAST_GRADIENT_MIN_SPAN = 128;

// Largest per channel |fast - exact| of a Porter-Duff composite (rasterComposite, any operator
// and mask), in levels. Analytic: a fast product adds at most one level, and error passes
// through its operand with a factor of at most 1. The masked terms are mul(s, m) and
// mul(a, m) (1 each), then mul(sp, da) or mul(dc, 255 - sa) (at most 2 each), and two
// terms added give at most 4. The composite tests measure at most 3 on about a million
// pixels (test_rasterComposite prints the maximum).
const uint32 RASTER_FAST_COMPOSITE_MAX_ERROR = 4;

// Soft shadows (rasterBlur.cpp). Each of the six box passes rounds its mean to 1/256 of a level,
// so the blur before its last rounding is within 6 * 0.5 / 256 < 0.012 levels of the exact blur.
// RASTER_FAST_BLUR_MAX_ERROR is that bound (0.02 with the margin) in levels of the exact blur, and
// RASTER_FAST_BLUR_MAX_LEVELS is the bound after the last rounding to the nearest level: one level.
const double RASTER_FAST_BLUR_MAX_ERROR = 0.02;
const uint32 RASTER_FAST_BLUR_MAX_LEVELS = 1;

// Ramps (rasterRamp.cpp). The fast build reads the colour of a place from a table of the
// premultiplied colours at the places k / 2048, and only for a cell whose two stops have a
// premultiplied difference of a channel (alpha included) at most their distance in cells. Then
// the premultiplied colour changes by at most half a level over half a cell, and each colour is
// rounded once, so it differs from the exact one by at most one level; the bound stated is two.
// Cells with a hard edge, or a steeper segment, take the exact colour. The place itself is the
// same number in both builds, so an edge lies where it does in the exact build.
const uint32 RASTER_FAST_RAMP_MAX_LEVELS = 2;

/*
 * True when the library was compiled with VISION_FAST_MATH=1. The value comes from the
 * library object (rasterKernels.cpp), so a test binary compiled with a different
 * setting can detect the mismatch at run time.
 */
bool rasterFastMathEnabled();

#endif // __TBA_STL_VISION_RASTER_INTERNAL_RASTERFASTMATH_H
