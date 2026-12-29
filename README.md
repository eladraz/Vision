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

License
=======
BSD 3-clause, see [LICENSE](LICENSE).

### Native web image decoders

Both CMake builds enable `VISION_WEB_IMAGES` by default. Set it to OFF in
both to omit the web decoders. The decoders
and fixtures are self-contained. PNG and compressed fonts share Vision's
DEFLATE implementation.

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
