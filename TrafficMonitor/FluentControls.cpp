// FluentControls.cpp: see FluentControls.h
#include "stdafx.h"
#include "FluentControls.h"
#include "BaseDialog.h"
#include "DarkModeHelper.h"
#include "IconFont.h"
#include "TrafficMonitor.h"
#include <dwmapi.h>
#include <uxtheme.h>
#include <windowsx.h>
#include <commctrl.h>
#include <chrono>
#include <cmath>
#include <unordered_map>

namespace
{
    enum class Kind { Push, Check, Radio, Combo, ComboList, Edit, Spin };

    const UINT_PTR CONTROL_SUBCLASS_ID{ 0x464C4354 };
    const UINT_PTR ANIM_SUBCLASS_ID{ 0x464C414E };
    const UINT_PTR ANIM_TIMER_ID{ 0x464C };
    const wchar_t* const PRIMARY_PROP = L"CheckIT.FluentPrimary";
    const wchar_t* const OWNER_PROP = L"CheckIT.FluentOwner";       // on a drop-down list: its combo box
    const wchar_t* const COMMITTED_PROP = L"CheckIT.FluentCommitted";  // on a drop-down list: selection when it opened (+1)
    const wchar_t* const SPIN_HOT_PROP = L"CheckIT.FluentSpinHot";  // 1 = upper half, 2 = lower half

    std::unordered_map<HWND, Kind> g_controls;

    struct AnimState
    {
        float value[Fluent::CHANNEL_COUNT]{};
        float from[Fluent::CHANNEL_COUNT]{};
        float to[Fluent::CHANNEL_COUNT]{};
        double start[Fluent::CHANNEL_COUNT]{};
        int duration[Fluent::CHANNEL_COUNT]{};
        bool set[Fluent::CHANNEL_COUNT]{};
        bool running{};
    };
    std::unordered_map<HWND, AnimState> g_anim;

    double NowMs()
    {
        using namespace std::chrono;
        return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
    }

    int Dpi(int value) { return theApp.DPI(value); }

    bool GetTheme(HWND hWnd, bool& dark, bool& high_contrast)
    {
        HWND hOwner = static_cast<HWND>(::GetProp(hWnd, OWNER_PROP));
        for (HWND h = ::GetParent(hOwner != NULL ? hOwner : hWnd); h != NULL; h = ::GetParent(h))
        {
            CBaseDialog* pDlg = DYNAMIC_DOWNCAST(CBaseDialog, CWnd::FromHandlePermanent(h));
            if (pDlg != nullptr)
            {
                dark = pDlg->IsDarkTheme();
                high_contrast = pDlg->IsHighContrastTheme();
                return true;
            }
            if ((::GetWindowLong(h, GWL_STYLE) & WS_CHILD) == 0)
                break;
        }
        dark = CDarkModeHelper::IsDarkMode();
        high_contrast = CDarkModeHelper::IsHighContrast();
        return false;
    }

    bool FocusVisible(HWND hWnd)
    {
        return ::GetFocus() == hWnd && (::SendMessage(hWnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) == 0;
    }

    // The background the parent gives the control (the card colour on a card)
    void FillParentBackground(HWND hWnd, HDC hdc, const RECT& rc)
    {
        HWND hParent = ::GetParent(hWnd);
        HBRUSH hBrush = (hParent != NULL) ? reinterpret_cast<HBRUSH>(::SendMessage(hParent, WM_CTLCOLORBTN, reinterpret_cast<WPARAM>(hdc), reinterpret_cast<LPARAM>(hWnd))) : NULL;
        ::FillRect(hdc, &rc, hBrush != NULL ? hBrush : ::GetSysColorBrush(COLOR_BTNFACE));
    }

    // Double buffering for a paint: draw into Dc(), Finish() copies it to the target
    class BufferedPaint
    {
    public:
        BufferedPaint(HDC target, const RECT& rc) : m_target(target), m_rc(rc)
        {
            m_dc = ::CreateCompatibleDC(target);
            m_bitmap = ::CreateCompatibleBitmap(target, max(1, static_cast<int>(rc.right - rc.left)), max(1, static_cast<int>(rc.bottom - rc.top)));
            m_old = ::SelectObject(m_dc, m_bitmap);
            ::SetWindowOrgEx(m_dc, rc.left, rc.top, nullptr);
        }
        ~BufferedPaint()
        {
            ::SelectObject(m_dc, m_old);
            ::DeleteObject(m_bitmap);
            ::DeleteDC(m_dc);
        }
        HDC Dc() const { return m_dc; }
        void Finish()
        {
            ::BitBlt(m_target, m_rc.left, m_rc.top, m_rc.right - m_rc.left, m_rc.bottom - m_rc.top, m_dc, m_rc.left, m_rc.top, SRCCOPY);
        }
    private:
        HDC m_target{}, m_dc{};
        HBITMAP m_bitmap{};
        HGDIOBJ m_old{};
        RECT m_rc{};
    };

    void SetupGraphics(Gdiplus::Graphics& g)
    {
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    }

    void FillRound(Gdiplus::Graphics& g, const RECT& rc, float radius, COLORREF fill, COLORREF border, bool draw_border = true, float inset = 0.5f)
    {
        Gdiplus::GraphicsPath path;
        Fluent::AddRoundRect(path, rc.left + inset, rc.top + inset, rc.right - inset, rc.bottom - inset, radius);
        Gdiplus::SolidBrush brush(Fluent::ToGdiplus(fill));
        g.FillPath(&brush, &path);
        if (draw_border)
        {
            Gdiplus::Pen pen(Fluent::ToGdiplus(border), 1.f);
            g.DrawPath(&pen, &path);
        }
    }

    void DrawGlyph(HDC hdc, wchar_t glyph, const RECT& rc, int px, COLORREF color)
    {
        HFONT hFont = Fluent::GetIconFont(px);
        if (hFont == NULL)
            return;
        HGDIOBJ old = ::SelectObject(hdc, hFont);
        ::SetBkMode(hdc, TRANSPARENT);
        ::SetTextColor(hdc, color);
        RECT r = rc;
        ::DrawTextW(hdc, &glyph, 1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_NOCLIP);
        ::SelectObject(hdc, old);
    }

    CString WindowText(HWND hWnd)
    {
        CString text;
        const int len = ::GetWindowTextLength(hWnd);
        if (len > 0)
        {
            ::GetWindowText(hWnd, text.GetBuffer(len + 1), len + 1);
            text.ReleaseBuffer();
        }
        return text;
    }

    void RedrawNow(HWND hWnd, bool frame = false)
    {
        if (::IsWindow(hWnd) && ::IsWindowVisible(hWnd))
            ::RedrawWindow(hWnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | (frame ? RDW_FRAME : 0));
    }

    /////////////////////////////////////////////////////////////////////////
    // Animation

    LRESULT CALLBACK AnimSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR)
    {
        if (uMsg == WM_TIMER && wParam == ANIM_TIMER_ID)
        {
            auto iter = g_anim.find(hWnd);
            if (iter == g_anim.end())
            {
                ::KillTimer(hWnd, ANIM_TIMER_ID);
                return 0;
            }
            AnimState& a = iter->second;
            const double now = NowMs();
            bool running = false;
            for (int ch = 0; ch < Fluent::CHANNEL_COUNT; ch++)
            {
                if (a.value[ch] == a.to[ch])
                    continue;
                const double t = (a.duration[ch] <= 0) ? 1.0 : min(1.0, (now - a.start[ch]) / a.duration[ch]);
                const double e = 1.0 - std::pow(1.0 - t, 3.0);
                a.value[ch] = (t >= 1.0) ? a.to[ch] : static_cast<float>(a.from[ch] + (a.to[ch] - a.from[ch]) * e);
                if (t < 1.0)
                    running = true;
            }
            if (!running)
            {
                ::KillTimer(hWnd, ANIM_TIMER_ID);
                a.running = false;
            }
            auto kind = g_controls.find(hWnd);
            RedrawNow(hWnd, kind != g_controls.end() && kind->second == Kind::Edit);
            return 0;
        }
        if (uMsg == WM_NCDESTROY)
        {
            ::KillTimer(hWnd, ANIM_TIMER_ID);
            g_anim.erase(hWnd);
            ::RemoveWindowSubclass(hWnd, AnimSubclassProc, uIdSubclass);
        }
        return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }

    AnimState& AnimFor(HWND hWnd)
    {
        auto iter = g_anim.find(hWnd);
        if (iter == g_anim.end())
        {
            ::SetWindowSubclass(hWnd, AnimSubclassProc, ANIM_SUBCLASS_ID, 0);
            iter = g_anim.emplace(hWnd, AnimState()).first;
        }
        return iter->second;
    }

    void StartTimer(HWND hWnd, AnimState& a)
    {
        if (!a.running)
        {
            ::SetTimer(hWnd, ANIM_TIMER_ID, 10, nullptr);
            a.running = true;
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Field colours (edit boxes, combo boxes, spin buttons)

    COLORREF FieldFill(HWND hField, const Fluent::Palette& p)
    {
        if (!::IsWindowEnabled(hField))
            return p.field_disabled;
        const bool focused = (::GetFocus() == hField);
        if (focused)
            return p.field_focus;
        return Fluent::Blend(p.field, p.field_hover, Fluent::GetProgress(hField, Fluent::HOT));
    }

    // Brushes for WM_CTLCOLOR*, one per colour
    HBRUSH BrushFor(COLORREF color)
    {
        static std::unordered_map<COLORREF, HBRUSH> brushes;
        auto iter = brushes.find(color);
        if (iter != brushes.end())
            return iter->second;
        if (brushes.size() > 32)
        {
            for (auto& item : brushes)
                ::DeleteObject(item.second);
            brushes.clear();
        }
        HBRUSH hBrush = ::CreateSolidBrush(color);
        brushes[color] = hBrush;
        return hBrush;
    }

    /////////////////////////////////////////////////////////////////////////
    // Push buttons

    void PaintPush(HWND hWnd, HDC hdc)
    {
        bool dark{}, hc{};
        GetTheme(hWnd, dark, hc);
        const Fluent::Palette p = Fluent::GetPalette(dark);
        RECT rc{};
        ::GetClientRect(hWnd, &rc);
        BufferedPaint buffer(hdc, rc);
        HDC dc = buffer.Dc();
        FillParentBackground(hWnd, dc, rc);

        const bool enabled = ::IsWindowEnabled(hWnd) != FALSE;
        const bool primary = ::GetProp(hWnd, PRIMARY_PROP) != NULL;
        const float hot = Fluent::GetProgress(hWnd, Fluent::HOT);
        const float pressed = Fluent::GetProgress(hWnd, Fluent::PRESSED);
        COLORREF fill{}, border{}, text{};
        if (!enabled)
        {
            fill = p.button_disabled;
            border = Fluent::Blend(p.button_disabled, p.button_border, dark ? 0.7f : 1.f);
            text = p.text_disabled;
        }
        else if (primary)
        {
            fill = Fluent::Blend(Fluent::Blend(p.accent, p.accent_hover, hot), p.accent_pressed, pressed);
            border = fill;
            text = Fluent::Blend(p.on_accent, Fluent::Blend(p.on_accent, p.accent, 0.3f), pressed);
        }
        else
        {
            fill = Fluent::Blend(Fluent::Blend(p.button, p.button_hover, hot), p.button_pressed, pressed);
            border = p.button_border;
            text = Fluent::Blend(p.text, p.secondary, pressed * 0.6f);
        }
        {
            Gdiplus::Graphics g(dc);
            SetupGraphics(g);
            FillRound(g, rc, static_cast<float>(Dpi(4)), fill, border);
            if (FocusVisible(hWnd))
            {
                Gdiplus::GraphicsPath ring;
                const float w = static_cast<float>(max(2, Dpi(2)));
                Fluent::AddRoundRect(ring, rc.left + w / 2.f, rc.top + w / 2.f, rc.right - w / 2.f, rc.bottom - w / 2.f, static_cast<float>(Dpi(4)));
                Gdiplus::Pen pen(Fluent::ToGdiplus(p.focus), w);
                g.DrawPath(&pen, &ring);
            }
        }
        HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hWnd, WM_GETFONT, 0, 0));
        HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(dc, hFont) : NULL;
        ::SetBkMode(dc, TRANSPARENT);
        ::SetTextColor(dc, text);
        RECT rc_text = rc;
        ::InflateRect(&rc_text, -Dpi(8), 0);
        UINT flags = DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS;
        if (::SendMessage(hWnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL)
            flags |= DT_HIDEPREFIX;
        const CString caption = WindowText(hWnd);
        ::DrawText(dc, caption, caption.GetLength(), &rc_text, flags);
        if (old_font != NULL)
            ::SelectObject(dc, old_font);
        buffer.Finish();
    }

    /////////////////////////////////////////////////////////////////////////
    // Check boxes and radio buttons

    int GlyphSize(const RECT& rc) { return min(Dpi(18), static_cast<int>(rc.bottom - rc.top)); }

    void PaintCheck(HWND hWnd, HDC hdc, bool radio)
    {
        bool dark{}, hc{};
        GetTheme(hWnd, dark, hc);
        const Fluent::Palette p = Fluent::GetPalette(dark);
        RECT rc{};
        ::GetClientRect(hWnd, &rc);
        BufferedPaint buffer(hdc, rc);
        HDC dc = buffer.Dc();
        FillParentBackground(hWnd, dc, rc);

        const bool enabled = ::IsWindowEnabled(hWnd) != FALSE;
        const LRESULT state = ::SendMessage(hWnd, BM_GETCHECK, 0, 0);
        const float on = Fluent::GetProgress(hWnd, Fluent::CHECK);
        const float hot = Fluent::GetProgress(hWnd, Fluent::HOT);
        const float pressed = Fluent::GetProgress(hWnd, Fluent::PRESSED);
        const int size = GlyphSize(rc);
        const int box_left = rc.left + Dpi(1);
        const int box_top = rc.top + (rc.bottom - rc.top - size) / 2;
        const RECT rc_box{ box_left, box_top, box_left + size, box_top + size };

        const COLORREF accent = enabled ? Fluent::Blend(Fluent::Blend(p.accent, p.accent_hover, hot), p.accent_pressed, pressed) : p.text_disabled;
        const COLORREF off_fill = enabled ? Fluent::Blend(p.check_fill, Fluent::Blend(p.check_fill, p.text, 0.08f), hot) : p.field_disabled;
        const COLORREF off_border = enabled ? p.check_border : p.text_disabled;
        const bool indeterminate = (state == BST_INDETERMINATE);
        const float t = indeterminate ? 1.f : on;
        {
            Gdiplus::Graphics g(dc);
            SetupGraphics(g);
            const COLORREF fill = Fluent::Blend(off_fill, accent, t);
            const COLORREF border = Fluent::Blend(off_border, accent, t);
            if (radio)
            {
                const float l = static_cast<float>(rc_box.left) + 0.5f, tp = static_cast<float>(rc_box.top) + 0.5f, d = static_cast<float>(size) - 1.f;
                Gdiplus::SolidBrush brush(Fluent::ToGdiplus(fill));
                g.FillEllipse(&brush, l, tp, d, d);
                Gdiplus::Pen pen(Fluent::ToGdiplus(border), 1.f);
                g.DrawEllipse(&pen, l, tp, d, d);
                // The inner dot grows in; larger under the mouse, smaller while pressed
                float r = static_cast<float>(Dpi(4)) + hot * static_cast<float>(Dpi(1)) - pressed * static_cast<float>(Dpi(1));
                r *= on;
                if (r > 0.2f)
                {
                    const float cx = l + d / 2.f, cy = tp + d / 2.f;
                    Gdiplus::SolidBrush dot(Fluent::ToGdiplus(enabled ? p.on_accent : p.field_disabled));
                    g.FillEllipse(&dot, cx - r, cy - r, r * 2.f, r * 2.f);
                }
            }
            else
            {
                FillRound(g, rc_box, static_cast<float>(Dpi(4)), fill, border);
                const float s = static_cast<float>(size);
                const float l = static_cast<float>(rc_box.left), tp = static_cast<float>(rc_box.top);
                Gdiplus::Pen pen(Fluent::ToGdiplus(enabled ? p.on_accent : p.field_disabled), max(1.5f, s / 11.f));
                pen.SetStartCap(Gdiplus::LineCapRound);
                pen.SetEndCap(Gdiplus::LineCapRound);
                pen.SetLineJoin(Gdiplus::LineJoinRound);
                if (indeterminate)
                {
                    g.DrawLine(&pen, l + s * 0.3f, tp + s * 0.5f, l + s * 0.7f, tp + s * 0.5f);
                }
                else if (on > 0.01f)
                {
                    // The check mark is drawn from left to right as the box fills
                    Gdiplus::PointF points[3]{ { l + s * 0.27f, tp + s * 0.52f }, { l + s * 0.43f, tp + s * 0.68f }, { l + s * 0.74f, tp + s * 0.35f } };
                    g.SetClip(Gdiplus::RectF(l, tp, s * (0.2f + 0.65f * on), s));
                    g.DrawLines(&pen, points, 3);
                    g.ResetClip();
                }
            }
            if (FocusVisible(hWnd))
            {
                const float o = static_cast<float>(Dpi(2));
                Gdiplus::GraphicsPath ring;
                if (radio)
                    ring.AddEllipse(rc_box.left - o + 0.5f, rc_box.top - o + 0.5f, size + 2 * o - 1.f, size + 2 * o - 1.f);
                else
                    Fluent::AddRoundRect(ring, rc_box.left - o + 0.5f, rc_box.top - o + 0.5f, rc_box.right + o - 0.5f, rc_box.bottom + o - 0.5f, static_cast<float>(Dpi(6)));
                Gdiplus::Pen ring_pen(Fluent::ToGdiplus(p.focus), 1.5f);
                g.DrawPath(&ring_pen, &ring);
            }
        }

        HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hWnd, WM_GETFONT, 0, 0));
        HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(dc, hFont) : NULL;
        ::SetBkMode(dc, TRANSPARENT);
        ::SetTextColor(dc, enabled ? p.text : p.text_disabled);
        RECT rc_text{ rc_box.right + Dpi(8), rc.top, rc.right, rc.bottom };
        UINT flags = DT_LEFT | DT_END_ELLIPSIS;
        if (::SendMessage(hWnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL)
            flags |= DT_HIDEPREFIX;
        const CString caption = WindowText(hWnd);
        if (::GetWindowLong(hWnd, GWL_STYLE) & BS_MULTILINE)
        {
            RECT rc_calc = rc_text;
            ::DrawText(dc, caption, caption.GetLength(), &rc_calc, flags | DT_WORDBREAK | DT_CALCRECT);
            const int h = rc_calc.bottom - rc_calc.top;
            rc_text.top = rc.top + max(0, static_cast<int>(rc.bottom - rc.top - h) / 2);
            ::DrawText(dc, caption, caption.GetLength(), &rc_text, flags | DT_WORDBREAK);
        }
        else
        {
            ::DrawText(dc, caption, caption.GetLength(), &rc_text, flags | DT_SINGLELINE | DT_VCENTER);
        }
        if (old_font != NULL)
            ::SelectObject(dc, old_font);
        buffer.Finish();
    }

    /////////////////////////////////////////////////////////////////////////
    // Combo boxes

    void PaintCombo(HWND hWnd, HDC hdc)
    {
        bool dark{}, hc{};
        GetTheme(hWnd, dark, hc);
        const Fluent::Palette p = Fluent::GetPalette(dark);
        RECT rc{};
        ::GetClientRect(hWnd, &rc);
        COMBOBOXINFO info{ sizeof(info) };
        ::GetComboBoxInfo(hWnd, &info);
        const bool editable = (info.hwndItem != NULL && info.hwndItem != hWnd);
        const bool enabled = ::IsWindowEnabled(hWnd) != FALSE;
        const bool dropped = ::SendMessage(hWnd, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
        const bool focused = (::GetFocus() == hWnd || (editable && ::GetFocus() == info.hwndItem));

        BufferedPaint buffer(hdc, rc);
        HDC dc = buffer.Dc();
        FillParentBackground(hWnd, dc, rc);
        COLORREF fill = !enabled ? p.field_disabled
            : (editable && focused) ? p.field_focus
            : Fluent::Blend(Fluent::Blend(p.field, p.field_hover, Fluent::GetProgress(hWnd, Fluent::HOT)), p.button_pressed, Fluent::GetProgress(hWnd, Fluent::PRESSED) * 0.6f);
        {
            Gdiplus::Graphics g(dc);
            SetupGraphics(g);
            FillRound(g, rc, static_cast<float>(Dpi(4)), fill, dark || !enabled ? p.field_border : p.button_border);
            // Text fields (editable combo boxes) get the accent line while they have the focus
            if (enabled && editable && focused)
            {
                const float w = static_cast<float>(max(2, Dpi(2)));
                Gdiplus::GraphicsPath line;
                Fluent::AddRoundRect(line, rc.left + 1.f, rc.bottom - w, rc.right - 1.f, static_cast<float>(rc.bottom), w / 2.f);
                Gdiplus::SolidBrush brush(Fluent::ToGdiplus(p.accent));
                g.FillPath(&brush, &line);
            }
            else if (!editable && FocusVisible(hWnd))
            {
                const float w = static_cast<float>(max(2, Dpi(2)));
                Gdiplus::GraphicsPath ring;
                Fluent::AddRoundRect(ring, rc.left + w / 2.f, rc.top + w / 2.f, rc.right - w / 2.f, rc.bottom - w / 2.f, static_cast<float>(Dpi(4)));
                Gdiplus::Pen pen(Fluent::ToGdiplus(p.focus), w);
                g.DrawPath(&pen, &ring);
            }
        }
        // Chevron: moves down a little while the list is open
        const int chevron_w = Dpi(32);
        RECT rc_chevron{ rc.right - chevron_w, rc.top, rc.right - Dpi(4), rc.bottom };
        const int drop = static_cast<int>(std::lround(Fluent::GetProgress(hWnd, Fluent::PRESSED) * Dpi(2)));
        ::OffsetRect(&rc_chevron, 0, drop);
        DrawGlyph(dc, 0xE70D, rc_chevron, Dpi(10), enabled ? p.secondary : p.text_disabled);
        if (!editable)
        {
            HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hWnd, WM_GETFONT, 0, 0));
            HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(dc, hFont) : NULL;
            ::SetBkMode(dc, TRANSPARENT);
            ::SetTextColor(dc, enabled ? p.text : p.text_disabled);
            RECT rc_text{ rc.left + Dpi(11), rc.top, rc.right - chevron_w, rc.bottom };
            const CString text = WindowText(hWnd);
            ::DrawText(dc, text, text.GetLength(), &rc_text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
            if (old_font != NULL)
                ::SelectObject(dc, old_font);
        }
        else
        {
            // The edit box paints itself
            RECT rc_item = info.rcItem;
            ::ExcludeClipRect(hdc, rc_item.left, rc_item.top, rc_item.right, rc_item.bottom);
        }
        UNREFERENCED_PARAMETER(dropped);
        buffer.Finish();
    }

    void PaintComboList(HWND hList, HDC hdc)
    {
        bool dark{}, hc{};
        GetTheme(hList, dark, hc);
        const Fluent::Palette p = Fluent::GetPalette(dark);
        RECT rc{};
        ::GetClientRect(hList, &rc);
        BufferedPaint buffer(hdc, rc);
        HDC dc = buffer.Dc();
        HBRUSH hBack = BrushFor(p.popup);
        ::FillRect(dc, &rc, hBack);
        HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hList, WM_GETFONT, 0, 0));
        HGDIOBJ old_font = (hFont != NULL) ? ::SelectObject(dc, hFont) : NULL;
        ::SetBkMode(dc, TRANSPARENT);
        const int count = static_cast<int>(::SendMessage(hList, LB_GETCOUNT, 0, 0));
        const int cur = static_cast<int>(::SendMessage(hList, LB_GETCURSEL, 0, 0));
        const int committed = static_cast<int>(reinterpret_cast<INT_PTR>(::GetProp(hList, COMMITTED_PROP))) - 1;
        Gdiplus::Graphics g(dc);
        SetupGraphics(g);
        for (int i = static_cast<int>(::SendMessage(hList, LB_GETTOPINDEX, 0, 0)); i >= 0 && i < count; i++)
        {
            RECT rc_item{};
            if (::SendMessage(hList, LB_GETITEMRECT, i, reinterpret_cast<LPARAM>(&rc_item)) == LB_ERR)
                break;
            if (rc_item.top >= rc.bottom)
                break;
            RECT rc_pill = rc_item;
            ::InflateRect(&rc_pill, -Dpi(4), -Dpi(1));
            // Hover: a plain rounded fill (no accent bar, like the Windows 11 lists); the item the list opened with
            // keeps a fainter fill of its own while the mouse is elsewhere
            if (i == cur)
                FillRound(g, rc_pill, static_cast<float>(Dpi(4)), p.list_hot, p.list_hot, false, 0.f);
            else if (i == committed)
            {
                const COLORREF faint = Fluent::Blend(p.popup, p.list_hot, 0.6f);
                FillRound(g, rc_pill, static_cast<float>(Dpi(4)), faint, faint, false, 0.f);
            }
            const int len = static_cast<int>(::SendMessage(hList, LB_GETTEXTLEN, i, 0));
            CString text;
            if (len > 0)
            {
                ::SendMessage(hList, LB_GETTEXT, i, reinterpret_cast<LPARAM>(text.GetBuffer(len + 1)));
                text.ReleaseBuffer();
            }
            ::SetTextColor(dc, p.text);
            RECT rc_text{ rc_pill.left + Dpi(12), rc_item.top, rc_item.right - Dpi(8), rc_item.bottom };
            ::DrawText(dc, text, text.GetLength(), &rc_text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if (old_font != NULL)
            ::SelectObject(dc, old_font);
        buffer.Finish();
    }

    /////////////////////////////////////////////////////////////////////////
    // Edit boxes: padding and the rounded field are in the non-client area

    struct EditPadding { int left, top, right, bottom; };

    EditPadding GetEditPadding(HWND hEdit, int window_height)
    {
        HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hEdit, WM_GETFONT, 0, 0));
        HDC hdc = ::GetDC(hEdit);
        HGDIOBJ old = (hFont != NULL) ? ::SelectObject(hdc, hFont) : NULL;
        TEXTMETRIC tm{};
        ::GetTextMetrics(hdc, &tm);
        if (old != NULL)
            ::SelectObject(hdc, old);
        ::ReleaseDC(hEdit, hdc);
        const bool multiline = (::GetWindowLong(hEdit, GWL_STYLE) & ES_MULTILINE) != 0;
        const bool has_spin = (::FindWindowEx(hEdit, NULL, UPDOWN_CLASS, nullptr) != NULL);
        int vertical = multiline ? Dpi(6) : max(1, (window_height - static_cast<int>(tm.tmHeight)) / 2);
        const int top = vertical;
        const int bottom = max(1, window_height - static_cast<int>(tm.tmHeight) - top);
        return { Dpi(10), top, has_spin ? Dpi(2) : Dpi(8), multiline ? vertical : bottom };
    }

    void PaintEditFrame(HWND hEdit)
    {
        bool dark{}, hc{};
        GetTheme(hEdit, dark, hc);
        const Fluent::Palette p = Fluent::GetPalette(dark);
        RECT rc_window{};
        ::GetWindowRect(hEdit, &rc_window);
        RECT rc{ 0, 0, rc_window.right - rc_window.left, rc_window.bottom - rc_window.top };
        RECT rc_client{};
        ::GetClientRect(hEdit, &rc_client);
        ::MapWindowPoints(hEdit, NULL, reinterpret_cast<POINT*>(&rc_client), 2);
        ::OffsetRect(&rc_client, -rc_window.left, -rc_window.top);

        HDC hdc = ::GetWindowDC(hEdit);
        ::ExcludeClipRect(hdc, rc_client.left, rc_client.top, rc_client.right, rc_client.bottom);
        {
            BufferedPaint buffer(hdc, rc);
            HDC dc = buffer.Dc();
            FillParentBackground(hEdit, dc, rc);
            const bool enabled = ::IsWindowEnabled(hEdit) != FALSE;
            const bool focused = (::GetFocus() == hEdit);
            const bool read_only = (::GetWindowLong(hEdit, GWL_STYLE) & ES_READONLY) != 0;
            {
                Gdiplus::Graphics g(dc);
                SetupGraphics(g);
                FillRound(g, rc, static_cast<float>(Dpi(4)), FieldFill(hEdit, p), p.field_border);
                if (enabled && !read_only)
                {
                    // Bottom edge: a darker line, the accent (2 px) while focused
                    const float w = focused ? static_cast<float>(max(2, Dpi(2))) : 1.f;
                    Gdiplus::GraphicsPath line;
                    Fluent::AddRoundRect(line, rc.left + (focused ? 1.f : static_cast<float>(Dpi(3))), rc.bottom - w, rc.right - (focused ? 1.f : static_cast<float>(Dpi(3))), static_cast<float>(rc.bottom), focused ? w / 2.f : 0.f);
                    Gdiplus::SolidBrush brush(Fluent::ToGdiplus(focused ? p.accent : p.field_bottom));
                    g.FillPath(&brush, &line);
                }
            }
            buffer.Finish();
        }
        ::ReleaseDC(hEdit, hdc);
    }

    /////////////////////////////////////////////////////////////////////////
    // Spin buttons (inside the edit box)

    void PaintSpin(HWND hSpin, HDC hdc)
    {
        bool dark{}, hc{};
        GetTheme(hSpin, dark, hc);
        const Fluent::Palette p = Fluent::GetPalette(dark);
        RECT rc{};
        ::GetClientRect(hSpin, &rc);
        BufferedPaint buffer(hdc, rc);
        HDC dc = buffer.Dc();
        HWND hField = ::GetParent(hSpin);
        if (g_controls.count(hField) == 0)
            hField = reinterpret_cast<HWND>(::SendMessage(hSpin, UDM_GETBUDDY, 0, 0));
        ::FillRect(dc, &rc, BrushFor(hField != NULL ? FieldFill(hField, p) : p.field));
        const bool enabled = ::IsWindowEnabled(hSpin) != FALSE;
        const int hot = static_cast<int>(reinterpret_cast<INT_PTR>(::GetProp(hSpin, SPIN_HOT_PROP)));
        const bool pressed = (::GetCapture() == hSpin) && (::GetKeyState(VK_LBUTTON) & 0x8000) != 0;
        const int mid = (rc.top + rc.bottom) / 2;
        RECT halves[2]{ { rc.left, rc.top, rc.right, mid }, { rc.left, mid, rc.right, rc.bottom } };
        {
            Gdiplus::Graphics g(dc);
            SetupGraphics(g);
            for (int i = 0; i < 2; i++)
            {
                if (enabled && hot == i + 1)
                {
                    RECT r = halves[i];
                    ::InflateRect(&r, -Dpi(1), -Dpi(1));
                    const COLORREF overlay = Fluent::Blend(p.field, p.text, pressed ? 0.16f : 0.09f);
                    FillRound(g, r, static_cast<float>(Dpi(3)), overlay, overlay, false, 0.f);
                }
            }
        }
        const COLORREF glyph = enabled ? p.secondary : p.text_disabled;
        DrawGlyph(dc, 0xE70E, halves[0], Dpi(8), glyph);
        DrawGlyph(dc, 0xE70D, halves[1], Dpi(8), glyph);
        buffer.Finish();
    }

    /////////////////////////////////////////////////////////////////////////
    // The subclass of every attached control

    void SyncCheck(HWND hWnd)
    {
        const LRESULT state = ::SendMessage(hWnd, BM_GETCHECK, 0, 0);
        Fluent::SetTarget(hWnd, Fluent::CHECK, state == BST_UNCHECKED ? 0.f : 1.f, 160);
    }

    LRESULT CALLBACK ControlSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
    {
        const Kind kind = static_cast<Kind>(dwRefData);
        if (uMsg == WM_NCDESTROY)
        {
            g_controls.erase(hWnd);
            ::RemoveProp(hWnd, PRIMARY_PROP);
            ::RemoveProp(hWnd, OWNER_PROP);
            ::RemoveProp(hWnd, COMMITTED_PROP);
            ::RemoveProp(hWnd, SPIN_HOT_PROP);
            ::RemoveWindowSubclass(hWnd, ControlSubclassProc, uIdSubclass);
            return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
        }
        bool dark{}, hc{};
        GetTheme(hWnd, dark, hc);
        if (hc)
            return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);     // high contrast: the system look

        // Painting
        auto paint = [&](HDC hdc) {
            switch (kind)
            {
            case Kind::Push: PaintPush(hWnd, hdc); break;
            case Kind::Check: PaintCheck(hWnd, hdc, false); break;
            case Kind::Radio: PaintCheck(hWnd, hdc, true); break;
            case Kind::Combo: PaintCombo(hWnd, hdc); break;
            case Kind::ComboList: PaintComboList(hWnd, hdc); break;
            case Kind::Spin: PaintSpin(hWnd, hdc); break;
            default: break;
            }
        };
        if (kind != Kind::Edit)
        {
            if (uMsg == WM_PAINT)
            {
                PAINTSTRUCT ps{};
                HDC hdc = ::BeginPaint(hWnd, &ps);
                paint(hdc);
                ::EndPaint(hWnd, &ps);
                return 0;
            }
            if (uMsg == WM_PRINTCLIENT)
            {
                paint(reinterpret_cast<HDC>(wParam));
                return 0;
            }
            if (uMsg == WM_ERASEBKGND)
                return TRUE;
        }
        else
        {
            switch (uMsg)
            {
            case WM_NCCALCSIZE:
                if (wParam)
                {
                    NCCALCSIZE_PARAMS* pParams = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                    RECT& r = pParams->rgrc[0];
                    const EditPadding pad = GetEditPadding(hWnd, r.bottom - r.top);
                    r.left += pad.left;
                    r.top += pad.top;
                    r.right = max(r.left + 1, r.right - pad.right);
                    r.bottom = max(r.top + 1, r.bottom - pad.bottom);
                    return 0;
                }
                break;
            case WM_NCPAINT:
                PaintEditFrame(hWnd);
                return 0;
            case WM_NCHITTEST:
            {
                LRESULT hit = ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
                return (hit == HTBORDER || hit == HTNOWHERE) ? HTCLIENT : hit;
            }
            case WM_SETFONT:
            {
                LRESULT result = ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
                ::SetWindowPos(hWnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
                return result;
            }
            }
        }

        // Hover
        if (uMsg == WM_MOUSEMOVE)
        {
            if (Fluent::GetProgress(hWnd, Fluent::HOT) < 1.f || !Fluent::IsAnimating(hWnd, Fluent::HOT))
            {
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hWnd, 0 };
                ::TrackMouseEvent(&tme);
            }
            Fluent::SetTarget(hWnd, Fluent::HOT, 1.f, 120);
            if (kind == Kind::Spin)
            {
                RECT rc{};
                ::GetClientRect(hWnd, &rc);
                const INT_PTR half = (GET_Y_LPARAM(lParam) < (rc.top + rc.bottom) / 2) ? 1 : 2;
                if (reinterpret_cast<INT_PTR>(::GetProp(hWnd, SPIN_HOT_PROP)) != half)
                {
                    ::SetProp(hWnd, SPIN_HOT_PROP, reinterpret_cast<HANDLE>(half));
                    ::InvalidateRect(hWnd, NULL, FALSE);
                }
            }
        }
        else if (uMsg == WM_MOUSELEAVE)
        {
            Fluent::SetTarget(hWnd, Fluent::HOT, 0.f, 180);
            if (kind == Kind::Spin)
            {
                ::RemoveProp(hWnd, SPIN_HOT_PROP);
                ::InvalidateRect(hWnd, NULL, FALSE);
            }
        }

        // A drop-down list remembers the selection it opened with (a faint fill stays on it while the mouse moves)
        // (the combo box shows it with SetWindowPos(SWP_SHOWWINDOW), which sends no WM_SHOWWINDOW)
        bool list_shown = false, list_hidden = false;
        if (kind == Kind::ComboList && uMsg == WM_WINDOWPOSCHANGING)
        {
            const WINDOWPOS* pos = reinterpret_cast<const WINDOWPOS*>(lParam);
            list_shown = (pos->flags & SWP_SHOWWINDOW) != 0;
            list_hidden = (pos->flags & SWP_HIDEWINDOW) != 0;
        }
        if (kind == Kind::ComboList && uMsg == WM_SHOWWINDOW)
            (wParam ? list_shown : list_hidden) = true;
        if (list_shown)
        {
            const INT_PTR cur = static_cast<INT_PTR>(::SendMessage(hWnd, LB_GETCURSEL, 0, 0));
            ::SetProp(hWnd, COMMITTED_PROP, reinterpret_cast<HANDLE>(cur + 1));
        }

        LRESULT result = ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
        if (!::IsWindow(hWnd))
            return result;

        // After the default handling: states the control draws itself, outside WM_PAINT
        switch (kind)
        {
        case Kind::Push:
        case Kind::Check:
        case Kind::Radio:
            switch (uMsg)
            {
            case BM_SETSTATE:
                Fluent::SetTarget(hWnd, Fluent::PRESSED, wParam ? 1.f : 0.f, wParam ? 60 : 160);
                RedrawNow(hWnd);
                break;
            case BM_SETCHECK: case BM_CLICK: case WM_LBUTTONUP: case WM_KEYUP:
                if (kind != Kind::Push)
                    SyncCheck(hWnd);
                RedrawNow(hWnd);
                break;
            case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: case WM_SETTEXT: case WM_UPDATEUISTATE:
            case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_KEYDOWN: case WM_CAPTURECHANGED: case BM_SETSTYLE:
                RedrawNow(hWnd);
                break;
            }
            break;
        case Kind::Combo:
            switch (uMsg)
            {
            case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: case WM_SETTEXT: case WM_UPDATEUISTATE:
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_KEYDOWN: case WM_KEYUP: case WM_CAPTURECHANGED: case WM_MOUSEWHEEL:
            case CB_SETCURSEL: case CB_SELECTSTRING: case CB_RESETCONTENT: case CB_SHOWDROPDOWN: case WM_COMMAND: case WM_CTLCOLORLISTBOX:
            {
                const bool dropped = ::SendMessage(hWnd, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
                Fluent::SetTarget(hWnd, Fluent::PRESSED, dropped ? 1.f : 0.f, 140);
                RedrawNow(hWnd);
                break;
            }
            }
            break;
        case Kind::ComboList:
            switch (uMsg)
            {
            case WM_MOUSEMOVE: case WM_KEYDOWN: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_VSCROLL: case WM_MOUSEWHEEL:
            case WM_TIMER: case LB_SETCURSEL: case LB_SETTOPINDEX: case WM_SHOWWINDOW:
                RedrawNow(hWnd);
                break;
            }
            if (list_shown || list_hidden)
            {
                HWND hCombo = static_cast<HWND>(::GetProp(hWnd, OWNER_PROP));
                if (hCombo != NULL)
                {
                    Fluent::SetTarget(hCombo, Fluent::PRESSED, list_shown ? 1.f : 0.f, 140);
                    RedrawNow(hCombo);
                }
            }
            break;
        case Kind::Edit:
            switch (uMsg)
            {
            case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: case EM_SETREADONLY:
                ::RedrawWindow(hWnd, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ALLCHILDREN);
                break;
            }
            break;
        case Kind::Spin:
            switch (uMsg)
            {
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_TIMER: case WM_CAPTURECHANGED: case WM_ENABLE: case WM_LBUTTONDBLCLK:
                RedrawNow(hWnd);
                break;
            }
            break;
        }
        return result;
    }

    void Attach(HWND hWnd, Kind kind)
    {
        if (hWnd == NULL || g_controls.count(hWnd) != 0)
            return;
        g_controls[hWnd] = kind;
        // The animation state starts at the current state (no animation on creation)
        Fluent::SetTarget(hWnd, Fluent::HOT, 0.f);
        if (kind == Kind::Check || kind == Kind::Radio)
            Fluent::SetTarget(hWnd, Fluent::CHECK, ::SendMessage(hWnd, BM_GETCHECK, 0, 0) == BST_UNCHECKED ? 0.f : 1.f);
        ::SetWindowSubclass(hWnd, ControlSubclassProc, CONTROL_SUBCLASS_ID, static_cast<DWORD_PTR>(kind));
    }

    void AttachComboList(HWND hCombo, bool dark)
    {
        COMBOBOXINFO info{ sizeof(info) };
        if (!::GetComboBoxInfo(hCombo, &info) || info.hwndList == NULL)
            return;
        HWND hList = info.hwndList;
        ::SetProp(hList, OWNER_PROP, hCombo);
        // Rounded popup with the system shadow; DWM draws its border, so the list's own 1 px frame goes
        ::SetWindowLong(hList, GWL_STYLE, ::GetWindowLong(hList, GWL_STYLE) & ~WS_BORDER);
        ::SetWindowLong(hList, GWL_EXSTYLE, ::GetWindowLong(hList, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE));
        const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUNDSMALL;
        ::DwmSetWindowAttribute(hList, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        const Fluent::Palette p = Fluent::GetPalette(dark);
        const COLORREF border = p.popup_border;
        ::DwmSetWindowAttribute(hList, DWMWA_BORDER_COLOR, &border, sizeof(border));
        ::SetWindowTheme(hList, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
        ::SetWindowPos(hList, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        Attach(hList, Kind::ComboList);
    }

    bool HasImage(HWND hButton)
    {
        const LONG style = ::GetWindowLong(hButton, GWL_STYLE);
        if (style & (BS_ICON | BS_BITMAP))
            return true;
        return ::SendMessage(hButton, BM_GETIMAGE, IMAGE_ICON, 0) != 0 || ::SendMessage(hButton, BM_GETIMAGE, IMAGE_BITMAP, 0) != 0;
    }

    int TextWidth(HWND hWnd, const CString& text)
    {
        HDC hdc = ::GetDC(hWnd);
        HFONT hFont = reinterpret_cast<HFONT>(::SendMessage(hWnd, WM_GETFONT, 0, 0));
        HGDIOBJ old = (hFont != NULL) ? ::SelectObject(hdc, hFont) : NULL;
        RECT rc{ 0, 0, 2000, 0 };
        ::DrawText(hdc, text, text.GetLength(), &rc, DT_CALCRECT | DT_SINGLELINE);
        if (old != NULL)
            ::SelectObject(hdc, old);
        ::ReleaseDC(hWnd, hdc);
        return rc.right - rc.left;
    }
}

namespace Fluent
{
    COLORREF Blend(COLORREF a, COLORREF b, float t)
    {
        t = max(0.f, min(1.f, t));
        auto mix = [&](int ca, int cb) { return static_cast<int>(std::lround(ca + (cb - ca) * t)); };
        return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)), mix(GetBValue(a), GetBValue(b)));
    }

    Gdiplus::Color ToGdiplus(COLORREF color, BYTE alpha)
    {
        return Gdiplus::Color(alpha, GetRValue(color), GetGValue(color), GetBValue(color));
    }

    void AddRoundRect(Gdiplus::GraphicsPath& path, float left, float top, float right, float bottom, float radius)
    {
        const float w = right - left, h = bottom - top;
        radius = max(0.f, min(radius, min(w, h) / 2.f));
        if (radius < 0.5f)
        {
            path.AddRectangle(Gdiplus::RectF(left, top, w, h));
            return;
        }
        const float d = radius * 2.f;
        path.AddArc(left, top, d, d, 180, 90);
        path.AddArc(right - d, top, d, d, 270, 90);
        path.AddArc(right - d, bottom - d, d, d, 0, 90);
        path.AddArc(left, bottom - d, d, d, 90, 90);
        path.CloseFigure();
    }

    HFONT GetIconFont(int pixel_height)
    {
        static std::unordered_map<int, CFont*> fonts;
        auto iter = fonts.find(pixel_height);
        if (iter != fonts.end())
            return static_cast<HFONT>(iter->second->GetSafeHandle());
        if (!CheckitIconFont::HasIconFont())
            return NULL;
        CFont* pFont = new CFont;
        if (!CheckitIconFont::CreateGdiFont(*pFont, pixel_height))
        {
            delete pFont;
            return NULL;
        }
        fonts[pixel_height] = pFont;
        return static_cast<HFONT>(pFont->GetSafeHandle());
    }

    namespace
    {
        struct AccentCache
        {
            bool loaded{};
            COLORREF on_dark{ RGB(0x4C, 0xC2, 0xFF) };     // AccentPalette[1]: Light 2
            COLORREF on_light{ RGB(0x00, 0x5F, 0xB8) };    // AccentPalette[4]: Dark 1
            unsigned serial{ 1 };
        };
        AccentCache& Accents()
        {
            static AccentCache cache;
            return cache;
        }

        void LoadAccents(AccentCache& cache)
        {
            cache.loaded = true;
            //AccentPalette: 8 RGBA entries, Light 3, Light 2, Light 1, Accent, Dark 1, Dark 2, Dark 3, (unused)
            BYTE palette[32]{};
            DWORD size = sizeof(palette);
            if (::RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentPalette",
                RRF_RT_REG_BINARY, nullptr, palette, &size) == ERROR_SUCCESS && size >= 32)
            {
                cache.on_dark = RGB(palette[4], palette[5], palette[6]);
                cache.on_light = RGB(palette[16], palette[17], palette[18]);
                return;
            }
            //No palette (older Windows): derive the two shades from the DWM colour
            DWORD argb{};
            BOOL opaque{};
            if (SUCCEEDED(::DwmGetColorizationColor(&argb, &opaque)))
            {
                const COLORREF accent = RGB((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
                cache.on_dark = Blend(accent, RGB(0xFF, 0xFF, 0xFF), 0.45f);
                cache.on_light = Blend(accent, RGB(0x00, 0x00, 0x00), 0.20f);
            }
        }
    }

    COLORREF GetAccent(bool dark)
    {
        AccentCache& cache = Accents();
        if (!cache.loaded)
            LoadAccents(cache);
        return dark ? cache.on_dark : cache.on_light;
    }

    void RefreshSystemColors()
    {
        AccentCache& cache = Accents();
        LoadAccents(cache);
        cache.serial++;
    }

    UINT ThemeChangedMessage()
    {
        static const UINT message = ::RegisterWindowMessageW(L"CheckIT.ThemeChanged");
        return message;
    }

    unsigned ThemeSerial()
    {
        return Accents().serial;
    }

    Palette GetPalette(bool dark)
    {
        Palette p{};
        const COLORREF accent = GetAccent(dark);
        if (dark)
        {
            p.field = RGB(0x37, 0x37, 0x37); p.field_hover = RGB(0x3D, 0x3D, 0x3D); p.field_focus = RGB(0x1F, 0x1F, 0x1F);
            p.field_disabled = RGB(0x2B, 0x2B, 0x2B); p.field_border = RGB(0x45, 0x45, 0x45); p.field_bottom = RGB(0x8A, 0x8A, 0x8A);
            p.text = RGB(0xFF, 0xFF, 0xFF); p.text_disabled = RGB(0x7A, 0x7A, 0x7A); p.secondary = RGB(0xC8, 0xC8, 0xC8);
            p.button = RGB(0x37, 0x37, 0x37); p.button_hover = RGB(0x3D, 0x3D, 0x3D); p.button_pressed = RGB(0x31, 0x31, 0x31);
            p.button_border = RGB(0x45, 0x45, 0x45); p.button_disabled = RGB(0x2B, 0x2B, 0x2B);
            p.accent = accent; p.accent_hover = Blend(accent, RGB(0, 0, 0), 0.10f); p.accent_pressed = Blend(accent, RGB(0, 0, 0), 0.22f);
            p.on_accent = RGB(0x00, 0x00, 0x00);
            p.check_border = RGB(0x9E, 0x9E, 0x9E); p.check_fill = RGB(0x27, 0x27, 0x27);
            p.popup = RGB(0x2C, 0x2C, 0x2C); p.popup_border = RGB(0x3D, 0x3D, 0x3D); p.list_hot = RGB(0x38, 0x38, 0x38);
            p.focus = RGB(0xFF, 0xFF, 0xFF);
        }
        else
        {
            p.field = RGB(0xFF, 0xFF, 0xFF); p.field_hover = RGB(0xF9, 0xF9, 0xF9); p.field_focus = RGB(0xFF, 0xFF, 0xFF);
            p.field_disabled = RGB(0xF5, 0xF5, 0xF5); p.field_border = RGB(0xE1, 0xE1, 0xE1); p.field_bottom = RGB(0x86, 0x86, 0x86);
            p.text = RGB(0x1A, 0x1A, 0x1A); p.text_disabled = RGB(0xA0, 0xA0, 0xA0); p.secondary = RGB(0x5F, 0x5F, 0x5F);
            p.button = RGB(0xFF, 0xFF, 0xFF); p.button_hover = RGB(0xF9, 0xF9, 0xF9); p.button_pressed = RGB(0xF5, 0xF5, 0xF5);
            p.button_border = RGB(0xE1, 0xE1, 0xE1); p.button_disabled = RGB(0xF5, 0xF5, 0xF5);
            p.accent = accent; p.accent_hover = Blend(accent, RGB(0xFF, 0xFF, 0xFF), 0.10f); p.accent_pressed = Blend(accent, RGB(0xFF, 0xFF, 0xFF), 0.22f);
            p.on_accent = RGB(0xFF, 0xFF, 0xFF);
            p.check_border = RGB(0x86, 0x86, 0x86); p.check_fill = RGB(0xFB, 0xFB, 0xFB);
            p.popup = RGB(0xFF, 0xFF, 0xFF); p.popup_border = RGB(0xE1, 0xE1, 0xE1); p.list_hot = RGB(0xF0, 0xF0, 0xF0);
            p.focus = RGB(0x1A, 0x1A, 0x1A);
        }
        return p;
    }

    bool AnimationsEnabled()
    {
        BOOL enabled = TRUE;
        if (!::SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
            return true;
        return enabled != FALSE;
    }

    float GetProgress(HWND hWnd, int channel)
    {
        auto iter = g_anim.find(hWnd);
        return (iter == g_anim.end() || channel < 0 || channel >= CHANNEL_COUNT) ? 0.f : iter->second.value[channel];
    }

    bool IsAnimating(HWND hWnd, int channel)
    {
        auto iter = g_anim.find(hWnd);
        return iter != g_anim.end() && channel >= 0 && channel < CHANNEL_COUNT && iter->second.value[channel] != iter->second.to[channel];
    }

    void SetTarget(HWND hWnd, int channel, float target, int duration_ms)
    {
        if (hWnd == NULL || channel < 0 || channel >= CHANNEL_COUNT)
            return;
        AnimState& a = AnimFor(hWnd);
        if (!a.set[channel])
        {
            a.set[channel] = true;
            a.value[channel] = a.from[channel] = a.to[channel] = target;
            return;
        }
        if (a.to[channel] == target)
            return;
        if (!AnimationsEnabled() || duration_ms <= 0 || !::IsWindowVisible(hWnd))
        {
            a.value[channel] = a.from[channel] = a.to[channel] = target;
            ::InvalidateRect(hWnd, NULL, FALSE);
            return;
        }
        a.from[channel] = a.value[channel];
        a.to[channel] = target;
        a.start[channel] = NowMs();
        a.duration[channel] = duration_ms;
        StartTimer(hWnd, a);
    }

    void Animate(HWND hWnd, int channel, float from, float to, int duration_ms)
    {
        if (hWnd == NULL || channel < 0 || channel >= CHANNEL_COUNT)
            return;
        AnimState& a = AnimFor(hWnd);
        a.set[channel] = true;
        if (!AnimationsEnabled() || duration_ms <= 0 || !::IsWindowVisible(hWnd))
        {
            a.value[channel] = a.from[channel] = a.to[channel] = to;
            ::InvalidateRect(hWnd, NULL, FALSE);
            return;
        }
        a.value[channel] = a.from[channel] = from;
        a.to[channel] = to;
        a.start[channel] = NowMs();
        a.duration[channel] = duration_ms;
        StartTimer(hWnd, a);
    }

    bool IsAttached(HWND hWnd)
    {
        return g_controls.count(hWnd) != 0;
    }

    void AttachButton(HWND hButton, bool primary)
    {
        if (hButton == NULL || HasImage(hButton))
            return;
        if (primary)
            ::SetProp(hButton, PRIMARY_PROP, reinterpret_cast<HANDLE>(1));
        Attach(hButton, Kind::Push);
        ::InvalidateRect(hButton, NULL, FALSE);
    }

    void AttachChildren(HWND hParent, bool rows)
    {
        bool dark{}, hc{};
        GetTheme(::GetWindow(hParent, GW_CHILD) != NULL ? ::GetWindow(hParent, GW_CHILD) : hParent, dark, hc);
        for (HWND hChild = ::GetWindow(hParent, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
        {
            if (g_controls.count(hChild) != 0 || ::GetProp(hChild, L"CheckIT.Switch") != NULL)
                continue;
            // MFC controls of the app's own classes that paint themselves are left alone
            CWnd* pPermanent = CWnd::FromHandlePermanent(hChild);
            if (pPermanent != nullptr && DYNAMIC_DOWNCAST(CDialog, pPermanent) != nullptr)
                continue;
            wchar_t class_name[32]{};
            ::GetClassNameW(hChild, class_name, static_cast<int>(_countof(class_name)));
            const LONG style = ::GetWindowLong(hChild, GWL_STYLE);
            if (_wcsicmp(class_name, L"Button") == 0)
            {
                const LONG type = style & BS_TYPEMASK;
                if (HasImage(hChild) || type == BS_OWNERDRAW || type == BS_GROUPBOX || (style & BS_PUSHLIKE) != 0)
                    continue;
                if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON)
                {
                    Attach(hChild, Kind::Push);
                }
                else if (type == BS_CHECKBOX || type == BS_AUTOCHECKBOX || type == BS_3STATE || type == BS_AUTO3STATE
                    || type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON)
                {
                    const bool radio = (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON);
                    if (!rows && (style & BS_MULTILINE) == 0)
                    {
                        // A dialog template sized the control for the smaller system glyph: grow it to fit the text
                        RECT rc{};
                        ::GetWindowRect(hChild, &rc);
                        ::MapWindowPoints(NULL, hParent, reinterpret_cast<POINT*>(&rc), 2);
                        int needed = Dpi(1) + Dpi(18) + Dpi(8) + TextWidth(hChild, WindowText(hChild)) + Dpi(2);
                        // ... but not over the next control on the same line
                        for (HWND hOther = ::GetWindow(hParent, GW_CHILD); hOther != NULL; hOther = ::GetWindow(hOther, GW_HWNDNEXT))
                        {
                            if (hOther == hChild || (::GetWindowLong(hOther, GWL_STYLE) & WS_VISIBLE) == 0)
                                continue;
                            RECT ro{};
                            ::GetWindowRect(hOther, &ro);
                            ::MapWindowPoints(NULL, hParent, reinterpret_cast<POINT*>(&ro), 2);
                            if (ro.left > rc.left && ro.top < rc.bottom && ro.bottom > rc.top && ro.right - ro.left < Dpi(2000))
                                needed = min(needed, static_cast<int>(ro.left - rc.left) - Dpi(4));
                        }
                        if (needed > rc.right - rc.left)
                            ::SetWindowPos(hChild, NULL, 0, 0, needed, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                    }
                    Attach(hChild, radio ? Kind::Radio : Kind::Check);
                }
            }
            else if (_wcsicmp(class_name, L"ComboBox") == 0)
            {
                if ((style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) != 0 || (style & 3) == CBS_SIMPLE)
                    continue;
                if (rows)
                {
                    ::SendMessage(hChild, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), Dpi(32) - 6);
                    ::SendMessage(hChild, CB_SETITEMHEIGHT, 0, Dpi(30));
                }
                else
                {
                    ::SendMessage(hChild, CB_SETITEMHEIGHT, 0, Dpi(26));
                }
                Attach(hChild, Kind::Combo);
                AttachComboList(hChild, dark);
                COMBOBOXINFO info{ sizeof(info) };
                if (::GetComboBoxInfo(hChild, &info) && info.hwndItem != NULL && info.hwndItem != hChild)
                    ::SendMessage(info.hwndItem, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(Dpi(7), 0));
            }
            else if (_wcsicmp(class_name, L"Edit") == 0)
            {
                ::SetWindowLong(hChild, GWL_STYLE, style & ~WS_BORDER);
                ::SetWindowLong(hChild, GWL_EXSTYLE, ::GetWindowLong(hChild, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));
                Attach(hChild, Kind::Edit);
                ::SendMessage(hChild, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(0, 0));
                ::SetWindowPos(hChild, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
                // A spin button inside it (CSpinEdit)
                HWND hSpin = ::FindWindowEx(hChild, NULL, UPDOWN_CLASS, nullptr);
                if (hSpin != NULL && (::GetWindowLong(hSpin, GWL_STYLE) & UDS_HORZ) == 0)
                    Attach(hSpin, Kind::Spin);
            }
            else if (_wcsicmp(class_name, UPDOWN_CLASSW) == 0)
            {
                if ((style & UDS_HORZ) == 0)
                    Attach(hChild, Kind::Spin);
            }
        }
    }

    HBRUSH OnCtlColor(HDC hdc, HWND hWnd, UINT nCtlColor)
    {
        if (hWnd == NULL)
            return NULL;
        bool dark{}, hc{};
        HWND hField = hWnd;
        auto iter = g_controls.find(hWnd);
        if (iter == g_controls.end())
        {
            // The edit box of an editable combo box
            HWND hParent = ::GetParent(hWnd);
            auto parent = (hParent != NULL) ? g_controls.find(hParent) : g_controls.end();
            if (parent == g_controls.end() || parent->second != Kind::Combo)
                return NULL;
            hField = hParent;
        }
        else if (iter->second != Kind::Edit && iter->second != Kind::ComboList && iter->second != Kind::Combo)
        {
            return NULL;
        }
        GetTheme(hField, dark, hc);
        if (hc)
            return NULL;
        const Palette p = GetPalette(dark);
        if (nCtlColor == CTLCOLOR_LISTBOX)
        {
            ::SetTextColor(hdc, p.text);
            ::SetBkColor(hdc, p.popup);
            return BrushFor(p.popup);
        }
        COLORREF fill = FieldFill(hField, p);
        if (hField != hWnd && ::GetFocus() == hWnd)
            fill = p.field_focus;
        ::SetTextColor(hdc, ::IsWindowEnabled(hWnd) ? p.text : p.text_disabled);
        ::SetBkColor(hdc, fill);
        return BrushFor(fill);
    }
}
