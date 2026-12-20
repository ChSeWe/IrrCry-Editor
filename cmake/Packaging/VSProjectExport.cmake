# Build a self-contained, editable source export that can be opened as a CMake project.
# Usage:
#   cmake -DIRRCRY_EXPORT_SOURCE_DIR=<project> -DIRRCRY_EXPORT_DEST=<destination> \
#         -P cmake/Packaging/VSProjectExport.cmake
if(NOT DEFINED IRRCRY_EXPORT_SOURCE_DIR OR NOT IS_DIRECTORY "${IRRCRY_EXPORT_SOURCE_DIR}")
    message(FATAL_ERROR "IRRCRY_EXPORT_SOURCE_DIR must name the engine source directory")
endif()
if(NOT DEFINED IRRCRY_EXPORT_DEST)
    message(FATAL_ERROR "IRRCRY_EXPORT_DEST must name the editable project export directory")
endif()

get_filename_component(_source "${IRRCRY_EXPORT_SOURCE_DIR}" ABSOLUTE)
get_filename_component(_dest "${IRRCRY_EXPORT_DEST}" ABSOLUTE)
if(_dest STREQUAL _source OR _dest MATCHES "^${_source}(/|$)")
    message(FATAL_ERROR "Editable export destination must be outside the source tree")
endif()
file(MAKE_DIRECTORY "${_dest}")

set(_root_files
    CMakeLists.txt CMakePresets.json README.md LICENSE NOTICE
    .clang-format .clang-tidy .gitignore .gitattributes
)
foreach(_file IN LISTS _root_files)
    if(EXISTS "${_source}/${_file}")
        file(COPY "${_source}/${_file}" DESTINATION "${_dest}")
    endif()
endforeach()

set(_directories
    .github assets cmake docs examples packaging public scripts src tests third_party tools
)
foreach(_directory IN LISTS _directories)
    if(IS_DIRECTORY "${_source}/${_directory}")
        file(COPY "${_source}/${_directory}" DESTINATION "${_dest}"
            PATTERN ".git" EXCLUDE
            PATTERN ".vs" EXCLUDE
            PATTERN "build" EXCLUDE
            PATTERN "build-*" EXCLUDE
            PATTERN "build_*" EXCLUDE
            PATTERN "CMakeFiles" EXCLUDE
            PATTERN "Testing" EXCLUDE
            PATTERN ".autosave" EXCLUDE
            PATTERN "node_modules" EXCLUDE
        )
    endif()
endforeach()

file(WRITE "${_dest}/README_EDITABLE_VS.md"
"# IrrCry Editor — editable source export\n\n"
"This is a CMake source project. Open this folder in Visual Studio's **Open a local folder** workflow.\n\n"
"## Windows\n\n"
"- Visual Studio 2022: use `windows-vs2022-editor-release-legacy`.\n"
"- Visual Studio 2026: use `windows-vs2026-editor-release-legacy` with CMake 4.2 or newer.\n"
"- Set Qt6 and Irrlicht SDK paths locally in CMake cache variables or `CMakeUserPresets.json`; that user-local file is intentionally not exported.\n\n"
"## Linux\n\n"
"Use Visual Studio's C++ Linux workload with SSH/WSL, or configure the Linux toolchain with an explicit target compiler and optional sysroot.\n\n"
"## macOS\n\n"
"Use a connected macOS host with Xcode, Apple Clang and the macOS SDK. A Windows host does not provide the Apple SDK.\n\n"
"The export contains editable sources and presets; it does not claim that foreign-platform binaries were built.\n")
