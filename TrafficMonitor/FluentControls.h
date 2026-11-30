// FluentControls: CheckIT's own look for the standard controls of the settings window.
//
// Push buttons, check boxes, radio buttons, drop-down lists and combo boxes (with their drop-down list), edit boxes and
// spin buttons are subclassed and painted here: rounded fields and buttons, an accent line under a focused text field,
// accent-filled check boxes and radio buttons, a chevron in drop-down lists, padded list items with a rounded hover fill.
// The controls keep their window classes, IDs, notifications, keyboard handling and accessibility; only the painting
// changes. High contrast: nothing is painted here, the controls draw themselves with the system colours.
//
// Motion: hover, press and check changes ease over ~120-180 ms (ease-out cubic) on a 10 ms timer of the control.
// The Windows setting "Animation effects" off (SPI_GETCLIENTAREAANIMATION) makes every change immediate.
#pragma once
#include <gdiplus.h>

namespace Fluent
{
    struct Palette
    {
        COLORREF field, field_hover, field_focus, field_disabled, field_border, field_bottom;
        COLORREF text, text_disabled, secondary;
        COLORREF button, button_hover, button_pressed, button_border, button_disabled;
        COLORREF accent, accent_hover, accent_pressed, on_accent;
        COLORREF check_border, check_fill;
        COLORREF popup, popup_border, list_hot;
        COLORREF focus;
    };
    Palette GetPalette(bool dark);
    // The live Windows accent colour, in the shade Windows 11 uses for accent text, links, selection indicators and
    // checkmarks: AccentPalette "Light 2" on dark surfaces, "Dark 1" on light ones (#4CC2FF / #005FB8 for the default
    // blue). Read from HKCU\...\Explorer\Accent\AccentPalette (DwmGetColorizationColor as a fallback) and cached;
    // RefreshSystemColors re-reads it.
    COLORREF GetAccent(bool dark);
    bool AnimationsEnabled();

    // Live appearance: the main dialog calls RefreshSystemColors on WM_SETTINGCHANGE ("ImmersiveColorSet", high
    // contrast), WM_DWMCOLORIZATIONCOLORCHANGED, WM_THEMECHANGED and WM_SYSCOLORCHANGE, then posts ThemeChangedMessage
    // to every CheckIT window (tool, layered and child windows miss some of these broadcasts), which re-read their
    // palettes and repaint.
    void RefreshSystemColors();
    UINT ThemeChangedMessage();         // the registered "CheckIT.ThemeChanged" message (wParam, lParam: 0)
    unsigned ThemeSerial();             // incremented by every RefreshSystemColors (caches compare it)

    // Attach to every supported child control of hParent (not to switches, owner-drawn or image controls).
    // rows: the controls are placed by the setting rows (CTabDlg::LayoutRows), so fields get the 32 px height of
    // Windows 11; false: a dialog template places them, sizes are kept (check boxes may grow to fit the larger glyph).
    void AttachChildren(HWND hParent, bool rows);
    // One push button; primary: the accent-filled button (OK)
    void AttachButton(HWND hButton, bool primary = false);
    bool IsAttached(HWND hWnd);

    // WM_CTLCOLOREDIT / WM_CTLCOLORSTATIC / WM_CTLCOLORLISTBOX of an attached control: sets the colours and returns
    // the brush of its field; NULL when hWnd is not attached (the caller continues as before)
    HBRUSH OnCtlColor(HDC hdc, HWND hWnd, UINT nCtlColor);

    // Animation channels of a window (also used by the switches and the navigation pane)
    enum Channel { HOT, PRESSED, CHECK, MOVE, CHANNEL_COUNT };
    float GetProgress(HWND hWnd, int channel);              // current value (0..1 for the built-in uses)
    bool IsAnimating(HWND hWnd, int channel);
    // Ease the channel to target (the first call for a window sets it at once: no animation on creation)
    void SetTarget(HWND hWnd, int channel, float target, int duration_ms = 150);
    // Run the channel from `from` to `to` (restarts a running animation)
    void Animate(HWND hWnd, int channel, float from, float to, int duration_ms);

    // Drawing helpers
    COLORREF Blend(COLORREF a, COLORREF b, float t);
    Gdiplus::Color ToGdiplus(COLORREF color, BYTE alpha = 255);
    void AddRoundRect(Gdiplus::GraphicsPath& path, float left, float top, float right, float bottom, float radius);
    HFONT GetIconFont(int pixel_height);        // Segoe Fluent Icons / MDL2 at a pixel height (cached), NULL if missing
}
