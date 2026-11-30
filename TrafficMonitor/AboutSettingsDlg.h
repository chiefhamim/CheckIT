#pragma once
#include "TabDlg.h"
#include "LinkStatic.h"

// "About" page of the settings window: version, a "copy version information" button, credits (TrafficMonitor by
// zhongyang219, LibreHardwareMonitor, TinyXML2) and the licence. The links open in the browser only when clicked.
class CAboutSettingsDlg : public CTabDlg
{
    DECLARE_DYNAMIC(CAboutSettingsDlg)

public:
    CAboutSettingsDlg(CWnd* pParent = NULL);
    virtual ~CAboutSettingsDlg();

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_ABOUT_SETTINGS_DIALOG };
#endif

    static CString GetVersionText();        // "1.1.0 (x64)" (+ lite / debug)

protected:
    CLinkStatic m_link_tm;
    CLinkStatic m_link_lhm;
    CFont m_name_font;
    HICON m_icon{};

    virtual void OnApplyTheme() override;

    virtual bool InitializeControls() override;

    virtual void DoDataExchange(CDataExchange* pDX);
    DECLARE_MESSAGE_MAP()
public:
    virtual BOOL OnInitDialog();
    afx_msg void OnBnClickedCopy();
    afx_msg void OnDestroy();
    afx_msg LRESULT OnUpdateLinkBack(WPARAM wParam, LPARAM lParam);
};
