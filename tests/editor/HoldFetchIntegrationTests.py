#!/usr/bin/env python3
"""Static source integration for session-scoped Hold/Fetch scene snapshots."""
from pathlib import Path
import sys
root = Path(sys.argv[1]).resolve()
h = (root / "src/editor/MainWindow.h").read_text(encoding="utf-8")
c = (root / "src/editor/MainWindow.cpp").read_text(encoding="utf-8")
checks = {
    "hold file is owned by the main window": "QTemporaryFile* m_holdSnapshotFile" in h and "new QTemporaryFile" in c,
    "hold snapshots use native 3D and 2D scene serializers": "saveLevelToFile(path.toUtf8().toStdString(), &error)" in c and "saveTscnToFile(path.toUtf8().toStdString(), {}, &error)" in c,
    "hold records whether the active document is 2D or 3D": "m_holdSnapshotIs2D = hold2D" in c and "bool m_holdSnapshotIs2D" in h,
    "hold snapshot uses automatic temporary cleanup": "holdFile->setAutoRemove(true)" in c,
    "hold action is available with documented shortcut": "Hold Scene" in c and "Ctrl+Alt+H" in c,
    "fetch requires an existing held snapshot": "m_holdSnapshotFile == nullptr" in c and "QFileInfo::exists" in c,
    "fetch confirms replacement and clears stale undo history": "Replace the current %1 scene" in c and "m_undoStack->clear()" in c,
    "fetch restores either the 3D level or the 2D TSCN scene": "loadLevelFromFile(m_holdSnapshotFile" in c and "instantiateTscnFromFile" in c,
    "2D fetch rebuilds the scene tree and selects its root": "m_scene2DWidget->rebuildTree()" in c and "setSelectedNode2D(rootNode)" in c,
    "fetch action has its shortcut": "Fetch Held Scene" in c and "Ctrl+Alt+F" in c,
}
for name, ok in checks.items(): print(f"{'PASS' if ok else 'FAIL'}: {name}")
if not all(checks.values()): raise SystemExit(1)
print(f"{len(checks)}/{len(checks)} Hold/Fetch integration checks passed")
