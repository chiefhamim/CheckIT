#pragma once


// CTabCtrlEx

class CTabCtrlEx : public CTabCtrl
{
	DECLARE_DYNAMIC(CTabCtrlEx)

public:
	CTabCtrlEx();
	virtual ~CTabCtrlEx();

	void AddWindow(CWnd* pWnd, LPCTSTR lable_text);		//向当前tab控件添加一个子窗口
	void SetCurTab(int index);
    CWnd* GetCurrentTab();
    void AdjustTabWindowSize();

    // Keyboard navigation for a tab control whose pages are child dialogs of the tab control
    // (works for any SysTabControl32, not only CTabCtrlEx):
    // - Tab / Shift+Tab move between the tab strip, the controls of the visible page and the
    //   controls of the dialog that owns the tab control;
    // - Ctrl+Tab / Ctrl+Shift+Tab and Ctrl+PgDn / Ctrl+PgUp select the next / previous page.
    // Call it from PreTranslateMessage of the pages and of the owner dialog.
    // Returns true if the message was handled.
    static bool HandleTabNavigation(HWND hTab, const MSG* pMsg);

    // Dark mode: paint the tab strip and the page frame in the dark palette while CDarkModeHelper::IsDarkMode()
    // is true (the themed tab control has no dark style). Works for any SysTabControl32; light mode and high
    // contrast keep the native painting. Calling it again has no effect.
    static void EnableDarkModePaint(HWND hTab);

protected:
    void CalSubWindowSize();

	DECLARE_MESSAGE_MAP()

protected:
	vector<CWnd*> m_tab_list;		//保存tab控件每个子窗口的指针
public:
	afx_msg void OnTcnSelchange(NMHDR *pNMHDR, LRESULT *pResult);
	virtual void PreSubclassWindow();

	CRect m_tab_rect;
    afx_msg void OnSize(UINT nType, int cx, int cy);
};


