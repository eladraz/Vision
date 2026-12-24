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


#ifndef __TBA_STL_VISION_PRECOMPILED_H
#define __TBA_STL_VISION_PRECOMPILED_H

/*
 * visionPrecompiled.h
 *
 * The precompiled header of the Vision library. It includes the xStl
 * precompiled header and all the Vision headers, so implementation files can
 * include it first.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/xStlPrecompiled.h"
#include "xStl/except/exception.h"
#include "xStl/except/trace.h"
#include "xStl/data/endian.h"
#include "xStl/os/os.h"
#include "xStl/stream/basicIO.h"

#include "Vision/Layer.h"
#include "Vision/LayerObject.h"
#include "Vision/LayerFilter.h"
#include "Vision/ImageUtils.h"
#include "Vision/filters/GaussianFilter.h"
#include "Vision/filters/MergeFilter.h"
#include "Vision/image/imageSpec.h"
#include "Vision/image/image.h"
#include "Vision/image/imageBmp.h"
#include "Vision/image/imageGif.h"
#include "Vision/raster/rasterTypes.h"
#include "Vision/raster/rasterSurface.h"

#endif // __TBA_STL_VISION_PRECOMPILED_H
