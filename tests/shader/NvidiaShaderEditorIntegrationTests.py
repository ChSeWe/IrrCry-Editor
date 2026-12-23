#!/usr/bin/env python3
"""Static editor wiring + executable CLI smoke test for the NVIDIA GLSL 330 target."""
from __future__ import annotations
import pathlib
import subprocess
import sys
import tempfile

root = pathlib.Path(sys.argv[1]).resolve()
compiler = pathlib.Path(sys.argv[2]).resolve()

def read(rel: str) -> str:
    return (root / rel).read_text(encoding="utf-8")

# The editor's Shader and Material target selectors are synchronized, and the
# Asset Browser warmup target follows the same selection.
rev6 = read("src/editor/Rev6ToolsDock.cpp")
rev6_h = read("src/editor/Rev6ToolsDock.h")
asset = read("src/editor/AssetBrowserDock.cpp")
asset_h = read("src/editor/AssetBrowserDock.h")
main = read("src/editor/MainWindow.cpp")
assert '"nvidia_kepler_gl33"' in rev6
assert "shaderTargetChanged" in rev6 and "shaderTargetChanged" in rev6_h
assert "setShaderTargetId" in asset and "setShaderTargetId" in asset_h
assert "warmupTarget" in asset and "m_shaderTargetId" in asset
assert "setShaderTargetId(targetId)" in main
assert 'arguments << inputPath << cookedPath << m_shaderTargetId' in asset
assert '"nvidia_kepler_gl33"' in main

# Driver disk cache setup occurs before QApplication; shared context remains a
# host-provided hook, not a fabricated context implementation.
main_entry = read("src/editor/main.cpp")
assert main_entry.index("configureNvidiaShaderDiskCache") < main_entry.index("QApplication app(")
runtime_h = read("src/shader_lang/NvidiaShaderRuntime.h")
runtime_cpp = read("src/shader_lang/NvidiaShaderRuntime.cpp")
for capability in ("GL_ARB_get_program_binary", "GL_ARB_parallel_shader_compile", "GL_ARB_separate_shader_objects"):
    assert capability in runtime_cpp
assert "createAndMakeWorkerCurrent" in runtime_h
assert "WaitSync(fence" in runtime_cpp
assert "glFinish(" not in runtime_cpp

# Unity-style scene ordering uses enabled-only contiguous indices, preserves
# the active scene by path on settings edits and the runtime/exporter resolves
# the same enabled-scene index space.
sequence = read("src/project/SceneSequence.cpp")
project = read("src/project/ProjectFile.cpp")
build_settings = read("src/editor/Rev6ToolsDock.cpp")
events = read("src/editor/MainWindow.cpp")
exporter = read("tools/game_exporter/main.cpp")
runtime = read("tools/game_runtime/main.cpp")
assert "if (!scene.enabled) continue" in sequence
assert "updateConfiguration" in sequence and "find(path)" in sequence
assert "enabledBuildIndex" in build_settings
assert 'cmd.target.rfind("build:"' in events
assert '"buildIndex"' in exporter
assert "scene-index" in runtime
assert '"nvidia_kepler_gl33"' in read("tools/material_compiler/main.cpp")
material_graph = read("src/material/MaterialGraph.cpp")
assert "driver_compile=async_shared_context" in material_graph

with tempfile.TemporaryDirectory(prefix="irrcry-nvidia-shader-cli-") as temp:
    work = pathlib.Path(temp)
    source = work / "Test.eshader"
    output = work / "Test.easset"
    source.write_text(
        "shader_type spatial;\n"
        "void vertex() { VERTEX.x += 0.0; }\n"
        "void fragment() { ALBEDO = vec3(0.7, 0.4, 0.2); }\n",
        encoding="utf-8",
    )
    result = subprocess.run(
        [str(compiler), str(source), str(output), "nvidia_kepler_gl33"],
        capture_output=True, text=True, timeout=20,
    )
    assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
    assert output.is_file() and output.stat().st_size > 64
    payload = output.read_bytes()
    for marker in (b"#version 330 core", b"target=nvidia_kepler_gl33",
                   b"driver_compile=async_shared_context",
                   b"program_binary=GL_ARB_get_program_binary_if_supported",
                   b"worker_count=1", b"program_registry=deduplicated"):
        assert marker in payload, f"missing compiled shader metadata: {marker!r}"

print("NVIDIA shader editor integration and CLI target tests: PASS")
