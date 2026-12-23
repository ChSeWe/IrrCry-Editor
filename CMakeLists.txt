cmake_minimum_required(VERSION 3.21)

# Keep the MSVC CRT selection explicit and consistent with prebuilt Qt/Irrlicht SDKs.
cmake_policy(SET CMP0091 NEW)

project("IrrCry Editor"
    VERSION 1.1.0
    DESCRIPTION "Modular 2D/3D game-engine framework and Qt6 graph editor using Irrlicht 1.8.5"
    LANGUAGES C CXX
)
# The plugin ABI fingerprint intentionally includes compiler/toolchain, target
# architecture, pointer width and the public plugin contract revision. A plugin
# built with a different ABI must not be loaded into this process.
set(IRRCRY_PLUGIN_ABI_DESCRIPTOR
    "IrrCryPluginABI/v1;EngineGamePlugin/v1;TypeDescriptor/v1;BuildPipeline/v1;EditorExtension=org.irrcry.editor.IEditorExtension/1.0;CXX=${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION};System=${CMAKE_SYSTEM_NAME};Processor=${CMAKE_SYSTEM_PROCESSOR};PointerBytes=${CMAKE_SIZEOF_VOID_P};CXXStandard=20;QtMajor=6")
string(SHA256 IRRCRY_PLUGIN_ABI_HASH "${IRRCRY_PLUGIN_ABI_DESCRIPTOR}")
file(WRITE "${CMAKE_BINARY_DIR}/irrcry_plugin_abi_hash.txt" "${IRRCRY_PLUGIN_ABI_HASH}\n")
include(cmake/import.cmake)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

include(GNUInstallDirs)
include(CTest)

# -----------------------------------------------------------------------------
# User-configurable build switches
# -----------------------------------------------------------------------------
option(IRRCRY_BUILD_ENGINE "Build the Irrlicht-backed engine library" OFF)
option(IRRCRY_BUILD_EDITOR "Build the Qt6 desktop editor" OFF)
option(IRRCRY_BUILD_GRAPH_EDITOR "Build the Qt6 graph-editor target (requires Qt6)" OFF)
option(IRRCRY_BUILD_TESTS "Build unit and integration tests" ON)
option(IRRCRY_BUILD_BENCHMARKS "Build opt-in CPU/physics/graph microbenchmarks" OFF)
option(IRRCRY_BUILD_DEV_TOOLS "Build graph compiler and developer command-line tools" OFF)
option(IRRCRY_BUILD_EXAMPLES "Build small runtime examples" OFF)
option(IRRLICHT_ENABLE_DIRECTX9 "Allow the editor viewport to fall back to Irrlicht Direct3D 9 (requires a matching SDK build)" OFF)
option(IRRCRY_ENABLE_PHYSICS_3D "Build 3D physics wrapper and backend" ON)
option(IRRCRY_ENABLE_PHYSICS_2D "Build 2D physics wrapper and backend" ON)
option(IRRCRY_ENABLE_INPUT "Build action/axis input mapping" ON)
option(IRRCRY_ENABLE_ASSETS "Build mounted asset cache and streaming facade" ON)
option(IRRCRY_ENABLE_ANIMATION "Build animation state machine" ON)
option(IRRCRY_ENABLE_AI_NAV "Build reusable grid navigation" ON)
option(IRRCRY_ENABLE_VFX "Build CPU particle/VFX runtime" ON)
option(IRRCRY_ENABLE_SAVE_LOAD "Build versioned save/load archive" ON)
option(IRRCRY_ENABLE_LOCALIZATION "Build UTF-8 localization tables" ON)
option(IRRCRY_ENABLE_RUNTIME_UI "Build renderer-independent runtime HUD/UI model" ON)
option(IRRCRY_ENABLE_CONSOLE "Build runtime command console" ON)
option(IRRCRY_ENABLE_PROFILER "Build low-overhead runtime profiler" ON)
option(IRRCRY_ENABLE_OPEN_WORLD "Build Rev. 7 open-world streaming, jobs, foliage and render scheduling modules" ON)
option(IRRCRY_ENABLE_AVX_KERNELS "Build optional AVX-only open-world culling kernels (runtime CPUID+OSXSAVE dispatch; no AVX2)" OFF)
option(IRRCRY_ENABLE_NETWORKING "Build optional IPv4 UDP networking module" OFF)
option(IRRCRY_ENABLE_AUDIO "Enable engine audio subsystem" ON)
option(IRRCRY_ENABLE_EVENTS "Build bounded event bus and dispatcher" ON)
option(IRRCRY_ENABLE_GAME_EXPORTER "Build standalone game export CLI" ON)
option(IRRCRY_ENABLE_PROJECT_FORMAT "Build .eproj project save/recovery system" ON)
option(IRRCRY_ENABLE_MATERIAL_PIPELINE "Build material graph and shader cache pipeline" ON)
option(IRRCRY_ENABLE_SHADER_COMPILER "Build the Qt-free .eshader compiler" ON)
option(IRRCRY_ENABLE_SCRIPTING "Enable embedded scripting subsystem" OFF)
option(IRRCRY_FETCH_PHYSICS "Allow CMake to fetch pinned Jolt/Box2D sources" OFF)
option(IRRCRY_USE_JOLT "Use Jolt Physics for the 3D backend when available" ON)
option(IRRCRY_USE_BOX2D "Use Box2D v3 for the 2D backend when available" ON)
option(IRRCRY_ENABLE_LTO "Enable interprocedural/link-time optimization where supported" OFF)
option(IRRCRY_ENABLE_UNITY_BUILD "Enable CMake unity builds for project-owned targets" OFF)
option(IRRCRY_ENABLE_PCH "Enable precompiled headers for project-owned targets" OFF)
option(IRRCRY_USE_COMPILER_CACHE "Use ccache or sccache when available" OFF)
option(IRRCRY_WARNINGS_AS_ERRORS "Treat project-owned compiler warnings as errors" OFF)
option(IRRCRY_ENABLE_EXTENDED_WARNINGS "Enable extended diagnostics on project-owned C/C++ targets" ON)
option(IRRCRY_ENABLE_STATIC_ANALYSIS "Run clang-tidy on project-owned C++ targets" OFF)
option(IRRCRY_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer on supported compilers" OFF)
option(IRRCRY_ENABLE_JOLT_DEBUG_RENDERER "Enable Jolt debug renderer (adds code and runtime overhead)" OFF)
option(IRRCRY_ENABLE_PREFABS "Build prefab/scene inheritance, nested instances and live-play sync" ON)
option(IRRCRY_ENABLE_WORLD_TOOLS "Build terrain, foliage/prop scatter, spline and decal authoring tools" ON)
option(IRRCRY_ENABLE_DIAGNOSTICS "Build live frame diagnostics, frame debugger and crash reporter" ON)
option(IRRCRY_ENABLE_ADVANCED_ANIMATION "Build IK, retargeting, pose blending and root-motion utilities" ON)
option(IRRCRY_ENABLE_MATERIAL_EDITOR "Enable Qt6 material graph editor tools" ON)
option(ENABLE_2D_SCENE_EDITOR "Build the dedicated 2D scene editor/runtime path" ON)
option(ENABLE_GL_UPSCALING_OPENDLSS5_SYCL "Build optional AdaptiveCpp/SYCL temporal upscaling kernels" OFF)
option(ENABLE_CSSP_SCHEDULER "Build Chrono-Stride spatial update scheduler" ON)
option(ENABLE_SHADER_HOT_TIERING "Build specialized .eshader tier variants and warmup manifests" ON)
option(ENABLE_PROJECT_DELTA_JOURNAL "Enable project delta journaling and binary snapshots" ON)
option(SYCL_INSTANT_SUBMISSION "Prefer AdaptiveCpp direct submission for frame-critical upscaling" ON)
option(IRRCRY_ENABLE_CUDA_SM30_NR "Build the optional OpenDLSS-NR CUDA SM30 backend (CUDA 10.1.x + CC 3.x)" OFF)
option(IRRCRY_REQUIRE_PRODUCT_SDKS "Require Windows editor/engine targets, Lua 5.4 and LZ4 for a full product build" OFF)
option(IRRCRY_BUILD_CUDA_SM30_HOST_TESTS "Build the OpenDLSS-NR portable host verification suite" "${IRRCRY_BUILD_TESTS}")
option(ENABLE_INSTANT_RADIANCE_CACHE "Build the short-lived spatial radiance cache" ON)
option(ENABLE_VIRTUAL_GEOMETRY "Build optional meshlet/virtualized-geometry path" OFF)
option(ENABLE_LEVEL_FORMAT "Build Rev. 11 .elevel authoring and .elbin cooked level formats" ON)
option(ENABLE_GRAPH_CLASSES "Build Rev. 11 user graph classes (.eclass) and dual-target codegen" ON)
option(ENABLE_GRAPH_CLASS_CPP_CODEGEN "Emit C++20 <Class>.generated.h/.cpp from .eclass (Lua codegen always available)" ON)
option(ENABLE_SCRIPTING_LUA "Build the Rev. 11 Lua 5.4 script backend (requires a Lua 5.4 SDK)" ON)
option(ENABLE_HOT_RELOAD_SCRIPTS "Build the Rev. 11 native GameScripts hot-reload module runtime" ON)
set(ACPP_TARGETS "generic" CACHE STRING "AdaptiveCpp target selector (e.g. generic, cuda, omp)")

# Public plan-facing option aliases. The older IRRCRY_* names remain supported.
option(ENABLE_TESTS "Build CTest unit/integration tests" "${IRRCRY_BUILD_TESTS}")
option(ENABLE_STATIC_ANALYSIS "Enable clang-tidy for project-owned targets" "${IRRCRY_ENABLE_STATIC_ANALYSIS}")
option(ENABLE_GRAPH_EDITOR "Build the Qt6 graph editor" "${IRRCRY_BUILD_GRAPH_EDITOR}")
option(ENABLE_MATERIAL_EDITOR "Build Qt6 material editor tools" "${IRRCRY_ENABLE_MATERIAL_EDITOR}")
option(ENABLE_SHADER_COMPILER "Build the .eshader GLSL compiler" "${IRRCRY_ENABLE_SHADER_COMPILER}")
option(ENABLE_GAME_EXPORTER "Build standalone game exporter" "${IRRCRY_ENABLE_GAME_EXPORTER}")
option(ENABLE_PHYSICS_3D "Build Jolt-compatible 3D physics wrapper" "${IRRCRY_ENABLE_PHYSICS_3D}")
option(ENABLE_PHYSICS_2D "Build Box2D-compatible 2D physics wrapper" "${IRRCRY_ENABLE_PHYSICS_2D}")
option(ENABLE_AUDIO "Build audio subsystem" "${IRRCRY_ENABLE_AUDIO}")
option(ENABLE_SCRIPTING "Build optional scripting subsystem" "${IRRCRY_ENABLE_SCRIPTING}")
option(ENABLE_ANIMATION "Build animation state machine and advanced animation utilities" "${IRRCRY_ENABLE_ANIMATION}")
option(ENABLE_AI_NAV "Build navigation and AI LOD" "${IRRCRY_ENABLE_AI_NAV}")
option(ENABLE_NETWORKING "Build optional networking subsystem" "${IRRCRY_ENABLE_NETWORKING}")
option(ENABLE_RUNTIME_UI "Build renderer-independent runtime UI" "${IRRCRY_ENABLE_RUNTIME_UI}")
option(ENABLE_PREFABS "Build prefab/scene inheritance and play-mode synchronization" "${IRRCRY_ENABLE_PREFABS}")
option(ENABLE_WORLD_TOOLS "Build terrain, foliage/prop, spline and decal authoring" "${IRRCRY_ENABLE_WORLD_TOOLS}")
option(ENABLE_DIAGNOSTICS "Build live profiler, frame debugger and crash reporter" "${IRRCRY_ENABLE_DIAGNOSTICS}")
option(ENABLE_ADVANCED_ANIMATION "Build IK, retargeting, pose blending and root motion" "${IRRCRY_ENABLE_ADVANCED_ANIMATION}")
option(ENABLE_VFX "Build particle/VFX runtime" "${IRRCRY_ENABLE_VFX}")
option(ENABLE_LOCALIZATION "Build localization tables" "${IRRCRY_ENABLE_LOCALIZATION}")
option(ENABLE_EVENTS "Build event system" "${IRRCRY_ENABLE_EVENTS}")
option(ENABLE_PROJECT_FORMAT "Build .eproj project file services" "${IRRCRY_ENABLE_PROJECT_FORMAT}")
option(ENABLE_MATERIAL_PIPELINE "Build material graph pipeline" "${IRRCRY_ENABLE_MATERIAL_PIPELINE}")
option(ENABLE_OPEN_WORLD "Build open-world streaming systems" "${IRRCRY_ENABLE_OPEN_WORLD}")
option(ENABLE_DIRECTX9 "Enable Irrlicht DirectX9 (requires matching SDK)" "${IRRLICHT_ENABLE_DIRECTX9}")
if(NOT DEFINED BUILD_SHARED_LIBS)
    option(BUILD_SHARED_LIBS "Build project libraries as shared libraries" OFF)
endif()
option(ENABLE_DEV_TOOLS "Build command-line developer tools" "${IRRCRY_BUILD_DEV_TOOLS}")
option(ENABLE_EXAMPLES "Build examples" "${IRRCRY_BUILD_EXAMPLES}")
option(ENABLE_BENCHMARKS "Build performance microbenchmarks" "${IRRCRY_BUILD_BENCHMARKS}")
option(ENABLE_UNITY_BUILD "Enable CMake unity builds" "${IRRCRY_ENABLE_UNITY_BUILD}")
option(ENABLE_PCH "Enable precompiled headers" "${IRRCRY_ENABLE_PCH}")
option(ENABLE_AVX "Enable separately compiled AVX-only runtime-dispatched kernels" "${IRRCRY_ENABLE_AVX_KERNELS}")
option(ENABLE_AVX2 "AVX2 is intentionally unsupported for distribution profiles" OFF)
option(ENABLE_LTO "Enable interprocedural/link-time optimization" "${IRRCRY_ENABLE_LTO}")
set(ENABLE_PGO "OFF" CACHE STRING "PGO mode: OFF, GENERATE or USE")
set_property(CACHE ENABLE_PGO PROPERTY STRINGS OFF GENERATE USE)

# Map plan-facing switches to the stable internal option names.
set(IRRCRY_BUILD_TESTS "${ENABLE_TESTS}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_STATIC_ANALYSIS "${ENABLE_STATIC_ANALYSIS}" CACHE BOOL "" FORCE)
set(IRRCRY_BUILD_GRAPH_EDITOR "${ENABLE_GRAPH_EDITOR}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_MATERIAL_EDITOR "${ENABLE_MATERIAL_EDITOR}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_SHADER_COMPILER "${ENABLE_SHADER_COMPILER}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_GAME_EXPORTER "${ENABLE_GAME_EXPORTER}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_PHYSICS_3D "${ENABLE_PHYSICS_3D}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_PHYSICS_2D "${ENABLE_PHYSICS_2D}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_AUDIO "${ENABLE_AUDIO}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_SCRIPTING "${ENABLE_SCRIPTING}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_ANIMATION "${ENABLE_ANIMATION}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_AI_NAV "${ENABLE_AI_NAV}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_NETWORKING "${ENABLE_NETWORKING}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_RUNTIME_UI "${ENABLE_RUNTIME_UI}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_PREFABS "${ENABLE_PREFABS}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_WORLD_TOOLS "${ENABLE_WORLD_TOOLS}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_DIAGNOSTICS "${ENABLE_DIAGNOSTICS}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_ADVANCED_ANIMATION "${ENABLE_ADVANCED_ANIMATION}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_CSSP_SCHEDULER "${ENABLE_CSSP_SCHEDULER}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_SHADER_HOT_TIERING "${ENABLE_SHADER_HOT_TIERING}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_PROJECT_DELTA_JOURNAL "${ENABLE_PROJECT_DELTA_JOURNAL}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_LEVEL_FORMAT "${ENABLE_LEVEL_FORMAT}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_GRAPH_CLASSES "${ENABLE_GRAPH_CLASSES}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_GRAPH_CLASS_CPP_CODEGEN "${ENABLE_GRAPH_CLASS_CPP_CODEGEN}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_SCRIPTING_LUA "${ENABLE_SCRIPTING_LUA}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_HOT_RELOAD_SCRIPTS "${ENABLE_HOT_RELOAD_SCRIPTS}" CACHE BOOL "" FORCE)
set(IRRCRY_SYCL_INSTANT_SUBMISSION "${SYCL_INSTANT_SUBMISSION}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE "${ENABLE_INSTANT_RADIANCE_CACHE}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_VFX "${ENABLE_VFX}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_LOCALIZATION "${ENABLE_LOCALIZATION}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_EVENTS "${ENABLE_EVENTS}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_PROJECT_FORMAT "${ENABLE_PROJECT_FORMAT}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_MATERIAL_PIPELINE "${ENABLE_MATERIAL_PIPELINE}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_OPEN_WORLD "${ENABLE_OPEN_WORLD}" CACHE BOOL "" FORCE)
set(IRRLICHT_ENABLE_DIRECTX9 "${ENABLE_DIRECTX9}" CACHE BOOL "" FORCE)
set(IRRCRY_BUILD_DEV_TOOLS "${ENABLE_DEV_TOOLS}" CACHE BOOL "" FORCE)
set(IRRCRY_BUILD_EXAMPLES "${ENABLE_EXAMPLES}" CACHE BOOL "" FORCE)
set(IRRCRY_BUILD_BENCHMARKS "${ENABLE_BENCHMARKS}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_UNITY_BUILD "${ENABLE_UNITY_BUILD}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_PCH "${ENABLE_PCH}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_AVX_KERNELS "${ENABLE_AVX}" CACHE BOOL "" FORCE)
set(IRRCRY_ENABLE_LTO "${ENABLE_LTO}" CACHE BOOL "" FORCE)
set(IRRCRY_PGO_MODE "${ENABLE_PGO}" CACHE STRING "" FORCE)
if(ENABLE_AVX2)
    message(FATAL_ERROR "ENABLE_AVX2=ON is not supported. IrrCry Editor requires an SSE2 baseline and optional AVX-only kernels; AVX2 is not a requirement.")
endif()
if(NOT ENABLE_PGO MATCHES "^(OFF|GENERATE|USE)$")
    message(FATAL_ERROR "ENABLE_PGO must be OFF, GENERATE or USE")
endif()

set(IRRCRY_JOLT_SIMD "SSE2" CACHE STRING "Jolt instruction-set profile: SSE2 or AVX (AVX builds require AVX-capable CPUs)")
set_property(CACHE IRRCRY_JOLT_SIMD PROPERTY STRINGS SSE2 AVX)
set(IRRCRY_PGO_MODE "OFF" CACHE STRING "Profile Guided Optimization mode: OFF, GENERATE, or USE")
set_property(CACHE IRRCRY_PGO_MODE PROPERTY STRINGS OFF GENERATE USE)
set(IRRCRY_PGO_DIR "${CMAKE_BINARY_DIR}/pgo" CACHE PATH "Directory used for PGO training data")
set(IRRCRY_PGO_PROFILE "" CACHE FILEPATH "Merged Clang .profdata file (Clang PGO USE mode)")

include(cmake/FeaturePluginOptions.cmake)
set(IRRLICHT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/irrlicht-1.8.5" CACHE PATH "Irrlicht 1.8.5 SDK root")

if(IRRCRY_BUILD_EDITOR)
    set(IRRCRY_BUILD_ENGINE ON CACHE BOOL "Editor requires the engine library" FORCE)
    set(IRRCRY_BUILD_GRAPH_EDITOR ON CACHE BOOL "Editor includes the Qt6 graph editor" FORCE)
    set(IRRCRY_BUILD_DEV_TOOLS ON CACHE BOOL "Editor includes developer command-line tools" FORCE)
endif()

# A full product profile is the native Windows x64 editor + engine distribution.
# Linux/headless CI remains supported with this acceptance gate disabled.
if(IRRCRY_REQUIRE_PRODUCT_SDKS AND (NOT CMAKE_HOST_WIN32 OR NOT WIN32))
    message(FATAL_ERROR
        "IRRCRY_REQUIRE_PRODUCT_SDKS=ON requires a native Windows host and Windows target for the x64 release profile. "
        "Use the headless developer/test profile with IRRCRY_REQUIRE_PRODUCT_SDKS=OFF.")
endif()
if(IRRCRY_REQUIRE_PRODUCT_SDKS AND NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The full product profile requires a 64-bit Windows toolchain.")
endif()
if(IRRCRY_REQUIRE_PRODUCT_SDKS AND (NOT IRRCRY_BUILD_EDITOR OR NOT IRRCRY_BUILD_ENGINE))
    message(FATAL_ERROR
        "IRRCRY_REQUIRE_PRODUCT_SDKS=ON requires IRRCRY_BUILD_EDITOR=ON and IRRCRY_BUILD_ENGINE=ON. "
        "Use the headless developer/test profile with IRRCRY_REQUIRE_PRODUCT_SDKS=OFF.")
endif()

if(NOT IRRCRY_JOLT_SIMD STREQUAL "SSE2" AND NOT IRRCRY_JOLT_SIMD STREQUAL "AVX")
    message(FATAL_ERROR "IRRCRY_JOLT_SIMD must be SSE2 or AVX; AVX2 is intentionally unsupported.")
endif()
if(NOT IRRCRY_PGO_MODE MATCHES "^(OFF|GENERATE|USE)$")
    message(FATAL_ERROR "IRRCRY_PGO_MODE must be OFF, GENERATE, or USE.")
endif()

# -----------------------------------------------------------------------------
# Project-owned compiler/build policy modules
# -----------------------------------------------------------------------------
include(cmake/Optimization/CPU.cmake)
include(cmake/Optimization/LTO.cmake)
include(cmake/Optimization/PGO.cmake)
include(cmake/Optimization/BuildSpeed.cmake)
include(cmake/Optimization/Warnings.cmake)

if(IRRCRY_ENABLE_STATIC_ANALYSIS)
    find_program(IRRCRY_CLANG_TIDY_EXECUTABLE NAMES clang-tidy)
    if(NOT IRRCRY_CLANG_TIDY_EXECUTABLE)
        message(FATAL_ERROR "IRRCRY_ENABLE_STATIC_ANALYSIS=ON but clang-tidy was not found in PATH.")
    endif()
endif()

function(irrcry_configure_target target_name)
    if(NOT TARGET "${target_name}")
        message(FATAL_ERROR "irrcry_configure_target: target '${target_name}' does not exist")
    endif()

    irrcry_apply_warnings(${target_name})
    irrcry_apply_cpu_baseline(${target_name})
    if(WIN32)
        # CommandLineToArgvW is used by the shared CLI helper so every tool
        # accepts Unicode command-line paths independently of the active code page.
        target_link_libraries(${target_name} PRIVATE shell32)
    endif()
    irrcry_apply_lto(${target_name})
    irrcry_apply_pgo(${target_name})

    if(MSVC)
        # The engine uses the portable CRT (getenv/gmtime) on purpose; silence the
        # MSVC secure-CRT deprecation warnings instead of forking _s-variants.
        target_compile_definitions(${target_name} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()

    if(IRRCRY_ENABLE_STATIC_ANALYSIS)
        set_property(TARGET ${target_name} PROPERTY CXX_CLANG_TIDY
            "${IRRCRY_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*"
        )
    endif()

    if(IRRCRY_ENABLE_PCH)
        target_precompile_headers(${target_name} PRIVATE
            <cstdint>
            <memory>
            <string>
            <vector>
        )
    endif()

    set_property(TARGET ${target_name} PROPERTY UNITY_BUILD ${IRRCRY_ENABLE_UNITY_BUILD})
    set_property(TARGET ${target_name} PROPERTY UNITY_BUILD_BATCH_SIZE 8)
endfunction()

# -----------------------------------------------------------------------------
# External dependency modules
# -----------------------------------------------------------------------------
if(IRRCRY_ENABLE_PHYSICS_3D)
    include(cmake/Dependencies/JoltPhysics.cmake)
else()
    set(IRRCRY_JOLT_AVAILABLE FALSE)
endif()
if(IRRCRY_ENABLE_PHYSICS_2D)
    include(cmake/Dependencies/Box2D.cmake)
else()
    set(IRRCRY_BOX2D_AVAILABLE FALSE)
endif()

# -----------------------------------------------------------------------------
# 1. Core layer (Qt-free and Irrlicht-free)
# -----------------------------------------------------------------------------
add_library(IrrCryEditorCore STATIC
    src/core/Types.h
    src/core/EntityManager.h
    src/core/EntityManager.cpp
    src/core/SceneBridge.h
    src/core/Logger.h
    src/core/Logger.cpp
    src/core/MemoryTracker.h
    src/core/MemoryTracker.cpp
    src/core/CVarSystem.h
    src/core/CVarSystem.cpp
    src/core/ComponentSystem.h
    src/core/ComponentSystem.cpp
    src/core/PluginSystem.h
    src/core/PluginSystem.cpp
    src/core/Script2DVM.h
    src/core/Script2DVM.cpp
    src/core/UnityWorkflowSystem.h
    src/core/UnityWorkflowSystem.cpp
    src/core/CpuFeatures.h
    src/core/CpuFeatures.cpp
)
target_include_directories(IrrCryEditorCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(IrrCryEditorCore PUBLIC cxx_std_20)
set_target_properties(IrrCryEditorCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
irrcry_configure_target(IrrCryEditorCore)

# Deterministic extension build graph and split editor/game plugin foundation.
# These targets are Qt-free so command-line cooks and standalone runtimes can
# register the same plugin build steps as the desktop editor.
add_library(IrrCryEditorBuildPipeline STATIC
    src/build/BuildPipeline.h
    src/build/BuildPipeline.cpp
)
target_include_directories(IrrCryEditorBuildPipeline PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(IrrCryEditorBuildPipeline PUBLIC cxx_std_20)
target_link_libraries(IrrCryEditorBuildPipeline PUBLIC IrrCryEditorCore)
set_target_properties(IrrCryEditorBuildPipeline PROPERTIES POSITION_INDEPENDENT_CODE ON)
irrcry_configure_target(IrrCryEditorBuildPipeline)

add_library(IrrCryEditorPlugins STATIC
    src/plugins/PluginManifest.h
    src/plugins/PluginManifest.cpp
    src/plugins/PluginRuntime.h
    src/plugins/PluginRuntime.cpp
    src/plugins/GamePluginModuleApi.h
    src/plugins/DynamicGamePluginLoader.h
    src/plugins/DynamicGamePluginLoader.cpp
)
target_include_directories(IrrCryEditorPlugins PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(IrrCryEditorPlugins PUBLIC cxx_std_20)
target_compile_definitions(IrrCryEditorPlugins PUBLIC "IRRCRY_PLUGIN_ABI_HASH=\"${IRRCRY_PLUGIN_ABI_HASH}\"")
target_link_libraries(IrrCryEditorPlugins PUBLIC IrrCryEditorCore IrrCryEditorBuildPipeline ${CMAKE_DL_LIBS})
irrcry_configure_target(IrrCryEditorPlugins)

# -----------------------------------------------------------------------------
# 1a. Event system (Qt-/Irrlicht-free)
# -----------------------------------------------------------------------------
if(IRRCRY_ENABLE_EVENTS)
    add_library(IrrCryEditorEvents STATIC src/events/EventBus.cpp src/events/EventBus.h src/events/LevelEventSystem.cpp src/events/LevelEventSystem.h src/events/LevelEventRuntime.cpp src/events/LevelEventRuntime.h)
    target_include_directories(IrrCryEditorEvents PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorEvents PUBLIC cxx_std_20)
    target_link_libraries(IrrCryEditorEvents PUBLIC IrrCryEditorCore)
    irrcry_configure_target(IrrCryEditorEvents)
endif()

# Revision 6 foundations: versioned EAsset container and Qt-free shader front-end.
# POSITION_INDEPENDENT_CODE: the hot-reload GameScripts DLLs link this static
# library (Windows link.exe needs every symbol resolved at DLL link time; see the
# Rev. 11 module block). A non-PIC static lib cannot be linked into a shared
# object, so the asset-format library is built PIC-capable unconditionally.
add_library(IrrCryEditorAssetFormat STATIC src/assets_format/EAsset.cpp src/assets_format/EAsset.h)
set_target_properties(IrrCryEditorAssetFormat PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(IrrCryEditorAssetFormat PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(IrrCryEditorAssetFormat PUBLIC cxx_std_20)
# Optional, explicitly discovered codecs. Builds remain fully usable with raw chunks
# when a codec is not installed; no downloads are performed during configure/build.
set(IRRCRY_EASSET_CODEC_AVAILABLE OFF)
set(IRRCRY_EASSET_LZ4_AVAILABLE OFF)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(IRRCRY_LZ4 QUIET IMPORTED_TARGET liblz4)
    pkg_check_modules(IRRCRY_ZSTD QUIET IMPORTED_TARGET libzstd)
endif()
if(TARGET PkgConfig::IRRCRY_LZ4)
    set(IRRCRY_EASSET_CODEC_AVAILABLE ON)
    set(IRRCRY_EASSET_LZ4_AVAILABLE ON)
    target_link_libraries(IrrCryEditorAssetFormat PRIVATE PkgConfig::IRRCRY_LZ4)
    target_compile_definitions(IrrCryEditorAssetFormat PRIVATE IRRCRY_HAVE_LZ4=1)
    message(STATUS "IrrCry .easset LZ4 compression enabled")
endif()
if(TARGET PkgConfig::IRRCRY_ZSTD)
    set(IRRCRY_EASSET_CODEC_AVAILABLE ON)
    target_link_libraries(IrrCryEditorAssetFormat PRIVATE PkgConfig::IRRCRY_ZSTD)
    target_compile_definitions(IrrCryEditorAssetFormat PRIVATE IRRCRY_HAVE_ZSTD=1)
    message(STATUS "IrrCry .easset Zstd compression enabled")
endif()
if(NOT TARGET PkgConfig::IRRCRY_LZ4)
    find_path(IRRCRY_LZ4_INCLUDE_DIR lz4.h)
    find_library(IRRCRY_LZ4_LIBRARY NAMES lz4 lz4_static)
    # A bare .dll is not a linkable import library (MSVC LNK1107); only accept
    # real import/static libraries.
    if(IRRCRY_LZ4_LIBRARY MATCHES "\\.dll$")
        message(STATUS "IrrCry .easset LZ4: found only a runtime DLL (${IRRCRY_LZ4_LIBRARY}); an import library (lz4.lib) is required for linking - building with raw chunks")
        set(IRRCRY_LZ4_LIBRARY "")
    endif()
    if(IRRCRY_LZ4_INCLUDE_DIR AND IRRCRY_LZ4_LIBRARY)
        set(IRRCRY_EASSET_CODEC_AVAILABLE ON)
        set(IRRCRY_EASSET_LZ4_AVAILABLE ON)
        target_include_directories(IrrCryEditorAssetFormat PRIVATE "${IRRCRY_LZ4_INCLUDE_DIR}")
        target_link_libraries(IrrCryEditorAssetFormat PRIVATE "${IRRCRY_LZ4_LIBRARY}")
        target_compile_definitions(IrrCryEditorAssetFormat PRIVATE IRRCRY_HAVE_LZ4=1)
        message(STATUS "IrrCry .easset LZ4 compression enabled (manual discovery)")
    endif()
endif()
if(NOT TARGET PkgConfig::IRRCRY_ZSTD)
    find_path(IRRCRY_ZSTD_INCLUDE_DIR zstd.h)
    find_library(IRRCRY_ZSTD_LIBRARY NAMES zstd libzstd zstd_static libzstd_static)
    # A bare .dll is not a linkable import library (MSVC LNK1107); only accept
    # real import/static libraries.
    if(IRRCRY_ZSTD_LIBRARY MATCHES "\\.dll$")
        message(STATUS "IrrCry .easset Zstd: found only a runtime DLL (${IRRCRY_ZSTD_LIBRARY}); an import library (zstd.lib / libzstd.dll.lib) is required for linking - building with raw chunks")
        set(IRRCRY_ZSTD_LIBRARY "")
    endif()
    if(IRRCRY_ZSTD_INCLUDE_DIR AND IRRCRY_ZSTD_LIBRARY)
        set(IRRCRY_EASSET_CODEC_AVAILABLE ON)
        target_include_directories(IrrCryEditorAssetFormat PRIVATE "${IRRCRY_ZSTD_INCLUDE_DIR}")
        target_link_libraries(IrrCryEditorAssetFormat PRIVATE "${IRRCRY_ZSTD_LIBRARY}")
        target_compile_definitions(IrrCryEditorAssetFormat PRIVATE IRRCRY_HAVE_ZSTD=1)
        message(STATUS "IrrCry .easset Zstd compression enabled (manual discovery)")
    endif()
endif()
irrcry_configure_target(IrrCryEditorAssetFormat)

# Project-wide, persistent GUID registry shared by the Asset Browser, importer
# and command-line asset/export tools. It is intentionally Qt-free.
add_library(IrrCryEditorAssetDatabase STATIC
    src/assets/AssetDatabase.h
    src/assets/AssetDatabase.cpp
    src/assets/AssetRedirects.h
    src/assets/AssetRedirects.cpp
)
target_include_directories(IrrCryEditorAssetDatabase PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(IrrCryEditorAssetDatabase PUBLIC cxx_std_20)
target_link_libraries(IrrCryEditorAssetDatabase PUBLIC IrrCryEditorCore IrrCryEditorAssetFormat)
irrcry_configure_target(IrrCryEditorAssetDatabase)

if(IRRCRY_ENABLE_SHADER_COMPILER AND ENABLE_SHADER_COMPILER)
    add_library(IrrCryEditorShaderLang STATIC src/shader_lang/ShaderCompiler.cpp src/shader_lang/ShaderCompiler.h
        src/shader_lang/ShaderIncludes.cpp src/shader_lang/ShaderIncludes.h
        $<$<BOOL:${IRRCRY_ENABLE_SHADER_HOT_TIERING}>:src/shader_lang/tiers/TierVariantCompiler.cpp>
        $<$<BOOL:${IRRCRY_ENABLE_SHADER_HOT_TIERING}>:src/shader_lang/tiers/TierVariantCompiler.h>
        $<$<BOOL:${IRRCRY_ENABLE_SHADER_HOT_TIERING}>:src/shader_lang/tiers/WarmupManifest.cpp>
        $<$<BOOL:${IRRCRY_ENABLE_SHADER_HOT_TIERING}>:src/shader_lang/tiers/WarmupManifest.h>
        $<$<BOOL:${IRRCRY_ENABLE_SHADER_HOT_TIERING}>:src/shader_lang/tiers/ShaderWarmupService.cpp>
        $<$<BOOL:${IRRCRY_ENABLE_SHADER_HOT_TIERING}>:src/shader_lang/tiers/ShaderWarmupService.h>)
    target_include_directories(IrrCryEditorShaderLang PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorShaderLang PUBLIC cxx_std_20)
    target_compile_definitions(IrrCryEditorShaderLang PUBLIC IRRCRY_ENABLE_SHADER_HOT_TIERING=$<BOOL:${IRRCRY_ENABLE_SHADER_HOT_TIERING}>)
    irrcry_configure_target(IrrCryEditorShaderLang)
endif()

if(IRRCRY_ENABLE_PROJECT_FORMAT)
    add_library(IrrCryEditorProject STATIC src/project/ProjectFile.cpp src/project/ProjectFile.h src/project/SceneSequence.cpp src/project/SceneSequence.h src/core/Json.h
        src/project/journal/DeltaJournal.cpp src/project/journal/DeltaJournal.h
        src/project/journal/BinarySnapshot.cpp src/project/journal/BinarySnapshot.h
        src/project/journal/DeltaPayload.cpp src/project/journal/DeltaPayload.h)
    target_include_directories(IrrCryEditorProject PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorProject PUBLIC IrrCryEditorCore IrrCryEditorAssetFormat)
    target_compile_features(IrrCryEditorProject PUBLIC cxx_std_20)
    target_compile_definitions(IrrCryEditorProject PUBLIC IRRCRY_ENABLE_PROJECT_DELTA_JOURNAL=$<BOOL:${IRRCRY_ENABLE_PROJECT_DELTA_JOURNAL}>)
    irrcry_configure_target(IrrCryEditorProject)
endif()

if(IRRCRY_ENABLE_MATERIAL_PIPELINE AND IRRCRY_ENABLE_SHADER_COMPILER AND ENABLE_SHADER_COMPILER)
    add_library(IrrCryEditorMaterial STATIC src/material/MaterialGraph.cpp src/material/MaterialGraph.h)
    target_include_directories(IrrCryEditorMaterial PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorMaterial PUBLIC IrrCryEditorAssetFormat IrrCryEditorShaderLang)
    target_compile_features(IrrCryEditorMaterial PUBLIC cxx_std_20)
    irrcry_configure_target(IrrCryEditorMaterial)
endif()

# -----------------------------------------------------------------------------
# Revision 9: animated sprites/materials, dedicated 2D service, optional compute
# -----------------------------------------------------------------------------
find_package(Threads REQUIRED)
if(TARGET IrrCryEditorShaderLang AND IRRCRY_PLUGIN_NVIDIA_GL33_SHADER_RUNTIME)
    add_library(IrrCryEditorNvidiaGL33 STATIC
        src/shader_lang/NvidiaShaderRuntime.h
        src/shader_lang/NvidiaShaderRuntime.cpp)
    target_include_directories(IrrCryEditorNvidiaGL33 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorNvidiaGL33 PUBLIC cxx_std_20)
    target_link_libraries(IrrCryEditorNvidiaGL33 PUBLIC IrrCryEditorShaderLang Threads::Threads)
    irrcry_configure_target(IrrCryEditorNvidiaGL33)
endif()
add_library(IrrCryEditorSpriteAnimation STATIC
    src/animation/sprite/AnimatedSprite.h src/animation/sprite/AnimatedSprite.cpp)
target_include_directories(IrrCryEditorSpriteAnimation PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(IrrCryEditorSpriteAnimation PUBLIC IrrCryEditorCore)
irrcry_configure_target(IrrCryEditorSpriteAnimation)

if(IRRCRY_ENABLE_MATERIAL_PIPELINE)
    add_library(IrrCryEditorAnimatedMaterial STATIC
        src/material/animated/AnimatedMaterial.h src/material/animated/AnimatedMaterial.cpp)
    target_include_directories(IrrCryEditorAnimatedMaterial PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorAnimatedMaterial PUBLIC IrrCryEditorCore IrrCryEditorMaterial)
    irrcry_configure_target(IrrCryEditorAnimatedMaterial)
endif()

# The 2D runtime is always part of the engine; ENABLE_2D_SCENE_EDITOR controls
# editor-side authoring affordances, not runtime scene/physics support.
add_library(IrrCryEditorScene2D STATIC
        src/engine/Scene2DService.h src/engine/Scene2DService.cpp
        src/engine/TileMap2D.h src/engine/TileMap2D.cpp
        src/scene2d/SpriteAtlas.h src/scene2d/SpriteAtlas.cpp)
    target_include_directories(IrrCryEditorScene2D PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorScene2D PUBLIC IrrCryEditorCore IrrCryEditorSpriteAnimation)
irrcry_configure_target(IrrCryEditorScene2D)

add_library(IrrCryEditorUpscalingCore STATIC
    src/graphics/upscaling/TemporalUpscaler.h src/graphics/upscaling/TemporalUpscaler.cpp
    src/graphics/upscaling/GlPboInterop.h src/graphics/upscaling/GlPboInterop.cpp
    src/graphics/upscaling/CudaSm30NrBackend.h src/graphics/upscaling/CudaSm30NrBackend.cpp
    src/graphics/upscaling/CudaSm30PboRing.h src/graphics/upscaling/CudaSm30PboRing.cpp
    src/graphics/upscaling/ZcrSfpPipeline.h src/graphics/upscaling/ZcrSfpPipeline.cpp
    src/graphics/upscaling/AdaptiveCppRuntimeConfig.h src/graphics/upscaling/AdaptiveCppRuntimeConfig.cpp
    src/graphics/upscaling/AdaptiveCppTemporalKernelApi.h
    src/graphics/upscaling/AdaptiveCppKernelRuntime.h src/graphics/upscaling/AdaptiveCppKernelRuntime.cpp)
target_include_directories(IrrCryEditorUpscalingCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/opendlss-nr/cuda-compat/include")
target_link_libraries(IrrCryEditorUpscalingCore PUBLIC Threads::Threads)
target_compile_definitions(IrrCryEditorUpscalingCore PUBLIC IRRCRY_SYCL_INSTANT_SUBMISSION=$<BOOL:${IRRCRY_SYCL_INSTANT_SUBMISSION}>)
irrcry_configure_target(IrrCryEditorUpscalingCore)
if(UNIX AND NOT APPLE)
    target_link_libraries(IrrCryEditorUpscalingCore PRIVATE ${CMAKE_DL_LIBS})
endif()

# Vendor the standalone SM30 port without making CUDA a requirement for the
# editor. The host verification suite is portable; the actual CUDA DLL/SO is
# built only when IRRCRY_ENABLE_CUDA_SM30_NR is explicitly enabled.
if(IRRCRY_BUILD_CUDA_SM30_HOST_TESTS OR IRRCRY_ENABLE_CUDA_SM30_NR)
    set(DLSS5VK_BUILD_TESTS ${IRRCRY_BUILD_CUDA_SM30_HOST_TESTS} CACHE BOOL "" FORCE)
    set(DLSS5VK_BUILD_CUDA_SM30 ${IRRCRY_ENABLE_CUDA_SM30_NR} CACHE BOOL "" FORCE)
    add_subdirectory(third_party/opendlss-nr/cuda-compat
                     third_party/opendlss-nr/cuda-compat-build)
endif()

if(ENABLE_VIRTUAL_GEOMETRY)
    add_library(IrrCryEditorVirtualGeometry STATIC
        src/graphics/vgeom/VirtualGeometry.h src/graphics/vgeom/VirtualGeometry.cpp
        src/graphics/vgeom/MeshSimplifier.h src/graphics/vgeom/MeshSimplifier.cpp
        src/graphics/vgeom/VisibilityBufferRenderer.h src/graphics/vgeom/VisibilityBufferRenderer.cpp)
    target_include_directories(IrrCryEditorVirtualGeometry PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorVirtualGeometry PUBLIC IrrCryEditorAssetFormat IrrCryEditorCore)
    irrcry_configure_target(IrrCryEditorVirtualGeometry)
    target_compile_definitions(IrrCryEditorVirtualGeometry PUBLIC IRRCRY_ENABLE_GPU_VISIBILITY_BUFFER=1)
    add_executable(IrrCryEditorVGBaker tools/vg_baker/main.cpp)
    set_target_properties(IrrCryEditorVGBaker PROPERTIES OUTPUT_NAME "irrcry-vg-baker")
    target_link_libraries(IrrCryEditorVGBaker PRIVATE IrrCryEditorVirtualGeometry)
    irrcry_configure_target(IrrCryEditorVGBaker)
endif()

if(ENABLE_GL_UPSCALING_OPENDLSS5_SYCL)
    find_program(ACPP_EXECUTABLE NAMES acpp REQUIRED)
    set(_acpp_source "${CMAKE_CURRENT_SOURCE_DIR}/src/graphics/upscaling/AdaptiveCppTemporalKernel.cpp")
    set(_acpp_output "${CMAKE_CURRENT_BINARY_DIR}/IrrCryEditorSyclUpscale${CMAKE_SHARED_LIBRARY_SUFFIX}")
    add_custom_command(OUTPUT "${_acpp_output}"
        COMMAND "${ACPP_EXECUTABLE}" -std=c++20 -O3 "--acpp-targets=${ACPP_TARGETS}"
                "-DIRRCRY_SYCL_INSTANT_SUBMISSION=$<BOOL:${IRRCRY_SYCL_INSTANT_SUBMISSION}>"
                -shared "${_acpp_source}" -o "${_acpp_output}"
        DEPENDS "${_acpp_source}" VERBATIM COMMENT "Building optional AdaptiveCpp temporal upscaling kernel")
    add_custom_target(IrrCryEditorSyclUpscale ALL DEPENDS "${_acpp_output}")
endif()

# -----------------------------------------------------------------------------
# 2. Physics layer (Qt-free and Irrlicht-free)
# -----------------------------------------------------------------------------
add_library(IrrCryEditorPhysicsCore STATIC
    src/physics/PhysicsTypes.h
    src/physics/PhysicsModule.h
    src/physics/PhysicsModule.cpp
)
target_include_directories(IrrCryEditorPhysicsCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(IrrCryEditorPhysicsCore PUBLIC IrrCryEditorCore)
irrcry_configure_target(IrrCryEditorPhysicsCore)

if(IRRCRY_ENABLE_PHYSICS_3D)
    add_library(IrrCryEditorPhysics3D STATIC
        src/physics/Physics3DWorld.h
        src/physics/Physics3DWorld.cpp
    )
    target_include_directories(IrrCryEditorPhysics3D PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorPhysics3D PUBLIC IrrCryEditorPhysicsCore)
    if(IRRCRY_JOLT_AVAILABLE AND TARGET Jolt)
        target_compile_definitions(IrrCryEditorPhysics3D PUBLIC IRRCRY_HAS_JOLT=1)
        target_link_libraries(IrrCryEditorPhysics3D PUBLIC Jolt)
    else()
        target_compile_definitions(IrrCryEditorPhysics3D PUBLIC IRRCRY_HAS_JOLT=0)
    endif()
    irrcry_configure_target(IrrCryEditorPhysics3D)
endif()

if(IRRCRY_ENABLE_PHYSICS_2D)
    add_library(IrrCryEditorPhysics2D STATIC
        src/physics/Physics2DWorld.h
        src/physics/Physics2DWorld.cpp
    )
    target_include_directories(IrrCryEditorPhysics2D PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorPhysics2D PUBLIC IrrCryEditorPhysicsCore)
    if(IRRCRY_BOX2D_AVAILABLE AND TARGET box2d::box2d)
        target_compile_definitions(IrrCryEditorPhysics2D PUBLIC IRRCRY_HAS_BOX2D=1 IRRCRY_BOX2D_AT_LEAST_3_1=${IRRCRY_BOX2D_AT_LEAST_3_1})
        target_link_libraries(IrrCryEditorPhysics2D PUBLIC box2d::box2d)
    elseif(IRRCRY_BOX2D_AVAILABLE AND TARGET box2d)
        target_compile_definitions(IrrCryEditorPhysics2D PUBLIC IRRCRY_HAS_BOX2D=1 IRRCRY_BOX2D_AT_LEAST_3_1=${IRRCRY_BOX2D_AT_LEAST_3_1})
        target_link_libraries(IrrCryEditorPhysics2D PUBLIC box2d)
    else()
        target_compile_definitions(IrrCryEditorPhysics2D PUBLIC IRRCRY_HAS_BOX2D=0)
    endif()
    irrcry_configure_target(IrrCryEditorPhysics2D)
endif()

# -----------------------------------------------------------------------------
# 3. Qt-free graph model, serializer, validator and evaluator
# -----------------------------------------------------------------------------
add_library(IrrCryEditorGraph STATIC
    src/graph/GraphValue.h
    src/graph/GraphValue.cpp
    src/graph/GraphModel.h
    src/graph/GraphModel.cpp
    src/graph/NodeRegistry.h
    src/graph/NodeRegistry.cpp
    src/graph/GraphSerializer.h
    src/graph/GraphSerializer.cpp
    src/graph/GraphCompiler.h
    src/graph/GraphCompiler.cpp
    src/graph/GraphEvaluator.h
    src/graph/GraphEvaluator.cpp
    src/graph/nodes/CoreNodes.cpp
    src/graph/nodes/AdvancedMathNodes.cpp
    src/graph/nodes/AdvancedGeometryNodes.cpp
    src/graph/nodes/ColorMathNodes.cpp
    src/graph/nodes/TimeNodes.cpp
    src/graph/nodes/SceneNodes.cpp
    src/graph/nodes/GameplayNodes.cpp
    src/graph/nodes/Nodes2D.cpp
    src/graph/nodes/PhysicsNodes.cpp
)
target_include_directories(IrrCryEditorGraph PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(IrrCryEditorGraph PUBLIC IrrCryEditorCore)
if(TARGET IrrCryEditorEvents)
    target_link_libraries(IrrCryEditorGraph PUBLIC IrrCryEditorEvents)
    target_compile_definitions(IrrCryEditorGraph PUBLIC IRRCRY_HAS_EVENTS=1)
else()
    target_compile_definitions(IrrCryEditorGraph PUBLIC IRRCRY_HAS_EVENTS=0)
endif()
irrcry_configure_target(IrrCryEditorGraph)

# -----------------------------------------------------------------------------
# 3a. Runtime modules. Each subsystem is a separate library so projects can
#     link only the services they actually use (and legacy builds stay small).
# -----------------------------------------------------------------------------
set(IRRCRY_RUNTIME_MODULE_TARGETS)
function(irrcry_add_runtime_module target_name source_file)
    add_library(${target_name} STATIC ${source_file})
    target_include_directories(${target_name} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(${target_name} PUBLIC cxx_std_20)
    target_link_libraries(${target_name} PUBLIC IrrCryEditorCore)
    irrcry_configure_target(${target_name})
    list(APPEND IRRCRY_RUNTIME_MODULE_TARGETS ${target_name})
    set(IRRCRY_RUNTIME_MODULE_TARGETS "${IRRCRY_RUNTIME_MODULE_TARGETS}" PARENT_SCOPE)
endfunction()

if(IRRCRY_ENABLE_INPUT)
    irrcry_add_runtime_module(IrrCryEditorInput src/runtime/InputSystem.cpp)
    if(TARGET IrrCryEditorEvents)
        target_link_libraries(IrrCryEditorInput PUBLIC IrrCryEditorEvents)
        target_compile_definitions(IrrCryEditorInput PUBLIC IRRCRY_HAS_EVENTS=1)
    else()
        target_compile_definitions(IrrCryEditorInput PUBLIC IRRCRY_HAS_EVENTS=0)
    endif()
endif()
if(IRRCRY_ENABLE_ASSETS)
    find_package(Threads REQUIRED)
    irrcry_add_runtime_module(IrrCryEditorAssets src/runtime/AssetManager.cpp)
    target_link_libraries(IrrCryEditorAssets PUBLIC Threads::Threads IrrCryEditorAssetFormat)
endif()
add_library(IrrCryEditorTimeline STATIC
    src/engine/TrackViewService.h src/engine/TrackViewService.cpp
    src/engine/EnvironmentSettings.h
    src/engine/EnvironmentPreset.h src/engine/EnvironmentPreset.cpp)
target_include_directories(IrrCryEditorTimeline PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(IrrCryEditorTimeline PUBLIC cxx_std_20)
target_link_libraries(IrrCryEditorTimeline PUBLIC IrrCryEditorCore)
irrcry_configure_target(IrrCryEditorTimeline)

if(IRRCRY_ENABLE_ANIMATION)
    add_library(IrrCryEditorAnimation STATIC
        src/runtime/AnimationStateMachine.cpp src/runtime/AnimationStateMachine.h
    )
    if(IRRCRY_ENABLE_ADVANCED_ANIMATION)
        target_sources(IrrCryEditorAnimation PRIVATE src/runtime/AdvancedAnimation.cpp src/runtime/AdvancedAnimation.h)
        target_compile_definitions(IrrCryEditorAnimation PUBLIC IRRCRY_HAS_ADVANCED_ANIMATION=1)
    else()
        target_compile_definitions(IrrCryEditorAnimation PUBLIC IRRCRY_HAS_ADVANCED_ANIMATION=0)
    endif()
    target_include_directories(IrrCryEditorAnimation PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorAnimation PUBLIC cxx_std_20)
    target_link_libraries(IrrCryEditorAnimation PUBLIC IrrCryEditorCore)
    irrcry_configure_target(IrrCryEditorAnimation)
    list(APPEND IRRCRY_RUNTIME_MODULE_TARGETS IrrCryEditorAnimation)
endif()

if(IRRCRY_ENABLE_PREFABS)
    add_library(IrrCryEditorPrefab STATIC src/prefab/PrefabSystem.cpp src/prefab/PrefabSystem.h)
    target_include_directories(IrrCryEditorPrefab PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorPrefab PUBLIC cxx_std_20)
    target_link_libraries(IrrCryEditorPrefab PUBLIC IrrCryEditorCore)
    irrcry_configure_target(IrrCryEditorPrefab)
endif()

if(IRRCRY_ENABLE_WORLD_TOOLS)
    add_library(IrrCryEditorWorldTools STATIC src/world_tools/WorldAuthoring.cpp src/world_tools/WorldAuthoring.h)
    target_include_directories(IrrCryEditorWorldTools PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorWorldTools PUBLIC cxx_std_20)
    target_link_libraries(IrrCryEditorWorldTools PUBLIC IrrCryEditorCore)
    irrcry_configure_target(IrrCryEditorWorldTools)
endif()

if(IRRCRY_ENABLE_DIAGNOSTICS)
    add_library(IrrCryEditorDiagnostics STATIC
        src/diagnostics/FrameDebugger.cpp src/diagnostics/FrameDebugger.h
        src/diagnostics/CrashReporter.cpp src/diagnostics/CrashReporter.h
        src/diagnostics/OpenGlTimestampQueries.cpp src/diagnostics/OpenGlTimestampQueries.h
    )
    target_include_directories(IrrCryEditorDiagnostics PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorDiagnostics PUBLIC cxx_std_20)
    target_link_libraries(IrrCryEditorDiagnostics PUBLIC IrrCryEditorCore)
    irrcry_configure_target(IrrCryEditorDiagnostics)
endif()
if(IRRCRY_ENABLE_AI_NAV)
    irrcry_add_runtime_module(IrrCryEditorNavigation src/runtime/NavigationGrid.cpp)
endif()
if(IRRCRY_ENABLE_VFX)
    irrcry_add_runtime_module(IrrCryEditorVFX src/runtime/ParticleSystem.cpp)
endif()
if(IRRCRY_ENABLE_SAVE_LOAD)
    irrcry_add_runtime_module(IrrCryEditorSaveLoad src/runtime/SaveArchive.cpp)
endif()
if(IRRCRY_ENABLE_LOCALIZATION)
    irrcry_add_runtime_module(IrrCryEditorLocalization src/runtime/Localization.cpp)
endif()
if(IRRCRY_ENABLE_RUNTIME_UI)
    irrcry_add_runtime_module(IrrCryEditorRuntimeUI src/runtime/RuntimeUI.cpp)
    target_link_libraries(IrrCryEditorRuntimeUI PUBLIC IrrCryEditorAssetFormat)
endif()
if(IRRCRY_ENABLE_CONSOLE)
    irrcry_add_runtime_module(IrrCryEditorConsole src/runtime/RuntimeConsole.cpp)
endif()
# The profiler API is always present so subsystem instrumentation never creates
# unresolved symbols. The option only controls whether scopes collect samples.
add_library(IrrCryEditorProfiler STATIC src/runtime/Profiler.cpp src/runtime/Profiler.h)
target_include_directories(IrrCryEditorProfiler PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(IrrCryEditorProfiler PUBLIC cxx_std_20)
target_link_libraries(IrrCryEditorProfiler PUBLIC IrrCryEditorCore)
target_compile_definitions(IrrCryEditorProfiler PUBLIC IRCRY_PROFILER_ENABLED=$<BOOL:${IRRCRY_ENABLE_PROFILER}>)
irrcry_configure_target(IrrCryEditorProfiler)

if(IRRCRY_ENABLE_OPEN_WORLD)
    find_package(Threads REQUIRED)
    add_library(IrrCryEditorOpenWorld STATIC
        src/jobs/JobSystem.cpp src/jobs/JobSystem.h
        src/jobs/FrameArena.cpp src/jobs/FrameArena.h
        src/streaming/WorldStreaming.cpp src/streaming/WorldStreaming.h
        src/streaming/WorldManifest.cpp src/streaming/WorldManifest.h
        src/streaming/AsyncIoRing.cpp src/streaming/AsyncIoRing.h
        src/streaming/PhysicsStreaming.cpp src/streaming/PhysicsStreaming.h
        src/streaming/OpenWorldRuntime.cpp src/streaming/OpenWorldRuntime.h
        src/graphics/sort/RenderSort.cpp src/graphics/sort/RenderSort.h
        src/graphics/sort/FrustumCulling.cpp src/graphics/sort/FrustumCulling.h
        src/graphics/sort/FrustumCullingScalar.cpp src/graphics/sort/FrustumCullingSSE2.cpp
        src/graphics/foliage/Foliage.cpp src/graphics/foliage/Foliage.h
        src/runtime/AITickScheduler.cpp src/runtime/AITickScheduler.h
        $<$<BOOL:${IRRCRY_ENABLE_CSSP_SCHEDULER}>:src/streaming/cssp/ChronoStrideScheduler.cpp>
        $<$<BOOL:${IRRCRY_ENABLE_CSSP_SCHEDULER}>:src/streaming/cssp/ChronoStrideScheduler.h>
        $<$<BOOL:${IRRCRY_ENABLE_CSSP_SCHEDULER}>:src/streaming/cssp/CsspEntitySync.cpp>
        $<$<BOOL:${IRRCRY_ENABLE_CSSP_SCHEDULER}>:src/streaming/cssp/CsspEntitySync.h>
        $<$<BOOL:${IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE}>:src/graphics/lighting/InstantRadianceCache.cpp>
        $<$<BOOL:${IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE}>:src/graphics/lighting/InstantRadianceCache.h>
    )
    target_include_directories(IrrCryEditorOpenWorld PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorOpenWorld PUBLIC cxx_std_20)
    target_compile_definitions(IrrCryEditorOpenWorld PUBLIC
        IRRCRY_ENABLE_CSSP_SCHEDULER=$<BOOL:${IRRCRY_ENABLE_CSSP_SCHEDULER}>
        IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE=$<BOOL:${IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE}>)
    target_link_libraries(IrrCryEditorOpenWorld PUBLIC IrrCryEditorCore IrrCryEditorAssetFormat Threads::Threads)
    if(IRRCRY_ENABLE_AVX_KERNELS)
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|X86|x86)$" OR MSVC)
            target_sources(IrrCryEditorOpenWorld PRIVATE src/graphics/sort/FrustumCullingAVX.cpp)
            target_compile_definitions(IrrCryEditorOpenWorld PRIVATE IRRCRY_HAS_AVX_KERNELS=1)
            if(MSVC)
                set_source_files_properties(src/graphics/sort/FrustumCullingAVX.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX")
            elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
                set_source_files_properties(src/graphics/sort/FrustumCullingAVX.cpp PROPERTIES COMPILE_OPTIONS "-mavx")
            else()
                message(FATAL_ERROR "IRRCRY_ENABLE_AVX_KERNELS is unsupported by this compiler")
            endif()
            message(STATUS "Optional AVX frustum culling kernel enabled; runtime CPUID+OSXSAVE dispatch remains active and AVX2 is not used")
        else()
            message(FATAL_ERROR "IRRCRY_ENABLE_AVX_KERNELS requires an x86 target")
        endif()
    endif()
    irrcry_configure_target(IrrCryEditorOpenWorld)
    list(APPEND IRRCRY_RUNTIME_MODULE_TARGETS IrrCryEditorOpenWorld)
endif()

# -----------------------------------------------------------------------------
# Revision 11: shared script binding bridge, .eclass graph classes with
# dual-target codegen, native GameScripts hot-reload modules, the Lua 5.4
# backend, CSSP-driven script ticking, and the .elevel/.elbin level formats.
# -----------------------------------------------------------------------------
# Lua 5.4 SDK discovery for the script backend; degrades with a warning.
set(IRRCRY_HAVE_LUA OFF)
if(IRRCRY_ENABLE_SCRIPTING_LUA)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(IRRCRY_LUA QUIET IMPORTED_TARGET lua5.4)
    endif()
    if(TARGET PkgConfig::IRRCRY_LUA)
        set(IRRCRY_HAVE_LUA ON)
    else()
        find_path(LUA_INCLUDE_DIR lua.h)
        find_path(LUA_MULTIARCH_INCLUDE_DIR lua5.4-deb-multiarch.h)
        find_library(LUA_LIBRARY NAMES lua5.4 lua-5.4 lua)
        if(LUA_INCLUDE_DIR AND LUA_LIBRARY)
            set(IRRCRY_HAVE_LUA ON)
        endif()
    endif()
    if(NOT IRRCRY_HAVE_LUA)
        message(WARNING "IrrCry Rev. 11 Lua backend is disabled: no Lua 5.4 SDK (lua.h + liblua5.4) was found. Install liblua5.4-dev or set LUA_INCLUDE_DIR/LUA_LIBRARY; the rest of the scripting pipeline (bindings, .eclass codegen, native modules, .elevel/.elbin) builds without it.")
    else()
        message(STATUS "IrrCry Rev. 11 Lua 5.4 script backend enabled")
    endif()
endif()

if(IRRCRY_ENABLE_LEVEL_FORMAT OR IRRCRY_ENABLE_GRAPH_CLASSES OR IRRCRY_ENABLE_SCRIPTING_LUA OR IRRCRY_ENABLE_HOT_RELOAD_SCRIPTS)
    if(NOT IRRCRY_ENABLE_CSSP_SCHEDULER OR NOT TARGET IrrCryEditorOpenWorld)
        message(STATUS "Rev. 11 scripting/level modules require the CSSP scheduler; skipping them")
    elseif(NOT TARGET IrrCryEditorProject)
        message(STATUS "Rev. 11 scripting/level modules require the project format; skipping them")
    else()
        add_library(IrrCryEditorScripting STATIC
            src/scripting/ScriptBindingRegistry.cpp src/scripting/ScriptBindingRegistry.h
            src/scripting/EClass.cpp src/scripting/EClass.h
            src/scripting/ScriptTickScheduler.cpp src/scripting/ScriptTickScheduler.h
            $<$<BOOL:${IRRCRY_ENABLE_HOT_RELOAD_SCRIPTS}>:src/scripting/NativeScriptRuntime.cpp>
            $<$<BOOL:${IRRCRY_ENABLE_HOT_RELOAD_SCRIPTS}>:src/scripting/NativeScriptRuntime.h>
            $<$<BOOL:${IRRCRY_HAVE_LUA}>:src/scripting/LuaRuntime.cpp>
            $<$<BOOL:${IRRCRY_HAVE_LUA}>:src/scripting/LuaRuntime.h>)
        target_include_directories(IrrCryEditorScripting PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_link_libraries(IrrCryEditorScripting PUBLIC
            IrrCryEditorCore IrrCryEditorAssetFormat IrrCryEditorEvents IrrCryEditorOpenWorld)
        target_compile_definitions(IrrCryEditorScripting PUBLIC
            IRRCRY_HAVE_LUA=$<BOOL:${IRRCRY_HAVE_LUA}>)
        if(IRRCRY_HAVE_LUA)
            if(TARGET PkgConfig::IRRCRY_LUA)
                target_link_libraries(IrrCryEditorScripting PUBLIC PkgConfig::IRRCRY_LUA)
            else()
                target_include_directories(IrrCryEditorScripting PUBLIC "${LUA_INCLUDE_DIR}")
                if(LUA_MULTIARCH_INCLUDE_DIR)
                    # Debian's lua5.4 headers pull in a multiarch config header.
                    target_include_directories(IrrCryEditorScripting PUBLIC "${LUA_MULTIARCH_INCLUDE_DIR}")
                endif()
                target_link_libraries(IrrCryEditorScripting PUBLIC "${LUA_LIBRARY}")
            endif()
        endif()
        if(IRRCRY_ENABLE_HOT_RELOAD_SCRIPTS)
            target_compile_definitions(IrrCryEditorScripting PUBLIC IRRCRY_ENABLE_HOT_RELOAD_SCRIPTS=1)
            if(UNIX AND CMAKE_DL_LIBS)
                target_link_libraries(IrrCryEditorScripting PUBLIC ${CMAKE_DL_LIBS})
            endif()
        else()
            target_compile_definitions(IrrCryEditorScripting PUBLIC IRRCRY_ENABLE_HOT_RELOAD_SCRIPTS=0)
        endif()
        irrcry_configure_target(IrrCryEditorScripting)
        list(APPEND IRRCRY_RUNTIME_MODULE_TARGETS IrrCryEditorScripting)

        if(IRRCRY_ENABLE_LEVEL_FORMAT)
            add_library(IrrCryEditorLevel STATIC
                src/level/ELevel.cpp src/level/ELevel.h
                src/level/Elbin.cpp src/level/Elbin.h)
            target_include_directories(IrrCryEditorLevel PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
            target_compile_definitions(IrrCryEditorLevel PUBLIC IRRCRY_HAVE_LEVEL_FORMAT=1)
            target_link_libraries(IrrCryEditorLevel PUBLIC IrrCryEditorScripting IrrCryEditorEvents)
            # Required LZ4 plus optional Zstd chunk codecs for .elbin, discovered like the .easset codecs.
            set(IRRCRY_LEVEL_CODEC_AVAILABLE OFF)
            set(IRRCRY_LEVEL_LZ4_AVAILABLE OFF)
            find_package(PkgConfig QUIET)
            if(PKG_CONFIG_FOUND)
                pkg_check_modules(IRRCRY_LEVEL_LZ4 QUIET IMPORTED_TARGET liblz4)
                pkg_check_modules(IRRCRY_LEVEL_ZSTD QUIET IMPORTED_TARGET libzstd)
            endif()
            if(TARGET PkgConfig::IRRCRY_LEVEL_LZ4)
                set(IRRCRY_LEVEL_CODEC_AVAILABLE ON)
                set(IRRCRY_LEVEL_LZ4_AVAILABLE ON)
                target_link_libraries(IrrCryEditorLevel PRIVATE PkgConfig::IRRCRY_LEVEL_LZ4)
                target_compile_definitions(IrrCryEditorLevel PRIVATE IRRCRY_LEVEL_HAVE_LZ4=1)
            else()
                find_path(IRRCRY_LEVEL_LZ4_INCLUDE_DIR lz4.h)
                find_library(IRRCRY_LEVEL_LZ4_LIBRARY NAMES lz4 liblz4)
                if(IRRCRY_LEVEL_LZ4_INCLUDE_DIR AND IRRCRY_LEVEL_LZ4_LIBRARY)
                    set(IRRCRY_LEVEL_CODEC_AVAILABLE ON)
                    set(IRRCRY_LEVEL_LZ4_AVAILABLE ON)
                    target_include_directories(IrrCryEditorLevel PRIVATE "${IRRCRY_LEVEL_LZ4_INCLUDE_DIR}")
                    target_link_libraries(IrrCryEditorLevel PRIVATE "${IRRCRY_LEVEL_LZ4_LIBRARY}")
                    target_compile_definitions(IrrCryEditorLevel PRIVATE IRRCRY_LEVEL_HAVE_LZ4=1)
                else()
                    message(STATUS "IrrCry .elbin LZ4 chunk compression unavailable (liblz4 not found)")
                endif()
            endif()
            if(TARGET PkgConfig::IRRCRY_LEVEL_ZSTD)
                set(IRRCRY_LEVEL_CODEC_AVAILABLE ON)
                target_link_libraries(IrrCryEditorLevel PRIVATE PkgConfig::IRRCRY_LEVEL_ZSTD)
                target_compile_definitions(IrrCryEditorLevel PRIVATE IRRCRY_LEVEL_HAVE_ZSTD=1)
            else()
                find_path(IRRCRY_LEVEL_ZSTD_INCLUDE_DIR zstd.h)
                find_library(IRRCRY_LEVEL_ZSTD_LIBRARY NAMES zstd libzstd)
                if(IRRCRY_LEVEL_ZSTD_INCLUDE_DIR AND IRRCRY_LEVEL_ZSTD_LIBRARY)
                    set(IRRCRY_LEVEL_CODEC_AVAILABLE ON)
                    target_include_directories(IrrCryEditorLevel PRIVATE "${IRRCRY_LEVEL_ZSTD_INCLUDE_DIR}")
                    target_link_libraries(IrrCryEditorLevel PRIVATE "${IRRCRY_LEVEL_ZSTD_LIBRARY}")
                    target_compile_definitions(IrrCryEditorLevel PRIVATE IRRCRY_LEVEL_HAVE_ZSTD=1)
                else()
                    message(STATUS "IrrCry .elbin Zstd chunk compression unavailable (libzstd not found)")
                endif()
            endif()
            irrcry_configure_target(IrrCryEditorLevel)
            list(APPEND IRRCRY_RUNTIME_MODULE_TARGETS IrrCryEditorLevel)
        endif()
    endif()
endif()

# Full product builds must not silently fall back to raw-only containers or omit Lua.
# Headless tests and dependency-light developer tools can leave this gate OFF.
if(IRRCRY_REQUIRE_PRODUCT_SDKS)
    if(NOT IRRCRY_ENABLE_SCRIPTING_LUA OR NOT IRRCRY_HAVE_LUA)
        message(FATAL_ERROR
            "IRRCRY_REQUIRE_PRODUCT_SDKS=ON requires the Lua 5.4 backend and SDK. "
            "Install Lua 5.4 (headers + library) or disable the full-product gate for headless tests.")
    endif()
    if(NOT IRRCRY_ENABLE_LEVEL_FORMAT OR NOT IRRCRY_EASSET_LZ4_AVAILABLE OR NOT IRRCRY_LEVEL_LZ4_AVAILABLE)
        message(FATAL_ERROR
            "IRRCRY_REQUIRE_PRODUCT_SDKS=ON requires .elevel/.elbin and linked LZ4 support in both .easset and .elbin targets. Zstd remains optional; zlib is not implemented in this source snapshot.")
    endif()
    message(STATUS "IrrCry full-product SDK contract satisfied: Lua 5.4 + LZ4 (.easset and .elbin)")
endif()

# Runtime subsystems publish stable profiler scopes. Profiler itself becomes a
# no-op when IRRCRY_ENABLE_PROFILER=OFF, preserving a clean optional build.
foreach(_profiled_target
    IrrCryEditorEvents IrrCryEditorInput IrrCryEditorAssets IrrCryEditorAnimation IrrCryEditorNavigation
    IrrCryEditorRuntimeUI IrrCryEditorPhysicsCore IrrCryEditorPhysics3D IrrCryEditorPhysics2D IrrCryEditorOpenWorld
    IrrCryEditorGraph IrrCryEditorVFX)
    if(TARGET ${_profiled_target})
        target_link_libraries(${_profiled_target} PUBLIC IrrCryEditorProfiler)
    endif()
endforeach()

add_library(IrrCryEditorRuntime INTERFACE)
if(IRRCRY_RUNTIME_MODULE_TARGETS)
    target_link_libraries(IrrCryEditorRuntime INTERFACE ${IRRCRY_RUNTIME_MODULE_TARGETS})
endif()
target_include_directories(IrrCryEditorRuntime INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(TARGET IrrCryEditorNvidiaGL33)
    target_link_libraries(IrrCryEditorRuntime INTERFACE IrrCryEditorNvidiaGL33)
endif()

# Audio control layer is independent of Irrlicht. When disabled, the same API
# remains available through a null backend so headless/server builds still link.
add_library(IrrCryEditorAudio STATIC src/engine/AudioService.cpp)
target_include_directories(IrrCryEditorAudio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(IrrCryEditorAudio PUBLIC cxx_std_20)
target_link_libraries(IrrCryEditorAudio PUBLIC IrrCryEditorCore)
if(IRRCRY_ENABLE_AUDIO)
    target_compile_definitions(IrrCryEditorAudio PUBLIC IRRCRY_ENABLE_AUDIO=1)
    if(WIN32)
        target_link_libraries(IrrCryEditorAudio PUBLIC winmm)
    endif()
else()
    target_compile_definitions(IrrCryEditorAudio PUBLIC IRRCRY_ENABLE_AUDIO=0)
endif()
irrcry_configure_target(IrrCryEditorAudio)
if(TARGET IrrCryEditorProfiler)
    target_link_libraries(IrrCryEditorAudio PUBLIC IrrCryEditorProfiler)
endif()

# Optional render-side feature bundles. These are isolated Qt-free static
# modules; the feature-plugin registry decides whether a target is linked into
# the editor and/or exported game.
if(IRRCRY_PLUGIN_SHADOW_MESH OR IRRCRY_PLUGIN_MULTI_MESH_INSTANCING)
    add_library(IrrCryEditorRenderUtilities STATIC)
    if(IRRCRY_PLUGIN_SHADOW_MESH)
        target_sources(IrrCryEditorRenderUtilities PRIVATE src/render/ShadowMesh.h src/render/ShadowMesh.cpp)
    endif()
    if(IRRCRY_PLUGIN_MULTI_MESH_INSTANCING)
        target_sources(IrrCryEditorRenderUtilities PRIVATE src/render/MultiMeshPool.h src/render/MultiMeshPool.cpp)
    endif()
    target_include_directories(IrrCryEditorRenderUtilities PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorRenderUtilities PUBLIC cxx_std_20)
    target_link_libraries(IrrCryEditorRenderUtilities PUBLIC IrrCryEditorCore)
    target_compile_definitions(IrrCryEditorRenderUtilities PUBLIC
        IRRCRY_PLUGIN_SHADOW_MESH=$<BOOL:${IRRCRY_PLUGIN_SHADOW_MESH}>
        IRRCRY_PLUGIN_MULTI_MESH_INSTANCING=$<BOOL:${IRRCRY_PLUGIN_MULTI_MESH_INSTANCING}>)
    irrcry_configure_target(IrrCryEditorRenderUtilities)
endif()

# Cross-domain editor authoring systems. These Qt-free models power the
# CryDesigner, vegetation, material/particle, animation, AI and ACE workflows;
# the desktop UI is a client of these same serializable documents.
if(TARGET IrrCryEditorWorldTools AND TARGET IrrCryEditorMaterial AND TARGET IrrCryEditorVFX AND TARGET IrrCryEditorAnimation)
    add_library(IrrCryEditorAuthoring STATIC
        src/authoring/DesignerMesh.h src/authoring/DesignerMesh.cpp
        src/authoring/WorldAuthoring.h src/authoring/WorldAuthoring.cpp
        src/authoring/AssetAuthoring.h src/authoring/AssetAuthoring.cpp
        src/authoring/AIWorkflows.h src/authoring/AIWorkflows.cpp
        src/authoring/CharacterAuthoring.h src/authoring/CharacterAuthoring.cpp
        src/authoring/AudioControls.h src/authoring/AudioControls.cpp
    )
    target_include_directories(IrrCryEditorAuthoring PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorAuthoring PUBLIC cxx_std_20)
    target_link_libraries(IrrCryEditorAuthoring PUBLIC
        IrrCryEditorCore IrrCryEditorGraph IrrCryEditorWorldTools
        IrrCryEditorMaterial IrrCryEditorVFX IrrCryEditorAnimation)
    irrcry_configure_target(IrrCryEditorAuthoring)
endif()

if(IRRCRY_ENABLE_NETWORKING)
    add_library(IrrCryEditorNetwork STATIC src/network/UdpSocket.cpp)
    target_include_directories(IrrCryEditorNetwork PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_features(IrrCryEditorNetwork PUBLIC cxx_std_20)
    irrcry_configure_target(IrrCryEditorNetwork)
    if(WIN32)
        target_link_libraries(IrrCryEditorNetwork PUBLIC ws2_32)
    endif()
endif()

# -----------------------------------------------------------------------------
# 4. Irrlicht-backed engine library (no Qt dependency)
# -----------------------------------------------------------------------------
if(IRRCRY_BUILD_ENGINE)
    if(NOT IRRCRY_ENABLE_PHYSICS_3D OR NOT IRRCRY_ENABLE_PHYSICS_2D)
        message(FATAL_ERROR "IRRCRY_BUILD_ENGINE currently requires both IRRCRY_ENABLE_PHYSICS_3D and IRRCRY_ENABLE_PHYSICS_2D. Build standalone runtime modules with either physics target disabled.")
    endif()
    include(cmake/Dependencies/Irrlicht185.cmake)

    add_library(IrrCryEditorEngine STATIC
        src/engine/IrrlichtSceneService.h
        src/engine/IrrlichtSceneService.cpp
        src/engine/IrrlichtPhysicsBridge.h
        src/engine/IrrlichtPhysicsBridge.cpp
        src/engine/IrrlichtOpenWorldRenderer.h
        src/engine/IrrlichtOpenWorldRenderer.cpp
        src/engine/CameraController.h
        src/engine/CameraController.cpp
        src/engine/TerrainService.h
        src/engine/TerrainService.cpp
        src/engine/PhysicsService.h
        src/engine/PhysicsService.cpp
        src/engine/AIService.h
        src/engine/AIService.cpp
        src/engine/AudioService.h
    )
    target_include_directories(IrrCryEditorEngine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorEngine PUBLIC
        IrrCryEditorCore
        IrrCryEditorBuildPipeline
        IrrCryEditorPlugins
        IrrCryEditorGraph
        IrrCryEditorPhysics3D
        IrrCryEditorPhysics2D
        IrrCryEditorRuntime
        IrrCryEditorTimeline
        IrrCryEditorScene2D
        IrrCryEditorAudio
        IrrCryEditorAssetFormat
        Irrlicht::Irrlicht
    )
    # Optional upscaling/NR core. CUDA is loaded dynamically; the classic
    # OpenGL 2.1/3.3 renderer and CPU temporal fallback remain independent.
    target_link_libraries(IrrCryEditorEngine PUBLIC IrrCryEditorUpscalingCore)
    if(ENABLE_GL_UPSCALING_OPENDLSS5_SYCL AND TARGET IrrCryEditorSyclUpscale)
        add_dependencies(IrrCryEditorEngine IrrCryEditorSyclUpscale)
    endif()
    foreach(_rev8_target IrrCryEditorPrefab IrrCryEditorWorldTools IrrCryEditorDiagnostics IrrCryEditorAnimation)
        if(TARGET ${_rev8_target})
            target_link_libraries(IrrCryEditorEngine PUBLIC ${_rev8_target})
        endif()
    endforeach()
    if(TARGET IrrCryEditorAuthoring)
        target_link_libraries(IrrCryEditorEngine PUBLIC IrrCryEditorAuthoring)
    endif()
    if(IRRCRY_ENABLE_NETWORKING)
        target_link_libraries(IrrCryEditorEngine PUBLIC IrrCryEditorNetwork)
    endif()
    if(TARGET IrrCryEditorProject)
        target_link_libraries(IrrCryEditorEngine PUBLIC IrrCryEditorProject)
    endif()
    # Rev. 11 scripting and level formats (guarded in code by IRRCRY_HAVE_LEVEL_FORMAT).
    if(TARGET IrrCryEditorScripting)
        target_link_libraries(IrrCryEditorEngine PUBLIC IrrCryEditorScripting)
    endif()
    if(TARGET IrrCryEditorLevel)
        target_link_libraries(IrrCryEditorEngine PUBLIC IrrCryEditorLevel)
    endif()
    if(TARGET IrrCryEditorMaterial)
        target_link_libraries(IrrCryEditorEngine PUBLIC IrrCryEditorMaterial)
    endif()
    if(TARGET IrrCryEditorAnimatedMaterial)
        target_link_libraries(IrrCryEditorEngine PUBLIC IrrCryEditorAnimatedMaterial)
    endif()
    if(TARGET IrrCryEditorVirtualGeometry)
        target_link_libraries(IrrCryEditorEngine PUBLIC IrrCryEditorVirtualGeometry)
    endif()
    if(IRRCRY_ENABLE_SCRIPTING)
        target_compile_definitions(IrrCryEditorEngine PUBLIC IRRCRY_ENABLE_SCRIPTING=1)
    else()
        target_compile_definitions(IrrCryEditorEngine PUBLIC IRRCRY_ENABLE_SCRIPTING=0)
    endif()
    if(WIN32)
        target_compile_definitions(IrrCryEditorEngine PUBLIC
            WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE
        )
    endif()
    irrcry_configure_target(IrrCryEditorEngine)
endif()

# -----------------------------------------------------------------------------
# 5. Qt6 graph-editor UI and desktop editor (Developer Distribution)
#    The graph-editor library can be built without the complete desktop editor.
# -----------------------------------------------------------------------------
if(IRRCRY_BUILD_GRAPH_EDITOR)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)
    set(CMAKE_AUTOUIC ON)

    find_package(Qt6 6.12 REQUIRED COMPONENTS Widgets)
    if(COMMAND qt_standard_project_setup)
        qt_standard_project_setup()
    endif()

    add_library(IrrCryEditorGraphEditor STATIC
        src/editor/GraphItems.h
        src/editor/GraphItems.cpp
        src/editor/GraphEditorWidget.h
        src/editor/GraphEditorWidget.cpp
    )
    target_include_directories(IrrCryEditorGraphEditor PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorGraphEditor PUBLIC
        IrrCryEditorGraph
        Qt6::Widgets
    )
    irrcry_configure_target(IrrCryEditorGraphEditor)
endif()

# -----------------------------------------------------------------------------
# 3b. Optional UE/Unity/Godot-inspired feature plugin bundles
# -----------------------------------------------------------------------------
include(cmake/FeaturePlugins.cmake)
set(SUBSTANCE_SDK_ROOT "" CACHE PATH "Licensed Adobe Substance SDK root")
set(SCALEFORM_GFX_SDK_ROOT "" CACHE PATH "Licensed Scaleform GFx SDK root")
set(WWISE_SDK_ROOT "" CACHE PATH "Licensed Audiokinetic Wwise SDK root")
set(FMOD_SDK_ROOT "" CACHE PATH "Licensed FMOD Studio SDK root")
set(ADX2_SDK_ROOT "" CACHE PATH "Licensed CRI ADX2 SDK root")

irrcry_register_feature_plugin(ID Plugin_EnhancedInput OPTION IRRCRY_PLUGIN_ENHANCED_INPUT TYPE Runtime CATEGORY Input PHASE PreConfig DEFAULT ON DESCRIPTION "Input Actions, mapping contexts, triggers, modifiers and runtime remapping" TARGETS IrrCryEditorInput)
irrcry_register_feature_plugin(ID Plugin_JobSystem OPTION IRRCRY_PLUGIN_JOB_SYSTEM TYPE Runtime CATEGORY CPU-Threading PHASE Core DEFAULT ON DESCRIPTION "Work-stealing jobs, frame arenas, culling and streaming jobs" TARGETS IrrCryEditorOpenWorld)
irrcry_register_feature_plugin(ID Plugin_SoftAssetRef OPTION IRRCRY_PLUGIN_SOFT_ASSET_REF TYPE Runtime CATEGORY Asset-Pipeline PHASE Core DEFAULT ON DESCRIPTION "GUID soft references, redirects, project assets and prefab pipeline" TARGETS IrrCryEditorAssetDatabase IrrCryEditorAssetFormat)
irrcry_register_feature_plugin(ID Plugin_RenderResourceViewer OPTION IRRCRY_PLUGIN_RENDER_RESOURCE_VIEWER TYPE Editor CATEGORY Diagnostics PHASE Editor DEFAULT ON DESCRIPTION "Frame diagnostics, profiler and render-resource diagnostic foundations" TARGETS IrrCryEditorDiagnostics IrrCryEditorProfiler)
irrcry_register_feature_plugin(ID Plugin_ShaderWarmup OPTION IRRCRY_PLUGIN_SHADER_WARMUP TYPE Runtime CATEGORY Rendering PHASE PostConfig DEFAULT ON DESCRIPTION "Shader tier variants, warmup collections and persistent variant cache" TARGETS IrrCryEditorShaderLang)
irrcry_register_feature_plugin(ID Plugin_NvidiaGL33ShaderRuntime OPTION IRRCRY_PLUGIN_NVIDIA_GL33_SHADER_RUNTIME TYPE Runtime CATEGORY Rendering PHASE PostConfig DEFAULT ON DESCRIPTION "Single-worker shared-context GLSL 330 compile, deduplicated program registry and optional GL_ARB_get_program_binary cache" TARGETS IrrCryEditorNvidiaGL33)
irrcry_register_feature_plugin(ID Plugin_ShadowMesh OPTION IRRCRY_PLUGIN_SHADOW_MESH TYPE Runtime CATEGORY Rendering PHASE PostConfig DEFAULT ON DESCRIPTION "Position-only shadow mesh generation from indexed static geometry" TARGETS IrrCryEditorRenderUtilities)
irrcry_register_feature_plugin(ID Plugin_MultiMeshInstancing OPTION IRRCRY_PLUGIN_MULTI_MESH_INSTANCING TYPE Runtime CATEGORY Rendering PHASE PostConfig DEFAULT ON DESCRIPTION "Thread-safe multi-mesh instance pool with material grouping and diagnostics" TARGETS IrrCryEditorRenderUtilities)
irrcry_register_feature_plugin(ID Plugin_MaterialDesigner OPTION IRRCRY_PLUGIN_MATERIAL_DESIGNER TYPE Editor CATEGORY Material PHASE Editor DEFAULT ON DESCRIPTION "Material graph and shader compiler authoring pipeline" TARGETS IrrCryEditorMaterial IrrCryEditorShaderLang)
irrcry_register_feature_plugin(ID Plugin_ShaderInclude OPTION IRRCRY_PLUGIN_SHADER_INCLUDE TYPE Runtime CATEGORY Shader PHASE Core DEFAULT ON DESCRIPTION "Safe recursive shader include preprocessing and dependency tracking" TARGETS IrrCryEditorShaderLang)
irrcry_register_feature_plugin(ID Plugin_TileMapLayer OPTION IRRCRY_PLUGIN_TILE_MAP_LAYER TYPE Runtime CATEGORY 2D PHASE Core DEFAULT ON DESCRIPTION "TileMap grid runtime and per-cell collision navigation metadata" TARGETS IrrCryEditorScene2D)
irrcry_register_feature_plugin(ID Plugin_SpriteAtlasV2 OPTION IRRCRY_PLUGIN_SPRITE_ATLAS_V2 TYPE EditorRuntime CATEGORY 2D PHASE PostConfig DEFAULT ON DESCRIPTION "Sprite atlas packing and animated sprite runtime" TARGETS IrrCryEditorScene2D IrrCryEditorSpriteAnimation)
irrcry_register_feature_plugin(ID Plugin_PCGSplines OPTION IRRCRY_PLUGIN_PCG_SPLINES TYPE Editor CATEGORY World-Authoring PHASE OnDemand DEFAULT OFF DESCRIPTION "Opt-in spline and offline procedural world authoring" TARGETS IrrCryEditorWorldTools)
irrcry_register_feature_plugin(ID Plugin_AnimationModifiers OPTION IRRCRY_PLUGIN_ANIMATION_MODIFIERS TYPE Runtime CATEGORY Animation PHASE PostEngine DEFAULT OFF DESCRIPTION "Opt-in IK, pose, root-motion and animation modifier utilities" TARGETS IrrCryEditorAnimation)
irrcry_register_feature_plugin(ID Plugin_NavMeshAutoMerge OPTION IRRCRY_PLUGIN_NAVMESH_AUTO_MERGE TYPE Runtime CATEGORY AI-Navigation PHASE PostEngine DEFAULT OFF DESCRIPTION "Optional adjacent navigation polygon merge adapter" TARGETS IrrCryEditorNavigation)
irrcry_register_feature_plugin(ID Plugin_AudioRandomizer OPTION IRRCRY_PLUGIN_AUDIO_RANDOMIZER TYPE Runtime CATEGORY Audio PHASE PostConfig DEFAULT ON DESCRIPTION "Open audio backend and deterministic audio trigger randomization" TARGETS IrrCryEditorAudio IrrCryEditorScene2D)
irrcry_register_feature_plugin(ID Plugin_UIToolkit OPTION IRRCRY_PLUGIN_UI_TOOLKIT TYPE EditorRuntime CATEGORY UI PHASE OnDemand DEFAULT OFF DESCRIPTION "Optional retained-mode runtime UI toolkit" TARGETS IrrCryEditorRuntimeUI)
irrcry_register_feature_plugin(ID Plugin_Substance OPTION IRRCRY_PLUGIN_SUBSTANCE TYPE Editor CATEGORY Asset-Material PHASE OnDemand DEFAULT OFF SDK_REQUIRED SDK "${SUBSTANCE_SDK_ROOT}" DESCRIPTION "Licensed Substance archive graph and instance editor")
irrcry_register_feature_plugin(ID Plugin_ScaleformGFx OPTION IRRCRY_PLUGIN_SCALEFORM_GFX TYPE EditorRuntime CATEGORY UI PHASE OnDemand DEFAULT OFF SDK_REQUIRED SDK "${SCALEFORM_GFX_SDK_ROOT}" DESCRIPTION "Licensed Scaleform GFx runtime and editor adapter")
irrcry_register_feature_plugin(ID Plugin_Wwise OPTION IRRCRY_PLUGIN_WWISE TYPE EditorRuntime CATEGORY Audio PHASE OnDemand DEFAULT OFF SDK_REQUIRED SDK "${WWISE_SDK_ROOT}" DESCRIPTION "Licensed Wwise ACE audio middleware adapter")
irrcry_register_feature_plugin(ID Plugin_FMOD OPTION IRRCRY_PLUGIN_FMOD TYPE EditorRuntime CATEGORY Audio PHASE OnDemand DEFAULT OFF SDK_REQUIRED SDK "${FMOD_SDK_ROOT}" DESCRIPTION "Licensed FMOD Studio ACE audio middleware adapter")
irrcry_register_feature_plugin(ID Plugin_ADX2 OPTION IRRCRY_PLUGIN_ADX2 TYPE EditorRuntime CATEGORY Audio PHASE OnDemand DEFAULT OFF SDK_REQUIRED SDK "${ADX2_SDK_ROOT}" DESCRIPTION "Licensed CRI ADX2 ACE audio middleware adapter")
irrcry_register_feature_plugin(ID Plugin_CryLegacyTools OPTION IRRCRY_PLUGIN_CRY_LEGACY_TOOLS TYPE Editor CATEGORY Legacy PHASE OnDemand DEFAULT OFF DESCRIPTION "Deprecated DataBase View, TPS and legacy authoring compatibility tools")
irrcry_register_feature_plugin(ID Plugin_ExperimentalHighEnd OPTION IRRCRY_PLUGIN_EXPERIMENTAL_HIGH_END TYPE Runtime CATEGORY High-End-Rendering PHASE OnDemand DEFAULT OFF DESCRIPTION "Opt-in volumetric and high-end-only rendering extensions")
irrcry_register_feature_plugin(ID Plugin_VirtualGeometry OPTION IRRCRY_PLUGIN_VIRTUAL_GEOMETRY TYPE Runtime CATEGORY Rendering PHASE PostEngine DEFAULT OFF DESCRIPTION "Optional meshlet and virtual geometry baker/runtime" TARGETS IrrCryEditorVirtualGeometry)
irrcry_register_feature_plugin(ID Plugin_OpenDLSSNrCudaCompat OPTION IRRCRY_PLUGIN_OPENDLSS_NR_CUDA_COMPAT TYPE Runtime CATEGORY Rendering PHASE PostEngine DEFAULT OFF DESCRIPTION "Optional OpenDLSS-NR CUDA SM30 or newer compatibility runtime" TARGETS nr_cuda_sm30)

irrcry_finalize_feature_plugins()
if(TARGET IrrCryEditorEngine AND IRRCRY_FEATURE_PLUGIN_RUNTIME_TARGETS)
    target_link_libraries(IrrCryEditorEngine PUBLIC ${IRRCRY_FEATURE_PLUGIN_RUNTIME_TARGETS})
endif()
if(TARGET IrrCryEditorEngine AND TARGET nr_cuda_sm30)
    add_dependencies(IrrCryEditorEngine nr_cuda_sm30)
endif()

if(IRRCRY_BUILD_EDITOR)
    # The editor owns the process entry point in src/editor/main.cpp. It is the
    # desktop application, not a loadable editor extension; extensions are
    # separate Qt plugin modules discovered through their .eplugin manifests.
    # Qt's helper finalizes the application target and supplies platform-specific
    # entry-point/plugin integration through the linked Qt Core/Widgets targets.
    qt_add_executable(IrrCryEditor
        src/editor/main.cpp
        src/editor/EditorIconCatalog.h
        src/editor/EditorIconCatalog.cpp
        src/editor/irrcry_editor_icons.qrc
        src/editor/MainWindow.h
        src/editor/MainWindow.cpp
        src/editor/IrrViewportWidget.h
        src/editor/IrrViewportWidget.cpp
        src/editor/OutlinerDock.h
        src/editor/OutlinerDock.cpp
        src/editor/InspectorDock.h
        src/editor/InspectorDock.cpp
        src/editor/PhysicsInspectorPanel.h
        src/editor/PhysicsInspectorPanel.cpp
        src/editor/ConsoleDock.h
        src/editor/ConsoleDock.cpp
        src/editor/CreateObjectsDock.h
        src/editor/CreateObjectsDock.cpp
        src/editor/EditorExtensionInterface.h
        src/editor/AssetWorkbenchWindow.h
        src/editor/AssetWorkbenchWindow.cpp
        src/editor/PluginManagerWindow.h
        src/editor/PluginManagerWindow.cpp
        src/editor/AssetBrowserDock.h
        src/editor/AssetBrowserDock.cpp
        src/editor/EventDock.h
        src/editor/EventDock.cpp
        src/editor/AssetCreationDialog.h
        src/editor/AssetCreationDialog.cpp
        src/editor/TerrainEnvDock.h
        src/editor/TerrainEnvDock.cpp
        src/editor/TrackViewDock.h
        src/editor/TrackViewDock.cpp
        src/editor/ScriptEditorDock.h
        src/editor/ScriptEditorDock.cpp
        src/editor/SandboxFeatureCatalogDock.h
        src/editor/SandboxFeatureCatalogDock.cpp
        src/editor/UnityToolsDock.h
        src/editor/UnityToolsDock.cpp
        src/editor/Rev6ToolsDock.h
        src/editor/Rev6ToolsDock.cpp
        src/editor/UndoCommands.h
        src/editor/UndoCommands.cpp
    )
    if(ENABLE_2D_SCENE_EDITOR)
        target_sources(IrrCryEditor PRIVATE
            src/editor/Viewport2DWidget.h src/editor/Viewport2DWidget.cpp
            src/editor/Scene2DDock.h src/editor/Scene2DDock.cpp)
        target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR=1)
    else()
        target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR=0)
    endif()
    if(TARGET IrrCryEditorWorldTools)
        target_sources(IrrCryEditor PRIVATE src/editor/WorldToolsDock.h src/editor/WorldToolsDock.cpp)
    endif()
    if(TARGET IrrCryEditorAuthoring)
        target_sources(IrrCryEditor PRIVATE src/editor/AuthoringSuiteDock.h src/editor/AuthoringSuiteDock.cpp)
        target_link_libraries(IrrCryEditor PRIVATE IrrCryEditorAuthoring)
        target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_HAS_AUTHORING=1)
    else()
        target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_HAS_AUTHORING=0)
    endif()
    if(TARGET IrrCryEditorDiagnostics)
        target_sources(IrrCryEditor PRIVATE src/editor/DiagnosticsDock.h src/editor/DiagnosticsDock.cpp)
    endif()
    if(TARGET IrrCryEditorPrefab)
        target_sources(IrrCryEditor PRIVATE
            src/editor/PrefabEditorDock.h src/editor/PrefabEditorDock.cpp
            src/editor/IrrlichtPrefabSceneAdapter.h src/editor/IrrlichtPrefabSceneAdapter.cpp)
    endif()
    if(IRRCRY_FEATURE_PLUGIN_EDITOR_TARGETS)
        target_link_libraries(IrrCryEditor PRIVATE ${IRRCRY_FEATURE_PLUGIN_EDITOR_TARGETS})
    endif()
    target_include_directories(IrrCryEditor PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    # The editor UI intentionally never links the optional OpenDLSS-NR CUDA SM30 port.
    # This keeps CUDA-only runtime code out of the editor executable and its GUI modules.
    target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_EXCLUDE_CUDA_OPENDLSS_NR=1)
    if(TARGET IrrCryEditorVirtualGeometry)
        target_compile_definitions(IrrCryEditor PRIVATE IRCRY_HAVE_VIRTUAL_GEOMETRY=1)
    else()
        target_compile_definitions(IrrCryEditor PRIVATE IRCRY_HAVE_VIRTUAL_GEOMETRY=0)
    endif()
    foreach(_feature WORLD_TOOLS DIAGNOSTICS PREFABS)
        if(TARGET IrrCryEditorWorldTools AND _feature STREQUAL "WORLD_TOOLS")
            target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_HAS_WORLD_TOOLS=1)
        elseif(TARGET IrrCryEditorDiagnostics AND _feature STREQUAL "DIAGNOSTICS")
            target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_HAS_DIAGNOSTICS=1)
        elseif(TARGET IrrCryEditorPrefab AND _feature STREQUAL "PREFABS")
            target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_HAS_PREFABS=1)
        else()
            if(_feature STREQUAL "WORLD_TOOLS")
                target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_HAS_WORLD_TOOLS=0)
            elseif(_feature STREQUAL "DIAGNOSTICS")
                target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_HAS_DIAGNOSTICS=0)
            else()
                target_compile_definitions(IrrCryEditor PRIVATE IRCRY_EDITOR_HAS_PREFABS=0)
            endif()
        endif()
    endforeach()
    if(TARGET IrrCryEditorNvidiaGL33)
        target_link_libraries(IrrCryEditor PRIVATE IrrCryEditorNvidiaGL33)
        target_compile_definitions(IrrCryEditor PRIVATE IRRCRY_HAVE_NVIDIA_GL33_SHADER_RUNTIME=1)
    else()
        target_compile_definitions(IrrCryEditor PRIVATE IRRCRY_HAVE_NVIDIA_GL33_SHADER_RUNTIME=0)
    endif()
    target_link_libraries(IrrCryEditor PRIVATE
        IrrCryEditorCore
        IrrCryEditorBuildPipeline
        IrrCryEditorPlugins
        IrrCryEditorAssetDatabase
        IrrCryEditorGraph
        IrrCryEditorEngine
        IrrCryEditorGraphEditor
        Qt6::Widgets
        Irrlicht::Irrlicht
    )
    foreach(_rev6_target IrrCryEditorAssetFormat IrrCryEditorShaderLang IrrCryEditorProject IrrCryEditorMaterial IrrCryEditorInput IrrCryEditorRuntimeUI IrrCryEditorPrefab IrrCryEditorWorldTools IrrCryEditorDiagnostics IrrCryEditorAnimation IrrCryEditorProfiler)
        if(TARGET ${_rev6_target})
            target_link_libraries(IrrCryEditor PRIVATE ${_rev6_target})
        endif()
    endforeach()
    if(UNIX AND CMAKE_DL_LIBS)
        target_link_libraries(IrrCryEditor PRIVATE ${CMAKE_DL_LIBS})
    endif()
    if(IRRLICHT_ENABLE_DIRECTX9)
        target_compile_definitions(IrrCryEditor PRIVATE IRRCRY_IRRLICHT_ENABLE_DIRECTX9=1)
    else()
        target_compile_definitions(IrrCryEditor PRIVATE IRRCRY_IRRLICHT_ENABLE_DIRECTX9=0)
    endif()
    if(WIN32)
        target_compile_definitions(IrrCryEditor PRIVATE
            WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE
        )
        target_link_libraries(IrrCryEditor PRIVATE user32 winmm)
    endif()
    if(WIN32)
        # Build a GUI-subsystem executable on Windows (no console window).
        set_target_properties(IrrCryEditor PROPERTIES WIN32_EXECUTABLE ON)
    endif()
    irrcry_configure_target(IrrCryEditor)
    set_target_properties(IrrCryEditor PROPERTIES OUTPUT_NAME "IrrCry Editor")

    add_custom_command(TARGET IrrCryEditor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:IrrCryEditor>/assets/themes"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/themes/irrcry_dark.qss"
            "$<TARGET_FILE_DIR:IrrCryEditor>/assets/themes/irrcry_dark.qss"
        COMMENT "Copying editor theme assets"
    )

    if(WIN32)
        find_file(IRRLICHT_DLL
            NAMES Irrlicht.dll
            HINTS
                "${IRRLICHT_ROOT}/bin/x64-msvc"
                "${IRRLICHT_ROOT}/bin/Win64-visualStudio"
                "${IRRLICHT_ROOT}/lib/x64-msvc"
                "${IRRLICHT_ROOT}/lib/Win64-visualStudio"
                "$ENV{IRRLICHT_ROOT}/bin/x64-msvc"
                "$ENV{IRRLICHT_ROOT}/bin/Win64-visualStudio"
        )
        if(IRRLICHT_DLL)
            add_custom_command(TARGET IrrCryEditor POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${IRRLICHT_DLL}" "$<TARGET_FILE_DIR:IrrCryEditor>/Irrlicht.dll"
                COMMENT "Copying Irrlicht runtime DLL"
            )
        else()
            message(WARNING "Irrlicht.dll was not found. The editor will require it beside the executable or on PATH.")
        endif()
    endif()
endif()

# -----------------------------------------------------------------------------
# 6. Automated tests (assertions remain enabled in every build configuration)
# -----------------------------------------------------------------------------
if(IRRCRY_BUILD_TESTS)
    enable_testing()
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME IrrCryEditorToolActionCatalogTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/ToolActionCatalogTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorToolActionCatalogTests PROPERTIES
            TIMEOUT 15 LABELS "editor;catalog;static")
        add_test(NAME IrrCryEditorSandboxFeatureCoverageTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/SandboxFeatureCoverageTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorSandboxFeatureCoverageTests PROPERTIES
            TIMEOUT 15 LABELS "editor;feature-coverage;static")
        add_test(NAME IrrCryEditorEnvironmentDockIntegrationTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/EnvironmentDockIntegrationTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorEnvironmentDockIntegrationTests PROPERTIES
            TIMEOUT 15 LABELS "editor;environment;static")
        add_test(NAME IrrCryEditorWorkspaceLayoutIntegrationTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/WorkspaceLayoutIntegrationTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorWorkspaceLayoutIntegrationTests PROPERTIES
            TIMEOUT 15 LABELS "editor;workspace;static")
        add_test(NAME IrrCryEditorShellCustomizationIntegrationTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/ShellCustomizationIntegrationTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorShellCustomizationIntegrationTests PROPERTIES
            TIMEOUT 15 LABELS "editor;shell;static")
        add_test(NAME IrrCryEditorUndoSubtreeTransactionTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/UndoSubtreeTransactionTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorUndoSubtreeTransactionTests PROPERTIES
            TIMEOUT 15 LABELS "editor;undo;transaction;static")
        add_test(NAME IrrCryEditorSelectionVisibilityIntegrationTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/SelectionVisibilityIntegrationTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorSelectionVisibilityIntegrationTests PROPERTIES
            TIMEOUT 15 LABELS "editor;selection;visibility;static")
        add_test(NAME IrrCryEditorHoldFetchIntegrationTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/HoldFetchIntegrationTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorHoldFetchIntegrationTests PROPERTIES
            TIMEOUT 15 LABELS "editor;hold-fetch;static")
        add_test(NAME IrrCryEditorClipboardDuplicateIntegrationTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/ClipboardDuplicateIntegrationTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorClipboardDuplicateIntegrationTests PROPERTIES
            TIMEOUT 15 LABELS "editor;clipboard;duplicate;static")
        add_test(NAME IrrCryEditorGroupHierarchyIntegrationTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/GroupHierarchyIntegrationTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorGroupHierarchyIntegrationTests PROPERTIES
            TIMEOUT 15 LABELS "editor;group;hierarchy;static")
        add_test(NAME IrrCryEditorFeaturePluginCatalogTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/plugins/FeaturePluginCatalogTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}"
                "${CMAKE_BINARY_DIR}")
        set_tests_properties(IrrCryEditorFeaturePluginCatalogTests PROPERTIES
            TIMEOUT 15 LABELS "plugins;build-system;static")
        add_test(NAME IrrCryEditorELevelDefaultFormatTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/ELevelDefaultFormatTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorELevelDefaultFormatTests PROPERTIES
            TIMEOUT 15 LABELS "editor;level-format;static")
        add_test(NAME IrrCryEditorIconUiFeatureInventoryTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/EditorIconUiFeatureInventoryTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorIconUiFeatureInventoryTests PROPERTIES
            TIMEOUT 30 LABELS "editor;ui;icons;feature-inventory;static")
        add_test(NAME IrrCryEditorEngineSpecificationTraceabilityTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/EngineSpecificationTraceabilityTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorEngineSpecificationTraceabilityTests PROPERTIES
            TIMEOUT 15 LABELS "audit;specification;traceability;static")
        add_test(NAME IrrCryEditorAdvancedAuthoringTraceabilityTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/AdvancedAuthoringTraceabilityTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorAdvancedAuthoringTraceabilityTests PROPERTIES
            TIMEOUT 15 LABELS "authoring;editor;runtime;traceability;static")
        add_test(NAME IrrCryEditorApplicationTargetTests
            COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/editor/EditorApplicationTargetTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        set_tests_properties(IrrCryEditorApplicationTargetTests PROPERTIES
            TIMEOUT 15 LABELS "editor;cmake;application-target;static")
    endif()
endif()
if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorAssetDatabase)
    add_executable(IrrCryEditorAssetDatabaseTests tests/assets/AssetDatabaseTests.cpp)
    target_link_libraries(IrrCryEditorAssetDatabaseTests PRIVATE IrrCryEditorAssetDatabase)
    irrcry_configure_target(IrrCryEditorAssetDatabaseTests)
    if(MSVC)
        target_compile_options(IrrCryEditorAssetDatabaseTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorAssetDatabaseTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorAssetDatabaseTests COMMAND IrrCryEditorAssetDatabaseTests)
    add_executable(IrrCryEditorAssetRedirectTests tests/assets/AssetRedirectTests.cpp)
    target_link_libraries(IrrCryEditorAssetRedirectTests PRIVATE IrrCryEditorAssetDatabase)
    irrcry_configure_target(IrrCryEditorAssetRedirectTests)
    if(MSVC)
        target_compile_options(IrrCryEditorAssetRedirectTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorAssetRedirectTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorAssetRedirectTests COMMAND IrrCryEditorAssetRedirectTests)
endif()

if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorShaderLang)
    add_executable(IrrCryEditorShaderIncludeTests tests/shader/ShaderIncludeTests.cpp)
    target_link_libraries(IrrCryEditorShaderIncludeTests PRIVATE IrrCryEditorShaderLang)
    irrcry_configure_target(IrrCryEditorShaderIncludeTests)
    if(MSVC)
        target_compile_options(IrrCryEditorShaderIncludeTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorShaderIncludeTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorShaderIncludeTests COMMAND IrrCryEditorShaderIncludeTests)
    if(TARGET IrrCryEditorNvidiaGL33 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/shader/NvidiaShaderRuntimeTests.cpp")
        add_executable(IrrCryEditorNvidiaShaderRuntimeTests tests/shader/NvidiaShaderRuntimeTests.cpp)
        target_link_libraries(IrrCryEditorNvidiaShaderRuntimeTests PRIVATE IrrCryEditorNvidiaGL33)
        irrcry_configure_target(IrrCryEditorNvidiaShaderRuntimeTests)
        if(MSVC)
            target_compile_options(IrrCryEditorNvidiaShaderRuntimeTests PRIVATE /UNDEBUG)
        else()
            target_compile_options(IrrCryEditorNvidiaShaderRuntimeTests PRIVATE -UNDEBUG)
        endif()
        add_test(NAME IrrCryEditorNvidiaShaderRuntimeTests COMMAND IrrCryEditorNvidiaShaderRuntimeTests)
        set_tests_properties(IrrCryEditorNvidiaShaderRuntimeTests PROPERTIES TIMEOUT 20)
    endif()
endif()

if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorPlugins)
    add_library(IrrCryEditorTestGamePlugin MODULE tests/plugins/TestGamePlugin.cpp)
    target_include_directories(IrrCryEditorTestGamePlugin PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorTestGamePlugin PRIVATE IrrCryEditorBuildPipeline)
    target_compile_features(IrrCryEditorTestGamePlugin PRIVATE cxx_std_20)
    target_compile_definitions(IrrCryEditorTestGamePlugin PRIVATE
        IRRCRY_GAME_PLUGIN_BUILD=1 "IRRCRY_PLUGIN_ABI_HASH=\"${IRRCRY_PLUGIN_ABI_HASH}\"")
    if(WIN32)
        set_target_properties(IrrCryEditorTestGamePlugin PROPERTIES PREFIX "")
    endif()
    irrcry_configure_target(IrrCryEditorTestGamePlugin)

    add_executable(IrrCryEditorDynamicGamePluginLoaderTests tests/plugins/DynamicGamePluginLoaderTests.cpp)
    target_link_libraries(IrrCryEditorDynamicGamePluginLoaderTests PRIVATE IrrCryEditorPlugins)
    target_compile_definitions(IrrCryEditorDynamicGamePluginLoaderTests PRIVATE
        "IRRCRY_PLUGIN_ABI_HASH=\"${IRRCRY_PLUGIN_ABI_HASH}\"")
    irrcry_configure_target(IrrCryEditorDynamicGamePluginLoaderTests)
    add_dependencies(IrrCryEditorDynamicGamePluginLoaderTests IrrCryEditorTestGamePlugin)
    add_test(NAME IrrCryEditorDynamicGamePluginLoaderTests
        COMMAND IrrCryEditorDynamicGamePluginLoaderTests
            "$<TARGET_FILE:IrrCryEditorTestGamePlugin>" "${IRRCRY_PLUGIN_ABI_HASH}")
    set_tests_properties(IrrCryEditorDynamicGamePluginLoaderTests PROPERTIES TIMEOUT 30)
endif()

if(IRRCRY_BUILD_TESTS)
    add_executable(IrrCryEditorMiniXmlParserRegressionTests tests/MiniXmlParserRegression.cpp)
    target_include_directories(IrrCryEditorMiniXmlParserRegressionTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    irrcry_configure_target(IrrCryEditorMiniXmlParserRegressionTests)
    if(MSVC)
        target_compile_options(IrrCryEditorMiniXmlParserRegressionTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorMiniXmlParserRegressionTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorMiniXmlParserRegressionTests COMMAND IrrCryEditorMiniXmlParserRegressionTests)
endif()
if(IRRCRY_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicsTests.cpp" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/GraphTests.cpp" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/RuntimeSystemsTests.cpp" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/AudioTests.cpp")
    enable_testing()

    if(IRRCRY_ENABLE_PHYSICS_3D AND IRRCRY_ENABLE_PHYSICS_2D)
        add_executable(IrrCryEditorPhysicsTests tests/PhysicsTests.cpp)
        target_link_libraries(IrrCryEditorPhysicsTests PRIVATE
            IrrCryEditorCore IrrCryEditorPhysics3D IrrCryEditorPhysics2D IrrCryEditorGraph
        )
        irrcry_configure_target(IrrCryEditorPhysicsTests)
        if(MSVC)
            target_compile_options(IrrCryEditorPhysicsTests PRIVATE /UNDEBUG)
        else()
            target_compile_options(IrrCryEditorPhysicsTests PRIVATE -UNDEBUG)
        endif()
        add_test(NAME IrrCryEditorPhysicsTests COMMAND IrrCryEditorPhysicsTests)
        set_tests_properties(IrrCryEditorPhysicsTests PROPERTIES TIMEOUT 30)
    endif()

    add_executable(IrrCryEditorGraphTests tests/GraphTests.cpp)
    target_link_libraries(IrrCryEditorGraphTests PRIVATE IrrCryEditorGraph)
    irrcry_configure_target(IrrCryEditorGraphTests)
    if(MSVC)
        target_compile_options(IrrCryEditorGraphTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorGraphTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorGraphTests COMMAND IrrCryEditorGraphTests)

    set_tests_properties(IrrCryEditorGraphTests PROPERTIES TIMEOUT 30)

    if(IRRCRY_ENABLE_INPUT AND IRRCRY_ENABLE_ASSETS AND IRRCRY_ENABLE_ANIMATION AND
       IRRCRY_ENABLE_AI_NAV AND IRRCRY_ENABLE_VFX AND IRRCRY_ENABLE_SAVE_LOAD AND
       IRRCRY_ENABLE_LOCALIZATION AND IRRCRY_ENABLE_RUNTIME_UI AND
       IRRCRY_ENABLE_CONSOLE)
        add_executable(IrrCryEditorRuntimeTests tests/RuntimeSystemsTests.cpp)
        target_link_libraries(IrrCryEditorRuntimeTests PRIVATE
            IrrCryEditorInput IrrCryEditorAssets IrrCryEditorAnimation IrrCryEditorNavigation IrrCryEditorVFX
            IrrCryEditorSaveLoad IrrCryEditorLocalization IrrCryEditorRuntimeUI IrrCryEditorConsole IrrCryEditorProfiler
            IrrCryEditorAssetDatabase
        )
        irrcry_configure_target(IrrCryEditorRuntimeTests)
        if(MSVC)
            target_compile_options(IrrCryEditorRuntimeTests PRIVATE /UNDEBUG)
        else()
            target_compile_options(IrrCryEditorRuntimeTests PRIVATE -UNDEBUG)
        endif()
        add_test(NAME IrrCryEditorRuntimeTests COMMAND IrrCryEditorRuntimeTests)
        set_tests_properties(IrrCryEditorRuntimeTests PROPERTIES TIMEOUT 30)
    endif()

    add_executable(IrrCryEditorAudioTests tests/AudioTests.cpp)
    target_link_libraries(IrrCryEditorAudioTests PRIVATE IrrCryEditorAudio)
    irrcry_configure_target(IrrCryEditorAudioTests)
    if(MSVC)
        target_compile_options(IrrCryEditorAudioTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorAudioTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorAudioTests COMMAND IrrCryEditorAudioTests)
    set_tests_properties(IrrCryEditorAudioTests PROPERTIES TIMEOUT 10)

    if(IRRCRY_ENABLE_NETWORKING)
        add_executable(IrrCryEditorNetworkTests tests/NetworkTests.cpp)
        target_link_libraries(IrrCryEditorNetworkTests PRIVATE IrrCryEditorNetwork)
        irrcry_configure_target(IrrCryEditorNetworkTests)
        if(MSVC)
            target_compile_options(IrrCryEditorNetworkTests PRIVATE /UNDEBUG)
        else()
            target_compile_options(IrrCryEditorNetworkTests PRIVATE -UNDEBUG)
        endif()
        add_test(NAME IrrCryEditorNetworkTests COMMAND IrrCryEditorNetworkTests)
        set_tests_properties(IrrCryEditorNetworkTests PROPERTIES TIMEOUT 10)
    endif()
endif()

if(IRRCRY_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/AssetShaderTests.cpp")
    add_executable(IrrCryEditorAssetShaderTests tests/AssetShaderTests.cpp)
    target_link_libraries(IrrCryEditorAssetShaderTests PRIVATE IrrCryEditorAssetFormat)
    if(TARGET IrrCryEditorShaderLang)
        target_link_libraries(IrrCryEditorAssetShaderTests PRIVATE IrrCryEditorShaderLang)
        target_compile_definitions(IrrCryEditorAssetShaderTests PRIVATE IRRCRY_TEST_SHADER=1)
    else()
        target_compile_definitions(IrrCryEditorAssetShaderTests PRIVATE IRRCRY_TEST_SHADER=0)
    endif()
    if(TARGET IrrCryEditorMaterial)
        target_link_libraries(IrrCryEditorAssetShaderTests PRIVATE IrrCryEditorMaterial)
        target_compile_definitions(IrrCryEditorAssetShaderTests PRIVATE IRRCRY_TEST_MATERIAL=1)
    else()
        target_compile_definitions(IrrCryEditorAssetShaderTests PRIVATE IRRCRY_TEST_MATERIAL=0)
    endif()
    irrcry_configure_target(IrrCryEditorAssetShaderTests)
    if(MSVC)
        target_compile_options(IrrCryEditorAssetShaderTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorAssetShaderTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorAssetShaderTests COMMAND IrrCryEditorAssetShaderTests)
    if(TARGET IrrCryEditorProject)
        add_executable(IrrCryEditorProjectTests tests/ProjectTests.cpp)
        target_link_libraries(IrrCryEditorProjectTests PRIVATE IrrCryEditorProject)
        irrcry_configure_target(IrrCryEditorProjectTests)
        if(MSVC)
            target_compile_options(IrrCryEditorProjectTests PRIVATE /UNDEBUG)
        else()
            target_compile_options(IrrCryEditorProjectTests PRIVATE -UNDEBUG)
        endif()
        add_test(NAME IrrCryEditorProjectTests COMMAND IrrCryEditorProjectTests)
    endif()
endif()

# Event bus tests
if(IRRCRY_BUILD_TESTS AND IRRCRY_ENABLE_EVENTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/events/EventBusTests.cpp")
    add_executable(IrrCryEditorEventTests tests/events/EventBusTests.cpp)
    target_link_libraries(IrrCryEditorEventTests PRIVATE IrrCryEditorEvents)
    irrcry_configure_target(IrrCryEditorEventTests)
    if(MSVC)
        target_compile_options(IrrCryEditorEventTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorEventTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorEventTests COMMAND IrrCryEditorEventTests)
endif()

if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorRenderUtilities)
    add_executable(IrrCryEditorRenderFeaturePluginTests tests/render/RenderFeaturePluginTests.cpp)
    target_link_libraries(IrrCryEditorRenderFeaturePluginTests PRIVATE IrrCryEditorRenderUtilities)
    irrcry_configure_target(IrrCryEditorRenderFeaturePluginTests)
    if(MSVC)
        target_compile_options(IrrCryEditorRenderFeaturePluginTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorRenderFeaturePluginTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorRenderFeaturePluginTests COMMAND IrrCryEditorRenderFeaturePluginTests)
endif()

if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorEvents)
    add_executable(IrrCryEditorLevelEventConditionTests tests/events/LevelEventConditionTests.cpp)
    target_link_libraries(IrrCryEditorLevelEventConditionTests PRIVATE IrrCryEditorEvents)
    irrcry_configure_target(IrrCryEditorLevelEventConditionTests)
    if(MSVC)
        target_compile_options(IrrCryEditorLevelEventConditionTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorLevelEventConditionTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorLevelEventConditionTests COMMAND IrrCryEditorLevelEventConditionTests)

    add_executable(IrrCryEditorLevelEventRuntimeTests tests/LevelEventRuntimeRegression.cpp)
    target_link_libraries(IrrCryEditorLevelEventRuntimeTests PRIVATE IrrCryEditorEvents)
    irrcry_configure_target(IrrCryEditorLevelEventRuntimeTests)
    if(MSVC)
        target_compile_options(IrrCryEditorLevelEventRuntimeTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorLevelEventRuntimeTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorLevelEventRuntimeTests COMMAND IrrCryEditorLevelEventRuntimeTests)
endif()

# Revision 11 scripting/level pipeline tests. The native hot-reload path loads
# two GameScripts test modules (A: baseline, B: swapped build) so the reload
# behaviour is exercised end-to-end without touching the running build itself.
if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorScripting AND TARGET IrrCryEditorLevel AND TARGET IrrCryEditorAssetFormat AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/rev11/LevelFormatExtensionTests.cpp")
    add_executable(IrrCryEditorLevelFormatExtensionTests tests/rev11/LevelFormatExtensionTests.cpp)
    target_link_libraries(IrrCryEditorLevelFormatExtensionTests PRIVATE IrrCryEditorScripting IrrCryEditorLevel IrrCryEditorAssetFormat)
    irrcry_configure_target(IrrCryEditorLevelFormatExtensionTests)
    add_test(NAME IrrCryEditorLevelFormatExtensionTests COMMAND IrrCryEditorLevelFormatExtensionTests)
    set_tests_properties(IrrCryEditorLevelFormatExtensionTests PROPERTIES TIMEOUT 120)
endif()

if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorScripting AND TARGET IrrCryEditorLevel AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/rev11/Revision11Tests.cpp")
    add_executable(IrrCryEditorRev11Tests tests/rev11/Revision11Tests.cpp)
    target_link_libraries(IrrCryEditorRev11Tests PRIVATE IrrCryEditorScripting IrrCryEditorLevel)
    irrcry_configure_target(IrrCryEditorRev11Tests)
    if(IRRCRY_ENABLE_HOT_RELOAD_SCRIPTS)
        add_library(IrrCryRev11GameScriptsA SHARED tests/rev11/scripts/TestGameScriptsA.cpp)
        add_library(IrrCryRev11GameScriptsB SHARED tests/rev11/scripts/TestGameScriptsB.cpp)
        foreach(_module IrrCryRev11GameScriptsA IrrCryRev11GameScriptsB)
            target_include_directories(${_module} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
            target_compile_features(${_module} PUBLIC cxx_std_20)
            set_target_properties(${_module} PROPERTIES POSITION_INDEPENDENT_CODE ON)
            # Windows link.exe resolves every symbol at DLL link time (no
            # dlopen-against-host fallback like ELF), so the modules link the
            # engine static lib that owns the assetfmt::Guid implementation.
            # On Linux this is a no-op for the dlopen pattern: the host exports
            # still resolve any remaining symbols.
            target_link_libraries(${_module} PRIVATE IrrCryEditorAssetFormat)
            if(WIN32)
                target_compile_definitions(${_module} PRIVATE WIN32_LEAN_AND_MEAN)
            endif()
        endforeach()
        target_compile_definitions(IrrCryEditorRev11Tests PRIVATE
            IRRCRY_REV11_MODULE_A="$<TARGET_FILE:IrrCryRev11GameScriptsA>"
            IRRCRY_REV11_MODULE_B="$<TARGET_FILE:IrrCryRev11GameScriptsB>")
        # Building this test target directly (e.g. in sanitizer CI) must also
        # build the dynamic modules that the test loads at runtime.
        add_dependencies(IrrCryEditorRev11Tests IrrCryRev11GameScriptsA IrrCryRev11GameScriptsB)
        # The test host exports its symbols so the dlopen'ed GameScripts modules
        # resolve the engine types they were compiled against (plugin host pattern).
        set_target_properties(IrrCryEditorRev11Tests PROPERTIES ENABLE_EXPORTS ON)
    endif()
    if(MSVC)
        target_compile_options(IrrCryEditorRev11Tests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorRev11Tests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorRev11Tests COMMAND IrrCryEditorRev11Tests)
    set_tests_properties(IrrCryEditorRev11Tests PROPERTIES TIMEOUT 60)
endif()

# Robustness / boundary tests: every on-disk format parser must reject truncated
# and corrupted input gracefully (runs under ASan/UBSan in the sanitizer build).
if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorLevel AND TARGET IrrCryEditorProject AND TARGET IrrCryEditorEvents AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/robustness/RobustnessTests.cpp")
    add_executable(IrrCryEditorRobustnessTests tests/robustness/RobustnessTests.cpp)
    target_link_libraries(IrrCryEditorRobustnessTests PRIVATE
        IrrCryEditorLevel IrrCryEditorProject IrrCryEditorEvents IrrCryEditorScripting
        IrrCryEditorAssetFormat IrrCryEditorCore)
    irrcry_configure_target(IrrCryEditorRobustnessTests)
    if(MSVC)
        target_compile_options(IrrCryEditorRobustnessTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorRobustnessTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorRobustnessTests COMMAND IrrCryEditorRobustnessTests)
    set_tests_properties(IrrCryEditorRobustnessTests PROPERTIES TIMEOUT 120)
endif()

# Revision 7 open-world correctness tests. Performance acceptance is measured separately.
if(IRRCRY_BUILD_TESTS AND IRRCRY_ENABLE_OPEN_WORLD AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/rev10/Revision10Tests.cpp" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/open_world/OpenWorldTests.cpp")
    if(TARGET IrrCryEditorOpenWorld AND TARGET IrrCryEditorProject AND TARGET IrrCryEditorShaderLang)
        add_executable(IrrCryEditorRev10Tests tests/rev10/Revision10Tests.cpp)
        target_link_libraries(IrrCryEditorRev10Tests PRIVATE IrrCryEditorOpenWorld IrrCryEditorProject
            IrrCryEditorShaderLang IrrCryEditorUpscalingCore)
        irrcry_configure_target(IrrCryEditorRev10Tests)
        if(MSVC)
            target_compile_options(IrrCryEditorRev10Tests PRIVATE /UNDEBUG)
        else()
            target_compile_options(IrrCryEditorRev10Tests PRIVATE -UNDEBUG)
        endif()
        add_test(NAME IrrCryEditorRev10Tests COMMAND IrrCryEditorRev10Tests)
        set_tests_properties(IrrCryEditorRev10Tests PROPERTIES TIMEOUT 30)
    endif()

    add_executable(IrrCryEditorOpenWorldTests tests/open_world/OpenWorldTests.cpp)
    target_link_libraries(IrrCryEditorOpenWorldTests PRIVATE IrrCryEditorOpenWorld)
    target_compile_definitions(IrrCryEditorOpenWorldTests PRIVATE IRRCRY_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    irrcry_configure_target(IrrCryEditorOpenWorldTests)
    if(MSVC)
        target_compile_options(IrrCryEditorOpenWorldTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorOpenWorldTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorOpenWorldTests COMMAND IrrCryEditorOpenWorldTests)
    set_tests_properties(IrrCryEditorOpenWorldTests PROPERTIES TIMEOUT 60)
endif()

# Revision 8: prefab/scene inheritance, world authoring, diagnostics and advanced animation tests.
if(IRRCRY_BUILD_TESTS AND IRRCRY_ENABLE_PREFABS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/prefab/PrefabTests.cpp")
    add_executable(IrrCryEditorPrefabTests tests/prefab/PrefabTests.cpp)
    target_link_libraries(IrrCryEditorPrefabTests PRIVATE IrrCryEditorPrefab)
    irrcry_configure_target(IrrCryEditorPrefabTests)
    if(MSVC)
        target_compile_options(IrrCryEditorPrefabTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorPrefabTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorPrefabTests COMMAND IrrCryEditorPrefabTests)
endif()
if(IRRCRY_BUILD_TESTS AND IRRCRY_ENABLE_WORLD_TOOLS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/world_tools/WorldToolsTests.cpp")
    add_executable(IrrCryEditorWorldToolsTests tests/world_tools/WorldToolsTests.cpp)
    target_link_libraries(IrrCryEditorWorldToolsTests PRIVATE IrrCryEditorWorldTools)
    irrcry_configure_target(IrrCryEditorWorldToolsTests)
    if(MSVC)
        target_compile_options(IrrCryEditorWorldToolsTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorWorldToolsTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorWorldToolsTests COMMAND IrrCryEditorWorldToolsTests)
endif()
add_executable(IrrCryEditorDiagnosticsRev12Tests tests/diagnostics/DiagnosticsRev12Tests.cpp)
target_link_libraries(IrrCryEditorDiagnosticsRev12Tests PRIVATE IrrCryEditorCore IrrCryEditorUpscalingCore)
irrcry_configure_target(IrrCryEditorDiagnosticsRev12Tests)
add_test(NAME IrrCryEditorDiagnosticsRev12Tests COMMAND IrrCryEditorDiagnosticsRev12Tests)

if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorTimeline)
    add_executable(IrrCryEditorEnvironmentPresetTests tests/EnvironmentPresetTests.cpp)
    target_link_libraries(IrrCryEditorEnvironmentPresetTests PRIVATE IrrCryEditorTimeline)
    irrcry_configure_target(IrrCryEditorEnvironmentPresetTests)
    if(MSVC)
        target_compile_options(IrrCryEditorEnvironmentPresetTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorEnvironmentPresetTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorEnvironmentPresetTests COMMAND IrrCryEditorEnvironmentPresetTests)
endif()
set_tests_properties(IrrCryEditorDiagnosticsRev12Tests PROPERTIES TIMEOUT 60)
if(IRRCRY_BUILD_TESTS AND IRRCRY_ENABLE_DIAGNOSTICS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/diagnostics/DiagnosticsTests.cpp")
    add_executable(IrrCryEditorDiagnosticsTests tests/diagnostics/DiagnosticsTests.cpp)
    target_link_libraries(IrrCryEditorDiagnosticsTests PRIVATE IrrCryEditorDiagnostics)
    irrcry_configure_target(IrrCryEditorDiagnosticsTests)
    if(MSVC)
        target_compile_options(IrrCryEditorDiagnosticsTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorDiagnosticsTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorDiagnosticsTests COMMAND IrrCryEditorDiagnosticsTests)
endif()
if(IRRCRY_BUILD_TESTS AND IRRCRY_ENABLE_ANIMATION AND IRRCRY_ENABLE_ADVANCED_ANIMATION AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/animation/AdvancedAnimationTests.cpp")
    add_executable(IrrCryEditorAnimationTests tests/animation/AdvancedAnimationTests.cpp)
    target_link_libraries(IrrCryEditorAnimationTests PRIVATE IrrCryEditorAnimation)
    irrcry_configure_target(IrrCryEditorAnimationTests)
    if(MSVC)
        target_compile_options(IrrCryEditorAnimationTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorAnimationTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorAnimationTests COMMAND IrrCryEditorAnimationTests)
endif()

if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorGraph AND TARGET IrrCryEditorAnimation AND TARGET IrrCryEditorTimeline)
    add_executable(IrrCryEditorNodeAnimationRegressionTests tests/NodeAnimationRegression.cpp)
    target_link_libraries(IrrCryEditorNodeAnimationRegressionTests PRIVATE IrrCryEditorGraph IrrCryEditorAnimation IrrCryEditorTimeline)
    irrcry_configure_target(IrrCryEditorNodeAnimationRegressionTests)
    if(MSVC)
        target_compile_options(IrrCryEditorNodeAnimationRegressionTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorNodeAnimationRegressionTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorNodeAnimationRegressionTests COMMAND IrrCryEditorNodeAnimationRegressionTests)
    set_tests_properties(IrrCryEditorNodeAnimationRegressionTests PROPERTIES TIMEOUT 30 LABELS "graph;animation;timeline")
endif()
if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorCore)
    add_executable(IrrCryEditorPluginLifecycleRegressionTests tests/PluginLifecycleRegression.cpp)
    target_link_libraries(IrrCryEditorPluginLifecycleRegressionTests PRIVATE IrrCryEditorCore)
    irrcry_configure_target(IrrCryEditorPluginLifecycleRegressionTests)
    if(MSVC)
        target_compile_options(IrrCryEditorPluginLifecycleRegressionTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorPluginLifecycleRegressionTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorPluginLifecycleRegressionTests COMMAND IrrCryEditorPluginLifecycleRegressionTests)
    set_tests_properties(IrrCryEditorPluginLifecycleRegressionTests PROPERTIES TIMEOUT 30 LABELS "plugin;lifecycle")
endif()

if(IRRCRY_BUILD_TESTS)
    add_executable(IrrCryEditorBuildPipelineTests tests/build/BuildPipelineTests.cpp)
    target_link_libraries(IrrCryEditorBuildPipelineTests PRIVATE IrrCryEditorBuildPipeline)
    irrcry_configure_target(IrrCryEditorBuildPipelineTests)
    if(MSVC)
        target_compile_options(IrrCryEditorBuildPipelineTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorBuildPipelineTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorBuildPipelineTests COMMAND IrrCryEditorBuildPipelineTests)
    set_tests_properties(IrrCryEditorBuildPipelineTests PROPERTIES TIMEOUT 30 LABELS "build;pipeline;cache")

    add_executable(IrrCryEditorPluginRuntimeTests tests/plugins/PluginRuntimeTests.cpp)
    target_link_libraries(IrrCryEditorPluginRuntimeTests PRIVATE IrrCryEditorPlugins)
    irrcry_configure_target(IrrCryEditorPluginRuntimeTests)
    if(MSVC)
        target_compile_options(IrrCryEditorPluginRuntimeTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorPluginRuntimeTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorPluginRuntimeTests COMMAND IrrCryEditorPluginRuntimeTests)
    set_tests_properties(IrrCryEditorPluginRuntimeTests PROPERTIES TIMEOUT 30 LABELS "plugin;manifest;runtime;hot-reload")
endif()
if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorAuthoring)
    add_executable(IrrCryEditorAuthoringSuiteTests tests/authoring/AuthoringSuiteTests.cpp)
    target_link_libraries(IrrCryEditorAuthoringSuiteTests PRIVATE IrrCryEditorAuthoring)
    irrcry_configure_target(IrrCryEditorAuthoringSuiteTests)
    if(MSVC)
        target_compile_options(IrrCryEditorAuthoringSuiteTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorAuthoringSuiteTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorAuthoringSuiteTests COMMAND IrrCryEditorAuthoringSuiteTests)
    set_tests_properties(IrrCryEditorAuthoringSuiteTests PROPERTIES TIMEOUT 60 LABELS "authoring;designer;terrain;vegetation;material;particles;ai;animation;ace")
endif()

if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorMaterial)
    add_executable(IrrCryEditorMaterialNodeRegressionTests tests/MaterialNodeRegression.cpp)
    target_link_libraries(IrrCryEditorMaterialNodeRegressionTests PRIVATE IrrCryEditorMaterial)
    irrcry_configure_target(IrrCryEditorMaterialNodeRegressionTests)
    if(MSVC)
        target_compile_options(IrrCryEditorMaterialNodeRegressionTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorMaterialNodeRegressionTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorMaterialNodeRegressionTests COMMAND IrrCryEditorMaterialNodeRegressionTests)
    set_tests_properties(IrrCryEditorMaterialNodeRegressionTests PROPERTIES TIMEOUT 30 LABELS "material;shader;nodes")
endif()

# Revision 9 focused test suite
if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorScene2D AND TARGET IrrCryEditorAnimatedMaterial AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/rev9/Rev9Tests.cpp")
    add_executable(IrrCryEditorRev9Tests tests/rev9/Rev9Tests.cpp)
    target_link_libraries(IrrCryEditorRev9Tests PRIVATE IrrCryEditorCore IrrCryEditorScene2D
        IrrCryEditorSpriteAnimation IrrCryEditorAnimatedMaterial IrrCryEditorUpscalingCore)
    if(TARGET IrrCryEditorVirtualGeometry)
        target_link_libraries(IrrCryEditorRev9Tests PRIVATE IrrCryEditorVirtualGeometry)
        target_compile_definitions(IrrCryEditorRev9Tests PRIVATE IRCRY_TEST_HAS_VIRTUAL_GEOMETRY=1)
    else()
        target_compile_definitions(IrrCryEditorRev9Tests PRIVATE IRCRY_TEST_HAS_VIRTUAL_GEOMETRY=0)
    endif()
    irrcry_configure_target(IrrCryEditorRev9Tests)
    if(MSVC)
        target_compile_options(IrrCryEditorRev9Tests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorRev9Tests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorRev9Tests COMMAND IrrCryEditorRev9Tests)
    set_tests_properties(IrrCryEditorRev9Tests PROPERTIES TIMEOUT 60 LABELS "rev9;runtime;graphics")

    # Optional headless end-to-end execution of the OpenGL 4.3 visibility-buffer
    # renderer. The test dynamically loads EGL/GL, so no EGL development headers
    # or link-time OpenGL dependency is imposed on the classic engine build.
    if(ENABLE_VIRTUAL_GEOMETRY AND UNIX AND NOT APPLE AND TARGET IrrCryEditorVirtualGeometry)
        find_file(IRRCRY_EGL_RUNTIME_LIBRARY NAMES libEGL.so.1
            PATHS /lib /usr/lib /usr/local/lib
            PATH_SUFFIXES ${CMAKE_LIBRARY_ARCHITECTURE} x86_64-linux-gnu)
        if(IRRCRY_EGL_RUNTIME_LIBRARY)
            add_executable(IrrCryEditorVisibilityGlIntegrationTests
                tests/rev9/VisibilityGlIntegration.cpp)
            target_link_libraries(IrrCryEditorVisibilityGlIntegrationTests PRIVATE
                IrrCryEditorVirtualGeometry ${CMAKE_DL_LIBS})
            target_compile_definitions(IrrCryEditorVisibilityGlIntegrationTests PRIVATE
                IRCRY_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
            irrcry_configure_target(IrrCryEditorVisibilityGlIntegrationTests)
            if(MSVC)
                target_compile_options(IrrCryEditorVisibilityGlIntegrationTests PRIVATE /UNDEBUG)
            else()
                target_compile_options(IrrCryEditorVisibilityGlIntegrationTests PRIVATE -UNDEBUG)
            endif()
            add_test(NAME IrrCryEditorVisibilityGlIntegrationTests
                COMMAND IrrCryEditorVisibilityGlIntegrationTests)
            set_tests_properties(IrrCryEditorVisibilityGlIntegrationTests PROPERTIES
                TIMEOUT 60 SKIP_RETURN_CODE 77 LABELS "rev9;graphics;opengl43"
                ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;EGL_PLATFORM=surfaceless")
        endif()
    endif()
endif()

# -----------------------------------------------------------------------------
# 7. Opt-in benchmark executable (never used as a flaky pass/fail CI gate)
# -----------------------------------------------------------------------------
if(IRRCRY_BUILD_BENCHMARKS AND IRRCRY_ENABLE_PHYSICS_3D AND IRRCRY_ENABLE_PHYSICS_2D)
    add_executable(IrrCryEditorBenchmarks tools/benchmark/main.cpp)
    target_link_libraries(IrrCryEditorBenchmarks PRIVATE
        IrrCryEditorCore IrrCryEditorPhysics3D IrrCryEditorPhysics2D IrrCryEditorGraph
    )
    irrcry_configure_target(IrrCryEditorBenchmarks)
elseif(IRRCRY_BUILD_BENCHMARKS)
    message(STATUS "IrrCryEditorBenchmarks is omitted because it currently measures both physics worlds.")
endif()

if(IRRCRY_BUILD_BENCHMARKS AND IRRCRY_ENABLE_OPEN_WORLD)
    add_executable(IrrCryEditorOpenWorldBenchmarks tools/benchmark/open_world.cpp)
    target_link_libraries(IrrCryEditorOpenWorldBenchmarks PRIVATE IrrCryEditorOpenWorld)
    irrcry_configure_target(IrrCryEditorOpenWorldBenchmarks)
endif()


if(ENABLE_TESTS)
    if(TARGET IrrCryEditorProject)
        add_executable(IrrCryEditorProjectUnicodePathRegressionTests tests/ProjectUnicodePathRegression.cpp)
        target_link_libraries(IrrCryEditorProjectUnicodePathRegressionTests PRIVATE IrrCryEditorProject)
        target_include_directories(IrrCryEditorProjectUnicodePathRegressionTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        irrcry_configure_target(IrrCryEditorProjectUnicodePathRegressionTests)
        if(MSVC)
            target_compile_options(IrrCryEditorProjectUnicodePathRegressionTests PRIVATE /UNDEBUG)
        else()
            target_compile_options(IrrCryEditorProjectUnicodePathRegressionTests PRIVATE -UNDEBUG)
        endif()
        add_test(NAME IrrCryEditorProjectUnicodePathRegressionTests COMMAND IrrCryEditorProjectUnicodePathRegressionTests)
        set_tests_properties(IrrCryEditorProjectUnicodePathRegressionTests PROPERTIES TIMEOUT 30)
    endif()
    add_executable(IrrCryEditorToolPathRegressionTests tests/ToolPathRegression.cpp)
    target_include_directories(IrrCryEditorToolPathRegressionTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    irrcry_configure_target(IrrCryEditorToolPathRegressionTests)
    if(MSVC)
        target_compile_options(IrrCryEditorToolPathRegressionTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorToolPathRegressionTests PRIVATE -UNDEBUG)
    endif()
    add_test(NAME IrrCryEditorToolPathRegressionTests COMMAND IrrCryEditorToolPathRegressionTests)
    set_tests_properties(IrrCryEditorToolPathRegressionTests PROPERTIES TIMEOUT 30)
endif()

# -----------------------------------------------------------------------------
# 8. Developer command-line tools
# -----------------------------------------------------------------------------
if(IRRCRY_BUILD_DEV_TOOLS)
    if(IRRCRY_ENABLE_PROJECT_FORMAT AND TARGET IrrCryEditorProject AND IRRCRY_ENABLE_ASSETS)
        add_executable(IrrCryEditorProjectCheck tools/project_check/main.cpp)
        set_target_properties(IrrCryEditorProjectCheck PROPERTIES OUTPUT_NAME "irrcry-project-check")
        target_link_libraries(IrrCryEditorProjectCheck PRIVATE IrrCryEditorProject IrrCryEditorAssets IrrCryEditorAssetDatabase IrrCryEditorAssetFormat)
        target_include_directories(IrrCryEditorProjectCheck PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        irrcry_configure_target(IrrCryEditorProjectCheck)
        install(TARGETS IrrCryEditorProjectCheck RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
    endif()

    add_executable(IrrCryEditorGraphCompilerTool tools/graph_compiler/main.cpp)
    set_target_properties(IrrCryEditorGraphCompilerTool PROPERTIES OUTPUT_NAME "irrcry-graph-compiler")
    target_link_libraries(IrrCryEditorGraphCompilerTool PRIVATE IrrCryEditorGraph)
    irrcry_configure_target(IrrCryEditorGraphCompilerTool)

    if(IRRCRY_ENABLE_ASSETS)
        add_executable(IrrCryEditorAssetCheck tools/asset_pipeline/main.cpp)
        set_target_properties(IrrCryEditorAssetCheck PROPERTIES OUTPUT_NAME "irrcry-asset-check")
        target_link_libraries(IrrCryEditorAssetCheck PRIVATE IrrCryEditorAssets)
        irrcry_configure_target(IrrCryEditorAssetCheck)
        install(TARGETS IrrCryEditorAssetCheck RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
    endif()
    add_executable(IrrCryEditorAssetPipeline tools/asset_pipeline/AssetPipeline.cpp)
    set_target_properties(IrrCryEditorAssetPipeline PROPERTIES OUTPUT_NAME "irrcry-asset-pipeline")
    target_link_libraries(IrrCryEditorAssetPipeline PRIVATE IrrCryEditorAssetFormat)
    if(TARGET IrrCryEditorMaterial)
        target_link_libraries(IrrCryEditorAssetPipeline PRIVATE IrrCryEditorMaterial)
        target_compile_definitions(IrrCryEditorAssetPipeline PRIVATE IRRCRY_HAVE_MATERIAL_PIPELINE=1)
    else()
        target_compile_definitions(IrrCryEditorAssetPipeline PRIVATE IRRCRY_HAVE_MATERIAL_PIPELINE=0)
    endif()
    target_include_directories(IrrCryEditorAssetPipeline PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    irrcry_configure_target(IrrCryEditorAssetPipeline)
    install(TARGETS IrrCryEditorAssetPipeline RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
    if(TARGET IrrCryEditorShaderLang)
        add_executable(IrrCryEditorMaterialCompiler tools/material_compiler/main.cpp)
        set_target_properties(IrrCryEditorMaterialCompiler PROPERTIES OUTPUT_NAME "irrcry-material-compiler")
        target_link_libraries(IrrCryEditorMaterialCompiler PRIVATE IrrCryEditorShaderLang IrrCryEditorAssetFormat)
        if(TARGET IrrCryEditorMaterial)
            target_link_libraries(IrrCryEditorMaterialCompiler PRIVATE IrrCryEditorMaterial)
        endif()
        target_include_directories(IrrCryEditorMaterialCompiler PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        irrcry_configure_target(IrrCryEditorMaterialCompiler)
        install(TARGETS IrrCryEditorMaterialCompiler RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
    endif()
    if(IRRCRY_ENABLE_OPEN_WORLD)
        add_executable(IrrCryEditorHlodBaker tools/hlod_baker/main.cpp)
        set_target_properties(IrrCryEditorHlodBaker PROPERTIES OUTPUT_NAME "irrcry-hlod-baker")
        target_link_libraries(IrrCryEditorHlodBaker PRIVATE IrrCryEditorAssetFormat)
        target_include_directories(IrrCryEditorHlodBaker PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        find_package(PNG QUIET)
        if(PNG_FOUND)
            target_link_libraries(IrrCryEditorHlodBaker PRIVATE PNG::PNG)
            target_compile_definitions(IrrCryEditorHlodBaker PRIVATE IRRCRY_HLOD_HAVE_PNG=1)
            message(STATUS "HLOD baker: PNG diffuse-texture atlas baking enabled")
        else()
            target_compile_definitions(IrrCryEditorHlodBaker PRIVATE IRRCRY_HLOD_HAVE_PNG=0)
            message(STATUS "HLOD baker: using generated BMP atlas fallback (libpng not found)")
        endif()
        irrcry_configure_target(IrrCryEditorHlodBaker)
        if(IRRCRY_ENABLE_LEVEL_FORMAT AND TARGET IrrCryEditorLevel)
            # Rev. 11 level cooker: .elevel authoring to .elbin cooked binary.
            add_executable(IrrCryEditorLevelCooker tools/level_cooker/main.cpp)
            set_target_properties(IrrCryEditorLevelCooker PROPERTIES OUTPUT_NAME "irrcry-level-cooker")
            target_link_libraries(IrrCryEditorLevelCooker PRIVATE IrrCryEditorLevel)
            target_include_directories(IrrCryEditorLevelCooker PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
            irrcry_configure_target(IrrCryEditorLevelCooker)
            install(TARGETS IrrCryEditorLevelCooker RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
        endif()
        add_executable(IrrCryEditorPakBuilder tools/pak_builder/main.cpp)
        set_target_properties(IrrCryEditorPakBuilder PROPERTIES OUTPUT_NAME "irrcry-pak-builder")
        target_link_libraries(IrrCryEditorPakBuilder PRIVATE IrrCryEditorAssetFormat)
        target_include_directories(IrrCryEditorPakBuilder PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        irrcry_configure_target(IrrCryEditorPakBuilder)
        install(TARGETS IrrCryEditorHlodBaker IrrCryEditorPakBuilder RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
    endif()
endif()

if(IRRCRY_BUILD_TESTS AND Python3_Interpreter_FOUND AND TARGET IrrCryEditorProjectCheck)
    add_test(NAME IrrCryEditorProjectCheckSmoke
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/project_check_smoke.py"
                "$<TARGET_FILE:IrrCryEditorProjectCheck>")
    set_tests_properties(IrrCryEditorProjectCheckSmoke PROPERTIES TIMEOUT 20 LABELS "project;validation;tool")
endif()

if(IRRCRY_BUILD_TESTS AND Python3_Interpreter_FOUND AND TARGET IrrCryEditorMaterialCompiler AND TARGET IrrCryEditorNvidiaGL33)
    add_test(NAME IrrCryEditorNvidiaShaderEditorIntegrationTests
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/shader/NvidiaShaderEditorIntegrationTests.py"
                "${CMAKE_CURRENT_SOURCE_DIR}" "$<TARGET_FILE:IrrCryEditorMaterialCompiler>")
    set_tests_properties(IrrCryEditorNvidiaShaderEditorIntegrationTests PROPERTIES
        TIMEOUT 30 LABELS "editor;shader;nvidia;integration;static")
endif()

# Full toolchain smoke test. All arguments are passed as distinct process
# arguments and every tool must preserve UTF-8 paths containing spaces and
# shell metacharacters. This complements the editor's standalone game export
# path smoke test and catches regressions in auxiliary cook/build tools.
if(ENABLE_TESTS AND IRRCRY_BUILD_DEV_TOOLS AND IRRCRY_ENABLE_OPEN_WORLD
   AND TARGET IrrCryEditorAssetPipeline
   AND TARGET IrrCryEditorAssetCheck
   AND TARGET IrrCryEditorGraphCompilerTool
   AND TARGET IrrCryEditorMaterialCompiler
   AND TARGET IrrCryEditorLevelCooker
   AND TARGET IrrCryEditorPakBuilder
   AND TARGET IrrCryEditorHlodBaker
   AND TARGET IrrCryEditorVGBaker)
    add_test(NAME IrrCryEditorToolchainUnicodePathSmoke
        COMMAND ${CMAKE_COMMAND}
            "-DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}"
            "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DASSET_PIPELINE=$<TARGET_FILE:IrrCryEditorAssetPipeline>"
            "-DASSET_CHECK=$<TARGET_FILE:IrrCryEditorAssetCheck>"
            "-DGRAPH_COMPILER=$<TARGET_FILE:IrrCryEditorGraphCompilerTool>"
            "-DMATERIAL_COMPILER=$<TARGET_FILE:IrrCryEditorMaterialCompiler>"
            "-DLEVEL_COOKER=$<TARGET_FILE:IrrCryEditorLevelCooker>"
            "-DPAK_BUILDER=$<TARGET_FILE:IrrCryEditorPakBuilder>"
            "-DHLOD_BAKER=$<TARGET_FILE:IrrCryEditorHlodBaker>"
            "-DVG_BAKER=$<TARGET_FILE:IrrCryEditorVGBaker>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/ToolchainUnicodePathSmoke.cmake")
    set_tests_properties(IrrCryEditorToolchainUnicodePathSmoke PROPERTIES RUN_SERIAL TRUE TIMEOUT 120)
endif()

if(IRRCRY_BUILD_TESTS AND IRRCRY_BUILD_DEV_TOOLS AND IRRCRY_ENABLE_OPEN_WORLD AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/open_world/HlodBakerTests.cpp")
    add_executable(IrrCryEditorHlodBakerTests tests/open_world/HlodBakerTests.cpp)
    target_link_libraries(IrrCryEditorHlodBakerTests PRIVATE IrrCryEditorAssetFormat)
    target_compile_definitions(IrrCryEditorHlodBakerTests PRIVATE
        IRRCRY_HLOD_BAKER_PATH="$<TARGET_FILE:IrrCryEditorHlodBaker>")
    irrcry_configure_target(IrrCryEditorHlodBakerTests)
    if(MSVC)
        target_compile_options(IrrCryEditorHlodBakerTests PRIVATE /UNDEBUG)
    else()
        target_compile_options(IrrCryEditorHlodBakerTests PRIVATE -UNDEBUG)
    endif()
    add_dependencies(IrrCryEditorHlodBakerTests IrrCryEditorHlodBaker)
    add_test(NAME IrrCryEditorHlodBakerTests COMMAND IrrCryEditorHlodBakerTests)
    set_tests_properties(IrrCryEditorHlodBakerTests PROPERTIES TIMEOUT 30)
endif()

# -----------------------------------------------------------------------------
# 8a. Standalone game exporter (no Qt or Irrlicht link dependency)
# -----------------------------------------------------------------------------
if(IRRCRY_ENABLE_GAME_EXPORTER)
    add_executable(IrrCryEditorGameRuntime tools/game_runtime/main.cpp)
    target_link_libraries(IrrCryEditorGameRuntime PRIVATE IrrCryEditorAssetFormat IrrCryEditorPlugins)
    target_include_directories(IrrCryEditorGameRuntime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    irrcry_configure_target(IrrCryEditorGameRuntime)
    add_executable(IrrCryEditorGameExporter tools/game_exporter/main.cpp)
    set_target_properties(IrrCryEditorGameExporter PROPERTIES OUTPUT_NAME "irrcry-game-exporter")
    target_include_directories(IrrCryEditorGameExporter PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(IrrCryEditorGameExporter PRIVATE
        IrrCryEditorAssetFormat IrrCryEditorGraph IrrCryEditorBuildPipeline IrrCryEditorPlugins
        IrrCryEditorAssetDatabase)
    if(IRRCRY_FEATURE_PLUGIN_RUNTIME_TARGETS)
        target_link_libraries(IrrCryEditorGameExporter PRIVATE ${IRRCRY_FEATURE_PLUGIN_RUNTIME_TARGETS})
    endif()
    # The CUDA SM30 runtime is a shared library and produces an import library
    # on Windows. Keep an explicit build edge so the exporter cannot reach its
    # link step before nr_cuda_sm30.lib has been generated.
    if(TARGET nr_cuda_sm30)
        add_dependencies(IrrCryEditorGameExporter nr_cuda_sm30)
    endif()
    if(TARGET IrrCryEditorPrefab)
        target_link_libraries(IrrCryEditorGameExporter PRIVATE IrrCryEditorPrefab)
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_PREFABS=1)
    else()
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_PREFABS=0)
    endif()
    if(TARGET IrrCryEditorOpenWorld)
        target_link_libraries(IrrCryEditorGameExporter PRIVATE IrrCryEditorOpenWorld)
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_OPEN_WORLD=1)
    else()
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_OPEN_WORLD=0)
    endif()
    if(TARGET IrrCryEditorProject)
        target_link_libraries(IrrCryEditorGameExporter PRIVATE IrrCryEditorProject)
    endif()
    if(TARGET IrrCryEditorScripting)
        target_link_libraries(IrrCryEditorGameExporter PRIVATE IrrCryEditorScripting)
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_ECLASS_CODEGEN=1)
    else()
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_ECLASS_CODEGEN=0)
    endif()
    if(TARGET IrrCryEditorShaderLang)
        target_link_libraries(IrrCryEditorGameExporter PRIVATE IrrCryEditorShaderLang)
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_SHADER_COMPILER=1)
    else()
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_SHADER_COMPILER=0)
    endif()
    if(TARGET IrrCryEditorMaterial)
        target_link_libraries(IrrCryEditorGameExporter PRIVATE IrrCryEditorMaterial)
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_MATERIAL_COMPILER=1)
    else()
        target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_EXPORT_MATERIAL_COMPILER=0)
    endif()
    target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_DEFAULT_RUNTIME_PATH="$<TARGET_FILE:IrrCryEditorGameRuntime>")
    target_compile_definitions(IrrCryEditorGameExporter PRIVATE IRRCRY_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_dependencies(IrrCryEditorGameExporter IrrCryEditorGameRuntime)
    irrcry_configure_target(IrrCryEditorGameExporter)
    if(IRRCRY_BUILD_TESTS AND TARGET IrrCryEditorTestGamePlugin)
        add_executable(IrrCryEditorGameRuntimePluginTests tests/plugins/GameRuntimePluginIntegrationTests.cpp)
        target_link_libraries(IrrCryEditorGameRuntimePluginTests PRIVATE IrrCryEditorAssetFormat)
        irrcry_configure_target(IrrCryEditorGameRuntimePluginTests)
        if(MSVC)
            target_compile_options(IrrCryEditorGameRuntimePluginTests PRIVATE /UNDEBUG)
        else()
            target_compile_options(IrrCryEditorGameRuntimePluginTests PRIVATE -UNDEBUG)
        endif()
        add_dependencies(IrrCryEditorGameRuntimePluginTests IrrCryEditorTestGamePlugin IrrCryEditorGameRuntime)
        add_test(NAME IrrCryEditorGameRuntimePluginTests
            COMMAND IrrCryEditorGameRuntimePluginTests
                "$<TARGET_FILE:IrrCryEditorGameRuntime>"
                "$<TARGET_FILE:IrrCryEditorTestGamePlugin>"
                "${IRRCRY_PLUGIN_ABI_HASH}")
        set_tests_properties(IrrCryEditorGameRuntimePluginTests PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
        if(TARGET IrrCryEditorProject)
            add_executable(IrrCryEditorGameExportPipelineIntegrationTests
                tests/plugins/GameExportPipelineIntegrationTests.cpp)
            target_link_libraries(IrrCryEditorGameExportPipelineIntegrationTests PRIVATE
                IrrCryEditorProject IrrCryEditorAssetFormat IrrCryEditorCore)
            irrcry_configure_target(IrrCryEditorGameExportPipelineIntegrationTests)
            if(MSVC)
                target_compile_options(IrrCryEditorGameExportPipelineIntegrationTests PRIVATE /UNDEBUG)
            else()
                target_compile_options(IrrCryEditorGameExportPipelineIntegrationTests PRIVATE -UNDEBUG)
            endif()
            add_dependencies(IrrCryEditorGameExportPipelineIntegrationTests
                IrrCryEditorGameExporter IrrCryEditorGameRuntime IrrCryEditorTestGamePlugin)
            add_test(NAME IrrCryEditorGameExportPipelineIntegrationTests
                COMMAND IrrCryEditorGameExportPipelineIntegrationTests
                    "$<TARGET_FILE:IrrCryEditorGameExporter>"
                    "$<TARGET_FILE:IrrCryEditorGameRuntime>"
                    "$<TARGET_FILE:IrrCryEditorTestGamePlugin>"
                    "${IRRCRY_PLUGIN_ABI_HASH}")
            set_tests_properties(IrrCryEditorGameExportPipelineIntegrationTests
                PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
        endif()
    endif()
    install(TARGETS IrrCryEditorGameExporter RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
    install(TARGETS IrrCryEditorGameRuntime RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Runtime)
    install(FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Packaging/VSProjectExport.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Toolchains/LinuxCross.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Toolchains/MacOSCross.cmake"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/irrcry/cmake" COMPONENT Development)
    if(IRRCRY_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples/rev6_sample/Rev6Game.eproj")
        add_test(NAME IrrCryEditorGameExportSmoke
            COMMAND IrrCryEditorGameExporter
                --project "${CMAKE_CURRENT_SOURCE_DIR}/examples/rev6_sample/Rev6Game.eproj"
                --output "${CMAKE_CURRENT_BINARY_DIR}/rev6-export-smoke"
                --runtime "$<TARGET_FILE:IrrCryEditorGameRuntime>"
                --profile legacy --target legacy_gl21)
        set_tests_properties(IrrCryEditorGameExportSmoke PROPERTIES RUN_SERIAL TRUE)
        add_test(NAME IrrCryEditorGameExportPathSmoke
            COMMAND IrrCryEditorGameExporter
                --project "${CMAKE_CURRENT_SOURCE_DIR}/examples/rev6_sample/Rev6Game.eproj"
                --output "${CMAKE_CURRENT_BINARY_DIR}/rev6 export smoke & unicode ü"
                --runtime "$<TARGET_FILE:IrrCryEditorGameRuntime>"
                --profile legacy --target legacy_gl21)
        set_tests_properties(IrrCryEditorGameExportPathSmoke PROPERTIES RUN_SERIAL TRUE)
        if(TARGET IrrCryEditorPrefab AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples/rev8_prefab_export_sample/Rev8PrefabGame.eproj")
            add_test(NAME IrrCryEditorGameExportPrefabSmoke
                COMMAND IrrCryEditorGameExporter
                    --project "${CMAKE_CURRENT_SOURCE_DIR}/examples/rev8_prefab_export_sample/Rev8PrefabGame.eproj"
                    --output "${CMAKE_CURRENT_BINARY_DIR}/rev8-prefab-export-smoke"
                    --runtime "$<TARGET_FILE:IrrCryEditorGameRuntime>"
                    --profile legacy --target legacy_gl21)
            set_tests_properties(IrrCryEditorGameExportPrefabSmoke PROPERTIES RUN_SERIAL TRUE)
        endif()
        if(TARGET IrrCryEditorOpenWorld AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples/rev7_export_sample/Rev7World.eproj")
            add_test(NAME IrrCryEditorGameExportOpenWorldSmoke
                COMMAND IrrCryEditorGameExporter
                    --project "${CMAKE_CURRENT_SOURCE_DIR}/examples/rev7_export_sample/Rev7World.eproj"
                    --output "${CMAKE_CURRENT_BINARY_DIR}/rev7-world-export-smoke"
                    --runtime "$<TARGET_FILE:IrrCryEditorGameRuntime>"
                    --profile legacy --target legacy_gl21)
            set_tests_properties(IrrCryEditorGameExportOpenWorldSmoke PROPERTIES RUN_SERIAL TRUE)
        endif()
    endif()
endif()

# Ship editor-side command-line tools beside IrrCry Editor. The Asset Browser
# and export workflows launch these binaries by path. Dependencies make a
# target-only editor build stage the required tools, including game exporter.
if(TARGET IrrCryEditor)
    foreach(_editor_tool IrrCryEditorAssetPipeline IrrCryEditorGraphCompilerTool IrrCryEditorMaterialCompiler
                         IrrCryEditorHlodBaker IrrCryEditorPakBuilder IrrCryEditorGameExporter IrrCryEditorGameRuntime
                         IrrCryEditorLevelCooker IrrCryEditorAssetCheck IrrCryEditorProjectCheck IrrCryEditorVGBaker)
        if(TARGET ${_editor_tool})
            add_dependencies(IrrCryEditor ${_editor_tool})
            add_custom_command(TARGET IrrCryEditor POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:${_editor_tool}>" "$<TARGET_FILE_DIR:IrrCryEditor>"
                COMMENT "Staging ${_editor_tool} beside IrrCry Editor"
                VERBATIM
            )
        endif()
    endforeach()
endif()

# -----------------------------------------------------------------------------
# 9. Source-formatting helper (opt-in target; does not run during normal builds).
# -----------------------------------------------------------------------------
find_program(IRRCRY_CLANG_FORMAT_EXECUTABLE NAMES clang-format)
if(IRRCRY_CLANG_FORMAT_EXECUTABLE)
    file(GLOB_RECURSE IRRCRY_FORMAT_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.cpp"
    )
    add_custom_target(format
        COMMAND "${IRRCRY_CLANG_FORMAT_EXECUTABLE}" -i ${IRRCRY_FORMAT_SOURCES}
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Formatting project-owned C++ source with clang-format"
        VERBATIM
    )
endif()

# -----------------------------------------------------------------------------
# 10. Optional headless example that demonstrates several runtime modules.
# -----------------------------------------------------------------------------
if(IRRCRY_BUILD_EXAMPLES)
    if(NOT IRRCRY_ENABLE_INPUT OR NOT IRRCRY_ENABLE_AI_NAV OR
       NOT IRRCRY_ENABLE_VFX OR NOT IRRCRY_ENABLE_PROFILER)
        message(FATAL_ERROR "IRRCRY_BUILD_EXAMPLES requires INPUT, AI_NAV, VFX and PROFILER modules.")
    endif()
    add_executable(IrrCryEditorRuntimeSystemsDemo examples/RuntimeSystemsDemo.cpp)
    target_link_libraries(IrrCryEditorRuntimeSystemsDemo PRIVATE
        IrrCryEditorInput IrrCryEditorNavigation IrrCryEditorVFX IrrCryEditorProfiler
    )
    irrcry_configure_target(IrrCryEditorRuntimeSystemsDemo)
    install(TARGETS IrrCryEditorRuntimeSystemsDemo
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development
    )
endif()

# -----------------------------------------------------------------------------
# 11. Component-based installation and CPack
# -----------------------------------------------------------------------------
set(IRRCRY_RUNTIME_TARGETS
    IrrCryEditorCore IrrCryEditorBuildPipeline IrrCryEditorPlugins
    IrrCryEditorPhysicsCore IrrCryEditorGraph IrrCryEditorAssetFormat IrrCryEditorProfiler
    ${IRRCRY_RUNTIME_MODULE_TARGETS}
    IrrCryEditorAudio
)
list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorSpriteAnimation IrrCryEditorScene2D)
if(IRRCRY_BUILD_ENGINE OR ENABLE_GL_UPSCALING_OPENDLSS5_SYCL)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorUpscalingCore)
endif()
if(TARGET nr_cuda_sm30)
    list(APPEND IRRCRY_RUNTIME_TARGETS nr_cuda_sm30)
endif()
if(TARGET IrrCryEditorAnimatedMaterial)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorAnimatedMaterial)
endif()
if(TARGET IrrCryEditorVirtualGeometry)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorVirtualGeometry)
endif()
foreach(_rev8_target IrrCryEditorPrefab IrrCryEditorWorldTools IrrCryEditorDiagnostics IrrCryEditorAnimation)
    if(TARGET ${_rev8_target})
        list(APPEND IRRCRY_RUNTIME_TARGETS ${_rev8_target})
    endif()
endforeach()
if(TARGET IrrCryEditorShaderLang)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorShaderLang)
endif()
if(TARGET IrrCryEditorNvidiaGL33)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorNvidiaGL33)
endif()
if(TARGET IrrCryEditorProject)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorProject)
endif()
if(TARGET IrrCryEditorMaterial)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorMaterial)
endif()
if(IRRCRY_ENABLE_PHYSICS_3D)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorPhysics3D)
endif()
if(IRRCRY_ENABLE_PHYSICS_2D)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorPhysics2D)
endif()
if(IRRCRY_ENABLE_NETWORKING)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorNetwork)
endif()
if(IRRCRY_ENABLE_EVENTS)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorEvents)
endif()
if(IRRCRY_BUILD_ENGINE)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorEngine)
endif()
if(TARGET IrrCryEditorRenderUtilities)
    list(APPEND IRRCRY_RUNTIME_TARGETS IrrCryEditorRenderUtilities)
endif()

# CMake target identifiers cannot contain whitespace. Keep the stable, linkable
# IrrCryEditor* identifiers while branding all produced engine libraries as
# "IrrCry Editor *". The source/archive folder name does not define the product branding.
get_property(_irrcry_all_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_irrcry_target IN LISTS _irrcry_all_targets)
    if(_irrcry_target MATCHES "^IrrCryEditor")
        get_target_property(_irrcry_type ${_irrcry_target} TYPE)
        if(_irrcry_type MATCHES "^(STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY)$")
            string(REGEX REPLACE "^IrrCryEditor" "IrrCry Editor " _irrcry_output_name "${_irrcry_target}")
            set_target_properties(${_irrcry_target} PROPERTIES OUTPUT_NAME "${_irrcry_output_name}")
        endif()
    endif()
endforeach()

if(IRRCRY_FEATURE_PLUGIN_RUNTIME_TARGETS)
    install(TARGETS ${IRRCRY_FEATURE_PLUGIN_RUNTIME_TARGETS} EXPORT IrrCryEditorTargets)
endif()
install(TARGETS ${IRRCRY_RUNTIME_TARGETS}
    EXPORT IrrCryEditorTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Runtime
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Runtime
)
install(FILES "${CMAKE_BINARY_DIR}/irrcry_plugin_abi_hash.txt"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/irrcry" COMPONENT Development)
install(FILES "${CMAKE_BINARY_DIR}/plugins/feature_plugins.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/irrcry/plugins" COMPONENT Development)
install(DIRECTORY src/core src/build src/plugins src/graph src/runtime src/events src/assets_format src/shader_lang src/project src/material src/jobs src/streaming src/graphics src/prefab src/world_tools src/diagnostics src/animation src/scene2d
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/IrrCry Editor"
    COMPONENT Development
    FILES_MATCHING PATTERN "*.h"
)
if(IRRCRY_ENABLE_PHYSICS_2D OR IRRCRY_ENABLE_PHYSICS_3D)
    install(DIRECTORY src/physics/
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/IrrCry Editor/physics"
        COMPONENT Development
        FILES_MATCHING PATTERN "*.h"
    )
endif()
if(IRRCRY_ENABLE_NETWORKING)
    install(DIRECTORY src/network/
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/IrrCry Editor/network"
        COMPONENT Development
        FILES_MATCHING PATTERN "*.h"
    )
endif()
if(IRRCRY_BUILD_ENGINE)
    install(DIRECTORY src/engine/
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/IrrCry Editor/engine"
        COMPONENT Development
        FILES_MATCHING PATTERN "*.h"
    )
endif()
if(IRRCRY_BUILD_GRAPH_EDITOR)
    install(TARGETS IrrCryEditorGraphEditor
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development
    )
    install(FILES
        src/editor/GraphItems.h
        src/editor/GraphEditorWidget.h
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/IrrCry Editor/editor"
        COMPONENT Development
    )
endif()
if(IRRCRY_BUILD_EDITOR)
    install(DIRECTORY src/editor/
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/IrrCry Editor/editor"
        COMPONENT Development
        FILES_MATCHING PATTERN "*.h"
    )
endif()
if(IRRCRY_BUILD_DEV_TOOLS)
    install(TARGETS IrrCryEditorGraphCompilerTool
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development
    )
endif()
if(TARGET IrrCryEditorVGBaker)
    install(TARGETS IrrCryEditorVGBaker RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
endif()
if(IRRCRY_BUILD_EDITOR)
    install(TARGETS IrrCryEditor
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Runtime
    )
    install(DIRECTORY assets/
        DESTINATION "${CMAKE_INSTALL_DATADIR}/IrrCry Editor/editor-assets"
        COMPONENT Development
    )
endif()
install(FILES README.md
    DESTINATION "${CMAKE_INSTALL_DOCDIR}" COMPONENT Development
)
install(FILES ENGINE_SPECIFICATION.txt SPECIFICATION_CHANGELOG.txt
    DESTINATION "${CMAKE_INSTALL_DOCDIR}" COMPONENT Development
)
install(DIRECTORY doc/
    DESTINATION "${CMAKE_INSTALL_DOCDIR}"
    COMPONENT Development
    OPTIONAL
)
install(DIRECTORY docs/
    DESTINATION "${CMAKE_INSTALL_DOCDIR}/html"
    COMPONENT Development
    OPTIONAL
)

set(CPACK_PACKAGE_NAME "IrrCry Editor")
set(CPACK_PACKAGE_VENDOR "IrrCry Editor Project")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "IrrCry Editor: modular 2D/3D game engine and Qt6 developer environment")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "IrrCry Editor")
set(CPACK_PACKAGE_FILE_NAME "IrrCry Editor-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
set(CPACK_COMPONENTS_ALL Runtime Development)
set(CPACK_COMPONENT_RUNTIME_DISPLAY_NAME "IrrCry Editor Runtime libraries")
set(CPACK_COMPONENT_DEVELOPMENT_DISPLAY_NAME "IrrCry Editor developer tools and Qt6 editor")
set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
include(CPack)

if(ENABLE_VIRTUAL_GEOMETRY)
    install(DIRECTORY assets/shaders/rev9/ DESTINATION "${CMAKE_INSTALL_DATADIR}/IrrCry Editor/shaders/rev9" COMPONENT Development OPTIONAL)
endif()
