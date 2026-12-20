# macOS build-toolchain selector. A real macOS SDK and Apple Clang are required.
# For a Windows Visual Studio workstation, use a remote macOS host (SSH/CMake server)
# and run this toolchain on that host; cross-building with an Apple SDK copied to Windows
# is intentionally not assumed or automated by the project.
set(CMAKE_SYSTEM_NAME Darwin)
set(CMAKE_SYSTEM_PROCESSOR x86_64 CACHE STRING "macOS target architecture")

set(IRRCRY_MACOS_SYSROOT "" CACHE PATH "Path to macOS SDK (normally selected by xcrun on macOS)")
set(IRRCRY_MACOS_ARCH "x86_64" CACHE STRING "macOS target architecture: x86_64 or arm64")
set_property(CACHE IRRCRY_MACOS_ARCH PROPERTY STRINGS x86_64 arm64)

if(NOT IRRCRY_MACOS_ARCH MATCHES "^(x86_64|arm64)$")
    message(FATAL_ERROR "IRRCRY_MACOS_ARCH must be x86_64 or arm64")
endif()
set(CMAKE_OSX_ARCHITECTURES "${IRRCRY_MACOS_ARCH}" CACHE STRING "macOS architectures" FORCE)
if(IRRCRY_MACOS_SYSROOT)
    if(NOT IS_DIRECTORY "${IRRCRY_MACOS_SYSROOT}")
        message(FATAL_ERROR "IRRCRY_MACOS_SYSROOT does not exist: ${IRRCRY_MACOS_SYSROOT}")
    endif()
    set(CMAKE_OSX_SYSROOT "${IRRCRY_MACOS_SYSROOT}" CACHE PATH "macOS SDK" FORCE)
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    find_program(IRRCRY_XCRUN xcrun REQUIRED)
    execute_process(COMMAND "${IRRCRY_XCRUN}" --sdk macosx --show-sdk-path
        OUTPUT_VARIABLE _sdk OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _xcrun_result)
    if(NOT _xcrun_result EQUAL 0 OR NOT IS_DIRECTORY "${_sdk}")
        message(FATAL_ERROR "Unable to resolve macOS SDK using xcrun")
    endif()
    set(CMAKE_OSX_SYSROOT "${_sdk}" CACHE PATH "macOS SDK" FORCE)
else()
    message(FATAL_ERROR "macOS builds require a macOS host with Xcode/xcrun or a user-supplied IRRCRY_MACOS_SYSROOT. Use Visual Studio's remote macOS workflow from Windows.")
endif()
