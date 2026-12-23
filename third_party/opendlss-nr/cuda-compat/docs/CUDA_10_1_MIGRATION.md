# CUDA 10.1 compatibility migration

## Conclusion

The CUDA SM30 source supplied with this project is compatible at the API and
language level with CUDA Toolkit 10.1. No kernel arithmetic rewrite was needed.
The previous CUDA 10.2 restriction was a project/toolchain pin, not a required
API dependency. The selected Windows toolkit is CUDA 10.1.243 (Update 2).

## Source audit

The runtime uses only APIs documented in CUDA 10.1: device enumeration and
properties, device selection, device memory allocation/copy/set, streams,
events, kernel launch support, and CUDA/OpenGL interoperability (`cudaGLGetDevices`,
`cudaGraphicsGLRegisterBuffer`, map/unmap and mapped-pointer retrieval). The
source does not use a CUDA 10.2-only symbol. Device translation units are
compiled as C++14; the host-only verification suite is also C++14.

The static audit was updated to check for post-10.1 async-allocation APIs and
SM30-incompatible constructs. CUDA Graph APIs are not used; they are not treated
as a CUDA 10.2-only feature by the audit.

## Build-system changes

- Strict toolkit gate now accepts `10.1.x` and rejects `10.2+` by default.
- Recommended Windows toolchain is CUDA 10.1.243 + VS 2019/v142 (`cl.exe`
  19.2x) + CMake 3.21+.
- `CMAKE_CUDA_ARCHITECTURES=30` is set before enabling CUDA so CMake does not
  choose a more recent GPU architecture by default.
- Both the CUDA source and its host verification suite use C++14. On Windows/MSVC, `/std:c++14` is passed to `cl.exe` via NVCC `-Xcompiler`; the NVCC `--std=c++14` switch is intentionally omitted because CUDA 10.1 warns that the switch is unsupported with its MSVC host compiler. The MSVC toolchain defaults to C++14, and the explicit host option pins it there.
- `compute_30` / `sm_30` and the numerical flags (`-ftz=false`,
  `-prec-div=true`, `-prec-sqrt=true`, `-fmad=false`) remain unchanged.
- Windows and Linux driver minimums are documented separately: 418.96 on
  Windows and 418.39 on Linux.
- Build scripts, Dockerfile, package notes and project documentation now refer
  to CUDA 10.1.243 / 10.1.x.

## Environment caveats

NVIDIA's CUDA 10.1 Windows support table lists Windows 10, not Windows 11.
Therefore the CUDA 10.1 toolchain on Windows 11 is a legacy compatibility
configuration rather than an officially listed OS combination.

The initial CUDA 10.1 Windows installation-guide table lists the VS 2019
16.x preview row. The later CUDA 10.1 Update 1 release notes explicitly add
Microsoft Visual Studio 2019 RTM and all updates as supported `nvcc` host
compilers; the pinned CUDA 10.1.243 package is Update 2 and includes that
compiler support. The project selects the VS 2019/v142 `cl.exe` 19.2x toolset.
Its VS 2026 wrapper selects that toolset side-by-side with Ninja, but this
wrapper and Windows 11 remain unverified on the target.

The CUDA 10.1 Windows OS table lists Windows 10 and does not list Windows 11;
Windows 11 therefore remains a compatibility investigation. The CUDA 10.1.243
release notes state a Windows driver minimum of 418.96. Building the plugin is
not the same as being able to load and execute it: the target must have a
sufficiently new Kepler-capable driver.

Official references:
- CUDA 10.1 Windows install guide: https://docs.nvidia.com/cuda/archive/10.1/cuda-installation-guide-microsoft-windows/index.html
- CUDA 10.1.243 release notes (Update 1 compiler support and driver table): https://docs.nvidia.com/cuda/archive/10.1/pdf/CUDA_Toolkit_Release_Notes.pdf
- NVIDIA legacy GPU compute capability table: https://developer.nvidia.com/cuda/gpus/legacy

## Verification record

- Isolated CUDA compatibility subproject configure/build: passed with GCC 14.2,
  CMake and Ninja, using the C++14 host dialect.
- CTest for the isolated compatibility subproject: **6/6 passed** (numerics,
  F13, layout, oracle, aggregate host suite and SM30 static audit).
- Static SM30 audit: 9 CUDA kernel-source files and 5 build files checked;
  0 violations, 0 warnings.
- Root project CMake configure/build: the current archive contains its root
  `CMakeLists.txt` and `cmake/` tree. The Linux Qt-free root Release build and
  the pre-Advanced-Authoring source snapshot recorded a historical 61/61 CTest pass (not current v1.2); the editor/engine configure with the product gate
  OFF remains blocked by the missing external Irrlicht 1.8.5 SDK.
- Native CUDA device compilation and runtime validation: **not run** because
  this environment has no `nvcc` and no Kepler GPU. The CUDA 10.1 compiler
  build and PBO interoperability must still be exercised on the target.
