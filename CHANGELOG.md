# Changelog

## CheckIT 1.0.6 (28 December 2026)

### Fixed

- **Lite: every taskbar style now shows all four readings.** The lite build's Classic layout is narrow (it has no
  temperature columns), so the width rule (Classic + 10 %) left Rings, Capsule, Bars and Meter no room for the
  fourth reading: on the taskbar they folded memory into a "+1" chip, and Rings is the style lite starts in. The
  lite build now allows Classic + 25 %. Rings is 261 px wide at 100 % scaling with network, CPU, GPU and memory
  (Classic: 210 px). The full build keeps Classic + 10 %.
- **Lite: Settings > Logging lists only what lite can read.** The temperature and fan columns are gone from the
  page and from the CSV files, where they were always empty. Files written by 1.0.5 keep their old header; a new
  file starts with the new one.
- **Lite: the About page describes the lite build.** It no longer mentions temperatures and fans or credits the
  sensor library, which lite does not contain.
- **"Since CheckIT started"** in the network pop-up was written "Since checkit started".

### Changed

- **Sample data.** The sample Wi-Fi networks, network devices and Bluetooth adapter that the render test draws
  (`--render-test`) now use invented names and addresses only (`Home_5G`, `192.168.1.x`, `AA:BB:CC:DD:EE:FF`).
  This data only appears in the test pictures, never in normal use.
- The lite download is part of every release from now on: `CheckIT-1.0.6-lite-portable-x64.zip`.

## CheckIT 1.0.5 (4 December 2026)

### Added on 28 December 2026: the lite download

- **`CheckIT-1.0.5-lite-portable-x64.zip`** is now part of the release ([#43](https://github.com/chiefhamim/CheckIT/issues/43)).
  It is the lite build of the same 1.0.5 source: no hardware-sensor library and no Settings app, so it runs as a
  normal user and Windows never asks for administrator rights. It shows network, CPU, memory, GPU and disk use
  and their popups, without temperatures, fans, voltages or power. The user guide described this build, but no
  release carried it. `installer\build-lite.ps1` builds it.
- Nothing else in the release changed. The other downloads are the same files with the same checksums.

### New

- **Bluetooth tab** in the mainboard pop-up: turn Bluetooth on or off, connect, disconnect or remove paired devices,
  choose which headset plays sound, and pair a new device (with the PIN check). Each device's battery is kept as a
  history (6 hours, 24 hours, 7 days) with the drain rate and the time left, and your low-battery alert is marked on
  the chart.
- **Wi-Fi tab** in the network pop-up: the network you are on (signal, band, channel, standard, security, link speed,
  channel use), its signal over the last 10 minutes, nearby networks with a channel chart that shows the crowded
  channels, and your saved networks (connect or forget).
- **Devices tab** in the network pop-up: the devices on your network (router, phones, TVs, a Raspberry Pi) with their
  maker and when they were last seen, an optional scan that finds the quiet ones, and your Mobile hotspot.
- **Each wireless tab can be turned off**: Settings > Network & usage > Wireless & devices. A tab that is off is
  hidden and nothing is read for it. Wi-Fi and the network's devices are only read once you open their tab.
- **Illustrated user guide**: right-click > User guide now opens an offline guide in your browser, with pictures that
  point at each ring and each part of the pop-ups, what every number means and where it comes from, and answers to
  common questions. It follows Windows light and dark mode and has a search box. The full reference
  (`docs/USER_GUIDE.md`) is still there.

### Fixes

- **GPU usage stuck at 0 %** on PCs with a Ryzen 7000 / 9000 processor and a Radeon card: the taskbar read the idle
  graphics built into the processor. It now reads the card with the most video memory. A GPU without a load sensor
  shows "--" instead of 0 %.
- **Phone batteries are shown as approximate.** Phones tell Windows their battery only in 20 % steps, so a phone at
  71 % showed as 80 %. Such levels now read "~80%", and the drain estimate (which 20 % jumps cannot give) is replaced
  by a note. Headphones, mice and keyboards report exact levels and are unchanged.
- **Settings opens faster.** On PCs with many fonts installed, CheckIT froze for about a second before the Settings
  app appeared. The font list now loads in the background at start.
- **Blank or English text in some places.** Some texts were stored where CheckIT never looked for them: the
  History window's "Sunday" / "Monday" and chart-scale menu items were blank, and parts of the disk pop-up, the
  hover card and the Settings app stayed in English in Chinese. All CheckIT pop-up and Settings texts are now in
  `English.ini` and `Simplified_Chinese.ini` for translators.
- **Settings crash after upgrading from 1.0.0.** Setup now removes old Settings app files that 1.0.0 left behind and that
  made the Settings app close as it opened.
- The status pill in the pop-up header ("Normal", "Busy") and the "Copied" chip have their text centred.

## CheckIT 1.0.4 (3 December 2026)

### New

- **Disk details** (issue #40): click the disk reading on the taskbar for a Disks popup with every drive: model, SSD or
  HDD, size, temperature, health, read and write speed, and the free space of each volume. Hovering shows a disk card
  with the activity of the last minute and the hottest drive. Works in every taskbar style.

### Fixes

- **Settings app crash on close.** Since 1.0.2 the Settings app could crash as its window closed, whatever page was
  open (Windows reported a CoreMessagingXP error). Changes were already saved, but the crash report was alarming.
- **Floating window disappearing.** With "Hide it while an app runs full screen" on (the default), a maximized window
  with a title bar counted as full screen when the taskbar hides itself, so the floating window vanished behind it.
  Only borderless full-screen windows (games, videos, F11) hide it now, and it comes back on top.

## CheckIT 1.0.3 (2 December 2026)

### New

- **Portable version** (issue #37): `CheckIT-1.0.3-portable-x64.zip`. Unzip it anywhere, run `CheckIT.exe`, and the
  settings, history and logs stay in that folder. Nothing is installed; the Visual C++ runtime comes inside. The
  PawnIO driver (mainboard fans and temperatures) still needs the Setup.

### Fixes

- The taskbar widget now appears when the Windows 11 taskbar is on the left or right edge of the screen (issue #1).
  The readings are stacked in the Classic layout, centred in the taskbar just above the clock. The styles that need
  a horizontal taskbar (Rings, Tiles and the others) switch back on when the taskbar returns to the bottom or top.

## CheckIT 1.0.2 (2 December 2026)

1.0.1 was an internal test build and was not released; 1.0.2 is the first update after 1.0.0.

### New

- **Video memory** taskbar item (off by default; Settings > Taskbar > items). Classic shows "VRAM 1.66 GB"; the
  modern styles add it to the GPU group ("42° · 2.5G"). It reads the same counter as Task Manager's "Dedicated GPU
  memory", works with any GPU vendor and needs no admin rights or sensor driver.
- **Bluetooth device batteries.** Mice, keyboards, headsets and controllers that report a battery level to Windows
  are listed in the tray hover card ("MX Master 3S 80%"). A notification appears when one falls to 20 % (Settings >
  General, "Bluetooth device battery at or below").
- Right-click > Taskbar mode has a **Fans** switch: the Fans ring and its details are one click away.

### Improved

- Fans details: a "Spinning 2 of 5" tile, an explanation of "Stopped" (empty header, fan hub, no speed wire), and a
  fan or pump that reads 0 RPM while driven at 60 % or more is shown in red.
- Hover cards say "Stopped" for a fan at 0 RPM, as the details do, and keep the peak time on the caption line so the
  value is not cut off.
- Details popups: a stronger fade and a down arrow when more rows are below.
- When the taskbar is too narrow for every group, a "+N" chip says how many were left out.
- Minimal shows each device's initial (C, G, R, M, D) next to its value instead of a colour-only dot.
- Sparkline graphs no longer sit in solid boxes: a line, a soft fade and a baseline.
- Bars, Meter, Columns and Gauge fill a temperature on 30–90 °C (a 44 °C board no longer looks half full).
- With a temperature alert set, that device's number turns red only once the alert is reached.
- Classic: the old "MBD" mainboard label becomes "MB".
- Settings: the CPU usage method says which one matches Task Manager; every control has an accessible name for
  screen readers; options that only apply to Classic are greyed (with a note) while a modern style is selected.

### Fixes

- A fresh install with no earlier settings now shows the taskbar widget (CPU, GPU, RAM, mainboard, network).
  Before, it opened the floating window with network speeds only.
- A config.ini saved by Notepad as "Unicode" (UTF-16) is read instead of being replaced by the defaults, and one saved
  as UTF-8 without a BOM (Windows 11 Notepad) no longer turns the ▲ ▼ labels into "â–²".
- If the taskbar widget's window disappears (seen once after a quick restart), CheckIT creates it again.
- Starting CheckIT a second time: the "already running" message comes to the front instead of opening behind other
  windows.
- A hand-edited font size of 0 no longer makes the taskbar widget vanish.
- CSV log: the fans column is filled; the first, unsettled readings after start are no longer logged.
- Readings settings: unticking a device ring takes back exactly what ticking it added.
- When the network adapter in use disappears, the busiest one is picked at once instead of the first in the list
  (often a VPN tunnel) for five seconds.
- Settings taken over from TrafficMonitor no longer keep the new taskbar styles from showing. A config with GDI
  drawing, "Match the taskbar color" or an opaque background drew Classic whatever style was chosen, and the styles
  were greyed out in the taskbar menu. Choosing any style other than Classic now switches those settings off.

### Known limitations

- Bluetooth batteries were checked in the render test but not yet on a PC with Bluetooth devices. Please report a
  device that Windows shows with a battery and CheckIT does not.

## CheckIT 1.0.0 (30 November 2026)

First public release. CheckIT is based on TrafficMonitor 1.8.6 by zhongyang219 (upstream source as of September
2026). This list describes what changed compared with TrafficMonitor 1.8.6.

### Highlights

- Ten taskbar styles (Rings, Tiles, Capsule, Bars, Sparkline, Minimal, Gauge, Meter, Columns and Classic), with
  readings grouped by device.
- Windows 11 details popups for CPU, GPU, RAM, mainboard, network and fans: graphs, tabs, today's peaks and copy.
- A tray hover card with a system summary, today's data usage and fan speeds.
- Daily, weekly and monthly usage history, CSV logging and import of TrafficMonitor history.
- Configurable rings that can show any sensor LibreHardwareMonitor reads.
- Desktop and Laptop modes.
- An installer with an optional PawnIO driver for mainboard sensors.

### Final polish before release

- Tiles, Gauge, Meter, Columns and Bars have refined layouts (clearer units, tighter spacing) within the same
  taskbar width. The colours are unchanged.
- Classic: hovering over CPU, GPU, RAM, MB or the network speeds shows that device's card, and clicking opens its
  details. Before, Classic showed only the summary card, and clicking worked only in Laptop mode.
- Classic: the download and upload speeds take the colour of their triangles.
- Tray hover card: the Fans row shows live readings. Before, the card never asked for sensor readings, so the row
  stayed hidden unless a details popup was open.
- Network speeds on the taskbar show three significant digits.

### Desktop & Laptop mode + tray hover polish

- **Desktop / Laptop mode (`[task_bar] laptop_mode`, `laptop_items`):** Switch between Desktop mode (full set of readings) and Laptop mode, where you pick any subset of the 5 core readings (`CPU`, `GPU`, `Memory`, `Mainboard`, `Network speed`) for a compact taskbar without altering your Desktop setup.
- **All 5 devices in any Laptop-mode popup:** Clicking *any* visible taskbar item (in all 10 styles including Classic) opens the details flyout with a 5-device switcher bar across the top (`CPU`, `GPU`, `RAM`, `MB`, `Net` with live values, colour dots, magnetic spring thumb, and `Ctrl+1..5` shortcuts).
- **Tray icon summary hover card:** Upgraded to show computer name (`COMPUTERNAME`), live uptime, 60 s CPU sparkline (`max %`), 2×2 Fluent hardware cards (CPU, GPU, Memory, Storage), coloured Download/Upload, today's total + peak CPU, and optional CSV logging indicator.
- **Context menu refinements:** Added the live **Taskbar mode ›** submenu (stays open as you toggle readings in Laptop mode and uses radio dots on **Desktop mode** / **Laptop mode**) and fixed submenu spacing to leave a crisp `6 DIP` gap between parent and child menus.

### Details popups

- The popups are wide (about 600 px, two columns) and have tabs: CPU (Overview, Threads, Processes), GPU (Overview,
  Engines), RAM (Overview, Modules, Processes), Mainboard (Overview, Sensors, Voltages) and Network (Live, Usage,
  Adapters). Each group remembers its last tab (`[flyout]`).
- Everything can be copied: a value, a row, or the whole report of the device (**Copy report**). On a tile, "Copied ✓"
  replaces the caption for a moment, so the value and its unit stay visible.
- Values wrap between words, never inside them: numbers stay with their units, IPv6 addresses wrap at a `:` group,
  "Hyper‑V" stays whole. The link-local row is called "Link-local", and IPv4 prefixes are written `192.168.1.20/24`.
- Speeds use three significant digits everywhere ("112 MB/s", "11.8 MB/s", "1.18 MB/s"), the menu header included.
- Fans: one format, "1,040 RPM · 45% duty", "Stopped · 30% duty" or "Stopped (zero-RPM mode) · 30% duty". The fan
  popup is titled "Fans".
- Sensor popups never show a "Highest" value below "Peak today".
- The chart tooltip moves below the bar when it would cover the Days / Weeks / Months switch.
- The text layout cache is bounded (layouts the last two paints did not use are dropped above 256 entries), so a
  pinned popup no longer grows by megabytes over a long session.

### Usage history: daily, weekly, monthly

- The network popup's **Usage** tab shows download, upload and total for today, yesterday, this and last week, this
  and last month, this and last year and all time, with a chart of the last 30 days, 12 weeks or 12 months and
  records (busiest day, days with traffic, average per active day). Download comes first everywhere.
- Totals that include imported days without an upload / download split are marked `*`, and the footer explains it.
- The summary is computed outside its lock, and a periodic re-read no longer waits for the monitor thread while it
  writes the history file (the cached summary is used and the next call tries again).

### TrafficMonitor history import

- On the first start where TrafficMonitor's `history_traffic.dat` is found on this PC, CheckIT asks once whether to
  import it (`[usage] import_offered`). Only local files are read.
- The import is also on **Settings > Network & usage** and in the menu under **Tools > Import usage history...**
  (no longer a permanent item of the top level). It keeps the larger value per day, so importing twice changes
  nothing. The settings page shows the date and result of the last import (`[usage] last_import_*`).

### CSV logging ("log type")

- **Settings > Logging** is laid out as Windows 11 rows and adds **What to log**: one check box per CSV column
  (`[logging] columns`), and the name and size of today's log file.
- The page reads and applies the settings through the logger directly. The `/alternatename` fallbacks that could make
  it write `config.ini` behind the logger's back are gone.

### Right-click menu

- The Fluent menu has a header with live readings, icons, live values next to items and submenus for Details, Copy,
  Connection, Taskbar style, Floating window, Logging, Tools and Help.
- **Copy** has IPv4, IPv6 and MAC address (greyed out when the adapter has none), today's usage, all readings as text,
  and the new check item **Include network identifiers in reports**. Reports now leave out the MAC address, global
  IPv6 addresses, SSID, Wi-Fi profile and BSSID unless it is checked (this session only).
- **Connection > Automatic** shows the adapter it picked; the check mark is on Automatic in automatic mode.
- Access keys no longer clash: **Settin&gs...** and **&Tools**; **&Import usage history...**.
- **Help > User guide** opens the local `docs\USER_GUIDE.md` (no network); the update log opens `CHANGELOG.md`.

### Windows 11 settings

- General, Taskbar and Floating window are rebuilt as setting rows: a title and one-line description on the left, the
  control on the right, 4/8/12/16 DIP spacing, sentence-case text ("Alerts", "Show icon in the notification area",
  "Store settings in"). Rarely changed options (renderer, colour emoji, data width, CPU usage method, start-up
  method, monitoring interval) are under **Show advanced settings**.
- Labels are tall enough for descenders at every DPI (no more "Lanquage").
- When the chosen taskbar style cannot fit, Settings > Taskbar says that Classic is shown and why. Rings has more
  tighten levels and an allowance of at least 6 px, so it fits by default at 100 % scaling.
- The navigation list draws its focus rectangle only for keyboard focus.
- Plugins: the TrafficMonitor demo plugin is no longer built into the Release output, and a loaded plugin says
  "Loaded".

### Windows 7 to 11, clearer empty states

- Icons use Segoe Fluent Icons (Windows 11), else Segoe MDL2 Assets (Windows 10). Windows 7, 8 and 8.1 have
  neither font: icons are then left out instead of drawing as empty boxes, and the text stays aligned. Single
  glyphs that only exist in Fluent are checked one by one.
- Pop-ups with no sensor data show one full-width message with a "Restart as administrator" button (when the
  reason is missing rights or driver) and, for a custom ring, "Choose another sensor" (opens Rings & layout).
- Pop-up titles use the normal text colour; the device colour stays in the ring. RAM usage colours: yellow from
  75 %, orange from 85 %, red from 95 %.
- CPU Threads tab: a per-core table (clock, temperature, power, VID where the sensors exist).
- Long pop-ups show a scroll bar; Settings > Rings & layout sizes the "Selected ring" card to its content.

### Fixes

- Copying to the clipboard checks the allocation, frees it on failure and always closes the clipboard.
- The settings render harness (`--render-settings`) waits until every page has painted and captures full pages whole.

### New product identity

- The program is now **CheckIT** (`CheckIT.exe`, version 1.0.0). It is built from `CheckIT.sln` (full) and
  `CheckIT_Lite.sln` (lite).
- CheckIT has its own window class, single-instance mutex, settings folder (`%AppData%\CheckIT`), Task Scheduler
  task (`\CheckIT\Autorun for <user>`) and registry Run value. It can run next to TrafficMonitor.
- On the first run, CheckIT copies TrafficMonitor's `config.ini` and traffic history from `%AppData%\TrafficMonitor`
  once. A portable CheckIT does not do this. TrafficMonitor's files are never changed.
- The online update check is turned off, because the update server and release packages belong to TrafficMonitor.
  "Check for update" now says so.
- Plugins see the TrafficMonitor plugin interface unchanged. `ITrafficMonitor::GetVersion()` still reports 1.86, so
  version checks in existing plugins keep working.

### Taskbar styles

- Three new taskbar styles that group the items by device:
  - **Rings**: ring gauges with the value inside.
  - **Tiles**: one rounded tile per device.
  - **Capsule**: one pill with a vector icon per device.

  **Classic** is the TrafficMonitor layout. Switch with the new **Taskbar Style** menu or **Options > Taskbar
  Window Settings > Style**.
- New configurations start with Rings. Existing configurations keep Classic until you choose a style.
- Rings style:
  - The network ring has an outer arc for upload and an inner arc for download, with stroked arrows inside.
  - The fill is linear against a configurable full speed (`net_ring_full_scale`). The default is the adapter's
    link speed.
  - Speeds show two decimals below 100 ("1.56 MB/s").
  - The mainboard ring is a thermometer.
  - The RAM group shows the module (DIMM) temperature when the modules report one.
- Colours:
  - Device colours: CPU red, GPU green, RAM blue, mainboard violet, upload gold, download orange-red.
  - Labels are tinted with the device colour.
  - Reactive colour scales for usage and temperature.
  - Light-taskbar variants of every colour.
- Width rule: a modern style may be up to 10 % wider than Classic (8 % before the wider ring-to-text gap). If it is wider, the spacing is tightened in up to
  three steps. If it still does not fit, Classic is used and `error.log` says why.
- Text is measured with DirectWrite against worst-case values, so numbers never clip. Digits are tabular, so the
  width does not jump.
- **Vivid** colour presets (5 and 6) for dark and light taskbars, with rounded usage bars and a network sparkline in
  Classic. New configurations use them and follow the Windows theme.
- New default font: Segoe UI Variable Text, when it is installed.

### Configurable rings (Options > Rings & Layout)

- A new options page with an ordered list of rings:
  - Turn each ring on or off and change the order.
  - Set the label (up to 16 characters) and the colour (default, or any custom colour, adjusted for contrast).
  - Choose the value source and the second-line source (default, hidden, or any sensor).
  - Set the ring range (auto or custom min-max), the decimals and the reactive colours.
- **Fan rings:**
  - Pick any set of fans; the ring shows the fastest.
  - The ring shows speed against the highest seen, duty %, or a number only.
  - "Full at" can be auto or a custom RPM.
  - GPU fans in zero-RPM mode show "idle stop".
- **Sensor rings** from any LibreHardwareMonitor sensor (temperature, load, clock, power, voltage, current, fan,
  duty, data, throughput...), with an icon or the number inside the ring by sensor type.
- Network full speed: Auto (link speed), presets from 100 Mbit/s to 10 Gbit/s, or a custom value in MB/s or Mbit/s.
- Temperature unit °C / °F, applied to the taskbar, main window, tooltips and popups.
- **Export settings**, **Import settings** (the previous file is kept as `config.ini.bak`) and **Reset all**.
- Every change shows on the taskbar at once. Cancel undoes the page's changes.
- New `config.ini` keys: `[rings]` (the ring list), `[general] temperature_unit`, and `[task_bar] taskbar_style`,
  `net_ring_full_scale` and `click_details`.
- Configurations without `[rings]` draw exactly the same layout as before. The list is only written when you change
  something on the page.

### Details popups

- Click a group in the Tiles, Rings or Capsule style to open a Windows 11 style popup. It has an acrylic backdrop,
  rounded corners, follows the dark or light theme, and is scaled per monitor DPI.
- What each popup shows:
  - **CPU:** 60 s graph, usage, temperature and clock, per-thread loads, package power, cores and threads, top
    processes, today's peak, and a Task Manager link.
  - **GPU:** usage, temperature and hot spot, power, video memory, core and memory clocks, fan speed.
  - **RAM:** used, committed and cached memory, module type, speed and count, module temperatures, top processes.
  - **Mainboard:** board and SuperIO chip, temperatures, fans and key voltages.
  - **Network:** upload and download graphs, today's totals, the monitored adapter with its IPv4 address and link
    speed, the other adapters, and a Network settings link.
  - **Fan and sensor rings:** a graph, current, lowest and highest values, every fan by chip.
- A missing reading is left out, or explained (for example "needs CheckIT to run as administrator (PawnIO
  driver)"), never shown as zero.
- The popup opens at its final size, so its layout does not shift. Clicking the same group again closes it. It also
  closes with Esc, a click elsewhere, or when the taskbar moves.
- Screen readers can read the popup, and its footer link can be reached with Tab.
- Option **Show details on click** (`[task_bar] click_details`).

### Sensors and hardware

- LibreHardwareMonitor updated from 0.9.4 to **0.9.6**, using the **PawnIO** driver instead of WinRing0. The library
  and its dependencies are vendored in `third_party/lhm-0.9.6`, and loaded with an assembly resolver, so a version
  skew between dependencies no longer stops loading.
- CheckIT tells you when PawnIO is missing or cannot be opened (not elevated). GPU and disk sensors keep working.
- Sensor watch: only the sensors the rings show are read, and only their hardware groups are polled. Missing sensors
  are looked for again every 10 s. The full sensor catalog is built only while the settings page or a sensor popup
  is open.
- CPU temperature:
  - Null and NaN sensors and "Distance to TjMax" readings are ignored.
  - "Average" is the mean of the per-core / CCD sensors.
  - The preferred sensor is used when the saved one does not exist.
- Hardware temperatures are chosen by sensor name: GPU core, mainboard via SuperIO or embedded controller.
- GPU usage matches Task Manager (the busiest D3D engine), with the driver's core load as a fallback.
- Memory module (DIMM) temperatures through the SPD hub.
- Performance counter values are checked for validity. Disk usage is looked up by disk name. CPU frequency works
  with more than 64 logical processors. CPU usage is rounded instead of truncated.

### Network and traffic

- Network sampling uses `GetIfTable2` with 64-bit counters. Each interface is identified by its LUID, with
  per-interface deltas, and timing comes from `QueryPerformanceCounter`. Counter wraps and adapter changes no
  longer produce spikes.
- "Select all" sums each physical interface once, without filter, tunnel or loopback duplicates.
- The adapter list comes from `GetAdaptersAddresses`, so IPv6-only adapters and IPv6 addresses are shown.
- Link speed of the monitored adapter, used by the network ring.
- Bit units use base 1000 (1 Gb/s = 10^9 bit/s).
- Traffic history:
  - Saving no longer drops yesterday's record after midnight.
  - The day change compares year, month and day.
  - The history is saved more often and with less disk writing.

### Windows 11, display and themes

- Per-Monitor V2 DPI awareness, long-path awareness and the supported-OS declarations in a new manifest. Dialogs,
  tooltips and the taskbar window rescale when the DPI changes.
- Dark mode for dialogs and controls, high-contrast support (`follow_high_contrast`), and Windows 11 dialog fonts
  per language.
- Windows 11 widgets detection uses the package API. Secondary taskbars are matched to their monitors.
- Direct2D rendering is on by default on Windows 10 and 11.
- Two procedural skins for the main window: **Aurora** (dark) and **Daylight** (light). New configurations switch
  between them with the Windows colour mode.
- The Windows SDK is pinned to 10.0.26100.0 (`Directory.Build.props`). TinyXML-2 updated to 11.0.0.

### Accessibility

- UI Automation provider for the taskbar window and the main window. Every item is a named element with its value
  and bounds. Fan and sensor rings are included, and name changes are announced (throttled).
- Context menus open from the keyboard (Shift+F10 or the Menu key).
- The tray icon supports keyboard selection (NOTIFYICON_VERSION_4).
- Tab and Shift+Tab move between tab strips and pages.
- Radio groups, tab stops and reading order were fixed in the dialogs.
- Colour swatches and links can be reached with the keyboard.
- List boxes expose their check state.
- The settings page names every control for screen readers.

### Performance

- The Direct2D taskbar window repaints once per monitor tick, instead of about ten times a second. UI-thread CPU
  use dropped by about 80 %.
- The monitor thread waits on an event instead of polling.
- First taskbar pixels appear after about 0.7 s instead of 1.3 s, because the first sample is taken early and
  without the sensor library.
- The process list, sensor snapshot and adapter details are collected only while a popup that needs them is open.

### Fixes in this release pass

- Ring values: a monitor tick that raced with a change in Rings & Layout could write one ring's reading, today's
  peak and highest-seen value into another ring. Such a tick is now skipped.
- `window_offset_left` was clamped into `window_offset_top`, an upstream bug. A hand-edited offset below -800 moved
  the taskbar window off screen.
- Fan and sensor rings are now exposed to UI Automation. Before, screen readers could not see them.
- The "Type" row of the sensor popup now uses the language file instead of English.

### Developer tools

- `CheckIT.exe --render-test <folder> [--config <ini>]` draws every taskbar style and popup from sample data in
  several themes, DPIs and data sets, into PNG files with a contact sheet. It writes no settings and opens no
  windows, and its runs are deterministic.
- `.gitignore` covers the build output and local run files.
- The CI workflow builds the lite configuration.

### Known limitations

- Fan and sensor rings are drawn only by the Tiles, Rings and Capsule styles, not by Classic.
- Mainboard fans, CPU and mainboard temperatures, and module temperatures need PawnIO and administrator rights.
- In the lite build, Rings and Tiles often exceed the width allowance with a typical item set, so the lite build
  falls back to Classic.
- The new CheckIT texts are translated into English and Simplified Chinese only. Other languages show them in
  English.
- The fixed ring labels ("CPU", "GPU", "RAM", "MB", "NET", "FAN", and sensor tags such as "PWR") are not
  translated. They can be renamed in Rings & Layout.
- LibreHardwareMonitor's NVIDIA update takes most of CheckIT's CPU time, mainly two PCIe throughput queries per
  tick.
