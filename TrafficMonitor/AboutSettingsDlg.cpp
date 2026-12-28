// AboutSettingsDlg.cpp: the "About" page of the settings window (see AboutSettingsDlg.h)

#include "stdafx.h"
#include "TrafficMonitor.h"
#include "AboutSettingsDlg.h"

IMPLEMENT_DYNAMIC(CAboutSettingsDlg, CTabDlg)

namespace
{
    // Posted by OnApplyTheme: CBaseDialog::ApplyTheme sets the links' background to the page colour after
    // OnApplyTheme, so the card colour is set afterwards
    const UINT WM_UPDATE_LINK_BACK{ WM_APP + 0x431 };
}

CAboutSettingsDlg::CAboutSettingsDlg(CWnd* pParent /*=NULL*/)
    : CTabDlg(IDD_ABOUT_SETTINGS_DIALOG, pParent)
{
}

CAboutSettingsDlg::~CAboutSettingsDlg()
{
}

void CAboutSettingsDlg::DoDataExchange(CDataExchange* pDX)
{
    CTabDlg::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_SETTINGS_LINK_TM, m_link_tm);
    DDX_Control(pDX, IDC_SETTINGS_LINK_LHM, m_link_lhm);
}

BEGIN_MESSAGE_MAP(CAboutSettingsDlg, CTabDlg)
    ON_BN_CLICKED(IDC_SETTINGS_ABOUT_COPY_BUTTON, &CAboutSettingsDlg::OnBnClickedCopy)
    ON_WM_DESTROY()
    ON_MESSAGE(WM_UPDATE_LINK_BACK, &CAboutSettingsDlg::OnUpdateLinkBack)
END_MESSAGE_MAP()

CString CAboutSettingsDlg::GetVersionText()
{
    CString version = VERSION;
#ifdef WITHOUT_TEMPERATURE
    version += CCommon::LoadText(_T(" ("), IDS_WITHOUT_TEMPERATURE, _T(")"));
#endif
#ifdef _M_ARM64EC
    version += _T(" (Arm64EC)");
#elif defined(_M_X64)
    version += _T(" (x64)");
#endif
#ifdef _DEBUG
    version += _T(" (Debug)");
#endif
    return version;
}

bool CAboutSettingsDlg::InitializeControls()
{
    // Buttons as wide as their (translated) text
    FitButtonsToText({ IDC_SETTINGS_ABOUT_COPY_BUTTON });
    return true;
}

BOOL CAboutSettingsDlg::OnInitDialog()
{
    CTabDlg::OnInitDialog();

    // Application icon (32 px) and name (20 px semibold)
    const int icon_size = DPI(32);
    m_icon = static_cast<HICON>(::LoadImage(AfxGetResourceHandle(), MAKEINTRESOURCE(IDR_MAINFRAME), IMAGE_ICON, icon_size, icon_size, LR_DEFAULTCOLOR));
    CStatic* pIcon = static_cast<CStatic*>(GetDlgItem(IDC_SETTINGS_ABOUT_ICON));
    if (pIcon != nullptr && m_icon != NULL)
    {
        pIcon->SetIcon(m_icon);
        CRect rc;
        pIcon->GetWindowRect(rc);
        ScreenToClient(rc);
        pIcon->SetWindowPos(nullptr, rc.left, rc.top, icon_size, icon_size, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    LOGFONT lf{};
    GetFont()->GetLogFont(&lf);
    lf.lfHeight = lf.lfHeight * 20 / 12;
    lf.lfWeight = FW_SEMIBOLD;
    m_name_font.CreateFontIndirect(&lf);
    CWnd* pName = GetDlgItem(IDC_SETTINGS_ABOUT_NAME);
    if (pName != nullptr)
        pName->SetFont(&m_name_font, FALSE);

    SetDlgItemText(IDC_SETTINGS_ABOUT_VERSION, CCommon::LoadTextFormat(L"TXT_SETTINGS_ABOUT_VERSION", { GetVersionText(), CCommon::GetLastCompileTime() }));

    // Links: opened in the browser only when clicked
    // CheckIT's own About page: no credit line or link to other projects in the UI (the LICENSE file carries the notices)
    for (UINT id : { IDC_SETTINGS_CREDIT_TM, IDC_SETTINGS_LINK_TM })
    {
        if (CWnd* pWnd = GetDlgItem(id))
            pWnd->ShowWindow(SW_HIDE);
    }
#ifdef WITHOUT_TEMPERATURE
    // The lite build has no sensor library: its own description, no LibreHardwareMonitor credit or link. The one credit
    // left (TinyXML2) takes the first credit line.
    auto lite_text = [](const wchar_t* key, const wchar_t* english)
    {
        CString text = CCommon::LoadText(key);
        return text.IsEmpty() ? CString(english) : text;       //a language file without the 1.0.6 keys
    };
    SetDlgItemText(IDC_SETTINGS_ABOUT_DESC, lite_text(L"TXT_SETTINGS_ABOUT_DESC_LITE",
        L"Taskbar and desktop monitor for network, CPU, memory, GPU and disks. Runs as a normal user."));
    SetDlgItemText(IDC_SETTINGS_CREDIT_LHM, lite_text(L"TXT_SETTINGS_CREDIT_OTHER_LITE", L"Uses TinyXML2 (zlib licence)."));
    for (UINT id : { IDC_SETTINGS_CREDIT_OTHER, IDC_SETTINGS_LINK_LHM })
    {
        if (CWnd* pWnd = GetDlgItem(id))
            pWnd->ShowWindow(SW_HIDE);
    }
#else
    m_link_lhm.SetURL(_T("https://github.com/LibreHardwareMonitor/LibreHardwareMonitor"));
#endif
    OnUpdateLinkBack(0, 0);
    return TRUE;
}

void CAboutSettingsDlg::OnApplyTheme()
{
    CTabDlg::OnApplyTheme();
    if (GetSafeHwnd() != NULL)
        PostMessage(WM_UPDATE_LINK_BACK);
}

LRESULT CAboutSettingsDlg::OnUpdateLinkBack(WPARAM, LPARAM)
{
    // The links paint their own background: the card colour
    const COLORREF back = IsHighContrastTheme() ? ::GetSysColor(COLOR_BTNFACE)
        : (IsCardStyle() ? GetCardColors(IsDarkTheme(), false).card : (IsDarkTheme() ? RGB(0x20, 0x20, 0x20) : ::GetSysColor(COLOR_BTNFACE)));
    if (m_link_tm.GetSafeHwnd() != NULL)
    {
        m_link_tm.SetBackgroundColor(back);
        m_link_tm.Invalidate();
    }
    if (m_link_lhm.GetSafeHwnd() != NULL)
    {
        m_link_lhm.SetBackgroundColor(back);
        m_link_lhm.Invalidate();
    }
    return 0;
}

void CAboutSettingsDlg::OnBnClickedCopy()
{
    CString text;
    text.Format(_T("CheckIT %s\r\n%s\r\nWindows %d.%d.%d"), GetVersionText().GetString(), CCommon::GetLastCompileTime().GetString(),
        theApp.m_win_version.GetMajorVersion(), theApp.m_win_version.GetMinorVersion(), theApp.m_win_version.GetBuildNumber());
    CCommon::CopyStringToClipboard(text.GetString());
}

void CAboutSettingsDlg::OnDestroy()
{
    CTabDlg::OnDestroy();
    if (m_icon != NULL)
    {
        ::DestroyIcon(m_icon);
        m_icon = NULL;
    }
}
