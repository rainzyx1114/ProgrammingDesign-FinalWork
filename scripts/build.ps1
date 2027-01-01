# Build ds_viz, the CLIs and the tests with the Qt MinGW toolchain.
# Override QT_ROOT / QT_TOOLS / MSYS2_ROOT if your installs live elsewhere.
param(
    [string]$QtRoot = $(if ($env:QT_ROOT) { $env:QT_ROOT } else { "C:\Qt\6.10.1\mingw_64" }),
    [string]$QtTools = $(if ($env:QT_TOOLS) { $env:QT_TOOLS } else { "C:\Qt\Tools" }),
    [string]$Msys2Root = $(if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { "C:\msys64\ucrt64" })
)
$ErrorActionPreference = "Stop"

# Qt's MinGW must front PATH: its g++/gdb match the Qt libraries' ABI.
$env:PATH = "$QtRoot\bin;$QtTools\mingw1310_64\bin;$QtTools\CMake_64\bin;$QtTools\Ninja;$Msys2Root\bin;$env:PATH"

$repo = Split-Path -Parent $PSScriptRoot
cmake -G Ninja -DCMAKE_PREFIX_PATH="$QtRoot" -S $repo -B "$repo\build\gui"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build "$repo\build\gui"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host ""
Write-Host "Build OK."
Write-Host "  GUI:   build\gui\ds_viz.exe"
Write-Host "  Tests: ctest --test-dir build\gui --output-on-failure"