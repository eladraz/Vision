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

#ifndef VISION_VP8_FILTER_H
#define VISION_VP8_FILTER_H

/**
 * @addtogroup vision_codecs Image and compression codecs
 * @{
 */

/**
 * @file vp8Filter.h
 * @brief Deblock reconstructed VP8 keyframes (RFC 6386, section 15).
 * @author Elad Raz
 */

#include "xStl/types.h"

/** @brief VP8 in-loop edge filtering. */
class cVP8Filter
{
public:
    /** @brief Compute an absolute difference between edge samples.
     * @param a First sample.
     * @param b Second sample.
     * @return The absolute difference.
     */
    static int vp8Delta(int a, int b)
    {
        return a > b ? a - b : b - a;
    }

    /** @brief Clamp a signed filter intermediate.
     * @param value Sample or intermediate value.
     * @return The resulting sample or value.
     */
    static int vp8Signed(int value)
    {
        return value < -128 ? -128 : value > 127 ? 127 : value;
    }

    // q starts just inside the edge. A negative step crosses to the other block.
    /** @brief Filter samples across one edge subject to thresholds.
     * @param q First sample on the near side of the edge.
     * @param step Sample stride across the edge.
     * @param outer True for a macroblock boundary.
     * @param simple True to use the simple filter.
     * @param limit Edge difference threshold.
     * @param interior Interior difference threshold.
     * @param hev High edge variance threshold.
     */
    static void vp8FilterSample(uint8* q, int step, bool outer, bool simple, int limit, int interior, int hev)
    {
        uint8* p = q - step;
        int delta = q[0] - p[0];
        if (2 * vp8Delta(q[0], p[0]) + vp8Delta(p[-step], q[step]) / 2 > limit) return;
        if (!simple)
        {
            for (int i = 0; i < 3; ++i)
                if (vp8Delta(p[-i * step], p[-(i + 1) * step]) > interior ||
                    vp8Delta(q[i * step], q[(i + 1) * step]) > interior) return;
        }

        bool narrow = simple || vp8Delta(p[0], p[-step]) > hev || vp8Delta(q[0], q[step]) > hev;
        int correction = (outer || narrow) ? vp8Signed(p[-step] - q[step]) : 0;
        int weight = vp8Signed(3 * delta + correction);
        if (outer && !narrow)
        {
            // Smooth macroblock boundaries spread the correction over three pairs.
            for (int i = 0; i < 3; ++i)
            {
                int change = (9 * (3 - i) * weight + 63) >> 7;
                p[-i * step] = cVP8Prediction::vp8Sample(p[-i * step] + change);
                q[i * step] = cVP8Prediction::vp8Sample(q[i * step] - change);
            }
            return;
        }

        int change = vp8Signed(weight + 4) >> 3;
        p[0] = cVP8Prediction::vp8Sample(p[0] + (vp8Signed(weight + 3) >> 3));
        q[0] = cVP8Prediction::vp8Sample(q[0] - change);
        if (!narrow)
        {
            int half = (change + 1) >> 1;
            p[-step] = cVP8Prediction::vp8Sample(p[-step] + half);
            q[step] = cVP8Prediction::vp8Sample(q[step] - half);
        }
    }

    /** @brief Apply the in-loop edge filter to a block.
     * @param base First sample of the block.
     * @param stride Bytes between rows.
     * @param side Block width and height in samples.
     * @param haveLeft True if a left neighbor exists.
     * @param haveTop True if a top neighbor exists.
     * @param internalEdges True to filter internal block edges.
     * @param simple True to use the simple filter.
     * @param level Filter strength.
     * @param sharpness Filter sharpness.
     */
    static void filterBlock(uint8* base, int stride, int side, bool haveLeft, bool haveTop,
                            bool internalEdges, bool simple, int level, int sharpness)
    {
        if (!level || (simple && side == 8)) return;
        int interior = level;
        if (sharpness)
        {
            interior >>= sharpness > 4 ? 2 : 1;
            if (interior > 9 - sharpness) interior = 9 - sharpness;
            if (!interior) interior = 1;
        }
        int hev = level >= 40 ? 2 : level >= 15 ? 1 : 0;

        // Vertical edges precede horizontal edges. Within each pass the exterior
        // boundary must be updated before any touching subblock boundaries.
        for (int axis = 0; axis < 2; ++axis)
        {
            int across = axis ? stride : 1;
            int along = axis ? 1 : stride;
            bool neighbor = axis ? haveTop : haveLeft;
            for (int edge = neighbor ? 0 : 4; edge < side; edge += 4)
            {
                if (edge && !internalEdges) break;
                int limit = 2 * level + interior + (edge ? 0 : 4);
                for (int i = 0; i < side; ++i)
                    vp8FilterSample(base + edge * across + i * along, across, edge == 0,
                                    simple, limit, interior, hev);
            }
        }
    }

};

/** @} */

#endif // VISION_VP8_FILTER_H
