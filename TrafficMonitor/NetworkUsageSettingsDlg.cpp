// NetworkUsageSettingsDlg.cpp: the "Network & usage" page of the settings window (see NetworkUsageSettingsDlg.h)

#include "stdafx.h"
#include "FluentMessageBox.h"
#include "TrafficMonitor.h"
#include "NetworkUsageSettingsDlg.h"
#include "SelectConnectionsDlg.h"
#include "HistoryTrafficFile.h"
#include "OptionsDlg.h"
#include "UsageHistory.h"

IMPLEMENT_DYNAMIC(CNetworkUsageSettingsDlg, CTabDlg)

CNetworkUsageSettingsDlg::CNetworkUsageSettingsDlg(CWnd* pParent /*=NULL*/)
    : CTabDlg(IDD_NETWORK_USAGE_SETTINGS_DIALOG, pParent)
{
}

CNetworkUsageSettingsDlg::~CNetworkUsageSettingsDlg()
{
}

void CNetworkUsageSettingsDlg::DoDataExchange(CDataExchange* pDX)
{
    CTabDlg::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CNetworkUsageSettingsDlg, CTabDlg)
    ON_BN_CLICKED(IDC_SETTINGS_SHOW_ALL_CONN_CHECK, &CNetworkUsageSettingsDlg::OnBnClickedShowAllConnections)
    ON_BN_CLICKED(IDC_SETTINGS_SELECT_CONN_BUTTON, &CNetworkUsageSettingsDlg::OnBnClickedSelectConnections)
    ON_BN_CLICKED(IDC_SETTINGS_IMPORT_TM_BUTTON, &CNetworkUsageSettingsDlg::OnBnClickedImport)
    ON_BN_CLICKED(IDC_SETTINGS_OPEN_DATA_DIR_BUTTON, &CNetworkUsageSettingsDlg::OnBnClickedOpenDataDir)
    ON_BN_CLICKED(IDC_SETTINGS_OPEN_RINGS_BUTTON, &CNetworkUsageSettingsDlg::OnBnClickedOpenRings)
END_MESSAGE_MAP()

bool CNetworkUsageSettingsDlg::InitializeControls()
{
    // Buttons as wide as their (translated) text
    FitButtonsToText({ IDC_SETTINGS_SELECT_CONN_BUTTON, IDC_SETTINGS_IMPORT_TM_BUTTON, IDC_SETTINGS_OPEN_DATA_DIR_BUTTON, IDC_SETTINGS_OPEN_RINGS_BUTTON });
    return true;
}

BOOL CNetworkUsageSettingsDlg::OnInitDialog()
{
    CTabDlg::OnInitDialog();

    m_toolTip.Create(this);
    m_toolTip.SetMaxTipWidth(theApp.DPI(300));
    m_toolTip.AddTool(GetDlgItem(IDC_SETTINGS_SHOW_ALL_CONN_CHECK), CCommon::LoadText(IDS_SHOW_ALL_INFO_TIP));
    m_toolTip.AddTool(GetDlgItem(IDC_SETTINGS_OPEN_DATA_DIR_BUTTON), theApp.m_config_dir.c_str());

    UpdateControls();
    UpdateHistorySummary();
    return TRUE;
}

void CNetworkUsageSettingsDlg::OnTabEntered()
{
    // The rings page may have changed the network ring full scale meanwhile
    UpdateControls();
}

void CNetworkUsageSettingsDlg::UpdateControls()
{
    if (m_general_data != nullptr)
    {
        CheckDlgButton(IDC_SETTINGS_SHOW_ALL_CONN_CHECK, m_general_data->show_all_interface ? BST_CHECKED : BST_UNCHECKED);
        EnableDlgCtrl(IDC_SETTINGS_SELECT_CONN_BUTTON, !m_general_data->show_all_interface);
    }

    // Network ring full scale: live value (the rings page previews its edits in theApp)
    const unsigned __int64 full_scale = theApp.m_taskbar_data.net_ring_full_scale;
    CString scale_text = (full_scale == 0) ? CCommon::LoadText(L"TXT_SETTINGS_NET_SCALE_AUTO")
        : CCommon::LoadTextFormat(L"TXT_SETTINGS_NET_SCALE_VALUE", { CCommon::DataSizeToString(full_scale) + _T("/s") });
    SetDlgItemText(IDC_SETTINGS_NET_SCALE_STATIC, scale_text);
}

void CNetworkUsageSettingsDlg::UpdateHistorySummary()
{
    // Number of days in history_traffic.dat (read once: only its size) and today's traffic
    size_t days = 0;
    if (!theApp.m_history_traffic_path.empty() && CCommon::FileExist(theApp.m_history_traffic_path.c_str()))
    {
        CHistoryTrafficFile history(theApp.m_history_traffic_path);
        history.LoadSize();
        days = history.Size();
    }
    CString today = CCommon::DataSizeToString(static_cast<unsigned long long>(theApp.m_today_up_traffic + theApp.m_today_down_traffic));
    CString summary = CCommon::LoadTextFormat(L"TXT_SETTINGS_HISTORY_SUMMARY", { static_cast<int>(days), today });
    std::wstring import_date;
    int import_days{}, import_added{}, import_updated{};
    if (CUsageHistory::GetLastImport(import_date, import_days, import_added, import_updated))
        summary += L" " + CCommon::LoadTextFormat(L"TXT_SETTINGS_LAST_IMPORT", { import_date.c_str(), import_days, import_added, import_updated });
    SetDlgItemText(IDC_SETTINGS_HISTORY_SUMMARY, summary);
}

BOOL CNetworkUsageSettingsDlg::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_MOUSEMOVE && m_toolTip.GetSafeHwnd() != NULL)
        m_toolTip.RelayEvent(pMsg);
    return CTabDlg::PreTranslateMessage(pMsg);
}

void CNetworkUsageSettingsDlg::OnBnClickedShowAllConnections()
{
    if (m_general_data == nullptr)
        return;
    m_general_data->show_all_interface = (IsDlgButtonChecked(IDC_SETTINGS_SHOW_ALL_CONN_CHECK) != 0);
    EnableDlgCtrl(IDC_SETTINGS_SELECT_CONN_BUTTON, !m_general_data->show_all_interface);
}

void CNetworkUsageSettingsDlg::OnBnClickedSelectConnections()
{
    if (m_general_data == nullptr)
        return;
    CSelectConnectionsDlg dlg(m_general_data->connections_hide);
    if (dlg.DoModal() == IDOK)
        m_general_data->connections_hide = dlg.GetData();
}

void CNetworkUsageSettingsDlg::OnBnClickedImport()
{
    const int result = CheckIT_ImportTrafficMonitorHistory(GetParentWindow() != nullptr ? GetParentWindow()->GetSafeHwnd() : m_hWnd);
    if (result == -1)
        CheckitMessageBox(m_hWnd, CCommon::LoadText(L"TXT_SETTINGS_IMPORT_UNAVAILABLE"), MB_ICONINFORMATION | MB_OK);
    else if (result > 0)
        UpdateHistorySummary();
}

void CNetworkUsageSettingsDlg::OnBnClickedOpenDataDir()
{
    ShellExecute(NULL, _T("explore"), theApp.m_config_dir.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

void CNetworkUsageSettingsDlg::OnBnClickedOpenRings()
{
    COptionsDlg* pOptions = DYNAMIC_DOWNCAST(COptionsDlg, GetParentWindow());
    if (pOptions != nullptr)
        pOptions->SelectPage(COptionsDlg::PAGE_RINGS);
}
