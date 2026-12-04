<#
  Builds the portable CheckIT: installer\output\CheckIT-<version>-portable-x64.zip

  Same files as the Setup (see CheckIT.iss [Files]), plus:
    - global_cfg.ini with portable_mode = true, so settings, history and logs stay in the folder
    - the Visual C++ and MFC runtime DLLs next to CheckIT.exe (app-local, as Microsoft's redistribution terms allow),
      so nothing has to be installed
  Run after build.ps1 (it packages the existing build outputs).
#>
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$root = Split-Path $here -Parent
$version = ([regex]'#define AppVersion\s+"([^"]+)"').Match((Get-Content "$here\CheckIT.iss" -Raw)).Groups[1].Value
if (-not $version) { throw "AppVersion not found in CheckIT.iss" }

$bin = "$root\Bin\x64\Release"
$set = "$root\Bin\settings-publish"
$src = "$root\TrafficMonitor"
$redist = Get-ChildItem "C:\Program Files*\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64" -Directory -ErrorAction SilentlyContinue |
          Sort-Object FullName | Select-Object -Last 1
if (-not $redist) { throw "Visual C++ redist folder not found" }

$name = "CheckIT-$version-portable-x64"
$stage = "$root\Bin\portable\CheckIT"
Remove-Item -Recurse -Force "$root\Bin\portable" -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $stage | Out-Null

$dlls = 'CheckIT.exe','OpenHardwareMonitorApi.dll','LibreHardwareMonitorLib.dll','BlackSharp.Core.dll','DiskInfoToolkit.dll',
        'HidSharp.dll','RAMSPDToolkit-NDD.dll','System.Buffers.dll','System.Memory.dll','System.Numerics.Vectors.dll',
        'System.Runtime.CompilerServices.Unsafe.dll'
foreach ($f in $dlls) { Copy-Item "$bin\$f" $stage }
Copy-Item "$redist\Microsoft.VC143.CRT\msvcp140.dll", "$redist\Microsoft.VC143.CRT\vcruntime140.dll",
          "$redist\Microsoft.VC143.CRT\vcruntime140_1.dll", "$redist\Microsoft.VC143.MFC\mfc140u.dll" $stage
Copy-Item $set "$stage\Settings" -Recurse
Copy-Item "$src\language" "$stage\language" -Recurse
Copy-Item "$src\skins" "$stage\skins" -Recurse
New-Item -ItemType Directory -Force "$stage\docs", "$stage\licenses" | Out-Null
Copy-Item "$root\docs\USER_GUIDE.md", "$root\docs\SETTINGS_REFERENCE.md" "$stage\docs"
Copy-Item "$root\docs\images" "$stage\docs\images" -Recurse
Copy-Item "$root\docs\guide" "$stage\docs\guide" -Recurse
Copy-Item "$root\LICENSE", "$root\LICENSE_CN", "$root\CHANGELOG.md", "$here\THIRD-PARTY-NOTICES.txt" $stage
Copy-Item "$root\third_party\lhm-0.9.6\licenses\HidSharp-LICENSE.txt" "$stage\licenses"

"[config]`r`nportable_mode = true`r`n" | Set-Content "$stage\global_cfg.ini" -Encoding ascii -NoNewline
@"
CheckIT $version, portable

1. Unzip this folder anywhere you can write to (a USB stick, D:\Tools\CheckIT, ...). Not into Program Files.
2. Run CheckIT.exe. Settings, traffic history and logs are kept in this folder (config.ini and the others), so you
   can move or copy the folder and everything comes with it.
3. To remove it: right-click the CheckIT widget > Exit, then delete the folder. If you turned on
   "Start with Windows", turn it off first in Settings > General.

Mainboard fans and CPU / mainboard temperatures need the PawnIO driver, which the Setup can install. The portable
version does not install drivers; without PawnIO those readings stay empty and everything else works.

Windows 10 version 2004 or newer, or Windows 11, 64-bit. https://github.com/chiefhamim/CheckIT
"@ | Set-Content "$stage\README-PORTABLE.txt" -Encoding utf8

New-Item -ItemType Directory -Force "$here\output" | Out-Null
$zip = "$here\output\$name.zip"
Remove-Item $zip -ErrorAction SilentlyContinue
Compress-Archive -Path $stage -DestinationPath $zip -CompressionLevel Optimal
$size = (Get-Item $zip).Length / 1MB
Write-Host ("Built {0} ({1:N1} MB)" -f $zip, $size)

# Core: the same portable folder without the Settings app (its own .NET 10 + WinUI runtime is most of the size).
# CheckIT then opens its built-in classic Options dialog instead.
$core = "$root\Bin\portable-core\CheckIT"
Remove-Item -Recurse -Force "$root\Bin\portable-core" -ErrorAction SilentlyContinue
Copy-Item $stage $core -Recurse
Remove-Item -Recurse -Force "$core\Settings"
$readme = Get-Content "$core\README-PORTABLE.txt" -Raw
$readme = $readme.Replace("CheckIT $version, portable", "CheckIT $version, core (portable, without the Settings app)") + @"

Core: this build leaves out the Settings app and the .NET / WinUI runtime it carries (about 217 MB), so it is a
few MB. Right-click the widget > Options opens CheckIT's built-in options dialog instead: the same settings in the
older classic layout, without the style previews and search of the full Settings app.
"@
Set-Content "$core\README-PORTABLE.txt" $readme -Encoding utf8
$corezip = "$here\output\CheckIT-$version-core-portable-x64.zip"
Remove-Item $corezip -ErrorAction SilentlyContinue
Compress-Archive -Path $core -DestinationPath $corezip -CompressionLevel Optimal
Write-Host ("Built {0} ({1:N1} MB)" -f $corezip, ((Get-Item $corezip).Length / 1MB))
