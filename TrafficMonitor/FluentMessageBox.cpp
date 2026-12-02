#include "stdafx.h"
#include "FluentMessageBox.h"
#include "TrafficMonitor.h"
#include "PolishDialogStyle.h"
#include "DarkModeHelper.h"
#include "FluentControls.h"
#include "IconFont.h"
#include "AccHelper.h"
#include "BaseDialog.h"
#include "DllFunctions.h"
#include "Common.h"
#include "WIC.h"
#include "IniHelper.h"
#include "WindowsSettingHelper.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <memory>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")

using Microsoft::WRL::ComPtr;

namespace
{
    const wchar_t* const FLUENT_MSG_CLASS = L"CheckIT.FluentMessageBox";
    const UINT_PTR BTN_SUBCLASS_ID = 0x43494642;    // 'CIFB'
    const UINT_PTR COPIED_TIMER_ID = 101;

    constexpr int ID_BTN_DETAILS_TOGGLE = 30001;
    constexpr int ID_BTN_COPY_DETAILS   = 30002;
    constexpr int ID_CHK_DONT_SHOW      = 30003;
    constexpr int ID_EDIT_BODY          = 30004;
    constexpr int ID_EDIT_DETAILS       = 30005;
    constexpr int ID_ACTION_BASE        = 31000;

    enum class ButtonKind
    {
        FooterPrimary,
        FooterSecondary,
        ActionCard,
        SubtlePill,
        CheckBox
    };

    struct ScopedGdiplus
    {
        ULONG_PTR token{};
        bool active{};

        ScopedGdiplus()
        {
            Gdiplus::GdiplusStartupInput input;
            active = (Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok);
        }
        ~ScopedGdiplus()
        {
            if (active)
                Gdiplus::GdiplusShutdown(token);
        }
    };

    std::wstring StripMnemonic(const std::wstring& s)
    {
        std::wstring out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i)
        {
            if (s[i] == L'&')
            {
                if (i + 1 < s.size() && s[i + 1] == L'&')
                {
                    out.push_back(L'&');
                    ++i;
                }
                continue;
            }
            out.push_back(s[i]);
        }
        return out;
    }

    std::wstring LoadFluentStr(const wchar_t* key, const wchar_t* fallback)
    {
        const std::wstring& from_sec = theApp.m_str_table.LoadText(key, L"fluent_dialog");
        if (!from_sec.empty())
            return from_sec;
        return fallback;
    }

    std::wstring LoadCommonStr(const wchar_t* key, const wchar_t* fallback)
    {
        CString s = CCommon::LoadText(key);
        if (!s.IsEmpty())
            return s.GetString();
        return fallback;
    }

    std::wstring NormalizeLineEndingsForEdit(const std::wstring& text)
    {
        std::wstring out;
        out.reserve(text.size() + 16);
        for (size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == L'\r')
            {
                out.push_back(L'\r');
                if (i + 1 >= text.size() || text[i + 1] != L'\n')
                    out.push_back(L'\n');
            }
            else if (text[i] == L'\n')
            {
                if (i == 0 || text[i - 1] != L'\r')
                    out.push_back(L'\r');
                out.push_back(L'\n');
            }
            else
            {
                out.push_back(text[i]);
            }
        }
        return out;
    }

    Gdiplus::Color ToGdip(COLORREF c, BYTE a = 255)
    {
        return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
    }

    void DrawVectorChevron(HDC hdc, float cx, float cy, float size, COLORREF color, int direction)
    {
        // direction: 0 = right, 1 = down, 2 = up
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const float pen_w = (std::max)(1.25f, size * 0.28f);
        Gdiplus::Pen pen(ToGdip(color), pen_w);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::PointF pts[3];
        if (direction == 0)
        {
            pts[0] = { cx - size * 0.45f, cy - size * 0.85f };
            pts[1] = { cx + size * 0.45f, cy };
            pts[2] = { cx - size * 0.45f, cy + size * 0.85f };
        }
        else if (direction == 1)
        {
            pts[0] = { cx - size * 0.85f, cy - size * 0.40f };
            pts[1] = { cx, cy + size * 0.45f };
            pts[2] = { cx + size * 0.85f, cy - size * 0.40f };
        }
        else
        {
            pts[0] = { cx - size * 0.85f, cy + size * 0.40f };
            pts[1] = { cx, cy - size * 0.45f };
            pts[2] = { cx + size * 0.85f, cy + size * 0.40f };
        }
        g.DrawLines(&pen, pts, 3);
    }

    void DrawVectorCheckmark(HDC hdc, const CRect& box, COLORREF color, float stroke)
    {
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen pen(ToGdip(color), stroke);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        const float x = static_cast<float>(box.left);
        const float y = static_cast<float>(box.top);
        const float w = static_cast<float>(box.Width());
        const float h = static_cast<float>(box.Height());
        Gdiplus::PointF pts[3]{
            { x + w * 0.24f, y + h * 0.52f },
            { x + w * 0.43f, y + h * 0.71f },
            { x + w * 0.78f, y + h * 0.30f }
        };
        g.DrawLines(&pen, pts, 3);
    }

    struct StatusBadgeColors
    {
        COLORREF fill{};
        COLORREF ring{};
        COLORREF fg{};
        wchar_t glyph{ 0 };
    };

    StatusBadgeColors ResolveStatusBadge(CheckitDialogIcon icon, const Win11DialogTheme& theme)
    {
        StatusBadgeColors c{};
        if (theme.high_contrast)
        {
            c.fill = ::GetSysColor(COLOR_BTNFACE);
            c.ring = ::GetSysColor(COLOR_WINDOWTEXT);
            c.fg = ::GetSysColor(COLOR_WINDOWTEXT);
        }
        switch (icon)
        {
        case CheckitDialogIcon::Info:
            c.glyph = L'\xE946';
            if (!theme.high_contrast)
            {
                c.fill = theme.dark ? RGB(0x1A, 0x31, 0x47) : RGB(0xE6, 0xF2, 0xFC);
                c.ring = theme.dark ? RGB(0x28, 0x4B, 0x6B) : RGB(0xC2, 0xDE, 0xF6);
                c.fg = theme.dark ? RGB(0x60, 0xCD, 0xFF) : RGB(0x00, 0x5F, 0xB8);
            }
            break;
        case CheckitDialogIcon::Warning:
            c.glyph = L'\xE7BA';
            if (!theme.high_contrast)
            {
                c.fill = theme.dark ? RGB(0x3D, 0x30, 0x14) : RGB(0xFF, 0xF4, 0xCE);
                c.ring = theme.dark ? RGB(0x63, 0x4E, 0x1E) : RGB(0xEE, 0xD2, 0x84);
                c.fg = theme.dark ? RGB(0xFC, 0xE1, 0x00) : RGB(0x9D, 0x5D, 0x00);
            }
            break;
        case CheckitDialogIcon::Error:
            c.glyph = L'\xEA39';
            if (!theme.high_contrast)
            {
                c.fill = theme.dark ? RGB(0x44, 0x1E, 0x22) : RGB(0xFD, 0xE7, 0xE9);
                c.ring = theme.dark ? RGB(0x6E, 0x30, 0x37) : RGB(0xF3, 0xBD, 0xC2);
                c.fg = theme.dark ? RGB(0xFF, 0x99, 0xA4) : RGB(0xC4, 0x2B, 0x1C);
            }
            break;
        case CheckitDialogIcon::Question:
            c.glyph = L'\xE9CE';
            if (!theme.high_contrast)
            {
                c.fill = Fluent::Blend(theme.accent, theme.dark ? theme.window_bg : RGB(0xFF, 0xFF, 0xFF), theme.dark ? 0.80f : 0.87f);
                c.ring = Fluent::Blend(theme.accent, theme.dark ? theme.window_bg : RGB(0xFF, 0xFF, 0xFF), theme.dark ? 0.60f : 0.68f);
                c.fg = theme.accent;
            }
            break;
        default:
            break;
        }
        return c;
    }

    void DrawStatusBadge(HDC hdc, const CRect& rc, CheckitDialogIcon icon, const Win11DialogTheme& theme, int dpi, HFONT icon_font)
    {
        if (icon == CheckitDialogIcon::None || rc.IsRectEmpty())
            return;

        const StatusBadgeColors c = ResolveStatusBadge(icon, theme);
        const float border_w = static_cast<float>((std::max)(1, MulDiv(1, dpi, 96)));

        {
            Gdiplus::Graphics g(hdc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

            const float inset = border_w * 0.5f;
            Gdiplus::RectF rf(
                static_cast<float>(rc.left) + inset,
                static_cast<float>(rc.top) + inset,
                static_cast<float>(rc.Width()) - inset * 2.0f,
                static_cast<float>(rc.Height()) - inset * 2.0f);

            Gdiplus::SolidBrush fill_brush(ToGdip(c.fill));
            g.FillEllipse(&fill_brush, rf);

            Gdiplus::Pen ring_pen(ToGdip(c.ring), border_w);
            g.DrawEllipse(&ring_pen, rf);
        }

        if (c.glyph != 0 && icon_font != nullptr && CheckitIconFont::HasGlyph(c.glyph))
        {
            HGDIOBJ old_f = ::SelectObject(hdc, icon_font);
            ::SetBkMode(hdc, TRANSPARENT);
            ::SetTextColor(hdc, c.fg);
            wchar_t buf[2]{ c.glyph, 0 };
            CRect rc_txt = rc;
            ::DrawTextW(hdc, buf, 1, &rc_txt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            ::SelectObject(hdc, old_f);
            return;
        }

        // Crisp vector fallback when no icon font is installed
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const float cx = (rc.left + rc.right) * 0.5f;
        const float cy = (rc.top + rc.bottom) * 0.5f;
        const float u = static_cast<float>(rc.Width()) / 32.0f;
        Gdiplus::Pen pen(ToGdip(c.fg), (std::max)(1.6f, 2.0f * u));
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        Gdiplus::SolidBrush brush(ToGdip(c.fg));

        if (icon == CheckitDialogIcon::Info)
        {
            g.FillEllipse(&brush, cx - 1.4f * u, cy - 6.8f * u, 2.8f * u, 2.8f * u);
            g.DrawLine(&pen, cx, cy - 1.8f * u, cx, cy + 6.4f * u);
        }
        else if (icon == CheckitDialogIcon::Warning)
        {
            g.DrawLine(&pen, cx, cy - 6.2f * u, cx, cy + 1.6f * u);
            g.FillEllipse(&brush, cx - 1.4f * u, cy + 4.4f * u, 2.8f * u, 2.8f * u);
        }
        else if (icon == CheckitDialogIcon::Error)
        {
            const float r = 4.8f * u;
            g.DrawLine(&pen, cx - r, cy - r, cx + r, cy + r);
            g.DrawLine(&pen, cx + r, cy - r, cx - r, cy + r);
        }
        else if (icon == CheckitDialogIcon::Question)
        {
            g.DrawArc(&pen, cx - 3.6f * u, cy - 6.8f * u, 7.2f * u, 6.4f * u, 180.0f, 210.0f);
            g.DrawLine(&pen, cx, cy - 0.5f * u, cx, cy + 2.0f * u);
            g.FillEllipse(&brush, cx - 1.3f * u, cy + 4.6f * u, 2.6f * u, 2.6f * u);
        }
    }

    bool SaveBitmapToPng(HBITMAP hBmp, int width, int height, const std::wstring& path)
    {
        IWICImagingFactory* wic = CWICFactory::GetWIC();
        if (wic == nullptr || hBmp == nullptr || width <= 0 || height <= 0)
            return false;

        ComPtr<IWICBitmap> wic_bmp;
        if (FAILED(wic->CreateBitmapFromHBITMAP(hBmp, nullptr, WICBitmapIgnoreAlpha, &wic_bmp)))
            return false;

        ComPtr<IWICFormatConverter> converter;
        if (FAILED(wic->CreateFormatConverter(&converter))
            || FAILED(converter->Initialize(wic_bmp.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
            return false;

        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        if (FAILED(wic->CreateStream(&stream))
            || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
            || FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
            || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))
            || FAILED(encoder->CreateNewFrame(&frame, nullptr))
            || FAILED(frame->Initialize(nullptr))
            || FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height))))
            return false;

        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&fmt))
            || FAILED(frame->WriteSource(converter.Get(), nullptr))
            || FAILED(frame->Commit())
            || FAILED(encoder->Commit()))
            return false;
        return true;
    }

    class CFluentMessageBoxWindow
    {
    public:
        struct ButtonMeta
        {
            CFluentMessageBoxWindow* owner{};
            ButtonKind kind{ ButtonKind::FooterSecondary };
            wchar_t glyph{ 0 };
            bool destructive{ false };
            bool hot{ false };
            bool tracking{ false };
            int chevron_dir{ -1 };          // -1 none, 0 right, 1 down, 2 up
        };

        explicit CFluentMessageBoxWindow(const CheckitDialogOptions& opts)
            : m_opts(opts)
        {
            NormalizeOptions();
        }

        ~CFluentMessageBoxWindow()
        {
            DestroyFonts();
            if (m_card_brush != nullptr)
                ::DeleteObject(m_card_brush);
        }

        int RunModal()
        {
            ScopedGdiplus gdip;
            EnsureClassRegistered();

            m_test_mode = false;
            m_dark = ResolveLiveDark();
            m_high_contrast = CDarkModeHelper::QueryHighContrast();
            m_dpi = ResolveInitialDpi(m_opts.owner);

            HWND owner = (m_opts.owner != nullptr && ::IsWindow(m_opts.owner)) ? m_opts.owner : nullptr;
            const bool disable_owner = (owner != nullptr && ::IsWindowEnabled(owner) && ::IsWindowVisible(owner));

            if (!CreateDialogWindow(owner, true))
                return m_cancel_id;

            if (disable_owner)
                ::EnableWindow(owner, FALSE);

            CenterWindow(owner);
            ::ShowWindow(m_hwnd, SW_SHOWNORMAL);
            ::UpdateWindow(m_hwnd);
            if (m_opts.topmost)
                ::SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            if (m_opts.topmost || owner == nullptr)
            {
                ::SetForegroundWindow(m_hwnd);
                // A process started from the background (a second launch of CheckIT, an autorun) may not take the
                // foreground, and the box then opened behind every window with only a taskbar flash. Borrow the
                // foreground thread's input state; if Windows still refuses, at least put the box on top of the others.
                HWND fg = ::GetForegroundWindow();
                if (fg != m_hwnd)
                {
                    const DWORD fg_thread = (fg != nullptr ? ::GetWindowThreadProcessId(fg, nullptr) : 0);
                    const DWORD this_thread = ::GetCurrentThreadId();
                    const bool attached = (fg_thread != 0 && fg_thread != this_thread && ::AttachThreadInput(this_thread, fg_thread, TRUE));
                    ::BringWindowToTop(m_hwnd);
                    ::SetForegroundWindow(m_hwnd);
                    if (attached)
                        ::AttachThreadInput(this_thread, fg_thread, FALSE);
                    if (!m_opts.topmost && ::GetForegroundWindow() != m_hwnd)
                    {
                        ::SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
                        ::SetWindowPos(m_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                        FLASHWINFO flash{ sizeof(FLASHWINFO), m_hwnd, FLASHW_ALL | FLASHW_TIMERNOFG, 3, 0 };
                        ::FlashWindowEx(&flash);
                    }
                }
            }

            if (m_default_btn_hwnd != nullptr && ::IsWindow(m_default_btn_hwnd))
                ::SetFocus(m_default_btn_hwnd);

            MSG msg{};
            bool repost_quit = false;
            WPARAM quit_code = 0;
            while (!m_done && m_hwnd != nullptr && ::IsWindow(m_hwnd))
            {
                const BOOL r = ::GetMessageW(&msg, nullptr, 0, 0);
                if (r == 0)
                {
                    repost_quit = true;
                    quit_code = msg.wParam;
                    break;
                }
                if (r < 0)
                    break;

                if (msg.message == WM_KEYDOWN && msg.wParam == 'C' && (::GetKeyState(VK_CONTROL) & 0x8000) != 0)
                {
                    if (!FocusHasEditSelection())
                    {
                        CopyAllToClipboard();
                        continue;
                    }
                }
                if (!::IsDialogMessageW(m_hwnd, &msg))
                {
                    ::TranslateMessage(&msg);
                    ::DispatchMessageW(&msg);
                }
            }

            if (m_opts.dont_show_again_checked != nullptr && m_chk_hwnd != nullptr && ::IsWindow(m_chk_hwnd))
                *m_opts.dont_show_again_checked = (::SendMessageW(m_chk_hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED);

            if (disable_owner && ::IsWindow(owner))
                ::EnableWindow(owner, TRUE);

            if (m_hwnd != nullptr && ::IsWindow(m_hwnd))
                ::DestroyWindow(m_hwnd);
            m_hwnd = nullptr;

            if (disable_owner && ::IsWindow(owner))
                ::SetActiveWindow(owner);

            if (repost_quit)
                ::PostQuitMessage(static_cast<int>(quit_code));

            return m_result;
        }

        bool RenderOffscreenToPng(bool dark, int dpi, const std::wstring& path, int& out_w, int& out_h)
        {
            ScopedGdiplus gdip;
            EnsureClassRegistered();

            m_test_mode = true;
            m_dark = dark;
            m_high_contrast = false;
            m_dpi = dpi > 0 ? dpi : 96;

            if (!CreateDialogWindow(nullptr, false))
                return false;

            const bool ok = CaptureHiddenToPng(path, out_w, out_h);

            if (m_hwnd != nullptr && ::IsWindow(m_hwnd))
                ::DestroyWindow(m_hwnd);
            m_hwnd = nullptr;
            return ok;
        }

    private:
        CheckitDialogOptions m_opts;
        HWND m_hwnd{ nullptr };
        HWND m_default_btn_hwnd{ nullptr };
        HWND m_details_toggle_hwnd{ nullptr };
        HWND m_copy_btn_hwnd{ nullptr };
        HWND m_chk_hwnd{ nullptr };
        HWND m_body_edit_hwnd{ nullptr };
        HWND m_details_edit_hwnd{ nullptr };
        std::vector<HWND> m_action_hwnds;
        std::vector<HWND> m_footer_hwnds;
        std::vector<std::unique_ptr<ButtonMeta>> m_btn_metas;

        bool m_test_mode{ false };
        bool m_dark{ false };
        bool m_high_contrast{ false };
        int m_dpi{ 96 };
        bool m_details_expanded{ false };
        bool m_copied_feedback{ false };
        bool m_body_in_card{ false };
        bool m_done{ false };
        int m_result{ IDOK };
        int m_default_id{ IDOK };
        int m_cancel_id{ IDCANCEL };

        HFONT m_title_font{ nullptr };
        HFONT m_body_font{ nullptr };
        HFONT m_button_font{ nullptr };
        HFONT m_details_font{ nullptr };
        HFONT m_badge_icon_font{ nullptr };
        HFONT m_small_icon_font{ nullptr };
        HBRUSH m_card_brush{ nullptr };

        // Computed client layout rects (physical px)
        int m_client_w{ 0 };
        int m_client_h{ 0 };
        int m_footer_y{ 0 };
        CRect m_rc_badge;
        CRect m_rc_title;
        CRect m_rc_body;
        CRect m_rc_body_card;
        CRect m_rc_details_card;

        int Scale(int dip) const
        {
            return MulDiv(dip, m_dpi, 96);
        }

        Win11DialogTheme CurrentTheme() const
        {
            return Win11DialogTheme::Resolve(m_dark, m_high_contrast);
        }

        static bool ResolveLiveDark()
        {
            // The same rule as CDarkModeHelper::Update(), evaluated live: the dialog can open before
            // CDarkModeHelper::Init() (second instance) or on a worker thread (update check, sensor errors).
            if (CDarkModeHelper::QueryHighContrast() || !CDarkModeHelper::IsDarkModeSupported())
                return false;
            CWindowsSettingHelper::CheckWindows10LightTheme();
            if (CWindowsSettingHelper::IsAppsLightTheme())
                return false;
            if (theApp.m_config_path.empty())
                return true;
            CIniHelper ini{ theApp.m_config_path };
            return ini.GetBool(L"general", L"app_dark_mode", true);
        }

        static int ResolveInitialDpi(HWND owner)
        {
            UINT dpi = 0;
            if (owner != nullptr && ::IsWindow(owner))
                dpi = CDllFunctions::GetWindowDpi(owner);
            if (dpi == 0)
            {
                HDC hdc = ::GetDC(nullptr);
                if (hdc != nullptr)
                {
                    dpi = static_cast<UINT>(::GetDeviceCaps(hdc, LOGPIXELSY));
                    ::ReleaseDC(nullptr, hdc);
                }
            }
            return dpi > 0 ? static_cast<int>(dpi) : 96;
        }

        void NormalizeOptions()
        {
            if (m_opts.window_title.empty())
                m_opts.window_title = APP_NAME;
            if (m_opts.title.empty())
                m_opts.title = m_opts.window_title;
            if (m_opts.dont_show_again_label.empty())
                m_opts.dont_show_again_label = LoadFluentStr(L"TXT_DLG_DONT_SHOW_AGAIN", L"Don't show this again");
            if (m_opts.buttons.empty())
            {
                CheckitDialogButton ok;
                ok.id = IDOK;
                ok.label = LoadCommonStr(L"TXT_OK", L"OK");
                ok.primary = true;
                ok.is_cancel = true;
                m_opts.buttons.push_back(ok);
            }

            m_details_expanded = m_opts.details_expanded && !m_opts.details.empty();

            m_default_id = m_opts.buttons.front().id;
            m_cancel_id = m_opts.buttons.back().id;
            bool found_primary = false;
            bool found_cancel = false;
            for (const auto& b : m_opts.buttons)
            {
                if (b.primary && !found_primary)
                {
                    m_default_id = b.id;
                    found_primary = true;
                }
                if (b.is_cancel && !found_cancel)
                {
                    m_cancel_id = b.id;
                    found_cancel = true;
                }
            }
            if (!found_primary)
                m_opts.buttons.front().primary = true;
            m_result = m_cancel_id;
        }

        static void EnsureClassRegistered()
        {
            static bool registered = false;
            if (registered)
                return;
            WNDCLASSEXW wc{ sizeof(wc) };
            wc.style = CS_DBLCLKS;
            wc.lpfnWndProc = StaticWndProc;
            wc.hInstance = ::GetModuleHandleW(nullptr);
            wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
            wc.hbrBackground = nullptr;
            wc.lpszClassName = FLUENT_MSG_CLASS;
            ::RegisterClassExW(&wc);
            registered = true;
        }

        void DestroyFonts()
        {
            auto del = [](HFONT& f) {
                if (f != nullptr)
                {
                    ::DeleteObject(f);
                    f = nullptr;
                }
            };
            del(m_title_font);
            del(m_body_font);
            del(m_button_font);
            del(m_details_font);
            del(m_badge_icon_font);
            del(m_small_icon_font);
        }

        static HFONT DetachCFont(CFont& f)
        {
            return static_cast<HFONT>(f.Detach());
        }

        void RebuildFonts()
        {
            DestroyFonts();
            CFont tmp;
            //A whole sentence as the heading reads better one step smaller (Win11 type ramp: Subtitle 20 px -> Body Large 16 px)
            Win11DialogDraw::CreateUiFont(tmp, m_opts.title.size() > 60 ? 120 : 145, FW_SEMIBOLD, m_dpi, true);
            m_title_font = DetachCFont(tmp);
            Win11DialogDraw::CreateUiFont(tmp, 95, FW_NORMAL, m_dpi, false);
            m_body_font = DetachCFont(tmp);
            Win11DialogDraw::CreateUiFont(tmp, 92, FW_NORMAL, m_dpi, false);
            m_button_font = DetachCFont(tmp);
            Win11DialogDraw::CreateUiFont(tmp, 88, FW_NORMAL, m_dpi, false);
            m_details_font = DetachCFont(tmp);

            Win11DialogDraw::CreateFluentIconFont(tmp, Scale(16));
            m_badge_icon_font = DetachCFont(tmp);
            Win11DialogDraw::CreateFluentIconFont(tmp, Scale(12));
            m_small_icon_font = DetachCFont(tmp);
        }

        void RebuildBrushes()
        {
            if (m_card_brush != nullptr)
                ::DeleteObject(m_card_brush);
            const Win11DialogTheme theme = CurrentTheme();
            m_card_brush = ::CreateSolidBrush(theme.card_bg);
        }

        void ApplyDwmFrame()
        {
            if (m_hwnd == nullptr)
                return;
            CDarkModeHelper::ApplyWindowFrame(m_hwnd, m_dark && !m_high_contrast);
            if (theApp.m_win_version.GetBuildNumber() >= 22000)
            {
                const Win11DialogTheme theme = CurrentTheme();
                COLORREF cap = m_high_contrast ? 0xFFFFFFFFu : theme.window_bg;
                COLORREF txt = m_high_contrast ? 0xFFFFFFFFu : theme.text_primary;
                COLORREF brd = m_high_contrast ? 0xFFFFFFFFu : theme.card_border;
                ::DwmSetWindowAttribute(m_hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &cap, sizeof(cap));
                ::DwmSetWindowAttribute(m_hwnd, 36 /*DWMWA_TEXT_COLOR*/, &txt, sizeof(txt));
                ::DwmSetWindowAttribute(m_hwnd, 34 /*DWMWA_BORDER_COLOR*/, &brd, sizeof(brd));
            }
        }

        bool CreateDialogWindow(HWND owner, bool interactive)
        {
            DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
            DWORD ex_style = WS_EX_CONTROLPARENT | WS_EX_DLGMODALFRAME;
            if (interactive && (owner == nullptr || !::IsWindowVisible(owner)))
                ex_style |= WS_EX_APPWINDOW;
            if (interactive && m_opts.topmost)
                ex_style |= WS_EX_TOPMOST;

            m_hwnd = ::CreateWindowExW(
                ex_style,
                FLUENT_MSG_CLASS,
                m_opts.window_title.c_str(),
                style,
                0, 0, 420, 200,
                owner,
                nullptr,
                ::GetModuleHandleW(nullptr),
                this);
            if (m_hwnd == nullptr)
                return false;

            if (!m_test_mode)
            {
                UINT actual_dpi = CDllFunctions::GetWindowDpi(m_hwnd);
                if (actual_dpi > 0)
                    m_dpi = static_cast<int>(actual_dpi);
            }

            RebuildFonts();
            RebuildBrushes();
            ApplyDwmFrame();
            CreateChildControls();
            UpdateAccessibleProps();
            RecalcLayoutAndResize(false);
            return true;
        }

        HWND CreateSubclassedButton(int id, const std::wstring& text, DWORD extra_style, ButtonKind kind,
            wchar_t glyph = 0, bool destructive = false, int chevron_dir = -1)
        {
            HWND hBtn = ::CreateWindowExW(
                0,
                WC_BUTTONW,
                text.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | extra_style,
                0, 0, 80, 32,
                m_hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                ::GetModuleHandleW(nullptr),
                nullptr);
            if (hBtn == nullptr)
                return nullptr;

            ::SendMessageW(hBtn, WM_SETFONT, reinterpret_cast<WPARAM>(m_button_font), FALSE);

            auto meta = std::make_unique<ButtonMeta>();
            meta->owner = this;
            meta->kind = kind;
            meta->glyph = glyph;
            meta->destructive = destructive;
            meta->chevron_dir = chevron_dir;
            ButtonMeta* raw = meta.get();
            m_btn_metas.push_back(std::move(meta));

            ::SetWindowSubclass(hBtn, ButtonSubclassProc, BTN_SUBCLASS_ID, reinterpret_cast<DWORD_PTR>(raw));

            const std::wstring acc_name = StripMnemonic(text);
            if (!acc_name.empty())
                CAccHelper::SetName(hBtn, acc_name.c_str());

            return hBtn;
        }

        HWND CreateReadOnlyEdit(int id, const std::wstring& content, HFONT font)
        {
            HWND hEdit = ::CreateWindowExW(
                0,
                WC_EDITW,
                NormalizeLineEndingsForEdit(content).c_str(),
                WS_CHILD | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                0, 0, 100, 80,
                m_hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                ::GetModuleHandleW(nullptr),
                nullptr);
            if (hEdit != nullptr)
            {
                ::SendMessageW(hEdit, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
                CDarkModeHelper::ApplyControlTheme(hEdit, m_dark && !m_high_contrast);
            }
            return hEdit;
        }

        void CreateChildControls()
        {
            // Stacked action cards
            m_action_hwnds.clear();
            for (size_t i = 0; i < m_opts.actions.size(); ++i)
            {
                const auto& act = m_opts.actions[i];
                HWND hAct = CreateSubclassedButton(
                    ID_ACTION_BASE + static_cast<int>(i),
                    act.label,
                    BS_PUSHBUTTON,
                    ButtonKind::ActionCard,
                    act.glyph,
                    act.destructive,
                    0 /*right chevron*/);
                m_action_hwnds.push_back(hAct);
            }

            // Optional expandable details controls
            if (!m_opts.details.empty())
            {
                const std::wstring toggle_lbl = m_details_expanded
                    ? LoadFluentStr(L"TXT_DLG_HIDE_DETAILS", L"Hide details")
                    : LoadFluentStr(L"TXT_DLG_SHOW_DETAILS", L"Show details");
                m_details_toggle_hwnd = CreateSubclassedButton(
                    ID_BTN_DETAILS_TOGGLE,
                    toggle_lbl,
                    BS_PUSHBUTTON,
                    ButtonKind::SubtlePill,
                    0,
                    false,
                    m_details_expanded ? 2 /*up*/ : 1 /*down*/);

                if (m_opts.allow_copy_details)
                {
                    m_copy_btn_hwnd = CreateSubclassedButton(
                        ID_BTN_COPY_DETAILS,
                        LoadFluentStr(L"TXT_DLG_COPY", L"Copy"),
                        BS_PUSHBUTTON,
                        ButtonKind::SubtlePill,
                        L'\xE8C8');
                }

                m_details_edit_hwnd = CreateReadOnlyEdit(ID_EDIT_DETAILS, m_opts.details, m_details_font);
                if (m_details_edit_hwnd != nullptr)
                {
                    CAccHelper::SetName(m_details_edit_hwnd, LoadFluentStr(L"TXT_DLG_SHOW_DETAILS", L"Details").c_str());
                    ::ShowWindow(m_details_edit_hwnd, m_details_expanded ? SW_SHOW : SW_HIDE);
                }
            }

            // Optional "Don't show this again" checkbox
            if (m_opts.show_dont_show_again)
            {
                m_chk_hwnd = CreateSubclassedButton(
                    ID_CHK_DONT_SHOW,
                    m_opts.dont_show_again_label,
                    BS_AUTOCHECKBOX,
                    ButtonKind::CheckBox);
            }

            // Footer buttons
            m_footer_hwnds.clear();
            m_default_btn_hwnd = nullptr;
            for (const auto& btn : m_opts.buttons)
            {
                const bool is_def = (btn.id == m_default_id);
                HWND hBtn = CreateSubclassedButton(
                    btn.id,
                    btn.label,
                    is_def ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON,
                    btn.primary ? ButtonKind::FooterPrimary : ButtonKind::FooterSecondary);
                m_footer_hwnds.push_back(hBtn);
                if (is_def)
                    m_default_btn_hwnd = hBtn;
            }
        }

        void UpdateAccessibleProps()
        {
            if (m_hwnd == nullptr)
                return;
            CAccHelper::SetRole(m_hwnd, ROLE_SYSTEM_DIALOG);
            CAccHelper::SetName(m_hwnd, m_opts.title.c_str());
            if (!m_opts.body.empty())
                CAccHelper::SetDescription(m_hwnd, m_opts.body.c_str());
        }

        int MeasureSingleLineWidth(HDC hdc, HFONT font, const std::wstring& text, bool strip_amp) const
        {
            const std::wstring s = strip_amp ? StripMnemonic(text) : text;
            HGDIOBJ old_f = ::SelectObject(hdc, font);
            RECT rc{ 0, 0, 0, 0 };
            ::DrawTextW(hdc, s.c_str(), static_cast<int>(s.size()), &rc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            ::SelectObject(hdc, old_f);
            return rc.right - rc.left;
        }

        int MeasureWrapped(HDC hdc, HFONT font, const std::wstring& text, int width) const
        {
            if (text.empty() || width <= 8)
                return 0;
            HGDIOBJ old_f = ::SelectObject(hdc, font);
            RECT rc{ 0, 0, width, 0 };
            ::DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &rc, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
            TEXTMETRICW tm{};
            ::GetTextMetricsW(hdc, &tm);
            ::SelectObject(hdc, old_f);
            return (std::max)(static_cast<int>(rc.bottom - rc.top), static_cast<int>(tm.tmHeight));
        }

        void RecalcLayoutAndResize(bool keep_top_left)
        {
            if (m_hwnd == nullptr)
                return;

            HDC hdc = ::GetDC(m_hwnd);
            if (hdc == nullptr)
                return;

            const int pad_x = Scale(24);
            const int pad_top = Scale(20);
            const int pad_bottom = Scale(20);
            const int badge_sz = Scale(32);
            const int badge_gap = Scale(14);
            const int btn_h = Scale(32);
            const int btn_gap = Scale(8);
            const int footer_h = Scale(64);
            const bool has_badge = (m_opts.icon != CheckitDialogIcon::None);

            // Compute footer button widths first so dialog is always wide enough for buttons
            std::vector<int> btn_widths;
            int total_footer_btns_w = 0;
            const int min_btn_w = Scale(88);
            for (const auto& btn : m_opts.buttons)
            {
                const int tw = MeasureSingleLineWidth(hdc, m_button_font, btn.label, true);
                const int w = (std::max)(min_btn_w, tw + Scale(32));
                btn_widths.push_back(w);
                total_footer_btns_w += w;
            }
            if (btn_widths.size() > 1)
                total_footer_btns_w += btn_gap * static_cast<int>(btn_widths.size() - 1);

            // Choose a comfortable Windows 11 dialog width
            int pref_w_dip = 420;
            if (!m_opts.details.empty() && m_details_expanded)
                pref_w_dip = 540;
            else if (!m_opts.actions.empty())
                pref_w_dip = 440;
            else if (m_opts.body.size() > 260)
                pref_w_dip = 500;
            else if (m_opts.body.size() > 120 || m_opts.buttons.size() >= 3)
                pref_w_dip = 460;

            int client_w = (std::max)(Scale(pref_w_dip), total_footer_btns_w + pad_x * 2);

            // Clamp to work area width
            RECT rc_work{};
            ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &rc_work, 0);
            const int max_w = (std::max)(Scale(360), static_cast<int>(rc_work.right - rc_work.left) - Scale(64));
            if (!m_test_mode && client_w > max_w)
                client_w = max_w;

            const int text_left = has_badge ? (pad_x + badge_sz + badge_gap) : pad_x;
            const int text_w = (std::max)(Scale(160), client_w - text_left - pad_x);

            int y = pad_top;

            // Header row: status badge + title
            const int title_h = MeasureWrapped(hdc, m_title_font, m_opts.title, text_w);
            if (has_badge)
            {
                if (title_h < badge_sz)
                {
                    m_rc_badge.SetRect(pad_x, y, pad_x + badge_sz, y + badge_sz);
                    const int ty = y + (badge_sz - title_h) / 2;
                    m_rc_title.SetRect(text_left, ty, text_left + text_w, ty + title_h);
                    y += badge_sz;
                }
                else
                {
                    m_rc_badge.SetRect(pad_x, y + Scale(2), pad_x + badge_sz, y + Scale(2) + badge_sz);
                    m_rc_title.SetRect(text_left, y, text_left + text_w, y + title_h);
                    y += title_h;
                }
            }
            else
            {
                m_rc_badge.SetRectEmpty();
                m_rc_title.SetRect(text_left, y, text_left + text_w, y + title_h);
                y += title_h;
            }

            // Body text (directly drawn, or inside a scrollable card if very long)
            m_rc_body.SetRectEmpty();
            m_rc_body_card.SetRectEmpty();
            m_body_in_card = false;
            if (!m_opts.body.empty())
            {
                y += Scale(10);
                const int body_h = MeasureWrapped(hdc, m_body_font, m_opts.body, text_w);
                const int max_direct_body_h = Scale(240);
                if (body_h <= max_direct_body_h)
                {
                    m_rc_body.SetRect(text_left, y, text_left + text_w, y + body_h);
                    y += body_h;
                    if (m_body_edit_hwnd != nullptr)
                        ::ShowWindow(m_body_edit_hwnd, SW_HIDE);
                }
                else
                {
                    m_body_in_card = true;
                    const int card_h = Scale(220);
                    m_rc_body_card.SetRect(text_left, y, client_w - pad_x, y + card_h);
                    if (m_body_edit_hwnd == nullptr)
                    {
                        m_body_edit_hwnd = CreateReadOnlyEdit(ID_EDIT_BODY, m_opts.body, m_body_font);
                        if (m_body_edit_hwnd != nullptr)
                            CAccHelper::SetName(m_body_edit_hwnd, m_opts.title.c_str());
                    }
                    if (m_body_edit_hwnd != nullptr)
                    {
                        const int inset = Scale(10);
                        ::SetWindowPos(m_body_edit_hwnd, nullptr,
                            m_rc_body_card.left + inset, m_rc_body_card.top + inset,
                            m_rc_body_card.Width() - inset * 2, m_rc_body_card.Height() - inset * 2,
                            SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                    }
                    y += card_h;
                }
            }

            // Stacked action cards
            if (!m_action_hwnds.empty())
            {
                y += Scale(16);
                const int act_h = Scale(38);
                const int act_gap = Scale(8);
                const int act_w = client_w - pad_x * 2;
                for (size_t i = 0; i < m_action_hwnds.size(); ++i)
                {
                    if (m_action_hwnds[i] != nullptr)
                    {
                        ::SetWindowPos(m_action_hwnds[i], nullptr, pad_x, y, act_w, act_h, SWP_NOZORDER | SWP_NOACTIVATE);
                    }
                    y += act_h;
                    if (i + 1 < m_action_hwnds.size())
                        y += act_gap;
                }
            }

            // Expandable details row + card
            m_rc_details_card.SetRectEmpty();
            if (!m_opts.details.empty())
            {
                y += Scale(14);
                const int det_left = m_opts.body.empty() ? pad_x : text_left;
                const int det_w = client_w - det_left - pad_x;
                const int pill_h = Scale(28);

                if (m_details_toggle_hwnd != nullptr)
                {
                    const std::wstring toggle_lbl = m_details_expanded
                        ? LoadFluentStr(L"TXT_DLG_HIDE_DETAILS", L"Hide details")
                        : LoadFluentStr(L"TXT_DLG_SHOW_DETAILS", L"Show details");
                    ::SetWindowTextW(m_details_toggle_hwnd, toggle_lbl.c_str());
                    for (auto& m : m_btn_metas)
                    {
                        if (m->kind == ButtonKind::SubtlePill && m->chevron_dir >= 1)
                            m->chevron_dir = m_details_expanded ? 2 : 1;
                    }
                    const int tw = MeasureSingleLineWidth(hdc, m_button_font, toggle_lbl, true);
                    const int pill_w = (std::min)(det_w, tw + Scale(38));
                    ::SetWindowPos(m_details_toggle_hwnd, nullptr, det_left, y, pill_w, pill_h, SWP_NOZORDER | SWP_NOACTIVATE);
                }

                if (m_copy_btn_hwnd != nullptr)
                {
                    const std::wstring copy_lbl = m_copied_feedback
                        ? LoadFluentStr(L"TXT_DLG_COPIED", L"Copied")
                        : LoadFluentStr(L"TXT_DLG_COPY", L"Copy");
                    ::SetWindowTextW(m_copy_btn_hwnd, copy_lbl.c_str());
                    const int tw = MeasureSingleLineWidth(hdc, m_button_font, copy_lbl, true);
                    const int copy_w = (std::max)(Scale(76), tw + Scale(36));
                    ::SetWindowPos(m_copy_btn_hwnd, nullptr, client_w - pad_x - copy_w, y, copy_w, pill_h, SWP_NOZORDER | SWP_NOACTIVATE);
                }

                y += pill_h;

                if (m_details_expanded && m_details_edit_hwnd != nullptr)
                {
                    y += Scale(8);
                    const int inset = Scale(10);
                    const int inner_w = (std::max)(Scale(120), det_w - inset * 2 - Scale(18));
                    const int meas_h = MeasureWrapped(hdc, m_details_font, m_opts.details, inner_w);
                    const int max_card_h = Scale(m_opts.body.empty() ? 260 : 190);
                    const int min_card_h = Scale(90);
                    const int card_h = (std::max)(min_card_h, (std::min)(max_card_h, meas_h + inset * 2 + Scale(8)));
                    m_rc_details_card.SetRect(det_left, y, client_w - pad_x, y + card_h);

                    ::SetWindowPos(m_details_edit_hwnd, nullptr,
                        m_rc_details_card.left + inset, m_rc_details_card.top + inset,
                        m_rc_details_card.Width() - inset * 2, m_rc_details_card.Height() - inset * 2,
                        SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                    y += card_h;
                }
                else if (m_details_edit_hwnd != nullptr)
                {
                    ::ShowWindow(m_details_edit_hwnd, SW_HIDE);
                }
            }

            // Optional "Don't show this again" checkbox
            if (m_chk_hwnd != nullptr)
            {
                y += Scale(14);
                const int chk_left = text_left;
                const int chk_w = client_w - chk_left - pad_x;
                const int chk_h = Scale(24);
                ::SetWindowPos(m_chk_hwnd, nullptr, chk_left, y, chk_w, chk_h, SWP_NOZORDER | SWP_NOACTIVATE);
                y += chk_h;
            }

            y += pad_bottom;
            m_footer_y = y;

            // Right-aligned footer buttons
            int bx = client_w - pad_x;
            const int by = m_footer_y + (footer_h - btn_h) / 2;
            for (int i = static_cast<int>(m_footer_hwnds.size()) - 1; i >= 0; --i)
            {
                const int bw = btn_widths[i];
                bx -= bw;
                if (m_footer_hwnds[i] != nullptr)
                    ::SetWindowPos(m_footer_hwnds[i], nullptr, bx, by, bw, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
                bx -= btn_gap;
            }

            m_client_w = client_w;
            m_client_h = m_footer_y + footer_h;

            ::ReleaseDC(m_hwnd, hdc);

            RECT rc_win{ 0, 0, m_client_w, m_client_h };
            const DWORD style = static_cast<DWORD>(::GetWindowLongPtrW(m_hwnd, GWL_STYLE));
            const DWORD ex_style = static_cast<DWORD>(::GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE));
            if (!AdjustWindowRectExForDpiSafe(&rc_win, style, ex_style, static_cast<UINT>(m_dpi)))
                ::AdjustWindowRectEx(&rc_win, style, FALSE, ex_style);

            const int win_w = rc_win.right - rc_win.left;
            const int win_h = rc_win.bottom - rc_win.top;

            if (keep_top_left)
            {
                RECT cur{};
                ::GetWindowRect(m_hwnd, &cur);
                int nx = cur.left;
                int ny = cur.top;
                if (!m_test_mode && ny + win_h > rc_work.bottom)
                    ny = (std::max)(static_cast<int>(rc_work.top), static_cast<int>(rc_work.bottom) - win_h);
                ::SetWindowPos(m_hwnd, nullptr, nx, ny, win_w, win_h, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            else
            {
                ::SetWindowPos(m_hwnd, nullptr, 0, 0, win_w, win_h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            ::InvalidateRect(m_hwnd, nullptr, FALSE);
        }

        static bool AdjustWindowRectExForDpiSafe(LPRECT rc, DWORD style, DWORD ex_style, UINT dpi)
        {
            using PFN_Adjust = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
            static PFN_Adjust pfn = reinterpret_cast<PFN_Adjust>(
                ::GetProcAddress(::GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi"));
            if (pfn != nullptr && dpi > 0)
                return pfn(rc, style, FALSE, ex_style, dpi) != FALSE;
            return false;
        }

        void CenterWindow(HWND owner)
        {
            if (m_hwnd == nullptr)
                return;
            RECT rc_self{};
            ::GetWindowRect(m_hwnd, &rc_self);
            const int w = rc_self.right - rc_self.left;
            const int h = rc_self.bottom - rc_self.top;

            RECT rc_ref{};
            bool has_ref = false;
            if (owner != nullptr && ::IsWindow(owner) && ::IsWindowVisible(owner) && !::IsIconic(owner))
            {
                ::GetWindowRect(owner, &rc_ref);
                if (rc_ref.right - rc_ref.left > 40 && rc_ref.bottom - rc_ref.top > 40)
                    has_ref = true;
            }

            HMONITOR mon = has_ref
                ? ::MonitorFromRect(&rc_ref, MONITOR_DEFAULTTONEAREST)
                : ::MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
            MONITORINFO mi{ sizeof(mi) };
            ::GetMonitorInfoW(mon, &mi);
            const RECT& work = mi.rcWork;

            int x = has_ref ? (rc_ref.left + rc_ref.right - w) / 2 : (work.left + work.right - w) / 2;
            int y = has_ref ? (rc_ref.top + rc_ref.bottom - h) / 2 : (work.top + work.bottom - h) / 2;
            x = (std::max)(static_cast<int>(work.left) + 8, (std::min)(x, static_cast<int>(work.right) - w - 8));
            y = (std::max)(static_cast<int>(work.top) + 8, (std::min)(y, static_cast<int>(work.bottom) - h - 8));

            ::SetWindowPos(m_hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }

        void PaintClient(HDC hdc)
        {
            const Win11DialogTheme theme = CurrentTheme();

            // Upper body background
            CRect rc_top(0, 0, m_client_w, m_footer_y);
            ::SetBkColor(hdc, theme.window_bg);
            ::ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc_top, nullptr, 0, nullptr);

            // Footer strip background + top divider
            CRect rc_footer(0, m_footer_y, m_client_w, m_client_h);
            ::SetBkColor(hdc, theme.footer_bg);
            ::ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc_footer, nullptr, 0, nullptr);

            const int div_h = (std::max)(1, Scale(1));
            CRect rc_div(0, m_footer_y, m_client_w, m_footer_y + div_h);
            ::SetBkColor(hdc, theme.divider);
            ::ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc_div, nullptr, 0, nullptr);

            // Status badge
            if (!m_rc_badge.IsRectEmpty())
                DrawStatusBadge(hdc, m_rc_badge, m_opts.icon, theme, m_dpi, m_badge_icon_font);

            // Title text
            ::SetBkMode(hdc, TRANSPARENT);
            if (!m_rc_title.IsRectEmpty())
            {
                HGDIOBJ old_f = ::SelectObject(hdc, m_title_font);
                ::SetTextColor(hdc, theme.text_primary);
                CRect rc = m_rc_title;
                ::DrawTextW(hdc, m_opts.title.c_str(), static_cast<int>(m_opts.title.size()), &rc, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
                ::SelectObject(hdc, old_f);
            }

            // Body text (or rounded card frame when body is in scrollable edit)
            if (!m_rc_body.IsRectEmpty() && !m_body_in_card)
            {
                HGDIOBJ old_f = ::SelectObject(hdc, m_body_font);
                const COLORREF body_color = theme.high_contrast
                    ? theme.text_primary
                    : (theme.dark ? RGB(0xD4, 0xD8, 0xE2) : RGB(0x32, 0x35, 0x44));
                ::SetTextColor(hdc, body_color);
                CRect rc = m_rc_body;
                ::DrawTextW(hdc, m_opts.body.c_str(), static_cast<int>(m_opts.body.size()), &rc, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
                ::SelectObject(hdc, old_f);
            }
            else if (!m_rc_body_card.IsRectEmpty())
            {
                const float bw = static_cast<float>((std::max)(1, Scale(1)));
                Win11DialogDraw::DrawRoundRect(hdc, m_rc_body_card, Scale(6), theme.card_bg, 255, theme.card_border, 255, bw);
            }

            // Details card container
            if (m_details_expanded && !m_rc_details_card.IsRectEmpty())
            {
                const float bw = static_cast<float>((std::max)(1, Scale(1)));
                Win11DialogDraw::DrawRoundRect(hdc, m_rc_details_card, Scale(6), theme.card_bg, 255, theme.card_border, 255, bw);
            }
        }

        void PaintSubclassedButton(HWND hBtn, HDC hdc, const CRect& rc, const ButtonMeta& meta)
        {
            if (rc.IsRectEmpty())
                return;

            const Win11DialogTheme theme = CurrentTheme();
            const bool enabled = (::IsWindowEnabled(hBtn) != FALSE);
            const LRESULT btn_state = ::SendMessageW(hBtn, BM_GETSTATE, 0, 0);
            const bool pressed = (btn_state & BST_PUSHED) != 0;
            const bool focused = (::GetFocus() == hBtn);
            const LRESULT ui_state = ::SendMessageW(hBtn, WM_QUERYUISTATE, 0, 0);
            const UINT prefix_flag = (ui_state & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0;
            const bool show_focus = focused && enabled && ((ui_state & UISF_HIDEFOCUS) == 0 || m_high_contrast);

            wchar_t text_buf[256]{};
            ::GetWindowTextW(hBtn, text_buf, static_cast<int>(_countof(text_buf)));
            std::wstring text = text_buf;

            const float border_w = static_cast<float>((std::max)(1, Scale(1)));

            if (meta.kind == ButtonKind::CheckBox)
            {
                ::SetBkColor(hdc, theme.window_bg);
                ::ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc, nullptr, 0, nullptr);

                const bool checked = (::SendMessageW(hBtn, BM_GETCHECK, 0, 0) == BST_CHECKED);
                const int box_sz = Scale(18);
                CRect rc_box(rc.left, rc.top + (rc.Height() - box_sz) / 2, rc.left + box_sz, rc.top + (rc.Height() - box_sz) / 2 + box_sz);

                COLORREF fill = checked ? theme.primary_bg : (meta.hot ? theme.btn_hover : theme.card_bg);
                if (pressed)
                    fill = checked ? theme.primary_pressed : theme.btn_pressed;
                COLORREF border = checked ? fill : (meta.hot ? theme.text_secondary : theme.btn_border);

                Win11DialogDraw::DrawRoundRect(hdc, rc_box, Scale(4), fill, 255, border, 255, border_w);
                if (checked)
                    DrawVectorCheckmark(hdc, rc_box, theme.primary_text, (std::max)(1.6f, static_cast<float>(Scale(18)) * 0.11f));

                HGDIOBJ old_f = ::SelectObject(hdc, m_button_font);
                ::SetBkMode(hdc, TRANSPARENT);
                ::SetTextColor(hdc, theme.text_primary);
                CRect rc_lbl(rc_box.right + Scale(10), rc.top, rc.right, rc.bottom);
                ::DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &rc_lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | prefix_flag);
                ::SelectObject(hdc, old_f);

                if (show_focus)
                {
                    CRect rc_foc = rc;
                    Win11DialogDraw::DrawRoundRect(hdc, rc_foc, Scale(4), 0, 0, theme.focus_ring, 220, border_w);
                }
                return;
            }

            if (meta.kind == ButtonKind::ActionCard)
            {
                ::SetBkColor(hdc, theme.window_bg);
                ::ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc, nullptr, 0, nullptr);

                COLORREF fill = theme.card_bg;
                COLORREF border = theme.card_border;
                COLORREF fg = theme.text_primary;
                COLORREF ico_fg = meta.destructive
                    ? (theme.dark ? RGB(0xFF, 0x99, 0xA4) : RGB(0xC4, 0x2B, 0x1C))
                    : theme.accent;
                if (theme.high_contrast)
                    ico_fg = theme.btn_text;

                if (pressed)
                    fill = theme.btn_pressed;
                else if (meta.hot)
                {
                    fill = meta.destructive && !theme.high_contrast
                        ? (theme.dark ? RGB(0x3B, 0x24, 0x29) : RGB(0xFD, 0xEC, 0xEE))
                        : theme.row_hover;
                    if (meta.destructive && !theme.high_contrast)
                        border = theme.dark ? RGB(0x6E, 0x35, 0x3C) : RGB(0xEE, 0xB8, 0xBE);
                }

                Win11DialogDraw::DrawRoundRect(hdc, rc, Scale(6), fill, 255, border, 255, border_w);

                if (show_focus)
                {
                    CRect rc_foc = rc;
                    const int ins = Scale(2);
                    rc_foc.DeflateRect(ins, ins);
                    Win11DialogDraw::DrawRoundRect(hdc, rc_foc, (std::max)(2, Scale(4)), 0, 0, theme.focus_ring, 220, border_w);
                }

                ::SetBkMode(hdc, TRANSPARENT);
                int x_cur = rc.left + Scale(14);
                if (meta.glyph != 0 && m_small_icon_font != nullptr && CheckitIconFont::HasGlyph(meta.glyph))
                {
                    HGDIOBJ old_f = ::SelectObject(hdc, m_small_icon_font);
                    ::SetTextColor(hdc, ico_fg);
                    wchar_t gbuf[2]{ meta.glyph, 0 };
                    CRect rc_ico(x_cur, rc.top, x_cur + Scale(16), rc.bottom);
                    ::DrawTextW(hdc, gbuf, 1, &rc_ico, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                    ::SelectObject(hdc, old_f);
                    x_cur += Scale(26);
                }

                HGDIOBJ old_f = ::SelectObject(hdc, m_button_font);
                ::SetTextColor(hdc, fg);
                CRect rc_lbl(x_cur, rc.top, rc.right - Scale(30), rc.bottom);
                ::DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &rc_lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | prefix_flag);
                ::SelectObject(hdc, old_f);

                // Subtle right chevron
                const float ch_cx = static_cast<float>(rc.right - Scale(16));
                const float ch_cy = (rc.top + rc.bottom) * 0.5f;
                DrawVectorChevron(hdc, ch_cx, ch_cy, static_cast<float>(Scale(4)), theme.text_secondary, 0);
                return;
            }

            if (meta.kind == ButtonKind::SubtlePill)
            {
                ::SetBkColor(hdc, theme.window_bg);
                ::ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc, nullptr, 0, nullptr);

                COLORREF fill = theme.btn_bg;
                COLORREF border = theme.btn_border;
                COLORREF fg = theme.btn_text;
                if (pressed)
                    fill = theme.btn_pressed;
                else if (meta.hot)
                    fill = theme.btn_hover;

                Win11DialogDraw::DrawRoundRect(hdc, rc, Scale(5), fill, 255, border, 255, border_w);
                if (show_focus)
                {
                    CRect rc_foc = rc;
                    const int ins = Scale(2);
                    rc_foc.DeflateRect(ins, ins);
                    Win11DialogDraw::DrawRoundRect(hdc, rc_foc, (std::max)(2, Scale(3)), 0, 0, theme.focus_ring, 220, border_w);
                }

                ::SetBkMode(hdc, TRANSPARENT);
                ::SetTextColor(hdc, fg);
                const int pad_in = Scale(10);
                if (meta.chevron_dir >= 1)
                {
                    DrawVectorChevron(hdc, static_cast<float>(rc.left + pad_in + Scale(4)), (rc.top + rc.bottom) * 0.5f,
                        static_cast<float>(Scale(4)), fg, meta.chevron_dir);
                    HGDIOBJ old_f = ::SelectObject(hdc, m_button_font);
                    CRect rc_lbl(rc.left + pad_in + Scale(14), rc.top, rc.right - Scale(6), rc.bottom);
                    ::DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &rc_lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | prefix_flag);
                    ::SelectObject(hdc, old_f);
                }
                else
                {
                    const wchar_t glyph = (m_copied_feedback && meta.glyph == L'\xE8C8') ? L'\xE73E' : meta.glyph;
                    const bool has_g = (glyph != 0 && m_small_icon_font != nullptr && CheckitIconFont::HasGlyph(glyph));
                    if (has_g)
                    {
                        const int tw = MeasureSingleLineWidth(hdc, m_button_font, text, true);
                        const int ico_w = Scale(14);
                        const int gap = Scale(6);
                        const int start_x = rc.left + (rc.Width() - (ico_w + gap + tw)) / 2;

                        HGDIOBJ old_f = ::SelectObject(hdc, m_small_icon_font);
                        wchar_t gbuf[2]{ glyph, 0 };
                        CRect rc_ico(start_x, rc.top, start_x + ico_w, rc.bottom);
                        ::DrawTextW(hdc, gbuf, 1, &rc_ico, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                        ::SelectObject(hdc, m_button_font);
                        CRect rc_lbl(start_x + ico_w + gap, rc.top, rc.right - Scale(4), rc.bottom);
                        ::DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &rc_lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | prefix_flag);
                        ::SelectObject(hdc, old_f);
                    }
                    else
                    {
                        HGDIOBJ old_f = ::SelectObject(hdc, m_button_font);
                        CRect rc_lbl = rc;
                        ::DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &rc_lbl, DT_CENTER | DT_VCENTER | DT_SINGLELINE | prefix_flag);
                        ::SelectObject(hdc, old_f);
                    }
                }
                return;
            }

            // Footer pill button (Primary accent or Secondary)
            const bool primary = (meta.kind == ButtonKind::FooterPrimary);
            ::SetBkColor(hdc, theme.footer_bg);
            ::ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc, nullptr, 0, nullptr);

            COLORREF fill = primary ? theme.primary_bg : theme.btn_bg;
            COLORREF border = primary ? theme.primary_bg : theme.btn_border;
            COLORREF fg = primary ? theme.primary_text : theme.btn_text;

            if (!enabled)
            {
                fill = m_dark ? RGB(0x27, 0x28, 0x30) : RGB(0xEC, 0xEE, 0xF4);
                border = m_dark ? RGB(0x36, 0x38, 0x42) : RGB(0xDC, 0xDF, 0xE8);
                fg = m_dark ? RGB(0x76, 0x7A, 0x88) : RGB(0x98, 0x9C, 0xAA);
            }
            else if (pressed)
                fill = primary ? theme.primary_pressed : theme.btn_pressed;
            else if (meta.hot)
                fill = primary ? theme.primary_hover : theme.btn_hover;

            const int radius = Scale(6);
            Win11DialogDraw::DrawRoundRect(hdc, rc, radius, fill, 255, border, 255, border_w);

            if (show_focus)
            {
                CRect rc_foc = rc;
                const int ins = Scale(2);
                rc_foc.DeflateRect(ins, ins);
                Win11DialogDraw::DrawRoundRect(hdc, rc_foc, (std::max)(2, radius - ins), 0, 0,
                    primary ? fg : theme.focus_ring, 220, border_w);
            }

            HGDIOBJ old_f = ::SelectObject(hdc, m_button_font);
            ::SetBkMode(hdc, TRANSPARENT);
            ::SetTextColor(hdc, fg);
            CRect rc_lbl = rc;
            ::DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &rc_lbl, DT_CENTER | DT_VCENTER | DT_SINGLELINE | prefix_flag);
            ::SelectObject(hdc, old_f);
        }

        static LRESULT CALLBACK ButtonSubclassProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
        {
            ButtonMeta* meta = reinterpret_cast<ButtonMeta*>(dwRefData);
            if (meta == nullptr || meta->owner == nullptr)
                return ::DefSubclassProc(hWnd, msg, wParam, lParam);

            switch (msg)
            {
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT:
            {
                PAINTSTRUCT ps{};
                HDC hdc = ::BeginPaint(hWnd, &ps);
                CRect rc;
                ::GetClientRect(hWnd, &rc);
                HDC mem = ::CreateCompatibleDC(hdc);
                HBITMAP bmp = ::CreateCompatibleBitmap(hdc, rc.Width(), rc.Height());
                HGDIOBJ old = ::SelectObject(mem, bmp);
                meta->owner->PaintSubclassedButton(hWnd, mem, rc, *meta);
                ::BitBlt(hdc, 0, 0, rc.Width(), rc.Height(), mem, 0, 0, SRCCOPY);
                ::SelectObject(mem, old);
                ::DeleteObject(bmp);
                ::DeleteDC(mem);
                ::EndPaint(hWnd, &ps);
                return 0;
            }
            case WM_PRINTCLIENT:
            {
                CRect rc;
                ::GetClientRect(hWnd, &rc);
                meta->owner->PaintSubclassedButton(hWnd, reinterpret_cast<HDC>(wParam), rc, *meta);
                return 0;
            }
            case WM_MOUSEMOVE:
                if (!meta->tracking)
                {
                    TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hWnd, 0 };
                    if (::_TrackMouseEvent(&tme))
                        meta->tracking = true;
                }
                if (!meta->hot)
                {
                    meta->hot = true;
                    ::InvalidateRect(hWnd, nullptr, FALSE);
                }
                break;
            case WM_MOUSELEAVE:
                meta->tracking = false;
                if (meta->hot)
                {
                    meta->hot = false;
                    ::InvalidateRect(hWnd, nullptr, FALSE);
                }
                break;
            case WM_SETFOCUS:
            case WM_KILLFOCUS:
            case WM_UPDATEUISTATE:
            case WM_ENABLE:
            case BM_SETSTATE:
            case BM_SETCHECK:
            {
                LRESULT r = ::DefSubclassProc(hWnd, msg, wParam, lParam);
                ::InvalidateRect(hWnd, nullptr, FALSE);
                return r;
            }
            case WM_NCDESTROY:
                ::RemoveWindowSubclass(hWnd, ButtonSubclassProc, uIdSubclass);
                break;
            }
            return ::DefSubclassProc(hWnd, msg, wParam, lParam);
        }

        bool FocusHasEditSelection() const
        {
            HWND hFocus = ::GetFocus();
            if (hFocus != nullptr && (hFocus == m_body_edit_hwnd || hFocus == m_details_edit_hwnd))
            {
                DWORD s = 0, e = 0;
                ::SendMessageW(hFocus, EM_GETSEL, reinterpret_cast<WPARAM>(&s), reinterpret_cast<LPARAM>(&e));
                return e > s;
            }
            return false;
        }

        void CopyAllToClipboard()
        {
            std::wstring text = m_opts.title;
            if (!m_opts.body.empty())
                text += L"\r\n\r\n" + m_opts.body;
            if (!m_opts.details.empty())
                text += L"\r\n\r\n" + m_opts.details;
            CCommon::CopyStringToClipboard(text);
            if (m_copy_btn_hwnd != nullptr)
            {
                m_copied_feedback = true;
                ::SetWindowTextW(m_copy_btn_hwnd, LoadFluentStr(L"TXT_DLG_COPIED", L"Copied").c_str());
                ::InvalidateRect(m_copy_btn_hwnd, nullptr, FALSE);
                ::SetTimer(m_hwnd, COPIED_TIMER_ID, 1500, nullptr);
            }
        }

        void OnCommand(int id)
        {
            if (id == ID_BTN_DETAILS_TOGGLE)
            {
                m_details_expanded = !m_details_expanded;
                RecalcLayoutAndResize(true);
                return;
            }
            if (id == ID_BTN_COPY_DETAILS)
            {
                CopyAllToClipboard();
                return;
            }
            if (id >= ID_ACTION_BASE && id < ID_ACTION_BASE + static_cast<int>(m_opts.actions.size()))
            {
                const auto& act = m_opts.actions[static_cast<size_t>(id - ID_ACTION_BASE)];
                if (act.on_click)
                    act.on_click();
                if (act.close_on_click)
                {
                    m_result = act.return_code;
                    m_done = true;
                }
                return;
            }
            // Match a footer button ID
            for (const auto& btn : m_opts.buttons)
            {
                if (btn.id == id)
                {
                    m_result = btn.id;
                    m_done = true;
                    return;
                }
            }
            if (id == IDCANCEL)
            {
                m_result = m_cancel_id;
                m_done = true;
            }
            else if (id == IDOK)
            {
                m_result = m_default_id;
                m_done = true;
            }
        }

        void RefreshThemeLive()
        {
            if (m_test_mode)
                return;
            m_dark = ResolveLiveDark();
            m_high_contrast = CDarkModeHelper::QueryHighContrast();
            RebuildBrushes();
            ApplyDwmFrame();
            if (m_body_edit_hwnd != nullptr)
                CDarkModeHelper::ApplyControlTheme(m_body_edit_hwnd, m_dark && !m_high_contrast);
            if (m_details_edit_hwnd != nullptr)
                CDarkModeHelper::ApplyControlTheme(m_details_edit_hwnd, m_dark && !m_high_contrast);
            ::RedrawWindow(m_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        }

        LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
        {
            if (msg == Fluent::ThemeChangedMessage())
            {
                RefreshThemeLive();
                return 0;
            }
            switch (msg)
            {
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT:
            {
                PAINTSTRUCT ps{};
                HDC hdc = ::BeginPaint(m_hwnd, &ps);
                HDC mem = ::CreateCompatibleDC(hdc);
                HBITMAP bmp = ::CreateCompatibleBitmap(hdc, m_client_w, m_client_h);
                HGDIOBJ old = ::SelectObject(mem, bmp);
                PaintClient(mem);
                ::BitBlt(hdc, 0, 0, m_client_w, m_client_h, mem, 0, 0, SRCCOPY);
                ::SelectObject(mem, old);
                ::DeleteObject(bmp);
                ::DeleteDC(mem);
                ::EndPaint(m_hwnd, &ps);
                return 0;
            }
            case WM_PRINTCLIENT:
                PaintClient(reinterpret_cast<HDC>(wParam));
                return 0;
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLOREDIT:
            {
                HWND hCtrl = reinterpret_cast<HWND>(lParam);
                if (hCtrl == m_body_edit_hwnd || hCtrl == m_details_edit_hwnd)
                {
                    HDC hdc = reinterpret_cast<HDC>(wParam);
                    const Win11DialogTheme theme = CurrentTheme();
                    ::SetBkColor(hdc, theme.card_bg);
                    ::SetTextColor(hdc, theme.text_primary);
                    return reinterpret_cast<LRESULT>(m_card_brush);
                }
                break;
            }
            case DM_GETDEFID:
                return MAKELRESULT(m_default_id, DC_HASDEFID);
            case DM_SETDEFID:
                m_default_id = static_cast<int>(wParam);
                return TRUE;
            case WM_COMMAND:
                if (HIWORD(wParam) == BN_CLICKED || lParam == 0)
                    OnCommand(LOWORD(wParam));
                return 0;
            case WM_TIMER:
                if (wParam == COPIED_TIMER_ID)
                {
                    ::KillTimer(m_hwnd, COPIED_TIMER_ID);
                    m_copied_feedback = false;
                    if (m_copy_btn_hwnd != nullptr && ::IsWindow(m_copy_btn_hwnd))
                    {
                        ::SetWindowTextW(m_copy_btn_hwnd, LoadFluentStr(L"TXT_DLG_COPY", L"Copy").c_str());
                        ::InvalidateRect(m_copy_btn_hwnd, nullptr, FALSE);
                    }
                }
                return 0;
            case WM_CLOSE:
                m_result = m_cancel_id;
                m_done = true;
                return 0;
            case WM_DPICHANGED:
            {
                const int new_dpi = HIWORD(wParam);
                if (new_dpi > 0 && new_dpi != m_dpi)
                {
                    m_dpi = new_dpi;
                    RebuildFonts();
                    for (HWND h : m_action_hwnds)
                        if (h) ::SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(m_button_font), FALSE);
                    for (HWND h : m_footer_hwnds)
                        if (h) ::SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(m_button_font), FALSE);
                    if (m_details_toggle_hwnd) ::SendMessageW(m_details_toggle_hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(m_button_font), FALSE);
                    if (m_copy_btn_hwnd) ::SendMessageW(m_copy_btn_hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(m_button_font), FALSE);
                    if (m_chk_hwnd) ::SendMessageW(m_chk_hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(m_button_font), FALSE);
                    if (m_body_edit_hwnd) ::SendMessageW(m_body_edit_hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(m_body_font), FALSE);
                    if (m_details_edit_hwnd) ::SendMessageW(m_details_edit_hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(m_details_font), FALSE);
                    RecalcLayoutAndResize(true);
                }
                return 0;
            }
            case WM_SETTINGCHANGE:
            case WM_SYSCOLORCHANGE:
            case WM_DWMCOLORIZATIONCOLORCHANGED:
                RefreshThemeLive();
                return 0;
            case WM_DESTROY:
                ::KillTimer(m_hwnd, COPIED_TIMER_ID);
                return 0;
            }
            return ::DefWindowProcW(m_hwnd, msg, wParam, lParam);
        }

        static LRESULT CALLBACK StaticWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
        {
            CFluentMessageBoxWindow* self = nullptr;
            if (msg == WM_NCCREATE)
            {
                auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
                self = static_cast<CFluentMessageBoxWindow*>(cs->lpCreateParams);
                ::SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
                if (self != nullptr)
                    self->m_hwnd = hWnd;
            }
            else
            {
                self = reinterpret_cast<CFluentMessageBoxWindow*>(::GetWindowLongPtrW(hWnd, GWLP_USERDATA));
            }
            if (self != nullptr)
                return self->HandleMessage(msg, wParam, lParam);
            return ::DefWindowProcW(hWnd, msg, wParam, lParam);
        }

        // Offscreen capture with rounded Win11 window frame + caption bar + close glyph (matches PolishRenderTest)
        bool CaptureHiddenToPng(const std::wstring& path, int& out_w, int& out_h)
        {
            const int cw = m_client_w;
            const int ch = m_client_h;
            if (cw <= 0 || ch <= 0)
                return false;

            const int pad = Scale(16);
            const int title_h = Scale(34);
            const int win_w = cw + 2;
            const int win_h = title_h + ch + 1;
            out_w = win_w + pad * 2;
            out_h = win_h + pad * 2;

            HDC screen_dc = ::GetDC(nullptr);
            HDC mem_dc = ::CreateCompatibleDC(screen_dc);
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
            bmi.bmiHeader.biWidth = out_w;
            bmi.bmiHeader.biHeight = -out_h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HBITMAP hDib = ::CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            ::ReleaseDC(nullptr, screen_dc);
            if (hDib == nullptr || mem_dc == nullptr)
            {
                if (hDib) ::DeleteObject(hDib);
                if (mem_dc) ::DeleteDC(mem_dc);
                return false;
            }

            HGDIOBJ old_bmp = ::SelectObject(mem_dc, hDib);

            // Subtle presentation backdrop
            const COLORREF backdrop = m_dark ? RGB(0x11, 0x13, 0x18) : RGB(0xE2, 0xE5, 0xEE);
            CRect rc_all(0, 0, out_w, out_h);
            ::SetBkColor(mem_dc, backdrop);
            ::ExtTextOutW(mem_dc, 0, 0, ETO_OPAQUE, &rc_all, nullptr, 0, nullptr);

            // Render client area + child controls
            HDC client_dc = ::CreateCompatibleDC(mem_dc);
            HBITMAP client_bmp = ::CreateCompatibleBitmap(mem_dc, cw, ch);
            HGDIOBJ old_cbmp = ::SelectObject(client_dc, client_bmp);

            PaintClient(client_dc);

            const Win11DialogTheme theme = CurrentTheme();
            auto render_edit_box = [&](HWND hEdit, const CRect& card_rc, const std::wstring& content, HFONT font) {
                if (hEdit == nullptr || (::GetWindowLongPtrW(hEdit, GWL_STYLE) & WS_VISIBLE) == 0 || card_rc.IsRectEmpty())
                    return;
                const int inset = Scale(10);
                CRect rc_txt(card_rc.left + inset, card_rc.top + inset, card_rc.right - inset, card_rc.bottom - inset);
                const int saved = ::SaveDC(client_dc);
                ::IntersectClipRect(client_dc, rc_txt.left, rc_txt.top, rc_txt.right, rc_txt.bottom);
                HGDIOBJ old_f = ::SelectObject(client_dc, font);
                ::SetBkMode(client_dc, TRANSPARENT);
                ::SetTextColor(client_dc, theme.text_primary);
                ::DrawTextW(client_dc, content.c_str(), static_cast<int>(content.size()), &rc_txt, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
                ::SelectObject(client_dc, old_f);
                ::RestoreDC(client_dc, saved);
            };

            if (m_body_in_card)
                render_edit_box(m_body_edit_hwnd, m_rc_body_card, m_opts.body, m_body_font);
            if (m_details_expanded)
                render_edit_box(m_details_edit_hwnd, m_rc_details_card, m_opts.details, m_details_font);

            for (HWND hChild = ::GetWindow(m_hwnd, GW_CHILD); hChild != nullptr; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
            {
                if ((::GetWindowLongPtrW(hChild, GWL_STYLE) & WS_VISIBLE) == 0)
                    continue;
                if (hChild == m_body_edit_hwnd || hChild == m_details_edit_hwnd)
                    continue;
                RECT rc_child{};
                ::GetWindowRect(hChild, &rc_child);
                ::MapWindowPoints(nullptr, m_hwnd, reinterpret_cast<LPPOINT>(&rc_child), 2);
                if (rc_child.right <= rc_child.left || rc_child.bottom <= rc_child.top)
                    continue;

                const int saved = ::SaveDC(client_dc);
                ::IntersectClipRect(client_dc, rc_child.left, rc_child.top, rc_child.right, rc_child.bottom);
                ::SetViewportOrgEx(client_dc, rc_child.left, rc_child.top, nullptr);
                ::SendMessageW(hChild, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(client_dc), PRF_CLIENT | PRF_ERASEBKGND);
                ::RestoreDC(client_dc, saved);
            }

            // Rounded Win11 window frame + seamless caption bar
            const COLORREF frame_border = m_dark ? RGB(0x3D, 0x40, 0x4E) : RGB(0xC6, 0xCA, 0xD6);
            const CRect rc_win(pad, pad, pad + win_w, pad + win_h);
            const float frame_bw = static_cast<float>((std::max)(1, Scale(1)));
            Win11DialogDraw::DrawRoundRect(mem_dc, rc_win, Scale(8), theme.window_bg, 255, frame_border, 255, frame_bw);

            CFont cap_font, close_font;
            Win11DialogDraw::CreateUiFont(cap_font, 90, FW_NORMAL, m_dpi, false);
            Win11DialogDraw::CreateFluentIconFont(close_font, Scale(10));
            ::SetBkMode(mem_dc, TRANSPARENT);
            ::SetTextColor(mem_dc, theme.text_primary);

            HGDIOBJ old_f = ::SelectObject(mem_dc, cap_font.GetSafeHandle());
            CRect rc_cap(rc_win.left + Scale(14), rc_win.top, rc_win.right - Scale(46), rc_win.top + title_h);
            ::DrawTextW(mem_dc, m_opts.window_title.c_str(), static_cast<int>(m_opts.window_title.size()), &rc_cap,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            CRect rc_x(rc_win.right - Scale(44), rc_win.top, rc_win.right - Scale(2), rc_win.top + title_h);
            if (close_font.GetSafeHandle() != nullptr && CheckitIconFont::HasGlyph(L'\xE8BB'))
            {
                ::SelectObject(mem_dc, close_font.GetSafeHandle());
                wchar_t xbuf[2]{ L'\xE8BB', 0 };
                ::DrawTextW(mem_dc, xbuf, 1, &rc_x, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            else
            {
                wchar_t xbuf[2]{ L'\x00D7', 0 };
                ::DrawTextW(mem_dc, xbuf, 1, &rc_x, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            ::SelectObject(mem_dc, old_f);

            // Blit client bitmap clipped to rounded frame
            {
                Gdiplus::Graphics g(mem_dc);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

                Gdiplus::GraphicsPath clip_path;
                Gdiplus::RectF rf(static_cast<float>(rc_win.left) + 0.5f, static_cast<float>(rc_win.top) + 0.5f,
                    static_cast<float>(rc_win.Width()) - 1.0f, static_cast<float>(rc_win.Height()) - 1.0f);
                const float d = static_cast<float>(Scale(16));
                clip_path.AddArc(rf.X, rf.Y, d, d, 180.f, 90.f);
                clip_path.AddArc(rf.GetRight() - d, rf.Y, d, d, 270.f, 90.f);
                clip_path.AddArc(rf.GetRight() - d, rf.GetBottom() - d, d, d, 0.f, 90.f);
                clip_path.AddArc(rf.X, rf.GetBottom() - d, d, d, 90.f, 90.f);
                clip_path.CloseFigure();

                g.SetClip(&clip_path, Gdiplus::CombineModeReplace);
                Gdiplus::Bitmap cbmp(client_bmp, nullptr);
                g.DrawImage(&cbmp, rc_win.left + 1, rc_win.top + title_h, cw, ch);
                g.ResetClip();
            }
            Win11DialogDraw::DrawRoundRect(mem_dc, rc_win, Scale(8), 0, 0, frame_border, 255, frame_bw);

            ::SelectObject(client_dc, old_cbmp);
            ::DeleteObject(client_bmp);
            ::DeleteDC(client_dc);

            ::GdiFlush();
            const bool saved = SaveBitmapToPng(hDib, out_w, out_h, path);

            ::SelectObject(mem_dc, old_bmp);
            ::DeleteObject(hDib);
            ::DeleteDC(mem_dc);
            return saved;
        }
    };

    std::wstring TrimText(const std::wstring& s)
    {
        const wchar_t* ws = L" \t\r\n";
        const size_t b = s.find_first_not_of(ws);
        if (b == std::wstring::npos)
            return std::wstring();
        const size_t e = s.find_last_not_of(ws);
        return s.substr(b, e - b + 1);
    }

    // Message box texts usually open with a short sentence that reads well as the dialog's heading
    // ("Mouse penetrate is turned on."). Use the first line, cut at its first sentence, as the heading
    // and the rest as the body; a heading that would be too long stays in the body (heading empty).
    void SplitHeading(const std::wstring& text, std::wstring& heading, std::wstring& body)
    {
        constexpr size_t MAX_HEADING = 110;
        const std::wstring t = TrimText(text);
        const size_t nl = t.find_first_of(L"\r\n");
        const std::wstring first = (nl == std::wstring::npos) ? t : t.substr(0, nl);
        size_t cut = first.size();
        for (size_t i = 0; i < first.size(); ++i)
        {
            const wchar_t c = first[i];
            if (c == L'\x3002' || c == L'\xFF01' || c == L'\xFF1F')         // full-width . ! ?
            {
                cut = i + 1;
                break;
            }
            if ((c == L'.' || c == L'!' || c == L'?') && i > 0 && i + 1 < first.size() && first[i + 1] == L' ')
            {
                cut = i + 1;
                break;
            }
        }
        std::wstring head = TrimText(first.substr(0, cut));
        if (head.size() > MAX_HEADING)
        {
            // A long first sentence: its first clause ("The window is not successfully embedded in the taskbar, it may be...")
            size_t comma = std::wstring::npos, comma_len = 0;
            for (const wchar_t* sep : { L", ", L"\xFF0C" })
            {
                const size_t pos = head.find(sep);
                if (pos != std::wstring::npos && pos < comma)
                {
                    comma = pos;
                    comma_len = wcslen(sep);
                }
            }
            if (comma != std::wstring::npos && comma >= 16 && comma <= MAX_HEADING)
            {
                cut = comma + comma_len;
                head = TrimText(head.substr(0, comma));
            }
        }
        if (head.empty() || head.size() > MAX_HEADING)
        {
            heading.clear();
            body = t;
            return;
        }
        body = TrimText(t.substr(cut));
        if (!body.empty())
            body[0] = static_cast<wchar_t>(::towupper(body[0]));
        // "Warning: ..." reads twice next to the warning badge
        for (const wchar_t* prefix : { L"Warning: ", L"\x8B66\x544A\xFF1A" })
        {
            const size_t len = wcslen(prefix);
            if (head.size() > len + 1 && head.compare(0, len, prefix) == 0)
            {
                head = head.substr(len);
                head[0] = static_cast<wchar_t>(::towupper(head[0]));
                break;
            }
        }
        heading = head;
    }

    CheckitDialogOptions BuildOptionsFromMbType(HWND owner, const std::wstring& title, const std::wstring& text, UINT type, const std::wstring& details)
    {
        CheckitDialogOptions opts;
        opts.owner = owner;
        opts.window_title = title.empty() ? APP_NAME : title;
        std::wstring heading, body;
        SplitHeading(text, heading, body);
        opts.title = heading.empty() ? opts.window_title : heading;
        opts.body = body;
        opts.details = details;
        opts.topmost = ((type & (MB_SETFOREGROUND | MB_TOPMOST | MB_SYSTEMMODAL)) != 0);

        switch (type & MB_ICONMASK)
        {
        case MB_ICONINFORMATION: opts.icon = CheckitDialogIcon::Info; break;
        case MB_ICONWARNING:     opts.icon = CheckitDialogIcon::Warning; break;
        case MB_ICONERROR:       opts.icon = CheckitDialogIcon::Error; break;
        case MB_ICONQUESTION:    opts.icon = CheckitDialogIcon::Question; break;
        default:                 opts.icon = CheckitDialogIcon::None; break;
        }

        const std::wstring s_ok     = LoadCommonStr(L"TXT_OK", L"OK");
        const std::wstring s_cancel = LoadCommonStr(L"TXT_CANCEL", L"Cancel");
        const std::wstring s_yes    = LoadFluentStr(L"TXT_DLG_YES", L"&Yes");
        const std::wstring s_no     = LoadFluentStr(L"TXT_DLG_NO", L"&No");
        const std::wstring s_retry  = LoadFluentStr(L"TXT_DLG_RETRY", L"&Retry");
        const std::wstring s_abort  = LoadFluentStr(L"TXT_DLG_ABORT", L"&Abort");
        const std::wstring s_ignore = LoadFluentStr(L"TXT_DLG_IGNORE", L"&Ignore");

        switch (type & MB_TYPEMASK)
        {
        case MB_OKCANCEL:
            opts.buttons.push_back({ IDOK, s_ok, false, false });
            opts.buttons.push_back({ IDCANCEL, s_cancel, false, true });
            break;
        case MB_YESNO:
            opts.buttons.push_back({ IDYES, s_yes, false, false });
            opts.buttons.push_back({ IDNO, s_no, false, true });
            break;
        case MB_YESNOCANCEL:
            opts.buttons.push_back({ IDYES, s_yes, false, false });
            opts.buttons.push_back({ IDNO, s_no, false, false });
            opts.buttons.push_back({ IDCANCEL, s_cancel, false, true });
            break;
        case MB_RETRYCANCEL:
            opts.buttons.push_back({ IDRETRY, s_retry, false, false });
            opts.buttons.push_back({ IDCANCEL, s_cancel, false, true });
            break;
        case MB_ABORTRETRYIGNORE:
            opts.buttons.push_back({ IDABORT, s_abort, false, false });
            opts.buttons.push_back({ IDRETRY, s_retry, false, false });
            opts.buttons.push_back({ IDIGNORE, s_ignore, false, true });
            break;
        case MB_OK:
        default:
            opts.buttons.push_back({ IDOK, s_ok, false, true });
            break;
        }

        size_t def_idx = 0;
        switch (type & MB_DEFMASK)
        {
        case MB_DEFBUTTON2: def_idx = 1; break;
        case MB_DEFBUTTON3: def_idx = 2; break;
        default:            def_idx = 0; break;
        }
        if (def_idx >= opts.buttons.size())
            def_idx = 0;
        opts.buttons[def_idx].primary = true;

        return opts;
    }

    const wchar_t* const DONT_SHOW_REG_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\DontShowMeThisDialogAgain";

    bool IsDialogSuppressedInRegistry(const std::wstring& value_name)
    {
        if (value_name.empty())
            return false;
        HKEY hKey = nullptr;
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, DONT_SHOW_REG_KEY, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
            return false;
        wchar_t buf[32]{};
        DWORD sz = sizeof(buf);
        DWORD type = 0;
        const LONG r = ::RegQueryValueExW(hKey, value_name.c_str(), nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz);
        ::RegCloseKey(hKey);
        return (r == ERROR_SUCCESS && type == REG_SZ && _wcsicmp(buf, L"no") == 0);
    }

    void SuppressDialogInRegistry(const std::wstring& value_name)
    {
        if (value_name.empty())
            return;
        HKEY hKey = nullptr;
        if (::RegCreateKeyExW(HKEY_CURRENT_USER, DONT_SHOW_REG_KEY, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS)
        {
            const wchar_t val[] = L"no";
            ::RegSetValueExW(hKey, value_name.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(val), sizeof(val));
            ::RegCloseKey(hKey);
        }
    }
}

int CheckitShowDialog(const CheckitDialogOptions& options)
{
    CFluentMessageBoxWindow wnd(options);
    return wnd.RunModal();
}

int CheckitMessageBox(HWND owner, const std::wstring& title, const std::wstring& text, UINT type, const std::wstring& details)
{
    CheckitDialogOptions opts = BuildOptionsFromMbType(owner, title, text, type, details);
    return CheckitShowDialog(opts);
}

int CheckitMessageBox(HWND owner, LPCWSTR text, UINT type)
{
    return CheckitMessageBox(owner, APP_NAME, std::wstring(text != nullptr ? text : L""), type);
}

int CheckitAfxMessageBox(LPCWSTR text, UINT type)
{
    HWND owner = ::GetActiveWindow();
    if (owner != nullptr && !::IsWindowVisible(owner))
        owner = nullptr;
    return CheckitMessageBox(owner, text, type);
}

CheckitDialogOptions CheckitMessageBoxOptions(HWND owner, const std::wstring& title, const std::wstring& text, UINT type, const std::wstring& details)
{
    return BuildOptionsFromMbType(owner, title, text, type, details);
}

int CheckitMessageBoxCheck(HWND owner, const std::wstring& title, const std::wstring& text, UINT type, int default_result, const std::wstring& reg_value_name)
{
    if (IsDialogSuppressedInRegistry(reg_value_name))
        return default_result;

    CheckitDialogOptions opts = BuildOptionsFromMbType(owner, title, text, type, L"");
    bool checked = false;
    opts.show_dont_show_again = true;
    opts.dont_show_again_checked = &checked;

    const int res = CheckitShowDialog(opts);
    if (checked && (res == IDOK || res == IDYES))
        SuppressDialogInRegistry(reg_value_name);
    return res;
}

bool RenderFluentDialogToPng(const CheckitDialogOptions& options, bool dark, int dpi, const std::wstring& png_path, int& out_width, int& out_height)
{
    CFluentMessageBoxWindow wnd(options);
    return wnd.RenderOffscreenToPng(dark, dpi, png_path, out_width, out_height);
}
