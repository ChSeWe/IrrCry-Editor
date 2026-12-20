# Third-party notices for `ports/cuda-compat`

This port is part of OpenDLSS-NR (MIT License, Copyright (c) 2026 maan — see
the repository root `LICENSE`). It contains adapted copies of upstream code
from the same repository and vendored fixtures from upstream PR #6; their
provenance and licenses are listed here.

## Vendored / adapted from OpenDLSS-NR main (commit 9d08f4184bbcb9d858e2fb7a7834ec0837a9d2f1, MIT)

| file here | from | adaptation |
| --- | --- | --- |
| `src/numeric/upstream_oracle.h/.cpp` | `src/reference.cpp`, `src/reference.h` | `nr::Tensor` → `ByteSpan` (Vulkan layer removed); namespace `num::` → `nrsm30::`; arithmetic bodies verbatim. **Test oracle only — must never be edited to match the port.** |
| `src/model/json.h` | `src/json.h` | verbatim |
| `src/model/sha256.h` | `src/sha256.h` | verbatim |
| `src/model/model_manifest.h`, `src/model/model_layout.h` | `src/nr_model.cpp/.h` | Vulkan buffers removed; re-layout functions byte-identical |

## Vendored from upstream PR #6 (branch of the same repository, MIT)

| file here | from PR #6 | adaptation |
| --- | --- | --- |
| `tests/fixtures/numerics.bin` | `ports/cuda-compat/tests/fixtures/numerics.bin` | verbatim (immutable pinned reference, SHA-256 in `scripts/versions.lock`) |
| `tests/fixtures/browser-silu-observed.bin` + `.json` | same | verbatim (observed Chrome/Vulkan SiLU behaviour capture) |
| `tests/fixtures/f13/*` | same | verbatim (synthetic F13 fixtures; regenerable — `tools/generate_sm30_fixtures.py` must reproduce them bit-for-bit) |
| `tools/generate_sm30_fixtures.py` | `ports/cuda-compat/tools/generate_numeric_fixtures.py` | renamed; numpy oracle logic verbatim |

The PR #6 source files themselves (kernels, runtime, Python package) were
**reviewed but not reused**, per the plan's instruction: they encode SM75
assumptions and a browser-compat-v1 contract that differs from the canonical
one this port implements as primary. Only the fixture/oracle strategy was
carried over, as the plan explicitly permits.

## Toolchain (downloaded at build time, not redistributed)

* NVIDIA CUDA Toolkit 10.1.243 — NVIDIA proprietary installer (native on the
  Windows target, or inside the pinned container image
  `nvidia/cuda:10.1-devel-ubuntu18.04` for the Linux cross-check).
* CMake (BSD-3-Clause), Ninja (Apache-2.0), Python 3.6+ (PSF).

"DLSS" is a trademark of NVIDIA Corporation; it appears here only to describe
compatibility. No NVIDIA software, weights, headers or documentation are
included, and no rights under any NVIDIA intellectual property are granted
(repository root `NOTICE`).
