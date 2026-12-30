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
 * @file imageSvg.cpp
 * @brief Decode a static SVG subset with the Vision rasterizer.
 * @author Elad Raz
 */

#include "Vision/visionPrecompiled.h"
#include "Vision/image/imageSvg.h"
#include "Vision/image/internal/imageInput.h"
#include "Vision/image/internal/svgPath.h"
#include "xStl/utils/move.h"

cSVGImage::cSVGImage() {}

cSVGImage::cSVGImage(basicInput& stream, uint32 maxPixels)
{
    loadSVG(stream, maxPixels);
}

void cSVGImage::loadSVG(basicInput& stream, uint32 maxPixels)
{
    cImageStreamReader::load(stream, *this, maxPixels, 512 * 1024);
}

/** @brief Read an attribute value bounded to the safe SVG coordinate range. */
int32 cSVGImage::number(const cString& tag, const char* name, int32 fallback)
{
    uint at;
    if (!attribute(tag, name, at)) return fallback;
    bool negative = at < tag.length() && tag[at] == '-';
    if (negative) ++at;
    int64 value = 0;
    uint start = at;
    while (at < tag.length() && tag[at] >= '0' && tag[at] <= '9')
    {
        if (value > 1000000) return fallback;
        value = value * 10 + tag[at++] - '0';
    }
    if (at == start || value > 1000000) return fallback;
    return (int32)(negative ? -value : value);
}

/** @brief Extract four signed integer viewBox values without accepting overflow. */
bool cSVGImage::viewBox(const cString& text, int32& x, int32& y, int32& width, int32& height)
{
    uint at;
    if (!attribute(text, "viewBox", at)) return false;
    character quote = text[at - 1];
    int32 values[4];
    for (uint i = 0; i < 4; ++i)
    {
        while (at < text.length() && (text[at] == ' ' || text[at] == '\t' || text[at] == ',')) ++at;
        bool negative = at < text.length() && text[at] == '-';
        if (negative) ++at;
        uint start = at;
        int64 value = 0;
        while (at < text.length() && text[at] >= '0' && text[at] <= '9')
        {
            if (value > 1000000) return false;
            value = value * 10 + text[at++] - '0';
        }
        if (start == at || value > 1000000) return false;
        values[i] = (int32)(negative ? -value : value);
        while (at < text.length() && (text[at] == ' ' || text[at] == '\t')) ++at;
    }
    if (at >= text.length() || text[at] != quote || values[2] <= 0 || values[3] <= 0) return false;
    x = values[0]; y = values[1]; width = values[2]; height = values[3];
    return true;
}

/** @brief Map one SVG coordinate through the centered uniform viewBox transform. */
int32 cSVGImage::map(int32 value, int32 origin, uint32 scale, uint32 offset)
{
    int64 result = ((int64)value - origin) * scale / 1000000 + offset;
    if (result < -1048576) return -1048576;
    if (result > 1048576) return 1048576;
    return (int32)result;
}

/** @brief Scale a positive dimension without exceeding safe raster coordinates. */
int32 cSVGImage::size(int32 value, uint32 scale)
{
    if (value <= 0) return 0;
    int64 result = (int64)value * scale / 1000000;
    return result > 1048576 ? 1048576 : (int32)result;
}

/** @brief Read a simple SVG solid paint as RGB. */
uint32 cSVGImage::color(const cString& tag)
{
    uint at;
    if (!attribute(tag, "fill", at)) return 0x000000;
    if (at + 7 <= tag.length() && tag[at] == '#')
    {
        uint32 result = 0;
        for (uint i = 1; i <= 6; ++i)
        {
            character c = tag[at + i];
            uint32 digit = c >= '0' && c <= '9' ? c - '0' :
                c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16;
            if (digit > 15) return 0;
            result = (result << 4) | digit;
        }
        return result;
    }
    return 0;
}

bool cSVGImage::attribute(const cString& tag, const char* name, uint& value)
{
    uint length = cString(name).length();
    for (uint at = 1; at + length + 2 < tag.length(); ++at)
    {
        character before = tag[at - 1];
        if (before != ' ' && before != '\t' && before != '\r' && before != '\n') continue;
        uint i = 0;
        while (i < length && tag[at + i] == name[i]) ++i;
        if (i != length || tag[at + i] != '=') continue;
        character quote = tag[at + i + 1];
        if (quote != '\'' && quote != '\"') continue;
        value = at + i + 2;
        return true;
    }
    return false;
}

/** @brief Render a small SVG subset into a bounded Vision image. */
bool cSVGImage::decode(const cBuffer& data, cImage& output, uint32 budget)
{
    XSTL_TRY
    {
        if (!data.getSize() || data.getSize() > 512 * 1024 || budget < 1) return false;
        const uint8* bytes = data.getBuffer();
        for (uint i = 0; i < data.getSize(); ++i)
            if (!bytes[i] || bytes[i] > 126 || (bytes[i] < 32 && bytes[i] != '\t' && bytes[i] != '\r' && bytes[i] != '\n')) return false;
        // The buffer has no terminator, and cString reads up to one: copy it with a NUL (the bytes were checked
        // to hold none).
        cBuffer terminated(bytes, data.getSize());
        terminated.append((uint8)0);
        cString text((const char*)terminated.getBuffer());
        uint root = 0;
        for (;;)
        {
            while (root < text.length() && text[root] <= ' ') ++root;
            if (root >= text.length() || text.length() - root < 5) return false;
            if (text.mid(root, 5) == "<?xml")
            {
                uint end = text.find("?>", root + 5);
                if (end == text.length()) return false;
                root = end + 2;
            }
            else if (text.mid(root, 4) == "<!--")
            {
                uint end = text.find("-->", root + 4);
                if (end == text.length()) return false;
                root = end + 3;
            }
            else break;
        }
        if (text.mid(root, 4) != "<svg" || (text[root+4] > ' ' && text[root+4] != '>'))
            return false;
        uint close = text.find("</svg>", root + 4);
        if (close == text.length()) return false;
        for (uint i = close + 6; i < text.length(); ++i)
            if (text[i] > ' ') return false;
        uint rootEnd = text.find(">", root);
        if (rootEnd >= close || rootEnd - root > 2048) return false;
        cString rootTag = text.mid(root, rootEnd - root + 1);
        uint elements = 0;
        for (uint at = rootEnd + 1; (at = text.find("<", at)) < text.length(); ++at)
            if (at + 1 < text.length() && text[at + 1] != '/' && text[at + 1] != '!' && ++elements > 256) return false;
        int32 viewX = 0, viewY = 0, viewWidth = 0, viewHeight = 0;
        bool hasViewBox = viewBox(rootTag, viewX, viewY, viewWidth, viewHeight);
        uint viewBoxAt;
        if (attribute(rootTag, "viewBox", viewBoxAt) && !hasViewBox) return false;
        int32 requestedWidth = number(rootTag, "width", hasViewBox ? viewWidth : 300);
        int32 requestedHeight = number(rootTag, "height", hasViewBox ? viewHeight : 150);
        if (requestedWidth <= 0 || requestedHeight <= 0) return false;
        uint32 width = (uint32)requestedWidth, height = (uint32)requestedHeight;
        if (width > 2048 || height > 2048 || (uint64)width * height > budget || (uint64)width * height * (elements + 1) > 32000000) return false;
        uint32 scale = 1000000;
        uint32 offsetX = 0, offsetY = 0;
        if (hasViewBox)
        {
            uint32 sx = (uint32)((uint64)width * 1000000 / (uint32)viewWidth);
            uint32 sy = (uint32)((uint64)height * 1000000 / (uint32)viewHeight);
            scale = sx < sy ? sx : sy;
            if (!scale) return false;
            offsetX = (width - (uint32)((uint64)viewWidth * scale / 1000000)) / 2;
            offsetY = (height - (uint32)((uint64)viewHeight * scale / 1000000)) / 2;
        }
        cImage image;
        image.createNewImage(width, height, 32, 4, true);
        cRasterSurface surface;
        surface.attachImage(image);
        const cRasterBrush white = cRasterBrush::makeSolid(surface.pixelFromRGB(255, 255, 255));
        surface.fillRect(surface.getBounds(), white.color);
        uint pos = rootEnd + 1;
        while ((pos = text.find("<", pos)) < close)
        {
            if (text.mid(pos, 4) == "<!--")
            {
                uint stop = text.find("-->", pos + 4);
                if (stop >= close) return false;
                pos = stop + 3;
                continue;
            }
            uint end = text.find(">", pos);
            if (end >= close || end - pos > 2048) return false;
            cString tag = text.mid(pos, end - pos + 1);
            pos = end + 1;
            int32 x = number(tag, "x", 0), y = number(tag, "y", 0);
            int32 w = number(tag, "width", 0), h = number(tag, "height", 0);
            x = map(x, viewX, scale, offsetX); y = map(y, viewY, scale, offsetY);
            w = size(w, scale); h = size(h, scale);
            uint paint;
            if (attribute(tag, "fill", paint) && tag.mid(paint, 4) == "none") continue;
            uint32 rgb = color(tag);
            cRasterBrush brush = cRasterBrush::makeSolid(surface.pixelFromRGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255));
            cRasterShapeStyle style; style.brush = &brush;
            if (tag.left(5) == "<path" && tag.length() > 5 && tag[5] <= ' ')
            {
                uint begin, rule;
                if (!attribute(tag, "d", begin)) continue;
                uint stop = begin;
                while (stop < tag.length() && tag[stop] != tag[begin-1]) ++stop;
                if (stop == tag.length()) continue;
                bool even = attribute(tag, "fill-rule", rule) && tag.mid(rule, 7) == "evenodd";
                cSvgPath path;
                path.paint(tag.mid(begin, stop-begin), surface, style, viewX, viewY, scale,
                           offsetX, offsetY, even ? RASTER_ALTERNATE : RASTER_WINDING);
            }
            else if (tag.left(5) == "<rect" && tag[5] <= ' ' && w && h)
                rasterRectangle(surface, style, x, y, x + w, y + h);
            else if (tag.left(7) == "<circle" && tag[7] <= ' ')
            {
                int32 cx = map(number(tag, "cx", 0), viewX, scale, offsetX), cy = map(number(tag, "cy", 0), viewY, scale, offsetY);
                int32 r = size(number(tag, "r", 0), scale);
                if (r > 0) rasterEllipse(surface, style, cx - r, cy - r, cx + r + 1, cy + r + 1);
            }
            else if (tag.left(8) == "<ellipse" && tag[8] <= ' ')
            {
                int32 cx = map(number(tag, "cx", 0), viewX, scale, offsetX), cy = map(number(tag, "cy", 0), viewY, scale, offsetY);
                int32 rx = size(number(tag, "rx", 0), scale), ry = size(number(tag, "ry", 0), scale);
                if (rx > 0 && ry > 0) rasterEllipse(surface, style, cx - rx, cy - ry, cx + rx + 1, cy + ry + 1);
            }
        }
        output.createNewImage(width, height, 32, 4, false);
        output.imageBits = XSTL_MOVE_OR_COPY(image.imageBits);
        return true;
    }
    XSTL_CATCH_ALL
    {
        return false;
    }
}
