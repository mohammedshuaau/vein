# The packed zip as somebody else would use it: unpacked, started by its Vein.exe, in a home of its own. Opens Vein on the screen for some seconds, so run it
# when nobody is at the keyboard.
Add-Type @"
using System; using System.Text; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class P { public delegate bool Each(IntPtr h, IntPtr l);
[DllImport("user32.dll")] public static extern bool EnumWindows(Each f, IntPtr l);
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
public static List<string> Seen() { var all = new List<string>(); EnumWindows((h,l) => { if (IsWindowVisible(h)) { var s = new StringBuilder(200); GetClassName(h, s, 200); uint p; GetWindowThreadProcessId(h, out p); all.Add(h + " " + p + " " + s); } return true; }, IntPtr.Zero); return all; } }
"@
$zip = Get-ChildItem "$PSScriptRoot\..\build\Vein-*-windows.zip" | Sort-Object LastWriteTime | Select-Object -Last 1
"testing $($zip.Name)"; $room = Join-Path $env:TEMP "vein pack $PID"; New-Item -ItemType Directory $room | Out-Null
Expand-Archive $zip.FullName "$room\unpacked"
$app = "$room\unpacked\Vein"; $started = (Resolve-Path "$app\program\vein.exe").Path
$env:HOME = $room; $env:USERPROFILE = $room; $env:APPDATA = "$room\AppData\Roaming"; $env:LOCALAPPDATA = "$room\AppData\Local"; $env:VEIN_PASTEBOARD = "vein.test.pack"; $env:VEIN_KEYCHAIN = "memory"
# Nothing of the tools may help it.
$env:Path = "$env:SystemRoot\System32;$env:SystemRoot"
$bad = 0
function Check($what, $ok) { if ($ok) { "ok   $what" } else { "FAIL $what"; $script:bad = 1 } }
function Ours { @(Get-Process vein -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $started }) }
function Panels($id) { @([P]::Seen() | Where-Object { $_ -match "^\d+ $id BloodUiWindowClass" }).Count }
function Consoles { @([P]::Seen() | Where-Object { $_ -match "ConsoleWindowClass|CASCADIA_HOSTING_WINDOW_CLASS" }) }
$before = Consoles
$s = Start-Process "$app\Vein.exe" -PassThru; Check "the starter ends by itself" ($s.WaitForExit(5000) -and $s.ExitCode -eq 0)
Start-Sleep 7; $p = Ours
Check "one Vein runs" ($p.Count -eq 1)
Check "a double click shows it" ((Panels $p[0].Id) -ge 1)
Check "there is no black window" (@(Consoles | Where-Object { $before -notcontains $_ }).Count -eq 0)
Check "it brings its own runtime" (@($p[0].Modules | Where-Object { $_.ModuleName -eq "VCRUNTIME140.dll" -and $_.FileName -like "$((Resolve-Path $app).Path)*" }).Count -eq 1)
$s = Start-Process "$app\Vein.exe" -PassThru; $null = $s.WaitForExit(5000); Start-Sleep 2
Check "a second double click starts no second one" ((Ours).Count -eq 1)
Ours | Stop-Process; Start-Sleep 2
$s = Start-Process "$app\Vein.exe" "--hidden" -PassThru; $null = $s.WaitForExit(5000); Start-Sleep 7; $p = Ours
Check "as at sign-in it starts hidden" ($p.Count -eq 1 -and (Panels $p[0].Id) -eq 0)
Check "still no black window" (@(Consoles | Where-Object { $before -notcontains $_ }).Count -eq 0)
Ours | Stop-Process; Start-Sleep 2
Remove-Item -Recurse -Force $room -ErrorAction SilentlyContinue
exit $bad
