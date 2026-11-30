#pragma once
#include "MainWndSettingsDlg.h"
#include "TaskBarSettingsDlg.h"
#include "GeneralSettingsDlg.h"
#include "RingsSettingsDlg.h"
#include "NetworkUsageSettingsDlg.h"
#include "LoggingSettingsDlg.h"
#include "PluginsSettingsDlg.h"
#include "AboutSettingsDlg.h"
#include "BaseDialog.h"

// COptionsDlg: the CheckIT settings window (Windows 11 Settings layout).
//
//   +-------------+--------------------------------------------+
//   | [search   ] | Page title                                 |
//   | > General   | One-line description                       |
//   |   Taskbar   | +----------------------------------------+ |
//   |   Rings ... | | card                                   | |  <- the page (a CTabDlg in card style),
//   |   ...       | +----------------------------------------+ |     scrolls inside the content pane
//   |             |                     [ OK ] [Cancel] [Apply]|
//   +-------------+--------------------------------------------+
//
// The navigation pane is an owner-drawn list box (LBS_HASSTRINGS: screen readers read the page names) with Segoe Fluent
// Icons glyphs; the search box filters it by page names, descriptions and the texts of the controls on each page.
// Keyboard: Up/Down in the navigation pane, Ctrl+Tab / Ctrl+Shift+Tab / Ctrl+PgDn / Ctrl+PgUp from anywhere, Tab cycles
// search box -> navigation -> page -> footer. The window is resizable and remembers its size.
// The constructor's page index keeps the meaning of the old tab index (0 floating window, 1 taskbar, 2 rings, 3 general).

#define OPTION_DLG_NAME _T("SettingsWindow")

class COptionsDlg : public CBaseDialog
{
    DECLARE_DYNAMIC(COptionsDlg)

public:
    // Page indices: the first four keep the old tab indices for the callers
    enum Page { PAGE_MAIN_WND, PAGE_TASKBAR, PAGE_RINGS, PAGE_GENERAL, PAGE_NETWORK, PAGE_LOGGING, PAGE_PLUGINS, PAGE_ABOUT, PAGE_COUNT };

    COptionsDlg(int tab = 0, CWnd* pParent = NULL);   // 标准构造函数
    virtual ~COptionsDlg();

    // 对话框数据
#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_OPTIONS_DIALOG };
#endif

    CMainWndSettingsDlg m_tab1_dlg{ this };
    CTaskBarSettingsDlg m_tab2_dlg{ this };
    CGeneralSettingsDlg m_tab3_dlg{ this };
    CRingsSettingsDlg m_rings_dlg{ this };      // "Rings & Layout", shown after the taskbar page
    CNetworkUsageSettingsDlg m_network_dlg{ this };
    CLoggingSettingsDlg m_logging_dlg{ this };
    CPluginsSettingsDlg m_plugins_dlg{ this };
    CAboutSettingsDlg m_about_dlg{ this };

    void SelectPage(int page);
    int GetCurrentPage() const { return m_page_selected; }
    CTabDlg* GetPage(int page) const;
    CString GetPageTitle(int page) const;

    // Test support (--render-settings, SettingsRender.cpp): no taskbar button, no remembered size
    void SetRenderTestMode(bool enable) { m_render_test = enable; }
    void SetSearchText(const CString& text);

protected:
    struct PageInfo
    {
        CTabDlg* dlg{};
        UINT template_id{};
        const wchar_t* title_key{};
        const wchar_t* desc_key{};
        wchar_t glyph{};
        COLORREF tile{};            // colour of the page's icon tile in the navigation pane
        CString title;
        CString desc;
        CString keywords;           // lower case: title, description and the texts of the page's controls
        int content_height{};
    };
    PageInfo m_pages[PAGE_COUNT];
    int m_nav_order[PAGE_COUNT]{};  // pages in the order of the navigation pane
    int m_page_selected{};

    CWnd m_host;                    // hosts the pages (a control parent, so Tab walks into the page)
    CStatic m_no_results_static;    // shown inside m_host when search has 0 matches
    CListBox m_nav;
    CEdit m_search;
    CFont m_title_font;
    CFont m_nav_font;
    CFont m_nav_font_selected;      // the selected page: semibold
    CFont m_icon_font;
    CBrush m_content_brush;         // the content panel (page header, footer)
    COLORREF m_content_color{ static_cast<COLORREF>(-1) };
    CRect GetContentPanelRect() const;
    // Compact navigation pane (icons only, no search box) below this client width, 96 DPI px
    static const int COMPACT_BELOW_96 = 760;
    static const int COMPACT_PANE_WIDTH_96 = 64;
    bool m_compact{};
    int m_pane_width{ 248 };
    // Motion: the selection indicator glides between items, a new page glides up into place
    float m_bar_from{}, m_bar_to{};
    static const UINT_PTR PAGE_ENTER_TIMER = 0x0A51;
    static const int PAGE_ENTER_OFFSET = 14;
    ULONGLONG m_page_enter_start{};
    // Overlay scroll bar (Windows 11): a thin line at the right edge of the page area that widens under the mouse.
    // The page's own scroll bar lies outside the host and is clipped off; this one reads and drives it.
    CWnd m_scrollbar;
    int m_sb_drag_offset{ -1 };     // dragging the thumb: mouse y minus thumb top, -1 = not dragging
    void UpdateOverlayScrollBar();
    bool GetThumbRect(CRect& rc_thumb, SCROLLINFO& si);
    static LRESULT CALLBACK ScrollBarWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnPageScrolled(WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK HostSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    CBrush m_field_brush;           // the search field
    COLORREF m_field_color{ static_cast<COLORREF>(-1) };
    CRect m_search_field;           // the rounded search field around the (borderless) search edit box
    void GetFieldColors(COLORREF& fill, COLORREF& border, COLORREF& glyph) const;
    int m_fonts_dpi{};
    CBrush m_bk_brush;
    COLORREF m_nav_bk_color{ static_cast<COLORREF>(-1) };
    int m_nav_hot{ -1 };            // item under the mouse
    bool m_no_results{};
    bool m_initialized{};
    bool m_render_test{};

    virtual CString GetDialogName() const override;
    virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 支持
    virtual void OnApplyTheme() override;

    void CreateFonts();
    void LayoutControls();
    void UpdateHeader();
    void UpdatePageScroll(int page);
    void FillNav(const CString& filter);
    void BuildKeywords();
    static LRESULT CALLBACK NavSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

    DECLARE_MESSAGE_MAP()
public:
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    virtual void OnCancel();
    afx_msg void OnBnClickedApplyButton();
    virtual BOOL PreTranslateMessage(MSG* pMsg);
    afx_msg void OnNavSelChange();
    afx_msg void OnSearchChange();
    afx_msg void OnSearchFocus();
    afx_msg void OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct);
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    afx_msg LRESULT OnSwitchPage(WPARAM wParam, LPARAM lParam);
};
