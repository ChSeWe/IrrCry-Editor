#!/usr/bin/env python3
"""Static source integration checks for the environment preset editor workflow."""
from pathlib import Path
import sys

root = Path(sys.argv[1]).resolve()
header = (root / "src/editor/TerrainEnvDock.h").read_text(encoding="utf-8")
source = (root / "src/editor/TerrainEnvDock.cpp").read_text(encoding="utf-8")
service = (root / "src/engine/IrrlichtSceneService.cpp").read_text(encoding="utf-8")
preset_h = (root / "src/engine/EnvironmentPreset.h").read_text(encoding="utf-8")
preset_cpp = (root / "src/engine/EnvironmentPreset.cpp").read_text(encoding="utf-8")

checks = {
    "editable fog start and end": "m_fogStartSpin" in header and "m_fogEndSpin" in header,
    "three-axis wind UI": all(x in source for x in ("m_windXSpin", "m_windYSpin", "m_windZSpin")),
    "curve add/remove/load/save slots": all(x in header for x in ("onAddEnvironmentKey", "onRemoveEnvironmentKey", "onLoadEnvironmentPreset", "onSaveEnvironmentPreset")),
    "keyframe/tangent table editing": all(x in source for x in ("tangentIn", "tangentOut", "onEnvironmentCurveCellChanged")),
    "UTF-8 native filesystem conversion": "core::pathFromUtf8" in source,
    "default preset library path": "libs/EnvironmentPresets" in source,
    "24-hour curve data model": "CubicHermite" in preset_h and "wrapHour" in preset_cpp,
    "bounded versioned .env persistence": all(x in preset_h for x in ("FormatVersion", "MaxCurves", "MaxKeysPerCurve", "MaxFileBytes")),
    "environment runtime application": "m_sceneService->applyEnvironment" in source and "fogDensity" in service,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(f"{'PASS' if ok else 'FAIL'}: {name}")
if failed:
    raise SystemExit(1)
print(f"{len(checks)}/{len(checks)} static environment integration checks passed")
