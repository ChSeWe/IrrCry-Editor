#!/usr/bin/env python3
"""Validate complete inventory coverage for the supplied Sandbox feature plan."""
from __future__ import annotations

import json
from pathlib import Path
import re
import sys

ALLOWED_STATUS = {"implemented"}


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: SandboxFeatureCoverageTests.py <project-root>", file=sys.stderr)
        return 2

    root = Path(sys.argv[1]).resolve()
    catalog_path = root / "assets/editor/cryengine_sandbox_features.json"
    catalog = json.loads(catalog_path.read_text(encoding="utf-8"))
    require(catalog.get("schemaVersion") == 1, "unsupported feature catalog schema")
    groups = catalog.get("groups")
    require(isinstance(groups, list) and groups, "feature catalog has no groups")

    feature_ids: list[str] = []
    feature_action_ids: list[str] = []
    labels: list[str] = []
    targets: set[str] = set()
    status_counts: dict[str, int] = {}
    for group in groups:
        require(group.get("id") and group.get("title"), "group is missing id/title")
        require(group.get("buildGate") and group.get("plannedCMakeOption"),
                f"{group.get('id')}: current build gate or planned option is not recorded")
        features = group.get("features")
        require(isinstance(features, list) and features, f"{group['id']}: empty group")
        for feature in features:
            fid = feature.get("id", "")
            label = feature.get("label", "")
            status = feature.get("status", "")
            require(fid and label, f"{group['id']}: empty feature id or label")
            require(status in ALLOWED_STATUS, f"{fid}: non-implemented feature leaked into the selectable list ({status})")
            feature_ids.append(fid)
            feature_action_ids.append(f"sandbox.feature.{fid}")
            labels.append(label)
            status_counts[status] = status_counts.get(status, 0) + 1
            target = feature.get("targetAction", "")
            if target:
                targets.add(target)

    require(len(feature_ids) == len(set(feature_ids)), "duplicate feature IDs")
    require(len(feature_action_ids) == len(set(feature_action_ids)), "duplicate feature QAction IDs")
    require(catalog.get("counts", {}).get("groups") == len(groups), "group count metadata is stale")
    require(catalog.get("counts", {}).get("features") == len(feature_ids), "feature count metadata is stale")
    require(len(feature_ids) > 0, "catalog contains no verified implemented features")
    require(status_counts == {"implemented": len(feature_ids)}, "catalog must contain implemented features only")
    require(catalog.get("counts", {}).get("byStatus") == status_counts, "status count metadata is stale")
    require("Partial, missing" in catalog.get("coverageCaveat", ""), "catalog does not explain the implemented-only filter")

    main_cpp = (root / "src/editor/MainWindow.cpp").read_text(encoding="utf-8")
    main_h = (root / "src/editor/MainWindow.h").read_text(encoding="utf-8")
    dock_cpp = (root / "src/editor/SandboxFeatureCatalogDock.cpp").read_text(encoding="utf-8")
    dock_h = (root / "src/editor/SandboxFeatureCatalogDock.h").read_text(encoding="utf-8")
    qrc = (root / "src/editor/irrcry_editor_icons.qrc").read_text(encoding="utf-8")
    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")

    require("sandbox.feature.%1" in main_cpp, "MainWindow does not generate per-feature QAction IDs")
    require("m_toolActions.insert(actionId, action)" in main_cpp,
            "feature actions are not registered in the canonical QAction map")
    require("categoryMenu->addAction(action)" in main_cpp,
            "feature QActions are not inserted into their category menus")
    require("focusFeature(feature.id)" in main_cpp, "feature QAction does not select its coverage entry")
    require("SandboxFeatureCatalogDock" in main_h and "SandboxFeatureCatalogDock" in dock_h,
            "feature coverage dock declaration is missing")
    require("loadCatalog()" in dock_cpp and "isCatalogValid()" in main_cpp,
            "feature catalog is not loaded/validated at runtime")
    require("cryengine_sandbox_features.json" in qrc,
            "feature catalog JSON is not embedded in Qt resources")
    require("SandboxFeatureCatalogDock.cpp" in cmake,
            "feature catalog dock is not part of the editor target")
    require("SandboxFeatureCoverageTests.py" in cmake,
            "feature coverage regression test is not registered")
    for group in groups:
        gate = group["buildGate"]
        require(re.search(rf"(?:option|set)\(\s*{re.escape(gate)}\b", cmake),
                f"{group['id']}: recorded current build gate {gate} is not declared in CMake")
    require("plannedCMakeOption" in dock_cpp and "buildGate" in dock_cpp,
            "runtime feature details do not expose both actual and planned build gates")

    # Every linked feature action must resolve to a statically registered tool ID.
    static_ids = set(re.findall(
        r'(?:addDockTool|addToolAction|registerExisting)\(QStringLiteral\("([a-z0-9_.]+)"\)',
        main_cpp))
    missing_targets = sorted(targets - static_ids)
    require(not missing_targets, f"feature links refer to missing QAction targets: {missing_targets}")

    # The selectable feature catalog intentionally excludes every non-implemented
    # Sandbox row; this is a filter, not a claim of full Sandbox feature parity.
    require("non-implemented feature leaked" in (root / "tests/editor/SandboxFeatureCoverageTests.py").read_text(encoding="utf-8"),
            "implemented-only guard is missing")

    print(f"PASS: implemented-only catalog: {len(groups)} groups, {len(feature_ids)} implemented functions, "
          f"{len(feature_action_ids)} unique per-function QAction IDs, "
          f"{len(targets)} live action links; no partial or missing entries")
    print("NOTE: Excluded requirements are intentionally absent; the remaining entries still require their own functional acceptance tests.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (AssertionError, KeyError, TypeError, json.JSONDecodeError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        raise SystemExit(1)
