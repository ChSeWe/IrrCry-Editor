#!/usr/bin/env python3
"""Static regression checks for hierarchy-safe deletion/Undo and delta recovery."""
from pathlib import Path
import sys

root = Path(sys.argv[1]).resolve()
h = (root / "src/editor/UndoCommands.h").read_text(encoding="utf-8")
c = (root / "src/editor/UndoCommands.cpp").read_text(encoding="utf-8")
dh = (root / "src/project/journal/DeltaPayload.h").read_text(encoding="utf-8")
dc = (root / "src/project/journal/DeltaPayload.cpp").read_text(encoding="utf-8")
pf = (root / "src/project/ProjectFile.cpp").read_text(encoding="utf-8")
o = (root / "src/editor/OutlinerDock.cpp").read_text(encoding="utf-8")
checks = {
    "delete command retains parent-first subtree snapshots": "m_subtreeSnapshots" in h and "getEntityChildren(id)" in c,
    "subtree traversal guards duplicate/cyclic ids": "std::unordered_set<std::uint64_t> visited" in c and "visited.insert(id.value)" in c,
    "undo restores entities in parent-first order": "for (const auto& record : m_subtreeSnapshots)" in c and "restoreEntity(record)" in c,
    "failed restore rolls back already restored entities": "for (auto it = restored.rbegin(); it != restored.rend(); ++it)" in c,
    "delete and create are journaled as atomic entity batches": "makeEntityBatchRecord" in c and "PrefabBatchOperation::Create" in c and "PrefabBatchOperation::Delete" in c,
    "entity batch uses versioned payload key": "entity.batch.v1" in dc and "makeEntityBatchRecord" in dh,
    "recovery accepts both legacy prefab and generic entity batches": 'delta.key=="prefab.batch.v1"' in pf and 'delta.key=="entity.batch.v1"' in pf,
    "failed journal append restores the original subtree": "if (m_onDelta && !m_onDelta(project::journal::makeEntityBatchRecord" in c and "m_service->restoreEntity(record)" in c,
    "subtree callbacks run after successful transaction": "if (m_onStructureChanged) m_onStructureChanged();" in c and "m_onSelectEntity(m_snapshot.id)" in c,
    "multi-root delete command is available": "std::vector<core::EntityId> rootEntityIds" in h and "m_rootIds" in c,
    "multi-selection filters selected descendants under selected ancestors": "coveredBySelectedAncestor" in c and "getEntityParent" in c,
    "outliner enables extended selection": "QAbstractItemView::ExtendedSelection" in o,
    "outliner deletes selected entities with one command": "deleteEntitiesViaUndo" in o and "std::move(entityIds)" in o,
}
for name, ok in checks.items():
    print(f"{'PASS' if ok else 'FAIL'}: {name}")
if not all(checks.values()):
    raise SystemExit(1)
print(f"{len(checks)}/{len(checks)} static subtree transaction checks passed")
