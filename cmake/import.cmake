# Optional, portable developer-local dependency hints.
# Never pin the build to one machine's absolute paths: the checked-in source
# archive may be moved or extracted to a different workstation/OS.
set(_IRRCRY_LOCAL_THIRD_PARTY "${CMAKE_CURRENT_LIST_DIR}/../third_party")

if(EXISTS "${_IRRCRY_LOCAL_THIRD_PARTY}/irrlicht-1.8.5")
    set(IRRLICHT_ROOT "${_IRRCRY_LOCAL_THIRD_PARTY}/irrlicht-1.8.5")
endif()

# Use vendored dependency paths only when the expected files really exist.
# Otherwise the normal find_package()/pkg-config discovery in CMakeLists.txt
# is allowed to find a system or SDK installation.
if(EXISTS "${_IRRCRY_LOCAL_THIRD_PARTY}/lz4/lib/lz4.h")
    set(IRRCRY_LZ4_INCLUDE_DIR "${_IRRCRY_LOCAL_THIRD_PARTY}/lz4/lib")
    if(WIN32 AND EXISTS "${_IRRCRY_LOCAL_THIRD_PARTY}/lz4/build_msvc/lz4.lib")
        set(IRRCRY_LZ4_LIBRARY "${_IRRCRY_LOCAL_THIRD_PARTY}/lz4/build_msvc/lz4.lib")
    endif()
    set(IRRCRY_LEVEL_LZ4_INCLUDE_DIR "${IRRCRY_LZ4_INCLUDE_DIR}")
    if(IRRCRY_LZ4_LIBRARY)
        set(IRRCRY_LEVEL_LZ4_LIBRARY "${IRRCRY_LZ4_LIBRARY}")
    endif()
endif()

if(EXISTS "${_IRRCRY_LOCAL_THIRD_PARTY}/zstd/include/zstd.h")
    set(IRRCRY_ZSTD_INCLUDE_DIR "${_IRRCRY_LOCAL_THIRD_PARTY}/zstd/include")
    set(IRRCRY_LEVEL_ZSTD_INCLUDE_DIR "${IRRCRY_ZSTD_INCLUDE_DIR}")
    if(WIN32 AND EXISTS "${_IRRCRY_LOCAL_THIRD_PARTY}/zstd/dll/zstd.lib")
        set(IRRCRY_ZSTD_LIBRARY "${_IRRCRY_LOCAL_THIRD_PARTY}/zstd/dll/zstd.lib")
        set(IRRCRY_LEVEL_ZSTD_LIBRARY "${IRRCRY_ZSTD_LIBRARY}")
    endif()
endif()

if(EXISTS "${_IRRCRY_LOCAL_THIRD_PARTY}/lua/lua.h")
    set(LUA_INCLUDE_DIR "${_IRRCRY_LOCAL_THIRD_PARTY}/lua")
    if(WIN32 AND EXISTS "${_IRRCRY_LOCAL_THIRD_PARTY}/lua/lua.lib")
        set(LUA_LIBRARY "${_IRRCRY_LOCAL_THIRD_PARTY}/lua/lua.lib")
    endif()
endif()

if(WIN32 AND EXISTS "${_IRRCRY_LOCAL_THIRD_PARTY}/zlib/zlib.h")
    set(ZLIB_INCLUDE_DIR "${_IRRCRY_LOCAL_THIRD_PARTY}/zlib")
    if(EXISTS "${_IRRCRY_LOCAL_THIRD_PARTY}/zlib/libz.lib")
        set(ZLIB_LIBRARY_DEBUG "${_IRRCRY_LOCAL_THIRD_PARTY}/zlib/libz.lib")
        set(ZLIB_LIBRARY_RELEASE "${_IRRCRY_LOCAL_THIRD_PARTY}/zlib/libz.lib")
    endif()
endif()

# Honour a local Qt SDK only if it exists. Otherwise let the caller's
# CMAKE_PREFIX_PATH / Qt6_DIR environment select the installed Qt version.
if(WIN32 AND EXISTS "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6/Qt6Config.cmake")
    set(Qt6_DIR "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6")
endif()

if(WIN32 AND EXISTS "C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v10.1/bin/nvcc.exe")
	set(CMAKE_CUDA_COMPILER "C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v10.1/bin/nvcc.exe")
	set(CUDA_PATH_V10_1 "C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v10.1")
endif()

unset(_IRRCRY_LOCAL_THIRD_PARTY)
