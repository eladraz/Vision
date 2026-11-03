#!/bin/sh
# Builds the Vision library. xStl must be built first (XSTL_PATH, default ../xStl).
# Set BUILD_TYPE=Release for a release build (default Debug).
cd "`dirname "$0"`" && \
cmake -S . -B build -DCMAKE_BUILD_TYPE=${BUILD_TYPE:-Debug} && \
cmake --build build -j `nproc 2>/dev/null || sysctl -n hw.ncpu`
