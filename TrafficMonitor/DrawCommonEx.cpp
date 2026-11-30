#include "stdafx.h"
#include "DrawCommonEx.h"
#include "DrawCommonHelper.h"

CDrawCommonEx::CDrawCommonEx(CDC* pDC)
{
    Create(pDC);
}

CDrawCommonEx::CDrawCommonEx()
{
}


CDrawCommonEx::~CDrawCommonEx()
{
    SAFE_DELETE(m_pGraphics);
}

void CDrawCommonEx::Create(CDC* pDC)
{
    ASSERT(pDC != nullptr);
    m_pDC = pDC;
    SAFE_DELETE(m_pGraphics);
    m_pGraphics = new Gdiplus::Graphics(pDC->GetSafeHdc());
    //Grayscale anti-aliased text: ClearType has no meaning on a per-pixel-alpha (layered) surface and produces
    //wrong alpha and colour fringes there
    m_pGraphics->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
}

void CDrawCommonEx::SetFont(CFont * pFont)
{
    //将字体设置到CDC，绘图时从CDC创建GDI+字体
    m_pDC->SelectObject(pFont);
}

void CDrawCommonEx::DrawImage(Gdiplus::Image* pImage, CPoint start_point, CSize size, StretchMode stretch_mode)
{
    m_pGraphics->SetInterpolationMode(Gdiplus::InterpolationMode::InterpolationModeHighQuality);
    DrawCommonHelper::ImageDrawAreaConvert(CSize(pImage->GetWidth(), pImage->GetHeight()), start_point, size, stretch_mode);
    m_pGraphics->DrawImage(pImage, INT(start_point.x), INT(start_point.y), INT(size.cx), INT(size.cy));
}

void CDrawCommonEx::SetBackColor(COLORREF back_color, BYTE alpha)
{
    m_back_color = CGdiPlusHelper::COLORREFToGdiplusColor(back_color, alpha);
}

void CDrawCommonEx::DrawWindowText(CRect rect, LPCTSTR lpszString, COLORREF color, Alignment align, bool draw_back_ground, bool multi_line, BYTE alpha)
{
    //矩形区域
    Gdiplus::RectF rect_gdiplus = CGdiPlusHelper::CRectToGdiplusRect(rect);

    //绘制背景
    if (draw_back_ground)
    {
        Gdiplus::SolidBrush brush(m_back_color);
        m_pGraphics->FillRectangle(&brush, rect_gdiplus);
    }
    //设置字体
    Gdiplus::Font font(m_pDC->GetSafeHdc());
    //设置文本颜色
    Gdiplus::SolidBrush brush(CGdiPlusHelper::COLORREFToGdiplusColor(color, alpha));
    //设置对齐方式
    Gdiplus::StringFormat format;
    Gdiplus::StringAlignment alignment = Gdiplus::StringAlignmentNear;
    if (align == Alignment::CENTER)
        alignment = Gdiplus::StringAlignmentCenter;
    else if (align == Alignment::RIGHT)
        alignment = Gdiplus::StringAlignmentFar;
    format.SetAlignment(alignment);    //水平对齐方式
    format.SetLineAlignment(Gdiplus::StringAlignmentCenter);    //垂直对齐方式
    UINT flags = Gdiplus::StringFormatFlagsNoFitBlackBox;
    if (!multi_line)
        flags |= Gdiplus::StringFormatFlagsNoWrap;      //不自动换行
    format.SetTrimming(Gdiplus::StringTrimmingNone);    //禁止文本截断
    format.SetFormatFlags(flags);

    //绘制文本
    m_pGraphics->DrawString(lpszString, -1, &font, rect_gdiplus, &format, &brush);
}

void CDrawCommonEx::SetDrawRect(CRect rect)
{
    m_pGraphics->SetClip(CGdiPlusHelper::CRectToGdiplusRect(rect));
}

void CDrawCommonEx::FillRect(CRect rect, COLORREF color, BYTE alpha)
{
    Gdiplus::RectF rect_gdiplus = CGdiPlusHelper::CRectToGdiplusRect(rect);
    Gdiplus::SolidBrush brush(CGdiPlusHelper::COLORREFToGdiplusColor(color, alpha));
    m_pGraphics->FillRectangle(&brush, rect_gdiplus);
}

static void CreateRoundRectPath(Gdiplus::GraphicsPath* pPath, const Gdiplus::RectF& rect, float radius)
{
    // 限制半径不超过矩形尺寸的一半
    float half_w = rect.Width / 2.0f;
    float half_h = rect.Height / 2.0f;
    if (radius > half_w) radius = half_w;
    if (radius > half_h) radius = half_h;

    // 如果半径为零或负值，直接添加普通矩形
    if (radius < 0.1f)
    {
        pPath->AddRectangle(rect);
        return;
    }

    float x = rect.X;
    float y = rect.Y;
    float width = rect.Width;
    float height = rect.Height;
    
    pPath->AddArc(x, y, radius * 2, radius * 2, 180, 90); // 左上角
    pPath->AddArc(x + width - radius * 2, y, radius * 2, radius * 2, 270, 90); // 右上角
    pPath->AddArc(x + width - radius * 2, y + height - radius * 2, radius * 2, radius * 2, 0, 90); // 右下角
    pPath->AddArc(x, y + height - radius * 2, radius * 2, radius * 2, 90, 90); // 左下角
    pPath->CloseFigure();

}

void CDrawCommonEx::DrawRectOutLine(CRect rect, COLORREF color, int width, bool dot_line, BYTE alpha, int radius)
{
    // 转换为 GDI+ 矩形
    Gdiplus::RectF rect_gdiplus = CGdiPlusHelper::CRectToGdiplusRect(rect);

    // 创建画笔
    Gdiplus::Color gdi_color = CGdiPlusHelper::COLORREFToGdiplusColor(color, alpha);
    Gdiplus::Pen pen(gdi_color, (Gdiplus::REAL)width);

    // 设置虚线样式
    if (dot_line)
    {
        // 使用点划线
        pen.SetDashStyle(Gdiplus::DashStyleDash);
    }

    // 绘制
    auto gdiplus_states = m_pGraphics->Save();
    if (radius > 0)
    {
        // 使用路径绘制圆角矩形
        Gdiplus::GraphicsPath path;
        rect_gdiplus.Width -= width;
        rect_gdiplus.Height -= width;
        CreateRoundRectPath(&path, rect_gdiplus, (float)radius);
        m_pGraphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias); // 启用抗锯齿
        m_pGraphics->DrawPath(&pen, &path);
    }
    else
    {
        // 普通矩形
        m_pGraphics->DrawRectangle(&pen, rect_gdiplus);
    }
    m_pGraphics->Restore(gdiplus_states);
}

void CDrawCommonEx::DrawLine(CPoint start_point, CPoint end_point, COLORREF color, BYTE alpha)
{
    //使用GDI画线
    CPen aPen, * pOldPen;
    aPen.CreatePen(PS_SOLID, 1, color);
    pOldPen = m_pDC->SelectObject(&aPen);
    CBrush* pOldBrush{ dynamic_cast<CBrush*>(m_pDC->SelectStockObject(NULL_BRUSH)) };

    m_pDC->MoveTo(start_point);
    m_pDC->LineTo(end_point);
    m_pDC->SelectObject(pOldPen);
    m_pDC->SelectObject(pOldBrush);
    aPen.DeleteObject();
}

void CDrawCommonEx::SetTextColor(const COLORREF color, BYTE alpha)
{
    m_text_color = CGdiPlusHelper::COLORREFToGdiplusColor(color, alpha);
}

CDC* CDrawCommonEx::GetDC()
{
    return m_pDC;
}

int CDrawCommonEx::GetTextWidth(LPCTSTR lpszString)
{
    int w{}, h{};
    GetTextExtent(lpszString, w, h);
    return w;
}

void CDrawCommonEx::GetTextExtent(const wchar_t* lpszString, int& w, int& h)
{
    Gdiplus::Font font(m_pDC->GetSafeHdc());
    Gdiplus::RectF textSize;
    m_pGraphics->MeasureString(lpszString, -1, &font, Gdiplus::PointF(0, 0), &textSize);
    w = textSize.Width + 0.5;
    h = textSize.Height + 0.5;
}

void CDrawCommonEx::DrawBitmap(HBITMAP hbitmap, CPoint start_point, CSize size, StretchMode stretch_mode, BYTE alpha)
{
    Gdiplus::Bitmap bm(hbitmap, NULL);
    m_pGraphics->SetInterpolationMode(Gdiplus::InterpolationMode::InterpolationModeHighQuality);
    DrawCommonHelper::ImageDrawAreaConvert(CSize(bm.GetWidth(), bm.GetHeight()), start_point, size, stretch_mode);
    m_pGraphics->DrawImage(&bm, INT(start_point.x), INT(start_point.y), INT(size.cx), INT(size.cy));
}

void CDrawCommonEx::DrawIcon(HICON hIcon, CPoint start_point, CSize size)
{
    //直接使用GDI的方式绘制图标
    if (m_pDC->GetSafeHdc() == NULL)
        return;
    if (size.cx == 0 || size.cy == 0)
        ::DrawIconEx(m_pDC->GetSafeHdc(), start_point.x, start_point.y, hIcon, 0, 0, 0, NULL, DI_NORMAL | DI_DEFAULTSIZE);
    else
        ::DrawIconEx(m_pDC->GetSafeHdc(), start_point.x, start_point.y, hIcon, size.cx, size.cy, 0, NULL, DI_NORMAL);
}


/////////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////////
Gdiplus::Color CGdiPlusHelper::COLORREFToGdiplusColor(COLORREF color, BYTE alpha /*= 255*/)
{
    return Gdiplus::Color(alpha, GetRValue(color), GetGValue(color), GetBValue(color));
}

COLORREF CGdiPlusHelper::GdiplusColorToCOLORREF(Gdiplus::Color color)
{
    return RGB(color.GetR(), color.GetG(), color.GetB());
}

CRect CGdiPlusHelper::GdiplusRectToCRect(Gdiplus::RectF rect)
{
    return CRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(), rect.GetBottom());
}

Gdiplus::RectF CGdiPlusHelper::CRectToGdiplusRect(CRect rect)
{
    return Gdiplus::RectF(rect.left, rect.top, rect.Width(), rect.Height());
}

/////////////////////////////////////////////////////////////////////////////////////////////
// Procedural drawing helpers

void CGdiPlusHelper::AddRoundRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius)
{
    CreateRoundRectPath(&path, rect, radius);
}

void CGdiPlusHelper::DrawCard(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, float radius, Gdiplus::Color background,
    const std::vector<Gdiplus::Color>& border_colors, float border_width, float border_angle, float shadow_size, BYTE shadow_alpha)
{
    if (rect.Width <= 0 || rect.Height <= 0)
        return;

    Gdiplus::GraphicsPath card_path;
    CreateRoundRectPath(&card_path, rect, radius);

    //Soft shadow: concentric rounded rectangles outside the card, each adding a little alpha, so the shadow fades out
    //linearly towards the window edge. It is shifted down a bit (light from above) and never drawn under the card.
    if (shadow_size >= 1.0f && shadow_alpha > 0)
    {
        auto state = graphics.Save();
        graphics.SetClip(&card_path, Gdiplus::CombineModeExclude);
        const int layers = static_cast<int>(shadow_size + 0.5f);
        const BYTE layer_alpha = static_cast<BYTE>((std::max)(1, shadow_alpha / layers));
        Gdiplus::SolidBrush shadow_brush(Gdiplus::Color(layer_alpha, 0, 0, 0));
        const float offset_y = shadow_size / 3.0f;
        for (int i = layers; i >= 1; i--)
        {
            Gdiplus::RectF shadow_rect = rect;
            shadow_rect.Inflate(static_cast<float>(i), static_cast<float>(i));
            shadow_rect.Offset(0.0f, offset_y);
            Gdiplus::GraphicsPath shadow_path;
            CreateRoundRectPath(&shadow_path, shadow_rect, radius + i);
            graphics.FillPath(&shadow_brush, &shadow_path);
        }
        graphics.Restore(state);
    }

    //Background
    Gdiplus::SolidBrush background_brush(background);
    graphics.FillPath(&background_brush, &card_path);

    //Border (stroked inside the card so it is not clipped by the window edge)
    if (border_width > 0.0f && !border_colors.empty())
    {
        Gdiplus::RectF border_rect = rect;
        border_rect.Inflate(-border_width / 2.0f, -border_width / 2.0f);
        Gdiplus::GraphicsPath border_path;
        CreateRoundRectPath(&border_path, border_rect, (std::max)(0.0f, radius - border_width / 2.0f));
        if (border_colors.size() == 1)
        {
            Gdiplus::Pen pen(border_colors.front(), border_width);
            graphics.DrawPath(&pen, &border_path);
        }
        else
        {
            Gdiplus::RectF brush_rect = rect;
            brush_rect.Inflate(1.0f, 1.0f);     //keep the end colours inside the brush (no wrap-around at the corners)
            Gdiplus::LinearGradientBrush brush(brush_rect, border_colors.front(), border_colors.back(), border_angle, TRUE);
            std::vector<Gdiplus::REAL> positions(border_colors.size());
            for (size_t i = 0; i < positions.size(); i++)
                positions[i] = static_cast<Gdiplus::REAL>(i) / static_cast<Gdiplus::REAL>(positions.size() - 1);
            brush.SetInterpolationColors(border_colors.data(), positions.data(), static_cast<INT>(border_colors.size()));
            Gdiplus::Pen pen(&brush, border_width);
            graphics.DrawPath(&pen, &border_path);
        }
    }
}

void CGdiPlusHelper::DrawRingGauge(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, float thickness, Gdiplus::Color color, BYTE track_alpha, float fraction)
{
    if (rect.Width <= thickness || rect.Height <= thickness || thickness <= 0.0f)
        return;
    //The stroke is centred on the path, so the ring is inset by half the thickness to stay inside rect
    Gdiplus::RectF ring_rect = rect;
    ring_rect.Inflate(-thickness / 2.0f, -thickness / 2.0f);

    //Track
    Gdiplus::Pen track_pen(Gdiplus::Color(static_cast<BYTE>(track_alpha * color.GetA() / 255), color.GetR(), color.GetG(), color.GetB()), thickness);
    graphics.DrawEllipse(&track_pen, ring_rect);

    //Value arc
    if (fraction > 1.0f)
        fraction = 1.0f;
    if (fraction > 0.0f)
    {
        Gdiplus::Pen pen(color, thickness);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        float sweep = 360.0f * fraction;
        if (sweep < 1.0f)
            sweep = 1.0f;       //a non-zero value always shows as a dot
        graphics.DrawArc(&pen, ring_rect, -90.0f, sweep);
    }
}

void CGdiPlusHelper::DrawSparkline(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, const std::vector<float>& values, Gdiplus::Color color, BYTE fill_alpha, float stroke_width)
{
    const size_t count = values.size();
    if (count < 2 || rect.Width <= 0 || rect.Height <= 0)
        return;

    //Keep the whole stroke inside rect
    const float top = rect.Y + stroke_width / 2.0f;
    const float bottom = rect.GetBottom() - stroke_width / 2.0f;
    const float step = rect.Width / static_cast<float>(count - 1);
    std::vector<Gdiplus::PointF> points(count);
    for (size_t i = 0; i < count; i++)
    {
        float value = values[i];
        if (value < 0.0f)
            value = 0.0f;
        else if (value > 1.0f)
            value = 1.0f;
        points[i].X = rect.X + step * static_cast<float>(i);
        points[i].Y = bottom - value * (bottom - top);
    }

    //The spline can overshoot slightly between samples; keep it inside the strip
    auto state = graphics.Save();
    Gdiplus::RectF clip_rect = rect;
    clip_rect.Inflate(stroke_width, 0.0f);
    graphics.SetClip(clip_rect, Gdiplus::CombineModeIntersect);

    //Filled area with a vertical gradient
    if (fill_alpha > 0)
    {
        Gdiplus::GraphicsPath area;
        area.AddCurve(points.data(), static_cast<INT>(count), 0.5f);
        area.AddLine(points.back(), Gdiplus::PointF(points.back().X, rect.GetBottom()));
        area.AddLine(Gdiplus::PointF(points.back().X, rect.GetBottom()), Gdiplus::PointF(points.front().X, rect.GetBottom()));
        area.CloseFigure();
        //Brush end points are just outside the strip, so the tiling of the gradient never shows
        Gdiplus::LinearGradientBrush brush(Gdiplus::PointF(rect.X, rect.Y - 1.0f), Gdiplus::PointF(rect.X, rect.GetBottom() + 1.0f),
            Gdiplus::Color(static_cast<BYTE>(fill_alpha * color.GetA() / 255), color.GetR(), color.GetG(), color.GetB()),
            Gdiplus::Color(0, color.GetR(), color.GetG(), color.GetB()));
        graphics.FillPath(&brush, &area);
    }

    //Stroke
    if (stroke_width > 0.0f)
    {
        Gdiplus::Pen pen(color, stroke_width);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        graphics.DrawCurve(&pen, points.data(), static_cast<INT>(count), 0.5f);
    }
    graphics.Restore(state);
}
