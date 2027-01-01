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

#ifndef __TBA_STL_VISION_RASTER_INTERNAL_RASTERMATH_H
#define __TBA_STL_VISION_RASTER_INTERNAL_RASTERMATH_H

/*
 * rasterMath.h
 *
 * The functions of <math.h> which the path, stroke and gradient code needs, without the C
 * library (private to Vision). Angles are in radians.
 *
 * The functions are the same with and without VISION_FAST_MATH, so that a shape has the same
 * edges in both builds. They are called for the points of a shape and not for its pixels, and a
 * small error of an angle becomes a large one at the end of a large radius. What colours the
 * pixels of a gradient may use the approximations of rasterFastMath.h instead.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#if defined(_MSC_VER)
// Nor does a fused product move an edge in the fast build (see CMakeLists.txt for the others).
#pragma fp_contract(off)
#endif

const double RASTER_PI = 3.14159265358979323846;

// Largest |error| of the sine, cosine and arc tangent, for |angle| <= 1000.
const double RASTER_MATH_MAX_ERROR = 1e-12;

// False for an infinity and for NaN.
bool rasterFinite(double v);

// The largest whole number <= v, and the smallest >= v. Any v is allowed.
double rasterFloor(double v);
double rasterCeil(double v);

// What is left of v after whole multiples of m > 0, with the sign of v, as fmod().
double rasterFmod(double v, double m);

double rasterSqrt(double v);              // 0 for v <= 0, infinity for infinity
double rasterSin(double angle);
double rasterCos(double angle);
void rasterSinCos(double angle, double& sine, double& cosine);  // both, with one reduction
double rasterAtan2(double y, double x);   // -pi..pi, 0 for (0, 0)
double rasterAcos(double v);              // v is clamped to -1..1

inline double rasterAbs(double v) { return (v < 0) ? -v : v; }
inline double rasterMin(double a, double b) { return (b < a) ? b : a; }
inline double rasterMax(double a, double b) { return (a < b) ? b : a; }

#endif // __TBA_STL_VISION_RASTER_INTERNAL_RASTERMATH_H
