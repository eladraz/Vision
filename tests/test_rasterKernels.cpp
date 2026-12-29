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
 * test_rasterKernels.cpp
 *
 * Tests of the row kernels and of the row path of rasterComposite(), for every
 * kernel level that is available on this host (see rasterKernelsAvailable()).
 *
 *  - Kernel rows: every entry point of the table against rasterCompositePixel(),
 *    over fixed-seed random rows (premultiplied and arbitrary pixels, all 256
 *    alpha and mask values, every operator, no mask / alpha mask / component
 *    mask), with widths 0..65 and misaligned start offsets. Guard words around
 *    each row must survive.
 *  - Whole images: rasterComposite() on A8R8G8B8, X8R8G8B8, A8 and A1
 *    destinations, solid and buffer sources (all four formats, all repeat modes),
 *    no mask / A8 / A1 / unified ARGB / component-alpha masks, with and without
 *    a two-rectangle clip, origins that are inside, outside and misaligned,
 *    bottom-up and padded buffers, and a source that is the destination itself.
 *    Each result is compared byte for byte (the whole buffer) with a per-pixel
 *    reference loop that shares no code with the engine.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/data/array.h"
#include "xStl/stream/ioStream.h"
#include "Vision/raster/rasterComposite.h"
#include "Vision/raster/internal/rasterKernels.h"
#include "tests.h"

namespace {

////////////////////////////////////////////////////////////////////////////
// Helpers

// A small deterministic generator (LCG, high bits).
class cRandom
{
public:
    explicit cRandom(uint32 seed) : m_state(seed) {}
    uint32 next()
    {
        m_state = m_state * 1664525u + 1013904223u;
        return m_state >> 8;
    }
    uint32 below(uint32 n) { return next() % n; }
    uint32 byte() { return next() & 0xFF; }

    // A 0xAARRGGBB pixel: premultiplied (each channel <= alpha) or arbitrary.
    uint32 pixel(bool premultiplied)
    {
        uint32 a = byte();
        uint32 v = a << 24;
        for (uint32 c = 0; c < 3; c++)
        {
            uint32 ch = premultiplied ? below(a + 1) : byte();
            v |= ch << (8 * c);
        }
        return v;
    }

private:
    uint32 m_state;
};

struct cCounts
{
    cCounts() : calls(0), pixels(0), mismatches(0) {}
    uint32 calls;
    uint32 pixels;
    uint32 mismatches;
};

const uint32 ROW_GUARD_WORD = 0xDEADBEEF;
const uint32 ROW_PAD = 8;

// Every row width of the kernel tests, and the misaligned start offsets (in pixels).
const uint32 ROW_WIDTHS[] = { 0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 65 };
const uint32 ROW_WIDTH_COUNT = sizeof(ROW_WIDTHS) / sizeof(ROW_WIDTHS[0]);

// The kernels of one level, or NULL when the level is not available.
const cRasterKernels* availableTable(RasterSimdLevel level)
{
    return rasterKernelsAvailable(level) ? rasterKernelsTable(level) : NULL;
}

const char* levelName(RasterSimdLevel level)
{
    switch (level)
    {
    case RASTER_SIMD_SCALAR: return "scalar";
    case RASTER_SIMD_SSE2:   return "sse2";
    case RASTER_SIMD_AVX2:   return "avx2";
    case RASTER_SIMD_NEON:   return "neon";
    }
    return "?";
}

// Checks the data of a guarded row against 'want' and the guard words around it.
void checkGuardedRow(const cArray<uint32>& store, uint32 start, uint32 n,
                     const cArray<uint32>& got, const cArray<uint32>& want, cCounts& counts)
{
    for (uint32 i = 0; i < store.getSize(); i++)
    {
        bool inside = (i >= start) && (i < start + n);
        if (!inside && (store[i] != ROW_GUARD_WORD))
            counts.mismatches++;
    }
    for (uint32 i = 0; i < n; i++)
    {
        counts.pixels++;
        if (got[start + i] != want[i])
            counts.mismatches++;
    }
}

////////////////////////////////////////////////////////////////////////////
// Kernel rows

// Stores a row at 'start' inside a guarded store: every other word is the guard.
void setGuardedRow(cArray<uint32>& store, uint32 start, const cArray<uint32>& values, uint32 n)
{
    for (uint32 i = 0; i < store.getSize(); i++)
        store[i] = ROW_GUARD_WORD;
    for (uint32 i = 0; i < n; i++)
        store[start + i] = values[i];
}

// Runs every kernel of the table against the per-pixel combiner on random rows.
void testKernelRows(const cRasterKernels& t, uint32 seed, cCounts& counts)
{
    cRandom rng(seed);
    for (uint32 wi = 0; wi < ROW_WIDTH_COUNT; wi++)
    {
        const uint32 n = ROW_WIDTHS[wi];
        for (uint32 off = 0; off < 4; off++)
        {
            const uint32 start = ROW_PAD + off;
            cArray<uint32> store;
            cArray<uint32> srcStore;
            cArray<uint8> maskStore;
            store.changeSize(n + 2 * ROW_PAD + 4);
            srcStore.changeSize(n + 2 * ROW_PAD + 4);
            maskStore.changeSize(n + 2 * ROW_PAD + 4);
            cArray<uint32> src;
            cArray<uint32> dstOrig;
            cArray<uint32> mask;
            cArray<uint32> want;
            cArray<uint32> row;
            src.changeSize(n);
            dstOrig.changeSize(n);
            mask.changeSize(n);
            want.changeSize(n);
            row.changeSize(n);
            for (uint32 iter = 0; iter < 6; iter++)
            {
                const bool premult = (iter & 1) == 0;
                for (uint32 i = 0; i < n; i++)
                {
                    src[i] = rng.pixel(premult);
                    dstOrig[i] = rng.pixel((iter & 2) == 0);
                    mask[i] = rng.pixel(false);
                    if (iter >= 4)
                        mask[i] = (mask[i] & 0x00FFFFFF) | (rng.byte() << 24);
                }
                const uint32 solid = rng.pixel(premult);
                const uint32 fill = rng.pixel(false);
                setGuardedRow(srcStore, start, src, n);

                // composeRow for every operator, with no mask, an alpha mask and a component mask.
                for (uint32 op = 0; op < RASTER_PICT_OP_COUNT; op++)
                {
                    for (uint32 mk = 0; mk < 3; mk++)
                    {
                        const bool hasMask = (mk != 0);
                        const bool perChannel = (mk == 2);
                        for (uint32 i = 0; i < n; i++)
                        {
                            row[i] = dstOrig[i];
                            want[i] = rasterCompositePixel((RasterPictOp)op, src[i], hasMask,
                                                           hasMask ? mask[i] : 0, perChannel, dstOrig[i]);
                        }
                        setGuardedRow(store, start, row, n);
                        t.composeRow((RasterPictOp)op, store.getBuffer() + start, srcStore.getBuffer() + start,
                                     hasMask ? mask.getBuffer() : NULL, perChannel, n);
                        checkGuardedRow(store, start, n, store, want, counts);
                        counts.calls++;
                    }
                }

                // overSolidRow: solid OVER dst.
                for (uint32 i = 0; i < n; i++)
                {
                    row[i] = dstOrig[i];
                    want[i] = rasterCompositePixel(RASTER_PICT_OVER, solid, false, 0, false, dstOrig[i]);
                }
                setGuardedRow(store, start, row, n);
                t.overSolidRow(store.getBuffer() + start, solid, n);
                checkGuardedRow(store, start, n, store, want, counts);
                counts.calls++;

                // overRow: src OVER dst.
                for (uint32 i = 0; i < n; i++)
                {
                    row[i] = dstOrig[i];
                    want[i] = rasterCompositePixel(RASTER_PICT_OVER, src[i], false, 0, false, dstOrig[i]);
                }
                setGuardedRow(store, start, row, n);
                t.overRow(store.getBuffer() + start, srcStore.getBuffer() + start, n);
                checkGuardedRow(store, start, n, store, want, counts);
                counts.calls++;

                // overMaskSolidRow: solid OVER dst through one alpha byte per pixel.
                for (uint32 i = 0; i < n; i++)
                {
                    row[i] = dstOrig[i];
                    uint32 alpha = mask[i] >> 24;
                    maskStore[start + i] = (uint8)alpha;
                    want[i] = rasterCompositePixel(RASTER_PICT_OVER, solid, true, alpha << 24, false, dstOrig[i]);
                }
                setGuardedRow(store, start, row, n);
                t.overMaskSolidRow(store.getBuffer() + start, solid, maskStore.getBuffer() + start, n);
                checkGuardedRow(store, start, n, store, want, counts);
                counts.calls++;

                // fillRow32: a constant.
                for (uint32 i = 0; i < n; i++)
                    want[i] = fill;
                setGuardedRow(store, start, row, n);
                t.fillRow32(store.getBuffer() + start, fill, n);
                checkGuardedRow(store, start, n, store, want, counts);
                counts.calls++;

                // copyRow32: the copy equals SRC of the combiner (SRC is the identity on premultiplied rows).
                for (uint32 i = 0; i < n; i++)
                {
                    want[i] = src[i];
                    uint32 viaSrc = rasterCompositePixel(RASTER_PICT_SRC, src[i], false, 0, false, dstOrig[i]);
                    if (viaSrc != src[i])
                        counts.mismatches++;
                }
                setGuardedRow(store, start, dstOrig, n);
                t.copyRow32(store.getBuffer() + start, srcStore.getBuffer() + start, n);
                checkGuardedRow(store, start, n, store, want, counts);
                counts.calls++;

                // copyRow32 with overlapping memmove semantics: shift the row by one pixel.
                if (n > 0)
                {
                    cArray<uint32> shifted;
                    shifted.changeSize(n + 1);
                    for (uint32 i = 0; i < n; i++)
                        shifted[i] = src[i];
                    shifted[n] = ROW_GUARD_WORD;
                    t.copyRow32(shifted.getBuffer() + 1, shifted.getBuffer(), n);
                    for (uint32 i = 0; i < n; i++)
                    {
                        counts.pixels++;
                        if (shifted[i + 1] != src[i])
                            counts.mismatches++;
                    }
                    counts.calls++;
                }
            }
        }
    }

    // All 256 alpha values of the solid source against all 256 mask values in one row.
    cArray<uint32> row;
    cArray<uint32> want;
    cArray<uint8> maskBytes;
    row.changeSize(256);
    want.changeSize(256);
    maskBytes.changeSize(256);
    for (uint32 sa = 0; sa < 256; sa++)
    {
        uint32 solid = rng.pixel(true);
        solid = (solid & 0x00FFFFFF) | (sa << 24);
        for (uint32 i = 0; i < 256; i++)
        {
            row[i] = rng.pixel(false);
            maskBytes[i] = (uint8)i;
            want[i] = rasterCompositePixel(RASTER_PICT_OVER, solid, true, i << 24, false, row[i]);
        }
        t.overMaskSolidRow(row.getBuffer(), solid, maskBytes.getBuffer(), 256);
        for (uint32 i = 0; i < 256; i++)
        {
            counts.pixels++;
            if (row[i] != want[i])
                counts.mismatches++;
        }
        counts.calls++;
    }
}

////////////////////////////////////////////////////////////////////////////
// Whole images: a byte buffer, its geometry, and the reference reads and writes

// A buffer image: the bytes, the first pixel's byte, the stride and the format.
struct cBuffer
{
    cArray<uint8> store;
    uint8* bits;
    int32 stride;
    uint32 width;
    uint32 height;
    RasterCompFormat format;
};

uint32 rowBytesOf(RasterCompFormat f, uint32 w)
{
    switch (f)
    {
    case RASTER_COMP_A8R8G8B8:
    case RASTER_COMP_X8R8G8B8: return 4 * w;
    case RASTER_COMP_A8:       return w;
    case RASTER_COMP_A1:       return (w + 7) / 8;
    }
    return 0;
}

// Fills 'b' with random bytes from the seed. 'extra' pads each row, 'startOff' moves the
// first byte, bottomUp stores the rows in reverse.
void buildBuffer(cBuffer& b, RasterCompFormat f, uint32 w, uint32 h, bool bottomUp,
                 uint32 extra, uint32 startOff, uint32 seed)
{
    cRandom rng(seed);
    const uint32 pitch = rowBytesOf(f, w) + extra;
    b.store.changeSize(startOff + pitch * h + 8);
    for (uint32 i = 0; i < b.store.getSize(); i++)
        b.store[i] = (uint8)rng.byte();
    b.format = f;
    b.width = w;
    b.height = h;
    if (bottomUp)
    {
        b.stride = -(int32)pitch;
        b.bits = b.store.getBuffer() + startOff + (uint64)(h - 1) * pitch;
    }
    else
    {
        b.stride = (int32)pitch;
        b.bits = b.store.getBuffer() + startOff;
    }
}

// The 0xAARRGGBB value of pixel (x, y), read the way the format is read.
uint32 refRead(const cBuffer& b, uint32 x, uint32 y)
{
    const uint8* row = b.bits + (int64)y * b.stride;
    switch (b.format)
    {
    case RASTER_COMP_A8R8G8B8:
        return row[4 * x] | (row[4 * x + 1] << 8) | (row[4 * x + 2] << 16) | ((uint32)row[4 * x + 3] << 24);
    case RASTER_COMP_X8R8G8B8:
        return row[4 * x] | (row[4 * x + 1] << 8) | (row[4 * x + 2] << 16) | 0xFF000000u;
    case RASTER_COMP_A8:
        return (uint32)row[x] << 24;
    case RASTER_COMP_A1:
        return ((row[x / 8] >> (x % 8)) & 1) ? 0xFF000000u : 0u;
    }
    return 0;
}

// Stores 'v' at pixel (x, y) in the format: X8R8G8B8 keeps its top byte, A8 keeps only
// the alpha, A1 keeps bit x when alpha < 0x80.
void refWrite(cBuffer& b, uint32 x, uint32 y, uint32 v)
{
    uint8* row = b.bits + (int64)y * b.stride;
    switch (b.format)
    {
    case RASTER_COMP_A8R8G8B8:
        row[4 * x] = (uint8)v;
        row[4 * x + 1] = (uint8)(v >> 8);
        row[4 * x + 2] = (uint8)(v >> 16);
        row[4 * x + 3] = (uint8)(v >> 24);
        break;
    case RASTER_COMP_X8R8G8B8:
        row[4 * x] = (uint8)v;
        row[4 * x + 1] = (uint8)(v >> 8);
        row[4 * x + 2] = (uint8)(v >> 16);
        break;
    case RASTER_COMP_A8:
        row[x] = (uint8)(v >> 24);
        break;
    case RASTER_COMP_A1:
        if ((v >> 24) >= 0x80)
            row[x / 8] = (uint8)(row[x / 8] | (1u << (x % 8)));
        else
            row[x / 8] = (uint8)(row[x / 8] & ~(1u << (x % 8)));
        break;
    }
}

// The repeat of one coordinate: false when the pixel is outside a NONE image.
bool refMap(int64 v, uint32 size, RasterCompRepeat repeat, uint32& out)
{
    int64 n = size;
    if (n == 0)
        return false;
    if (repeat == RASTER_COMP_REPEAT_NONE)
    {
        if ((v < 0) || (v >= n))
            return false;
        out = (uint32)v;
        return true;
    }
    if (repeat == RASTER_COMP_REPEAT_NORMAL)
    {
        out = (uint32)(((v % n) + n) % n);
        return true;
    }
    if (repeat == RASTER_COMP_REPEAT_PAD)
    {
        if (v < 0)
            v = 0;
        if (v >= n)
            v = n - 1;
        out = (uint32)v;
        return true;
    }
    int64 period = 2 * n;
    int64 r = ((v % period) + period) % period;
    if (r >= n)
        r = period - 1 - r;
    out = (uint32)r;
    return true;
}

// The source value of a buffer at (x, y) with its repeat mode.
uint32 refSample(const cBuffer& b, RasterCompRepeat repeat, int64 x, int64 y)
{
    uint32 ix = 0;
    uint32 iy = 0;
    if (!refMap(x, b.width, repeat, ix) || !refMap(y, b.height, repeat, iy))
        return 0;
    return refRead(b, ix, iy);
}

// One source or mask of a case: a solid colour, or a buffer. The kernel copy is the
// engine's buffer, the reference copy is built from the same seed and is only read
// and written by the reference loop.
struct cInput
{
    cInput() : solid(false), solidValue(0), repeat(RASTER_COMP_REPEAT_NONE) {}
    bool solid;
    uint32 solidValue;
    RasterCompRepeat repeat;
    cBuffer kernel;
    cBuffer reference;
};

uint32 inputSample(const cInput& in, int64 x, int64 y)
{
    if (in.solid)
        return in.solidValue;
    return refSample(in.reference, in.repeat, x, y);
}

// Builds a buffer input from a seed: the format, the repeat and the layout (bottom-up,
// padded rows, a start offset) all come from 'variant'.
void buildInput(cInput& in, RasterCompFormat f, uint32 w, uint32 h, uint32 seed, uint32 variant)
{
    in.solid = false;
    in.repeat = (RasterCompRepeat)(variant % 4);
    const bool bottomUp = (variant & 4) != 0;
    const uint32 extra = (variant >> 3) & 3;
    const uint32 startOff = (variant >> 5) & 3;
    buildBuffer(in.kernel, f, w, h, bottomUp, extra, startOff, seed);
    buildBuffer(in.reference, f, w, h, bottomUp, extra, startOff, seed);
}

// The reference loop, on the reference copies. It visits the clip rectangles in list order
// (or the whole operation rectangle without a clip), each one row by row, as the per-pixel
// path of the engine does.
void referenceComposite(RasterPictOp op, const cInput& src, int32 srcX, int32 srcY,
                        const cInput* mask, bool perChannel, int32 maskX, int32 maskY,
                        cBuffer& dst, int32 dstX, int32 dstY, uint32 width, uint32 height,
                        const cArray<cRasterRect>& clip, bool hasClip)
{
    cArray<cRasterRect> pieces;
    const cRasterRect operation(dstX, dstY, dstX + (int32)width, dstY + (int32)height);
    const cRasterRect bounds(0, 0, (int32)dst.width, (int32)dst.height);
    if (hasClip)
    {
        for (uint32 i = 0; i < clip.getSize(); i++)
        {
            cRasterRect piece = clip[i];
            cRasterRect cut = operation;
            if (cut.intersect(bounds) && piece.intersect(cut))
                pieces.append(piece);
        }
    }
    else
    {
        cRasterRect whole = operation;
        if (whole.intersect(bounds))
            pieces.append(whole);
    }
    for (uint32 k = 0; k < pieces.getSize(); k++)
    {
        for (int32 py = pieces[k].top; py < pieces[k].bottom; py++)
        {
            for (int32 px = pieces[k].left; px < pieces[k].right; px++)
            {
                uint32 s = inputSample(src, (int64)px - dstX + srcX, (int64)py - dstY + srcY);
                uint32 m = 0;
                if (mask != NULL)
                    m = inputSample(*mask, (int64)px - dstX + maskX, (int64)py - dstY + maskY);
                uint32 d = refRead(dst, px, py);
                refWrite(dst, px, py, rasterCompositePixel(op, s, mask != NULL, m, perChannel, d));
            }
        }
    }
}

// Compares the whole byte buffers of the kernel and the reference result.
void compareBuffers(const cBuffer& got, const cBuffer& want, cCounts& counts)
{
    for (uint32 i = 0; i < got.store.getSize(); i++)
    {
        counts.pixels++;
        if (got.store[i] != want.store[i])
            counts.mismatches++;
    }
    counts.calls++;
}

// The engine's image over a buffer input (or the destination itself for an alias).
cRasterCompImage viewOf(const cBuffer& b, RasterCompRepeat repeat)
{
    return cRasterCompImage::makeImage(b.bits, b.width, b.height, b.stride, b.format, repeat);
}

// One case. srcKind: 0 solid, 1..4 a buffer (A8R8G8B8, X8R8G8B8, A8, A1), 5 the destination
// itself. maskKind: 0 none, 1 A8 or A1 unified, 2 A8R8G8B8 unified, 3 A8R8G8B8 component
// alpha, 4 solid unified.
void testImageCase(RasterPictOp op, RasterCompFormat dstFormat, uint32 srcKind, uint32 maskKind,
                   bool hasClip, uint32 seed, cCounts& counts)
{
    cRandom rng(seed);
    const uint32 dw = 1 + rng.below(17);
    const uint32 dh = 1 + rng.below(9);
    const uint32 variant = rng.below(64);

    cInput dstIn;
    buildInput(dstIn, dstFormat, dw, dh, seed * 7 + 1, variant);
    dstIn.repeat = RASTER_COMP_REPEAT_NONE;

    cInput srcIn;
    if (srcKind == 0)
    {
        srcIn.solid = true;
        srcIn.solidValue = rng.next() * 2654435761u;
        srcIn.repeat = RASTER_COMP_REPEAT_NORMAL;
    }
    else if (srcKind == 5)
    {
        // The source is the destination: the same buffer, format and origin (the in-place
        // case) or a shifted origin (the per-pixel case). Its reference copy is the
        // reference destination, so the reference loop sees the same pixels in order.
        srcIn.kernel.bits = dstIn.kernel.bits;
        srcIn.kernel.stride = dstIn.kernel.stride;
        srcIn.kernel.width = dw;
        srcIn.kernel.height = dh;
        srcIn.kernel.format = dstFormat;
        srcIn.reference.bits = dstIn.reference.bits;
        srcIn.reference.stride = dstIn.reference.stride;
        srcIn.reference.width = dw;
        srcIn.reference.height = dh;
        srcIn.reference.format = dstFormat;
        srcIn.repeat = (RasterCompRepeat)(variant % 4);
    }
    else
    {
        RasterCompFormat f = (srcKind == 1) ? RASTER_COMP_A8R8G8B8 :
                             (srcKind == 2) ? RASTER_COMP_X8R8G8B8 :
                             (srcKind == 3) ? RASTER_COMP_A8 : RASTER_COMP_A1;
        buildInput(srcIn, f, 1 + rng.below(13), 1 + rng.below(7), seed * 13 + 3, rng.below(64));
    }

    cInput maskIn;
    const bool hasMask = (maskKind != 0);
    const bool perChannel = (maskKind == 3);
    if (hasMask)
    {
        if (maskKind == 4)
        {
            maskIn.solid = true;
            maskIn.solidValue = rng.next() * 2246822519u;
            maskIn.repeat = RASTER_COMP_REPEAT_NORMAL;
        }
        else
        {
            RasterCompFormat mf = RASTER_COMP_A8R8G8B8;
            if (maskKind == 1)
                mf = (rng.below(2) == 0) ? RASTER_COMP_A8 : RASTER_COMP_A1;
            buildInput(maskIn, mf, 1 + rng.below(11), 1 + rng.below(7), seed * 17 + 5, rng.below(64));
        }
    }

    // Clip rectangles (disjoint), or none.
    cArray<cRasterRect> clip;
    if (hasClip)
    {
        clip.changeSize(2);
        clip[0] = cRasterRect(0, 0, (int32)(dw / 2), (int32)dh);
        clip[1] = cRasterRect((int32)(dw / 2) + 1, 1, (int32)dw, (int32)dh - 1);
    }

    // The operation: origins inside, outside or misaligned, and the size.
    const int32 dstX = (int32)rng.below(dw + 4) - 2;
    const int32 dstY = (int32)rng.below(dh + 4) - 2;
    const uint32 w = rng.below(dw + 3);
    const uint32 h = rng.below(dh + 3);
    int32 srcX = dstX + (int32)rng.below(9) - 4;
    int32 srcY = dstY + (int32)rng.below(7) - 3;
    if ((srcKind == 5) && (variant & 1))
    {
        srcX = dstX;
        srcY = dstY;
    }
    const int32 maskX = dstX + (int32)rng.below(9) - 4;
    const int32 maskY = dstY + (int32)rng.below(7) - 3;

    // The engine's images.
    cRasterCompImage srcImg = srcIn.solid ? cRasterCompImage::makeSolid(srcIn.solidValue)
                                          : viewOf(srcIn.kernel, srcIn.repeat);
    if (srcKind == 5)
        srcImg = viewOf(dstIn.kernel, srcIn.repeat);
    cRasterCompImage maskImg;
    if (hasMask)
    {
        maskImg = maskIn.solid ? cRasterCompImage::makeSolid(maskIn.solidValue)
                               : viewOf(maskIn.kernel, maskIn.repeat);
        maskImg.setComponentAlpha(perChannel);
    }
    cRasterCompImage dstImg = viewOf(dstIn.kernel, RASTER_COMP_REPEAT_NONE);
    if (hasClip)
        dstImg.setClip(clip.getBuffer(), clip.getSize());

    rasterComposite(op, srcImg, srcX, srcY, hasMask ? &maskImg : NULL, maskX, maskY,
                    dstImg, dstX, dstY, w, h);

    // The reference, with the same origins and the clip.
    referenceComposite(op, srcIn, srcX, srcY, hasMask ? &maskIn : NULL, perChannel, maskX, maskY,
                       dstIn.reference, dstX, dstY, w, h, clip, hasClip);
    compareBuffers(dstIn.kernel, dstIn.reference, counts);
}

////////////////////////////////////////////////////////////////////////////
// Edge rows: the shortcuts of the vector kernels (opaque, all-zero and alpha-0 pixels with
// colour bits set, zero and full masks) in whole groups and in tails, against the combiner

// A source pixel of a kind: 0 opaque, 1 zero, 2 alpha 0 with colour bits, 3 opaque and
// transparent pixels alternating, 4 all ones.
uint32 edgePixel(uint32 kind, uint32 i)
{
    switch (kind)
    {
    case 0: return 0xFF000000u | ((i * 37u) & 0x00FFFFFFu);
    case 1: return 0;
    case 2: return (i * 0x01010101u) & 0x00FFFFFFu;
    case 3: return (i & 1) ? 0 : (0xFF000000u | (i * 91u));
    default: return 0xFFFFFFFFu;
    }
}

// A destination pixel of a kind: 0 zero, 1 all ones, 2 varied.
uint32 edgeDst(uint32 kind, uint32 i)
{
    switch (kind)
    {
    case 0: return 0;
    case 1: return 0xFFFFFFFFu;
    default: return 0x80102030u + i * 0x01030507u;
    }
}

void testEdgeRows(const cRasterKernels& t, cCounts& counts)
{
    const uint32 solids[] = { 0x00000000u, 0xFF000000u, 0x00FFFFFFu, 0xFFFFFFFFu, 0x40102030u, 0x80FF8040u };
    const uint32 solidCount = sizeof(solids) / sizeof(solids[0]);
    for (uint32 n = 0; n <= 17; n++)
    {
        for (uint32 sk = 0; sk < 5; sk++)
        {
            for (uint32 dk = 0; dk < 3; dk++)
            {
                cArray<uint32> src;
                cArray<uint32> dst;
                cArray<uint32> row;
                cArray<uint32> want;
                cArray<uint8> maskBytes;
                src.changeSize(n);
                dst.changeSize(n);
                row.changeSize(n);
                want.changeSize(n);
                maskBytes.changeSize(n);
                for (uint32 i = 0; i < n; i++)
                {
                    src[i] = edgePixel(sk, i);
                    dst[i] = edgeDst(dk, i);
                }

                // composeRow for every operator, no mask.
                for (uint32 op = 0; op < RASTER_PICT_OP_COUNT; op++)
                {
                    for (uint32 i = 0; i < n; i++)
                    {
                        row[i] = dst[i];
                        want[i] = rasterCompositePixel((RasterPictOp)op, src[i], false, 0, false, dst[i]);
                    }
                    t.composeRow((RasterPictOp)op, row.getBuffer(), src.getBuffer(), NULL, false, n);
                    for (uint32 i = 0; i < n; i++)
                    {
                        counts.pixels++;
                        if (row[i] != want[i])
                            counts.mismatches++;
                    }
                    counts.calls++;
                }

                // overRow.
                for (uint32 i = 0; i < n; i++)
                {
                    row[i] = dst[i];
                    want[i] = rasterCompositePixel(RASTER_PICT_OVER, src[i], false, 0, false, dst[i]);
                }
                t.overRow(row.getBuffer(), src.getBuffer(), n);
                for (uint32 i = 0; i < n; i++)
                {
                    counts.pixels++;
                    if (row[i] != want[i])
                        counts.mismatches++;
                }
                counts.calls++;

                // overSolidRow and overMaskSolidRow with mask bytes: zero, full, alternating, varied.
                for (uint32 si = 0; si < solidCount; si++)
                {
                    const uint32 solid = solids[si];
                    for (uint32 mk = 0; mk < 4; mk++)
                    {
                        for (uint32 i = 0; i < n; i++)
                        {
                            uint8 m = (mk == 0) ? 0 : (mk == 1) ? 255 : (mk == 2) ? (uint8)((i & 1) ? 255 : 0)
                                                                              : (uint8)(i * 53u);
                            maskBytes[i] = m;
                            row[i] = dst[i];
                            want[i] = rasterCompositePixel(RASTER_PICT_OVER, solid, true, (uint32)m << 24,
                                                           false, dst[i]);
                        }
                        t.overMaskSolidRow(row.getBuffer(), solid, maskBytes.getBuffer(), n);
                        for (uint32 i = 0; i < n; i++)
                        {
                            counts.pixels++;
                            if (row[i] != want[i])
                                counts.mismatches++;
                        }
                        counts.calls++;
                    }
                    for (uint32 i = 0; i < n; i++)
                    {
                        row[i] = dst[i];
                        want[i] = rasterCompositePixel(RASTER_PICT_OVER, solid, false, 0, false, dst[i]);
                    }
                    t.overSolidRow(row.getBuffer(), solid, n);
                    for (uint32 i = 0; i < n; i++)
                    {
                        counts.pixels++;
                        if (row[i] != want[i])
                            counts.mismatches++;
                    }
                    counts.calls++;
                }
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////
// Blit rows: ropRow32 (every ROP3 truth table) and gatherRow32

// n random words
void randomWords(cRandom& rnd, cArray<uint32>& words, uint32 n)
{
    words.changeSize(n);
    for (uint32 i = 0; i < n; i++)
        words[i] = rnd.next() * 2654435761u ^ rnd.next();
}

// ropRow32 on rows of every width and misalignment, for all 256 truth tables, with the
// source row and with no source (the destination row is passed as the source: the ROP
// does not use it). The row must equal rasterRop3Eval() pixel by pixel, and the guard
// words around it must survive.
void testRopRows(const cRasterKernels& t, uint32 seed, cCounts& counts)
{
    cRandom rnd(seed);
    for (uint32 w = 0; w < ROW_WIDTH_COUNT; w++)
    {
        uint32 n = ROW_WIDTHS[w];
        cArray<uint32> srcRow;
        randomWords(rnd, srcRow, n);
        for (uint32 start = 0; start < 4; start++)
        {
            uint32 pos = ROW_PAD + start;
            uint32 size = pos + n + ROW_PAD;
            for (uint32 table = 0; table < 256; table++)
            {
                uint32 rop3 = table << 16;
                uint32 pattern = rnd.next() * 2654435761u;
                for (uint32 pass = 0; pass < 2; pass++)
                {
                    // The store: guard words, and random values inside the row
                    cArray<uint32> store;
                    store.changeSize(size);
                    for (uint32 i = 0; i < size; i++)
                        store[i] = ROW_GUARD_WORD;
                    for (uint32 i = 0; i < n; i++)
                        store[pos + i] = rnd.next() * 2654435761u ^ rnd.next();

                    cArray<uint32> want;
                    want.changeSize(n);
                    for (uint32 i = 0; i < n; i++)
                    {
                        uint32 d = store[pos + i];
                        uint32 sv = (pass == 0) ? srcRow[i] : d;
                        want[i] = rasterRop3Eval(rop3, pattern, sv, d);
                    }
                    const uint32* srcPtr = (pass == 0) ? srcRow.getBuffer() : store.getBuffer() + pos;
                    t.ropRow32(store.getBuffer() + pos, srcPtr, pattern, rop3, n);
                    checkGuardedRow(store, pos, n, store, want, counts);
                    counts.calls++;
                }
            }
        }
    }
}

// gatherRow32 against dst[i] = src[idx[i]] on every width and misalignment.
void testGatherRows(const cRasterKernels& t, uint32 seed, cCounts& counts)
{
    cRandom rnd(seed);
    for (uint32 w = 0; w < ROW_WIDTH_COUNT; w++)
    {
        uint32 n = ROW_WIDTHS[w];
        uint32 srcN = n + 3;
        cArray<uint32> src;
        randomWords(rnd, src, srcN);
        cArray<uint32> idx;
        idx.changeSize(n);
        cArray<uint32> want;
        want.changeSize(n);
        for (uint32 i = 0; i < n; i++)
        {
            idx[i] = rnd.below(srcN);
            want[i] = src[idx[i]];
        }
        for (uint32 start = 0; start < 4; start++)
        {
            uint32 pos = ROW_PAD + start;
            cArray<uint32> store;
            store.changeSize(pos + n + ROW_PAD);
            for (uint32 i = 0; i < store.getSize(); i++)
                store[i] = ROW_GUARD_WORD;
            t.gatherRow32(store.getBuffer() + pos, src.getBuffer(), idx.getBuffer(), n);
            checkGuardedRow(store, pos, n, store, want, counts);
            counts.calls++;
        }
    }
}

////////////////////////////////////////////////////////////////////////////
// Mask and A8/A1 rows. Each check builds a whole store (the row at a misaligned start,
// guards everywhere else), runs the kernel on it and compares the full store with the
// expected store, so the guard bytes and bits outside the row are checked too.

const uint8 GUARD_BYTE = 0xA5;

// Alpha values that sit on the rounding and threshold edges, or any byte.
uint32 wildAlpha(cRandom& rnd)
{
    static const uint32 ALPHAS[] = { 0, 1, 0x7F, 0x80, 0x81, 0xFE, 0xFF };
    if (rnd.below(2) == 0)
        return ALPHAS[rnd.below(sizeof(ALPHAS) / sizeof(ALPHAS[0]))];
    return rnd.byte();
}

// A pixel whose colour may exceed its alpha (non-premultiplied), as the kernels must still agree.
uint32 wildPixel(cRandom& rnd)
{
    return (wildAlpha(rnd) << 24) | (rnd.byte() << 16) | (rnd.byte() << 8) | rnd.byte();
}

uint32 countDiffWords(const cArray<uint32>& a, const cArray<uint32>& b)
{
    uint32 diff = 0;
    for (uint32 i = 0; i < a.getSize(); i++)
        if (a[i] != b[i])
            diff++;
    return diff;
}

uint32 countDiffBytes(const cArray<uint8>& a, const cArray<uint8>& b)
{
    uint32 diff = 0;
    for (uint32 i = 0; i < a.getSize(); i++)
        if (a[i] != b[i])
            diff++;
    return diff;
}

void copyWords(cArray<uint32>& dst, const cArray<uint32>& src)
{
    dst.changeSize(src.getSize());
    for (uint32 i = 0; i < src.getSize(); i++)
        dst[i] = src[i];
}

void copyBytes(cArray<uint8>& dst, const cArray<uint8>& src)
{
    dst.changeSize(src.getSize());
    for (uint32 i = 0; i < src.getSize(); i++)
        dst[i] = src[i];
}

void testMaskRows(const cRasterKernels& t, uint32 seed, cCounts& counts)
{
    cRandom rnd(seed);
    for (uint32 w = 0; w < ROW_WIDTH_COUNT; w++)
    {
        const uint32 n = ROW_WIDTHS[w];
        for (uint32 start = 0; start < 4; start++)
        {
            const uint32 pos = ROW_PAD + start;
            const uint32 wordSize = pos + n + ROW_PAD;
            const uint32 byteSize = start + n + ROW_PAD;

            // overMaskRow: dst = (src * mask) OVER dst, the mask bytes at a byte offset.
            {
                cArray<uint32> dst, src, expect;
                cArray<uint8> mask;
                dst.changeSize(wordSize);
                src.changeSize(wordSize);
                mask.changeSize(byteSize);
                for (uint32 i = 0; i < wordSize; i++)
                {
                    dst[i] = ROW_GUARD_WORD;
                    src[i] = wildPixel(rnd);
                }
                for (uint32 i = 0; i < byteSize; i++)
                    mask[i] = (uint8)wildAlpha(rnd);
                for (uint32 i = 0; i < n; i++)
                    dst[pos + i] = wildPixel(rnd);
                copyWords(expect, dst);
                for (uint32 i = 0; i < n; i++)
                    expect[pos + i] = rasterKernelCombinePixel(RASTER_PICT_OVER, src[pos + i], dst[pos + i],
                                                               true, (uint32)mask[start + i] << 24, false);
                t.overMaskRow(dst.getBuffer() + pos, src.getBuffer() + pos, mask.getBuffer() + start, n);
                counts.mismatches += countDiffWords(dst, expect);
                counts.pixels += n;
                counts.calls++;
            }

            // expandA8Row: alpha-only pixels from the bytes.
            {
                cArray<uint32> dst, expect;
                cArray<uint8> a8;
                dst.changeSize(wordSize);
                a8.changeSize(byteSize);
                for (uint32 i = 0; i < wordSize; i++)
                    dst[i] = ROW_GUARD_WORD;
                for (uint32 i = 0; i < byteSize; i++)
                    a8[i] = (uint8)wildAlpha(rnd);
                copyWords(expect, dst);
                for (uint32 i = 0; i < n; i++)
                    expect[pos + i] = (uint32)a8[start + i] << 24;
                t.expandA8Row(dst.getBuffer() + pos, a8.getBuffer() + start, n);
                counts.mismatches += countDiffWords(dst, expect);
                counts.pixels += n;
                counts.calls++;
            }

            // packA8Row: the alpha bytes of a row, the other bytes of the store kept.
            {
                cArray<uint32> src;
                cArray<uint8> a8, expect;
                src.changeSize(wordSize);
                a8.changeSize(byteSize);
                for (uint32 i = 0; i < wordSize; i++)
                    src[i] = wildPixel(rnd);
                for (uint32 i = 0; i < byteSize; i++)
                    a8[i] = GUARD_BYTE;
                copyBytes(expect, a8);
                for (uint32 i = 0; i < n; i++)
                    expect[start + i] = (uint8)(src[pos + i] >> 24);
                t.packA8Row(a8.getBuffer() + start, src.getBuffer() + pos, n);
                counts.mismatches += countDiffBytes(a8, expect);
                counts.pixels += n;
                counts.calls++;
            }

            // expandA1Row and packA1Row: every bit offset of the first byte, the bits of the
            // row and the bits next to it.
            for (uint32 bit0 = 0; bit0 < 8; bit0++)
            {
                const uint32 bitBytes = (bit0 + n + 7) / 8;
                const uint32 bytesA1 = start + bitBytes + ROW_PAD;

                cArray<uint32> dst, expect;
                cArray<uint8> bits;
                dst.changeSize(wordSize);
                bits.changeSize(bytesA1);
                for (uint32 i = 0; i < wordSize; i++)
                    dst[i] = ROW_GUARD_WORD;
                for (uint32 i = 0; i < bytesA1; i++)
                    bits[i] = (uint8)rnd.byte();
                copyWords(expect, dst);
                for (uint32 i = 0; i < n; i++)
                {
                    const uint32 b = bit0 + i;
                    const bool set = ((bits[start + (b >> 3)] >> (b & 7)) & 1) != 0;
                    expect[pos + i] = set ? 0xFF000000u : 0;
                }
                t.expandA1Row(dst.getBuffer() + pos, bits.getBuffer() + start, bit0, n);
                counts.mismatches += countDiffWords(dst, expect);
                counts.pixels += n;
                counts.calls++;

                cArray<uint32> src;
                cArray<uint8> packed, packExpect;
                src.changeSize(wordSize);
                packed.changeSize(bytesA1);
                for (uint32 i = 0; i < wordSize; i++)
                    src[i] = wildPixel(rnd);
                for (uint32 i = 0; i < bytesA1; i++)
                    packed[i] = (uint8)rnd.byte();
                copyBytes(packExpect, packed);
                for (uint32 i = 0; i < n; i++)
                {
                    const uint32 b = bit0 + i;
                    const uint8 bit = (uint8)(1u << (b & 7));
                    uint8& target = packExpect[start + (b >> 3)];
                    if ((src[pos + i] >> 24) >= 0x80)
                        target |= bit;
                    else
                        target &= (uint8)~bit;
                }
                t.packA1Row(packed.getBuffer() + start, bit0, src.getBuffer() + pos, n);
                counts.mismatches += countDiffBytes(packed, packExpect);
                counts.pixels += n;
                counts.calls++;
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////
// Flood fill run scans

// The two run scans of one element type
template <class T>
class cRunScans
{
public:
    virtual ~cRunScans() {}
    virtual uint32 findEnd(const T* row, uint32 n, uint32 target, uint32 mask,
                           bool wantEqual) const = 0;
    virtual uint32 findLeft(const T* row, uint32 n, uint32 target, uint32 mask,
                            bool wantEqual) const = 0;
};

class cRunScans32 : public cRunScans<uint32>
{
public:
    explicit cRunScans32(const cRasterKernels& kernels) : m_kernels(kernels) {}

    virtual uint32 findEnd(const uint32* row, uint32 n, uint32 target, uint32 mask,
                           bool wantEqual) const override
    {
        return m_kernels.findRunEnd32(row, n, target, mask, wantEqual);
    }

    virtual uint32 findLeft(const uint32* row, uint32 n, uint32 target, uint32 mask,
                            bool wantEqual) const override
    {
        return m_kernels.findRunStartLeft32(row, n, target, mask, wantEqual);
    }

private:
    const cRasterKernels& m_kernels;
};

class cRunScans8 : public cRunScans<uint8>
{
public:
    explicit cRunScans8(const cRasterKernels& kernels) : m_kernels(kernels) {}

    virtual uint32 findEnd(const uint8* row, uint32 n, uint32 target, uint32 mask,
                           bool wantEqual) const override
    {
        return m_kernels.findRunEnd8(row, n, target, mask, wantEqual);
    }

    virtual uint32 findLeft(const uint8* row, uint32 n, uint32 target, uint32 mask,
                            bool wantEqual) const override
    {
        return m_kernels.findRunStartLeft8(row, n, target, mask, wantEqual);
    }

private:
    const cRasterKernels& m_kernels;
};

const uint32 MASKS32[] = { 0xFFFFFFFFu, 0x00FFFFFFu, 0x0000FF00u, 0x00000001u, 0x00000000u };
const uint32 MASKS8[] = { 0xFFu, 0x0Fu, 0x01u, 0x80u, 0x00u };

// The rule of a run scan: a pixel stops when ((v & mask) == target) != wantEqual
template <class T>
bool refStops(T v, uint32 target, uint32 mask, bool wantEqual)
{
    return ((((uint32)v & mask) == target) != wantEqual);
}

// The number of the elements that go before the first stop, counted from the end
template <class T>
uint32 refFindLeft(const T* row, uint32 n, uint32 target, uint32 mask, bool wantEqual)
{
    uint32 k = 0;
    while ((k < n) && !refStops(row[n - 1 - k], target, mask, wantEqual))
        k++;
    return k;
}

template <class T>
uint32 refFindEnd(const T* row, uint32 n, uint32 target, uint32 mask, bool wantEqual)
{
    uint32 i = 0;
    while ((i < n) && !refStops(row[i], target, mask, wantEqual))
        i++;
    return i;
}

// A value that stops the scan, for the guard elements around the row. Stops are placed on
// both sides, so a scan that reads past the row returns a wrong index.
template <class T>
T stoppingValue(cRandom& rnd, uint32 target, uint32 mask, bool wantEqual)
{
    for (uint32 k = 0; k < 256; k++)
    {
        T v = (T)rnd.next();
        if (refStops(v, target, mask, wantEqual))
            return v;
    }
    return (T)0;
}

// Every row width and start offset, both wantEqual values, every mask and target, and the
// rows with one run of matching elements at every place and length (every pair a <= b for
// the widths up to 17, a sample above). The rows are stored with stopping guards around.
template <class T>
void testRunScanRows(const cRunScans<T>& f, const uint32* masks, uint32 maskCount,
                     uint32 seed, cCounts& counts)
{
    cRandom rnd(seed);
    for (uint32 w = 0; w < ROW_WIDTH_COUNT; w++)
    {
        uint32 n = ROW_WIDTHS[w];
        for (uint32 start = 0; start < 4; start++)
        {
            uint32 pos = ROW_PAD + start;
            for (uint32 wantEq = 0; wantEq < 2; wantEq++)
            {
                bool wantEqual = (wantEq != 0);
                for (uint32 ms = 0; ms < maskCount; ms++)
                {
                    uint32 mask = masks[ms];
                    uint32 target = rnd.next() & mask;
                    uint32 lowest = mask & (0u - mask);
                    T guard = stoppingValue<T>(rnd, target, mask, wantEqual);
                    for (uint32 a = 0; a <= n; a++)
                    {
                        for (uint32 b = a; b <= n; b++)
                        {
                            if ((n > 17) && (rnd.below(16) != 0))
                                continue;
                            cArray<T> store;
                            store.changeSize(pos + n + ROW_PAD);
                            for (uint32 i = 0; i < store.getSize(); i++)
                                store[i] = guard;
                            for (uint32 i = 0; i < n; i++)
                            {
                                uint32 v = rnd.next();
                                if ((i >= a) && (i < b))
                                    v = (v & ~mask) | target;
                                else if (((v & mask) == target) && (lowest != 0))
                                    v ^= lowest;
                                store[pos + i] = (T)v;
                            }
                            const T* row = store.getBuffer() + pos;
                            uint32 wantEnd = refFindEnd(row, n, target, mask, wantEqual);
                            uint32 wantLeft = refFindLeft(row, n, target, mask, wantEqual);
                            if (f.findEnd(row, n, target, mask, wantEqual) != wantEnd)
                                counts.mismatches++;
                            if (f.findLeft(row, n, target, mask, wantEqual) != wantLeft)
                                counts.mismatches++;
                            counts.calls += 2;
                            counts.pixels += n;
                        }
                    }
                }
            }
        }
    }
}

void testLevel(RasterSimdLevel level, cCounts& counts)
{
    const cRasterKernels* t = availableTable(level);
    if (t == NULL)
        return;
    testKernelRows(*t, 1000 + (uint32)level, counts);
    testEdgeRows(*t, counts);
    testRopRows(*t, 2000 + (uint32)level, counts);
    testGatherRows(*t, 3000 + (uint32)level, counts);
    testMaskRows(*t, 4000 + (uint32)level, counts);
    cRunScans32 scans32(*t);
    testRunScanRows(scans32, MASKS32, sizeof(MASKS32) / sizeof(MASKS32[0]),
                    6000 + (uint32)level, counts);
    cRunScans8 scans8(*t);
    testRunScanRows(scans8, MASKS8, sizeof(MASKS8) / sizeof(MASKS8[0]),
                    7000 + (uint32)level, counts);
}

} // namespace

class cTestRasterKernels : public cTestObject
{
public:
    virtual void test()
    {
        const RasterSimdLevel levels[] = { RASTER_SIMD_SCALAR, RASTER_SIMD_SSE2, RASTER_SIMD_AVX2, RASTER_SIMD_NEON };
        const RasterSimdLevel original = rasterKernels().level();

        // The table of every available level, against the per-pixel combiner.
        cCounts rows;
        uint32 tested = 0;
        for (uint32 i = 0; i < 4; i++)
        {
            if (availableTable(levels[i]) == NULL)
                continue;
            tested++;
            testLevel(levels[i], rows);
        }
        cout << "rasterKernels: " << tested << " level(s) tested, " << rows.calls << " rows, "
             << rows.pixels << " pixels compared, " << rows.mismatches << " mismatches" << endl;
        TESTS_ASSERT(tested >= 1);
        TESTS_ASSERT(rows.mismatches == 0);

        // Whole images, for each available level (rasterComposite uses rasterKernels()).
        cCounts images;
        for (uint32 i = 0; i < 4; i++)
        {
            if (!rasterKernelsForce(levels[i]))
                continue;
            TESTS_ASSERT(rasterKernels().level() == levels[i]);
            for (uint32 op = 0; op < RASTER_PICT_OP_COUNT; op++)
                for (uint32 dst = 0; dst < 4; dst++)
                    for (uint32 src = 0; src < 6; src++)
                        for (uint32 mask = 0; mask < 5; mask++)
                            for (uint32 clip = 0; clip < 2; clip++)
                                for (uint32 iter = 0; iter < 3; iter++)
                                {
                                    uint32 seed = 1 + iter * 7919 + op * 131 + dst * 17 + src * 1009 +
                                                  mask * 37 + clip * 3 + (uint32)levels[i] * 100003;
                                    testImageCase((RasterPictOp)op, (RasterCompFormat)dst, src, mask,
                                                  clip != 0, seed, images);
                                }
            cout << "rasterKernels: whole images on " << levelName(levels[i]) << " checked" << endl;
        }
        rasterKernelsForce(original);
        cout << "rasterKernels: " << images.calls << " images compared, " << images.pixels
             << " bytes compared, " << images.mismatches << " mismatches" << endl;
        TESTS_ASSERT(images.mismatches == 0);

        // A level that is not compiled in or not supported is refused, and the table is kept.
        TESTS_ASSERT(rasterKernels().level() == original);
        if (!rasterKernelsAvailable(RASTER_SIMD_NEON))
            TESTS_ASSERT(!rasterKernelsForce(RASTER_SIMD_NEON));
        TESTS_ASSERT(rasterKernels().level() == original);
    }

    // Return the name of the module
    virtual cString getName() { return __FILE__; }
};

// Instance test object
cTestRasterKernels g_globalTestRasterKernels;
