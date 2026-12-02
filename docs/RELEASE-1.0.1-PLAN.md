# CheckIT 1.0.1 plan

Nothing ships until every gate below is passed and the owner says "release".

## Phase 0: known bugs (start now)
- [x] Modern style blocked by TrafficMonitor-era settings (GDI, "match taskbar colour", opaque background):
      TaskBarSettingData::UnblockModernStyle runs in LoadConfig (start-up + settings-app reload) and when a style is
      picked from the menu (taskbar window reopened). Menu no longer greys the styles unless Direct2D can't work.
      Verified 12-02 with a fake migrated config: 1.0.0 drew Classic, new build draws Rings and saves the fixed keys.
- [x] Settings app: Taskbar page should show the switch (GDI radio greyed / note) when a modern style is chosen.
- [x] Fans: headline says "1 of 3 spinning"; 0-RPM headers get an explanation ("no speed signal: hub, splitter or unplugged").
- [x] (as a right-click > Taskbar mode > Fans switch) Fan ring offered on first run when fans are found (it's opt-in today, so users never see the Fans tab).
- [ ] Known open: MB temperature shown twice in Tiles/Capsule/Bars/Minimal; Classic units not tertiary.

## Phase 1: automated test harness (tests/smoke)
1. **Config matrix**: --render-test over configs x styles x DPI x theme. Asserts: requested style drawn (no silent
   Classic), width budget, no crash, no "--" where a value exists. Inputs include real TrafficMonitor 1.7x/1.8x configs.
2. **Sensor replay**: render from recorded LHM sensor dumps (this PC, render-test fakes, user reports).
   Add "Copy diagnostics" in the app so users can send their dump.
3. **Config fuzz**: corrupt / partial / ancient / huge config.ini, history files; CheckIT must start.
4. **Settings click-through**: UI Automation drives the WinUI Settings app: every page, dropdown, toggle, Apply;
   asserts config.ini changed and the running CheckIT reacted (IPC reload + render).
5. **Lifecycle**: install, first run with / without TrafficMonitor data, upgrade 1.0.0 -> 1.0.1, autorun task,
   uninstall leaves no task, portable zip mode, non-admin, no PawnIO, Settings exe missing.

## Phase 2: environments
- GitHub Actions matrix (clean Windows Server 2022 / 2025 runners): install Setup, run tests 1, 3, 5.
- Locally: 100/125/150/175 % scaling, light/dark, left/centre taskbar, multi-monitor, small taskbar, high contrast.
- Not coverable by AI: real hardware variety, Windows 10, laptops on battery. -> beta testers + diagnostics dump.

## Phase 3: sensor accuracy
- Cross-check every value against an independent source on this PC: CPU/GPU load (PDH / nvidia-smi), RAM
  (GlobalMemoryStatusEx), net speed (GetIfTable2 deltas vs a known download), disk, temps/fans (LHM vs BIOS/HWiNFO).
- Tolerances written down; mismatches become bugs.
- Edge cases: adapter switch / VPN, sleep-resume, counters wrapping, GPU idle zero-RPM, hot-plugged drives.

## Phase 4: options review
- Audit every setting: does it work, is it reachable in the new Settings app, is the wording clear, is it needed.
- Add / tweak list from user reports (owner approves the list before work).

## Phase 5: bento UI (design first)
- Mockups in Figma (file blSChDDU1O88QE7W9IjSfd) for the chosen surfaces; owner approves before any code.

## Status 12-02
- Owner decision: no beta; released as 1.0.2 (1.0.1 stays an internal build number). Phase 0 fixes, polish P2-P9,
  VRAM item and Bluetooth batteries are in. Follow-up testing (issue #35): Bluetooth on real devices, multi-hour leak run,
  sleep/resume, multi-monitor, high contrast, clean-PC install/upgrade, Devices flyout tab, "+N" hover list, P1 kept.

## Gate to release 1.0.1
- All Phase 0 items done, Phase 1-2 suites green, accuracy table within tolerance, owner click-through done,
  CHANGELOG updated, version bumped, Setup built by CI.
