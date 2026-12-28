# CheckIT user guide

This guide explains what CheckIT shows and every setting that changes it. For the raw `config.ini` keys, see the
[settings reference](SETTINGS_REFERENCE.md).

- [The taskbar window](#the-taskbar-window)
- [Taskbar styles](#taskbar-styles)
- [Details popups](#details-popups)
- [Rings & Layout](#rings--layout)
  - [The ring list](#the-ring-list)
  - [Built-in rings and sensor rings](#built-in-rings-and-sensor-rings)
  - [Fan rings](#fan-rings)
  - [The network ring](#the-network-ring)
  - [General: temperature unit, export, import, reset](#general-temperature-unit-export-import-reset)
- [The right-click menu](#the-right-click-menu)
- [Usage history and importing it](#usage-history-and-importing-it)
- [Logging readings to CSV files](#logging-readings-to-csv-files)
- [Other options](#other-options)
- [Hardware monitoring, PawnIO and administrator rights](#hardware-monitoring-pawnio-and-administrator-rights)
- [The lite build: no administrator rights](#the-lite-build-no-administrator-rights)
- [Settings files](#settings-files)
- [Troubleshooting](#troubleshooting)

## The taskbar window

CheckIT puts a small window into the Windows taskbar, next to the notification area. It also has:

- a floating main window (with skins), which can be hidden;
- a notification area (tray) icon.

How to reach the menus and settings:

- **Right-click** the taskbar window or the tray icon to open the menu.
- You can also focus the window and press **Shift+F10** or the **Menu** key to open the menu.
- From the menu you can switch the **Taskbar Style**, choose which items are shown (**Display Settings**), and
  open **Options**.
- **Left-click** a device group in the Tiles, Rings or Capsule style to open its [details popup](#details-popups).
- **Double-click** runs the double-click action set in Settings; by default it opens Connection details. Its
  **Look up** rows ask api.ipify.org (IPv4) and api6.ipify.org (IPv6) for your public address over HTTPS, only when you
  select them.
- **Hover** to show a tooltip with every reading.

The items the taskbar window can show:

| Item | Device group | Source |
| --- | --- | --- |
| Upload, Download, Total speed | Network | Windows network counters of the selected adapter, or all adapters |
| CPU usage | CPU | Windows (CPU time or performance counter) |
| CPU temperature | CPU | LibreHardwareMonitor (full build) |
| CPU frequency | CPU | Windows power information, or LibreHardwareMonitor |
| Memory usage | RAM | Windows |
| GPU usage | GPU | Windows GPU engine counters, or LibreHardwareMonitor |
| GPU temperature | GPU | LibreHardwareMonitor (full build) |
| Main board temperature | Mainboard | LibreHardwareMonitor (full build) |
| Hard disk usage, Hard disk temperature | Disk | Windows performance counters / LibreHardwareMonitor |
| Today's traffic | Today | CheckIT's own traffic history |

In the full build, a memory module (DIMM) temperature is shown as the second line of the RAM group when the modules
report one.

## Taskbar styles

Choose a style with right-click > **Taskbar Style**, or in **Options > Taskbar Window Settings > Style**.

| Style | Look |
| --- | --- |
| **Rings** | One column per device. A ring gauge with the value inside, then the label and the second value (usually the temperature). The network column is one ring with an outer arc for upload and an inner arc for download, and the two speeds next to it. The mainboard ring is a thermometer. |
| **Tiles** | One rounded tile per device, with a ring gauge and the values. The network tile has a small speed graph. |
| **Capsule** | One rounded pill holding every device, each with a small vector icon, separated by thin dividers. No rings. |
| **Classic** | A grid of labels and values, with optional usage bars and graphs. |

How the modern styles look and fit:

- **Grouping.** Tiles, Rings and Capsule group the shown items by device. The order of the groups comes from
  [Rings & Layout](#rings--layout).
- **Fonts.** They use the taskbar font from Options, which is Segoe UI Variable by default.
- **Theme.** They follow the light or dark taskbar theme.
- **Width rule.** A modern style may be up to 10 % wider than the Classic layout of the same items (25 % in the
  lite build, whose Classic layout is narrower). If it is wider, CheckIT first tightens the spacing, in up to four
  steps. If it still does not fit, the taskbar window uses Classic and writes a line to `error.log`.
- **Fan and sensor rings and the width rule.** These rings have no Classic counterpart, so their own width is added
  to the allowance. Adding one never pushes the other groups back to Classic.
- **Requirements.** The modern styles need Direct2D rendering (**Options > Taskbar Window Settings**, on by
  default) and a horizontal taskbar. Otherwise Classic is used.

Colours:

| Group | Default colour |
| --- | --- |
| CPU | Red |
| GPU | Green |
| RAM | Blue |
| Mainboard | Violet |
| Upload | Gold |
| Download | Orange-red |
| Fan rings | Cyan |
| Sensor rings | Sky blue |

- Every group's colour can be changed in Rings & Layout.
- On a light taskbar, a darker variant of each colour is used.
- **Reactive colours** (on by default) colour usage numbers from mint through yellow and orange to red as the load
  rises. Temperatures go from teal through green, yellow and orange to red.
- A custom colour is lightened or darkened until it stands out from the taskbar enough to read, at contrast ratio
  4.5:1 for text and 3:1 for rings.

## Details popups

Turn **Options > Taskbar Window Settings > Show details on click** on or off. It is on by default.

When it is on, clicking a group in the Tiles, Rings or Capsule style opens a popup above it.

The popup is about 600 pixels wide (narrower on a small screen, where it shows one column) and at most 70 % of the
screen high; a taller page scrolls with the mouse wheel, the keyboard or the scroll bar at its right edge. Tabs
across the top switch pages, and each group remembers its last tab:

| Group | Tabs and what they show |
| --- | --- |
| CPU | **Overview**: usage graph (60 s, with min / avg / max), usage, temperature, clock and package power, the load of every logical processor, processor details (cores, clocks, caches, socket, identifier), power and system counts (processes, threads, handles, up time). **Threads**: one card per core with its clock, temperature and the load of each of its threads, grouped by CCD or cluster; every temperature, clock, power and voltage sensor. **Processes**: the top 10 processes by CPU with PID, CPU, memory and threads. A link opens Task Manager. |
| GPU | **Overview**: usage graph, usage, temperature, power, video memory, memory, clocks, thermals and fan, PCI Express link and driver. **Engines**: the load of every engine (3D, copy, video decode and encode...) and every temperature, clock, power and fan sensor. A link opens the Windows graphics settings. |
| RAM | **Overview**: usage graph, in use, available, committed and cached, a composition bar (in use, modified, standby, free), page file and hardware. **Modules**: one card per memory module (slot, manufacturer, part number, type, speed, voltage, temperature). **Processes**: the top 10 processes by memory with PID, memory, commit and threads. A link opens Task Manager. |
| Mainboard | **Overview**: temperature graph (from the moment the popup opened), temperature, fastest fan, CPU core voltage, hottest sensor, board and BIOS. **Sensors**: every temperature and fan the chip reports. **Voltages**: the key voltages as tiles and every voltage channel. **Drives**: every drive with its temperature, health and activity. **Bluetooth**: the radio switch; paired devices (connect, disconnect, choose the sound output, remove) and adding a new one; each device's battery history (6 h, 24 h, 7 d) with the drain rate and time left; adapter details. A phone reports its battery only in 20 % steps, shown as "~80%". |
| Network (also Today's traffic) | **Live**: upload and download graphs and speeds, today's and this session's traffic, today's peaks and the connection. **Usage**: upload, download and total for today, yesterday, this and last week, this and last month, this and last year and all time; a chart of the last 30 days, 12 weeks or 12 months (point at a bar for its numbers); records. The link opens the full traffic history. **Adapters**: everything about the monitored adapter (MAC, every IPv4 and IPv6 address, gateway, DNS, DHCP, MTU, Wi-Fi network, signal, band and channel) and a card for each other connected adapter. A link opens Windows network settings. **Wi-Fi**: the radio switch, the connection (signal, band, channel, standard, security, link speed, channel use), its signal over the last 10 minutes, nearby networks with a channel chart, and saved networks (connect, forget). Network names need Windows Location to be on. **Devices**: the devices on your network with their maker and when they were last seen; **Scan network** pings every address of the subnet once to find quiet ones; the Mobile hotspot. |
| Fan ring | Speed graph; speed, duty and the highest speed seen; every fan the sensors report, grouped by chip, with its speed and duty ("Stopped", plus "(zero-RPM mode)" when the fan stops by design); today's peak. |
| Sensor ring | Value graph; the current, lowest and highest value (the highest is never shown below today's peak); the sensor's name, hardware and type; today's peak. |

The disk group opens the Disks popup: every drive with its model, type, size, temperature, health, read and write speed and the free space of each volume.

The Bluetooth, Wi-Fi and Devices tabs can each be turned off in **Settings > Network & usage > Wireless & devices**; a tab that is off is hidden and nothing is read for it. Wi-Fi and Devices are read only from the first time their tab shows.

Copying:

- Point at any value: a copy icon appears. Click it (or the row) to copy the value; "Copied" confirms (on a tile it
  replaces the caption for a moment, so the value and its unit stay visible).
- Right-click a value for **Copy value**, **Copy row** (name and value) or **Copy report**.
- **Copy report** in the footer copies every reading of the device as plain text, with the time.

Closing and navigating:

- The popup closes when you click anywhere else, press **Esc**, or click the same group again.
- The pin button at the top right keeps it open while you work elsewhere; **Esc** or a click on the group still closes it.
- It also closes when the taskbar moves.
- Keyboard: **Tab** / **Shift+Tab** move between values, tabs and buttons; **Up** / **Down** move between values;
  **Left** / **Right** or **Ctrl+Tab** switch tabs; **Enter** or **Ctrl+C** copies the focused value; the **menu key**
  or **Shift+F10** opens the copy menu; **Page Up** / **Page Down** scroll.
- The popup can be read by screen readers: the focused value, the tabs and the buttons are announced.

Data and missing readings:

- Collection costs nothing when no popup is open. The process list, the full sensor snapshot and the adapter details
  are only collected while a popup that needs them is open.
- A reading that is not available on your PC is left out, never shown as zero.
- When a reading is missing because of the build or because CheckIT runs without administrator rights, the popup
  says so. For example: "Temperature and power need CheckIT to run as administrator (PawnIO driver)".

Peaks are kept in memory. They reset at midnight and when CheckIT restarts.

## Rings & Layout

**Options > Rings & Layout** controls the groups of the Tiles, Rings and Capsule styles. Every change is shown on the
taskbar at once as a live preview:

- **OK** or **Apply** keeps the changes.
- **Cancel** undoes everything changed on this page since it was opened, or since the last Apply.

Until you change something on this page, the groups follow the order of the taskbar items (**Display Settings >
Item order**), exactly as earlier versions did. Your first change saves the ring list into `config.ini`. From then
on, the ring list decides the order.

### The ring list

Each row is one ring. A row shows:

- a check box (shown or not);
- a colour swatch;
- its name;
- its current value;
- what its second line shows.

Buttons:

- **Move up / Move down** change the order. The keyboard shortcuts are Alt+U and Alt+D.
- **Add ring...** adds a [fan ring](#fan-rings) or a [sensor ring](#built-in-rings-and-sensor-rings). Sensors are
  listed in submenus by type, each with its current value.
- **Remove** deletes an added ring. Built-in rings can only be turned off.
- **Reset** sets the selected ring back to its defaults. A fan or sensor ring keeps the sensors it reads.

Ticking a built-in ring whose items are all hidden turns on its main item, so the ring shows. For the network ring,
that is upload and download.

**Selected ring** below the list edits the selected ring:

- **Label:** up to 16 characters. Leave it empty for the default ("CPU", "GPU", "RAM", "MB", "NET", "FAN", or a
  short tag of a sensor's type such as "PWR", "CLK" or "TEMP").
- **Color:** the swatch shows the current colour.
  - Tick **Custom color**, or click the swatch, to pick your own colour.
  - Untick **Custom color** to go back to the default colour.

### Built-in rings and sensor rings

For CPU, GPU, RAM, mainboard and disk rings, and for added sensor rings:

- **Show:** filters the sensor lists below by type (temperature, load, clock, power, voltage, current, fan, duty,
  data...).
- **Value:** what the ring and its main number show.
  - **Default** is the built-in reading, such as CPU usage.
  - Any sensor from the list replaces it. A sensor that is missing right now is listed as "(not available)".
- **Second line:** the smaller value under the label.
  - **Default** is the built-in second value, usually the temperature.
  - **Hidden** removes it.
  - A sensor shows that sensor instead.
- **Ring range:** how a sensor value maps onto the ring.
  - **Auto** uses 0-100 for percentages and temperatures, and 0 to the highest value seen for everything else.
  - **Custom** maps the range from *min* to *max* you enter.
- **Decimals:** **Default** (depends on the value type) or 0 to 3.
- **Reactive colors:** colours the number and ring by its value (usage and temperature scales). Turn it off to
  always use the ring's colour.

Range and decimals apply when the value comes from a sensor. Built-in readings keep their usual format, which is set
in Options > Taskbar Window Settings.

A **sensor ring** reads exactly one sensor. It is drawn only in the Tiles, Rings and Capsule styles, and only in the
full build. Its icon or number inside the ring depends on the sensor type:

- thermometer: temperatures;
- fan: fan speeds;
- bolt: power, voltage and current;
- chip: clocks;
- the number itself: loads and percentages.

### Fan rings

Add one with **Add ring... > Fan ring**. A fan ring shows the fastest of the fans you choose.

- **Fan list:** every fan the sensors report, with its chip and live speed. Tick the fans the ring should read.
  - With nothing ticked, the ring reads every fan.
  - Fans with only a duty (control) sensor are listed too.
- **Ring shows:**
  - **Speed vs max:** the ring is the speed against the highest speed seen, or against the **Full at** value.
  - **Duty %:** the ring is the fan's control duty.
  - **No ring:** a number only.
- **Full at:** the speed a full ring stands for.
  - **Auto** is the highest speed seen. It is remembered in `config.ini`.
  - **Custom** is a value in RPM.

States the ring and popup show:

- A GPU fan at 0 RPM while the GPU is cool (below 60 °C) is in zero-RPM mode: the ring shows **idle stop**, the
  popup **Stopped (zero-RPM mode)**.
- Any other fan at 0 RPM shows **Stopped**.

Where fans come from:

- Mainboard fans (SuperIO or embedded controller) need PawnIO and administrator rights.
- GPU fans work without them.
- Laptops show fan speeds only when the laptop shares them with Windows.
- When no fan is found, the page says "No fan sensors found".

### The network ring

The network ring shows upload (outer arc) and download (inner arc) as a share of a **Full speed**:

- **Auto (link speed):** the link speed of the monitored adapter, for example 1 Gbit/s for a gigabit port. When it is
  unknown, 1 Gbit/s is used. The page shows the current link speed.
- **Presets:** 100 Mbit/s, 1 Gbit/s, 2.5 Gbit/s, 5 Gbit/s and 10 Gbit/s.
- **Custom:** any value, in **MB/s** (1024 x 1024 bytes per second, as the taskbar shows speeds) or **Mbit/s**.

The fill is linear: half the full speed fills half the ring.

The speed numbers use the units set in **Options > Taskbar Window Settings**:

- **Netspeed unit**, and **B (Byte)** or **b (bit)**.
- **Short mode** and **Don't show speed unit**.

In the Rings style, numbers below 100 have two decimals ("1.56 MB/s"); larger numbers have one ("377.3 KB/s").

### General: temperature unit, export, import, reset

- **Temperature unit:** °C or °F.
  - It applies everywhere: taskbar, main window, tooltips and popups.
  - Colour scales and the temperature ring range still work in °C.
- **Export settings...** saves every CheckIT setting (the whole `config.ini`, including the rings) to a file you
  choose.
- **Import settings...** replaces all settings with the ones in a file exported before, or with a `config.ini` from
  another copy of CheckIT or the monitor it is based on.
  - The current file is kept as `config.ini.bak`.
  - The Options dialog then closes.
  - Some settings (fonts, skins, the main window) take effect after CheckIT restarts.
- **Reset all...** puts every ring, the temperature unit and the network full speed back to their defaults. The ring
  list then follows the item order again.

## The right-click menu

Right-click the taskbar window, the floating window or the notification area icon. The menu is drawn in the Windows 11
style, with icons and live values ([settings reference](SETTINGS_REFERENCE.md#menu-the-right-click-menus-checkit)):

- The header shows CheckIT's version and the current readings.
- **Details** opens the details popup of a device. Each item shows its live value.
- **Network usage...** opens the full traffic history.
- **Copy**:
  - **IPv4 address**, **IPv6 address**, **MAC address**: copies that value of the monitored adapter. The value is
    shown next to the item. An item is greyed out when the adapter has no such value.
  - **Today's usage**: today's download, upload and total.
  - **All readings as text**: the report of every device.
  - **Include network identifiers in reports**: a check item, off by default and not saved. While it is off, reports
    show "(hidden...)" in place of the MAC address, the global IPv6 addresses, the Wi-Fi network name (SSID and
    profile) and the access point (BSSID), so a report can be pasted in a public forum. Copying one value
    (for example **Copy > MAC address**) always copies it.
- **Connection**: **Automatic** (the adapter it picked is shown next to it), **All connections**, or one adapter.
- **Taskbar style**, **Floating window**, **Show taskbar widget**.
- **Logging**: start or stop the CSV log, open its folder, or open its settings.
- **Tools**: Task Manager, plugins, announce readings, and **Import usage history...**.
- **Settings...**, **Help** (the local user guide and About) and **Exit**.

Access keys are underlined while you use the keyboard; every item at the same level has its own key.

## Usage history and importing it

CheckIT keeps the traffic of every day in `history_traffic.dat`. The **Usage** tab of the network
popup sums it for today, yesterday, this and last week, this and last month, this and last year and all time, with a
chart of the last 30 days, 12 weeks or 12 months. Download is listed before upload everywhere.

Switching from TrafficMonitor, the monitor CheckIT is based on, keeps your history: CheckIT reads its
`history_traffic.dat`.

- **On the first start**, if CheckIT finds such a file on this PC (in that program's settings folder under
  `%AppData%`, next to it while it runs, or in the folder of its autostart entry), it asks once whether to import it.
  Only local files are read; nothing is downloaded.
- Later: **Settings > Network & usage > Import usage history...**, or right-click > **Tools > Import usage
  history...**, and pick the file.
- The import merges per day and keeps the larger download and the larger upload value, so importing the same file
  twice changes nothing. A message shows how many days were read, added and updated. **Settings > Network & usage**
  shows the date and result of the last import.
- Old records may have only a total, without an upload / download split. Such totals are marked
  with `*` in the Usage table, and the footer explains the mark.

## Logging readings to CSV files

**Settings > Logging** writes the readings to one CSV file per day (`CheckIT-YYYY-MM-DD.csv`, UTF-8, comma
separated), so you can keep and chart them in a spreadsheet:

- **Write the readings to log files**: on or off. The menu's **Logging > Start logging** does the same.
- **Interval**: seconds between two lines (1 to 3600).
- **Keep logs for**: older files are deleted; 0 days keeps every file.
- **What to log**: one check box per column (speeds, today's traffic, CPU, GPU, memory, disk, board, fans). The time is
  always the first column. Check every box (or none) to log every reading, including readings added in later
  versions.
- **Log folder**: the folder, **Browse...**, **Open folder** and **Use default** (`logs` next to `config.ini`). The
  page shows today's file and its size.

Logging costs nothing while it is off. The settings are stored in `[logging]`.

## Other options

The settings window has a search box and these pages. General, Taskbar and Floating window use Windows 11 setting
rows: a title and a short description on the left, the control on the right. Options most people never change are
under **Show advanced settings** at the bottom of the page.

- **General**: language and start with Windows (with **Repair**), the notification area icon, where settings are
  stored (app data or the program folder, with **Open folder**), alerts (today's traffic, memory, CPU, GPU, disk
  and board temperatures) and hardware monitoring (which devices are read, the CPU temperature sensor, the
  monitored disk). Advanced: the monitoring interval, the CPU usage method and the start-up method.
- **Taskbar**: style (if the chosen style cannot fit, the page says that Classic is shown and why), text and colours,
  items and text, units and numbers, position and clicks, usage graph. Advanced: the renderer, colour emoji and the
  data width.
- **Rings & layout**: see [Rings & Layout](#rings--layout).
- **Floating window**: text and colours, items and text, units, window behaviour; the procedural skins **Aurora**
  (dark) and **Daylight** (light) follow the Windows colour mode on a new configuration.
- **Network & usage**: which connections are monitored, the usage history and its import, and the
  network ring's full scale.
- **Logging**: see [Logging readings to CSV files](#logging-readings-to-csv-files).
- **Plugins** and **About**.

The [settings reference](SETTINGS_REFERENCE.md) lists every key these pages write.

## Skins

The floating window is drawn by a skin. Pick one under **Settings > Floating window** (right-click menu: **Change
skin...**): the gallery shows every skin with your current readings. **Aurora** (dark) and **Daylight** (light) are
CheckIT's own and the only skins it ships. Skins you add to the `skins` folder show under **More skins**. A
`config.ini` that names a skin which is no longer there (such as the bitmap skins earlier versions shipped) switches
to Aurora or Daylight on start, matching the Windows colour mode.

Each skin is a folder in `skins` next to `CheckIT.exe`:

- `skin.xml` (or the older `skin.ini`): author, font, text colours, the label of each item, and two layouts,
  `layout_s` (the small window) and `layout_l` (with **Show more info**), giving each item's position, width and
  alignment. CheckIT skins can draw a card, ring gauges and sparklines instead of an image (`<card>`, `<gauge>`,
  `<sparkline>`, `<text_style>`); see `skins\Aurora\skin.xml`.
- `background.png` / `background_l.png` (with transparency) or `background.bmp` / `background_l.bmp`, optionally
  `background@2x.png` / `background_l@2x.png` for 150 % scaling and above.

Copy a skin folder, rename it and edit it; it appears in the gallery the next time the settings window opens.

## Plug-ins

Plug-ins are DLLs in the `plugins` folder next to `CheckIT.exe`. They add items to the taskbar window and the floating
window. Manage them under **Settings > Plugins**: turn a plug-in off, see its details and open its own options.
Plug-ins written for the original program's plug-in interface load in CheckIT unchanged. The interface is
`include\PluginInterface.h` in the source; `PluginDemo` is a complete example plug-in.

## Hardware monitoring, PawnIO and administrator rights

The full build reads hardware sensors with LibreHardwareMonitor. It reads only the device groups turned on under
**General Settings > Hardware Monitoring**. Fan and sensor rings also need at least one of them on; otherwise the
settings page says "Turn on hardware monitoring in the options to read sensors".

What needs the [PawnIO](https://pawnio.eu) driver and administrator rights:

- CPU temperature and package power.
- Mainboard temperatures, fans and voltages.
- Memory module temperatures.

Install PawnIO yourself (CheckIT does not install drivers), then run CheckIT as administrator. The full build asks
for administrator rights when it starts. The "Task schedule" auto-run mode starts it elevated without a prompt.

When PawnIO is missing or cannot be opened:

- CheckIT shows a notice at start-up.
- The popups say which readings are missing and why.
- GPU and disk sensors keep working.

Switching the temperature readings off does not remove the administrator prompt: the full build always asks for
it. To run without it, use the lite build.

## The lite build: no administrator rights

`CheckIT-<version>-lite-portable-x64.zip` on the [releases page](https://github.com/chiefhamim/CheckIT/releases/latest) is CheckIT
without the hardware-sensor library. It runs as a normal user: Windows never asks for administrator rights.

- It shows network speed and traffic history, CPU and memory use, GPU and disk use, and the details popups for
  them.
- It has no temperatures, fan speeds, voltages or power readings, and it does not use PawnIO. The popups say
  "Sensor details need the full version of CheckIT" where those readings would be.
- It has no Settings app. Right-click > **Settings...** opens CheckIT's built-in settings window instead.
- It is portable: unzip it anywhere you can write to (not Program Files) and run `CheckIT.exe`. Settings and
  history stay in that folder.
- All ten taskbar styles show network, CPU, GPU and memory. Lite's Classic layout is narrower without the
  temperature columns, so lite lets a style be up to 25 % wider than Classic instead of 10 %. (In 1.0.5 the
  allowance was 10 %, and Rings, Capsule, Bars and Meter folded one reading into a "+1" chip.)
- **Settings > Logging** offers only the columns lite can read: speeds, traffic, CPU use and clock, GPU use,
  memory and disk use. There are no temperature or fan columns.

The right-click menu's header says "CheckIT Lite", and so does About.

## Settings files

| File | Where | What |
| --- | --- | --- |
| `config.ini` | Next to the exe (portable mode) or `%AppData%\CheckIT` | Every setting |
| `global_cfg.ini` | Next to the exe | `portable_mode`: where `config.ini` lives |
| `history_traffic.dat` | Same folder as `config.ini` | Daily traffic history |
| `error.log`, `debug.log` | Same folder as `config.ini` | Width-rule fallbacks and errors; debug output when `debug_log` is on |
| `config.ini.bak` | Same folder as `config.ini` | The settings before the last import |

On the first run, if `%AppData%\CheckIT` has no `config.ini` and the settings folder of the monitor CheckIT is based on
exists under `%AppData%`, CheckIT copies `config.ini` and `history_traffic.dat` from there once. A `migration.ini` marker records that it did. A portable
CheckIT does not do this.

## Troubleshooting

- **The taskbar shows the Classic layout although Rings is selected.** The modern layout did not fit the width
  allowance, Direct2D is off, or the taskbar is vertical. `error.log` names the reason and the widths. To make
  room:
  - hide an item;
  - shorten a label;
  - choose Capsule.
- **Temperatures show "--".** Hardware monitoring is off for that device, the reading needs PawnIO and
  administrator rights, or the lite build is running.
- **A fan or sensor ring shows "--".** Its sensor is not available right now, for example after a hardware change.
  The settings page marks it "(not available)". CheckIT looks for missing sensors again every 10 seconds.
- **The taskbar styles and Desktop / Laptop mode.** Switch between **Desktop** (all configured items) and **Laptop** mode from right-click › **Taskbar mode** or **Settings › Taskbar › Taskbar mode**. In Laptop mode you choose any subset of the 5 core readings (`CPU`, `GPU`, `Memory`, `Mainboard`, `Network speed`) to keep compact taskbar space, and clicking *any* visible reading opens the details flyout with a 5-device switcher bar across the top (`Ctrl+1..5` or click/drag) so all 5 devices stay one click away.
- **The popup does not open.** Check **Open the details when I click a reading**. The Classic style opens popups only in Laptop mode.
- **Settings opens the Classic Win32 dialog instead of Windows 11 Settings.** Install the **.NET 8.0 Desktop Runtime (x64)** so `Settings\CheckIT.Settings.exe` can launch.
