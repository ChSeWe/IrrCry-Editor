# OpenDLSS-NR — CUDA SM30 compatibility backend (`ports/cuda-compat`)

A standalone legacy-GPU backend for the OpenDLSS-NR neural-rendering network,
targeting **NVIDIA Kepler (compute capability 3.0)** — the plan's initial GPU
target is a GeForce GT 650M — compiled with **CUDA Toolkit 10.1.243**
(`compute_30` / `sm_30` are supported by this release; CUDA 10.2 was the
terminal toolkit generation for CC 3.0, but this port does not require 10.2), with
**Windows as the primary documented target** (native CUDA 10.1.243 + Visual
Studio 2019) and a pinned Linux container for CI cross-checks. It implements
the plan's `cuda-sm30` profile (section 6) and is deliberately independent of
the Vulkan renderer, the Filament demo, and the SM75 browser-compat port
(upstream PR #6): no source, symbol or policy is shared with them.

**Status: milestone build.** This is not yet a claim that the complete
71-block network runs on the GT 650M — see [docs/gates.md](docs/gates.md) for
the exact per-gate status. What is proven today, on any machine (no GPU
required):

* the full numerical contract of the port, bit-for-bit, against checked-in
  fixtures (129,542+ host checks): E4M3FN decode/encode, IEEE binary16 RNE,
  the cubic SiLU publications, the attention exponential, the F13/F24
  fixed-point accumulation chains, the packed-fragment weight layouts;
* the port's plain-matrix GEMM path equals the vendored upstream packed-path
  oracle bit-for-bit, including split-K partitions and residual seeding;
* window attention equals the upstream oracle for whole windows;
* a static SM30 compliance audit (no tensor cores, no fast-math, no
  post-10.1 CUDA surface, build files flag-scanned).

What awaits the target hardware (gate C): compilation by the pinned nvcc
10.1.243, kernel execution on the GT 650M, device-vs-host bit equality, and the
block-0 composite on a real model.

## Layout

```
include/nr_cuda_sm30.h    C ABI (version 1) - the only public surface
src/numeric/              portable arithmetic core (host C++ == device CUDA)
src/model/                manifest/stage loading, packed-layout re-layout
src/kernels/sm30/         device kernels + the block-0 composite
src/runtime.cu            C ABI implementation (nvcc translation unit)
tests/                    host suite (no CUDA needed) + device-gated suite
scripts/build_sm30.bat    Windows build+test driver (VS 2019, primary target)
scripts/build_sm30.sh     Linux build+test driver
scripts/audit_sm30.py     static SM30 compliance audit
toolchain/Dockerfile      pinned CUDA 10.1 build container (CI cross-check)
tools/                    fixture regeneration (independent numpy oracle)
docs/                     arithmetic contract, gate status, toolchain guide
```

## Build and test

Host-only (no CUDA toolchain — this is how the sandbox verified the port):

```sh
./scripts/build_sm30.sh
# or, directly:
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDLSS5VK_BUILD_CUDA_SM30=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure -L host -L audit
```

On the **Windows target** (primary): install CUDA 10.1.243 + Visual Studio
2019 (cl 19.2x), driver >= 418.96, then from a plain `cmd.exe`:

```bat
scripts\build_sm30.bat --cuda
ctest --test-dir build -C Release --output-on-failure -L device   ; needs the GT 650M
```

With the pinned Linux container (`toolchain/`, CI cross-check), or any
machine whose nvcc is 10.1.x and whose host GCC is 7.5:

```sh
./scripts/build_sm30.sh --cuda
ctest --test-dir build --output-on-failure -L device   # needs the GPU
```

CUDA is never required to build or test the host side, and the CUDA build
never changes the Vulkan build's dependencies (plan section 4). The device
path fails configuration unless the toolchain really is CUDA 10.1.x
(`DLSS5VK_CUDA_STRICT_TOOLCHAIN=OFF` overrides explicitly). See
[docs/toolchain.md](docs/toolchain.md) for the full toolchain story,
including how to build on a machine whose primary toolchain is Visual Studio
2026 (side-by-side v142 toolset).

## The numerical stance in one paragraph

The port's primary contract is the upstream canonical contract
(`docs/numerics.md` at the repository root): every value that crosses a kernel
boundary is rounded to IEEE binary16 first and then to E4M3FN from the half,
RNE at both steps, saturation at ±448, NaN publishing as +0, the sign of zero
surviving. The tensor-core accumulation chains (F13 for the FP8 GEMMs, F24
for the f16 GEMMs) are reproduced **exactly** on SM30's FP32 units via an
int64 fixed-point core whose bit-equality with the reference's double
accumulator is proven by tests. A secondary, separately-labeled
`browser-compat-v1` mode reproduces the observed pinned-browser behaviour
(FP32 between F13 groups, saturating-RTZ half publications, direct-E4 with
tie-away) so both contracts can be checked against their respective oracles.
Details: [docs/arithmetic.md](docs/arithmetic.md).

## Using the library

```c
#include "nr_cuda_sm30.h"

void* ctx;
nr_sm30_context_create(&ctx, /*deviceOrdinal=*/0);
void* model;
nr_sm30_model_load(ctx, &model, "/path/to/model/dir", /*verifyHashes=*/1);

/* bulk operators, GEMMs, window attention: see the ABI header */
nr_sm30_block0_captures captures = {0};   /* optional per-stage captures */
/* out = E4 codes [rows][32]; features = f32 [rows][16] on device */
nr_sm30_block0(ctx, out, featuresDevice, model, NR_SM30_CONTRACT_CANONICAL,
               fullWidth, fullHeight, &captures);

nr_sm30_context_destroy(ctx);
```

All entry points are synchronous and return `NR_SM30_OK` or a negative
status; `nr_sm30_last_error(ctx)` carries a human-readable message. Tensor
pointers are device pointers from `nr_sm30_mem_alloc`/`nr_sm30_mem_upload`
except where documented as host buffers. Memory is arena-backed with
usage/peak tracking for the 2 GiB VRAM budget check (plan C3.6).

## Relationship to upstream PR #6 (SM75)

Reviewed per plan section 2: its generic wrapper/test strategy informed this
port's ABI shape, fixture conventions (the `numerics.bin` container and the
browser SiLU table are vendored from it, hash-pinned), and the fixture
regeneration tool. None of its SM75 kernel assumptions were carried over: it
targets a different architecture with different instructions, and its
`browser-compat-v1` contract is *distinct* from the canonical contract this
port implements as primary. The two ports can coexist in the repository: this
port lives under the plan's own paths (`src/kernels/sm30/`, `src/numeric/`,
`scripts/build_sm30.sh`) and prefixes every symbol with `nr_sm30_`.


## Current root-project verification boundary

The current IrrCry archive contains its root `CMakeLists.txt` and `cmake/` tree.
The pre-Advanced-Authoring Linux Qt-free source snapshot recorded a 61/61 CTest pass (historical only; not the current v1.2 tree). The GUI/engine
configure remains blocked by the external Irrlicht 1.8.5 SDK. This result is
separate from native CUDA `nvcc` compilation and target-device acceptance,
which remain untested. See the root `doc/audit/BUILD_VERIFICATION.md`.
