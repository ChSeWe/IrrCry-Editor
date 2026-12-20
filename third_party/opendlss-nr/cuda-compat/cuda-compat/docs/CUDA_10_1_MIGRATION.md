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
configuration rather than an officially listed OS combination. CUDA 10.1.243
adds support for Visual Studio 2019 RTM.

The previously reported NVIDIA 390.157 driver is below the CUDA 10.1 minimum
(Windows 418.96 / Linux 418.39). Building the plugin is not the same as being
able to load and execute it: the target must have a sufficiently new
Kepler-capable driver.

## Verification record

- Isolated CUDA compatibility subproject configure/build: passed with GCC 14.2,
  CMake and Ninja, using the C++14 host dialect.
- CTest for the isolated compatibility subproject: **6/6 passed** (numerics,
  F13, layout, oracle, aggregate host suite and SM30 static audit).
- Static SM30 audit: 9 CUDA kernel-source files and 5 build files checked;
  0 violations, 0 warnings.
- Root engine/editor configure and build: not independently verifiable from
  the supplied archive because its referenced root `cmake/` directory is
  absent.
- Native CUDA device compilation and runtime validation: **not run** because
  this environment has no `nvcc` and no Kepler GPU. The CUDA 10.1 compiler
  build and PBO interoperability must still be exercised on the target.
