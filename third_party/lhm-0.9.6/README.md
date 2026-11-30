# LibreHardwareMonitorLib 0.9.6 (vendored)

These are the exact .NET Framework assemblies that `OpenHardwareMonitorApi` (C++/CLI, .NET Framework 4.7.2)
compiles against and ships next to `TrafficMonitor.exe`. They are checked in so that a plain
`msbuild TrafficMonitor.sln` works offline: there is no NuGet restore step.

`OpenHardwareMonitorApi/LibreHardwareMonitor.targets` references them. That file holds the version in one
place (`LhmVersion`), picks the per-architecture LibreHardwareMonitorLib.dll, and copies everything in
`common/` into `$(OutDir)`. The build fails if any of them is missing from the output folder.

| Folder | Used for |
|---|---|
| `win-x64/` | x64 builds, and ARM64EC (which runs the x64 .NET Framework assembly) |
| `win-x86/` | Win32 builds |
| `common/` | Architecture-neutral runtime dependencies, copied to the output folder for every platform |

LibreHardwareMonitor 0.9.5+ no longer ships WinRing0. Low-level CPU (MSR), SMBus and Super-I/O access goes
through the separately installed, signed **PawnIO** driver (https://pawnio.eu). TrafficMonitor never installs
it. Without it, CPU temperatures/clocks and mainboard temperatures are missing; GPU and disk sensors still work.

## Sources

Every file was taken unmodified from the official nuget.org package
(`https://api.nuget.org/v3-flatcontainer/<id>/<version>/<id>.<version>.nupkg`), using the folder NuGet itself
would select for a net472 project.

| File | Package | Path in package | License |
|---|---|---|---|
| `win-x64/LibreHardwareMonitorLib.dll` | LibreHardwareMonitorLib 0.9.6 | `runtimes/win-x64/lib/net472/` | MPL-2.0 |
| `win-x86/LibreHardwareMonitorLib.dll` | LibreHardwareMonitorLib 0.9.6 | `runtimes/win-x86/lib/net472/` | MPL-2.0 |
| `common/DiskInfoToolkit.dll` | DiskInfoToolkit 1.1.2 | `lib/net472/` | MPL-2.0 |
| `common/RAMSPDToolkit-NDD.dll` | RAMSPDToolkit-NDD 1.4.2 | `lib/net472/` | MPL-2.0 |
| `common/BlackSharp.Core.dll` | BlackSharp.Core 1.0.7 | `lib/net472/` | MPL-2.0 |
| `common/HidSharp.dll` | HidSharp 2.6.4 | `lib/net35/` | Apache-2.0 (`licenses/HidSharp-LICENSE.txt`) |
| `common/System.Memory.dll` | System.Memory 4.6.3 | `lib/net462/` | MIT |
| `common/System.Buffers.dll` | System.Buffers 4.6.1 | `lib/net462/` | MIT |
| `common/System.Numerics.Vectors.dll` | System.Numerics.Vectors 4.6.1 | `lib/net462/` | MIT |
| `common/System.Runtime.CompilerServices.Unsafe.dll` | System.Runtime.CompilerServices.Unsafe 6.1.2 | `lib/net462/` | MIT |

Source code: LibreHardwareMonitor https://github.com/LibreHardwareMonitor/LibreHardwareMonitor (commit
3d331e3370efb858411f19511373eff65a218701), DiskInfoToolkit / RAMSPDToolkit / BlackSharp
https://github.com/Blacktempel, HidSharp https://software.seekye.com/hidsharp, System.* https://github.com/dotnet/maintenance-packages.

Not shipped on purpose (the net472 dependency group lists them, but .NET Framework already provides them):

- `System.Management 10.0.2`: its `lib/net462` folder is empty (`_._`), so the framework's System.Management 4.0.0.0 from the GAC is used.
- `System.Threading.AccessControl 10.0.3` (and its `System.Security.AccessControl` / `System.Security.Principal.Windows`
  dependencies): the net472 LibreHardwareMonitorLib.dll has no assembly reference to it.

Assembly references were checked with `Assembly.ReflectionOnlyLoadFrom(...).GetReferencedAssemblies()`. The set
above is closed: every non-framework reference resolves to a file in this folder. RAMSPDToolkit-NDD references
BlackSharp.Core 1.0.4, but BlackSharp.Core is not strong-named, so 1.0.7 binds without a redirect. As a safety net
for future drop-in upgrades, the wrapper also installs an `AppDomain.AssemblyResolve` handler that loads any
missing assembly by simple name from its own folder, ignoring the version. The native host has no
`.exe.config`, so binding redirects are not available.

## SHA-256

| File | SHA-256 |
|---|---|
| `win-x64/LibreHardwareMonitorLib.dll` | `6ebc194316536ba61af5be24508ad9fcbb2ecc685e716c12e787c79530f66bf0` |
| `win-x86/LibreHardwareMonitorLib.dll` | `61acb0df4c05de343481ca3b56455942f121bb19e8402b4c221192d0bc9af694` |
| `common/BlackSharp.Core.dll` | `cafb93afcc8d8a367e21f619673d05c06887d8964867fed1371f02ded1cd3e23` |
| `common/DiskInfoToolkit.dll` | `1acbf51b3c10c51c986cf43021680d34a2e38d9a5ba652bcfa9a1b5f7fc09800` |
| `common/HidSharp.dll` | `d86690efde30ea9179f669320f39148853793b743a98b531afeaf30598e22f54` |
| `common/RAMSPDToolkit-NDD.dll` | `b6882354c7c8ec186617e421507743dbfae09c5c1fc24cef76a1d0c0c26651de` |
| `common/System.Buffers.dll` | `2d78d770c9cb997199154ae8c018b9f1d1efbc86729f7264dde6dbad2a12cac3` |
| `common/System.Memory.dll` | `d5e8e4866f9cfa66f7765660f84b210198893e55335487afe5ebda342c0e913d` |
| `common/System.Numerics.Vectors.dll` | `20c2fa81b8c70d651099d762954f285fd4f942e63b2d7217c145dab8d4b2f4c9` |
| `common/System.Runtime.CompilerServices.Unsafe.dll` | `08cbd7278b66f1e68425a82d4b97181a4130d93e3dd91831407aba7212ccdacf` |

Source packages:

| Package | SHA-256 of the .nupkg |
|---|---|
| librehardwaremonitorlib.0.9.6.nupkg | `60db5e0d9135f4658b385cae139d3b9eaeac0a8e867d322d20b5dbe4c4039197` |
| diskinfotoolkit.1.1.2.nupkg | `a997f0b3701e20b2ab9296e07ee4f74f877e75015277fb6bd314ade1e2c4db13` |
| ramspdtoolkit-ndd.1.4.2.nupkg | `57c893824a68c71538055f242586616d4205a671c300897c21b2a6f88270ce64` |
| blacksharp.core.1.0.7.nupkg | `4f713fe18ee7c85a7c49f28309adaa815714333326aa81fd4d4a81619ecaa0ab` |
| hidsharp.2.6.4.nupkg | `cf55d4b4d7b42dc1d8496b7b592ba00d1ecd48a70bc07bd8dabd3e9976d108e7` |
| system.memory.4.6.3.nupkg | `26078aeb758c9ae985e8bf851f973026061da6a5eb4837204d0c2d2204c72955` |
| system.buffers.4.6.1.nupkg | `b00451e91d016fbec091ad1e361f3a7015e1d91d4047f7e48a74455b2a673d79` |
| system.numerics.vectors.4.6.1.nupkg | `2bc500a86dcb02f2032d6d877f9e2d6e9e4a79080e57239b4198679d4031f2c7` |
| system.runtime.compilerservices.unsafe.6.1.2.nupkg | `5f6a7f53af3465f92beb6da873ebe0e496206c313313b98badee4355a6b25937` |

## Upgrading

1. Download the new LibreHardwareMonitorLib nupkg and read its `.NETFramework4.7.2` dependency group, plus the
   net4x dependency groups of every dependency it lists.
2. Create `third_party/lhm-<new version>/` with the same layout, update this README (versions, hashes), and change
   `LhmVersion` in `OpenHardwareMonitorApi/LibreHardwareMonitor.targets`. If the dependency set changed, also update `LhmRuntimeDependency`.
3. Check the sensor names that `OpenHardwareMonitorApi/OpenHardwareMonitorImp.cpp` matches against
   (CPU per-core/package temperatures, CPU clocks, storage and Super-I/O temperatures) against the new version.
4. Build `TrafficMonitor.sln` Release|x64 and check that `Bin\x64\Release` contains every DLL listed above.
