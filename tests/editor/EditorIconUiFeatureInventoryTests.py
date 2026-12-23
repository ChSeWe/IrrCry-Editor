#!/usr/bin/env python3
"""Static integration checks for the supplied Qt UI reference and editor icon/feature resources."""
from __future__ import annotations

import csv
import json
import pathlib
import re
import struct
import sys
import xml.etree.ElementTree as ET


def fail(message: str) -> None:
    raise SystemExit(f"FAIL: {message}")


def png_info(path: pathlib.Path):
    data = path.read_bytes()
    if len(data) < 33 or data[:8] != b"\x89PNG\r\n\x1a\n":
        fail(f"not a PNG: {path}")
    width, height, bit_depth, color_type = struct.unpack(">IIBB", data[16:26])
    return width, height, bit_depth, color_type


def main(root: pathlib.Path) -> None:
    icon_dir = root / "assets/icons/editor_ui"
    manifest_path = icon_dir / "ICON_MANIFEST.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    icons = manifest.get("icons", [])
    ids = [entry["id"] for entry in icons]
    if len(ids) != len(set(ids)):
        fail("icon IDs must be unique")
    if len(icons) < 95:
        fail(f"expected 95+ integrated icons, got {len(icons)}")
    if manifest.get("providedCount") != 64:
        fail("provided concept pack icon count must remain 64")
    if manifest.get("createdCount", 0) != 36:
        fail("the editor-specific icon set must contain 36 new icons")
    provided = sum(1 for entry in icons if entry.get("source") == "provided-concept-pack")
    created = sum(1 for entry in icons if entry.get("source") == "newly-created-for-editor")
    if provided != 64 or created != 36:
        fail(f"unexpected icon provenance split: {provided} supplied, {created} created")
    for entry in icons:
        png = root / entry["file"]
        if not png.is_file():
            fail(f"missing icon file: {png}")
        width, height, bit_depth, color_type = png_info(png)
        if (width, height) != (128, 128):
            fail(f"icon must be 128x128: {png} has {width}x{height}")
        if color_type not in (4, 6):
            fail(f"icon must retain alpha transparency: {png} color_type={color_type}")

    qrc_path = root / "src/editor/irrcry_editor_icons.qrc"
    qrc = ET.parse(qrc_path).getroot()
    qrc_aliases = {node.attrib.get("alias") for node in qrc.findall(".//file")}
    for entry in icons:
        if pathlib.Path(entry["file"]).name not in qrc_aliases:
            fail(f"QRC missing icon alias: {entry['id']}")

    catalog = json.loads((root / "assets/editor/cryengine_sandbox_features.json").read_text(encoding="utf-8"))
    features = [(group, feature) for group in catalog["groups"] for feature in group["features"]]
    if len(features) != 6 or any(feature["status"] != "implemented" for _, feature in features):
        fail("the audited Sandbox catalog must contain exactly 6 independently accepted implemented entries")

    list_path = root / "doc/features/FEATURE_LIST_ONE_PER_LINE.txt"
    overview_path = root / "doc/features/FEATURES_OVERVIEW.txt"
    rows = list_path.read_text(encoding="utf-8").splitlines()
    if len(rows) != 56 or any(not row.strip() for row in rows):
        fail(f"expected exactly 56 non-empty one-feature-per-line entries, got {len(rows)}")
    for group, feature in features:
        token = f"[ID: {feature['id']}]"
        if sum(token in row for row in rows) != 1:
            fail(f"feature list must contain exactly one line for {feature['id']}")
    overview = overview_path.read_text(encoding="utf-8")
    for group, feature in features:
        if feature["label"] not in overview or feature["details"] not in overview:
            fail(f"detailed feature overview missing {feature['id']}")

    reference_ui = root / "doc/reference/UI/IrrCryEditor_Qt6_REFERENCE_ONLY.ui"
    layout_spec = root / "doc/reference/UI/UI_LAYOUT_SPEC_REFERENCE.md"
    if not reference_ui.is_file() or not layout_spec.is_file():
        fail("reference .ui and layout spec must be retained in documentation")
    ui_root = ET.parse(reference_ui).getroot()
    if ui_root.tag != "ui" or ui_root.findtext("class") != "IrrCryEditorMainWindow":
        fail("the exact uploaded Qt Designer reference file was not preserved")

    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    if "IrrCryEditor_Qt6_REFERENCE_ONLY.ui" in cmake or "IrrCryEditor_Qt6.ui" in cmake:
        fail("reference .ui must not be added as a UIC-generated source file")
    if "EditorIconUiFeatureInventoryTests.py" not in cmake:
        fail("static test is not registered in CMake")

    main_cpp = (root / "src/editor/MainWindow.cpp").read_text(encoding="utf-8")
    for required in [
        'QStringLiteral("&Build")', 'QStringLiteral("&Play")', 'QStringLiteral("&Debug")',
        'QStringLiteral("Create Object")', 'QStringLiteral("Level Explorer")',
        'QStringLiteral("Material Editor")', 'QStringLiteral("Track View / Sequencer")',
        'splitDockWidget(m_createObjectsDock, m_outlinerDock, Qt::Vertical)',
        'splitDockWidget(m_assetBrowserDock, m_rollupInspectorDock, Qt::Horizontal)',
        'tabifyDockWidget(m_trackViewDock, m_flowGraphDock)',
    ]:
        if required not in main_cpp:
            fail(f"C++ UI reconstruction missing: {required}")
    if "makeFloatingTool" in main_cpp:
        fail("reference workspace panels must be native docked panels, not first-launch floating windows")

    icon_catalog = (root / "src/editor/EditorIconCatalog.cpp").read_text(encoding="utf-8")
    icon_header = (root / "src/editor/EditorIconCatalog.h").read_text(encoding="utf-8")
    if "project_file.png" not in icon_catalog or "assetTypeIcon" not in icon_catalog:
        fail("icon catalog is not using the replacement icon set")
    if "applyButtonIcon" not in icon_catalog or "applyButtonIcon" not in icon_header:
        fail("shared icon+text button helper is missing")

    # Every literal icon ID used by C++ must resolve to an embedded canonical icon.
    aliases = dict(re.findall(
        r'\{QStringLiteral\("([^"]+)"\), QStringLiteral\("([^"]+)"\)\}', icon_catalog
    ))
    used_ids = set()
    for source in (root / "src/editor").glob("*.cpp"):
        code = source.read_text(encoding="utf-8", errors="replace")
        for pattern in (
            r'icons::(?:get|applyIconOnly|applyButtonIcon|apply)\([^\n]*?QStringLiteral\("([^"]+)"\)',
            r'setDockIcon\([^\n]*?QStringLiteral\("([^"]+)"\)',
        ):
            used_ids.update(re.findall(pattern, code))
    missing_ids = sorted(icon_id for icon_id in used_ids if aliases.get(icon_id, icon_id) not in ids)
    if missing_ids:
        fail(f"C++ references icon IDs without an embedded asset or alias: {missing_ids}")

    outliner = (root / "src/editor/OutlinerDock.cpp").read_text(encoding="utf-8")
    if 'setIcon(0, icons::get' not in outliner or "entityIconName" not in outliner:
        fail("Level Explorer rows are missing semantic icons")
    for relative, tokens in {
        "src/editor/TrackViewDock.cpp": ["applyButtonIcon", "keyframe", "Sequence properties"],
        "src/editor/GraphEditorWidget.cpp": ["applyButtonIcon", "condition_node", "game_variable"],
        "src/editor/EventDock.cpp": ["applyButtonIcon", "event_trigger", "condition_node"],
        "src/editor/Rev6ToolsDock.cpp": ["applyButtonIcon", "shader_compile", "material_graph"],
        "src/editor/TerrainEnvDock.cpp": ["applyButtonIcon", "heightmap", "sun_light"],
        "src/editor/InspectorDock.cpp": ["applyButtonIcon", "object_reference", "layer_stack"],
    }.items():
        code = (root / relative).read_text(encoding="utf-8", errors="replace")
        for token in tokens:
            if token not in code:
                fail(f"{relative} is missing the expected icon adaptation: {token}")

    # The toolbar must reuse the File-menu QAction objects; duplicate commands
    # cause split shortcut/state behavior and are rejected by this test.
    if "addToolbarAction" in main_cpp:
        fail("toolbar still creates duplicate actions instead of reusing canonical QActions")
    for action in ("newAction", "openProjectAction", "openAction", "saveAction", "exportGameAction", "buildSettingsAction"):
        if f"m_mainToolBar->addAction({action})" not in main_cpp:
            fail(f"main toolbar does not reuse {action}")
    if 'QStringLiteral("redo")' not in main_cpp:
        fail("Redo action is not using the dedicated redo icon")

    mapping_doc = root / "doc/reference/UI/CPP_UI_IMPLEMENTATION_MAP.md"
    if not mapping_doc.is_file():
        fail("C++ UI implementation map is missing")
    mapping = mapping_doc.read_text(encoding="utf-8")
    for token in ("CreateObjectsDock", "OutlinerDock", "IrrViewportWidget", "AssetBrowserDock", "Rev6ToolsDock", "InspectorDock", "TrackViewDock", "GraphEditorWidget", "ConsoleDock"):
        if token not in mapping:
            fail(f"C++ UI map is missing {token}")
    preview = icon_dir / "ICON_CATALOG_PREVIEW.png"
    if not preview.is_file():
        fail("all-icon contact sheet preview is missing")

    print(f"PASS: {len(icons)} icons ({manifest['providedCount']} supplied + {manifest['createdCount']} created)")
    print(f"PASS: {len(rows)} one-line feature requirements ({len(features)} currently selectable + {len(rows) - len(features)} retained but not selectable)")
    print("PASS: reference Qt .ui parsed but excluded from UIC/C++ widget generation")
    print("PASS: C++ dock layout, menus, tool icons and Level Explorer icons are integrated")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        fail("usage: EditorIconUiFeatureInventoryTests.py <project-root>")
    main(pathlib.Path(sys.argv[1]).resolve())
