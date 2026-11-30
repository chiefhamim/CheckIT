# CheckIT

CheckIT is a hardware monitor for the Windows 11 taskbar. It sits next to the clock and shows CPU, GPU, memory,
mainboard and network readings as compact ring gauges, grouped by device. Click a ring to open a Windows 11 style
popup with the details behind it: a 60-second graph, per-thread load, top processes, temperatures, fans, clocks,
adapters and today's peaks.

Every ring can be configured. You can turn it on or off, change its order, label and colour, feed it from any sensor
LibreHardwareMonitor can read, and set its range and number format. You can also add rings for fans or for any
other sensor.

CheckIT is based on [TrafficMonitor](https://github.com/zhongyang219/TrafficMonitor) by zhongyang219. It keeps
TrafficMonitor's classic text layout, floating main window, skins and plugin system.

![Rings style on a dark taskbar: CPU, GPU, RAM, mainboard and network rings, plus a fan ring and a power sensor ring](docs/images/taskbar-rings-dark.png)

![Capsule style on a light taskbar](docs/images/taskbar-capsule-light.png)

| CPU details | Fan details |
| --- | --- |
| ![CPU popup with usage graph, thread loads, package power and top processes](docs/images/flyout-cpu.png) | ![Fan popup with speed graph, duty and every fan the sensors report](docs/images/flyout-fan.png) |

The screenshots were made from sample data with the built-in render test (`CheckIT.exe --render-test`).

## Features

- **Ten taskbar styles:**
  - **Rings** (ring gauges with values inside), **Tiles** (rounded device tiles with mini speed sparkline), **Capsule** (compact pill with vector icons), **Bars**, **Sparkline**, **Minimal**, **Gauge**, **Meter**, **Columns**, and **Classic** (TrafficMonitor's label/value grid).
  - Switch styles from the right-click menu (**Taskbar style**) or in **Settings › Taskbar › Style**.
- **Desktop & Laptop mode:**
  - **Desktop mode** displays your full set of readings alongside the clock; clicking any device opens its dedicated popup.
  - **Laptop mode** keeps smaller laptop screens clean by letting you choose any subset of the 5 core readings (`CPU`, `GPU`, `Memory`, `Mainboard`, `Network speed`) for the taskbar — and clicking *any* of them opens the details flyout with a 5-device switcher bar across the top (`Ctrl+1..5` or click/drag) so you never miss the other 4 readings. Switch live from right-click › **Taskbar mode** or **Settings › Taskbar › Taskbar mode**.
- **Tray icon summary hover card:** Hovering the notification area icon shows computer name, uptime, 60 s CPU sparkline (`max %`), 2×2 hardware tile cards (CPU, GPU, Memory, Storage), live Download/Upload, today's total usage, and today's CPU peak.
- **Grouped by device:**
  - CPU: usage, temperature and clock.
  - GPU: usage and temperature.
  - RAM: usage and module temperature.
  - Mainboard: temperature.
  - Network: upload and download in one ring.
  - Disk and today's traffic.
- **Configurable rings** (**Options > Rings & Layout**): order, on/off, label, colour, value source and second-line
  source, ring range (auto or custom), decimals and reactive colours.
- **Fan rings.** A fan ring shows the fastest of the fans you pick. It can show the speed against the highest speed
  seen, the duty %, or a number only. A GPU fan in zero-RPM mode shows "idle stop" instead of "stopped".
- **Rings from any sensor.** Any sensor LibreHardwareMonitor finds on your PC can become a ring: power, clock,
  voltage, current, load, temperature, data, throughput and more.
- **Network ring full scale.** Choose Auto (the adapter's link speed), a preset from 100 Mbit/s to 10 Gbit/s, or a
  custom value in MB/s or Mbit/s.
- **Details popups** for CPU, GPU, RAM, mainboard, network, fan and sensor rings. When a reading is missing, the popup
  says why (for example "needs the full version" or "run as administrator") instead of showing zeros.
- **Temperature unit:** °C or °F, used everywhere.
- **Settings tools:** export and import all settings, or **Reset all** to go back to the defaults.
- **Windows 11 quality:**
  - Segoe UI Variable, dark and light taskbars, and high contrast.
  - Per-Monitor V2 DPI awareness (100-200 %).
  - Custom colours are adjusted for contrast.
  - Every taskbar item and popup row has a UI Automation name.
  - Menus and settings work from the keyboard.
- **Light on resources:**
  - Only the sensors that are shown are read.
  - The full sensor list is built only while the settings page or a sensor popup is open.
  - The taskbar repaints once per monitor tick.

## Install and run

CheckIT runs on 64-bit Windows 10 and 11. Make sure these prerequisites are present:

| Requirement | Edition | Purpose & Download |
| --- | --- | --- |
| **Microsoft Visual C++ 2015–2022 Redistributable (x64)** | Full & Lite | Required C++ runtime (`aka.ms/vs/17/release/vc_redist.x64.exe`). |
| **.NET 8.0 Desktop Runtime (x64)** | Full & Lite | Required for the modern WinUI 3 `Settings\CheckIT.Settings.exe` window (`dotnet.microsoft.com`). Without it, CheckIT falls back to the built-in Classic options dialog. |
| **.NET Framework 4.7.2+** | Full | Built into Windows 10 (1803+) & Windows 11 for the sensor bridge. |
| **[PawnIO](https://pawnio.eu) Driver + Administrator** | Full only | Needed for CPU temp/power, motherboard Super I/O fans/temps/voltages, and DIMM temps (Secure Boot & HVCI compatible). GPU, Disk, RAM, CPU% and Network work without it; Lite needs neither PawnIO nor Admin. |

The taskbar styles other than Classic need Direct2D rendering (on by default) and a horizontal taskbar.

1. Build CheckIT (see below), or extract a release package.
2. Copy the **whole** output folder to where CheckIT should live. Keep these together:
   - `CheckIT.exe` and `OpenHardwareMonitorApi.dll` must come from the same build.
   - The full build also needs the LibreHardwareMonitor DLLs next to them, plus `Settings\` for the WinUI 3 Settings app.
3. Run `CheckIT.exe`. To start it with Windows, turn on **Settings › General › Start with Windows**. With the "Task schedule" auto-run mode, the full build registers a Task Scheduler task (`\CheckIT\Autorun for <user>`), so it can start elevated without a UAC prompt.

Where the settings are stored:

- **Portable mode:** next to the exe, when a `global_cfg.ini` there sets `portable_mode = true`.
- **Otherwise:** in `%AppData%\CheckIT`.

On the first run, if `%AppData%\CheckIT` has no `config.ini` yet and `%AppData%\TrafficMonitor` exists, CheckIT
copies TrafficMonitor's `config.ini` and traffic history once. It never changes TrafficMonitor's own files, so
both programs can run side by side.

CheckIT does not check for updates online.

- The [user guide](docs/USER_GUIDE.md) explains every setting.
- The [settings reference](docs/SETTINGS_REFERENCE.md) lists every key of `config.ini`.

## Administrator rights and PawnIO

| Build | Runs as | Sensors |
| --- | --- | --- |
| Full (`CheckIT.sln`) | Administrator | LibreHardwareMonitor 0.9.6: CPU, GPU, mainboard (SuperIO / embedded controller), memory modules, storage, fans, voltages, power |
| Lite (`CheckIT_Lite.sln`) | Normal user | No LibreHardwareMonitor: CPU, GPU, memory and disk usage, CPU clock and network, but no temperatures, fans, voltages or power; no FAN or sensor rings |

LibreHardwareMonitor reads some sensors through the [PawnIO](https://pawnio.eu) driver:

- CPU temperature and power.
- Mainboard temperatures, fans and voltages.
- Memory module temperatures.

PawnIO must be installed separately, and CheckIT must run as administrator to open it. CheckIT does not install
drivers itself.

Without PawnIO, or when CheckIT is not elevated:

- GPU and disk sensors still work.
- The sensors in the list above are missing.
- CheckIT says why: a notice at start-up, and a note in the popups and on the settings page.

## Building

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

### Render test

`CheckIT.exe --render-test <output folder> [--config <config.ini>]` draws every taskbar style and every popup from
sample data into PNG files. It covers dark and light themes, 96-192 DPI, and typical, maximum, missing and
long-name data sets.

It also writes:

- `index.html`, a contact sheet of all images.
- `manifest.tsv`.
- `render-test.log`.

It does not open windows, load the sensor library or write any settings. Its exit code is 0 when every image was
written.

## Credits and license

CheckIT is based on **TrafficMonitor** by zhongyang219: <https://github.com/zhongyang219/TrafficMonitor>. Most of
the code, the skins, the plugin interface and the translations come from that project and its contributors.

TrafficMonitor is released under the Anti-996 License. Its license texts are kept unchanged in [LICENSE](LICENSE)
and [LICENSE_CN](LICENSE_CN) and apply to this code base. The original TrafficMonitor READMEs are in
[docs/upstream](docs/upstream/README_en-us.md). TrafficMonitor's help files and update logs are kept in this
repository unchanged.

Third-party components:

- [LibreHardwareMonitor](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor) 0.9.6 (MPL-2.0), with its
  dependencies in `third_party/lhm-0.9.6`. It provides the hardware sensors in the full build.
- [PawnIO](https://pawnio.eu), the driver LibreHardwareMonitor uses for low-level sensor access. It is installed
  separately and not included.
- [TinyXML-2](https://github.com/leethomason/tinyxml2) (zlib license).

See [CHANGELOG.md](CHANGELOG.md) for what changed from TrafficMonitor 1.8.6.
