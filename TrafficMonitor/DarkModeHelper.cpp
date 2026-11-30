#include "stdafx.h"
#include "DarkModeHelper.h"
#include "TrafficMonitor.h"
#include "WindowsSettingHelper.h"
#include "DllFunctions.h"
#include "IniHelper.h"
#include "FluentControls.h"
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>

#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")

namespace
{
    bool s_initialized{ false };
    bool s_dark{ false };
    bool s_high_contrast{ false };
    bool s_dark_enabled{ true };        // [general] app_dark_mode
    bool s_dark_menus_enabled{ true };  // [general] dark_menus
    bool s_app_mode_set{ false };       // SetPreferredAppMode has been called
    int s_test_theme{ -1 };             // SetTestTheme: -1 = off, 0 = light, 1 = dark

    CDarkModeHelper::Palette s_dark_palette      // accent and link follow the Windows accent (GetDarkPalette)
    {
        RGB(0x20, 0x20, 0x20),  // dialog_bg
        RGB(0x27, 0x27, 0x27),  // content_bg
        RGB(0x2D, 0x2D, 0x2D),  // control_bg
        RGB(0x1C, 0x1C, 0x1C),  // list_bg
        RGB(0xFF, 0xFF, 0xFF),  // text
        RGB(0xC8, 0xC8, 0xC8),  // secondary_text
        RGB(0x8A, 0x8A, 0x8A),  // disabled_text
        RGB(0x45, 0x45, 0x45),  // border
        RGB(0x60, 0xCD, 0xFF),  // accent
        RGB(0x4C, 0xC2, 0xFF),  // link: 8.1:1 on dialog_bg, 7.5:1 on content_bg (COLOR_HOTLIGHT #0066CC is ~2.9:1)
    };

    // Undocumented uxtheme.dll exports (Windows 10 1903+), see the comment in DarkModeHelper.h
    enum class PreferredAppMode { Default = 0, AllowDark = 1, ForceDark = 2, ForceLight = 3 };
    using PFN_SetPreferredAppMode = PreferredAppMode(WINAPI*)(PreferredAppMode);
    using PFN_FlushMenuThemes = void(WINAPI*)();
    using PFN_RefreshImmersiveColorPolicyState = void(WINAPI*)();

    struct UxThemePrivate
    {
        PFN_SetPreferredAppMode SetPreferredAppMode{};
        PFN_FlushMenuThemes FlushMenuThemes{};
        PFN_RefreshImmersiveColorPolicyState RefreshImmersiveColorPolicyState{};

        UxThemePrivate()
        {
            // Ordinal 135 was AllowDarkModeForApp(bool) on 1809 and became SetPreferredAppMode(enum) on 1903
            if (!theApp.m_win_version.IsWindows10OrLater() || theApp.m_win_version.GetBuildNumber() < 18362)
                return;
            HMODULE hUxTheme = ::LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (hUxTheme == NULL)
                return;
            SetPreferredAppMode = reinterpret_cast<PFN_SetPreferredAppMode>(::GetProcAddress(hUxTheme, MAKEINTRESOURCEA(135)));
            FlushMenuThemes = reinterpret_cast<PFN_FlushMenuThemes>(::GetProcAddress(hUxTheme, MAKEINTRESOURCEA(136)));
            RefreshImmersiveColorPolicyState = reinterpret_cast<PFN_RefreshImmersiveColorPolicyState>(::GetProcAddress(hUxTheme, MAKEINTRESOURCEA(104)));
            // The module is kept loaded for the lifetime of the process
        }
    };

    const UxThemePrivate& GetUxThemePrivate()
    {
        static UxThemePrivate ux_theme;
        return ux_theme;
    }

    bool IsWindowOfClass(HWND hWnd, const wchar_t* class_name)
    {
        wchar_t buff[64]{};
        ::GetClassNameW(hWnd, buff, static_cast<int>(_countof(buff)));
        return _wcsicmp(buff, class_name) == 0;
    }

    int ScaleForWindow(HWND hWnd, int pixel)
    {
        UINT dpi = CDllFunctions::GetWindowDpi(hWnd);
        if (dpi == 0)
            dpi = 96;
        return MulDiv(pixel, static_cast<int>(dpi), 96);
    }

    // OpenThemeDataForDpi (Windows 10 1703+) gives part sizes for the window's own DPI under per-monitor v2
    HTHEME OpenThemeForWindow(HWND hWnd, LPCWSTR class_list)
    {
        using PFN_OpenThemeDataForDpi = HTHEME(WINAPI*)(HWND, LPCWSTR, UINT);
        static const PFN_OpenThemeDataForDpi open_theme_data_for_dpi = []() {
            HMODULE hUxTheme = ::GetModuleHandleW(L"uxtheme.dll");
            return hUxTheme != NULL ? reinterpret_cast<PFN_OpenThemeDataForDpi>(::GetProcAddress(hUxTheme, "OpenThemeDataForDpi")) : nullptr;
        }();
        UINT dpi = CDllFunctions::GetWindowDpi(hWnd);
        if (open_theme_data_for_dpi != nullptr && dpi != 0)
            return open_theme_data_for_dpi(hWnd, class_list, dpi);
        return ::OpenThemeData(hWnd, class_list);
    }

    UINT GetDrawTextPrefixFlag(HWND hWnd)
    {
        LRESULT ui_state = ::SendMessage(hWnd, WM_QUERYUISTATE, 0, 0);
        return (ui_state & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0;
    }

    bool IsFocusHidden(HWND hWnd)
    {
        LRESULT ui_state = ::SendMessage(hWnd, WM_QUERYUISTATE, 0, 0);
        return (ui_state & UISF_HIDEFOCUS) != 0;
    }

    CString GetWindowTextString(HWND hWnd)
    {
        CString text;
        int length = ::GetWindowTextLengthW(hWnd);
        if (length > 0)
        {
            ::GetWindowTextW(hWnd, text.GetBuffer(length + 1), length + 1);
            text.ReleaseBuffer();
        }
        return text;
    }

    /////////////////////////////////////////////////////////////////////////////
    // Group box: the themed group box ignores the WM_CTLCOLORSTATIC text colour, so in dark mode it is
    // painted here: a 1 px rounded frame in the border colour and the caption in the dialog text colour.
    const UINT_PTR GROUP_BOX_SUBCLASS_ID{ 0x544D4742 };

    void PaintDarkGroupBox(HWND hWnd, HDC hdc)
    {
        const CDarkModeHelper::Palette& palette = CDarkModeHelper::GetDarkPalette();
        RECT rc{};
        ::GetClientRect(hWnd, &rc);
        HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hWnd, WM_GETFONT, 0, 0));
        HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(hdc, hFont) : NULL;

        // Background and text colours come from the parent, as for the native control
        HBRUSH hBrush = reinterpret_cast<HBRUSH>(::SendMessage(::GetParent(hWnd), WM_CTLCOLORSTATIC, reinterpret_cast<WPARAM>(hdc), reinterpret_cast<LPARAM>(hWnd)));
        COLORREF text_color = ::IsWindowEnabled(hWnd) ? palette.text : palette.disabled_text;

        TEXTMETRIC tm{};
        ::GetTextMetrics(hdc, &tm);
        CString text = GetWindowTextString(hWnd);
        const UINT prefix_flag = GetDrawTextPrefixFlag(hWnd);

        // Frame
        RECT rc_frame{ rc };
        rc_frame.top += tm.tmHeight / 2;
        const int radius = ScaleForWindow(hWnd, 8);
        HPEN hPen = ::CreatePen(PS_SOLID, 1, palette.border);
        HGDIOBJ old_pen = ::SelectObject(hdc, hPen);
        HGDIOBJ old_brush = ::SelectObject(hdc, ::GetStockObject(NULL_BRUSH));
        ::RoundRect(hdc, rc_frame.left, rc_frame.top, rc_frame.right, rc_frame.bottom, radius, radius);
        ::SelectObject(hdc, old_brush);
        ::SelectObject(hdc, old_pen);
        ::DeleteObject(hPen);

        // Caption, on the parent background so that it interrupts the frame
        if (!text.IsEmpty())
        {
            const int text_margin = ScaleForWindow(hWnd, 8);
            const int text_padding = ScaleForWindow(hWnd, 2);
            RECT rc_text{ rc.left + text_margin + text_padding, rc.top, rc.right - text_margin, rc.top + tm.tmHeight };
            ::DrawTextW(hdc, text, text.GetLength(), &rc_text, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_CALCRECT | prefix_flag);
            if (rc_text.right > rc.right - text_margin)
                rc_text.right = rc.right - text_margin;
            RECT rc_text_back{ rc_text.left - text_padding, rc_text.top, rc_text.right + text_padding, rc_text.bottom };
            if (hBrush != NULL)
                ::FillRect(hdc, &rc_text_back, hBrush);
            ::SetBkMode(hdc, TRANSPARENT);
            ::SetTextColor(hdc, text_color);
            ::DrawTextW(hdc, text, text.GetLength(), &rc_text, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_END_ELLIPSIS | prefix_flag);
        }

        if (old_font != NULL)
            ::SelectObject(hdc, old_font);
    }

    LRESULT CALLBACK GroupBoxSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR)
    {
        switch (uMsg)
        {
        case WM_PAINT:
            if (CDarkModeHelper::IsDarkMode())
            {
                PAINTSTRUCT ps{};
                HDC hdc = ::BeginPaint(hWnd, &ps);
                PaintDarkGroupBox(hWnd, hdc);
                ::EndPaint(hWnd, &ps);
                return 0;
            }
            break;
        case WM_PRINTCLIENT:
            if (CDarkModeHelper::IsDarkMode())
            {
                PaintDarkGroupBox(hWnd, reinterpret_cast<HDC>(wParam));
                return 0;
            }
            break;
        case WM_SETTEXT:
        case WM_ENABLE:
        case WM_UPDATEUISTATE:
            // The button repaints itself directly for these, bypassing WM_PAINT: repaint it in dark mode afterwards
            if (CDarkModeHelper::IsDarkMode())
            {
                LRESULT result = ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
                ::InvalidateRect(hWnd, nullptr, FALSE);
                return result;
            }
            break;
        case WM_NCDESTROY:
            ::RemoveWindowSubclass(hWnd, GroupBoxSubclassProc, uIdSubclass);
            break;
        }
        return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }

    /////////////////////////////////////////////////////////////////////////////
    // List view: the dark header ("DarkMode_ItemsView") draws its text black unless the colour is set
    // in the header's NM_CUSTOMDRAW, which goes to the list view.
    const UINT_PTR LIST_VIEW_SUBCLASS_ID{ 0x544D4C56 };

    LRESULT CALLBACK ListViewSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR)
    {
        switch (uMsg)
        {
        case WM_NOTIFY:
        {
            const NMHDR* pnmhdr = reinterpret_cast<const NMHDR*>(lParam);
            if (CDarkModeHelper::IsDarkMode() && pnmhdr != nullptr && pnmhdr->code == NM_CUSTOMDRAW && pnmhdr->hwndFrom == ListView_GetHeader(hWnd))
            {
                const NMCUSTOMDRAW* pnmcd = reinterpret_cast<const NMCUSTOMDRAW*>(lParam);
                if (pnmcd->dwDrawStage == CDDS_PREPAINT)
                    return CDRF_NOTIFYITEMDRAW;
                if (pnmcd->dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    ::SetTextColor(pnmcd->hdc, CDarkModeHelper::GetDarkPalette().text);
                    return CDRF_DODEFAULT;
                }
            }
            break;
        }
        case WM_NCDESTROY:
            ::RemoveWindowSubclass(hWnd, ListViewSubclassProc, uIdSubclass);
            break;
        }
        return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }

    // List view check boxes: comctl32 draws the state images (LVS_EX_CHECKBOXES) once, with the theme and the
    // background of that moment, and does not redraw them when SetWindowTheme / the colours change, so in dark mode
    // the unchecked box stayed a white square. Draw them again with the list's current theme and background.
    void UpdateListViewCheckBoxImages(HWND hList, COLORREF back_color)
    {
        if ((ListView_GetExtendedListViewStyle(hList) & LVS_EX_CHECKBOXES) == 0)
            return;
        HTHEME hTheme = OpenThemeForWindow(hList, L"Button");
        if (hTheme == NULL)
            return;
        HDC hScreenDC = ::GetDC(NULL);
        SIZE size{ ScaleForWindow(hList, 16), ScaleForWindow(hList, 16) };
        SIZE part_size{};
        if (SUCCEEDED(::GetThemePartSize(hTheme, hScreenDC, BP_CHECKBOX, CBS_UNCHECKEDNORMAL, nullptr, TS_DRAW, &part_size)) && part_size.cx > 0)
        {
            // The same image size as comctl32 (the glyph plus a small margin)
            size.cx = max(size.cx, part_size.cx + 3);
            size.cy = max(size.cy, part_size.cy + 3);
        }
        HIMAGELIST hImageList = ImageList_Create(size.cx, size.cy, ILC_COLOR32, 2, 0);
        if (hImageList != NULL)
        {
            HDC hMemDC = ::CreateCompatibleDC(hScreenDC);
            HBRUSH hBrush = ::CreateSolidBrush(back_color);
            for (int state : { CBS_UNCHECKEDNORMAL, CBS_CHECKEDNORMAL })
            {
                BITMAPINFO bmi{};
                bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bmi.bmiHeader.biWidth = size.cx;
                bmi.bmiHeader.biHeight = -size.cy;
                bmi.bmiHeader.biPlanes = 1;
                bmi.bmiHeader.biBitCount = 32;
                bmi.bmiHeader.biCompression = BI_RGB;
                void* bits{};
                HBITMAP hBitmap = ::CreateDIBSection(hScreenDC, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
                if (hBitmap == NULL)
                    continue;
                HGDIOBJ hOld = ::SelectObject(hMemDC, hBitmap);
                RECT rc{ 0, 0, size.cx, size.cy };
                ::FillRect(hMemDC, &rc, hBrush);
                RECT rc_glyph{ 0, 0, part_size.cx > 0 ? part_size.cx : size.cx, part_size.cy > 0 ? part_size.cy : size.cy };
                ::OffsetRect(&rc_glyph, (size.cx - rc_glyph.right) / 2, (size.cy - rc_glyph.bottom) / 2);
                ::DrawThemeBackground(hTheme, hMemDC, BP_CHECKBOX, state, &rc_glyph, nullptr);
                ::GdiFlush();
                // Opaque: DrawThemeBackground leaves the alpha channel undefined
                DWORD* pixels = static_cast<DWORD*>(bits);
                for (int i = 0; i < size.cx * size.cy; i++)
                    pixels[i] |= 0xFF000000;
                ::SelectObject(hMemDC, hOld);
                ImageList_Add(hImageList, hBitmap, NULL);
                ::DeleteObject(hBitmap);
            }
            ::DeleteObject(hBrush);
            ::DeleteDC(hMemDC);
            HIMAGELIST hOldList = ListView_SetImageList(hList, hImageList, LVSIL_STATE);
            if (hOldList != NULL && hOldList != hImageList && (::GetWindowLong(hList, GWL_STYLE) & LVS_SHAREIMAGELISTS) == 0)
                ImageList_Destroy(hOldList);
        }
        ::ReleaseDC(NULL, hScreenDC);
        ::CloseThemeData(hTheme);
    }

    void ApplyListViewTheme(HWND hList, bool dark)
    {
        const CDarkModeHelper::Palette& palette = CDarkModeHelper::GetDarkPalette();
        ::SetWindowTheme(hList, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
        HWND hHeader = ListView_GetHeader(hList);
        if (hHeader != NULL)
            ::SetWindowTheme(hHeader, dark ? L"DarkMode_ItemsView" : nullptr, nullptr);
        if (dark)
        {
            ListView_SetBkColor(hList, palette.list_bg);
            ListView_SetTextBkColor(hList, palette.list_bg);
            ListView_SetTextColor(hList, palette.text);
            ::SetWindowSubclass(hList, ListViewSubclassProc, LIST_VIEW_SUBCLASS_ID, 0);
            UpdateListViewCheckBoxImages(hList, palette.list_bg);
        }
        else
        {
            // Back to the current system colours (also correct under high contrast). Only called for dialogs whose
            // controls were dark at some point (see CBaseDialog::ApplyTheme), so it re-syncs on every later change.
            ListView_SetBkColor(hList, ::GetSysColor(COLOR_WINDOW));
            ListView_SetTextBkColor(hList, ::GetSysColor(COLOR_WINDOW));
            ListView_SetTextColor(hList, ::GetSysColor(COLOR_WINDOWTEXT));
            ::RemoveWindowSubclass(hList, ListViewSubclassProc, LIST_VIEW_SUBCLASS_ID);
            UpdateListViewCheckBoxImages(hList, ::GetSysColor(COLOR_WINDOW));
        }
    }
}

void CDarkModeHelper::Init()
{
    CIniHelper ini{ theApp.m_config_path };
    s_dark_enabled = ini.GetBool(L"general", L"app_dark_mode", true);
    s_dark_menus_enabled = ini.GetBool(L"general", L"dark_menus", true);
    Update();
}

bool CDarkModeHelper::Update()
{
    bool high_contrast = QueryHighContrast();
    bool dark = s_dark_enabled && !high_contrast && IsDarkModeSupported() && !CWindowsSettingHelper::IsAppsLightTheme();
    if (s_test_theme >= 0)
    {
        // Render test (--render-settings): a fixed theme, independent of the Windows settings
        high_contrast = false;
        dark = (s_test_theme == 1) && IsDarkModeSupported();
    }
    const bool changed = (!s_initialized || high_contrast != s_high_contrast || dark != s_dark);
    s_initialized = true;
    s_high_contrast = high_contrast;
    s_dark = dark;
    if (changed)
        ApplyPreferredAppMode();
    return changed;
}

void CDarkModeHelper::OnSettingChange(UINT uFlags, LPCTSTR lpszSection)
{
    if (CWindowsSettingHelper::IsThemeChangeSetting(lpszSection) || uFlags == SPI_SETHIGHCONTRAST)
        Update();
}

void CDarkModeHelper::SetTestTheme(int theme)
{
    s_test_theme = theme;
    Update();
}

bool CDarkModeHelper::IsDarkMode()
{
    return s_dark;
}

bool CDarkModeHelper::IsHighContrast()
{
    return s_high_contrast;
}

bool CDarkModeHelper::QueryHighContrast()
{
    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

bool CDarkModeHelper::IsDarkModeSupported()
{
    return theApp.m_win_version.IsWindows10OrLater() && theApp.m_win_version.GetBuildNumber() >= 17763;
}

const CDarkModeHelper::Palette& CDarkModeHelper::GetDarkPalette()
{
    //The Windows accent in its dark-surface shade (AccentPalette Light 2: #4CC2FF for the default blue), live
    s_dark_palette.accent = Fluent::GetAccent(true);
    s_dark_palette.link = s_dark_palette.accent;
    return s_dark_palette;
}

COLORREF CDarkModeHelper::GetLinkTextColor(COLORREF back_color)
{
    // High contrast and light mode: the system hyperlink colour. Dark mode: a light blue, but only where the link
    // really sits on a dark background (the About dialog keeps a white background in dark mode).
    const int brightness = (GetRValue(back_color) * 299 + GetGValue(back_color) * 587 + GetBValue(back_color) * 114) / 1000;
    if (!IsHighContrast() && IsDarkMode() && brightness < 128)
        return GetDarkPalette().link;
    return GetSysColor(COLOR_HOTLIGHT);
}

void CDarkModeHelper::ApplyWindowFrame(HWND hWnd, bool dark)
{
    if (hWnd == NULL || !IsDarkModeSupported())
        return;
    const int build = theApp.m_win_version.GetBuildNumber();
    // DWMWA_USE_IMMERSIVE_DARK_MODE is 20 since build 18985 and was 19 before
    const DWORD attribute = (build >= 18985) ? 20 : 19;
    BOOL value = dark ? TRUE : FALSE;
    ::DwmSetWindowAttribute(hWnd, attribute, &value, sizeof(value));
    if (build >= 22000)
    {
        // DWMWA_WINDOW_CORNER_PREFERENCE (33) = DWMWCP_ROUND (2)
        int corner_preference = 2;
        ::DwmSetWindowAttribute(hWnd, 33, &corner_preference, sizeof(corner_preference));
    }
}

void CDarkModeHelper::ApplyControlTheme(HWND hCtrl, bool dark)
{
    if (hCtrl == NULL)
        return;
    const LONG style = ::GetWindowLong(hCtrl, GWL_STYLE);
    if (IsWindowOfClass(hCtrl, WC_BUTTONW))
    {
        const LONG type = (style & BS_TYPEMASK);
        if (type == BS_OWNERDRAW)
            return;
        if (type == BS_GROUPBOX)
        {
            if (dark)
                ::SetWindowSubclass(hCtrl, GroupBoxSubclassProc, GROUP_BOX_SUBCLASS_ID, 0);
            else
                ::RemoveWindowSubclass(hCtrl, GroupBoxSubclassProc, GROUP_BOX_SUBCLASS_ID);
            return;
        }
        // Push buttons get dark faces; check boxes and radio buttons get dark glyphs (text: see DrawDarkCheckBox)
        ::SetWindowTheme(hCtrl, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
    }
    else if (IsWindowOfClass(hCtrl, WC_EDITW))
    {
        // Multi-line edits have scroll bars, which the Explorer theme makes dark
        ::SetWindowTheme(hCtrl, dark ? ((style & ES_MULTILINE) ? L"DarkMode_Explorer" : L"DarkMode_CFD") : nullptr, nullptr);
    }
    else if (IsWindowOfClass(hCtrl, WC_COMBOBOXW))
    {
        ::SetWindowTheme(hCtrl, dark ? L"DarkMode_CFD" : nullptr, nullptr);
        COMBOBOXINFO cbi{};
        cbi.cbSize = sizeof(cbi);
        if (::GetComboBoxInfo(hCtrl, &cbi) && cbi.hwndList != NULL)
            ::SetWindowTheme(cbi.hwndList, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
    }
    else if (IsWindowOfClass(hCtrl, WC_LISTBOXW) || IsWindowOfClass(hCtrl, WC_SCROLLBARW))
    {
        ::SetWindowTheme(hCtrl, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
    }
    else if (IsWindowOfClass(hCtrl, WC_LISTVIEWW))
    {
        ApplyListViewTheme(hCtrl, dark);
    }
    else if (IsWindowOfClass(hCtrl, WC_HEADERW))
    {
        ::SetWindowTheme(hCtrl, dark ? L"DarkMode_ItemsView" : nullptr, nullptr);
    }
    else if (IsWindowOfClass(hCtrl, WC_TREEVIEWW))
    {
        ::SetWindowTheme(hCtrl, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
        if (dark)
        {
            TreeView_SetBkColor(hCtrl, s_dark_palette.list_bg);
            TreeView_SetTextColor(hCtrl, s_dark_palette.text);
        }
        else
        {
            // (COLORREF)-1 restores the system colours
            TreeView_SetBkColor(hCtrl, static_cast<COLORREF>(-1));
            TreeView_SetTextColor(hCtrl, static_cast<COLORREF>(-1));
        }
    }
}

LRESULT CDarkModeHelper::DrawDarkCheckBox(const NMCUSTOMDRAW* pnmcd)
{
    if (pnmcd == nullptr || pnmcd->hdr.hwndFrom == NULL || !IsWindowOfClass(pnmcd->hdr.hwndFrom, WC_BUTTONW))
        return -1;
    HWND hButton = pnmcd->hdr.hwndFrom;
    const LONG style = ::GetWindowLong(hButton, GWL_STYLE);
    const LONG type = (style & BS_TYPEMASK);
    const bool is_check_box = (type == BS_CHECKBOX || type == BS_AUTOCHECKBOX || type == BS_3STATE || type == BS_AUTO3STATE);
    const bool is_radio = (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON);
    if ((!is_check_box && !is_radio) || (style & (BS_PUSHLIKE | BS_BITMAP | BS_ICON)) != 0)
        return -1;
    if (pnmcd->dwDrawStage != CDDS_PREPAINT)
        return CDRF_DODEFAULT;

    const Palette& palette = s_dark_palette;
    HDC hdc = pnmcd->hdc;
    RECT rc{ pnmcd->rc };
    const bool enabled = (::IsWindowEnabled(hButton) != FALSE);
    const LRESULT check = ::SendMessage(hButton, BM_GETCHECK, 0, 0);
    const LRESULT button_state = ::SendMessage(hButton, BM_GETSTATE, 0, 0);

    // Background from the parent (WM_CTLCOLORSTATIC, as for the native control)
    HBRUSH hBrush = reinterpret_cast<HBRUSH>(::SendMessage(::GetParent(hButton), WM_CTLCOLORSTATIC, reinterpret_cast<WPARAM>(hdc), reinterpret_cast<LPARAM>(hButton)));
    if (hBrush != NULL)
        ::FillRect(hdc, &rc, hBrush);

    // Glyph state: normal / hot / pressed / disabled, for unchecked / checked / mixed
    int state_offset = 1;
    if (!enabled)
        state_offset = 4;
    else if (button_state & BST_PUSHED)
        state_offset = 3;
    else if ((button_state & BST_HOT) || (pnmcd->uItemState & CDIS_HOT))
        state_offset = 2;
    int part{}, state{};
    if (is_radio)
    {
        part = BP_RADIOBUTTON;
        state = (check == BST_CHECKED ? RBS_CHECKEDNORMAL : RBS_UNCHECKEDNORMAL) + state_offset - 1;
    }
    else
    {
        part = BP_CHECKBOX;
        int base_state = CBS_UNCHECKEDNORMAL;
        if (check == BST_CHECKED)
            base_state = CBS_CHECKEDNORMAL;
        else if (check == BST_INDETERMINATE)
            base_state = CBS_MIXEDNORMAL;
        state = base_state + state_offset - 1;
    }

    HTHEME hTheme = OpenThemeForWindow(hButton, L"Button");
    SIZE glyph_size{ ScaleForWindow(hButton, 13), ScaleForWindow(hButton, 13) };
    if (hTheme != NULL)
        ::GetThemePartSize(hTheme, hdc, part, state, nullptr, TS_DRAW, &glyph_size);
    const bool text_on_left = (style & BS_LEFTTEXT) != 0;
    RECT rc_glyph{};
    rc_glyph.left = text_on_left ? rc.right - glyph_size.cx : rc.left;
    rc_glyph.right = rc_glyph.left + glyph_size.cx;
    if ((style & BS_VCENTER) == BS_TOP)
        rc_glyph.top = rc.top;
    else if ((style & BS_VCENTER) == BS_BOTTOM)
        rc_glyph.top = rc.bottom - glyph_size.cy;
    else
        rc_glyph.top = rc.top + (rc.bottom - rc.top - glyph_size.cy) / 2;
    rc_glyph.bottom = rc_glyph.top + glyph_size.cy;
    if (hTheme != NULL)
    {
        ::DrawThemeBackground(hTheme, hdc, part, state, &rc_glyph, nullptr);
        ::CloseThemeData(hTheme);
    }
    else
    {
        UINT frame_state = (is_radio ? DFCS_BUTTONRADIO : DFCS_BUTTONCHECK) | (check == BST_CHECKED ? DFCS_CHECKED : 0) | (enabled ? 0 : DFCS_INACTIVE);
        ::DrawFrameControl(hdc, &rc_glyph, DFC_BUTTON, frame_state);
    }

    // Text
    CString text = GetWindowTextString(hButton);
    if (!text.IsEmpty())
    {
        const int gap = ScaleForWindow(hButton, 4);
        RECT rc_text{ rc };
        if (text_on_left)
            rc_text.right = rc_glyph.left - gap;
        else
            rc_text.left = rc_glyph.right + gap;
        HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hButton, WM_GETFONT, 0, 0));
        HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(hdc, hFont) : NULL;
        ::SetBkMode(hdc, TRANSPARENT);
        ::SetTextColor(hdc, enabled ? palette.text : palette.disabled_text);
        UINT flags = (text_on_left ? DT_RIGHT : DT_LEFT) | GetDrawTextPrefixFlag(hButton);
        if (style & BS_MULTILINE)
            flags |= DT_WORDBREAK;
        else
            flags |= DT_SINGLELINE;
        // Measure, then centre vertically (DT_VCENTER only works for single lines)
        RECT rc_calc{ rc_text };
        ::DrawTextW(hdc, text, text.GetLength(), &rc_calc, flags | DT_CALCRECT);
        const int text_height = rc_calc.bottom - rc_calc.top;
        const int text_width = min(rc_calc.right - rc_calc.left, rc_text.right - rc_text.left);
        rc_text.top = rc.top + max(0L, (rc.bottom - rc.top - text_height) / 2);
        rc_text.bottom = min(rc.bottom, rc_text.top + text_height);
        ::DrawTextW(hdc, text, text.GetLength(), &rc_text, flags | DT_END_ELLIPSIS);

        // Keyboard focus rectangle around the text
        if ((pnmcd->uItemState & CDIS_FOCUS) && !IsFocusHidden(hButton))
        {
            RECT rc_focus{ rc_text };
            if (text_on_left)
                rc_focus.left = rc_focus.right - text_width;
            else
                rc_focus.right = rc_focus.left + text_width;
            ::InflateRect(&rc_focus, 1, 0);
            ::IntersectRect(&rc_focus, &rc_focus, &rc);
            ::SetTextColor(hdc, palette.text);
            ::SetBkColor(hdc, RGB(0, 0, 0));
            ::DrawFocusRect(hdc, &rc_focus);
        }
        if (old_font != NULL)
            ::SelectObject(hdc, old_font);
    }
    return CDRF_SKIPDEFAULT;
}

bool CDarkModeHelper::AreMenusDark()
{
    return s_dark && s_dark_menus_enabled && GetUxThemePrivate().SetPreferredAppMode != nullptr;
}

void CDarkModeHelper::ApplyPreferredAppMode()
{
    // Context menus (TrackPopupMenu) are not themed per window: the process-wide preferred app mode decides.
    // ForceDark rather than AllowDark, so that menus owned by any window (main, taskbar, tray) go dark
    // without the undocumented per-window AllowDarkModeForWindow.
    if (!s_dark_menus_enabled)
        return;
    const UxThemePrivate& ux_theme = GetUxThemePrivate();
    if (ux_theme.SetPreferredAppMode == nullptr)
        return;
    if (!s_dark && !s_app_mode_set)
        return;     // light and never changed: leave the default untouched
    ux_theme.SetPreferredAppMode(s_dark ? PreferredAppMode::ForceDark : PreferredAppMode::Default);
    s_app_mode_set = true;
    if (ux_theme.RefreshImmersiveColorPolicyState != nullptr)
        ux_theme.RefreshImmersiveColorPolicyState();
    if (ux_theme.FlushMenuThemes != nullptr)
        ux_theme.FlushMenuThemes();
}
