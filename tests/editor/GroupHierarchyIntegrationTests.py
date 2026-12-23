#!/usr/bin/env python3
"""Static source integration checks for undoable grouping and parent hierarchy tools."""
from pathlib import Path
import sys
root = Path(sys.argv[1])
undo_h = (root / "src/editor/UndoCommands.h").read_text(encoding="utf-8")
undo_cpp = (root / "src/editor/UndoCommands.cpp").read_text(encoding="utf-8")
outliner = (root / "src/editor/OutlinerDock.cpp").read_text(encoding="utf-8")
scene = (root / "src/engine/IrrlichtSceneService.cpp").read_text(encoding="utf-8")
checks = {
    "group mutation has undo command": "class SetEntityGroupCommand final" in undo_h and "SetEntityGroupCommand::undo" in undo_cpp,
    "parent mutation has undo command": "class SetEntityParentCommand final" in undo_h and "SetEntityParentCommand::undo" in undo_cpp,
    "group mutation journals full entity snapshot": "makeEntityBatchRecord" in undo_cpp and "PrefabBatchOperation::Create, {toJournalSnapshot(*record)}" in undo_cpp,
    "parent mutation journals parent relationship": "toJournalSnapshot(*record)" in undo_cpp,
    "group assignment applies to multi-selection": "Assign Group Name to Selection" in outliner and "selectedEntities()" in outliner,
    "attach multi-selection parent-child operation": "Attach Selection Under First Selected" in outliner and "SetEntityParentCommand" in outliner,
    "detach multi-selection operation": "Detach Selected Objects" in outliner and "clearEntityParent" in undo_cpp,
    "group and hierarchy commands are exposed with undo macros": "beginMacro(QStringLiteral(\"Assign Group" in outliner and "beginMacro(QStringLiteral(\"Attach " in outliner,
    "engine rejects ancestry cycles": "if (ancestor == childId) return false;" in scene,
}
failed=[name for name,ok in checks.items() if not ok]
for name,ok in checks.items(): print(("PASS " if ok else "FAIL ")+name)
if failed: raise SystemExit(f"{len(failed)} group/hierarchy integration checks failed")
print(f"{len(checks)}/{len(checks)} group/hierarchy integration checks passed")
