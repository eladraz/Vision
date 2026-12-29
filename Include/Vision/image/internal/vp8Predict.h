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

#ifndef VISION_VP8_PREDICT_H
#define VISION_VP8_PREDICT_H

/**
 * @addtogroup vision_codecs Image and compression codecs
 * @{
 */

/**
 * @file vp8Predict.h
 * @brief VP8 keyframe prediction and inverse transforms (RFC 6386, sections 12 and 14).
 * @author Elad Raz
 */

#include "xStl/types.h"

/** @brief VP8 prediction and inverse transforms. */
class cVP8Prediction
{
public:
    /** @brief Clamp a reconstructed sample to the byte range.
     * @param value Sample or intermediate value.
     * @return The resulting sample or value.
     */
    static uint8 vp8Sample(int32 value)
    {
        return value < 0 ? 0 : value > 255 ? 255 : (uint8)value;
    }

    // The caller supplies a padded top row and left column. Only DC prediction
    // distinguishes the artificial borders from actual reconstructed neighbors.
    /** @brief Predict a large luma or chroma block from neighboring samples.
     * @param dst Destination block with padded neighbors.
     * @param stride Bytes between rows.
     * @param size Block width and height.
     * @param mode VP8 prediction mode.
     * @param haveLeft True if a left neighbor exists.
     * @param haveTop True if a top neighbor exists.
     */
    static void predictLarge(uint8* dst, int stride, int size, int mode, bool haveLeft, bool haveTop)
    {
        const uint8* top = dst - stride;
        int dc = 128;
        if (!mode && (haveLeft || haveTop))
        {
            int sum = 0;
            for (int i = 0; i < size; ++i)
            {
                if (haveLeft) sum += dst[i * stride - 1];
                if (haveTop) sum += top[i];
            }
            int count = haveLeft && haveTop ? size * 2 : size;
            dc = (sum + count / 2) / count;
        }
        for (int y = 0; y < size; ++y)
        {
            uint8* row = dst + y * stride;
            for (int x = 0; x < size; ++x)
            {
                if (mode == 1) row[x] = top[x];
                else if (mode == 2) row[x] = row[-1];
                else if (mode == 3) row[x] = vp8Sample(row[-1] + top[x] - top[-1]);
                else row[x] = (uint8)dc;
            }
        }
    }

    /** @brief Average adjacent edge samples.
     * @param edge Array of neighboring edge samples.
     * @param index Sample index in the edge.
     * @return The resulting sample or value.
     */
    static uint8 vp8Half(const uint8* edge, int index)
    {
        return (uint8)((edge[index] + edge[index + 1] + 1) >> 1);
    }

    /** @brief Smooth three neighboring edge samples.
     * @param edge Array of neighboring edge samples.
     * @param index Sample index in the edge.
     * @return The resulting sample or value.
     */
    static uint8 vp8Smooth(const uint8* edge, int index)
    {
        return (uint8)((edge[index - 1] + 2 * edge[index] + edge[index + 1] + 2) >> 2);
    }

    // Project onto a line through the corner. The major axis advances in
    // half-sample steps until the projection crosses onto the other edge.
    /** @brief Predict a diagonal sample from the edge.
     * @param edge Array of neighboring edge samples.
     * @param position Position along the diagonal.
     * @param direction Direction of the diagonal projection.
     * @return The resulting sample or value.
     */
    static uint8 vp8Diagonal(const uint8* edge, int position, int direction)
    {
        if (position < 0) return vp8Smooth(edge, direction * (position + 1));
        if (position & 1) return vp8Smooth(edge, direction * ((position + 1) / 2));
        return vp8Half(edge, direction * (position / 2) - (direction < 0 ? 1 : 0));
    }

    /** @brief Predict a 4 by 4 luma block from its neighbors.
     * @param dst Destination block with padded neighbors.
     * @param stride Bytes between rows.
     * @param mode VP8 prediction mode.
     * @param topRight Samples to the right of the top edge.
     */
    static void predictSmall(uint8* dst, int stride, int mode, const uint8* topRight)
    {
        if (mode <= 1)
        {
            predictLarge(dst, stride, 4, mode ? 3 : 0, true, true);
            return;
        }

        // Negative offsets run down the left edge, positive offsets run along
        // the top. Replicate the terminal samples for the three-tap filter.
        uint8 samples[15];
        uint8* edge = samples + 5;
        edge[0] = dst[-stride - 1];
        for (int i = 0; i < 4; ++i)
        {
            edge[-1 - i] = dst[i * stride - 1];
            edge[1 + i] = dst[i - stride];
            edge[5 + i] = topRight[i];
        }
        edge[-5] = edge[-4];
        edge[9] = edge[8];
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x)
            {
                uint8& pixel = dst[y * stride + x];
                switch (mode)
                {
                case 2: pixel = vp8Smooth(edge, 1 + x); break;
                case 3: pixel = vp8Smooth(edge, -1 - y); break;
                case 4: pixel = vp8Smooth(edge, 2 + x + y); break;
                case 5: pixel = vp8Smooth(edge, x - y); break;
                case 6: pixel = vp8Diagonal(edge, 2 * x - y, 1); break;
                case 7:
                    // At the far right VP8 uses the final two filtered samples.
                    if (x == 3 && y >= 2) pixel = vp8Smooth(edge, 4 + y);
                    else if (y & 1) pixel = vp8Smooth(edge, 2 + x + y / 2);
                    else pixel = vp8Half(edge, 1 + x + y / 2);
                    break;
                case 8: pixel = vp8Diagonal(edge, 2 * y - x, -1); break;
                case 9:
                    if (2 * y + x >= 6) pixel = edge[-4];
                    else if (x & 1) pixel = vp8Smooth(edge, -2 - y - x / 2);
                    else pixel = vp8Half(edge, -2 - y - x / 2);
                    break;
                }
            }
    }

    // Read four columns, writing the results transposed so the second pass
    // applies the identical transform to the rows.
    /** @brief Apply one pass of the inverse cosine transform.
     * @param input Input transform coefficients.
     * @param output Output transform coefficients.
     */
    static void vp8CosinePass(const int32* input, int32* output)
    {
        for (int i = 0; i < 4; ++i)
        {
            int32 even = input[i] + input[i + 8];
            int32 odd = input[i] - input[i + 8];
            int64 first = input[i + 4], third = input[i + 12];
            // Round each fixed-point product separately, before addition.
            int32 outer = (int32)((first * 85627) >> 16) + (int32)((third * 35468) >> 16);
            int32 inner = (int32)((first * 35468) >> 16) - (int32)((third * 85627) >> 16);
            output[4 * i] = even + outer;
            output[4 * i + 1] = odd + inner;
            output[4 * i + 2] = odd - inner;
            output[4 * i + 3] = even - outer;
        }
    }

    /** @brief Add inverse-transformed coefficients to a predicted block.
     * @param dst Destination block with padded neighbors.
     * @param stride Bytes between rows.
     * @param coeff Transform coefficients to add.
     */
    static void idct(uint8* dst, int stride, const int32* coeff)
    {
        int32 columns[16], pixels[16];
        vp8CosinePass(coeff, columns);
        vp8CosinePass(columns, pixels);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x)
            {
                uint8& sample = dst[y * stride + x];
                sample = vp8Sample(sample + ((pixels[y * 4 + x] + 4) >> 3));
            }
    }

    /** @brief Apply one pass of the inverse Walsh transform.
     * @param input Input transform coefficients.
     * @param output Output transform coefficients.
     */
    static void vp8WalshPass(const int32* input, int32* output)
    {
        for (int i = 0; i < 4; ++i)
        {
            int32 upper = input[i] + input[i + 4];
            int32 lower = input[i + 8] + input[i + 12];
            int32 left = input[i] - input[i + 4];
            int32 right = input[i + 8] - input[i + 12];
            output[4 * i] = upper + lower;
            output[4 * i + 1] = upper - lower;
            output[4 * i + 2] = left - right;
            output[4 * i + 3] = left + right;
        }
    }

    /** @brief Inverse-transform DC coefficients.
     * @param in Input transform coefficients.
     * @param out Output transform coefficients.
     */
    static void walsh(const int32* in, int32* out)
    {
        int32 columns[16];
        vp8WalshPass(in, columns);
        vp8WalshPass(columns, out);
        for (int i = 0; i < 16; ++i) out[i] = (out[i] + 3) >> 3;
    }

};

/** @} */

#endif // VISION_VP8_PREDICT_H
