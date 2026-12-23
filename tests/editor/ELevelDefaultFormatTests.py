#!/usr/bin/env python3
"""Guard the editable 3D level format default across editor and tool entry points."""
from pathlib import Path
import sys

root = Path(sys.argv[1]).resolve()
main = (root / "src/editor/MainWindow.cpp").read_text(encoding="utf-8")
project = (root / "src/editor/Rev6ToolsDock.cpp").read_text(encoding="utf-8")
scene = (root / "src/engine/IrrlichtSceneService.cpp").read_text(encoding="utf-8")
asset_db = (root / "src/assets/AssetDatabase.cpp").read_text(encoding="utf-8")
exporter = (root / "tools/game_exporter/main.cpp").read_text(encoding="utf-8")

assert 'Open Level (.elevel)' in main
assert 'Save Level (.elevel)' in main
assert 'level.elevel' in main
assert 'IrrCry Editable Level (*.elevel)' in main
assert 'Scenes/Main.elevel' in project
assert 'startScene="Scenes/Main.elevel"' in project
assert 'crylevel' in main.lower(), "legacy .crylevel compatibility filter should remain"
assert 'elevel' in scene.lower() and 'elbin' in scene.lower()
assert 'AssetType::Scene' in asset_db and 'elevel' in asset_db.lower() and 'elbin' in asset_db.lower()
assert 'elevel' in exporter.lower() and 'elbin' in exporter.lower()
print("PASS: .elevel is the default editable 3D level format; .elbin is cooked and .crylevel remains explicit legacy compatibility")
