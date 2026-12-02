// CheckitMenu.h: CheckIT's right-click menus (taskbar widget, floating window, notification area icon), built in code
// and drawn in the Windows 11 Fluent style.
//
// STRUCTURE (built by Build(), no menu resource; every command keeps its old id and handler)
//   header (CheckIT + version and a live summary, not selectable)
//   Details >            CPU / GPU / Memory / Mainboard / Network / Fans: opens that device's details flyout
//   Network usage...     ID_TRAFFIC_HISTORY
//   Copy >               IPv4 / IPv6 / MAC address of the monitored adapter, today's usage, all readings as text
//   ---
//   Connection >         Connection details... / Automatic / All connections / the adapters (CTrafficMonitorDlg::
//                        IniConnectionMenu fills them) / Refresh list
//   Taskbar style >      Classic / Tiles / Rings / Capsule (+ Display items... in the taskbar menu)
//   Floating window >    show, always on top, click-through, lock position, CPU and memory, off-screen, opacity >,
//                        skin..., notification icon...
//   Show taskbar widget
//   ---
//   Logging >            Start / Stop logging, Open log folder (ReadingsLog.h)
//   Import TrafficMonitor history...   (UsageHistory.h)
//   Tools >              Task Manager, Plugins..., Announce readings
//   ---
//   Settings...  Help > (Help, About CheckIT)  Exit
//   [plugin variant: --- and the plugin's popup, renamed to the plugin when it opens]
//   The secondary text of a row (current connection, style, logging state, a device's reading, the address a Copy
//   row copies) is the part of the item text after '\t', so screen readers and keyboard users get it too.
//
// DRAWING
//   Every item is MFT_OWNERDRAW and keeps its text (so MSAA / UIA and the keyboard mnemonics work); dwItemData points to
//   a record that starts with an MSAAMENUINFO. WM_MEASUREITEM / WM_DRAWITEM are forwarded by the owner window
//   (OnMeasureItem / OnDrawItem). Direct2D + DirectWrite into the menu's DC (ID2D1DCRenderTarget), Segoe UI Variable
//   Text (Segoe UI), Segoe Fluent Icons (Segoe MDL2 Assets; a missing glyph is left out), at the DPI of the monitor
//   the menu opens on. Colours follow CDarkModeHelper (the app theme, as the system draws the menu frame); in high
//   contrast every colour is a system colour, and [menu] fluent = false turns the owner drawing off.
//
// SETTINGS (config.ini [menu])
//   fluent = true          the Fluent drawing; false: plain system menus
//   show_values = true     live readings in the header and the Details rows
//
// Threads: UI thread only.
#pragma once
#include <string>
#include <vector>

// CheckIT's own commands (an unused range inside the MFC command range 0x8000-0xDFFF; not in resource.h)
#define ID_CM_FIRST             0xC600
#define ID_CM_DETAILS_CPU       0xC600
#define ID_CM_DETAILS_GPU       0xC601
#define ID_CM_DETAILS_RAM       0xC602
#define ID_CM_DETAILS_BOARD     0xC603
#define ID_CM_DETAILS_NET       0xC604
#define ID_CM_DETAILS_FAN       0xC605
#define ID_CM_COPY_IPV4         0xC610
#define ID_CM_COPY_IPV6         0xC611
#define ID_CM_COPY_MAC          0xC612
#define ID_CM_COPY_TODAY        0xC613
#define ID_CM_COPY_ALL          0xC614
#define ID_CM_COPY_INCLUDE_IDS  0xC615      // check item: reports include MAC, IPv6, SSID, BSSID (this session)
#define ID_CM_LOG_TOGGLE        0xC620
#define ID_CM_LOG_FOLDER        0xC621
#define ID_CM_LOG_SETTINGS      0xC622      // opens Settings on the Logging page (handled by the main window)
#define ID_CM_IMPORT_TM         0xC630
#define ID_CM_MODE_DESKTOP      0xC640
#define ID_CM_MODE_LAPTOP       0xC641
#define ID_CM_LAPTOP_CPU        0xC642
#define ID_CM_LAPTOP_GPU        0xC643
#define ID_CM_LAPTOP_RAM        0xC644
#define ID_CM_LAPTOP_BOARD      0xC645
#define ID_CM_LAPTOP_NET        0xC646
#define ID_CM_LAPTOP_FAN        0xC647      // the FAN ring on / off (full build; added when there is none)
#define ID_CM_LAST              0xC6FF

class CIniHelper;
struct IWICBitmap;

enum class CheckitMenuKind { Taskbar, Main };
enum class CheckitMenuSource { Taskbar, Main, Tray };

// Render test (RenderTest.cpp): one menu drawn into a bitmap
struct CheckitMenuTestOptions
{
    int hover{ -1 };            // the n-th item (position in the popup) is highlighted
    bool keyboard_cues{};       // mnemonics underlined (opened with the keyboard)
    int open_submenu{ -1 };     // also draw the submenu of this position to the right, at its row (implies hover)
    // results
    int width{}, height{};      // px
};

class CCheckitMenu
{
public:
    // Fill an empty CMenu: a menu bar whose popup 0 is the context menu (the shape the old IDR_MENU1 / IDR_TASK_BAR_MENU
    // had, so menu.GetSubMenu(0) is still the popup)
    static void Build(CMenu& menu, CheckitMenuKind kind);
    // The popup that holds ID_SELETE_CONNECTION (the connection list), searched in the whole menu
    static CMenu* GetConnectionMenu(CMenu& menu);

    // Just before TrackPopupMenu: live texts (header, readings, connection, style, logging, addresses), the owner-draw
    // records, the theme and the DPI of the monitor at `point` (screen px, where the menu opens)
    static void Prepare(CMenu* popup, CheckitMenuKind kind, CheckitMenuSource source, CPoint point);
    // Show the popup (after Prepare) as CheckIT's own acrylic popup window instead of a Win32 menu; the chosen command
    // is posted to `owner` as WM_COMMAND. TPM_RIGHTALIGN / TPM_VERTICAL / TPM_HORIZONTAL and `exclude` work as in
    // TrackPopupMenuEx; no TPM_RIGHTBUTTON means it was opened from the keyboard. False: not available (high contrast,
    // [menu] fluent = false, no Direct2D): call TrackPopupMenuEx instead.
    static bool Track(CMenu* popup, UINT flags, CPoint point, CWnd* owner, const RECT* exclude = nullptr);
    // WM_INITMENU of the owner: check / radio / enable states of every command (both windows)
    static void UpdateStates(CMenu* menu);

    // The owner window's WM_MEASUREITEM / WM_DRAWITEM; false: not a CheckIT menu item
    static bool OnMeasureItem(MEASUREITEMSTRUCT* mis);
    static bool OnDrawItem(DRAWITEMSTRUCT* dis);
    // The owner window's WM_MENUCHAR: the mnemonic of an owner-drawn item (handled: false -> default processing)
    static LRESULT OnMenuChar(UINT ch, HMENU menu, bool& handled);

    // CheckIT's own commands (ID_CM_*); `owner` is the window whose menu sent it. False: not one of them.
    static bool OnCommand(UINT id, HWND owner);
    // The taskbar window forwards these commands of its menu to the main window (they are handled there)
    static bool IsMainWindowCommand(UINT id);

    // [menu] in config.ini
    static void LoadSettings(const CIniHelper& ini);
    static void SaveSettings(CIniHelper& ini);

    // Render test: the popup `popup` (after Prepare) drawn at `dpi` in the light / dark / high contrast palette, with
    // a simulated Windows 11 menu frame, into a new premultiplied BGRA bitmap
    static bool RenderForTest(CMenu* popup, UINT dpi, int theme /*0 dark, 1 light, 2 high contrast*/, IWICBitmap** bitmap,
        CheckitMenuTestOptions* options = nullptr);
    // Render test: a sheet of the glyphs the menus use (code point and look), to check them in both icon fonts
    static bool RenderGlyphSheetForTest(UINT dpi, bool light, IWICBitmap** bitmap);
    // Render test: fixed values instead of the live ones (addresses, readings, connection name)
    static void SetTestValues(bool enabled);
};
