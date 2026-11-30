#pragma once
#include "TabDlg.h"
#include "CommonData.h"

// "Network & usage" page of the settings window: connection selection (moved here from the General page, the values
// stay in GeneralSettingData), the daily usage history (history_traffic.dat) with the TrafficMonitor import, and where
// the network ring full scale is set.
//
// TrafficMonitor import: the button calls CheckIT_ImportTrafficMonitorHistory(owner window), declared below. It merges
// TrafficMonitor's history_traffic.dat into CheckIT's (no weak default: the build fails without SettingsHooks.cpp).
//   Return value: > 0 days imported, 0 nothing to import / user cancelled, < 0 not available or failed (the function
//   shows its own error message for failures; -1 = not available in this build: the page says so).
// Defined in SettingsHooks.cpp (CUsageHistory::ImportTrafficMonitorHistoryInteractive; returns 1 so the summary refreshes).
extern "C" int CheckIT_ImportTrafficMonitorHistory(HWND owner);

class CNetworkUsageSettingsDlg : public CTabDlg
{
    DECLARE_DYNAMIC(CNetworkUsageSettingsDlg)

public:
    CNetworkUsageSettingsDlg(CWnd* pParent = NULL);
    virtual ~CNetworkUsageSettingsDlg();

    // The general page's data (show_all_interface, connections_hide): set before Create
    void SetLinkedData(GeneralSettingData* general_data) { m_general_data = general_data; }

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_NETWORK_USAGE_SETTINGS_DIALOG };
#endif

    virtual void OnTabEntered() override;

protected:
    GeneralSettingData* m_general_data{};
    CToolTipCtrl m_toolTip;

    void UpdateControls();
    void UpdateHistorySummary();

    virtual bool InitializeControls() override;

    virtual void DoDataExchange(CDataExchange* pDX);
    DECLARE_MESSAGE_MAP()
public:
    virtual BOOL OnInitDialog();
    virtual BOOL PreTranslateMessage(MSG* pMsg);
    afx_msg void OnBnClickedShowAllConnections();
    afx_msg void OnBnClickedSelectConnections();
    afx_msg void OnBnClickedImport();
    afx_msg void OnBnClickedOpenDataDir();
    afx_msg void OnBnClickedOpenRings();
};
