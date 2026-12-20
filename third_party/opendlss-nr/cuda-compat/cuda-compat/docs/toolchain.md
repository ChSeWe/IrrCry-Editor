# Toolchain: CUDA 10.1.243 on Windows (primary) and Linux (container)

## Why this port uses CUDA 10.1

The OpenDLSS-NR compatibility backend uses only CUDA Runtime and CUDA/OpenGL
interoperability APIs present in CUDA 10.1: device enumeration, streams, events,
linear device memory, kernel launches, `cudaGLGetDevices`,
`cudaGraphicsGLRegisterBuffer`, map/unmap and mapped-pointer retrieval. The
source does not use a CUDA 10.2-only API. CUDA 10.1's NVCC can emit
`compute_30` / `sm_30` code for the GeForce GT 650M (Kepler, CC 3.0). NVIDIA
continued CC 3.0 support through CUDA 10.2, so 10.1 is within the supported
compiler window; CUDA 10.2 was the final toolkit generation for CC 3.0, not a
minimum requirement.

The project is pinned to **CUDA Toolkit 10.1.243 (Update 2)**. Update 2 is a
CUDA 10.1-compatible release; NVIDIA's release notes list Visual Studio 2019
RTM support from the 10.1 Update 1 line onwards. On Windows this permits the
VS 2019 (v142, cl 19.2x) host compiler. Device sources use CUDA C++14; host
verification uses C++17 and is built separately.

## Windows native path

Official CUDA 10.1 Windows documentation lists Windows 10 and MSVC 19.2x
(Visual Studio 2019 Preview) as supported; CUDA 10.1 Update 1 release notes
then add Visual Studio 2019 RTM. Use the latest 10.1 patch, **10.1.243**, and
Visual Studio 2019 / v142 (`cl.exe` 19.2x). Windows 11 is not in the original
CUDA 10.1 OS support table; a Windows 11 build is therefore a legacy-toolchain
compatibility configuration, not an NVIDIA-listed supported OS combination.

One-time setup:

1. Install Visual Studio 2019 Build Tools or a side-by-side v142 toolset with
   the x64 C++ workload.
2. Install CUDA Toolkit **10.1.243** (windows-x86_64). Avoid selecting a newer
   CUDA toolkit in the CUDA build shell.
3. Install CMake 3.21+ and Ninja (the root project already requires CMake 3.21).
4. Use an NVIDIA driver new enough for CUDA 10.1: **418.96 or newer on
   Windows**. A Kepler-capable R470 driver branch meets this floor.

Verify in a plain `cmd.exe` or a v142 developer prompt:

```bat
nvcc --version          &rem must read release 10.1, V10.1.243
cl                      &rem must read MSVC 19.2x (VS 2019 / v142)
nvidia-smi              &rem GT 650M, driver >= 418.96
```

Build with the standalone port script:

```bat
scripts\build_sm30.bat --cuda
ctest --test-dir build -C Release --output-on-failure -L device   ; needs the GT 650M
```

For the integrated IrrCry Editor project, configure with
`-DIRRCRY_ENABLE_CUDA_SM30_NR=ON`. The subproject rejects a toolkit outside
10.1.x by default (`DLSS5VK_CUDA_STRICT_TOOLCHAIN=OFF` is an explicit
experimental override).

## Visual Studio 2026 (side-by-side v142 toolset)

NVCC 10.1 is not documented as supporting the VS 2026 compiler (cl 19.5x).
Keep VS 2026 as the IDE, install the **MSVC v142 - VS 2019 C++ x64/x86 build
tools** component side-by-side, and run the CUDA build with `cl.exe` 19.2x.
The `scripts\build_sm30_vs2026.bat` helper selects v142 and Ninja, avoiding
MSBuild's CUDA integration. Do not patch `host_config.h` or force NVCC to accept
cl 19.5x: that combination is unsupported and unverified for this
bit-exactness-sensitive code.

## Linux container path

Use the CUDA 10.1 development image `nvidia/cuda:10.1-devel-ubuntu18.04`
for a reproducible legacy build (GCC from the image, CMake 3.21+, Ninja). The
container supplies the user-space CUDA toolkit but does **not** replace the
host NVIDIA kernel driver. The host needs **418.39 or newer** on Linux to run
CUDA 10.1 applications.

```sh
docker build -f third_party/opendlss-nr/cuda-compat/toolchain/Dockerfile -t opendlss-sm30 third_party/opendlss-nr/cuda-compat
docker run --rm opendlss-sm30
docker run --rm --gpus all opendlss-sm30 \
  ctest --test-dir build --output-on-failure -L device   # needs a compatible host driver + GPU
```

The container image digest should be recorded on first pull if reproducible
CI images are required.

## Driver compatibility is separate from compile compatibility

NVIDIA's CUDA 10.1 release notes specify a minimum driver of **418.39 on
Linux** and **418.96 on Windows**. A toolkit/compiler can build an sm_30 binary
without the target machine being able to execute it. The previously reported
NVIDIA 390.157 installation is below both CUDA 10.1 driver floors; it cannot
be treated as a supported CUDA 10.1 runtime. On the GT 650M, use a Kepler-
compatible driver at or above those floors, or keep the CPU fallback active.

## Required numerical and architecture flags

The exactness contract requires the following NVCC options (audited by
`scripts/audit_sm30.py`):

* `-gencode arch=compute_30,code=sm_30` — compile native code for the GT 650M.
* `-ftz=false` — preserve IEEE denormals.
* `-prec-div=true -prec-sqrt=true` — preserve correctly rounded division
  and square root.
* `-fmad=false` — prohibit implicit multiply-add contraction; explicit
  `fmaf()` calls remain explicit.
* Never use `--use_fast_math`.
* Device translation units use C++14. Host validation sources use C++17.

CUDA 10.1 documents `compute_30` and `sm_30` as supported architecture
targets. No tensor-core, WMMA, `cp.async`, cooperative-groups, CUDA Graph or
CUDA 11+ async allocator feature is required by this port.
