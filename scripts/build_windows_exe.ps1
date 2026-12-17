$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root

# Extract single-source version from CMakeLists.txt
$cmakeText = Get-Content (Join-Path $Root "CMakeLists.txt") -Raw
if ($cmakeText -match 'VERSION\s+(\d+\.\d+\.\d+)') {
    $Version = $Matches[1]
} else {
    throw "Could not parse VERSION from CMakeLists.txt"
}

Write-Host "Building Folder Gallery v$Version for Windows x64..."

if (-not $env:VCPKG_ROOT) {
    throw "VCPKG_ROOT environment variable is not set. Point it to your vcpkg installation directory."
}

cmake --preset windows-msvc-release
cmake --build --preset windows-msvc-release --parallel
ctest --test-dir build/windows-release --output-on-failure

$BuildDir = Join-Path $Root "build\windows-release"
$StageDir = Join-Path $Root "dist\win64"
$OutDir   = Join-Path $Root "dist"

if (Test-Path $StageDir) { Remove-Item $StageDir -Recurse -Force }
New-Item -ItemType Directory -Path $StageDir -Force | Out-Null
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null

$ExePath = Join-Path $BuildDir "FolderGallery.exe"
if (-not (Test-Path $ExePath)) {
    throw "Expected FolderGallery.exe at $ExePath"
}
Copy-Item $ExePath $StageDir -Force

# Copy any vcpkg runtime DLLs next to FolderGallery.exe
Get-ChildItem -Path $BuildDir -Filter "*.dll" | ForEach-Object {
    Copy-Item $_.FullName $StageDir -Force
}

# Deploy Qt 6 DLLs, QML modules, and platform plugins
$WinDeployQt = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
if (-not $WinDeployQt) {
    $WinDeployQt = Get-ChildItem -Path (Join-Path $BuildDir "vcpkg_installed") -Filter "windeployqt.exe" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
}
if ($WinDeployQt) {
    & $WinDeployQt.Source --release --qmldir (Join-Path $Root "src\qml") --no-translations (Join-Path $StageDir "FolderGallery.exe")
} else {
    Write-Warning "windeployqt.exe not found on PATH; ensure Qt6 DLLs are copied into $StageDir."
}

# Build single-file Windows installer .exe with Inno Setup if installed
$Iscc = Get-Command iscc.exe -ErrorAction SilentlyContinue
if (-not $Iscc) {
    $DefaultIscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
    if (Test-Path $DefaultIscc) { $Iscc = Get-Item $DefaultIscc }
}

if ($Iscc) {
    & $Iscc.FullName "/DAppVersion=$Version" "/DStageDir=$StageDir" "/DOutDir=$OutDir" (Join-Path $Root "installer\FolderGallery.iss")
    Write-Host "Created installer: $OutDir\FolderGallery-Setup-$Version.exe"
} else {
    Write-Host "Portable executable ready at: $StageDir\FolderGallery.exe (install Inno Setup 6 to also generate FolderGallery-Setup-$Version.exe)"
}
