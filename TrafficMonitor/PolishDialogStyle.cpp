#include "stdafx.h"
#include "PolishDialogStyle.h"
#include "BaseDialog.h"
#include "DarkModeHelper.h"
#include "IconFont.h"
#include "FluentControls.h"
#include <gdiplus.h>

namespace
{
    int CALLBACK CheckFontFamilyProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lParam)
    {
        *reinterpret_cast<bool*>(lParam) = true;
        return 0;
    }

    bool HasFontFamily(const wchar_t* family_name)
    {
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(lf.lfFaceName, family_name, _TRUNCATE);
        bool found = false;
        HDC hdc = ::GetDC(nullptr);
        if (hdc != nullptr)
        {
            ::EnumFontFamiliesExW(hdc, &lf, CheckFontFamilyProc, reinterpret_cast<LPARAM>(&found), 0);
            ::ReleaseDC(nullptr, hdc);
        }
        return found;
    }

    Gdiplus::Color ToGdip(COLORREF c, BYTE a = 255)
    {
        return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
    }

    void BuildRoundRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius)
    {
        const float d = (std::min)(radius * 2.0f, (std::min)(rect.Width, rect.Height));
        if (d <= 0.5f)
        {
            path.AddRectangle(rect);
            return;
        }
        path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
        path.AddArc(rect.GetRight() - d, rect.Y, d, d, 270.0f, 90.0f);
        path.AddArc(rect.GetRight() - d, rect.GetBottom() - d, d, d, 0.0f, 90.0f);
        path.AddArc(rect.X, rect.GetBottom() - d, d, d, 90.0f, 90.0f);
        path.CloseFigure();
    }
}

Win11DialogTheme Win11DialogTheme::Resolve(bool dark, bool high_contrast)
{
    Win11DialogTheme t{};
    t.dark = dark && !high_contrast;
    t.high_contrast = high_contrast;

    if (high_contrast)
    {
        t.window_bg = ::GetSysColor(COLOR_WINDOW);
        t.footer_bg = ::GetSysColor(COLOR_WINDOW);
        t.card_bg = ::GetSysColor(COLOR_WINDOW);
        t.card_border = ::GetSysColor(COLOR_WINDOWTEXT);
        t.divider = ::GetSysColor(COLOR_3DSHADOW);
        t.text_primary = ::GetSysColor(COLOR_WINDOWTEXT);
        t.text_secondary = ::GetSysColor(COLOR_WINDOWTEXT);
        t.section_header = ::GetSysColor(COLOR_WINDOWTEXT);
        t.accent = ::GetSysColor(COLOR_HIGHLIGHT);
        t.link = ::GetSysColor(COLOR_HOTLIGHT);
        t.row_hover = ::GetSysColor(COLOR_HIGHLIGHT);
        t.row_selected = ::GetSysColor(COLOR_HIGHLIGHT);
        t.focus_ring = ::GetSysColor(COLOR_WINDOWTEXT);
        t.badge_bg = ::GetSysColor(COLOR_BTNFACE);
        t.btn_bg = ::GetSysColor(COLOR_BTNFACE);
        t.btn_hover = ::GetSysColor(COLOR_HIGHLIGHT);
        t.btn_pressed = ::GetSysColor(COLOR_HIGHLIGHT);
        t.btn_border = ::GetSysColor(COLOR_BTNTEXT);
        t.btn_text = ::GetSysColor(COLOR_BTNTEXT);
        t.primary_bg = ::GetSysColor(COLOR_HIGHLIGHT);
        t.primary_hover = ::GetSysColor(COLOR_HIGHLIGHT);
        t.primary_pressed = ::GetSysColor(COLOR_HIGHLIGHT);
        t.primary_text = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
        t.status_up_bg = ::GetSysColor(COLOR_BTNFACE);
        t.status_up_fg = ::GetSysColor(COLOR_WINDOWTEXT);
        t.status_down_bg = ::GetSysColor(COLOR_BTNFACE);
        t.status_down_fg = ::GetSysColor(COLOR_GRAYTEXT);
        return t;
    }

    if (t.dark)
    {
        t.window_bg = RGB(0x20, 0x21, 0x28);
        t.footer_bg = RGB(0x1B, 0x1C, 0x22);
        t.card_bg = RGB(0x2A, 0x2B, 0x34);
        t.card_border = RGB(0x38, 0x3A, 0x46);
        t.divider = RGB(0x34, 0x36, 0x42);
        t.text_primary = RGB(0xF4, 0xF5, 0xF8);
        t.text_secondary = RGB(0xB4, 0xB9, 0xC6);
        t.section_header = RGB(0x94, 0x9A, 0xAA);
        t.accent = RGB(0x4C, 0xC2, 0xFF);
        t.link = RGB(0x4C, 0xC2, 0xFF);
        t.row_hover = RGB(0x33, 0x35, 0x40);
        t.row_selected = RGB(0x39, 0x3E, 0x4E);
        t.focus_ring = RGB(0x4C, 0xC2, 0xFF);
        t.badge_bg = RGB(0x32, 0x36, 0x46);
        t.btn_bg = RGB(0x30, 0x31, 0x3B);
        t.btn_hover = RGB(0x3A, 0x3C, 0x48);
        t.btn_pressed = RGB(0x28, 0x29, 0x32);
        t.btn_border = RGB(0x45, 0x47, 0x54);
        t.btn_text = RGB(0xF4, 0xF5, 0xF8);
        t.primary_bg = RGB(0x4C, 0xC2, 0xFF);
        t.primary_hover = RGB(0x68, 0xCC, 0xFF);
        t.primary_pressed = RGB(0x38, 0xAE, 0xEB);
        t.primary_text = RGB(0x0C, 0x0E, 0x14);
        t.status_up_bg = RGB(0x16, 0x38, 0x24);
        t.status_up_fg = RGB(0x6E, 0xE7, 0x98);
        t.status_down_bg = RGB(0x34, 0x36, 0x42);
        t.status_down_fg = RGB(0xB4, 0xB9, 0xC6);
    }
    else
    {
        t.window_bg = RGB(0xF6, 0xF7, 0xFB);
        t.footer_bg = RGB(0xEF, 0xF1, 0xF7);
        t.card_bg = RGB(0xFF, 0xFF, 0xFF);
        t.card_border = RGB(0xE2, 0xE5, 0xEE);
        t.divider = RGB(0xEB, 0xED, 0xF4);
        t.text_primary = RGB(0x16, 0x16, 0x1D);
        t.text_secondary = RGB(0x55, 0x58, 0x6A);
        t.section_header = RGB(0x63, 0x68, 0x7A);
        t.accent = RGB(0x00, 0x5F, 0xB8);
        t.link = RGB(0x00, 0x5F, 0xB8);
        t.row_hover = RGB(0xF1, 0xF3, 0xF9);
        t.row_selected = RGB(0xE6, 0xEE, 0xFA);
        t.focus_ring = RGB(0x00, 0x5F, 0xB8);
        t.badge_bg = RGB(0xE8, 0xF0, 0xFA);
        t.btn_bg = RGB(0xFF, 0xFF, 0xFF);
        t.btn_hover = RGB(0xF5, 0xF6, 0xFA);
        t.btn_pressed = RGB(0xEA, 0xEC, 0xF4);
        t.btn_border = RGB(0xD3, 0xD6, 0xE0);
        t.btn_text = RGB(0x16, 0x16, 0x1D);
        t.primary_bg = RGB(0x00, 0x5F, 0xB8);
        t.primary_hover = RGB(0x00, 0x6B, 0xCE);
        t.primary_pressed = RGB(0x00, 0x50, 0x9C);
        t.primary_text = RGB(0xFF, 0xFF, 0xFF);
        t.status_up_bg = RGB(0xE3, 0xF5, 0xEA);
        t.status_up_fg = RGB(0x0E, 0x6E, 0x31);
        t.status_down_bg = RGB(0xEC, 0xEE, 0xF4);
        t.status_down_fg = RGB(0x55, 0x58, 0x6A);
    }
    //Accent-coloured parts follow the live Windows accent (the values above are the default blue's shades)
    const COLORREF accent = Fluent::GetAccent(t.dark);
    t.accent = t.link = t.focus_ring = t.primary_bg = accent;
    t.primary_hover = Fluent::Blend(accent, t.dark ? RGB(0xFF, 0xFF, 0xFF) : RGB(0x00, 0x00, 0x00), 0.10f);
    t.primary_pressed = Fluent::Blend(accent, t.dark ? RGB(0x00, 0x00, 0x00) : RGB(0xFF, 0xFF, 0xFF), 0.14f);
    {
        //Text on the accent fill. Dark mode: the fill is the light accent shade and the text near-black, as in a WinUI
        //AccentButton (TextOnAccentFillColorPrimary = black at 90 %). Light mode: black or white, whichever reads better.
        if (t.dark)
        {
            t.primary_text = Fluent::Blend(accent, RGB(0x00, 0x00, 0x00), 0.90f);
        }
        else
        {
            const int luma = (GetRValue(accent) * 299 + GetGValue(accent) * 587 + GetBValue(accent) * 114) / 1000;
            t.primary_text = luma > 150 ? RGB(0x0C, 0x0E, 0x14) : RGB(0xFF, 0xFF, 0xFF);
        }
    }
    return t;
}

namespace Win11DialogDraw
{
    void CreateUiFont(CFont& out_font, int point_tenths, int weight, int dpi, bool display_face)
    {
        if (out_font.GetSafeHandle() != nullptr)
            out_font.DeleteObject();

        CString face = CBaseDialog::GetDialogFontName();
        if (display_face && (face == _T("Segoe UI Variable Text") || face == _T("Segoe UI")))
        {
            static const bool s_has_display = HasFontFamily(L"Segoe UI Variable Display");
            static const bool s_has_text = HasFontFamily(L"Segoe UI Variable Text");
            if (s_has_display)
                face = _T("Segoe UI Variable Display");
            else if (s_has_text)
                face = _T("Segoe UI Variable Text");
        }
        else if (face == _T("Segoe UI"))
        {
            static const bool s_has_text = HasFontFamily(L"Segoe UI Variable Text");
            if (s_has_text)
                face = _T("Segoe UI Variable Text");
        }

        const int scale_pct = CBaseDialog::GetTextScalePercent();
        const int scaled_tenths = MulDiv(point_tenths, scale_pct, 100);
        LOGFONTW lf{};
        lf.lfHeight = -MulDiv(scaled_tenths, dpi, 720);
        lf.lfWeight = weight;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcsncpy_s(lf.lfFaceName, face.GetString(), _TRUNCATE);
        out_font.CreateFontIndirectW(&lf);
    }

    void CreateFluentIconFont(CFont& out_font, int pixel_height)
    {
        CheckitIconFont::CreateGdiFont(out_font, pixel_height);
    }

    void DrawRoundRect(HDC hdc, const CRect& rc, int radius, COLORREF fill_color, BYTE fill_alpha,
        COLORREF border_color, BYTE border_alpha, float border_width)
    {
        if (rc.Width() <= 0 || rc.Height() <= 0)
            return;
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        const float inset = (border_alpha > 0) ? (border_width * 0.5f) : 0.0f;
        Gdiplus::RectF rf(
            static_cast<float>(rc.left) + inset,
            static_cast<float>(rc.top) + inset,
            static_cast<float>(rc.Width()) - inset * 2.0f,
            static_cast<float>(rc.Height()) - inset * 2.0f);

        Gdiplus::GraphicsPath path;
        BuildRoundRectPath(path, rf, static_cast<float>(radius));

        if (fill_alpha > 0)
        {
            Gdiplus::SolidBrush brush(ToGdip(fill_color, fill_alpha));
            g.FillPath(&brush, &path);
        }
        if (border_alpha > 0 && border_width > 0.0f)
        {
            Gdiplus::Pen pen(ToGdip(border_color, border_alpha), border_width);
            g.DrawPath(&pen, &path);
        }
    }

    int MeasureWrappedHeight(CDC& dc, const CString& text, int width, UINT extra_flags)
    {
        if (text.IsEmpty() || width <= 4)
            return dc.GetTextExtent(_T("Ay")).cy;
        CRect calc(0, 0, width, 0);
        dc.DrawTextW(text, &calc, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | extra_flags);
        return (std::max)(static_cast<int>(calc.Height()), static_cast<int>(dc.GetTextExtent(_T("Ay")).cy));
    }
}

IMPLEMENT_DYNAMIC(CWin11PillButton, CButton)

CWin11PillButton::CWin11PillButton() = default;
CWin11PillButton::~CWin11PillButton() = default;

BEGIN_MESSAGE_MAP(CWin11PillButton, CButton)
    ON_NOTIFY_REFLECT(NM_CUSTOMDRAW, &CWin11PillButton::OnNMCustomdraw)
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_MESSAGE(WM_PRINTCLIENT, &CWin11PillButton::OnPrintClient)
END_MESSAGE_MAP()

void CWin11PillButton::SetRenderDpi(int dpi)
{
    if (dpi > 0 && dpi != m_dpi)
    {
        m_dpi = dpi;
        if (m_icon_font.GetSafeHandle() != nullptr)
            m_icon_font.DeleteObject();
        if (GetSafeHwnd() != nullptr)
            Invalidate(FALSE);
    }
}

void CWin11PillButton::SetThemeState(bool dark, bool high_contrast)
{
    m_dark = dark;
    m_high_contrast = high_contrast;
    if (GetSafeHwnd() != nullptr)
        Invalidate(FALSE);
}

void CWin11PillButton::EnsureIconFont()
{
    if (m_icon_font.GetSafeHandle() == nullptr)
        Win11DialogDraw::CreateFluentIconFont(m_icon_font, MulDiv(12, m_dpi, 96));
}

void CWin11PillButton::OnMouseMove(UINT nFlags, CPoint point)
{
    if (!m_tracking)
    {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, m_hWnd, 0 };
        if (::_TrackMouseEvent(&tme))
            m_tracking = true;
    }
    if (!m_hot)
    {
        m_hot = true;
        Invalidate(FALSE);
    }
    CButton::OnMouseMove(nFlags, point);
}

void CWin11PillButton::OnMouseLeave()
{
    m_tracking = false;
    if (m_hot)
    {
        m_hot = false;
        Invalidate(FALSE);
    }
    CButton::OnMouseLeave();
}

void CWin11PillButton::PaintToDC(HDC hdc, const CRect& rc_client)
{
    if (hdc == nullptr || rc_client.IsRectEmpty())
        return;

    const Win11DialogTheme theme = Win11DialogTheme::Resolve(m_dark, m_high_contrast);
    const bool enabled = (IsWindowEnabled() != FALSE);
    const UINT btn_state = GetState();
    const bool pressed = (btn_state & BST_PUSHED) != 0;
    const bool focused = (::GetFocus() == m_hWnd);

    const COLORREF parent_bg = m_has_surface ? m_surface_color : theme.footer_bg;
    ::SetBkColor(hdc, parent_bg);
    ::ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc_client, nullptr, 0, nullptr);

    const int radius = MulDiv(6, m_dpi, 96);
    const float border_w = static_cast<float>((std::max)(1, MulDiv(1, m_dpi, 96)));

    COLORREF fill = m_primary ? theme.primary_bg : theme.btn_bg;
    COLORREF border = m_primary ? theme.primary_bg : theme.btn_border;
    COLORREF fg = m_primary ? theme.primary_text : theme.btn_text;

    if (!enabled)
    {
        fill = m_dark ? RGB(0x27, 0x28, 0x30) : RGB(0xEC, 0xEE, 0xF4);
        border = m_dark ? RGB(0x36, 0x38, 0x42) : RGB(0xDC, 0xDF, 0xE8);
        fg = m_dark ? RGB(0x76, 0x7A, 0x88) : RGB(0x98, 0x9C, 0xAA);
        if (m_high_contrast)
        {
            fill = ::GetSysColor(COLOR_BTNFACE);
            border = ::GetSysColor(COLOR_GRAYTEXT);
            fg = ::GetSysColor(COLOR_GRAYTEXT);
        }
    }
    else if (pressed)
    {
        fill = m_primary ? theme.primary_pressed : theme.btn_pressed;
    }
    else if (m_hot)
    {
        fill = m_primary ? theme.primary_hover : theme.btn_hover;
    }

    Win11DialogDraw::DrawRoundRect(hdc, rc_client, radius, fill, 255, border, 255, border_w);

    const LRESULT ui_state = SendMessage(WM_QUERYUISTATE, 0, 0);
    if (focused && enabled && ((ui_state & UISF_HIDEFOCUS) == 0 || m_high_contrast))
    {
        CRect rc_focus = rc_client;
        const int inset = MulDiv(2, m_dpi, 96);
        rc_focus.DeflateRect(inset, inset);
        Win11DialogDraw::DrawRoundRect(hdc, rc_focus, (std::max)(2, radius - inset), 0, 0,
            m_primary ? fg : theme.focus_ring, 220, border_w);
    }

    CString text;
    GetWindowTextW(text);
    HFONT hTextFont = reinterpret_cast<HFONT>(SendMessage(WM_GETFONT, 0, 0));
    HGDIOBJ old_font = hTextFont ? ::SelectObject(hdc, hTextFont) : nullptr;
    ::SetBkMode(hdc, TRANSPARENT);
    ::SetTextColor(hdc, fg);

    const UINT prefix_flag = (ui_state & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0;
    const bool has_glyph = (m_glyph != 0) && CheckitIconFont::HasGlyph(m_glyph);

    if (m_glyph != 0 && text.IsEmpty())
    {
        if (has_glyph)
        {
            EnsureIconFont();
            if (m_icon_font.GetSafeHandle() != nullptr)
            {
                ::SelectObject(hdc, m_icon_font.GetSafeHandle());
                wchar_t buf[2]{ m_glyph, 0 };
                CRect rc = rc_client;
                ::DrawTextW(hdc, buf, 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
        else if (m_glyph == L'\xE76B' || m_glyph == L'\xE76C')
        {
            // Vector chevron fallback for prev/next buttons when no icon font is installed
            Gdiplus::Graphics g(hdc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            const float cx = (rc_client.left + rc_client.right) * 0.5f;
            const float cy = (rc_client.top + rc_client.bottom) * 0.5f;
            const float s = static_cast<float>(MulDiv(4, m_dpi, 96));
            const float pw = (std::max)(1.25f, static_cast<float>(MulDiv(15, m_dpi, 960)));
            Gdiplus::Pen pen(ToGdip(fg, 255), pw);
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            pen.SetLineJoin(Gdiplus::LineJoinRound);
            const float dir = (m_glyph == L'\xE76B') ? -1.f : 1.f;
            Gdiplus::PointF pts[3]{
                { cx - dir * s * 0.5f, cy - s },
                { cx + dir * s * 0.6f, cy },
                { cx - dir * s * 0.5f, cy + s }
            };
            g.DrawLines(&pen, pts, 3);
        }
    }
    else if (has_glyph && !text.IsEmpty())
    {
        EnsureIconFont();
        CRect rc_txt(0, 0, 0, 0);
        ::DrawTextW(hdc, text, text.GetLength(), &rc_txt, DT_CALCRECT | DT_SINGLELINE | prefix_flag);
        const int icon_w = MulDiv(14, m_dpi, 96);
        const int gap = MulDiv(6, m_dpi, 96);
        const int total_w = icon_w + gap + rc_txt.Width();
        const int start_x = rc_client.left + (rc_client.Width() - total_w) / 2;

        if (m_icon_font.GetSafeHandle() != nullptr)
        {
            ::SelectObject(hdc, m_icon_font.GetSafeHandle());
            wchar_t buf[2]{ m_glyph, 0 };
            CRect rc_ico(start_x, rc_client.top, start_x + icon_w, rc_client.bottom);
            ::DrawTextW(hdc, buf, 1, &rc_ico, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }

        if (hTextFont)
            ::SelectObject(hdc, hTextFont);
        CRect rc_lbl(start_x + icon_w + gap, rc_client.top, start_x + total_w + 2, rc_client.bottom);
        ::DrawTextW(hdc, text, text.GetLength(), &rc_lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | prefix_flag);
    }
    else if (!text.IsEmpty())
    {
        CRect rc = rc_client;
        ::DrawTextW(hdc, text, text.GetLength(), &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | prefix_flag);
    }

    if (old_font != nullptr)
        ::SelectObject(hdc, old_font);
}

void CWin11PillButton::OnNMCustomdraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    LPNMCUSTOMDRAW pnmcd = reinterpret_cast<LPNMCUSTOMDRAW>(pNMHDR);
    if (pnmcd->dwDrawStage == CDDS_PREPAINT)
    {
        m_hot = m_hot || ((pnmcd->uItemState & CDIS_HOT) != 0);
        CRect rc;
        GetClientRect(&rc);
        PaintToDC(pnmcd->hdc, rc);
        *pResult = CDRF_SKIPDEFAULT;
        return;
    }
    *pResult = CDRF_DODEFAULT;
}

LRESULT CWin11PillButton::OnPrintClient(WPARAM wParam, LPARAM)
{
    CRect rc;
    GetClientRect(&rc);
    PaintToDC(reinterpret_cast<HDC>(wParam), rc);
    return 0;
}
