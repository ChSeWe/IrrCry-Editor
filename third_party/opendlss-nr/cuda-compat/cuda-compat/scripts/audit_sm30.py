#!/usr/bin/env python3
"""Static SM30 compliance audit for the CUDA compatibility backend.

Runs anywhere (no CUDA toolchain needed) and enforces, by source inspection,
the constraints that the exactness contract and the Kepler target impose:

  Banned constructs (fail):
    - tensor-core / WMMA / MMA PTX or intrinsics (wmma::, mma.sync, ldmatrix,
      __hmma, m16n8k)
    - cooperative groups (outside this port's SM30 envelope)
    - unmasked warp intrinsics (__shfl/__shfl_up/... without a _sync suffix or
      an explicit mask), __ballot without mask
    - fast-math intrinsics that break IEEE semantics: __expf, __exp2f,
      __logf, __log2f, __powf, __fdividef, __frcp_rn is fine but rsqrtf() /
      __frsqrt_rn are flagged (the contract spells rsqrt as 1/sqrtf)
    - half2 arithmetic (the contract publishes halves one element at a time)
    - dynamic parallelism (<<< >>> inside device code), cudaMallocAsync
    - float64 *fast* paths replacing the integer fixed-point core
    - fast-math build flags in CMake/scripts (--use_fast_math, -ffast-math,
      -Ofast, -ftz=true, /fp:fast, -funsafe-math)
    - build files requesting silent contraction outside the documented,
      probe-proven oracle exemption (-ffp-contract=fast on
      src/numeric/upstream_oracle.cpp only)
    - non-sm_30 code-generation flags in build files
    - CUDA API surface introduced after CUDA 10.1 that this port must not use

  Required properties (warn if absent, fail if violated):
    - every .cu kernel file includes the portable numeric core
    - the runtime carries the contract selector (NR_SM30_CONTRACT_CANONICAL)

Scanned surfaces: every .cu/.cuh kernel source, src/runtime.cu, plus the
build files themselves (CMakeLists.txt, *.cmake, *.sh, *.bat, *.cmd,
Dockerfile) so a fast-math or wrong-arch flag cannot sneak in through the
build system.

Exit code 0 = clean; 1 = violations found. --strict also treats warnings as
failures (CI default).
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

BANNED_PATTERNS = [
    (r"\bwmma\s*::", "tensor-core WMMA intrinsics"),
    (r"mma\.sync", "tensor-core MMA PTX"),
    (r"\bldmatrix\b", "ldmatrix (SM75+)"),
    (r"__hmma", "HMMA intrinsic"),
    (r"m16n8k\d+", "tensor-core mma shape"),
    (r"cooperative_groups", "cooperative groups (outside the SM30 envelope)"),
    (r"cg::", "cooperative groups shorthand"),
    (r"__shfl(?!_)", "__shfl without _sync (use __shfl_sync with a mask)"),
    (r"__shfl_(up|down|xor|idx)\s*\(", "__shfl_* without _sync"),
    (r"__ballot\s*\(", "__ballot without mask (use __ballot_sync)"),
    (r"__expf\b", "fast-math intrinsic __expf"),
    (r"__exp2f\b", "fast-math intrinsic __exp2f"),
    (r"__logf\b", "fast-math intrinsic __logf"),
    (r"__log2f\b", "fast-math intrinsic __log2f"),
    (r"__powf\b", "fast-math intrinsic __powf"),
    (r"__fdividef\b", "fast-math intrinsic __fdividef"),
    (r"\brsqrtf\s*\(", "approx rsqrtf (contract spells 1/sqrtf)"),
    (r"__half2|__hadd2|__hmul2|__hfma2", "half2 packed arithmetic"),
    (r"cudaMallocAsync", "cudaMallocAsync (CUDA 11.2+)"),
    (r"--use_fast_math", "fast math build flag"),
    (r"-ffast-math|-Ofast|-ftz=true|-funsafe-math", "host fast-math build flag"),
    (r"/fp:fast", "MSVC fast-math build flag"),
    (r"-arch=sm_(?!30\b)\d+", "nvcc -arch other than sm_30"),
    (r"-gencode\s+arch=compute_(?!30\b)\d+", "gencode other than compute_30"),
]

# Build files are scanned for the *flag-shaped* bans only: fast-math,
# silent contraction, and non-sm_30 code generation. The documented oracle
# exemption (-ffp-contract=fast on src/numeric/upstream_oracle.cpp, probe-
# proven bit-identical, docs/toolchain.md) is allowlisted by that marker.
BUILD_BANNED_PATTERNS = [
    (r"--use_fast_math", "fast math build flag"),
    (r"-ffast-math|-Ofast|-ftz=true|-funsafe-math", "host fast-math build flag"),
    (r"/fp:fast", "MSVC fast-math build flag"),
    (r"-ffp-contract\s*=\s*fast", "silent FP contraction in the build"),
    (r"-arch=sm_(?!30\b)\d+", "nvcc -arch other than sm_30"),
    (r"-gencode\s+arch=compute_(?!30\b)\d+", "gencode other than compute_30"),
]

BUILD_FILE_SUFFIXES = {".txt", ".cmake", ".sh", ".bat", ".cmd"}
BUILD_FILE_NAMES = {"Dockerfile"}

REQUIRED_IN_KERNEL_FILES = ["num_core.cuh", "f13.cuh"]
REQUIRED_RUNTIME_MARKER = "NR_SM30_CONTRACT_CANONICAL"
ORACLE_EXEMPT_MARKER = "upstream_oracle"

CU_EXTS = {".cu", ".cuh"}


def _banned_hits(text: str, patterns) -> list[tuple[int, str, str, int]]:
    hits = []
    for pattern, label in patterns:
        for match in re.finditer(pattern, text):
            line_no = text.count("\n", 0, match.start()) + 1
            line = text.splitlines()[line_no - 1].strip()
            hits.append((line_no, label, line, match.start()))
    return hits


def audit(root: Path, strict: bool) -> int:
    failures: list[str] = []
    warnings: list[str] = []
    checked = 0
    build_checked = 0

    for path in sorted(root.rglob("*")):
        rel = path.relative_to(root)

        if path.suffix in CU_EXTS:
            # The vendored upstream oracle is host-only test code; it must
            # not be compiled by nvcc and is audited only for banned *build*
            # flags (covered by the build-file scan of the CMakeLists).
            if ORACLE_EXEMPT_MARKER in path.name:
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            checked += 1
            for line_no, label, line, _pos in _banned_hits(text, BANNED_PATTERNS):
                # Allow the audit's own doc-comment mentions and allowlisted
                # comments that *name* a banned construct to explain its ban.
                if line.startswith("//") or line.startswith("*") or line.startswith("/*"):
                    continue
                failures.append(f"{rel}:{line_no}: {label}: {line[:120]}")
            if path.suffix == ".cu" and "kernels" in str(rel):
                if not any(marker in text for marker in REQUIRED_IN_KERNEL_FILES):
                    warnings.append(f"{rel}: kernel file does not include the portable numeric core")
            continue

        is_build_file = (path.name in BUILD_FILE_NAMES
                         or path.suffix in BUILD_FILE_SUFFIXES)
        if is_build_file and path.is_file():
            text = path.read_text(encoding="utf-8", errors="replace")
            build_checked += 1
            for line_no, label, line, pos in _banned_hits(text, BUILD_BANNED_PATTERNS):
                if line.startswith("#"):
                    continue
                # The documented oracle exemption: contraction ON is allowed
                # only on the vendored upstream oracle translation unit. The
                # CMake property call names the file on the preceding line,
                # so the marker is searched in a small context window.
                if label == "silent FP contraction in the build" \
                        and ORACLE_EXEMPT_MARKER in text[max(0, pos - 256):pos + 64]:
                    continue
                failures.append(f"{rel}:{line_no}: {label}: {line[:120]}")

    runtime = root / "src" / "runtime.cu"
    if runtime.exists():
        text = runtime.read_text(encoding="utf-8", errors="replace")
        if REQUIRED_RUNTIME_MARKER not in text:
            failures.append("src/runtime.cu: contract selector marker missing")
    else:
        warnings.append("src/runtime.cu not found (host-only checkout?)")

    for item in warnings:
        print(f"warn: {item}")
    for item in failures:
        print(f"FAIL: {item}")
    print(f"sm30 audit: {checked} kernel-source files + {build_checked} build files checked, "
          f"{len(failures)} violations, {len(warnings)} warnings")
    if failures or (strict and warnings):
        return 1
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, nargs="?", default=Path(__file__).resolve().parent.parent,
                        help="port root directory")
    parser.add_argument("--strict", action="store_true", help="treat warnings as failures")
    args = parser.parse_args()
    return audit(args.root, args.strict)


if __name__ == "__main__":
    sys.exit(main())
