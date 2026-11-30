#pragma once
#include "IDrawCommon.h"
#include <gdiplus.h>
#include <vector>

//使用GDI+的绘图类
class CDrawCommonEx : public IDrawCommon
{
public:
    CDrawCommonEx(CDC* pDC);
    CDrawCommonEx();
    ~CDrawCommonEx();

    void Create(CDC* pDC);
    void SetFont(CFont* pFont);
    Gdiplus::Graphics* GetGraphics() { return m_pGraphics; }

    //绘制一个GDI+图像
    void DrawImage(Gdiplus::Image* pImage, CPoint start_point, CSize size, StretchMode stretch_mode);

    // 通过 IDrawCommon 继承
    void SetBackColor(COLORREF back_color, BYTE alpha) override;
    void DrawWindowText(CRect rect, LPCTSTR lpszString, COLORREF color, Alignment align, bool draw_back_ground, bool multi_line, BYTE alpha) override;
    void SetDrawRect(CRect rect) override;
    void FillRect(CRect rect, COLORREF color, BYTE alpha) override;
    void DrawRectOutLine(CRect rect, COLORREF color, int width, bool dot_line, BYTE alpha, int radius = 0) override;
    void DrawLine(CPoint start_point, CPoint end_point, COLORREF color, BYTE alpha) override;
    void SetTextColor(const COLORREF color, BYTE alpha) override;
    void DrawBitmap(HBITMAP hbitmap, CPoint start_point, CSize size, StretchMode stretch_mode, BYTE alpha) override;
    void DrawIcon(HICON hIcon, CPoint start_point, CSize size) override;
    virtual CDC* GetDC() override;
    virtual int GetTextWidth(LPCTSTR lpszString) override;
    virtual void GetTextExtent(const wchar_t* lpszString, int& w, int& h) override;

private:
    CDC* m_pDC{};
    Gdiplus::Graphics* m_pGraphics{};
    Gdiplus::Color m_text_color{};
    Gdiplus::Color m_back_color{};
};

class CGdiPlusHelper
{
public:
    static Gdiplus::Color COLORREFToGdiplusColor(COLORREF color, BYTE alpha = 255);
    static COLORREF GdiplusColorToCOLORREF(Gdiplus::Color color);
    static CRect GdiplusRectToCRect(Gdiplus::RectF rect);
    static Gdiplus::RectF CRectToGdiplusRect(CRect rect);

    //Procedural drawing helpers used by skins that are drawn without a background bitmap (see SkinFile.cpp).
    //All sizes are in device pixels. Callers set SmoothingModeAntiAlias on the Graphics.

    //Adds a rounded rectangle to a path; the radius is clamped to half of the width/height
    static void AddRoundRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius);

    //Draws a rounded card: an optional soft shadow outside rect, the background fill and a 1-stop (solid) or
    //multi-stop (linear gradient at border_angle degrees) border
    static void DrawCard(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, float radius, Gdiplus::Color background,
        const std::vector<Gdiplus::Color>& border_colors, float border_width, float border_angle, float shadow_size, BYTE shadow_alpha);

    //Draws a ring gauge inside rect (a square): a full track at track_alpha and a round-capped arc for fraction (0~1)
    //that starts at 12 o'clock and runs clockwise
    static void DrawRingGauge(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, float thickness, Gdiplus::Color color, BYTE track_alpha, float fraction);

    //Draws one smoothed series (cardinal spline, tension 0.5 = Catmull-Rom) across rect: a filled area with a vertical
    //gradient from fill_alpha at the top to transparent at the bottom, and a round-capped stroke.
    //values are 0~1 (bottom~top), evenly spaced from rect's left edge to its right edge.
    static void DrawSparkline(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, const std::vector<float>& values, Gdiplus::Color color, BYTE fill_alpha, float stroke_width);
};
