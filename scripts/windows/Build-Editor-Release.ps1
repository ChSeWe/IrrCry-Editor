[CmdletBinding()]
param(
    [string]$Preset = "windows-msvc-editor-release-legacy",
    [string]$PackageOutput = "release-windows",
    [int]$ParallelJobs = 0
)

$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
Set-Location $Root

# This script creates a distributable, non-instrumented Release build. Do not
# inherit sanitizer flags from a Developer PowerShell environment.
$CompilerEnvironment = "$env:CL $env:_CL_ $env:CXXFLAGS"
if ($CompilerEnvironment -match '(?i)(/fsanitize[=:]address|-fsanitize=address)') {
    throw "CL/_CL_ contains AddressSanitizer flags. Remove them before creating the final Release package."
}

function Invoke-Checked([string]$File, [string[]]$Arguments) {
    Write-Host "> $File $($Arguments -join ' ')" -ForegroundColor Cyan
    & $File @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Command failed with exit code $LASTEXITCODE: $File $($Arguments -join ' ')" }
}

# This preset intentionally uses Ninja (single-config) and Release. Remove only
# its dedicated build tree so stale Visual Studio/Debug outputs cannot be reused.
$BuildDir = Join-Path $Root "build/presets/$Preset"
if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }

if ($ParallelJobs -le 0) { $ParallelJobs = [Environment]::ProcessorCount }
Invoke-Checked "cmake" @(
    "--preset", $Preset,
    "-DCMAKE_BUILD_TYPE=Release",
    "-DIRRCRY_ENABLE_SANITIZERS=OFF",
    "-DIRRCRY_ENABLE_PCH=OFF"
)

# Fail early if the preset or a user override changed the intended configuration.
$CacheFile = Join-Path $BuildDir "CMakeCache.txt"
if (-not (Test-Path $CacheFile)) { throw "CMake did not create its cache: $CacheFile" }
$CacheText = Get-Content -LiteralPath $CacheFile -Raw
$CachedCompilerFlags = ($CacheText -split "`r?`n" | Where-Object {
    $_ -match '^CMAKE_CXX_FLAGS(_RELEASE)?:STRING='
}) -join "`n"
if ($CachedCompilerFlags -match '(?i)(/fsanitize[=:]address|-fsanitize=address)') {
    throw "CMake compiler flags still contain AddressSanitizer. Remove it from the toolchain/preset flags before packaging."
}
foreach ($RequiredSetting in @(
    'CMAKE_GENERATOR:INTERNAL=Ninja',
    'CMAKE_BUILD_TYPE:STRING=Release',
    'IRRCRY_ENABLE_SANITIZERS:BOOL=OFF',
    'IRRCRY_ENABLE_PCH:BOOL=OFF'
)) {
    if (-not $CacheText.Contains($RequiredSetting)) {
        throw "The final Release cache has an unexpected setting; expected '$RequiredSetting'. Recheck the selected preset/toolchain."
    }
}

# Inspect the actual generated Ninja rules as well as CMakeCache. This catches
# sanitizer options injected by toolchain files or custom target configuration.
$NinjaFiles = @(Get-ChildItem -LiteralPath $BuildDir -Recurse -File -Filter "build.ninja")
if ($NinjaFiles.Count -eq 0) { throw "No Ninja build files were generated in $BuildDir" }
foreach ($NinjaFile in $NinjaFiles) {
    $NinjaText = Get-Content -LiteralPath $NinjaFile.FullName -Raw
    if ($NinjaText -match '(?i)(/fsanitize[=:]address|-fsanitize=address|sanitize-coverage)') {
        throw "Sanitizer instrumentation was found in the Release build rules: $($NinjaFile.FullName)"
    }
}

Invoke-Checked "cmake" @("--build", "--preset", $Preset, "--parallel", "$ParallelJobs")

# Validate the build-tree executable too: developers commonly launch it directly
# from Visual Studio/Ninja rather than from the later CPack staging directory.
$BuildEditorExe = Join-Path $BuildDir "IrrCry Editor.exe"
$BuildQtConf = Join-Path $BuildDir "qt.conf"
$BuildQtPlatformPlugin = Join-Path $BuildDir "plugins/platforms/qwindows.dll"
foreach ($RequiredFile in @($BuildEditorExe, $BuildQtConf, $BuildQtPlatformPlugin)) {
    if (-not (Test-Path $RequiredFile)) {
        throw "The build-tree editor deployment is incomplete; required file is missing: $RequiredFile"
    }
}
$UnexpectedSanitizerRuntimes = @(Get-ChildItem -LiteralPath $BuildDir -Recurse -File -Include `
    "clang_rt.asan*.dll", "clang_rt.ubsan*.dll", "clang_rt.sancov*.dll")
if ($UnexpectedSanitizerRuntimes.Count -gt 0) {
    $Found = ($UnexpectedSanitizerRuntimes.FullName -join "`n")
    throw "A non-instrumented MSVC Release package must not contain Clang/LLVM sanitizer runtimes:`n$Found"
}

Invoke-Checked "ctest" @("--test-dir", $BuildDir, "--build-config", "Release", "--output-on-failure")

# Validate an install tree before making the package. This is a separate path
# from the CPack staging tree and is useful for troubleshooting deployment.
$StageDir = Join-Path $Root "build/stage/$Preset"
if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
Invoke-Checked "cmake" @("--install", $BuildDir, "--config", "Release", "--prefix", $StageDir)

$EditorExe = Join-Path $StageDir "bin/IrrCry Editor.exe"
$QtCoreDll = Join-Path $StageDir "bin/Qt6Core.dll"
$QtPlatformPlugin = Join-Path $StageDir "bin/plugins/platforms/qwindows.dll"
$QtConf = Join-Path $StageDir "bin/qt.conf"
$EditorTheme = Join-Path $StageDir "bin/assets/themes/irrcry_dark.qss"
foreach ($RequiredFile in @($EditorExe, $QtCoreDll, $QtPlatformPlugin, $QtConf, $EditorTheme)) {
    if (-not (Test-Path $RequiredFile)) {
        throw "The final editor deployment is incomplete; required file is missing: $RequiredFile"
    }
}

$PackageDir = Join-Path $Root $PackageOutput
if (Test-Path $PackageDir) { Remove-Item -Recurse -Force $PackageDir }
New-Item -ItemType Directory -Force -Path $PackageDir | Out-Null
Invoke-Checked "cpack" @("--config", (Join-Path $BuildDir "CPackConfig.cmake"), "-G", "ZIP", "-C", "Release", "-B", $PackageDir)

Add-Type -AssemblyName System.IO.Compression.FileSystem
$Archive = Get-ChildItem -LiteralPath $PackageDir -Filter "*.zip" -File | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($null -eq $Archive) { throw "CPack completed but no ZIP archive was found in $PackageDir" }
$Zip = [System.IO.Compression.ZipFile]::OpenRead($Archive.FullName)
try {
    $EntryNames = @($Zip.Entries | ForEach-Object { $_.FullName.Replace('\', '/') })
    $Checks = @(
        @{ Name = "IrrCry Editor.exe"; Pattern = '(^|/)IrrCry Editor\.exe$' },
        @{ Name = "Qt6Core.dll"; Pattern = '(^|/)Qt6Core\.dll$' },
        @{ Name = "Qt6Widgets.dll"; Pattern = '(^|/)Qt6Widgets\.dll$' },
        @{ Name = "Qt Windows platform plugin"; Pattern = '(^|/)plugins/platforms/qwindows\.dll$' },
        @{ Name = "Qt deployment configuration"; Pattern = '(^|/)qt\.conf$' },
        @{ Name = "editor stylesheet"; Pattern = '(^|/)assets/themes/irrcry_dark\.qss$' }
    )
    foreach ($Check in $Checks) {
        if (-not ($EntryNames | Where-Object { $_ -match $Check.Pattern })) {
            throw "The generated ZIP is missing $($Check.Name): $($Archive.FullName)"
        }
    }
}
finally {
    $Zip.Dispose()
}

Write-Host "Windows Release package validated: $($Archive.FullName)" -ForegroundColor Green
Write-Host "The ZIP includes IrrCry Editor.exe, Qt DLLs, qt.conf and plugins/platforms/qwindows.dll."
Write-Host "The official Microsoft Visual C++ Redistributable must be installed on target PCs unless you supplied IRRCRY_VCREDIST_EXE."
Write-Host "The preset build tree is: $BuildDir"
