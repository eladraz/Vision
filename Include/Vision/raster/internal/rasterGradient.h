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


#ifndef __TBA_STL_VISION_RASTER_INTERNAL_RASTERGRADIENT_H
#define __TBA_STL_VISION_RASTER_INTERNAL_RASTERGRADIENT_H

/*
 * rasterGradient.h
 *
 * Numeric helpers of the gradient sampler (private to Vision). The functions below
 * return exactly the bits of the reference loops they replace (see rasterGradient.cpp
 * for the argument); they are exported so that the differential tests can compare them
 * with the reference directly. The VISION_FAST_MATH versions follow.
 *
 *   rasterGradientSqrt(v)   the 80-step Newton iteration of v >= 0 (0 for v <= 0)
 *   rasterGradientAtan2(y, x)  the 40-term series of atan2 of the reference
 *
 * Author: Elad Raz <e@eladraz.com>
 */

// The square root of the reference: Newton iteration with a fixed count of 80 steps.
double rasterGradientSqrt(double v);

// The arc tangent of the reference: the series of 40 terms, with the same reduction.
double rasterGradientAtan2(double y, double x);

/*
 * The VISION_FAST_MATH versions (see rasterFastMath.h for the bounds):
 *
 *   rasterGradientSqrtFast(v)  the hardware square root for v >= 0 (0 for v <= 0)
 *   rasterGradientAtan2Fast(y, x)  the same reduction as the reference, with the series of
 *                              eight terms in z = r * r; the angle is within
 *                              RASTER_FAST_ATAN_MAX_ERROR_TURNS of the reference
 */
double rasterGradientSqrtFast(double v);
double rasterGradientAtan2Fast(double y, double x);

#endif // __TBA_STL_VISION_RASTER_INTERNAL_RASTERGRADIENT_H
