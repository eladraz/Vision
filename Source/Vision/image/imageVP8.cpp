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

/**
 * @file imageVP8.cpp
 * @brief Decode VP8 keyframes for WebP (RFC 6386, sections 8-15).
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/internal/imageVP8.h"
#include "xStl/utils/move.h"
#include "Vision/image/internal/vp8Tables.h"
#include "Vision/image/internal/vp8Predict.h"
#include "Vision/image/internal/vp8Filter.h"

namespace
{
    /** @brief Numeric operations for a VP8 frame header and samples. */
    class cVP8FrameValues
    {
    public:
        /** @brief Clamp a value to the requested range. */
        static int bound(int value, int low, int high)
        {
            return value < low ? low : value > high ? high : value;
        }
        /** @brief Read a little-endian 24-bit header value. */
        static uint32 little24(const uint8* bytes)
        {
            return bytes[0] | (uint32(bytes[1]) << 8) | (uint32(bytes[2]) << 16);
        }

    };

    // Maintain an eight-bit window over one independently coded partition.
    /** @brief Read a VP8 boolean-coded partition. */
    class cRangeReader
    {
        const uint8* bytes;
        uint32 size, position, value, range;

    public:
        /** @brief Decode a sub-block prediction mode using neighboring modes. */
        int smallMode(int above, int left);
        /** @brief Decode a non-zero coefficient magnitude. */
        int magnitude(const uint8* probabilities);
        bool valid;
        /** @brief Leave the decoder inactive until a partition is supplied. */
        cRangeReader() : bytes(NULL), size(0), position(0), value(0), range(255), valid(false) {}
        /** @brief Initialize the reader with count encoded bytes. */
        void begin(const uint8* data, uint32 count)
        {
            bytes = data;
            size = count * 8;
            position = 8;
            valid = count > 0;
            value = count ? bytes[0] : 0;
            range = 255;
        }
        /** @brief Read a bit using the supplied probability. */
        int bit(int probability = 128)
        {
            uint32 split = 1 + ((range - 1) * probability >> 8);
            bool upper = value >= split;
            if (upper)
            {
                value -= split;
                range -= split;
            }
            else
                range = split;
            while (range < 128)
            {
                range <<= 1;
                value <<= 1;
                if (position < size)
                    value |= (bytes[position >> 3] >> (7 - (position & 7))) & 1;
                else
                    valid = false;
                ++position;
            }
            return upper ? 1 : 0;
        }
        /** @brief Read an unsigned number of count bits. */
        int number(int count)
        {
            int value = 0;
            while (count--)
                value = value * 2 + bit();
            return value;
        }
        /** @brief Read an optional signed delta of count bits. */
        int delta(int count)
        {
            if (!bit()) return 0;
            int magnitude = number(count);
            return bit() ? -magnitude : magnitude;
        }
    };

    /** @brief Quantization factors for a VP8 segment. */
    struct cQuantizers
    {
        int y[2], y2[2], uv[2], level;
        /** @brief Configure quantizers from a base value and deltas. */
        void configure(int q, const int* delta)
        {
            y[0] = dcScale[cVP8FrameValues::bound(q + delta[0], 0, 127)];
            y[1] = acScale[cVP8FrameValues::bound(q, 0, 127)];
            y2[0] = dcScale[cVP8FrameValues::bound(q + delta[1], 0, 127)] * 2;
            y2[1] = cVP8FrameValues::bound(acScale[cVP8FrameValues::bound(q + delta[2], 0, 127)] * 155 / 100, 8, 441);
            uv[0] = cVP8FrameValues::bound(dcScale[cVP8FrameValues::bound(q + delta[3], 0, 127)], 0, 132);
            uv[1] = acScale[cVP8FrameValues::bound(q + delta[4], 0, 127)];
        }
    };

    // A row and a column of contexts suffice for all coefficient planes.
    // Entries 0..3 are Y, 4..5 U, 6..7 V, and 8 the optional Y2 block.
    /** @brief Neighboring block contexts for entropy decoding. */
    struct cContext
    {
        uint8 modes[4], nonzero[9];
        /** @brief Reset neighboring block contexts. */
        void reset()
        {
            for (uint i = 0; i < 4; ++i)
                modes[i] = 0;
            for (uint i = 0; i < 9; ++i)
                nonzero[i] = 0;
        }
    };

    /** @brief A padded reconstructed VP8 sample plane. */
    struct cPlane
    {
        cBuffer bytes;
        int stride, side;
        /** @brief Allocate a padded plane for the block grid. */
        void allocate(int cols, int rows, int block)
        {
            side = block;
            stride = cols * side + 5;
            bytes.changeSize(stride * (rows * side + 1));
            uint8* p = bytes.getBuffer();
            for (int i = 0; i < stride; ++i)
                p[i] = 127;
            for (int i = 1; i <= rows * side; ++i)
                p[i * stride] = 129;
        }
        /** @brief Locate a sample relative to the first unpadded pixel. */
        uint8* at(int x, int y) { return bytes.getBuffer() + stride * (y + 1) + 1 + x; }
    };

    int cRangeReader::smallMode(int above, int left)
    {
        const uint8* p = modeProbability + 9 * (above * 10 + left);
        if (!bit(p[0])) return 0;
        if (!bit(p[1])) return 1;
        if (!bit(p[2])) return 2;
        if (!bit(p[3]))
        {
            if (!bit(p[4])) return 3;
            return bit(p[5]) ? 6 : 5;
        }
        if (!bit(p[6])) return 4;
        if (!bit(p[7])) return 7;
        return bit(p[8]) ? 9 : 8;
    }

    int cRangeReader::magnitude(const uint8* p)
    {
        if (!bit(p[2])) return 1;
        if (!bit(p[3])) return bit(p[4]) ? 3 + bit(p[5]) : 2;
        int category;
        if (!bit(p[6]))
            category = bit(p[7]);
        else if (!bit(p[8]))
            category = 2 + bit(p[9]);
        else
            category = 4 + bit(p[10]);
        static const uint8 probability[6][11] = {
            {159},
            {165, 145},
            {173, 148, 140},
            {176, 155, 140, 135},
            {180, 157, 141, 134, 130},
            {254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129}};
        int extra = 0;
        for (int i = 0; i < (category == 5 ? 11 : category + 1); ++i)
            extra = extra * 2 + bit(probability[category][i]);
        return 3 + (2 << category) + extra;
    }

    /** @brief Decode and reconstruct a VP8 keyframe. */
    class cVP8Frame
    {
        cRangeReader control, tokens[8];
        cPlane planes[3];
        cQuantizers segment[4];
        int cols, rows, partitionCount, skipProbability, segmentProbability[3];
        int referenceDelta, modeDelta, sharpness;
        bool updateMap, simple, filtering;
        uint8 probabilities[1056];
        cBuffer filter;
        cSArray<cContext> above;
        cContext left;

        /** @brief Parse the frame header and coded partitions. */
        bool parse(const uint8* data, uint32 size, uint32 length)
        {
            // Segmentation, filter strength and quantizer deltas precede the
            // arithmetic coding tables shared by all token partitions.
            control.begin(data, length);
            if (control.bit()) return false;
            control.bit(); // Clamping hint
            int quality[4] = {}, strength[4] = {};
            bool absolute = false;
            updateMap = false;
            if (control.bit())
            {
                updateMap = control.bit() != 0;
                if (control.bit())
                {
                    absolute = control.bit() != 0;
                    for (int i = 0; i < 4; ++i)
                        quality[i] = control.delta(7);
                    for (int i = 0; i < 4; ++i)
                        strength[i] = control.delta(6);
                }
                if (updateMap)
                    for (int i = 0; i < 3; ++i)
                        segmentProbability[i] = control.bit() ? control.number(8) : 255;
            }
            simple = control.bit() != 0;
            int level = control.number(6);
            filtering = level != 0;
            sharpness = control.number(3);
            referenceDelta = modeDelta = 0;
            if (control.bit() && control.bit())
            {
                referenceDelta = control.delta(6);
                for (int i = 1; i < 4; ++i)
                    control.delta(6);
                modeDelta = control.delta(6);
                for (int i = 1; i < 4; ++i)
                    control.delta(6);
            }
            partitionCount = 1 << control.number(2);
            int q = control.number(7);
            int delta[5];
            for (int i = 0; i < 5; ++i)
                delta[i] = control.delta(4);
            for (int i = 0; i < 4; ++i)
            {
                segment[i].configure(quality[i] + (absolute ? 0 : q), delta);
                segment[i].level = level ? cVP8FrameValues::bound(strength[i] + (absolute ? 0 : level), 0, 63) : 0;
            }
            control.bit(); // Entropy refresh has no effect on a single image.
            for (uint i = 0; i < 1056; ++i)
                probabilities[i] =
                    control.bit(updateProbability[i]) ? control.number(8) : initialProbability[i];
            skipProbability = control.bit() ? control.number(8) : -1;
            uint32 position = length + 3 * (partitionCount - 1);
            if (!control.valid || position > size) return false;
            for (int i = 0; i < partitionCount; ++i)
            {
                uint32 count =
                    i + 1 == partitionCount ? size - position : cVP8FrameValues::little24(data + length + i * 3);
                if (count > size - position) return false;
                tokens[i].begin(data + position, count);
                position += count;
            }
            return true;
        }

        bool residual(cRangeReader& reader, int type, uint8& up, uint8& prev, const int* factors,
                      int32* coeff, bool skip)
        {
            static const uint8 bands[16] = {0, 1, 2, 3, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 7};
            static const uint8 zigzag[16] = {0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15};
            int context = up + prev;
            // After a zero coefficient the end-of-block branch is omitted.
            bool any = false, zero = false;
            if (!skip)
                for (int k = type ? 0 : 1; k < 16; ++k)
                {
                    const uint8* p = probabilities + ((type * 8 + bands[k]) * 3 + context) * 11;
                    if (!zero && !reader.bit(p[0])) break;
                    zero = !reader.bit(p[1]);
                    if (zero)
                    {
                        context = 0;
                        continue;
                    }
                    any = true;
                    int v = reader.magnitude(p);
                    context = v > 1 ? 2 : 1;
                    coeff[zigzag[k]] = (reader.bit() ? -v : v) * factors[k != 0];
                }
            up = prev = any ? 1 : 0;
            return any;
        }

        /** @brief Decode and reconstruct the macroblock at x, y. */
        bool macroblock(int x, int y)
        {
            cRangeReader& reader = tokens[y % partitionCount];
            cContext& top = above[x];
            int id = 0;
            if (updateMap)
            {
                int branch = control.bit(segmentProbability[0]);
                id = branch * 2 + control.bit(segmentProbability[branch + 1]);
            }
            cQuantizers& quant = segment[id];
            bool skip = skipProbability >= 0 && control.bit(skipProbability);
            bool splitModes = !control.bit(145);
            int style = 0;
            uint8 modes[16];
            if (!splitModes)
            {
                style = control.bit(156) ? 2 + control.bit(128) : control.bit(163);
                static const uint8 map[4] = {0, 2, 3, 1};
                for (int i = 0; i < 4; ++i)
                    top.modes[i] = left.modes[i] = map[style];
            }
            else
                for (int v = 0; v < 4; ++v)
                    for (int u = 0; u < 4; ++u)
                    {
                        int mode = control.smallMode(top.modes[u], left.modes[v]);
                        modes[v * 4 + u] = top.modes[u] = left.modes[v] = mode;
                    }
            int chroma = control.bit(142) ? (control.bit(114) ? 2 + control.bit(183) : 1) : 0;
            if (!control.valid) return false;
            int32 dc[16] = {};
            bool any = false;
            if (!splitModes)
            {
                int32 block[16] = {};
                any = residual(reader, 1, top.nonzero[8], left.nonzero[8], quant.y2, block, skip);
                cVP8Prediction::walsh(block, dc);
            }
            for (int plane = 0; plane < 3; ++plane)
            {
                cPlane& pixels = planes[plane];
                int n = pixels.side / 4, stride = pixels.stride;
                int start = plane ? 2 + plane * 2 : 0;
                uint8* base = pixels.at(x * pixels.side, y * pixels.side);
                if (plane || !splitModes)
                    cVP8Prediction::predictLarge(base, stride, pixels.side, plane ? chroma : style, x > 0, y > 0);
                // All right-edge subblocks refer to the same top-right samples.
                uint8 extra[4];
                if (!plane && splitModes)
                    for (int i = 0; i < 4; ++i)
                        extra[i] = base[(x + 1 == cols ? 15 : 16 + i) - stride];
                for (int v = 0; v < n; ++v)
                    for (int u = 0; u < n; ++u)
                    {
                        uint8* dst = base + 4 * (v * stride + u);
                        if (!plane && splitModes)
                            cVP8Prediction::predictSmall(dst, stride, modes[v * 4 + u],
                                         u == 3 ? extra : dst - stride + 4);
                        int32 block[16] = {};
                        if (!plane && !splitModes) block[0] = dc[v * 4 + u];
                        bool active = residual(reader,
                                               plane   ? 2
                                               : splitModes ? 3
                                                       : 0,
                                               top.nonzero[start + u], left.nonzero[start + v],
                                               plane ? quant.uv : quant.y, block, skip);
                        if (active || block[0]) cVP8Prediction::idct(dst, stride, block);
                        any |= active;
                    }
            }
            int level = cVP8FrameValues::bound(quant.level + referenceDelta + (splitModes ? modeDelta : 0), 0, 63);
            filter[y * cols + x] = level | ((splitModes || any) ? 128 : 0);
            return skip || reader.valid;
        }

        /** @brief Apply the VP8 in-loop filter to reconstructed edges. */
        void finishEdges()
        {
            if (!filtering) return;
            for (int y = 0; y < rows; ++y)
                for (int x = 0; x < cols; ++x)
                {
                    int flags = filter[y * cols + x], level = flags & 63;
                    if (!level) continue;
                    for (int plane = 0; plane < (simple ? 1 : 3); ++plane)
                    {
                        cPlane& p = planes[plane];
                        cVP8Filter::filterBlock(p.at(x * p.side, y * p.side), p.stride, p.side, x > 0, y > 0,
                                    (flags & 128) != 0, simple, level, sharpness);
                    }
                }
        }

        // Reconstruct centered 4:2:0 chroma at luma sample coordinates.
        /** @brief Sample a reconstructed plane within image boundaries. */
        int color(cPlane& plane, int x, int y, int width, int height)
        {
            int dx = ((x & 1) ? x + 1 < width : x > 0) ? ((x & 1) ? 1 : -1) : 0;
            int dy = ((y & 1) ? y + 1 < height : y > 0) ? ((y & 1) ? plane.stride : -plane.stride) : 0;
            uint8* p = plane.at(x / 2, y / 2);
            return ((9 * p[0] + 3 * p[dx] + 3 * p[dy] + p[dx + dy] + 8) >> 4) - 128;
        }

    public:
        /** @brief Decode a keyframe within the pixel budget. */
        bool decode(const uint8* data, uint32 size, cImage& output, uint32 maxPixels)
        {
            if (!data || size < 10 || size > 16777216) return false;
            uint32 tag = cVP8FrameValues::little24(data);
            if ((tag & 1) || !(tag & 16) || ((tag >> 1) & 7) > 3 || data[3] != 0x9d || data[4] != 1 ||
                data[5] != 42)
                return false;
            int width = data[6] + ((data[7] & 63) << 8), height = data[8] + ((data[9] & 63) << 8);
            if (!width || !height || uint32(width * height) > maxPixels || width * height > 16000000)
                return false;
            uint32 length = tag >> 5;
            if (!length || length > size - 10 || !parse(data + 10, size - 10, length)) return false;
            cols = (width + 15) / 16;
            rows = (height + 15) / 16;
            for (int plane = 0; plane < 3; ++plane)
                planes[plane].allocate(cols, rows, plane ? 8 : 16);
            above.changeSize(cols);
            filter.changeSize(cols * rows);
            for (int x = 0; x < cols; ++x)
                above[x].reset();
            for (int y = 0; y < rows; ++y)
            {
                left.reset();
                for (int x = 0; x < cols; ++x)
                    if (!macroblock(x, y)) return false;
            }
            finishEdges();
            cImage image;
            image.createNewImage(width, height, 32, 4);
            for (int y = 0; y < height; ++y)
            {
                uint8* dest = image.getLine(y);
                uint8* luma = planes[0].at(0, y);
                for (int x = 0; x < width; ++x, dest += 4)
                {
                    int u = color(planes[1], x, y, width, height),
                        v = color(planes[2], x, y, width, height);
                    int luminance = 19077 * (luma[x] - 16) + 8192;
                    dest[0] = cVP8Prediction::vp8Sample((luminance + 33050 * u) >> 14);
                    dest[1] = cVP8Prediction::vp8Sample((luminance - 6419 * u - 13320 * v) >> 14);
                    dest[2] = cVP8Prediction::vp8Sample((luminance + 26149 * v) >> 14);
                    dest[3] = 255;
                }
            }
            output.createNewImage(width, height, 32, 4, false);
            output.imageBits = XSTL_MOVE_OR_COPY(image.imageBits);
            return true;
        }
    };
} // namespace

bool cVP8ImageDecoder::decode(const uint8* data, uint32 size, cImage& result, uint32 maxPixels)
{
    XSTL_TRY
    {
        cVP8Frame frame;
        return frame.decode(data, size, result, maxPixels);
    }
    XSTL_CATCH_ALL
    {
        return false;
    }
}
