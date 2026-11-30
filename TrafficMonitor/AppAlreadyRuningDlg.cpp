// AppAlreadyRuningDlg.cpp: 实现文件
//

#include "stdafx.h"
#include "TrafficMonitor.h"
#include "AppAlreadyRuningDlg.h"
#include "FluentMessageBox.h"
#include "afxdialogex.h"


// CAppAlreadyRuningDlg 对话框

IMPLEMENT_DYNAMIC(CAppAlreadyRuningDlg, CBaseDialog)

CAppAlreadyRuningDlg::CAppAlreadyRuningDlg(HWND handel, CWnd* pParent /*=nullptr*/)
    : CBaseDialog(IDD_APP_ALREAD_RUNING_DIALOG, pParent), m_handle(handel)
{

}

CAppAlreadyRuningDlg::~CAppAlreadyRuningDlg()
{
}

void CAppAlreadyRuningDlg::DoDataExchange(CDataExchange* pDX)
{
    CBaseDialog::DoDataExchange(pDX);
}

CString CAppAlreadyRuningDlg::GetDialogName() const
{
    return _T("AppAlreadyRuningDlg");
}


BEGIN_MESSAGE_MAP(CAppAlreadyRuningDlg, CBaseDialog)
    ON_BN_CLICKED(IDC_EXIT_INST_BUTTON, &CAppAlreadyRuningDlg::OnBnClickedExitInstButton)
    ON_BN_CLICKED(IDC_OPEN_SETTINGS_BUTTON, &CAppAlreadyRuningDlg::OnBnClickedOpenSettingsButton)
    ON_BN_CLICKED(IDC_SHOW_HIDE_MAIN_WINDOW_BUTTON, &CAppAlreadyRuningDlg::OnBnClickedShowHideMainWindowButton)
    ON_BN_CLICKED(IDC_SHOW_HIDE_TASKBAR_WINDOW_BUTTON, &CAppAlreadyRuningDlg::OnBnClickedShowHideTaskbarWindowButton)
END_MESSAGE_MAP()


// CAppAlreadyRuningDlg 消息处理程序

INT_PTR CAppAlreadyRuningDlg::DoModal()
{
    CheckitDialogOptions opts = BuildOptions(m_handle);
    opts.owner = (m_pParentWnd != nullptr) ? m_pParentWnd->GetSafeHwnd() : nullptr;
    return CheckitShowDialog(opts);
}

CheckitDialogOptions CAppAlreadyRuningDlg::BuildOptions(HWND target)
{
    auto text = [](const wchar_t* key, const wchar_t* fallback) -> std::wstring {
        const std::wstring& s = theApp.m_str_table.LoadText(key, L"fluent_dialog");
        return s.empty() ? std::wstring(fallback) : s;
    };
    CheckitDialogOptions opts;
    opts.window_title = APP_NAME;
    CString heading = CCommon::LoadText(L"TXT_TRAFFICMONITOR_ALREAD_RUNING");
    opts.title = heading.IsEmpty() ? std::wstring(L"CheckIT is already running.") : std::wstring(heading.GetString());
    opts.body = text(L"TXT_DLG_RUNNING_BODY", L"It keeps working in the taskbar and the notification area. What would you like to do?");
    opts.icon = CheckitDialogIcon::Info;

    // The commands go to the running instance; let it take the foreground (settings window, floating window)
    auto post = [target](UINT cmd) {
        if (target == nullptr)
            return;
        DWORD pid{};
        ::GetWindowThreadProcessId(target, &pid);
        if (pid != 0)
            ::AllowSetForegroundWindow(pid);
        ::PostMessage(target, WM_COMMAND, cmd, 0);
    };
    //                label                                                                     glyph      destructive close  code
    opts.actions.push_back({ text(L"TXT_DLG_RUNNING_SETTINGS", L"Open &settings"),                L'\xE713', false, true,  IDOK, [post]() { post(ID_OPTIONS); } });
    opts.actions.push_back({ text(L"TXT_DLG_RUNNING_FLOATING", L"Show or hide the &floating window"), L'\xE737', false, false, IDOK, [post]() { post(ID_SHOW_MAIN_WND); } });
    opts.actions.push_back({ text(L"TXT_DLG_RUNNING_TASKBAR", L"Show or hide the &taskbar readings"), L'\xE9D9', false, false, IDOK, [post]() { post(ID_SHOW_TASK_BAR_WND); } });
    opts.actions.push_back({ text(L"TXT_DLG_RUNNING_EXIT", L"E&xit CheckIT"),                     L'\xE7E8', true,  true,  IDOK, [post]() { post(ID_APP_EXIT); } });

    CString close_text = CCommon::LoadText(L"TXT_CLOSE");
    opts.buttons.push_back({ IDCANCEL, close_text.IsEmpty() ? std::wstring(L"Close") : std::wstring(close_text.GetString()), true, true });
    return opts;
}


BOOL CAppAlreadyRuningDlg::OnInitDialog()
{
    CBaseDialog::OnInitDialog();

    // TODO:  在此添加额外的初始化
    SetIcon(AfxGetApp()->LoadIcon(IDR_MAINFRAME), FALSE);

    return TRUE;  // return TRUE unless you set the focus to a control
                  // 异常: OCX 属性页应返回 FALSE
}


void CAppAlreadyRuningDlg::OnBnClickedExitInstButton()
{
    ::PostMessage(m_handle, WM_COMMAND, ID_APP_EXIT, 0);
}


void CAppAlreadyRuningDlg::OnBnClickedOpenSettingsButton()
{
    ::PostMessage(m_handle, WM_COMMAND, ID_OPTIONS, 0);
}


void CAppAlreadyRuningDlg::OnBnClickedShowHideMainWindowButton()
{
    ::PostMessage(m_handle, WM_COMMAND, ID_SHOW_MAIN_WND, 0);
}


void CAppAlreadyRuningDlg::OnBnClickedShowHideTaskbarWindowButton()
{
    ::PostMessage(m_handle, WM_COMMAND, ID_SHOW_TASK_BAR_WND, 0);
}
