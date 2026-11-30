#pragma once
#include "afxwin.h"

struct Win11DialogTheme
{
    bool dark{};
    bool high_contrast{};
    COLORREF window_bg{};
    COLORREF footer_bg{};
    COLORREF card_bg{};
    COLORREF card_border{};
    COLORREF divider{};
    COLORREF text_primary{};
    COLORREF text_secondary{};
    COLORREF section_header{};
    COLORREF accent{};
    COLORREF link{};
    COLORREF row_hover{};
    COLORREF row_selected{};
    COLORREF focus_ring{};
    COLORREF badge_bg{};
    COLORREF btn_bg{};
    COLORREF btn_hover{};
    COLORREF btn_pressed{};
    COLORREF btn_border{};
    COLORREF btn_text{};
    COLORREF primary_bg{};
    COLORREF primary_hover{};
    COLORREF primary_pressed{};
    COLORREF primary_text{};
    COLORREF status_up_bg{};
    COLORREF status_up_fg{};
    COLORREF status_down_bg{};
    COLORREF status_down_fg{};

    static Win11DialogTheme Resolve(bool dark, bool high_contrast);
};

namespace Win11DialogDraw
{
    void CreateUiFont(CFont& out_font, int point_tenths, int weight, int dpi, bool display_face = false);
    void CreateFluentIconFont(CFont& out_font, int pixel_height);
    void DrawRoundRect(HDC hdc, const CRect& rc, int radius, COLORREF fill_color, BYTE fill_alpha = 255,
        COLORREF border_color = 0, BYTE border_alpha = 0, float border_width = 1.0f);
    int MeasureWrappedHeight(CDC& dc, const CString& text, int width, UINT extra_flags = 0);
}

class CWin11PillButton : public CButton
{
    DECLARE_DYNAMIC(CWin11PillButton)

public:
    CWin11PillButton();
    virtual ~CWin11PillButton();

    void SetPrimary(bool primary) { m_primary = primary; if (GetSafeHwnd()) Invalidate(FALSE); }
    void SetSurfaceColor(COLORREF surface) { m_surface_color = surface; m_has_surface = true; if (GetSafeHwnd()) Invalidate(FALSE); }
    void SetIconGlyph(wchar_t glyph) { m_glyph = glyph; if (GetSafeHwnd()) Invalidate(FALSE); }
    void SetRenderDpi(int dpi);
    void SetThemeState(bool dark, bool high_contrast);
    void PaintToDC(HDC hdc, const CRect& rc_client);

protected:
    bool m_primary{ false };
    bool m_dark{ false };
    bool m_high_contrast{ false };
    bool m_hot{ false };
    bool m_tracking{ false };
    bool m_has_surface{ false };
    COLORREF m_surface_color{};
    wchar_t m_glyph{ 0 };
    int m_dpi{ 96 };
    CFont m_icon_font;

    void EnsureIconFont();

    DECLARE_MESSAGE_MAP()
    afx_msg void OnNMCustomdraw(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg LRESULT OnPrintClient(WPARAM wParam, LPARAM lParam);
};
