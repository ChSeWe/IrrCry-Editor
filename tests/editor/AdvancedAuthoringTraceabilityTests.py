#!/usr/bin/env python3
"""Static source-to-UI/runtime checks for the advanced authoring suite.

This test verifies wiring evidence only. It does not replace a compiled Qt/Irrlicht
GUI test or runtime acceptance on Windows.
"""
from __future__ import annotations

import sys
from pathlib import Path


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"FAIL: {message}")


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit("usage: AdvancedAuthoringTraceabilityTests.py <project-root>")
    root = Path(sys.argv[1]).resolve()
    dock_cpp = (root / "src/editor/AuthoringSuiteDock.cpp").read_text(encoding="utf-8")
    dock_h = (root / "src/editor/AuthoringSuiteDock.h").read_text(encoding="utf-8")
    main_cpp = (root / "src/editor/MainWindow.cpp").read_text(encoding="utf-8")
    asset_cpp = (root / "src/editor/AssetBrowserDock.cpp").read_text(encoding="utf-8")
    scene_cpp = (root / "src/engine/IrrlichtSceneService.cpp").read_text(encoding="utf-8")
    ai_cpp = (root / "src/engine/AIService.cpp").read_text(encoding="utf-8")
    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")

    tabs = [
        "CryDesigner", "Terrain", "Vegetation", "Material", "Particles",
        "Behavior Tree", "Smart Objects", "UQS", "DRS", "Schematyc",
        "Facial", "Mannequin", "ACE Audio",
    ]
    for label in tabs:
        require(f'QStringLiteral("{label}")' in dock_cpp, f"authoring tab is missing: {label}")
    for method in [
        "buildDesignerPage", "buildTerrainPage", "buildVegetationPage", "buildMaterialPage",
        "buildParticlePage", "buildBehaviorPage", "buildSmartObjectPage", "buildUqsPage",
        "buildDrsPage", "buildSchematycPage", "buildCharacterPage", "buildMannequinPage", "buildAudioPage",
    ]:
        require(method in dock_h and method in dock_cpp, f"authoring page builder is missing: {method}")

    for marker in ["writeCurrentDocument", "readCurrentDocument", "validateCurrentDocument", "openDocument"]:
        require(marker in dock_cpp, f"authoring document lifecycle is missing: {marker}")
    for suffix in [
        "emesh.json", "eterrain.json", "evegetation.json", "ematdoc.json", "eparticle.json",
        "ebtree.json", "esmartworld.json", "euqshistory.json", "edrs.json", "eschematyc.json",
        "efacerig.json", "emannequin.json", "eace.json",
    ]:
        require(suffix in dock_cpp and suffix in asset_cpp, f"authoring file extension is not wired end-to-end: {suffix}")

    for marker in ["AuthoringSuiteDock", "authoring.advanced_suite", "openAuthoringDocumentRequested"]:
        require(marker in main_cpp or marker in asset_cpp, f"editor/asset-browser route is missing: {marker}")
    for marker in [
        "setEntityBehaviorTree", "setAITarget", "setParticleEmitterProfile", "playAudioTrigger",
        "playEntityAnimation", "createEntity",
    ]:
        require(marker in dock_cpp or marker in scene_cpp, f"runtime bridge evidence is missing: {marker}")
    require("m_ai.setBehaviorTree" in scene_cpp and "authored->second.tick" in ai_cpp,
            "authored behavior-tree runtime tick bridge is missing")
    require("behaviorTreeJson" in scene_cpp and "behaviorBlackboardJson" in scene_cpp,
            "authored behavior-tree scene persistence fields are missing")
    require("src/editor/AuthoringSuiteDock.h" in cmake and "src/editor/AuthoringSuiteDock.cpp" in cmake,
            "AuthoringSuiteDock is not part of the editor target")

    print("PASS: 13 authoring tabs, JSON document lifecycle, asset-browser routing and current runtime bridges are source-wired; GUI/runtime execution remains unverified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
