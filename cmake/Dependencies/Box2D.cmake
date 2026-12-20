# Box2D v3 C API backend, pinned to v3.0.0 when fetched.
#
# Box2D 3.x exposes no compile-time version macros, but reorganized its
# definition structs in v3.1.0 (b2BodyDef::fixedRotation -> motionLocks,
# b2ShapeDef friction/restitution -> material.*). A configure-time probe
# detects which layout the local checkout provides and the result is passed
# to the physics target as IRRCRY_BOX2D_AT_LEAST_3_1=0/1.
set(BOX2D_LOCAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/box2d"
    CACHE PATH "Local Box2D v3 repository root")

set(IRRCRY_BOX2D_AVAILABLE FALSE)
if(IRRCRY_USE_BOX2D)
    set(BOX2D_SAMPLES OFF CACHE BOOL "" FORCE)
    set(BOX2D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
    set(BOX2D_BENCHMARKS OFF CACHE BOOL "" FORCE)
    set(BOX2D_DOCS OFF CACHE BOOL "" FORCE)

    if(EXISTS "${BOX2D_LOCAL_DIR}/CMakeLists.txt")
        add_subdirectory("${BOX2D_LOCAL_DIR}" "${CMAKE_BINARY_DIR}/_deps/box2d-build" EXCLUDE_FROM_ALL)
        if(TARGET box2d OR TARGET box2d::box2d)
            set(IRRCRY_BOX2D_AVAILABLE TRUE)
        endif()
    elseif(IRRCRY_FETCH_PHYSICS)
        include(FetchContent)
        FetchContent_Declare(
            box2d
            GIT_REPOSITORY https://github.com/erincatto/box2d.git
            GIT_TAG v3.0.0
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(box2d)
        if(TARGET box2d OR TARGET box2d::box2d)
            set(IRRCRY_BOX2D_AVAILABLE TRUE)
        endif()
    else()
        message(WARNING
            "Box2D requested, but no source tree was found at '${BOX2D_LOCAL_DIR}' and downloads are disabled. "
            "The built-in fallback solver will be used. Set IRRCRY_FETCH_PHYSICS=ON or BOX2D_LOCAL_DIR to use Box2D.")
    endif()

    if(IRRCRY_BOX2D_AVAILABLE)
        # Detect the API layout: does b2BodyDef still have fixedRotation (v3.0)
        # or was it moved to b2MotionLocks (v3.1+)?
        include(CheckCXXSourceCompiles)
        set(_box2d_probe_include "")
        if(EXISTS "${BOX2D_LOCAL_DIR}/include/box2d/box2d.h")
            set(_box2d_probe_include "${BOX2D_LOCAL_DIR}/include")
        elseif(DEFINED box2d_SOURCE_DIR AND EXISTS "${box2d_SOURCE_DIR}/include/box2d/box2d.h")
            set(_box2d_probe_include "${box2d_SOURCE_DIR}/include")
        endif()
        set(IRRCRY_BOX2D_AT_LEAST_3_1 0) # pinned fetch checkout is v3.0.0
        if(_box2d_probe_include)
            set(CMAKE_REQUIRED_INCLUDES "${_box2d_probe_include}")
            unset(IRRCRY_BOX2D_V3_0_LAYOUT_COMPILES CACHE)
            check_cxx_source_compiles("
#include <box2d/box2d.h>
int main() { b2BodyDef def; (void)def.fixedRotation; return 0; }"
                IRRCRY_BOX2D_V3_0_LAYOUT_COMPILES)
            set(CMAKE_REQUIRED_INCLUDES)
            if(NOT IRRCRY_BOX2D_V3_0_LAYOUT_COMPILES)
                set(IRRCRY_BOX2D_AT_LEAST_3_1 1)
            endif()
        endif()
        if(IRRCRY_BOX2D_AT_LEAST_3_1)
            message(STATUS "IrrCry physics: Box2D v3.1+ API layout detected (motionLocks/material)")
        else()
            message(STATUS "IrrCry physics: Box2D v3.0 API layout detected (fixedRotation)")
        endif()
    endif()
endif()
