cmake_minimum_required (VERSION 3.16...3.31)
project (Vision)
set (Vision_VERSION_MAJOR 1)
set (Vision_VERSION_MINOR 0)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/out/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/out/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/out/bin)
# Multi-config generators (Visual Studio, Xcode) append the configuration name to
# the directories above. Keep the flat out/lib and out/bin layout for every
# configuration, so the tests find the library in one place.
foreach(_config ${CMAKE_CONFIGURATION_TYPES})
	string(TOUPPER ${_config} _config)
	set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${_config} ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY})
	set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${_config} ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
	set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${_config} ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
endforeach()

# Multi-config generators (Visual Studio) select the configuration at build time.
if(CMAKE_CONFIGURATION_TYPES)
	# Nothing to do
elseif(NOT CMAKE_BUILD_TYPE)
	message(WARNING "cmake was executed without specifying a build type, run cmake -DCMAKE_BUILD_TYPE=Release for release build")
	set(CMAKE_BUILD_TYPE Debug)
endif()

# Warnings and debug flags. MSVC does not understand the GCC/Clang switches.
if(MSVC)
	set(VISION_WARN_FLAGS "/W3")
	set(VISION_DEBUG_FLAGS "")
else()
	set(VISION_WARN_FLAGS "-Wall -Wno-write-strings")
	if(NOT WIN32)
		set(VISION_WARN_FLAGS "${VISION_WARN_FLAGS} -fPIC")
	endif()
	set(VISION_DEBUG_FLAGS "")
	if(CMAKE_BUILD_TYPE MATCHES Debug)
		set(VISION_DEBUG_FLAGS "-ggdb -DDEBUG")
	endif()
	if(CMAKE_BUILD_TYPE MATCHES RelWithDebInfo)
		set(VISION_DEBUG_FLAGS "-g")
	endif()
endif()

# VISION_FAST_MATH defines VISION_FAST_MATH=1 for the library. The tests project has its own
# option of the same name: both must be set to the same value (the tests refuse to run otherwise,
# see test_rasterFastMath.cpp). The approximations and their bounds are in
# Include/Vision/raster/internal/rasterFastMath.h.
option(VISION_FAST_MATH "Approximate blend and gradient arithmetic (default ON; OFF: exact, bit-identical output)" ON)
if(VISION_FAST_MATH)
	add_definitions(-DVISION_FAST_MATH=1)
endif()

# The exact build renders the same bits on every platform, so floating point results may not
# depend on the compiler fusing a*b+c (arm64) or keeping x87 precision (32 bit x86). The
# approximate build (VISION_FAST_MATH) lets the compiler contract a*b+c: its output is bounded,
# not bit identical. FMA instructions only reach x86 code through the run-time dispatch, since
# only the AVX2 kernels are compiled with -mavx2 and none with -mfma.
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
endif()
# Paths and shapes are the same in both builds: where an edge lies does not depend on a fused
# product. Only what colours pixels is approximated there. (For MSVC see rasterMath.h.)
if(NOT MSVC)
	set_source_files_properties(
		Source/Vision/raster/rasterMath.cpp
		Source/Vision/raster/rasterPath.cpp
		Source/Vision/raster/rasterPathStroke.cpp
		Source/Vision/raster/rasterRoundRect.cpp
		Source/Vision/raster/rasterBlur.cpp
		Source/Vision/raster/rasterRamp.cpp
		PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()
if(NOT MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 4 AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(i.86|x86|x86_64|AMD64)$")
	add_compile_options(-msse2 -mfpmath=sse)
endif()

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${VISION_WARN_FLAGS} ${VISION_DEBUG_FLAGS}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${VISION_WARN_FLAGS} ${VISION_DEBUG_FLAGS}")

# Locate xStl: -DXSTL_PATH=..., else the XSTL_PATH environment variable, else ../xStl.
if(NOT XSTL_PATH)
	if(NOT "$ENV{XSTL_PATH}" STREQUAL "")
		set(XSTL_PATH "$ENV{XSTL_PATH}")
	else()
		set(XSTL_PATH "${CMAKE_SOURCE_DIR}/../xStl")
	endif()
endif()
get_filename_component(XSTL_PATH "${XSTL_PATH}" ABSOLUTE)

option(XSTL_BUILD_FROM_SOURCE "Build xStl from XSTL_PATH when its prebuilt library is missing" OFF)
option(VISION_BUILD_SHARED "Also build the shared library Visioncm (not available on Windows)" ON)
option(VISION_SIMD "Build the SIMD row kernels of the raster engine (OFF: scalar kernels only)" ON)

list(APPEND VISION_LIB_FILES
	Source/Vision/ImageUtils.cpp
	Source/Vision/Layer.cpp
	Source/Vision/LayerFilter.cpp
	Source/Vision/LayerObject.cpp
	Source/Vision/filters/GaussianFilter.cpp
	Source/Vision/filters/MergeFilter.cpp
	Source/Vision/image/image.cpp
	Source/Vision/image/imageBmp.cpp
	Source/Vision/image/imageGif.cpp
	Source/Vision/raster/rasterDraw.cpp
	Source/Vision/raster/rasterRegion.cpp
	Source/Vision/raster/rasterShape.cpp
	Source/Vision/raster/rasterBrush.cpp
	Source/Vision/raster/rasterBlit.cpp
	Source/Vision/raster/rasterLine.cpp
	Source/Vision/raster/rasterStroke.cpp
	Source/Vision/raster/rasterSurface.cpp
	Source/Vision/raster/rasterCodecIco.cpp
	Source/Vision/raster/rasterCodecBmpWrite.cpp
	Source/Vision/raster/rasterCodecBmp.cpp
	Source/Vision/raster/rasterCodecRle.cpp
	Source/Vision/raster/rasterFill.cpp
	Source/Vision/raster/rasterComposite.cpp
	Source/Vision/raster/rasterGradient.cpp
	Source/Vision/raster/rasterKernels.cpp
	Source/Vision/raster/rasterKernelsNeonBlit.cpp
	Source/Vision/raster/rasterKernelsNeonMask.cpp
	Source/Vision/raster/rasterGlyph.cpp
	Source/Vision/raster/rasterTrapezoid.cpp
	Source/Vision/raster/rasterPolygon.cpp
	Source/Vision/raster/rasterCoverage.cpp
	Source/Vision/raster/rasterMath.cpp
	Source/Vision/raster/rasterPath.cpp
	Source/Vision/raster/rasterPathStroke.cpp
	Source/Vision/raster/rasterRoundRect.cpp
	Source/Vision/raster/rasterBlur.cpp
	Source/Vision/raster/rasterRamp.cpp
	Source/Vision/raster/rasterPalette.cpp
	Source/Vision/font/fontBitmap.cpp
	Source/Vision/font/fontLoader.cpp
	Source/Vision/font/fontPcf.cpp
	Source/Vision/inflate.cpp
	Source/Vision/font/fontInflate.cpp
	Source/Vision/font/fontInstance.cpp
	Source/Vision/font/fontBuiltin.cpp
	Source/Vision/font/fontCatalog.cpp
	Source/Vision/font/fontMatch.cpp
	Source/Vision/font/fontText.cpp
	Source/Vision/font/fontDrawText.cpp
)

# The x86 row kernels (SSE2, AVX2): only with VISION_SIMD ON and an x86 target. A universal
# macOS build counts as x86 only when every architecture of CMAKE_OSX_ARCHITECTURES is x86.
set(VISION_X86_SIMD OFF)
if(VISION_SIMD)
	if(CMAKE_OSX_ARCHITECTURES)
		set(VISION_TARGET_PROCESSORS "${CMAKE_OSX_ARCHITECTURES}")
	elseif(CMAKE_SYSTEM_PROCESSOR)
		set(VISION_TARGET_PROCESSORS "${CMAKE_SYSTEM_PROCESSOR}")
	else()
		set(VISION_TARGET_PROCESSORS "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
	endif()
	set(VISION_X86_SIMD ON)
	foreach(processor IN LISTS VISION_TARGET_PROCESSORS)
		if(NOT processor MATCHES "^(x86_64|AMD64|amd64|x64|X64|x86|X86|i[3-6]86)$")
			set(VISION_X86_SIMD OFF)
		endif()
	endforeach()
	if(NOT VISION_TARGET_PROCESSORS)
		set(VISION_X86_SIMD OFF)
	endif()
endif()

if(VISION_X86_SIMD)
	list(APPEND VISION_LIB_FILES
		Source/Vision/raster/rasterKernelsSse2.cpp
		Source/Vision/raster/rasterKernelsAvx2.cpp
	)
	add_definitions(-DVISION_HAVE_SSE2_KERNELS)
	add_definitions(-DVISION_HAVE_AVX2_KERNELS)
	# Baseline flags for SSE2 on x86-64; 32-bit x86 needs them spelled out. AVX2 is only in
	# this file: the table is chosen at run time from the CPU features.
	if(MSVC)
		if(CMAKE_SIZEOF_VOID_P EQUAL 4)
			set_source_files_properties(Source/Vision/raster/rasterKernelsSse2.cpp PROPERTIES COMPILE_OPTIONS "/arch:SSE2")
		endif()
		set_source_files_properties(Source/Vision/raster/rasterKernelsAvx2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
	else()
		if(CMAKE_SIZEOF_VOID_P EQUAL 4)
			set_source_files_properties(Source/Vision/raster/rasterKernelsSse2.cpp PROPERTIES COMPILE_OPTIONS "-msse2")
		endif()
		set_source_files_properties(Source/Vision/raster/rasterKernelsAvx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2")
	endif()
endif()

# Source/Vision/visionPrecompiled.cpp is not built: it only exists for the precompiled header.

if(UNIX)
	set(CMAKE_MACOSX_RPATH 1)
	add_definitions(-DLINUX)
endif()
if(WIN32)
	add_definitions(-DWIN32)
	add_definitions(-DUNICODE)
endif()

add_definitions(-DXSTL_UNICODE)
add_definitions(-D_UNICODE)
if(NOT VISION_SIMD)
	add_definitions(-DVISION_NO_SIMD)
endif()

# The arm64 NEON row kernels (rasterKernelsNeon.cpp) are built for arm64 targets only.
set(VISION_TARGET_ARM64 FALSE)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$" OR CMAKE_OSX_ARCHITECTURES MATCHES "arm64")
	set(VISION_TARGET_ARM64 TRUE)
endif()
if(VISION_SIMD AND VISION_TARGET_ARM64)
	list(APPEND VISION_LIB_FILES Source/Vision/raster/rasterKernelsNeon.cpp)
	add_definitions(-DVISION_HAVE_NEON_KERNELS)
endif()

include_directories(${XSTL_PATH}/Include)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/Include)

find_package(Threads)

# Link against the prebuilt xStl library (build xStl first, see build.sh).
find_library(VISION_XSTL_LIB xStlcm_static PATHS "${XSTL_PATH}/out/lib" NO_DEFAULT_PATH)
if(NOT VISION_XSTL_LIB)
	find_library(VISION_XSTL_LIB xStlcm PATHS "${XSTL_PATH}/out/lib" NO_DEFAULT_PATH)
endif()

if(VISION_XSTL_LIB)
	set(VISION_XSTL_DEP "${VISION_XSTL_LIB}")
elseif(XSTL_BUILD_FROM_SOURCE)
	# The xStl CMakeLists writes to ${XSTL_PATH}/out, the same place the prebuilt library is looked up.
	add_subdirectory(${XSTL_PATH} xstl)
	set(VISION_XSTL_DEP xStlcm_static)
else()
	message(FATAL_ERROR "xStl library not found in ${XSTL_PATH}/out/lib. Build xStl first "
		"(cmake -S ${XSTL_PATH} -B ${XSTL_PATH}/build && cmake --build ${XSTL_PATH}/build), "
		"or pass -DXSTL_PATH=<xStl root>, or -DXSTL_BUILD_FROM_SOURCE=ON.")
endif()

add_library(Visioncm_static STATIC ${VISION_LIB_FILES})
target_link_libraries(Visioncm_static PUBLIC ${VISION_XSTL_DEP} ${CMAKE_THREAD_LIBS_INIT})

if(VISION_BUILD_SHARED AND NOT WIN32)
	add_library(Visioncm SHARED ${VISION_LIB_FILES})
	target_link_libraries(Visioncm PUBLIC ${VISION_XSTL_DEP} ${CMAKE_THREAD_LIBS_INIT})
endif()

option(VISION_WEB_IMAGES "Build the native web image decoders" ON)
if(VISION_WEB_IMAGES)
    foreach(target Visioncm_static Visioncm)
        if(TARGET ${target})
            target_sources(${target} PRIVATE Source/Vision/image/webImage.cpp
                Source/Vision/image/imagePng.cpp
                Source/Vision/image/imageJpeg.cpp
                Source/Vision/image/imageWebP.cpp
                Source/Vision/image/imageIco.cpp
                Source/Vision/image/imageSvg.cpp
                Source/Vision/image/imageVP8.cpp)
        endif()
    endforeach()
endif()
