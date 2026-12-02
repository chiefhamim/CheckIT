# Taskbar styles: review and ideas (12-02)

Constraints kept: each style within the old allowance (classic width + 8 %, never over the taskbar buttons);
the current Vivid palette, tinted labels and heat colours; no style the owner uses is replaced. The v2 set
(Tray, Ticker, Level, Trend, Dial, Cards, Focus, Matrix, Thermal, Chips) was rejected and is not re-proposed.

Source: render-test 144 DPI, dark + light, typical + max (scratchpad styles-sheet.png).

## A. Polish on the current 10 styles (low risk, same widths) — owner approved all P1-P9 for 1.0.1 (12-02)

| # | Where | What looks unfinished | Change |
|---|---|---|---|
| P1 | Tiles, Capsule, Minimal | MB breaks the pattern: row 1 is a temperature (other devices: usage), row 2 is the label "MB". | MB row 1 = temperature, row 2 = fan RPM or the hottest sensor's name; or the same label row as the others. |
| P2 | Rings, Tiles, Bars, Meter, Columns, Minimal | Net speeds are left-aligned, so "▲ 2.69" and "▼ 377" don't line up and the block jumps as units change. | Right-align the numbers in a fixed column; units in their own column. |
| P3 | Minimal | Devices are told apart by colour dots only (fails colour-blind users and light theme). | Dot -> 1-letter glyph or the small device icon, same width. |
| P4 | Classic | Board label is "MBD"; every other style says "MB". | "MB". |
| P5 | Rings | "100" in the ring is cramped at 96-120 DPI. | 3-digit values one size smaller; keep 2-digit size. |
| P6 | Sparkline | Graphs sit in solid coloured boxes; heavy next to Win11 icons, busy at 100 %. | No box: line + soft gradient fill, baseline hairline. |
| P7 | Bars, Meter | MB bar shows temperature on a 0-100 scale with no cue that it's °C. | Use the temperature scale (e.g. 30-90 °C) and the thermometer tint. |
| P8 | All modern | When a group is dropped for room (#29) nothing says so. | Last item gets a small "+2" chip; hover lists what's hidden. |
| P9 | All | Max case: every temperature turns red at once (alarm fatigue). | Keep red for the number only above the user's alert threshold; graphics keep device colour (already the rule for usage). |

## B. New style candidates (distinct, within the allowance)

| # | Name (working) | Idea | Why it earns a slot |
|---|---|---|---|
| N1 | Cluster | Apple-Watch-like concentric rings in ONE circle (CPU outer -> RAM inner), net speed beside it; hover card names the rings. | About 1/3 the width of Rings: the only style that keeps every device at 150-175 % scaling (#29) and on small taskbars. |
| N2 | Dual | Each device = one ring: outer arc usage, inner arc temperature, one big number in the middle, no text line. | Two readings per device at about 60 % of Rings' width. |
| N3 | Heat | Per device a 30-cell history strip coloured by load (time -> left to right), current value above it. | Shows the last minute at a glance, unlike Sparkline's line graph; same width as Sparkline. |

Not proposed: anything wider than Rings, neutral or monochrome palettes, styles that hide the temperature.

## C. Flyouts / hover cards
The bento request covers these (plan Phase 5). Findings to feed into that design: #23-27 in ISSUES-1.0.1.md.

## Status
- A: all approved. Done (local commits): P2 (already right-aligned), P3 (initial instead of dot), P4 (MBD -> MB),
  P5 (already shrinks to fit; checked at 120 DPI), P6 (no box, fade + hairline), P7 (30-90 C scale), P8 ("+N" chip),
  P9 (red only at the user's alert). P1 kept as is (decided 12-02): the board has no usage reading, so temperature +
  "MB" label is the honest pattern; a fan RPM on row 2 would need the sensor snapshot every second (CPU cost).
- B: owner picked N1 + N2. Mockups on Figma page "Taskbar styles v1.3 — new styles" (board 121:70):
  N1 Cluster 165 px (50 % of Rings), N2 Dual 225 px (68 %), dark + light, typical + max. Awaiting owner review; N3 dropped.
