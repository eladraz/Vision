# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Overview

Vision is a portable C++ image library (2002-2007, modernized in 2026) on top of xStl (`../xStl`). It follows
xStl's conventions (read `../xStl/CLAUDE.md`): no C++ standard library or libc, `c` class prefix, camelCase,
`XSTL_TRY`/`XSTL_THROW`, `CHECK`/`ASSERT`, LF line endings, BSD license block plus an
`Author: Elad Raz <e@eladraz.com>` description block in every file, and every `.cpp` includes
`Vision/visionPrecompiled.h` first. Vision depends only on xStl; GWS (`../GWS`) depends on Vision.

## Build

When a source file is added or removed, update `CMakeLists.txt` (`VISION_LIB_FILES`), `Vision.vcxproj` and
`Vision.vcxproj.filters`; for tests `tests/CMakeLists.txt` and `tests/VisionTests.vcxproj`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build -j      # out/lib/libVisioncm_static.a
cmake -S tests -B tests/build && cmake --build tests/build -j
cd tests && ./out/bin/vision_tests
```

The tests are a separate CMake project linking the prebuilt `out/lib`, so rebuild the library first. They open
their pictures from `tests/data/` relative to the `tests/` directory. Pass/fail is the final `OK!` line plus the
exit code; `Trace: CHECK FAILED` lines come from negative tests.

Include paths must match the on-disk case exactly (`Vision/image/...`, not `Vision/Image/...`): Linux is case
sensitive. Linux GCC needs an xStl with the `data/list.h` begin()/end() fix.

## Architecture

- `image/imageSpec.h`: `pixelFormat` (packed pixel), `channelFormat`, `color` (blue, green, red, alpha) and
  `GwsImageSpec`, the image description (`imageWidth`, `imageHeight`, `imageBitsPerPixel`, `imageBytePerLine`,
  `imageDirection` (true = bottom-up rows, as in BMP), `imagePalette`, `imageBits`).
- `image/image.h`: `cImage` (pixel access for every depth, iterators that always walk top-down, `resize`).
  `imageBmp.h`/`imageGif.h`: `cBMPImage`, `cGIFImage` (stream based, `basicInput`/`basicOutput`).
- `Layer.h`/`LayerObject.h`: an 8 bit channel and its reference-counted handle. `LayerFilter.h`: the
  `cUniFilter`/`cDualFilter` bases, implemented by `filters/MergeFilter` and `filters/GaussianFilter`.
- `ImageUtils.h`: conversions between images and layers, and `convertImage` to 24/32 bpp.
- `docs/dither.txt`: removed dithering code from 2003, kept for reference.
