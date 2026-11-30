#pragma once
#include "TabDlg.h"

// "Plugins" page of the settings window: the loaded plugins (read-only list: name, version, status), the plugin
// manager (moved here from the General page) and the plugins folder.
class CPluginsSettingsDlg : public CTabDlg
{
    DECLARE_DYNAMIC(CPluginsSettingsDlg)

public:
    CPluginsSettingsDlg(CWnd* pParent = NULL);
    virtual ~CPluginsSettingsDlg();

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_PLUGINS_SETTINGS_DIALOG };
#endif

protected:
    CListCtrl m_list;
    void FillList();
    void SetColumnWidths();

    virtual bool InitializeControls() override;

    virtual void DoDataExchange(CDataExchange* pDX);
    DECLARE_MESSAGE_MAP()
public:
    virtual BOOL OnInitDialog();
    afx_msg void OnBnClickedManage();
    afx_msg void OnBnClickedFolder();
    afx_msg void OnSize(UINT nType, int cx, int cy);
};
