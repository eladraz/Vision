cmake_minimum_required (VERSION 3.16...3.31)
project (vision_tests)
set (vision_tests_VERSION_MAJOR 1)
set (vision_tests_VERSION_MINOR 0)

# The unit tests are a separate CMake project, like the xStl tests.
# Build Vision first (the root CMakeLists.txt), then run this project.
# The sample pictures are read from data/, so the test binary runs with this
# directory as its working directory (ctest does that).

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/out/bin)

if(CMAKE_CONFIGURATION_TYPES)
    # Nothing to do
elseif(NOT CMAKE_BUILD_TYPE)
    message(WARNING "cmake was executed without specifying a build type, run cmake -DCMAKE_BUILD_TYPE=Release for release build")
    set(CMAKE_BUILD_TYPE Debug)
endif()

if(MSVC)
    set(VISION_TESTS_WARN_FLAGS "/W3")
    set(VISION_TESTS_DEBUG_FLAGS "")
else()
    set(VISION_TESTS_WARN_FLAGS "-Wall -Wno-write-strings")
    set(VISION_TESTS_DEBUG_FLAGS "")
    if(CMAKE_BUILD_TYPE MATCHES Debug)
        set(VISION_TESTS_DEBUG_FLAGS "-ggdb -DDEBUG")
    endif()
    if(CMAKE_BUILD_TYPE MATCHES RelWithDebInfo)
        set(VISION_TESTS_DEBUG_FLAGS "-g")
    endif()
endif()

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${VISION_TESTS_WARN_FLAGS} ${VISION_TESTS_DEBUG_FLAGS}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${VISION_TESTS_WARN_FLAGS} ${VISION_TESTS_DEBUG_FLAGS}")

# VISION_PATH: -DVISION_PATH=..., else the VISION_PATH environment variable, else the Vision root (..).
if(NOT VISION_PATH)
    if(NOT "$ENV{VISION_PATH}" STREQUAL "")
        set(VISION_PATH "$ENV{VISION_PATH}")
    else()
        set(VISION_PATH "${CMAKE_SOURCE_DIR}/..")
    endif()
endif()
get_filename_component(VISION_PATH "${VISION_PATH}" ABSOLUTE)

# XSTL_PATH: -DXSTL_PATH=..., else the XSTL_PATH environment variable, else ../xStl next to Vision.
if(NOT XSTL_PATH)
    if(NOT "$ENV{XSTL_PATH}" STREQUAL "")
        set(XSTL_PATH "$ENV{XSTL_PATH}")
    else()
        set(XSTL_PATH "${VISION_PATH}/../xStl")
    endif()
endif()
get_filename_component(XSTL_PATH "${XSTL_PATH}" ABSOLUTE)

add_definitions(-DXSTL_UNICODE)
add_definitions(-D_UNICODE)
option(VISION_SIMD "Test the SIMD row kernels (OFF must match the library option)" ON)
if(NOT VISION_SIMD)
    add_definitions(-DVISION_NO_SIMD)
endif()
# VISION_FAST_MATH must equal the library's option: the library reports its setting through
# rasterFastMathEnabled(), and test_rasterFastMath.cpp fails when the two builds disagree.
option(VISION_FAST_MATH "Test the approximate arithmetic (default ON; must match the library option)" ON)
if(VISION_FAST_MATH)
    add_definitions(-DVISION_FAST_MATH=1)
endif()
# The tests compile the inline code of the library headers (rasterCompositePixel and the
# other pixel helpers), so they use the library's floating point model (see CMakeLists.txt).
# MSVC keeps /fp:precise in both modes: /fp:fast also reorders sums, which the exact early
# exits of the gradient code rely on. The approximate build adds contraction only.
if(MSVC)
    add_compile_options(/fp:precise)
    if(VISION_FAST_MATH AND NOT MSVC_VERSION LESS 1930)
        add_compile_options(/fp:contract)
    endif()
elseif(VISION_FAST_MATH)
    add_compile_options(-ffp-contract=fast)
else()
    add_compile_options(-ffp-contract=off)
    if(CMAKE_SIZEOF_VOID_P EQUAL 4 AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(i.86|x86|x86_64|AMD64)$")
        add_compile_options(-msse2 -mfpmath=sse)
    endif()
endif()
if(UNIX)
    add_definitions(-DLINUX)
endif()
if(WIN32)
    add_definitions(-DWIN32)
    add_definitions(-DUNICODE)
endif()

include_directories(${VISION_PATH}/Include)
include_directories(${XSTL_PATH}/Include)

find_package(Threads)

# Vision is linked before xStl: the static link order is Vision, then xStl.
find_library(VISION_LIB Visioncm_static PATHS "${VISION_PATH}/out/lib" NO_DEFAULT_PATH)
if(NOT VISION_LIB)
    message(FATAL_ERROR "Visioncm_static not found in ${VISION_PATH}/out/lib. Build Vision first "
        "(cmake -S ${VISION_PATH} -B ${VISION_PATH}/build && cmake --build ${VISION_PATH}/build), "
        "or pass -DVISION_PATH=<Vision root>.")
endif()

find_library(XSTL_LIB xStlcm_static PATHS "${XSTL_PATH}/out/lib" NO_DEFAULT_PATH)
if(NOT XSTL_LIB)
    message(FATAL_ERROR "xStlcm_static not found in ${XSTL_PATH}/out/lib. Build xStl first, or pass -DXSTL_PATH=<xStl root>.")
endif()

enable_testing()

add_executable(vision_tests
    tests.cpp
    test_bmp.cpp
    test_filters.cpp
    test_fontApi.cpp
    test_gif.cpp
    test_image.cpp
    test_imageUtils.cpp
    test_layer.cpp
    test_pixelDepths.cpp
    test_rasterApi.cpp
    test_rasterSurface.cpp
    test_rasterOps.cpp
    test_rasterRegion.cpp
    test_rasterShape.cpp
    test_rasterBlit.cpp
    test_rasterBlitFast.cpp
    test_rasterBlendFast.cpp
    test_rasterGlyphFast.cpp
    test_rasterLine.cpp
    test_rasterCodec.cpp
    test_rasterFill.cpp
    test_rasterFillDiff.cpp
    test_rasterComposite.cpp
    test_rasterPinned.cpp
    test_rasterKernels.cpp
    test_rasterFastMath.cpp
    test_rasterGradient.cpp
    test_rasterGlyph.cpp
    test_rasterTransform.cpp
    test_rasterTrapezoid.cpp
    test_rasterTrapezoidDiff.cpp
    test_rasterPolygon.cpp
    test_rasterCoverage.cpp
    test_rasterMath.cpp
    test_rasterPath.cpp
    test_rasterPathStroke.cpp
    test_rasterRoundRect.cpp
    test_rasterBlur.cpp
    test_rasterRamp.cpp
    test_rasterPalette.cpp
    test_fontBitmap.cpp
    test_fontLoader.cpp
    test_fontInstance.cpp
    test_fontCatalog.cpp
    test_fontText.cpp
    test_fontReal.cpp)
target_link_libraries(vision_tests ${VISION_LIB} ${XSTL_LIB} ${CMAKE_THREAD_LIBS_INIT})

# The tests read data/... relative to this directory.
add_test(NAME vision_tests
    COMMAND vision_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(vision_tests PROPERTIES TIMEOUT 300)

option(VISION_WEB_IMAGES "Test the native web image decoders" ON)
if(VISION_WEB_IMAGES)
    target_sources(vision_tests PRIVATE test_webImage.cpp)
endif()

# The raster benchmark is not part of the default build or the test run:
# cmake --build tests/build --target vision_bench, then ./out/bin/vision_bench.
add_executable(vision_bench EXCLUDE_FROM_ALL bench_raster.cpp)
target_link_libraries(vision_bench ${VISION_LIB} ${XSTL_LIB} ${CMAKE_THREAD_LIBS_INIT})
