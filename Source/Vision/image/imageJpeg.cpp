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
 * @file imageJpeg.cpp
 * @brief Decode JPEG images.
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/imageJpeg.h"
#include "xStl/utils/move.h"
#include "Vision/image/internal/imageInput.h"

namespace
{
    const uint8 zig[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                           12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                           35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                           58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
    // 2^14 * alpha(u) * cos((2*x+1)*u*pi/16).
    const int16 mat[8][8] = {{11585, 16069, 15137, 13623, 11585, 9102, 6270, 3196},
                             {11585, 13623, 6270, -3196, -11585, -16069, -15137, -9102},
                             {11585, 9102, -6270, -16069, -11585, 3196, 15137, 13623},
                             {11585, 3196, -15137, -9102, 11585, 13623, -6270, -16069},
                             {11585, -3196, -15137, 9102, 11585, -13623, -6270, 16069},
                             {11585, -9102, -6270, 16069, -11585, -3196, 15137, -13623},
                             {11585, -13623, 6270, 3196, -11585, 16069, -15137, 9102},
                             {11585, -16069, 15137, -13623, 11585, -9102, 6270, -3196}};
    /** @brief Canonical JPEG Huffman table. */
    struct cHuffmanTable
    {
        uint16 count[17], first[17], offset[17];
        uint8 value[256];
        bool valid;
        /** @brief Start with no assigned codes and an invalid table. */
        cHuffmanTable() : valid(false)
        {
            for (int i = 0; i < 17; i++)
                count[i] = first[i] = offset[i] = 0;
        }
    };
    /** @brief JPEG component geometry, coefficients and sample storage. */
    struct cComponent
    {
        uint8 id, h, v, q, dc, ac;
        int32 pred;
        uint8 sample[1024];
        cSArray<int16> coefficients;
        int8 precision[64];
        uint16 quantizers[64];
        uint32 stride;
        /** @brief Initialize sampling and mark all coefficient bands as unseen. */
        cComponent() : id(0), h(0), v(0), q(0), dc(0), ac(0), pred(0), stride(0)
        {
            for (uint i = 0; i < 64; ++i)
                precision[i] = -1;
        }
    };
    /** @brief Parse and decode one JPEG image. */
    class cJpegDecoder
    {
        const cBuffer& in;
        uint pos;
        bool bad;
        uint32 width, height;
        uint8 ncomp, mh, mv;
        uint16 quant[4][64];
        bool qvalid[4];
        cHuffmanTable huff[2][4];
        cComponent c[3];
        uint32 restart;
        int bits;
        uint32 bitbuf;
        uint8 expected;
        bool progressive, adobeDirect;
        uint32 scanCount, eobRun;
        /** @brief Read the next input byte, recording truncation. */
        uint8 byte()
        {
            if (pos >= in.getSize())
            {
                bad = true;
                return 0;
            }
            return in[pos++];
        }
        /** @brief Read a big-endian word. */
        uint16 word()
        {
            uint16 a = byte();
            return (uint16)((a << 8) | byte());
        }
        /** @brief Read the next JPEG marker into m. */
        bool marker(uint8& m)
        {
            if (byte() != 0xff) return false;
            do
            {
                m = byte();
            } while (m == 0xff && !bad);
            return !bad && m != 0;
        }
        /** @brief Read a segment length and return its end offset. */
        bool segment(uint& end)
        {
            uint16 len = word();
            if (bad || len < 2 || len - 2 > in.getSize() - pos) return false;
            end = pos + len - 2;
            return true;
        }
        /** @brief Read one entropy-coded bit. */
        int bit()
        {
            if (!bits)
            {
                uint8 a = byte();
                if (a == 0xff)
                {
                    if (byte() != 0) bad = true;
                }
                bitbuf = a;
                bits = 8;
            }
            --bits;
            return (bitbuf >> bits) & 1;
        }
        /** @brief Read n entropy-coded bits. */
        int getbits(int n)
        {
            int v = 0;
            for (int i = 0; i < n; i++)
                v = (v << 1) | bit();
            return v;
        }
        /** @brief Decode one symbol from Huffman table h. */
        int symbol(cHuffmanTable& h)
        {
            if (!h.valid)
            {
                bad = true;
                return 0;
            }
            int code = 0;
            for (int n = 1; n <= 16; n++)
            {
                code = (code << 1) | bit();
                int d = code - h.first[n];
                if (d >= 0 && d < h.count[n]) return h.value[h.offset[n] + d];
            }
            bad = true;
            return 0;
        }
        /** @brief Read an n-bit JPEG signed value. */
        int signedBits(int n)
        {
            if (!n) return 0;
            int v = getbits(n);
            return v < (1 << (n - 1)) ? v - ((1 << n) - 1) : v;
        }
        /** @brief Decode a baseline coefficient block at bx, by. */
        bool block(cComponent& cc, uint bx, uint by)
        {
            int32 coeff[64];
            for (int i = 0; i < 64; i++)
                coeff[i] = 0;
            int dc = symbol(huff[0][cc.dc]);
            if (dc > 11 || bad) return false;
            cc.pred += signedBits(dc);
            if (cc.pred < -32768 || cc.pred > 32767) return false;
            coeff[0] = cc.pred * (int32)quant[cc.q][0];
            int k = 1;
            while (k < 64 && !bad)
            {
                int s = symbol(huff[1][cc.ac]);
                int run = s >> 4, size = s & 15;
                if (!size)
                {
                    if (!run) break;
                    if (run != 15) return false;
                    k += 16;
                    if (k > 64) return false;
                    continue;
                }
                if (size > 10) return false;
                k += run;
                if (k >= 64) return false;
                int z = zig[k++];
                coeff[z] = signedBits(size) * (int32)quant[cc.q][z];
            }
            if (bad) return false;
            return inverse(cc, bx, by, coeff);
        }

        /** @brief Apply the inverse transform to a component block. */
        bool inverse(cComponent& cc, uint bx, uint by, const int32* coeff)
        {
            int64 tmp[8][8];
            for (uint v = 0; v < 8; v++)
                for (uint x = 0; x < 8; x++)
                {
                    int64 sum = 0;
                    for (uint u = 0; u < 8; u++)
                        sum += (int64)coeff[v * 8 + u] * mat[x][u];
                    tmp[v][x] = sum;
                }
            for (uint y = 0; y < 8; y++)
                for (uint x = 0; x < 8; x++)
                {
                    int64 sum = 0;
                    for (uint v = 0; v < 8; v++)
                        sum += tmp[v][x] * mat[y][v];
                    int64 q = (sum + ((int64)1 << 29)) >> 30;
                    q += 128;
                    if (q < 0) q = 0;
                    if (q > 255) q = 255;
                    cc.sample[(by * 8 + y) * 32 + bx * 8 + x] = (uint8)q;
                }
            return true;
        }
        // Progressive scans transmit a band of quantized coefficients at a
        // time. Retain one signed 16-bit value per coefficient until EOI.
        /** @brief Allocate coefficient storage for progressive scans. */
        bool prepareScans()
        {
            uint32 cols = (width + mh * 8 - 1) / (mh * 8);
            uint32 rows = (height + mv * 8 - 1) / (mv * 8);
            uint32 total = 0;
            for (uint i = 0; i < ncomp; ++i)
            {
                cComponent& cc = c[i];
                cc.stride = cols * cc.h;
                uint32 count = cc.stride * rows * cc.v * 64;
                if (count > 64000000 - total) return false;
                total += count;
                cc.coefficients.changeSize(count);
                for (uint32 j = 0; j < count; ++j)
                    cc.coefficients[j] = 0;
            }
            return true;
        }

        /** @brief Refine a progressive coefficient by step. */
        bool refine(int16& value, int step)
        {
            if (bit())
            {
                int updated = value + (value < 0 ? -step : step);
                if (updated < -32768 || updated > 32767) return false;
                value = (int16)updated;
            }
            return !bad;
        }

        /** @brief Read or refine a progressive spectral band. */
        bool readBand(cComponent& cc, int16* block, uint first, uint last, uint high, uint low)
        {
            const int step = 1 << low;
            if (!first)
            {
                if (high)
                    block[0] = (int16)(block[0] | (bit() << low));
                else
                {
                    int count = symbol(huff[0][cc.dc]);
                    if (bad || count > 11) return false;
                    cc.pred += signedBits(count);
                    if (cc.pred < -32768 / step || cc.pred > 32767 / step) return false;
                    block[0] = (int16)(cc.pred * step);
                }
                return !bad;
            }
            uint k = first;
            while (k <= last && !eobRun)
            {
                int code = symbol(huff[1][cc.ac]);
                uint zeros = code >> 4, size = code & 15;
                if (bad || size > 10 || (high && size > 1)) return false;
                if (!size && zeros != 15)
                {
                    eobRun = (1u << zeros) + getbits(zeros);
                    break;
                }
                int value = signedBits(size) * step;
                if (value < -32767 || value > 32767) return false;
                if (!size) zeros = 16;
                // Existing non-zero ACs consume one refinement bit, but
                // never count towards the run of zeros.
                while (k <= last && (zeros || block[zig[k]]))
                {
                    int16& current = block[zig[k++]];
                    if (!current)
                    {
                        if (!--zeros && !size) break;
                    }
                    else if (!high || !refine(current, step))
                        return false;
                }
                if (zeros) return false;
                if (size)
                {
                    if (k > last) return false;
                    block[zig[k++]] = (int16)value;
                }
            }
            if (eobRun)
            {
                --eobRun;
                if (high)
                    for (; k <= last; ++k)
                        if (block[zig[k]] && !refine(block[zig[k]], step)) return false;
            }
            return !bad;
        }

        /** @brief Decode scan data up to segment end. */
        bool readScan(uint end)
        {
            if (!ncomp || ++scanCount > 128) return false;
            uint count = byte();
            if (!count || count > ncomp || end - pos != count * 2 + 3) return false;
            cComponent* components[3];
            for (uint i = 0; i < count; ++i)
            {
                int id = byte(), tables = byte();
                uint j = 0;
                while (j < ncomp && c[j].id != id)
                    ++j;
                if (j == ncomp || !qvalid[c[j].q] || (tables & 0xcc)) return false;
                components[i] = &c[j];
                for (uint prior = 0; prior < i; ++prior)
                    if (components[prior] == components[i]) return false;
                c[j].dc = tables >> 4;
                c[j].ac = tables & 15;
                c[j].pred = 0;
            }
            uint first = byte(), last = byte(), shift = byte();
            uint high = shift >> 4, low = shift & 15;
            if (bad || pos != end || first > last || last > 63 || (!first && last) ||
                (first && count != 1) || high > 13 || low > 13 || (high && high != low + 1))
                return false;
            for (uint i = 0; i < count; ++i)
            {
                cComponent& cc = *components[i];
                if (first && cc.precision[0] < 0) return false;
                // Later scans may redefine a table shared by two components.
                if (cc.precision[0] < 0)
                    for (uint k = 0; k < 64; ++k)
                        cc.quantizers[k] = quant[cc.q][k];
                for (uint k = first; k <= last; ++k)
                {
                    if (cc.precision[k] != (high ? (int)high : -1)) return false;
                    cc.precision[k] = (int8)low;
                }
            }
            if (scanCount == 1 && !prepareScans()) return false;
            uint cols = (width * (count == 1 ? components[0]->h : 1) + 8 * mh - 1) / (8 * mh);
            uint rows = (height * (count == 1 ? components[0]->v : 1) + 8 * mv - 1) / (8 * mv);
            expected = bits = 0;
            for (uint y = 0; y < rows; ++y)
                for (uint x = 0; x < cols; ++x)
                {
                    uint index = y * cols + x;
                    if (restart && index && index % restart == 0)
                    {
                        bits = 0;
                        uint8 mark;
                        if (eobRun || !marker(mark) || mark != 0xd0 + expected) return false;
                        expected = (expected + 1) & 7;
                        for (uint i = 0; i < count; ++i)
                            components[i]->pred = 0;
                    }
                    for (uint i = 0; i < count; ++i)
                    {
                        cComponent& cc = *components[i];
                        uint w = count == 1 ? 1 : cc.h, h = count == 1 ? 1 : cc.v;
                        for (uint v = 0; v < h; ++v)
                            for (uint u = 0; u < w; ++u)
                            {
                                uint at = (y * h + v) * cc.stride + x * w + u;
                                if (!readBand(cc, cc.coefficients.getBuffer() + 64 * at, first, last,
                                              high, low))
                                    return false;
                            }
                    }
                }
            bits = 0;
            return eobRun == 0 && !bad;
        }

        /** @brief Render one component block. */
        bool renderBlock(cComponent& cc, uint mx, uint my, uint x, uint y)
        {
            if (!progressive) return block(cc, x, y);
            uint at = ((my * cc.v + y) * cc.stride + mx * cc.h + x) * 64;
            int32 coeff[64];
            for (uint i = 0; i < 64; ++i)
                coeff[i] = (int32)cc.coefficients[at + i] * cc.quantizers[i];
            return inverse(cc, x, y, coeff);
        }

        /** @brief Decode a scan and render baseline output. */
        bool scan(cImage& out, uint end)
        {
            if (!ncomp || byte() != ncomp) return false;
            for (uint i = 0; i < ncomp; i++)
            {
                uint id = byte(), sel = byte();
                if (id != c[i].id || (sel >> 4) > 3 || (sel & 15) > 3) return false;
                c[i].dc = sel >> 4;
                c[i].ac = sel & 15;
                if (!qvalid[c[i].q] || !huff[0][c[i].dc].valid || !huff[1][c[i].ac].valid) return false;
            }
            if (byte() != 0 || byte() != 63 || byte() != 0 || pos != end || bad) return false;
            return render(out);
        }

        /** @brief Render decoded components to the output image. */
        bool render(cImage& out)
        {
            cImage result;
            result.createNewImage(width, height, 32, 4);
            result.imageDirection = false;
            uint32 cols = (width + mh * 8 - 1) / (mh * 8), rows = (height + mv * 8 - 1) / (mv * 8),
                   index = 0;
            for (uint32 my = 0; my < rows; my++)
                for (uint32 mx = 0; mx < cols; mx++, index++)
                {
                    if (!progressive && restart && index && index % restart == 0)
                    {
                        bits = 0;
                        uint8 mark;
                        if (!marker(mark) || mark != 0xd0 + expected) return false;
                        expected = (expected + 1) & 7;
                        for (uint i = 0; i < ncomp; i++)
                            c[i].pred = 0;
                    }
                    for (uint i = 0; i < ncomp; i++)
                        for (uint y = 0; y < c[i].v; y++)
                            for (uint x = 0; x < c[i].h; x++)
                                if (!renderBlock(c[i], mx, my, x, y)) return false;
                    for (uint y = 0; y < mv * 8 && my * mv * 8 + y < height; y++)
                    {
                        uint8* dst = result.getLine(my * mv * 8 + y);
                        for (uint x = 0; x < mh * 8 && mx * mh * 8 + x < width; x++)
                        {
                            int yy = c[0].sample[(y * c[0].v / mv) * 32 + x * c[0].h / mh];
                            int r = yy, g = yy, b = yy;
                            if (ncomp == 3)
                            {
                                int cb =
                                    (int)c[1].sample[(y * c[1].v / mv) * 32 + x * c[1].h / mh] - 128;
                                int cr =
                                    (int)c[2].sample[(y * c[2].v / mv) * 32 + x * c[2].h / mh] - 128;
                                r = yy + ((91881 * cr + 32768) >> 16);
                                g = yy - ((22554 * cb + 46802 * cr + 32768) >> 16);
                                b = yy + ((116130 * cb + 32768) >> 16);
                            }
                            if (r < 0) r = 0;
                            if (r > 255) r = 255;
                            if (g < 0) g = 0;
                            if (g > 255) g = 255;
                            if (b < 0) b = 0;
                            if (b > 255) b = 255;
                            uint at = (mx * mh * 8 + x) * 4;
                            dst[at] = b;
                            dst[at + 1] = g;
                            dst[at + 2] = r;
                            dst[at + 3] = 255;
                        }
                    }
                }
            bits = 0;
            uint8 endmark;
            if (!progressive && (!marker(endmark) || endmark != 0xd9 || bad)) return false;
            out.createNewImage(width, height, 32, 4, false);
            out.imageBits = XSTL_MOVE_OR_COPY(result.imageBits);
            return true;
        }

    public:
        /** @brief Bind the borrowed JPEG buffer and reset the scan state. */
        cJpegDecoder(const cBuffer& b)
            : in(b), pos(0), bad(false), width(0), height(0), ncomp(0), mh(0), mv(0), restart(0),
              bits(0), bitbuf(0), expected(0), progressive(false), adobeDirect(false), scanCount(0),
              eobRun(0)
        {
            for (int i = 0; i < 4; i++)
                qvalid[i] = false;
        }
        /** @brief Decode the image within the pixel budget. */
        bool run(cImage& out, uint32 maxPixels)
        {
            if (in.getSize() > 16777216 || in.getSize() < 4 || byte() != 0xff || byte() != 0xd8)
                return false;
            while (!bad && pos < in.getSize())
            {
                uint8 m;
                uint end;
                if (!marker(m) || m == 0xd8) return false;
                if (m == 0xd9)
                {
                    if (!progressive || !scanCount) return false;
                    for (uint i = 0; i < ncomp; ++i)
                        if (c[i].precision[0] < 0) return false;
                    return render(out);
                }
                if (!segment(end)) return false;
                if (m == 0xdb)
                {
                    while (pos < end)
                    {
                        int id = byte();
                        if ((id >> 4) != 0 || (id & 15) > 3 || end - pos < 64) return false;
                        id &= 15;
                        for (int i = 0; i < 64; i++)
                        {
                            uint8 q = byte();
                            if (!q) return false;
                            quant[id][zig[i]] = q;
                        }
                        qvalid[id] = true;
                    }
                }
                else if (m == 0xc4)
                {
                    while (pos < end)
                    {
                        int id = byte(), type = id >> 4;
                        id &= 15;
                        if (type > 1 || id > 3 || end - pos < 16) return false;
                        cHuffmanTable& h = huff[type][id];
                        int code = 0, total = 0;
                        for (int i = 1; i <= 16; i++)
                        {
                            h.count[i] = byte();
                            h.first[i] = code;
                            h.offset[i] = total;
                            total += h.count[i];
                            if (code + h.count[i] >= (1 << i)) return false;
                            code = (code + h.count[i]) << 1;
                        }
                        if (total > 256 || total > (int)(end - pos)) return false;
                        for (int i = 0; i < total; i++)
                            h.value[i] = byte();
                        h.valid = true;
                    }
                }
                else if (m == 0xc0 || m == 0xc2)
                {
                    progressive = m == 0xc2;
                    if (ncomp || byte() != 8) return false;
                    height = word();
                    width = word();
                    ncomp = byte();
                    if (!width || !height || width > 16384 || height > 16384 ||
                        (uint64)width * height > 16000000 || (uint64)width * height > maxPixels ||
                        (ncomp != 1 && ncomp != 3) || end - pos != ncomp * 3)
                        return false;
                    uint blocks = 0;
                    for (uint i = 0; i < ncomp; i++)
                    {
                        c[i].id = byte();
                        int hv = byte();
                        c[i].h = hv >> 4;
                        c[i].v = hv & 15;
                        c[i].q = byte();
                        if (!c[i].h || !c[i].v || c[i].h > 4 || c[i].v > 4 || c[i].q > 3) return false;
                        for (uint j = 0; j < i; j++)
                            if (c[j].id == c[i].id) return false;
                        if (c[i].h > mh) mh = c[i].h;
                        if (c[i].v > mv) mv = c[i].v;
                        blocks += c[i].h * c[i].v;
                    }
                    if (ncomp == 3 && c[0].id == 'R' && c[1].id == 'G' && c[2].id == 'B') return false;
                    if (ncomp == 1) c[0].h = c[0].v = mh = mv = 1;
                    if (ncomp > 1 && blocks > 10) return false;
                    for (uint i = 0; i < ncomp; i++)
                        if (mh % c[i].h || mv % c[i].v) return false;
                }
                else if (m == 0xee && end - pos >= 12 && in[pos] == 'A' && in[pos + 1] == 'd' &&
                         in[pos + 2] == 'o' && in[pos + 3] == 'b' && in[pos + 4] == 'e')
                {
                    if (in[pos + 11] > 1) return false;
                    adobeDirect = !in[pos + 11];
                }
                else if (m == 0xdd)
                {
                    if (end - pos != 2) return false;
                    restart = word();
                }
                else if (m == 0xda)
                {
                    if (adobeDirect && ncomp == 3) return false;
                    if (!progressive) return scan(out, end);
                    if (!readScan(end)) return false;
                    continue;
                }
                else if ((m >= 0xc0 && m <= 0xcf) || m == 0xcc || m == 0xdc)
                    return false;
                pos = end;
            }
            return false;
        }
    };
} // namespace

cJPEGImage::cJPEGImage() {}

cJPEGImage::cJPEGImage(basicInput& stream, uint32 maxPixels)
{
    loadJpeg(stream, maxPixels);
}

void cJPEGImage::loadJpeg(basicInput& stream, uint32 maxPixels)
{
    cImageStreamReader::load(stream, *this, maxPixels);
}

bool cJPEGImage::decode(const cBuffer& encoded, cImage& output, uint32 maxPixels)
{
    XSTL_TRY
    {
        cJpegDecoder decoder(encoded);
        return decoder.run(output, maxPixels);
    }
    XSTL_CATCH_ALL
    {
        return false;
    }
}
