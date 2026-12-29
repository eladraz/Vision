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
 * rasterGradient.cpp
 *
 * The numeric helpers of the gradient sampler. Each function returns the bits of
 * the reference loop of rasterComposite.cpp (the 80-step Newton square root and the
 * 40-term arc tangent series), by stopping only when the rest of the loop provably
 * cannot change its result. The argument for each is in its comment.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/raster/internal/rasterGradient.h"

double rasterGradientSqrt(double v)
{
    if (v <= 0.0)
        return 0.0;
    // The reference: x0 = max(v, 1), then x_{k+1} = f(x_k) = 0.5 * (x_k + v / x_k) for 80
    // steps, and the result is x_80. f depends only on x and v, so the sequence is
    // determined by x_k alone, and two cases end it early:
    //  - a fixed point, f(x_k) == x_k: every later step gives x_k again, so x_80 == x_k.
    //  - a 2-cycle, f(x_k) == x_{k-1}: the sequence alternates from x_{k-1}, so x_j is
    //    x_{k-1} when j - (k-1) is even and x_k when it is odd. x_80 follows from the parity.
    // Newton iteration in floating point ends in one of these two forms, so the loop
    // usually stops well before 80 steps. Any other case (NaN, infinity) runs all 80
    // steps exactly as the reference does, because NaN never compares equal.
    double x = (v > 1.0) ? v : 1.0;
    double xPrev = 0.0;
    bool havePrev = false;
    int k = 0;
    while (k < 80)
    {
        double next = 0.5 * (x + v / x);
        if (next == x)
            return x;
        if (havePrev && (next == xPrev))
            return (((80 - (k - 1)) % 2) == 0) ? xPrev : x;
        xPrev = x;
        havePrev = true;
        x = next;
        k++;
    }
    return x;
}

double rasterGradientAtan2(double y, double x)
{
    const double PI = 3.14159265358979323846;
    double p = (y < 0) ? -y : y;
    double q = (x < 0) ? -x : x;
    if ((p == 0.0) && (q == 0.0))
        return 0.0;
    double mx = (p > q) ? p : q;
    double mn = (p > q) ? q : p;
    double r = mn / mx;
    double base = 0.0;
    if (r > 0.41421356237309503)
    {
        r = (r - 1.0) / (r + 1.0);
        base = PI / 4;
    }
    // The reference sums c_n = (+-term_n) / (2n + 1) for n = 0..39, with term_n = r^(2n+1)
    // computed by term *= r2. Early exit, with c_n the next contribution, m = |c_n|:
    //  - the terms never grow: r2 <= 1 and the rounding of a product is monotone, so
    //    term_{n'} <= term_n for n' >= n; the divisor only grows, so |c_{n'}| <= m.
    //  - rounding is monotone: if sum + m and sum - m both round to sum, then every
    //    value in [sum - m, sum + m] rounds to sum, so each |c_{n'}| <= m leaves sum
    //    unchanged, and so do all the remaining additions.
    // So the test (sum + m == sum) && (sum - m == sum) ends the series with the reference's
    // sum. A NaN never passes the test, so NaN inputs run all 40 terms as before. The sum
    // starts at +0 and never becomes -0, so no sign of zero is affected.
    double sum = 0.0;
    double term = r;
    double r2 = r * r;
    for (int n = 0; n < 40; n++)
    {
        double c = ((n & 1) ? -term : term) / (2 * n + 1);
        double m = (c < 0) ? -c : c;
        if (((sum + m) == sum) && ((sum - m) == sum))
            break;
        sum += c;
        term *= r2;
    }
    double a = base + sum;
    if (p > q)
        a = PI / 2 - a;
    if (x < 0)
        a = PI - a;
    if (y < 0)
        a = -a;
    return a;
}
