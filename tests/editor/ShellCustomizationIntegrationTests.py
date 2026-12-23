#!/usr/bin/env python3
"""Static source integration for quick access, shortcuts and toolbox macros."""
from pathlib import Path
import sys
root = Path(sys.argv[1]).resolve()
h = (root / "src/editor/MainWindow.h").read_text(encoding="utf-8")
c = (root / "src/editor/MainWindow.cpp").read_text(encoding="utf-8")
checks = {
    "quick access has toolbar and customization": "m_quickAccessToolBar" in h and "customizeQuickAccessBar" in h and "reloadQuickAccessBar" in c,
    "quick access persists canonical QAction IDs": "quickAccessActions" in c and "m_toolActions.value(id" in c,
    "quick access is reorderable": all(x in c for x in ("Move Up", "Move Down", "Add →", "← Remove")),
    "keyboard editor uses QKeySequenceEdit": "QKeySequenceEdit" in c and "customizeKeyboard" in h,
    "shortcut profiles have schema version": "schemaVersion" in c and "PortableText" in c,
    "shortcut profile import validates JSON": "QJsonParseError::NoError" in c and "shortcuts" in c,
    "saved shortcut overrides restored": "applySavedShortcutProfile" in c and "ShortcutOverrides" in c,
    "toolbox macros are editable and persisted": "configureToolboxMacros" in h and "toolboxMacros" in c,
    "macro commands invoke editor console": "onConsoleCommandSubmitted(command)" in c,
    "macro actions are real toolbar actions": "m_macroToolBar->addAction(name)" in c,
}
for name, ok in checks.items(): print(f"{'PASS' if ok else 'FAIL'}: {name}")
if not all(checks.values()): raise SystemExit(1)
print(f"{len(checks)}/{len(checks)} static shell customization checks passed")
