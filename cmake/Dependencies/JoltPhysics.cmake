# Jolt Physics 3D backend, pinned to v5.2.0 when fetched.
# Important legacy target: SSE2 is the default. AVX is optional and is NOT runtime-dispatched
# by Jolt itself, so an AVX build must only be distributed to AVX-capable CPUs.
option(IRRCRY_USE_JOLT "Use Jolt Physics for the 3D backend when available" ON)
option(IRRCRY_FETCH_PHYSICS "Allow CMake FetchContent downloads for Jolt and Box2D" OFF)

set(JOLT_LOCAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/jolt-physics"
    CACHE PATH "Local Jolt repository root (must contain Build/CMakeLists.txt)")

set(IRRCRY_JOLT_AVAILABLE FALSE)
if(IRRCRY_USE_JOLT)
    # Keep Jolt compatible with the project's x86-64/SSE2 baseline unless an explicit AVX
    # profile is selected. Disable BMI-like extras, F16C and FMA because they are not part
    # of the generic 2012-era baseline. Never enable AVX2/AVX-512 here.
    set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
    set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
    set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
    set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
    set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(DOUBLE_PRECISION OFF CACHE BOOL "" FORCE)
    set(USE_SSE4_1 OFF CACHE BOOL "" FORCE)
    set(USE_SSE4_2 OFF CACHE BOOL "" FORCE)
    if(IRRCRY_JOLT_SIMD STREQUAL "AVX")
        if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
            message(FATAL_ERROR "Jolt AVX profile is supported only for x86-64 targets.")
        endif()
        set(USE_AVX ON CACHE BOOL "" FORCE)
    else()
        set(USE_AVX OFF CACHE BOOL "" FORCE)
    endif()
    set(USE_AVX2 OFF CACHE BOOL "" FORCE)
    set(USE_AVX512 OFF CACHE BOOL "" FORCE)
    set(USE_LZCNT OFF CACHE BOOL "" FORCE)
    set(USE_TZCNT OFF CACHE BOOL "" FORCE)
    set(USE_F16C OFF CACHE BOOL "" FORCE)
    set(USE_FMADD OFF CACHE BOOL "" FORCE)
    set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
    set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
    set(INTERPROCEDURAL_OPTIMIZATION ${IRRCRY_ENABLE_LTO} CACHE BOOL "" FORCE)
    set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
    # Jolt's own MSVC project generation must follow the same Debug-only policy.
    # Multi-config generators can opt into a dedicated Debug-ASan configuration later;
    # ordinary Release configurations must never receive EnableAsan=true.
    if(IRRCRY_ENABLE_SANITIZERS AND NOT CMAKE_CONFIGURATION_TYPES AND CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(ENABLE_ASAN ON CACHE BOOL "" FORCE)
    else()
        set(ENABLE_ASAN OFF CACHE BOOL "" FORCE)
    endif()
    set(PROFILER_IN_DISTRIBUTION OFF CACHE BOOL "" FORCE)
    set(DEBUG_RENDERER_IN_DISTRIBUTION OFF CACHE BOOL "" FORCE)
    if(IRRCRY_ENABLE_JOLT_DEBUG_RENDERER)
        set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE ON CACHE BOOL "" FORCE)
    else()
        set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
    endif()

    if(EXISTS "${JOLT_LOCAL_DIR}/Build/CMakeLists.txt")
        add_subdirectory("${JOLT_LOCAL_DIR}/Build" "${CMAKE_BINARY_DIR}/_deps/jolt-build" EXCLUDE_FROM_ALL)
        set(IRRCRY_JOLT_AVAILABLE TRUE)
    elseif(IRRCRY_FETCH_PHYSICS)
        include(FetchContent)
        FetchContent_Declare(
            JoltPhysics
            GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
            GIT_TAG v5.2.0
            GIT_SHALLOW TRUE
            SOURCE_SUBDIR Build
        )
        FetchContent_MakeAvailable(JoltPhysics)
        if(TARGET Jolt)
            set(IRRCRY_JOLT_AVAILABLE TRUE)
        endif()
    else()
        message(WARNING
            "Jolt requested, but no source tree was found at '${JOLT_LOCAL_DIR}' and downloads are disabled. "
            "The built-in fallback solver will be used. Set IRRCRY_FETCH_PHYSICS=ON or JOLT_LOCAL_DIR to use Jolt.")
    endif()
endif()
