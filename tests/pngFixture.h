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

#ifndef VISION_TEST_PNG_FIXTURE_H
#define VISION_TEST_PNG_FIXTURE_H

#include "xStl/types.h"

static const uint8 pngFixture[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44,
    0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x99,
    0x81, 0xb6, 0x27, 0x00, 0x00, 0x00, 0x10, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8,
    0xcf, 0xc0, 0x00, 0x44, 0x0c, 0xff, 0x1b, 0x00, 0x11, 0x79, 0x03, 0x7e, 0xda, 0x0f, 0x18,
    0xc8, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

// Adam7, 2-bit indexed color and palette transparency.
static const uint8 interlacedPng[] = {
    137, 80,  78,  71, 13,  10,  26,  10,  0,   0,   0,   13,  73,  72,  68,  82,  0,   0,  0,   9,
    0,   0,   0,   9,  2,   3,   0,   0,   1,   234, 248, 222, 21,  0,   0,   0,   12,  80, 76,  84,
    69,  0,   0,   0,  80,  0,   0,   160, 0,   0,   240, 0,   0,   235, 99,  20,  222, 0,  0,   0,
    3,   116, 82,  78, 83,  0,   85,  170, 11,  185, 39,  57,  0,   0,   0,   59,  73,  68, 65,  84,
    120, 1,   1,   48, 0,   207, 255, 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,  160, 0,
    160, 0,   160, 0,  34,  0,   0,   34,  0,   0,   119, 0,   119, 0,   119, 0,   119, 0,  119, 0,
    177, 177, 128, 0,  177, 177, 128, 0,   177, 177, 128, 0,   177, 177, 128, 183, 121, 12, 0,   34,
    98,  78,  225, 0,  0,   0,   0,   73,  69,  78,  68,  174, 66,  96,  130};

#endif
