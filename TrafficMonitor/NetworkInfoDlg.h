#pragma once
#include "Common.h"
#include "afxcmn.h"
#include "AdapterCommon.h"
#include "BaseDialog.h"
#include "ListCtrlEx.h"
#include "PolishDialogStyle.h"

// CNetworkInfoDlg 对话框

class CNetworkInfoDlg : public CBaseDialog
{
    DECLARE_DYNAMIC(CNetworkInfoDlg)

public:
    struct TestAdapterData
    {
        wstring alias;
        wstring description;
        IFTYPE if_type{ IF_TYPE_ETHERNET_CSMACD };
        IF_OPER_STATUS oper_status{ IfOperStatusUp };
        ULONG64 rx_link_bps{ 1000000000ULL };
        ULONG64 tx_link_bps{ 1000000000ULL };
        wstring mac;
        wstring ipv4;
        wstring ipv6;
        wstring subnet_mask;
        wstring default_gateway;
        ULONG64 in_octets{};
        ULONG64 out_octets{};
        ULONG64 in_since_start{};
        ULONG64 out_since_start{};
        wstring elapsed_text;
        wstring public_ipv4;
        wstring public_ipv6;
    };

    CNetworkInfoDlg(const vector<NetWorkConection>& adapters, int connection_selected, CWnd* pParent = NULL);   // 标准构造函数
    virtual ~CNetworkInfoDlg();

    void SetTestMode(int dpi, const vector<TestAdapterData>& test_adapters, int selected_index = 0);
    void RefreshForTestDpi();

    // 对话框数据
#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_NETWORK_INFO_DIALOG };
#endif

    SYSTEMTIME m_start_time{};      //程序启动的时间

protected:
    enum RowId
    {
        ROW_IF_NAME = 0,
        ROW_IF_DESC,
        ROW_CONN_TYPE,
        ROW_SPEED,
        ROW_MAC,
        ROW_STATUS,
        ROW_IPV4,
        ROW_IPV6,
        ROW_SUBNET,
        ROW_GATEWAY,
        ROW_PUBLIC_IPV4,
        ROW_PUBLIC_IPV6,
        ROW_BYTES_IN,
        ROW_BYTES_OUT,
        ROW_SESSION_IN,
        ROW_SESSION_OUT,
        ROW_ELAPSED,
        ROW_COUNT
    };

    struct InfoRow
    {
        int id{};
        int section{};          // 0: Adapter, 1: Addressing, 2: Traffic
        CString label;
        CString value;
        bool visible{ true };
        bool action_hint{ false };  // the value is a link ("Look up"): click, Enter or Space runs it
        bool muted{ false };        // a status instead of a value ("Looking up…", "Not available"): secondary text, nothing to copy
        CRect rect;
    };

    vector<NetWorkConection> m_connections;     //A copy: the main window may rebuild its list while this dialog is open
    int m_connection_selected;                  //当前对话框显示的连接
    int m_current_connection;                   //初始选择的连接

    bool m_test_mode{ false };
    int m_test_dpi{ 0 };
    vector<TestAdapterData> m_test_adapters;

    CListCtrlEx m_info_list;                    // Legacy DDX target (hidden; replaced by Win11 card view)
    CWin11PillButton m_prev_btn;
    CWin11PillButton m_next_btn;
    CWin11PillButton m_copy_all_btn;
    CWin11PillButton m_close_btn;
    CMenu m_context_menu;

    CFont m_title_font;
    CFont m_section_font;
    CFont m_body_font;
    CFont m_value_font;
    CFont m_badge_font;
    CFont m_icon_font_lg;
    CFont m_icon_font_sm;
    CFont m_link_font_hover;        // m_body_font underlined: a hovered link

    vector<InfoRow> m_rows;
    CString m_header_title;
    CString m_status_badge_text;
    bool m_status_is_up{ true };
    wchar_t m_header_glyph{ L'\xE839' };
    CString m_index_text;
    bool m_is_monitored_adapter{ false };
    CString m_public_ipv4_value;
    CString m_public_ipv6_value;

    int m_hover_row{ -1 };
    int m_selected_row{ 0 };
    bool m_tracking_mouse{ false };
    int m_scroll_y{ 0 };
    int m_content_height{ 0 };
    ULONGLONG m_copied_until_tick{ 0 };

    CRect m_rc_header_area;
    CRect m_rc_viewport;
    CRect m_rc_section_hdr[3];
    CRect m_rc_cards[3];
    int m_footer_top_y{ 0 };

    CWinThread* m_pGetIPThread{};               //获取外网IP的线程
    bool m_ip_acquired{ false };                //如果已获取外网ip地址，则为true
    bool m_ip_acquiring{ false };
    bool m_ip_failed{ false };                  // the last lookup found neither address: the rows offer "Try again"
    int m_pressed_link_row{ -1 };               // the link row the left button went down on

    void SetPublicIpRows();                     // the public IPv4 / IPv6 rows for the lookup state
    void StartPublicIpLookup();
    bool IsLinkRow(int row) const;

    int GetEffectiveDpi() const;
    int Scale(int px) const;
    void RebuildFonts();
    void InitRows();
    void ShowInfo();
    void UpdateTrafficAndElapsedRows();
    void GetProgramElapsedTime();
    void QueryAdapterIpv6(NET_LUID luid, wstring& out_ipv6) const;
    MIB_IF_ROW2 GetConnectIfTable(int connection_index);
    NetWorkConection GetConnection(int connection_index);
    void LayoutDialog(bool resize_window);
    void ClampScroll();
    void EnsureRowVisible(int row_index);
    int HitTestRow(CPoint pt_client) const;
    void SyncButtonThemes();
    void PaintDialog(CDC& dc, const CRect& rc_client);
    CString BuildAllInfoText() const;
    void TriggerCopiedBanner();

    static UINT GetInternetIPThreadFunc(LPVOID lpParam);

    virtual CString GetDialogName() const override;
    virtual bool IsDarkThemeSupported() const override { return true; }
    virtual void OnApplyTheme() override;
    virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 支持

    DECLARE_MESSAGE_MAP()

    virtual BOOL OnInitDialog();
public:
    afx_msg void OnCopyText();
    afx_msg void OnCopyValue();
    afx_msg void OnCopyAll();
    afx_msg void OnClose();
    afx_msg void OnBnClickedPreviousButton();
    afx_msg void OnBnClickedNextButton();
    virtual BOOL PreTranslateMessage(MSG* pMsg);
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
    afx_msg void OnContextMenu(CWnd* pWnd, CPoint point);
    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
    afx_msg LRESULT OnDpiChanged(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnPrintClient(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnPublicIpResult(WPARAM wParam, LPARAM lParam);
};
