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

#ifndef VISION_INTERNAL_SVG_PATH_H
#define VISION_INTERNAL_SVG_PATH_H

/**
 * @file svgPath.h
 * @brief Parse bounded straight-line contours in SVG user coordinates.
 * @author Elad Raz
 */

#include "xStl/data/string.h"
#include "Vision/raster/rasterShape.h"

/** @brief Accumulate one bounded SVG path before committing its fill to Vision. */
class cSvgPath
{
public:
    /** @brief Parse linear commands and paint only a complete sequence of contours. */
    void paint(const cString& data, cRasterSurface& surface, const cRasterShapeStyle& style,
               int32 viewX, int32 viewY, uint32 scale, uint32 dx, uint32 dy, RasterPolyFillMode rule)
    {
        uint pos = 0;
        int32 x = 0, y = 0, startX = 0, startY = 0;
        character op = 0;
        while (pos < data.length())
        {
            skip(data, pos);
            if (pos == data.length()) break;
            character c = data[pos];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
            {
                op = c;
                ++pos;
            }
            if (op == 'z' || op == 'Z')
            {
                if (!m_contours || m_counts[m_contours-1] < 3) return;
                x = startX;
                y = startY;
                op = 0;
                continue;
            }
            bool relative = op >= 'a' && op <= 'z';
            character command = relative ? op - 'a' + 'A' : op;
            if (command == 'M')
            {
                if (m_contours == 32 || (m_contours && m_counts[m_contours-1] < 3)) return;
                m_counts[m_contours++] = 0;
            }
            else if (!m_contours || (command != 'L' && command != 'H' && command != 'V')) return;
            if (command != 'V' && !coordinate(data, pos, relative, x)) return;
            if (command != 'H' && !coordinate(data, pos, relative, y)) return;
            if (command == 'M')
            {
                startX = x;
                startY = y;
                op = relative ? 'l' : 'L';
            }
            if (m_used == 256) return;
            int64 px = ((int64)x - (int64)viewX * 1000) * scale / 1000000000 + dx;
            int64 py = ((int64)y - (int64)viewY * 1000) * scale / 1000000000 + dy;
            if (px < -8192 || px > 8192 || py < -8192 || py > 8192) return;
            m_points[m_used++] = cRasterPoint((int32)px, (int32)py);
            ++m_counts[m_contours-1];
        }
        if (m_contours && m_counts[m_contours-1] >= 3)
            rasterPolyPolygon(surface, style, m_points, m_counts, m_contours, rule);
    }

private:
    /** @brief Advance over whitespace and coordinate separators. */
    static void skip(const cString& data, uint& pos)
    {
        while (pos < data.length() && (data[pos] <= ' ' || data[pos] == ',')) ++pos;
    }

    /** @brief Accumulate a signed decimal coordinate in thousandths of a user unit. */
    static bool coordinate(const cString& data, uint& pos, bool relative, int32& result)
    {
        skip(data, pos);
        if (pos == data.length()) return false;
        bool negative = data[pos] == '-';
        if (negative || data[pos] == '+') ++pos;
        int64 value = 0;
        int place = 1000;
        bool digit = false;
        while (pos < data.length())
        {
            character c = data[pos];
            if (c == '.' && place == 1000) place = 100;
            else if (c >= '0' && c <= '9')
            {
                digit = true;
                if (place == 1000) value *= 10;
                value += (c - '0') * place;
                if (value > 1000000000) return false;
                if (place < 1000) place /= 10;
            }
            else break;
            ++pos;
        }
        value = (relative ? result : 0) + (negative ? -value : value);
        if (!digit || value < -1000000000 || value > 1000000000) return false;
        result = (int32)value;
        return true;
    }

    cRasterPoint m_points[256]; ///< Vertices shared by all contours.
    uint32 m_counts[32]; ///< Number of vertices in each contour.
    uint m_used = 0; ///< Number of transformed vertices.
    uint m_contours = 0; ///< Number of moves starting a contour.
};

#endif // VISION_INTERNAL_SVG_PATH_H
