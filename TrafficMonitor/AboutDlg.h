#pragma once
#include "LinkStatic.h"
#include "BaseDialog.h"
#include "PolishDialogStyle.h"

// 用于应用程序“关于”菜单项的 CAboutDlg 对话框

class CAboutDlg : public CBaseDialog
{
public:
    CAboutDlg();
    virtual ~CAboutDlg();

    void SetTestDpi(int dpi) { m_test_dpi = dpi; }
    void RefreshForTestDpi();

    // 对话框数据
#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_ABOUTBOX };
#endif

protected:
    CLinkStatic m_mail;             //“联系作者”超链接
    CLinkStatic m_acknowledgement;  //“鸣谢”超链接
    CLinkStatic m_github;           //“GitHub”超链接
    CLinkStatic m_gitee;            //“Gitee”超链接
    CLinkStatic m_license;          //“开源协议”超链接
    CToolTipCtrl m_tool_tip;            //鼠标指向时的工具提示
    CLinkStatic m_translator_static;
    CLinkStatic m_openhardwaremonitor_link;
    CLinkStatic m_tinyxml2_link;
    CLinkStatic m_musicplayer2_link;
    CLinkStatic m_simplenotepad_link;
    CWin11PillButton m_ok_btn;

    int m_test_dpi{ 0 };
    HICON m_app_icon{};
    CFont m_title_font;
    CFont m_section_font;
    CFont m_body_font;

    CString m_version_text;
    CString m_copyright_line1;
    CString m_copyright_line2;
    CString m_third_party_label;
    CString m_other_software_label;
    CString m_section_links_title;
    bool m_has_translator{ false };

    CRect m_rc_hero_card;
    CRect m_rc_icon_badge;
    CRect m_rc_title_text;
    CRect m_rc_copy_line1;
    CRect m_rc_copy_line2;
    int m_hero_divider_y{ 0 };

    CRect m_rc_section_hdr;
    CRect m_rc_links_card;
    int m_links_div1_y{ 0 };
    int m_links_div2_y{ 0 };
    CRect m_rc_third_party_lbl;
    CRect m_rc_other_soft_lbl;
    int m_footer_top_y{ 0 };

    int Scale(int px) const;
    int GetEffectiveDpi() const;
    void RebuildFonts();
    void LayoutAboutDialog();
    void SyncControlThemes();
    void PaintDialog(CDC& dc, const CRect& rc_client);

    virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 支持
    CString GetDonateList();        //从资源文件加载捐赠人员名单
    virtual CString GetDialogName() const override;
    virtual bool InitializeControls() override;
    virtual bool IsDarkThemeSupported() const override { return true; }
    virtual void OnApplyTheme() override;

    // 实现
protected:
    DECLARE_MESSAGE_MAP()
public:
    virtual BOOL OnInitDialog();
    virtual BOOL PreTranslateMessage(MSG* pMsg);
protected:
    afx_msg LRESULT OnLinkClicked(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnDpiChanged(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnPrintClient(WPARAM wParam, LPARAM lParam);
public:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnSettingChange(UINT uFlags, LPCTSTR lpszSection);
    afx_msg void OnSysColorChange();
    afx_msg void OnDestroy();
};
