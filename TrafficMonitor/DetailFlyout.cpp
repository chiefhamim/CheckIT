// DetailFlyout.cpp: the details flyout of the modern taskbar styles, see DetailFlyout.h
//
// Rendering: an ID2D1HwndRenderTarget at the window DPI, so every coordinate below is in logical px (DIPs).
// With the Windows 11 system backdrop the frame is extended over the whole window and the target is cleared to
// transparent (premultiplied alpha), so DWM's acrylic shows through; without it (Windows 10, Windows 11 21H2,
// high contrast) the flyout is a solid #1E1F26 (light: #F9F9FB) window at 98 % opacity. Over the acrylic the client
// area is cleared to the flyout colour at ~91 % (BACKDROP_TINT_*), so the desktop barely shows through.
// Text: DirectWrite (CDWriteSupport's factory), Segoe UI Variable Text (Segoe UI when it is missing), tabular figures;
// glyphs: Segoe Fluent Icons (Segoe MDL2 Assets when it is missing). Text layouts are cached by text, style and box,
// so a repaint for a hover or a tick with unchanged text builds no new layout.
// Content: DetailFlyoutModel.h (rebuilt once per monitor tick or interaction, never per frame).
// Device loss: EndDraw's D2DERR_RECREATE_TARGET drops the target and its brush; the next paint recreates them.
#include "stdafx.h"
#include "DetailFlyout.h"
#include "DetailFlyoutModel.h"
#include "DetailFormat.h"
#include "TrafficMonitor.h"
#include "TaskBarModernLayout.h"
#include "D2D1Support.h"
#include "IconFont.h"
#include "UiaMetricsProvider.h"
#include "WindowsSettingHelper.h"
#include "IniHelper.h"
#include "WIC.h"
#include "FluentControls.h"
#include <dwmapi.h>
#include <shellapi.h>               // SHGetStockIconInfo
#include <shlobj.h>                 // SHDefExtractIcon
#include <UIAutomationClient.h>     // control type ids
#include <dwrite_1.h>
#include <windowsx.h>
#include <wrl/client.h>
#include <cmath>
#include <cwctype>
#include <algorithm>
#include <map>
#include <unordered_map>

using Microsoft::WRL::ComPtr;
using namespace DetailFly;

namespace
{
    /////////////////////////////////////////////////////////////////////////
    // Geometry, logical px (4 / 8 / 12 / 16 spacing)

    constexpr float TARGET_WIDTH = 600.f;
    constexpr float NARROW_WIDTH = 500.f;       // narrower: one column
    constexpr float MIN_WIDTH = 300.f;
    constexpr float PAD = 16.f;                  // grid: 16 page level, 12 card level (see SPACE_*)
    constexpr float TOP_PAD = 16.f;
    constexpr float HEADER_RING = 44.f;
    constexpr float HEADER_RING_STROKE = 4.f;
    constexpr float NET_ARC_GAP = 1.5f;
    constexpr float HEADER_TEXT_GAP = 12.f;
    constexpr float ICON_BUTTON = 32.f;
    constexpr float TABS_GAP = 16.f;
    constexpr float TAB_BAR_HEIGHT = 32.f;
    constexpr float TAB_INSET = 3.f;
    constexpr float TAB_PAD_X = 14.f;
    constexpr float UNDERLINE_INSET = 10.f;     // SaaS tabs: each tab is its text + 2 x this; the indicator sits under the text
    constexpr float BODY_GAP = 16.f;
    constexpr float COLUMN_GAP = 12.f;
    constexpr float BLOCK_GAP = 12.f;
    constexpr float CARD_RADIUS = 10.f;
    constexpr float SECTION_PAD_X = 12.f;       // SaaS: a section's card padding
    constexpr float SECTION_PAD_Y = 12.f;
    constexpr float GRAPH_PAD = 12.f;
    constexpr float GRAPH_PLOT = 84.f;
    constexpr float GRAPH_LEGEND = 16.f;
    constexpr float GRAPH_LINE = 1.6f;
    constexpr float TILE_HEIGHT = 60.f;
    constexpr float TILE_GAP = 12.f;
    constexpr float TILE_PAD_X = 12.f;
    constexpr float TILE_VALUE_MIN_SCALE = 14.f / 22.f;
    constexpr float TILE_UNIT_SCALE = 0.62f;
    constexpr float CAPTION_HEIGHT = 16.f;
    constexpr float CAPTION_GAP = 6.f;
    constexpr float ROW_HEIGHT = 24.f;
    constexpr float WRAP_LINE = 18.f;
    constexpr float ROW_BLEED = 8.f;
    constexpr float KEY_VALUE_GAP = 12.f;
    constexpr float COPY_SPACE = 20.f;
    constexpr float BAR_HEIGHT = 6.f;
    constexpr float MAIN_BAR_HEIGHT = 10.f;
    constexpr float HEAT_CELL = 16.f;
    constexpr float HEAT_GAP = 3.f;
    constexpr float HEAT_MIN_CELL = 12.f;
    constexpr float TABLE_HEAD = 22.f;
    constexpr float TABLE_ROW = 26.f;
    constexpr float TABLE_GAP = 12.f;
    constexpr float CORE_MIN_WIDTH = 168.f;
    constexpr float CORE_GAP = 8.f;
    constexpr float CORE_HEADER = 20.f;
    constexpr float CORE_THREAD_ROW = 16.f;
    constexpr float CARD_PAD = 12.f;
    constexpr float CHART_SWITCH = 26.f;
    constexpr float CHART_PLOT = 80.f;      // SaaS: the usage chart is full width now, so it can be shorter
    constexpr float CARD_TITLE = 36.f;
    constexpr float CARD_INNER = 12.f;
    // The footer: its line 12 under the last block (8 + the body's 4 px tail), its row 12 under the line and 12 over
    // the bottom edge
    constexpr float FOOTER_GAP = 16.f;
    constexpr float FOOTER_PAD_Y = 12.f;
    constexpr float BUTTON_HEIGHT = 28.f;
    constexpr float BOTTOM_PAD = 12.f;
    constexpr float MENU_WIDTH = 220.f;
    constexpr float MENU_ITEM = 32.f;
    constexpr float MENU_PAD = 4.f;
    constexpr float SCREEN_GAP = 8.f;           // between the flyout and the taskbar (and the work area edges)
    constexpr float MAX_HEIGHT_SHARE = 0.7f;    // of the work area
    constexpr float MIN_VIEW = 120.f;
    constexpr float WHEEL_STEP = 48.f;

    constexpr UINT_PTR WATCH_TIMER_ID = 1;
    constexpr UINT WATCH_TIMER_MS = 250;
    constexpr UINT_PTR SHOW_TIMER_ID = 2;

    // The pointer: a small triangle in the gap between the flyout and the taskbar, pointing at the ring that was
    // clicked. Its own layered window (the flyout is a rectangle with a DWM frame), filled with the flyout colour and
    // outlined with its border colour; its base covers the flyout's border so the two read as one shape.
    namespace Beak
    {
        HWND g_hwnd{};
        constexpr float BEAK_W = 18.f, BEAK_H = 8.f;

        LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
        {
            if (msg == WM_NCHITTEST)
                return HTTRANSPARENT;
            if (msg == WM_MOUSEACTIVATE)
                return MA_NOACTIVATE;
            return ::DefWindowProcW(hwnd, msg, wp, lp);
        }

        void Hide()
        {
            if (g_hwnd != nullptr)
                ::ShowWindow(g_hwnd, SW_HIDE);
        }

        // tip_x: screen x of the tip; edge_y: the flyout edge facing the taskbar; down: the taskbar is below
        void Show(HWND above, int tip_x, int edge_y, bool down, float scale, COLORREF fill, BYTE fill_alpha, COLORREF border)
        {
            if (g_hwnd == nullptr)
            {
                WNDCLASSEXW wc{ sizeof(wc) };
                wc.lpfnWndProc = Proc;
                wc.hInstance = AfxGetInstanceHandle();
                wc.lpszClassName = L"CheckIT.FlyoutBeak";
                ::RegisterClassExW(&wc);
                g_hwnd = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                    wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
                if (g_hwnd == nullptr)
                    return;
            }
            const int w = (std::max)(6, static_cast<int>(std::lround(BEAK_W * scale)));
            const int h = (std::max)(3, static_cast<int>(std::lround(BEAK_H * scale))) + 1;      // +1: covers the flyout border
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -h;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            void* bits = nullptr;
            HDC screen = ::GetDC(nullptr);
            HDC mem = ::CreateCompatibleDC(screen);
            HBITMAP dib = ::CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (dib == nullptr || bits == nullptr)
            {
                ::DeleteDC(mem);
                ::ReleaseDC(nullptr, screen);
                return;
            }
            HGDIOBJ old = ::SelectObject(mem, dib);
            //4x4 supersampled triangle: base on row 0 (down) or the last row (up), tip at the other end
            const float half = w / 2.f;
            const float depth = static_cast<float>(h - 1);
            const float stroke = (std::max)(1.f, scale);
            const float slope_len = std::sqrt(half * half + depth * depth);
            auto* px = static_cast<DWORD*>(bits);
            for (int y = 0; y < h; y++)
            {
                for (int x = 0; x < w; x++)
                {
                    float inside = 0.f, edge = 0.f;
                    for (int sy = 0; sy < 4; sy++)
                    {
                        for (int sx = 0; sx < 4; sx++)
                        {
                            const float fx = x + (sx + 0.5f) / 4.f;
                            float fy = y + (sy + 0.5f) / 4.f;
                            if (!down)
                                fy = h - fy;            // mirror: base at the bottom
                            const float d = fy - 1.f;   // depth below the base row (row 0 covers the border)
                            if (d < 0.f)
                            {
                                inside += 1.f;          // the base row: flyout colour over its border
                                continue;
                            }
                            const float limit = half * (1.f - d / depth);
                            const float off = std::fabs(fx - half);
                            if (off <= limit)
                            {
                                inside += 1.f;
                                //distance to the slanted side
                                const float dist = (limit - off) * depth / slope_len;
                                if (dist < stroke)
                                    edge += 1.f;
                            }
                        }
                    }
                    inside /= 16.f;
                    edge /= 16.f;
                    const float e = inside > 0.f ? (std::min)(1.f, edge / inside) : 0.f;
                    const float r = GetRValue(fill) * (1.f - e) + GetRValue(border) * e;
                    const float g = GetGValue(fill) * (1.f - e) + GetGValue(border) * e;
                    const float b = GetBValue(fill) * (1.f - e) + GetBValue(border) * e;
                    const float a = inside * (fill_alpha / 255.f * (1.f - e) + e);
                    const BYTE A = static_cast<BYTE>(std::lround(a * 255.f));
                    px[y * w + x] = (static_cast<DWORD>(A) << 24) | (static_cast<DWORD>(std::lround(r * a)) << 16)
                        | (static_cast<DWORD>(std::lround(g * a)) << 8) | static_cast<DWORD>(std::lround(b * a));
                }
            }
            POINT pos{ tip_x - w / 2, down ? edge_y - 1 : edge_y - h + 1 };
            SIZE size{ w, h };
            POINT src{ 0, 0 };
            BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            ::UpdateLayeredWindow(g_hwnd, screen, &pos, &size, mem, &src, 0, &blend, ULW_ALPHA);
            ::SelectObject(mem, old);
            ::DeleteObject(dib);
            ::DeleteDC(mem);
            ::ReleaseDC(nullptr, screen);
            ::SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            UNREFERENCED_PARAMETER(above);
        }
    }
    constexpr UINT FIRST_DATA_WAIT_MS = 450;    // the longest a fresh open waits for its first data before it shows
    constexpr UINT_PTR COPIED_TIMER_ID = 3;
    constexpr UINT COPIED_MS = 1200;
    constexpr UINT_PTR TAB_ANIM_TIMER_ID = 4;
    // Segmented controls: the thumb's spring to a newly selected segment ("magnetic", like macOS): a damped spring with a
    // slight overshoot (about 4.6 %), settled after about 250 ms
    constexpr float SEG_SPRING_DAMPING = 0.7f;
    constexpr float SEG_SPRING_OMEGA = 28.6f;           // rad/s
    constexpr float SEG_SPRING_MS = 300.f;              // the animation ends here (the remaining offset is far below a pixel)
    constexpr float SEG_DRAG_SLOP = 3.f;                // DIP the pointer moves before a press on the thumb drags it
    // A hovered (unselected) segment: its text brightens to the primary colour over a very faint fill (no outline),
    // both fading in and out over this long (Windows 11 "subtle" pointer-over)
    constexpr float SEG_HOVER_FADE_MS = 120.f;
    constexpr BYTE SEG_HOVER_FILL_DARK = 14;            // overlay alpha at full hover (5.5 % white): a ghost pill
    constexpr BYTE SEG_HOVER_FILL_LIGHT = 11;           // (4.3 % black)
    constexpr BYTE SEG_THUMB_STROKE_DARK = 26;          // the selected thumb's border (SaaS: a visible 1 px edge)
    constexpr BYTE SEG_THUMB_STROKE_LIGHT = 22;
    constexpr LONG TOGGLE_WINDOW_MS = 600;      // a deactivation up to this long after a click was caused by that click
    constexpr LONG TOGGLE_TICK_SLACK_MS = 32;   // GetTickCount granularity (two 15.6 ms ticks)
    constexpr BYTE FALLBACK_OPACITY = 250;      // 98 %
    constexpr BYTE BACKDROP_TINT_DARK = 232;    // 91 % of the flyout colour over the acrylic
    constexpr BYTE BACKDROP_TINT_LIGHT = 236;

    // Segoe Fluent Icons / Segoe MDL2 Assets
    constexpr wchar_t GLYPH_COPY = 0xE8C8;
    constexpr float COPY_GLYPH_GAP = 13.f;      // from the copy glyph's centre to the text it copies (left of it)
    constexpr float COPY_GLYPH_HALF = 8.f;      // half the glyph's ink width
    constexpr wchar_t GLYPH_PIN = 0xE718;
    constexpr wchar_t GLYPH_UNPIN = 0xE77A;
    constexpr wchar_t GLYPH_SETTINGS = 0xE713;  // Setting (gear)
    constexpr float HEADER_BUTTON_GAP = 4.f;    // between the gear and the pin
    // The device's soft glow behind the header (centred on the ring): its radius as a share of the flyout width and
    // its alpha at the centre, fading out to 0 at the radius
    constexpr float GLOW_RADIUS_SHARE = 0.66f;
    constexpr BYTE GLOW_ALPHA_DARK = 51;        // 20 %
    constexpr BYTE GLOW_ALPHA_LIGHT = 35;       // 13.7 %
    constexpr wchar_t GLYPH_CHECK = 0xE73E;
    constexpr wchar_t GLYPH_CHEVRON_DOWN = 0xE70D;
    constexpr wchar_t GLYPH_CHEVRON_RIGHT = 0xE76C;
    constexpr wchar_t GLYPH_ROW = 0xE8FD;       // BulletedList
    constexpr wchar_t GLYPH_REPORT = 0xE8A5;    // Document

    /////////////////////////////////////////////////////////////////////////
    // Text styles

    enum TextStyle
    {
        TS_CAPTION,         // section caption: 11 px semibold, upper case, letter spacing
        TS_CAPTION_NOTE,    // right part of a caption line: 11 px regular
        TS_TITLE,           // "CPU": 20 px semibold
        TS_SUBTITLE,        // hardware name: 12 px
        TS_KEY,             // row key: 13 px
        TS_VALUE,           // row value: 13 px semibold
        TS_VALUE_WRAP,      // a wrapped value: 13 px semibold, 18 px lines
        TS_HINT,            // a grey note: 12.5 px, 18 px lines
        TS_TILE_CAPTION,    // 12 px
        TS_TILE_VALUE,      // 22 px semibold
        TS_RING,            // the number in the header ring: 14 px semibold
        TS_FOOTER,          // footer note: 12 px
        TS_LINK,            // footer link: 12.5 px semibold
        TS_TAB,             // 13 px
        TS_TAB_ON,          // 13 px semibold
        TS_SMALL,           // legends, axes: 11.5 px
        TS_CELL,            // table text: 13 px
        TS_CELL_NUM,        // table number: 13 px semibold
        TS_CARD_TITLE,      // 13 px semibold
        TS_BUTTON,          // 12.5 px semibold
        TS_CHIP,            // 11.5 px semibold
        TS_MENU,            // 13 px
        TS_MENU_KEY,        // 12 px (shortcut)
        TS_TOOLTIP,         // 12 px, 17 px lines
        TS_GLYPH,           // icons: 12 px
        TS_GLYPH_LARGE,     // icons: 14 px
        TS_COUNT
    };
    struct TextStyleDef
    {
        float size;
        DWRITE_FONT_WEIGHT weight;
        float box;          // height of the line box the text is centred in (one line per box when it wraps)
        bool icon;          // the icon font
    };
    const TextStyleDef TEXT_STYLES[TS_COUNT]{
        { 11.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, CAPTION_HEIGHT, false },
        { 11.f, DWRITE_FONT_WEIGHT_NORMAL, CAPTION_HEIGHT, false },
        { 17.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 22.f, false },
        { 12.f, DWRITE_FONT_WEIGHT_NORMAL, 16.f, false },
        { 13.f, DWRITE_FONT_WEIGHT_NORMAL, ROW_HEIGHT, false },
        { 13.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, ROW_HEIGHT, false },
        { 13.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, WRAP_LINE, false },
        { 12.5f, DWRITE_FONT_WEIGHT_NORMAL, WRAP_LINE, false },
        { 12.f, DWRITE_FONT_WEIGHT_NORMAL, 16.f, false },
        { 22.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 28.f, false },
        { 14.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 18.f, false },
        { 12.f, DWRITE_FONT_WEIGHT_NORMAL, 16.f, false },
        { 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, BUTTON_HEIGHT, false },
        { 13.f, DWRITE_FONT_WEIGHT_NORMAL, 26.f, false },
        { 13.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 26.f, false },
        { 11.5f, DWRITE_FONT_WEIGHT_NORMAL, 16.f, false },
        { 13.f, DWRITE_FONT_WEIGHT_NORMAL, TABLE_ROW, false },
        { 13.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, TABLE_ROW, false },
        { 13.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 20.f, false },
        { 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, BUTTON_HEIGHT, false },
        { 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 20.f, false },
        { 13.f, DWRITE_FONT_WEIGHT_NORMAL, MENU_ITEM, false },
        { 12.f, DWRITE_FONT_WEIGHT_NORMAL, MENU_ITEM, false },
        { 12.f, DWRITE_FONT_WEIGHT_NORMAL, 17.f, false },
        { 12.f, DWRITE_FONT_WEIGHT_NORMAL, 16.f, true },
        { 14.f, DWRITE_FONT_WEIGHT_NORMAL, 16.f, true },
    };

    D2D1_COLOR_F ToColor(COLORREF color, BYTE alpha = 255)
    {
        return D2D1::ColorF(GetRValue(color) / 255.f, GetGValue(color) / 255.f, GetBValue(color) / 255.f, alpha / 255.f);
    }

    // `from` blended towards `to` by t (0..1)
    COLORREF MixColor(COLORREF from, COLORREF to, float t)
    {
        t = (std::max)(0.f, (std::min)(1.f, t));
        auto mix = [t](int a, int b) { return static_cast<BYTE>(std::lround(static_cast<float>(a) + static_cast<float>(b - a) * t)); };
        return RGB(mix(GetRValue(from), GetRValue(to)), mix(GetGValue(from), GetGValue(to)), mix(GetBValue(from), GetBValue(to)));
    }

    std::wstring Upper(std::wstring text)
    {
        if (!text.empty())
            ::CharUpperBuffW(&text[0], static_cast<DWORD>(text.size()));
        return text;
    }

    bool IsHighContrast()
    {
        HIGHCONTRASTW hc{ sizeof(hc) };
        return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
    }

    bool FontExists(const wchar_t* family)
    {
        IDWriteFactory* factory = CDWriteSupport::GetFactory();
        ComPtr<IDWriteFontCollection> collection{};
        if (factory == nullptr || FAILED(factory->GetSystemFontCollection(&collection, FALSE)))
            return false;
        UINT32 index{};
        BOOL exists{};
        return SUCCEEDED(collection->FindFamilyName(family, &index, &exists)) && exists;
    }

    bool IsTaskbarAutoHide()
    {
        APPBARDATA data{ sizeof(data) };
        return (::SHAppBarMessage(ABM_GETSTATE, &data) & ABS_AUTOHIDE) != 0;
    }

    /////////////////////////////////////////////////////////////////////////
    // Interactive regions, rebuilt by every layout pass

    enum class HotKind
    {
        Copy,       // a value: click copies it
        Device,     // Laptop mode: switch between CPU / GPU / RAM / Board / Net (index)
        Tab,        // a tab (index)
        Range,      // the usage chart's range switch (index)
        Pin,        // the header's pin button
        Settings,   // the header's gear button (left of the pin): CheckIT's settings at this flyout's page
        Report,     // the footer's "Copy report" button
        Link,       // the footer link
        Toggle,     // a collapsible card's title
        Bar,        // a chart bar / heat cell: hover shows its tooltip, click copies it
        Thumb,      // the scroll bar thumb (drag)
        Menu,       // an item of the copy menu (index)
        Action,     // an empty-state action button (action)
        Command,    // 1.0.5: a list button / switch / row (command: "bt.connect:<address>"...), run without closing
    };

    struct Hot
    {
        HotKind kind{ HotKind::Copy };
        D2D1_RECT_F rect{};         // body items: content coordinates (window = + body top - scroll); others: window
        bool body{};
        int index{ -1 };
        EmptyAction action{ EmptyAction::None };
        std::wstring command;       // HotKind::Command
        std::wstring id;            // stable across rebuilds (focus, hover and the "Copied" chip follow it)
        std::wstring name;          // accessible name (row key, tab text...)
        std::wstring value;         // accessible value
        std::wstring copy_value;
        std::wstring copy_row;
        std::wstring tip;           // a tooltip: the whole text of something trimmed, a chart bar's numbers
        bool focusable{ true };
    };

    // State shared by every flyout window (the last close decides whether a click toggles) and the [flyout] settings
    CDetailFlyout* s_instance{};
    DWORD s_last_close_tick{};
    DetailDevice s_last_close_device{};
    int s_last_close_group{ -1 };
    bool s_closed_by_deactivation{};
    int s_tabs[8]{};                // last tab per DetailDevice
    int s_chart_range{};            // NET usage chart: 0 days, 1 weeks, 2 months

    int DeviceIndex(DetailDevice device) { return (std::max)(0, (std::min)(7, static_cast<int>(device))); }
}

/////////////////////////////////////////////////////////////////////////////
// Implementation

struct CDetailFlyout::Impl
{
    explicit Impl(CDetailFlyout& wnd) : m_wnd(wnd) {}

    CDetailFlyout& m_wnd;

    // Placement and state
    bool m_open{};
    DetailDevice m_device{};
    int m_group{ -1 };              // FAN / SENSOR: the group's index in the ring settings
    HWND m_owner{};
    CRect m_owner_rect;
    CPoint m_anchor;
    CRect m_taskbar_rect;           // screen px
    CRect m_work_rect;
    bool m_taskbar_bottom{ true };
    UINT m_dpi{ 96 };
    float m_scale{ 1.f };
    bool m_light{};
    bool m_backdrop{};              // the system backdrop draws the background (frame extended, transparent client)
    bool m_layered{};               // fallback: WS_EX_LAYERED at 94 %
    bool m_rounded{};               // DWM rounds the corners (and draws the border)
    bool m_appearance_set{};
    bool m_activated{};
    Palette m_pal{ GetPalette(false) };
    unsigned long long m_tick_sequence{ ~0ULL };
    unsigned long long m_app_generation{};      // CNetAppTracker::Generation() the model was built with
    bool m_pending_show{};              // opened, waiting (briefly) for the first tick with its data before it shows
    unsigned long long m_pending_sequence{};
    ULONGLONG m_open_tick{};            // when this device's flyout was opened (GetTickCount64): the data still filling in
    float m_width{ TARGET_WIDTH };      // DIP
    bool m_narrow{};                    // one column
    float m_max_height{ 800.f };        // DIP

    // Content and layout
    Model m_model;
    std::vector<Hot> m_hots;
    float m_body_top{};
    float m_body_height{};          // the body's whole height
    float m_view_height{};          // the body's visible height
    float m_total_height{};
    float m_scroll{};
    std::vector<float> m_board_history;
    std::vector<UiaMetricItem> m_uia_items;
    std::wstring m_full_text;
    std::map<std::wstring, bool> m_expanded;    // collapsible cards the user opened / closed

    // Interaction
    std::wstring m_hover_id;
    std::wstring m_focus_id;
    std::wstring m_press_id;
    std::wstring m_copied_id;
    bool m_focus_visible{};         // keyboard focus ring (not after mouse use)
    bool m_tracking_mouse{};
    bool m_dragging{};
    float m_drag_start_y{};
    float m_drag_start_scroll{};
    bool m_pinned{};
    bool m_in_card{};               // drawing / measuring a block inside its SaaS card
    // Tab indicator: glides (with a slight magnetic overshoot) from the old tab to the new one
    // Segmented controls (the tab row, the usage chart's range switch): a rounded track with a thumb behind the selected
    // segment. A newly selected segment pulls the thumb over with a spring; the thumb can be dragged, follows the pointer
    // and snaps to the nearest segment when it is released.
    struct SegControl
    {
        int owner{ -1 };                    // the device (and tab) the control was painted for: another one never animates
        int selected{ -1 };                 // the segment the thumb rests on (-1: not painted yet)
        float x{}, w{};                     // the thumb as last painted (DIP, from the track's left)
        float from_x{}, from_w{};           // the spring's start
        ULONGLONG start{};
        bool anim{};
        bool drag{};                        // the thumb is being dragged
        bool moved{};                       // ... and has moved past SEG_DRAG_SLOP
        float press_x{};                    // the pointer at the press (DIP, window x)
        float press_thumb{};                // the thumb's left at the press
        float drag_x{};                     // the thumb's left while dragged
        float track_x{};                    // the track's left (DIP, window x; the controls never scroll sideways)
        std::vector<std::pair<float, float>> segs;      // each segment's left (from the track's left) and width
        std::vector<float> hover;           // each segment's pointer-over level, 0..1 (fades towards its target)
        ULONGLONG hover_tick{};             // when the levels were last advanced
        bool fading{};                      // a level is still on its way: the animation timer keeps repainting
    };
    SegControl m_seg[3];                    // 0: the tab row, 1: the usage chart's range switch, 2: Laptop mode 5-device switcher
    int m_seg_drag{ -1 };                   // the control whose thumb the pointer holds
    float m_test_seg_ms{ -1.f };            // render test: the thumb frozen this many ms into its spring from m_test_seg_from
    int m_test_seg_from{ -1 };
    bool m_test_render{};                   // render test: no time passes (fades show their end state)
    bool m_test_laptop_mode{};              // render test: simulate [task_bar] laptop_mode
    bool m_menu_open{};
    D2D1_POINT_2F m_menu_anchor{};
    bool m_menu_has_target{};
    Hot m_menu_target;
    int m_menu_hover{ -1 };

    // DirectWrite (device independent)
    std::wstring m_font_family;
    std::wstring m_icon_family;
    ComPtr<IDWriteTextFormat> m_formats[TS_COUNT];
    ComPtr<IDWriteInlineObject> m_ellipsis[TS_COUNT];
    ComPtr<IDWriteTypography> m_typography;
    struct CachedLayout
    {
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS metrics{};
        unsigned last_use{};    // m_paint_serial of the last paint that used it
        bool has_marks{};       // the text has a ▲ / ▼: drawn in the upload / download colour
        bool effects{};         // drawing effects (brushes) are set on a range: cleared before a draw without them
    };
    std::unordered_map<std::wstring, CachedLayout> m_layouts;
    unsigned m_paint_serial{ 1 };
    static const size_t LAYOUT_CACHE_SOFT_LIMIT = 256;  // above this, layouts not used by this or the last paint go

    // Direct2D
    ComPtr<ID2D1Factory> m_factory;
    ComPtr<ID2D1StrokeStyle> m_round_stroke;
    uint64_t m_wireless_version{};          // 1.0.5: the shown wireless tab's data version (a change rebuilds)
    int m_wireless_key{ -1 };               // device * 16 + tab whose data polls fast; -1: none
    float m_dim{ 1.f };                     // 1.0.5: < 1 while drawing a dimmed list row (Brush scales every alpha)
    ComPtr<ID2D1HwndRenderTarget> m_rt;
    ComPtr<ID2D1SolidColorBrush> m_brush;
    ComPtr<ID2D1SolidColorBrush> m_fx[3];   // text ranges in other colours (ApplyTextEffects): unit, ▲ upload, ▼ download
    unsigned m_target_serial{};             // a new render target (window or render test): device bitmaps are made again
    // Gradient brushes kept between paints (DrawIdentityGlow, the scroll fades), made again for a new target or colour
    ComPtr<ID2D1RadialGradientBrush> m_glow_brush;
    unsigned m_glow_serial{};
    COLORREF m_glow_key{};
    ComPtr<ID2D1LinearGradientBrush> m_fade_brush[2];  // 0: top edge, 1: bottom edge
    unsigned m_fade_serial[2]{};
    COLORREF m_fade_color[2]{};

    // App icons of the process lists: extracted when a list is built (PrepareIcons, never while painting) at the
    // pixel size of 16 DIP, kept as premultiplied pixels; the device bitmap is made at the first paint on a target
    struct AppIcon
    {
        UINT px{};                          // the size it was extracted for (16 DIP at the flyout's DPI)
        UINT width{}, height{};             // px
        std::vector<BYTE> pixels;           // premultiplied BGRA (empty: nothing could be extracted)
        ComPtr<ID2D1Bitmap> bitmap;
        unsigned serial{};                  // m_target_serial the bitmap belongs to
        unsigned last_use{};                // m_icon_pass of the last list that showed it
    };
    std::unordered_map<std::wstring, AppIcon> m_icons;  // key: the image path ("": the stock application icon)
    unsigned m_icon_pass{};
    static const size_t ICON_CACHE_LIMIT = 48;          // above this, icons the current lists do not show go

    // Accessibility
    CUiaMetricsRoot* m_uia{};

    HWND Hwnd() const { return m_wnd.GetSafeHwnd(); }

    /////////////////////////////////////////////////////////////////////////
    // Window

    bool Create()
    {
        if (!EnsureTextFormats())
            return false;
        const CString class_name = AfxRegisterWndClass(0, ::LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr);
        //WS_THICKFRAME (its frame is removed in WM_NCCALCSIZE) gives the window the DWM shadow and rounded corners
        if (!m_wnd.CreateEx(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, class_name, L"CheckIT", WS_POPUP | WS_THICKFRAME, 0, 0, 1, 1, nullptr, nullptr))
            return false;
        //The full version runs elevated: let the theme broadcast from medium-integrity processes through
        ::ChangeWindowMessageFilterEx(Hwnd(), WM_SETTINGCHANGE, MSGFLT_ALLOW, nullptr);
        ::ChangeWindowMessageFilterEx(Hwnd(), WM_THEMECHANGED, MSGFLT_ALLOW, nullptr);
        m_uia = CUiaMetricsRoot::Create(Hwnd(), L"CheckIT details");
        return true;
    }

    void ApplyAppearance()
    {
        HWND hwnd = Hwnd();
        const BOOL dark = m_light ? FALSE : TRUE;
        ::DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
        m_rounded = SUCCEEDED(::DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner)));
        const COLORREF border = m_pal.border;
        ::DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border));

        bool backdrop = false;
        if (!IsHighContrast())
        {
            const DWM_SYSTEMBACKDROP_TYPE type = DWMSBT_TRANSIENTWINDOW;
            backdrop = SUCCEEDED(::DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &type, sizeof(type)));
        }
        else
        {
            const DWM_SYSTEMBACKDROP_TYPE type = DWMSBT_NONE;
            ::DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &type, sizeof(type));
        }
        if (m_appearance_set && backdrop == m_backdrop)
            return;
        m_appearance_set = true;
        m_backdrop = backdrop;
        //The backdrop shows through the client area where it is transparent: the frame covers the whole window
        const MARGINS margins = backdrop ? MARGINS{ -1, -1, -1, -1 } : MARGINS{ 0, 0, 0, 0 };
        ::DwmExtendFrameIntoClientArea(hwnd, &margins);
        const bool layered = !backdrop;
        if (layered != m_layered)
        {
            const LONG_PTR ex_style = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, layered ? (ex_style | WS_EX_LAYERED) : (ex_style & ~static_cast<LONG_PTR>(WS_EX_LAYERED)));
            if (layered)
                ::SetLayeredWindowAttributes(hwnd, 0, FALLBACK_OPACITY, LWA_ALPHA);
            m_layered = layered;
        }
        DiscardTarget();        //the alpha mode of the target follows the backdrop
    }

    // The flyout's width and greatest height for a work area (physical px) at the current scale
    void SizeForWorkArea(int work_width, int work_height)
    {
        const float work_w = static_cast<float>(work_width) / m_scale;
        const float work_h = static_cast<float>(work_height) / m_scale;
        m_width = std::floor((std::max)(MIN_WIDTH, (std::min)(TARGET_WIDTH, work_w - 2.f * SCREEN_GAP)));
        m_narrow = m_width < NARROW_WIDTH;
        m_max_height = (std::max)(240.f, (std::min)(work_h - 2.f * SCREEN_GAP, (std::max)(MAX_HEIGHT_SHARE * work_h, 420.f)));
    }

    bool Show(DetailDevice device, HWND owner, CPoint anchor, int group)
    {
        auto& data = CDetailData::Instance();
        if (m_open && m_device != device)
            data.SetFlyoutOpen(m_device, false);
        const bool same = (m_open && m_device == device && m_group == group);
        if (!same)
        {
            m_board_history.clear();
            m_open_tick = ::GetTickCount64();
            ResetInteraction();
            m_scroll = 0.f;
        }

        m_light = CWindowsSettingHelper::IsWindows10LightTheme();
        m_pal = GetPalette(m_light);
        ApplyAppearance();

        m_device = device;
        m_group = group;
        m_owner = owner;
        m_anchor = anchor;
        ::GetWindowRect(owner, m_owner_rect);
        UINT dpi_x{}, dpi_y{};
        const CRect anchor_rect{ anchor, CSize(1, 1) };
        const UINT dpi = theApp.DPIFromRect(anchor_rect, &dpi_x, &dpi_y) ? dpi_x : static_cast<UINT>(theApp.GetDpi());
        if (dpi != m_dpi)
            DiscardTarget();
        m_dpi = (dpi > 0 ? dpi : 96);
        m_scale = static_cast<float>(m_dpi) / 96.f;
        UpdateScreenRects();

        data.SetFlyoutOpen(device, true);
        m_open = true;
        m_activated = false;
        s_closed_by_deactivation = false;
        m_tick_sequence = ~0ULL;
        Refresh(true);

        const std::wstring name = m_model.name;
        ::SetWindowTextW(Hwnd(), name.c_str());
        if (m_uia != nullptr)
            m_uia->SetName(name);

        HWND hwnd = Hwnd();
        if (!same && !::IsWindowVisible(hwnd) && theApp.m_pMainWnd != nullptr)
        {
            //A fresh open: the device's extra data (sensor snapshot, adapters, memory details) only comes with a monitor
            //tick that sees the flyout open. Ask for that tick now and show the window when it is in (or after
            //FIRST_DATA_WAIT_MS at the latest), so the card opens at its final size instead of growing a moment later.
            m_pending_show = true;
            m_pending_sequence = data.GetTickSequence();
            ::SetTimer(hwnd, SHOW_TIMER_ID, FIRST_DATA_WAIT_MS, nullptr);
            theApp.m_pMainWnd->PostMessage(WM_TIMER, MONITOR_TIMER, 0);
            return true;
        }
        Reveal(!same);
        return true;
    }

    void ResetInteraction()
    {
        m_hover_id.clear();
        m_focus_id.clear();
        m_press_id.clear();
        m_copied_id.clear();
        m_focus_visible = false;
        m_dragging = false;
        m_menu_open = false;
        m_menu_hover = -1;
        m_pinned = false;
    }

    // Puts the (laid out) window on screen, active, and starts watching the taskbar
    void Reveal(bool announce)
    {
        HWND hwnd = Hwnd();
        if (m_pending_show)
        {
            m_pending_show = false;
            ::KillTimer(hwnd, SHOW_TIMER_ID);
        }
        ::SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        ::RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        UpdateBeak();
        ::SetForegroundWindow(hwnd);
        ::SetFocus(hwnd);
        ::SetTimer(hwnd, WATCH_TIMER_ID, WATCH_TIMER_MS, nullptr);
        if (m_uia != nullptr && announce)
            m_uia->Announce(m_full_text.c_str(), L"CheckIT.Details", false);
    }

    // A pending show: is the newest tick one that ran with this flyout open (so its extra data is in)?
    bool FirstDataArrived()
    {
        auto& data = CDetailData::Instance();
        if (data.GetTickSequence() == m_pending_sequence)
            return false;
        if (m_device == DetailDevice::NET)
        {
            const NetDetail net = data.GetNet();
            return net.adapter.valid || !net.other_adapters.empty();
        }
        //Idle: that tick started before the flyout asked for a sensor snapshot
        return data.GetSensorState() != DetailSensorState::Idle;
    }

    void Hide(bool by_deactivation)
    {
        if (!m_open)
        {
            //Never leave a window on screen that no longer counts as open (it would not close on Esc or a click elsewhere)
            HWND hwnd = Hwnd();
            if (hwnd != nullptr && ::IsWindowVisible(hwnd))
            {
                ::KillTimer(hwnd, WATCH_TIMER_ID);
                ::ShowWindow(hwnd, SW_HIDE);
        Beak::Hide();
            }
            return;
        }
        m_open = false;
        if (m_pending_show)
        {
            m_pending_show = false;
            ::KillTimer(Hwnd(), SHOW_TIMER_ID);
        }
        CDetailData::Instance().SetFlyoutOpen(m_device, false);
        SyncWireless(0);
        s_last_close_tick = ::GetTickCount();
        s_last_close_device = m_device;
        s_last_close_group = m_group;
        s_closed_by_deactivation = by_deactivation;
        HWND hwnd = Hwnd();
        ::KillTimer(hwnd, WATCH_TIMER_ID);
        ::KillTimer(hwnd, COPIED_TIMER_ID);
        if (::GetCapture() == hwnd)
            ::ReleaseCapture();
        ResetInteraction();
        m_icons.clear();        //the app icons of the process lists: made again (current) at the next open
        ::ShowWindow(hwnd, SW_HIDE);
        Beak::Hide();
    }

    void UpdateScreenRects()
    {
        HMONITOR monitor = ::MonitorFromPoint(m_anchor, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{ sizeof(info) };
        ::GetMonitorInfoW(monitor, &info);
        m_work_rect = info.rcWork;
        const CRect monitor_rect{ info.rcMonitor };
        //The taskbar: the top-level window the taskbar window is embedded in (Shell_TrayWnd or a secondary taskbar)
        HWND root = ::GetAncestor(m_owner, GA_ROOT);
        CRect taskbar;
        ::GetWindowRect(root != nullptr ? root : m_owner, taskbar);
        CRect clipped;
        if (!clipped.IntersectRect(taskbar, monitor_rect))
            clipped = m_owner_rect;
        m_taskbar_rect = clipped;
        m_taskbar_bottom = (m_taskbar_rect.CenterPoint().y >= monitor_rect.CenterPoint().y);
        SizeForWorkArea(m_work_rect.Width(), m_work_rect.Height());
    }

    // Size and place the window for the current content: centred on the anchor, SCREEN_GAP above the taskbar
    // (below it when the taskbar is at the top), clamped to the work area
    // True when the window moved or changed size
    bool Place()
    {
        const int width = static_cast<int>(std::lround(m_width * m_scale));
        const int gap = static_cast<int>(std::lround(SCREEN_GAP * m_scale));
        const int max_height = (std::max)(1, m_work_rect.Height() - 2 * gap);
        const int height = (std::min)(max_height, static_cast<int>(std::ceil(m_total_height * m_scale)));
        int x = m_anchor.x - width / 2;
        x = (std::min)(x, static_cast<int>(m_work_rect.right) - gap - width);
        x = (std::max)(x, static_cast<int>(m_work_rect.left) + gap);
        int y = m_taskbar_bottom ? m_taskbar_rect.top - gap - height : m_taskbar_rect.bottom + gap;
        y = (std::min)(y, static_cast<int>(m_work_rect.bottom) - gap - height);
        y = (std::max)(y, static_cast<int>(m_work_rect.top) + gap);
        CRect current;
        ::GetWindowRect(Hwnd(), current);
        if (current == CRect(x, y, x + width, y + height))
            return false;
        //No copied bits: the old frame at the new top would show the bottom of the content twice until the repaint
        ::SetWindowPos(Hwnd(), HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_NOCOPYBITS);
        if (m_rt)
            m_rt->Resize(D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height)));
        if (::IsWindowVisible(Hwnd()))
            UpdateBeak();
        return true;
    }

    // The pointer at the clicked ring, on the flyout edge that faces the taskbar
    void UpdateBeak()
    {
        CRect rc;
        ::GetWindowRect(Hwnd(), rc);
        const int margin = static_cast<int>(std::lround(20.f * m_scale));
        int tip = m_anchor.x;
        tip = (std::max)(tip, static_cast<int>(rc.left) + margin);
        tip = (std::min)(tip, static_cast<int>(rc.right) - margin);
        //Only when the taskbar is right there (a flyout pushed away from it by the work area gets no pointer)
        const int gap = m_taskbar_bottom ? m_taskbar_rect.top - rc.bottom : rc.top - m_taskbar_rect.bottom;
        if (gap < 0 || gap > static_cast<int>(std::lround(2.f * SCREEN_GAP * m_scale)))
        {
            Beak::Hide();
            return;
        }
        Beak::Show(Hwnd(), tip, m_taskbar_bottom ? rc.bottom : rc.top, m_taskbar_bottom, m_scale, m_pal.background, 255, m_pal.border);
    }

    // Rebuild the content from the data layer (force: even if no tick finished since the last time)
    void Refresh(bool force)
    {
        auto& data = CDetailData::Instance();
        const unsigned long long sequence = data.GetTickSequence();
        if (!force && sequence == m_tick_sequence)
            return;
        m_tick_sequence = sequence;
        Relayout();
    }

    // Model, measure, place, accessibility, repaint
    void Relayout()
    {
        BuildModel();
        Measure();
        const bool moved = Place();
        PublishAccessibility();
        //A resized window is painted at once, so no frame of the old size is ever composed at the new one
        if (moved && ::IsWindowVisible(Hwnd()))
            ::RedrawWindow(Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        else
            ::InvalidateRect(Hwnd(), nullptr, FALSE);
    }

    void Measure()
    {
        m_total_height = Walk(nullptr);
    }

    void OnTick()
    {
        if (!m_open)
            return;
        auto& data = CDetailData::Instance();
        if (m_pending_show)
        {
            if (!FirstDataArrived())
                return;
            m_open_tick = ::GetTickCount64();       //the skeleton rows count from here
            Refresh(true);
            Reveal(true);
            return;
        }
        if (IsWirelessTab(m_device, s_tabs[DeviceIndex(m_device)]) && WirelessVersion(m_device, s_tabs[DeviceIndex(m_device)]) != m_wireless_version)
        {
            Relayout();
            return;
        }
        if (data.GetTickSequence() == m_tick_sequence)
        {
            //The per-app tracker folds on its own: new data of it alone rebuilds the Usage tab (TOP APPS)
            if (m_device == DetailDevice::NET && s_tabs[DeviceIndex(m_device)] == 1 && CNetAppTracker::Instance().Generation() != m_app_generation)
                Relayout();
            return;
        }
        if (m_device == DetailDevice::BOARD)
        {
            //The data layer keeps no mainboard history: the graph covers the time the flyout has been open
            const BoardDetail board = data.GetBoard();
            m_board_history.push_back(board.temperature ? board.temperature.value : DetailHistory::GAP);
            const size_t capacity = static_cast<size_t>((std::max)(2, data.GetCpu().usage_history.capacity));
            if (m_board_history.size() > capacity)
                m_board_history.erase(m_board_history.begin(), m_board_history.begin() + static_cast<std::ptrdiff_t>(m_board_history.size() - capacity));
        }
        Refresh(false);
    }

    // The first data of a fresh open did not come in time: show what there is
    void OnShowTimeout()
    {
        ::KillTimer(Hwnd(), SHOW_TIMER_ID);
        if (!m_open || !m_pending_show)
            return;
        m_open_tick = ::GetTickCount64();
        Refresh(true);
        Reveal(true);
    }

    // WM_DPICHANGED. Place() itself moves the (often still hidden) window onto the anchor's monitor, and with
    // PerMonitorV2 that alone sends this message when that monitor's DPI differs from the one the window was on.
    // The flyout already sizes itself for m_dpi, so the suggested rectangle is ignored; only a DPI other than the
    // one it laid out for (a scaling change, or a DPI query that failed in Show) re-lays it out at the new DPI.
    void OnDpiChanged(UINT dpi)
    {
        if (!m_open || dpi == 0 || dpi == m_dpi)
            return;
        m_dpi = dpi;
        m_scale = static_cast<float>(m_dpi) / 96.f;
        SizeForWorkArea(m_work_rect.Width(), m_work_rect.Height());
        DiscardTarget();
        Refresh(true);
    }

    // The Windows appearance changed (light/dark, accent, transparency, high contrast: Fluent::ThemeChangedMessage,
    // posted by the main dialog after it refreshed the cached theme and accent). An open (or pinned) flyout re-themes
    // in place: frame, backdrop, palette, the device colours of the model, the beak.
    void ReTheme()
    {
        const bool light = CWindowsSettingHelper::IsWindows10LightTheme();
        m_light = light;
        m_pal = GetPalette(m_light);
        m_appearance_set = false;       //re-applies the backdrop and the frame even when the backdrop type is the same
        ApplyAppearance();
        DiscardTarget();
        if (!m_open)
            return;
        Refresh(true);
        if (::IsWindowVisible(Hwnd()))
        {
            ::RedrawWindow(Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            UpdateBeak();
        }
    }

    // Close when the taskbar window hides, moves vertically (auto-hide, another edge) or goes away;
    // follow it when it only moves sideways (its width changed)
    void Watch()
    {
        if (!m_open)
            return;
        if (!::IsWindow(m_owner) || !::IsWindowVisible(m_owner))
        {
            Hide(false);
            return;
        }
        CRect rect;
        ::GetWindowRect(m_owner, rect);
        if (rect.top != m_owner_rect.top || rect.bottom != m_owner_rect.bottom)
        {
            //An auto-hide taskbar slides away as soon as the mouse moves onto the flyout: keep the flyout where it is
            //(it still closes on a click elsewhere, Esc, or when the taskbar window hides). Any other vertical move closes it.
            if (!IsTaskbarAutoHide())
            {
                Hide(false);
                return;
            }
            m_owner_rect = rect;
            return;
        }
        if (rect.left != m_owner_rect.left)
        {
            m_anchor.x += rect.left - m_owner_rect.left;
            m_owner_rect = rect;
            Place();
        }
        m_owner_rect = rect;
        //Never activated (SetForegroundWindow was refused): close on a click outside the flyout and the taskbar window
        if (!m_activated && !m_pinned && ((::GetAsyncKeyState(VK_LBUTTON) | ::GetAsyncKeyState(VK_RBUTTON)) & 0x8000) != 0)
        {
            POINT cursor{};
            ::GetCursorPos(&cursor);
            CRect self;
            ::GetWindowRect(Hwnd(), self);
            if (!self.PtInRect(cursor) && !m_owner_rect.PtInRect(cursor))
                Hide(false);
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Content

    // SaaS layout (Figma "SaaS concept v1.3"): the left column's stat tiles become one row of up to 4 across the top and
    // its 60 s graph a full-width card under them; the sections stay in the two columns below, each in its own card
    static void SaasArrange(Model& m)
    {
        std::vector<Block> head;
        for (BlockKind kind : { BlockKind::Tiles, BlockKind::Graph })
        {
            for (size_t i = 0; i < m.left.size(); i++)
            {
                if (m.left[i].kind != kind)
                    continue;
                Block block = std::move(m.left[i]);
                m.left.erase(m.left.begin() + static_cast<std::ptrdiff_t>(i));
                if (kind == BlockKind::Tiles)
                {
                    const int n = static_cast<int>(block.tiles.size());
                    block.tile_columns = n <= 4 ? n : (n <= 6 ? 3 : 4);
                }
                head.push_back(std::move(block));
                break;
            }
        }
        m.top.insert(m.top.begin(), std::make_move_iterator(head.begin()), std::make_move_iterator(head.end()));
    }

    void BuildModel()
    {
        BuildContext c;
        c.device = m_device;
        c.group = m_group;
        c.tab = s_tabs[DeviceIndex(m_device)];
        c.light = m_light;
        c.pal = m_pal;
        c.state = CDetailData::Instance().GetSensorState();
        //The first samples of an opened flyout (top processes) arrive within two monitor ticks: keep their place meanwhile
        const ULONGLONG fill_in_ms = (std::max)(4000ULL, 3ULL * static_cast<ULONGLONG>((std::max)(0, theApp.m_general_data.monitor_time_span)));
        c.just_opened = m_open && m_open_tick != 0 && ::GetTickCount64() - m_open_tick < fill_in_ms;
        c.board_history = &m_board_history;
        c.board_capacity = (std::max)(2, CDetailData::Instance().GetCpu().usage_history.capacity);
        c.chart_range = s_chart_range;
        c.is_expanded = [this](const std::wstring& id, bool default_expanded)
        {
            const auto it = m_expanded.find(id);
            return it != m_expanded.end() ? it->second : default_expanded;
        };
        m_app_generation = CNetAppTracker::Instance().Generation();
        SyncWireless(c.tab);
        m_wireless_version = WirelessVersion(m_device, c.tab);
        Build(m_model, c);
        SaasArrange(m_model);
        PrepareIcons();
    }

    // 1.0.5: the Bluetooth / Wi-Fi / Devices data poll fast while their tab shows
    void SyncWireless(int tab)
    {
        const int key = m_open ? static_cast<int>(m_device) * 16 + tab : -1;
        if (key == m_wireless_key || m_test_render)
            return;
        m_wireless_key = key;
        WirelessFastPolling(m_device, tab, m_open);
    }

    // A list button / switch / row: the action runs in the background, the flyout stays and shows the result
    void RunCommand(const std::wstring& command)
    {
        if (command.empty())
            return;
        RunWirelessCommand(command);
        Relayout();
    }

    bool IsLaptopMode() const
    {
        return m_test_render ? m_test_laptop_mode : theApp.m_taskbar_data.laptop_mode;
    }

    static constexpr DetailDevice LAPTOP_DEVICES[5]{
        DetailDevice::CPU, DetailDevice::GPU, DetailDevice::RAM, DetailDevice::BOARD, DetailDevice::NET
    };

    void SelectDevice(int index)
    {
        index = ((index % 5) + 5) % 5;
        const DetailDevice next = LAPTOP_DEVICES[index];
        if (next == m_device && m_group == -1)
            return;
        auto& data = CDetailData::Instance();
        if (Hwnd() != nullptr)
            data.SetFlyoutOpen(m_device, false);
        m_device = next;
        m_group = -1;
        if (Hwnd() != nullptr)
        {
            data.SetFlyoutOpen(m_device, true);
            if (theApp.m_pMainWnd != nullptr)
                theApp.m_pMainWnd->PostMessage(WM_TIMER, MONITOR_TIMER, 0);
        }
        m_board_history.clear();
        m_open_tick = ::GetTickCount64();
        m_scroll = 0.f;
        m_menu_open = false;
        m_hover_id.clear();
        m_copied_id.clear();
        const bool dev_focused = m_focus_id.rfind(L"dev", 0) == 0;
        Relayout();
        if (Hwnd() != nullptr)
            ::SetWindowTextW(Hwnd(), m_model.name.c_str());
        if (m_uia != nullptr)
        {
            m_uia->SetName(m_model.name);
            m_uia->Announce(m_model.title.c_str(), L"CheckIT.Details.Device", false);
        }
        if (dev_focused)
            SetFocusId(L"dev" + std::to_wstring(index), true);
    }

    void SelectTab(int tab)
    {
        const int count = static_cast<int>(m_model.tabs.size());
        if (count == 0)
            return;
        tab = (tab % count + count) % count;
        if (tab == m_model.tab)
            return;
        s_tabs[DeviceIndex(m_device)] = tab;
        m_scroll = 0.f;
        m_menu_open = false;
        m_hover_id.clear();
        const bool tab_focused = m_focus_id.rfind(L"tab", 0) == 0;
        Relayout();
        if (tab_focused)
            SetFocusId(L"tab" + std::to_wstring(tab), true);
        if (m_uia != nullptr)
            m_uia->Announce(m_model.tabs[static_cast<size_t>(tab)].c_str(), L"CheckIT.Details.Tab", false);
    }

    void SelectRange(int range)
    {
        range = (std::max)(0, (std::min)(2, range));
        if (range == s_chart_range)
            return;
        s_chart_range = range;
        Relayout();
    }

    /////////////////////////////////////////////////////////////////////////
    // Text

    bool EnsureTextFormats()
    {
        if (m_formats[0])
            return true;
        IDWriteFactory* factory = CDWriteSupport::GetFactory();
        if (factory == nullptr)
            return false;
        m_font_family = FontExists(L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
        m_icon_family = CheckitIconFont::FamilyName();
        for (int i = 0; i < TS_COUNT; i++)
        {
            if (TEXT_STYLES[i].icon && m_icon_family.empty())
                continue;
            const std::wstring& family = TEXT_STYLES[i].icon ? m_icon_family : m_font_family;
            if (FAILED(factory->CreateTextFormat(family.c_str(), nullptr, TEXT_STYLES[i].weight, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, TEXT_STYLES[i].size, L"", &m_formats[i])))
                return false;
            m_formats[i]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            if (SUCCEEDED(factory->CreateEllipsisTrimmingSign(m_formats[i].Get(), &m_ellipsis[i])))
            {
                const DWRITE_TRIMMING trimming{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                m_formats[i]->SetTrimming(&trimming, m_ellipsis[i].Get());
            }
        }
        if (SUCCEEDED(factory->CreateTypography(&m_typography)))
            m_typography->AddFontFeature({ DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1 });
        return true;
    }

    struct TextBox
    {
        float left{};       // left edge of the text itself
        float width{};      // width of the text itself
        int lines{};        // lines it takes (0: nothing)
        float height{};     // lines x the style's line box
        bool trimmed{};     // it did not fit: an ellipsis replaced its end
    };

    // The layout of a text in a box (cached: a repaint with the same text builds nothing)
    CachedLayout* GetLayout(TextStyle style, const std::wstring& text, float width, DWRITE_TEXT_ALIGNMENT alignment, bool underline, int max_lines,
        float font_scale, UINT32 small_from)
    {
        IDWriteFactory* factory = CDWriteSupport::GetFactory();
        if (text.empty() || factory == nullptr || !m_formats[style] || width <= 0.f)
            return nullptr;
        wchar_t key_prefix[96];
        swprintf_s(key_prefix, L"%d|%.2f|%d|%d|%d|%.3f|%u|", static_cast<int>(style), width, static_cast<int>(alignment), underline ? 1 : 0, max_lines, font_scale, small_from);
        std::wstring key = key_prefix;
        key += text;
        const auto found = m_layouts.find(key);
        if (found != m_layouts.end())
        {
            found->second.last_use = m_paint_serial;
            return &found->second;
        }
        // A bound for long sessions (live values change every tick): drop what the last two paints did not use. Entries
        // of the paint in progress stay, so the pointers it holds remain valid.
        if (m_layouts.size() > LAYOUT_CACHE_SOFT_LIMIT)
        {
            for (auto it = m_layouts.begin(); it != m_layouts.end();)
                it = (it->second.last_use + 1 < m_paint_serial) ? m_layouts.erase(it) : std::next(it);
        }

        const float line_box = TEXT_STYLES[style].box;
        CachedLayout entry;
        const UINT32 length = static_cast<UINT32>(text.size());
        if (FAILED(factory->CreateTextLayout(text.c_str(), length, m_formats[style].Get(), width, line_box * static_cast<float>(max_lines), &entry.layout)))
            return nullptr;
        const DWRITE_TEXT_RANGE range{ 0, length };
        entry.layout->SetTextAlignment(alignment);
        if (max_lines > 1)
        {
            //One line box per line, the baseline where a single centred line has it (Segoe UI: ascent 1.079 em, height 1.333 em)
            //Emergency breaks (Windows 8.1+): an IPv6 address has no break opportunity and would be cut otherwise
            if (FAILED(entry.layout->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK)))
                entry.layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            entry.layout->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line_box, line_box / 2.f + 0.4125f * TEXT_STYLES[style].size);
        }
        if (font_scale < 1.f)
            entry.layout->SetFontSize(TEXT_STYLES[style].size * font_scale, range);
        if (small_from < length)
        {
            //The unit of a tile value ("4.62" + " GHz"): smaller and regular, like the taskbar's units
            const DWRITE_TEXT_RANGE unit_range{ small_from, length - small_from };
            entry.layout->SetFontSize(TEXT_STYLES[style].size * font_scale * TILE_UNIT_SCALE, unit_range);
            entry.layout->SetFontWeight(DWRITE_FONT_WEIGHT_NORMAL, unit_range);
        }
        if (m_typography && !TEXT_STYLES[style].icon)
            entry.layout->SetTypography(m_typography.Get(), range);
        if (underline)
            entry.layout->SetUnderline(TRUE, range);
        if (style == TS_CAPTION)
        {
            ComPtr<IDWriteTextLayout1> layout1{};
            if (SUCCEEDED(entry.layout.As(&layout1)))
                layout1->SetCharacterSpacing(0.f, 0.7f, 0.f, range);
        }
        entry.layout->GetMetrics(&entry.metrics);
        entry.last_use = m_paint_serial;
        entry.has_marks = text.find_first_of(L"▲▼") != std::wstring::npos;
        return &m_layouts.emplace(std::move(key), std::move(entry)).first->second;
    }

    // Draws `text` (rt != nullptr) or only measures it, in a box `width` wide at (x, y), vertically centred in the
    // style's line box. Too long text ends with an ellipsis. max_lines > 1: it wraps (at words, else anywhere) onto up
    // to that many lines, one line box apart. font_scale < 1: a smaller size of the style. small_color: the colour of
    // the smaller unit (from small_from), else `color`. Every ▲ / ▼ in the text takes the upload / download colour.
    TextBox Text(ID2D1RenderTarget* rt, TextStyle style, const std::wstring& text, float x, float y, float width, COLORREF color,
        DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING, bool underline = false, int max_lines = 1, float font_scale = 1.f,
        UINT32 small_from = UINT32_MAX, BYTE alpha = 255, COLORREF small_color = CLR_INVALID)
    {
        TextBox box;
        max_lines = (std::max)(1, max_lines);
        CachedLayout* entry = GetLayout(style, text, width, alignment, underline, max_lines, font_scale, small_from);
        if (entry == nullptr)
            return box;
        const DWRITE_TEXT_METRICS& metrics = entry->metrics;
        const float line_box = TEXT_STYLES[style].box;
        box.left = x + metrics.left;
        box.width = metrics.width;
        box.lines = (std::max)(1, (std::min)(max_lines, static_cast<int>(metrics.lineCount)));
        box.height = line_box * static_cast<float>(box.lines);
        box.trimmed = static_cast<int>(metrics.lineCount) > max_lines || metrics.widthIncludingTrailingWhitespace > width + 0.5f
            || (max_lines == 1 && NaturalWidth(style, text, font_scale, small_from) > width + 0.5f);
        if (rt != nullptr)
        {
            const float top = (max_lines > 1) ? y : y + (line_box - metrics.height) / 2.f;
            ApplyTextEffects(*entry, text, small_from, small_color, alpha);
            rt->DrawTextLayout(D2D1::Point2F(x, top), entry->layout.Get(), Brush(color, alpha), max_lines > 1 ? D2D1_DRAW_TEXT_OPTIONS_CLIP : D2D1_DRAW_TEXT_OPTIONS_NONE);
        }
        return box;
    }

    // One line of text in a pill or badge, its capitals' ink centred on cy (Text centres the line box, ascent and
    // descent included, which puts capitals and digits ~0.06 em low: visible inside a 20-24 px pill).
    void PillText(ID2D1RenderTarget* rt, TextStyle style, const std::wstring& text, float x, float cy, float width, COLORREF color,
        DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING, BYTE alpha = 255)
    {
        if (rt == nullptr)
            return;
        CachedLayout* entry = GetLayout(style, text, width, alignment, false, 1, 1.f, UINT32_MAX);
        if (entry == nullptr)
            return;
        DWRITE_LINE_METRICS line{};
        UINT32 count{};
        entry->layout->GetLineMetrics(&line, 1, &count);
        const float cap_height = 0.7f * TEXT_STYLES[style].size;    // Segoe UI / Segoe UI Variable: 0.70 em
        const float top = (count > 0) ? cy - (line.baseline - cap_height / 2.f) : cy - TEXT_STYLES[style].box / 2.f;
        ApplyTextEffects(*entry, text, UINT32_MAX, CLR_INVALID, alpha);
        rt->DrawTextLayout(D2D1::Point2F(x, top), entry->layout.Get(), Brush(color, alpha), D2D1_DRAW_TEXT_OPTIONS_NONE);
    }

    // Ranges of a layout drawn in other colours than the text's own: the unit (small_color) and the ▲ / ▼ marks (the
    // upload / download colour). The brushes are this render target's (m_fx); a cached layout drawn later without such
    // ranges has its effects cleared first, so it never holds on to a colour of an earlier draw.
    void ApplyTextEffects(CachedLayout& entry, const std::wstring& text, UINT32 small_from, COLORREF small_color, BYTE alpha)
    {
        IDWriteTextLayout* layout = entry.layout.Get();
        const UINT32 length = static_cast<UINT32>(text.size());
        const bool unit = small_color != CLR_INVALID && small_from < length && m_fx[0];
        const bool marks = entry.has_marks && m_fx[1] && m_fx[2] && !IsHighContrast();
        if (entry.effects)
        {
            layout->SetDrawingEffect(nullptr, DWRITE_TEXT_RANGE{ 0, length });
            entry.effects = false;
        }
        if (unit)
        {
            m_fx[0]->SetColor(ToColor(small_color, alpha));
            layout->SetDrawingEffect(m_fx[0].Get(), DWRITE_TEXT_RANGE{ small_from, length - small_from });
            entry.effects = true;
        }
        if (marks)
        {
            m_fx[1]->SetColor(ToColor(NetColor(true, m_light), alpha));
            m_fx[2]->SetColor(ToColor(NetColor(false, m_light), alpha));
            for (UINT32 i = 0; i < length; i++)
            {
                if (text[i] == L'▲' || text[i] == L'▼')
                    layout->SetDrawingEffect(text[i] == L'▲' ? m_fx[1].Get() : m_fx[2].Get(), DWRITE_TEXT_RANGE{ i, 1 });
            }
            entry.effects = true;
        }
    }

    // Natural width of a text on one line (nothing trimmed)
    float NaturalWidth(TextStyle style, const std::wstring& text, float font_scale = 1.f, UINT32 small_from = UINT32_MAX)
    {
        const CachedLayout* entry = GetLayout(style, text, 8192.f, DWRITE_TEXT_ALIGNMENT_LEADING, false, 1, font_scale, small_from);
        return entry != nullptr ? entry->metrics.widthIncludingTrailingWhitespace : 0.f;
    }

    // Lines a text takes when it wraps in `width`
    int LineCount(TextStyle style, const std::wstring& text, float width, int max_lines)
    {
        const CachedLayout* entry = GetLayout(style, text, width, DWRITE_TEXT_ALIGNMENT_TRAILING, false, max_lines, 1.f, UINT32_MAX);
        return entry != nullptr ? (std::max)(1, (std::min)(max_lines, static_cast<int>(entry->metrics.lineCount))) : 1;
    }

    void Glyph(ID2D1RenderTarget* rt, wchar_t glyph, float cx, float cy, COLORREF color, bool large = false, BYTE alpha = 255)
    {
        if (rt == nullptr || glyph == 0 || !CheckitIconFont::HasGlyph(glyph))
            return;
        const TextStyle style = large ? TS_GLYPH_LARGE : TS_GLYPH;
        const float box = 20.f;
        const float top = cy - TEXT_STYLES[style].box / 2.f;
        Text(rt, style, std::wstring(1, glyph), cx - box / 2.f, top, box, color, DWRITE_TEXT_ALIGNMENT_CENTER, false, 1, 1.f, UINT32_MAX, alpha);
    }

    // Crisp vector fallbacks for structural flyout buttons (pin, card expand chevron) when no icon font is installed
    void DrawVectorPin(ID2D1RenderTarget* rt, float cx, float cy, COLORREF color, bool pinned)
    {
        if (rt == nullptr)
            return;
        ID2D1SolidColorBrush* brush = Brush(color);
        const D2D1_ELLIPSE head = D2D1::Ellipse(D2D1::Point2F(cx, cy - 2.f), 3.2f, 3.2f);
        if (pinned)
            rt->FillEllipse(head, brush);
        else
            rt->DrawEllipse(head, brush, 1.4f);
        rt->DrawLine(D2D1::Point2F(cx, cy + 1.2f), D2D1::Point2F(cx, cy + 5.8f), brush, 1.4f);
    }

    // A gear (eight teeth on a ring) for the settings button when no icon font is installed
    void DrawVectorGear(ID2D1RenderTarget* rt, float cx, float cy, COLORREF color)
    {
        if (rt == nullptr)
            return;
        ID2D1SolidColorBrush* brush = Brush(color);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.6f, 4.6f), brush, 1.4f);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.8f, 1.8f), brush, 1.2f);
        for (int i = 0; i < 8; i++)
        {
            const float a = static_cast<float>(i) * 0.785398163f;
            rt->DrawLine(D2D1::Point2F(cx + 4.6f * std::cos(a), cy + 4.6f * std::sin(a)), D2D1::Point2F(cx + 6.8f * std::cos(a), cy + 6.8f * std::sin(a)),
                brush, 1.8f, m_round_stroke.Get());
        }
    }

    // The device's identity: a large, very soft radial glow of its colour centred on the header ring, over the
    // (acrylic) background and under all content. Several stops give a smooth, near-Gaussian fall-off to 0, so it
    // reads as light, not as a coloured disc. Not drawn in high contrast.
    void DrawIdentityGlow(ID2D1RenderTarget* rt, float cx, float cy)
    {
        const COLORREF color = m_model.identity_color;
        if (rt == nullptr || color == 0 || IsHighContrast())
            return;
        const float radius = m_width * GLOW_RADIUS_SHARE;
        //One brush per target, colour and theme (made once, placed at each paint)
        const COLORREF key = color ^ (m_light ? 0x01000000u : 0u);
        if (!m_glow_brush || m_glow_serial != m_target_serial || m_glow_key != key)
        {
            m_glow_brush.Reset();
            const float a = (m_light ? GLOW_ALPHA_LIGHT : GLOW_ALPHA_DARK) / 255.f;
            const D2D1_COLOR_F c = ToColor(color);
            auto stop = [&](float position, float share) { return D2D1::GradientStop(position, D2D1::ColorF(c.r, c.g, c.b, a * share)); };
            const D2D1_GRADIENT_STOP stops[]{ stop(0.f, 1.f), stop(0.18f, 0.86f), stop(0.38f, 0.56f), stop(0.58f, 0.27f), stop(0.78f, 0.08f), stop(1.f, 0.f) };
            ComPtr<ID2D1GradientStopCollection> collection{};
            if (FAILED(rt->CreateGradientStopCollection(stops, static_cast<UINT32>(_countof(stops)), &collection))
                || FAILED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0.f, 0.f), radius, radius),
                    collection.Get(), &m_glow_brush)))
                return;
            m_glow_serial = m_target_serial;
            m_glow_key = key;
        }
        m_glow_brush->SetCenter(D2D1::Point2F(cx, cy));
        m_glow_brush->SetRadiusX(radius);
        m_glow_brush->SetRadiusY(radius);
        rt->FillRectangle(D2D1::RectF(0.f, 0.f, (std::min)(m_width, cx + radius), cy + radius), m_glow_brush.Get());
    }

    // A small thermometer (about 7 x 14 DIP) centred on (cx, cy): an outlined stem, a filled bulb and the column
    void DrawVectorThermometer(ID2D1RenderTarget* rt, float cx, float cy, COLORREF color)
    {
        if (rt == nullptr)
            return;
        ID2D1SolidColorBrush* brush = Brush(color);
        const D2D1_ROUNDED_RECT stem = D2D1::RoundedRect(D2D1::RectF(cx - 1.9f, cy - 6.6f, cx + 1.9f, cy + 2.4f), 1.9f, 1.9f);
        rt->DrawRoundedRectangle(stem, brush, 1.1f);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 3.7f), 3.1f, 3.1f), brush);
        rt->DrawLine(D2D1::Point2F(cx, cy + 2.f), D2D1::Point2F(cx, cy - 2.6f), brush, 1.5f, m_round_stroke.Get());
    }

    /////////////////////////////////////////////////////////////////////////
    // App icons (process lists)

    static constexpr float APP_ICON = 16.f;         // DIP
    static constexpr float APP_ICON_GAP = 8.f;      // between the icon and the name
    // TOP APPS rows (AppsBlock): line 1 (icon, name, total) and line 2 (▼ / ▲) centred at these offsets, then the bar
    static constexpr float APP_ROW = 44.f;
    static constexpr float APP_LINE1 = 12.f;
    static constexpr float APP_LINE2 = 28.f;
    static constexpr float APP_BAR_TOP = 37.f;
    static constexpr float APP_BAR = 3.f;

    UINT AppIconPixels() const { return static_cast<UINT>((std::max)(16L, std::lround(APP_ICON * m_scale))); }

    // An exe's icon (its first icon group) at `px`, else Windows' stock application icon, as premultiplied pixels.
    // "*stock:<SHSTOCKICONID>": that stock icon (TOP APPS: the kernel, the summed small apps).
    static void ExtractAppIcon(const std::wstring& path, UINT px, AppIcon& out)
    {
        HICON icon = nullptr, small_icon = nullptr;
        SHSTOCKICONID stock_id = SIID_APPLICATION;
        const bool stock_path = path.rfind(L"*stock:", 0) == 0;
        if (stock_path)
            stock_id = static_cast<SHSTOCKICONID>(_wtoi(path.c_str() + 7));
        else if (!path.empty() && ::SHDefExtractIconW(path.c_str(), 0, 0, &icon, &small_icon, MAKELONG(px, px)) != S_OK)
            icon = nullptr;
        if (small_icon != nullptr)
            ::DestroyIcon(small_icon);
        small_icon = nullptr;
        if (icon == nullptr)
        {
            SHSTOCKICONINFO stock{ sizeof(stock) };
            if (SUCCEEDED(::SHGetStockIconInfo(stock_id, SHGSI_ICONLOCATION, &stock))
                && ::SHDefExtractIconW(stock.szPath, stock.iIcon, 0, &icon, &small_icon, MAKELONG(px, px)) != S_OK)
                icon = nullptr;
            if (small_icon != nullptr)
                ::DestroyIcon(small_icon);
        }
        if (icon == nullptr)
        {
            //(a shared system icon: copied, so it can be destroyed like the others)
            const HICON shared = static_cast<HICON>(::LoadImageW(nullptr, MAKEINTRESOURCEW(32512), IMAGE_ICON, static_cast<int>(px), static_cast<int>(px), LR_SHARED));
            icon = shared != nullptr ? ::CopyIcon(shared) : nullptr;
        }
        if (icon == nullptr)
            return;
        IWICImagingFactory* wic = CWICFactory::GetWIC();
        ComPtr<IWICBitmap> bitmap{};
        ComPtr<IWICFormatConverter> converter{};
        UINT w = 0, h = 0;
        if (wic != nullptr && SUCCEEDED(wic->CreateBitmapFromHICON(icon, &bitmap)) && SUCCEEDED(wic->CreateFormatConverter(&converter))
            && SUCCEEDED(converter->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.f, WICBitmapPaletteTypeCustom))
            && SUCCEEDED(converter->GetSize(&w, &h)) && w > 0 && h > 0 && w <= 256 && h <= 256)
        {
            out.pixels.resize(static_cast<size_t>(w) * h * 4);
            if (SUCCEEDED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(out.pixels.size()), out.pixels.data())))
            {
                out.width = w;
                out.height = h;
            }
            else
                out.pixels.clear();
        }
        ::DestroyIcon(icon);
    }

    // After a model build: every process list's icons are in the cache (extracted once per exe and size). Not on the
    // paint path; an open list only extracts the icons of processes that newly appear in it.
    void PrepareIcons()
    {
        m_icon_pass++;
        auto prepare = [this](const std::wstring& path)
        {
            //(another DPI: the icon is extracted again at its new pixel size)
            AppIcon& icon = m_icons[path];
            if (icon.px != AppIconPixels())
            {
                icon = AppIcon{};
                icon.px = AppIconPixels();
                ExtractAppIcon(path, icon.px, icon);
            }
            icon.last_use = m_icon_pass;
        };
        for (const std::vector<Block>* blocks : { &m_model.top, &m_model.left, &m_model.right, &m_model.bottom })
        {
            for (const Block& block : *blocks)
            {
                if (block.kind == BlockKind::Apps)
                {
                    for (const AppRow& app : block.apps)
                        prepare(app.icon_path);
                }
                if (block.kind != BlockKind::Table || !block.icons)
                    continue;
                for (const TableRow& row : block.table)
                {
                    if (!row.placeholder)
                        prepare(row.icon_path);
                }
            }
        }
        if (m_icons.size() > ICON_CACHE_LIMIT)
        {
            for (auto it = m_icons.begin(); it != m_icons.end();)
                it = (it->second.last_use != m_icon_pass) ? m_icons.erase(it) : std::next(it);
        }
    }

    void ReleaseIconBitmaps()
    {
        for (auto& item : m_icons)
            item.second.bitmap.Reset();
    }

    // The icon of `path` (16 DIP) with its top-left at (x, y), on whole device pixels so it stays crisp
    void DrawAppIcon(ID2D1RenderTarget* rt, const std::wstring& path, float x, float y)
    {
        if (rt == nullptr)
            return;
        const auto it = m_icons.find(path);
        if (it == m_icons.end() || it->second.pixels.empty())
            return;
        AppIcon& icon = it->second;
        if (!icon.bitmap || icon.serial != m_target_serial)
        {
            icon.bitmap.Reset();
            const auto properties = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.f * m_scale, 96.f * m_scale);
            if (FAILED(rt->CreateBitmap(D2D1::SizeU(icon.width, icon.height), icon.pixels.data(), icon.width * 4, properties, &icon.bitmap)))
                return;
            icon.serial = m_target_serial;
        }
        D2D1_MATRIX_3X2_F transform{};
        rt->GetTransform(&transform);
        const float left = std::round((x + transform._31) * m_scale) / m_scale - transform._31;
        const float top = std::round((y + transform._32) * m_scale) / m_scale - transform._32;
        const float w = static_cast<float>(icon.width) / m_scale, h = static_cast<float>(icon.height) / m_scale;
        //An icon of another size than asked (some exes have no such size) is scaled into the 16 DIP square
        const float fit = (std::min)(1.f, APP_ICON / (std::max)(w, h));
        rt->DrawBitmap(icon.bitmap.Get(), D2D1::RectF(left, top, left + w * fit, top + h * fit), 1.f,
            fit < 1.f ? D2D1_BITMAP_INTERPOLATION_MODE_LINEAR : D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    }

    void DrawVectorChevron(ID2D1RenderTarget* rt, float cx, float cy, COLORREF color, bool down)
    {
        if (rt == nullptr)
            return;
        ID2D1SolidColorBrush* brush = Brush(color);
        if (down)
        {
            rt->DrawLine(D2D1::Point2F(cx - 3.6f, cy - 1.8f), D2D1::Point2F(cx, cy + 2.0f), brush, 1.4f);
            rt->DrawLine(D2D1::Point2F(cx, cy + 2.0f), D2D1::Point2F(cx + 3.6f, cy - 1.8f), brush, 1.4f);
        }
        else
        {
            rt->DrawLine(D2D1::Point2F(cx - 1.8f, cy - 3.6f), D2D1::Point2F(cx + 2.0f, cy), brush, 1.4f);
            rt->DrawLine(D2D1::Point2F(cx + 2.0f, cy), D2D1::Point2F(cx - 1.8f, cy + 3.6f), brush, 1.4f);
        }
    }

    // A value that wraps keeps each number with its unit ("11.6 GB", "4.62 GHz") and a date together ("5 Nov 2025"): only
    // those spaces become no-break spaces, so lines break at the other spaces and at the " · " separators (a number
    // followed by an ordinary word, "Stepping 0", breaks normally). An IPv6 address gets a break opportunity after each
    // ':' (U+200B) so it wraps at a group, never inside one, and "Hyper-V" never breaks at its hyphen (U+2011).
    static bool IsMonth(const std::wstring& word)
    {
        static const wchar_t* const MONTHS[]{ L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec" };
        for (const wchar_t* month : MONTHS)
        {
            if (word == month)
                return true;
        }
        return false;
    }
    static bool IsUnitWord(const std::wstring& word)
    {
        static const wchar_t* const UNITS[]{ L"B", L"KB", L"MB", L"GB", L"TB", L"PB", L"KiB", L"MiB", L"GiB", L"TiB", L"bytes",
            L"B/s", L"KB/s", L"MB/s", L"GB/s", L"b/s", L"Kb/s", L"Mb/s", L"Gb/s", L"bps", L"Kbps", L"Mbps", L"Gbps",
            L"Hz", L"kHz", L"MHz", L"GHz", L"MT/s", L"W", L"mW", L"V", L"mV", L"A", L"\u00B0C", L"\u00B0F", L"%",
            L"RPM", L"rpm", L"dBm", L"ms", L"s", L"min", L"h", L"d", L"nm", L"\u00D7" };
        for (const wchar_t* unit : UNITS)
        {
            if (word == unit)
                return true;
        }
        return IsMonth(word);
    }
    static std::wstring KeepUnits(std::wstring text)
    {
        for (size_t i = 1; i + 1 < text.size(); i++)
        {
            if (text[i] != L' ')
                continue;
            // the words before and after the space
            size_t end = text.find_first_of(L" ,;)", i + 1);
            if (end == std::wstring::npos)
                end = text.size();
            const std::wstring next = text.substr(i + 1, end - i - 1);
            size_t start = text.find_last_of(L" (", i - 1);
            start = (start == std::wstring::npos) ? 0 : start + 1;
            const std::wstring prev = text.substr(start, i - start);
            const bool digit_before = std::iswdigit(text[i - 1]) != 0;
            const bool digit_after = std::iswdigit(text[i + 1]) != 0;
            //(a direction mark keeps its number: "\u25bc 1 Gbps"; the arrows of older language files too)
            const bool mark = prev == L"\u25b2" || prev == L"\u25bc" || prev == L"\u2191" || prev == L"\u2193";
            if ((digit_before && IsUnitWord(next)) || (digit_after && (IsMonth(prev) || mark)))
                text[i] = L'\u00A0';
        }
        for (size_t pos = text.find(L"Hyper-V"); pos != std::wstring::npos; pos = text.find(L"Hyper-V", pos + 7))
            text[pos + 5] = L'\u2011';
        if (std::count(text.begin(), text.end(), L':') >= 2 && text.find(L": ") == std::wstring::npos)
        {
            std::wstring out;
            out.reserve(text.size() + 8);
            for (size_t i = 0; i < text.size(); i++)
            {
                out += text[i];
                if (text[i] == L':' && i + 1 < text.size() && text[i + 1] != L':')
                    out += L'\u200B';
            }
            text.swap(out);
        }
        return text;
    }

    // Where the unit of a value starts ("1,040 RPM" -> the space before "RPM"), or UINT32_MAX: "12%", "--", "6 cores"...
    // only a last word without digits after a number counts
    static UINT32 UnitStart(const std::wstring& value)
    {
        const size_t space = value.rfind(L' ');
        if (space == std::wstring::npos || space == 0 || space + 1 >= value.size())
            return UINT32_MAX;
        if (!std::iswdigit(value[space - 1]) || value.find_first_of(L"0123456789", space) != std::wstring::npos)
            return UINT32_MAX;
        return static_cast<UINT32>(space);
    }

    /////////////////////////////////////////////////////////////////////////
    // Direct2D

    bool EnsureFactory()
    {
        if (m_factory)
            return true;
        ID2D1Factory* factory = CD2D1Support::GetFactory();
        if (factory == nullptr)
            return false;
        m_factory = factory;
        const auto stroke_properties = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
        m_factory->CreateStrokeStyle(stroke_properties, nullptr, 0, &m_round_stroke);
        return true;
    }

    bool EnsureTarget()
    {
        if (m_rt)
            return true;
        if (!EnsureFactory())
            return false;
        CRect client;
        ::GetClientRect(Hwnd(), client);
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, m_backdrop ? D2D1_ALPHA_MODE_PREMULTIPLIED : D2D1_ALPHA_MODE_IGNORE),
            static_cast<float>(m_dpi), static_cast<float>(m_dpi));
        const auto hwnd_properties = D2D1::HwndRenderTargetProperties(Hwnd(),
            D2D1::SizeU(static_cast<UINT32>((std::max)(1, client.Width())), static_cast<UINT32>((std::max)(1, client.Height()))));
        if (FAILED(m_factory->CreateHwndRenderTarget(properties, hwnd_properties, &m_rt)))
            return false;
        //ClearType needs an opaque target: grayscale on the transparent (backdrop) one
        m_rt->SetTextAntialiasMode(m_backdrop ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
        if (!CreateBrushes(m_rt.Get()))
        {
            m_rt.Reset();
            return false;
        }
        return true;
    }

    // The brushes every paint uses (created once per render target, recoloured as it draws)
    bool CreateBrushes(ID2D1RenderTarget* rt)
    {
        ReleaseBrushes();
        bool ok = SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), &m_brush));
        for (auto& fx : m_fx)
            ok = ok && SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), &fx));
        if (!ok)
            ReleaseBrushes();
        m_target_serial++;
        return ok;
    }

    void ReleaseBrushes()
    {
        m_brush.Reset();
        for (auto& fx : m_fx)
            fx.Reset();
        m_glow_brush.Reset();
        for (auto& fade : m_fade_brush)
            fade.Reset();
    }

    void DiscardTarget()
    {
        ReleaseBrushes();
        ReleaseIconBitmaps();
        m_rt.Reset();
    }

    ID2D1SolidColorBrush* Brush(COLORREF color, BYTE alpha = 255)
    {
        if (m_dim < 1.f)
            alpha = static_cast<BYTE>(static_cast<float>(alpha) * m_dim);
        m_brush->SetColor(ToColor(color, alpha));
        return m_brush.Get();
    }

    void Paint()
    {
        if (!EnsureTarget())
            return;
        m_paint_serial++;
        m_rt->BeginDraw();
        m_rt->SetTransform(D2D1::Matrix3x2F::Identity());
        //The acrylic alone let the desktop show through too much: a strong tint of the flyout colour over it keeps
        //the frosted edge but reads like a solid surface
        m_rt->Clear(m_backdrop ? ToColor(m_pal.background, m_light ? BACKDROP_TINT_LIGHT : BACKDROP_TINT_DARK) : ToColor(m_pal.background));
        if (!m_backdrop && !m_rounded)
        {
            //No DWM border (Windows 10): a 1 px line of our own
            const D2D1_SIZE_F size = m_rt->GetSize();
            const float half = 0.5f / m_scale;
            m_rt->DrawRectangle(D2D1::RectF(half, half, size.width - half, size.height - half), Brush(m_pal.overlay, 26), 1.f / m_scale);
        }
        Walk(m_rt.Get());
        const HRESULT hr = m_rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET)
        {
            DiscardTarget();
            ::InvalidateRect(Hwnd(), nullptr, FALSE);
        }
    }

    // Render test (CDetailFlyout::RenderForTest): lay the content out at m_dpi and draw it with the same Walk() into a
    // new WIC bitmap (premultiplied BGRA, the window's size). The system backdrop is replaced by the solid fallback
    // colour; the Windows 11 rounded corners (8 px) and the 1 px border DWM draws around the window are drawn here.
    // Text is grayscale antialiased, as on the transparent backdrop target.
    bool RenderForTest(IWICImagingFactory* wic, IWICBitmap** bitmap, FlyoutTestOptions* options)
    {
        if (wic == nullptr || bitmap == nullptr || !EnsureTextFormats() || !EnsureFactory())
            return false;
        m_pal = GetPalette(m_light);
        m_backdrop = false;
        m_rounded = true;
        FlyoutTestOptions defaults;
        FlyoutTestOptions& o = options != nullptr ? *options : defaults;
        SizeForWorkArea(o.work_width, o.work_height);
        const int tabs = TabCount(m_device);
        s_tabs[DeviceIndex(m_device)] = tabs > 0 ? (std::max)(0, (std::min)(tabs - 1, o.tab)) : 0;
        s_chart_range = o.chart_range;
        m_pinned = o.pinned;
        m_test_seg_ms = o.seg_anim_ms;
        m_test_seg_from = o.seg_anim_from;
        m_test_render = true;
        m_test_laptop_mode = o.laptop_mode;
        BuildModel();
        Measure();
        if (o.scroll > 0.f)
        {
            m_scroll = (std::max)(0.f, m_body_height - m_view_height) * (std::min)(1.f, o.scroll);
            Measure();
        }
        //Interaction states: the n-th copyable item
        auto nth_copy = [&](int n) -> const Hot*
        {
            int count = 0;
            for (const Hot& hot : m_hots)
            {
                if (hot.kind == HotKind::Copy && hot.body && count++ == n)
                    return &hot;
            }
            return nullptr;
        };
        const Hot* target = nullptr;
        if (o.hover >= 0 && (target = nth_copy(o.hover)) != nullptr)
            m_hover_id = target->id;
        if (o.focus >= 0)
        {
            const Hot* focus = nth_copy(o.focus);
            if (focus != nullptr)
            {
                m_focus_id = focus->id;
                m_focus_visible = true;
                if (target == nullptr)
                    target = focus;
            }
        }
        if (o.chart_hover >= 0)
        {
            int count = 0;
            for (const Hot& hot : m_hots)
            {
                if (hot.kind == HotKind::Bar && hot.id.rfind(L"bar", 0) == 0 && count++ == o.chart_hover)
                {
                    m_hover_id = hot.id;
                    break;
                }
            }
        }
        if (o.hover_hot != nullptr && FindHot(o.hover_hot) != nullptr)
        {
            m_hover_id = o.hover_hot;
            if (o.focus_hover_hot)
            {
                m_focus_id = o.hover_hot;
                m_focus_visible = true;
            }
        }
        if (target != nullptr)
        {
            const Hot copy = *target;
            if (o.copied)
                m_copied_id = copy.id;
            if (o.menu)
            {
                const D2D1_RECT_F rect = WindowRect(copy);
                OpenMenu(D2D1::Point2F(rect.right - 40.f, (rect.top + rect.bottom) / 2.f), &copy);
            }
        }
        m_total_height = Walk(nullptr);
        o.content_height = m_body_height;
        o.view_height = m_view_height;

        const UINT width = static_cast<UINT>(std::lround(m_width * m_scale));
        const UINT height = static_cast<UINT>((std::max)(1.f, std::ceil(m_total_height * m_scale)));
        ComPtr<IWICBitmap> target_bitmap{};
        if (FAILED(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &target_bitmap)))
            return false;
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), static_cast<float>(m_dpi), static_cast<float>(m_dpi));
        ComPtr<ID2D1RenderTarget> rt{};
        if (FAILED(m_factory->CreateWicBitmapRenderTarget(target_bitmap.Get(), properties, &rt)))
            return false;
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ComPtr<ID2D1Layer> layer{};
        ComPtr<ID2D1RoundedRectangleGeometry> shape{};
        const D2D1_SIZE_F size = rt->GetSize();
        const float radius = 8.f;
        if (!CreateBrushes(rt.Get()) || FAILED(rt->CreateLayer(&layer))
            || FAILED(m_factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(D2D1::RectF(0.f, 0.f, size.width, size.height), radius, radius), &shape)))
        {
            ReleaseBrushes();
            return false;
        }
        rt->BeginDraw();
        rt->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
        rt->FillGeometry(shape.Get(), Brush(m_pal.background));
        rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape.Get()), layer.Get());
        Walk(rt.Get());
        rt->PopLayer();
        const float half = 0.5f / m_scale;
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(half, half, size.width - half, size.height - half), radius - half, radius - half),
            Brush(m_pal.border), 1.f / m_scale);
        const HRESULT hr = rt->EndDraw();
        ReleaseBrushes();
        ReleaseIconBitmaps();
        if (FAILED(hr))
            return false;
        *bitmap = target_bitmap.Detach();
        return true;
    }

    ComPtr<ID2D1PathGeometry> ArcGeometry(float cx, float cy, float radius, int percent)
    {
        ComPtr<ID2D1PathGeometry> geometry{};
        ComPtr<ID2D1GeometrySink> sink{};
        if (!m_factory || FAILED(m_factory->CreatePathGeometry(&geometry)) || FAILED(geometry->Open(&sink)))
            return {};
        const float angle = static_cast<float>(percent) / 100.f * 6.28318530718f;
        sink->BeginFigure(D2D1::Point2F(cx, cy - radius), D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx + radius * std::sin(angle), cy - radius * std::cos(angle)), D2D1::SizeF(radius, radius), 0.f,
            D2D1_SWEEP_DIRECTION_CLOCKWISE, percent > 50 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if (FAILED(sink->Close()))
            return {};
        return geometry;
    }

    // A track and an arc of `percent`, clockwise from 12 o'clock (the taskbar ring)
    void DrawRing(ID2D1RenderTarget* rt, float cx, float cy, float radius, COLORREF color, int percent)
    {
        const D2D1_ELLIPSE circle = D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius);
        rt->DrawEllipse(circle, Brush(color, 64), HEADER_RING_STROKE);
        if (percent >= 100)
            rt->DrawEllipse(circle, Brush(color), HEADER_RING_STROKE);
        else if (percent > 0)
        {
            ComPtr<ID2D1PathGeometry> arc = ArcGeometry(cx, cy, radius, percent);
            if (arc)
                rt->DrawGeometry(arc.Get(), Brush(color), HEADER_RING_STROKE, m_round_stroke.Get());
        }
    }

    // The taskbar speed ring's direction mark (TaskBarModernLayout.cpp, NET_ARROW_*): an open, round-capped arrow, its
    // stem from -4 to +4 logical px and a 2.2 px chevron head, stroked 1.4 px; here scaled by `scale` around (cx, cy)
    void DrawArrow(ID2D1RenderTarget* rt, float cx, float cy, float scale, bool up, COLORREF color)
    {
        constexpr float L = 4.f, H = 2.2f, STROKE = 1.4f;
        ComPtr<ID2D1PathGeometry> geometry{};
        ComPtr<ID2D1GeometrySink> sink{};
        if (!m_factory || FAILED(m_factory->CreatePathGeometry(&geometry)) || FAILED(geometry->Open(&sink)))
            return;
        const float tip = up ? -L : L, tail = up ? L : -L, head = up ? -L + H : L - H;
        sink->BeginFigure(D2D1::Point2F(0.f, tail), D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine(D2D1::Point2F(0.f, tip));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->BeginFigure(D2D1::Point2F(-H, head), D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine(D2D1::Point2F(0.f, tip));
        sink->AddLine(D2D1::Point2F(H, head));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if (FAILED(sink->Close()))
            return;
        D2D1_MATRIX_3X2_F base{};
        rt->GetTransform(&base);
        rt->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(cx, cy) * base);
        rt->DrawGeometry(geometry.Get(), Brush(color), STROKE, m_round_stroke.Get());
        rt->SetTransform(base);
    }

    // The fan glyph (15 x 15 box), built once per factory
    ComPtr<ID2D1PathGeometry> m_fan_glyph;
    ID2D1Factory* m_fan_glyph_factory{};
    ID2D1PathGeometry* GetFanGlyph()
    {
        if (!m_factory)
            return nullptr;
        if (m_fan_glyph && m_fan_glyph_factory == m_factory.Get())
            return m_fan_glyph.Get();
        m_fan_glyph.Reset();
        m_fan_glyph_factory = m_factory.Get();
        ComPtr<ID2D1GeometrySink> sink{};
        if (FAILED(m_factory->CreatePathGeometry(&m_fan_glyph)) || FAILED(m_fan_glyph->Open(&sink)))
        {
            m_fan_glyph.Reset();
            return nullptr;
        }
        auto polar = [](float r, float degrees)
        {
            const float a = degrees * 3.14159265f / 180.f;
            return D2D1::Point2F(7.5f + r * std::sin(a), 7.5f - r * std::cos(a));
        };
        const float hub = 1.4f;
        sink->BeginFigure(D2D1::Point2F(7.5f, 7.5f - hub), D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(7.5f, 7.5f + hub), D2D1::SizeF(hub, hub), 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(7.5f, 7.5f - hub), D2D1::SizeF(hub, hub), 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        for (float a : { 0.f, 90.f, 180.f, 270.f })
        {
            sink->BeginFigure(polar(2.3f, a - 8.f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddBezier(D2D1::BezierSegment(polar(4.6f, a - 18.f), polar(6.6f, a + 4.f), polar(6.3f, a + 30.f)));
            sink->AddBezier(D2D1::BezierSegment(polar(5.4f, a + 52.f), polar(3.4f, a + 52.f), polar(2.3f, a + 38.f)));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        }
        if (FAILED(sink->Close()))
            m_fan_glyph.Reset();
        return m_fan_glyph.Get();
    }

    // v1.3 header status: Idle / Normal / Busy from the device's load (Hot for a warm board), Live for the network
    std::wstring HeaderStatus(COLORREF& dot)
    {
        const Model& m = m_model;
        const COLORREF ok = m_light ? RGB(0x05, 0x96, 0x69) : RGB(0x34, 0xD3, 0x99);
        const COLORREF warn = m_light ? RGB(0xD9, 0x77, 0x06) : RGB(0xFB, 0xBF, 0x24);
        dot = ok;
        switch (m.device)
        {
        case DetailDevice::CPU: case DetailDevice::GPU: case DetailDevice::RAM:
            if (m.ring_percent >= 85)
            {
                dot = warn;
                return Tx(L"IDS_FLY_STATUS_BUSY", L"Busy");
            }
            return m.ring_percent < 10 ? Tx(L"IDS_FLY_STATUS_IDLE", L"Idle") : Tx(L"IDS_FLY_STATUS_NORMAL", L"Normal");
        case DetailDevice::BOARD: case DetailDevice::DISK:
            if (m.ring_percent >= 85)
            {
                dot = warn;
                return Tx(L"IDS_FLY_STATUS_HOT", L"Hot");
            }
            return Tx(L"IDS_FLY_STATUS_NORMAL", L"Normal");
        case DetailDevice::FAN: case DetailDevice::SENSOR:
            return L"";
        default:
            return Tx(L"IDS_FLY_STATUS_LIVE", L"Live");
        }
    }

    // v1.3 header: a soft tile in the device colour with its line icon (fans and sensors keep their ring)
    void DrawHeaderIcon(ID2D1RenderTarget* rt, float cx, float cy)
    {
        const Model& m = m_model;
        if (m.device == DetailDevice::FAN || m.device == DetailDevice::SENSOR)
        {
            DrawHeaderRing(rt, cx, cy);
            return;
        }
        const COLORREF color = m.identity_color != 0 ? m.identity_color : m_pal.link;
        const float size = 40.f, half = size / 2.f;
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - half, cy - half, cx + half, cy + half), CARD_RADIUS, CARD_RADIUS), Brush(color, m_light ? 30 : 40));
        //The Figma icons (24 px grid), drawn at 20 px
        const float k = 20.f / 24.f, ox = cx - 10.f, oy = cy - 10.f, sw = 1.8f;
        ID2D1SolidColorBrush* b = Brush(color);
        auto P = [&](float x, float y) { return D2D1::Point2F(ox + x * k, oy + y * k); };
        auto line = [&](float x1, float y1, float x2, float y2) { rt->DrawLine(P(x1, y1), P(x2, y2), b, sw, m_round_stroke.Get()); };
        auto rrect = [&](float x, float y, float w, float h, float r) { rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(ox + x * k, oy + y * k, ox + (x + w) * k, oy + (y + h) * k), r * k, r * k), b, sw); };
        switch (m.device)
        {
        case DetailDevice::CPU:
            rrect(6, 6, 12, 12, 2);
            for (float v : { 9.f, 15.f })
            {
                line(v, 2, v, 6); line(v, 18, v, 22); line(2, v, 6, v); line(18, v, 22, v);
            }
            break;
        case DetailDevice::GPU:
            rrect(2, 6, 20, 12, 2);
            rt->DrawEllipse(D2D1::Ellipse(P(9, 12), 3.f * k, 3.f * k), b, sw);
            line(15, 10, 19, 10); line(15, 14, 19, 14);
            break;
        case DetailDevice::RAM:
            rrect(2, 7, 20, 10, 1.5f);
            for (float v : { 6.f, 10.f, 14.f, 18.f })
            {
                line(v, 17, v, 20); line(v, 10, v, 14);
            }
            break;
        case DetailDevice::BOARD:
            rrect(3, 3, 18, 18, 2);
            rrect(7, 7, 6, 6, 1);
            line(16, 7, 17, 7); line(16, 11, 17, 11); line(7, 17, 17, 17);
            break;
        case DetailDevice::DISK:
            //A drive: a rounded box with a divider and an activity light
            rrect(3, 5, 18, 14, 2);
            line(3, 13, 21, 13);
            rt->FillEllipse(D2D1::Ellipse(P(17, 16), 1.2f, 1.2f), b);
            line(6, 16, 11, 16);
            break;
        default:
            line(7, 20, 7, 5); line(3, 9, 7, 5); line(7, 5, 11, 9);
            line(17, 4, 17, 19); line(13, 15, 17, 19); line(17, 19, 21, 15);
            break;
        }
    }

    void DrawHeaderRing(ID2D1RenderTarget* rt, float cx, float cy)
    {
        const float radius = (HEADER_RING - HEADER_RING_STROKE) / 2.f;
        const Model& m = m_model;
        if (m.ring_kind == HeaderRing::Net)
        {
            //Two concentric arcs (upload outside, download inside) and, like the taskbar ring, the stroked arrows
            //side by side in the middle (upload left, download right), at this ring's size
            for (int i = 0; i < 2; i++)
                DrawRing(rt, cx, cy, radius - static_cast<float>(i) * (HEADER_RING_STROKE + NET_ARC_GAP), m.net_color[i], m.net_percent[i]);
            const float scale = HEADER_RING / 29.f, spacing = 2.6f * scale;
            DrawArrow(rt, cx - spacing, cy, scale, true, m.net_color[0]);
            DrawArrow(rt, cx + spacing, cy, scale, false, m.net_color[1]);
            return;
        }
        DrawRing(rt, cx, cy, radius, m.ring_color, m.ring_percent);
        if (m.ring_kind == HeaderRing::Temperature)
        {
            //A thermometer, like the taskbar's mainboard ring
            const D2D1_ROUNDED_RECT stem = D2D1::RoundedRect(D2D1::RectF(cx - 2.75f, cy - 9.5f, cx + 2.75f, cy + 3.f), 2.75f, 2.75f);
            rt->DrawRoundedRectangle(stem, Brush(m.ring_color), 1.4f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 5.5f), 4.f, 4.f), Brush(m.ring_color));
            rt->FillRectangle(D2D1::RectF(cx - 1.f, cy - 5.f, cx + 1.f, cy + 4.f), Brush(m.ring_color));
        }
        else if (m.ring_kind == HeaderRing::Fan)
        {
            //The fan glyph of the taskbar's FAN ring: a hub and four curved blades
            ID2D1PathGeometry* glyph = GetFanGlyph();
            if (glyph != nullptr)
            {
                const float size = 24.f, scale = size / 15.f;
                D2D1_MATRIX_3X2_F base{};
                rt->GetTransform(&base);
                rt->SetTransform(D2D1::Matrix3x2F::Translation(-7.5f, -7.5f) * D2D1::Matrix3x2F::Scale(scale, scale)
                    * D2D1::Matrix3x2F::Translation(cx, cy) * base);
                rt->DrawGeometry(glyph, Brush(m.ring_color), 1.3f, m_round_stroke.Get());
                rt->SetTransform(base);
            }
        }
        else if (!m.ring_text.empty())
        {
            Text(rt, TS_RING, m.ring_text, cx - radius, cy - TEXT_STYLES[TS_RING].box / 2.f, 2.f * radius,
                m.ring_text_color != 0 ? m.ring_text_color : m_pal.primary, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    // 60 s area chart: gradient fill from the series colour at 45 % to 0, a 1.6 px line; gaps break the line
    void DrawSeries(ID2D1RenderTarget* rt, const D2D1_RECT_F& rect)
    {
        const Model& m = m_model;
        if (!m_factory || m.graph_max <= 0.f)
            return;
        const float width = rect.right - rect.left;
        const float plot_height = (rect.bottom - rect.top) - GRAPH_LINE;
        const int capacity = (std::max)(2, m.capacity);
        const float step = width / static_cast<float>(capacity - 1);
        for (const Series& series : m.series)
        {
            const size_t count = (std::min)(series.values.size(), static_cast<size_t>(capacity));
            if (count == 0)
                continue;
            const size_t first = series.values.size() - count;
            const int first_slot = capacity - static_cast<int>(count);
            auto point_of = [&](size_t i)
            {
                const float value = (std::min)(1.f, series.values[first + i] / m.graph_max);
                return D2D1::Point2F(rect.left + static_cast<float>(first_slot + static_cast<int>(i)) * step, rect.bottom - value * plot_height);
            };
            ComPtr<ID2D1PathGeometry> fill{}, line{};
            ComPtr<ID2D1GeometrySink> fill_sink{}, line_sink{};
            if (FAILED(m_factory->CreatePathGeometry(&fill)) || FAILED(fill->Open(&fill_sink))
                || FAILED(m_factory->CreatePathGeometry(&line)) || FAILED(line->Open(&line_sink)))
                continue;
            size_t i = 0;
            while (i < count)
            {
                if (DetailHistory::IsGap(series.values[first + i]))
                {
                    i++;
                    continue;
                }
                size_t end = i;
                while (end < count && !DetailHistory::IsGap(series.values[first + end]))
                    end++;
                const D2D1_POINT_2F start = point_of(i);
                if (end - i == 1)
                {
                    //A single sample: a short flat segment so it shows
                    fill_sink->BeginFigure(D2D1::Point2F(start.x - 1.f, rect.bottom), D2D1_FIGURE_BEGIN_FILLED);
                    fill_sink->AddLine(D2D1::Point2F(start.x - 1.f, start.y));
                    fill_sink->AddLine(D2D1::Point2F(start.x + 1.f, start.y));
                    fill_sink->AddLine(D2D1::Point2F(start.x + 1.f, rect.bottom));
                    fill_sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    line_sink->BeginFigure(D2D1::Point2F(start.x - 1.f, start.y), D2D1_FIGURE_BEGIN_HOLLOW);
                    line_sink->AddLine(D2D1::Point2F(start.x + 1.f, start.y));
                    line_sink->EndFigure(D2D1_FIGURE_END_OPEN);
                }
                else
                {
                    fill_sink->BeginFigure(D2D1::Point2F(start.x, rect.bottom), D2D1_FIGURE_BEGIN_FILLED);
                    line_sink->BeginFigure(start, D2D1_FIGURE_BEGIN_HOLLOW);
                    fill_sink->AddLine(start);
                    for (size_t k = i + 1; k < end; k++)
                    {
                        const D2D1_POINT_2F point = point_of(k);
                        fill_sink->AddLine(point);
                        line_sink->AddLine(point);
                    }
                    fill_sink->AddLine(D2D1::Point2F(point_of(end - 1).x, rect.bottom));
                    fill_sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    line_sink->EndFigure(D2D1_FIGURE_END_OPEN);
                }
                i = end;
            }
            if (FAILED(fill_sink->Close()) || FAILED(line_sink->Close()))
                continue;
            const D2D1_GRADIENT_STOP stops[2]{ { 0.f, ToColor(series.color, 115) }, { 1.f, ToColor(series.color, 0) } };
            ComPtr<ID2D1GradientStopCollection> stop_collection{};
            ComPtr<ID2D1LinearGradientBrush> gradient{};
            if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, &stop_collection))
                && SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.f, rect.top), D2D1::Point2F(0.f, rect.bottom)),
                    stop_collection.Get(), &gradient)))
                rt->FillGeometry(fill.Get(), gradient.Get());
            rt->DrawGeometry(line.Get(), Brush(series.color), GRAPH_LINE, m_round_stroke.Get());
            if (!DetailHistory::IsGap(series.values[first + count - 1]))
            {
                const D2D1_POINT_2F end_point = point_of(count - 1);
                rt->FillEllipse(D2D1::Ellipse(end_point, 4.5f, 4.5f), Brush(m_pal.card));
                rt->FillEllipse(D2D1::Ellipse(end_point, 3.f, 3.f), Brush(series.color));
            }
        }
    }

    void DrawBar(ID2D1RenderTarget* rt, float x, float y, float width, float height, float fraction, COLORREF color, bool gradient)
    {
        const float radius = height / 2.f;
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + width, y + height), radius, radius), Brush(m_pal.overlay, m_pal.track_alpha));
        if (fraction <= 0.f)
            return;
        const float fill_width = (std::max)(height, (std::min)(1.f, fraction) * width);
        const D2D1_ROUNDED_RECT fill = D2D1::RoundedRect(D2D1::RectF(x, y, x + fill_width, y + height), radius, radius);
        if (gradient)
        {
            const D2D1_GRADIENT_STOP stops[2]{ { 0.f, ToColor(m_pal.bar_from) }, { 1.f, ToColor(m_pal.bar_to) } };
            ComPtr<ID2D1GradientStopCollection> stop_collection{};
            ComPtr<ID2D1LinearGradientBrush> brush{};
            if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, &stop_collection))
                && SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(x, 0.f), D2D1::Point2F(x + width, 0.f)),
                    stop_collection.Get(), &brush)))
            {
                rt->FillRoundedRectangle(fill, brush.Get());
                return;
            }
        }
        rt->FillRoundedRectangle(fill, Brush(color));
    }

    /////////////////////////////////////////////////////////////////////////
    // Interactive regions

    D2D1_RECT_F WindowRect(const Hot& hot) const
    {
        if (!hot.body)
            return hot.rect;
        const float dy = m_body_top - m_scroll;
        return D2D1::RectF(hot.rect.left, hot.rect.top + dy, hot.rect.right, hot.rect.bottom + dy);
    }

    Hot& AddHot(HotKind kind, const D2D1_RECT_F& rect, bool body, const std::wstring& id)
    {
        Hot hot;
        hot.kind = kind;
        hot.rect = rect;
        hot.body = body;
        hot.id = id;
        m_hots.push_back(std::move(hot));
        return m_hots.back();
    }

    const Hot* FindHot(const std::wstring& id) const
    {
        if (id.empty())
            return nullptr;
        for (const Hot& hot : m_hots)
        {
            if (hot.id == id)
                return &hot;
        }
        return nullptr;
    }

    bool IsHover(const std::wstring& id) const { return !id.empty() && id == m_hover_id && !m_menu_open; }
    bool IsFocus(const std::wstring& id) const { return m_focus_visible && !id.empty() && id == m_focus_id; }

    void FocusRing(ID2D1RenderTarget* rt, const D2D1_RECT_F& rect, float radius)
    {
        if (rt == nullptr)
            return;
        const D2D1_RECT_F ring = D2D1::RectF(rect.left + 1.f, rect.top + 1.f, rect.right - 1.f, rect.bottom - 1.f);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(ring, radius, radius), Brush(m_pal.primary, 235), 2.f);
    }

    // "Copied" (a check mark and the word) in a green chip, right-aligned at `right`, centred on `cy`
    void CopiedChip(ID2D1RenderTarget* rt, float right, float cy)
    {
        if (rt == nullptr)
            return;
        const std::wstring text = Tx(L"IDS_FLY_COPIED", L"Copied");
        const bool has_check = CheckitIconFont::HasGlyph(GLYPH_CHECK);
        const float width = NaturalWidth(TS_CHIP, text) + (has_check ? 34.f : 18.f);
        const D2D1_RECT_F chip = D2D1::RectF(right - width, cy - 10.f, right, cy + 10.f);
        rt->FillRoundedRectangle(D2D1::RoundedRect(chip, 10.f, 10.f), Brush(m_pal.chip));
        if (has_check)
        {
            Glyph(rt, GLYPH_CHECK, chip.left + 15.f, cy, RGB(0xFF, 0xFF, 0xFF));
            PillText(rt, TS_CHIP, text, chip.left + 24.f, cy, width - 28.f, RGB(0xFF, 0xFF, 0xFF));
        }
        else
            PillText(rt, TS_CHIP, text, chip.left, cy, width, RGB(0xFF, 0xFF, 0xFF), DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    /////////////////////////////////////////////////////////////////////////
    // Layout walk: draws (rt) or measures; records the interactive regions. Returns the window height.

    float Walk(ID2D1RenderTarget* rt)
    {
        m_hots.clear();
        const Model& m = m_model;
        const float W = m_width;
        float y = TOP_PAD;
        const bool laptop = IsLaptopMode();

        if (rt != nullptr)
            DrawIdentityGlow(rt, PAD + HEADER_RING / 2.f, y + (laptop ? TAB_BAR_HEIGHT + 22.f : 0.f) + HEADER_RING / 2.f);

        //Laptop mode: all 5 core devices in a top switcher bar so a compact taskbar never hides the others
        if (laptop)
        {
            auto& dd = CDetailData::Instance();
            const CpuDetail cpu = dd.GetCpu();
            const GpuDetail gpu = dd.GetGpu();
            const RamDetail ram = dd.GetRam();
            const BoardDetail board = dd.GetBoard();
            const NetDetail net = dd.GetNet();
            std::vector<std::wstring> dev_labels{
                Tx(L"IDS_FLY_DEV_CPU", L"CPU"),
                Tx(L"IDS_FLY_DEV_GPU", L"GPU"),
                Tx(L"IDS_FLY_DEV_RAM", L"RAM"),
                Tx(L"IDS_FLY_DEV_BOARD", L"MB"),
                Tx(L"IDS_FLY_DEV_NET", L"Net"),
            };
            if (!m_narrow)
            {
                if (cpu.usage)
                    dev_labels[0] += L" " + DetailFormat::Percent(cpu.usage.value);
                if (gpu.usage)
                    dev_labels[1] += L" " + DetailFormat::Percent(gpu.usage.value);
                if (ram.used_percent)
                    dev_labels[2] += L" " + DetailFormat::Percent(ram.used_percent.value);
                if (board.temperature && board.temperature.value > 0.f)
                    dev_labels[3] += L" " + DetailFormat::Fmt(L"%.0f\x00B0", DetailFormat::ToDisplayTemperature(board.temperature.value));
                if (net.down_speed || net.up_speed)
                {
                    if (net.up_speed.value > net.down_speed.value)
                        dev_labels[4] += L" \x25B2 " + DetailFormat::Speed(net.up_speed.value);
                    else
                        dev_labels[4] += L" \x25BC " + DetailFormat::Speed(net.down_speed.value);
                }
            }
            COLORREF dev_colors[5]{};
            int selected_dev = -1;
            for (int i = 0; i < 5; i++)
            {
                dev_colors[i] = DetailFly::DeviceColor(LAPTOP_DEVICES[i], m_light);
                if (LAPTOP_DEVICES[i] == m_device && m_group == -1)
                    selected_dev = i;
            }
            const float room = W - 2.f * PAD - 2.f * TAB_INSET;
            const float w4 = std::floor(room * 0.185f);
            const std::vector<float> dev_widths{ w4, w4, w4, w4, room - 4.f * w4 };
            Segmented(rt, 2, 999, HotKind::Device, L"dev", dev_labels, selected_dev, PAD, y, TAB_BAR_HEIGHT, dev_widths,
                TS_TAB, TS_TAB_ON, 8.f, 6.f, false, dev_colors);
            y += TAB_BAR_HEIGHT + 10.f;
            if (rt != nullptr)
                rt->FillRectangle(D2D1::RectF(PAD, y, W - PAD, y + 1.f), Brush(m_pal.overlay, m_pal.line_alpha));
            y += 12.f;
        }

        //Header: the ring, the title over the hardware name, the gear and pin buttons
        if (rt != nullptr)
            DrawHeaderIcon(rt, PAD + HEADER_RING / 2.f, y + HEADER_RING / 2.f);
        const float text_x = PAD + HEADER_RING + HEADER_TEXT_GAP;
        const float pin_x = W - PAD - ICON_BUTTON + 6.f;
        const float gear_x = pin_x - HEADER_BUTTON_GAP - ICON_BUTTON;
        //v1.3: a status pill ("● Normal") before the buttons
        COLORREF status_dot{};
        const std::wstring status = HeaderStatus(status_dot);
        //Even padding (measured on the ink): 10 | dot 6 | 6 | text | 9 (+ the text's own side bearing)
        const float pill_w = status.empty() || m_narrow ? 0.f : std::ceil(NaturalWidth(TS_CHIP, status)) + 31.f;
        const float text_w = gear_x - 8.f - (pill_w > 0.f ? pill_w + 10.f : 0.f) - text_x;
        if (pill_w > 0.f && rt != nullptr)
        {
            const float ph = 24.f, px = gear_x - 8.f - pill_w, py = y + 2.f + (ICON_BUTTON - ph) / 2.f;
            const D2D1_RECT_F pill = D2D1::RectF(px, py, px + pill_w, py + ph);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pill.left + 0.5f, pill.top + 0.5f, pill.right - 0.5f, pill.bottom - 0.5f), ph / 2.f, ph / 2.f),
                Brush(MixColor(m_pal.card_border, m_pal.primary, 0.12f)), 1.f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px + 13.f, py + ph / 2.f), 3.f, 3.f), Brush(status_dot));
            PillText(rt, TS_CHIP, status, px + 22.f, py + ph / 2.f, pill_w - 30.f, m_pal.primary);
        }
        const TextBox title = Text(rt, TS_TITLE, m.title, text_x, y - 2.f, text_w, m.title_color, DWRITE_TEXT_ALIGNMENT_LEADING, false, 2);
        const float title_h = (std::max)(1, title.lines) * TEXT_STYLES[TS_TITLE].box;
        const TextBox subtitle = Text(rt, TS_SUBTITLE, m.subtitle, text_x, y - 2.f + title_h, text_w, m_pal.subtitle, DWRITE_TEXT_ALIGNMENT_LEADING, false, 2);
        const float header_h = (std::max)(HEADER_RING, title_h - 2.f + subtitle.height);
        if (!m.subtitle.empty())
        {
            //The hardware name: a copy target, its whole text on hover when it was cut
            Hot& hot = AddHot(HotKind::Copy, D2D1::RectF(text_x - 4.f, y - 2.f + title_h, text_x + text_w, y - 2.f + title_h + subtitle.height), false, L"subtitle");
            hot.name = m.title;
            hot.value = m.subtitle;
            hot.copy_value = m.subtitle;
            hot.copy_row = m.title + L": " + m.subtitle;
            if (subtitle.trimmed)
                hot.tip = m.subtitle;
            if (rt != nullptr && IsFocus(hot.id))
                FocusRing(rt, hot.rect, 4.f);
        }
        {
            //The gear: the same button as the pin (size, hover and press fills, focus ring); before it in the tab order
            const D2D1_RECT_F gear = D2D1::RectF(gear_x, y + 2.f, gear_x + ICON_BUTTON, y + 2.f + ICON_BUTTON);
            Hot& hot = AddHot(HotKind::Settings, gear, false, L"settings");
            hot.name = Tx(L"IDS_FLY_SETTINGS", L"Settings");
            hot.tip = hot.name;
            if (rt != nullptr)
            {
                const bool hover = IsHover(hot.id);
                const bool pressed = hover && m_press_id == hot.id;
                if (hover)
                    rt->FillRoundedRectangle(D2D1::RoundedRect(gear, 6.f, 6.f), Brush(m_pal.overlay, pressed ? m_pal.hover_alpha / 2 : m_pal.hover_alpha));
                const float cx = (gear.left + gear.right) / 2.f, cy = (gear.top + gear.bottom) / 2.f;
                const COLORREF color = pressed ? m_pal.caps : m_pal.subtitle;
                if (CheckitIconFont::HasGlyph(GLYPH_SETTINGS))
                    Glyph(rt, GLYPH_SETTINGS, cx, cy, color, true);
                else
                    DrawVectorGear(rt, cx, cy, color);
                if (IsFocus(hot.id))
                    FocusRing(rt, gear, 6.f);
            }
        }
        {
            const D2D1_RECT_F pin = D2D1::RectF(pin_x, y + 2.f, pin_x + ICON_BUTTON, y + 2.f + ICON_BUTTON);
            Hot& hot = AddHot(HotKind::Pin, pin, false, L"pin");
            hot.name = m_pinned ? Tx(L"IDS_FLY_UNPIN", L"Unpin (close when I click elsewhere)") : Tx(L"IDS_FLY_PIN", L"Pin (keep open)");
            hot.tip = hot.name;
            if (rt != nullptr)
            {
                const bool hover = IsHover(hot.id);
                const bool pressed = hover && m_press_id == hot.id;
                if (m_pinned || hover)
                    rt->FillRoundedRectangle(D2D1::RoundedRect(pin, 6.f, 6.f), Brush(m_pal.overlay, m_pinned ? m_pal.seg_on_alpha == 255 ? 20 : m_pal.seg_on_alpha
                        : (pressed ? m_pal.hover_alpha / 2 : m_pal.hover_alpha)));
                const wchar_t pin_glyph = m_pinned ? GLYPH_UNPIN : GLYPH_PIN;
                if (CheckitIconFont::HasGlyph(pin_glyph))
                    Glyph(rt, pin_glyph, (pin.left + pin.right) / 2.f, (pin.top + pin.bottom) / 2.f, m_pinned ? m_pal.link : m_pal.subtitle, true);
                else
                    DrawVectorPin(rt, (pin.left + pin.right) / 2.f, (pin.top + pin.bottom) / 2.f, m_pinned ? m_pal.link : m_pal.subtitle, m_pinned);
                if (IsFocus(hot.id))
                    FocusRing(rt, pin, 6.f);
            }
        }
        y += header_h;

        //Tabs: a segmented control across the flyout (a track, the thumb behind the selected tab)
        if (!m.tabs.empty())
        {
            y += TABS_GAP;
            //SaaS tabs: a compact sliding pill control that hugs its tabs, left-aligned
            std::vector<float> widths;
            for (const auto& tab : m.tabs)
                widths.push_back(NaturalWidth(TS_TAB_ON, tab) + 28.f);
            Segmented(rt, 0, static_cast<int>(m_device) * 16, HotKind::Tab, L"tab", m.tabs, m.tab, PAD, y, TAB_BAR_HEIGHT, widths,
                TS_TAB, TS_TAB_ON, 10.f, 7.f, false);
            y += TAB_BAR_HEIGHT;
        }
        y += BODY_GAP;      //the same gap over the body with and without a tab row
        m_body_top = y;

        //Footer height first: the body gets what is left of the greatest height
        const float footer_h = Footer(nullptr, 0.f, false);
        if (rt == nullptr)
        {
            const float body = WalkBody(nullptr);
            m_body_height = body;
            const float max_view = (std::max)(MIN_VIEW, m_max_height - m_body_top - footer_h);
            m_view_height = (std::min)(body, max_view);
            m_scroll = (std::max)(0.f, (std::min)(m_scroll, m_body_height - m_view_height));
        }
        else
        {
            D2D1_MATRIX_3X2_F base{};
            rt->GetTransform(&base);
            rt->PushAxisAlignedClip(D2D1::RectF(0.f, m_body_top, W, m_body_top + m_view_height), D2D1_ANTIALIAS_MODE_ALIASED);
            rt->SetTransform(D2D1::Matrix3x2F::Translation(0.f, m_body_top - m_scroll) * base);
            WalkBody(rt);
            rt->SetTransform(base);
            rt->PopAxisAlignedClip();
        }
        y = m_body_top + m_view_height;

        //A body that scrolls: no scroll bar (wheel, touchpad and keyboard scroll it), only soft edge fades where
        //more content is clipped
        if (m_body_height > m_view_height + 0.5f)
        {
            if (rt != nullptr)
            {
                auto draw_fade = [&](float top, float bottom, bool from_top)
                {
                    //One brush per target and colour (made once, moved to the edge at each paint)
                    ComPtr<ID2D1LinearGradientBrush>& grad = m_fade_brush[from_top ? 0 : 1];
                    if (!grad || m_fade_serial[from_top ? 0 : 1] != m_target_serial || m_fade_color[from_top ? 0 : 1] != m_pal.background)
                    {
                        grad.Reset();
                        D2D1_GRADIENT_STOP stops[2]{
                            { 0.f, ToColor(m_pal.background, from_top ? 210 : 0) },
                            { 1.f, ToColor(m_pal.background, from_top ? 0 : 245) },
                        };
                        ComPtr<ID2D1GradientStopCollection> coll{};
                        if (FAILED(rt->CreateGradientStopCollection(stops, 2, &coll))
                            || FAILED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.f, top), D2D1::Point2F(0.f, bottom)), coll.Get(), &grad)))
                            return;
                        m_fade_serial[from_top ? 0 : 1] = m_target_serial;
                        m_fade_color[from_top ? 0 : 1] = m_pal.background;
                    }
                    grad->SetStartPoint(D2D1::Point2F(0.f, top));
                    grad->SetEndPoint(D2D1::Point2F(0.f, bottom));
                    rt->FillRectangle(D2D1::RectF(0.f, top, W, bottom), grad.Get());
                };
                if (m_scroll > 0.5f)
                {
                    draw_fade(m_body_top, m_body_top + 16.f, true);
                    rt->FillRectangle(D2D1::RectF(0.f, m_body_top, W, m_body_top + 1.f), Brush(m_pal.overlay, m_pal.line_alpha));
                }
                if (m_scroll < m_body_height - m_view_height - 0.5f)
                {
                    //(no edge line of its own: the footer's line is just under it). A longer, fuller fade and a chevron:
                    //with no scroll bar, a row cut at the edge read as the end of the list
                    draw_fade(y - 36.f, y, false);
                    if (CheckitIconFont::HasGlyph(GLYPH_CHEVRON_DOWN))
                        Glyph(rt, GLYPH_CHEVRON_DOWN, W / 2.f, y - 9.f, m_pal.subtitle);
                }
            }
        }

        y += Footer(rt, y, true);

        //Overlays: the tooltip, the copy menu
        if (rt != nullptr && !m_menu_open && !m_dragging)
        {
            const Hot* hover = FindHot(m_hover_id);
            if (hover != nullptr && !hover->tip.empty())
                Tooltip(rt, hover->tip, WindowRect(*hover), y);
        }
        if (m_menu_open)
            Menu(rt, y);
        return y;
    }

    // Footer: a line, the note on the left, "Copy report" and the link on the right. Returns its height.
    float Footer(ID2D1RenderTarget* rt, float y, bool record)
    {
        const Model& m = m_model;
        const float W = m_width;
        const float top = y;
        if (rt != nullptr)
        {
            //SaaS look: the footer is a band of its own under a hairline
            const float line_y = y + FOOTER_GAP - FOOTER_PAD_Y;
            rt->FillRectangle(D2D1::RectF(0.f, line_y, W, y + Footer(nullptr, y, false) + 40.f), Brush(m_pal.footer));
            rt->FillRectangle(D2D1::RectF(0.f, line_y, W, line_y + 1.f), Brush(m_pal.card_border));
        }
        y += FOOTER_GAP - FOOTER_PAD_Y + 1.f + FOOTER_PAD_Y;
        const std::wstring report_text = Tx(IDS_COPY_REPORT, L"Copy report");
        const bool copied = (m_copied_id == L"report");
        const std::wstring button_text = copied ? Tx(L"IDS_FLY_COPIED", L"Copied") : report_text;
        const wchar_t btn_glyph = copied ? GLYPH_CHECK : GLYPH_COPY;
        const bool has_btn_glyph = CheckitIconFont::HasGlyph(btn_glyph);
        const float button_w = NaturalWidth(TS_BUTTON, report_text) + (has_btn_glyph ? 44.f : 24.f);
        const float link_w = m.link.empty() ? 0.f : NaturalWidth(TS_LINK, m.link) + 8.f;
        const float actions_w = button_w + (link_w > 0.f ? 16.f + link_w : 0.f);
        const float content = W - 2.f * PAD;
        //The note on the left of the actions when there is room for it, else on its own line above them
        const float note_room = content - actions_w - 16.f;
        const bool stacked = !m.footer.empty() && note_room < 140.f;
        const float note_w = stacked ? content : note_room;
        float note_h = 0.f;
        if (!m.footer.empty())
        {
            const int lines = LineCount(TS_FOOTER, m.footer, note_w - 12.f, 2);
            note_h = static_cast<float>(lines) * TEXT_STYLES[TS_FOOTER].box;
        }
        const float actions_y = stacked ? y + note_h + 8.f : y;
        const float row_h = stacked ? note_h + 8.f + BUTTON_HEIGHT : (std::max)(BUTTON_HEIGHT, note_h);
        if (!m.footer.empty())
        {
            const float note_y = stacked ? y : y + (row_h - note_h) / 2.f;
            if (rt != nullptr)
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(PAD + 3.f, note_y + TEXT_STYLES[TS_FOOTER].box / 2.f), 3.f, 3.f), Brush(m_pal.chip));
            Text(rt, TS_FOOTER, m.footer, PAD + 12.f, note_y, note_w - 12.f, m_pal.caps, DWRITE_TEXT_ALIGNMENT_LEADING, false, 2);
        }
        if (record)
        {
            const float by = stacked ? actions_y : y + (row_h - BUTTON_HEIGHT) / 2.f;
            float x = W - PAD - actions_w;
            const D2D1_RECT_F button = D2D1::RectF(x, by, x + button_w, by + BUTTON_HEIGHT);
            Hot& hot = AddHot(HotKind::Report, button, false, L"report");
            hot.name = report_text;
            hot.tip = Tx(L"IDS_FLY_REPORT_TIP", L"Copies every reading of this device as plain text, with the time");
            if (rt != nullptr)
            {
                rt->FillRoundedRectangle(D2D1::RoundedRect(button, 8.f, 8.f), Brush(IsHover(hot.id) ? MixColor(m_pal.card, m_pal.primary, 0.05f) : m_pal.card));
                rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(button.left + 0.5f, button.top + 0.5f, button.right - 0.5f, button.bottom - 0.5f), 7.5f, 7.5f),
                    Brush(MixColor(m_pal.card_border, m_pal.primary, 0.08f)), 1.f);
                if (has_btn_glyph)
                {
                    Glyph(rt, btn_glyph, button.left + 20.f, (button.top + button.bottom) / 2.f, copied ? m_pal.chip : m_pal.primary);
                    Text(rt, TS_BUTTON, button_text, button.left + 32.f, by, button_w - 40.f, m_pal.primary);
                }
                else
                    Text(rt, TS_BUTTON, button_text, button.left, by, button_w, m_pal.primary, DWRITE_TEXT_ALIGNMENT_CENTER);
                if (IsFocus(hot.id))
                    FocusRing(rt, button, 6.f);
            }
            if (!m.link.empty())
            {
                x += button_w + 16.f;
                const D2D1_RECT_F link = D2D1::RectF(x, by, x + link_w, by + BUTTON_HEIGHT);
                Hot& link_hot = AddHot(HotKind::Link, link, false, L"link");
                std::wstring link_name = m.link;
                if (!link_name.empty() && link_name.back() == L'›')
                    link_name.pop_back();
                while (!link_name.empty() && link_name.back() == L' ')
                    link_name.pop_back();
                link_hot.name = link_name;
                const bool emphasised = IsHover(link_hot.id) || IsFocus(link_hot.id);
                Text(rt, TS_LINK, m.link, x + 4.f, by, link_w - 4.f, m_pal.link, DWRITE_TEXT_ALIGNMENT_LEADING, emphasised);
                if (rt != nullptr && IsFocus(link_hot.id))
                    FocusRing(rt, link, 4.f);
            }
        }
        y += row_h + BOTTOM_PAD;
        return y - top;
    }

    void Tooltip(ID2D1RenderTarget* rt, const std::wstring& text, const D2D1_RECT_F& anchor, float window_height)
    {
        const float W = m_width;
        const float max_w = (std::min)(360.f, W - 16.f);
        const float natural = NaturalWidth(TS_TOOLTIP, text);
        const float text_w = (std::min)(natural + 1.f, max_w - 20.f);
        const int lines = LineCount(TS_TOOLTIP, text, text_w, 4);
        const float h = static_cast<float>(lines) * TEXT_STYLES[TS_TOOLTIP].box + 12.f;
        const float w = text_w + 20.f;
        float x = (anchor.left + anchor.right) / 2.f - w / 2.f;
        x = (std::max)(8.f, (std::min)(x, W - 8.f - w));
        float y = anchor.top - 6.f - h;
        // Above the anchor, unless that covers a control (the usage chart's Days / Weeks / Months switch, a tab): then below
        bool covers = (y < 4.f);
        for (const Hot& other : m_hots)
        {
            if (covers)
                break;
            if (other.kind != HotKind::Range && other.kind != HotKind::Tab && other.kind != HotKind::Pin && other.kind != HotKind::Settings)
                continue;
            const D2D1_RECT_F r = WindowRect(other);
            covers = (r.left < x + w && r.right > x && r.top < y + h && r.bottom > y);
        }
        if (covers)
            y = anchor.bottom + 6.f;
        y = (std::min)(y, window_height - 4.f - h);
        const D2D1_RECT_F box = D2D1::RectF(x, y, x + w, y + h);
        rt->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), Brush(m_pal.menu));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f, box.bottom - 0.5f), 6.f, 6.f),
            Brush(m_pal.overlay, 36), 1.f);
        Text(rt, TS_TOOLTIP, text, x + 10.f, y + 6.f, text_w, m_pal.primary, DWRITE_TEXT_ALIGNMENT_LEADING, false, 4);
    }

    /////////////////////////////////////////////////////////////////////////
    // Copy menu (drawn inside the flyout, so it has the flyout's theme and never leaves it)

    struct MenuItem
    {
        wchar_t glyph;
        std::wstring text;
        std::wstring shortcut;
        int action;     // 0 copy value, 1 copy row, 2 copy report, 3 pin / unpin
    };

    std::vector<MenuItem> MenuItems() const
    {
        std::vector<MenuItem> items;
        if (m_menu_has_target)
        {
            items.push_back({ GLYPH_COPY, Tx(L"IDS_FLY_COPY_VALUE", L"Copy value"), L"Ctrl+C", 0 });
            if (!m_menu_target.copy_row.empty() && m_menu_target.copy_row != m_menu_target.copy_value)
                items.push_back({ GLYPH_ROW, Tx(L"IDS_FLY_COPY_ROW", L"Copy row"), L"", 1 });
        }
        items.push_back({ GLYPH_REPORT, Tx(IDS_COPY_REPORT, L"Copy report"), L"", 2 });
        if (!m_menu_has_target)
            items.push_back({ m_pinned ? GLYPH_UNPIN : GLYPH_PIN, m_pinned ? Tx(L"IDS_FLY_UNPIN_SHORT", L"Unpin") : Tx(L"IDS_FLY_PIN_SHORT", L"Pin"), L"", 3 });
        return items;
    }

    void OpenMenu(D2D1_POINT_2F anchor, const Hot* target)
    {
        m_menu_open = true;
        m_menu_anchor = anchor;
        m_menu_has_target = (target != nullptr && (target->kind == HotKind::Copy || target->kind == HotKind::Bar));
        if (m_menu_has_target)
            m_menu_target = *target;
        m_menu_hover = 0;
        if (m_uia != nullptr)
            m_uia->Announce(Tx(L"IDS_FLY_MENU", L"Copy menu").c_str(), L"CheckIT.Details.Menu", false);
    }

    void CloseMenu()
    {
        if (!m_menu_open)
            return;
        m_menu_open = false;
        m_menu_hover = -1;
        ::InvalidateRect(Hwnd(), nullptr, FALSE);
    }

    void Menu(ID2D1RenderTarget* rt, float window_height)
    {
        const std::vector<MenuItem> items = MenuItems();
        const float h = 2.f * MENU_PAD + MENU_ITEM * static_cast<float>(items.size());
        const float w = (std::min)(MENU_WIDTH, m_width - 16.f);
        float x = (std::max)(8.f, (std::min)(m_menu_anchor.x, m_width - 8.f - w));
        float y = m_menu_anchor.y + 4.f;
        if (y + h > window_height - 8.f)
            y = (std::max)(8.f, m_menu_anchor.y - 4.f - h);
        const D2D1_RECT_F box = D2D1::RectF(x, y, x + w, y + h);
        if (rt != nullptr)
        {
            //A soft shadow, the surface, a hairline border
            for (int i = 3; i >= 1; i--)
            {
                const float spread = static_cast<float>(i) * 2.f;
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left - spread, box.top - spread + 2.f, box.right + spread, box.bottom + spread + 3.f), 8.f + spread, 8.f + spread),
                    Brush(RGB(0, 0, 0), static_cast<BYTE>(m_light ? 7 : 16)));
            }
            rt->FillRoundedRectangle(D2D1::RoundedRect(box, 8.f, 8.f), Brush(m_pal.menu));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f, box.bottom - 0.5f), 8.f, 8.f),
                Brush(m_pal.overlay, 36), 1.f);
        }
        for (size_t i = 0; i < items.size(); i++)
        {
            const float top = y + MENU_PAD + static_cast<float>(i) * MENU_ITEM;
            const D2D1_RECT_F rect = D2D1::RectF(x + MENU_PAD, top, x + w - MENU_PAD, top + MENU_ITEM);
            Hot& hot = AddHot(HotKind::Menu, rect, false, L"menu" + std::to_wstring(i));
            hot.index = static_cast<int>(i);
            hot.name = items[i].text;
            if (rt == nullptr)
                continue;
            if (static_cast<int>(i) == m_menu_hover)
                rt->FillRoundedRectangle(D2D1::RoundedRect(rect, 6.f, 6.f), Brush(m_pal.overlay, m_pal.hover_alpha));
            const bool menu_icons = CheckitIconFont::HasIconFont();
            if (menu_icons)
                Glyph(rt, items[i].glyph, rect.left + 22.f, (rect.top + rect.bottom) / 2.f, m_pal.subtitle);
            const float text_inset = menu_icons ? 42.f : 14.f;
            const float shortcut_w = items[i].shortcut.empty() ? 0.f : NaturalWidth(TS_MENU_KEY, items[i].shortcut) + 1.f;
            Text(rt, TS_MENU, items[i].text, rect.left + text_inset, top, rect.right - rect.left - text_inset - 12.f - shortcut_w, m_pal.primary);
            if (shortcut_w > 0.f)
                Text(rt, TS_MENU_KEY, items[i].shortcut, rect.right - 10.f - shortcut_w, top, shortcut_w, m_pal.caps);
        }
    }

    void RunMenu(int index)
    {
        const std::vector<MenuItem> items = MenuItems();
        if (index < 0 || index >= static_cast<int>(items.size()))
            return;
        const int action = items[static_cast<size_t>(index)].action;
        const Hot target = m_menu_target;
        const bool has_target = m_menu_has_target;
        CloseMenu();
        switch (action)
        {
        case 0: if (has_target) CopyText(target.copy_value, target.id); break;
        case 1: if (has_target) CopyText(target.copy_row, target.id); break;
        case 2: CopyReport(); break;
        default: TogglePin(); break;
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Body

    float WalkBody(ID2D1RenderTarget* rt)
    {
        const Model& m = m_model;
        const float content = m_width - 2.f * PAD;
        float y = 0.f;
        bool first = true;
        for (size_t i = 0; i < m.top.size(); i++)
        {
            if (!first)
                y += BLOCK_GAP;
            y = DrawBlock(rt, m.top[i], PAD, y, content, L"t" + std::to_wstring(i));
            first = false;
        }
        if (!m.left.empty() || !m.right.empty())
        {
            if (!first)
                y += BLOCK_GAP;
            first = false;
            if (m_narrow)
            {
                bool first_block = true;
                for (size_t i = 0; i < m.left.size(); i++)
                {
                    if (!first_block)
                        y += BLOCK_GAP;
                    y = DrawBlock(rt, m.left[i], PAD, y, content, L"l" + std::to_wstring(i));
                    first_block = false;
                }
                for (size_t i = 0; i < m.right.size(); i++)
                {
                    if (!first_block)
                        y += BLOCK_GAP;
                    y = DrawBlock(rt, m.right[i], PAD, y, content, L"r" + std::to_wstring(i));
                    first_block = false;
                }
            }
            else
            {
                const float left_w = std::floor(content * m.left_fraction);
                const float right_w = content - COLUMN_GAP - left_w;
                std::vector<const Block*> left, right;
                for (const Block& block : m.left)
                    left.push_back(&block);
                for (const Block& block : m.right)
                    right.push_back(&block);
                Balance(left, right, left_w, right_w);
                float ly = y, ry = y;
                for (size_t i = 0; i < left.size(); i++)
                    ly = DrawBlock(rt, *left[i], PAD, ly + (i > 0 ? BLOCK_GAP : 0.f), left_w, L"l" + std::to_wstring(i));
                for (size_t i = 0; i < right.size(); i++)
                    ry = DrawBlock(rt, *right[i], PAD + left_w + COLUMN_GAP, ry + (i > 0 ? BLOCK_GAP : 0.f), right_w, L"r" + std::to_wstring(i));
                y = (std::max)(ly, ry);
            }
        }
        for (size_t i = 0; i < m.bottom.size(); i++)
        {
            //Cards of a list sit closer together than sections
            if (!first)
                y += (m.bottom[i].kind == BlockKind::Card && i > 0) ? TILE_GAP : BLOCK_GAP;
            y = DrawBlock(rt, m.bottom[i], PAD, y, content, L"b" + std::to_wstring(i));
            first = false;
        }
        return y + 4.f;
    }

    // Height of a block at a width (measured: no drawing, no regions)
    float BlockHeight(const Block& block, float w)
    {
        std::vector<Hot> saved;
        saved.swap(m_hots);
        const float h = DrawBlock(nullptr, block, 0.f, 0.f, w, L"measure");
        m_hots.swap(saved);
        return h;
    }

    // Two columns of very different heights: the taller column's trailing sections (key / value lists, which reflow
    // at any width) move to the end of the shorter one while that shortens the body by at least a row. The order of
    // the blocks is kept (the moved ones stay in their order, after the other column's own).
    void Balance(std::vector<const Block*>& left, std::vector<const Block*>& right, float left_w, float right_w)
    {
        auto column_height = [&](const std::vector<const Block*>& column, float w)
        {
            float h = 0.f;
            for (size_t i = 0; i < column.size(); i++)
                h += (i > 0 ? BLOCK_GAP : 0.f) + BlockHeight(*column[i], w);
            return h;
        };
        auto movable = [](const Block* block) { return block->kind == BlockKind::Section && block->caption != L" "; };
        for (int pass = 0; pass < 2; pass++)
        {
            //pass 0: right -> left, pass 1: left -> right
            std::vector<const Block*>& from = pass == 0 ? right : left;
            std::vector<const Block*>& to = pass == 0 ? left : right;
            const float from_w = pass == 0 ? right_w : left_w, to_w = pass == 0 ? left_w : right_w;
            const size_t to_own = to.size();
            for (int guard = 0; guard < 8 && from.size() > 1 && movable(from.back()); guard++)
            {
                //A section followed by a caption-less continuation moves with it: never split them
                const float from_h = column_height(from, from_w), to_h = column_height(to, to_w);
                const float moved_to = BlockHeight(*from.back(), to_w), moved_from = BlockHeight(*from.back(), from_w);
                const float new_from = from_h - moved_from - BLOCK_GAP, new_to = to_h + BLOCK_GAP + moved_to;
                if ((std::max)(new_from, new_to) + ROW_HEIGHT > (std::max)(from_h, to_h))
                    break;
                to.insert(to.begin() + static_cast<std::ptrdiff_t>(to_own), from.back());
                from.pop_back();
            }
        }
    }

    // A caption line: the caption (with a colour dot) and the right-aligned note. Returns the y under it.
    float CaptionLine(ID2D1RenderTarget* rt, const std::wstring& caption_in, const std::wstring& note, float x, float y, float w, bool has_dot = false, COLORREF dot = 0)
    {
        if (caption_in.empty() && note.empty())
            return y;
        if (m_in_card)
            return CardTitleLine(rt, SentenceCase(caption_in), note, x, y, w, has_dot, dot);
        const std::wstring& caption = caption_in;
        float caption_x = x;
        if (has_dot)
        {
            if (rt != nullptr)
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 4.f, y + CAPTION_HEIGHT / 2.f), 4.f, 4.f), Brush(dot));
            caption_x += 14.f;
        }
        const float caption_natural = NaturalWidth(TS_CAPTION, caption);
        const float room = x + w - caption_x;
        if (!note.empty())
        {
            //The caption stays whole; a long note (a chip name) gives way and ends in "..."
            const float caption_w = (std::min)(caption_natural, room);
            const float note_w = (std::max)(0.f, room - caption_w - KEY_VALUE_GAP);
            const TextBox box = Text(rt, TS_CAPTION_NOTE, note, x + w - note_w, y, note_w, m_pal.caps, DWRITE_TEXT_ALIGNMENT_TRAILING);
            if (box.trimmed)
            {
                //The whole note on hover (and a copy target, like every value)
                Hot& hot = AddHot(HotKind::Copy, D2D1::RectF(x + w - note_w, y - 2.f, x + w, y + CAPTION_HEIGHT + 2.f), true, L"cap:" + caption + L":" + note);
                hot.name = caption;
                hot.value = note;
                hot.copy_value = note;
                hot.copy_row = caption + L": " + note;
                hot.tip = note;
                if (rt != nullptr && IsFocus(hot.id))
                    FocusRing(rt, hot.rect, 4.f);
            }
            Text(rt, TS_CAPTION, caption, caption_x, y, caption_w + 1.f, m_pal.caps);
        }
        else
            Text(rt, TS_CAPTION, caption, caption_x, y, room, m_pal.caps);
        return y + CAPTION_HEIGHT + CAPTION_GAP;
    }

    static bool IsCarded(const Block& b)
    {
        switch (b.kind)
        {
        case BlockKind::Section: case BlockKind::Table: case BlockKind::Heat: case BlockKind::Chart:
        case BlockKind::Composition: case BlockKind::Apps: case BlockKind::List: case BlockKind::Spark: case BlockKind::Bars:
            return true;
        default:
            return false;
        }
    }

    // SaaS: a block that has no card of its own is drawn inside one (padding all round, the caption as the card title)
    float DrawBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        if (!IsCarded(b) || m_in_card)
            return DrawBlockInner(rt, b, x, y, w, id);
        m_in_card = true;
        //Tables and app lists are wide: they get a narrower side padding than key / value sections
        const float pad_x = SECTION_PAD_X;
        float inner_h{};
        {
            std::vector<Hot> saved;
            saved.swap(m_hots);
            inner_h = DrawBlockInner(nullptr, b, 0.f, 0.f, w - 2.f * pad_x, L"measure");
            m_hots.swap(saved);
        }
        if (rt != nullptr)
            Card(rt, D2D1::RectF(x, y, x + w, y + inner_h + 2.f * SECTION_PAD_Y), false);
        DrawBlockInner(rt, b, x + pad_x, y + SECTION_PAD_Y, w - 2.f * pad_x, id);
        m_in_card = false;
        return y + inner_h + 2.f * SECTION_PAD_Y;
    }

    // "TOP PROCESSES" -> "Top processes"; known acronyms stay upper case ("PCI EXPRESS" -> "PCI express"), and the
    // product name keeps its own spelling ("SINCE CHECKIT STARTED" -> "Since CheckIT started")
    static std::wstring SentenceCase(const std::wstring& text)
    {
        static const wchar_t* const KEEP[]{ L"CPU", L"GPU", L"RAM", L"PCI", L"BIOS", L"DIMM", L"CCD", L"SPD", L"USB", L"NVME", L"SSD", L"HDD", L"IP",
            L"IPV4", L"IPV6", L"DNS", L"MAC", L"VRAM", L"SOC", L"TDP", L"LAN", L"WAN", L"ID", L"SMART", L"S.M.A.R.T.", L"DDR4", L"DDR5", L"XMP", L"EXPO",
            L"DHCP", L"SSID", L"BSSID", L"PID", L"VPN", L"PPT", L"EDC", L"TDC", L"VRM", L"PCH", L"TB", L"GB", L"MB", L"L1", L"L2", L"L3" };
        bool has_lower = false;
        for (wchar_t ch : text)
            has_lower = has_lower || std::iswlower(ch);
        if (has_lower || text.size() < 2)
            return text;        //already mixed case (or a placeholder)
        std::wstring out;
        size_t i = 0;
        bool first = true;
        while (i < text.size())
        {
            size_t j = i;
            while (j < text.size() && text[j] != L' ' && text[j] != L'-' && text[j] != L'/')
                j++;
            std::wstring word = text.substr(i, j - i);
            bool keep = false;
            for (const wchar_t* k : KEEP)
                keep = keep || word == k;
            if (word == L"CHECKIT")
                word = L"CheckIT";
            else if (!keep && !word.empty())
            {
                ::CharLowerBuffW(&word[0], static_cast<DWORD>(word.size()));
                if (first)
                    word[0] = static_cast<wchar_t>(std::towupper(word[0]));
            }
            if (!word.empty())
                first = false;
            out += word;
            if (j < text.size())
                out += text[j];
            i = j + 1;
        }
        return out;
    }

    // A card's title line: 13 px semibold in the primary colour, the note right-aligned in the caption colour
    float CardTitleLine(ID2D1RenderTarget* rt, const std::wstring& caption, const std::wstring& note, float x, float y, float w, bool has_dot, COLORREF dot)
    {
        constexpr float LINE = 20.f;
        float caption_x = x;
        if (has_dot)
        {
            if (rt != nullptr)
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 4.f, y + LINE / 2.f), 4.f, 4.f), Brush(dot));
            caption_x += 14.f;
        }
        const float room = x + w - caption_x;
        const float caption_w = (std::min)(NaturalWidth(TS_CARD_TITLE, caption) + 1.f, room);
        if (!note.empty())
        {
            const float note_w = (std::max)(0.f, room - caption_w - KEY_VALUE_GAP);
            const TextBox box = Text(rt, TS_CAPTION_NOTE, note, x + w - note_w, y + 2.f, note_w, m_pal.caps, DWRITE_TEXT_ALIGNMENT_TRAILING);
            if (box.trimmed)
            {
                Hot& hot = AddHot(HotKind::Copy, D2D1::RectF(x + w - note_w, y, x + w, y + LINE), true, L"cap:" + caption + L":" + note);
                hot.name = caption;
                hot.value = note;
                hot.copy_value = note;
                hot.copy_row = caption + L": " + note;
                hot.tip = note;
                if (rt != nullptr && IsFocus(hot.id))
                    FocusRing(rt, hot.rect, 4.f);
            }
        }
        if (caption != L" ")
            Text(rt, TS_CARD_TITLE, caption, caption_x, y, caption_w, m_pal.primary);
        return y + LINE + 8.f;
    }

    float DrawBlockInner(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        switch (b.kind)
        {
        case BlockKind::Graph: return GraphBlock(rt, x, y, w, id);
        case BlockKind::Tiles: return TilesBlock(rt, b, x, y, w, id);
        case BlockKind::Heat: return HeatBlock(rt, b, x, y, w, id);
        case BlockKind::Table: return TableBlock(rt, b, x, y, w, id);
        case BlockKind::Cores: return CoresBlock(rt, b, x, y, w, id);
        case BlockKind::Chart: return ChartBlock(rt, b, x, y, w, id);
        case BlockKind::Composition: return CompositionBlock(rt, b, x, y, w, id);
        case BlockKind::Card: return CardBlock(rt, b, x, y, w, id);
        case BlockKind::Empty: return EmptyBlock(rt, b, x, y, w, id);
        case BlockKind::Apps: return AppsBlock(rt, b, x, y, w, id);
        case BlockKind::List: return ListBlock(rt, b, x, y, w, id);
        case BlockKind::Banner: return BannerBlock(rt, b, x, y, w, id);
        case BlockKind::Spark: return SparkBlock(rt, b, x, y, w, id);
        case BlockKind::Bars: return BarsBlock(rt, b, x, y, w, id);
        default:
        {
            y = CaptionLine(rt, b.caption, b.note, x, y, w, b.has_dot, b.dot);
            bool reserve_dot = b.reserve_dot;
            for (const auto& r : b.rows)
            {
                if (r.has_dot)
                {
                    reserve_dot = true;
                    break;
                }
            }
            for (size_t r = 0; r < b.rows.size(); r++)
                y = RowAt(rt, b.rows[r], x, y, w, id + L"r" + std::to_wstring(r), r, reserve_dot);
            return y;
        }
        }
    }

    float EmptyBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        if (!b.caption.empty())
            y = CaptionLine(rt, b.caption, L"", x, y, w);
        const float pad_x = 14.f, pad_y = 12.f;
        const float inner_w = (std::max)(40.f, w - 2.f * pad_x);
        const TextBox msg = Text(nullptr, TS_HINT, b.note, x + pad_x, y + pad_y, inner_w, m_pal.subtitle, DWRITE_TEXT_ALIGNMENT_LEADING, false, 6);
        const float msg_h = b.note.empty() ? 0.f : msg.height;
        const bool has_actions = !b.actions.empty();
        // Wrap action buttons into rows if needed
        float btn_rows_h = 0.f;
        if (has_actions)
        {
            float bx = 0.f;
            int btn_rows = 1;
            for (const auto& act : b.actions)
            {
                const float bw = (std::min)(inner_w, NaturalWidth(TS_BUTTON, act.label) + 24.f);
                if (bx > 0.f && bx + 8.f + bw > inner_w)
                {
                    btn_rows++;
                    bx = bw;
                }
                else
                    bx += (bx > 0.f ? 8.f : 0.f) + bw;
            }
            btn_rows_h = 10.f + static_cast<float>(btn_rows) * BUTTON_HEIGHT + static_cast<float>(btn_rows - 1) * 8.f;
        }
        const float h = pad_y + msg_h + btn_rows_h + pad_y;
        const D2D1_RECT_F card = D2D1::RectF(x, y, x + w, y + h);
        if (rt != nullptr)
            Card(rt, card, false);
        if (!b.note.empty())
            Text(rt, TS_HINT, b.note, x + pad_x, y + pad_y, inner_w, m_pal.subtitle, DWRITE_TEXT_ALIGNMENT_LEADING, false, 6);
        if (has_actions)
        {
            float bx = x + pad_x;
            float by = y + pad_y + msg_h + 10.f;
            for (size_t i = 0; i < b.actions.size(); i++)
            {
                const ActionButton& act = b.actions[i];
                const float bw = (std::min)(inner_w, NaturalWidth(TS_BUTTON, act.label) + 24.f);
                if (bx > x + pad_x + 0.5f && bx + bw > x + w - pad_x + 0.5f)
                {
                    bx = x + pad_x;
                    by += BUTTON_HEIGHT + 8.f;
                }
                const D2D1_RECT_F btn = D2D1::RectF(bx, by, bx + bw, by + BUTTON_HEIGHT);
                const std::wstring btn_id = id + L"a" + std::to_wstring(i);
                Hot& hot = AddHot(HotKind::Action, btn, true, btn_id);
                hot.action = act.action;
                hot.name = act.label;
                if (rt != nullptr)
                {
                    const bool hover = IsHover(btn_id);
                    rt->FillRoundedRectangle(D2D1::RoundedRect(btn, 6.f, 6.f), Brush(m_pal.overlay, hover ? static_cast<BYTE>(m_pal.seg_alpha + 10) : m_pal.seg_alpha));
                    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(btn.left + 0.5f, btn.top + 0.5f, btn.right - 0.5f, btn.bottom - 0.5f), 6.f, 6.f),
                        Brush(m_pal.overlay, m_pal.line_alpha), 1.f);
                    Text(rt, TS_BUTTON, act.label, btn.left, btn.top, bw, m_pal.primary, DWRITE_TEXT_ALIGNMENT_CENTER);
                    if (IsFocus(btn_id))
                        FocusRing(rt, btn, 6.f);
                }
                bx += bw + 8.f;
            }
        }
        return y + h;
    }

    /////////////////////////////////////////////////////////////////////////
    // 1.0.5: interactive lists (the Bluetooth, Wi-Fi and Devices tabs). Buttons, switches and rows carry a command
    // string run by RunCommand without closing the flyout; the next build shows the result.

    COLORREF ToneColor(Tone tone) const
    {
        switch (tone)
        {
        case Tone::Accent: return m_pal.link;
        case Tone::Success: return m_light ? RGB(0x05, 0x96, 0x69) : RGB(0x34, 0xD3, 0x99);
        case Tone::Warn: return m_light ? RGB(0xB4, 0x53, 0x09) : RGB(0xFB, 0xBF, 0x24);
        case Tone::Danger: return m_light ? RGB(0xDC, 0x26, 0x26) : RGB(0xF8, 0x71, 0x71);
        case Tone::Muted: return m_pal.subtitle;
        default: return m_pal.primary;
        }
    }
    BYTE TintAlpha() const { return m_light ? 28 : 38; }    // a tinted pill / button / tile: ~12-15 % of its tone

    float ButtonWidth(const ItemButton& b) { return std::ceil(NaturalWidth(TS_BUTTON, b.label)) + (b.glyph != 0 ? 42.f : 26.f); }
    float PillWidth(const Pill& p) { return std::ceil(NaturalWidth(TS_CHIP, p.text)) + 18.f + ((p.glyph != 0 || p.battery >= 0) ? 20.f : 0.f); }

    // A battery: 14 x 8 outline, a 1.5 px nub, filled to `level` (%)
    void DrawBatteryIcon(ID2D1RenderTarget* rt, float x, float cy, int level, COLORREF color)
    {
        if (rt == nullptr)
            return;
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 0.5f, cy - 4.f, x + 13.5f, cy + 4.f), 2.f, 2.f), Brush(color), 1.f);
        rt->FillRectangle(D2D1::RectF(x + 14.f, cy - 1.5f, x + 15.5f, cy + 1.5f), Brush(color));
        const float fill = (std::max)(0.f, (std::min)(1.f, static_cast<float>(level) / 100.f));
        if (fill > 0.f)
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 2.f, cy - 2.f, x + 2.f + 9.f * fill, cy + 2.f), 0.8f, 0.8f), Brush(color));
    }

    void DrawPill(ID2D1RenderTarget* rt, const Pill& p, float x, float cy)
    {
        if (rt == nullptr)
            return;
        const float w = PillWidth(p), h = 20.f;
        const COLORREF color = ToneColor(p.tone);
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, cy - h / 2.f, x + w, cy + h / 2.f), h / 2.f, h / 2.f), Brush(color, TintAlpha()));
        float tx = x + 9.f;
        if (p.battery >= 0)
        {
            DrawBatteryIcon(rt, tx, cy, p.battery, color);
            tx += 20.f;
        }
        else if (p.glyph != 0)
        {
            Glyph(rt, p.glyph, tx + 7.f, cy, color);
            tx += 20.f;
        }
        PillText(rt, TS_CHIP, p.text, tx, cy, x + w - tx, color);
    }

    void DrawItemButton(ID2D1RenderTarget* rt, const ItemButton& b, const D2D1_RECT_F& r, const std::wstring& hot_id)
    {
        if (b.enabled && !b.command.empty())
        {
            Hot& hot = AddHot(HotKind::Command, r, true, hot_id);
            hot.command = b.command;
            hot.name = b.label;
        }
        if (rt == nullptr)
            return;
        const bool hover = b.enabled && IsHover(hot_id);
        const BYTE alpha = b.enabled ? 255 : 110;
        const float cy = (r.top + r.bottom) / 2.f;
        const D2D1_ROUNDED_RECT shape = D2D1::RoundedRect(r, 8.f, 8.f);
        COLORREF text = m_pal.primary;
        switch (b.style)
        {
        case ItemButton::Style::Primary:
            text = ToneColor(b.tone);
            rt->FillRoundedRectangle(shape, Brush(text, static_cast<BYTE>((hover ? TintAlpha() + 22 : TintAlpha()) * alpha / 255)));
            break;
        case ItemButton::Style::Secondary:
            rt->FillRoundedRectangle(shape, Brush(m_pal.overlay, static_cast<BYTE>((std::min)(255, m_pal.seg_alpha + (hover ? 12 : 0)) * alpha / 255)));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 7.5f, 7.5f),
                Brush(m_pal.overlay, static_cast<BYTE>((std::min)(255, m_pal.line_alpha + 14) * alpha / 255)), 1.f);
            break;
        default:
            text = m_pal.subtitle;
            if (hover)
                rt->FillRoundedRectangle(shape, Brush(m_pal.overlay, m_pal.hover_alpha));
            break;
        }
        if (b.glyph != 0)
        {
            Glyph(rt, b.glyph, r.left + 19.f, cy, text, false, alpha);
            PillText(rt, TS_BUTTON, b.label, r.left + 30.f, cy, r.right - r.left - 40.f, text, DWRITE_TEXT_ALIGNMENT_LEADING, alpha);
        }
        else
            PillText(rt, TS_BUTTON, b.label, r.left, cy, r.right - r.left, text, DWRITE_TEXT_ALIGNMENT_CENTER, alpha);
        if (IsFocus(hot_id))
            FocusRing(rt, r, 8.f);
    }

    void DrawTile(ID2D1RenderTarget* rt, wchar_t glyph, Tone tone, float x, float y, float size)
    {
        if (rt == nullptr)
            return;
        const D2D1_RECT_F r = D2D1::RectF(x, y, x + size, y + size);
        COLORREF fg = m_pal.primary;
        if (tone == Tone::Neutral)
        {
            rt->FillRoundedRectangle(D2D1::RoundedRect(r, 8.f, 8.f), Brush(m_pal.overlay, m_pal.seg_alpha));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 7.5f, 7.5f),
                Brush(m_pal.overlay, m_pal.line_alpha), 1.f);
        }
        else
        {
            fg = ToneColor(tone);
            rt->FillRoundedRectangle(D2D1::RoundedRect(r, 8.f, 8.f), Brush(fg, TintAlpha()));
        }
        Glyph(rt, glyph, x + size / 2.f, y + size / 2.f, fg, size >= 34.f);
    }

    void DrawSwitch(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool on, bool enabled, const std::wstring& hot_id)
    {
        if (rt == nullptr)
            return;
        const BYTE alpha = enabled ? 255 : 110;
        const float h = r.bottom - r.top, cy = (r.top + r.bottom) / 2.f;
        const bool hover = enabled && IsHover(hot_id);
        if (on)
        {
            rt->FillRoundedRectangle(D2D1::RoundedRect(r, h / 2.f, h / 2.f), Brush(hover ? MixColor(m_pal.link, m_pal.primary, 0.12f) : m_pal.link, alpha));
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.right - h / 2.f, cy), h / 2.f - 4.f, h / 2.f - 4.f), Brush(RGB(0xFF, 0xFF, 0xFF), alpha));
        }
        else
        {
            if (hover)
                rt->FillRoundedRectangle(D2D1::RoundedRect(r, h / 2.f, h / 2.f), Brush(m_pal.overlay, m_pal.hover_alpha));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.75f, r.top + 0.75f, r.right - 0.75f, r.bottom - 0.75f), h / 2.f - 0.75f, h / 2.f - 0.75f),
                Brush(m_pal.subtitle, alpha), 1.5f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + h / 2.f, cy), h / 2.f - 5.f, h / 2.f - 5.f), Brush(m_pal.subtitle, alpha));
        }
        if (IsFocus(hot_id))
            FocusRing(rt, D2D1::RectF(r.left - 2.f, r.top - 2.f, r.right + 2.f, r.bottom + 2.f), h / 2.f + 2.f);
    }

    float ItemHeight(const ListItem& it) const
    {
        const float text_h = it.detail.empty() ? 20.f : 36.f;
        const bool link_row = it.glyph == 0 && it.detail.empty() && !it.command.empty();
        return (std::max)(it.glyph != 0 ? it.tile : 0.f, text_h) + (link_row ? 12.f : 20.f);
    }

    // One row of a list: [tile] title / detail ... pills [right] status [buttons] [label switch]. Returns the y under it.
    float ItemAt(ID2D1RenderTarget* rt, const ListItem& it, float x, float y, float w, const std::wstring& id, bool separator)
    {
        const float h = ItemHeight(it);
        const float cy = y + h / 2.f;
        const float saved_dim = m_dim;
        if (it.dim)
            m_dim = 0.55f;
        //The row itself first: its buttons are added later and win the hit test
        {
            Hot& row = AddHot(it.command.empty() ? HotKind::Copy : HotKind::Command, D2D1::RectF(x - 4.f, y, x + w + 4.f, y + h), true, id);
            row.command = it.command;
            row.name = it.title;
            row.value = it.detail;
            row.copy_value = it.copy.empty() ? it.title : it.copy;
            row.copy_row = row.copy_value;
        }
        if (rt != nullptr)
        {
            if (separator)
                rt->FillRectangle(D2D1::RectF(x, y, x + w, y + 1.f), Brush(m_pal.overlay, m_pal.line_alpha));
            if (it.selected || (!it.command.empty() && IsHover(id)))
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x - 6.f, y + 3.f, x + w + 6.f, y + h - 3.f), 8.f, 8.f),
                    Brush(m_pal.overlay, it.selected ? m_pal.hover_alpha : static_cast<BYTE>(m_pal.hover_alpha / 2)));
            if (IsFocus(id))
                FocusRing(rt, D2D1::RectF(x - 6.f, y + 3.f, x + w + 6.f, y + h - 3.f), 8.f);
        }
        float right = x + w;
        if (it.has_switch)
        {
            const D2D1_RECT_F sw = D2D1::RectF(right - 40.f, cy - 10.f, right, cy + 10.f);
            const std::wstring sw_id = id + L":sw";
            if (it.switch_enabled && !it.switch_command.empty())
            {
                Hot& hot = AddHot(HotKind::Command, D2D1::RectF(sw.left - 4.f, sw.top - 4.f, sw.right + 4.f, sw.bottom + 4.f), true, sw_id);
                hot.command = it.switch_command;
                hot.name = it.title;
                hot.value = it.switch_label;
            }
            DrawSwitch(rt, sw, it.switch_on, it.switch_enabled, sw_id);
            right = sw.left - 10.f;
            if (!it.switch_label.empty())
            {
                const float lw = std::ceil(NaturalWidth(TS_CARD_TITLE, it.switch_label)) + 1.f;
                PillText(rt, TS_CARD_TITLE, it.switch_label, right - lw, cy, lw, m_pal.primary);
                right -= lw + 14.f;
            }
        }
        for (size_t i = it.buttons.size(); i-- > 0;)
        {
            const ItemButton& b = it.buttons[i];
            const float bw = ButtonWidth(b);
            DrawItemButton(rt, b, D2D1::RectF(right - bw, cy - 14.f, right, cy + 14.f), id + L":b" + std::to_wstring(i));
            right -= bw + 8.f;
        }
        if (!it.buttons.empty())
            right -= 4.f;
        if (!it.status.empty())
        {
            const float sw = std::ceil(NaturalWidth(TS_SUBTITLE, it.status)) + 1.f;
            Text(rt, TS_SUBTITLE, it.status, right - sw, cy - TEXT_STYLES[TS_SUBTITLE].box / 2.f, sw, m_pal.subtitle);
            right -= sw + 12.f;
        }
        if (!it.right.empty() || !it.right_sub.empty())
        {
            const float rw = (std::max)(std::ceil(NaturalWidth(TS_CARD_TITLE, it.right)), std::ceil(NaturalWidth(TS_SMALL, it.right_sub))) + 1.f;
            const COLORREF rc = it.right_tone == Tone::Neutral ? m_pal.primary : ToneColor(it.right_tone);
            if (it.right_sub.empty())
                Text(rt, TS_CARD_TITLE, it.right, right - rw, cy - 10.f, rw, rc, DWRITE_TEXT_ALIGNMENT_TRAILING);
            else
            {
                Text(rt, TS_CARD_TITLE, it.right, right - rw, cy - 18.f, rw, rc, DWRITE_TEXT_ALIGNMENT_TRAILING);
                Text(rt, TS_SMALL, it.right_sub, right - rw, cy + 2.f, rw, m_pal.caps, DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
            right -= rw + 12.f;
        }
        for (size_t i = it.pills.size(); i-- > 0;)
        {
            const float pw = PillWidth(it.pills[i]);
            DrawPill(rt, it.pills[i], right - pw, cy);
            right -= pw + 8.f;
        }
        float tx = x;
        if (it.glyph != 0)
        {
            DrawTile(rt, it.glyph, it.glyph_tone, x, cy - it.tile / 2.f, it.tile);
            tx += it.tile + 12.f;
        }
        const float tw = (std::max)(40.f, right - 4.f - tx);
        const bool link_row = it.glyph == 0 && it.detail.empty() && !it.command.empty();    // "Show all 12": a link
        if (link_row)
            Text(rt, TS_LINK, it.title, tx, cy - 10.f, tw, m_pal.link);
        else if (it.detail.empty())
            Text(rt, TS_CARD_TITLE, it.title, tx, cy - 10.f, tw, m_pal.primary);
        else
        {
            Text(rt, TS_CARD_TITLE, it.title, tx, cy - 18.f, tw, m_pal.primary);
            Text(rt, TS_SUBTITLE, it.detail, tx, cy + 2.f, tw, m_pal.subtitle);
        }
        m_dim = saved_dim;
        return y + h;
    }

    // A small "busy" mark: eight dots round a 6 px circle, brightest at the top
    void DrawSpinner(ID2D1RenderTarget* rt, float cx, float cy, COLORREF color)
    {
        if (rt == nullptr)
            return;
        const int phase = m_test_render ? 0 : static_cast<int>((::GetTickCount64() / 125) % 8);
        for (int i = 0; i < 8; i++)
        {
            const float a = static_cast<float>(i) * 3.14159265f / 4.f;
            const int age = (i - phase + 8) % 8;
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 6.f * std::sin(a), cy - 6.f * std::cos(a)), 1.4f, 1.4f),
                Brush(color, static_cast<BYTE>(255 - age * 26)));
        }
    }

    // Caption line with a header button (List) or a small text switch (Spark / Bars) on its right. Returns the y under it.
    float HeaderLine(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        float room = w;
        if (!b.header_button.label.empty())
        {
            const float bw = ButtonWidth(b.header_button);
            DrawItemButton(rt, b.header_button, D2D1::RectF(x + w - bw, y - 4.f, x + w, y + 24.f), id + L":hb");
            room -= bw + 12.f;
        }
        if (!b.switch_labels.empty())
        {
            float sx = x + w;
            for (size_t i = b.switch_labels.size(); i-- > 0;)
            {
                const bool on = static_cast<int>(i) == b.switch_index;
                const TextStyle style = on ? TS_CARD_TITLE : TS_SUBTITLE;
                const float lw = std::ceil(NaturalWidth(style, b.switch_labels[i])) + 1.f;
                const D2D1_RECT_F r = D2D1::RectF(sx - lw - 6.f, y - 2.f, sx + 6.f, y + 22.f);
                const std::wstring sid = id + L":s" + std::to_wstring(i);
                if (!on && i < b.switch_commands.size() && !b.switch_commands[i].empty())
                {
                    Hot& hot = AddHot(HotKind::Command, r, true, sid);
                    hot.command = b.switch_commands[i];
                    hot.name = b.switch_labels[i];
                }
                if (rt != nullptr && IsHover(sid))
                    rt->FillRoundedRectangle(D2D1::RoundedRect(r, 6.f, 6.f), Brush(m_pal.overlay, m_pal.hover_alpha));
                PillText(rt, style, b.switch_labels[i], sx - lw, y + 10.f, lw, on ? m_pal.primary : m_pal.subtitle);
                sx -= lw + 12.f;
            }
            room = sx - x - 4.f;
        }
        float cx = x;
        if (b.busy)
        {
            DrawSpinner(rt, x + 7.f, y + 10.f, m_pal.link);
            cx += 20.f;
            room -= 20.f;
        }
        if (b.caption.empty() && b.note.empty())
            return (b.header_button.label.empty() && b.switch_labels.empty()) ? y : y + 28.f;
        return CaptionLine(rt, b.caption, b.note, cx, y, (std::max)(40.f, room));
    }

    float Footnote(ID2D1RenderTarget* rt, const std::wstring& text, float x, float y, float w)
    {
        if (text.empty())
            return y;
        const TextBox box = Text(rt, TS_SMALL, text, x, y + 8.f, w, m_pal.caps, DWRITE_TEXT_ALIGNMENT_LEADING, false, 4);
        return y + 8.f + box.height;
    }

    float ListBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        const bool has_header = !b.caption.empty() || !b.note.empty() || !b.header_button.label.empty();
        y = HeaderLine(rt, b, x, y, w, id);
        for (size_t i = 0; i < b.items.size(); i++)
        {
            const std::wstring item_id = b.items[i].id.empty() ? id + L":i" + std::to_wstring(i) : b.items[i].id;
            y = ItemAt(rt, b.items[i], x, y, w, item_id, has_header || i > 0);
        }
        return Footnote(rt, b.footnote, x, y, w);
    }

    float BannerBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        if (b.items.empty())
            return y;
        const ListItem& it = b.items.front();
        const float h = ItemHeight(it);
        const COLORREF tone = ToneColor(b.tone);
        if (rt != nullptr)
        {
            const D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + h);
            rt->FillRoundedRectangle(D2D1::RoundedRect(r, CARD_RADIUS, CARD_RADIUS), Brush(m_pal.card));
            rt->FillRoundedRectangle(D2D1::RoundedRect(r, CARD_RADIUS, CARD_RADIUS), Brush(tone, m_light ? 18 : 22));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), CARD_RADIUS - 0.5f, CARD_RADIUS - 0.5f),
                Brush(tone, 90), 1.f);
        }
        ItemAt(rt, it, x + SECTION_PAD_X, y, w - 2.f * SECTION_PAD_X, it.id.empty() ? id + L":i0" : it.id, false);
        return y + h;
    }

    // A line chart of b.spark (0..1) with its area, an optional dashed threshold, axis labels and a row of stats
    float SparkBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        y = HeaderLine(rt, b, x, y, w, id);
        constexpr float PLOT_H = 72.f;
        const D2D1_RECT_F plot = D2D1::RectF(x, y, x + w, y + PLOT_H);
        const COLORREF color = ToneColor(b.spark_tone);
        if (rt != nullptr)
        {
            rt->FillRectangle(D2D1::RectF(plot.left, plot.bottom - 1.f, plot.right, plot.bottom), Brush(m_pal.overlay, m_pal.line_alpha));
            const size_t n = b.spark.size();
            if (n >= 1 && m_factory)
            {
                const float step = n > 1 ? w / static_cast<float>(n - 1) : 0.f;
                auto pt = [&](size_t i) { return D2D1::Point2F(plot.left + step * static_cast<float>(i), plot.bottom - (std::min)(1.f, b.spark[i]) * (PLOT_H - 2.f)); };
                ComPtr<ID2D1PathGeometry> fill{}, line{};
                ComPtr<ID2D1GeometrySink> fs{}, ls{};
                if (SUCCEEDED(m_factory->CreatePathGeometry(&fill)) && SUCCEEDED(fill->Open(&fs)) && SUCCEEDED(m_factory->CreatePathGeometry(&line)) && SUCCEEDED(line->Open(&ls)))
                {
                    size_t i = 0;
                    while (i < n)
                    {
                        if (b.spark[i] < 0.f) { i++; continue; }
                        size_t end = i;
                        while (end < n && b.spark[end] >= 0.f)
                            end++;
                        const D2D1_POINT_2F start = pt(i);
                        fs->BeginFigure(D2D1::Point2F(start.x, plot.bottom), D2D1_FIGURE_BEGIN_FILLED);
                        fs->AddLine(start);
                        ls->BeginFigure(start, D2D1_FIGURE_BEGIN_HOLLOW);
                        for (size_t k = i + 1; k < end; k++)
                        {
                            fs->AddLine(pt(k));
                            ls->AddLine(pt(k));
                        }
                        if (end - i == 1)
                        {
                            fs->AddLine(D2D1::Point2F(start.x + 2.f, start.y));
                            ls->AddLine(D2D1::Point2F(start.x + 2.f, start.y));
                        }
                        fs->AddLine(D2D1::Point2F(end - i == 1 ? start.x + 2.f : pt(end - 1).x, plot.bottom));
                        fs->EndFigure(D2D1_FIGURE_END_CLOSED);
                        ls->EndFigure(D2D1_FIGURE_END_OPEN);
                        i = end;
                    }
                    if (SUCCEEDED(fs->Close()) && SUCCEEDED(ls->Close()))
                    {
                        rt->FillGeometry(fill.Get(), Brush(color, m_light ? 30 : 34));
                        rt->DrawGeometry(line.Get(), Brush(color), 2.f, m_round_stroke.Get());
                    }
                }
            }
            //The threshold over the area, so it shows across gaps too
            if (b.threshold >= 0.f)
            {
                const float ty = plot.bottom - b.threshold * PLOT_H;
                for (float dx = plot.left; dx < plot.right; dx += 7.f)
                    rt->FillRectangle(D2D1::RectF(dx, ty - 0.5f, (std::min)(plot.right, dx + 3.f), ty + 0.5f), Brush(ToneColor(Tone::Danger), 170));
            }
        }
        y = plot.bottom + 4.f;
        const float third = w / 3.f;
        Text(rt, TS_SMALL, b.spark_axis[0], x, y, third, m_pal.caps);
        Text(rt, TS_SMALL, b.spark_axis[1], x + third, y, third, b.axis_mid_tone == Tone::Muted ? m_pal.caps : ToneColor(b.axis_mid_tone), DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(rt, TS_SMALL, b.spark_axis[2], x + 2.f * third, y, third, m_pal.caps, DWRITE_TEXT_ALIGNMENT_TRAILING);
        y += TEXT_STYLES[TS_SMALL].box + 8.f;
        if (!b.stats.empty())
        {
            const float col_w = (w - 12.f * static_cast<float>(b.stats.size() - 1)) / static_cast<float>(b.stats.size());
            for (size_t i = 0; i < b.stats.size(); i++)
            {
                const float sx = x + static_cast<float>(i) * (col_w + 12.f);
                const SparkStat& s = b.stats[i];
                Text(rt, TS_SUBTITLE, s.key, sx, y, col_w, m_pal.subtitle);
                Text(rt, TS_CARD_TITLE, s.value, sx, y + 17.f, col_w, s.tone == Tone::Neutral ? m_pal.primary : ToneColor(s.tone));
                Hot& hot = AddHot(HotKind::Copy, D2D1::RectF(sx, y, sx + col_w, y + 37.f), true, id + L":st" + std::to_wstring(i));
                hot.name = s.key;
                hot.value = s.value;
                hot.copy_value = s.value;
                hot.copy_row = s.key + L": " + s.value;
            }
            y += 37.f;
        }
        return Footnote(rt, b.footnote, x, y, w);
    }

    // Column bars (Wi-Fi channels): one per entry, the highlighted one in the accent colour, labels under them
    float BarsBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        y = HeaderLine(rt, b, x, y, w, id);
        constexpr float PLOT_H = 72.f;
        const size_t n = b.column_bars.size();
        if (n > 0)
        {
            const float col = w / static_cast<float>(n);
            const float bar_w = (std::min)(14.f, col - 6.f);
            for (size_t i = 0; i < n; i++)
            {
                const ColumnBar& c = b.column_bars[i];
                const float cx = x + col * (static_cast<float>(i) + 0.5f);
                const float bh = (std::max)(3.f, (std::min)(1.f, c.value) * PLOT_H);
                const D2D1_RECT_F bar = D2D1::RectF(cx - bar_w / 2.f, y + PLOT_H - bh, cx + bar_w / 2.f, y + PLOT_H);
                if (rt != nullptr)
                    rt->FillRoundedRectangle(D2D1::RoundedRect(bar, 3.f, 3.f),
                        c.highlight ? Brush(m_pal.link) : Brush(m_pal.subtitle, c.value > 0.f ? static_cast<BYTE>(120) : static_cast<BYTE>(45)));
                Text(rt, c.highlight ? TS_CHIP : TS_SMALL, c.label, cx - col / 2.f, y + PLOT_H + 3.f, col, c.highlight ? m_pal.link : m_pal.caps, DWRITE_TEXT_ALIGNMENT_CENTER);
                if (!c.tip.empty())
                {
                    Hot& hot = AddHot(HotKind::Bar, D2D1::RectF(cx - col / 2.f, y, cx + col / 2.f, y + PLOT_H + 20.f), true, id + L":c" + std::to_wstring(i));
                    hot.name = c.label;
                    hot.tip = c.tip;
                    hot.copy_value = c.tip;
                    hot.copy_row = c.tip;
                    hot.focusable = false;
                }
            }
            y += PLOT_H + 3.f + TEXT_STYLES[TS_SMALL].box;
        }
        return Footnote(rt, b.footnote, x, y, w);
    }

    // One key / value row (or a hint / a skeleton). Returns the y under it.
    float RowAt(ID2D1RenderTarget* rt, const Row& row, float x, float y, float w, const std::wstring& id, size_t index, bool reserve_dot = false)
    {
        if (row.placeholder)
        {
            if (rt != nullptr)
            {
                const float line = 8.f, top = y + (ROW_HEIGHT - line) / 2.f;
                const float key_width = w * (0.42f + 0.08f * static_cast<float>(index % 2));
                ID2D1SolidColorBrush* brush = Brush(m_pal.overlay, m_pal.track_alpha);
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, top, x + key_width, top + line), line / 2.f, line / 2.f), brush);
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + w * 0.82f, top, x + w, top + line), line / 2.f, line / 2.f), brush);
            }
            return y + ROW_HEIGHT;
        }
        if (row.hint)
        {
            //A note wraps (up to 4 lines) so the whole reason is there
            const TextBox box = Text(rt, TS_HINT, row.key, x, y + 3.f, w, m_pal.subtitle, DWRITE_TEXT_ALIGNMENT_LEADING, false, 4);
            return y + (std::max)(ROW_HEIGHT, box.height + 6.f);
        }
        if (m_in_card && index > 0)
        {
            if (rt != nullptr)
                rt->FillRectangle(D2D1::RectF(x, y + 2.f, x + w, y + 3.f), Brush(m_pal.card_border));
            y += 5.f;
        }
        const float key_x = x + ((row.has_dot || reserve_dot) ? 14.f : 0.f);
        const float total = x + w - key_x;
        const float key_natural = NaturalWidth(TS_KEY, row.key);
        const float value_natural = NaturalWidth(TS_VALUE, row.value);
        float key_w = key_natural, value_w = value_natural;
        int lines = 1;
        if (key_natural + KEY_VALUE_GAP + value_natural > total)
        {
            //The value stays whole. On one line when the key can still show a useful part (its whole text is in the
            //tooltip); else it wraps beside a key that keeps at least 38 % of the row.
            const float min_key = (std::min)(key_natural, (std::max)(56.f, total * 0.3f));
            if (value_natural <= total - KEY_VALUE_GAP - min_key)
            {
                key_w = total - KEY_VALUE_GAP - value_natural;
            }
            else
            {
                key_w = (std::min)(key_natural, (std::max)(w * 0.38f, total - KEY_VALUE_GAP - value_natural));
                value_w = (std::max)(24.f, total - KEY_VALUE_GAP - key_w);
                lines = LineCount(TS_VALUE_WRAP, KeepUnits(row.value), value_w, 3);
            }
        }
        const float row_h = lines > 1 ? static_cast<float>(lines) * WRAP_LINE + 6.f : ROW_HEIGHT;
        float bottom = y + row_h;
        float bar_top = bottom;
        if (row.bar >= 0.f)
            bottom += 1.f + (row.main_bar ? MAIN_BAR_HEIGHT : BAR_HEIGHT) + 6.f;
        const D2D1_RECT_F rect = D2D1::RectF(x - ROW_BLEED, y, x + w + 12.f, bottom);
        Hot& hot = AddHot(HotKind::Copy, rect, true, id);
        hot.name = row.key;
        hot.value = row.value;
        hot.copy_value = row.copy.empty() ? row.value : row.copy;
        hot.copy_row = row.key + L": " + row.value;
        const bool hover = IsHover(id), focus = IsFocus(id), copied = (m_copied_id == id);
        const bool key_trimmed = key_natural > key_w + 0.5f;
        if (key_trimmed)
            hot.tip = row.key + L": " + row.value;
        if (rt != nullptr)
        {
            if (hover || copied)
                rt->FillRoundedRectangle(D2D1::RoundedRect(rect, 6.f, 6.f), Brush(m_pal.overlay, m_pal.hover_alpha));
            if (row.has_dot)
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 4.f, y + ROW_HEIGHT / 2.f), 4.f, 4.f), Brush(row.dot));
        }
        //Value stays right-aligned at x + w (no layout shift on hover/focus); copy glyph sits in the right padding
        const float value_right = x + w;
        if (lines > 1)
            Text(rt, TS_VALUE_WRAP, KeepUnits(row.value), value_right - value_w, y + 3.f, value_w, row.color, DWRITE_TEXT_ALIGNMENT_TRAILING, false, 3);
        else
            Text(rt, TS_VALUE, row.value, value_right - value_w - 1.f, y, value_w + 1.f, row.color, DWRITE_TEXT_ALIGNMENT_TRAILING);
        Text(rt, TS_KEY, row.key, key_x, lines > 1 ? y + (WRAP_LINE - ROW_HEIGHT) / 2.f + 3.f : y, key_w, m_pal.subtitle);
        if (rt != nullptr)
        {
            if ((hover || focus) && !copied)
            {
                //Left of the value text (balanced inside the row); in the right padding only when the key leaves no room
                const float value_left = value_right - (lines > 1 ? value_w : (std::min)(value_natural, value_w));
                float glyph_x = value_left - COPY_GLYPH_GAP;
                if (glyph_x - COPY_GLYPH_HALF < key_x + key_w + 4.f)
                    glyph_x = x + w + 10.f;
                Glyph(rt, GLYPH_COPY, glyph_x, y + (lines > 1 ? WRAP_LINE / 2.f + 3.f : ROW_HEIGHT / 2.f), m_pal.subtitle);
            }
            if (row.bar >= 0.f)
                DrawBar(rt, x, bar_top + 1.f, w, row.main_bar ? MAIN_BAR_HEIGHT : BAR_HEIGHT, row.bar, row.bar_color, row.main_bar);
            if (copied)
                CopiedChip(rt, x + w + 2.f, y + ROW_HEIGHT / 2.f);
            if (focus)
                FocusRing(rt, rect, 5.f);
        }
        return bottom;
    }

    float GraphBlock(ID2D1RenderTarget* rt, float x, float y, float w, const std::wstring& id)
    {
        const Model& m = m_model;
        //The scale's top value sits on its own strip above the plot, so the line never runs through it
        const float scale_strip = 14.f;
        const float title_h = 26.f;     //v1.3: the card's title row
        const float plot_h = GRAPH_PLOT - 8.f;
        const float h = GRAPH_PAD + title_h + scale_strip + plot_h + 6.f + GRAPH_LEGEND + GRAPH_PAD;
        const D2D1_RECT_F card = D2D1::RectF(x, y, x + w, y + h);
        const D2D1_RECT_F plot = D2D1::RectF(x + GRAPH_PAD, y + GRAPH_PAD + title_h + scale_strip, x + w - GRAPH_PAD, y + GRAPH_PAD + title_h + scale_strip + plot_h);
        Hot& hot = AddHot(HotKind::Copy, card, true, id);
        hot.name = m.graph_name;
        hot.value = m.graph_legend;
        hot.copy_value = m.graph_legend.empty() ? m.graph_name : m.graph_legend;
        hot.copy_row = m.graph_name + (m.graph_legend.empty() ? L"" : L": " + m.graph_legend);
        if (rt != nullptr)
        {
            Card(rt, card, IsHover(id));
            //Grid: the scale line, quarter lines and the base line
            for (int i = 0; i <= 3; i++)
            {
                const float gy = std::round(plot.top + (plot.bottom - plot.top) * static_cast<float>(i) / 4.f);
                rt->FillRectangle(D2D1::RectF(plot.left, gy, plot.right, gy + 1.f), Brush(m_pal.overlay, static_cast<BYTE>(m_pal.line_alpha / 2)));
            }
            rt->FillRectangle(D2D1::RectF(plot.left, plot.bottom - 1.f, plot.right, plot.bottom), Brush(m_pal.overlay, m_pal.line_alpha));
            DrawSeries(rt, plot);
            if (IsFocus(id))
                FocusRing(rt, card, CARD_RADIUS);
        }
        {
            std::wstring title;
            switch (m.device)
            {
            case DetailDevice::CPU: case DetailDevice::GPU: case DetailDevice::RAM: title = Tx(IDS_FLY_USAGE, L"Usage"); break;
            case DetailDevice::BOARD: case DetailDevice::DISK: title = Tx(IDS_FLY_TEMPERATURE, L"Temperature"); break;
            case DetailDevice::FAN: case DetailDevice::SENSOR: title = Tx(L"IDS_FLY_LIVE_TITLE", L"Live"); break;
            default: title = Tx(L"IDS_FLY_SPEED_TITLE", L"Speed"); break;
            }
            const float tx = x + GRAPH_PAD, tw = w - 2.f * GRAPH_PAD;
            Text(rt, TS_CARD_TITLE, title, tx, y + GRAPH_PAD + 2.f, tw / 2.f, m_pal.primary);
            if (!m.graph_span.empty())
                Text(rt, TS_CAPTION_NOTE, TxFormat(L"IDS_FLY_LAST_SPAN", L"Last <%1%>", { m.graph_span }), tx + tw / 2.f, y + GRAPH_PAD + 4.f, tw / 2.f, m_pal.caps, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        if (!m.graph_scale.empty())
            Text(rt, TS_SMALL, m.graph_scale, plot.left, plot.top - 16.f, (plot.right - plot.left) / 2.f, m_pal.caps);
        const float legend_y = plot.bottom + 6.f;
        //Keep the span label visible alongside the legend (shrink the legend slightly before ever dropping the span)
        const float plot_w = plot.right - plot.left;
        const float span_w = NaturalWidth(TS_SMALL, m.graph_span) + 1.f;
        const float legend_natural = NaturalWidth(TS_SMALL, m.graph_legend) + 1.f;
        const bool show_span = !m.graph_span.empty() && (plot_w - span_w - 8.f >= plot_w * 0.55f);
        const float legend_room = show_span ? plot_w - span_w - 8.f : plot_w;
        const float legend_scale = legend_natural > legend_room ? (std::max)(0.78f, legend_room / legend_natural) : 1.f;
        if (show_span)
            Text(rt, TS_SMALL, m.graph_span, plot.left, legend_y, span_w, m_pal.caps);
        const TextBox legend = Text(rt, TS_SMALL, m.graph_legend, plot.right - legend_room, legend_y, legend_room, m_pal.subtitle, DWRITE_TEXT_ALIGNMENT_TRAILING, false, 1, legend_scale);
        if (legend.trimmed || !show_span)
            hot.tip = m.graph_span + L" · " + m.graph_legend;
        return y + h;
    }

    float TilesBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        const size_t count = b.tiles.size();
        const size_t columns = (std::max)(static_cast<size_t>(1), (std::min)(count, static_cast<size_t>((std::max)(1, b.tile_columns))));
        const size_t rows = (count + columns - 1) / columns;
        //Every value whole: when one does not fit, the block's values share one smaller size (down to 14 px)
        float value_scale = 1.f;
        for (size_t i = 0; i < count; i++)
        {
            const size_t row = i / columns;
            const size_t in_row = (row + 1 < rows) ? columns : count - row * columns;
            const float tile_w = (w - TILE_GAP * static_cast<float>(in_row - 1)) / static_cast<float>(in_row);
            const Tile& tile = b.tiles[i];
            const float natural = NaturalWidth(TS_TILE_VALUE, tile.value, 1.f, UnitStart(tile.value));
            const float room = tile_w - 2.f * TILE_PAD_X;
            if (natural > room && natural > 0.f)
                value_scale = (std::min)(value_scale, room / natural);
        }
        value_scale = (std::max)(TILE_VALUE_MIN_SCALE, value_scale);
        for (size_t i = 0; i < count; i++)
        {
            const size_t row = i / columns, column = i % columns;
            const size_t in_row = (row + 1 < rows) ? columns : count - row * columns;     //the last row's tiles share its width
            const float tile_w = (w - TILE_GAP * static_cast<float>(in_row - 1)) / static_cast<float>(in_row);
            const float tx = x + static_cast<float>(column) * (tile_w + TILE_GAP);
            const float ty = y + static_cast<float>(row) * (TILE_HEIGHT + TILE_GAP);
            const Tile& tile = b.tiles[i];
            const D2D1_RECT_F rect = D2D1::RectF(tx, ty, tx + tile_w, ty + TILE_HEIGHT);
            const std::wstring tile_id = id + L"t" + std::to_wstring(i);
            Hot& hot = AddHot(HotKind::Copy, rect, true, tile_id);
            hot.name = tile.caption;
            hot.value = tile.value;
            hot.copy_value = tile.value;
            hot.copy_row = tile.caption + L": " + tile.value;
            const bool hover = IsHover(tile_id), copied = (m_copied_id == tile_id);
            float caption_x = tx + TILE_PAD_X;
            if (rt != nullptr)
            {
                Card(rt, rect, hover);
                if (tile.has_mark)      //the taskbar ring's arrow, at the caption's size
                    DrawArrow(rt, caption_x + 2.5f, ty + 9.f + TEXT_STYLES[TS_TILE_CAPTION].box / 2.f, 0.9f, tile.mark_up, tile.mark_color);
            }
            if (tile.has_mark)
                caption_x += 10.f;
            const float glyph_room = hover ? 18.f : 0.f;
            //Copied: the caption says so for a moment (a chip over the value would hide its unit)
            if (copied)
                Text(rt, TS_TILE_CAPTION, Tx(L"IDS_FLY_COPIED", L"Copied") + L" \x2713", caption_x, ty + 9.f, tx + tile_w - TILE_PAD_X - caption_x, m_pal.link);
            else
                Text(rt, TS_TILE_CAPTION, tile.caption, caption_x, ty + 9.f, tx + tile_w - TILE_PAD_X - caption_x - glyph_room, m_pal.subtitle);
            Text(rt, TS_TILE_VALUE, tile.value, tx + TILE_PAD_X, ty + 25.f, tile_w - 2.f * TILE_PAD_X + 1.f, tile.color,
                DWRITE_TEXT_ALIGNMENT_LEADING, false, 1, value_scale, UnitStart(tile.value), 255, tile.muted_unit ? m_pal.subtitle : CLR_INVALID);
            if (rt != nullptr)
            {
                if (hover && !copied)
                    Glyph(rt, GLYPH_COPY, tx + tile_w - 16.f, ty + 9.f + TEXT_STYLES[TS_TILE_CAPTION].box / 2.f, m_pal.subtitle);
                if (IsFocus(tile_id))
                    FocusRing(rt, rect, CARD_RADIUS);
            }
        }
        return y + static_cast<float>(rows) * TILE_HEIGHT + static_cast<float>(rows - 1) * TILE_GAP;
    }

    float HeatBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        y = CaptionLine(rt, b.caption, b.note, x, y, w);
        const int count = static_cast<int>(b.loads.size());
        const int max_columns = (std::max)(1, static_cast<int>((w + HEAT_GAP) / (HEAT_MIN_CELL + HEAT_GAP)));
        const int rows = (count + max_columns - 1) / max_columns;
        const int columns = (count + rows - 1) / rows;
        const float cell_w = (w - HEAT_GAP * static_cast<float>(columns - 1)) / static_cast<float>(columns);
        const float cell_h = rows > 4 ? 12.f : HEAT_CELL;
        std::wstring all;
        for (int i = 0; i < count; i++)
        {
            const float load = (std::max)(0.f, (std::min)(100.f, b.loads[static_cast<size_t>(i)]));
            const int row = i / columns, column = i % columns;
            const float cx = x + static_cast<float>(column) * (cell_w + HEAT_GAP);
            const float cy = y + static_cast<float>(row) * (cell_h + HEAT_GAP);
            const D2D1_RECT_F cell = D2D1::RectF(cx, cy, cx + cell_w, cy + cell_h);
            const std::wstring text = DetailFly::Fmt(L"T%d · %.0f%%", i, load);
            all += (i > 0 ? L", " : L"") + DetailFly::Fmt(L"T%d %.0f%%", i, load);
            Hot& hot = AddHot(HotKind::Bar, cell, true, id + L"c" + std::to_wstring(i));
            hot.tip = text;
            hot.copy_value = DetailFly::Fmt(L"%.0f%%", load);
            hot.copy_row = text;
            hot.focusable = false;
            if (rt != nullptr)
            {
                const float radius = (std::min)(3.f, cell_w / 2.f);
                rt->FillRoundedRectangle(D2D1::RoundedRect(cell, radius, radius), Brush(m_pal.overlay, m_pal.track_alpha));
                if (load >= 0.5f)
                {
                    const BYTE alpha = static_cast<BYTE>(70.f + 185.f * load / 100.f);
                    rt->FillRoundedRectangle(D2D1::RoundedRect(cell, radius, radius), Brush(CTaskBarModernLayout::UsageColor(static_cast<int>(std::lround(load)), m_light), alpha));
                }
                if (IsHover(hot.id))
                    rt->DrawRoundedRectangle(D2D1::RoundedRect(cell, radius, radius), Brush(m_pal.primary, 200), 1.2f);
            }
        }
        const float bottom = y + static_cast<float>(rows) * cell_h + static_cast<float>(rows - 1) * HEAT_GAP;
        //The whole strip, for the keyboard and screen readers
        Hot& hot = AddHot(HotKind::Copy, D2D1::RectF(x - ROW_BLEED, y - 2.f, x + w + ROW_BLEED, bottom + 2.f), true, id);
        hot.name = Tx(IDS_FLY_THREAD_LOADS, L"Thread loads");
        hot.value = all;
        hot.copy_value = all;
        hot.copy_row = hot.name + L": " + all;
        if (rt != nullptr && IsFocus(id))
            FocusRing(rt, hot.rect, 4.f);
        if (rt != nullptr && m_copied_id == id)
            CopiedChip(rt, x + w, y - CAPTION_HEIGHT);
        return bottom;
    }

    float TableBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        y = CaptionLine(rt, b.caption, b.note, x, y, w);
        const size_t columns = b.columns.size();
        //Fixed columns aligned flush with the section right edge (x + w); copy glyph sits in the right padding on hover
        std::vector<float> lefts(columns), widths(columns);
        float right = x + w;
        for (size_t c = columns; c-- > 1;)
        {
            widths[c] = (std::max)(b.columns[c].width, std::ceil(NaturalWidth(TS_CAPTION, Upper(b.columns[c].header))) + 2.f);   //never a cut header
            lefts[c] = right - widths[c];
            right = lefts[c] - TABLE_GAP;
        }
        if (columns > 0)
        {
            lefts[0] = x;
            widths[0] = (std::max)(40.f, right - x);
        }
        //Header
        for (size_t c = 0; c < columns; c++)
        {
            const TableColumn& column = b.columns[c];
            Text(rt, TS_CAPTION, Upper(column.header), lefts[c], y, widths[c], column.has_color ? column.header_color : m_pal.caps,
                c == 0 ? DWRITE_TEXT_ALIGNMENT_LEADING : DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        y += TABLE_HEAD;
        for (size_t r = 0; r < b.table.size(); r++)
        {
            const TableRow& row = b.table[r];
            const std::wstring row_id = id + L":" + (row.id.empty() ? std::to_wstring(r) : row.id);
            const D2D1_RECT_F rect = D2D1::RectF(x - ROW_BLEED, y, x + w + 12.f, y + TABLE_ROW);
            if (rt != nullptr)
                rt->FillRectangle(D2D1::RectF(x, y, x + w, y + 1.f), Brush(m_pal.overlay, m_pal.line_alpha));
            if (row.placeholder)
            {
                if (rt != nullptr)
                {
                    const float line = 8.f, top = y + (TABLE_ROW - line) / 2.f;
                    ID2D1SolidColorBrush* brush = Brush(m_pal.overlay, m_pal.track_alpha);
                    if (b.icons && columns > 0)
                    {
                        const float icon_top = y + (TABLE_ROW - APP_ICON) / 2.f;
                        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(lefts[0], icon_top, lefts[0] + APP_ICON, icon_top + APP_ICON), 4.f, 4.f), brush);
                    }
                    for (size_t c = 0; c < columns; c++)
                    {
                        const float indent = (c == 0 && b.icons) ? APP_ICON + APP_ICON_GAP : 0.f;
                        const float cw = c == 0 ? (widths[c] - indent) * (0.45f + 0.1f * static_cast<float>(r % 3)) : widths[c] * 0.6f;
                        const float cx = c == 0 ? lefts[c] + indent : lefts[c] + widths[c] - cw;
                        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx, top, cx + cw, top + line), line / 2.f, line / 2.f), brush);
                    }
                }
                y += TABLE_ROW;
                continue;
            }
            Hot& hot = AddHot(HotKind::Copy, rect, true, row_id);
            hot.name = row.cells.empty() ? std::wstring() : row.cells[0];
            hot.value = row.copy_row;
            hot.copy_value = row.copy_value;
            hot.copy_row = row.copy_row;
            const bool hover = IsHover(row_id), copied = (m_copied_id == row_id);
            if (rt != nullptr && (hover || copied))
                rt->FillRoundedRectangle(D2D1::RoundedRect(rect, 6.f, 6.f), Brush(m_pal.overlay, m_pal.hover_alpha));
            for (size_t c = 0; c < columns && c < row.cells.size(); c++)
            {
                if (c == 0)
                {
                    //The app's own icon before its name (the name then ends in "..." 24 DIP earlier)
                    const float indent = b.icons ? APP_ICON + APP_ICON_GAP : 0.f;
                    if (b.icons)
                        DrawAppIcon(rt, row.icon_path, lefts[c], y + (TABLE_ROW - APP_ICON) / 2.f);
                    const TextBox box = Text(rt, TS_CELL, row.cells[c], lefts[c] + indent, y, (std::max)(1.f, widths[c] - indent),
                        row.strong ? m_pal.primary : m_pal.subtitle);
                    if (box.trimmed)
                        hot.tip = row.cells[c];
                }
                else
                    Text(rt, TS_CELL_NUM, row.cells[c], lefts[c], y, widths[c], m_pal.primary, DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
            if (rt != nullptr)
            {
                if ((hover || IsFocus(row_id)) && !copied)
                {
                    float glyph_x = x + w + 10.f;
                    const size_t last = (std::min)(columns, row.cells.size());
                    if (last > 1)
                    {
                        const size_t c = last - 1;
                        const float text_w = (std::min)(widths[c], NaturalWidth(TS_CELL_NUM, row.cells[c]));
                        const float candidate = lefts[c] + widths[c] - text_w - COPY_GLYPH_GAP;
                        if (candidate - COPY_GLYPH_HALF >= lefts[c])
                            glyph_x = candidate;
                    }
                    Glyph(rt, GLYPH_COPY, glyph_x, y + TABLE_ROW / 2.f, m_pal.subtitle);
                }
                if (copied)
                    CopiedChip(rt, x + w + 2.f, y + TABLE_ROW / 2.f);
                if (IsFocus(row_id))
                    FocusRing(rt, rect, 5.f);
            }
            y += TABLE_ROW;
        }
        return y;
    }

    // TOP APPS: per application two lines (icon, name and total; "▼ down · ▲ up") over a thin share bar (its length:
    // the share of the largest app; its parts: download and upload in muted net colours), then the block's hints
    float AppsBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        y = CaptionLine(rt, b.caption, b.note, x, y, w);
        const float text_x = x + APP_ICON + APP_ICON_GAP;
        const float right = x + w;
        for (size_t i = 0; i < b.apps.size(); i++)
        {
            const AppRow& app = b.apps[i];
            const std::wstring row_id = id + L":" + app.id;
            const D2D1_RECT_F rect = D2D1::RectF(x - ROW_BLEED, y, right + ROW_BLEED, y + APP_ROW);
            Hot& hot = AddHot(HotKind::Copy, rect, true, row_id);
            hot.name = app.name;
            hot.value = app.copy_row;
            hot.copy_value = app.copy_value;
            hot.copy_row = app.copy_row;
            const bool hover = IsHover(row_id), focus = IsFocus(row_id), copied = (m_copied_id == row_id);
            if (rt != nullptr && (hover || copied))
                rt->FillRoundedRectangle(D2D1::RoundedRect(rect, 6.f, 6.f), Brush(m_pal.overlay, m_pal.hover_alpha));
            //Line 1: the icon, the name (ends in "..."), the total
            const float line1 = y + APP_LINE1;
            DrawAppIcon(rt, app.icon_path, x, line1 - APP_ICON / 2.f);
            const float total_w = NaturalWidth(TS_CELL_NUM, app.total) + 1.f;
            Text(rt, TS_CELL_NUM, app.total, right - total_w, line1 - TABLE_ROW / 2.f, total_w, m_pal.primary, DWRITE_TEXT_ALIGNMENT_TRAILING);
            const TextBox name = Text(rt, TS_CELL, app.name, text_x, line1 - TABLE_ROW / 2.f, (std::max)(1.f, right - total_w - 10.f - text_x), m_pal.primary);
            if (name.trimmed)
                hot.tip = app.name;
            //Line 2: download and upload (the marks in the net colours)
            const float line2 = y + APP_LINE2;
            Text(rt, TS_SMALL, app.detail, text_x, line2 - TEXT_STYLES[TS_SMALL].box / 2.f, right - text_x - 2.f * COPY_GLYPH_HALF - 4.f, m_pal.subtitle);
            if (rt != nullptr)
            {
                //The share bar: a faint track, the app's share of the largest one split into download and upload
                const float bar_top = y + APP_BAR_TOP;
                const D2D1_RECT_F track = D2D1::RectF(text_x, bar_top, right, bar_top + APP_BAR);
                rt->FillRoundedRectangle(D2D1::RoundedRect(track, APP_BAR / 2.f, APP_BAR / 2.f), Brush(m_pal.overlay, m_pal.track_alpha));
                const float filled = (right - text_x) * (std::max)(0.f, (std::min)(1.f, app.share));
                if (filled >= 1.f)
                {
                    //Download from the left, upload after it; the pair keeps the bar's rounded ends
                    const float split = text_x + filled * (1.f - (std::max)(0.f, (std::min)(1.f, app.up_share)));
                    const BYTE alpha = m_light ? 120 : 130;      //muted: the bar ranks, the ▼ / ▲ line has the numbers
                    const D2D1_ROUNDED_RECT fill = D2D1::RoundedRect(D2D1::RectF(text_x, bar_top, text_x + filled, bar_top + APP_BAR), APP_BAR / 2.f, APP_BAR / 2.f);
                    auto part = [&](float from, float to, COLORREF color)
                    {
                        if (to - from < 0.25f)
                            return;
                        rt->PushAxisAlignedClip(D2D1::RectF(from, bar_top - 1.f, to, bar_top + APP_BAR + 1.f), D2D1_ANTIALIAS_MODE_ALIASED);
                        rt->FillRoundedRectangle(fill, Brush(color, alpha));
                        rt->PopAxisAlignedClip();
                    };
                    part(text_x, split, b.down_bar);
                    part(split, text_x + filled, b.up_bar);
                }
                if ((hover || focus) && !copied)
                    Glyph(rt, GLYPH_COPY, right - COPY_GLYPH_HALF, line2, m_pal.subtitle);
                if (copied)
                    CopiedChip(rt, right + 2.f, line1);
                if (focus)
                    FocusRing(rt, rect, 5.f);
            }
            y += APP_ROW;
        }
        if (!b.rows.empty())
            y += 2.f;
        for (size_t r = 0; r < b.rows.size(); r++)
            y = RowAt(rt, b.rows[r], x, y, w, id + L"r" + std::to_wstring(r), r);
        return y;
    }

    float CoresBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        y = CaptionLine(rt, b.caption, b.note, x, y, w);
        const size_t count = b.cores.size();
        const size_t columns = (std::max)(static_cast<size_t>(1), (std::min)(static_cast<size_t>(4), static_cast<size_t>((w + CORE_GAP) / (CORE_MIN_WIDTH + CORE_GAP))));
        const float card_w = (w - CORE_GAP * static_cast<float>(columns - 1)) / static_cast<float>(columns);
        size_t max_threads = 1;
        for (const auto& core : b.cores)
            max_threads = (std::max)(max_threads, core.threads.size());
        const float card_h = CARD_PAD + CORE_HEADER + 4.f + static_cast<float>(max_threads) * CORE_THREAD_ROW + CARD_PAD - 2.f;
        const size_t rows = (count + columns - 1) / columns;
        for (size_t i = 0; i < count; i++)
        {
            const CoreCard& core = b.cores[i];
            const float cx = x + static_cast<float>(i % columns) * (card_w + CORE_GAP);
            const float cy = y + static_cast<float>(i / columns) * (card_h + CORE_GAP);
            const D2D1_RECT_F rect = D2D1::RectF(cx, cy, cx + card_w, cy + card_h);
            const std::wstring card_id = id + L"k" + std::to_wstring(i);
            std::wstring summary = core.name;
            if (!core.clock.empty())
                summary += L": " + core.clock;
            if (!core.temperature.empty())
                summary += (core.clock.empty() ? L": " : L", ") + core.temperature;
            std::wstring loads;
            for (const auto& thread : core.threads)
                loads += (loads.empty() ? L"" : L", ") + DetailFly::Fmt(L"T%d %.0f%%", thread.index, thread.load);
            Hot& hot = AddHot(HotKind::Copy, rect, true, card_id);
            hot.name = core.name;
            hot.value = (core.clock.empty() && core.temperature.empty() ? L"" : summary.substr(core.name.size() + 2) + L", ") + loads;
            hot.copy_value = loads;
            hot.copy_row = summary + (summary == core.name ? L": " : L" · ") + loads;
            const bool hover = IsHover(card_id), copied = (m_copied_id == card_id);
            if (rt != nullptr)
                Card(rt, rect, hover);
            //Header: the core's name on the left, clock and temperature on the right
            const float inner_x = cx + CARD_PAD + 2.f, inner_w = card_w - 2.f * CARD_PAD - 4.f;
            const float header_y = cy + CARD_PAD - 2.f;
            float right = inner_x + inner_w;
            if (!core.temperature.empty())
            {
                const float tw = NaturalWidth(TS_TILE_CAPTION, core.temperature) + 1.f;
                Text(rt, TS_TILE_CAPTION, core.temperature, right - tw, header_y + 2.f, tw, core.temperature_color);
                right -= tw;
                if (!core.clock.empty())
                {
                    Text(rt, TS_TILE_CAPTION, L" · ", right - 12.f, header_y + 2.f, 12.f, m_pal.caps, DWRITE_TEXT_ALIGNMENT_CENTER);
                    right -= 12.f;
                }
            }
            if (!core.clock.empty())
            {
                const float cw = NaturalWidth(TS_TILE_CAPTION, core.clock) + 1.f;
                Text(rt, TS_TILE_CAPTION, core.clock, right - cw, header_y + 2.f, cw, m_pal.subtitle);
                right -= cw;
            }
            Text(rt, TS_CARD_TITLE, core.name, inner_x, header_y, (std::max)(20.f, right - 6.f - inner_x), m_pal.primary);
            //A bar per thread
            float ty = header_y + CORE_HEADER + 4.f;
            for (const auto& thread : core.threads)
            {
                const float label_w = 30.f, value_w = 36.f;
                Text(rt, TS_SMALL, DetailFly::Fmt(L"T%d", thread.index), inner_x, ty, label_w, m_pal.caps);
                const float load = (std::max)(0.f, (std::min)(100.f, thread.load));
                Text(rt, TS_SMALL, DetailFly::Fmt(L"%.0f%%", load), inner_x + inner_w - value_w, ty, value_w, m_pal.primary, DWRITE_TEXT_ALIGNMENT_TRAILING);
                if (rt != nullptr)
                    DrawBar(rt, inner_x + label_w, ty + (CORE_THREAD_ROW - BAR_HEIGHT) / 2.f, inner_w - label_w - value_w - 6.f, BAR_HEIGHT, load / 100.f,
                        CTaskBarModernLayout::UsageColor(static_cast<int>(std::lround(load)), m_light), false);
                ty += CORE_THREAD_ROW;
            }
            if (rt != nullptr)
            {
                if (copied)
                    CopiedChip(rt, cx + card_w - 6.f, cy + card_h - 14.f);
                if (IsFocus(card_id))
                    FocusRing(rt, rect, CARD_RADIUS);
            }
        }
        return y + static_cast<float>(rows) * card_h + static_cast<float>(rows - 1) * CORE_GAP;
    }

    // The spring's progress (0 at the start, 1 at rest; slightly above 1 while it overshoots), `ms` after it started
    static float SpringProgress(float ms)
    {
        if (ms <= 0.f)
            return 0.f;
        if (ms >= SEG_SPRING_MS)
            return 1.f;
        const float t = ms / 1000.f;
        const float zeta = SEG_SPRING_DAMPING, omega = SEG_SPRING_OMEGA;
        const float omega_d = omega * std::sqrt(1.f - zeta * zeta);
        return 1.f - std::exp(-zeta * omega * t) * (std::cos(omega_d * t) + zeta * omega / omega_d * std::sin(omega_d * t));
    }

    // A segmented control: a rounded track (the Fluent subtle fill) and a thumb (the Fluent control fill with a hairline
    // stroke) behind the selected segment; hovered segments brighten. `which`: m_seg index; `owner`: what the control
    // belongs to (a different owner starts without an animation). Hots of `kind` named id_prefix + index.
    // A card / tile (SaaS look): a solid surface with a 1 px border; hover lifts both a little
    void Card(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, bool hover)
    {
        if (rt == nullptr)
            return;
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, CARD_RADIUS, CARD_RADIUS), Brush(hover ? MixColor(m_pal.card, m_pal.primary, 0.035f) : m_pal.card));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), CARD_RADIUS - 0.5f, CARD_RADIUS - 0.5f),
            Brush(hover ? MixColor(m_pal.card_border, m_pal.primary, 0.12f) : m_pal.card_border), 1.f);
    }

    void Segmented(ID2D1RenderTarget* rt, int which, int owner, HotKind kind, const wchar_t* id_prefix, const std::vector<std::wstring>& labels,
        int selected, float x, float y, float h, const std::vector<float>& widths, TextStyle style, TextStyle style_on, float track_radius,
        float thumb_radius, bool body, const COLORREF* dot_colors = nullptr, bool underline = false)
    {
        SegControl& c = m_seg[which];
        const size_t count = (std::min)(labels.size(), widths.size());
        c.track_x = x;
        c.segs.clear();
        float total = 2.f * TAB_INSET;
        for (size_t i = 0; i < count; i++)
        {
            c.segs.push_back({ total - TAB_INSET, widths[i] });
            total += widths[i];
        }
        const D2D1_RECT_F track = D2D1::RectF(x, y, x + total, y + h);
        if (rt != nullptr && underline)    //SaaS tabs: a hairline across the flyout under the row
            rt->FillRectangle(D2D1::RectF(0.f, y + h - 1.f, m_width, y + h), Brush(m_pal.card_border));
        else if (rt != nullptr)
        {
            //SaaS track: the subtle surface inside a 1 px border
            rt->FillRoundedRectangle(D2D1::RoundedRect(track, track_radius, track_radius), Brush(m_pal.footer));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(track.left + 0.5f, track.top + 0.5f, track.right - 0.5f, track.bottom - 0.5f),
                track_radius - 0.5f, track_radius - 0.5f), Brush(m_pal.card_border), 1.f);
        }
        const bool has_selection = selected >= 0 && static_cast<size_t>(selected) < count;
        if (rt != nullptr && has_selection)
        {
            if (c.owner != owner)
            {
                c.owner = owner;
                c.selected = -1;
                c.anim = false;
                c.drag = false;
            }
            const float target_x = c.segs[static_cast<size_t>(selected)].first;
            const float target_w = c.segs[static_cast<size_t>(selected)].second;
            if (c.selected != selected && !c.drag)
            {
                if (c.selected >= 0 && c.w > 0.f)
                {
                    //From where the thumb is now (also mid-spring or just released from a drag)
                    c.from_x = c.x;
                    c.from_w = c.w;
                    c.start = ::GetTickCount64();
                    c.anim = true;
                    if (Hwnd() != nullptr)
                        ::SetTimer(Hwnd(), TAB_ANIM_TIMER_ID, 10, nullptr);
                }
                else if (m_test_seg_ms >= 0.f && m_test_seg_from >= 0 && static_cast<size_t>(m_test_seg_from) < count && m_test_seg_from != selected)
                {
                    c.from_x = c.segs[static_cast<size_t>(m_test_seg_from)].first;
                    c.from_w = c.segs[static_cast<size_t>(m_test_seg_from)].second;
                    c.anim = true;
                }
                c.selected = selected;
            }
            float thumb_x = target_x, thumb_w = target_w;
            if (c.drag && c.moved)
            {
                thumb_x = c.drag_x;
            }
            else if (c.anim)
            {
                const float ms = m_test_seg_ms >= 0.f ? m_test_seg_ms : static_cast<float>(::GetTickCount64() - c.start);
                if (ms >= SEG_SPRING_MS && m_test_seg_ms < 0.f)
                    c.anim = false;
                const float p = SpringProgress(ms);
                thumb_x = c.from_x + (target_x - c.from_x) * p;
                thumb_w = c.from_w + (target_w - c.from_w) * p;
            }
            c.x = thumb_x;
            c.w = thumb_w;
            //Keep the thumb inside the track (the overshoot pushes it a little past the end segments)
            const float left = (std::max)(x + TAB_INSET, x + thumb_x);
            const float right = (std::min)(x + total - TAB_INSET, x + thumb_x + thumb_w);
            if (underline)
            {
                //The indicator: a 2 px accent bar under the selected tab's text (it springs like the thumb)
                const float l = x + thumb_x + UNDERLINE_INSET, r = x + thumb_x + thumb_w - UNDERLINE_INSET;
                if (r > l)
                    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(l, y + h - 2.f, r, y + h), 1.f, 1.f), Brush(m_pal.link));
            }
            else if (right > left)
            {
                const D2D1_ROUNDED_RECT thumb = D2D1::RoundedRect(D2D1::RectF(left, y + TAB_INSET, right, y + h - TAB_INSET), thumb_radius, thumb_radius);
                //SaaS look: a soft drop shadow lifts the thumb (a wide faint layer and a tight 1 px one)
                const BYTE sh_wide = m_light ? 10 : 50, sh_tight = m_light ? 14 : 70;
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left - 0.5f, y + TAB_INSET + 1.f, right + 0.5f, y + h - TAB_INSET + 2.f),
                    thumb_radius + 1.f, thumb_radius + 1.f), Brush(RGB(0, 0, 0), sh_wide));
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, y + TAB_INSET + 0.5f, right, y + h - TAB_INSET + 1.f), thumb_radius, thumb_radius),
                    Brush(RGB(0, 0, 0), sh_tight));
                rt->FillRoundedRectangle(thumb, Brush(m_pal.seg_on, m_pal.seg_on_alpha));
                //A 1 px border; in dark a lighter top edge catches the light (a raised key, not a flat Fluent thumb)
                const D2D1_ROUNDED_RECT stroke = D2D1::RoundedRect(D2D1::RectF(left + 0.5f, y + TAB_INSET + 0.5f, right - 0.5f, y + h - TAB_INSET - 0.5f),
                    thumb_radius - 0.5f, thumb_radius - 0.5f);
                rt->DrawRoundedRectangle(stroke, Brush(m_pal.overlay, m_light ? SEG_THUMB_STROKE_LIGHT : SEG_THUMB_STROKE_DARK), 1.f);
                if (!m_light && right - left > 2.f * thumb_radius)
                    rt->FillRectangle(D2D1::RectF(left + thumb_radius, y + TAB_INSET + 0.5f, right - thumb_radius, y + TAB_INSET + 1.5f), Brush(m_pal.overlay, 22));
            }
        }
        //Pointer-over levels: each segment fades towards its target (1 hovered, 0 not); the render test shows the end state
        if (c.hover.size() != count)
            c.hover.assign(count, 0.f);
        //(at rest, the last paint may be long ago: a fade that starts now advances by one frame)
        const ULONGLONG now = ::GetTickCount64();
        const float elapsed = c.hover_tick == 0 ? 0.f : static_cast<float>(now - c.hover_tick);
        const float step = m_test_render ? 1.f : (std::min)(1.f, (c.fading ? elapsed : (std::min)(elapsed, 16.f)) / SEG_HOVER_FADE_MS);
        if (rt != nullptr)
            c.hover_tick = now;
        bool fading = false;
        for (size_t i = 0; i < count; i++)
        {
            const bool on = static_cast<int>(i) == selected;
            const float sx = x + c.segs[i].first;
            const float sw = c.segs[i].second;
            const D2D1_RECT_F rect = D2D1::RectF(sx, y + TAB_INSET, (std::min)(sx + sw, x + total - TAB_INSET), y + h - TAB_INSET);
            Hot& hot = AddHot(kind, rect, body, id_prefix + std::to_wstring(i));
            hot.index = static_cast<int>(i);
            hot.name = labels[i];
            hot.value = on ? Tx(L"IDS_FLY_SELECTED", L"selected") : L"";
            const bool hover = (rt != nullptr) && IsHover(hot.id) && !c.drag && !on;
            float level = c.hover[i];
            if (rt != nullptr)
            {
                //A segment that became selected drops its hover at once (the thumb takes over)
                const float target = hover ? 1.f : 0.f;
                level = on ? 0.f : (level < target ? (std::min)(target, level + step) : (std::max)(target, level - step));
                c.hover[i] = level;
                fading = fading || std::fabs(level - target) > 0.001f;
            }
            if (rt != nullptr && level > 0.01f && !underline)
            {
                //No outline and no boxed pill: only a very faint wash under the text, lighter still while pressed
                const BYTE full = m_light ? SEG_HOVER_FILL_LIGHT : SEG_HOVER_FILL_DARK;
                const float pressed = (m_press_id == hot.id) ? 0.5f : 1.f;
                rt->FillRoundedRectangle(D2D1::RoundedRect(rect, thumb_radius, thumb_radius),
                    Brush(m_pal.overlay, static_cast<BYTE>(std::lround(static_cast<float>(full) * level * pressed))));
            }
            const TextStyleDef& def = TEXT_STYLES[on ? style_on : style];
            const COLORREF text_color = on ? m_pal.primary : MixColor(m_pal.subtitle, m_pal.primary, level);
            const float text_top = rect.top + (rect.bottom - rect.top - def.box) / 2.f;
            if (dot_colors != nullptr)
            {
                const float avail = (std::max)(0.f, (rect.right - sx) - 18.f);
                const float tw = (std::min)(NaturalWidth(on ? style_on : style, labels[i]), avail);
                const float cx = sx + (std::max)(4.f, ((rect.right - sx) - (6.f + 5.f + tw)) / 2.f);
                if (rt != nullptr)
                {
                    const float cy = (rect.top + rect.bottom) / 2.f;
                    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 3.f, cy), 3.f, 3.f), Brush(dot_colors[i]));
                }
                Text(rt, on ? style_on : style, labels[i], cx + 11.f, text_top, (std::max)(8.f, rect.right - (cx + 11.f) - 2.f),
                    text_color, DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            else
            {
                Text(rt, on ? style_on : style, labels[i], sx, text_top, rect.right - sx, text_color, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            if (rt != nullptr && IsFocus(hot.id))
                FocusRing(rt, rect, thumb_radius);
        }
        if (rt != nullptr && fading != c.fading)
        {
            c.fading = fading;
            if (fading && Hwnd() != nullptr && !m_test_render)
                ::SetTimer(Hwnd(), TAB_ANIM_TIMER_ID, 10, nullptr);
        }
    }

    // A press on the selected segment of a segmented control: the thumb can be dragged from here
    bool BeginSegDrag(const Hot* hit, CPoint point)
    {
        if (hit == nullptr || (hit->kind != HotKind::Tab && hit->kind != HotKind::Range && hit->kind != HotKind::Device))
            return false;
        const int which = hit->kind == HotKind::Tab ? 0 : (hit->kind == HotKind::Range ? 1 : 2);
        SegControl& c = m_seg[which];
        if (hit->index != c.selected || c.segs.empty())
            return false;
        c.drag = true;
        c.moved = false;
        c.anim = false;
        c.press_x = static_cast<float>(point.x) / m_scale;
        c.press_thumb = c.x;
        c.drag_x = c.x;
        m_seg_drag = which;
        ::SetCapture(Hwnd());
        return true;
    }

    void MoveSegDrag(CPoint point)
    {
        SegControl& c = m_seg[m_seg_drag];
        const float px = static_cast<float>(point.x) / m_scale;
        if (!c.moved && std::fabs(px - c.press_x) < SEG_DRAG_SLOP)
            return;
        c.moved = true;
        //The thumb follows the pointer, inside the track
        const float min_x = c.segs.front().first;
        const float max_x = c.segs.back().first + c.segs.back().second - c.w;
        c.drag_x = (std::max)(min_x, (std::min)(max_x, c.press_thumb + px - c.press_x));
        ::InvalidateRect(Hwnd(), nullptr, FALSE);
    }

    // Release: the nearest segment to the thumb's centre is selected and the thumb springs into it from where it was let go
    void EndSegDrag(bool cancel)
    {
        const int which = m_seg_drag;
        m_seg_drag = -1;
        if (which < 0)
            return;
        SegControl& c = m_seg[which];
        const bool moved = c.moved;
        c.drag = false;
        c.moved = false;
        if (::GetCapture() == Hwnd())
            ::ReleaseCapture();
        if (!moved)
            return;
        int nearest = c.selected;
        float best = 1e30f;
        const float centre = c.drag_x + c.w / 2.f;
        for (size_t i = 0; i < c.segs.size(); i++)
        {
            const float distance = std::fabs(c.segs[i].first + c.segs[i].second / 2.f - centre);
            if (distance < best)
            {
                best = distance;
                nearest = static_cast<int>(i);
            }
        }
        c.x = c.drag_x;
        if (cancel || nearest == c.selected)
        {
            //Back into its own segment
            c.from_x = c.x;
            c.from_w = c.w;
            c.start = ::GetTickCount64();
            c.anim = true;
            ::SetTimer(Hwnd(), TAB_ANIM_TIMER_ID, 10, nullptr);
            ::InvalidateRect(Hwnd(), nullptr, FALSE);
            return;
        }
        if (which == 0)
            SelectTab(nearest);
        else if (which == 1)
            SelectRange(nearest);
        else
            SelectDevice(nearest);
    }

    float ChartBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        y = CaptionLine(rt, b.caption, b.range_note, x, y, w);
        //Range switch: a small segmented control (the same control as the tab row)
        const float switch_h = CHART_SWITCH;
        std::vector<float> widths;
        for (const auto& range : b.ranges)
            widths.push_back(NaturalWidth(TS_TILE_CAPTION, range) + 20.f);
        Segmented(rt, 1, static_cast<int>(m_device) * 16 + 1, HotKind::Range, L"range", b.ranges, b.range, x, y, switch_h, widths, TS_TILE_CAPTION,
            TS_TILE_CAPTION, 6.f, 4.f, true);
        y += switch_h + 6.f;
        //The scale's top value on its own line, over the plot's top grid line
        if (!b.scale_text.empty())
            Text(rt, TS_SMALL, b.scale_text, x, y, w / 2.f, m_pal.caps);
        y += 16.f;
        //Plot: grid at half and full scale, stacked bars (download at the bottom, upload on top)
        const D2D1_RECT_F plot = D2D1::RectF(x, y, x + w, y + CHART_PLOT);
        if (rt != nullptr)
        {
            rt->FillRectangle(D2D1::RectF(plot.left, plot.top, plot.right, plot.top + 1.f), Brush(m_pal.overlay, static_cast<BYTE>(m_pal.line_alpha / 2)));
            const float mid = std::round((plot.top + plot.bottom) / 2.f);
            rt->FillRectangle(D2D1::RectF(plot.left, mid, plot.right, mid + 1.f), Brush(m_pal.overlay, static_cast<BYTE>(m_pal.line_alpha / 2)));
            rt->FillRectangle(D2D1::RectF(plot.left, plot.bottom - 1.f, plot.right, plot.bottom), Brush(m_pal.overlay, m_pal.line_alpha));
        }
        const size_t count = b.bars.size();
        const float gap = count > 20 ? 2.f : 4.f;
        const float bar_w = count > 0 ? (w - gap * static_cast<float>(count - 1)) / static_cast<float>(count) : 0.f;
        const float plot_h = CHART_PLOT - 2.f;
        for (size_t i = 0; i < count; i++)
        {
            const ChartBar& bar = b.bars[i];
            const float bx = x + static_cast<float>(i) * (bar_w + gap);
            const std::wstring bar_id = L"bar" + std::to_wstring(i);
            Hot& hot = AddHot(HotKind::Bar, D2D1::RectF(bx - gap / 2.f, plot.top, bx + bar_w + gap / 2.f, plot.bottom), true, bar_id);
            hot.tip = bar.readout;
            hot.copy_value = bar.readout;
            hot.copy_row = bar.readout;
            hot.focusable = false;
            if (rt == nullptr || b.scale <= 0.0)
                continue;
            const bool hover = IsHover(bar_id);
            const BYTE alpha = bar.current ? 150 : 255;
            float bottom = plot.bottom - 1.f;
            auto segment = [&](double amount, COLORREF color, BYTE a)
            {
                if (amount <= 0.0)
                    return;
                const float h = (std::max)(1.f, static_cast<float>(amount / b.scale) * plot_h);
                rt->FillRectangle(D2D1::RectF(bx, bottom - h, bx + bar_w, bottom), Brush(color, a));
                bottom -= h;
            };
            segment(bar.down, b.down_color, alpha);
            segment(bar.unsplit, m_pal.subtitle, static_cast<BYTE>(alpha / 2));
            segment(bar.up, b.up_color, alpha);
            if (hover)
                rt->DrawRectangle(D2D1::RectF(bx - 1.f, (std::min)(bottom, plot.bottom - 4.f) - 1.f, bx + bar_w + 1.f, plot.bottom), Brush(m_pal.primary, 200), 1.2f);
        }
        y = plot.bottom + 4.f;
        //Axis: first, middle and last bar
        const float third = w / 3.f;
        Text(rt, TS_SMALL, b.axis[0], x, y, third, m_pal.caps);
        Text(rt, TS_SMALL, b.axis[1], x + third, y, third, m_pal.caps, DWRITE_TEXT_ALIGNMENT_CENTER);
        Text(rt, TS_SMALL, b.axis[2], x + 2.f * third, y, third, m_pal.caps, DWRITE_TEXT_ALIGNMENT_TRAILING);
        y += 16.f + 6.f;
        //Legend and average
        float lx = x;
        auto legend = [&](const std::wstring& text, COLORREF color)
        {
            if (rt != nullptr)
                rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(lx, y + 4.f, lx + 9.f, y + 13.f), 2.f, 2.f), Brush(color));
            const float tw = NaturalWidth(TS_TILE_CAPTION, text) + 1.f;
            Text(rt, TS_TILE_CAPTION, text, lx + 14.f, y, tw, m_pal.subtitle);
            lx += 14.f + tw + 12.f;
        };
        legend(Tx(IDS_FLY_DOWNLOAD, L"Download"), b.down_color);
        legend(Tx(IDS_FLY_UPLOAD, L"Upload"), b.up_color);
        Text(rt, TS_TILE_CAPTION, b.average, lx, y, x + w - lx, m_pal.subtitle, DWRITE_TEXT_ALIGNMENT_TRAILING);
        //The whole chart as one copyable item for the keyboard: the average and the current bar
        const D2D1_RECT_F all = D2D1::RectF(x - ROW_BLEED, plot.top - 4.f, x + w + ROW_BLEED, y + 16.f);
        Hot& hot = AddHot(HotKind::Copy, all, true, id);
        hot.name = b.caption + L" (" + b.range_note + L")";
        hot.value = b.average + (count > 0 ? L". " + b.bars.back().readout : L"");
        hot.copy_value = count > 0 ? b.bars.back().readout : b.average;
        std::wstring every;
        for (const auto& bar : b.bars)
            every += bar.readout + L"\r\n";
        hot.copy_row = every;
        //It sits under the bars in the hit order: only the keyboard reaches it (the bars come first for the mouse)
        std::rotate(m_hots.rbegin(), m_hots.rbegin() + 1, m_hots.rbegin() + static_cast<std::ptrdiff_t>(count + 1));
        if (rt != nullptr && IsFocus(id))
            FocusRing(rt, all, 6.f);
        if (rt != nullptr && m_copied_id == id)
            CopiedChip(rt, x + w, plot.top + 12.f);
        return y + 16.f;
    }

    float CompositionBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        y = CaptionLine(rt, b.caption, b.note, x, y, w);
        double total = 0.0;
        for (const auto& part : b.parts)
            total += (std::max)(0.0, part.first);
        const float bar_h = 12.f;
        if (rt != nullptr && total > 0.0)
        {
            ComPtr<ID2D1RoundedRectangleGeometry> shape{};
            ComPtr<ID2D1Layer> layer{};
            const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + bar_h), bar_h / 2.f, bar_h / 2.f);
            if (SUCCEEDED(m_factory->CreateRoundedRectangleGeometry(rounded, &shape)) && SUCCEEDED(rt->CreateLayer(&layer)))
            {
                rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape.Get()), layer.Get());
                float px = x;
                for (const auto& part : b.parts)
                {
                    const float pw = static_cast<float>((std::max)(0.0, part.first) / total) * w;
                    rt->FillRectangle(D2D1::RectF(px, y, px + pw, y + bar_h), Brush(part.second));
                    //A 1 px gap between the parts
                    px += pw;
                    if (px < x + w - 1.f)
                        rt->FillRectangle(D2D1::RectF(px - 0.5f, y, px + 0.5f, y + bar_h), Brush(m_pal.background));
                }
                rt->PopLayer();
            }
        }
        y += bar_h + 8.f;
        //Legend: two columns of rows when each has room for "Modified  1.2 GB", else one
        const float half = (w - 2.f * KEY_VALUE_GAP) / 2.f;
        const size_t columns = half >= 160.f ? 2 : 1;
        const float column_w = columns == 2 ? half : w;
        float bottom = y;
        float row_y[2]{ y, y };
        for (size_t r = 0; r < b.rows.size(); r++)
        {
            const size_t column = r % columns;
            const float rx = x + static_cast<float>(column) * (half + 2.f * KEY_VALUE_GAP);
            row_y[column] = RowAt(rt, b.rows[r], rx, row_y[column], column_w, id + L"r" + std::to_wstring(r), r);
            bottom = (std::max)(bottom, row_y[column]);
            if (column + 1 == columns)
                row_y[0] = row_y[1] = (std::max)(row_y[0], columns == 2 ? row_y[1] : row_y[0]);
        }
        return bottom;
    }

    // The rows of a card, in two columns when the card is wide (the first half on the left). Returns the y under them.
    float CardRows(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        const bool split = w >= 440.f && b.rows.size() >= 4;
        if (!split)
        {
            for (size_t r = 0; r < b.rows.size(); r++)
                y = RowAt(rt, b.rows[r], x, y, w, id + L"r" + std::to_wstring(r), r);
            return y;
        }
        const float half = (w - 2.f * COLUMN_GAP) / 2.f;
        const size_t first_half = (b.rows.size() + 1) / 2;
        float ly = y, ry = y;
        for (size_t r = 0; r < b.rows.size(); r++)
        {
            if (r < first_half)
                ly = RowAt(rt, b.rows[r], x, ly, half, id + L"r" + std::to_wstring(r), r);
            else
                ry = RowAt(rt, b.rows[r], x + half + 2.f * COLUMN_GAP, ry, half, id + L"r" + std::to_wstring(r), r);
        }
        if (rt != nullptr)      //a hairline between the columns
            rt->FillRectangle(D2D1::RectF(x + half + COLUMN_GAP - 0.5f, y + 4.f, x + half + COLUMN_GAP + 0.5f, (std::max)(ly, ry) - 4.f),
                Brush(m_pal.overlay, m_pal.line_alpha));
        return (std::max)(ly, ry);
    }

    float CardBlock(ID2D1RenderTarget* rt, const Block& b, float x, float y, float w, const std::wstring& id)
    {
        //Card blocks: `note` is a group caption over the card (the first of a list), `caption` the card's title
        if (!b.note.empty())
            y = CaptionLine(rt, b.note, L"", x, y, w);
        const std::wstring card_id = b.id.empty() ? id : b.id;
        const bool expanded = !b.collapsible || b.expanded;
        //Measure the rows first (the card's background goes under them)
        float rows_h = 0.f;
        if (expanded && !b.rows.empty())
        {
            std::vector<Hot> saved;
            saved.swap(m_hots);
            const float ry = CardRows(nullptr, b, x + CARD_INNER, 0.f, w - 2.f * CARD_INNER, L"");
            m_hots.swap(saved);
            rows_h = ry + 4.f;
        }
        const float h = CARD_TITLE + rows_h;
        const D2D1_RECT_F card = D2D1::RectF(x, y, x + w, y + h);
        const D2D1_RECT_F title = D2D1::RectF(x, y, x + w, y + CARD_TITLE);
        if (rt != nullptr)
            Card(rt, card, false);
        if (b.collapsible)
        {
            Hot& hot = AddHot(HotKind::Toggle, title, true, card_id);
            hot.name = b.caption + (b.badge.empty() ? L"" : L" · " + b.badge);
            hot.value = expanded ? Tx(L"IDS_FLY_EXPANDED", L"expanded") : Tx(L"IDS_FLY_COLLAPSED", L"collapsed");
            if (rt != nullptr && IsHover(card_id))
                rt->FillRoundedRectangle(D2D1::RoundedRect(title, CARD_RADIUS, CARD_RADIUS), Brush(m_pal.overlay, m_pal.hover_alpha));
            if (rt != nullptr && IsFocus(card_id))
                FocusRing(rt, title, CARD_RADIUS);
        }
        float tx = x + CARD_INNER;
        const bool icon = CheckitIconFont::HasGlyph(b.icon);
        if (icon)
        {
            Glyph(rt, b.icon, tx + 8.f, y + CARD_TITLE / 2.f, m_pal.subtitle, true);
            tx += 24.f;
        }
        float right = x + w - CARD_INNER;
        if (b.collapsible)
        {
            const wchar_t chev = expanded ? GLYPH_CHEVRON_DOWN : GLYPH_CHEVRON_RIGHT;
            if (CheckitIconFont::HasGlyph(chev))
                Glyph(rt, chev, right - 6.f, y + CARD_TITLE / 2.f, m_pal.subtitle);
            else
                DrawVectorChevron(rt, right - 6.f, y + CARD_TITLE / 2.f, m_pal.subtitle, expanded);
            right -= 20.f;
        }
        if (!b.badge.empty() && b.badge_temperature)
        {
            //A reading on the title (a module's temperature): a thermometer and the value in its heat colour, a copy
            //target like every value (hover wash, copy glyph left of it, "Copied" chip, focus ring)
            const float cy = y + CARD_TITLE / 2.f;
            const float bw = (std::min)(NaturalWidth(TS_VALUE, b.badge) + 1.f, (right - tx) * 0.5f);
            const float bx = right - bw;
            const float thermo_x = bx - 8.f;
            const std::wstring badge_id = card_id + L":badge";
            const D2D1_RECT_F area = D2D1::RectF(thermo_x - 8.f, cy - 12.f, right + 6.f, cy + 12.f);
            Hot& hot = AddHot(HotKind::Copy, area, true, badge_id);
            hot.name = b.caption + L" · " + Tx(IDS_FLY_TEMPERATURE, L"Temperature");
            hot.value = b.badge;
            hot.copy_value = b.badge;
            hot.copy_row = hot.name + L": " + b.badge;
            const bool hover = IsHover(badge_id), copied = (m_copied_id == badge_id);
            if (rt != nullptr && (hover || copied))
                rt->FillRoundedRectangle(D2D1::RoundedRect(area, 6.f, 6.f), Brush(m_pal.overlay, m_pal.hover_alpha));
            DrawVectorThermometer(rt, thermo_x, cy, b.badge_color);
            Text(rt, TS_VALUE, b.badge, bx, cy - ROW_HEIGHT / 2.f, bw, b.badge_color, DWRITE_TEXT_ALIGNMENT_TRAILING);
            if (rt != nullptr)
            {
                if ((hover || IsFocus(badge_id)) && !copied)
                    Glyph(rt, GLYPH_COPY, area.left - COPY_GLYPH_HALF - 4.f, cy, m_pal.subtitle);
                if (copied)
                    CopiedChip(rt, right + 2.f, cy);
                if (IsFocus(badge_id))
                    FocusRing(rt, area, 5.f);
            }
            right = area.left - 2.f * COPY_GLYPH_HALF - 8.f;     //room for the copy glyph: the title never shifts on hover
        }
        else if (!b.badge.empty())
        {
            const float bw = (std::min)(NaturalWidth(TS_FOOTER, b.badge) + 1.f, (right - tx) * 0.55f);
            Text(rt, TS_FOOTER, b.badge, right - bw, y + (CARD_TITLE - 16.f) / 2.f, bw, m_pal.subtitle, DWRITE_TEXT_ALIGNMENT_TRAILING);
            right -= bw + 10.f;
        }
        Text(rt, TS_CARD_TITLE, b.caption, tx, y + (CARD_TITLE - 20.f) / 2.f, (std::max)(20.f, right - tx), m_pal.primary);
        if (expanded)
        {
            if (rt != nullptr && !b.rows.empty())
                rt->FillRectangle(D2D1::RectF(x + CARD_INNER, y + CARD_TITLE - 1.f, x + w - CARD_INNER, y + CARD_TITLE), Brush(m_pal.overlay, m_pal.line_alpha));
            CardRows(rt, b, x + CARD_INNER, y + CARD_TITLE, w - 2.f * CARD_INNER, card_id);
        }
        return y + h;
    }

    /////////////////////////////////////////////////////////////////////////
    // Accessibility

    void PublishAccessibility()
    {
        m_uia_items.clear();
        m_full_text.clear();
        auto add_text = [&](const std::wstring& name, const std::wstring& value)
        {
            if (name.empty() && value.empty())
                return;
            if (!m_full_text.empty())
                m_full_text += L". ";
            m_full_text += value.empty() ? name : (name.empty() ? value : name + L": " + value);
        };
        {
            UiaMetricItem header;
            header.id = L"header";
            header.name = m_model.name;
            header.value = m_model.subtitle;
            header.rect = RECT{ 0, 0, static_cast<LONG>(m_width * m_scale), static_cast<LONG>(m_body_top * m_scale) };
            m_uia_items.push_back(std::move(header));
            add_text(m_model.title, m_model.subtitle);
        }
        int texts = 0;
        for (const Hot& hot : m_hots)
        {
            if (hot.kind == HotKind::Thumb || hot.kind == HotKind::Bar)
                continue;
            UiaMetricItem item;
            item.id = hot.id;
            item.name = hot.name;
            item.value = hot.kind == HotKind::Tab || hot.kind == HotKind::Range || hot.kind == HotKind::Toggle ? hot.value : hot.value;
            const D2D1_RECT_F rect = WindowRect(hot);
            item.rect = RECT{ static_cast<LONG>(std::floor(rect.left * m_scale)), static_cast<LONG>(std::floor(rect.top * m_scale)),
                static_cast<LONG>(std::ceil(rect.right * m_scale)), static_cast<LONG>(std::ceil(rect.bottom * m_scale)) };
            item.link = (hot.kind == HotKind::Link);
            item.focusable = hot.focusable;
            item.focused = (hot.id == m_focus_id && !m_focus_id.empty());
            switch (hot.kind)
            {
            case HotKind::Device:
            case HotKind::Tab: item.control_type = UIA_TabItemControlTypeId; break;
            case HotKind::Range: item.control_type = UIA_RadioButtonControlTypeId; break;
            case HotKind::Pin:
            case HotKind::Settings:
            case HotKind::Report:
            case HotKind::Toggle:
            case HotKind::Action: item.control_type = UIA_ButtonControlTypeId; break;
            case HotKind::Command: item.control_type = UIA_ButtonControlTypeId; break;
            case HotKind::Menu: item.control_type = UIA_MenuItemControlTypeId; break;
            case HotKind::Copy: item.control_type = UIA_ListItemControlTypeId; break;
            default: break;
            }
            if (hot.kind == HotKind::Copy && texts++ < 80)
                add_text(hot.name, hot.value);
            m_uia_items.push_back(std::move(item));
        }
        if (!m_model.footer.empty())
            add_text(m_model.footer, L"");
        if (m_uia != nullptr)
        {
            m_uia->SetDescription(m_full_text);
            m_uia->UpdateItems(std::vector<UiaMetricItem>(m_uia_items));
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Input

    // The topmost region under a window point (DIP); body regions only inside the visible body
    const Hot* HitTest(float x, float y) const
    {
        for (auto it = m_hots.rbegin(); it != m_hots.rend(); ++it)
        {
            const Hot& hot = *it;
            if (m_menu_open && hot.kind != HotKind::Menu)
                return nullptr;     //the menu is modal: outside it nothing reacts
            if (hot.body && (y < m_body_top || y >= m_body_top + m_view_height))
                continue;
            const D2D1_RECT_F r = WindowRect(hot);
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom)
                return &hot;
        }
        return nullptr;
    }

    const Hot* HitTest(CPoint point) const
    {
        return HitTest(static_cast<float>(point.x) / m_scale, static_cast<float>(point.y) / m_scale);
    }

    void Invalidate()
    {
        ::InvalidateRect(Hwnd(), nullptr, FALSE);
    }

    void OnMouseMove(CPoint point)
    {
        if (m_seg_drag >= 0)
        {
            MoveSegDrag(point);
            return;
        }
        if (!m_tracking_mouse)
        {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, Hwnd(), 0 };
            m_tracking_mouse = (::TrackMouseEvent(&tme) != FALSE);
        }
        const float y = static_cast<float>(point.y) / m_scale;
        if (m_dragging)
        {
            const float track = m_view_height - 8.f;
            const float thumb_h = (std::max)(28.f, track * m_view_height / (std::max)(1.f, m_body_height));
            const float range = (std::max)(1.f, track - thumb_h);
            ScrollTo(m_drag_start_scroll + (y - m_drag_start_y) * (m_body_height - m_view_height) / range);
            return;
        }
        if (m_menu_open)
        {
            const Hot* hit = HitTest(point);
            const int hover = (hit != nullptr && hit->kind == HotKind::Menu) ? hit->index : -1;
            if (hover != m_menu_hover && hover >= 0)
            {
                m_menu_hover = hover;
                Invalidate();
            }
            return;
        }
        const Hot* hit = HitTest(point);
        const std::wstring id = hit != nullptr ? hit->id : std::wstring();
        if (id != m_hover_id)
        {
            m_hover_id = id;
            Invalidate();
        }
    }

    void OnMouseLeave()
    {
        m_tracking_mouse = false;
        if (!m_hover_id.empty() && !m_dragging)
        {
            m_hover_id.clear();
            Invalidate();
        }
    }

    void OnLButtonDown(CPoint point)
    {
        m_focus_visible = false;
        const Hot* hit = HitTest(point);
        if (m_menu_open && hit == nullptr)
        {
            CloseMenu();
            m_press_id.clear();
            return;
        }
        m_press_id = hit != nullptr ? hit->id : std::wstring();
        if (hit != nullptr && (hit->kind == HotKind::Pin || hit->kind == HotKind::Settings))
            Invalidate();       //the header buttons' pressed look
        if (BeginSegDrag(hit, point))
        {
            Invalidate();
            return;
        }
        if (hit != nullptr && (hit->kind == HotKind::Tab || hit->kind == HotKind::Range || hit->kind == HotKind::Device))
            Invalidate();       //the segment's pressed look
        if (hit != nullptr && hit->kind == HotKind::Thumb)
        {
            m_dragging = true;
            m_drag_start_y = static_cast<float>(point.y) / m_scale;
            m_drag_start_scroll = m_scroll;
            ::SetCapture(Hwnd());
            Invalidate();
        }
        //(No scroll bar, so no track to page with: the wheel, the touchpad and the keyboard scroll the body)
    }

    void OnLButtonUp(CPoint point)
    {
        if (m_seg_drag >= 0)
        {
            const bool moved = m_seg[m_seg_drag].moved;
            EndSegDrag(false);
            if (moved)
            {
                m_press_id.clear();
                Invalidate();
                return;
            }
        }
        if (m_dragging)
        {
            m_dragging = false;
            if (::GetCapture() == Hwnd())
                ::ReleaseCapture();
            Invalidate();
            return;
        }
        const Hot* hit = HitTest(point);
        if (hit != nullptr && hit->id == m_press_id)
        {
            const Hot target = *hit;
            Activate(target);
        }
        if (!m_press_id.empty())
            Invalidate();
        m_press_id.clear();
    }

    void OnRButtonUp(CPoint point)
    {
        if (m_menu_open)
        {
            CloseMenu();
            return;
        }
        const Hot* hit = HitTest(point);
        const Hot* target = (hit != nullptr && (hit->kind == HotKind::Copy || hit->kind == HotKind::Bar)) ? hit : nullptr;
        Hot copy;
        if (target != nullptr)
            copy = *target;
        OpenMenu(D2D1::Point2F(static_cast<float>(point.x) / m_scale, static_cast<float>(point.y) / m_scale), target != nullptr ? &copy : nullptr);
        Invalidate();
    }

    void OnWheel(short delta)
    {
        if (m_menu_open)
            CloseMenu();
        ScrollBy(-static_cast<float>(delta) / static_cast<float>(WHEEL_DELTA) * WHEEL_STEP);
    }

    void ScrollTo(float scroll)
    {
        const float clamped = (std::max)(0.f, (std::min)(scroll, m_body_height - m_view_height));
        if (std::fabs(clamped - m_scroll) < 0.01f)
            return;
        m_scroll = clamped;
        //Regions under the mouse moved: rebuild them, then find what is under the cursor now
        Measure();
        POINT cursor{};
        ::GetCursorPos(&cursor);
        ::ScreenToClient(Hwnd(), &cursor);
        if (!m_dragging)
        {
            const Hot* hit = HitTest(CPoint(cursor));
            m_hover_id = hit != nullptr ? hit->id : std::wstring();
        }
        PublishAccessibility();
        Invalidate();
    }

    void ScrollBy(float delta) { ScrollTo(m_scroll + delta); }

    void ScrollIntoView(const Hot& hot)
    {
        if (!hot.body)
            return;
        const float margin = 8.f;
        if (hot.rect.top - margin < m_scroll)
            ScrollTo(hot.rect.top - margin);
        else if (hot.rect.bottom + margin > m_scroll + m_view_height)
            ScrollTo(hot.rect.bottom + margin - m_view_height);
    }

    void CopyText(const std::wstring& text, const std::wstring& chip_id)
    {
        if (text.empty())
            return;
        if (!CCommon::CopyStringToClipboard(text))
            return;
        ShowCopied(chip_id, text);
    }

    void ShowCopied(const std::wstring& chip_id, const std::wstring& text)
    {
        m_copied_id = chip_id;
        ::SetTimer(Hwnd(), COPIED_TIMER_ID, COPIED_MS, nullptr);
        Invalidate();
        if (m_uia != nullptr)
        {
            const std::wstring said = Tx(L"IDS_FLY_COPIED", L"Copied") + L": " + (text.size() > 200 ? text.substr(0, 200) + L"…" : text);
            m_uia->Announce(said.c_str(), L"CheckIT.Details.Copied", true);
        }
    }

    void CopyReport()
    {
        //(NET: TOP APPS of the period the Usage tab shows)
        if (CopyDetailReport(m_device, s_chart_range))
            ShowCopied(L"report", Tx(IDS_COPY_REPORT, L"Copy report"));
    }

    void TogglePin()
    {
        m_pinned = !m_pinned;
        Relayout();
        if (m_uia != nullptr)
            m_uia->Announce(m_pinned ? Tx(L"IDS_FLY_PINNED", L"Pinned: stays open until Esc or the ring is clicked").c_str()
                : Tx(L"IDS_FLY_UNPINNED", L"Unpinned").c_str(), L"CheckIT.Details.Pin", false);
    }

    void Activate(const Hot& hot)
    {
        switch (hot.kind)
        {
        case HotKind::Copy:
        case HotKind::Bar:
            CopyText(hot.copy_value, hot.id);
            break;
        case HotKind::Device: SelectDevice(hot.index); break;
        case HotKind::Tab: SelectTab(hot.index); break;
        case HotKind::Range: SelectRange(hot.index); break;
        case HotKind::Pin: TogglePin(); break;
        case HotKind::Settings: OpenSettings(); break;
        case HotKind::Report: CopyReport(); break;
        case HotKind::Link: ActivateLink(); break;
        case HotKind::Toggle:
        {
            bool expanded = true;
            for (const auto* list : { &m_model.top, &m_model.left, &m_model.right, &m_model.bottom })
            {
                for (const auto& block : *list)
                {
                    if (block.kind == BlockKind::Card && block.id == hot.id)
                        expanded = block.expanded;
                }
            }
            m_expanded[hot.id] = !expanded;
            Relayout();
            break;
        }
        case HotKind::Menu: RunMenu(hot.index); break;
        case HotKind::Action: ActivateAction(hot.action); break;
        case HotKind::Command: RunCommand(hot.command); break;
        default: break;
        }
    }

    // The gear: CheckIT's settings at this flyout's page (NET: Network & usage; the ring devices: Rings & layout, where
    // their colours, labels and sensors are). Posted to the main dialog like the other commands of the flyout, which
    // opens the settings app (CTrafficMonitorDlg::OpenSettingsApp) or, without it, the settings window.
    void OpenSettings()
    {
        const UINT command = (m_device == DetailDevice::NET) ? ID_OPEN_NETWORK_SETTINGS : ID_OPEN_RINGS_SETTINGS;
        if (!m_pinned)
            Hide(false);
        if (theApp.m_pMainWnd != nullptr)
            theApp.m_pMainWnd->PostMessage(WM_COMMAND, command, 0);
    }

    void ActivateAction(EmptyAction action)
    {
        Hide(false);
        switch (action)
        {
        case EmptyAction::RestartAdmin:
        {
            wchar_t exe_path[MAX_PATH]{};
            if (::GetModuleFileNameW(nullptr, exe_path, static_cast<DWORD>(_countof(exe_path))) > 0)
            {
                HINSTANCE started = ::ShellExecuteW(nullptr, L"runas", exe_path, L"--after-restart", nullptr, SW_SHOWNORMAL);
                if (reinterpret_cast<INT_PTR>(started) > 32 && theApp.m_pMainWnd != nullptr)
                    theApp.m_pMainWnd->PostMessage(WM_COMMAND, ID_APP_EXIT, 0);
            }
            break;
        }
        case EmptyAction::OpenRingsSettings:
            if (theApp.m_pMainWnd != nullptr)
                theApp.m_pMainWnd->PostMessage(WM_COMMAND, ID_OPEN_RINGS_SETTINGS, 0);
            break;
        default:
            break;
        }
    }

    void ActivateLink()
    {
        const LinkAction action = m_model.link_action;
        const std::wstring uri = m_model.link_uri;
        Hide(false);
        switch (action)
        {
        case LINK_TASK_MANAGER:
            ::ShellExecuteW(nullptr, L"open", (theApp.m_system_dir + L"\\Taskmgr.exe").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case LINK_GRAPHICS_SETTINGS:
            ::ShellExecuteW(nullptr, L"open", L"ms-settings:display-advancedgraphics", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case LINK_NETWORK_SETTINGS:
            ::ShellExecuteW(nullptr, L"open", L"ms-settings:network-status", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case LINK_URI:
            if (!uri.empty())
                ::ShellExecuteW(nullptr, L"open", uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case LINK_TRAFFIC_HISTORY:
            if (theApp.m_pMainWnd != nullptr)
                theApp.m_pMainWnd->PostMessage(WM_COMMAND, ID_TRAFFIC_HISTORY, 0);
            break;
        default:
            break;
        }
    }

    // The focusable regions in tab order
    std::vector<const Hot*> Focusables(bool rows_only) const
    {
        std::vector<const Hot*> list;
        for (const Hot& hot : m_hots)
        {
            if (!hot.focusable || hot.kind == HotKind::Menu || hot.kind == HotKind::Thumb || hot.kind == HotKind::Bar)
                continue;
            if (rows_only && hot.kind != HotKind::Copy)
                continue;
            list.push_back(&hot);
        }
        //Tab order: tabs, the body (top to bottom, left column before right), the pin, the footer
        std::stable_sort(list.begin(), list.end(), [](const Hot* a, const Hot* b)
        {
            auto rank = [](const Hot* h)
            {
                switch (h->kind)
                {
                case HotKind::Device: return -2;
                case HotKind::Tab: return 0;
                case HotKind::Settings:     //the gear, then the pin (their order in m_hots)
                case HotKind::Pin: return 3;
                case HotKind::Report: return 4;
                case HotKind::Link: return 5;
                default: return h->body ? 1 : -1;      //the hardware name first
                }
            };
            return rank(a) < rank(b);
        });
        return list;
    }

    void SetFocusId(const std::wstring& id, bool visible)
    {
        m_focus_id = id;
        m_focus_visible = visible;
        const Hot* hot = FindHot(id);
        if (hot != nullptr)
            ScrollIntoView(*hot);
        PublishAccessibility();
        if (m_uia != nullptr && !id.empty())
            m_uia->RaiseFocusChanged(id);
        Invalidate();
    }

    void MoveFocus(int step, bool rows_only)
    {
        const std::vector<const Hot*> list = Focusables(rows_only);
        if (list.empty())
            return;
        int current = -1;
        for (size_t i = 0; i < list.size(); i++)
        {
            if (list[i]->id == m_focus_id)
                current = static_cast<int>(i);
        }
        const int count = static_cast<int>(list.size());
        int next;
        if (current < 0)
            next = step > 0 ? 0 : count - 1;
        else if (rows_only)
            next = (std::max)(0, (std::min)(count - 1, current + step));
        else
            next = ((current + step) % count + count) % count;
        SetFocusId(list[static_cast<size_t>(next)]->id, true);
    }

    // Esc closes (the menu first); see DetailFlyout.h for the rest
    bool OnKey(WPARAM key, bool system_key)
    {
        const bool ctrl = ::GetKeyState(VK_CONTROL) < 0;
        const bool shift = ::GetKeyState(VK_SHIFT) < 0;
        if (m_menu_open)
        {
            const int count = static_cast<int>(MenuItems().size());
            switch (key)
            {
            case VK_ESCAPE: CloseMenu(); return true;
            case VK_UP: m_menu_hover = (m_menu_hover - 1 + count) % count; Invalidate(); return true;
            case VK_DOWN: m_menu_hover = (m_menu_hover + 1) % count; Invalidate(); return true;
            case VK_RETURN:
            case VK_SPACE: RunMenu(m_menu_hover); return true;
            case 'C':
                if (ctrl)
                    RunMenu(0);
                return true;
            default: return true;
            }
        }
        if (system_key)
        {
            if (key == VK_F10 && shift)
            {
                OpenFocusedMenu();
                return true;
            }
            return false;
        }
        const Hot* focused = FindHot(m_focus_id);
        switch (key)
        {
        case VK_ESCAPE:
            Hide(false);
            return true;
        case VK_TAB:
            if (ctrl)
                SelectTab(m_model.tab + (shift ? -1 : 1));
            else
                MoveFocus(shift ? -1 : 1, false);
            return true;
        case VK_LEFT:
        case VK_RIGHT:
        {
            const int step = key == VK_LEFT ? -1 : 1;
            if (focused != nullptr && focused->kind == HotKind::Device)
            {
                SelectDevice((focused->index + step + 5) % 5);
            }
            else if (focused != nullptr && focused->kind == HotKind::Range)
            {
                SelectRange(focused->index + step);
                SetFocusId(L"range" + std::to_wstring(s_chart_range), true);
            }
            else if (!m_model.tabs.empty())
            {
                const bool tab_focused = focused != nullptr && focused->kind == HotKind::Tab;
                SelectTab(m_model.tab + step);
                if (tab_focused)
                    SetFocusId(L"tab" + std::to_wstring(m_model.tab), true);
            }
            return true;
        }
        case VK_UP:
        case VK_DOWN:
            MoveFocus(key == VK_UP ? -1 : 1, true);
            return true;
        case VK_PRIOR: ScrollBy(-m_view_height * 0.9f); return true;
        case VK_NEXT: ScrollBy(m_view_height * 0.9f); return true;
        case VK_HOME: ScrollTo(0.f); return true;
        case VK_END: ScrollTo(m_body_height); return true;
        case VK_RETURN:
        case VK_SPACE:
            if (focused != nullptr)
            {
                const Hot target = *focused;
                Activate(target);
            }
            return true;
        case 'C':
            if (ctrl && focused != nullptr && !focused->copy_value.empty())
            {
                const Hot target = *focused;
                CopyText(target.copy_value, target.id);
                return true;
            }
            if (ctrl && focused == nullptr)
            {
                CopyReport();
                return true;
            }
            return false;
        case VK_APPS:
            OpenFocusedMenu();
            return true;
        default:
            if (ctrl && key >= '1' && key <= '5' && IsLaptopMode())
            {
                SelectDevice(static_cast<int>(key - '1'));
                return true;
            }
            return false;
        }
    }

    void OpenFocusedMenu()
    {
        const Hot* focused = FindHot(m_focus_id);
        if (focused != nullptr)
        {
            const Hot copy = *focused;
            const D2D1_RECT_F rect = WindowRect(copy);
            OpenMenu(D2D1::Point2F((std::max)(rect.left + 16.f, rect.right - MENU_WIDTH), rect.bottom), &copy);
        }
        else
            OpenMenu(D2D1::Point2F(m_width - PAD - MENU_WIDTH, m_body_top), nullptr);
        m_focus_visible = true;
        Invalidate();
    }

    void OnTabAnimTimer()
    {
        if (!m_seg[0].anim && !m_seg[1].anim && !m_seg[2].anim && !m_seg[0].fading && !m_seg[1].fading && !m_seg[2].fading)
            ::KillTimer(Hwnd(), TAB_ANIM_TIMER_ID);
        ::InvalidateRect(Hwnd(), nullptr, FALSE);
    }

    void OnCopiedTimer()
    {
        ::KillTimer(Hwnd(), COPIED_TIMER_ID);
        if (!m_copied_id.empty())
        {
            m_copied_id.clear();
            Invalidate();
        }
    }

    void OnDestroy()
    {
        HWND hwnd = Hwnd();
        ::KillTimer(hwnd, WATCH_TIMER_ID);
        ::KillTimer(hwnd, COPIED_TIMER_ID);
        if (m_open)
        {
            m_open = false;
            CDetailData::Instance().SetFlyoutOpen(m_device, false);
            SyncWireless(0);
        }
        if (m_uia != nullptr)
        {
            m_uia->Disconnect();
            m_uia->Release();
            m_uia = nullptr;
        }
        DiscardTarget();
    }
};

/////////////////////////////////////////////////////////////////////////////
// CDetailFlyout

CDetailFlyout::CDetailFlyout()
    : m_impl(std::make_unique<Impl>(*this))
{
}

CDetailFlyout::~CDetailFlyout()
{
}

void CDetailFlyout::LoadSettings(const CIniHelper& ini)
{
    for (DetailDevice device : { DetailDevice::CPU, DetailDevice::GPU, DetailDevice::RAM, DetailDevice::BOARD, DetailDevice::NET })
    {
        const std::vector<std::wstring> keys = TabKeys(device);
        const std::wstring value = ini.GetString(L"flyout", (std::wstring(L"tab_") + DeviceKey(device)).c_str(), keys.empty() ? L"" : keys.front().c_str());
        const auto it = std::find(keys.begin(), keys.end(), value);
        s_tabs[DeviceIndex(device)] = it != keys.end() ? static_cast<int>(it - keys.begin()) : 0;
    }
    const std::wstring range = ini.GetString(L"flyout", L"usage_chart", L"days");
    s_chart_range = range == L"weeks" ? 1 : (range == L"months" ? 2 : 0);
}

void CDetailFlyout::SaveSettings(CIniHelper& ini)
{
    for (DetailDevice device : { DetailDevice::CPU, DetailDevice::GPU, DetailDevice::RAM, DetailDevice::BOARD, DetailDevice::NET })
    {
        const std::vector<std::wstring> keys = TabKeys(device);
        const int tab = s_tabs[DeviceIndex(device)];
        if (tab >= 0 && tab < static_cast<int>(keys.size()))
            ini.WriteString(L"flyout", (std::wstring(L"tab_") + DeviceKey(device)).c_str(), keys[static_cast<size_t>(tab)]);
    }
    ini.WriteString(L"flyout", L"usage_chart", s_chart_range == 1 ? L"weeks" : (s_chart_range == 2 ? L"months" : L"days"));
}

bool CDetailFlyout::RenderForTest(DetailDevice device, int group, UINT dpi, bool light, const std::vector<float>& board_history, IWICBitmap** bitmap,
    FlyoutTestOptions* options)
{
    if (bitmap == nullptr || !CD2D1Support::CheckSupport() || !CDWriteSupport::CheckSupport())
        return false;
    //The render test must not change what the app remembers
    int saved_tabs[8];
    std::copy(std::begin(s_tabs), std::end(s_tabs), std::begin(saved_tabs));
    const int saved_range = s_chart_range;
    CDetailFlyout flyout;       //never created: no window, only the content
    Impl& impl = *flyout.m_impl;
    impl.m_device = device;
    impl.m_group = group;
    impl.m_light = light;
    impl.m_dpi = (dpi > 0 ? dpi : 96);
    impl.m_scale = static_cast<float>(impl.m_dpi) / 96.f;
    impl.m_board_history = board_history;
    const bool ok = impl.RenderForTest(CWICFactory::GetWIC(), bitmap, options);
    std::copy(std::begin(saved_tabs), std::end(saved_tabs), std::begin(s_tabs));
    s_chart_range = saved_range;
    return ok;
}

bool CDetailFlyout::Open(DetailDevice device, HWND owner, CPoint anchor, int group)
{
    if (owner == nullptr || !::IsWindow(owner) || !CD2D1Support::CheckSupport() || !CDWriteSupport::CheckSupport())
        return false;
    if (s_instance == nullptr)
    {
        CDetailFlyout* flyout = new CDetailFlyout();
        if (!flyout->m_impl->Create())
        {
            if (flyout->GetSafeHwnd() != nullptr)
                flyout->DestroyWindow();    //PostNcDestroy deletes it
            else
                delete flyout;
            return false;
        }
        s_instance = flyout;
    }
    return s_instance->m_impl->Show(device, owner, anchor, group);
}

void CDetailFlyout::Close()
{
    if (s_instance != nullptr)
        s_instance->m_impl->Hide(false);
}

bool CDetailFlyout::IsOpen()
{
    return s_instance != nullptr && s_instance->m_impl->m_open;
}

bool CDetailFlyout::GetDeviceOpenAtClick(DWORD time, DetailDevice& device, int* group)
{
    if (IsOpen())
    {
        device = s_instance->m_impl->m_device;
        if (group != nullptr)
            *group = s_instance->m_impl->m_group;
        return true;
    }
    //The deactivation a click causes is handled after the click's input time (tick granularity aside); a flyout
    //closed before the click (by an earlier click elsewhere) does not count
    const LONG difference = static_cast<LONG>(s_last_close_tick - time);
    if (s_closed_by_deactivation && difference > -TOGGLE_TICK_SLACK_MS && difference < TOGGLE_WINDOW_MS)
    {
        device = s_last_close_device;
        if (group != nullptr)
            *group = s_last_close_group;
        return true;
    }
    return false;
}

bool CDetailFlyout::GetDeviceClosedBeforeUp(DWORD up_time, DetailDevice& device, int* group)
{
    //The press of a click lasts well under a second; the deactivation came between its (lost) mouse-down and this up
    constexpr LONG LONGEST_PRESS_MS = 1000;
    const LONG since_close = static_cast<LONG>(up_time - s_last_close_tick);
    if (IsOpen() || !s_closed_by_deactivation || since_close <= -TOGGLE_TICK_SLACK_MS || since_close > LONGEST_PRESS_MS)
        return false;
    device = s_last_close_device;
    if (group != nullptr)
        *group = s_last_close_group;
    return true;
}

void CDetailFlyout::OnMonitorTick()
{
    if (s_instance != nullptr)
        s_instance->m_impl->OnTick();
}

void CDetailFlyout::RefreshMode()
{
    if (IsOpen())
        s_instance->m_impl->Relayout();
}

void CDetailFlyout::Destroy()
{
    if (s_instance == nullptr)
        return;
    CDetailFlyout* flyout = s_instance;
    flyout->m_impl->Hide(false);
    s_closed_by_deactivation = false;
    if (flyout->GetSafeHwnd() != nullptr)
        flyout->DestroyWindow();    //PostNcDestroy deletes it
    else
    {
        s_instance = nullptr;
        delete flyout;
    }
}

void CDetailFlyout::PostNcDestroy()
{
    if (s_instance == this)
        s_instance = nullptr;
    delete this;
}

BOOL CDetailFlyout::PreTranslateMessage(MSG* pMsg)
{
    //Handled here: the main window's PreTranslateMessage would swallow Esc, Enter and Tab otherwise
    if (pMsg->hwnd == m_hWnd && (pMsg->message == WM_KEYDOWN || pMsg->message == WM_SYSKEYDOWN)
        && m_impl->OnKey(pMsg->wParam, pMsg->message == WM_SYSKEYDOWN))
        return TRUE;
    return CWnd::PreTranslateMessage(pMsg);
}

LRESULT CDetailFlyout::WindowProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    Impl& impl = *m_impl;
    switch (message)
    {
    case WM_NCCALCSIZE:
        if (wParam != FALSE)
            return 0;       //no frame: the client area is the whole window
        break;
    case WM_NCHITTEST:
        return HTCLIENT;    //no resizing or moving
    case WM_NCACTIVATE:
        //Always draw the frame (and so the system backdrop) as active: when Windows refuses SetForegroundWindow
        //(e.g. an elevated window holds the foreground) the flyout would otherwise show the inactive look,
        //a solid grey backdrop with a light frame. lParam -1 skips the non-client repaint.
        return CWnd::WindowProc(WM_NCACTIVATE, TRUE, static_cast<LPARAM>(-1));
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        ::BeginPaint(m_hWnd, &ps);
        impl.Paint();
        ::EndPaint(m_hWnd, &ps);
        return 0;
    }
    case WM_SIZE:
        if (impl.m_rt)
            impl.m_rt->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
        break;
    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE)
        {
            impl.CloseMenu();
            if (!impl.m_pinned)
                impl.Hide(true);        //a click elsewhere
        }
        else
            impl.m_activated = true;
        break;
    case WM_MOUSEMOVE:
        impl.OnMouseMove(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)));
        return 0;
    case WM_MOUSELEAVE:
        impl.OnMouseLeave();
        return 0;
    case WM_MOUSEWHEEL:
        impl.OnWheel(GET_WHEEL_DELTA_WPARAM(wParam));
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT)
        {
            //WM_SETCURSOR comes before the WM_MOUSEMOVE of the same move: test the cursor position itself
            POINT cursor{};
            ::GetCursorPos(&cursor);
            ::ScreenToClient(m_hWnd, &cursor);
            const auto* hit = impl.HitTest(CPoint(cursor));
            if (hit != nullptr && hit->kind != HotKind::Thumb && hit->kind != HotKind::Menu)
            {
                ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        break;
    case WM_LBUTTONDOWN:
        impl.OnLButtonDown(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)));
        return 0;
    case WM_LBUTTONUP:
        impl.OnLButtonUp(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)));
        return 0;
    case WM_RBUTTONUP:
        impl.OnRButtonUp(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)));
        return 0;
    case WM_CAPTURECHANGED:
        if (impl.m_seg_drag >= 0 && reinterpret_cast<HWND>(lParam) != m_hWnd)
            impl.EndSegDrag(true);
        if (impl.m_dragging)
        {
            impl.m_dragging = false;
            impl.Invalidate();
        }
        break;
    case WM_TIMER:
        if (wParam == WATCH_TIMER_ID)
        {
            impl.Watch();
            return 0;
        }
        if (wParam == SHOW_TIMER_ID)
        {
            impl.OnShowTimeout();
            return 0;
        }
        if (wParam == COPIED_TIMER_ID)
        {
            impl.OnCopiedTimer();
            return 0;
        }
        if (wParam == TAB_ANIM_TIMER_ID)
        {
            impl.OnTabAnimTimer();
            return 0;
        }
        break;
    case WM_DPICHANGED:
        impl.OnDpiChanged(LOWORD(wParam));
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_DWMCOMPOSITIONCHANGED:
        impl.Hide(false);
        return 0;
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
        //Appearance changes re-theme the open flyout in place: the main dialog refreshes the cached theme and accent
        //first, then posts Fluent::ThemeChangedMessage (handled below), so nothing is read half-updated here
        break;
    case WM_SETTINGCHANGE:
        if (wParam == SPI_SETWORKAREA)
            impl.Hide(false);
        break;
    case WM_CLOSE:
        impl.Hide(false);
        return 0;
    case WM_GETOBJECT:
    {
        LRESULT result{};
        if (impl.m_uia != nullptr && impl.m_uia->HandleGetObject(wParam, lParam, result))
            return result;
        break;
    }
    case WM_DESTROY:
        impl.OnDestroy();
        break;
    default:
        if (message == Fluent::ThemeChangedMessage())
        {
            impl.ReTheme();
            return 0;
        }
        break;
    }
    return CWnd::WindowProc(message, wParam, lParam);
}
