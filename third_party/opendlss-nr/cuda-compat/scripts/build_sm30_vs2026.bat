@echo off
rem Build the CUDA SM30 compatibility backend on a machine whose primary
rem toolchain is VISUAL STUDIO 2026.
rem
rem Why this script exists: nvcc 10.1 rejects VS 2026's own cl.exe (19.5x).
rem CUDA 10.2 is the terminal toolkit generation for sm_30 (CC 3.0); this project pins 10.1. CUDA 11
rem dropped compute capability 3.0 entirely - and nvcc 10.1 caps its host
rem compiler at the VS 2019 (v142, cl 19.2x) line; the
rem --allow-unsupported-compiler escape hatch does not exist before CUDA 11.
rem Do NOT patch nvcc's host_config.h to accept cl 19.5x: unsupported and
rem unverified for an exactness-critical port.
rem
rem The clean shape is the VS 2019 toolset installed SIDE-BY-SIDE inside
rem VS 2026, selected with vcvarsall -vcvars_ver=14.29, and the Ninja
rem generator (no MSBuild, so the CUDA 10.1 VS integration is not needed).
rem
rem One-time prerequisite (VS 2026 Installer -> Individual components):
rem   "MSVC v142 - VS 2019 C++ x64/x86 build tools (latest)"
rem   (or the standalone Visual Studio 2019 Build Tools 16.29)
rem
rem Usage from a plain cmd.exe:
rem   scripts\build_sm30_vs2026.bat           host + audit suites
rem   scripts\build_sm30_vs2026.bat --cuda    + SM30 device targets (needs the GT 650M)
rem
rem Builds into build-vs2026 (Ninja) so it never collides with the
rem MSBuild cache that scripts\build_sm30.bat creates in build\.
setlocal enabledelayedexpansion

set PORT_DIR=%~dp0..
set BUILD_DIR=%PORT_DIR%\build-vs2026
set BUILD_TYPE=Release
set WANT_CUDA=0
if /I "%~1"=="--cuda" set WANT_CUDA=1

echo == OpenDLSS-NR cuda-sm30 port (VS 2026, side-by-side v142 toolset) ==
echo port:      %PORT_DIR%
echo build:     %BUILD_DIR% (%BUILD_TYPE%, Ninja)

rem ---- locate Visual Studio 2026's vcvarsall.bat ----
set VCVARSALL=
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
  for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do (
    if exist "%%i\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARSALL=%%i\VC\Auxiliary\Build\vcvarsall.bat"
  )
)
if not defined VCVARSALL (
  for %%E in (Community Professional Enterprise) do (
    if not defined VCVARSALL if exist "%ProgramFiles%\Microsoft Visual Studio\18\%%E\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARSALL=%ProgramFiles%\Microsoft Visual Studio\18\%%E\VC\Auxiliary\Build\vcvarsall.bat"
  )
)
if not defined VCVARSALL (
  echo error: Visual Studio 2026 vcvarsall.bat not found - install VS 2026 with the "Desktop development with C++" workload >&2
  exit /b 2
)

rem ---- select the v142 (VS 2019, cl 19.2x) toolset inside it ----
call "%VCVARSALL%" x64 -vcvars_ver=14.29
if errorlevel 1 (
  echo error: the v142 toolset is not available. Install it via the VS 2026 Installer ^> Individual components ^> "MSVC v142 - VS 2019 C++ x64/x86 build tools", or install the standalone VS 2019 Build Tools 16.29. >&2
  exit /b 2
)

where cl >nul 2>nul
if errorlevel 1 (
  echo error: cl.exe not on PATH after vcvarsall -vcvars_ver=14.29 >&2
  exit /b 2
)
echo == host toolset (nvcc 10.1.243 accepts cl 19.2x only) ==
cl 2>&1 | findstr /C:"Version"

where cmake >nul 2>nul
if errorlevel 1 (
  echo error: cmake not found on PATH - install CMake 3.21+ or use the CMake bundled with VS 2026 >&2
  exit /b 2
)
where ninja >nul 2>nul
if errorlevel 1 (
  echo error: ninja not found on PATH - the VS 2026 dev environment provides it after vcvarsall >&2
  exit /b 2
)

set CONFIG_FLAG=-DDLSS5VK_BUILD_CUDA_SM30=OFF
if %WANT_CUDA%==1 set CONFIG_FLAG=-DDLSS5VK_BUILD_CUDA_SM30=ON

echo == configure (Ninja) ==
cmake -S "%PORT_DIR%" -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=%BUILD_TYPE% %CONFIG_FLAG%
if errorlevel 1 exit /b 1

echo == build ==
cmake --build "%BUILD_DIR%" --parallel %NUMBER_OF_PROCESSORS%
if errorlevel 1 exit /b 1

echo == test (ctest) ==
pushd "%BUILD_DIR%"
if %WANT_CUDA%==1 (
  ctest --output-on-failure -L host || (popd & exit /b 1)
  ctest --output-on-failure -L audit || (popd & exit /b 1)
  ctest --output-on-failure -L device || (popd & exit /b 1)
  echo == result ==
  echo host + audit + device suites passed ^(cl 19.2x toolset, Ninja^).
) else (
  ctest --output-on-failure -L host || (popd & exit /b 1)
  ctest --output-on-failure -L audit || (popd & exit /b 1)
  echo == result ==
  echo host + audit suites passed. Pass --cuda for the SM30 device targets.
)
popd
endlocal
