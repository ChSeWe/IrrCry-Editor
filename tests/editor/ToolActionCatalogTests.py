#!/usr/bin/env python3
"""Static regression checks for the editor's one-QAction-per-tool catalog."""
from __future__ import annotations

from collections import Counter
from pathlib import Path
import re
import sys


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: ToolActionCatalogTests.py <project-root>", file=sys.stderr)
        return 2

    root = Path(sys.argv[1]).resolve()
    editor = root / "src" / "editor"
    main_cpp = (editor / "MainWindow.cpp").read_text(encoding="utf-8")
    main_h = (editor / "MainWindow.h").read_text(encoding="utf-8")
    create_cpp = (editor / "CreateObjectsDock.cpp").read_text(encoding="utf-8")
    qrc_path = editor / "irrcry_editor_icons.qrc"
    qrc = qrc_path.read_text(encoding="utf-8")

    aliases = set(re.findall(r'alias="([^"]+)\.png"', qrc))
    icon_paths = dict(re.findall(r'<file alias="([^"]+\.png)">([^<]+)</file>', qrc))
    icon_catalog = (editor / "EditorIconCatalog.cpp").read_text(encoding="utf-8")
    legacy_aliases = dict(re.findall(
        r'\{QStringLiteral\("([^"]+)"\), QStringLiteral\("([^"]+)"\)\}', icon_catalog
    ))
    require(aliases, "Qt resource file contains no icon aliases")
    for alias, relpath in icon_paths.items():
        require((qrc_path.parent / relpath).resolve().is_file(),
                f"resource file for icon {alias} is missing: {relpath}")

    tool_ids: list[str] = []
    for function in ("addDockTool", "addToolAction", "registerExisting", "registerToolAction"):
        tool_ids.extend(re.findall(
            rf'{function}\(QStringLiteral\("([a-z0-9_.]+)"\)', main_cpp))

    two_d_entries = re.findall(
        r'\{"(scene2d\.[a-z0-9_.]+)"\s*,\s*"[^"]+"\s*,\s*'
        r'Viewport2DTool::[A-Za-z0-9_]+\s*,\s*"([a-z0-9_]+)"\}', main_cpp)
    tool_ids.extend(tool_id for tool_id, _ in two_d_entries)

    creation_entries = re.findall(
        r'\{"([a-z0-9_]+)"\s*,\s*"[^"]+"\s*,\s*"([a-z0-9_]+)"\s*,\s*'
        r'engine::EntityKind::[A-Za-z0-9_]+', create_cpp)
    tool_ids.extend(f"create.{tool_id}" for tool_id, _ in creation_entries)

    counts = Counter(tool_ids)
    duplicates = sorted((tool_id, count) for tool_id, count in counts.items() if count > 1)
    require(not duplicates, f"duplicate stable QAction IDs: {duplicates}")
    require(len(tool_ids) >= 70, f"tool catalog unexpectedly small: {len(tool_ids)} entries")

    used_icons: list[tuple[str, str]] = []
    for match in re.finditer(
        r'(?:addDockTool|addToolAction)\(QStringLiteral\("([^"]+)"\),\s*'
        r'QStringLiteral\("[^"]+"\),\s*QStringLiteral\("([^"]+)"\)', main_cpp):
        used_icons.append((match.group(1), match.group(2)))
    used_icons.extend((tool_id, icon) for tool_id, icon in two_d_entries)
    used_icons.extend((f"create.{tool_id}", icon) for tool_id, icon in creation_entries)
    for tool_id, icon in used_icons:
        resolved_icon = legacy_aliases.get(icon, icon)
        require(resolved_icon in aliases,
                f"tool {tool_id} uses missing Qt icon alias: {icon} (resolved to {resolved_icon})")

    require("QHash<QString, QAction*> m_toolActions" in main_h,
            "MainWindow has no canonical QAction registry")
    require("QAction* toolAction(const QString& id) const" in main_h,
            "public toolAction(id) accessor is missing")
    require("QStringList toolActionIds() const" in main_h,
            "public toolActionIds() accessor is missing")
    require('action->setObjectName(QStringLiteral("tool.%1").arg(id))' in main_cpp,
            "stable QAction objectName assignment is missing")
    require("action->setData(id)" in main_cpp,
            "stable QAction ID is not stored in QAction::data")
    require("toolsMenu->addAction(action)" in main_cpp and
            "windowMenu->addAction(action)" in main_cpp,
            "same registered QAction is not reused by Tools and Window menus")
    require("button->setDefaultAction(action)" in create_cpp,
            "object creation palette buttons do not use their canonical QActions")
    require("QAction* canonical = registerToolAction" in main_cpp,
            "duplicate registrations are not routed to the canonical QAction")

    # Verify each dock activation target is a real widget objectName or tab.
    source_text = "\n".join(p.read_text(encoding="utf-8") for p in editor.glob("*.cpp"))
    object_names = set(re.findall(r'setObjectName\(QStringLiteral\("([^"]+)"\)\)', source_text))
    focus_targets = re.findall(r'focusTool\(QStringLiteral\("([^"]+)"\)\)', main_cpp)
    missing_focus = sorted(set(focus_targets) - object_names)
    require(not missing_focus, f"QAction focus targets do not exist: {missing_focus}")

    # Tab labels referenced by individual actions must exist in the relevant dock.
    for cpp_name, requested in (
        ("TerrainEnvDock.cpp", re.findall(
            r'm_terrainEnvWidget->activateToolPage\(QStringLiteral\("([^"]+)"\)\)', main_cpp)),
        ("Rev6ToolsDock.cpp", re.findall(
            r'm_rev6ToolsWidget->activateToolPage\(QStringLiteral\("([^"]+)"\)\)', main_cpp)),
        ("UnityToolsDock.cpp", re.findall(
            r'm_unityToolsWidget->activateToolPage\(QStringLiteral\("([^"]+)"\)\)', main_cpp)),
        ("DiagnosticsDock.cpp", re.findall(
            r'm_diagnosticsWidget->activateToolPage\(QStringLiteral\("([^"]+)"\)\)', main_cpp)),
    ):
        if not requested:
            continue
        text = (editor / cpp_name).read_text(encoding="utf-8")
        if cpp_name == "DiagnosticsDock.cpp":
            available = set(re.findall(r'addTab\([^,]+,\s*(?:icons::get\(QStringLiteral\("[^"]+"\)\),\s*)?QStringLiteral\("([^"]+)"\)', text))
        else:
            available = set(re.findall(r'addTab\([^,]+,\s*(?:icons::get\(QStringLiteral\("[^"]+"\)\),\s*)?QStringLiteral\("([^"]+)"\)', text))
        missing_tabs = sorted(set(requested) - available)
        require(not missing_tabs, f"{cpp_name}: QAction references missing tabs: {missing_tabs}")

    print(f"PASS: {len(tool_ids)} unique tool IDs, {len(used_icons)} icon references, "
          f"{len(focus_targets)} focus targets and canonical QAction reuse validated")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        raise SystemExit(1)
