# OpenDLSS-NR CUDA SM30 compatibility backend.
#
# Two independent build modes:
#  - host-only (default, DLSS5VK_BUILD_CUDA_SM30=OFF): builds the host test
#    suite. Every arithmetic core is compiled as plain C++ by the host
#    compiler, so the full fixture corpus runs without any CUDA toolchain.
#  - device (DLSS5VK_BUILD_CUDA_SM30=ON): additionally builds the SM30 kernels
#    and the device test runner with the pinned legacy toolchain
#    (CUDA 10.1.x, -gencode arch=compute_30,code=sm_30).
#
# Host platforms: Linux (GCC/Clang) and Windows (MSVC, the primary documented
# target - CUDA 10.2 is the terminal toolkit generation that still emits
# sm_30 code; CUDA 11 dropped compute capability 3.0).
#
# The CUDA backend never becomes a dependency of anything else, and CUDA is
# never required to build or test the host side.
cmake_minimum_required(VERSION 3.21)

project(opendlss_cuda_sm30
        VERSION 0.1.0
        DESCRIPTION "OpenDLSS-NR legacy CUDA backend for compute capability 3.0"
        LANGUAGES CXX)

# Keep this compatibility subproject at C++14. The parent editor may use
# C++20, but the CUDA 10.1 backend and its shared host/device headers must not.
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DLSS5VK_BUILD_CUDA_SM30 "Build the SM30 CUDA backend (requires the pinned legacy toolchain)" OFF)
option(DLSS5VK_BUILD_TESTS "Build the test suite" ON)
option(DLSS5VK_CUDA_STRICT_TOOLCHAIN "Fail configuration unless nvcc is CUDA 10.1.x" ON)
set(DLSS5VK_CUDA_ARCH "30" CACHE STRING "Device architecture (fixed to 30 for this port)")

if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Windows)$")
  message(FATAL_ERROR "The CUDA SM30 port supports Linux and Windows only (targets: the Windows host with the GT 650M, and the pinned Linux container)")
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  # The exactness contract forbids silent contraction of multiply+add outside
  # the explicit fma() calls. The vendored upstream oracle is exempt: upstream
  # relies on fast contraction for the cubic SiLU polynomial (numerics.md
  # specifies those two steps as fma), and every other expression in it is
  # provably contraction-neutral.
  add_compile_options(-ffp-contract=off -Wall -Wextra)
elseif(MSVC)
  # CUDA 10.1's Windows NVCC path derives its C++ dialect from the MSVC host
  # compiler. Do NOT pass NVCC's --std=c++14 here: CUDA 10.1 reports it as
  # unsupported for MSVC and ignores it. Explicitly select MSVC's C++14 mode
  # through -Xcompiler instead. /std:c++14 is supported by the VS 2019 v142
  # host toolset used with this CUDA toolkit.
  #
  # MSVC /fp:precise never contracts a*b+c on x64 and forbids reassociation.
  # Keep NVCC host options comma-separated; nested quotes break the VS custom
  # build rule.
  add_compile_options(
    $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/std:c++14>
    $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/W4,/permissive->)
endif()

# Explicit source lists - no globbing (plan section 4).
set(NR_SM30_PORT_SOURCES
    src/numeric/num_core.cuh
    src/numeric/f13.cuh
    src/numeric/upstream_oracle.h
    src/numeric/upstream_oracle.cpp
    src/model/model_layout.h
    src/model/model_manifest.h
    src/model/json.h
    src/model/sha256.h
    src/kernels/sm30/window.cuh
    src/kernels/sm30/block0.cuh
    include/nr_cuda_sm30.h
    CMakeLists.txt)

set(NR_SM30_TEST_SOURCES
    tests/test_runner_host.cpp
    tests/test_numerics_host.cpp
    tests/test_f13_host.cpp
    tests/test_layout_host.cpp
    tests/test_oracle_host.cpp
    tests/fixture_loader.h
    tests/oracle_bridge.h
    tests/test_main.h)

if(DLSS5VK_BUILD_TESTS)
  add_executable(nr_sm30_host_tests ${NR_SM30_TEST_SOURCES} ${NR_SM30_PORT_SOURCES})
  target_include_directories(nr_sm30_host_tests PRIVATE include src)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(src/numeric/upstream_oracle.cpp
                                PROPERTIES COMPILE_OPTIONS "-ffp-contract=fast")
  endif()
  # MSVC: the oracle keeps the project-wide /fp:precise (see the probe note
  # above) - no exception required.
endif()

if(DLSS5VK_BUILD_CUDA_SM30)
  # The legacy toolchain is configured explicitly; never fall back to a
  # modern system CUDA silently.
  find_package(CUDAToolkit REQUIRED)
  find_package(OpenGL REQUIRED)
  if(DLSS5VK_CUDA_STRICT_TOOLCHAIN
     AND NOT (CUDAToolkit_VERSION VERSION_GREATER_EQUAL 10.1
              AND CUDAToolkit_VERSION VERSION_LESS 10.2))
    message(FATAL_ERROR
            "CUDA ${CUDAToolkit_VERSION} found but this project is pinned to CUDA 10.1.x for sm_30. "
            "Use CUDA Toolkit 10.1.243 (Update 2) or another 10.1.x release. "
            "CUDA 10.1 supports compute_30/sm_30 and the CUDA/OpenGL interop APIs used here. "
            "On Windows, use the CUDA 10.1.243-supported VS 2019 host compiler (cl 19.2x). "
            "On Linux, use the documented CUDA 10.1 container/GCC toolchain. "
            "Override explicitly with DLSS5VK_CUDA_STRICT_TOOLCHAIN=OFF only for experiments.")
  endif()
  if(NOT DLSS5VK_CUDA_ARCH STREQUAL "30")
    message(FATAL_ERROR "This port compiles only for compute_30/sm_30")
  endif()
  # Set the target before enable_language(CUDA) so CMake does not select a
  # newer default architecture for this legacy compiler/toolkit.
  set(CMAKE_CUDA_ARCHITECTURES 30)
  enable_language(CUDA)
  if(MSVC)
    # The CUDA dialect is C++14 via the MSVC default plus /std:c++14 above.
    # Clear a possibly inherited CUDA standard from the parent directory:
    # CMake would otherwise add --std=c++14 to NVCC, which CUDA 10.1's MSVC
    # host path warns about and ignores.
    set(CMAKE_CUDA_STANDARD "")
    set(CMAKE_CUDA_STANDARD_REQUIRED OFF)
  else()
    # Keep an explicit dialect on the GCC/Clang host path, where CUDA 10.1
    # accepts and needs the C++14 switch for this project's CUDA sources.
    set(CMAKE_CUDA_STANDARD 14)
    set(CMAKE_CUDA_STANDARD_REQUIRED ON)
  endif()
  # Kepler + the exactness contract: IEEE denormals, correctly rounded
  # division and square root, and NO silent multiply+add contraction outside
  # the explicit fmaf() calls (the cores' portability rule; every hot
  # expression is call-separated or explicit, so this is result-neutral for
  # the current sources and keeps device bits identical to the host build).
  set(CMAKE_CUDA_FLAGS "${CMAKE_CUDA_FLAGS} -ftz=false -prec-div=true -prec-sqrt=true -fmad=false")
  add_library(nr_cuda_sm30 SHARED
              src/runtime.cu
              src/kernels/sm30/kernels_sm30.cu
              ${NR_SM30_PORT_SOURCES})
  # runtime.cu launches kernels whose definitions live in kernels_sm30.cu.
  # This is a cross-translation-unit CUDA call: whole-program compilation
  # (the default, -rdc=false) leaves the host launch stubs unresolved at the
  # final DLL link. Enable relocatable device code and force the device-link
  # step on this shared library. CUDA 10.1 supports RDC and sm_30.
  set_target_properties(nr_cuda_sm30 PROPERTIES
                        CUDA_SEPARABLE_COMPILATION ON
                        CUDA_RESOLVE_DEVICE_SYMBOLS ON
                        CUDA_ARCHITECTURES 30
                        OUTPUT_NAME nr_cuda_sm30)
  target_include_directories(nr_cuda_sm30 PUBLIC include PRIVATE src)
  target_compile_definitions(nr_cuda_sm30 PRIVATE NR_SM30_BUILDING_RUNTIME)
  target_link_libraries(nr_cuda_sm30 PRIVATE CUDA::cudart OpenGL::GL)
  if(DLSS5VK_BUILD_TESTS)
    add_executable(nr_sm30_device_tests
                   tests/test_runner_device.cu
                   tests/device_tests.cu
                   ${NR_SM30_PORT_SOURCES})
    set_target_properties(nr_sm30_device_tests PROPERTIES CUDA_ARCHITECTURES 30)
    target_include_directories(nr_sm30_device_tests PRIVATE include src)
  endif()
endif()

# ---------------- tests ----------------

if(DLSS5VK_BUILD_TESTS)
  enable_testing()
  set(NR_SM30_FIXTURE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")

  if(TARGET nr_sm30_host_tests)
    foreach(suite numerics f13 layout oracle)
      add_test(NAME host_${suite}
               COMMAND nr_sm30_host_tests ${suite} "${NR_SM30_FIXTURE_DIR}")
      set_property(TEST host_${suite} PROPERTY LABELS host)
    endforeach()
    add_test(NAME host_all COMMAND nr_sm30_host_tests all "${NR_SM30_FIXTURE_DIR}")
    set_property(TEST host_all PROPERTY LABELS host)
  endif()

  if(TARGET nr_sm30_device_tests)
    foreach(suite numerics f13 block0)
      add_test(NAME device_${suite}
               COMMAND nr_sm30_device_tests ${suite} "${NR_SM30_FIXTURE_DIR}")
      set_property(TEST device_${suite} PROPERTY LABELS device)
    endforeach()
  endif()

  # Static SM30 compliance audit: pure-Python, runs everywhere.
  add_test(NAME sm30_audit
           COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/scripts/audit_sm30.py"
                   "${CMAKE_CURRENT_SOURCE_DIR}")
  set_property(TEST sm30_audit PROPERTY LABELS audit)
endif()
