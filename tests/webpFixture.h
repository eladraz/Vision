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

#ifndef VISION_TEST_WEBP_FIXTURE_H
#define VISION_TEST_WEBP_FIXTURE_H

#include "xStl/types.h"

static const uint8 webpFixture[] = {0x52, 0x49, 0x46, 0x46, 0x1a, 0x00, 0x00, 0x00, 0x57,
                                    0x45, 0x42, 0x50, 0x56, 0x50, 0x38, 0x4c, 0x0d, 0x00,
                                    0x00, 0x00, 0x2f, 0x00, 0x40, 0x00, 0x10, 0x88, 0xf9,
                                    0x9f, 0xff, 0x03, 0xfe, 0x47, 0x05, 0x00};

static const uint8 rawAlpha[] = {
    82,  73,  70,  70,  170, 1,   0,   0,   87,  69,  66,  80,  86,  80,  56,  88,  10,  0,   0,   0,
    16,  0,   0,   0,   16,  0,   0,   18,  0,   0,   65,  76,  80,  72,  68,  1,   0,   0,   0,   0,
    13,  26,  39,  52,  65,  78,  91,  104, 117, 130, 143, 156, 169, 182, 195, 208, 7,   20,  33,  46,
    59,  72,  85,  98,  111, 124, 137, 150, 163, 176, 189, 202, 215, 14,  27,  40,  53,  66,  79,  92,
    105, 118, 131, 144, 157, 170, 183, 196, 209, 222, 21,  34,  47,  60,  73,  86,  99,  112, 125, 138,
    151, 164, 177, 190, 203, 216, 229, 28,  41,  54,  67,  80,  93,  106, 119, 132, 145, 158, 171, 184,
    197, 210, 223, 236, 35,  48,  61,  74,  87,  100, 113, 126, 139, 152, 165, 178, 191, 204, 217, 230,
    243, 42,  55,  68,  81,  94,  107, 120, 133, 146, 159, 172, 185, 198, 211, 224, 237, 250, 49,  62,
    75,  88,  101, 114, 127, 140, 153, 166, 179, 192, 205, 218, 231, 244, 1,   56,  69,  82,  95,  108,
    121, 134, 147, 160, 173, 186, 199, 212, 225, 238, 251, 8,   63,  76,  89,  102, 115, 128, 141, 154,
    167, 180, 193, 206, 219, 232, 245, 2,   15,  70,  83,  96,  109, 122, 135, 148, 161, 174, 187, 200,
    213, 226, 239, 252, 9,   22,  77,  90,  103, 116, 129, 142, 155, 168, 181, 194, 207, 220, 233, 246,
    3,   16,  29,  84,  97,  110, 123, 136, 149, 162, 175, 188, 201, 214, 227, 240, 253, 10,  23,  36,
    91,  104, 117, 130, 143, 156, 169, 182, 195, 208, 221, 234, 247, 4,   17,  30,  43,  98,  111, 124,
    137, 150, 163, 176, 189, 202, 215, 228, 241, 254, 11,  24,  37,  50,  105, 118, 131, 144, 157, 170,
    183, 196, 209, 222, 235, 248, 5,   18,  31,  44,  57,  112, 125, 138, 151, 164, 177, 190, 203, 216,
    229, 242, 255, 12,  25,  38,  51,  64,  119, 132, 145, 158, 171, 184, 197, 210, 223, 236, 249, 6,
    19,  32,  45,  58,  71,  126, 139, 152, 165, 178, 191, 204, 217, 230, 243, 0,   13,  26,  39,  52,
    65,  78,  86,  80,  56,  32,  64,  0,   0,   0,   80,  3,   0,   157, 1,   42,  17,  0,   19,  0,
    62,  145, 66,  156, 74,  37,  163, 162, 161, 168, 8,   0,   176, 18,  9,   101, 0,   198, 170, 128,
    0,   64,  81,  28,  0,   0,   254, 238, 166, 63,  254, 197, 156, 182, 5,   227, 255, 251, 156, 15,
    251, 156, 15,  251, 156, 15,  227, 108, 164, 39,  103, 10,  0,   0};

static const uint8 compressedAlpha[] = {
    82,  73,  70,  70,  126, 0,   0,   0,   87,  69,  66,  80,  86,  80,  56, 88,  10,  0,   0,   0,
    16,  0,   0,   0,   16,  0,   0,   18,  0,   0,   65,  76,  80,  72,  23, 0,   0,   0,   1,   185,
    10,  68,  244, 63,  64,  164, 109, 51,  54,  52,  255, 146, 79,  15,  35, 38,  32,  153, 169, 195,
    0,   0,   86,  80,  56,  32,  64,  0,   0,   0,   80,  3,   0,   157, 1,  42,  17,  0,   19,  0,
    62,  145, 66,  156, 74,  37,  163, 162, 161, 168, 8,   0,   176, 18,  9,  101, 0,   198, 170, 128,
    0,   64,  81,  28,  0,   0,   254, 238, 166, 63,  254, 197, 156, 182, 5,  227, 255, 251, 156, 15,
    251, 156, 15,  251, 156, 15,  227, 108, 164, 39,  103, 10,  0,   0};


// A 17 x 19 gradient crossing macroblock boundaries.
static const uint8 vp8Fixture[] = {
    82, 73, 70, 70, 98, 0, 0, 0, 87, 69, 66, 80,
    86, 80, 56, 32, 86, 0, 0, 0, 208, 4, 0, 157,
    1, 42, 17, 0, 19, 0, 62, 145, 58, 153, 72, 37,
    163, 34, 161, 40, 13, 80, 176, 18, 9, 101, 0, 118,
    0, 0, 103, 127, 231, 249, 225, 75, 80, 14, 223, 91,
    185, 155, 165, 42, 228, 26, 0, 0, 254, 246, 223, 109,
    23, 114, 233, 244, 84, 184, 28, 127, 248, 182, 41, 13,
    204, 255, 195, 106, 172, 222, 50, 27, 32, 253, 194, 91,
    48, 111, 239, 44, 214, 202, 119, 213, 128, 0,
};

#endif
