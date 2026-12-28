# CheckIT settings reference

CheckIT keeps its settings in `config.ini`. In portable mode the file is next to `CheckIT.exe`; otherwise it is in
`%AppData%\CheckIT`. The [user guide](USER_GUIDE.md) explains what each option does in the Options dialog. This page
lists every key, its type and its default.

General rules:

- **Encoding.** The file is UTF-8 text.
- **Comments.** A line that starts with `;` or `#` is a comment.
- **Value types:**
  - **bool** is `true` / `false`.
  - **int** is a decimal number.
  - **colour** is a `COLORREF` integer (`0x00BBGGRR`, written in decimal), except in `[rings]`, which uses
    `#RRGGBB`.
  - **string** values may be written in double quotes. CheckIT quotes strings that have leading or trailing spaces.
- **Missing keys.** A missing key takes its default. CheckIT rewrites the whole file when it saves.
- **When to edit by hand.** Edit the file only while CheckIT is not running. Otherwise CheckIT writes its own
  settings over your changes when it next saves.
- **"New config"** below means a `config.ini` that has no `[task_bar] task_bar_back_color` key yet, for example on
  a first run. A few defaults differ for new configs, so that existing TrafficMonitor settings keep their old look.

Display items (used by `tbar_display_item` and `item_order`):

| Number | Item | Bit value |
| --- | --- | --- |
| 0 | Upload | 1 |
| 1 | Download | 2 |
| 2 | CPU usage | 4 |
| 3 | Memory usage | 8 |
| 4 | GPU usage | 16 |
| 5 | CPU temperature | 32 |
| 6 | GPU temperature | 64 |
| 7 | Hard disk temperature | 128 |
| 8 | Main board temperature | 256 |
| 9 | Hard disk usage | 512 |
| 10 | Total speed | 1024 |
| 11 | CPU frequency | 2048 |
| 12 | Today's traffic | 4096 |

## global_cfg.ini (next to the exe)

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `[config] portable_mode` | bool | `true` when `%AppData%\CheckIT\config.ini` does not exist, else `false` | Keep `config.ini` and the history next to the exe. Forced to `false` when the exe folder is not writable or is inside `%TEMP%`. |

## [rings]: the ring model (CheckIT)

When this section is missing, or has no `count`, the modern styles derive their groups from `item_order` and
`tbar_display_item`. That is the layout earlier versions drew. The first change in **Options > Rings & Layout**
writes the section. `K` below is the group number, starting at 0. Groups are drawn in this order.

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `version` | int | `1` | Format version of this section. |
| `count` | int | (absent) | Number of groups (at most 64 are read). Absent: no ring list, derived layout. |
| `gK_kind` | string | | `cpu`, `gpu`, `ram`, `board`, `net`, `disk`, `today`, `fan` or `sensor`. A group with an unknown kind is skipped. |
| `gK_enabled` | bool | `true` | The group is shown. A built-in group also needs at least one of its items in `tbar_display_item`. |
| `gK_label` | string | `""` | Label text. Empty: the default (`CPU`, `GPU`, `RAM`, `MB`, `NET`, `DISK`, `FAN`, today's traffic label, or a sensor type tag such as `PWR`). |
| `gK_color` | string | `""` | `#RRGGBB`. Empty: the default colour of the kind (with its light-taskbar variant). A custom colour is adjusted for contrast when drawn. |
| `gK_source` | string | `""` | LibreHardwareMonitor sensor identifiers, separated by `\|`, for example `"/gpu-nvidia/0/power/0"`. Built-in group: empty = the built-in value, else the first identifier is the primary value. FAN: the fans to read (the fastest is shown); empty = every fan. SENSOR: exactly one sensor. |
| `gK_source2` | string | `""` | Second line of a built-in group: empty = built-in, `none` = hidden, else a sensor identifier. |
| `gK_range` | string | `auto` | `auto`, or `"min,max"` (numbers in the sensor's unit; temperatures in °C). Used when the value comes from a sensor. |
| `gK_decimals` | int | `-1` | `-1` = default of the value type, else 0-3. Used when the value comes from a sensor. |
| `gK_reactive` | bool | `true` | Colour numbers and rings by their value (usage and temperature scales). |
| `gK_fan_mode` | string | `speed` | FAN only: `speed` (against the highest seen, or the custom range), `duty` (control %), `none` (number only). |
| `gK_max_seen` | number | `0` | FAN and SENSOR: highest value seen, the full ring in `auto` range. Updated by CheckIT. |

The built-in groups `cpu`, `gpu`, `ram`, `board`, `net`, `disk` and `today` are always in the list; removing one
from the file only moves it to the end, after the listed groups. FAN and SENSOR groups are drawn only by the Tiles,
Rings and Capsule styles of the full build.

## [general]

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `language` | string | `""` | Language file name without `.ini` (for example `English`, `Simplified_Chinese`). Empty: the Windows display language. |
| `temperature_unit` | string | `C` | `C` or `F`. Applies to the taskbar, main window, tooltips and popups. CheckIT. |
| `check_update_when_start` | bool | `false` | Unused: CheckIT does not check for updates online. |
| `update_source` | int | `0` (`1` in Simplified Chinese) | Unused (upstream update server). |
| `show_all_interface` | bool | `false` | List every network interface in the connection list, not only the usual ones. |
| `cpu_usage_acquire_method` | int | `1` | `0` = CPU time (GetSystemTimes), `1` = performance counter. Older value `2` reads as `1`. |
| `monitor_time_span` | int | `1000` | Monitoring interval in ms, 200-30000. |
| `hard_disk_name` | string | `""` | Disk whose usage / temperature is shown. Empty: the first one. |
| `cpu_core_name` | string | `Core Average` | CPU temperature sensor to show. |
| `hardware_monitor_item` | int | `0` | LibreHardwareMonitor device groups (full build), bits: 1 CPU, 2 GPU, 4 hard disk, 8 mainboard (mainboard also turns on memory modules). |
| `connections_hide` | string list | (empty) | Connections hidden from the connection list. |

## [config]: main window and tray

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `transparency` | int | `80` (`100` for a new config) | Main window opacity, %. |
| `always_on_top` | bool | `true` | Main window stays on top. |
| `lock_window_pos` | bool | `false` | Main window cannot be moved. |
| `show_notify_icon` | bool | `true` | Show the tray icon. |
| `show_cpu_memory` | bool | `false` | Main window shows more items (CPU, memory...). |
| `mouse_penetrate` | bool | `false` | Clicks pass through the main window. |
| `show_task_bar_wnd` | bool | `false` | Show the taskbar window. |
| `hide_main_window` | bool | `false` | Hide the floating main window. |
| `position_x`, `position_y` | int | `-1` | Main window position (`-1`: default). |
| `alow_out_of_border` | bool | `false` | Main window may be moved partly off screen. |
| `skin_selected` | string | `Aurora` or `Daylight` for a new config (by Windows colour mode) | Main window skin folder name. |
| `notify_icon_selected` | int | `0` (`2` on Windows 7/8) | Tray icon. |
| `notify_icon_auto_adapt` | bool | `true` | Tray icon follows the Windows dark/light mode. |
| `swap_up_down` | bool | `false` | Show download before upload. |
| `hide_main_wnd_when_fullscreen` | bool | `true` | Hide the main window while a full-screen program runs. |
| `speed_short_mode` | bool | `false` | Shorter speed text (one decimal, no "B"). |
| `separate_value_unit_with_space` | bool | `true` | Space between value and unit. |
| `show_tool_tip` | bool | `true` | Mouse tooltip on the main window. |
| `memory_display` | int | `0` | `0` usage %, `1` memory used, `2` memory available. |
| `unit_byte` | bool | `true` | Speeds in bytes (`true`) or bits (`false`). |
| `speed_unit` | int | `0` | `0` automatic, `1` KB/s, `2` MB/s. |
| `hide_unit` | bool | `false` | Do not show the speed unit. |
| `hide_percent` | bool | `false` | Do not show the percent sign. |
| `double_click_action` | int | `0` | `0` connection details, `1` history traffic, `2` show more info, `3` options, `4` Task Manager, `5` a program, `6` change skin, `7` none. |
| `double_click_exe` | string | `<System32>\Taskmgr.exe` | Program for action `5`. |
| `plugin_disabled` | string | `""` | Disabled plugins. |

The main window's colours, font and display text are stored per skin, in the skin folder.

## [skins]

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `skin_auto_adapt` | bool | `false` (`true` for a new config) | Switch the skin with the Windows colour mode. |
| `skin_name_dark_mode` | string | `Aurora` | Skin in dark mode. |
| `skin_name_light_mode` | string | `Daylight` | Skin in light mode. |

## [connection]

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `auto_select` | bool | `true` | Pick the active connection automatically. |
| `select_all` | bool | `false` | Sum all physical connections. |
| `connection_name` | string | `""` | The selected connection (when not automatic). |

## [notify_tip]

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `traffic_tip_enable` | bool | `false` | Notify when today's traffic reaches a value. |
| `traffic_tip_value` | int | `200` | That value. |
| `traffic_tip_unit` | int | `0` | `0` MB, `1` GB. |
| `memory_usage_tip_enable` | bool | `false` | Notify when memory usage reaches a value. |
| `memory_tip_value` | int | `80` | Percent. |
| `cpu_temperature_tip_enable`, `gpu_temperature_tip_enable`, `hdd_temperature_tip_enable`, `mainboard_temperature_tip_enable` | bool | `false` | Notify when the temperature reaches a value. |
| `cpu_temperature_tip_value`, `gpu_temperature_tip_value`, `hdd_temperature_tip_value`, `mainboard_temperature_tip_value` | int | `80` | °C. |

## [task_bar]: the taskbar window

### CheckIT keys

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `taskbar_style` | int | `0` (`2` for a new config) | `0` Classic, `1` Tiles, `2` Rings, `3` Capsule. Out-of-range values read as `0`. |
| `net_ring_full_scale` | int (64-bit) | `0` | Full speed of the network ring, bytes per second. `0` = the adapter's link speed (1 Gbit/s when unknown). Presets: 12500000 (100 Mbit/s), 125000000 (1 Gbit/s), 312500000 (2.5 Gbit/s), 625000000 (5 Gbit/s), 1250000000 (10 Gbit/s). |
| `click_details` | bool | `true` | A click on a device group opens its details popup. |
| `laptop_mode` | bool | `false` | `true` shows the compact `laptop_items` subset on the taskbar and adds the 5-device switcher bar to details popups. |
| `laptop_items` | int | `17` | Bitmask of the 5 core taskbar devices shown in Laptop mode (`1` CPU, `2` GPU, `4` RAM, `8` Mainboard, `16` Network speed; `17` = CPU + Network). |
| `rounded_usage_bar` | bool | `false` (`true` for a new config) | Classic: rounded usage bars. |
| `show_net_sparkline` | bool | `false` (`true` for a new config) | Classic: a network speed graph behind the speeds. |
| `follow_high_contrast` | bool | `true` | Use the system colours in a high-contrast theme. |

### Items, text and font

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `tbar_display_item` | int | `3` (upload and download) | Sum of the bit values of the shown items (table above). Temperature items are removed in the lite build and when their hardware monitoring is off. |
| `item_order` | string | (built-in order) | Display item numbers, and plugin item ids, separated by commas, for example `2,5,11,4,6,3,8,0,1,10,12,7,9`. Without a `[rings]` list it also orders the modern groups (by each device's first shown item). |
| `plugin_display_item` | string | `""` | Plugin items shown on the taskbar. |
| `font_name` | string | `Segoe UI Variable Text` when installed, else the language's default font | Taskbar font. |
| `font_size` | int | `9` | Points. |
| `font_style` | bool list | `false,false,false,false` | Bold, italic, underline, strikeout. |
| `up_string`, `down_string`, `cpu_string`, `memory_string`, `gpu_string`, `cpu_temp_string`, `gpu_temp_string`, `hdd_temp_string`, `main_board_temp_string`, `hdd_string`, `total_speed_string`, `cpu_freq_string`, `today_traffic_string` | string | language defaults | Label text of each item (Classic). |
| `[plugin_display_str_taskbar_window]` | section | | Label text of plugin items, by plugin item id. |

### Colours

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `task_bar_back_color` | colour | `0` (the Vivid preset of the current theme for a new config) | Background colour. |
| `transparent_color` | colour | `0` (Vivid preset for a new config) | Colour drawn transparent. Equal to the background: transparent background. |
| `status_bar_color` | colour | `0x5A5A5A` (Vivid preset for a new config) | Usage bar / graph colour. |
| `task_bar_text_color` | string | white (Vivid preset for a new config) | `label,value,` colour pairs, one per item. |
| `specify_each_item_color` | bool | `false` (`true` for a new config) | Each item has its own colours. |
| `auto_adapt_light_theme` | bool | `false` (`true` for a new config) | Switch colour presets with the Windows theme. |
| `dark_default_style` | int | `0` (`4`, Vivid dark, for a new config) | Preset used in dark mode (0-5). |
| `light_default_style` | int | `3` (`5`, Vivid light, for a new config) | Preset used in light mode (0-5). |
| `auto_set_background_color` | bool | `false` | Take the background colour from the taskbar. |
| `auto_save_taskbar_color_settings_to_preset` | bool | `true` | Save colour changes into the active preset. |
| `graph_color_following_system` | bool | `true` | Usage graph uses the Windows accent colour. |

### Layout and behaviour

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `task_bar_wnd_on_left` | bool | `false` | Put the window on the left of the taskbar. |
| `task_bar_wnd_snap` | bool | `false` | Snap the window to the taskbar's edge. |
| `show_taskbar_wnd_in_secondary_display` | bool | `false` | Show the window on another display's taskbar. |
| `secondary_display_index` | int | `0` | That display. |
| `task_bar_speed_short_mode` | bool | `true` | Shorter speed text. |
| `unit_byte` | bool | `true` | Speeds in bytes (`true`) or bits (`false`). |
| `task_bar_speed_unit` | int | `0` | `0` automatic, `1` KB/s, `2` MB/s. |
| `task_bar_hide_unit` | bool | `false` | Do not show the speed unit. |
| `task_bar_hide_percent` | bool | `false` | Do not show the percent sign. |
| `value_right_align` | bool | `true` | Classic: right-align values. |
| `horizontal_arrange` | bool | `false` | Classic: items in one row. |
| `show_status_bar` | bool | `true` | Classic: show usage graphs. |
| `cm_graph_type` | bool | `true` (`false`, bars, for a new config) | Classic usage graph: `true` plot, `false` bars. |
| `show_graph_dashed_box` | bool | `false` | Dashed box around graphs. |
| `show_netspeed_figure` | bool | `true` (`false` for a new config) | Classic: network speed graph. |
| `netspeed_figure_max_value` | int | `10` | Its full scale. |
| `netspeed_figure_max_value_unit` | int | `1` | `0` KB, `1` MB. |
| `separate_value_unit_with_space` | bool | `true` | Space between value and unit. |
| `show_tool_tip` | bool | `true` | Mouse tooltip. |
| `digits_number` | int | `4` | Net speed data width (characters). |
| `memory_display` | int | `0` | `0` usage %, `1` used, `2` available. |
| `double_click_action` | int | `0` | As `[config] double_click_action`. |
| `double_click_exe` | string | `<System32>\Taskmgr.exe` | Program for the "a program" action. |
| `item_space` | int | `8` | Classic: space between items, 0-32 px (at 96 DPI). |
| `vertical_margin` | int | `0` | Classic: vertical margin, -10 to 10 px. |
| `window_offset_top` | int | `0` | Window offset, -20 to 20 px. |
| `window_offset_left` | int | `0` | Window offset, -800 to 800 px. |
| `avoid_overlap_with_widgets` | bool | `false` | Windows 11: keep clear of widgets on the right. |
| `taskbar_left_space_win11` | int | `160` | Windows 11: widgets width on the left. |
| `taskbar_right_space_win11` | int | `280` | Windows 11: widgets width on the right. |
| `disable_d2d` | bool | `false` on Windows 10/11 | Draw with GDI instead of Direct2D. The modern styles need Direct2D. |
| `enable_colorful_emoji` | bool | `true` | Colour emoji in labels (Direct2D). |

## [taskbar_default_style]: colour presets

There are six presets, `N` = 1-6. Each preset has these keys, in the same formats as the `[task_bar]` colour keys:

- `defaultN_text_color`
- `defaultN_back_color`
- `defaultN_transparent_color`
- `defaultN_status_bar_color`
- `defaultN_specify_each_item_color`

Presets 5 and 6 are "Vivid (dark)" and "Vivid (light)". In `dark_default_style` and `light_default_style`, the presets are
numbered from 0, so these two are `4` and `5`.

## [histroy_traffic] (spelled as in TrafficMonitor)

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `use_log_scale` | bool | `true` | History bars on a logarithmic scale. |
| `sunday_first` | bool | `true` | Weeks start on Sunday. |
| `view_type` | int | `0` | `0` day, `1` week, `2` month, `3` quarter, `4` year. |

## [logging]: CSV log of readings (CheckIT)

Off by default. While on, one line of readings is written every `interval_s` seconds to one file per day,
`CheckIT-YYYY-MM-DD.csv` (UTF-8, comma separated, `.` as the decimal point, a header row). Lines are kept in
memory and written every 30 s and at exit, so the last few seconds are missing after a crash. When the columns
change during a day, the next file of that day is `CheckIT-YYYY-MM-DD-2.csv`. Temperatures are always in °C in
the log; a reading CheckIT does not have is an empty cell. See `TrafficMonitor/ReadingsLog.h`.

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `enabled` | bool | `false` | Write the log. The menu's start/stop toggle changes this key. |
| `interval_s` | int | `5` | Seconds between two lines, 1 to 3600. |
| `folder` | string | empty | Folder of the log files. Empty means `logs` next to `config.ini`. |
| `columns` | string | `all` | Set on **Settings > Logging > What to log** (every box checked, or none, writes `all`). `all`, or a comma separated list of: `up`, `down`, `today_up`, `today_down` (bytes/s and bytes), `cpu`, `cpu_clock` (GHz), `cpu_temp`, `gpu`, `gpu_temp`, `ram`, `ram_used` (bytes), `ram_temp`, `disk`, `disk_temp`, `board_temp`, `fans` (`name=rpm;...`). `time` is always the first column. The lite build has no `*_temp` and `fans` columns: it ignores those keys. |
| `max_days` | int | `30` | Delete log files older than this many days. `0` keeps every file. |

## [usage]: TrafficMonitor import (CheckIT)

Written by the usage history import (`TrafficMonitor/UsageHistory.h`); not shown in the settings window except as the
"Last import" line of **Settings > Network & usage**.

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `import_offered` | bool | `false` | `true` once CheckIT has asked whether to import TrafficMonitor's history (asked once, on a start where a TrafficMonitor `history_traffic.dat` is found). Set it to `false` to be asked again. |
| `last_import_date` | string | empty | The date of the last successful import, `YYYY-MM-DD`. |
| `last_import_days` | int | `0` | Days with traffic in the imported file. |
| `last_import_added` | int | `0` | Days CheckIT had no record of. |
| `last_import_updated` | int | `0` | Days where the file had more upload or download than CheckIT. |

## [flyout]: the details flyouts (CheckIT)

What the details flyouts (a click on a taskbar ring) remember. Written at exit like the other sections. See
`TrafficMonitor/DetailFlyout.h`.

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `tab_cpu` | string | `overview` | The CPU flyout's last tab: `overview`, `threads` or `processes`. |
| `tab_gpu` | string | `overview` | `overview` or `engines`. |
| `tab_ram` | string | `overview` | `overview`, `modules` or `processes`. |
| `tab_mb` | string | `overview` | The mainboard flyout: `overview`, `sensors`, `voltages`, `drives` or `bluetooth`. |
| `tab_net` | string | `live` | `live`, `usage`, `adapters`, `wifi` or `devices`. |
| `usage_chart` | string | `days` | The network usage chart: `days` (last 30), `weeks` (last 12) or `months` (last 12). |

## [wireless]: the wireless tabs (CheckIT 1.0.5)

Settings > Network & usage > Wireless & devices. A tab that is off is hidden, and nothing is read for it.

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `bluetooth` | bool | `true` | Mainboard > Bluetooth. On: Bluetooth is checked every 30 s (every 3 s while the tab shows) so the battery history in `bluetooth_battery.dat` has no gaps. |
| `wifi` | bool | `true` | Network > Wi-Fi. Read from the first time the tab shows: the connection every 30 s, every 2 s and a network scan every 30 s while the tab shows. |
| `lan_devices` | bool | `true` | Network > Devices. Read from the first time the tab shows: the neighbour table every 60 s, every 5 s while the tab shows. The ping scan runs only when you press Scan network. |

## [menu]: the right-click menus (CheckIT)

The menus of the taskbar widget, the floating window and the notification area icon. They are built in code
(`TrafficMonitor/CheckitMenu.h`). Their text comes from the `TXT_CM_*` keys in the `[menu]` section of the language files.

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `fluent` | bool | `true` | Draw the menus in the Windows 11 Fluent style, with icons, live values and the header. `false` uses plain system menus with the same items. In high contrast the menus always use the system colours. |
| `show_values` | bool | `true` | Show live readings in the header and in the Details rows. `false` shows a tagline instead. |

The Copy submenu's **Include network identifiers in reports** is not saved: reports leave out the MAC address, the
global IPv6 addresses, the SSID, the Wi-Fi profile and the BSSID until it is checked again in that session.

## [other]

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `no_multistart_warning` | bool | `false` | Do not warn when CheckIT is started twice. |
| `exit_when_start_by_restart_manager` | bool | `true` | Exit when Windows restarts CheckIT after an update. |
| `debug_log` | bool | `false` | Write `debug.log`. |
| `notify_interval` | int | `60` | Seconds between two notifications. |
| `taksbar_transparent_color_enable` | bool | `true` (`false` on Windows 7) | Allow a transparent taskbar window colour. |
| `last_light_mode` | bool | current mode | Last Windows colour mode seen (for preset switching). |
| `show_mouse_panetrate_tip` | bool | `true` | Show the mouse pass-through tip. |
| `show_dot_net_notinstalled_tip` | bool | `true` | Warn when .NET Framework is missing. |

## [app]

| Key | Type | Default | Meaning |
| --- | --- | --- | --- |
| `version` | string | | The CheckIT version that last saved the file (written only). |

## Other files

| File | Meaning |
| --- | --- |
| `history_traffic.dat` | Daily upload/download totals, next to `config.ini`. A TrafficMonitor `history_traffic.dat` can be merged into it (per day the larger upload and the larger download are kept, nothing is counted twice). |
| `logs\CheckIT-YYYY-MM-DD.csv` | The CSV log of readings, see `[logging]`. |
| `migration.ini` | In `%AppData%\CheckIT`: `[migration] copied_from` records the one-time copy from `%AppData%\TrafficMonitor`. |
| `config.ini.bak` | The settings before the last **Import settings**. |
| `error.log`, `debug.log`, `connections.log` | Logs next to `config.ini`. |
