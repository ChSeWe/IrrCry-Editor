# Irrlicht 1.8.5 SDK/imported-library discovery.
# Irrlicht 1.8.5 does not ship a supported modern CMake package in this project, so the
# user supplies a prebuilt SDK or a separately built library via IRRLICHT_ROOT.

find_path(IRRLICHT_INCLUDE_DIR
    NAMES irrlicht.h
    HINTS
        "${IRRLICHT_ROOT}/include"
        "$ENV{IRRLICHT_ROOT}/include"
)

find_library(IRRLICHT_LIBRARY
    NAMES Irrlicht libIrrlicht IrrlichtStatic
    HINTS
        "${IRRLICHT_ROOT}/lib/x64-msvc"
        "${IRRLICHT_ROOT}/lib/Win64-visualStudio"
        "${IRRLICHT_ROOT}/lib"
        "${IRRLICHT_ROOT}/lib/Linux"
        "$ENV{IRRLICHT_ROOT}/lib/x64-msvc"
        "$ENV{IRRLICHT_ROOT}/lib/Win64-visualStudio"
        "$ENV{IRRLICHT_ROOT}/lib"
)

if(NOT IRRLICHT_INCLUDE_DIR OR NOT IRRLICHT_LIBRARY)
    message(FATAL_ERROR
        "Irrlicht 1.8.5 SDK not found. Set IRRLICHT_ROOT to a folder containing include/irrlicht.h "
        "and a compatible library (for example lib/x64-msvc/Irrlicht.lib). "
        "The SDK is not included in this source archive.")
endif()

if(NOT TARGET Irrlicht::Irrlicht)
    add_library(Irrlicht::Irrlicht UNKNOWN IMPORTED GLOBAL)
    set_target_properties(Irrlicht::Irrlicht PROPERTIES
        IMPORTED_LOCATION "${IRRLICHT_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${IRRLICHT_INCLUDE_DIR}"
    )
endif()
