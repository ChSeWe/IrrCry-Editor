#!/usr/bin/env python3
"""Validate the generated, build-selected UE/Unity/Godot-inspired plugin catalog."""
from __future__ import annotations
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(sys.argv[1]).resolve()
BUILD = pathlib.Path(sys.argv[2]).resolve()
manifest_path = BUILD / "plugins" / "feature_plugins.json"
assert manifest_path.is_file(), f"generated feature plugin manifest missing: {manifest_path}"
data = json.loads(manifest_path.read_text(encoding="utf-8"))
assert data.get("schemaVersion") == 1
assert re.fullmatch(r"[0-9a-fA-F]{64}", data.get("abiHash", "")), "invalid plugin ABI hash"
plugins = data.get("plugins")
assert isinstance(plugins, list) and len(plugins) == 26, f"expected 26 plugin records, got {len(plugins) if isinstance(plugins, list) else 'not an array'}"
by_id = {plugin.get("id"): plugin for plugin in plugins}
assert len(by_id) == len(plugins), "duplicate feature plugin id"
expected_on = {
    "Plugin_EnhancedInput", "Plugin_JobSystem", "Plugin_SoftAssetRef",
    "Plugin_RenderResourceViewer", "Plugin_ShaderWarmup", "Plugin_NvidiaGL33ShaderRuntime", "Plugin_ShadowMesh",
    "Plugin_MultiMeshInstancing", "Plugin_MaterialDesigner", "Plugin_ShaderInclude",
    "Plugin_TileMapLayer", "Plugin_SpriteAtlasV2", "Plugin_AudioRandomizer",
}
expected_off = {
    "Plugin_PCGSplines", "Plugin_AnimationModifiers", "Plugin_NavMeshAutoMerge",
    "Plugin_UIToolkit", "Plugin_Substance", "Plugin_ScaleformGFx", "Plugin_Wwise",
    "Plugin_FMOD", "Plugin_ADX2", "Plugin_CryLegacyTools",
    "Plugin_ExperimentalHighEnd", "Plugin_VirtualGeometry", "Plugin_OpenDLSSNrCudaCompat",
}
assert set(by_id) == expected_on | expected_off, "feature plugin set differs from documented candidate list"
for plugin_id in expected_on:
    record = by_id[plugin_id]
    assert record["defaultEnabled"] is True, f"{plugin_id} must default ON"
    assert record["buildEnabled"] is True and record["status"] == "enabled", f"{plugin_id} default build is not enabled: {record}"
for plugin_id in expected_off:
    record = by_id[plugin_id]
    assert record["defaultEnabled"] is False, f"{plugin_id} must default OFF"
    assert record["buildEnabled"] is False, f"{plugin_id} unexpectedly enabled by default"
for record in plugins:
    assert record["type"] in {"Runtime", "Editor", "EditorRuntime"}
    assert record["loadingPhase"] in {"PreConfig", "Core", "PostConfig", "PostEngine", "Editor", "OnDemand"}
    assert record["linkageMode"] == "static-target-bundle", "do not mislabel CMake target bundles as dynamic DLL plugins"
    assert isinstance(record.get("targets"), list)

options = (ROOT / "cmake" / "FeaturePluginOptions.cmake").read_text(encoding="utf-8")
registry = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
registration = (ROOT / "cmake" / "FeaturePlugins.cmake").read_text(encoding="utf-8")
for record in plugins:
    option = record["option"]
    assert f"option({option} " in options, f"missing build option for {record['id']}"
    assert f"ID {record['id']}" in registry, f"missing CMake registry entry for {record['id']}"
assert "IRRCRY_FEATURE_PLUGIN_RUNTIME_TARGETS" in registry
assert "IRRCRY_FEATURE_PLUGIN_EDITOR_TARGETS" in registry
assert "target_link_libraries(IrrCryEditorGameExporter" in registry
assert "target_link_libraries(IrrCryEditor PRIVATE ${IRRCRY_FEATURE_PLUGIN_EDITOR_TARGETS})" in registry
assert "target_link_libraries(IrrCryEditorEngine PUBLIC ${IRRCRY_FEATURE_PLUGIN_RUNTIME_TARGETS})" in registry
assert "file(WRITE \"${CMAKE_BINARY_DIR}/plugins/feature_plugins.json\"" in registration
print(f"PASS: {len(plugins)} build-selected feature plugin records; {len(expected_on)} ON and {len(expected_off)} opt-in/OFF defaults")
