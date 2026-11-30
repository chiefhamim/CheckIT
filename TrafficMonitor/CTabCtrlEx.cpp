// CTabCtrlEx.cpp: 实现文件
//

#include "stdafx.h"
#include "CTabCtrlEx.h"
#include "DarkModeHelper.h"
#include "DllFunctions.h"


// CTabCtrlEx

IMPLEMENT_DYNAMIC(CTabCtrlEx, CTabCtrl)

CTabCtrlEx::CTabCtrlEx()
{

}

CTabCtrlEx::~CTabCtrlEx()
{
}

void CTabCtrlEx::AddWindow(CWnd* pWnd, LPCTSTR lable_text)
{
	if (pWnd == nullptr || pWnd->GetSafeHwnd() == NULL)
		return;

    InsertItem(m_tab_list.size(), lable_text, m_tab_list.size());

	pWnd->SetParent(this);
	pWnd->MoveWindow(m_tab_rect);

	m_tab_list.push_back(pWnd);
}

void CTabCtrlEx::SetCurTab(int index)
{
    if (index < 0 || index >= static_cast<int>(m_tab_list.size()))
        index = 0;
	SetCurSel(index);

	int tab_size = m_tab_list.size();
	for (int i = 0; i < tab_size; i++)
	{
		if (i == index)
		{
			m_tab_list[i]->ShowWindow(SW_SHOW);
			// When the page was selected from the keyboard (arrow keys / Ctrl+Tab while the tab strip
			// has the focus), keep the focus on the tab strip as standard property sheets do.
			bool keyboard_on_tab_strip = (GetFocus() == this && GetKeyState(VK_LBUTTON) >= 0);
			if (!keyboard_on_tab_strip)
				m_tab_list[i]->SetFocus();
		}
		else
		{
			m_tab_list[i]->ShowWindow(SW_HIDE);
		}
	}
}

CWnd* CTabCtrlEx::GetCurrentTab()
{
    int cur_tab_index = GetCurSel();
    if (cur_tab_index >= 0 && cur_tab_index < m_tab_list.size())
    {
        return m_tab_list[cur_tab_index];
    }
    return nullptr;
}

void CTabCtrlEx::AdjustTabWindowSize()
{
    CalSubWindowSize();
    for (size_t i{}; i < m_tab_list.size(); i++)
    {
        m_tab_list[i]->MoveWindow(m_tab_rect);
    }
}

void CTabCtrlEx::CalSubWindowSize()
{
    GetClientRect(m_tab_rect);
    CRect rc_temp = m_tab_rect;
    AdjustRect(FALSE, rc_temp);
    int margin = rc_temp.left - m_tab_rect.left;
    CRect rcTabItem;
    GetItemRect(0, rcTabItem);
    m_tab_rect.top += rcTabItem.Height() + margin;
    m_tab_rect.left += margin;
    m_tab_rect.bottom -= margin;
    m_tab_rect.right -= margin;
}


BEGIN_MESSAGE_MAP(CTabCtrlEx, CTabCtrl)
	ON_NOTIFY_REFLECT(TCN_SELCHANGE, &CTabCtrlEx::OnTcnSelchange)
    ON_WM_SIZE()
END_MESSAGE_MAP()



// CTabCtrlEx 消息处理程序




void CTabCtrlEx::OnTcnSelchange(NMHDR *pNMHDR, LRESULT *pResult)
{
	// TODO: 在此添加控件通知处理程序代码
	int tab_selected = GetCurSel();
	SetCurTab(tab_selected);

	*pResult = 0;
}


void CTabCtrlEx::PreSubclassWindow()
{
	// TODO: 在此添加专用代码和/或调用基类

	//计算子窗口的位置
    CalSubWindowSize();

	CTabCtrl::PreSubclassWindow();
}


void CTabCtrlEx::OnSize(UINT nType, int cx, int cy)
{
    CTabCtrl::OnSize(nType, cx, cy);

    // TODO: 在此处添加消息处理程序代码
    AdjustTabWindowSize();
}


namespace
{
    bool IsWindowOfClass(HWND hWnd, const wchar_t* class_name)
    {
        wchar_t buff[32]{};
        ::GetClassNameW(hWnd, buff, static_cast<int>(_countof(buff)));
        return _wcsicmp(buff, class_name) == 0;
    }

    // The visible page dialog inside the tab control
    HWND FindVisiblePage(HWND hTab)
    {
        for (HWND hChild = ::GetWindow(hTab, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
        {
            if (::IsWindowVisible(hChild) && IsWindowOfClass(hChild, L"#32770"))
                return hChild;
        }
        return NULL;
    }

    // The direct child of hParent that is (or contains) hWnd, e.g. the combo box for its edit
    HWND GetDirectChild(HWND hParent, HWND hWnd)
    {
        while (hWnd != NULL && ::GetParent(hWnd) != hParent)
            hWnd = ::GetParent(hWnd);
        return hWnd;
    }

    // Move the focus like the dialog manager does (selects edit text, updates the default button)
    void FocusDialogControl(HWND hDlg, HWND hCtrl)
    {
        ::SendMessage(hDlg, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(hCtrl), TRUE);
    }
}

bool CTabCtrlEx::HandleTabNavigation(HWND hTab, const MSG* pMsg)
{
    if (pMsg == nullptr || pMsg->message != WM_KEYDOWN || hTab == NULL || !::IsWindow(hTab))
        return false;
    if (pMsg->wParam != VK_TAB && pMsg->wParam != VK_NEXT && pMsg->wParam != VK_PRIOR)
        return false;
    if (!IsWindowOfClass(hTab, WC_TABCONTROLW))
        return false;
    const bool ctrl = (GetKeyState(VK_CONTROL) < 0);
    const bool shift = (GetKeyState(VK_SHIFT) < 0);
    const bool alt = (GetKeyState(VK_MENU) < 0);
    if (alt)
        return false;
    HWND hDlg = ::GetParent(hTab);
    HWND hFocus = ::GetFocus();
    if (hDlg == NULL || hFocus == NULL || !::IsChild(hDlg, hFocus))
        return false;

    // Ctrl+Tab / Ctrl+Shift+Tab / Ctrl+PgDn / Ctrl+PgUp: switch pages
    if (ctrl)
    {
        int count = TabCtrl_GetItemCount(hTab);
        if (count <= 1)
            return false;
        bool backward = (pMsg->wParam == VK_PRIOR) || (pMsg->wParam == VK_TAB && shift);
        int cur = TabCtrl_GetCurSel(hTab);
        int next = (cur + (backward ? count - 1 : 1)) % count;
        // Notify the owner exactly like a click on the tab strip would
        NMHDR nmhdr{};
        nmhdr.hwndFrom = hTab;
        nmhdr.idFrom = static_cast<UINT_PTR>(::GetDlgCtrlID(hTab));
        nmhdr.code = TCN_SELCHANGING;
        if (::SendMessage(hDlg, WM_NOTIFY, nmhdr.idFrom, reinterpret_cast<LPARAM>(&nmhdr)) != 0)
            return true;    // the owner refused the change
        TabCtrl_SetCurSel(hTab, next);
        nmhdr.code = TCN_SELCHANGE;
        ::SendMessage(hDlg, WM_NOTIFY, nmhdr.idFrom, reinterpret_cast<LPARAM>(&nmhdr));
        return true;
    }

    if (pMsg->wParam != VK_TAB)
        return false;
    HWND hPage = FindVisiblePage(hTab);
    if (hPage == NULL)
        return false;
    HWND hFirst = ::GetNextDlgTabItem(hPage, NULL, FALSE);
    HWND hLast = ::GetNextDlgTabItem(hPage, NULL, TRUE);

    // Focus inside the page: leave the page at its first/last tab stop
    if (::IsChild(hPage, hFocus))
    {
        HWND hFocusChild = GetDirectChild(hPage, hFocus);
        if (!shift && hFocusChild == hLast)
        {
            HWND hNext = ::GetNextDlgTabItem(hDlg, hTab, FALSE);
            if (hNext != NULL && hNext != hTab)
            {
                FocusDialogControl(hDlg, hNext);
                return true;
            }
        }
        else if (shift && hFocusChild == hFirst && (::GetWindowLong(hTab, GWL_STYLE) & WS_TABSTOP))
        {
            FocusDialogControl(hDlg, hTab);
            return true;
        }
        return false;   // move inside the page: the page's own dialog manager handles it
    }

    // Focus on the tab strip: Tab enters the page
    if (hFocus == hTab)
    {
        if (!shift && hFirst != NULL)
        {
            FocusDialogControl(hPage, hFirst);
            return true;
        }
        return false;
    }

    // Focus on another control of the owner dialog: Shift+Tab onto the tab strip enters the page from its end
    HWND hFocusChild = GetDirectChild(hDlg, hFocus);
    if (shift && hFocusChild != NULL && hLast != NULL && ::GetNextDlgTabItem(hDlg, hFocusChild, TRUE) == hTab)
    {
        FocusDialogControl(hPage, hLast);
        return true;
    }
    return false;
}


/////////////////////////////////////////////////////////////////////////////
// Dark mode painting of the tab strip

namespace
{
    const UINT_PTR DARK_TAB_SUBCLASS_ID{ 0x544D5442 };

    int ScaleForTab(HWND hTab, int pixel)
    {
        UINT dpi = CDllFunctions::GetWindowDpi(hTab);
        if (dpi == 0)
            dpi = 96;
        return MulDiv(pixel, static_cast<int>(dpi), 96);
    }

    void FillSolid(HDC hdc, const RECT& rc, COLORREF color)
    {
        COLORREF old_color = ::SetBkColor(hdc, color);
        ::ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc, nullptr, 0, nullptr);
        ::SetBkColor(hdc, old_color);
    }

    void PaintDarkTabControl(HWND hTab, HDC hdc)
    {
        const CDarkModeHelper::Palette& palette = CDarkModeHelper::GetDarkPalette();
        RECT rc_client{};
        ::GetClientRect(hTab, &rc_client);
        const int width = rc_client.right - rc_client.left;
        const int height = rc_client.bottom - rc_client.top;
        if (width <= 0 || height <= 0)
            return;

        // Double buffered
        HDC hMemDC = ::CreateCompatibleDC(hdc);
        HBITMAP hBitmap = ::CreateCompatibleBitmap(hdc, width, height);
        HGDIOBJ old_bitmap = ::SelectObject(hMemDC, hBitmap);

        // Owner dialog background around the tabs
        FillSolid(hMemDC, rc_client, palette.dialog_bg);

        const int item_count = TabCtrl_GetItemCount(hTab);
        const int cur_sel = TabCtrl_GetCurSel(hTab);
        RECT rc_pane{ rc_client };
        for (int i = 0; i < item_count; i++)
        {
            RECT rc_item{};
            if (TabCtrl_GetItemRect(hTab, i, &rc_item) && rc_item.bottom > rc_pane.top)
                rc_pane.top = rc_item.bottom;
        }

        // Page area with a 1 px border
        HBRUSH hBorderBrush = ::CreateSolidBrush(palette.border);
        FillSolid(hMemDC, rc_pane, palette.content_bg);
        ::FrameRect(hMemDC, &rc_pane, hBorderBrush);

        // Tabs
        HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hTab, WM_GETFONT, 0, 0));
        HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(hMemDC, hFont) : NULL;
        ::SetBkMode(hMemDC, TRANSPARENT);
        HIMAGELIST hImageList = TabCtrl_GetImageList(hTab);
        const LRESULT ui_state = ::SendMessage(hTab, WM_QUERYUISTATE, 0, 0);
        const UINT prefix_flag = (ui_state & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0;
        const bool show_focus = (::GetFocus() == hTab) && !(ui_state & UISF_HIDEFOCUS);
        const int accent_height = ScaleForTab(hTab, 2);
        const int icon_gap = ScaleForTab(hTab, 4);
        for (int i = 0; i < item_count; i++)
        {
            RECT rc_item{};
            if (!TabCtrl_GetItemRect(hTab, i, &rc_item))
                continue;
            const bool selected = (i == cur_sel);
            if (selected)
            {
                // The selected tab is joined to the page: same colour, border on three sides, accent line on top
                RECT rc_tab{ rc_item.left, rc_item.top - accent_height, rc_item.right, rc_pane.top + 1 };
                if (rc_tab.top < rc_client.top)
                    rc_tab.top = rc_client.top;
                FillSolid(hMemDC, rc_tab, palette.content_bg);
                RECT rc_left{ rc_tab.left, rc_tab.top, rc_tab.left + 1, rc_tab.bottom };
                RECT rc_right{ rc_tab.right - 1, rc_tab.top, rc_tab.right, rc_tab.bottom };
                ::FillRect(hMemDC, &rc_left, hBorderBrush);
                ::FillRect(hMemDC, &rc_right, hBorderBrush);
                RECT rc_accent{ rc_tab.left, rc_tab.top, rc_tab.right, rc_tab.top + accent_height };
                FillSolid(hMemDC, rc_accent, palette.accent);
            }

            wchar_t text[256]{};
            TCITEMW item{};
            item.mask = TCIF_TEXT | TCIF_IMAGE;
            item.pszText = text;
            item.cchTextMax = static_cast<int>(_countof(text));
            item.iImage = -1;
            ::SendMessageW(hTab, TCM_GETITEMW, i, reinterpret_cast<LPARAM>(&item));

            // Icon and text, centred together in the tab
            int icon_cx{}, icon_cy{};
            const bool has_icon = (hImageList != NULL && item.iImage >= 0 && ImageList_GetIconSize(hImageList, &icon_cx, &icon_cy));
            RECT rc_text_calc{ 0, 0, 0, 0 };
            ::DrawTextW(hMemDC, text, -1, &rc_text_calc, DT_SINGLELINE | DT_CALCRECT | prefix_flag);
            const int content_width = (rc_text_calc.right - rc_text_calc.left) + (has_icon ? icon_cx + icon_gap : 0);
            int x = rc_item.left + max(0L, (rc_item.right - rc_item.left - content_width) / 2);
            if (has_icon)
            {
                const int y = rc_item.top + (rc_item.bottom - rc_item.top - icon_cy) / 2;
                ImageList_Draw(hImageList, item.iImage, hMemDC, x, y, ILD_TRANSPARENT);
                x += icon_cx + icon_gap;
            }
            RECT rc_text{ x, rc_item.top, rc_item.right, rc_item.bottom };
            ::SetTextColor(hMemDC, selected ? palette.text : palette.secondary_text);
            ::DrawTextW(hMemDC, text, -1, &rc_text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | prefix_flag);

            if (selected && show_focus)
            {
                RECT rc_focus{ rc_item };
                ::InflateRect(&rc_focus, -ScaleForTab(hTab, 3), -ScaleForTab(hTab, 2));
                ::SetTextColor(hMemDC, palette.text);
                ::SetBkColor(hMemDC, RGB(0, 0, 0));
                ::DrawFocusRect(hMemDC, &rc_focus);
            }
        }
        if (old_font != NULL)
            ::SelectObject(hMemDC, old_font);
        ::DeleteObject(hBorderBrush);

        // Do not paint over the pages and the scroll arrows (the tab control has no WS_CLIPCHILDREN)
        const int saved_dc = ::SaveDC(hdc);
        for (HWND hChild = ::GetWindow(hTab, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
        {
            if (!::IsWindowVisible(hChild))
                continue;
            RECT rc_child{};
            ::GetWindowRect(hChild, &rc_child);
            ::MapWindowPoints(NULL, hTab, reinterpret_cast<LPPOINT>(&rc_child), 2);
            ::ExcludeClipRect(hdc, rc_child.left, rc_child.top, rc_child.right, rc_child.bottom);
        }
        ::BitBlt(hdc, 0, 0, width, height, hMemDC, 0, 0, SRCCOPY);
        ::RestoreDC(hdc, saved_dc);

        ::SelectObject(hMemDC, old_bitmap);
        ::DeleteObject(hBitmap);
        ::DeleteDC(hMemDC);
    }

    LRESULT CALLBACK DarkTabSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR)
    {
        switch (uMsg)
        {
        case WM_ERASEBKGND:
            if (CDarkModeHelper::IsDarkMode())
                return TRUE;
            break;
        case WM_PAINT:
            if (CDarkModeHelper::IsDarkMode())
            {
                PAINTSTRUCT ps{};
                HDC hdc = ::BeginPaint(hWnd, &ps);
                PaintDarkTabControl(hWnd, hdc);
                ::EndPaint(hWnd, &ps);
                return 0;
            }
            break;
        case WM_PRINTCLIENT:
            if (CDarkModeHelper::IsDarkMode())
            {
                PaintDarkTabControl(hWnd, reinterpret_cast<HDC>(wParam));
                return 0;
            }
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_UPDATEUISTATE:
            // The focus rectangle is drawn by WM_PAINT here
            if (CDarkModeHelper::IsDarkMode())
            {
                LRESULT result = ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
                ::InvalidateRect(hWnd, nullptr, FALSE);
                return result;
            }
            break;
        case WM_NCDESTROY:
            ::RemoveWindowSubclass(hWnd, DarkTabSubclassProc, uIdSubclass);
            break;
        }
        return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }
}

void CTabCtrlEx::EnableDarkModePaint(HWND hTab)
{
    if (hTab == NULL || !::IsWindow(hTab))
        return;
    // SetWindowSubclass with the same procedure and id only updates the reference data
    ::SetWindowSubclass(hTab, DarkTabSubclassProc, DARK_TAB_SUBCLASS_ID, 0);
}
