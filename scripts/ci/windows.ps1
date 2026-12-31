# Builds, packs and tests Vein on one of GitHub's Windows computers. The tests need the same paths of Visual Studio as the build, so they share a window.
$ErrorActionPreference = "Stop"
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
# The folder there is named in the short form of old, RUNNER~1, and Vein compares whole paths.
if ($env:RUNNER_TEMP) { $env:TEMP = $env:RUNNER_TEMP; $env:TMP = $env:RUNNER_TEMP }
. scripts\pack-win.ps1
$env:PYTHONUTF8 = "1"
python scripts\tests.py
exit $LASTEXITCODE
