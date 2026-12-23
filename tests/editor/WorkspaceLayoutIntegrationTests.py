#!/usr/bin/env python3
"""Static source integration checks for named workspace save/load/manage and skins."""
from pathlib import Path
import sys
root = Path(sys.argv[1]).resolve()
h = (root / "src/editor/MainWindow.h").read_text(encoding="utf-8")
c = (root / "src/editor/MainWindow.cpp").read_text(encoding="utf-8")
checks = {
    "save/load/rename/delete slots": all(x in h for x in ("saveWorkspaceLayout", "loadWorkspaceLayout", "renameWorkspaceLayout", "deleteWorkspaceLayout")),
    "workspace menu actions": all(x in c for x in ("Save Layout As", "Load Layout", "Rename Layout", "Delete Layout")),
    "named layouts persisted in QSettings": "NamedLayouts" in c and "settings.setValue(QLatin1String(kSettingsKeyState), saveState())" in c,
    "overwrite confirmation": "Overwrite Layout" in c and "QMessageBox::Yes" in c,
    "unsafe group names rejected": "name.contains(QLatin1Char('/'))" in c and "name.contains(QLatin1Char('\\\\'))" in c,
    "saved layout integrity checked": "geometry.isEmpty() || state.isEmpty()" in c and "restoreState(state)" in c,
    "default workspace restore": "restoreState(m_defaultState)" in c,
    "system/dark/light skins": all(x in c for x in ("QStringLiteral(\"System\")", "QStringLiteral(\"Dark\")", "QStringLiteral(\"Light\")")),
    "skin preference persisted": "settings.setValue(QStringLiteral(\"skin\"), canonical)" in c,
}
for name, ok in checks.items(): print(f"{'PASS' if ok else 'FAIL'}: {name}")
if not all(checks.values()): raise SystemExit(1)
print(f"{len(checks)}/{len(checks)} static workspace integration checks passed")
