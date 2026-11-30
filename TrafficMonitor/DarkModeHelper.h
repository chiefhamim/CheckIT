#pragma once

// Light/dark theme and high contrast support for the settings dialogs and the context menus.
//
// - The app theme follows HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize AppsUseLightTheme
//   (see CWindowsSettingHelper::IsAppsLightTheme). The taskbar setting (SystemUsesLightTheme) is separate.
// - High contrast always wins: when it is on, no custom colour is used anywhere and everything is drawn
//   with the system colours (GetSysColor).
// - Dark mode needs Windows 10 1809 (build 17763) or later, where the "DarkMode_*" control themes exist.
// - Dark context menus use undocumented uxtheme.dll exports, loaded by ordinal at run time
//   (135 SetPreferredAppMode, 136 FlushMenuThemes, 104 RefreshImmersiveColorPolicyState), only on
//   Windows 10 1903 (build 18362) or later. If an export is missing, menus simply stay light.
//   They can be switched off with [general] dark_menus = false in config.ini, and all dark theming
//   with [general] app_dark_mode = false.
class CDarkModeHelper
{
public:
    struct Palette
    {
        COLORREF dialog_bg;         // dialog background
        COLORREF content_bg;        // tab page / content area background
        COLORREF control_bg;        // edit and list box background
        COLORREF list_bg;           // list view background
        COLORREF text;              // primary text
        COLORREF secondary_text;    // unselected tab text
        COLORREF disabled_text;     // disabled text
        COLORREF border;            // control, group box and tab pane borders
        COLORREF accent;            // selected tab indicator
        COLORREF link;              // hyperlink text
    };

    // Called once in InitInstance, before any window is created
    static void Init();
    // Re-read the theme and high contrast state (call CWindowsSettingHelper::CheckWindows10LightTheme first when
    // the registry may have changed). Updates the context menu mode. Returns true if the state changed.
    static bool Update();
    // WM_SETTINGCHANGE of the main window: refresh the state (and the context menus) on a theme or high contrast change
    static void OnSettingChange(UINT uFlags, LPCTSTR lpszSection);

    static bool IsDarkMode();           // dark colours are in use (apps use dark mode, no high contrast, supported, enabled)
    static bool IsHighContrast();       // high contrast is on (cached by Update)
    static bool QueryHighContrast();    // high contrast is on (live query)
    static bool IsDarkModeSupported();  // Windows 10 1809 or later
    static bool AreMenusDark();         // context menus are drawn dark (dark mode, [general] dark_menus, Windows 10 1903+)
    static const Palette& GetDarkPalette();
    // Hyperlink text drawn on back_color: the dark palette link colour in dark mode on a dark background,
    // otherwise (light mode, high contrast) the system COLOR_HOTLIGHT
    static COLORREF GetLinkTextColor(COLORREF back_color);

    // DWM: dark or light title bar and (Windows 11) rounded corners. For top-level windows.
    static void ApplyWindowFrame(HWND hWnd, bool dark);
    // Dark or default visual style for one control, chosen by its window class. Group boxes get a
    // subclass that paints them in dark mode; list views get dark colours and header text.
    static void ApplyControlTheme(HWND hCtrl, bool dark);
    // NM_CUSTOMDRAW of a check box or radio button in dark mode: the themed glyph plus the text in the dark
    // palette (the themed button ignores the text colour of WM_CTLCOLORSTATIC).
    // Returns the CDRF_* result, or -1 if the control is not a check box / radio button.
    static LRESULT DrawDarkCheckBox(const NMCUSTOMDRAW* pnmcd);

    // Render test only (--render-settings): -1 = follow Windows (default), 0 = light, 1 = dark; calls Update()
    static void SetTestTheme(int theme);

private:
    static void ApplyPreferredAppMode();
};
