// PluginsSettingsDlg.cpp: the "Plugins" page of the settings window (see PluginsSettingsDlg.h)

#include "stdafx.h"
#include "TrafficMonitor.h"
#include "PluginsSettingsDlg.h"
#include "PluginManagerDlg.h"
#include "FilePathHelper.h"

IMPLEMENT_DYNAMIC(CPluginsSettingsDlg, CTabDlg)

namespace
{
    enum { COL_NAME, COL_VERSION, COL_STATUS, COL_FILE };
}

CPluginsSettingsDlg::CPluginsSettingsDlg(CWnd* pParent /*=NULL*/)
    : CTabDlg(IDD_PLUGINS_SETTINGS_DIALOG, pParent)
{
}

CPluginsSettingsDlg::~CPluginsSettingsDlg()
{
}

void CPluginsSettingsDlg::DoDataExchange(CDataExchange* pDX)
{
    CTabDlg::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_SETTINGS_PLUGINS_LIST, m_list);
}

BEGIN_MESSAGE_MAP(CPluginsSettingsDlg, CTabDlg)
    ON_BN_CLICKED(IDC_SETTINGS_PLUGINS_MANAGE_BUTTON, &CPluginsSettingsDlg::OnBnClickedManage)
    ON_BN_CLICKED(IDC_SETTINGS_PLUGINS_FOLDER_BUTTON, &CPluginsSettingsDlg::OnBnClickedFolder)
    ON_WM_SIZE()
END_MESSAGE_MAP()

bool CPluginsSettingsDlg::InitializeControls()
{
    // Buttons as wide as their (translated) text
    FitButtonsToText({ IDC_SETTINGS_PLUGINS_MANAGE_BUTTON, IDC_SETTINGS_PLUGINS_FOLDER_BUTTON });
    return true;
}

BOOL CPluginsSettingsDlg::OnInitDialog()
{
    CTabDlg::OnInitDialog();

    m_list.SetExtendedStyle(m_list.GetExtendedStyle() | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_list.InsertColumn(COL_NAME, CCommon::LoadText(L"TXT_SETTINGS_PLUGIN_COL_NAME"));
    m_list.InsertColumn(COL_VERSION, CCommon::LoadText(L"TXT_SETTINGS_PLUGIN_COL_VERSION"));
    m_list.InsertColumn(COL_STATUS, CCommon::LoadText(L"TXT_SETTINGS_PLUGIN_COL_STATUS"));
    m_list.InsertColumn(COL_FILE, CCommon::LoadText(L"TXT_SETTINGS_PLUGIN_COL_FILE"));
    FillList();
    SetColumnWidths();
    return TRUE;
}

void CPluginsSettingsDlg::FillList()
{
    m_list.DeleteAllItems();
    int loaded = 0, disabled = 0, failed = 0;
    for (const auto& plugin : theApp.m_plugins.GetPlugins())
    {
        CString status;
        switch (plugin.state)
        {
        case CPluginManager::PluginState::PS_SUCCEED: status = CCommon::LoadText(IDS_PLUGIN_LOAD_SUCCEED); loaded++; break;
        case CPluginManager::PluginState::PS_DISABLE: status = CCommon::LoadText(IDS_DISABLED); disabled++; break;
        case CPluginManager::PluginState::PS_VERSION_NOT_SUPPORT: status = CCommon::LoadText(IDS_PLUGIN_VERSION_NOT_SUPPORT); failed++; break;
        default: status = CCommon::LoadText(L"TXT_SETTINGS_PLUGIN_FAILED"); failed++; break;
        }
        const std::wstring file_name = CFilePathHelper(plugin.file_path).GetFileName();
        std::wstring name = plugin.Property(ITMPlugin::TMI_NAME);
        if (name.empty())
            name = file_name;
        const int index = m_list.InsertItem(m_list.GetItemCount(), name.c_str());
        m_list.SetItemText(index, COL_VERSION, plugin.Property(ITMPlugin::TMI_VERSION).c_str());
        m_list.SetItemText(index, COL_STATUS, status);
        m_list.SetItemText(index, COL_FILE, file_name.c_str());
    }
    const int total = static_cast<int>(theApp.m_plugins.GetPlugins().size());
    CString summary = (total == 0) ? CCommon::LoadText(L"TXT_SETTINGS_PLUGINS_NONE")
        : CCommon::LoadTextFormat(L"TXT_SETTINGS_PLUGINS_SUMMARY", { total, loaded, disabled, failed });
    SetDlgItemText(IDC_SETTINGS_PLUGINS_SUMMARY, summary);
}

void CPluginsSettingsDlg::SetColumnWidths()
{
    if (m_list.GetSafeHwnd() == NULL)
        return;
    CRect rc;
    m_list.GetClientRect(rc);
    const int width = rc.Width();
    m_list.SetColumnWidth(COL_NAME, width * 34 / 100);
    m_list.SetColumnWidth(COL_VERSION, width * 14 / 100);
    m_list.SetColumnWidth(COL_STATUS, width * 22 / 100);
    m_list.SetColumnWidth(COL_FILE, width - width * 34 / 100 - width * 14 / 100 - width * 22 / 100 - 1);
}

void CPluginsSettingsDlg::OnSize(UINT nType, int cx, int cy)
{
    CTabDlg::OnSize(nType, cx, cy);
    SetColumnWidths();
}

void CPluginsSettingsDlg::OnBnClickedManage()
{
    CPluginManagerDlg dlg;
    dlg.DoModal();
    FillList();     // plugins may have been enabled or disabled
}

void CPluginsSettingsDlg::OnBnClickedFolder()
{
    std::wstring dir = CCommon::GetModuleDir() + L"plugins";
    CreateDirectory(dir.c_str(), nullptr);      // the folder where plugins are installed (it may not exist yet)
    ShellExecute(NULL, _T("explore"), dir.c_str(), NULL, NULL, SW_SHOWNORMAL);
}
