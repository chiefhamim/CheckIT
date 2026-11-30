// DetailFlyout.h: the details flyout of the modern taskbar styles (click a ring: CPU, GPU, RAM, mainboard, network,
// fan and sensor groups).
//
// A top-level popup above (or below) the taskbar, drawn with Direct2D / DirectWrite on the Windows 11 transient
// backdrop (acrylic), with DWM rounded corners and shadow. Its content comes from DetailFlyoutModel.h (which reads
// CDetailData, CUsageHistory and CRingEngine); the flyout turns on the data layer's extra sampling for its device
// while it is open (CDetailData::SetFlyoutOpen).
//
// Layout: about 600 DIP wide (narrower work areas get a narrower, one-column flyout), at most 70 % of the work area
// high. A header with the device ring and a pin button, a row of tabs (CPU: Overview / Threads / Processes...), a
// body that scrolls (mouse wheel, keyboard, scroll bar) when it is taller than the room, and a footer with a note,
// "Copy report" and the device's link.
//
// Copying: every value is a copy target. Hover shows a copy glyph, a click (or Enter / Ctrl+C on the focused row)
// copies the value, a right-click (or the menu key / Shift+F10) opens a small menu: Copy value, Copy row, Copy report.
// "Copied" confirms for 1.2 s, and screen readers hear it.
//
// Keyboard: Tab / Shift+Tab move the focus (rows, tabs, buttons, links), Up / Down move between rows, Left / Right
// or Ctrl+Tab switch tabs (or the usage chart's range when that has the focus), Page Up / Page Down / Home / End
// scroll, Enter / Space activate, Esc closes (the menu first).
//
// Life cycle: one window for the whole session, created on the first Open() and hidden on Close(). The taskbar
// window opens and toggles it (CTaskBarDlg::ToggleDetailFlyout); it closes on Esc, on deactivation (a click
// elsewhere; not while pinned), when the taskbar window hides or moves (except an auto-hide taskbar sliding away),
// and on display or theme changes. A DPI change re-lays it out at the new DPI.
//
// Settings: [flyout] in config.ini remembers the last tab of each device and the usage chart's range.
//
// Threads: UI thread only.
#pragma once
#include "DetailData.h"
#include <memory>
#include <string>
#include <vector>

struct IWICBitmap;
class CIniHelper;

// Render test states (RenderTest.cpp): which tab, and the interaction to show
struct FlyoutTestOptions
{
    int tab{};                  // index into DetailFly::TabKeys(device)
    int chart_range{};          // NET usage: 0 days, 1 weeks, 2 months
    float seg_anim_ms{ -1.f };  // segmented controls: the thumb frozen this many ms into its spring from segment seg_anim_from
    int seg_anim_from{ -1 };
    int hover{ -1 };            // the n-th copyable item is hovered
    int focus{ -1 };            // the n-th copyable item has the keyboard focus (with its focus ring)
    bool copied{};              // the "Copied" chip on the hovered / focused item
    bool menu{};                // the copy menu open on the hovered / focused item
    int chart_hover{ -1 };      // NET usage: this bar is hovered (its tooltip)
    float scroll{};             // 0..1 of the scroll range
    bool pinned{};
    bool laptop_mode{};         // Laptop mode: show the 5-device switcher bar across the top
    const wchar_t* hover_hot{};     // this hot is hovered by its id ("settings": the header's gear button)
    bool focus_hover_hot{};         // ... and has the keyboard focus ring
    int work_width{ 2560 };     // the work area, physical px
    int work_height{ 1392 };
    // results
    float content_height{};     // DIP, the body's whole height
    float view_height{};        // DIP, the body's visible height
};

class CDetailFlyout : public CWnd
{
public:
    // Open the flyout of `device` for a click on the taskbar window `owner`, centred on `anchor` (screen px: the
    // centre of the clicked ring). Another open flyout switches to this device. False: it cannot be shown
    // (Direct2D or DirectWrite missing, or the window could not be created).
    // group: FAN / SENSOR, the group's index in the ring settings (CRingEngine)
    static bool Open(DetailDevice device, HWND owner, CPoint anchor, int group = -1);
    static void Close();
    static bool IsOpen();
    // The device whose flyout a click at message time `time` (MSG::time) found open: open now, or closed by that
    // very click (the mouse-down deactivated it). The taskbar window toggles the flyout off instead of reopening it.
    static bool GetDeviceOpenAtClick(DWORD time, DetailDevice& device, int* group = nullptr);
    // A click whose mouse-down never reached the taskbar window (the activation change that closed the flyout used it
    // up): the device whose flyout a click-away closed shortly before this button-up at message time `up_time`.
    static bool GetDeviceClosedBeforeUp(DWORD up_time, DetailDevice& device, int* group = nullptr);
    static void OnMonitorTick();        // after each monitor tick (WM_MONITOR_INFO_UPDATED): live update while open
    static void RefreshMode();          // laptop_mode changed while open: relayout in place
    static void Destroy();              // the taskbar window is going away: destroy the flyout window

    // [flyout] settings (LoadConfig / SaveConfig)
    static void LoadSettings(const CIniHelper& ini);
    static void SaveSettings(CIniHelper& ini);

    // Render test (RenderTest.cpp, --render-test): the flyout of `device` (`group`: FAN / SENSOR) as it would look at
    // `dpi` in the light or dark palette, from the current CDetailData / CRingEngine data, drawn without a window into
    // a new premultiplied BGRA WIC bitmap of the window's size (solid fallback colour instead of the acrylic, with the
    // Windows 11 rounded corners and border). board_history: the mainboard graph (the window keeps it while open).
    static bool RenderForTest(DetailDevice device, int group, UINT dpi, bool light, const std::vector<float>& board_history, IWICBitmap** bitmap,
        FlyoutTestOptions* options = nullptr);

    virtual ~CDetailFlyout();

protected:
    virtual LRESULT WindowProc(UINT message, WPARAM wParam, LPARAM lParam) override;
    virtual BOOL PreTranslateMessage(MSG* pMsg) override;
    virtual void PostNcDestroy() override;

private:
    CDetailFlyout();
    struct Impl;
    std::unique_ptr<Impl> m_impl;

    friend struct Impl;
};
