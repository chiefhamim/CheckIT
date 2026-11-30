#pragma once
#include "CommonData.h"
#include "PluginInterface.h"

class IDrawBuffer
{
public:
    virtual ~IDrawBuffer() = default;
};

class IDrawCommon : public IPluginDrawer
{
public:

    virtual void SetBackColor(COLORREF back_color, BYTE alpha = 255) = 0;
    // 设置绘制文本的字体
    virtual void SetFont(CFont* pfont) = 0;
    // 在指定的矩形区域内绘制文本
    virtual void DrawWindowText(CRect rect, LPCTSTR lpszString, COLORREF color, Alignment align = Alignment::LEFT, bool draw_back_ground = false, bool multi_line = false, BYTE alpha = 255) = 0;
    // 设置绘图剪辑区域
    virtual void SetDrawRect(CRect rect) = 0;
    // 用纯色填充矩形
    virtual void FillRect(CRect rect, COLORREF color, BYTE alpha = 255) = 0;
    // 绘制矩形边框。如果dot_line为true，则为虚线。radius大于0时为圆角矩形
    virtual void DrawRectOutLine(CRect rect, COLORREF color, int width = 1, bool dot_line = false, BYTE alpha = 255, int radius = 0) = 0;
    // 使用当前画笔画线
    virtual void DrawLine(CPoint start_point, CPoint end_point, COLORREF color, BYTE alpha = 255) = 0;
    // 使用当前画笔画线，以start_point为起点，向上画长度为height的线段
    virtual void DrawLine(CPoint start_point, int height, COLORREF color, BYTE alpha = 255);
    virtual void SetTextColor(const COLORREF color, BYTE alpha = 255) = 0;
    // 绘制一个位图
    virtual void DrawBitmap(HBITMAP hbitmap, CPoint start_point, CSize size, StretchMode stretch_mode = StretchMode::STRETCH, BYTE alpha = 255) = 0;
    virtual void DrawIcon(HICON hIcon, CPoint start_point, CSize size) = 0;
    virtual ~IDrawCommon() = default;

    //获取绘图上下文句柄。
    virtual CDC* GetDC() = 0;
    //获取文本宽度
    virtual int GetTextWidth(LPCTSTR lpszString) { return 0; }

    // 通过 IPluginDrawer 继承
    virtual int GetAPIVersion() override;
    virtual void DrawWindowText(int x, int y, int w, int h, const wchar_t* lpszString, unsigned long color, Alignment align, bool multi_line, unsigned char alpha) override;
    virtual void SetDrawRect(int x, int y, int w, int h) override;
    virtual void FillRect(int x, int y, int w, int h, unsigned long color, unsigned char alpha) override;
    virtual void DrawRectOutLine(int x, int y, int w, int h, unsigned long color, int width, bool dot_line, unsigned char alpha, int radius) override;
    virtual void DrawBitmap(void* hbitmap, int x, int y, int w, int h, StretchMode stretch_mode, unsigned char alpha) override;
    virtual void DrawIcon(void* hIcon, int x, int y, int w, int h) override;
    virtual void DrawLine(int x1, int y1, int x2, int y2, unsigned long color, int width = 1, bool dot_line = false, unsigned char alpha = 255) override;
    virtual void* GetHDC() override;

    /////////////////////////////////////////////////////////////////////////
    // Extended primitives used by the taskbar window ("Vivid" design).
    // They are not part of IPluginDrawer, so the plugin ABI is unchanged. Renderers that do not
    // override them fall back to the basic primitives above.

    struct TextOptions
    {
        bool semibold{};            // draw the text with a semibold (600) weight
        bool tabular_figures{};     // use tabular (fixed-width) digits so changing values do not jitter
    };
    // Draw single-line text with extra typographic options
    virtual void DrawWindowTextEx(CRect rect, LPCTSTR lpszString, COLORREF color, Alignment align, TextOptions options, BYTE alpha = 255)
    {
        DrawWindowText(rect, lpszString, color, align, false, false, alpha);
    }
    // Fill a rounded rectangle (radius in pixels)
    virtual void FillRoundRect(CRect rect, int radius, COLORREF color, BYTE alpha = 255)
    {
        FillRect(rect, color, alpha);
    }
    // Fill a rounded rectangle with one colour whose alpha goes from alpha_left to alpha_right (left to right)
    virtual void FillRoundRectGradient(CRect rect, int radius, COLORREF color, BYTE alpha_left, BYTE alpha_right)
    {
        FillRect(rect, color, alpha_right);
    }
    // Draw a smoothed area chart inside rect. values are 0..1 (1 = top of rect), oldest first, spread evenly
    // from rect.left to rect.right. The area is filled with a vertical gradient from fill_alpha_top (top of rect)
    // to transparent (bottom), then the curve is stroked with round caps at stroke_alpha (0 = no stroke).
    virtual void DrawAreaSeries(CRect rect, const float* values, int count, COLORREF color, BYTE fill_alpha_top, float stroke_width, BYTE stroke_alpha = 255)
    {
        // Fallback: a plain polyline
        for (int i = 1; i < count; i++)
        {
            CPoint p0{ rect.left + (rect.Width() - 1) * (i - 1) / (count - 1), rect.bottom - 1 - static_cast<int>(values[i - 1] * (rect.Height() - 1)) };
            CPoint p1{ rect.left + (rect.Width() - 1) * i / (count - 1), rect.bottom - 1 - static_cast<int>(values[i] * (rect.Height() - 1)) };
            DrawLine(p0, p1, color, stroke_alpha);
        }
    }
};

namespace DrawCommonHelper
{
    /**
     * @brief 渲染器类型的枚举，新增渲染器类型时应当添加枚举到其中
     *
     */
    enum class RenderType
    {
        // 使用GDI
        DEFAULT,
        // 如果支持，使用D2D1
        D2D1,
        // 如果系统大于win8.1，则在使用D2D1时利用DirectComposition呈现结果
        D2D1_WITH_DCOMPOSITION
    };

    constexpr BYTE GDI_NO_MODIFIED_FLAG = 0x01;
    constexpr BYTE OPAQUE_ALPHA_VALUE = 0xFF;
    constexpr BYTE TRANSPARENT_ALPHA_VALUE = 0x00;
    constexpr BYTE AVAILABLE_MINIMUM_ALPHA = 0x02;
    constexpr BYTE GDI_MODIFIED_FLAG = 0x00;

    struct SeriesPoint
    {
        float x;
        float y;
    };

    // Turn evenly spaced samples (0..1, oldest first) into a Catmull-Rom spline expressed as cubic bezier
    // segments: out = { p0, (c1, c2, p1), (c1, c2, p2), ... }, i.e. 1 + 3 * (count - 1) points.
    // Control points are clamped to rect so the curve never overshoots the top or the baseline.
    inline void BuildSmoothSeries(const CRect& rect, const float* values, int count, std::vector<SeriesPoint>& out)
    {
        out.clear();
        if (values == nullptr || count < 2)
            return;
        const float left = static_cast<float>(rect.left);
        const float top = static_cast<float>(rect.top);
        const float bottom = static_cast<float>(rect.bottom);
        const float step = static_cast<float>(rect.Width()) / static_cast<float>(count - 1);
        const float height = bottom - top;
        auto point = [&](int i) -> SeriesPoint
        {
            if (i < 0) i = 0;
            if (i >= count) i = count - 1;
            float v = values[i];
            if (v < 0.f) v = 0.f;
            if (v > 1.f) v = 1.f;
            return { left + step * i, bottom - v * height };
        };
        auto clamp_y = [&](float y) { return (y < top ? top : (y > bottom ? bottom : y)); };
        out.reserve(1 + 3 * (count - 1));
        out.push_back(point(0));
        for (int i = 0; i < count - 1; i++)
        {
            SeriesPoint p_prev = point(i - 1), p0 = point(i), p1 = point(i + 1), p_next = point(i + 2);
            SeriesPoint c1{ p0.x + (p1.x - p_prev.x) / 6.f, clamp_y(p0.y + (p1.y - p_prev.y) / 6.f) };
            SeriesPoint c2{ p1.x - (p_next.x - p0.x) / 6.f, clamp_y(p1.y - (p_next.y - p0.y) / 6.f) };
            out.push_back(c1);
            out.push_back(c2);
            out.push_back(p1);
        }
    }
}
