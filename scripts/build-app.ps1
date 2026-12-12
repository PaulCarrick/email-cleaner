# Builds the engine (with any OAuth clients from local.cmake) and the Email Cleaner Windows
# installers. Needs Visual Studio 2022 with C++, CMake, Node.js, Rust and vcpkg (VCPKG_ROOT set).
$ErrorActionPreference = "Stop"
Set-Location (Join-Path $PSScriptRoot "..")
if (-not $env:VCPKG_ROOT) {
  throw "Set VCPKG_ROOT to the folder where vcpkg is installed."
}
cmake -S . -B build -A x64 `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static
if ($LASTEXITCODE -ne 0) { throw "Configuring the engine failed." }
cmake --build build --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw "Building the engine failed." }
Set-Location app
npm install --silent
npm run prepare-engine
npx tauri build --bundles nsis,msi
if ($LASTEXITCODE -ne 0) { throw "Building the installers failed." }
Write-Output "Built: $(Get-Location)\src-tauri\target\release\bundle"
