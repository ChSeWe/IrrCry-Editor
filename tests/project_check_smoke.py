#!/usr/bin/env python3
import json
import pathlib
import subprocess
import sys
import tempfile

exe = pathlib.Path(sys.argv[1])
with tempfile.TemporaryDirectory(prefix="irrcry-project-check-") as temp:
    root = pathlib.Path(temp)
    (root / "Scenes").mkdir()
    (root / "Scenes" / "Main.elevel").write_text("{}", encoding="utf-8")
    (root / "Input").mkdir()
    (root / "Input" / "Gameplay.inputmap.json").write_text("{}", encoding="utf-8")
    (root / "Materials").mkdir()
    (root / "Materials" / "Default.emat").write_text("{}", encoding="utf-8")
    project = {
        "schemaVersion": 2,
        "projectId": "2f0f3f5d-52d9-4c12-8f31-1e9d8e4a77a1",
        "name": "Project Audit Fixture",
        "version": "1.0.0",
        "startScene": "Scenes/Main.elevel",
        "assets": [],
        "inputMaps": ["Input/Gameplay.inputmap.json"],
        "materials": ["Materials/Default.emat"],
        "settings": {}
    }
    file = root / "Audit.eproj"
    file.write_text(json.dumps(project), encoding="utf-8")
    ok = subprocess.run([str(exe), str(file)], capture_output=True, text=True)
    assert ok.returncode == 0, (ok.returncode, ok.stdout, ok.stderr)
    assert "Project check: 0 error(s)" in ok.stdout

    project["startScene"] = "../outside.elevel"
    file.write_text(json.dumps(project), encoding="utf-8")
    bad = subprocess.run([str(exe), str(file)], capture_output=True, text=True)
    assert bad.returncode == 1, (bad.returncode, bad.stdout, bad.stderr)
    assert "unsafe_path" in bad.stdout

    project["startScene"] = "Scenes/DoesNotExist.elevel"
    file.write_text(json.dumps(project), encoding="utf-8")
    missing = subprocess.run([str(exe), str(file)], capture_output=True, text=True)
    assert missing.returncode == 1, (missing.returncode, missing.stdout, missing.stderr)
    assert "missing_file" in missing.stdout

print("Project check smoke tests: PASS (valid project, path traversal, missing reference)")
