#include "stdafx.h"
#include "DrawCommon.h"
#include "DrawCommonHelper.h"

CDrawCommon::CDrawCommon()
{
}

CDrawCommon::~CDrawCommon()
{
}

void CDrawCommon::Create(CDC* pDC, CWnd* pMainWnd)
{
    m_pDC = pDC;
    m_pMainWnd = pMainWnd;
    if (pMainWnd != nullptr)
        m_pfont = m_pMainWnd->GetFont();
    m_gdi_plus_drawer.Create(pDC);
}

void CDrawCommon::SetFont(CFont* pfont)
{
    m_pfont = pfont;
    m_pDC->SelectObject(m_pfont);
}

void CDrawCommon::SetDC(CDC* pDC)
{
    m_pDC = pDC;
    m_gdi_plus_drawer.Create(pDC);
}

void CDrawCommon::DrawWindowText(CRect rect, LPCTSTR lpszString, COLORREF color, Alignment align, bool draw_back_ground, bool multi_line, BYTE alpha)
{
    m_pDC->SetTextColor(color);
    if (!draw_back_ground)
        m_pDC->SetBkMode(TRANSPARENT);
    m_pDC->SelectObject(m_pfont);
    CSize text_size = m_pDC->GetTextExtent(lpszString);

    auto format = DrawCommonHelper::ProccessTextFormat(rect, text_size, align, multi_line);

    if (draw_back_ground)
        m_pDC->FillSolidRect(rect, m_back_color);
    m_pDC->DrawText(lpszString, rect, format);
}

void CDrawCommon::SetDrawRect(CRect rect)
{
    CRgn rgn;
    rgn.CreateRectRgnIndirect(rect);
    m_pDC->SelectClipRgn(&rgn);
}

void CDrawCommon::SetDrawRect(CDC* pDC, CRect rect)
{
    CRgn rgn;
    rgn.CreateRectRgnIndirect(rect);
    pDC->SelectClipRgn(&rgn);
}

void CDrawCommon::DrawBitmap(CBitmap& bitmap, CPoint start_point, CSize size, StretchMode stretch_mode)
{
    CDC memDC;

    //获取图像实际大小
    BITMAP bm;
    GetObject(bitmap, sizeof(BITMAP), &bm);

    memDC.CreateCompatibleDC(m_pDC);
    memDC.SelectObject(&bitmap);
    // 以下两行避免图片失真
    m_pDC->SetStretchBltMode(HALFTONE);
    m_pDC->SetBrushOrg(0, 0);

    DrawCommonHelper::ImageDrawAreaConvert(CSize(bm.bmWidth, bm.bmHeight), start_point, size, stretch_mode);

    m_pDC->StretchBlt(start_point.x, start_point.y, size.cx, size.cy, &memDC, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
    memDC.DeleteDC();
}

void CDrawCommon::DrawBitmap(UINT bitmap_id, CPoint start_point, CSize size, StretchMode stretch_mode)
{
    CBitmap bitmap;
    bitmap.LoadBitmap(bitmap_id);
    DrawBitmap(bitmap, start_point, size, stretch_mode);
}

void CDrawCommon::DrawBitmap(HBITMAP hbitmap, CPoint start_point, CSize size, StretchMode stretch_mode, BYTE)
{
    CBitmap bitmap;
    if (!bitmap.Attach(hbitmap))
        return;
    DrawBitmap(bitmap, start_point, size, stretch_mode);
    bitmap.Detach();
}

void CDrawCommon::DrawIcon(HICON hIcon, CPoint start_point, CSize size)
{
    if (m_pDC->GetSafeHdc() == NULL)
        return;
    if (size.cx == 0 || size.cy == 0)
        ::DrawIconEx(m_pDC->GetSafeHdc(), start_point.x, start_point.y, hIcon, 0, 0, 0, NULL, DI_NORMAL | DI_DEFAULTSIZE);
    else
        ::DrawIconEx(m_pDC->GetSafeHdc(), start_point.x, start_point.y, hIcon, size.cx, size.cy, 0, NULL, DI_NORMAL);
}

void CDrawCommon::BitmapStretch(CImage* pImage, CImage* ResultImage, CSize size)
{
    if (pImage->IsDIBSection())
    {
        // 取得 pImage 的 DC
        CDC* pImageDC1 = CDC::FromHandle(pImage->GetDC()); // Image 因為有自己的 DC, 所以必須使用 FromHandle 取得對應的 DC

        CBitmap* bitmap1 = pImageDC1->GetCurrentBitmap();
        BITMAP bmpInfo;
        bitmap1->GetBitmap(&bmpInfo);

        // 建立新的 CImage
        ResultImage->Create(size.cx, size.cy, bmpInfo.bmBitsPixel);
        CDC* ResultImageDC = CDC::FromHandle(ResultImage->GetDC());

        // 當 Destination 比較小的時候, 會根據 Destination DC 上的 Stretch Blt mode 決定是否要保留被刪除點的資訊
        ResultImageDC->SetStretchBltMode(HALFTONE);        // 使用最高品質的方式
        ::SetBrushOrgEx(ResultImageDC->m_hDC, 0, 0, NULL); // 調整 Brush 的起點

        // 把 pImage 畫到 ResultImage 上面
        StretchBlt(*ResultImageDC, 0, 0, size.cx, size.cy, *pImageDC1, 0, 0, pImage->GetWidth(), pImage->GetHeight(), SRCCOPY);
        // pImage->Draw(*ResultImageDC,0,0,StretchWidth,StretchHeight,0,0,pImage->GetWidth(),pImage->GetHeight());

        pImage->ReleaseDC();
        ResultImage->ReleaseDC();
    }
}

void CDrawCommon::FillRect(CRect rect, COLORREF color, BYTE alpha)
{
    m_pDC->FillSolidRect(rect, color);
}

void CDrawCommon::FillRectWithBackColor(CRect rect)
{
    m_pDC->FillSolidRect(rect, m_back_color);
}

void CDrawCommon::DrawRectOutLine(CRect rect, COLORREF color, int width, bool dot_line, BYTE alpha, int radius)
{
    if (radius > 0)
    {
        //半径大于0时绘制圆角矩形，使用GDI+绘制
        m_gdi_plus_drawer.DrawRectOutLine(rect, color, width, dot_line, alpha, radius);
    }
    else
    {
        CPen aPen, * pOldPen;
        aPen.CreatePen((dot_line ? PS_DOT : PS_SOLID), width, color);
        pOldPen = m_pDC->SelectObject(&aPen);
        CBrush* pOldBrush{ dynamic_cast<CBrush*>(m_pDC->SelectStockObject(NULL_BRUSH)) };

        rect.DeflateRect(width / 2, width / 2);
        m_pDC->Rectangle(rect);
        m_pDC->SelectObject(pOldPen);
        m_pDC->SelectObject(pOldBrush); // Restore the old brush
        aPen.DeleteObject();
    }
}

void CDrawCommon::GetRegionFromImage(CRgn& rgn, CBitmap& cBitmap, int threshold)
{
    CDC memDC;

    memDC.CreateCompatibleDC(NULL);
    CBitmap* pOldMemBmp = NULL;
    pOldMemBmp = memDC.SelectObject(&cBitmap);

    //创建总的窗体区域，初始region为0
    rgn.CreateRectRgn(0, 0, 0, 0);

    BITMAP bit;
    cBitmap.GetBitmap(&bit); //取得位图参数，这里要用到位图的长和宽
    int y;
    for (y = 0; y < bit.bmHeight; y++)
    {
        CRgn rgnTemp; //保存临时region
        int iX = 0;
        do
        {
            //跳过透明色找到下一个非透明色的点.
            while (iX < bit.bmWidth && GetColorBritness(memDC.GetPixel(iX, y)) <= threshold)
                iX++;
            int iLeftX = iX; //记住这个起始点

            //寻找下个透明色的点
            while (iX < bit.bmWidth && GetColorBritness(memDC.GetPixel(iX, y)) > threshold)
                ++iX;

            //创建一个包含起点与重点间高为1像素的临时“region”
            rgnTemp.CreateRectRgn(iLeftX, y, iX, y + 1);
            rgn.CombineRgn(&rgn, &rgnTemp, RGN_OR);

            //删除临时"region",否则下次创建时和出错
            rgnTemp.DeleteObject();
        } while (iX < bit.bmWidth);
    }
    memDC.DeleteDC();
}

int CDrawCommon::GetColorBritness(COLORREF color)
{
    return (GetRValue(color) + GetGValue(color) + GetBValue(color)) / 3;
}

void CDrawCommon::DrawLine(CPoint start_point, CPoint end_point, COLORREF color, BYTE alpha)
{
    CPen aPen, *pOldPen;
    aPen.CreatePen(PS_SOLID, 1, color);
    pOldPen = m_pDC->SelectObject(&aPen);
    CBrush* pOldBrush{dynamic_cast<CBrush*>(m_pDC->SelectStockObject(NULL_BRUSH))};

    m_pDC->MoveTo(start_point);
    m_pDC->LineTo(end_point);
    m_pDC->SelectObject(pOldPen);
    m_pDC->SelectObject(pOldBrush); // Restore the old brush
    aPen.DeleteObject();
}

int CDrawCommon::GetTextWidth(LPCTSTR lpszString)
{
    return m_pDC->GetTextExtent(lpszString).cx;
}

void CDrawCommon::GetTextExtent(const wchar_t* lpszString, int& w, int& h)
{
    CSize size = m_pDC->GetTextExtent(lpszString);
    w = size.cx;
    h = size.cy;
}

/////////////////////////////////////////////////////////////////////////////
// Extended primitives (GDI+)

// Rounded rectangle path; the radius is limited to half of the smaller side (a capsule at most)
static void AddRoundRectToPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius)
{
    radius = min(radius, min(rect.Width, rect.Height) / 2.f);
    if (radius < 0.5f)
    {
        path.AddRectangle(rect);
        return;
    }
    const float d = radius * 2.f;
    path.AddArc(rect.X, rect.Y, d, d, 180.f, 90.f);
    path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.f, 90.f);
    path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0.f, 90.f);
    path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90.f, 90.f);
    path.CloseFigure();
}

void CDrawCommon::FillRoundRect(CRect rect, int radius, COLORREF color, BYTE alpha)
{
    Gdiplus::Graphics* graphics = m_gdi_plus_drawer.GetGraphics();
    if (graphics == nullptr || rect.IsRectEmpty())
        return;
    auto state = graphics->Save();
    graphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    Gdiplus::GraphicsPath path;
    AddRoundRectToPath(path, CGdiPlusHelper::CRectToGdiplusRect(rect), static_cast<float>(radius));
    Gdiplus::SolidBrush brush(CGdiPlusHelper::COLORREFToGdiplusColor(color, alpha));
    graphics->FillPath(&brush, &path);
    graphics->Restore(state);
    graphics->Flush();
}

void CDrawCommon::FillRoundRectGradient(CRect rect, int radius, COLORREF color, BYTE alpha_left, BYTE alpha_right)
{
    Gdiplus::Graphics* graphics = m_gdi_plus_drawer.GetGraphics();
    if (graphics == nullptr || rect.IsRectEmpty())
        return;
    auto state = graphics->Save();
    graphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    Gdiplus::RectF rect_f = CGdiPlusHelper::CRectToGdiplusRect(rect);
    Gdiplus::GraphicsPath path;
    AddRoundRectToPath(path, rect_f, static_cast<float>(radius));
    // Widen the gradient rectangle a little so its edges do not wrap around
    Gdiplus::RectF gradient_rect{ rect_f.X - 1.f, rect_f.Y, rect_f.Width + 2.f, rect_f.Height };
    Gdiplus::LinearGradientBrush brush(gradient_rect,
        CGdiPlusHelper::COLORREFToGdiplusColor(color, alpha_left),
        CGdiPlusHelper::COLORREFToGdiplusColor(color, alpha_right),
        Gdiplus::LinearGradientModeHorizontal);
    brush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    graphics->FillPath(&brush, &path);
    graphics->Restore(state);
    graphics->Flush();
}

void CDrawCommon::DrawAreaSeries(CRect rect, const float* values, int count, COLORREF color, BYTE fill_alpha_top, float stroke_width, BYTE stroke_alpha)
{
    Gdiplus::Graphics* graphics = m_gdi_plus_drawer.GetGraphics();
    if (graphics == nullptr || rect.IsRectEmpty() || count < 2)
        return;
    // CDrawCommon lives for one frame only: keep the point buffers per thread so they are not reallocated every frame
    thread_local std::vector<DrawCommonHelper::SeriesPoint> curve;
    thread_local std::vector<Gdiplus::PointF> points;
    DrawCommonHelper::BuildSmoothSeries(rect, values, count, curve);
    if (curve.size() < 4)
        return;
    points.clear();
    for (const auto& pt : curve)
        points.emplace_back(pt.x, pt.y);

    auto state = graphics->Save();
    graphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

    // Filled area with a vertical gradient
    if (fill_alpha_top > 0)
    {
        const float bottom = static_cast<float>(rect.bottom);
        Gdiplus::GraphicsPath area;
        area.AddLine(points.front().X, bottom, points.front().X, points.front().Y);
        area.AddBeziers(points.data(), static_cast<INT>(points.size()));
        area.AddLine(points.back().X, points.back().Y, points.back().X, bottom);
        area.CloseFigure();
        Gdiplus::RectF gradient_rect{ static_cast<float>(rect.left), static_cast<float>(rect.top) - 1.f, static_cast<float>(rect.Width()), static_cast<float>(rect.Height()) + 2.f };
        Gdiplus::LinearGradientBrush brush(gradient_rect,
            CGdiPlusHelper::COLORREFToGdiplusColor(color, fill_alpha_top),
            CGdiPlusHelper::COLORREFToGdiplusColor(color, 0),
            Gdiplus::LinearGradientModeVertical);
        brush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        graphics->FillPath(&brush, &area);
    }

    // Stroke
    if (stroke_alpha > 0)
    {
        Gdiplus::Pen pen(CGdiPlusHelper::COLORREFToGdiplusColor(color, stroke_alpha), max(stroke_width, 1.f));
        pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        graphics->DrawBeziers(&pen, points.data(), static_cast<INT>(points.size()));
    }

    graphics->Restore(state);
    graphics->Flush();
}
