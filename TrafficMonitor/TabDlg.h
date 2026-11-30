//这是用于Tab标签中的子对话框类
#pragma once
#include "BaseDialog.h"

class CTabDlg : public CBaseDialog
{
    DECLARE_DYNAMIC(CTabDlg)
public:
    CTabDlg(UINT nIDTemplate, CWnd *pParent = NULL);
    ~CTabDlg();
    virtual BOOL PreTranslateMessage(MSG* pMsg);
    virtual BOOL OnInitDialog();
    CWnd* GetParentWindow();
    void SetScrollbarInfo(int nPage, int nMax);
    virtual void OnTabEntered() {}      //当标签切换到当前窗口时被调用
    virtual void OnOK();
    void SetScrollEnable(bool enable) { m_scroll_enable = enable; }
    virtual void SetControlMouseWheelEnable(bool enable) {}     //在派生类中重写此函数以设置控件是否允许响应鼠标滚轮
    virtual void OnSettingsApplied() {}   //点击了“应用”按钮，应用完设置之后被调用

    bool IsScrollBarVisible();    //滚动条是否可见
    // Vertical scroll state: the native scroll bar, or (card style) the page's own state shown by an overlay bar
    bool GetVScrollInfo(SCROLLINFO& si);
    void SetVScrollInfo(SCROLLINFO& si);

    // Settings window ("card" style, see COptionsDlg). Call SetCardStyle before Create. Then:
    // - every group box is drawn as a Windows 11 card (rounded, filled) with its caption as the card header; the group
    //   box window itself is hidden. A card without any visible control in it is not drawn (e.g. the update card of
    //   CheckIT, whose controls are always hidden);
    // - the page has the settings window background, and the controls on a card get the card colour;
    // - keyboard input goes through the dialog manager of the settings window (the page is a control parent inside
    //   it), so Tab leaves the page for the footer buttons and the navigation pane, and mnemonics work window-wide;
    //   Ctrl+Tab / Ctrl+Shift+Tab / Ctrl+PgDn / Ctrl+PgUp send WM_SETTINGS_SWITCH_PAGE to the owner (m_pParent).
    void SetCardStyle(bool enable) { m_card_style = enable; }
    bool IsCardStyle() const { return m_card_style; }
    // Height of the content (bottom of the lowest visible card or control plus the page margin) at scroll position 0
    int GetContentHeight();
    static const UINT WM_SETTINGS_SWITCH_PAGE;      // wParam: 1 = previous page, 0 = next page. Return non-zero if handled.
    static const UINT WM_SETTINGS_SCROLLED;         // posted to the owner after the page scrolled or its range changed
    struct CardColors
    {
        COLORREF page;          // page / settings window background
        COLORREF card;          // card fill
        COLORREF border;        // card border
        COLORREF header;        // card header text
        COLORREF header_disabled;
    };
    // Colours of the card style for the current theme (high contrast: system colours, the cards are only outlined)
    static CardColors GetCardColors(bool dark, bool high_contrast);
    // Window background behind the navigation pane (the pages sit on the lighter content panel, CardColors::page)
    static COLORREF GetWindowColor(bool dark, bool high_contrast);
    // The Windows accent colour in the variant Windows 11 uses for selection indicators and switches
    static COLORREF GetAccentColor(bool dark);
    // Secondary text (row descriptions, "Off")
    static COLORREF GetSecondaryTextColor(bool dark);

    // Toggle switches: a check box that is the title of a setting row is shown as a Windows 11 switch on the right of
    // the row ("On"/"Off" and a track), with its text moved to a label that becomes the row title. The check box keeps
    // its ID, state, notifications and accessible name, so the pages do not change.
    static const wchar_t* const SWITCH_PROP;
    static bool IsSwitch(HWND hWnd) { return hWnd != NULL && ::GetProp(hWnd, SWITCH_PROP) != NULL; }
    int GetSwitchWidth();

private:
    void ScrollWindowSimple(int step, bool absolute = false);

protected:
    void EnableDlgCtrl(UINT id, bool enable);
    void ShowDlgCtrl(UINT id, bool show);

protected:
    CWnd* m_pParent;
    bool m_scroll_enable{ false };
    int m_last_pos{};

protected:
    // CWnd的虚方法，声明在afxwin.h，实现在wincore.cpp，在WM_SIZE消息处理时被CWnd调用
    // 内部在一些判断之后使用CWnd持有的CMFCDynamicLayout指针执行m_pDynamicLayout->Adjust()
    virtual void ResizeDynamicLayout() override final;  // 这里重写是为了改变调用时机，从默认的窗口OnSize之前改为父窗口OnSize之后

    // Page background for the light, dark and high contrast themes
    virtual void OnApplyTheme() override;

    // Accessibility
    void EnsureFocusVisible();              // scroll the page so that the focused control is visible
    std::vector<HWND> m_acc_annotated;      // controls that received an accessible name/description

    // Card style
    bool m_card_style{ false };
    std::vector<HWND> m_card_groups;        // the (hidden) group boxes that define the cards
    CBrush m_card_brush;                    // card fill, for the controls on a card
    COLORREF m_card_brush_color{ static_cast<COLORREF>(-1) };
    CFont m_card_header_font;
    int m_card_header_font_height{};
    bool IsCardVisible(HWND hGroup) const;
    HWND FindCard(HWND hCtrl) const;        // the card that contains a control, or NULL
    void DrawCards(CDC* pDC);
    // Widen push buttons to their text (at least their template width); a button on the same row as the previous one
    // is placed after it. For InitializeControls (return true afterwards so the dynamic layout uses the new positions).
    void FitButtonsToText(std::initializer_list<UINT> ids);

public:
    // Windows 11 setting rows (card style only). A page describes its cards and rows once, in InitializeControls;
    // LayoutRows then places every control for the current page width: the row title (a label, check box or radio
    // button) and its description on the left, the row's controls on the right, options under the title, 1 px
    // dividers between rows. The page's dynamic layout is not used then. Cards marked "advanced" stay collapsed
    // behind an "Advanced options" card with a Show/Hide button.
    bool HasRowLayout() const { return !m_row_cards.empty(); }
    void SetAdvancedExpanded(bool expanded);
    bool IsAdvancedExpanded() const { return m_advanced_expanded; }
    static const UINT ID_ADVANCED_TOGGLE = 0xBE10;     // the Show/Hide button of the "Advanced options" card
    static const wchar_t* const ADVANCED_PROP;          // window property of the controls on an advanced card

protected:
    struct SettingRow
    {
        HWND title{};                   // label, check box or radio button; NULL: the controls use the whole row
        HWND desc{};                    // description under the title (secondary text), may be NULL
        std::vector<HWND> right;        // controls right-aligned on the row, left to right
        std::vector<HWND> below;        // options under the title, flowing left to right
    };
    struct SettingCard
    {
        HWND group{};                   // the group box that defines the card (its caption is the card header)
        bool advanced{};
        std::vector<SettingRow> rows;
        std::vector<int> dividers;      // (unused since every row is a card of its own)
        std::vector<std::pair<int, int>> row_spans;     // top / bottom of each visible row card, relative to the group top (LayoutRows)
        int header_height{};            // the section heading above the row cards (0: none)
    };
    HWND RowCtrl(UINT id) const;                    // a control of the page by ID (NULL if there is none)
    HWND RowCtrlByText(LPCTSTR text_key) const;     // a control whose text is the translation of text_key
    HWND CreateRowLabel(LPCTSTR text_key, bool description = false);       // a new label (or description) on the page
    // Start a card: the group box whose caption is the translation of caption_key ("" = the group box without
    // caption), or a new one with that caption. new_caption_key: give the card a new caption.
    void AddCard(LPCTSTR caption_key, bool advanced = false, LPCTSTR new_caption_key = nullptr);
    // Add a row to the last card. desc_key: TXT_ key of its description (a label is created for it)
    SettingRow& AddRow(HWND title, LPCTSTR desc_key = nullptr, std::initializer_list<HWND> right = {}, std::initializer_list<HWND> below = {});
    // Use an existing label of the template as the description of the last row
    void UseAsRowDescription(HWND hDesc);
    // Hide an edit box that only displays a value (e.g. the font name) and show its text as the description of the
    // last row instead; the description follows every change of the edit box's text. empty_key: text when it is empty.
    void MirrorEditAsRowDescription(HWND hEdit, LPCTSTR empty_key = nullptr);
    // The "Advanced options" card (call where it goes, before the advanced cards)
    void AddAdvancedToggle();
    // Set the text of a control from a TXT_ key
    void SetRowText(HWND hCtrl, LPCTSTR text_key);
    // Place every row for the current width (at scroll position 0); called by SetScrollbarInfo and on resizing
    void LayoutRows();
    // Lay the rows out again and update the scroll range, e.g. after a row's control was shown or hidden
    void RefreshRowLayout();

private:
    std::vector<SettingCard> m_row_cards;
    std::vector<HWND> m_row_desc;               // description labels (secondary text colour)
    HWND m_advanced_card{};                     // the group box of the "Advanced options" card
    HWND m_advanced_button{};
    bool m_advanced_expanded{ false };
    bool m_rows_ordered{ false };               // tab order and WS_GROUP set (first LayoutRows)
    int m_row_margin_left{ -1 };                // page margin and top of the first card, from the template
    int m_row_margin_top{ -1 };
    bool m_in_row_layout{ false };
    bool m_fluent_attached{ false };            // FluentControls attached (pages without setting rows)
    int m_smooth_target{ -1 };                  // smooth scrolling: target position, -1 = none
    static const UINT_PTR SMOOTH_SCROLL_TIMER = 0x5C51;
    void StopSmoothScroll();
    void NotifyScrolled();
    SCROLLINFO m_vscroll{ sizeof(SCROLLINFO), SIF_ALL, 0, 0, 0, 0, 0 };
    std::vector<HWND> m_switches;               // check boxes drawn as switches
    std::vector<HWND> m_mirror_edits;           // edit boxes shown as a row description (MirrorEditAsRowDescription)
    int m_switch_width{};
    int m_switch_width_dpi{};
    std::map<HWND, CString> m_mirror_empty_text;
    void ConvertTitleChecksToSwitches();
    void PaintSwitch(HWND hWnd, HDC hdc);
    static LRESULT CALLBACK SwitchSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    static LRESULT CALLBACK MirrorEditSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    void OrderRowControls();
    void ShowAdvancedControls();
    afx_msg void OnAdvancedToggle();

public:
    DECLARE_MESSAGE_MAP()
    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnDestroy();
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
};

