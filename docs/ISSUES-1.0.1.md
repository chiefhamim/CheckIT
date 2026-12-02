# CheckIT 1.0.1: issues found

Status: F = fixed in source (not released, committed locally), O = open, ? = needs owner confirmation, By design / Closed = no change.

| # | Sev | St | Issue | Evidence |
|---|-----|----|-------|----------|
| 1 | Major | F | Settings carried over from TrafficMonitor (GDI, "Match the taskbar color", opaque background) made every new style draw Classic; styles greyed in the menu. | User report; reproduced with 1.0.0, fixed in fd6f554. |
| 2 | Major | F | Fresh install with no TrafficMonitor data: no taskbar widget. `show_task_bar_wnd` defaults to false (TrafficMonitor.cpp:121), so the user gets the floating window and only up/down speeds. | Empty / garbage config runs: floating window, nothing on the taskbar. **6a81b63: a config without `show_task_bar_wnd` gets first-run defaults (strip on, CPU/GPU/RAM/MB/Net).** |
| 3 | Medium | F | Fans tab is invisible by default: the Fan ring is opt-in and nothing offers it. | Office PC had no Fans tab. **2a791fe: right-click > Taskbar mode > Fans adds / enables / disables the Fan ring.** |
| 4 | Medium | F | Fans headline shows only the fastest fan; 0-RPM headers say "Stopped" with no explanation (hub / splitter / unplugged). Users read it as "CheckIT shows 1 fan". | User report (IT8688E, 3 headers, 2 at 0 RPM). **2a791fe: "Spinning 2 of 5" tile; hint explains "Stopped".** |
| 5 | Medium | F | A config saved as UTF-16 ("Unicode" in Notepad) is ignored: CheckIT starts with defaults and writes them over the user's settings on exit. | Confirmed (fuzz3): after one run the file is UTF-8 with defaults (show_task_bar_wnd=false, tbar_display_item=3); the user's settings are gone. **6a81b63: UTF-16 LE/BE (with or without BOM) and UTF-8 BOM read; settings kept.** |
| 6 | Minor | F | Second launch while CheckIT runs: the "already running" box opens behind other windows (only a taskbar flash), so it looks like nothing happened and the process sits there. | Reproduced 12-02. **e7e96c6: box comes to the foreground (verified).** |
| 7 | Minor | F | Right-click device list (CPU/GPU/RAM/MB/Net) has no Fans or custom sensor rings. | CheckitMenu.cpp DeviceItems. **2a791fe: Fans entry in the device list (custom sensor rings stay in Settings).** |
| 8 | Minor | F | `font_size = 0` (hand-edited) makes the taskbar widget vanish; only the Settings app clamps 5-72, the C++ loader doesn't. | fuzz2 05-font_size. **e7e96c6: loader clamps 5-72, falls back to 9.** |
| 9 | Minor | F | After fix #1 the Settings app Taskbar page still shows the GDI radio / opaque background until reopened. | Code review. **3ed5f38: GDI / opaque / match-colour greyed with a note for modern styles.** |
| 10 | Test gap | O | `--render-test` forces Direct2D + transparent, so renderer-fallback bugs (like #1) can't show up in it. | RenderTest.cpp:735-739, 2003-2007. |
| 12 | Medium | F | Readings page: ticking a device ring ON sets its taskbar item; unticking it OFF disables the ring group instead. After on -> off the config differs from before (MB: `g3_enabled=false` and `tbar_display_item` 127 -> 383). Also a ring shows unticked when the group is enabled but its item is off. Likely how the office PC lost MB / Fan (#11). | Click-through 12-02. **3ed5f38: unticking takes back only what the tick added. Logic test only.** |
| 13 | Minor | F | After the adapter list is rebuilt (e.g. "Show all network connections" on -> off), auto-select uses the FIRST adapter (here the Tailscale tunnel) for ~5 s until the delayed AutoSelect re-picks the busiest one (Realtek), and writes that name to config.ini meanwhile. IniConnection: fallback index 0 + DELAY_TIMER 5 s. | Click-through 12-02 + code; steady-state readings followed Realtek. **94dc66c: picks the busiest adapter at once when the old one is gone.** |
| 14 | Medium | F | "Match the taskbar color" does nothing while a modern style is active: fix #1 switches it straight back off on reload, with no message. The Taskbar page should grey it out (with a note) for non-classic styles. Same for GDI / opaque background (#9). | Click-through: NO INI CHANGE. **3ed5f38 (with #9).** |
| 15 | Minor | By design | Readings page: ticking "Custom color" doesn't enable Apply until a colour is picked, so the tick alone is lost. | Click-through: Apply disabled. **Cancelling the colour picker reverts the tick.** |
| 16 | Minor | By design | Taskbar "Use a different color for each item" also rewrites colour preset 5 (`default5_back_color`, `default5_transparent_color` 0 -> 1) and doesn't restore it. | Click-through. **Upstream behaviour: the preset is the per-item colour store.** |
| 17 | Minor | By design | Floating window "Use a different color for each item" writes a full `[skin_Daylight]` block of defaults on first Apply. Harmless but noisy; check it targets the skin in use. | Click-through. **Harmless; targets the skin in use.** |
| 18 | Minor | F | Accessibility: 6 notification toggles (General), 6 threshold number boxes and several combos have no accessible name. | UIA inventory. **3ed5f38: 0 unnamed controls on all pages (UIA).** |
| 19 | ? | Closed | Readings: the °F radio threw "Unrecognized error" when selected through UI Automation. Check by hand. | Click-through. **Not reproduced: the °F radio works through UIA.** |
| 20 | Medium | F | CSV log: the `fans` column is always empty unless a Fan ring is enabled or a details popup is open. The logger reads CRingEngine::GetFans() but never asks for the sensor snapshot (CDetailData::IsSensorSnapshotWanted). | Accuracy run: 0 of 170 lines had fans. ReadingsLog.cpp:523. **e7e96c6: logger asks for the sensor snapshot; fans column filled.** |
| 21 | Minor | F | First readings after start are wrong: the first line shows CPU 49 % (twice, both runs), the next shows disk 99 % while the disk was idle. Visible on the taskbar for a moment at every start and in the log. | Accuracy runs 12-02. **e7e96c6: first 3 ticks not logged; no start-up spike.** |
| 22 | Minor | F | CPU % uses "% Processor Time" (method 0): it matches Windows within 2.5 points, but Task Manager shows "% Processor Utility", about 2 points higher here and more under turbo. Users comparing with Task Manager will see lower numbers. Decide: default to Utility, or say which one in the UI. | Accuracy run. **e7e96c6: radio says "Performance counter (matches Task Manager)", description explains both.** |
| 23 | ? | ? | Mainboard hover card: the "Temperature · 60 s" graph is empty at 192 DPI light (the flyout's graph has data). Check on a real PC whether the hover card gets the board history. | render-test hovercard_mb_light_192_many. **Hover card keeps its own 60 s board history; the render test has none, so the empty graph is a test artefact. Check on a real PC.** |
| 24 | Minor | F | Network hover card at 192 DPI: "Peak download 112 MB/s at 2:32 P..." is cut off; the summary card's fans line also ends in "Syste...". | render-test hovercard_*_light_192_many. **bbbddeb: peak time moved to the caption line.** |
| 25 | Minor | F | GPU hover card shows "Fan 0 RPM" while the flyout says "Stopped (zero-RPM mode)" for the same state. | render-test hovercard_gpu vs flyout_fan. **2a791fe: hover cards say "Stopped".** |
| 26 | Minor | F | A pump (or any fan) at 0 RPM with 100 % duty is shown as plain "Stopped · 100% duty". That's a likely failed pump / unplugged fan and should be a warning colour, not neutral text. | render-test flyout_fan_*_long. **2a791fe: 0 RPM with >= 60 % duty in the warning colour.** |
| 27 | Minor | F | Flyouts cut the last row mid-text at the bottom edge (GPU Memory clock, CPU Handles, RAM Paged pool, Network Usage) with no scroll hint, since there are no scroll bars. Add a fade or keep whole rows. | render-test flyout_*_light_144_long. **bbbddeb: stronger fade plus a down chevron.** |
| 28 | Major | F | Intermittent: CheckIT running (responding, `show_task_bar_wnd = true`) but its taskbar strip window doesn't exist, and it never comes back on its own (6+ min, through a light/dark switch). Nothing in error.log. Seen once (start at 13:06:56 right after another CheckIT exited); not reproduced in 8 back-to-back restarts. Needs a watchdog: if the strip should show and no strip window exists, create it. | 12-02, office PC; leak.csv USER objects flat from 13:08. **e7e96c6: watchdog recreates the strip (max 30 times). Not provable here: cannot destroy the strip from outside.** |
| 29 | Medium | F | 1920x1080 at 150 % scaling (common on laptops): the strip shows only CPU + Net (GPU, RAM, temps dropped); at 175 % only CPU. It's the width budget working, but there is no hint that readings were left out or that Laptop mode / fewer devices would help. 125 % keeps everything. | Live scaling test 12-02 (dpi-sheet2). **2c3ca7e: "+N" chip for left-out groups (hover list not done).** |
| 11 | ? | ? | Office PC: MB taskbar item and the Fan ring were switched off between 11:21 and 12:23 (Settings opened on the Rings page at 11:25). Code shows no automatic path; likely manual. | config diff. |
| 30 | Medium | F | A config.ini saved as UTF-8 without a BOM (Windows 11 Notepad's default) was read as ANSI: every non-ASCII label (the ▲ ▼ arrows) became "â–²" and was saved back broken. Upstream behaviour. | Found while testing VRAM 12-02. **Fixed: BOM-less text that is valid UTF-8 is read as UTF-8.** |

## Passed
- Render test: 1490 images, 0 failed.
- Corrupt configs (empty, garbage, truncated, extreme / negative values, bad rings list, bad colours): no crash, no dumps.
- Settings app -> CheckIT "reload" IPC works.
- Settings click-through (~/checkit-test/clickthrough.ps1, results in ~/checkit-test/clickthrough): 6 pages,
  ~120 controls, 78 changed the right keys, none reverted by CheckIT after reload, no crashes. Skipped on purpose:
  autorun, portable / AppData, language, plugins, About.

- Leak check, 34 min, one process (pid 15740), 20 s samples (`~/checkit-test/leak.csv`): private 118-128 MB, handles 759-781, GDI 75-77, USER 91-106, threads 31-39 and flat from 13:22 to 13:41. One step at 13:42:54 (private +18 MB, handles +78, threads +8, USER +4) that then stays level, consistent with a flyout/hover card being opened, not a leak. A multi-hour run is still pending.

## Display (12-02, live)
- Light / dark taskbar switch: strip follows within 4 s both ways, colours readable. Pass.
- Scaling 125 / 150 / 175 % and back: no crash, strip re-laid out within 10 s; see #29 for what's left out.

## Accuracy (12-02, this PC, 100 s + 60 s, 1 s CSV log vs Windows counters / nvidia-smi)
| Reading | CheckIT mean | Reference mean | Mean abs. diff |
|---|---|---|---|
| CPU % | 18.4 | 18.3 (% Processor Time) / 20.3 (% Processor Utility) | 2.5 / 3.7 |
| RAM % | 40.4 | 40.9 | 0.4 |
| Disk busy % | 0.2 | 0.3 | 0.3 |
| Download B/s (Realtek) | 790 526 | 783 503 | sample-phase jitter only (means within 1 %) |
| Upload B/s | 33 134 | 32 898 | as above |
| GPU % | 20.0 | 17.4 (nvidia-smi) | 3.2 |
| GPU temp °C | 43.0 | 43.6 | 0.6 |
Not checked: CPU / board / disk temps and fans (no independent source; same library as HWiNFO-class tools), controlled
download (Cloudflare speed endpoint answered 403).

## Not tested yet
- Install / upgrade 1.0.0 -> 1.0.1 / uninstall / autorun task, clean PC (GitHub Actions).
- Temperatures / fans vs BIOS or HWiNFO; net speed under a controlled large download.
- Left-aligned taskbar, multi-monitor (only one screen here), small taskbar, high contrast.
- Sleep / resume, network adapter switch / VPN, long uptime (hours; the 34 min run is clean).
