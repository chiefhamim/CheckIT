#include "stdafx.h"
#include "TrafficMonitor.h"
#include "AboutDlg.h"
#include "MessageDlg.h"
#include "DrawCommon.h"
#include <commctrl.h>

BEGIN_MESSAGE_MAP(CAboutDlg, CBaseDialog)
    ON_MESSAGE(WM_LINK_CLICKED, &CAboutDlg::OnLinkClicked)
    ON_MESSAGE(WM_DPICHANGED, &CAboutDlg::OnDpiChanged)
    ON_MESSAGE(WM_PRINTCLIENT, &CAboutDlg::OnPrintClient)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_SETTINGCHANGE()
    ON_WM_SYSCOLORCHANGE()
    ON_WM_DESTROY()
END_MESSAGE_MAP()

CAboutDlg::CAboutDlg() : CBaseDialog(IDD_ABOUTBOX)
{
}

CAboutDlg::~CAboutDlg()
{
    if (m_app_icon != nullptr)
    {
        ::DestroyIcon(m_app_icon);
        m_app_icon = nullptr;
    }
}

void CAboutDlg::DoDataExchange(CDataExchange* pDX)
{
    CBaseDialog::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_STATIC_MAIL, m_mail);
    DDX_Control(pDX, IDC_STATIC_ACKNOWLEDGEMENT, m_acknowledgement);
    DDX_Control(pDX, IDC_STATIC_GITHUB, m_github);
    DDX_Control(pDX, IDC_TRANSLATOR_STATIC, m_translator_static);
    DDX_Control(pDX, IDC_STATIC_LICENSE, m_license);
    DDX_Control(pDX, IDC_OPENHARDWAREMONITOR_LINK, m_openhardwaremonitor_link);
    DDX_Control(pDX, IDC_TINYXML2_LINK, m_tinyxml2_link);
    DDX_Control(pDX, IDC_MUSICPLAYER2_LINK, m_musicplayer2_link);
    DDX_Control(pDX, IDC_SIMPLENOTEPAD_LINK, m_simplenotepad_link);
    DDX_Control(pDX, IDC_STATIC_GITEE, m_gitee);
    DDX_Control(pDX, IDOK, m_ok_btn);
}

CString CAboutDlg::GetDonateList()
{
    return CCommon::GetTextResource(IDR_ACKNOWLEDGEMENT_TEXT, 2);
}

CString CAboutDlg::GetDialogName() const
{
    return _T("AboutDlg");
}

bool CAboutDlg::InitializeControls()
{
    return false;
}

int CAboutDlg::GetEffectiveDpi() const
{
    if (m_test_dpi > 0)
        return m_test_dpi;
    const int d = DPI(96);
    return d > 0 ? d : 96;
}

int CAboutDlg::Scale(int px) const
{
    return MulDiv(px, GetEffectiveDpi(), 96);
}

void CAboutDlg::RebuildFonts()
{
    const int dpi = GetEffectiveDpi();
    Win11DialogDraw::CreateUiFont(m_title_font, 145, FW_SEMIBOLD, dpi, true);
    Win11DialogDraw::CreateUiFont(m_section_font, 85, FW_SEMIBOLD, dpi, false);
    Win11DialogDraw::CreateUiFont(m_body_font, 92, FW_NORMAL, dpi, false);

    if (m_app_icon != nullptr)
    {
        ::DestroyIcon(m_app_icon);
        m_app_icon = nullptr;
    }
    const int icon_px = Scale(32);
    if (FAILED(::LoadIconWithScaleDown(AfxGetInstanceHandle(), MAKEINTRESOURCEW(IDR_MAINFRAME), icon_px, icon_px, &m_app_icon)))
        m_app_icon = static_cast<HICON>(::LoadImageW(AfxGetInstanceHandle(), MAKEINTRESOURCEW(IDR_MAINFRAME), IMAGE_ICON, icon_px, icon_px, LR_DEFAULTCOLOR));
}

void CAboutDlg::SyncControlThemes()
{
    const Win11DialogTheme theme = Win11DialogTheme::Resolve(IsDarkTheme(), IsHighContrastTheme());
    CLinkStatic* links[] = {
        &m_license, &m_acknowledgement, &m_github, &m_gitee, &m_mail,
        &m_translator_static, &m_openhardwaremonitor_link, &m_tinyxml2_link,
        &m_musicplayer2_link, &m_simplenotepad_link
    };
    for (CLinkStatic* link : links)
    {
        if (link->GetSafeHwnd() != nullptr)
        {
            link->SetBackgroundColor(theme.card_bg);
            link->Invalidate(FALSE);
        }
    }
    if (m_ok_btn.GetSafeHwnd() != nullptr)
    {
        m_ok_btn.SetPrimary(true);
        m_ok_btn.SetRenderDpi(GetEffectiveDpi());
        m_ok_btn.SetSurfaceColor(theme.footer_bg);
        m_ok_btn.SetThemeState(IsDarkTheme(), IsHighContrastTheme());
    }
}

void CAboutDlg::OnApplyTheme()
{
    SyncControlThemes();
    if (GetSafeHwnd() != nullptr)
        Invalidate(FALSE);
}

void CAboutDlg::RefreshForTestDpi()
{
    RebuildFonts();
    LayoutAboutDialog();
    SyncControlThemes();
    Invalidate(FALSE);
}

void CAboutDlg::LayoutAboutDialog()
{
    if (GetSafeHwnd() == nullptr)
        return;

    CLinkStatic* all_links[] = {
        &m_license, &m_acknowledgement, &m_github, &m_gitee, &m_mail,
        &m_translator_static, &m_openhardwaremonitor_link, &m_tinyxml2_link,
        &m_musicplayer2_link, &m_simplenotepad_link
    };
    for (CLinkStatic* link : all_links)
    {
        if (link->GetSafeHwnd() != nullptr)
            link->SetFont(&m_body_font, FALSE);
    }
    if (m_ok_btn.GetSafeHwnd() != nullptr)
        m_ok_btn.SetFont(&m_body_font, FALSE);

    CClientDC dc(this);
    const int margin = Scale(18);
    const int card_pad_x = Scale(16);
    const int card_pad_y = Scale(14);
    const int client_w = Scale(460);
    const int card_w = client_w - margin * 2;
    const int inner_w = card_w - card_pad_x * 2;
    const int link_gap_x = Scale(16);
    const int link_gap_y = Scale(6);

    HGDIOBJ old_font = dc.SelectObject(&m_body_font);
    const int body_line_h = (std::max)(static_cast<int>(dc.GetTextExtent(_T("Ay")).cy), Scale(18));
    const int link_h = body_line_h + Scale(2);

    auto measure_link = [&](CLinkStatic& ctrl) -> int
    {
        CString s;
        ctrl.GetWindowTextW(s);
        CRect rc_calc(0, 0, 0, 0);
        dc.DrawTextW(s, &rc_calc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        return rc_calc.Width() + Scale(4);
    };

    auto place_link_flow = [&](int left_x, int start_y, int max_w, std::initializer_list<CLinkStatic*> list) -> int
    {
        int x = left_x;
        int y = start_y;
        for (CLinkStatic* ctrl : list)
        {
            if (ctrl->GetSafeHwnd() == nullptr)
                continue;
            const int w = (std::min)(max_w, measure_link(*ctrl));
            if (x > left_x && x + w > left_x + max_w)
            {
                x = left_x;
                y += link_h + link_gap_y;
            }
            ctrl->SetWindowPos(nullptr, x, y, w, link_h, SWP_NOZORDER | SWP_NOACTIVATE);
            ctrl->ShowWindow(SW_SHOW);
            x += w + link_gap_x;
        }
        return y + link_h;
    };

    // 1. Hero Card
    int y = margin;
    const int hero_top = y;
    const int badge_size = Scale(48);
    m_rc_icon_badge = CRect(margin + card_pad_x, hero_top + card_pad_y,
        margin + card_pad_x + badge_size, hero_top + card_pad_y + badge_size);

    const int hero_text_left = m_rc_icon_badge.right + Scale(14);
    const int hero_text_right = margin + card_w - card_pad_x;
    const int hero_text_w = (std::max)(Scale(80), hero_text_right - hero_text_left);

    dc.SelectObject(&m_title_font);
    const int title_h = Win11DialogDraw::MeasureWrappedHeight(dc, m_version_text, hero_text_w);
    m_rc_title_text = CRect(hero_text_left, hero_top + card_pad_y - Scale(1), hero_text_right, hero_top + card_pad_y - Scale(1) + title_h);

    dc.SelectObject(&m_body_font);
    int copy_y = m_rc_title_text.bottom + Scale(4);
    const int copy1_h = Win11DialogDraw::MeasureWrappedHeight(dc, m_copyright_line1, hero_text_w);
    m_rc_copy_line1 = CRect(hero_text_left, copy_y, hero_text_right, copy_y + copy1_h);
    copy_y = m_rc_copy_line1.bottom + Scale(2);

    if (!m_copyright_line2.IsEmpty())
    {
        const int copy2_h = Win11DialogDraw::MeasureWrappedHeight(dc, m_copyright_line2, hero_text_w);
        m_rc_copy_line2 = CRect(hero_text_left, copy_y, hero_text_right, copy_y + copy2_h);
        copy_y = m_rc_copy_line2.bottom;
    }
    else
    {
        m_rc_copy_line2.SetRectEmpty();
    }

    int hero_bottom = (std::max)(static_cast<int>(m_rc_icon_badge.bottom), copy_y) + card_pad_y;
    m_hero_divider_y = 0;
    if (m_has_translator && m_translator_static.GetSafeHwnd() != nullptr)
    {
        m_hero_divider_y = hero_bottom - Scale(4);
        const int trans_y = m_hero_divider_y + Scale(8);
        const int trans_w = (std::min)(inner_w, measure_link(m_translator_static));
        m_translator_static.SetWindowPos(nullptr, margin + card_pad_x, trans_y, trans_w, link_h, SWP_NOZORDER | SWP_NOACTIVATE);
        m_translator_static.ShowWindow(SW_SHOW);
        hero_bottom = trans_y + link_h + Scale(10);
    }
    else if (m_translator_static.GetSafeHwnd() != nullptr)
    {
        m_translator_static.ShowWindow(SW_HIDE);
    }

    m_rc_hero_card = CRect(margin, hero_top, margin + card_w, hero_bottom);
    y = m_rc_hero_card.bottom + Scale(14);

    // 2. Section header + Project & Credits Card
    dc.SelectObject(&m_section_font);
    const int sec_h = (std::max)(static_cast<int>(dc.GetTextExtent(_T("AY")).cy), Scale(15));
    m_rc_section_hdr = CRect(margin + Scale(2), y, margin + card_w, y + sec_h);
    y = m_rc_section_hdr.bottom + Scale(6);

    dc.SelectObject(&m_body_font);
    const int links_card_top = y;
    const int row_left = margin + card_pad_x;
    int cur_y = links_card_top + Scale(12);

    // Group 1: License, Acknowledgement, upstream project links (the upstream author's e-mail is not shown: CheckIT is a separate product)
    cur_y = place_link_flow(row_left, cur_y, inner_w, { &m_license, &m_acknowledgement, &m_github, &m_gitee });
    m_links_div1_y = cur_y + Scale(10);
    cur_y = m_links_div1_y + Scale(10);

    // Group 2: Third-party libraries
    const int tp_lbl_h = Win11DialogDraw::MeasureWrappedHeight(dc, m_third_party_label, inner_w);
    m_rc_third_party_lbl = CRect(row_left, cur_y, row_left + inner_w, cur_y + tp_lbl_h);
    cur_y = m_rc_third_party_lbl.bottom + Scale(4);
    cur_y = place_link_flow(row_left, cur_y, inner_w, { &m_openhardwaremonitor_link, &m_tinyxml2_link });
    // (The upstream author's other software is not listed in CheckIT's About box.)
    m_links_div2_y = 0;
    m_rc_other_soft_lbl.SetRectEmpty();

    const int links_card_bottom = cur_y + Scale(12);
    m_rc_links_card = CRect(margin, links_card_top, margin + card_w, links_card_bottom);
    y = m_rc_links_card.bottom + Scale(16);

    // 3. Footer bar
    m_footer_top_y = y;
    const int footer_h = Scale(52);
    const int btn_h = Scale(30);
    CString ok_text;
    m_ok_btn.GetWindowTextW(ok_text);
    CRect rc_ok_txt(0, 0, 0, 0);
    dc.DrawTextW(ok_text, &rc_ok_txt, DT_CALCRECT | DT_SINGLELINE);
    const int btn_w = (std::max)(Scale(88), static_cast<int>(rc_ok_txt.Width()) + Scale(32));
    const int btn_x = client_w - margin - btn_w;
    const int btn_y = m_footer_top_y + (footer_h - btn_h) / 2;
    m_ok_btn.SetWindowPos(nullptr, btn_x, btn_y, btn_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);

    const int client_h = m_footer_top_y + footer_h;
    dc.SelectObject(old_font);

    CRect wnd_rc(0, 0, client_w, client_h);
    ::AdjustWindowRectEx(&wnd_rc, GetStyle(), FALSE, GetExStyle());
    SetWindowPos(nullptr, 0, 0, wnd_rc.Width(), wnd_rc.Height(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

BOOL CAboutDlg::OnInitDialog()
{
    CBaseDialog::OnInitDialog();

    SetRememberDlgSize(false);
    SetIcon(AfxGetApp()->LoadIcon(IDR_MAINFRAME), FALSE);

    m_mail.SetURL(_T("mailto:zhongyang219@hotmail.com"));
    m_github.SetURL(_T("https://github.com/zhongyang219/TrafficMonitor"));
    m_gitee.SetURL(_T("https://gitee.com/zhongyang219/TrafficMonitor"));
    m_acknowledgement.SetLinkIsURL(false);
    m_license.SetLinkIsURL(false);

    m_openhardwaremonitor_link.SetURL(_T("https://github.com/LibreHardwareMonitor/LibreHardwareMonitor"));
    m_tinyxml2_link.SetURL(_T("https://github.com/leethomason/tinyxml2"));
    m_musicplayer2_link.SetURL(_T("https://github.com/zhongyang219/MusicPlayer2"));
    m_simplenotepad_link.SetURL(_T("https://github.com/zhongyang219/SimpleNotePad"));
    for (CWnd* hidden : { static_cast<CWnd*>(&m_mail), static_cast<CWnd*>(&m_musicplayer2_link), static_cast<CWnd*>(&m_simplenotepad_link) })
        hidden->ShowWindow(SW_HIDE);

    // Format version text
    CString version_info;
    GetDlgItemText(IDC_STATIC_VERSION, version_info);
    CString str_lite;
#ifdef WITHOUT_TEMPERATURE
    str_lite = CCommon::LoadText(_T(" ("), IDS_WITHOUT_TEMPERATURE, _T(")"));
#endif
    version_info = CCommon::StringFormat(version_info, { str_lite, VERSION });

#ifdef COMPILE_FOR_WINXP
    version_info += _T(" (For WinXP)");
#endif

#ifdef _M_ARM64EC
    version_info += _T(" (Arm64EC)");
#elif _M_X64
    version_info += _T(" (x64)");
#endif

#ifdef _DEBUG
    version_info += _T(" (Debug)");
#endif
    SetDlgItemText(IDC_STATIC_VERSION, version_info);
    m_version_text = version_info;

    // Format copyright and compile date
    CString temp_str;
    GetDlgItemText(IDC_STATIC_COPYRIGHT, temp_str);
    CString str_compile_time = CCommon::GetLastCompileTime();
    temp_str = CCommon::StringFormat(temp_str, { COPYRITE_YEAR, str_compile_time });
    SetDlgItemText(IDC_STATIC_COPYRIGHT, temp_str);

    int nl_pos = temp_str.Find(_T('\n'));
    if (nl_pos >= 0)
    {
        m_copyright_line1 = temp_str.Left(nl_pos);
        m_copyright_line1.TrimRight(_T("\r"));
        m_copyright_line2 = temp_str.Mid(nl_pos + 1);
        m_copyright_line2.TrimLeft(_T("\r"));
    }
    else
    {
        m_copyright_line1 = temp_str;
        m_copyright_line2.Empty();
    }

    m_third_party_label = CCommon::LoadText(_T("TXT_ABOUT_THIRD_PARTY_LIB"));
    m_other_software_label = CCommon::LoadText(_T("TXT_ABOUT_AUTHOR_S_OTHER_SOFTWARE"));
    m_section_links_title = CCommon::LoadText(IDS_ABOUT_LINKS_HEADER);
    if (m_section_links_title.IsEmpty())
        m_section_links_title = _T("PROJECT & CREDITS");

    // Hide legacy raw statics whose text is painted directly on the Win11 cards
    for (CWnd* pChild = GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
    {
        const UINT id = pChild->GetDlgCtrlID();
        if (id == IDC_STATIC || id == IDC_STATIC_VERSION || id == IDC_STATIC_COPYRIGHT || id == IDC_STATIC_DONATE)
            pChild->ShowWindow(SW_HIDE);
    }

    m_tool_tip.Create(this, TTS_ALWAYSTIP | TTS_NOPREFIX);
    m_tool_tip.AddTool(&m_mail, CCommon::LoadText(IDS_SEND_EMAIL_TO_ATHOUR, _T("\r\nmailto:zhongyang219@hotmail.com")));
    m_tool_tip.AddTool(&m_github, CCommon::LoadText(IDS_GOTO_GITHUB, _T("\r\nhttps://github.com/zhongyang219/TrafficMonitor")));
    m_tool_tip.AddTool(&m_gitee, CCommon::LoadText(IDS_GOTO_GITEE, _T("\r\nhttps://gitee.com/zhongyang219/TrafficMonitor")));
    m_tool_tip.AddTool(&m_openhardwaremonitor_link, m_openhardwaremonitor_link.GetURL());
    m_tool_tip.AddTool(&m_tinyxml2_link, m_tinyxml2_link.GetURL());
    m_tool_tip.AddTool(&m_musicplayer2_link, CCommon::LoadText(IDS_MUSICPLAYER2_DESCRIPTION) + _T("\r\n") + m_musicplayer2_link.GetURL());
    m_tool_tip.AddTool(&m_simplenotepad_link, CCommon::LoadText(IDS_SIMPLENOTEPAD_DESCRIPTION) + _T("\r\n") + m_simplenotepad_link.GetURL());
    m_tool_tip.SetDelayTime(300);
    m_tool_tip.SetMaxTipWidth(800);

    // Translator credit
    const auto& language_info{ theApp.m_str_table.GetLanguageInfo() };
    m_has_translator = !language_info.translator.empty();
    if (!m_has_translator)
    {
        m_translator_static.ShowWindow(SW_HIDE);
    }
    else
    {
        m_translator_static.SetWindowTextW(theApp.m_str_table.LoadTextFormat(L"TXT_ABOUT_TRANSLATOR", { language_info.display_name, language_info.translator }).c_str());
        std::wstring translator_url{ language_info.translator_url };
        if (!translator_url.empty())
        {
            if (translator_url.find(L'@') != std::wstring::npos && (translator_url.size() < 7 || translator_url.substr(0, 7) != L"mailto:"))
                translator_url = L"mailto:" + translator_url;
            m_translator_static.SetURL(translator_url.c_str());
            CString str_tool_tip = CCommon::LoadText(IDS_CONTACT_TRANSLATOR);
            str_tool_tip += _T("\r\n");
            str_tool_tip += translator_url.c_str();
            m_tool_tip.AddTool(&m_translator_static, str_tool_tip);
        }
        else
        {
            m_translator_static.SetURL(_T(""));
        }
    }

    RebuildFonts();
    LayoutAboutDialog();
    SyncControlThemes();

    return TRUE;
}

BOOL CAboutDlg::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_MOUSEMOVE && m_tool_tip.GetSafeHwnd() != nullptr)
        m_tool_tip.RelayEvent(pMsg);

    return CBaseDialog::PreTranslateMessage(pMsg);
}

LRESULT CAboutDlg::OnLinkClicked(WPARAM wParam, LPARAM)
{
    CWnd* pCtrl = reinterpret_cast<CWnd*>(wParam);
    if (pCtrl == &m_acknowledgement)
    {
        CMessageDlg dlg(this);
        dlg.SetWindowTitle(CCommon::LoadText(IDS_TITLE_ACKNOWLEDGEMENT));
        dlg.SetMessageText(GetDonateList());
        dlg.DoModal();
    }
    else if (pCtrl == &m_license)
    {
        CMessageDlg dlg(this);
        dlg.SetWindowTitle(CCommon::LoadText(IDS_LICENSE));
        dlg.SetInfoText(CCommon::LoadText(IDS_LICENSE_EXPLAIN));
        dlg.SetMessageText(CCommon::GetTextResource(IDR_LICENSE, 1));
        dlg.DoModal();
    }
    return 0;
}

LRESULT CAboutDlg::OnDpiChanged(WPARAM wParam, LPARAM lParam)
{
    LRESULT res = CBaseDialog::OnDpiChanged(wParam, lParam);
    RebuildFonts();
    LayoutAboutDialog();
    SyncControlThemes();
    Invalidate(FALSE);
    return res;
}

void CAboutDlg::PaintDialog(CDC& dc, const CRect& rc_client)
{
    const Win11DialogTheme theme = Win11DialogTheme::Resolve(IsDarkTheme(), IsHighContrastTheme());
    const int radius = Scale(8);
    const float border_w = static_cast<float>((std::max)(1, Scale(1)));

    // Window surface + footer bar
    dc.FillSolidRect(&rc_client, theme.window_bg);
    if (m_footer_top_y > 0 && m_footer_top_y < rc_client.bottom)
    {
        CRect rc_footer(rc_client.left, m_footer_top_y, rc_client.right, rc_client.bottom);
        dc.FillSolidRect(&rc_footer, theme.footer_bg);
        CRect rc_sep(rc_client.left, m_footer_top_y, rc_client.right, m_footer_top_y + (std::max)(1, Scale(1)));
        dc.FillSolidRect(&rc_sep, theme.divider);
    }

    // Hero Card
    Win11DialogDraw::DrawRoundRect(dc.GetSafeHdc(), m_rc_hero_card, radius, theme.card_bg, 255, theme.card_border, 255, border_w);
    Win11DialogDraw::DrawRoundRect(dc.GetSafeHdc(), m_rc_icon_badge, Scale(10), theme.badge_bg, 255, theme.card_border, 140, border_w);
    if (m_app_icon != nullptr)
    {
        const int icon_px = Scale(32);
        const int ix = m_rc_icon_badge.left + (m_rc_icon_badge.Width() - icon_px) / 2;
        const int iy = m_rc_icon_badge.top + (m_rc_icon_badge.Height() - icon_px) / 2;
        ::DrawIconEx(dc.GetSafeHdc(), ix, iy, m_app_icon, icon_px, icon_px, 0, nullptr, DI_NORMAL);
    }

    dc.SetBkMode(TRANSPARENT);
    HGDIOBJ old_font = dc.SelectObject(&m_title_font);
    dc.SetTextColor(theme.text_primary);
    CRect rc_t = m_rc_title_text;
    dc.DrawTextW(m_version_text, &rc_t, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);

    dc.SelectObject(&m_body_font);
    dc.SetTextColor(theme.text_secondary);
    CRect rc_c1 = m_rc_copy_line1;
    dc.DrawTextW(m_copyright_line1, &rc_c1, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    if (!m_copyright_line2.IsEmpty())
    {
        CRect rc_c2 = m_rc_copy_line2;
        dc.DrawTextW(m_copyright_line2, &rc_c2, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    }

    if (m_hero_divider_y > 0)
    {
        CRect rc_div(m_rc_hero_card.left + Scale(16), m_hero_divider_y, m_rc_hero_card.right - Scale(16), m_hero_divider_y + 1);
        dc.FillSolidRect(&rc_div, theme.divider);
    }

    // Section header
    dc.SelectObject(&m_section_font);
    dc.SetTextColor(theme.section_header);
    CRect rc_sec = m_rc_section_hdr;
    dc.DrawTextW(m_section_links_title, &rc_sec, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);

    // Links & Credits Card
    Win11DialogDraw::DrawRoundRect(dc.GetSafeHdc(), m_rc_links_card, radius, theme.card_bg, 255, theme.card_border, 255, border_w);
    if (m_links_div1_y > 0)
    {
        CRect rc_div(m_rc_links_card.left + Scale(16), m_links_div1_y, m_rc_links_card.right - Scale(16), m_links_div1_y + 1);
        dc.FillSolidRect(&rc_div, theme.divider);
    }
    if (m_links_div2_y > 0)
    {
        CRect rc_div(m_rc_links_card.left + Scale(16), m_links_div2_y, m_rc_links_card.right - Scale(16), m_links_div2_y + 1);
        dc.FillSolidRect(&rc_div, theme.divider);
    }

    dc.SelectObject(&m_body_font);
    dc.SetTextColor(theme.text_secondary);
    CRect rc_tp = m_rc_third_party_lbl;
    dc.DrawTextW(m_third_party_label, &rc_tp, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);

    dc.SelectObject(old_font);
}

void CAboutDlg::OnPaint()
{
    CPaintDC paint_dc(this);
    CRect rc_client;
    GetClientRect(&rc_client);
    if (rc_client.IsRectEmpty())
        return;

    CDC mem_dc;
    mem_dc.CreateCompatibleDC(&paint_dc);
    CBitmap mem_bmp;
    mem_bmp.CreateCompatibleBitmap(&paint_dc, rc_client.Width(), rc_client.Height());
    CBitmap* old_bmp = mem_dc.SelectObject(&mem_bmp);

    PaintDialog(mem_dc, rc_client);
    paint_dc.BitBlt(0, 0, rc_client.Width(), rc_client.Height(), &mem_dc, 0, 0, SRCCOPY);

    mem_dc.SelectObject(old_bmp);
}

LRESULT CAboutDlg::OnPrintClient(WPARAM wParam, LPARAM)
{
    CDC* pDC = CDC::FromHandle(reinterpret_cast<HDC>(wParam));
    if (pDC != nullptr)
    {
        CRect rc_client;
        GetClientRect(&rc_client);
        PaintDialog(*pDC, rc_client);
    }
    return 0;
}

BOOL CAboutDlg::OnEraseBkgnd(CDC*)
{
    return TRUE;
}

HBRUSH CAboutDlg::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    HBRUSH hbr = CBaseDialog::OnCtlColor(pDC, pWnd, nCtlColor);
    const Win11DialogTheme theme = Win11DialogTheme::Resolve(IsDarkTheme(), IsHighContrastTheme());
    pDC->SetBkColor(theme.card_bg);
    pDC->SetTextColor(theme.text_primary);
    return hbr;
}

void CAboutDlg::OnSettingChange(UINT uFlags, LPCTSTR lpszSection)
{
    CBaseDialog::OnSettingChange(uFlags, lpszSection);
    SyncControlThemes();
    Invalidate(FALSE);
}

void CAboutDlg::OnSysColorChange()
{
    CBaseDialog::OnSysColorChange();
    SyncControlThemes();
    Invalidate(FALSE);
}

void CAboutDlg::OnDestroy()
{
    if (m_app_icon != nullptr)
    {
        ::DestroyIcon(m_app_icon);
        m_app_icon = nullptr;
    }
    CBaseDialog::OnDestroy();
}
