#!/usr/bin/env python3
"""Static source integration for outliner multi-selection and undoable visibility."""
from pathlib import Path
import sys
root = Path(sys.argv[1]).resolve()
oh = (root / "src/editor/OutlinerDock.h").read_text(encoding="utf-8")
oc = (root / "src/editor/OutlinerDock.cpp").read_text(encoding="utf-8")
mw = (root / "src/editor/MainWindow.cpp").read_text(encoding="utf-8")
checks = {
    "outliner exposes selected entity collection": "selectedEntities() const" in oh and "m_tree->selectedItems()" in oc,
    "multi-selection survives outliner rebuild": "selectionToRestore" in oc and "m_selectedEntities =" not in oc and "QItemSelectionModel::NoUpdate" in oc,
    "select all skips hidden rows and layers": "selectAllEntities" in oc and "child->isHidden()" in oc and "kRoleIsLayer" in oc,
    "select none clears tree selection": "void OutlinerDock::selectNoEntities()" in oc and "m_tree->clearSelection()" in oc,
    "invert selection toggles visible entity rows": "invertEntitySelection" in oc and "setSelected(!child->isSelected())" in oc,
    "edit menu wires select all/none/invert": all(x in mw for x in ("Select &All", "Select &None", "Invert Selection")),
    "hide selection and unhide all exist": "Hide Selection" in mw and "Unhide All" in mw,
    "visibility actions are grouped into a single undo macro": "beginMacro(label)" in mw and "endMacro()" in mw,
    "visibility modifications use undo commands and project journal": "new SetEntityVisibleCommand" in mw and "m_projectDeltaSink" in mw,
    "rename uses SetEntityNameCommand and validates input": "Rename Entity..." in oc and "new SetEntityNameCommand" in oc and "newName.size() > 128" in oc,
    "delete warns and requires explicit confirmation": "Confirm Delete" in oc and "QMessageBox::No" in oc and "Confirm Delete" in mw,
    "undo history is exposed through QUndoView": "Undo History..." in mw and "QUndoView" in mw and "setEmptyLabel" in mw,
    "delete key action routes selected multiselection": "? m_outlinerWidget->selectedEntities()" in mw and "std::move(selectedIds)" in mw,
}
for name, ok in checks.items(): print(f"{'PASS' if ok else 'FAIL'}: {name}")
if not all(checks.values()): raise SystemExit(1)
print(f"{len(checks)}/{len(checks)} selection/visibility integration checks passed")
