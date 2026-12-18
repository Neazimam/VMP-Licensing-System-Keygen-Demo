# build.ps1 - builds, protects and assembles the Final licensing kit.
# Run from anywhere:  powershell -ExecutionPolicy Bypass -File build.ps1
$ErrorActionPreference = "Stop"

$here = $PSScriptRoot
$root = Split-Path $here -Parent
$msbuild = "C:\Program Files\Microsoft Visual Studio\18\Professional\MSBuild\Current\Bin\MSBuild.exe"
$vmp = "C:\Program Files\VMProtect Ultimate\VMProtect_Con.exe"

if (-not (Test-Path $msbuild)) { throw "MSBuild not found: $msbuild" }
if (-not (Test-Path $vmp))     { throw "VMProtect_Con not found: $vmp" }

# 1. Build the whole Visual Studio 2026 solution (Final.slnx, x64 Release)
Write-Host "=== Building Final.slnx ==="
& $msbuild "$here\Final.slnx" /p:Configuration=Release /p:Platform=x64 /v:m /nologo
if ($LASTEXITCODE -ne 0) { throw "Build failed: Final.slnx" }

# 2. Protect the customer-facing HWID fetcher with VMProtect Ultimate
Write-Host "=== Protecting HwidFetcher ==="
Push-Location "$here\HwidFetcher\bin\x64\Release"
& $vmp "HwidFetcher.exe" "HwidFetcher.protected.exe" -pf "$here\HwidFetcher\HwidFetcher.vmp"
if ($LASTEXITCODE -ne 0) { Pop-Location; throw "VMProtect failed on HwidFetcher" }
Pop-Location

Write-Host "=== Protecting Test (PC info tool; needs protection for real HWID) ==="
Push-Location "$here\Test\bin\x64\Release"
& $vmp "Test.exe" "Test.protected.exe" -pf "$here\Test\Test.exe.vmp"
if ($LASTEXITCODE -ne 0) { Pop-Location; throw "VMProtect failed on Test" }
Pop-Location
Copy-Item "$here\Test\bin\x64\Release\Test.protected.exe" "$here\Test\Test.exe" -Force

# 3. Assemble release folders
New-Item -ItemType Directory -Force -Path "$here\release\customer", "$here\release\internal", "$here\release\tools" | Out-Null

# Customer package: single protected app with built-in HWID + licence key activation
Remove-Item "$here\release\customer\HwidFetcher.exe" -ErrorAction SilentlyContinue
Copy-Item "$here\Test\bin\x64\Release\Test.protected.exe" "$here\release\customer\Test.exe" -Force

# Optional ID utility (not needed for activation; kept for diagnostics)
Copy-Item "$here\HwidFetcher\bin\x64\Release\HwidFetcher.protected.exe" "$here\release\tools\HwidFetcher.exe" -Force

# Internal package: VMProtect GUI keygen (NEVER ship this) + its runtime DLLs
Copy-Item "$here\SolaceVmpKeygen\Release\VMP Keygen.exe" "$here\release\internal\VMP Keygen.exe" -Force
Copy-Item "$here\Dependencies\KeyGen\Bin\x64\KeyGen64.dll" "$here\release\internal\KeyGen64.dll" -Force

Write-Host ""
Write-Host "Done."
Write-Host "  Customer package : $here\release\customer  (Test.exe - built-in activation)"
Write-Host "  Optional tools   : $here\release\tools  (HwidFetcher.exe)"
Write-Host "  Internal package : $here\release\internal  (VMP Keygen.exe + KeyGen64.dll)"
