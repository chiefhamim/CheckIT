<#
  Builds CheckIT and its installer: installer\output\CheckIT-<version>-Setup-x64.exe

  Usage (PowerShell 7, from anywhere):
    .\installer\build.ps1                  # unsigned build
    .\installer\build.ps1 -Sign            # signs CheckIT.exe, the Settings exe, Setup and the uninstaller
    .\installer\build.ps1 -SkipCompile     # only re-package the existing build outputs

  Signing: set $env:CHECKIT_SIGN_ARGS to the signtool arguments for your certificate, without the file name.
  Examples:
    Azure Artifact Signing / Trusted Signing:
      /v /fd SHA256 /tr http://timestamp.acs.microsoft.com /td SHA256 /dlib "<path>\Azure.CodeSigning.Dlib.dll" /dmdf "<path>\metadata.json"
    Certificate in the Windows store (OV/EV from a CA):
      /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /sha1 <thumbprint>
#>
param([switch]$Sign, [switch]$SkipCompile)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$here = $PSScriptRoot

function Find-Tool($patterns) {
    foreach ($p in $patterns) { $f = Get-ChildItem $p -ErrorAction SilentlyContinue | Sort-Object FullName | Select-Object -Last 1; if ($f) { return $f.FullName } }
    throw "Not found: $($patterns -join ', ')"
}
$msbuild  = Find-Tool @("C:\Program Files*\Microsoft Visual Studio\*\*\MSBuild\Current\Bin\MSBuild.exe")
$iscc     = Find-Tool @("$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe", "C:\Program Files*\Inno Setup 6\ISCC.exe")
$signtool = Find-Tool @("C:\Program Files (x86)\Windows Kits\10\bin\*\x64\signtool.exe")
# The Settings app targets .NET 10: CHECKIT_DOTNET can point at an SDK outside Program Files (dotnet-install.ps1)
$dotnet   = if ($env:CHECKIT_DOTNET) { $env:CHECKIT_DOTNET } else { "C:\Program Files\dotnet\dotnet.exe" }

if (-not $SkipCompile) {
    # The pre-build step (print_compile_time.bat) fails with 9009 when this variable is set
    Remove-Item Env:NoDefaultCurrentDirectoryInExePath -ErrorAction SilentlyContinue
    & $msbuild "$root\CheckIT.sln" -t:CheckIT -p:Configuration=Release -p:Platform=x64 -m -v:minimal -nologo
    if ($LASTEXITCODE) { throw "CheckIT build failed" }

    $pub = "$root\Bin\settings-publish"
    Remove-Item -Recurse -Force $pub -ErrorAction SilentlyContinue
    & $dotnet publish "$root\CheckIT.Settings\CheckIT.Settings.csproj" -c Release -p:Platform=x64 -r win-x64 --self-contained true -o $pub
    if ($LASTEXITCODE) { throw "Settings publish failed" }
}

# Microsoft's VC++ runtime installer: downloaded from Microsoft's permalink, accepted only with a valid Microsoft signature
$vc = "$here\redist\vc_redist.x64.exe"
if (-not (Test-Path $vc)) {
    New-Item -ItemType Directory -Force "$here\redist" | Out-Null
    Invoke-WebRequest https://aka.ms/vc14/vc_redist.x64.exe -OutFile $vc -UseBasicParsing
}
$sig = Get-AuthenticodeSignature $vc
if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch 'O=Microsoft Corporation') {
    Remove-Item $vc; throw "vc_redist.x64.exe does not carry a valid Microsoft signature"
}
Write-Host "VC++ runtime: $((Get-Item $vc).VersionInfo.ProductVersion), signed by Microsoft"

$isccArgs = @()
if ($Sign) {
    if (-not $env:CHECKIT_SIGN_ARGS) { throw "Set CHECKIT_SIGN_ARGS first (see the top of this script)" }
    $files = @("$root\Bin\x64\Release\CheckIT.exe", "$root\Bin\x64\Release\OpenHardwareMonitorApi.dll",
               "$root\Bin\settings-publish\CheckIT.Settings.exe", "$root\Bin\settings-publish\CheckIT.Settings.dll")
    foreach ($f in $files) {
        & $signtool sign $env:CHECKIT_SIGN_ARGS.Split(' ') $f
        if ($LASTEXITCODE) { throw "Signing failed: $f" }
    }
    $isccArgs += '/DSIGN', "/Ssigntool=`"$signtool`" sign $env:CHECKIT_SIGN_ARGS `$f"
}

& $iscc @isccArgs "$here\CheckIT.iss"
if ($LASTEXITCODE) { throw "Inno Setup compile failed" }

$out = Get-ChildItem "$here\output\*.exe" | Sort-Object LastWriteTime | Select-Object -Last 1
$hash = (Get-FileHash $out.FullName -Algorithm SHA256).Hash.ToLower()
"$hash  $($out.Name)" | Set-Content "$($out.FullName).sha256" -Encoding ascii
Write-Host ("Built {0} ({1:N1} MB)`nSHA-256 {2}" -f $out.FullName, ($out.Length / 1MB), $hash)
