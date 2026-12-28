# Building CheckIT

Requirements:

- Visual Studio 2022 (or Build Tools 2022) with the "Desktop development with C++" workload, the v143 toolset and
  MFC.
- Full build only: C++/CLI support and the .NET Framework 4.7.2 targeting pack.
- The Windows 11 SDK 10.0.26100.0 (pinned in `Directory.Build.props`).

From a PowerShell prompt in the repository folder:

```powershell
$msb = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe"

# Full build (LibreHardwareMonitor sensors) -> Bin\x64\Release\CheckIT.exe
& $msb CheckIT.sln "-p:Configuration=Release" "-p:Platform=x64" -m -nologo -v:minimal

# Lite build (no sensors, no administrator rights) -> Bin\x64\Release (lite)\CheckIT.exe
& $msb CheckIT_Lite.sln "-p:Configuration=Release (lite)" "-p:Platform=x64" -m -nologo -v:minimal
```

The pre-build step runs `TrafficMonitor\print_compile_time.bat`. If the build stops with exit code 9009, your
shell has the `NoDefaultCurrentDirectoryInExePath` environment variable set. Remove it for the build with
`Remove-Item Env:NoDefaultCurrentDirectoryInExePath`.

The project and folder names inside the solution are still `TrafficMonitor`; the output is `CheckIT.exe`.

## Render test

`CheckIT.exe --render-test <output folder> [--config <config.ini>]` draws every taskbar style and every popup from
sample data into PNG files. It covers dark and light themes, 96-192 DPI, and typical, maximum, missing and
long-name data sets.

It also writes:

- `index.html`, a contact sheet of all images.
- `manifest.tsv`.
- `render-test.log`.

It does not open windows, load the sensor library or write any settings. Its exit code is 0 when every image was
written.


## Installer

`installer\build.ps1` builds CheckIT, publishes the Settings app and compiles the Inno Setup installer. See [installer/README.md](../installer/README.md).

`installer\build-portable.ps1` packages that build as the portable and core portable zips. `installer\build-lite.ps1`
compiles the lite build and packages it as the lite portable zip.
