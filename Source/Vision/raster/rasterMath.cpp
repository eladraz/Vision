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
 * rasterMath.cpp
 *
 * Mathematical functions without the C library (see rasterMath.h).
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterMath.h"
#include "Vision/raster/internal/rasterGradient.h"

namespace {

// From here on every double is a whole number.
const double WHOLE = 4503599627370496.0;   // 2^52

// The sine of r, |r| <= pi / 4, and the cosine, by their Taylor series in z = r * r.
double sineSmall(double r)
{
    const double z = r * r;
    // The first omitted term is r^19 / 19! < 1e-19.
    double p = 1.0 / 355687428096000.0;
    p = p * z - 1.0 / 1307674368000.0;
    p = p * z + 1.0 / 6227020800.0;
    p = p * z - 1.0 / 39916800.0;
    p = p * z + 1.0 / 362880.0;
    p = p * z - 1.0 / 5040.0;
    p = p * z + 1.0 / 120.0;
    p = p * z - 1.0 / 6.0;
    return r + r * z * p;
}

double cosineSmall(double r)
{
    const double z = r * r;
    // The first omitted term is r^20 / 20! < 1e-20.
    double p = -1.0 / 6402373705728000.0;
    p = p * z + 1.0 / 20922789888000.0;
    p = p * z - 1.0 / 87178291200.0;
    p = p * z + 1.0 / 479001600.0;
    p = p * z - 1.0 / 3628800.0;
    p = p * z + 1.0 / 40320.0;
    p = p * z - 1.0 / 720.0;
    p = p * z + 1.0 / 24.0;
    p = p * z - 0.5;
    return 1.0 + z * p;
}

// The sine of angle + quarters * pi / 2.
double sine(double angle, int32 quarters)
{
    if (!rasterFinite(angle))
        return 0;
    // Whole turns first, so that the count of quarters fits an integer.
    if (rasterAbs(angle) > 1e6)
        angle = rasterFmod(angle, 2 * RASTER_PI);
    const double count = rasterFloor(angle / (RASTER_PI / 2) + 0.5);
    // pi / 2 in two parts: the product of the first with a small count is exact.
    const double r = (angle - count * 1.57079632673412561417) - count * 6.07710050650619224932e-11;
    switch (((int32)count + quarters) & 3)
    {
    case 0: return sineSmall(r);
    case 1: return cosineSmall(r);
    case 2: return -sineSmall(r);
    default: return -cosineSmall(r);
    }
}

} // namespace

bool rasterFinite(double v)
{
    // Infinity less itself is NaN, and NaN equals nothing. The compiler may contract products
    // but not assume finite values, so the comparison stays.
    return (v - v) == 0;
}

double rasterFloor(double v)
{
    if (!(rasterAbs(v) < WHOLE))
        return v;
    const double t = (double)(int64)v;
    return (t > v) ? t - 1 : t;
}

double rasterCeil(double v)
{
    if (!(rasterAbs(v) < WHOLE))
        return v;
    const double t = (double)(int64)v;
    return (t < v) ? t + 1 : t;
}

double rasterFmod(double v, double m)
{
    if (!rasterFinite(v) || !(m > 0) || !rasterFinite(m))
        return 0;
    double rest = rasterAbs(v);
    // Long division: the largest m * 2^k first. Every subtraction is exact.
    if (rest >= m)
    {
        double part = m;
        while (part <= rest * 0.5)
            part *= 2;
        for (; part >= m; part *= 0.5)
            if (rest >= part)
                rest -= part;
    }
    return (v < 0) ? -rest : rest;
}

double rasterSqrt(double v)
{
    // The instruction of the processor is the fastest and, by IEEE 754, correctly rounded as
    // well, so it serves the exact build too. rasterGradientSqrt() is there to keep old bits. Where
    // there is no instruction its iteration is used, which has no end for an infinity.
    if (v > 0 && !rasterFinite(v))
        return v;
    return rasterGradientSqrtFast(v);
}

double rasterSin(double angle)
{
    return sine(angle, 0);
}

double rasterCos(double angle)
{
    return sine(angle, 1);
}

void rasterSinCos(double angle, double& sn, double& cs)
{
    // The same reduction as sine(), so that both results are those of rasterSin() and rasterCos().
    if (!rasterFinite(angle))
    {
        sn = 0;
        cs = 0;
        return;
    }
    if (rasterAbs(angle) > 1e6)
        angle = rasterFmod(angle, 2 * RASTER_PI);
    const double count = rasterFloor(angle / (RASTER_PI / 2) + 0.5);
    const double r = (angle - count * 1.57079632673412561417) - count * 6.07710050650619224932e-11;
    const double a = sineSmall(r), b = cosineSmall(r);
    switch ((int32)count & 3)
    {
    case 0: sn = a; cs = b; break;
    case 1: sn = b; cs = -a; break;
    case 2: sn = -a; cs = -b; break;
    default: sn = -b; cs = a; break;
    }
}

double rasterAtan2(double y, double x)
{
    return rasterGradientAtan2(y, x);
}

double rasterAcos(double v)
{
    v = rasterMax(-1, rasterMin(1, v));
    return rasterAtan2(rasterSqrt((1 - v) * (1 + v)), v);
}
