# Gate status: what is proven, what awaits the target hardware

Honest bookkeeping per the plan's section 8 validation gates, restricted to
the cuda-sm30 scope. "Sandbox" = this development environment (Debian, g++
14.2, CMake 4.4, **no GPU, no nvcc**). "Target" = the **Windows 10 x64 host**
with the GT 650M, CUDA Toolkit 10.1.243 + Visual Studio 2019 (cl 19.2x),
driver ≥ 418.96 on Windows / ≥ 418.39 on Linux (Kepler R470 drivers exceed these floors);
a Linux container path exists for CI (see `docs/toolchain.md`).

## Gate C — CUDA SM30 (plan section 8)

| criterion | status | evidence |
| --- | --- | --- |
| C1: pinned legacy toolchain prepared | **partial** — pinned and scripted, not yet executed | Windows native: CUDA 10.1.243 + VS 2019 (cl 19.2x) + CMake ≥ 3.21, driver ≥ 418.96 (Windows) / 418.39 (Linux); Linux: `toolchain/Dockerfile` (CUDA 10.1-devel-ubuntu18.04; digest pinning remains a CI setup step); `DLSS5VK_CUDA_STRICT_TOOLCHAIN` fails configuration unless nvcc is 10.1.x |
| C1: `nvcc` emits an sm_30 binary | **pending target** | needs the Windows build (or container run); CMake passes `-gencode arch=compute_30,code=sm_30` and the flag set is audited statically, including the build files |
| C1: driver executes a trivial kernel | **pending target** | `nvidia-smi` + the device smoke test in the device suite |
| C2: backend boundary independent of Vulkan/Filament | **done** | the port compiles and its full host suite runs with no Vulkan/CUDA present; explicit source lists; `nr_sm30_*` C ABI with opaque context |
| C2: stable C ABI for init/device info/ops/teardown | **done** | `include/nr_cuda_sm30.h`, ABI version 1, statuses documented |
| C2: weights through a documented model format | **done** | manifest.json + stage files + SHA-256, byte-identical re-layout to upstream (`tests/test_layout_host`) |
| C3: FP32 elementwise ops | **done (host-proven)** | SiLU over all 65,536 finite halves vs both oracles; bulk conversions vs fixtures |
| C3: E4M3 software decode + conversions | **done** | E4DE (256 codes, bit-exact f32), E4EN (65,536 half patterns), F16B (32,768 RNE cases) |
| C3: FP32 matrix multiplication / F13 chain | **done** | 6 GEMM fixtures + 4096 group fixtures + oracle equivalence incl. split-K and seeding |
| C3: FP16 rounding reproduction | **done** | F16B sweep; F24 chain vs oracle; RTZ half vs browser fixtures |
| C3: pooling / upsampling operators | **partial** | kernels + ABI implemented; pool/upsample host reference exists, no dedicated fixture yet (not exercised by block 0) |
| C3: memory / peak VRAM measurement | **implemented** | `nr_sm30_mem_usage`; budget numbers to be recorded on target |
| C4: operators validated against independent CPU cases | **done** | the vendored upstream oracle + fixture corpus (see `docs/arithmetic.md` "What is pinned by what") |
| C4: intermediate outputs vs browser-reference fixtures at block boundaries | **pending target + model** | the ABI's block-0 captures download every stage output; comparison machinery exists (host side), needs the real model + fixture pack on the target |
| C4: complete graph run | **not claimed** | out of scope for this milestone, per the plan's Gate D |
| C4: max abs/rel error recording if parity fails | **machinery present** | comparisons are bit-level; tolerance reporting lives in the on-target selftest |
| C-perf: device performance retune (CUDA 10.1) | **applied, unmeasured** | warp-coalesced GEMM mapping (columns on threadIdx.x), register-resident F13 group scratch (compile-time group counts), `__restrict__` + `__launch_bounds__`, `-fmad=false`; all bit-exact (host suite re-verified, same check counts) — speedup numbers must be measured on the GT 650M |

## Gate A/B notes (out of scope, unmodified)

The vk12-strict milestone owns Gates A/B; nothing in this port touches
`src/vk_context.*` or the Vulkan build. `scripts/versions.lock` reserves the
placeholder section for those pins.

## Sandbox verification record (what actually ran here)

* `ctest -L host`: **numerics 129,542 checks / 0 failures; f13 (all fixtures +
  oracle equivalence + contract witnesses) 0 failures; layout 12,360 checks /
  0 failures; oracle (GEMM/window/block-0 vs upstream) 0 failures.** Re-run
  identically after the CUDA 10.1 retune — the optimization is bit-neutral.
* `ctest -L audit`: static SM30 audit clean — 9 kernel-source files + 19
  build files flag-scanned, 0 violations, 0 warnings (strict).
* MSVC contraction probe: every vendored-oracle export (SiLU table,
  `fp8Domain`, F13/F24 sweeps) produced **bit-identical checksums** with
  g++ `-ffp-contract=fast` vs `-ffp-contract=off` — the Windows `/fp:precise`
  host build needs no oracle exception (evidence in `docs/toolchain.md`).
* `tools/generate_sm30_fixtures.py --verify`: independent numpy regeneration
  of all seven synthetic fixtures, bit-identical, pinned hashes verified.
* No CUDA compilation or execution happened here — by design of the
  environment, not by omission of the port.

## First-run checklist on the target (Windows)

1. Verify pins: `nvcc --version` reads release 10.1 (V10.1.243); `cl` reads
   19.2x; `nvidia-smi` shows the GT 650M on a ≥ 418.96 driver (Windows; Linux minimum 418.39).
2. `scripts\build_sm30.bat --cuda` (or the CMake commands in
   `docs/toolchain.md`) — host + audit suites must pass before the device
   suite runs.
3. Record `nr_sm30_device_info` output (compute capability must read 3.0).
4. Run the device suite: numerics + F13 fixtures must match the host
   bit-for-bit (the same binaries the sandbox verified host-side).
5. Load the model directory and run `nr_sm30_block0` with captures; compare
   against the host pipeline and the upstream fixture pack (Gate C4).
6. Record `nr_sm30_mem_usage` peaks at the target resolution against the 2 GiB
   budget (plan C3.6).
7. Measure the retuned GEMMs against the pre-retune build (same fixtures,
   timed) and record the numbers here — the coalescing + registerization work
   is applied but unmeasured.

## First-run checklist (Linux container alternative)

1. `docker build -t opendlss-sm30 ports/cuda-compat/toolchain` — capture the
   base-image digest and pin it (one line in the Dockerfile).
2. `docker run --rm --gpus all opendlss-sm30 ctest --test-dir build -L device`
   — requires an R418+ host driver to expose the GT 650M to the container.
