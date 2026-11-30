// CLinkStatic.cpp: 实现文件

#include "stdafx.h"
#include "TrafficMonitor.h"
#include "LinkStatic.h"
#include "AccHelper.h"
#include "DarkModeHelper.h"


// CLinkStatic

IMPLEMENT_DYNAMIC(CLinkStatic, CStatic)

CLinkStatic::CLinkStatic()
{

}

CLinkStatic::~CLinkStatic()
{
}


void CLinkStatic::SetBackgroundColor(COLORREF background_color)
{
    m_back_color = background_color;
}

void CLinkStatic::SetURL(CString strURL)
{
	m_strURL = strURL;
	UpdateLinkState();
}

CString CLinkStatic::GetURL() const
{
	return m_strURL;
}


BEGIN_MESSAGE_MAP(CLinkStatic, CStatic)
	ON_WM_MOUSEMOVE()
	ON_WM_LBUTTONUP()
	ON_WM_MOUSEHOVER()
	ON_WM_MOUSELEAVE()
	ON_WM_SETCURSOR()
	ON_WM_PAINT()
    ON_MESSAGE(WM_PRINTCLIENT, &CLinkStatic::OnPrintClient)
	ON_MESSAGE(WM_GETDLGCODE, &CLinkStatic::OnGetDlgCode)
	ON_WM_KEYDOWN()
	ON_WM_SETFOCUS()
	ON_WM_KILLFOCUS()
	ON_WM_DESTROY()
END_MESSAGE_MAP()



// CLinkStatic 消息处理程序

bool CLinkStatic::IsLinkValid() const
{
    return (!m_link_is_url || !m_strURL.IsEmpty());
}

void CLinkStatic::OnMouseMove(UINT nFlags, CPoint point)
{
	// TODO: 在此添加消息处理程序代码和/或调用默认值
	TRACKMOUSEEVENT tme;
	tme.cbSize = sizeof(tme);
	tme.hwndTrack = m_hWnd;
	tme.dwFlags = TME_LEAVE | TME_HOVER;
	tme.dwHoverTime = 1;
	_TrackMouseEvent(&tme);
}


void CLinkStatic::OnLButtonUp(UINT nFlags, CPoint point)
{
	// TODO: 在此添加消息处理程序代码和/或调用默认值
	Activate();
}


void CLinkStatic::Activate()
{
	if (m_link_is_url)
	{
		if (!m_strURL.IsEmpty())
			ShellExecute(NULL, _T("open"), m_strURL, NULL, NULL, SW_SHOW);	//打开超链接
	}
	else
	{
		CWnd* pParent{ GetParent() };
		if (pParent != nullptr)
			pParent->SendMessage(WM_LINK_CLICKED, (WPARAM)this);
	}
}


void CLinkStatic::OnMouseHover(UINT nFlags, CPoint point)
{
	// TODO: 在此添加消息处理程序代码和/或调用默认值
	if (!m_bHot)
	{
		m_bHot = true;
		Invalidate();
	}
	else
	{
		CStatic::OnMouseHover(nFlags, point);
	}
}


void CLinkStatic::OnMouseLeave()
{
	// TODO: 在此添加消息处理程序代码和/或调用默认值
	m_bHot = false;
	Invalidate();
}


BOOL CLinkStatic::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
	// TODO: 在此添加消息处理程序代码和/或调用默认值
	if (IsLinkValid() && m_bHot)
	{
		::SetCursor(::LoadCursor(NULL, MAKEINTRESOURCE(32649)));
		return TRUE;
	}

	return CStatic::OnSetCursor(pWnd, nHitTest, message);
}



void CLinkStatic::PaintLink(CDC& dc)
{
    CFont* base_font = GetFont();
    HFONT hBase = base_font != nullptr ? static_cast<HFONT>(base_font->GetSafeHandle()) : NULL;
    if (hBase != NULL && (m_hover_font.GetSafeHandle() == NULL || m_last_base_font != hBase))
    {
        if (m_hover_font.GetSafeHandle() != NULL)
            m_hover_font.DeleteObject();
        LOGFONT lf{};
        base_font->GetLogFont(&lf);
        lf.lfUnderline = TRUE;
        m_hover_font.CreateFontIndirect(&lf);
        m_last_base_font = hBase;
    }

    const bool has_focus = (GetFocus() == this);
    HGDIOBJ old_font = nullptr;
    if (IsLinkValid())
    {
        if (m_bHot || has_focus)        // underline the focused link too
            old_font = dc.SelectObject(&m_hover_font);
        else if (base_font != nullptr)
            old_font = dc.SelectObject(base_font);
        dc.SetTextColor(CDarkModeHelper::GetLinkTextColor(m_back_color));    // COLOR_HOTLIGHT is ~2.9:1 on a dark background
    }
    else
    {
        if (base_font != nullptr)
            old_font = dc.SelectObject(base_font);
        dc.SetTextColor(CDarkModeHelper::IsDarkMode() && !CDarkModeHelper::IsHighContrast()
            ? CDarkModeHelper::GetDarkPalette().secondary_text : GetSysColor(COLOR_WINDOWTEXT));
    }
    dc.SetBkMode(TRANSPARENT);
    CRect rect;
    this->GetClientRect(&rect);
    //画背景
    dc.FillSolidRect(rect, m_back_color);
    ///输出文字
    CString text;
    GetWindowText(text);
    if (text.GetLength() > 0)
    {
        dc.DrawText(text, rect, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    // Keyboard focus indicator around the text
    if (has_focus && IsLinkValid() && text.GetLength() > 0)
    {
        CRect rc_text{ rect };
        dc.DrawText(text, rc_text, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
        rc_text.top = rect.top;
        rc_text.bottom = rect.bottom;
        rc_text.right = min(rc_text.right + 1, rect.right);
        dc.SetTextColor(GetSysColor(COLOR_WINDOWTEXT));
        dc.SetBkColor(m_back_color);
        dc.DrawFocusRect(rc_text);
    }
    if (old_font != nullptr)
        dc.SelectObject(old_font);
}

void CLinkStatic::OnPaint()
{
    CPaintDC dc(this);
    PaintLink(dc);
}

LRESULT CLinkStatic::OnPrintClient(WPARAM wParam, LPARAM)
{
    CDC* pDC = CDC::FromHandle(reinterpret_cast<HDC>(wParam));
    if (pDC != nullptr)
        PaintLink(*pDC);
    return 0;
}


void CLinkStatic::PreSubclassWindow()
{
	// TODO: 在此添加专用代码和/或调用基类
	DWORD dwStyle = GetStyle();
	::SetWindowLong(GetSafeHwnd(), GWL_STYLE, dwStyle | SS_NOTIFY);

	CStatic::PreSubclassWindow();
	UpdateLinkState();
}


void CLinkStatic::UpdateLinkState()
{
	if (GetSafeHwnd() == NULL)
		return;
	if (IsLinkValid())
	{
		// A working link: keyboard reachable, announced as a link with a default action
		ModifyStyle(0, WS_TABSTOP);
		CAccHelper::SetRole(m_hWnd, ROLE_SYSTEM_LINK);
		CAccHelper::SetDefaultAction(m_hWnd, CCommon::LoadText(L"TXT_ACC_OPEN_LINK"));
	}
	else
	{
		// Plain text (e.g. a translator name without a URL)
		ModifyStyle(WS_TABSTOP, 0);
		CAccHelper::ClearProps(m_hWnd);
	}
}

LRESULT CLinkStatic::OnGetDlgCode(WPARAM wParam, LPARAM lParam)
{
	LRESULT code = Default();
	// Ask the dialog manager for Enter and Space so they can activate the link
	if (IsLinkValid() && CAccHelper::IsActivationKeyMsg(lParam))
		code |= DLGC_WANTMESSAGE;
	return code;
}

void CLinkStatic::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
	if ((nChar == VK_RETURN || nChar == VK_SPACE) && (nFlags & KF_REPEAT) == 0 && IsLinkValid())
	{
		Activate();
		return;
	}
	CStatic::OnKeyDown(nChar, nRepCnt, nFlags);
}

void CLinkStatic::OnSetFocus(CWnd* pOldWnd)
{
	CStatic::OnSetFocus(pOldWnd);
	Invalidate();
}

void CLinkStatic::OnKillFocus(CWnd* pNewWnd)
{
	CStatic::OnKillFocus(pNewWnd);
	Invalidate();
}

void CLinkStatic::OnDestroy()
{
	CAccHelper::ClearProps(m_hWnd);
	CStatic::OnDestroy();
}
