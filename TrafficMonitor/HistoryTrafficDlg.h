#pragma once
#include "Common.h"
#include "BaseDialog.h"
#include <memory>
#include <string>

// CHistoryTrafficDlg: Windows 11 "Network usage" window (Chart, Table and Calendar heat-map views)
class CHistoryTrafficDlg : public CBaseDialog
{
    DECLARE_DYNAMIC(CHistoryTrafficDlg)

public:
    CHistoryTrafficDlg(deque<HistoryTraffic>& history_traffics, CWnd* pParent = NULL);
    virtual ~CHistoryTrafficDlg();

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_HISTORY_TRAFFIC_DIALOG };
#endif

    // Visual verification harness (--render-history <outdir>): renders deterministic fake history
    // (400 days; never reads or writes user files) to PNGs at 96 & 144 DPI, dark & light themes.
    static int RunRenderHistory(const std::wstring& out_dir);

protected:
    deque<HistoryTraffic>& m_history_traffics;
    struct Impl;
    std::unique_ptr<Impl> m_impl;

protected:
    virtual void DoDataExchange(CDataExchange* pDX) override;
    virtual CString GetDialogName() const override;
    virtual void OnApplyTheme() override;

    DECLARE_MESSAGE_MAP()
public:
    virtual BOOL OnInitDialog() override;
    virtual BOOL PreTranslateMessage(MSG* pMsg) override;
    afx_msg void OnDestroy();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnRButtonUp(UINT nFlags, CPoint point);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    afx_msg void OnSetFocus(CWnd* pOldWnd);
    afx_msg void OnKillFocus(CWnd* pNewWnd);
    afx_msg void OnCaptureChanged(CWnd* pWnd);
    afx_msg LRESULT OnDpiChanged(WPARAM wParam, LPARAM lParam);
    afx_msg void OnHistCopyRow();
    afx_msg void OnHistCopyAll();
    afx_msg void OnHistExportCsv();
    afx_msg void OnHistScaleLinear();
    afx_msg void OnHistScaleLog();
    afx_msg void OnHistWeekLocale();
    afx_msg void OnHistWeekSunday();
    afx_msg void OnHistWeekMonday();
    afx_msg void OnHistJumpToday();
};
