# Builds vein.exe on Windows 11. Needs Blood 0.0.28, clang, and Visual Studio 2022 or its Build Tools with C++ and a Windows SDK.
# If Blood does not find clang, name it in BLOOD_CC.
$ErrorActionPreference = "Stop"
Set-Location (Split-Path -Parent $PSScriptRoot)
New-Item -ItemType Directory -Force -Path build | Out-Null
if (-not $env:INCLUDE) {
    # The headers and libraries of Windows are found through the paths that Visual Studio sets.
    $where = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $where)) { throw "Install Visual Studio 2022 Build Tools with C++ first" }
    $studio = & $where -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $studio) { throw "Visual Studio is there, but without its C++ tools" }
    cmd /c "`"$studio\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>&1 && set" | ForEach-Object {
        $name, $value = $_ -split "=", 2
        if ($name -and $value) { [Environment]::SetEnvironmentVariable($name, $value) }
    }
}
blood pkg fetch
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
blood build -o build\vein.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "Built build\vein.exe"
