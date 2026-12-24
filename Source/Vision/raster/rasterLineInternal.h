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
 * rasterLineInternal.h
 *
 * Internal interface between rasterLine.cpp (cosmetic and styled lines, the
 * entry points) and rasterStroke.cpp (wide geometric pens). Not part of the
 * public API: see Include/Vision/raster/rasterLine.h.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#ifndef __TBA_STL_VISION_RASTER_RASTERLINEINTERNAL_H
#define __TBA_STL_VISION_RASTER_RASTERLINEINTERNAL_H

#include "xStl/types.h"
#include "Vision/raster/rasterLine.h"

/*
 * Stroke a polyline with a wide geometric pen: 'start' is the first point,
 * 'points' the 'count' following points (count may be 0). The stroke is
 * rasterised into a coverage mask (every pixel gets ROP2 once) and then drawn
 * through setPixel(). Nothing is drawn outside the clip bounds of 'dst'.
 */
void rasterLineStrokeWide(cRasterSurface& dst, const cRasterPen& pen,
                          const cRasterPoint& start,
                          const cRasterPoint* points, uint32 count,
                          uint32 rop2);

#endif // __TBA_STL_VISION_RASTER_RASTERLINEINTERNAL_H
