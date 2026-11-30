#include "stdafx.h"
#include "TabDlg.h"
#include "FluentControls.h"
#include "TrafficMonitor.h"
#include "CTabCtrlEx.h"
#include "AccHelper.h"
#include "DarkModeHelper.h"
#include <gdiplus.h>

IMPLEMENT_DYNAMIC(CTabDlg, CBaseDialog)

const UINT CTabDlg::WM_SETTINGS_SWITCH_PAGE = ::RegisterWindowMessageW(L"CheckIT.SettingsSwitchPage");
const UINT CTabDlg::WM_SETTINGS_SCROLLED = ::RegisterWindowMessageW(L"CheckIT.SettingsScrolled");

namespace
{
    const UINT_PTR CARD_GROUP_SUBCLASS_ID{ 0x434B4344 };

    // The hidden group box of a card: a caption change or enabling repaints the card on the page
    LRESULT CALLBACK CardGroupSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR)
    {
        if (uMsg == WM_NCDESTROY)
            ::RemoveWindowSubclass(hWnd, CardGroupSubclassProc, uIdSubclass);
        LRESULT result = ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
        if (uMsg == WM_SETTEXT || uMsg == WM_ENABLE)
        {
            HWND hParent = ::GetParent(hWnd);
            RECT rc{};
            ::GetWindowRect(hWnd, &rc);
            ::MapWindowPoints(NULL, hParent, reinterpret_cast<POINT*>(&rc), 2);
            ::RedrawWindow(hParent, &rc, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        }
        return result;
    }

    bool IsGroupBox(HWND hWnd)
    {
        wchar_t class_name[16]{};
        ::GetClassNameW(hWnd, class_name, static_cast<int>(_countof(class_name)));
        return _wcsicmp(class_name, L"Button") == 0 && (::GetWindowLong(hWnd, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX;
    }
}

CTabDlg::CTabDlg(UINT nIDTemplate, CWnd * pParent) : CBaseDialog(nIDTemplate, pParent)
{
    m_pParent = pParent;
}


CTabDlg::~CTabDlg()
{
}


BOOL CTabDlg::PreTranslateMessage(MSG* pMsg)
{
    // TODO: 在此添加专用代码和/或调用基类
    if (m_card_style)
    {
        // Settings window: Ctrl+Tab / Ctrl+Shift+Tab / Ctrl+PgDn / Ctrl+PgUp switch pages
        if (pMsg->message == WM_KEYDOWN && (pMsg->wParam == VK_TAB || pMsg->wParam == VK_PRIOR || pMsg->wParam == VK_NEXT)
            && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0 && m_pParent != nullptr)
        {
            const bool backward = (pMsg->wParam == VK_PRIOR) || (pMsg->wParam == VK_TAB && GetKeyState(VK_SHIFT) < 0);
            if (m_pParent->SendMessage(WM_SETTINGS_SWITCH_PAGE, backward ? 1 : 0) != 0)
                return TRUE;
        }
    }
    else
    {
        // Tab/Shift+Tab across the page boundary, Ctrl+Tab to switch pages
        CWnd* pTabCtrl = GetParent();
        if (pTabCtrl != nullptr && CTabCtrlEx::HandleTabNavigation(pTabCtrl->GetSafeHwnd(), pMsg))
            return TRUE;
    }
    // Keep the focused control visible when the page is scrollable
    if (pMsg->message == WM_KEYUP || pMsg->message == WM_SYSKEYUP)
        EnsureFocusVisible();

    //由于这是tab标签中的子对话框，因此用户按回车或ESC后不应该响应当前对话框的IDOK或IDCANCEL，
    //而应该响应tab标签的父窗口的IDOK或IDCANCEL命令
    if (pMsg->message == WM_KEYDOWN && (pMsg->wParam == VK_ESCAPE || pMsg->wParam == VK_RETURN))
    {
        // Do not steal Enter from a focused push button, nor Enter/Esc from a control that wants
        // them (an open combo box drop-down, a multi-line edit, a colour swatch or a link)
        HWND hFocus = ::GetFocus();
        if (hFocus != NULL && ::IsChild(m_hWnd, hFocus))
        {
            LRESULT dlg_code = ::SendMessage(hFocus, WM_GETDLGCODE, pMsg->wParam, reinterpret_cast<LPARAM>(pMsg));
            if (pMsg->wParam == VK_RETURN && (dlg_code & (DLGC_DEFPUSHBUTTON | DLGC_UNDEFPUSHBUTTON)))
            {
                ::SendMessage(hFocus, BM_CLICK, 0, 0);
                return TRUE;
            }
            if (dlg_code & (DLGC_WANTALLKEYS | DLGC_WANTMESSAGE))
                return CBaseDialog::PreTranslateMessage(pMsg);
        }
    }
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_ESCAPE)
    {
        if (m_pParent != nullptr)
            m_pParent->SendMessage(WM_COMMAND, IDCANCEL);
        return TRUE;
    }
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN)
    {
        if (m_pParent != nullptr)
            m_pParent->SendMessage(WM_COMMAND, IDOK);
        return TRUE;
    }

    // Settings window: its dialog manager handles Tab, the arrow keys and mnemonics for the whole window (this page
    // is a control parent inside it), so Tab moves on from the last control of the page to the footer buttons
    if (m_card_style && pMsg->message >= WM_KEYFIRST && pMsg->message <= WM_KEYLAST)
    {
        CWnd* pOwner = GetParentWindow();
        if (pOwner != nullptr && ::IsDialogMessage(pOwner->GetSafeHwnd(), pMsg))
            return TRUE;
    }

    return CBaseDialog::PreTranslateMessage(pMsg);
}


BOOL CTabDlg::OnInitDialog()
{
    CBaseDialog::OnInitDialog();

    // TODO:  在此添加额外的初始化
    // The page background is set by OnApplyTheme (called from CBaseDialog::OnInitDialog)

    // Setting rows: place the controls now (their tab order is set, which the accessible labels below rely on)
    if (HasRowLayout())
        LayoutRows();

    // Give accessible names to edit/combo boxes that follow a check box instead of a label,
    // and announce the unit label after them ("ms", "pixels") as their description
    CAccHelper::AutoLabelControls(m_hWnd, CCommon::LoadText(L"TXT_ACC_UNIT"), m_acc_annotated);

    if (m_card_style)
    {
        // The settings window's dialog manager walks into the page (Tab, mnemonics)
        ModifyStyleEx(0, WS_EX_CONTROLPARENT);
        // No native scroll bars: the scroll state is the page's own (GetVScrollInfo), the window draws an overlay bar
        ModifyStyle(WS_VSCROLL | WS_HSCROLL, 0, SWP_FRAMECHANGED);
        // Group boxes become cards drawn by the page: hide them, but keep them (their rectangle and caption define
        // the card, the dynamic layout and the scrolling still move them). A caption change or enabling repaints the card.
        for (CWnd* pChild = GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
        {
            HWND hChild = pChild->GetSafeHwnd();
            if (!IsGroupBox(hChild))
                continue;
            m_card_groups.push_back(hChild);
            ::SetWindowSubclass(hChild, CardGroupSubclassProc, CARD_GROUP_SUBCLASS_ID, 0);
            pChild->ShowWindow(SW_HIDE);
        }
    }

    return TRUE;  // return TRUE unless you set the focus to a control
                  // 异常: OCX 属性页应返回 FALSE
}

CWnd* CTabDlg::GetParentWindow()
{
    CWnd* pParent = GetParent();
    if (pParent != nullptr)
    {
        return pParent->GetParent();
    }
    return nullptr;
}

void CTabDlg::SetScrollbarInfo(int nPage, int nMax)
{
    StopSmoothScroll();
    if (HasRowLayout())
    {
        // Setting rows: back to scroll position 0, lay the rows out for the current width (the content height follows
        // from it), set the range; once more if that showed or hid the scroll bar (the width changed). nMax is not used.
        SCROLLINFO si{ sizeof(si) };
        si.fMask = SIF_ALL;
        GetVScrollInfo(si);
        int pos = m_scroll_enable ? si.nPos - si.nMin : 0;
        m_scroll_enable = true;
        if (pos != 0)
            ScrollWindow(0, pos);
        si.fMask = SIF_POS;
        si.nPos = 0;
        SetVScrollInfo(si);
        int content = 0;
        for (int pass = 0; pass < 2; pass++)
        {
            CRect rc_before;
            GetClientRect(rc_before);
            LayoutRows();
            content = GetContentHeight();
            // The bar stays (disabled when everything fits): the client width does not change with the content,
            // and the settings window clips it off and draws its own overlay scroll bar
            si.fMask = SIF_ALL | (m_card_style ? SIF_DISABLENOSCROLL : 0);
            si.nMin = 0;
            si.nMax = max(0, content - 1);
            si.nPage = max(0, nPage);
            si.nPos = 0;
            SetVScrollInfo(si);
            CRect rc_after;
            GetClientRect(rc_after);
            if (rc_after.Width() == rc_before.Width())
                break;
        }
        pos = max(0, min(pos, content - nPage));
        m_last_pos = pos;
        if (pos != 0)
        {
            si.fMask = SIF_POS;
            si.nPos = pos;
            SetVScrollInfo(si);
            ScrollWindow(0, -pos);
        }
        Invalidate();
        NotifyScrolled();
        return;
    }

    // Card style pages that keep their dialog template layout: CheckIT's controls too
    if (m_card_style && !m_fluent_attached)
    {
        m_fluent_attached = true;
        Fluent::AttachChildren(m_hWnd, false);
    }
    // 获取滚动条状态
    SCROLLINFO scrollinfo;
    GetVScrollInfo(scrollinfo);
    if (m_scroll_enable)
        m_last_pos = scrollinfo.nPos - scrollinfo.nMin;     // 如果已启用滚动则记录当前滚动位置
    else
        m_scroll_enable = true;                             // 否则启用滚动
    int reset_pos = m_last_pos;
    // 父窗口OnSize后的新滚动状态边界检查
    if (nMax < 0) nMax = 0;
    if (m_last_pos > nMax - nPage) m_last_pos = nMax - nPage;
    if (m_last_pos < 0) m_last_pos = 0;
    // 设置滚动条状态
    scrollinfo.nMin = 0;                // 设置滚动内容起点在窗口中的pos
    scrollinfo.nMax = nMax;             // 设置滚动内容终点在窗口中的pos
    scrollinfo.nPage = nPage;           // 设置实际显示内容区域高度
    scrollinfo.nPos = m_last_pos;       // 设置当前实际显示内容区域顶端pos
    scrollinfo.fMask = SIF_ALL | (m_card_style ? SIF_DISABLENOSCROLL : 0);
    SetVScrollInfo(scrollinfo);
    // 复位滚动
    if (reset_pos != 0)
        ScrollWindow(0, reset_pos);
    // 代替框架做出OnSize的响应 (在SetScrollInfo决定并设置滚动条是否在新状态下显示之后)
    CBaseDialog::ResizeDynamicLayout(); // 这个方法会无视滚动更新控件位置导致控件错位，在滚动为0时调用避开这个问题
    // 执行滚动
    if (m_last_pos != 0)
        ScrollWindow(0, -m_last_pos);
    NotifyScrolled();
}

bool CTabDlg::GetVScrollInfo(SCROLLINFO& si)
{
    if (m_card_style)
    {
        // Settings window: the scroll state is kept here, there is no native scroll bar (an overlay bar draws it)
        si = m_vscroll;
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        si.nTrackPos = si.nPos;
        return true;
    }
    si.cbSize = sizeof(si);
    si.fMask = SIF_ALL;
    return GetScrollInfo(SB_VERT, &si, SIF_ALL) != FALSE;
}

void CTabDlg::SetVScrollInfo(SCROLLINFO& si)
{
    if (m_card_style)
    {
        const UINT mask = (si.fMask == 0) ? SIF_ALL : si.fMask;
        if (mask & SIF_RANGE)
        {
            m_vscroll.nMin = si.nMin;
            m_vscroll.nMax = si.nMax;
        }
        if (mask & SIF_PAGE)
            m_vscroll.nPage = si.nPage;
        if (mask & SIF_POS)
            m_vscroll.nPos = si.nPos;
        const int max_pos = max(m_vscroll.nMin, m_vscroll.nMax - static_cast<int>(m_vscroll.nPage) + 1);
        m_vscroll.nPos = max(m_vscroll.nMin, min(m_vscroll.nPos, max_pos));
        return;
    }
    SetScrollInfo(SB_VERT, &si, TRUE);
}

void CTabDlg::NotifyScrolled()
{
    CWnd* pOwner = GetParentWindow();
    if (m_card_style && pOwner != nullptr && pOwner->GetSafeHwnd() != NULL)
        pOwner->PostMessage(WM_SETTINGS_SCROLLED, 0, reinterpret_cast<LPARAM>(m_hWnd));
}

void CTabDlg::ScrollWindowSimple(int step, bool absolute)
{
    SCROLLINFO scrollinfo;
    GetVScrollInfo(scrollinfo);
    if (step == INT_MAX)
        step = scrollinfo.nPage;
    if (step == INT_MIN)
        step = -static_cast<int>(scrollinfo.nPage);
    int offset_diff = scrollinfo.nMax - static_cast<int>(scrollinfo.nPage);
    if (offset_diff < 0)    //nMax应该总是大于或等于nPage，当nMax等于nPage时没有滚动条
        offset_diff = 0;
    if (!absolute)
        scrollinfo.nPos -= step;
    else
    {
        if (step < 0)               // 绝对位置时step为-1表示滚动到底部
            step = offset_diff;
        scrollinfo.nPos = step;     // 此时的stpe为目标绝对位置
        step = m_last_pos - step;   // 将参数的绝对位置转换为偏移量继续处理
    }
    if (scrollinfo.nPos < scrollinfo.nMin)                                          // 限制nPos不小于最小值nMin
    {
        step -= scrollinfo.nMin - scrollinfo.nPos;
        scrollinfo.nPos = scrollinfo.nMin;
    }
    if (scrollinfo.nPos > offset_diff)     // 限制nPos不大于最大值nMax - nPage
    {
        step += scrollinfo.nPos - offset_diff;
        scrollinfo.nPos = offset_diff;
    }
    scrollinfo.fMask = SIF_ALL | (m_card_style ? SIF_DISABLENOSCROLL : 0);
    SetVScrollInfo(scrollinfo);
    m_last_pos = scrollinfo.nPos;
    ScrollWindow(0, step);
    NotifyScrolled();
}

void CTabDlg::EnableDlgCtrl(UINT id, bool enable)
{
    CWnd* pCtrl = GetDlgItem(id);
    if (pCtrl != nullptr)
        pCtrl->EnableWindow(enable);
}

void CTabDlg::ShowDlgCtrl(UINT id, bool show)
{
    CWnd* pCtrl = GetDlgItem(id);
    if (pCtrl != nullptr)
        pCtrl->ShowWindow(show);
}

BEGIN_MESSAGE_MAP(CTabDlg, CBaseDialog)
    ON_BN_CLICKED(CTabDlg::ID_ADVANCED_TOGGLE, &CTabDlg::OnAdvancedToggle)
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_VSCROLL()
    ON_WM_MOUSEWHEEL()
    ON_WM_SIZE()
    ON_WM_DESTROY()
    ON_WM_TIMER()
END_MESSAGE_MAP()


void CTabDlg::ResizeDynamicLayout()
{
    // m_pDynamicLayout->Adjust()会无视窗口滚动更新控件位置
    // 之前在父窗口OnSize后重置不可靠（进入退出最大化和贴靠时没能正常工作），也没找到检出这两种特殊OnSize的方法
    // 框架内部调用ResizeDynamicLayout太早，来不及先复位滚动，故覆写此虚方法介入

    // 如果已启用滚动那么此处不调用基类使框架的处理无效，改为在父窗口的OnSize后自行调用
    if (!m_scroll_enable)
    {
        if (HasRowLayout())
            LayoutRows();
        else
            CBaseDialog::ResizeDynamicLayout();
    }
}

void CTabDlg::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    //参考资料：https://www.cnblogs.com/ranjiewen/p/6013922.html

    if (m_scroll_enable)
    {
        StopSmoothScroll();
        int step = theApp.DPI(16);
        switch (nSBCode)
        {
        case SB_LINEUP:                         //Scroll one line up
            ScrollWindowSimple(step);
            break;
        case SB_LINEDOWN:                       //Scroll one line down
            ScrollWindowSimple(-step);
            break;
        case SB_PAGEUP:                         //Scroll one page up.
            ScrollWindowSimple(INT_MAX);
            break;
        case SB_PAGEDOWN:                       //Scroll one page down
            ScrollWindowSimple(INT_MIN);
            break;
        case SB_THUMBPOSITION:                  //Scroll to the absolute position. The current position is provided in nPos
            break;
        case SB_THUMBTRACK:                     //Drag scroll box to specified position. The current position is provided in nPos
            ScrollWindowSimple(nPos, true);
            break;
        case SB_TOP:                            // 顶部
            ScrollWindowSimple(0, true);
            break;
        case SB_BOTTOM:                         // 底部
            ScrollWindowSimple(-1, true);
            break;
        case SB_ENDSCROLL:                      //End scroll
            break;
        default:
            break;
        }
    }
    CBaseDialog::OnVScroll(nSBCode, nPos, pScrollBar);
}


BOOL CTabDlg::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    if (m_scroll_enable)
    {
        // Smooth scrolling: the wheel moves a target, OnTimer eases the page towards it (fast wheel turns add up)
        SCROLLINFO scrollinfo{ sizeof(scrollinfo) };
        GetVScrollInfo(scrollinfo);
        const int max_pos = max(0, scrollinfo.nMax - static_cast<int>(scrollinfo.nPage));
        const int step = theApp.DPI(80) * zDelta / 120;
        const int base = (m_smooth_target >= 0) ? m_smooth_target : scrollinfo.nPos;
        const int target = max(0, min(max_pos, base - step));
        if (!Fluent::AnimationsEnabled())
        {
            ScrollWindowSimple(scrollinfo.nPos - target);
        }
        else if (target != scrollinfo.nPos)
        {
            m_smooth_target = target;
            SetTimer(SMOOTH_SCROLL_TIMER, 10, nullptr);
        }
        GetVScrollInfo(scrollinfo);
        m_last_pos = scrollinfo.nPos;
    }

    return CBaseDialog::OnMouseWheel(nFlags, zDelta, pt);
}


void CTabDlg::StopSmoothScroll()
{
    if (m_smooth_target >= 0 && m_hWnd != NULL)
        KillTimer(SMOOTH_SCROLL_TIMER);
    m_smooth_target = -1;
}

void CTabDlg::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == SMOOTH_SCROLL_TIMER)
    {
        SCROLLINFO scrollinfo{ sizeof(scrollinfo) };
        GetVScrollInfo(scrollinfo);
        const int remaining = m_smooth_target - scrollinfo.nPos;
        if (m_smooth_target < 0 || std::abs(remaining) <= 1)
        {
            if (m_smooth_target >= 0 && remaining != 0)
                ScrollWindowSimple(-remaining);
            StopSmoothScroll();
        }
        else
        {
            // Ease out: a quarter of the way each frame (~150 ms to settle), at least 1 px
            int delta = static_cast<int>(remaining * 0.25f);
            if (delta == 0)
                delta = (remaining > 0) ? 1 : -1;
            const int old_pos = scrollinfo.nPos;
            ScrollWindowSimple(-delta);
            GetVScrollInfo(scrollinfo);
            if (scrollinfo.nPos == old_pos)     // clamped at an end (the range changed meanwhile)
                StopSmoothScroll();
        }
        return;
    }
    CBaseDialog::OnTimer(nIDEvent);
}

void CTabDlg::OnOK()
{
    // TODO: 在此添加专用代码和/或调用基类

    CBaseDialog::OnOK();
}


bool CTabDlg::IsScrollBarVisible()
{
    SCROLLINFO scrollinfo;
    GetVScrollInfo(scrollinfo);
    bool visible = scrollinfo.nPage < scrollinfo.nMax;
    return visible;
}

void CTabDlg::OnSize(UINT nType, int cx, int cy)
{
    CBaseDialog::OnSize(nType, cx, cy);

    // TODO: 在此处添加消息处理程序代码
    SetControlMouseWheelEnable(!IsScrollBarVisible());      //如果显示了滚动条，则禁止控件响应鼠标滚轮，此时鼠标滚轮用于滚动窗口
}


void CTabDlg::EnsureFocusVisible()
{
    if (!m_scroll_enable || !IsScrollBarVisible())
        return;
    HWND hFocus = ::GetFocus();
    if (hFocus == NULL || !::IsChild(m_hWnd, hFocus))
        return;
    // Use the direct child of the page (e.g. the combo box rather than its edit)
    while (::GetParent(hFocus) != m_hWnd)
        hFocus = ::GetParent(hFocus);
    CRect rc_ctrl;
    ::GetWindowRect(hFocus, rc_ctrl);
    ScreenToClient(rc_ctrl);
    CRect rc_client;
    GetClientRect(rc_client);
    const int margin = theApp.DPI(8);
    if (rc_ctrl.top < rc_client.top)
        ScrollWindowSimple(rc_client.top - rc_ctrl.top + margin);
    else if (rc_ctrl.bottom > rc_client.bottom)
        ScrollWindowSimple(-(rc_ctrl.bottom - rc_client.bottom + margin));
}

void CTabDlg::OnApplyTheme()
{
    //将窗口背景设置成白色
    if (IsHighContrastTheme())
        SetBackgroundColor(static_cast<COLORREF>(-1), FALSE);      // high contrast: the system dialog colours
    else if (m_card_style)
        SetBackgroundColor(GetCardColors(IsDarkTheme(), false).page, FALSE);   // the settings window background
    else if (IsDarkTheme())
        SetBackgroundColor(CDarkModeHelper::GetDarkPalette().content_bg, FALSE);
    else if (theApp.m_win_version.IsWindows11OrLater())
        SetBackgroundColor(RGB(249, 249, 249), FALSE);
    else
        SetBackgroundColor(RGB(255, 255, 255), FALSE);
}

void CTabDlg::OnDestroy()
{
    for (HWND hWnd : m_acc_annotated)
        CAccHelper::ClearProps(hWnd);
    m_acc_annotated.clear();
    m_card_groups.clear();
    for (const SettingCard& card : m_row_cards)
    {
        for (const SettingRow& row : card.rows)
        {
            for (HWND hWnd : { row.title, row.desc })
                if (hWnd != NULL)
                    ::RemoveProp(hWnd, ADVANCED_PROP);
            for (const auto* list : { &row.right, &row.below })
                for (HWND hWnd : *list)
                    ::RemoveProp(hWnd, ADVANCED_PROP);
        }
    }
    m_row_cards.clear();
    m_row_desc.clear();

    CBaseDialog::OnDestroy();
}


/////////////////////////////////////////////////////////////////////////////
// Card style (settings window)

CTabDlg::CardColors CTabDlg::GetCardColors(bool dark, bool high_contrast)
{
    if (high_contrast)
    {
        // Only outlined: the system colours, as the controls use them
        const COLORREF face = ::GetSysColor(COLOR_BTNFACE);
        return { face, face, ::GetSysColor(COLOR_WINDOWTEXT), ::GetSysColor(COLOR_WINDOWTEXT), ::GetSysColor(COLOR_GRAYTEXT) };
    }
    // CheckIT palette: the pages sit on a content panel (page), each setting row is a card on it
    // Neutral Windows 11 greys (no tint): content layer, cards with a hairline border
    if (dark)
        return { RGB(0x27, 0x27, 0x27), RGB(0x2F, 0x2F, 0x2F), RGB(0x1E, 0x1E, 0x1E), RGB(0xFF, 0xFF, 0xFF), RGB(0x7A, 0x7A, 0x7A) };
    return { RGB(0xF9, 0xF9, 0xF9), RGB(0xFF, 0xFF, 0xFF), RGB(0xE5, 0xE5, 0xE5), RGB(0x1A, 0x1A, 0x1A), RGB(0xA0, 0xA0, 0xA0) };
}

COLORREF CTabDlg::GetWindowColor(bool dark, bool high_contrast)
{
    if (high_contrast)
        return ::GetSysColor(COLOR_BTNFACE);
    return dark ? RGB(0x20, 0x20, 0x20) : RGB(0xF3, 0xF3, 0xF3);
}

COLORREF CTabDlg::GetAccentColor(bool dark)
{
    // The live Windows accent, in the shade Windows 11 uses for switches and selection on this surface (Light 2 on
    // dark, Dark 1 on light), so a change in Settings > Personalization > Colours shows here at once
    return Fluent::GetAccent(dark);
}

COLORREF CTabDlg::GetSecondaryTextColor(bool dark)
{
    return dark ? RGB(0xC8, 0xC8, 0xC8) : RGB(0x5F, 0x5F, 0x5F);
}

bool CTabDlg::IsCardVisible(HWND hGroup) const
{
    // A card is drawn when at least one control on it is visible (its own window style: the page may be hidden)
    CRect rc_group;
    ::GetWindowRect(hGroup, rc_group);
    for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
    {
        if (hChild == hGroup || (::GetWindowLong(hChild, GWL_STYLE) & WS_VISIBLE) == 0 || IsGroupBox(hChild))
            continue;
        CRect rc;
        ::GetWindowRect(hChild, rc);
        if (rc_group.PtInRect(rc.CenterPoint()))
            return true;
    }
    return false;
}

HWND CTabDlg::FindCard(HWND hCtrl) const
{
    if (hCtrl == NULL)
        return NULL;
    CRect rc;
    ::GetWindowRect(hCtrl, rc);
    const CPoint center = rc.CenterPoint();
    HWND hFound = NULL;
    int found_area = INT_MAX;
    for (HWND hGroup : m_card_groups)
    {
        CRect rc_group;
        ::GetWindowRect(hGroup, rc_group);
        const int area = rc_group.Width() * rc_group.Height();
        if (rc_group.PtInRect(center) && area < found_area)      // the innermost card
        {
            hFound = hGroup;
            found_area = area;
        }
    }
    return hFound;
}

void CTabDlg::DrawCards(CDC* pDC)
{
    const CardColors colors = GetCardColors(IsDarkTheme(), IsHighContrastTheme());
    const int radius = DPI(6);

    // Header font: the dialog font, semibold, 14 px at 96 DPI (the Windows 11 "body strong" style) scaled like the dialog font
    CFont* pDlgFont = GetFont();
    LOGFONT lf{};
    if (pDlgFont != nullptr)
        pDlgFont->GetLogFont(&lf);
    const int header_height = (lf.lfHeight != 0) ? MulDiv(lf.lfHeight, 14, 12) : -DPI(14);
    if (m_card_header_font.GetSafeHandle() == NULL || m_card_header_font_height != header_height)
    {
        m_card_header_font.DeleteObject();
        lf.lfHeight = header_height;
        lf.lfWidth = 0;
        // The UI font of the language (the page font may still be the template font, without CJK glyphs).
        // Semibold where the face has it (Segoe UI); CJK UI fonts only have bold.
        wcsncpy_s(lf.lfFaceName, GetDialogFontName(), _TRUNCATE);
        lf.lfWeight = (_tcsstr(lf.lfFaceName, _T("Segoe UI")) != nullptr) ? FW_SEMIBOLD : FW_BOLD;
        m_card_header_font.CreateFontIndirect(&lf);
        m_card_header_font_height = header_height;
    }

    Gdiplus::Graphics graphics(pDC->GetSafeHdc());
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    auto rounded_card = [&](const CRect& rc_card, int card_radius) {
        Gdiplus::GraphicsPath path;
        const Gdiplus::REAL d = static_cast<Gdiplus::REAL>(card_radius * 2);
        const Gdiplus::REAL l = static_cast<Gdiplus::REAL>(rc_card.left) + 0.5f, t = static_cast<Gdiplus::REAL>(rc_card.top) + 0.5f;
        const Gdiplus::REAL r = static_cast<Gdiplus::REAL>(rc_card.right) - 1.5f, b = static_cast<Gdiplus::REAL>(rc_card.bottom) - 1.5f;
        path.AddArc(l, t, d, d, 180, 90);
        path.AddArc(r - d, t, d, d, 270, 90);
        path.AddArc(r - d, b - d, d, d, 0, 90);
        path.AddArc(l, b - d, d, d, 90, 90);
        path.CloseFigure();
        if (!IsHighContrastTheme())
        {
            Gdiplus::SolidBrush brush(Gdiplus::Color(GetRValue(colors.card), GetGValue(colors.card), GetBValue(colors.card)));
            graphics.FillPath(&brush, &path);
        }
        Gdiplus::Pen pen(Gdiplus::Color(GetRValue(colors.border), GetGValue(colors.border), GetBValue(colors.border)), 1.0f);
        graphics.DrawPath(&pen, &path);
    };
    for (HWND hGroup : m_card_groups)
    {
        if (!IsCardVisible(hGroup))
            continue;
        CRect rc;
        ::GetWindowRect(hGroup, rc);
        ScreenToClient(rc);

        // Setting rows: a section heading above, then one card per row (Windows 11 Settings)
        const SettingCard* pRows = nullptr;
        for (const SettingCard& card : m_row_cards)
        {
            if (card.group == hGroup && !card.row_spans.empty())
                pRows = &card;
        }
        if (pRows != nullptr)
        {
            CString caption;
            CWnd::FromHandle(hGroup)->GetWindowText(caption);
            caption.Remove(_T('&'));
            if (!caption.IsEmpty() && pRows->header_height > 0)
            {
                CRect rc_text(rc.left + DPI(2), rc.top, rc.right - DPI(2), rc.top + pRows->header_height - DPI(6));
                CFont* pOldFont = pDC->SelectObject(&m_card_header_font);
                pDC->SetBkMode(TRANSPARENT);
                pDC->SetTextColor(::IsWindowEnabled(hGroup) ? colors.header : colors.header_disabled);
                pDC->DrawText(caption, rc_text, DT_SINGLELINE | DT_LEFT | DT_BOTTOM | DT_END_ELLIPSIS | DT_NOPREFIX);
                pDC->SelectObject(pOldFont);
            }
            for (const auto& span : pRows->row_spans)
                rounded_card(CRect(rc.left, rc.top + span.first, rc.right, rc.top + span.second), DPI(6));
            continue;
        }

        // Rounded card with a 1 px border
        Gdiplus::GraphicsPath path;
        const Gdiplus::REAL d = static_cast<Gdiplus::REAL>(radius * 2);
        const Gdiplus::REAL l = static_cast<Gdiplus::REAL>(rc.left) + 0.5f, t = static_cast<Gdiplus::REAL>(rc.top) + 0.5f;
        const Gdiplus::REAL r = static_cast<Gdiplus::REAL>(rc.right) - 1.5f, b = static_cast<Gdiplus::REAL>(rc.bottom) - 1.5f;
        path.AddArc(l, t, d, d, 180, 90);
        path.AddArc(r - d, t, d, d, 270, 90);
        path.AddArc(r - d, b - d, d, d, 0, 90);
        path.AddArc(l, b - d, d, d, 90, 90);
        path.CloseFigure();
        if (!IsHighContrastTheme())
        {
            Gdiplus::SolidBrush brush(Gdiplus::Color(GetRValue(colors.card), GetGValue(colors.card), GetBValue(colors.card)));
            graphics.FillPath(&brush, &path);
        }
        Gdiplus::Pen pen(Gdiplus::Color(GetRValue(colors.border), GetGValue(colors.border), GetBValue(colors.border)), 1.0f);
        graphics.DrawPath(&pen, &path);

        // Header: the group box caption
        CString caption;
        CWnd::FromHandle(hGroup)->GetWindowText(caption);
        caption.Remove(_T('&'));
        if (!caption.IsEmpty())
        {
            CRect rc_text(rc.left + DPI(12), rc.top + DPI(10), rc.right - DPI(12), rc.top + DPI(10) + DPI(22));
            CFont* pOldFont = pDC->SelectObject(&m_card_header_font);
            pDC->SetBkMode(TRANSPARENT);
            pDC->SetTextColor(::IsWindowEnabled(hGroup) ? colors.header : colors.header_disabled);
            pDC->DrawText(caption, rc_text, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_END_ELLIPSIS | DT_NOPREFIX);
            pDC->SelectObject(pOldFont);
        }

        // Dividers between the setting rows of the card
        for (const SettingCard& card : m_row_cards)
        {
            if (card.group != hGroup || card.dividers.empty())
                continue;
            const COLORREF line = IsHighContrastTheme() ? ::GetSysColor(COLOR_GRAYTEXT) : (IsDarkTheme() ? RGB(0x3A, 0x3A, 0x3A) : RGB(0xEA, 0xEA, 0xEA));
            for (int y : card.dividers)
                pDC->FillSolidRect(rc.left + 1, rc.top + y, rc.Width() - 2, 1, line);
        }
    }
}

void CTabDlg::FitButtonsToText(std::initializer_list<UINT> ids)
{
    int row_top = INT_MIN;
    int next_left = 0;
    for (UINT id : ids)
    {
        CWnd* pButton = GetDlgItem(id);
        if (pButton == nullptr)
            continue;
        CRect rc;
        pButton->GetWindowRect(rc);
        ScreenToClient(rc);
        CString text;
        pButton->GetWindowText(text);
        text.Remove(_T('&'));
        const int width = max(rc.Width(), GetTextExtent(text).Width() + DPI(24));      // the dialog font (InitializeControls)
        if (rc.top == row_top && rc.left < next_left)
            rc.left = next_left;
        pButton->SetWindowPos(nullptr, rc.left, rc.top, width, rc.Height(), SWP_NOZORDER | SWP_NOACTIVATE);
        row_top = rc.top;
        next_left = rc.left + width + DPI(6);
    }
}

int CTabDlg::GetContentHeight()
{
    SCROLLINFO scrollinfo{};
    scrollinfo.cbSize = sizeof(scrollinfo);
    scrollinfo.fMask = SIF_POS;
    int pos = 0;
    if (GetVScrollInfo(scrollinfo))
        pos = scrollinfo.nPos;
    CRect rc_page;
    GetWindowRect(rc_page);
    int bottom = 0;
    for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
    {
        const bool group = IsGroupBox(hChild);
        if (group ? (m_card_style && !IsCardVisible(hChild)) : (::GetWindowLong(hChild, GWL_STYLE) & WS_VISIBLE) == 0)
            continue;
        CRect rc;
        ::GetWindowRect(hChild, rc);
        bottom = max(bottom, static_cast<int>(rc.bottom - rc_page.top));
    }
    return bottom + pos + DPI(12);
}

BOOL CTabDlg::OnEraseBkgnd(CDC* pDC)
{
    BOOL result = CBaseDialog::OnEraseBkgnd(pDC);
    if (m_card_style)
        DrawCards(pDC);
    return result;
}

HBRUSH CTabDlg::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    // Fields and drop-down lists drawn by FluentControls
    if (pWnd != nullptr && (nCtlColor == CTLCOLOR_EDIT || nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_LISTBOX))
    {
        HBRUSH hFluent = Fluent::OnCtlColor(pDC->GetSafeHdc(), pWnd->GetSafeHwnd(), nCtlColor);
        if (hFluent != NULL)
            return hFluent;
    }
    HBRUSH hbr = CBaseDialog::OnCtlColor(pDC, pWnd, nCtlColor);
    // Descriptions of setting rows: the secondary text colour
    if (pWnd != nullptr && !IsHighContrastTheme() && nCtlColor == CTLCOLOR_STATIC
        && std::find(m_row_desc.begin(), m_row_desc.end(), pWnd->GetSafeHwnd()) != m_row_desc.end())
        pDC->SetTextColor(GetSecondaryTextColor(IsDarkTheme()));
    // The title label of a switch row follows the switch's enabled state (the label itself stays enabled)
    if (pWnd != nullptr && nCtlColor == CTLCOLOR_STATIC)
    {
        HWND hSwitch = static_cast<HWND>(::GetProp(pWnd->GetSafeHwnd(), L"CheckIT.SwitchOf"));
        if (hSwitch != NULL && !::IsWindowEnabled(hSwitch))
            pDC->SetTextColor(IsHighContrastTheme() ? ::GetSysColor(COLOR_GRAYTEXT) : GetCardColors(IsDarkTheme(), false).header_disabled);
    }
    // Controls on a card are drawn on the card colour (high contrast: the system colours, nothing to do)
    if (m_card_style && !IsHighContrastTheme() && (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN)
        && pWnd != nullptr && FindCard(pWnd->GetSafeHwnd()) != NULL)
    {
        const COLORREF card = GetCardColors(IsDarkTheme(), false).card;
        if (m_card_brush.GetSafeHandle() == NULL || m_card_brush_color != card)
        {
            m_card_brush.DeleteObject();
            m_card_brush.CreateSolidBrush(card);
            m_card_brush_color = card;
        }
        pDC->SetBkColor(card);
        return static_cast<HBRUSH>(m_card_brush.GetSafeHandle());
    }
    return hbr;
}


/////////////////////////////////////////////////////////////////////////////
// Windows 11 setting rows (see TabDlg.h)

const wchar_t* const CTabDlg::ADVANCED_PROP = L"CheckIT.AdvancedSetting";

namespace
{
    enum class RowCtrlKind { Other, Static, Check, Radio, Push, Combo, Edit };

    RowCtrlKind GetRowCtrlKind(HWND hWnd)
    {
        wchar_t class_name[32]{};
        ::GetClassNameW(hWnd, class_name, static_cast<int>(_countof(class_name)));
        const LONG style = ::GetWindowLong(hWnd, GWL_STYLE);
        if (_wcsicmp(class_name, L"Static") == 0)
        {
            const DWORD type = style & SS_TYPEMASK;
            const bool text = (type == SS_LEFT || type == SS_RIGHT || type == SS_CENTER || type == SS_LEFTNOWORDWRAP || type == SS_SIMPLE);
            return (text && ::GetWindowTextLength(hWnd) > 0 && (::GetWindowLong(hWnd, GWL_EXSTYLE) & WS_EX_STATICEDGE) == 0) ? RowCtrlKind::Static : RowCtrlKind::Other;
        }
        if (_wcsicmp(class_name, L"Button") == 0)
        {
            const LONG type = style & BS_TYPEMASK;
            if (type == BS_CHECKBOX || type == BS_AUTOCHECKBOX || type == BS_3STATE || type == BS_AUTO3STATE)
                return RowCtrlKind::Check;
            if (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON)
                return RowCtrlKind::Radio;
            return RowCtrlKind::Push;
        }
        if (_wcsicmp(class_name, L"ComboBox") == 0)
            return RowCtrlKind::Combo;
        if (_wcsicmp(class_name, L"Edit") == 0)
            return RowCtrlKind::Edit;
        return RowCtrlKind::Other;
    }

    bool IsRowCtrlVisible(HWND hWnd)
    {
        return hWnd != NULL && (::GetWindowLong(hWnd, GWL_STYLE) & WS_VISIBLE) != 0;
    }

    CString GetWndText(HWND hWnd)
    {
        CString text;
        const int length = ::GetWindowTextLength(hWnd);
        ::GetWindowText(hWnd, text.GetBuffer(length + 1), length + 1);
        text.ReleaseBuffer();
        return text;
    }
}

HWND CTabDlg::RowCtrl(UINT id) const
{
    return ::GetDlgItem(m_hWnd, static_cast<int>(id));
}

HWND CTabDlg::RowCtrlByText(LPCTSTR text_key) const
{
    const CString text = CCommon::LoadText(text_key);
    for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
    {
        if (!IsGroupBox(hChild) && GetWndText(hChild) == text)
            return hChild;
    }
    return NULL;
}

HWND CTabDlg::CreateRowLabel(LPCTSTR text_key, bool description)
{
    // The font of the page's controls (the dialog font for the current DPI and text size)
    HFONT hFont = NULL;
    for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL && hFont == NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
        hFont = reinterpret_cast<HFONT>(::SendMessage(hChild, WM_GETFONT, 0, 0));
    HWND hLabel = ::CreateWindowExW(0, L"Static", CCommon::LoadText(text_key), WS_CHILD | WS_VISIBLE | SS_LEFT | (description ? SS_NOPREFIX : 0),
        0, 0, 10, 10, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATIC)), AfxGetInstanceHandle(), nullptr);
    if (hLabel != NULL && hFont != NULL)
        ::SendMessage(hLabel, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), FALSE);
    if (description && hLabel != NULL)
        m_row_desc.push_back(hLabel);
    return hLabel;
}

void CTabDlg::SetRowText(HWND hCtrl, LPCTSTR text_key)
{
    if (hCtrl != NULL)
        ::SetWindowText(hCtrl, CCommon::LoadText(text_key));
}

void CTabDlg::AddCard(LPCTSTR caption_key, bool advanced, LPCTSTR new_caption_key)
{
    const CString caption = (caption_key != nullptr && caption_key[0] != 0) ? CCommon::LoadText(caption_key) : CString();
    HWND hGroup = NULL;
    for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL && hGroup == NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
    {
        if (!IsGroupBox(hChild) || GetWndText(hChild) != caption)
            continue;
        bool used = false;
        for (const SettingCard& card : m_row_cards)
            used = used || card.group == hChild;
        if (!used)
            hGroup = hChild;
    }
    // The template margins: the first card of the template
    if (m_row_margin_left < 0)
    {
        for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
        {
            if (!IsGroupBox(hChild))
                continue;
            CRect rc;
            ::GetWindowRect(hChild, rc);
            ScreenToClient(rc);
            if (m_row_margin_left < 0 || rc.left < m_row_margin_left)
                m_row_margin_left = rc.left;
            if (m_row_margin_top < 0 || rc.top < m_row_margin_top)
                m_row_margin_top = rc.top;
        }
        if (m_row_margin_left < 0)
            m_row_margin_left = DPI(12);
        if (m_row_margin_top < 0)
            m_row_margin_top = DPI(12);
    }
    if (hGroup == NULL)
    {
        hGroup = ::CreateWindowExW(0, L"Button", caption, WS_CHILD | BS_GROUPBOX, 0, 0, 0, 0, m_hWnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATIC)), AfxGetInstanceHandle(), nullptr);
    }
    if (new_caption_key != nullptr && hGroup != NULL)
        ::SetWindowText(hGroup, CCommon::LoadText(new_caption_key));
    SettingCard card;
    card.group = hGroup;
    card.advanced = advanced;
    m_row_cards.push_back(card);
    // The page no longer uses the template's dynamic layout: LayoutRows places the controls
    if (GetDynamicLayout() != nullptr)
        EnableDynamicLayout(FALSE);
}

CTabDlg::SettingRow& CTabDlg::AddRow(HWND title, LPCTSTR desc_key, std::initializer_list<HWND> right, std::initializer_list<HWND> below)
{
    if (m_row_cards.empty())
        AddCard(nullptr);
    SettingCard& card = m_row_cards.back();
    SettingRow row;
    row.title = title;
    // A label as row title has no colon (Windows 11)
    if (title != NULL && GetRowCtrlKind(title) == RowCtrlKind::Static)
    {
        CString text = GetWndText(title);
        text.TrimRight();
        text.TrimRight(L":：");
        text.TrimRight();
        ::SetWindowText(title, text);
    }
    if (desc_key != nullptr)
        row.desc = CreateRowLabel(desc_key, true);
    for (HWND hWnd : right)
    {
        if (hWnd == NULL)
            continue;
        row.right.push_back(hWnd);
        // A label in front of an edit box ("Size") has no colon either
        if (GetRowCtrlKind(hWnd) == RowCtrlKind::Static)
        {
            CString text = GetWndText(hWnd);
            if (text.Right(1) == L":" || text.Right(1) == L"：")
            {
                text.TrimRight(L":：");
                ::SetWindowText(hWnd, text);
            }
        }
    }
    for (HWND hWnd : below)
        if (hWnd != NULL)
            row.below.push_back(hWnd);
    // The description is the accessible description of the row's first control
    if (row.desc != NULL)
    {
        HWND hMain = (title != NULL && GetRowCtrlKind(title) != RowCtrlKind::Static) ? title
            : (!row.right.empty() ? row.right.front() : (!row.below.empty() ? row.below.front() : NULL));
        if (hMain != NULL && CAccHelper::SetDescription(hMain, GetWndText(row.desc)))
            m_acc_annotated.push_back(hMain);
    }
    // A blank label (e.g. a unit that is only a space) takes no room
    for (auto* list : { &row.right, &row.below })
    {
        for (HWND hWnd : *list)
        {
            CString text = GetWndText(hWnd);
            wchar_t class_name[16]{};
            ::GetClassNameW(hWnd, class_name, static_cast<int>(_countof(class_name)));
            if (_wcsicmp(class_name, L"Static") == 0 && !text.IsEmpty() && text.Trim().IsEmpty())
                ::ShowWindow(hWnd, SW_HIDE);
        }
    }
    if (card.advanced)
    {
        for (HWND hWnd : { row.title, row.desc })
            if (hWnd != NULL)
                ::SetProp(hWnd, ADVANCED_PROP, reinterpret_cast<HANDLE>(1));
        for (auto* list : { &row.right, &row.below })
            for (HWND hWnd : *list)
                ::SetProp(hWnd, ADVANCED_PROP, reinterpret_cast<HANDLE>(1));
    }
    card.rows.push_back(row);
    return card.rows.back();
}

void CTabDlg::UseAsRowDescription(HWND hDesc)
{
    if (hDesc == NULL || m_row_cards.empty() || m_row_cards.back().rows.empty())
        return;
    SettingRow& row = m_row_cards.back().rows.back();
    row.desc = hDesc;
    m_row_desc.push_back(hDesc);
    ::SetWindowLong(hDesc, GWL_STYLE, ::GetWindowLong(hDesc, GWL_STYLE) | SS_NOPREFIX);
    if (m_row_cards.back().advanced)
        ::SetProp(hDesc, ADVANCED_PROP, reinterpret_cast<HANDLE>(1));
}

/////////////////////////////////////////////////////////////////////////////
// Toggle switches and mirrored descriptions

const wchar_t* const CTabDlg::SWITCH_PROP = L"CheckIT.Switch";

namespace
{
    const UINT_PTR SWITCH_SUBCLASS_ID{ 0x434B5357 };
    const UINT_PTR MIRROR_SUBCLASS_ID{ 0x434B4D45 };
    const wchar_t* const SWITCH_LABEL_PROP = L"CheckIT.SwitchLabel";    // on the switch: its row title label
    const wchar_t* const SWITCH_OF_PROP = L"CheckIT.SwitchOf";          // on the label: its switch
    const wchar_t* const SWITCH_HOT_PROP = L"CheckIT.SwitchHot";
    const wchar_t* const MIRROR_DESC_PROP = L"CheckIT.MirrorDesc";      // on a mirrored edit box: its description label

    HFONT GetPageFont(HWND hPage)
    {
        HFONT hFont = NULL;
        for (HWND hChild = ::GetWindow(hPage, GW_CHILD); hChild != NULL && hFont == NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
            hFont = reinterpret_cast<HFONT>(::SendMessage(hChild, WM_GETFONT, 0, 0));
        return hFont;
    }

    COLORREF Blend(COLORREF a, COLORREF b, int percent_b)
    {
        auto mix = [&](int ca, int cb) { return (ca * (100 - percent_b) + cb * percent_b) / 100; };
        return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)), mix(GetBValue(a), GetBValue(b)));
    }

    void AddPill(Gdiplus::GraphicsPath& path, Gdiplus::REAL l, Gdiplus::REAL t, Gdiplus::REAL w, Gdiplus::REAL h)
    {
        const Gdiplus::REAL d = (w < h ? w : h);
        path.AddArc(l, t, d, d, 90, 180);
        path.AddArc(l + w - d, t, d, d, 270, 180);
        path.CloseFigure();
    }

    Gdiplus::Color GdiColor(COLORREF color, BYTE alpha = 255)
    {
        return Gdiplus::Color(alpha, GetRValue(color), GetGValue(color), GetBValue(color));
    }
}

int CTabDlg::GetSwitchWidth()
{
    if (m_switch_width > 0 && m_switch_width_dpi == DPI(96))
        return m_switch_width;
    CClientDC dc(this);
    HFONT hFont = GetPageFont(m_hWnd);
    HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(dc.GetSafeHdc(), hFont) : NULL;
    int text_width = 0;
    for (LPCTSTR key : { _T("TXT_SWITCH_ON"), _T("TXT_SWITCH_OFF") })
        text_width = max(text_width, static_cast<int>(dc.GetTextExtent(CCommon::LoadText(key)).cx));
    if (old_font != NULL)
        ::SelectObject(dc.GetSafeHdc(), old_font);
    m_switch_width = text_width + DPI(12) + DPI(40) + DPI(4);
    m_switch_width_dpi = DPI(96);
    return m_switch_width;
}

void CTabDlg::PaintSwitch(HWND hWnd, HDC hdc)
{
    CRect rc;
    ::GetClientRect(hWnd, rc);
    if (rc.IsRectEmpty())
        return;
    CDC* pTarget = CDC::FromHandle(hdc);
    CDC mem;
    mem.CreateCompatibleDC(pTarget);
    CBitmap bitmap;
    bitmap.CreateCompatibleBitmap(pTarget, rc.Width(), rc.Height());
    CBitmap* pOldBitmap = mem.SelectObject(&bitmap);

    const bool dark = IsDarkTheme();
    const bool hc = IsHighContrastTheme();
    const CardColors card_colors = GetCardColors(dark, hc);
    // The background the page gives the control (the card colour on a card)
    HBRUSH hBrush = reinterpret_cast<HBRUSH>(::SendMessage(::GetParent(hWnd), WM_CTLCOLORBTN, reinterpret_cast<WPARAM>(mem.GetSafeHdc()), reinterpret_cast<LPARAM>(hWnd)));
    if (hBrush != NULL)
        ::FillRect(mem.GetSafeHdc(), rc, hBrush);
    else
        mem.FillSolidRect(rc, card_colors.card);

    const bool checked = (::SendMessage(hWnd, BM_GETCHECK, 0, 0) == BST_CHECKED);
    const bool enabled = (::IsWindowEnabled(hWnd) != FALSE);
    // Eased states (FluentControls): the knob glides between the ends, the track fills with the accent
    const float on = Fluent::GetProgress(hWnd, Fluent::CHECK);
    const float hot = enabled ? Fluent::GetProgress(hWnd, Fluent::HOT) : 0.f;
    const float pressed = enabled ? Fluent::GetProgress(hWnd, Fluent::PRESSED) : 0.f;

    const int track_w = DPI(40), track_h = DPI(20);
    const CRect rc_track(rc.right - track_w - DPI(2), rc.CenterPoint().y - track_h / 2, rc.right - DPI(2), rc.CenterPoint().y - track_h / 2 + track_h);
    COLORREF text_color{}, off_border{}, off_knob{}, on_fill{}, on_knob{};
    if (hc)
    {
        text_color = ::GetSysColor(enabled ? COLOR_BTNTEXT : COLOR_GRAYTEXT);
        on_fill = ::GetSysColor(enabled ? COLOR_HIGHLIGHT : COLOR_GRAYTEXT);
        off_border = off_knob = text_color;
        on_knob = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
    }
    else if (!enabled)
    {
        const COLORREF disabled = dark ? RGB(0x5E, 0x60, 0x6B) : RGB(0xBF, 0xC2, 0xCC);
        text_color = card_colors.header_disabled;
        on_fill = off_border = off_knob = disabled;
        on_knob = card_colors.card;
    }
    else
    {
        const Fluent::Palette palette = Fluent::GetPalette(dark);
        text_color = card_colors.header;
        on_fill = Fluent::Blend(Fluent::Blend(palette.accent, palette.accent_hover, hot), palette.accent_pressed, pressed);
        on_knob = palette.on_accent;
        off_border = off_knob = GetSecondaryTextColor(dark);
    }

    {
        Gdiplus::Graphics graphics(mem.GetSafeHdc());
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        const Gdiplus::REAL l = static_cast<Gdiplus::REAL>(rc_track.left), t = static_cast<Gdiplus::REAL>(rc_track.top);
        const Gdiplus::REAL w = static_cast<Gdiplus::REAL>(rc_track.Width()), h = static_cast<Gdiplus::REAL>(rc_track.Height());
        Gdiplus::GraphicsPath track;
        AddPill(track, l + 0.5f, t + 0.5f, w - 1.f, h - 1.f);
        if (!hc && hot > 0.f && on < 1.f)
        {
            Gdiplus::SolidBrush brush(GdiColor(text_color, static_cast<BYTE>(20.f * hot * (1.f - on))));
            graphics.FillPath(&brush, &track);
        }
        if (on > 0.f)
        {
            Gdiplus::SolidBrush brush(GdiColor(on_fill, static_cast<BYTE>(255.f * on)));
            graphics.FillPath(&brush, &track);
        }
        if (on < 1.f)
        {
            Gdiplus::Pen pen(GdiColor(off_border, static_cast<BYTE>(255.f * (1.f - on))), 1.f);
            graphics.DrawPath(&pen, &track);
        }
        // The knob: 12 px, 14 px under the mouse, stretched while pressed; it glides with `on`
        const Gdiplus::REAL knob_h = static_cast<Gdiplus::REAL>(DPI(12)) + static_cast<Gdiplus::REAL>(DPI(2)) * max(hot, pressed);
        const Gdiplus::REAL knob_w = knob_h + static_cast<Gdiplus::REAL>(DPI(3)) * pressed;
        const Gdiplus::REAL inset = (h - knob_h) / 2.f;
        const Gdiplus::REAL x_off = l + inset, x_on = l + w - inset - knob_w;
        const Gdiplus::REAL knob_x = x_off + (x_on - x_off) * on;
        Gdiplus::GraphicsPath knob_path;
        AddPill(knob_path, knob_x, t + inset, knob_w, knob_h);
        Gdiplus::SolidBrush knob_brush(GdiColor(Fluent::Blend(off_knob, on_knob, on)));
        graphics.FillPath(&knob_brush, &knob_path);

        // Keyboard focus: a rounded outline around the track
        if (::GetFocus() == hWnd && (::SendMessage(hWnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) == 0)
        {
            const Gdiplus::REAL o = static_cast<Gdiplus::REAL>(DPI(3));
            Gdiplus::GraphicsPath focus;
            AddPill(focus, l - o, t - o, w + 2.f * o, h + 2.f * o);
            Gdiplus::Pen pen(GdiColor(hc ? ::GetSysColor(COLOR_BTNTEXT) : card_colors.header), static_cast<Gdiplus::REAL>(max(2, DPI(2))));
            graphics.DrawPath(&pen, &focus);
        }
    }

    // "On" / "Off" next to the track
    const CString text = CCommon::LoadText(checked ? _T("TXT_SWITCH_ON") : _T("TXT_SWITCH_OFF"));
    HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hWnd, WM_GETFONT, 0, 0));
    HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(mem.GetSafeHdc(), hFont) : NULL;
    CRect rc_text(rc.left, rc.top, rc_track.left - DPI(12), rc.bottom);
    mem.SetBkMode(TRANSPARENT);
    mem.SetTextColor(text_color);
    mem.DrawText(text, rc_text, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    if (old_font != NULL)
        ::SelectObject(mem.GetSafeHdc(), old_font);

    pTarget->BitBlt(0, 0, rc.Width(), rc.Height(), &mem, 0, 0, SRCCOPY);
    mem.SelectObject(pOldBitmap);
}

LRESULT CALLBACK CTabDlg::SwitchSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    CTabDlg* pPage = reinterpret_cast<CTabDlg*>(dwRefData);
    switch (uMsg)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(hWnd, &ps);
        pPage->PaintSwitch(hWnd, hdc);
        ::EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_PRINTCLIENT:
        pPage->PaintSwitch(hWnd, reinterpret_cast<HDC>(wParam));
        return 0;
    case WM_ERASEBKGND:
        return TRUE;
    case WM_MOUSEMOVE:
        if (::GetProp(hWnd, SWITCH_HOT_PROP) == NULL)
        {
            ::SetProp(hWnd, SWITCH_HOT_PROP, reinterpret_cast<HANDLE>(1));
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hWnd, 0 };
            ::TrackMouseEvent(&tme);
        }
        break;
    case WM_MOUSELEAVE:
        ::RemoveProp(hWnd, SWITCH_HOT_PROP);
        break;
    case WM_SETTEXT:
    {
        // A page renaming the check box renames the row title
        HWND hLabel = static_cast<HWND>(::GetProp(hWnd, SWITCH_LABEL_PROP));
        if (hLabel != NULL)
            ::SetWindowText(hLabel, reinterpret_cast<LPCTSTR>(lParam));
        break;
    }
    case WM_ENABLE:
    {
        HWND hLabel = static_cast<HWND>(::GetProp(hWnd, SWITCH_LABEL_PROP));
        if (hLabel != NULL)
            ::InvalidateRect(hLabel, NULL, TRUE);
        break;
    }
    case WM_SHOWWINDOW:
    {
        // Shown or hidden by the page: the row title goes with it
        HWND hLabel = static_cast<HWND>(::GetProp(hWnd, SWITCH_LABEL_PROP));
        if (hLabel != NULL && lParam == 0)
            ::ShowWindow(hLabel, wParam ? SW_SHOWNA : SW_HIDE);
        break;
    }
    case WM_NCDESTROY:
    {
        HWND hLabel = static_cast<HWND>(::GetProp(hWnd, SWITCH_LABEL_PROP));
        if (hLabel != NULL && ::IsWindow(hLabel))
            ::RemoveProp(hLabel, SWITCH_OF_PROP);
        ::RemoveProp(hWnd, SWITCH_LABEL_PROP);
        ::RemoveProp(hWnd, SWITCH_HOT_PROP);
        ::RemoveProp(hWnd, SWITCH_PROP);
        ::RemoveWindowSubclass(hWnd, SwitchSubclassProc, uIdSubclass);
        break;
    }
    }
    LRESULT result = ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
    if (uMsg != WM_NCDESTROY && uMsg != WM_DESTROY && ::IsWindow(hWnd))
    {
        // Eased states: hover, press, on/off
        if (uMsg == WM_MOUSEMOVE)
            Fluent::SetTarget(hWnd, Fluent::HOT, 1.f, 120);
        else if (uMsg == WM_MOUSELEAVE)
            Fluent::SetTarget(hWnd, Fluent::HOT, 0.f, 180);
        else if (uMsg == BM_SETSTATE)
            Fluent::SetTarget(hWnd, Fluent::PRESSED, wParam ? 1.f : 0.f, wParam ? 60 : 160);
        // On/off: only after the messages that can change it (BM_GETCHECK itself would recurse)
        if (uMsg == BM_SETCHECK || uMsg == BM_CLICK || uMsg == WM_LBUTTONUP || uMsg == WM_KEYUP || uMsg == WM_CHAR)
            Fluent::SetTarget(hWnd, Fluent::CHECK, ::SendMessage(hWnd, BM_GETCHECK, 0, 0) == BST_CHECKED ? 1.f : 0.f, 200);
    }
    // The button draws some state changes itself, outside WM_PAINT: paint the switch over them at once
    switch (uMsg)
    {
    case BM_SETCHECK: case BM_SETSTATE: case BM_CLICK: case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE:
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: case WM_KEYDOWN: case WM_KEYUP: case WM_UPDATEUISTATE:
    case WM_MOUSEMOVE: case WM_MOUSELEAVE: case WM_CAPTURECHANGED: case WM_SETTEXT: case WM_THEMECHANGED:
        if (::IsWindow(hWnd) && ::IsWindowVisible(hWnd))
            ::RedrawWindow(hWnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        break;
    }
    return result;
}

void CTabDlg::ConvertTitleChecksToSwitches()
{
    HFONT hFont = GetPageFont(m_hWnd);
    for (SettingCard& card : m_row_cards)
    {
        for (SettingRow& row : card.rows)
        {
            if (row.title == NULL || GetRowCtrlKind(row.title) != RowCtrlKind::Check || IsSwitch(row.title))
                continue;
            const LONG type = ::GetWindowLong(row.title, GWL_STYLE) & BS_TYPEMASK;
            if (type == BS_3STATE || type == BS_AUTO3STATE)
                continue;
            HWND hCheck = row.title;
            const bool visible = (::GetWindowLong(hCheck, GWL_STYLE) & WS_VISIBLE) != 0;
            HWND hLabel = ::CreateWindowExW(0, L"Static", GetWndText(hCheck), WS_CHILD | (visible ? WS_VISIBLE : 0) | SS_LEFT,
                0, 0, 10, 10, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATIC)), AfxGetInstanceHandle(), nullptr);
            if (hLabel == NULL)
                continue;
            if (hFont != NULL)
                ::SendMessage(hLabel, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), FALSE);
            if (::GetProp(hCheck, ADVANCED_PROP) != NULL)
                ::SetProp(hLabel, ADVANCED_PROP, reinterpret_cast<HANDLE>(1));
            ::SetProp(hCheck, SWITCH_PROP, reinterpret_cast<HANDLE>(1));
            ::SetProp(hCheck, SWITCH_LABEL_PROP, hLabel);
            ::SetProp(hLabel, SWITCH_OF_PROP, hCheck);
            ::SetWindowLong(hCheck, GWL_STYLE, ::GetWindowLong(hCheck, GWL_STYLE) & ~BS_MULTILINE);
            ::SetWindowSubclass(hCheck, SwitchSubclassProc, SWITCH_SUBCLASS_ID, reinterpret_cast<DWORD_PTR>(this));
            Fluent::SetTarget(hCheck, Fluent::HOT, 0.f);
            Fluent::SetTarget(hCheck, Fluent::PRESSED, 0.f);
            Fluent::SetTarget(hCheck, Fluent::CHECK, ::SendMessage(hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED ? 1.f : 0.f);
            m_switches.push_back(hCheck);
            row.title = hLabel;
            row.right.push_back(hCheck);
        }
    }
}

LRESULT CALLBACK CTabDlg::MirrorEditSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    CTabDlg* pPage = reinterpret_cast<CTabDlg*>(dwRefData);
    if (uMsg == WM_NCDESTROY)
    {
        ::RemoveProp(hWnd, MIRROR_DESC_PROP);
        ::RemoveWindowSubclass(hWnd, MirrorEditSubclassProc, uIdSubclass);
    }
    LRESULT result = ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
    if (uMsg == WM_SETTEXT)
    {
        HWND hDesc = static_cast<HWND>(::GetProp(hWnd, MIRROR_DESC_PROP));
        if (hDesc != NULL)
        {
            CString text = (lParam != 0) ? CString(reinterpret_cast<LPCTSTR>(lParam)) : CString();
            if (text.IsEmpty())
            {
                auto iter = pPage->m_mirror_empty_text.find(hWnd);
                if (iter != pPage->m_mirror_empty_text.end())
                    text = iter->second;
            }
            ::SetWindowText(hDesc, text);
        }
    }
    return result;
}

void CTabDlg::MirrorEditAsRowDescription(HWND hEdit, LPCTSTR empty_key)
{
    if (hEdit == NULL || m_row_cards.empty() || m_row_cards.back().rows.empty())
        return;
    HWND hDesc = CreateWindowExW(0, L"Static", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
        0, 0, 10, 10, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATIC)), AfxGetInstanceHandle(), nullptr);
    if (hDesc == NULL)
        return;
    HFONT hFont = GetPageFont(m_hWnd);
    if (hFont != NULL)
        ::SendMessage(hDesc, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), FALSE);
    const CString empty_text = (empty_key != nullptr) ? CCommon::LoadText(empty_key) : CString();
    m_mirror_empty_text[hEdit] = empty_text;
    CString text = GetWndText(hEdit);
    ::SetWindowText(hDesc, text.IsEmpty() ? empty_text : text);
    ::SetProp(hEdit, MIRROR_DESC_PROP, hDesc);
    ::SetWindowSubclass(hEdit, MirrorEditSubclassProc, MIRROR_SUBCLASS_ID, reinterpret_cast<DWORD_PTR>(this));
    ::ShowWindow(hEdit, SW_HIDE);
    m_mirror_edits.push_back(hEdit);
    UseAsRowDescription(hDesc);
}

void CTabDlg::AddAdvancedToggle()
{
    // A card of its own, without a header
    SettingCard card;
    card.group = ::CreateWindowExW(0, L"Button", L"", WS_CHILD | BS_GROUPBOX, 0, 0, 0, 0, m_hWnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATIC)), AfxGetInstanceHandle(), nullptr);
    m_row_cards.push_back(card);
    m_advanced_card = card.group;
    HFONT hFont = NULL;
    for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL && hFont == NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
        hFont = reinterpret_cast<HFONT>(::SendMessage(hChild, WM_GETFONT, 0, 0));
    m_advanced_button = ::CreateWindowExW(0, L"Button", CCommon::LoadText(L"TXT_SETTINGS_ADVANCED_SHOW"), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, DPI(96), DPI(24), m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_ADVANCED_TOGGLE)), AfxGetInstanceHandle(), nullptr);
    if (m_advanced_button != NULL && hFont != NULL)
        ::SendMessage(m_advanced_button, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), FALSE);
    HWND hTitle = CreateRowLabel(L"TXT_SETTINGS_ADVANCED_TITLE");
    AddRow(hTitle, L"TXT_SETTINGS_ADVANCED_DESC", { m_advanced_button });
    if (m_advanced_button != NULL)
    {
        CAccHelper::SetName(m_advanced_button, CCommon::LoadText(L"TXT_SETTINGS_ADVANCED_SHOW_ACC"));
        m_acc_annotated.push_back(m_advanced_button);
    }
}

void CTabDlg::ShowAdvancedControls()
{
    for (const SettingCard& card : m_row_cards)
    {
        if (!card.advanced)
            continue;
        for (const SettingRow& row : card.rows)
        {
            for (HWND hWnd : { row.title, row.desc })
                if (hWnd != NULL)
                    ::ShowWindow(hWnd, m_advanced_expanded ? SW_SHOWNA : SW_HIDE);
            for (const auto* list : { &row.right, &row.below })
                for (HWND hWnd : *list)
                    ::ShowWindow(hWnd, m_advanced_expanded ? SW_SHOWNA : SW_HIDE);
        }
    }
    if (m_advanced_button != NULL)
    {
        ::SetWindowText(m_advanced_button, CCommon::LoadText(m_advanced_expanded ? L"TXT_SETTINGS_ADVANCED_HIDE" : L"TXT_SETTINGS_ADVANCED_SHOW"));
        CAccHelper::SetName(m_advanced_button, CCommon::LoadText(m_advanced_expanded ? L"TXT_SETTINGS_ADVANCED_HIDE_ACC" : L"TXT_SETTINGS_ADVANCED_SHOW_ACC"));
    }
}

void CTabDlg::SetAdvancedExpanded(bool expanded)
{
    m_advanced_expanded = expanded;
    ShowAdvancedControls();
    if (m_hWnd != NULL && m_scroll_enable)
        RefreshRowLayout();
}

void CTabDlg::OnAdvancedToggle()
{
    SetAdvancedExpanded(!m_advanced_expanded);
    // Show the first advanced option after expanding
    if (m_advanced_expanded)
    {
        for (const SettingCard& card : m_row_cards)
        {
            if (!card.advanced)
                continue;
            CRect rc_card;
            ::GetWindowRect(card.group, rc_card);
            ScreenToClient(rc_card);
            CRect rc_client;
            GetClientRect(rc_client);
            if (rc_card.top > rc_client.bottom - DPI(80))
                ScrollWindowSimple(-(rc_card.top - (rc_client.bottom - DPI(80)) + DPI(40)));
            break;
        }
    }
}

void CTabDlg::RefreshRowLayout()
{
    if (!HasRowLayout() || m_hWnd == NULL)
        return;
    CRect rc_client;
    GetClientRect(rc_client);
    if (m_scroll_enable)
        SetScrollbarInfo(rc_client.Height(), 0);
    else
        LayoutRows();
    Invalidate();
}

void CTabDlg::OrderRowControls()
{
    // Tab order = reading order of the rows. Every control starts a group of its own, except radio buttons that
    // follow each other (one radio group).
    HWND hPrev = NULL;
    bool prev_radio = false;
    auto place = [&](HWND hWnd) {
        if (hWnd == NULL)
            return;
        ::SetWindowPos(hWnd, hPrev == NULL ? HWND_TOP : hPrev, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        hPrev = hWnd;
        const bool radio = (GetRowCtrlKind(hWnd) == RowCtrlKind::Radio);
        LONG style = ::GetWindowLong(hWnd, GWL_STYLE);
        if (radio && prev_radio)
            style &= ~WS_GROUP;
        else
            style |= WS_GROUP;
        ::SetWindowLong(hWnd, GWL_STYLE, style);
        prev_radio = radio;
    };
    for (const SettingCard& card : m_row_cards)
    {
        place(card.group);
        prev_radio = false;
        for (const SettingRow& row : card.rows)
        {
            place(row.title);
            place(row.desc);
            for (HWND hWnd : row.right)
                place(hWnd);
            for (HWND hWnd : row.below)
                place(hWnd);
            prev_radio = false;
        }
    }
    // The controls the rows do not use go after them; unused group boxes are not drawn
    std::set<HWND> used;
    for (const SettingCard& card : m_row_cards)
    {
        used.insert(card.group);
        for (const SettingRow& row : card.rows)
        {
            used.insert(row.title);
            used.insert(row.desc);
            used.insert(row.right.begin(), row.right.end());
            used.insert(row.below.begin(), row.below.end());
        }
    }
    for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
    {
        if (used.count(hChild) == 0 && IsGroupBox(hChild))
            ::SetWindowPos(hChild, NULL, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void CTabDlg::LayoutRows()
{
    if (!HasRowLayout() || m_in_row_layout || m_hWnd == NULL)
        return;
    m_in_row_layout = true;
    if (!m_rows_ordered)
    {
        ConvertTitleChecksToSwitches();
        Fluent::AttachChildren(m_hWnd, true);
        OrderRowControls();
        ShowAdvancedControls();
        m_rows_ordered = true;
    }

    CRect rc_client;
    GetClientRect(rc_client);
    const int margin = max(0, m_row_margin_left);
    const int card_left = margin;
    const int card_width = max(DPI(240), rc_client.Width() - 2 * margin);
    const int pad_x = DPI(16);                  // inside a row card
    const int inner_left = card_left + pad_x;
    const int inner_width = card_width - 2 * pad_x;
    const int pad_y = DPI(12);                  // a row without description is 48 px high
    const int glyph = DPI(30);                  // check box / radio glyph (FluentControls: 18 px + gaps), for measuring
    const int glyph_text = DPI(27);             // where the text of a check box starts
    const int gap = DPI(8);
    const int option_gap = DPI(24);

    CClientDC dc(this);
    HFONT hFont = NULL;
    for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL && hFont == NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
        hFont = reinterpret_cast<HFONT>(::SendMessage(hChild, WM_GETFONT, 0, 0));
    HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(dc.GetSafeHdc(), hFont) : NULL;
    TEXTMETRIC tm{};
    dc.GetTextMetrics(&tm);
    const int line_height = tm.tmHeight + tm.tmExternalLeading;

    auto text_size = [&](HWND hWnd, int max_width, bool no_prefix) {
        CString text = GetWndText(hWnd);
        CRect rc(0, 0, max(1, max_width), 0);
        if (text.IsEmpty())
            return CSize(0, line_height);
        dc.DrawText(text, rc, DT_CALCRECT | DT_WORDBREAK | DT_LEFT | (no_prefix ? DT_NOPREFIX : 0));
        return CSize(rc.Width(), max(line_height, rc.Height()));
    };
    auto ctrl_rect = [&](HWND hWnd) {
        CRect rc;
        ::GetWindowRect(hWnd, rc);
        ScreenToClient(rc);
        return rc;
    };
    // Natural size of a control on the right or under the title
    auto ctrl_size = [&](HWND hWnd) {
        const CRect rc = ctrl_rect(hWnd);
        if (IsSwitch(hWnd))
            return CSize(GetSwitchWidth(), DPI(28));
        switch (GetRowCtrlKind(hWnd))
        {
        case RowCtrlKind::Static:
        {
            CSize size = text_size(hWnd, DPI(400), (::GetWindowLong(hWnd, GWL_STYLE) & SS_NOPREFIX) != 0);
            return CSize(size.cx + 2, size.cy);
        }
        case RowCtrlKind::Check:
        case RowCtrlKind::Radio:
        {
            CSize size = text_size(hWnd, DPI(400), false);
            return CSize(size.cx + glyph, max(size.cy, DPI(20)));
        }
        case RowCtrlKind::Push:
        {
            // Sized to the text (the template widths were made for a grid), with room for an icon
            int width = text_size(hWnd, DPI(400), false).cx + DPI(32);
            if (::SendMessage(hWnd, BM_GETIMAGE, IMAGE_ICON, 0) != 0)
                width += DPI(20);
            return CSize(max(width, DPI(96)), DPI(32));
        }
        case RowCtrlKind::Combo:
            return CSize(max(min(static_cast<int>(rc.Width()), DPI(280)), DPI(72)), rc.Height());
        case RowCtrlKind::Edit:
            return CSize(max(min(static_cast<int>(rc.Width()), DPI(280)), DPI(64)), DPI(32));
        default:
            return CSize(rc.Width(), rc.Height());
        }
    };
    auto place = [&](HWND hWnd, int x, int y, int cx, int cy) {
        if (GetRowCtrlKind(hWnd) == RowCtrlKind::Combo)
        {
            // The window height of a combo box includes its drop-down list
            CRect rc_drop;
            ::SendMessage(hWnd, CB_GETDROPPEDCONTROLRECT, 0, reinterpret_cast<LPARAM>(&rc_drop));
            cy = max(cy, static_cast<int>(rc_drop.Height()));
        }
        ::SetWindowPos(hWnd, NULL, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
    };
    // Options flowing from x0 to the right edge, wrapping; returns the height used
    auto flow = [&](const std::vector<HWND>& ctrls, int x0, int y0) {
        int x = x0, y = y0, line = 0;
        for (HWND hWnd : ctrls)
        {
            if (!IsRowCtrlVisible(hWnd))
                continue;
            CSize size = ctrl_size(hWnd);
            if (GetRowCtrlKind(hWnd) == RowCtrlKind::Edit)
                size.cx = inner_left + inner_width - x0;     // an edit box under the title (a path) gets a line of its own
            size.cx = min(static_cast<int>(size.cx), inner_left + inner_width - x0);
            if (x > x0 && x + size.cx > inner_left + inner_width)
            {
                y += line + DPI(4);
                x = x0;
                line = 0;
            }
            line = max(line, static_cast<int>(size.cy));
            x += size.cx + (GetRowCtrlKind(hWnd) == RowCtrlKind::Check || GetRowCtrlKind(hWnd) == RowCtrlKind::Radio ? option_gap : gap);
        }
        // Second pass: place, centred on their line
        x = x0; y = y0; line = 0;
        std::vector<std::pair<HWND, CRect>> current;
        auto flush = [&]() {
            for (auto& item : current)
                place(item.first, item.second.left, y + (line - item.second.Height()) / 2, item.second.Width(), item.second.Height());
            current.clear();
        };
        for (HWND hWnd : ctrls)
        {
            if (!IsRowCtrlVisible(hWnd))
                continue;
            CSize size = ctrl_size(hWnd);
            if (GetRowCtrlKind(hWnd) == RowCtrlKind::Edit)
                size.cx = inner_left + inner_width - x0;     // an edit box under the title (a path) gets a line of its own
            size.cx = min(static_cast<int>(size.cx), inner_left + inner_width - x0);
            if (x > x0 && x + size.cx > inner_left + inner_width)
            {
                flush();
                y += line + DPI(4);
                x = x0;
                line = 0;
            }
            current.push_back({ hWnd, CRect(CPoint(x, 0), size) });
            line = max(line, static_cast<int>(size.cy));
            x += size.cx + (GetRowCtrlKind(hWnd) == RowCtrlKind::Check || GetRowCtrlKind(hWnd) == RowCtrlKind::Radio ? option_gap : gap);
        }
        flush();
        return (y - y0) + line;
    };

    int y = max(0, m_row_margin_top);
    for (SettingCard& card : m_row_cards)
    {
        card.dividers.clear();
        bool any_row = false;
        for (const SettingRow& row : card.rows)
        {
            bool visible = IsRowCtrlVisible(row.title);
            for (HWND hWnd : row.right)
                visible = visible || IsRowCtrlVisible(hWnd);
            for (HWND hWnd : row.below)
                visible = visible || IsRowCtrlVisible(hWnd);
            any_row = any_row || visible;
        }
        if (!any_row || card.group == NULL)
        {
            if (card.group != NULL)
                ::SetWindowPos(card.group, NULL, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE);
            continue;
        }
        const int card_top = y;
        const bool has_caption = ::GetWindowTextLength(card.group) > 0;
        // Section heading above the row cards
        card.header_height = has_caption ? DPI(34) : 0;
        card.row_spans.clear();
        y += card.header_height;
        bool first = true;
        for (const SettingRow& row : card.rows)
        {
            const bool title_visible = IsRowCtrlVisible(row.title);
            std::vector<HWND> right;
            for (HWND hWnd : row.right)
                if (IsRowCtrlVisible(hWnd))
                    right.push_back(hWnd);
            bool below_visible = false;
            for (HWND hWnd : row.below)
                below_visible = below_visible || IsRowCtrlVisible(hWnd);
            if (!title_visible && right.empty() && !below_visible)
            {
                if (row.desc != NULL)
                    ::ShowWindow(row.desc, SW_HIDE);
                continue;
            }
            if (row.desc != NULL && title_visible && !IsRowCtrlVisible(row.desc) && (!card.advanced || m_advanced_expanded))
                ::ShowWindow(row.desc, SW_SHOWNA);
            if (!first)
                y += DPI(4);            // the gap between two row cards
            first = false;
            const int row_card_top = y;
            const int row_top = y + pad_y;

            // Right controls: their total width; too wide next to the title: they go on a line under it
            int right_width = 0, right_height = 0;
            for (HWND hWnd : right)
            {
                const CSize size = ctrl_size(hWnd);
                right_width += size.cx + (right_width > 0 ? gap : 0);
                right_height = max(right_height, static_cast<int>(size.cy));
            }
            const bool title_is_option = title_visible && GetRowCtrlKind(row.title) != RowCtrlKind::Static;
            const bool stacked = title_visible && !right.empty() && right_width > inner_width * 55 / 100;
            const int left_width = (right.empty() || stacked || !title_visible) ? inner_width : inner_width - right_width - DPI(16);

            // Title and description
            int left_height = 0;
            CSize title_size, desc_size;
            const int indent = title_is_option ? glyph_text : 0;
            if (title_visible)
            {
                if (title_is_option)
                {
                    title_size = text_size(row.title, left_width - glyph, false);
                    const bool multi = title_size.cy > line_height;
                    LONG style = ::GetWindowLong(row.title, GWL_STYLE);
                    if (multi != ((style & BS_MULTILINE) != 0))
                        ::SetWindowLong(row.title, GWL_STYLE, multi ? (style | BS_MULTILINE) : (style & ~BS_MULTILINE));
                    title_size.cx = min(left_width, static_cast<int>(title_size.cx) + glyph);
                    title_size.cy = max(static_cast<int>(title_size.cy), DPI(20));
                }
                else
                {
                    title_size = text_size(row.title, left_width, false);
                    title_size.cx = left_width;
                }
                left_height = title_size.cy;
                if (row.desc != NULL && IsRowCtrlVisible(row.desc))
                {
                    desc_size = text_size(row.desc, left_width - indent, true);
                    left_height += DPI(2) + desc_size.cy;
                }
            }
            const int line = (title_visible || !right.empty()) ? max(max(left_height, stacked ? 0 : right_height), DPI(24)) : 0;
            if (title_visible)
            {
                const int top = row_top + (line - left_height) / 2;
                place(row.title, inner_left, top, title_size.cx, title_size.cy);
                if (row.desc != NULL && IsRowCtrlVisible(row.desc))
                    place(row.desc, inner_left + indent, top + title_size.cy + DPI(2), left_width - indent, desc_size.cy);
            }
            int bottom = row_top + line;
            if (!right.empty())
            {
                if (stacked)
                {
                    bottom += DPI(6);
                    std::vector<HWND> ctrls(right.begin(), right.end());
                    bottom += flow(ctrls, inner_left + indent, bottom);
                }
            }
            if (below_visible)
            {
                if (line > 0)
                    bottom += DPI(6);
                bottom += flow(row.below, inner_left + indent, bottom);
            }
            // Controls on the right: vertically centred on the whole row (also when options sit under the title)
            if (!right.empty() && !stacked)
            {
                int x = inner_left + inner_width - right_width;
                if (!title_visible)
                    x = inner_left;
                const int span = (title_visible && below_visible) ? (bottom - row_top) : line;
                for (HWND hWnd : right)
                {
                    const CSize size = ctrl_size(hWnd);
                    place(hWnd, x, row_top + (span - size.cy) / 2, size.cx, size.cy);
                    x += size.cx + gap;
                }
            }
            y = bottom + pad_y;
            card.row_spans.push_back({ row_card_top - card_top, y - card_top });
        }
        ::SetWindowPos(card.group, NULL, card_left, card_top, card_width, y - card_top, SWP_NOZORDER | SWP_NOACTIVATE);
        y += DPI(16);       // the space before the next section
    }
    if (old_font != NULL)
        ::SelectObject(dc.GetSafeHdc(), old_font);
    m_in_row_layout = false;
}
