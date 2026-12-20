# Cross-compilation toolchain for x86-64 Linux targets.
# Visual Studio can consume this with a remote Linux host or a prepared sysroot.
# Never download compilers/SDKs from configure; the operator supplies them.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(IRRCRY_LINUX_SYSROOT "" CACHE PATH "Target Linux sysroot (optional for native remote builds)")
set(IRRCRY_LINUX_C_COMPILER "" CACHE FILEPATH "Target C compiler (e.g. x86_64-linux-gnu-gcc)")
set(IRRCRY_LINUX_CXX_COMPILER "" CACHE FILEPATH "Target C++ compiler (e.g. x86_64-linux-gnu-g++)")

if(IRRCRY_LINUX_C_COMPILER)
    set(CMAKE_C_COMPILER "${IRRCRY_LINUX_C_COMPILER}" CACHE FILEPATH "Linux target C compiler" FORCE)
endif()
if(IRRCRY_LINUX_CXX_COMPILER)
    set(CMAKE_CXX_COMPILER "${IRRCRY_LINUX_CXX_COMPILER}" CACHE FILEPATH "Linux target C++ compiler" FORCE)
endif()
if(IRRCRY_LINUX_SYSROOT)
    if(NOT IS_DIRECTORY "${IRRCRY_LINUX_SYSROOT}")
        message(FATAL_ERROR "IRRCRY_LINUX_SYSROOT does not exist: ${IRRCRY_LINUX_SYSROOT}")
    endif()
    set(CMAKE_SYSROOT "${IRRCRY_LINUX_SYSROOT}")
    set(CMAKE_FIND_ROOT_PATH "${IRRCRY_LINUX_SYSROOT}")
    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
