# Makes build\Vein-VERSION-windows.zip, which runs on a Windows 11 computer that has none of the tools. Needs what build-win.ps1 needs. It is not signed.
$ErrorActionPreference = "Stop"
. "$PSScriptRoot\build-win.ps1"
$version = [regex]::Match((Get-Content package.blood -Raw), 'version: "([^"]+)"').Groups[1].Value
function Must($what) { if ($LASTEXITCODE -ne 0) { throw "$what failed" } }
$room = "build\Vein"
if (Test-Path $room) { Remove-Item -Recurse -Force $room }
New-Item -ItemType Directory -Force "$room\program", "$room\licences" | Out-Null
rc /nologo /fo build\starter.res src\platform\win\starter.rc; Must "The icon"
# The starter brings its runtime along, so that it can at least say what is missing.
cl /nologo /O2 /W4 /MT /utf-8 src\platform\win\starter.c build\starter.res /Fobuild\starter.obj /Fe"$room\Vein.exe" /link /subsystem:windows user32.lib; Must "The starter"
Copy-Item build\vein.exe "$room\program\"
# Microsoft allows this file to travel with programs. A new computer may not have it.
$runtime = Get-ChildItem "$env:VCToolsRedistDir\x64\*.CRT\vcruntime140.dll" | Select-Object -First 1
if (-not $runtime) { throw "vcruntime140.dll is not among the files of Visual Studio" }
Copy-Item $runtime.FullName "$room\program\"
Copy-Item scripts\windows-read-me.txt "$room\Read me first.txt"
Copy-Item LICENSE "$room\licences\Vein.txt"
Copy-Item src\dev\words-licence.txt "$room\licences\Word list.txt"
$blood = Split-Path (Split-Path (Get-Command blood).Source)
foreach ($name in "LICENSE", "THIRD-PARTY-NOTICES.md", "UNICODE-LICENSE.txt") {
    $found = Get-ChildItem $blood -Recurse -Depth 3 -Filter $name | Select-Object -First 1
    if (-not $found) { throw "$name of Blood was not found" }
    Copy-Item $found.FullName "$room\licences\Blood $name"
}
$zip = "build\Vein-$version-windows.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $room -DestinationPath $zip
Write-Host "Packed $zip"
