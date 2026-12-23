#!/usr/bin/env python3
"""Static integration checks for hierarchy-aware editor copy/cut/paste/duplicate."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
main_cpp = (root / "src/editor/MainWindow.cpp").read_text(encoding="utf-8")
main_h = (root / "src/editor/MainWindow.h").read_text(encoding="utf-8")
scene_cpp = (root / "src/engine/IrrlichtSceneService.cpp").read_text(encoding="utf-8")
scene_h = (root / "src/engine/IrrlichtSceneService.h").read_text(encoding="utf-8")

checks = {
    "Edit menu exposes Cut/Copy/Paste/Duplicate/Clone": all(
        f'QStringLiteral("{label}")' in main_cpp
        for label in ("Cut Selected", "Copy Selected", "Paste Entities", "Duplicate Selected", "Clone Selected")
    ),
    "standard cut/paste and legacy clone/duplicate shortcuts are wired": all(
        item in main_cpp for item in ("QKeySequence::Cut", "QKeySequence::Paste", "QKeySequence::Copy", "Ctrl+D")
    ),
    "copy includes selected entity descendants": "getEntityChildren(id)" in main_cpp,
    "selected ancestors are normalized before serialization": "hasSelectedAncestor" in main_cpp,
    "external parent links detach in copied prefab": "detachExternalParents" in scene_cpp and "rec->parentId = {};" in scene_cpp,
    "prefab paste offsets roots without shifting child-local transforms": "const core::Vec3 rootOffset = oldParent == 0 ? offset : core::Vec3{};" in scene_cpp and " + rootOffset.x" in scene_cpp,
    "paste uses undoable prefab instantiation": "instantiatePrefabUndoable(immutablePath, worldOffset)" in main_cpp,
    "paste source remains immutable for undo/redo": "irrcry_prefab_command_XXXXXX.prefab" in main_cpp and "intentionally remains alive" in main_cpp,
    "duplicate and clone share hierarchy-aware snapshot path": "copySelectedEntitiesToClipboard(&error)" in main_cpp and "pasteEntitiesFromClipboard(worldOffset)" in main_cpp,
    "service API keeps legacy call compatibility": "bool detachExternalParents = false" in scene_h,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + " " + name)
if failed:
    raise SystemExit(f"{len(failed)} clipboard/duplicate integration check(s) failed")
print(f"{len(checks)}/{len(checks)} clipboard/duplicate integration checks passed")
