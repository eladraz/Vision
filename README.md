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

It is the image library of the [GWS](https://github.com/eladraz/GWS) GUI toolkit: `xStl <- Vision <- GWS`.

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
