#!/usr/bin/env python3
"""Verify canonical specification and traceability remain synchronized."""
from __future__ import annotations

import re
import sys
from pathlib import Path


def fail(message: str) -> None:
    raise SystemExit(f"FAIL: {message}")


def main() -> int:
    if len(sys.argv) != 2:
        fail("usage: EngineSpecificationTraceabilityTests.py <project-root>")
    root = Path(sys.argv[1]).resolve()
    spec_path = root / "ENGINE_SPECIFICATION.txt"
    inventory_path = root / "doc/features/FEATURE_LIST_ONE_PER_LINE.txt"
    trace_path = root / "doc/audit/REQUIREMENT_TRACEABILITY.md"
    issue_path = root / "doc/audit/ISSUE_REGISTER.md"
    acceptance_path = root / "doc/audit/FINAL_ACCEPTANCE_MATRIX.md"
    register_path = root / "doc/audit/REQUIREMENT_REGISTER.md"
    required_paths = [spec_path, inventory_path, trace_path, issue_path, acceptance_path, register_path]
    for path in required_paths:
        if not path.is_file():
            fail(f"required audit file is missing: {path.relative_to(root)}")

    spec = spec_path.read_text(encoding="utf-8")
    inventory = inventory_path.read_text(encoding="utf-8").splitlines()
    trace = trace_path.read_text(encoding="utf-8")
    issues = issue_path.read_text(encoding="utf-8")
    acceptance = acceptance_path.read_text(encoding="utf-8")
    register = register_path.read_text(encoding="utf-8")

    if len(inventory) != 56 or any(not line.strip() for line in inventory):
        fail(f"expected 56 non-empty feature inventory lines, got {len(inventory)}")

    feature_ids = re.findall(r"^(REQ-[A-Z0-9-]+) — ", spec, re.MULTILINE)
    requirement_blocks = [block for block in re.split(r"(?m)(?=^REQ-[A-Z0-9-]+ — )", spec) if block.startswith("REQ-")]
    required_fields = (
        "Purpose:", "Actors:", "Preconditions:", "Expected behavior:", "Inputs:", "Outputs:",
        "Dependencies:", "Constraints:", "Error handling:", "Fallback:", "Related subsystems:",
        "Compatibility/migration:", "Acceptance criteria:", "Verification method:",
    )
    for block in requirement_blocks:
        requirement_match = re.match(r"^(REQ-[A-Z0-9-]+)", block)
        requirement_id = requirement_match.group(1) if requirement_match else "UNKNOWN"
        missing_fields = [field for field in required_fields if not re.search(r"^" + re.escape(field), block, re.MULTILINE)]
        if missing_fields:
            fail(f"{requirement_id} is missing required metadata fields: {', '.join(missing_fields)}")
        if not re.search(r"(?:^|\| )Priority: (?:MUST|SHOULD|MAY)(?:$|\n| \|)", block, re.MULTILINE):
            fail(f"{requirement_id} has no normative MUST/SHOULD/MAY priority")

    trace_ids = re.findall(r"^\| (REQ-[A-Z0-9-]+) \|", trace, re.MULTILINE)
    expected_requirement_count = 92
    if len(feature_ids) != expected_requirement_count or len(set(feature_ids)) != len(feature_ids):
        fail(f"canonical specification must have {expected_requirement_count} unique stable requirement IDs, got {len(feature_ids)}")
    if len(trace_ids) != expected_requirement_count or len(set(trace_ids)) != len(trace_ids):
        fail(f"traceability matrix must have one row for each of the {expected_requirement_count} requirements, got {len(trace_ids)}")
    if set(feature_ids) != set(trace_ids):
        fail("canonical specification and traceability IDs do not match")

    for number, line in enumerate(inventory, start=1):
        if f"Source inventory line: {number} |" not in spec:
            fail(f"feature inventory line {number} is not captured in canonical specification")
        if f"Line {number}:" not in trace:
            fail(f"feature inventory line {number} is not represented in traceability matrix")
        feature_name = line.split(" — ", 1)[1].split(" [ID: ", 1)[0]
        if feature_name not in spec:
            fail(f"feature name from input line {number} is missing in canonical specification")

    allowed = {
        "IMPLEMENTED", "PARTIALLY_IMPLEMENTED", "MISSING", "INCORRECT",
        "BROKEN", "INCOMPATIBLE", "NOT_VERIFIABLE", "DEPRECATED", "UNRESOLVED",
    }
    statuses = re.findall(r"\| `(IMPLEMENTED|PARTIALLY_IMPLEMENTED|MISSING|INCORRECT|BROKEN|INCOMPATIBLE|NOT_VERIFIABLE|DEPRECATED|UNRESOLVED)` \|", trace)
    if len(statuses) != expected_requirement_count or any(status not in allowed for status in statuses):
        fail("traceability rows must use an allowed state for all requirements")
    register_ids = re.findall(r"^\| (REQ-[A-Z0-9-]+) \|", register, re.MULTILINE)
    if len(register_ids) != expected_requirement_count or set(register_ids) != set(feature_ids):
        fail("requirement register must contain exactly one row for every canonical requirement")
    required_product_ids = {
        "REQ-PLATFORM-001", "REQ-PLATFORM-002", "REQ-CORE-002", "REQ-EDITOR-001",
        "REQ-ENGINE-001", "REQ-SCRIPT-001", "REQ-FORMAT-001", "REQ-PLUGIN-003",
        "REQ-PERFORMANCE-001", "REQ-PERFORMANCE-002",
    }
    if not required_product_ids.issubset(set(feature_ids)):
        fail("product-input requirements are missing from the canonical specification")
    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    if "IRRCRY_REQUIRE_PRODUCT_SDKS" not in cmake:
        fail("full-product SDK gate is not wired into CMake")
    if "Qt6 6.12" not in cmake:
        fail("Qt 6.12 minimum is not enforced by CMake")
    if "requires IRRCRY_BUILD_EDITOR=ON and IRRCRY_BUILD_ENGINE=ON" not in cmake:
        fail("full-product gate does not require the desktop editor and engine targets")
    if "requires a native Windows host" not in cmake or "CMAKE_HOST_WIN32" not in cmake or "CMAKE_SIZEOF_VOID_P EQUAL 8" not in cmake:
        fail("full-product gate does not enforce the native Windows x64 target")
    if "IRRCRY_EASSET_LZ4_AVAILABLE" not in cmake or "IRRCRY_LEVEL_LZ4_AVAILABLE" not in cmake:
        fail("full-product gate does not require LZ4 in both .easset and .elbin targets")
    if "if(NOT IRRCRY_ENABLE_LEVEL_FORMAT OR NOT IRRCRY_EASSET_LZ4_AVAILABLE OR NOT IRRCRY_LEVEL_LZ4_AVAILABLE)" not in cmake:
        fail("full-product gate does not reject missing LZ4 in either container target")
    if "Zstd remains optional; zlib is not implemented" not in cmake:
        fail("CMake product-gate error message does not state the actual compression support boundary")
    if "LZ4-compressed asset and level containers" not in spec or "zlib compression is not implemented" not in spec:
        fail("codec requirement does not match the selected LZ4 implementation path")

    eclass = (root / "src/scripting/EClass.cpp").read_text(encoding="utf-8")
    runtime_header = (root / "src/scripting/NativeScriptRuntime.h").read_text(encoding="utf-8")
    if "TODO: implementation" in eclass or "ctx.invokeCustomFunction" not in eclass:
        fail(".eclass custom functions still contain a TODO or lack typed host dispatch")
    if "kNativeScriptModuleAbi = 2" not in runtime_header:
        fail("native script ABI v2 is not declared")
    if "static INTERFACE linkage" not in spec:
        fail("plugin linkage boundary is missing from canonical specification")
    if "NOT_IDENTIFIABLE" not in (root / "doc/audit/REVISION_COMPATIBILITY_MATRIX.md").read_text(encoding="utf-8"):
        fail("unavailable historical revisions are not explicitly recorded")
    if "BLOCKED" not in acceptance or "NOT TESTED" not in acceptance:
        fail("acceptance matrix must retain blocked and untested states")
    if "AUD-007" not in issues or "AUD-011" not in issues:
        fail("known GUI/NVIDIA blockers are missing from the issue register")
    authoring_ids = {f"REQ-AUTHOR-{n:03d}" for n in range(1, 15)}
    if not authoring_ids.issubset(set(feature_ids)):
        fail("one or more advanced-authoring requirements are missing")
    if "REQ-AUTHOR-014" not in trace or "AdvancedAuthoringTraceabilityTests.py" not in trace:
        fail("advanced-authoring traceability/test evidence is missing")

    print("PASS: canonical specification metadata, 56 feature lines, 92 unique requirement IDs, product codec gate, advanced-authoring IDs, requirement register, traceability, issue register and acceptance matrix are synchronized")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
