// OptionsDlg.cpp : 实现文件
// The CheckIT settings window: navigation pane, page header, pages as cards, footer (see OptionsDlg.h)
//

#include "stdafx.h"
#include "TrafficMonitor.h"
#include "OptionsDlg.h"
#include "FluentControls.h"
#include <windowsx.h>
#include "afxdialogex.h"
#include "DarkModeHelper.h"
#include "AccHelper.h"
#include "IconFont.h"
#include <gdiplus.h>


// COptionsDlg 对话框

IMPLEMENT_DYNAMIC(COptionsDlg, CBaseDialog)

namespace
{
    const UINT_PTR NAV_SUBCLASS_ID{ 0x434B4E56 };
    const UINT_PTR HOST_SUBCLASS_ID{ 0x434B4853 };

    struct NavColors
    {
        COLORREF back;          // pane background (= window background)
        COLORREF text;
        COLORREF secondary;     // page description, "no results"
        COLORREF hover;
        COLORREF selected;
        COLORREF selected_text;
        COLORREF accent;        // selection indicator
    };

    NavColors GetNavColors(bool dark, bool high_contrast)
    {
        if (high_contrast)
        {
            return { ::GetSysColor(COLOR_BTNFACE), ::GetSysColor(COLOR_BTNTEXT), ::GetSysColor(COLOR_BTNTEXT), ::GetSysColor(COLOR_BTNFACE),
                ::GetSysColor(COLOR_HIGHLIGHT), ::GetSysColor(COLOR_HIGHLIGHTTEXT), ::GetSysColor(COLOR_HIGHLIGHTTEXT) };
        }
        // The navigation pane sits on the window background, the pages on the content panel
        const COLORREF back = CTabDlg::GetWindowColor(dark, false);
        if (dark)
            return { back, RGB(0xFF, 0xFF, 0xFF), CTabDlg::GetSecondaryTextColor(true), RGB(0x29, 0x29, 0x29), RGB(0x2D, 0x2D, 0x2D), RGB(0xFF, 0xFF, 0xFF), CTabDlg::GetAccentColor(true) };
        return { back, RGB(0x1A, 0x1A, 0x1A), CTabDlg::GetSecondaryTextColor(false), RGB(0xEE, 0xEE, 0xEE), RGB(0xEA, 0xEA, 0xEA), RGB(0x1A, 0x1A, 0x1A), CTabDlg::GetAccentColor(false) };
    }

    void AddRoundRect(Gdiplus::GraphicsPath& path, const CRect& rc, int radius)
    {
        const Gdiplus::REAL d = static_cast<Gdiplus::REAL>(radius * 2);
        const Gdiplus::REAL l = static_cast<Gdiplus::REAL>(rc.left), t = static_cast<Gdiplus::REAL>(rc.top);
        const Gdiplus::REAL r = static_cast<Gdiplus::REAL>(rc.right), b = static_cast<Gdiplus::REAL>(rc.bottom);
        path.AddArc(l, t, d, d, 180, 90);
        path.AddArc(r - d, t, d, d, 270, 90);
        path.AddArc(r - d, b - d, d, d, 0, 90);
        path.AddArc(l, b - d, d, d, 90, 90);
        path.CloseFigure();
    }

    Gdiplus::Color ToGdiplus(COLORREF color)
    {
        return Gdiplus::Color(GetRValue(color), GetGValue(color), GetBValue(color));
    }
}

COptionsDlg::COptionsDlg(int tab, CWnd* pParent /*=NULL*/)
    : CBaseDialog(IDD_OPTIONS_DIALOG, pParent), m_page_selected{ tab }
{
    // Page table. The first four indices are the old tab indices (callers pass them).
    m_pages[PAGE_MAIN_WND] = { &m_tab1_dlg, IDD_MAIN_WND_SETTINGS_DIALOG, L"TXT_SETTINGS_PAGE_FLOATING", L"TXT_SETTINGS_PAGE_FLOATING_DESC", 0xE737 };
    m_pages[PAGE_TASKBAR] = { &m_tab2_dlg, IDD_TASKBAR_SETTINGS_DIALOG, L"TXT_SETTINGS_PAGE_TASKBAR", L"TXT_SETTINGS_PAGE_TASKBAR_DESC", 0xE75B };
    m_pages[PAGE_RINGS] = { &m_rings_dlg, IDD_RINGS_SETTINGS_DIALOG, L"TXT_SETTINGS_PAGE_RINGS", L"TXT_SETTINGS_PAGE_RINGS_DESC", 0xEB05 };
    m_pages[PAGE_GENERAL] = { &m_tab3_dlg, IDD_GENERAL_SETTINGS_DIALOG, L"TXT_SETTINGS_PAGE_GENERAL", L"TXT_SETTINGS_PAGE_GENERAL_DESC", 0xE713 };
    m_pages[PAGE_NETWORK] = { &m_network_dlg, IDD_NETWORK_USAGE_SETTINGS_DIALOG, L"TXT_SETTINGS_PAGE_NETWORK", L"TXT_SETTINGS_PAGE_NETWORK_DESC", 0xE774 };
    m_pages[PAGE_LOGGING] = { &m_logging_dlg, IDD_LOGGING_SETTINGS_DIALOG, L"TXT_SETTINGS_PAGE_LOGGING", L"TXT_SETTINGS_PAGE_LOGGING_DESC", 0xE9F9 };
    m_pages[PAGE_PLUGINS] = { &m_plugins_dlg, IDD_PLUGINS_SETTINGS_DIALOG, L"TXT_SETTINGS_PAGE_PLUGINS", L"TXT_SETTINGS_PAGE_PLUGINS_DESC", 0xEA86 };
    m_pages[PAGE_ABOUT] = { &m_about_dlg, IDD_ABOUT_SETTINGS_DIALOG, L"TXT_SETTINGS_PAGE_ABOUT", L"TXT_SETTINGS_PAGE_ABOUT_DESC", 0xE946 };
    // Icon tiles: one colour per page (the device colours of the taskbar where a page belongs to one)
    m_pages[PAGE_GENERAL].tile = RGB(0x64, 0x74, 0x8B);
    m_pages[PAGE_TASKBAR].tile = RGB(0x8B, 0x5C, 0xF6);
    m_pages[PAGE_RINGS].tile = RGB(0xE1, 0x1D, 0x48);
    m_pages[PAGE_MAIN_WND].tile = RGB(0x3B, 0x82, 0xF6);
    m_pages[PAGE_NETWORK].tile = RGB(0xF5, 0x9E, 0x0B);
    m_pages[PAGE_LOGGING].tile = RGB(0x10, 0xB9, 0x81);
    m_pages[PAGE_PLUGINS].tile = RGB(0x0E, 0xA5, 0xE9);
    m_pages[PAGE_ABOUT].tile = RGB(0x94, 0xA3, 0xB8);
    const int order[PAGE_COUNT]{ PAGE_GENERAL, PAGE_TASKBAR, PAGE_RINGS, PAGE_MAIN_WND, PAGE_NETWORK, PAGE_LOGGING, PAGE_PLUGINS, PAGE_ABOUT };
    for (int i = 0; i < PAGE_COUNT; i++)
        m_nav_order[i] = order[i];
}

COptionsDlg::~COptionsDlg()
{
}

CString COptionsDlg::GetDialogName() const
{
    if (m_render_test)
        return CString();       // the render test never remembers (nor uses) a window size
    return OPTION_DLG_NAME;
}

void COptionsDlg::DoDataExchange(CDataExchange* pDX)
{
    CBaseDialog::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_SETTINGS_NAV_LIST, m_nav);
    DDX_Control(pDX, IDC_SETTINGS_SEARCH_EDIT, m_search);
}


BEGIN_MESSAGE_MAP(COptionsDlg, CBaseDialog)
    ON_WM_SIZE()
    ON_BN_CLICKED(IDC_APPLY_BUTTON, &COptionsDlg::OnBnClickedApplyButton)
    ON_LBN_SELCHANGE(IDC_SETTINGS_NAV_LIST, &COptionsDlg::OnNavSelChange)
    ON_EN_CHANGE(IDC_SETTINGS_SEARCH_EDIT, &COptionsDlg::OnSearchChange)
    ON_EN_SETFOCUS(IDC_SETTINGS_SEARCH_EDIT, &COptionsDlg::OnSearchFocus)
    ON_EN_KILLFOCUS(IDC_SETTINGS_SEARCH_EDIT, &COptionsDlg::OnSearchFocus)
    ON_WM_DRAWITEM()
    ON_WM_CTLCOLOR()
    ON_WM_ERASEBKGND()
    ON_WM_TIMER()
    ON_REGISTERED_MESSAGE(CTabDlg::WM_SETTINGS_SWITCH_PAGE, &COptionsDlg::OnSwitchPage)
    ON_REGISTERED_MESSAGE(CTabDlg::WM_SETTINGS_SCROLLED, &COptionsDlg::OnPageScrolled)
END_MESSAGE_MAP()


// COptionsDlg 消息处理程序

CTabDlg* COptionsDlg::GetPage(int page) const
{
    if (page < 0 || page >= PAGE_COUNT)
        return nullptr;
    return m_pages[page].dlg;
}

CString COptionsDlg::GetPageTitle(int page) const
{
    if (page < 0 || page >= PAGE_COUNT)
        return CString();
    return m_pages[page].title;
}

BOOL COptionsDlg::OnInitDialog()
{
    CBaseDialog::OnInitDialog();

    // TODO:  在此添加额外的初始化
    SetIcon(theApp.GetMenuIcon(IDI_SETTINGS), FALSE);       // 设置小图标
    SetWindowText(CCommon::LoadText(L"TXT_SETTINGS_WINDOW_TITLE"));
    if (m_render_test)
        ModifyStyleEx(WS_EX_APPWINDOW, WS_EX_TOOLWINDOW);    // no taskbar button for the off-screen render

    // Page names such as "Rings & layout": no mnemonic prefix in the header
    for (UINT id : { IDC_SETTINGS_TITLE_STATIC, IDC_SETTINGS_DESC_STATIC })
    {
        CWnd* pStatic = GetDlgItem(id);
        if (pStatic != nullptr)
            pStatic->ModifyStyle(0, SS_NOPREFIX);
    }
    for (auto& page : m_pages)
    {
        page.title = CCommon::LoadText(page.title_key);
        page.desc = CCommon::LoadText(page.desc_key);
    }

    // Page host: a control parent between the window and the pages (CTabDlg::GetParentWindow is the page's
    // grandparent), placed after the header in the tab order: search -> navigation -> page -> footer buttons
    m_host.CreateEx(WS_EX_CONTROLPARENT, AfxRegisterWndClass(0, ::LoadCursor(NULL, IDC_ARROW)), _T(""),
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(0, 0, 10, 10), this, IDC_SETTINGS_PAGE_HOST);
    // The host shows the content colour where a page does not cover it (while a page glides in)
    ::SetWindowSubclass(m_host.GetSafeHwnd(), HostSubclassProc, HOST_SUBCLASS_ID, reinterpret_cast<DWORD_PTR>(this));
    {
        WNDCLASSW wc{};
        wc.lpfnWndProc = ScrollBarWndProc;
        wc.hInstance = AfxGetInstanceHandle();
        wc.hCursor = ::LoadCursor(NULL, IDC_ARROW);
        wc.lpszClassName = L"CheckIT.OverlayScrollBar";
        ::RegisterClassW(&wc);      // fails harmlessly when already registered
        HWND hBar = ::CreateWindowExW(0, wc.lpszClassName, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, m_host.GetSafeHwnd(), NULL, wc.hInstance, nullptr);
        if (hBar != NULL)
        {
            ::SetWindowLongPtrW(hBar, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            m_scrollbar.Attach(hBar);
        }
    }
    m_no_results_static.Create(CCommon::LoadText(L"TXT_SETTINGS_NO_RESULTS_DESC"),
        WS_CHILD | SS_CENTER | SS_NOPREFIX, CRect(0, 0, 10, 10), this, IDC_STATIC);
    CWnd* pDesc = GetDlgItem(IDC_SETTINGS_DESC_STATIC);
    if (pDesc != nullptr)
        m_host.SetWindowPos(pDesc, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    //创建子对话框
    //The rings page also writes the taskbar page's net_ring_full_scale / displayed items and the general page's
    //temperature unit, so OK / Apply (which copy those pages' data into theApp) keep its changes
    m_rings_dlg.SetLinkedData(&m_tab2_dlg.m_data, &m_tab3_dlg.m_data);
    //The network page edits the general page's connection settings (show all connections, hidden connections)
    m_network_dlg.SetLinkedData(&m_tab3_dlg.m_data);
    const int create_order[PAGE_COUNT]{ PAGE_MAIN_WND, PAGE_TASKBAR, PAGE_RINGS, PAGE_GENERAL, PAGE_NETWORK, PAGE_LOGGING, PAGE_PLUGINS, PAGE_ABOUT };
    int max_page_width = 0;
    for (int index : create_order)
    {
        PageInfo& page = m_pages[index];
        page.dlg->SetCardStyle(true);
        page.dlg->Create(page.template_id, &m_host);
        CRect rect;
        page.dlg->GetWindowRect(rect);
        max_page_width = max(max_page_width, rect.Width());
        page.content_height = max(page.dlg->GetContentHeight(), DPI(40));
        // The dialog manager made the first button of the page its default button: only OK is the default here
        for (CWnd* pChild = page.dlg->GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
        {
            if ((pChild->GetStyle() & BS_TYPEMASK) == BS_DEFPUSHBUTTON)
                pChild->SendMessage(BM_SETSTYLE, BS_PUSHBUTTON, TRUE);
        }
    }

    CreateFonts();
    BuildKeywords();
    CAccHelper::SetName(m_search.GetSafeHwnd(), CCommon::LoadText(L"TXT_SETTINGS_SEARCH"));
    m_search.SetCueBanner(CCommon::LoadText(L"TXT_SETTINGS_SEARCH"), TRUE);
    CAccHelper::SetName(m_nav.GetSafeHwnd(), CCommon::LoadText(L"TXT_SETTINGS_NAV_NAME"));
    // The navigation pane has no frame (Windows 11 Settings)
    m_nav.ModifyStyle(WS_BORDER, 0);
    // The search box is drawn as a rounded field with a magnifier (OnEraseBkgnd); the edit box inside has no frame
    m_search.ModifyStyle(WS_BORDER, 0);
    m_search.ModifyStyleEx(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE, 0, SWP_FRAMECHANGED);
    m_nav.ModifyStyleEx(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE, 0, SWP_FRAMECHANGED);
    ::SetWindowSubclass(m_nav.GetSafeHwnd(), NavSubclassProc, NAV_SUBCLASS_ID, reinterpret_cast<DWORD_PTR>(this));
    // Footer buttons: OK is the accent button
    Fluent::AttachButton(GetDlgItem(IDOK)->GetSafeHwnd(), true);
    Fluent::AttachButton(GetDlgItem(IDCANCEL)->GetSafeHwnd());
    if (GetDlgItem(IDC_APPLY_BUTTON) != nullptr)
        Fluent::AttachButton(GetDlgItem(IDC_APPLY_BUTTON)->GetSafeHwnd());

    // Minimum size: the navigation pane plus the widest page; at least 480 px high. Saved sizes from an older,
    // smaller layout grow to it, a window larger than the work area shrinks to it.
    CRect rc_window, rc_client;
    GetWindowRect(rc_window);
    GetClientRect(rc_client);
    const int frame_cx = rc_window.Width() - rc_client.Width();
    const int frame_cy = rc_window.Height() - rc_client.Height();
    // Narrow windows (laptops, a window snapped to half a small screen) get the compact navigation pane
    const int min_cx = frame_cx + COMPACT_PANE_WIDTH_96 * DPI(96) / 96 + max_page_width + DPI(12);
    const int min_cy = frame_cy + DPI(420);
    SetMinSize(MulDiv(min_cx, 96, DPI(96)), MulDiv(min_cy, 96, DPI(96)));      // in 96 DPI pixels
    MONITORINFO mi{ sizeof(mi) };
    int cx = max(rc_window.Width(), min_cx), cy = max(rc_window.Height(), min_cy);
    if (::GetMonitorInfo(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &mi))
    {
        const CRect work(mi.rcWork);
        cx = min(cx, max(min_cx, work.Width() * 9 / 10));
        cy = min(cy, max(min_cy, work.Height() * 9 / 10));
    }
    if (cx != rc_window.Width() || cy != rc_window.Height())
        SetWindowPos(nullptr, 0, 0, cx, cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

    m_initialized = true;
    FillNav(CString());
    if (m_page_selected < 0 || m_page_selected >= PAGE_COUNT)
        m_page_selected = PAGE_GENERAL;
    LayoutControls();
    const int first_page = m_page_selected;
    m_page_selected = -1;
    SelectPage(first_page);

    // Start with the keyboard focus on the navigation pane (Windows Settings does the same)
    m_nav.SetFocus();
    // The focus outline appears with the first keyboard input (the dialog manager clears UISF_HIDEFOCUS then); opened
    // with the mouse, the selected page shows only the selection pill, as in Windows Settings
    SendMessage(WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
    return FALSE;  // the focus was set
}

void COptionsDlg::CreateFonts()
{
    // Sizes of the Windows 11 type ramp at 96 DPI: page title 28 px semibold, navigation 14 px, glyphs 16 px.
    // They follow the Windows text size setting like the dialog font.
    const int text_scale = GetTextScalePercent();
    auto px = [&](int size) { return -MulDiv(DPI(size), text_scale, 100); };
    CString face = GetDialogFontName();

    m_title_font.DeleteObject();
    m_nav_font.DeleteObject();
    m_nav_font_selected.DeleteObject();
    m_icon_font.DeleteObject();
    LOGFONT lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    // Title: the display optical size of Segoe UI Variable when the dialogs use its text size
    CString title_face = (face == _T("Segoe UI Variable Text")) ? CString(_T("Segoe UI Variable Display")) : face;
    wcsncpy_s(lf.lfFaceName, title_face, _TRUNCATE);
    lf.lfHeight = px(28);
    lf.lfWeight = FW_SEMIBOLD;
    m_title_font.CreateFontIndirect(&lf);

    wcsncpy_s(lf.lfFaceName, face, _TRUNCATE);
    lf.lfHeight = px(14);
    lf.lfWeight = FW_NORMAL;
    m_nav_font.CreateFontIndirect(&lf);
    lf.lfWeight = (face.Find(_T("Segoe UI")) >= 0) ? FW_SEMIBOLD : FW_BOLD;
    m_nav_font_selected.CreateFontIndirect(&lf);

    // Glyphs inside the 26 px icon tiles
    CheckitIconFont::CreateGdiFont(m_icon_font, DPI(16));
    m_fonts_dpi = DPI(96);

    CWnd* pTitle = GetDlgItem(IDC_SETTINGS_TITLE_STATIC);
    if (pTitle != nullptr)
        pTitle->SetFont(&m_title_font, FALSE);
    m_search.SetFont(&m_nav_font, FALSE);
    if (m_no_results_static.GetSafeHwnd() != NULL)
        m_no_results_static.SetFont(&m_nav_font, FALSE);
}

void COptionsDlg::BuildKeywords()
{
    for (auto& page : m_pages)
    {
        CString keywords = page.title + _T('\n') + page.desc;
        if (page.dlg->GetSafeHwnd() != NULL)
        {
            for (CWnd* pChild = page.dlg->GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
            {
                // Controls that are never shown (e.g. the update controls) do not count; hidden group boxes are card headers
                const bool group = ((pChild->GetStyle() & BS_TYPEMASK) == BS_GROUPBOX);
                // (the options of a collapsed "Advanced" card count)
                if (!group && (pChild->GetStyle() & WS_VISIBLE) == 0 && ::GetProp(pChild->GetSafeHwnd(), CTabDlg::ADVANCED_PROP) == NULL)
                    continue;
                CString text;
                pChild->GetWindowText(text);
                if (!text.IsEmpty())
                    keywords += _T('\n') + text;
            }
        }
        keywords.Remove(_T('&'));
        keywords.MakeLower();
        page.keywords = keywords;
    }
}

void COptionsDlg::FillNav(const CString& filter)
{
    CString query = filter;
    query.Trim();
    query.MakeLower();
    m_nav.SetRedraw(FALSE);
    m_nav.ResetContent();
    int selected_item = -1;
    for (int page : m_nav_order)
    {
        //CheckIT ships no plugins: the Plugins page has no entry in the navigation (the page itself still exists)
        if (page == PAGE_PLUGINS && m_page_selected != PAGE_PLUGINS)
            continue;
        if (!query.IsEmpty() && m_pages[page].keywords.Find(query) < 0)
            continue;
        const int item = m_nav.AddString(m_pages[page].title);
        m_nav.SetItemData(item, static_cast<DWORD_PTR>(page));
        if (page == m_page_selected)
            selected_item = item;
    }
    const bool no_results = (m_nav.GetCount() == 0);
    if (no_results)
    {
        const int item = m_nav.AddString(CCommon::LoadText(L"TXT_SETTINGS_NO_RESULTS"));
        m_nav.SetItemData(item, static_cast<DWORD_PTR>(-1));
    }
    m_nav.SetItemHeight(0, DPI(40));
    m_nav.SetCurSel(selected_item);
    m_nav_hot = -1;
    m_nav.SetRedraw(TRUE);
    m_nav.Invalidate();

    if (m_no_results != no_results)
    {
        m_no_results = no_results;
        if (m_host.GetSafeHwnd() != NULL)
            m_host.ShowWindow(no_results ? SW_HIDE : SW_SHOW);
        if (m_no_results_static.GetSafeHwnd() != NULL)
            m_no_results_static.ShowWindow(no_results ? SW_SHOW : SW_HIDE);
        UpdateHeader();
        Invalidate();
    }
}

void COptionsDlg::SetSearchText(const CString& text)
{
    m_search.SetWindowText(text);       // EN_CHANGE filters the navigation pane
}

void COptionsDlg::SelectPage(int page)
{
    if (page < 0 || page >= PAGE_COUNT)
        return;
    const bool changed = (page != m_page_selected);
    if (changed)
    {
        if (m_page_selected >= 0 && m_page_selected < PAGE_COUNT && m_pages[m_page_selected].dlg->GetSafeHwnd() != NULL)
            m_pages[m_page_selected].dlg->ShowWindow(SW_HIDE);
        m_page_selected = page;
        UpdatePageScroll(page);
        // The new page glides up into place (Windows 11 page transition)
        if (m_initialized && IsWindowVisible() && !m_render_test && Fluent::AnimationsEnabled())
        {
            m_pages[page].dlg->SetWindowPos(nullptr, 0, DPI(PAGE_ENTER_OFFSET), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            m_page_enter_start = ::GetTickCount64();
            SetTimer(PAGE_ENTER_TIMER, 10, nullptr);
        }
        m_pages[page].dlg->ShowWindow(SW_SHOW);
        m_pages[page].dlg->OnTabEntered();
    }
    // Selection in the navigation pane (the page may be filtered out by the search)
    int item = -1;
    for (int i = 0; i < m_nav.GetCount(); i++)
    {
        if (static_cast<int>(m_nav.GetItemData(i)) == page)
            item = i;
    }
    if (m_nav.GetCurSel() != item)
    {
        // The selection indicator glides from the old item to the new one
        const int old_item = m_nav.GetCurSel();
        CRect rc_old, rc_new;
        if (old_item >= 0 && item >= 0 && m_nav.GetItemRect(old_item, rc_old) != LB_ERR && m_nav.GetItemRect(item, rc_new) != LB_ERR
            && m_initialized && m_nav.IsWindowVisible() && !m_render_test)
        {
            float from = static_cast<float>(rc_old.CenterPoint().y);
            if (Fluent::IsAnimating(m_nav.GetSafeHwnd(), Fluent::MOVE))
                from = m_bar_from + (m_bar_to - m_bar_from) * Fluent::GetProgress(m_nav.GetSafeHwnd(), Fluent::MOVE);
            m_bar_from = from;
            m_bar_to = static_cast<float>(rc_new.CenterPoint().y);
            m_nav.SetCurSel(item);
            Fluent::Animate(m_nav.GetSafeHwnd(), Fluent::MOVE, 0.f, 1.f, 260);
        }
        else
        {
            m_nav.SetCurSel(item);
        }
    }
    UpdateHeader();
}

void COptionsDlg::UpdateHeader()
{
    if (m_no_results)
    {
        SetDlgItemText(IDC_SETTINGS_TITLE_STATIC, CCommon::LoadText(L"TXT_SETTINGS_NO_RESULTS"));
        SetDlgItemText(IDC_SETTINGS_DESC_STATIC, _T(""));
        return;
    }
    if (m_page_selected < 0 || m_page_selected >= PAGE_COUNT)
        return;
    SetDlgItemText(IDC_SETTINGS_TITLE_STATIC, m_pages[m_page_selected].title);
    SetDlgItemText(IDC_SETTINGS_DESC_STATIC, m_pages[m_page_selected].desc);
}

void COptionsDlg::UpdatePageScroll(int page)
{
    if (page < 0 || page >= PAGE_COUNT || m_host.GetSafeHwnd() == NULL)
        return;
    CTabDlg* pDlg = m_pages[page].dlg;
    if (pDlg->GetSafeHwnd() == NULL)
        return;
    CRect rc_host;
    m_host.GetClientRect(rc_host);
    // The right DPI(12) of the host is the overlay scroll bar's strip
    pDlg->SetWindowPos(nullptr, 0, 0, rc_host.Width() - DPI(12), rc_host.Height(), SWP_NOZORDER | SWP_NOACTIVATE);
    pDlg->SetScrollbarInfo(rc_host.Height(), m_pages[page].content_height - 1);     // nMax is the last pixel
    if (page == m_page_selected)
        UpdateOverlayScrollBar();
}

void COptionsDlg::LayoutControls()
{
    if (!m_initialized)
        return;
    CRect rc;
    GetClientRect(rc);
    const int text_scale = GetTextScalePercent();
    auto ts = [&](int size) { return MulDiv(DPI(size), text_scale, 100); };

    // Navigation pane: full (icons and names, search box) or compact (icons only) when the window is narrow
    m_compact = (rc.Width() < DPI(COMPACT_BELOW_96));
    const int pane_width = m_compact ? DPI(COMPACT_PANE_WIDTH_96) : DPI(248);
    m_pane_width = pane_width;
    const int search_height = max(DPI(32), ts(20) + DPI(12));
    m_search.ShowWindow(m_compact ? SW_HIDE : SW_SHOW);
    m_search_field = m_compact ? CRect() : CRect(DPI(16), DPI(16), pane_width - DPI(12), DPI(16) + search_height);
    m_search.SetWindowPos(nullptr, m_search_field.left + DPI(34), m_search_field.top + DPI(2), m_search_field.Width() - DPI(34) - DPI(8), search_height - DPI(4), SWP_NOZORDER | SWP_NOACTIVATE);
    // Centre the text vertically in the taller edit box (single-line edits draw at the top of their formatting rectangle)
    {
        CRect rc_edit;
        m_search.GetClientRect(rc_edit);
        CClientDC dc(&m_search);
        CFont* pOld = dc.SelectObject(&m_nav_font);
        TEXTMETRIC tm{};
        dc.GetTextMetrics(&tm);
        dc.SelectObject(pOld);
        const int top = max(0, (rc_edit.Height() - static_cast<int>(tm.tmHeight)) / 2);
        CRect rc_format(rc_edit.left, top, rc_edit.right, top + tm.tmHeight);
        m_search.SetRect(rc_format);
    }
    const int nav_top = m_compact ? DPI(16) : DPI(16) + search_height + DPI(12);
    const int nav_left = m_compact ? DPI(6) : DPI(12);
    m_nav.SetWindowPos(nullptr, nav_left, nav_top, pane_width - nav_left - (m_compact ? DPI(10) : DPI(8)), max(DPI(40), rc.bottom - DPI(16) - nav_top), SWP_NOZORDER | SWP_NOACTIVATE);

    // Footer buttons, right-aligned with the right edge of the cards
    const int content_left = pane_width;
    const int content_right = rc.right - DPI(12);
    const int card_right = content_right - DPI(12);
    const int button_height = max(DPI(32), ts(16) + DPI(14));
    const int button_top = rc.bottom - DPI(16) - button_height;
    int x = card_right;
    CClientDC dc(this);
    CFont* pOldFont = dc.SelectObject(GetFont());
    for (UINT id : { IDC_APPLY_BUTTON, IDCANCEL, IDOK })
    {
        CWnd* pButton = GetDlgItem(id);
        if (pButton == nullptr)
            continue;
        CString text;
        pButton->GetWindowText(text);
        text.Remove(_T('&'));
        const int width = max(DPI(96), dc.GetTextExtent(text).cx + DPI(32));
        x -= width;
        pButton->SetWindowPos(nullptr, x, button_top, width, button_height, SWP_NOZORDER | SWP_NOACTIVATE);
        x -= DPI(8);
    }
    dc.SelectObject(pOldFont);

    // Header: page title and description, aligned with the cards (the pages have a 7 DLU margin, ~12 px)
    const int header_left = content_left + DPI(12);
    // Short windows (laptop screens): a smaller title, no description line
    const bool short_window = (rc.Height() < DPI(600));
    const int title_height = short_window ? ts(36) : ts(38);
    const int desc_height = short_window ? 0 : ts(18);
    CWnd* pTitle = GetDlgItem(IDC_SETTINGS_TITLE_STATIC);
    CWnd* pDesc = GetDlgItem(IDC_SETTINGS_DESC_STATIC);
    if (pTitle != nullptr)
        pTitle->SetWindowPos(nullptr, header_left, DPI(14), card_right - header_left, title_height, SWP_NOZORDER | SWP_NOACTIVATE);
    if (pDesc != nullptr)
    {
        pDesc->ShowWindow(short_window ? SW_HIDE : SW_SHOW);
        pDesc->SetWindowPos(nullptr, header_left, DPI(14) + title_height + DPI(2), card_right - header_left, max(1, desc_height), SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // Content pane with the current page (scrolls inside)
    const int host_top = DPI(14) + title_height + DPI(2) + desc_height + (short_window ? DPI(4) : DPI(10));
    const int host_bottom = button_top - DPI(12);
    const int host_w = max(DPI(40), content_right - content_left);
    const int host_h = max(DPI(40), host_bottom - host_top);
    m_host.SetWindowPos(nullptr, content_left, host_top, host_w, host_h, SWP_NOZORDER | SWP_NOACTIVATE);
    if (m_no_results_static.GetSafeHwnd() != NULL)
    {
        const int msg_h = ts(48);
        const int msg_top = host_top + max(DPI(24), (host_h - msg_h) / 3);
        m_no_results_static.SetWindowPos(nullptr, content_left + DPI(24), msg_top, max(DPI(40), host_w - DPI(48)), msg_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    for (int i = 0; i < PAGE_COUNT; i++)
        UpdatePageScroll(i);
    Invalidate();
}

void COptionsDlg::OnApplyTheme()
{
    // The window background behind the navigation pane; the pages sit on the content panel (OnEraseBkgnd).
    // High contrast: the system colours
    if (IsHighContrastTheme())
        SetBackgroundColor(static_cast<COLORREF>(-1), FALSE);
    else
        SetBackgroundColor(CTabDlg::GetWindowColor(IsDarkTheme(), false), FALSE);
    const COLORREF content = CTabDlg::GetCardColors(IsDarkTheme(), IsHighContrastTheme()).page;
    if (m_content_brush.GetSafeHandle() == NULL || m_content_color != content)
    {
        m_content_brush.DeleteObject();
        m_content_brush.CreateSolidBrush(content);
        m_content_color = content;
    }
    const NavColors colors = GetNavColors(IsDarkTheme(), IsHighContrastTheme());
    if (m_bk_brush.GetSafeHandle() == NULL || m_nav_bk_color != colors.back)
    {
        m_bk_brush.DeleteObject();
        m_bk_brush.CreateSolidBrush(colors.back);
        m_nav_bk_color = colors.back;
    }
    if (m_nav.GetSafeHwnd() != NULL)
        m_nav.Invalidate();
}

void COptionsDlg::OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct)
{
    if (nIDCtl != IDC_SETTINGS_NAV_LIST || lpDrawItemStruct == nullptr)
    {
        CBaseDialog::OnDrawItem(nIDCtl, lpDrawItemStruct);
        return;
    }
    const NavColors colors = GetNavColors(IsDarkTheme(), IsHighContrastTheme());
    CDC* pDC = CDC::FromHandle(lpDrawItemStruct->hDC);
    CRect rc(lpDrawItemStruct->rcItem);
    pDC->FillSolidRect(rc, colors.back);
    const int item = static_cast<int>(lpDrawItemStruct->itemID);
    if (item < 0 || item >= m_nav.GetCount())
        return;
    const int page = static_cast<int>(m_nav.GetItemData(item));
    CString text;
    m_nav.GetText(item, text);

    if (page < 0)
    {
        // "No results"
        CRect rc_text(rc);
        rc_text.left += DPI(16);
        CFont* pOld = pDC->SelectObject(&m_nav_font);
        pDC->SetBkMode(TRANSPARENT);
        pDC->SetTextColor(colors.secondary);
        pDC->DrawText(text, rc_text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
        pDC->SelectObject(pOld);
        return;
    }

    const bool selected = (lpDrawItemStruct->itemState & ODS_SELECTED) != 0;
    const bool hot = (item == m_nav_hot);
    const bool focus = (lpDrawItemStruct->itemState & ODS_FOCUS) != 0 && (lpDrawItemStruct->itemState & ODS_NOFOCUSRECT) == 0;
    CRect rc_pill(rc);
    rc_pill.DeflateRect(DPI(4), DPI(2));
    {
        Gdiplus::Graphics graphics(pDC->GetSafeHdc());
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        if (selected || (hot && !IsHighContrastTheme()))
        {
            Gdiplus::GraphicsPath path;
            AddRoundRect(path, rc_pill, DPI(6));
            Gdiplus::SolidBrush brush(ToGdiplus(selected ? colors.selected : colors.hover));
            graphics.FillPath(&brush, &path);
        }
        // The selected page is shown by its fill alone (no accent bar at the left)
        if (focus)
        {
            // Keyboard focus: a 2 px rounded outline in the text colour (high contrast: the highlight text colour)
            Gdiplus::GraphicsPath path;
            CRect rc_focus(rc_pill);
            rc_focus.DeflateRect(1, 1);
            AddRoundRect(path, rc_focus, DPI(6));
            Gdiplus::Pen pen(ToGdiplus(selected ? colors.selected_text : colors.text), static_cast<Gdiplus::REAL>(max(2, DPI(2))));
            graphics.DrawPath(&pen, &path);
        }
    }
    pDC->SetBkMode(TRANSPARENT);
    // Icon: a monochrome Segoe Fluent Icons glyph in the text colour (Windows 11 navigation view), 16 px
    const int icon_box = DPI(20);
    const int icon_left = m_compact ? (rc_pill.CenterPoint().x - icon_box / 2 + DPI(1)) : (rc_pill.left + DPI(14));
    const CRect rc_tile(icon_left, rc_pill.CenterPoint().y - icon_box / 2, icon_left + icon_box, rc_pill.CenterPoint().y - icon_box / 2 + icon_box);
    const bool has_icon_font = CheckitIconFont::HasIconFont() && m_icon_font.GetSafeHandle() != nullptr;
    CFont* pOld = nullptr;
    if (has_icon_font && CheckitIconFont::HasGlyph(m_pages[page].glyph))
    {
        wchar_t glyph[2]{ m_pages[page].glyph, 0 };
        pOld = pDC->SelectObject(&m_icon_font);
        pDC->SetTextColor(selected ? colors.selected_text : colors.text);
        CRect rc_icon(rc_tile);
        pDC->DrawText(glyph, 1, rc_icon, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    }
    // Label (regular weight, as in Windows Settings)
    CFont* pPrev = pDC->SelectObject(&m_nav_font);
    if (pOld == nullptr)
        pOld = pPrev;
    pDC->SetTextColor(selected ? colors.selected_text : colors.text);
    if (m_compact)
    {
        pDC->SelectObject(pOld);
        return;         // icons only
    }
    const int label_left = rc_tile.right + DPI(14);
    CRect rc_text(label_left, rc_pill.top, rc_pill.right - DPI(8), rc_pill.bottom);
    pDC->DrawText(text, rc_text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
    pDC->SelectObject(pOld);
}

CRect COptionsDlg::GetContentPanelRect() const
{
    // From the right edge of the navigation pane to the window edges (only its top-left corner is seen rounded)
    CRect rc;
    GetClientRect(rc);
    return CRect(m_pane_width - DPI(4), DPI(6), rc.right + DPI(16), rc.bottom + DPI(16));
}

LRESULT CALLBACK COptionsDlg::NavSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    COptionsDlg* pThis = reinterpret_cast<COptionsDlg*>(dwRefData);
    switch (uMsg)
    {
    case WM_MOUSEMOVE:
    {
        // Hover highlight
        const DWORD result = static_cast<DWORD>(::SendMessage(hWnd, LB_ITEMFROMPOINT, 0, lParam));
        int hot = (HIWORD(result) == 0) ? static_cast<int>(LOWORD(result)) : -1;
        if (hot >= 0 && static_cast<int>(::SendMessage(hWnd, LB_GETITEMDATA, hot, 0)) < 0)
            hot = -1;
        if (hot != pThis->m_nav_hot)
        {
            RECT rc{};
            if (pThis->m_nav_hot >= 0 && ::SendMessage(hWnd, LB_GETITEMRECT, pThis->m_nav_hot, reinterpret_cast<LPARAM>(&rc)) != LB_ERR)
                ::InvalidateRect(hWnd, &rc, FALSE);
            pThis->m_nav_hot = hot;
            if (hot >= 0 && ::SendMessage(hWnd, LB_GETITEMRECT, hot, reinterpret_cast<LPARAM>(&rc)) != LB_ERR)
                ::InvalidateRect(hWnd, &rc, FALSE);
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hWnd, 0 };
            ::TrackMouseEvent(&tme);
        }
        break;
    }
    case WM_MOUSELEAVE:
        if (pThis->m_nav_hot >= 0)
        {
            RECT rc{};
            if (::SendMessage(hWnd, LB_GETITEMRECT, pThis->m_nav_hot, reinterpret_cast<LPARAM>(&rc)) != LB_ERR)
                ::InvalidateRect(hWnd, &rc, FALSE);
            pThis->m_nav_hot = -1;
        }
        break;
    case WM_ERASEBKGND:
    {
        // The area below the last item
        RECT rc{};
        ::GetClientRect(hWnd, &rc);
        const NavColors colors = GetNavColors(pThis->IsDarkTheme(), pThis->IsHighContrastTheme());
        HBRUSH hBrush = ::CreateSolidBrush(colors.back);
        ::FillRect(reinterpret_cast<HDC>(wParam), &rc, hBrush);
        ::DeleteObject(hBrush);
        return TRUE;
    }
    case WM_NCDESTROY:
        ::RemoveWindowSubclass(hWnd, NavSubclassProc, uIdSubclass);
        break;
    }
    return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK COptionsDlg::HostSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    COptionsDlg* pThis = reinterpret_cast<COptionsDlg*>(dwRefData);
    if (uMsg == WM_ERASEBKGND)
    {
        RECT rc{};
        ::GetClientRect(hWnd, &rc);
        const COLORREF color = pThis->IsHighContrastTheme() ? ::GetSysColor(COLOR_BTNFACE) : CTabDlg::GetCardColors(pThis->IsDarkTheme(), false).page;
        HBRUSH hBrush = ::CreateSolidBrush(color);
        ::FillRect(reinterpret_cast<HDC>(wParam), &rc, hBrush);
        ::DeleteObject(hBrush);
        return TRUE;
    }
    if (uMsg == WM_NCDESTROY)
        ::RemoveWindowSubclass(hWnd, HostSubclassProc, uIdSubclass);
    return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void COptionsDlg::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == PAGE_ENTER_TIMER)
    {
        const double t = min(1.0, static_cast<double>(::GetTickCount64() - m_page_enter_start) / 220.0);
        const double e = 1.0 - std::pow(1.0 - t, 3.0);
        const int offset = static_cast<int>(std::lround(DPI(PAGE_ENTER_OFFSET) * (1.0 - e)));
        CTabDlg* pPage = GetPage(m_page_selected);
        if (pPage != nullptr && pPage->GetSafeHwnd() != NULL)
            pPage->SetWindowPos(nullptr, 0, offset, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (t >= 1.0)
            KillTimer(PAGE_ENTER_TIMER);
        return;
    }
    CBaseDialog::OnTimer(nIDEvent);
}

void COptionsDlg::OnNavSelChange()
{
    const int item = m_nav.GetCurSel();
    if (item < 0)
        return;
    const int page = static_cast<int>(m_nav.GetItemData(item));
    if (page < 0)
    {
        SelectPage(m_page_selected);    // "No results" is not a page: restore the selection
        return;
    }
    SelectPage(page);
}

void COptionsDlg::OnSearchChange()
{
    CString text;
    m_search.GetWindowText(text);
    FillNav(text);
}

LRESULT COptionsDlg::OnSwitchPage(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    // The pages listed in the navigation pane (a search may hide some), in order
    std::vector<int> pages;
    for (int i = 0; i < m_nav.GetCount(); i++)
    {
        const int page = static_cast<int>(m_nav.GetItemData(i));
        if (page >= 0)
            pages.push_back(page);
    }
    if (pages.empty())
        pages.assign(m_nav_order, m_nav_order + PAGE_COUNT);
    const int count = static_cast<int>(pages.size());
    auto iter = std::find(pages.begin(), pages.end(), m_page_selected);
    int index = (iter == pages.end()) ? -1 : static_cast<int>(iter - pages.begin());
    if (wParam != 0)
        index = (index < 0) ? count - 1 : (index + count - 1) % count;
    else
        index = (index + 1) % count;
    // The focused control may be on the page that is hidden now: move the focus to the navigation pane
    HWND hFocus = ::GetFocus();
    SelectPage(pages[static_cast<size_t>(index)]);
    if (hFocus == NULL || !::IsWindowVisible(hFocus))
        GotoDlgCtrl(&m_nav);
    return 1;
}

HBRUSH COptionsDlg::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    const HWND hWnd = (pWnd != nullptr) ? pWnd->GetSafeHwnd() : NULL;
    if (hWnd != NULL && hWnd == m_search.GetSafeHwnd() && !IsHighContrastTheme())
    {
        COLORREF fill{}, border{}, glyph{};
        GetFieldColors(fill, border, glyph);
        if (m_field_brush.GetSafeHandle() == NULL || m_field_color != fill)
        {
            m_field_brush.DeleteObject();
            m_field_brush.CreateSolidBrush(fill);
            m_field_color = fill;
        }
        pDC->SetBkColor(fill);
        pDC->SetTextColor(IsDarkTheme() ? RGB(0xFF, 0xFF, 0xFF) : RGB(0x1A, 0x1A, 0x1A));
        return static_cast<HBRUSH>(m_field_brush.GetSafeHandle());
    }
    if (hWnd != NULL && hWnd == m_nav.GetSafeHwnd() && m_bk_brush.GetSafeHandle() != NULL)
    {
        // The owner-drawn navigation pane: the window background (CBaseDialog keeps owner-drawn lists light)
        pDC->SetBkColor(m_nav_bk_color);
        return static_cast<HBRUSH>(m_bk_brush.GetSafeHandle());
    }
    HBRUSH hbr = CBaseDialog::OnCtlColor(pDC, pWnd, nCtlColor);
    if (hWnd != NULL && (::GetDlgCtrlID(hWnd) == IDC_SETTINGS_DESC_STATIC || hWnd == m_no_results_static.GetSafeHwnd()) && !IsHighContrastTheme())
        pDC->SetTextColor(GetNavColors(IsDarkTheme(), false).secondary);
    // The page header, the "no results" text and the footer buttons sit on the content panel
    if (hWnd != NULL && !IsHighContrastTheme() && m_content_brush.GetSafeHandle() != NULL)
    {
        const int id = ::GetDlgCtrlID(hWnd);
        if (id == IDC_SETTINGS_TITLE_STATIC || id == IDC_SETTINGS_DESC_STATIC || hWnd == m_no_results_static.GetSafeHwnd()
            || id == IDOK || id == IDCANCEL || id == IDC_APPLY_BUTTON)
        {
            pDC->SetBkColor(m_content_color);
            return static_cast<HBRUSH>(m_content_brush.GetSafeHandle());
        }
    }
    return hbr;
}

BOOL COptionsDlg::OnEraseBkgnd(CDC* pDC)
{
    BOOL result = CBaseDialog::OnEraseBkgnd(pDC);
    // The content panel: lighter than the window, rounded top-left corner, a 1 px border
    const CTabDlg::CardColors colors = CTabDlg::GetCardColors(IsDarkTheme(), IsHighContrastTheme());
    const CRect rc_panel = GetContentPanelRect();
    Gdiplus::Graphics graphics(pDC->GetSafeHdc());
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    Gdiplus::GraphicsPath path;
    AddRoundRect(path, rc_panel, DPI(8));
    if (!IsHighContrastTheme())
    {
        Gdiplus::SolidBrush brush(ToGdiplus(colors.page));
        graphics.FillPath(&brush, &path);
    }
    const COLORREF line = IsHighContrastTheme() ? ::GetSysColor(COLOR_WINDOWTEXT) : (IsDarkTheme() ? RGB(0x1C, 0x1C, 0x1C) : RGB(0xE5, 0xE5, 0xE5));
    Gdiplus::Pen pen(ToGdiplus(line), 1.f);
    graphics.DrawPath(&pen, &path);
    // The search field: rounded, a magnifier on the left, an accent line at the bottom while it has the focus
    if (!m_search_field.IsRectEmpty())
    {
        COLORREF fill{}, border{}, glyph_color{};
        GetFieldColors(fill, border, glyph_color);
        Gdiplus::GraphicsPath field;
        AddRoundRect(field, m_search_field, DPI(5));
        if (!IsHighContrastTheme())
        {
            Gdiplus::SolidBrush brush(ToGdiplus(fill));
            graphics.FillPath(&brush, &field);
        }
        Gdiplus::Pen field_pen(ToGdiplus(border), 1.f);
        graphics.DrawPath(&field_pen, &field);
        if (::GetFocus() == m_search.GetSafeHwnd())
        {
            const int w = max(2, DPI(2));
            CRect rc_line(m_search_field.left + DPI(4), m_search_field.bottom - w, m_search_field.right - DPI(4), m_search_field.bottom);
            Gdiplus::GraphicsPath line_path;
            AddRoundRect(line_path, rc_line, w / 2);
            Gdiplus::SolidBrush accent(ToGdiplus(IsHighContrastTheme() ? ::GetSysColor(COLOR_HIGHLIGHT) : CTabDlg::GetAccentColor(IsDarkTheme())));
            graphics.FillPath(&accent, &line_path);
        }
        if (CheckitIconFont::HasIconFont() && m_icon_font.GetSafeHandle() != NULL && CheckitIconFont::HasGlyph(0xE721))
        {
            CRect rc_glyph(m_search_field.left + DPI(4), m_search_field.top, m_search_field.left + DPI(32), m_search_field.bottom);
            CFont* pOld = pDC->SelectObject(&m_icon_font);
            pDC->SetBkMode(TRANSPARENT);
            pDC->SetTextColor(glyph_color);
            const wchar_t glyph[2]{ 0xE721, 0 };
            pDC->DrawText(glyph, 1, rc_glyph, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
            pDC->SelectObject(pOld);
        }
    }
    // A divider above the footer buttons
    CWnd* pOk = GetDlgItem(IDOK);
    if (pOk != nullptr)
    {
        CRect rc_ok;
        pOk->GetWindowRect(rc_ok);
        ScreenToClient(rc_ok);
        CRect rc;
        GetClientRect(rc);
        pDC->FillSolidRect(rc_panel.left + DPI(24), rc_ok.top - DPI(12), rc.right - DPI(24) - (rc_panel.left + DPI(24)), 1, line);
    }
    return result;
}


void COptionsDlg::OnOK()
{
    // TODO: 在此添加专用代码和/或调用基类
    m_tab1_dlg.OnOK();
    m_tab2_dlg.OnOK();
    m_rings_dlg.OnOK();
    m_network_dlg.OnOK();
    m_tab3_dlg.OnOK();
    m_logging_dlg.OnOK();
    m_plugins_dlg.OnOK();
    m_about_dlg.OnOK();

    CBaseDialog::OnOK();
}


void COptionsDlg::OnSize(UINT nType, int cx, int cy)
{
    CBaseDialog::OnSize(nType, cx, cy);

    // TODO: 在此处添加消息处理程序代码
    if (nType != SIZE_MINIMIZED)
        LayoutControls();
}


void COptionsDlg::OnCancel()
{
    // TODO: 在此添加专用代码和/或调用基类
    m_tab3_dlg.OnCancel();
    m_rings_dlg.RestoreOnCancel();      //undo the live preview of the rings page

    CBaseDialog::OnCancel();
}


void COptionsDlg::OnBnClickedApplyButton()
{
    m_tab2_dlg.SaveColorSettingToDefaultStyle();
    m_rings_dlg.ApplyPendingEdit();
    ::SendMessage(theApp.m_pMainWnd->GetSafeHwnd(), WM_SETTINGS_APPLIED, (WPARAM)this, 0);
    for (const auto& page : m_pages)
    {
        page.dlg->OnSettingsApplied();
    }
}


BOOL COptionsDlg::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN)
    {
        const bool ctrl = (GetKeyState(VK_CONTROL) < 0);
        const bool alt = (GetKeyState(VK_MENU) < 0);
        // Ctrl+Tab / Ctrl+Shift+Tab / Ctrl+PgDn / Ctrl+PgUp: next / previous page (the pages forward these themselves)
        if (ctrl && !alt && (pMsg->wParam == VK_TAB || pMsg->wParam == VK_NEXT || pMsg->wParam == VK_PRIOR))
        {
            const bool backward = (pMsg->wParam == VK_PRIOR) || (pMsg->wParam == VK_TAB && GetKeyState(VK_SHIFT) < 0);
            OnSwitchPage(backward ? 1 : 0, 0);
            return TRUE;
        }
        // Search box: Enter opens the first result, Down moves to the results, Esc clears the search
        if (pMsg->hwnd == m_search.GetSafeHwnd())
        {
            if (pMsg->wParam == VK_RETURN || pMsg->wParam == VK_DOWN)
            {
                if (m_nav.GetCount() > 0 && static_cast<int>(m_nav.GetItemData(0)) >= 0)
                {
                    if (pMsg->wParam == VK_RETURN || m_nav.GetCurSel() < 0)
                    {
                        m_nav.SetCurSel(0);
                        OnNavSelChange();
                    }
                    GotoDlgCtrl(&m_nav);
                }
                return TRUE;
            }
            if (pMsg->wParam == VK_ESCAPE && m_search.GetWindowTextLength() > 0)
            {
                m_search.SetWindowText(_T(""));
                return TRUE;
            }
        }
    }

    return CBaseDialog::PreTranslateMessage(pMsg);
}

void COptionsDlg::GetFieldColors(COLORREF& fill, COLORREF& border, COLORREF& glyph) const
{
    if (IsHighContrastTheme())
    {
        fill = ::GetSysColor(COLOR_WINDOW);
        border = glyph = ::GetSysColor(COLOR_WINDOWTEXT);
        return;
    }
    const bool focused = (::GetFocus() == m_search.GetSafeHwnd());
    if (IsDarkTheme())
    {
        fill = focused ? RGB(0x1F, 0x1F, 0x1F) : RGB(0x2D, 0x2D, 0x2D);
        border = RGB(0x3A, 0x3A, 0x3A);
        glyph = RGB(0xC8, 0xC8, 0xC8);
    }
    else
    {
        fill = RGB(0xFF, 0xFF, 0xFF);
        border = RGB(0xE1, 0xE1, 0xE1);
        glyph = RGB(0x5F, 0x5F, 0x5F);
    }
}

void COptionsDlg::OnSearchFocus()
{
    // Field colour and the accent line change with the focus
    CRect rc(m_search_field);
    rc.InflateRect(DPI(2), DPI(2));
    InvalidateRect(rc, TRUE);
    m_search.Invalidate();
}

/////////////////////////////////////////////////////////////////////////////
// Overlay scroll bar

LRESULT COptionsDlg::OnPageScrolled(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    CTabDlg* pPage = GetPage(m_page_selected);
    if (pPage != nullptr && reinterpret_cast<HWND>(lParam) == pPage->GetSafeHwnd())
        UpdateOverlayScrollBar();
    return 0;
}

void COptionsDlg::UpdateOverlayScrollBar()
{
    if (m_scrollbar.GetSafeHwnd() == NULL || m_host.GetSafeHwnd() == NULL)
        return;
    CRect rc_host;
    m_host.GetClientRect(rc_host);
    const int width = DPI(12);
    m_scrollbar.SetWindowPos(&CWnd::wndTop, rc_host.right - width, 0, width, rc_host.Height(), SWP_NOACTIVATE | SWP_SHOWWINDOW);
    m_scrollbar.Invalidate(FALSE);
}

bool COptionsDlg::GetThumbRect(CRect& rc_thumb, SCROLLINFO& si)
{
    CTabDlg* pPage = GetPage(m_page_selected);
    if (pPage == nullptr || pPage->GetSafeHwnd() == NULL || m_no_results)
        return false;
    if (!pPage->GetVScrollInfo(si))
        return false;
    const int range = si.nMax - si.nMin + 1;
    if (si.nPage == 0 || range <= static_cast<int>(si.nPage))
        return false;
    CRect rc;
    m_scrollbar.GetClientRect(rc);
    const int track_top = rc.top + DPI(6), track_bottom = rc.bottom - DPI(6);
    const int track = max(1, track_bottom - track_top);
    const int thumb_h = max(DPI(28), MulDiv(track, static_cast<int>(si.nPage), range));
    const int max_pos = range - static_cast<int>(si.nPage);
    const int pos = (m_sb_drag_offset >= 0 && si.nTrackPos >= 0) ? si.nPos : si.nPos;
    const int top = track_top + (max_pos > 0 ? MulDiv(track - thumb_h, pos - si.nMin, max_pos) : 0);
    rc_thumb = CRect(rc.left, top, rc.right, top + thumb_h);
    return true;
}

LRESULT CALLBACK COptionsDlg::ScrollBarWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    COptionsDlg* pThis = reinterpret_cast<COptionsDlg*>(::GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    if (pThis == nullptr)
        return ::DefWindowProcW(hWnd, uMsg, wParam, lParam);
    CTabDlg* pPage = pThis->GetPage(pThis->m_page_selected);
    switch (uMsg)
    {
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(hWnd, &ps);
        CRect rc;
        ::GetClientRect(hWnd, rc);
        CDC* pTarget = CDC::FromHandle(hdc);
        CDC mem;
        mem.CreateCompatibleDC(pTarget);
        CBitmap bitmap;
        bitmap.CreateCompatibleBitmap(pTarget, max(1, rc.Width()), max(1, rc.Height()));
        CBitmap* pOld = mem.SelectObject(&bitmap);
        const bool dark = pThis->IsDarkTheme(), hc = pThis->IsHighContrastTheme();
        const COLORREF back = hc ? ::GetSysColor(COLOR_BTNFACE) : CTabDlg::GetCardColors(dark, false).page;
        mem.FillSolidRect(rc, back);
        CRect rc_thumb;
        SCROLLINFO si{};
        if (pThis->GetThumbRect(rc_thumb, si))
        {
            // Idle: a 2 px line; under the mouse or while dragging: a 6 px rounded thumb on a faint track
            const float hot = (pThis->m_sb_drag_offset >= 0) ? 1.f : Fluent::GetProgress(hWnd, Fluent::HOT);
            const float w = static_cast<float>(pThis->DPI(2)) + static_cast<float>(pThis->DPI(4)) * hot;
            const float right = static_cast<float>(rc.right) - static_cast<float>(pThis->DPI(3));
            const COLORREF thumb = hc ? ::GetSysColor(COLOR_BTNTEXT) : (dark ? RGB(0x9E, 0x9E, 0x9E) : RGB(0x86, 0x86, 0x86));
            Gdiplus::Graphics graphics(mem.GetSafeHdc());
            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            if (hot > 0.f && !hc)
            {
                Gdiplus::GraphicsPath track;
                Fluent::AddRoundRect(track, right - w - 1.f, static_cast<float>(pThis->DPI(4)), right + 1.f, static_cast<float>(rc.bottom - pThis->DPI(4)), (w + 2.f) / 2.f);
                Gdiplus::SolidBrush track_brush(Fluent::ToGdiplus(dark ? RGB(0xFF, 0xFF, 0xFF) : RGB(0, 0, 0), static_cast<BYTE>(12.f * hot)));
                graphics.FillPath(&track_brush, &track);
            }
            Gdiplus::GraphicsPath path;
            Fluent::AddRoundRect(path, right - w, static_cast<float>(rc_thumb.top), right, static_cast<float>(rc_thumb.bottom), w / 2.f);
            Gdiplus::SolidBrush brush(Fluent::ToGdiplus(thumb, static_cast<BYTE>(150.f + 90.f * hot)));
            graphics.FillPath(&brush, &path);
        }
        pTarget->BitBlt(0, 0, rc.Width(), rc.Height(), &mem, 0, 0, SRCCOPY);
        mem.SelectObject(pOld);
        ::EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hWnd, 0 };
        ::TrackMouseEvent(&tme);
        Fluent::SetTarget(hWnd, Fluent::HOT, 1.f, 140);
        if (pThis->m_sb_drag_offset >= 0 && pPage != nullptr)
        {
            CRect rc_thumb, rc;
            SCROLLINFO si{};
            ::GetClientRect(hWnd, rc);
            if (pThis->GetThumbRect(rc_thumb, si))
            {
                const int track_top = rc.top + pThis->DPI(6), track = max(1, rc.Height() - pThis->DPI(12)) - rc_thumb.Height();
                const int max_pos = si.nMax - si.nMin + 1 - static_cast<int>(si.nPage);
                const int y = GET_Y_LPARAM(lParam) - pThis->m_sb_drag_offset - track_top;
                const int pos = si.nMin + (track > 0 ? MulDiv(max(0, min(track, y)), max_pos, track) : 0);
                pPage->SendMessage(WM_VSCROLL, MAKEWPARAM(SB_THUMBTRACK, pos), 0);
                ::InvalidateRect(hWnd, NULL, FALSE);
            }
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (pThis->m_sb_drag_offset < 0)
            Fluent::SetTarget(hWnd, Fluent::HOT, 0.f, 260);
        return 0;
    case WM_LBUTTONDOWN:
    {
        CRect rc_thumb;
        SCROLLINFO si{};
        if (pPage != nullptr && pThis->GetThumbRect(rc_thumb, si))
        {
            const int y = GET_Y_LPARAM(lParam);
            if (y >= rc_thumb.top && y < rc_thumb.bottom)
            {
                pThis->m_sb_drag_offset = y - rc_thumb.top;
                ::SetCapture(hWnd);
            }
            else
            {
                pPage->SendMessage(WM_VSCROLL, MAKEWPARAM(y < rc_thumb.top ? SB_PAGEUP : SB_PAGEDOWN, 0), 0);
            }
        }
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (pThis->m_sb_drag_offset >= 0)
        {
            pThis->m_sb_drag_offset = -1;
            if (::GetCapture() == hWnd)
                ::ReleaseCapture();
            Fluent::SetTarget(hWnd, Fluent::HOT, 0.f, 260);
            ::InvalidateRect(hWnd, NULL, FALSE);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (pPage != nullptr)
            return pPage->SendMessage(WM_MOUSEWHEEL, wParam, lParam);
        return 0;
    case WM_NCDESTROY:
        ::SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0);
        break;
    }
    return ::DefWindowProcW(hWnd, uMsg, wParam, lParam);
}
