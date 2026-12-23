#!/usr/bin/env python3
"""Guard the desktop editor's executable target and Windows GUI-subsystem setup."""
from __future__ import annotations

import sys
from pathlib import Path


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"FAIL: {message}")


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit("usage: EditorApplicationTargetTests.py <project-root>")

    root = Path(sys.argv[1]).resolve()
    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    main_cpp = (root / "src/editor/main.cpp").read_text(encoding="utf-8")

    editor_anchor = "# The editor owns the process entry point in src/editor/main.cpp."
    require(editor_anchor in cmake, "editor target rationale/comment is missing")
    editor_start = cmake.index(editor_anchor)
    editor_end = cmake.index("# -----------------------------------------------------------------------------\n# 6. Automated tests", editor_start)
    editor_block = cmake[editor_start:editor_end]

    require("qt_add_executable(IrrCryEditor\n" in editor_block,
            "desktop editor must be declared through Qt's executable helper")
    require("src/editor/main.cpp" in editor_block,
            "the desktop executable source list must contain src/editor/main.cpp")
    require("find_package(Qt6 6.12 REQUIRED COMPONENTS Widgets)" in cmake,
            "the desktop target must require the Qt 6.12 Widgets package")
    require("Qt6::Widgets" in editor_block,
            "the desktop executable must link Qt6::Widgets and its Qt Core entrypoint integration")
    require("add_library(IrrCryEditor MODULE" not in editor_block,
            "desktop application must not be declared as a loadable module")
    require("int main(" in main_cpp,
            "the executable target must include the process entry point")
    require("WIN32_EXECUTABLE ON" in editor_block,
            "Windows editor must use the GUI subsystem instead of opening a console")

    install_anchor = "install(TARGETS IrrCryEditor\n"
    require(install_anchor in cmake, "editor install rule is missing")
    install_block = cmake[cmake.index(install_anchor):]
    install_block = install_block.split("\n    )", 1)[0]
    require("RUNTIME DESTINATION" in install_block,
            "editor executable must be installed through the RUNTIME artifact rule")
    require("COMPONENT Runtime" in install_block,
            "editor executable must be assigned to the Runtime install component")
    require("LIBRARY DESTINATION" not in install_block,
            "editor executable must not be installed as a library/module")

    for path in (
        "src/build/BuildPipeline.h",
        "src/build/BuildPipeline.cpp",
        "tests/build/BuildPipelineTests.cpp",
    ):
        require((root / path).is_file(), f"CMake-listed source is missing: {path}")

    print("PASS: Qt executable helper, Qt6 Widgets linkage, Windows GUI subsystem, runtime install rule, and BuildPipeline sources are consistent")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
