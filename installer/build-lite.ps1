<#
  Builds the lite CheckIT: installer\output\CheckIT-<version>-lite-portable-x64.zip

  The lite build has no hardware-sensor library, so it never needs administrator rights (its manifest says
  asInvoker). The zip is laid out like the core portable one: CheckIT.exe, the Visual C++ and MFC runtime DLLs next
  to it (app-local, as Microsoft's redistribution terms allow), languages, skins, documents and a global_cfg.ini
  with portable_mode = true. It has no Settings app and none of the LibreHardwareMonitor files.

  Usage (PowerShell 7, from anywhere):
    .\installer\build-lite.ps1                 # compile "Release (lite)" x64, then package
    .\installer\build-lite.ps1 -SkipCompile    # only re-package the existing build output
#>
param([switch]$SkipCompile)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$root = Split-Path $here -Parent
$version = ([regex]'#define AppVersion\s+"([^"]+)"').Match((Get-Content "$here\CheckIT.iss" -Raw)).Groups[1].Value
if (-not $version) { throw "AppVersion not found in CheckIT.iss" }

$bin = "$root\Bin\x64\Release (lite)"
$src = "$root\TrafficMonitor"

if (-not $SkipCompile) {
    $msbuild = Get-ChildItem "C:\Program Files*\Microsoft Visual Studio\*\*\MSBuild\Current\Bin\MSBuild.exe" -ErrorAction SilentlyContinue |
               Sort-Object FullName | Select-Object -Last 1
    if (-not $msbuild) { throw "MSBuild.exe not found" }
    # The pre-build step (print_compile_time.bat) fails with 9009 when this variable is set
    Remove-Item Env:NoDefaultCurrentDirectoryInExePath -ErrorAction SilentlyContinue
    & $msbuild.FullName "$root\CheckIT_Lite.sln" "-p:Configuration=Release (lite)" -p:Platform=x64 -m -v:minimal -nologo
    if ($LASTEXITCODE) { throw "CheckIT lite build failed" }
}
$exe = "$bin\CheckIT.exe"
if (-not (Test-Path $exe)) { throw "Not found: $exe (run without -SkipCompile)" }

# Refuse to package anything but a lite build of this version: it must run as the invoker and must not import the
# sensor library.
$text = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($exe))
if ($text -notmatch 'requestedExecutionLevel\s+level="asInvoker"') { throw "$exe does not run asInvoker: not a lite build" }
if ($text -match 'OpenHardwareMonitorApi\.dll') { throw "$exe imports OpenHardwareMonitorApi.dll: not a lite build" }
$fileVersion = (Get-Item $exe).VersionInfo.ProductVersion
if ($fileVersion -ne $version) { throw "$exe is version $fileVersion, CheckIT.iss says $version" }

$redist = Get-ChildItem "C:\Program Files*\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64" -Directory -ErrorAction SilentlyContinue |
          Sort-Object FullName | Select-Object -Last 1
if (-not $redist) { throw "Visual C++ redist folder not found" }

$name = "CheckIT-$version-lite-portable-x64"
$stage = "$root\Bin\portable-lite\CheckIT"
Remove-Item -Recurse -Force "$root\Bin\portable-lite" -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $stage | Out-Null

Copy-Item $exe $stage
Copy-Item "$redist\Microsoft.VC143.CRT\msvcp140.dll", "$redist\Microsoft.VC143.CRT\vcruntime140.dll",
          "$redist\Microsoft.VC143.CRT\vcruntime140_1.dll", "$redist\Microsoft.VC143.MFC\mfc140u.dll" $stage
Copy-Item "$src\language" "$stage\language" -Recurse
Copy-Item "$src\skins" "$stage\skins" -Recurse
New-Item -ItemType Directory -Force "$stage\docs" | Out-Null
Copy-Item "$root\docs\USER_GUIDE.md", "$root\docs\SETTINGS_REFERENCE.md" "$stage\docs"
Copy-Item "$root\docs\images" "$stage\docs\images" -Recurse
Copy-Item "$root\docs\guide" "$stage\docs\guide" -Recurse
Copy-Item "$root\LICENSE", "$root\LICENSE_CN", "$root\CHANGELOG.md" $stage
Copy-Item "$here\THIRD-PARTY-NOTICES-LITE.txt" "$stage\THIRD-PARTY-NOTICES.txt"

"[config]`r`nportable_mode = true`r`n" | Set-Content "$stage\global_cfg.ini" -Encoding ascii -NoNewline
@"
CheckIT $version, lite (portable, runs without administrator rights)

1. Unzip this folder anywhere you can write to (a USB stick, D:\Tools\CheckIT, ...). Not into Program Files.
2. Run CheckIT.exe. It starts as a normal user: Windows does not ask for administrator rights. Settings, traffic
   history and logs are kept in this folder (config.ini and the others), so you can move or copy the folder and
   everything comes with it.
3. To remove it: right-click the CheckIT widget > Exit, then delete the folder. If you turned on
   "Start CheckIT when I sign in", turn it off first in Settings > General.

What the lite build leaves out
- The hardware-sensor library, which is the part that needs administrator rights. So there are no temperatures
  (CPU, GPU, disk, mainboard), no fan speeds, voltages or power readings, and no PawnIO driver.
- The Settings app. Right-click the widget > Settings... opens CheckIT's built-in settings window instead.

What it keeps: network speed and traffic history, CPU and memory use, GPU and disk use (read from Windows), all
ten taskbar styles, the hover cards, the details popups for those readings, and logging to CSV files. The popups
say "Sensor details need the full version of CheckIT" where a sensor reading would be.

Good to know: without the temperature columns the taskbar widget has a smaller width allowance. With the default
readings, Rings (the style it starts in), Capsule, Bars and Meter fold one reading into a "+1" chip. Tiles,
Sparkline, Minimal, Gauge, Columns and Classic show them all: right-click > Taskbar style.

Want the sensors? Use CheckIT-$version-Setup-x64.exe or CheckIT-$version-portable-x64.zip instead.

Windows 10 version 2004 or newer, or Windows 11, 64-bit. https://github.com/chiefhamim/CheckIT
"@ | Set-Content "$stage\README-PORTABLE.txt" -Encoding utf8

New-Item -ItemType Directory -Force "$here\output" | Out-Null
$zip = "$here\output\$name.zip"
Remove-Item $zip -ErrorAction SilentlyContinue
Compress-Archive -Path $stage -DestinationPath $zip -CompressionLevel Optimal
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
Write-Host ("Built {0} ({1:N1} MB)`nSHA-256 {2}" -f $zip, ((Get-Item $zip).Length / 1MB), $hash)
