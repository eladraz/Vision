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
 * @file imageWebP.cpp
 * @brief Decode WebP images.
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/imageWebP.h"
#include "xStl/utils/move.h"
#include "Vision/image/internal/imageInput.h"
#include "Vision/image/internal/imageVP8.h"

namespace
{
    /** @brief Read WebP RIFF chunk fields. */
    class cWebPChunk
    {
    public:
        /** @brief Read a little-endian word. */
        static uint32 le32(const uint8* p)
        {
            return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24);
        }
        /** @brief Compare a four-byte chunk tag. */
        static bool four(const uint8* p, const char* s)
        {
            return p[0] == s[0] && p[1] == s[1] && p[2] == s[2] && p[3] == s[3];
        }
    };

    struct cWebPTree;
    /** @brief Read least-significant-first bits from a bounded WebP stream. */
    class cWebPBits
    {
    public:
        /** @brief Start at the first bit of a borrowed byte range. */
        cWebPBits(const uint8* p, uint n) : p(p), size(n), bit(0), valid(true) {}
        /** @brief Decode a lossless length or distance prefix. */
        uint prefix(uint code);
        /** @brief Read a Huffman tree from this bitstream. */
        bool readTree(uint alphabet, cWebPTree& tree);
        /** @brief Decode a symbol using a Huffman tree. */
        int decode(const cWebPTree& tree);
        /** @brief Read up to 24 bits and mark the stream invalid on truncation. */
        uint32 read(uint n)
        {
            if (n > 24 || bit + n > size * 8)
            {
                valid = false;
                return 0;
            }
            uint32 v = 0;
            for (uint i = 0; i < n; ++i, ++bit)
                v |= ((p[bit >> 3] >> (bit & 7)) & 1) << i;
            return v;
        }
        const uint8* p;
        uint size, bit;
        bool valid;
    };
    /** @brief Huffman tree for lossless WebP symbols. */
    struct cWebPTree
    {
        cArray<int> left, right, symbols;
        int single;
        /** @brief Start with no single-symbol shortcut. */
        cWebPTree() : single(-1) {}
        /** @brief Build a canonical Huffman tree from code lengths. */
        bool build(const cArray<uint8>& lens)
        {
            uint count[16] = {0}, next[16] = {0}, total = 0, last = 0;
            for (uint i = 0; i < lens.getSize(); ++i)
            {
                if (lens[i] > 15) return false;
                if (lens[i])
                {
                    ++count[lens[i]];
                    ++total;
                    last = i;
                }
            }
            if (!total) return false;
            if (total == 1)
            {
                if (lens[last] != 1) return false;
                single = (int)last;
                return true;
            }
            uint code = 0;
            for (uint i = 1; i <= 15; ++i)
            {
                code = (code + count[i - 1]) << 1;
                next[i] = code;
                if (code + count[i] > (1U << i)) return false;
            }
            if (code + count[15] != (1U << 15)) return false;
            left.append(-1);
            right.append(-1);
            symbols.append(-1);
            for (uint i = 0; i < lens.getSize(); ++i)
                if (lens[i])
                {
                    uint len = lens[i], value = next[len]++, node = 0;
                    for (uint b = len; b > 0; --b)
                    {
                        bool one = ((value >> (b - 1)) & 1) != 0;
                        int child = one ? right[node] : left[node];
                        if (child < 0)
                        {
                            child = (int)left.getSize();
                            left.append(-1);
                            right.append(-1);
                            symbols.append(-1);
                            if (one)
                                right[node] = child;
                            else
                                left[node] = child;
                        }
                        node = (uint)child;
                        if (b > 1 && symbols[node] >= 0) return false;
                    }
                    if (symbols[node] >= 0 || left[node] >= 0 || right[node] >= 0) return false;
                    symbols[node] = (int)i;
                }
            return true;
        }

    };
    int cWebPBits::decode(const cWebPTree& tree)
        {
            if (tree.single >= 0) return tree.single;
            uint node = 0;
            for (uint n = 0; n < 15; ++n)
            {
                uint b = read(1);
                if (!valid) return -1;
                int v = b ? tree.right[node] : tree.left[node];
                if (v < 0) return -1;
                node = (uint)v;
                if (tree.symbols[node] >= 0) return tree.symbols[node];
            }
            return -1;
        }
    bool cWebPBits::readTree(uint alphabet, cWebPTree& tree)
    {
        cArray<uint8> lengths(alphabet);
        for (uint i = 0; i < alphabet; ++i)
            lengths[i] = 0;
        if (read(1))
        {
            uint count = 1 + read(1), wide = read(1), a = read(wide ? 8 : 1);
            if (a >= alphabet) return false;
            lengths[a] = 1;
            if (count == 2)
            {
                uint b = read(8);
                if (b >= alphabet) return false;
                lengths[b] = 1;
            }
        }
        else
        {
            static const uint order[19] = {17, 18, 0, 1,  2,  3,  4,  5,  16, 6,
                                           7,  8,  9, 10, 11, 12, 13, 14, 15};
            cArray<uint8> meta(19);
            for (uint i = 0; i < 19; ++i)
                meta[i] = 0;
            uint n = 4 + read(4);
            for (uint i = 0; i < n; ++i)
                meta[order[i]] = (uint8)read(3);
            cWebPTree code;
            if (!valid || !code.build(meta)) return false;
            uint max = alphabet;
            if (read(1))
            {
                uint nbits = 2 + 2 * read(3);
                max = 2 + read(nbits);
                if (max > alphabet) return false;
            }
            uint pos = 0, previous = 8, codes = 0;
            while (pos < alphabet && codes < max)
            {
                ++codes;
                int v = decode(code);
                if (v < 0) return false;
                if (v < 16)
                {
                    lengths[pos++] = (uint8)v;
                    if (v) previous = (uint)v;
                }
                else
                {
                    uint repeat = v == 16   ? 3 + read(2)
                                  : v == 17 ? 3 + read(3)
                                            : 11 + read(7);
                    if (!valid || repeat > alphabet - pos) return false;
                    uint8 value = v == 16 ? (uint8)previous : 0;
                    for (uint j = 0; j < repeat; ++j)
                        lengths[pos++] = value;
                }
            }
        }
        return valid && tree.build(lengths);
    }
    uint cWebPBits::prefix(uint code)
    {
        if (code < 4) return code + 1;
        uint n = (code - 2) >> 1;
        return ((2 + (code & 1)) << n) + read(n) + 1;
    }
    /** @brief Interpret lossless backward references. */
    class cWebPDistance
    {
    public:
        /** @brief Convert a distance code to a pixel offset. */
        static int distance(uint d, uint width)
        {
            static const int8 xy[][2] = {
                {0, 1},  {1, 0},  {1, 1},  {-1, 1}, {0, 2},  {2, 0},  {1, 2},  {-1, 2}, {2, 1},  {-2, 1},
                {2, 2},  {-2, 2}, {0, 3},  {3, 0},  {1, 3},  {-1, 3}, {3, 1},  {-3, 1}, {2, 3},  {-2, 3},
                {3, 2},  {-3, 2}, {0, 4},  {4, 0},  {1, 4},  {-1, 4}, {4, 1},  {-4, 1}, {3, 3},  {-3, 3},
                {2, 4},  {-2, 4}, {4, 2},  {-4, 2}, {0, 5},  {3, 4},  {-3, 4}, {4, 3},  {-4, 3}, {5, 0},
                {1, 5},  {-1, 5}, {5, 1},  {-5, 1}, {2, 5},  {-2, 5}, {5, 2},  {-5, 2}, {4, 4},  {-4, 4},
                {3, 5},  {-3, 5}, {5, 3},  {-5, 3}, {0, 6},  {6, 0},  {1, 6},  {-1, 6}, {6, 1},  {-6, 1},
                {2, 6},  {-2, 6}, {6, 2},  {-6, 2}, {4, 5},  {-4, 5}, {5, 4},  {-5, 4}, {3, 6},  {-3, 6},
                {6, 3},  {-6, 3}, {0, 7},  {7, 0},  {1, 7},  {-1, 7}, {5, 5},  {-5, 5}, {7, 1},  {-7, 1},
                {4, 6},  {-4, 6}, {6, 4},  {-6, 4}, {2, 7},  {-2, 7}, {7, 2},  {-7, 2}, {3, 7},  {-3, 7},
                {7, 3},  {-7, 3}, {5, 6},  {-5, 6}, {6, 5},  {-6, 5}, {8, 0},  {4, 7},  {-4, 7}, {7, 4},
                {-7, 4}, {8, 1},  {8, 2},  {6, 6},  {-6, 6}, {8, 3},  {5, 7},  {-5, 7}, {7, 5},  {-7, 5},
                {8, 4},  {6, 7},  {-6, 7}, {7, 6},  {-7, 6}, {8, 5},  {7, 7},  {-7, 7}, {8, 6},  {8, 7}};
            if (d > 120) return (int)(d - 120);
            if (!d || d > sizeof(xy) / sizeof(xy[0])) return 0;
            int v = (int)xy[d - 1][0] + (int)xy[d - 1][1] * (int)width;
            return v < 1 ? 1 : v;
        }
    };

    /** @brief Decode lossless WebP pixel data and alpha planes. */
    class cWebPLosslessDecoder
    {
        cWebPBits& bits;
    public:
        /** @brief Bind the decoder to a lossless bitstream. */
        explicit cWebPLosslessDecoder(cWebPBits& input) : bits(input) {}
        /** @brief Add packed channel values modulo 256. */
        static uint32 addChannels(uint32 a, uint32 b);
        /** @brief Average packed channels. */
        static uint32 average(uint32 a, uint32 b);
        /** @brief Clamp a color component. */
        static int clamp(int n);
        /** @brief Predict a pixel from neighboring pixels. */
        static uint32 prediction(uint mode, uint32 l, uint32 t, uint32 tl, uint32 tr);
        /** @brief Interpret the low byte as a signed value. */
        static int signedByte(uint x);
        /** @brief Compute a signed color transform delta. */
        static int delta(int a, int b);
        /** @brief Read entropy-coded pixels, optionally with spatial groups. */
        bool imageData(uint width, uint height, bool spatial, cSArray<uint32>& pixels);
        /** @brief Read lossless pixels and reverse their transforms. */
        bool readLossless(uint32 width, uint32 height, cSArray<uint32>& pixels);
        /** @brief Decode and apply an alpha chunk to an image. */
        static bool readAlpha(const uint8* data, uint32 size, cImage& image);
        /** @brief Decode a lossless image within the canvas and pixel limits. */
        static bool lossless(const uint8* data, uint size, cImage& result, uint32 maxPixels, uint32 canvasW, uint32 canvasH);
    };
    bool cWebPLosslessDecoder::imageData(uint width, uint height, bool spatial, cSArray<uint32>& pixels)
    {
        uint cacheBits = 0;
        if (bits.read(1))
        {
            cacheBits = bits.read(4);
            if (cacheBits < 1 || cacheBits > 11) return false;
        }
        cSArray<uint32> meta;
        uint groups = 1, metaBits = 0, metaWidth = 0;
        if (spatial && bits.read(1))
        {
            metaBits = bits.read(3) + 2;
            metaWidth = (width + (1U << metaBits) - 1) >> metaBits;
            uint mh = (height + (1U << metaBits) - 1) >> metaBits;
            if (!imageData(metaWidth, mh, false, meta)) return false;
            for (uint i = 0; i < meta.getSize(); ++i)
            {
                uint group = (meta[i] >> 8) & 65535;
                if (group >= 256) return false; // bound prefix-table memory
                if (group + 1 > groups) groups = group + 1;
            }
        }
        /** @brief Huffman trees for one spatial group. */
        struct cWebPGroup
        {
            cWebPTree trees[5];
        };
        cArray<cWebPGroup> codeGroups(groups);
        uint cacheSize = cacheBits ? (1U << cacheBits) : 0;
        for (uint g = 0; g < groups; ++g)
        {
            cWebPTree* trees = codeGroups[g].trees;
            if (!bits.readTree(280 + cacheSize, trees[0]) || !bits.readTree(256, trees[1]) ||
                !bits.readTree(256, trees[2]) || !bits.readTree(256, trees[3]) ||
                !bits.readTree(40, trees[4]))
                return false;
        }
        cSArray<uint32> cache(cacheSize);
        for (uint i = 0; i < cacheSize; ++i)
            cache[i] = 0;
        uint total = width * height, pos = 0;
        pixels.changeSize(total);
        while (pos < total)
        {
            uint group = 0;
            if (metaBits)
            {
                uint x = pos % width, y = pos / width;
                group = (meta[(y >> metaBits) * metaWidth + (x >> metaBits)] >> 8) & 65535;
            }
            cWebPTree* trees = codeGroups[group].trees;
            int s = bits.decode(trees[0]);
            if (s < 0) return false;
            uint length = 1, offset = 0;
            uint32 color = 0;
            if (s < 256)
            {
                int r = bits.decode(trees[1]), b = bits.decode(trees[2]), a = bits.decode(trees[3]);
                if (r < 0 || b < 0 || a < 0) return false;
                color = ((uint32)a << 24) | ((uint32)r << 16) | ((uint32)s << 8) | (uint32)b;
            }
            else if (s < 280)
            {
                length = bits.prefix((uint)s - 256);
                int sym = bits.decode(trees[4]);
                if (sym < 0 || sym >= 40) return false;
                uint dc = bits.prefix((uint)sym);
                offset = (uint)cWebPDistance::distance(dc, width);
                if (!bits.valid || !offset || offset > pos || length > total - pos) return false;
            }
            else
            {
                uint idx = (uint)s - 280;
                if (idx >= cacheSize) return false;
                color = cache[idx];
            }
            for (uint i = 0; i < length; ++i)
            {
                if (offset) color = pixels[pos - offset];
                pixels[pos++] = color;
                if (cacheBits) cache[(uint32)(color * 0x1e35a7bdU) >> (32 - cacheBits)] = color;
            }
        }
        return bits.valid;
    }
    uint32 cWebPLosslessDecoder::addChannels(uint32 a, uint32 b)
    {
        uint32 r = 0;
        for (uint shift = 0; shift < 32; shift += 8)
            r |= ((((a >> shift) & 255) + ((b >> shift) & 255)) & 255) << shift;
        return r;
    }
    uint32 cWebPLosslessDecoder::average(uint32 a, uint32 b)
    {
        uint32 r = 0;
        for (uint s = 0; s < 32; s += 8)
            r |= ((((a >> s) & 255) + ((b >> s) & 255)) / 2) << s;
        return r;
    }
    int cWebPLosslessDecoder::clamp(int n)
    {
        return n < 0 ? 0 : n > 255 ? 255 : n;
    }
    uint32 cWebPLosslessDecoder::prediction(uint mode, uint32 l, uint32 t, uint32 tl, uint32 tr)
    {
        switch (mode)
        {
        case 0:
            return 0xff000000U;
        case 1:
            return l;
        case 2:
            return t;
        case 3:
            return tr;
        case 4:
            return tl;
        case 5:
            return average(average(l, tr), t);
        case 6:
            return average(l, tl);
        case 7:
            return average(l, t);
        case 8:
            return average(tl, t);
        case 9:
            return average(t, tr);
        case 10:
            return average(average(l, tl), average(t, tr));
        case 11: {
            int dl = 0, dt = 0;
            for (uint s = 0; s < 32; s += 8)
            {
                int a = (l >> s) & 255, b = (t >> s) & 255, c = (tl >> s) & 255;
                int x = b - c, y = a - c;
                dl += x < 0 ? -x : x;
                dt += y < 0 ? -y : y;
            }
            return dl < dt ? l : t;
        }
        case 12:
        case 13: {
            uint32 v = 0, a = mode == 13 ? average(l, t) : l;
            for (uint s = 0; s < 32; s += 8)
            {
                int x = (a >> s) & 255, y = (t >> s) & 255, z = (tl >> s) & 255;
                int c = mode == 12 ? x + y - z : x + (x - z) / 2;
                v |= (uint32)clamp(c) << s;
            }
            return v;
        }
        }
        return 0;
    }
    int cWebPLosslessDecoder::signedByte(uint x)
    {
        return x < 128 ? (int)x : (int)x - 256;
    }
    int cWebPLosslessDecoder::delta(int a, int b)
    {
        int v = a * b;
        return v >= 0 ? v / 32 : -((-v + 31) / 32);
    }
    // The ALPH lossless payload omits the VP8L signature and dimensions.
    bool cWebPLosslessDecoder::readLossless(uint32 width, uint32 height, cSArray<uint32>& pixels)
    {
        uint w = width, transforms[4], count = 0, seen = 0, paletteSize = 0, packing = 0;
        cSArray<uint32> palette, metadata[4];
        uint tileBits[4] = {0, 0, 0, 0}, tileWidths[4] = {0, 0, 0, 0};
        while (bits.read(1))
        {
            uint type = bits.read(2);
            if (!bits.valid || (seen & (1U << type))) return false;
            seen |= 1U << type;
            transforms[count++] = type;
            if (type == 0 || type == 1)
            {
                uint b = bits.read(3) + 2, tw = (w + (1U << b) - 1) >> b,
                     th = (height + (1U << b) - 1) >> b;
                tileBits[type] = b;
                tileWidths[type] = tw;
                if (!imageData(tw, th, false, metadata[type])) return false;
                if (type == 0)
                    for (uint j = 0; j < metadata[type].getSize(); ++j)
                        if (((metadata[type][j] >> 8) & 255) > 13) return false;
            }
            if (type == 3)
            {
                paletteSize = bits.read(8) + 1;
                if (!imageData(paletteSize, 1, false, palette)) return false;
                for (uint i = 1; i < paletteSize; ++i)
                    palette[i] = addChannels(palette[i], palette[i - 1]);
                packing = paletteSize <= 2 ? 3 : paletteSize <= 4 ? 2 : paletteSize <= 16 ? 1 : 0;
                w = (w + (1U << packing) - 1) >> packing;
            }
        }
        if (!bits.valid || !imageData(w, height, true, pixels)) return false;
        while (count)
        {
            uint type = transforms[--count];
            if (type == 0)
            {
                uint b = tileBits[0], tw = tileWidths[0];
                for (uint y = 0; y < height; ++y)
                    for (uint x = 0; x < w; ++x)
                    {
                        uint32 pred;
                        if (!x && !y)
                            pred = 0xff000000U;
                        else if (!y)
                            pred = pixels[y * w + x - 1];
                        else if (!x)
                            pred = pixels[(y - 1) * w + x];
                        else
                        {
                            uint32 l = pixels[y * w + x - 1], t = pixels[(y - 1) * w + x],
                                   tl = pixels[(y - 1) * w + x - 1];
                            uint32 tr = x + 1 < w ? pixels[(y - 1) * w + x + 1] : pixels[y * w];
                            pred = prediction((metadata[0][(y >> b) * tw + (x >> b)] >> 8) & 255, l, t,
                                              tl, tr);
                        }
                        pixels[y * w + x] = addChannels(pixels[y * w + x], pred);
                    }
            }
            else if (type == 1)
            {
                uint b = tileBits[1], tw = tileWidths[1];
                for (uint y = 0; y < height; ++y)
                    for (uint x = 0; x < w; ++x)
                    {
                        uint32 c = pixels[y * w + x], m = metadata[1][(y >> b) * tw + (x >> b)];
                        int g = signedByte((c >> 8) & 255), r = (int)((c >> 16) & 255), blue = c & 255;
                        r = (r + delta(signedByte(m & 255), g)) & 255;
                        blue = (blue + delta(signedByte((m >> 8) & 255), g) +
                                delta(signedByte((m >> 16) & 255), signedByte(r))) &
                               255;
                        pixels[y * w + x] = (c & 0xff00ff00U) | ((uint32)r << 16) | (uint32)blue;
                    }
            }
            else if (type == 2)
            {
                for (uint i = 0; i < pixels.getSize(); ++i)
                {
                    uint32 c = pixels[i], g = (c >> 8) & 255;
                    pixels[i] =
                        (c & 0xff00ff00U) | ((((c >> 16) + g) & 255) << 16) | (((c & 255) + g) & 255);
                }
            }
            else if (type == 3)
            {
                cSArray<uint32> expanded(width * height);
                uint n = 1U << packing, per = 8 / n, mask = (1U << per) - 1;
                for (uint y = 0; y < height; ++y)
                    for (uint x = 0; x < width; ++x)
                    {
                        uint packed = (pixels[y * w + (x >> packing)] >> 8) & 255;
                        uint index = (packed >> ((x & (n - 1)) * per)) & mask;
                        expanded[y * width + x] = index < paletteSize ? palette[index] : 0;
                    }
                pixels = XSTL_MOVE_OR_COPY(expanded);
                w = width;
            }
        }
        return true;
    }

    bool cWebPLosslessDecoder::readAlpha(const uint8* data, uint32 size, cImage& image)
    {
        if (!size || (data[0] & 3) > 1) return false;
        const uint32 width = image.imageWidth, height = image.imageHeight;
        const uint filter = (data[0] >> 2) & 3;
        const bool compressed = (data[0] & 1) != 0;
        ++data;
        --size;
        cSArray<uint32> pixels;
        if (compressed)
        {
            cWebPBits bits(data, size);
            if (!cWebPLosslessDecoder(bits).readLossless(width, height, pixels)) return false;
        }
        else if (size != width * height)
            return false;

        for (uint y = 0; y < height; ++y)
        {
            uint8* row = image.getLine(y);
            const uint8* above = y ? image.getLine(y - 1) : NULL;
            for (uint x = 0; x < width; ++x)
            {
                uint at = x * 4 + 3;
                int predictor = 0;
                if (filter && (x || y))
                {
                    if (!y || (x && filter == 1))
                        predictor = row[at - 4];
                    else if (!x || filter == 2)
                        predictor = above[at];
                    else
                    {
                        predictor = row[at - 4] + above[at] - above[at - 4];
                        if (predictor < 0) predictor = 0;
                        if (predictor > 255) predictor = 255;
                    }
                }
                uint index = y * width + x;
                uint8 value = compressed ? uint8(pixels[index] >> 8) : data[index];
                row[at] = uint8(value + predictor);
            }
        }
        return true;
    }

    bool cWebPLosslessDecoder::lossless(const uint8* data, uint size, cImage& result, uint32 maxPixels, uint32 canvasW,
                  uint32 canvasH)
    {
        if (size < 5 || data[0] != 0x2f) return false;
        cWebPBits bits(data + 1, size - 1);
        uint32 width = 1 + bits.read(14), height = 1 + bits.read(14);
        bits.read(1);
        uint version = bits.read(3);
        if (!bits.valid || version || !width || !height || width > 16384 || height > 16384 ||
            (uint64)width * height > 16000000 || (uint64)width * height > maxPixels ||
            (canvasW && (canvasW != width || canvasH != height)))
            return false;
        cSArray<uint32> pixels;
        if (!cWebPLosslessDecoder(bits).readLossless(width, height, pixels)) return false;
        result.createNewImage(width, height, 32);
        result.palAlphaMask = 0xff000000U;
        result.palAlphaShrCount = 24;
        for (uint y = 0; y < height; ++y)
        {
            uint8* out = result.getLine(y);
            for (uint x = 0; x < width; ++x)
            {
                uint32 c = pixels[y * width + x];
                out[4 * x] = (uint8)c;
                out[4 * x + 1] = (uint8)(c >> 8);
                out[4 * x + 2] = (uint8)(c >> 16);
                out[4 * x + 3] = (uint8)(c >> 24);
            }
        }
        return true;
    }
} // namespace

cWebPImage::cWebPImage() {}

cWebPImage::cWebPImage(basicInput& stream, uint32 maxPixels)
{
    loadWebP(stream, maxPixels);
}

void cWebPImage::loadWebP(basicInput& stream, uint32 maxPixels)
{
    cImageStreamReader::load(stream, *this, maxPixels);
}

bool cWebPImage::decode(const cBuffer& encoded, cImage& output, uint32 maxPixels)
{
    XSTL_TRY
    {
        uint n = encoded.getSize();
        const uint8* p = encoded.getBuffer();
        if (n < 20 || n > 16 * 1024 * 1024 || !cWebPChunk::four(p, "RIFF") || !cWebPChunk::four(p + 8, "WEBP") ||
            cWebPChunk::le32(p + 4) != n - 8)
            return false;
        uint pos = 12, canvasW = 0, canvasH = 0;
        bool extended = false, found = false, hasAlpha = false;
        const uint8* alpha = NULL;
        uint32 alphaSize = 0;
        cImage result;
        while (pos < n)
        {
            if (n - pos < 8) return false;
            const uint8* type = p + pos;
            uint32 size = cWebPChunk::le32(p + pos + 4);
            pos += 8;
            if (size > n - pos || (size & 1 && (size == n - pos || p[pos + size] != 0))) return false;
            if (cWebPChunk::four(type, "VP8X"))
            {
                if (extended || found || pos != 20 || size != 10) return false;
                uint8 flags = p[pos];
                if (flags & 2) return false; // Animated canvas. Ignore reserved bits.
                canvasW =
                    1 + (uint32)p[pos + 4] + ((uint32)p[pos + 5] << 8) + ((uint32)p[pos + 6] << 16);
                canvasH =
                    1 + (uint32)p[pos + 7] + ((uint32)p[pos + 8] << 8) + ((uint32)p[pos + 9] << 16);
                if (canvasW > 16384 || canvasH > 16384 || (uint64)canvasW * canvasH > 16000000 ||
                    (uint64)canvasW * canvasH > maxPixels)
                    return false;
                extended = true;
                hasAlpha = (flags & 0x10) != 0;
            }
            else if (cWebPChunk::four(type, "ALPH"))
            {
                if (!extended || !hasAlpha || found || alpha || !size) return false;
                alpha = p + pos;
                alphaSize = size;
            }
            else if (cWebPChunk::four(type, "VP8 "))
            {
                if (found || (hasAlpha && !alpha) || !cVP8ImageDecoder::decode(p + pos, size, result, maxPixels))
                    return false;
                if (extended && (canvasW != result.imageWidth || canvasH != result.imageHeight))
                    return false;
                if (alpha && !cWebPLosslessDecoder::readAlpha(alpha, alphaSize, result)) return false;
                found = true;
            }
            else if (cWebPChunk::four(type, "VP8L"))
            {
                if (found || alpha || !cWebPLosslessDecoder::lossless(p + pos, size, result, maxPixels, canvasW, canvasH))
                    return false;
                found = true;
            }
            else if (cWebPChunk::four(type, "ANIM") || cWebPChunk::four(type, "ANMF"))
                return false;
            else if (!extended)
                return false;
            pos += size + (size & 1);
        }
        if (!found) return false;
        output.createNewImage(result.imageWidth, result.imageHeight, 32, 4, false);
        output.imageBits = XSTL_MOVE_OR_COPY(result.imageBits);
        return true;
    }
    XSTL_CATCH_ALL
    {
        return false;
    }
}
