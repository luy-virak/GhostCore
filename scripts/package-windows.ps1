$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
$WebUiDir = Join-Path $RepoRoot "web_ui"
$BuildDir = Join-Path $RepoRoot "build\x64-release"
$ReleaseDir = Join-Path $BuildDir "apps\windows\Release"
$DistRoot = Join-Path $RepoRoot "dist"
$StageDir = Join-Path $DistRoot "GhostCore-win64"
$ZipPath = Join-Path $DistRoot "GhostCore-win64.zip"

if (-not (Get-Command cmake -ErrorAction SilentlyContinue) -and (Test-Path "C:\Program Files\CMake\bin\cmake.exe")) {
    $env:PATH = "C:\Program Files\CMake\bin;" + $env:PATH
}
if (-not $env:VCPKG_ROOT -and (Test-Path "C:\vcpkg")) {
    $env:VCPKG_ROOT = "C:\vcpkg"
}

Write-Host "==> 1/4 Building Google Stitch web_ui/dist..." -ForegroundColor Cyan
Push-Location $WebUiDir
try {
    if (-not (Test-Path "node_modules")) {
        npm install
        if ($LASTEXITCODE -ne 0) { throw "npm install failed." }
    }
    npm run build
    if ($LASTEXITCODE -ne 0) { throw "npm run build failed." }
} finally {
    Pop-Location
}

Write-Host "==> 2/4 Building GhostCore x64-release..." -ForegroundColor Cyan
Push-Location $RepoRoot
try {
    if (-not (Test-Path (Join-Path $BuildDir "CMakeCache.txt"))) {
        cmake --preset x64-release
        if ($LASTEXITCODE -ne 0) { throw "cmake --preset x64-release failed." }
    }
    cmake --build --preset x64-release --config Release
    if ($LASTEXITCODE -ne 0) { throw "cmake --build failed." }
} finally {
    Pop-Location
}

Write-Host "==> 3/4 Staging portable bundle..." -ForegroundColor Cyan
if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }
New-Item -ItemType Directory -Force -Path $StageDir | Out-Null

Copy-Item (Join-Path $ReleaseDir "GhostCore.exe") $StageDir
Get-ChildItem -Path $ReleaseDir -Filter "*.dll" | ForEach-Object {
    Copy-Item $_.FullName $StageDir
}

$StageWebUi = Join-Path $StageDir "web_ui\dist"
New-Item -ItemType Directory -Force -Path $StageWebUi | Out-Null
Copy-Item -Recurse -Force (Join-Path $WebUiDir "dist\*") $StageWebUi

$ReadmeFirst = @"
GhostCore Windows (Portable x64 Release)
========================================

Quick Start:
1. Double-click GhostCore.exe (no installer required).
2. Right-click the GhostCore system tray icon for Show/Hide, Capture Shield,
   Reset Position to Top-Center, or Quit.
3. Open Settings to add API keys (encrypted with Windows DPAPI in
   %APPDATA%\GhostCore\config.json) or use Local Ollama ($0).

Global Hotkeys:
  Ctrl+Shift+H      Toggle Capture Shield (Hidden vs. Visible in screen shares)
  Ctrl+Shift+I      Toggle Ghost Click-Through Mode
  Ctrl+Shift+M      Show / Hide HUD
  Ctrl+Shift+Space  Toggle Quick-Type Mode (Enter/Esc returns focus immediately)
  Ctrl+Shift+S      Capture Active Monitor -> Vision AI
  Ctrl+Shift+A      Drag Region Crop -> Vision AI
  Ctrl+Shift+V      Type Armed Text via SendInput (clipboard-free)
  Ctrl+Shift+X      Global Kill Switch (aborts AI, typing, and Screen Agent)
  Ctrl+Shift+Q      Clean Exit

Optional Offline Whisper Model:
  Place ggml-base.en.bin inside %APPDATA%\GhostCore\models\ and enable Live Audio.

Logs & Crash Reports:
  %APPDATA%\GhostCore\logs\ghostcore.log (API keys and prompts are redacted).
"@
Set-Content -Path (Join-Path $StageDir "README-FIRST.txt") -Value $ReadmeFirst -Encoding UTF8

Write-Host "==> 4/4 Compressing $ZipPath..." -ForegroundColor Cyan
Compress-Archive -Path (Join-Path $StageDir "*") -DestinationPath $ZipPath -Force

$exeSizeMB = [Math]::Round((Get-Item (Join-Path $StageDir "GhostCore.exe")).Length / 1MB, 2)
$zipSizeMB = [Math]::Round((Get-Item $ZipPath).Length / 1MB, 2)
Write-Host "Done! GhostCore.exe: ${exeSizeMB} MB | Bundle: $ZipPath (${zipSizeMB} MB)" -ForegroundColor Green
