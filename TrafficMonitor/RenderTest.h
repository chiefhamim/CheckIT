// RenderTest.h: the deterministic visual test harness of CheckIT.
//
//   CheckIT.exe --render-test <outdir> [--config <config.ini>] [--only <prefix>]
//
// --only: render only the images whose file name starts with <prefix> (`flyout`, `flyout_net`, `taskbar_rings`).
// Flyout images: flyout_<device>[_<tab>]_<theme>_<dpi>_<dataset>[_<state>].png, every tab of every device, plus states
// (hover, focus, copied, menu, pinned, chart tooltips, narrow and short work areas, scrolled, 192 dpi).
//
// Renders every taskbar style (Rings, Tiles, Capsule, Classic, Bars, Sparkline, Minimal, Gauge, Meter, Columns) and every details flyout with FAKE data, through the
// same drawing code as the running program, into PNG files in <outdir>, plus index.html (a labelled contact sheet) and
// manifest.tsv (one line per image). Nothing else happens: no main window, no tray icon, no taskbar window, no
// LibreHardwareMonitor / driver load, no single-instance check (it runs beside a running CheckIT), no settings writes.
// The process exits when done: exit code 0 = every image was written, 1 = some failed (listed in index.html and
// render-test.log), 2 = the output folder could not be created or Direct2D / WIC is missing.
//
// Settings: the normal config.ini is read (portable or AppData, as a normal start would choose), or --config; the
// harness then overrides what each case varies (style, theme, DPI, displayed items, ring settings, unit).
//
// How it renders (RenderTest.cpp):
//   Taskbar  a hidden CTaskBarDlg subclass (never parented to the taskbar) runs CalculateWindowSize (classic layout,
//            the modern style and its width rule) and CTaskBarDlg::DrawItems into the Direct2D (D3D10, GDI compatible)
//            surface the window normally hands to UpdateLayeredWindowIndirect; the surface is read back and
//            composited (premultiplied alpha, as DWM does) over a Windows 11 taskbar colour or a wallpaper gradient.
//   Flyouts  CDetailFlyout::RenderForTest lays the flyout out with the same Walk() into a WIC bitmap; the acrylic is
//            approximated by the flyout's solid fallback colour, the DWM rounded corners and border are drawn.
//   Data     theApp's readings (taskbar), CDetailData::SetTestData (flyouts) and CRingEngine::OnMonitorTick fed with a
//            fake LibreHardwareMonitor snapshot (FAN / SENSOR rings, full build only), 60 ticks for the histories.
// Cost when not used: one command-line check at start-up.
#pragma once
#include <string>

// Style previews for the settings app: every taskbar style (TaskbarStyle 0..TASKBAR_STYLE_COUNT-1) rendered with the
// CURRENT readings, the user's displayed items and ring settings, and the taskbar's current theme (the taskbar window's
// IsTaskbarLight), at 192 DPI, into <dir>\style<N>.png (N = the TaskbarStyle value): the window over the taskbar colour
// (Windows 11 #1C1C1C / #F3F3F3 when the window is transparent, else its background colour), 96 px high (a 48 px taskbar
// at 2x), as wide as the style's window. A style that does not fit its width allowance shows the Classic layout it would
// fall back to. Nothing of the running program changes (settings, the taskbar window, flyouts, logs: the width-rule lines
// go to <dir>\style-previews.log). The folder is created. True when all the images were written. UI thread.
//   CheckIT.exe --style-previews <dir> [--config <config.ini>] [--light | --dark]: the same with the render test's
//   typical fake readings (no monitoring runs in that mode); exit code 0 = written, 1 = failed.
bool RenderStylePreviews(const std::wstring& dir);

// Skin gallery for the settings app (page "floating", action "skin"): every skin folder drawn as the floating window shows
// it (the current readings, the user's font / colours / labels for that skin, the large or small layout as in use, the
// window fully opaque) at 192 DPI (2x), into <dir>\skin<i>.png, premultiplied alpha kept (transparent where the skin is).
// <dir>\skins.ini (UTF-8 with BOM):
//   [skins]  count=N  current=<folder in use>  auto_adapt=0|1  dark=<folder>  light=<folder>  show_more_info=0|1  scale=2
//   [skin<i>] i = 0..N-1, CheckIT's own (procedural) skins first, the classic ones after, each group in folder order:
//            folder=<folder name, the value of [config] skin_selected>  name=<English display name>  author=
//            preview=skin<i>.png (empty when it could not be drawn)  legacy=0|1  transparent=0|1  width=  height= (PNG px)
// The settings app writes back [config] skin_selected=<folder>, [skins] skin_auto_adapt=true|false,
// skin_name_dark_mode=<folder>, skin_name_light_mode=<folder>; ReloadSettingsFromConfig applies them. UI thread.
bool RenderSkinPreviews(const std::wstring& dir);

// Notification area icons for the settings app (page "general", action "notifyicon"): <dir>\notifyicons.ini (UTF-8 BOM)
//   [icons]  count=6  current=<[config] notify_icon_selected>  auto_adapt=0|1  auto_adapt_available=0|1  size=64
//   [icon<i>] i = the notify_icon_selected value: name=<English name>  image=notify<i>.png (the icon itself)
//            light=notify<i>_light.png / dark=notify<i>_dark.png (what auto adapt shows on a light / dark taskbar)
//            pair=<index auto adapt swaps it with, -1 none>
// and the PNGs, 64 x 64 px with alpha. The settings app writes back [config] notify_icon_selected=<0..5>,
// notify_icon_auto_adapt=true|false.
bool RenderNotifyIconPreviews(const std::wstring& dir);

class CRenderTest
{
public:
    // True when the command line asks for the render test; out_dir / config_path get the folder and the optional ini
    static bool ParseCommandLine(std::wstring& out_dir, std::wstring& config_path);
    // True when the command line asks for the Network usage history render test (--render-history <outdir>)
    static bool ParseHistoryCommandLine(std::wstring& out_dir, std::wstring& config_path);
    // True when the command line asks for the style previews (--style-previews <outdir>); RunRenderTest then calls RunStylePreviews
    static bool ParseStylePreviewsCommandLine(std::wstring& out_dir, std::wstring& config_path);
    static bool IsStylePreviewsRequested();
    static int RunStylePreviews(const std::wstring& out_dir);
    static std::wstring LogPath(const std::wstring& out_dir);      // <outdir>\render-test.log (also the width-rule log)
    // Renders everything (theApp is set up: settings, language, plugins). Returns the process exit code.
    static int Run(const std::wstring& out_dir);
};
