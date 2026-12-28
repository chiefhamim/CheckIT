<div align="center">

<a href="https://github.com/chiefhamim/CheckIT/releases/latest"><img src=".github/assets/banner.png" alt="CheckIT, a hardware monitor for the Windows taskbar by chiefhamim" width="100%"></a>

<br>

**Your PC's vitals, right next to the clock.**<br>
CPU · GPU · Memory · Mainboard · Network · Fans · Bluetooth · Wi-Fi, in ten taskbar styles

<br>

[![Version](https://img.shields.io/github/v/release/chiefhamim/CheckIT?style=flat-square&color=1F6FE5&label=version)](https://github.com/chiefhamim/CheckIT/releases/latest)
[![Windows](https://img.shields.io/badge/Windows-10%20%26%2011-55514C?style=flat-square)](#requirements)
[![Downloads](https://img.shields.io/github/downloads/chiefhamim/CheckIT/total?style=flat-square&color=55514C)](https://github.com/chiefhamim/CheckIT/releases)
[![License](https://img.shields.io/badge/license-Anti--996-55514C?style=flat-square)](LICENSE)

<b><a href="https://github.com/chiefhamim/CheckIT/releases/latest">Download</a></b>
&nbsp;&nbsp;·&nbsp;&nbsp;
<a href="https://checkit.hamim2964.workers.dev">Website &amp; live demo</a>
&nbsp;&nbsp;·&nbsp;&nbsp;
<a href="docs/USER_GUIDE.md">User guide</a>
&nbsp;&nbsp;·&nbsp;&nbsp;
<a href="CHANGELOG.md">Changelog</a>
&nbsp;&nbsp;·&nbsp;&nbsp;
<a href="https://github.com/chiefhamim/CheckIT/issues/new/choose">Report a bug</a>

</div>

<br>

## <picture><source media="(prefers-color-scheme: dark)" srcset=".github/assets/headings/what-it-does-dark.svg"><img src=".github/assets/headings/what-it-does-light.svg" alt="What it does" height="31"></picture>

**CheckIT sits next to the clock and shows how your PC is doing, grouped by device.** Hover over a reading for a quick card, click it for the full story.

<table>
<tr>
<td width="33%" valign="top"><b>Ten taskbar styles</b><br><sub>Rings, Tiles, Capsule, Bars, Sparkline, Minimal, Gauge, Meter, Columns and Classic. Each fits the same narrow space beside the clock.</sub></td>
<td width="33%" valign="top"><b>Details on click</b><br><sub>Windows 11 popups for CPU, GPU, RAM, mainboard, network and fans: 60-second graphs, per-thread load, top processes, clocks, power and today's peaks.</sub></td>
<td width="33%" valign="top"><b>Tray hover card</b><br><sub>One glance at everything: uptime, the four main devices, live speeds, data used today, fan speeds and the CPU peak.</sub></td>
</tr>
<tr>
<td valign="top"><b>Data usage history</b><br><sub>Today, this week, this month and all time, with a 30-day chart, top apps, CSV logging and import of TrafficMonitor history.</sub></td>
<td valign="top"><b>Rings you configure</b><br><sub>Turn rings on or off, reorder, rename and recolour them, or add one for any fan or sensor LibreHardwareMonitor can read.</sub></td>
<td valign="top"><b>Copy anything</b><br><sub>A value, a row or a whole device report, ready to paste into a forum post or a support ticket.</sub></td>
</tr>
<tr>
<td valign="top"><b>Bluetooth</b><br><sub>Connect, switch and pair devices from the mainboard popup, with a battery history, drain rate and time left for each headset, mouse or keyboard.</sub></td>
<td valign="top"><b>Wi-Fi and your network</b><br><sub>Signal, channel and link speed, nearby networks with a channel chart, saved networks, and the devices on your network. Each tab can be turned off.</sub></td>
<td valign="top"><b>A guide that shows you</b><br><sub>Right-click › User guide opens an illustrated offline guide: what every ring and number means, where it comes from, and how to change it.</sub></td>
</tr>
</table>

## <picture><source media="(prefers-color-scheme: dark)" srcset=".github/assets/headings/gallery-dark.svg"><img src=".github/assets/headings/gallery-light.svg" alt="Gallery" height="31"></picture>

<p align="center">
  <a href=".github/assets/gallery/01-taskbar-styles-dark.png"><img src=".github/assets/gallery/01-taskbar-styles-dark.png" alt="All ten taskbar styles on a dark taskbar" width="47%"></a>&nbsp;&nbsp;&nbsp;
  <a href=".github/assets/gallery/02-taskbar-styles-light.png"><img src=".github/assets/gallery/02-taskbar-styles-light.png" alt="All ten taskbar styles on a light taskbar" width="47%"></a>
</p>
<p align="center">
  <a href=".github/assets/gallery/03-hover-card.png"><img src=".github/assets/gallery/03-hover-card.png" alt="Tray hover card, Dark and Light" width="47%"></a>&nbsp;&nbsp;&nbsp;
  <a href=".github/assets/gallery/04-cpu-details.png"><img src=".github/assets/gallery/04-cpu-details.png" alt="CPU details popup and CPU hover card" width="47%"></a>
</p>
<p align="center">
  <a href=".github/assets/gallery/05-usage-history.png"><img src=".github/assets/gallery/05-usage-history.png" alt="Network usage history with a 30-day chart" width="47%"></a>&nbsp;&nbsp;&nbsp;
  <a href=".github/assets/gallery/06-fans.png"><img src=".github/assets/gallery/06-fans.png" alt="Fans popup with live speed graph" width="47%"></a>
</p>

<p align="center"><sub>Click any image for full size. Images are drawn from sample data with the built-in render test.</sub></p>

## <picture><source media="(prefers-color-scheme: dark)" srcset=".github/assets/headings/install-dark.svg"><img src=".github/assets/headings/install-light.svg" alt="Install" height="31"></picture>

1. Download **`CheckIT-<version>-Setup-x64.exe`** from the [latest release](https://github.com/chiefhamim/CheckIT/releases/latest).
2. Run it. Setup installs the Visual C++ runtime if it is missing and can download the optional PawnIO driver for mainboard sensors.
3. CheckIT appears next to the clock. Right-click it for styles and settings, hover for a card, click a device for its details.

> [!NOTE]
> CheckIT is not code-signed yet, so Windows SmartScreen may say "Windows protected your PC". Click **More info**, then **Run anyway**. Every release lists its SHA-256 in `SHA256SUMS.txt`; check your download with `Get-FileHash .\CheckIT-1.0.0-Setup-x64.exe` in PowerShell.

<details>
<summary><b>Silent install, upgrade and uninstall</b></summary>
<br>

- Silent install: `CheckIT-1.0.0-Setup-x64.exe /SILENT /TASKS="autorun"` (add `,pawnio` to install the driver as well).
- Upgrading: run the new Setup. It closes CheckIT gracefully first, so today's history is saved.
- Settings and history live in `%APPDATA%\CheckIT`. The uninstaller asks whether to remove them (default: keep).

</details>

<details>
<summary><b>Portable and lite downloads (no Setup, or no administrator rights)</b></summary>
<br>

The [latest release](https://github.com/chiefhamim/CheckIT/releases/latest) also has three zip files. Unzip one anywhere you can write to (not Program Files) and run `CheckIT\CheckIT.exe`. Settings and history stay in that folder.

| Download | What it is | Administrator rights |
| :-- | :-- | :-- |
| `CheckIT-<version>-portable-x64.zip` | Everything Setup installs, without installing | Asked for at start |
| `CheckIT-<version>-core-portable-x64.zip` | The same without the Settings app (about 7 MB). Settings open in a built-in window. | Asked for at start |
| `CheckIT-<version>-lite-portable-x64.zip` | **Lite:** no hardware-sensor library and no Settings app (about 5 MB). Network, CPU, memory, GPU and disk use and their popups, but no temperatures, fans, voltages or power. | **Never asked for** |

The full build asks for administrator rights even when the temperature readings are switched off. Only the lite build runs as a normal user.

</details>

## <picture><source media="(prefers-color-scheme: dark)" srcset=".github/assets/headings/requirements-dark.svg"><img src=".github/assets/headings/requirements-light.svg" alt="Requirements" height="31"></picture>

| | |
| :-- | :-- |
| **Windows** | Windows 10 version 2004 or newer, or Windows 11, 64-bit (x64) |
| **Rights** | Administrator to install. CheckIT runs elevated so it can read hardware sensors. The lite download needs no administrator rights and reads no sensors. |
| **Optional** | [PawnIO](https://pawnio.eu) driver, offered by Setup |

<details>
<summary><b>What needs PawnIO</b></summary>
<br>

LibreHardwareMonitor reads some sensors through the PawnIO driver: CPU temperature and power, mainboard temperatures, fans and voltages, and memory module temperatures. Without it, GPU, disk, usage and network readings still work, and CheckIT tells you why the others are missing (a notice at start-up, and a note in the popups).

</details>

<details>
<summary><b>Build from source</b></summary>
<br>

Visual Studio 2022 with the C++ desktop workload, MFC and the Windows 11 SDK. See **[docs/BUILDING.md](docs/BUILDING.md)** for the full and lite builds, the installer and the render test.

</details>

## <picture><source media="(prefers-color-scheme: dark)" srcset=".github/assets/headings/credits-dark.svg"><img src=".github/assets/headings/credits-light.svg" alt="Credits &amp; License" height="31"></picture>

CheckIT is by [chiefhamim](https://github.com/chiefhamim). Built on [TrafficMonitor](https://github.com/zhongyang219/TrafficMonitor) by zhongyang219 ([Anti-996 License](LICENSE)).

| Component | Source | License |
| :--- | :--- | :--- |
| Hardware sensors | [LibreHardwareMonitor](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor) 0.9.6 and its dependencies | MPL-2.0 |
| Low-level sensor driver (optional, downloaded by Setup) | [PawnIO](https://pawnio.eu) | GPL-2.0 |
| XML parsing | [TinyXML-2](https://github.com/leethomason/tinyxml2) | zlib |
| Settings app | .NET 10, Windows App SDK 1.8, Windows Community Toolkit | MIT |

Full list: [THIRD-PARTY-NOTICES.txt](installer/THIRD-PARTY-NOTICES.txt).

<br>

> **Try it before you install:** [checkit.hamim2964.workers.dev](https://checkit.hamim2964.workers.dev) runs CheckIT's real renders on a Windows taskbar drawn at your screen's resolution and scaling. Hover a reading, click it, right-click for the menu, and switch between all ten styles.

---

<p align="center">
  <sub>Made by <a href="https://github.com/chiefhamim">chiefhamim</a> · Found a bug? <a href="https://github.com/chiefhamim/CheckIT/issues/new/choose">Open an issue</a></sub>
</p>
