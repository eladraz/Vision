![maintained](http://img.shields.io/badge/status-maintained-brightgreen.png)
[![CI](https://github.com/eladraz/Vision/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/eladraz/Vision/actions/workflows/ci.yml)
[![coverity status](https://scan.coverity.com/projects/eladraz-vision/badge.svg)](https://scan.coverity.com/projects/eladraz-vision)

Vision
======
Vision is a small portable C++ image library built on [xStl](https://github.com/eladraz/xStl) (it uses xStl
instead of the C++ standard library):

* `cImage`: in-memory images of 1, 2, 4, 8 (palette), 16, 24 and 32 bits per pixel, top-down or bottom-up,
  with pixel access, iterators, `putPixel`/`getPixel` in RGBA and `resize`.
* `cBMPImage`: BMP reader and writer (uncompressed `BI_RGB`).
* `cGIFImage`: GIF87a/GIF89a reader (first frame, interlaced images supported).
* `cLayer`/`cLayerObject`: 8 bit channels, and `cImageUtilities` to split/build gray-scale and RGB images.
* Filters: `cMergeFilter` (alpha merge of two layers with masks) and `cGaussianFilter` (5x5 blur).

It is a portable image library built on xStl: `xStl <- Vision`.

How to Build
============
Vision and xStl are checked out side by side (or set `XSTL_PATH`). Build xStl first, then:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release     # writes out/lib/libVisioncm_static.a
cmake --build build -j

cmake -S tests -B tests/build                       # writes tests/out/bin/vision_tests
cmake --build tests/build -j
cd tests && ./out/bin/vision_tests                  # prints OK! and exits with 0 on success
```

`Trace: CHECK FAILED` lines printed by the tests are expected: some tests feed broken files on purpose.
On Windows open `Vision.sln` (it references `..\xStl\xStl.vcxproj`).

Example
=======
```cpp
#include "xStl/stream/fileStream.h"
#include "Vision/image/imageBmp.h"

cFileStream file(XSTL_STRING("picture.bmp"));
cBMPImage image;
image.loadBMP(file);

color pixel;
image.getPixel(10, 20, pixel);   // pixel.red, pixel.green, pixel.blue
image.resize(image.imageWidth / 2, image.imageHeight / 2);
```

Fast math
=========
`VISION_FAST_MATH` (CMake option, ON by default) lets the raster engine use approximate
arithmetic where it is much cheaper than the exact formula:

* Blending and compositing: the product of two 8-bit values is `(a * b + 255) >> 8`, not the
  exact rounded quotient.
* Gradients: the colour of a gradient is interpolated with approximate arithmetic, and the
  angle of a conical gradient uses an arc tangent series of eight terms.

With the option on, the compiler may also fuse multiply-add operations.

The bounds are the constants of `Include/Vision/raster/internal/rasterFastMath.h`:

| Approximation | Bound (per channel, levels of 255) |
|---------------|------------------------------------|
| Product of two 8-bit values | `RASTER_FAST_MUL_MAX_ERROR` = 1 |
| Gradient colour (stops at least `RASTER_FAST_GRADIENT_MIN_SPAN` = 128 apart) | `RASTER_FAST_GRADIENT_MAX_LEVELS` = 2 |
| Gradient parameter | `RASTER_FAST_ATAN_MAX_ERROR_T` = 0.0002 (16.16 units) |
| Porter-Duff composite | `RASTER_FAST_COMPOSITE_MAX_ERROR` = 4 |

The bounds are upper limits. Measured with the benchmark in `tests/bench_raster.cpp` (53 fixed
scenes), 21 scenes differ from the exact build on x86-64 and arm64 alike, by at most 2 levels
per channel: the Porter-Duff composites (OVER, IN, OUT, ATOP, XOR and their reverse forms,
SATURATE, over a solid, image or masked source), the gradients, the trapezoid composite and the
A8 glyphs. In those scenes about 35% to 95% of the pixels differ, most of them by one level.
On arm64 seven blend modes (colour dodge, colour burn, soft light, hue, saturation, colour and
luminosity) also differ, by one level in fewer than 0.01% of the pixels, because of fused
multiply-add. The other scenes are bit-identical.

Consumers that need pixel-exact output must build the library and the tests with
`VISION_FAST_MATH` OFF. The exact build gives the same bits on x86-64 and arm64 (checked with
the benchmark checksums):

```sh
cmake -S . -B build -DVISION_FAST_MATH=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cmake -S tests -B tests/build -DVISION_FAST_MATH=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build tests/build -j
```

With the Visual Studio solution, pass `/p:VisionFastMath=false` to msbuild.

The tests project has its own `VISION_FAST_MATH` option, which must have the same value as the
library's: `test_rasterFastMath` fails when the two disagree.

License
=======
BSD 3-clause, see [LICENSE](LICENSE).

### Native web image decoders

Both CMake builds enable `VISION_WEB_IMAGES` by default. Set it to OFF in
both to omit the web decoders. The decoders
and fixtures use the sibling xStl library for DEFLATE and Huffman decoding.

`cSVGImage` accepts a finite input stream or a complete buffer. The shared
`cWebImage::decode` entry point also recognizes standalone SVG. The static
reader paints solid rectangles, ellipses, circles and straight-line paths
over white using Vision's rasterizer. It accepts ASCII markup up to 512 KiB,
256 elements and 2048 pixels per side, subject to the caller's pixel limit.
It does not execute scripts, fetch external resources or implement SVG text,
strokes, curves or animation.

```sh
cmake -S . -B build -DVISION_WEB_IMAGES=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cmake -S tests -B tests/build -DVISION_WEB_IMAGES=ON -DCMAKE_BUILD_TYPE=Release
cmake --build tests/build -j
ctest --test-dir tests/build --output-on-failure
```

Include `Vision/image/webImage.h` and call
`cWebImage::decode(encoded, output, maxPixels)`. The method returns false
for unsupported formats and invalid or oversized inputs. It returns top-down
32-bit BGRA with transparency composited over white. It accepts up to 16 MiB
of input, 16384 pixels per side and the smaller of 16 million pixels or the
supplied budget.

For straight alpha, use the codec's static `decode` method directly. The
following classes also accept a finite `basicInput&` through EOF. A timeout,
unsupported format or decoding error throws from the stream constructor.

* `cPNGImage` reads grayscale, indexed, RGB and alpha channels including
  Adam7 passes and transparency chunks.
* `cJPEGImage` reads 8-bit baseline interleaved and progressive grayscale or
  YCbCr scans. CMYK, direct RGB and arithmetic-coded scans are unsupported.
* `cWebPImage` reads static lossy VP8 and lossless VP8L, including VP8X
  containers and raw or compressed alpha. VP8L permits up to 256 entropy
  groups here. Animated WebP is unsupported. See the [WebP container
  specification](https://developers.google.com/speed/webp/docs/riff_container)
  and [VP8 bitstream specification](https://www.rfc-editor.org/rfc/rfc6386).
* `cGIFImage::decode` reads the first frame, including interlacing, local
  palettes and transparency. The indexed GIF stream API remains available.

### Third-party code

Parts of the compositing code follow pixman 0.40 (MIT licence). See the notices in
`Source/Vision/raster/rasterComposite.cpp` and `Source/Vision/raster/rasterTrapezoid.cpp`.
