# CheckIT installer

`build.ps1` builds CheckIT, publishes the Settings app and compiles `CheckIT.iss` with Inno Setup 6.7+
(winget `JRSoftware.InnoSetup`). The output is `output\CheckIT-<version>-Setup-x64.exe`, with a `.sha256` file next to it.

## What Setup installs

| Item | Source | Trust check |
|---|---|---|
| CheckIT + sensor libraries | this repo; LibreHardwareMonitor 0.9.6 and its dependencies from nuget.org | SHA-256 table in `third_party/lhm-0.9.6/README.md` |
| Settings app (.NET 10, Windows App SDK 1.8, self-contained) | `dotnet publish` from nuget.org packages | NuGet package signatures |
| Microsoft Visual C++ 2015-2022 x64 runtime (only if missing or < 14.44) | `https://aka.ms/vc14/vc_redist.x64.exe`, bundled unmodified | `build.ps1` refuses it without a valid Microsoft Authenticode signature |
| PawnIO 2.2.0 driver (optional task, hidden if already installed) | downloaded at install time from the official GitHub release | pinned SHA-256, checked by Inno Setup before it runs |

PawnIO is downloaded rather than bundled because the PawnIO.Setup repository has no license file that allows redistribution.

## Portable and lite zips

| Script | Output in `output\` | Contents |
|---|---|---|
| `build-portable.ps1` (after `build.ps1`) | `CheckIT-<version>-portable-x64.zip` | The files Setup installs, the Visual C++ and MFC runtime DLLs next to `CheckIT.exe`, and `global_cfg.ini` with `portable_mode = true` |
| | `CheckIT-<version>-core-portable-x64.zip` | The same without the Settings app |
| `build-lite.ps1` | `CheckIT-<version>-lite-portable-x64.zip` | The lite build (`CheckIT_Lite.sln`, "Release (lite)"): no sensor libraries and no Settings app, so it runs without administrator rights. The script refuses an exe that does not run `asInvoker` or that imports the sensor library. |

A release carries Setup, the three zips, the source zip and `SHA256SUMS.txt`.

## Install, upgrade, uninstall
- Installs per machine to `C:\Program Files\CheckIT` (admin). Settings and history stay in `%APPDATA%\CheckIT`, and `global_cfg.ini` forces that.
- A running CheckIT is closed with WM_CLOSE, so it saves its history. Setup never force-kills it.
- The "Start CheckIT when I sign in" task runs `CheckIT.exe --set-autorun`, which registers CheckIT's own Task Scheduler entry at the highest run level. The uninstaller runs `--remove-autorun`.
- When run interactively, the uninstaller asks whether to delete `%APPDATA%\CheckIT` (default No). It leaves PawnIO installed.
- Silent install: `CheckIT-1.0.0-Setup-x64.exe /SILENT /TASKS="autorun"` (add `,pawnio` to install the driver).

## Code signing (needed before public release)
Unsigned builds trigger SmartScreen ("Windows protected your PC"). With a certificate:

```powershell
$env:CHECKIT_SIGN_ARGS = '/fd SHA256 /tr http://timestamp.acs.microsoft.com /td SHA256 /dlib <Azure.CodeSigning.Dlib.dll> /dmdf <metadata.json>'
.\installer\build.ps1 -Sign
```

This signs CheckIT.exe, OpenHardwareMonitorApi.dll, the Settings exe and dll, Setup and the uninstaller, all with RFC 3161 timestamps.
