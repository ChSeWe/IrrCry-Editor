@echo off
rem Build and test the CUDA SM30 compatibility backend on WINDOWS.
rem
rem Prerequisites (one-time, see docs\toolchain.md):
rem   - Visual Studio 2019 (16.x) with the "Desktop development with C++"
rem     workload (cl.exe 19.2x) - CUDA 10.1's supported host compiler
rem   - CUDA Toolkit 10.1.243 (windows-x86_64) with the VS integration
rem   - driver >= 418.96 (the Kepler R470 branch also runs CUDA 10.1 apps)
rem   - CMake >= 3.21 on PATH
rem
rem Run from a plain cmd.exe (CMake's VS generator locates the toolchain):
rem   scripts\build_sm30.bat              host-only build + host tests + audit
rem   scripts\build_sm30.bat --cuda       also build the SM30 device targets
rem   scripts\build_sm30.bat --tests-only skip configuration, re-run tests
rem
rem The device path fails configuration unless nvcc really is 10.1.x
rem (override: -DDLSS5VK_CUDA_STRICT_TOOLCHAIN=OFF).
setlocal enabledelayedexpansion

set PORT_DIR=%~dp0..
set BUILD_DIR=%PORT_DIR%\build
set BUILD_TYPE=Release
set WANT_CUDA=0
if /I "%~1"=="--cuda" set WANT_CUDA=1

echo == OpenDLSS-NR cuda-sm30 port ==
echo port:      %PORT_DIR%
echo build:     %BUILD_DIR% (%BUILD_TYPE%)

where cmake >nul 2>nul
if errorlevel 1 (
  echo error: cmake not found on PATH - install CMake 3.21+ and re-open cmd >&2
  exit /b 2
)

set CONFIG_FLAG=-DDLSS5VK_BUILD_CUDA_SM30=OFF
if %WANT_CUDA%==1 set CONFIG_FLAG=-DDLSS5VK_BUILD_CUDA_SM30=ON

if /I "%~1"=="--tests-only" goto :test

echo == configure ==
cmake -S "%PORT_DIR%" -B "%BUILD_DIR%" -G "Visual Studio 16 2019" -A x64 ^
  -DCMAKE_BUILD_TYPE=%BUILD_TYPE% %CONFIG_FLAG%
if errorlevel 1 exit /b 1

echo == build ==
cmake --build "%BUILD_DIR%" --config %BUILD_TYPE% --parallel %NUMBER_OF_PROCESSORS%
if errorlevel 1 exit /b 1

:test
echo == test (ctest) ==
pushd "%BUILD_DIR%"
if %WANT_CUDA%==1 (
  ctest -C %BUILD_TYPE% --output-on-failure -L host || (popd & exit /b 1)
  ctest -C %BUILD_TYPE% --output-on-failure -L audit || (popd & exit /b 1)
  ctest -C %BUILD_TYPE% --output-on-failure -L device || (popd & exit /b 1)
) else (
  ctest -C %BUILD_TYPE% --output-on-failure -L host || (popd & exit /b 1)
  ctest -C %BUILD_TYPE% --output-on-failure -L audit || (popd & exit /b 1)
)
popd

echo == result ==
if %WANT_CUDA%==1 (
  echo host + audit + device suites passed.
) else (
  echo host + audit suites passed ^(device targets were not built; pass --cuda^).
)
endlocal
