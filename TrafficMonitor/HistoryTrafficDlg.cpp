// HistoryTrafficDlg.cpp : Windows 11 "Network usage" window
//
// Rendering: Direct2D (ID2D1HwndRenderTarget on screen, ID2D1RenderTarget over IWICBitmap for
// --render-history) + DirectWrite with tabular figures (Segoe UI Variable Text/Display, fallback
// Segoe UI). All coordinates are in DIPs (logical px), crisp at 100%-200%+ DPI, double-buffered,
// flicker-free, supporting Dark, Light and High Contrast themes.

#include "stdafx.h"
#include "FluentMessageBox.h"
#include "TrafficMonitor.h"
#include "HistoryTrafficDlg.h"
#include "CalendarHelper.h"
#include "D2D1Support.h"
#include "DarkModeHelper.h"
#include "WindowsSettingHelper.h"
#include "DetailData.h"
#include "AccHelper.h"
#include "DllFunctions.h"
#include "WIC.h"
#include "FluentControls.h"
#include "language.h"
#include <d2d1_1.h>
#include <dwrite_1.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <map>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
    /////////////////////////////////////////////////////////////////////////
    // Constants & Geometry (DIPs)

    constexpr int DEFAULT_W_DIP = 940;
    constexpr int DEFAULT_H_DIP = 660;
    constexpr int MIN_W_DIP = 680;
    constexpr int MIN_H_DIP = 500;

    constexpr float OUTER_PAD_X = 20.f;
    constexpr float OUTER_PAD_TOP = 16.f;
    constexpr float OUTER_PAD_BOTTOM = 12.f;
    constexpr float HEADER_H = 44.f;
    constexpr float SECTION_GAP = 14.f;
    constexpr float CARDS_H = 82.f;
    constexpr float CARD_GAP = 10.f;
    constexpr float FOOTER_H = 34.f;
    constexpr float CARD_RADIUS = 8.f;
    constexpr float PILL_RADIUS = 6.f;
    constexpr float TOOLBAR_H = 48.f;
    constexpr float CARD_BOTTOM_H = 38.f;
    constexpr float TABLE_HEADER_H = 32.f;
    constexpr float TABLE_ROW_H = 32.f;
    constexpr float SCROLLBAR_W = 10.f;

    constexpr UINT_PTR LIVE_REFRESH_TIMER_ID = 101;
    constexpr UINT LIVE_REFRESH_MS = 2000;
    constexpr UINT_PTR TOAST_TIMER_ID = 102;
    constexpr UINT TOAST_DURATION_MS = 1800;

    /////////////////////////////////////////////////////////////////////////
    // Civil date helpers (Gregorian, Howard Hinnant algorithm: exact & TZ-free)

    struct SimpleDate
    {
        int year{ 2026 };
        int month{ 1 };
        int day{ 1 };

        int Key() const { return year * 10000 + month * 100 + day; }
        bool operator==(const SimpleDate& o) const { return year == o.year && month == o.month && day == o.day; }
        bool operator!=(const SimpleDate& o) const { return !(*this == o); }
        bool operator<(const SimpleDate& o) const { return Key() < o.Key(); }
        bool operator<=(const SimpleDate& o) const { return Key() <= o.Key(); }
        bool operator>(const SimpleDate& o) const { return Key() > o.Key(); }
    };

    int64_t DaysFromCivil(int y, int m, int d)
    {
        y -= (m <= 2) ? 1 : 0;
        const int64_t era = (y >= 0 ? y : y - 399) / 400;
        const unsigned yoe = static_cast<unsigned>(y - era * 400);
        const unsigned doy = (153u * static_cast<unsigned>(m + (m > 2 ? -3 : 9)) + 2u) / 5u + static_cast<unsigned>(d) - 1u;
        const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
        return era * 146097 + static_cast<int64_t>(doe) - 719468;
    }

    int64_t DaysFromCivil(const SimpleDate& d)
    {
        return DaysFromCivil(d.year, d.month, d.day);
    }

    SimpleDate CivilFromDays(int64_t z)
    {
        z += 719468;
        const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
        const unsigned doe = static_cast<unsigned>(z - era * 146097);
        const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
        const int64_t y = static_cast<int64_t>(yoe) + era * 400;
        const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
        const unsigned mp = (5u * doy + 2u) / 153u;
        const unsigned d = doy - (153u * mp + 2u) / 5u + 1u;
        const int m = static_cast<int>(mp) + (mp < 10u ? 3 : -9);
        return { static_cast<int>(y + (m <= 2 ? 1 : 0)), m, static_cast<int>(d) };
    }

    // 0 = Sunday, 1 = Monday, ..., 6 = Saturday
    int WeekdayFromDays(int64_t days)
    {
        int w = static_cast<int>((days + 4) % 7);
        if (w < 0) w += 7;
        return w;
    }

    int64_t WeekStartDays(int64_t days, int first_dow)
    {
        const int dow = WeekdayFromDays(days);
        const int diff = (dow - first_dow + 7) % 7;
        return days - diff;
    }

    SimpleDate LocalToday()
    {
        SYSTEMTIME st{};
        ::GetLocalTime(&st);
        return { static_cast<int>(st.wYear), static_cast<int>(st.wMonth), static_cast<int>(st.wDay) };
    }

    // Locale's first day of week: returns 0 = Sunday, 1 = Monday, ..., 6 = Saturday
    int QueryLocaleFirstDayOfWeek()
    {
        DWORD val = 0;
        if (::GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK | LOCALE_RETURN_NUMBER,
            reinterpret_cast<LPWSTR>(&val), sizeof(val) / sizeof(wchar_t)) > 0)
        {
            // LOCALE_IFIRSTDAYOFWEEK: 0=Monday .. 5=Saturday, 6=Sunday -> convert to 0=Sunday .. 6=Saturday
            return static_cast<int>((val + 1) % 7);
        }
        return theApp.m_cfg_data.m_sunday_first ? 0 : 1;
    }

    std::wstring GetUiLocaleName()
    {
        const std::wstring& bcp = theApp.m_str_table.GetLanguageInfo().bcp_47;
        if (!bcp.empty() && bcp != L"0")
            return bcp;
        return L"";
    }

    std::wstring FormatDateWithPattern(const SimpleDate& d, const wchar_t* pattern)
    {
        SYSTEMTIME st{};
        st.wYear = static_cast<WORD>(d.year);
        st.wMonth = static_cast<WORD>(d.month);
        st.wDay = static_cast<WORD>(d.day);
        wchar_t buf[128]{};
        const std::wstring loc = GetUiLocaleName();
        int n = 0;
        if (!loc.empty())
            n = ::GetDateFormatEx(loc.c_str(), 0, &st, pattern, buf, static_cast<int>(_countof(buf)), nullptr);
        if (n <= 0)
            n = ::GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, pattern, buf, static_cast<int>(_countof(buf)), nullptr);
        if (n > 0)
            return buf;
        wchar_t fallback[32]{};
        swprintf_s(fallback, L"%04d-%02d-%02d", d.year, d.month, d.day);
        return fallback;
    }

    std::wstring FormatMonthYear(int year, int month)
    {
        const bool zh = theApp.m_str_table.IsSimplifiedChinese();
        return FormatDateWithPattern({ year, month, 1 }, zh ? L"yyyy'年'M'月'" : L"MMMM yyyy");
    }

    std::wstring FormatShortMonth(int year, int month)
    {
        const bool zh = theApp.m_str_table.IsSimplifiedChinese();
        return FormatDateWithPattern({ year, month, 1 }, zh ? L"M'月'" : L"MMM");
    }

    std::wstring FormatShortDayMonth(const SimpleDate& d)
    {
        const bool zh = theApp.m_str_table.IsSimplifiedChinese();
        return FormatDateWithPattern(d, zh ? L"M/d" : L"d MMM");
    }

    std::wstring FormatFullDate(const SimpleDate& d)
    {
        const bool zh = theApp.m_str_table.IsSimplifiedChinese();
        return FormatDateWithPattern(d, zh ? L"yyyy'年'M'月'd'日' ddd" : L"ddd, d MMM yyyy");
    }

    std::wstring FormatIsoDate(const SimpleDate& d)
    {
        wchar_t buf[24]{};
        swprintf_s(buf, L"%04d-%02d-%02d", d.year, d.month, d.day);
        return buf;
    }

    std::wstring WeekdayShortName(int dow_sun0)
    {
        switch ((dow_sun0 % 7 + 7) % 7)
        {
        case 0: return std::wstring(CCommon::LoadText(IDS_SUNDAY).GetString());
        case 1: return std::wstring(CCommon::LoadText(IDS_MONDAY).GetString());
        case 2: return std::wstring(CCommon::LoadText(IDS_TUESDAY).GetString());
        case 3: return std::wstring(CCommon::LoadText(IDS_WEDNESDAY).GetString());
        case 4: return std::wstring(CCommon::LoadText(IDS_THURSDAY).GetString());
        case 5: return std::wstring(CCommon::LoadText(IDS_FRIDAY).GetString());
        default: return std::wstring(CCommon::LoadText(IDS_SATURDAY).GetString());
        }
    }

    std::wstring LangText(const wchar_t* id)
    {
        return std::wstring(CCommon::LoadText(id).GetString());
    }

    std::wstring LangFormat(const wchar_t* id, const std::initializer_list<CVariant>& paras)
    {
        return std::wstring(CCommon::LoadTextFormat(id, paras).GetString());
    }

    /////////////////////////////////////////////////////////////////////////
    // Binary data-size formatting (1024-based KB / MB / GB / TB, consistent with CCommon::KBytesToString)

    std::wstring FormatKBytesStandard(unsigned __int64 kb)
    {
        return std::wstring(CCommon::KBytesToString(kb).GetString());
    }

    // Compact binary format for summary cards and calendar cells (never overflows narrow widths)
    std::wstring FormatKBytesCompact(unsigned __int64 kb)
    {
        static const wchar_t* UNITS[]{ L"KB", L"MB", L"GB", L"TB" };
        double val = static_cast<double>(kb);
        int unit = 0;
        while (val >= 1024.0 && unit < 3)
        {
            val /= 1024.0;
            unit++;
        }
        wchar_t buf[48]{};
        if (unit == 0)
            swprintf_s(buf, L"%llu KB", kb);
        else if (val < 10.0)
            swprintf_s(buf, L"%.2f %s", val, UNITS[unit]);
        else if (val < 100.0)
            swprintf_s(buf, L"%.1f %s", val, UNITS[unit]);
        else
            swprintf_s(buf, L"%.0f %s", val, UNITS[unit]);
        return buf;
    }

    struct AxisScale
    {
        double max_kb{ 1024.0 };
        double step_kb{ 256.0 };
        int ticks{ 4 };
        int unit_index{ 1 }; // 0=KB, 1=MB, 2=GB, 3=TB
        double unit_div{ 1024.0 };
        double step_in_unit{ 0.25 };
    };

    AxisScale ComputeNiceAxisScale(unsigned __int64 max_kb_raw)
    {
        AxisScale s;
        if (max_kb_raw == 0)
        {
            s.unit_index = 1;
            s.unit_div = 1024.0;
            s.step_in_unit = 1.0;
            s.ticks = 4;
            s.step_kb = 1024.0;
            s.max_kb = 4096.0;
            return s;
        }
        // Choose binary unit so max value is in [1, 1024)
        double val = static_cast<double>(max_kb_raw);
        int unit = 0;
        double div = 1.0;
        while (val >= 1024.0 && unit < 3)
        {
            val /= 1024.0;
            div *= 1024.0;
            unit++;
        }
        // Target 4 intervals so 4 * step >= val
        const double raw_step = val / 4.0;
        static const double NICE[]{ 0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 2.5, 3.0, 5.0, 10.0, 15.0, 20.0, 25.0, 30.0, 50.0, 75.0, 100.0, 150.0, 200.0, 250.0, 300.0, 400.0, 500.0 };
        double chosen = 0.0;
        for (double c : NICE)
        {
            if (c * 4.0 >= val * 1.02)
            {
                chosen = c;
                break;
            }
        }
        if (chosen <= 0.0)
        {
            const double mag = std::pow(10.0, std::floor(std::log10(raw_step)));
            const double norm = raw_step / mag;
            const double mult = (norm <= 1.0) ? 1.0 : (norm <= 2.0) ? 2.0 : (norm <= 2.5) ? 2.5 : (norm <= 5.0) ? 5.0 : 10.0;
            chosen = mult * mag;
        }
        // If stepping up to 1024+ in current unit, promote unit cleanly
        if (chosen * 4.0 >= 1024.0 && unit < 3)
        {
            unit++;
            div *= 1024.0;
            val = static_cast<double>(max_kb_raw) / div;
            chosen = 0.25;
            for (double c : NICE)
            {
                if (c * 4.0 >= val * 1.02)
                {
                    chosen = c;
                    break;
                }
            }
        }
        s.unit_index = unit;
        s.unit_div = div;
        s.step_in_unit = chosen;
        s.ticks = 4;
        s.step_kb = chosen * div;
        s.max_kb = s.step_kb * static_cast<double>(s.ticks);
        return s;
    }

    std::wstring FormatAxisTick(const AxisScale& scale, int tick_idx)
    {
        if (tick_idx == 0)
            return L"0";
        static const wchar_t* UNITS[]{ L"KB", L"MB", L"GB", L"TB" };
        const double v = scale.step_in_unit * static_cast<double>(tick_idx);
        wchar_t buf[48]{};
        if (std::fabs(v - std::round(v)) < 1e-4)
            swprintf_s(buf, L"%.0f %s", std::round(v), UNITS[scale.unit_index]);
        else if (std::fabs(v * 10.0 - std::round(v * 10.0)) < 1e-4)
            swprintf_s(buf, L"%.1f %s", v, UNITS[scale.unit_index]);
        else
            swprintf_s(buf, L"%.2f %s", v, UNITS[scale.unit_index]);
        return buf;
    }

    /////////////////////////////////////////////////////////////////////////
    // Theme Palette (matches ProFlyouts.dc.html + SettingsV2.dc.html)

    enum class ThemeMode { Dark, Light, HighContrast };

    struct Palette
    {
        ThemeMode mode{ ThemeMode::Dark };
        COLORREF window_bg{};
        COLORREF card_bg{};
        COLORREF card_hover{};
        COLORREF seg_bg{};
        COLORREF seg_active{};
        COLORREF btn_bg{};
        COLORREF btn_hover{};
        COLORREF border{};
        COLORREF border_strong{};
        COLORREF grid_line{};
        COLORREF text_primary{};
        COLORREF text_secondary{};
        COLORREF text_muted{};
        COLORREF accent{};
        COLORREF accent_text{};
        COLORREF down_bar{};
        COLORREF down_text{};
        COLORREF up_bar{};
        COLORREF up_text{};
        COLORREF tooltip_bg{};
        COLORREF tooltip_border{};
        COLORREF row_hover{};
        COLORREF row_selected{};
        COLORREF toast_bg{};
        COLORREF toast_text{};
        COLORREF heat[6]{};         // 0 = empty, 1..5 = low..peak
        COLORREF heat_text[6]{};    // day/value text colour on each heat level
        COLORREF heat_sub[6]{};     // secondary value text colour on each heat level
        COLORREF scroll_track{};
        COLORREF scroll_thumb{};
        COLORREF scroll_thumb_hover{};
        COLORREF weekend_tint{};
    };

    Palette BuildPalette(ThemeMode mode)
    {
        Palette p{};
        p.mode = mode;
        if (mode == ThemeMode::HighContrast)
        {
            const COLORREF win = ::GetSysColor(COLOR_WINDOW);
            const COLORREF txt = ::GetSysColor(COLOR_WINDOWTEXT);
            const COLORREF btn = ::GetSysColor(COLOR_BTNFACE);
            const COLORREF hl = ::GetSysColor(COLOR_HIGHLIGHT);
            const COLORREF hlt = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
            const COLORREF gray = ::GetSysColor(COLOR_GRAYTEXT);

            p.window_bg = win;
            p.card_bg = win;
            p.card_hover = btn;
            p.seg_bg = win;
            p.seg_active = hl;
            p.btn_bg = btn;
            p.btn_hover = hl;
            p.border = txt;
            p.border_strong = txt;
            p.grid_line = gray;
            p.text_primary = txt;
            p.text_secondary = txt;
            p.text_muted = gray;
            p.accent = hl;
            p.accent_text = hlt;
            p.down_bar = hl;
            p.down_text = txt;
            p.up_bar = txt;
            p.up_text = txt;
            p.tooltip_bg = win;
            p.tooltip_border = txt;
            p.row_hover = btn;
            p.row_selected = hl;
            p.toast_bg = hl;
            p.toast_text = hlt;
            for (int i = 0; i < 6; i++)
            {
                p.heat[i] = win;
                p.heat_text[i] = txt;
                p.heat_sub[i] = txt;
            }
            p.scroll_track = win;
            p.scroll_thumb = txt;
            p.scroll_thumb_hover = hl;
            p.weekend_tint = win;
            return p;
        }
        if (mode == ThemeMode::Light)
        {
            p.window_bg = RGB(0xF6, 0xF7, 0xFB);
            p.card_bg = RGB(0xFF, 0xFF, 0xFF);
            p.card_hover = RGB(0xF0, 0xF2, 0xF8);
            p.seg_bg = RGB(0xE9, 0xEC, 0xF2);
            p.seg_active = RGB(0xFF, 0xFF, 0xFF);
            p.btn_bg = RGB(0xFF, 0xFF, 0xFF);
            p.btn_hover = RGB(0xEB, 0xEE, 0xF5);
            p.border = RGB(0xDF, 0xE2, 0xEB);
            p.border_strong = RGB(0xC8, 0xCD, 0xDB);
            p.grid_line = RGB(0xEA, 0xEC, 0xF2);
            p.text_primary = RGB(0x1A, 0x1B, 0x22);
            p.text_secondary = RGB(0x52, 0x57, 0x69);
            p.text_muted = RGB(0x6B, 0x70, 0x83);
            p.accent = Fluent::GetAccent(false);     // the live Windows accent
            p.accent_text = RGB(0xFF, 0xFF, 0xFF);
            p.down_bar = RGB(0xD8, 0x43, 0x08);
            p.down_text = RGB(0xC4, 0x3C, 0x00);
            p.up_bar = RGB(0xD9, 0x91, 0x00);
            p.up_text = RGB(0xA1, 0x62, 0x07);
            p.tooltip_bg = RGB(0xFF, 0xFF, 0xFF);
            p.tooltip_border = RGB(0xCE, 0xD2, 0xDF);
            p.row_hover = RGB(0xF3, 0xF5, 0xFA);
            p.row_selected = RGB(0xE8, 0xF1, 0xFB);
            p.toast_bg = RGB(0x0F, 0x7B, 0x0F);
            p.toast_text = RGB(0xFF, 0xFF, 0xFF);
            p.heat[0] = RGB(0xF3, 0xF4, 0xF8);
            p.heat[1] = RGB(0xFF, 0xEE, 0xDB);
            p.heat[2] = RGB(0xFF, 0xD2, 0xA6);
            p.heat[3] = RGB(0xFF, 0xA3, 0x63);
            p.heat[4] = RGB(0xE8, 0x65, 0x24);
            p.heat[5] = RGB(0xC4, 0x3C, 0x00);
            p.heat_text[0] = RGB(0x6B, 0x70, 0x83);
            p.heat_text[1] = RGB(0x1A, 0x1B, 0x22);
            p.heat_text[2] = RGB(0x1A, 0x1B, 0x22);
            p.heat_text[3] = RGB(0x1A, 0x1B, 0x22);
            p.heat_text[4] = RGB(0xFF, 0xFF, 0xFF);
            p.heat_text[5] = RGB(0xFF, 0xFF, 0xFF);
            p.heat_sub[0] = RGB(0x88, 0x8D, 0x9E);
            p.heat_sub[1] = RGB(0x5B, 0x45, 0x35);
            p.heat_sub[2] = RGB(0x52, 0x32, 0x1C);
            p.heat_sub[3] = RGB(0x3D, 0x1F, 0x0B);
            p.heat_sub[4] = RGB(0xFF, 0xF3, 0xEB);
            p.heat_sub[5] = RGB(0xFF, 0xEE, 0xE5);
            p.scroll_track = RGB(0xF0, 0xF2, 0xF7);
            p.scroll_thumb = RGB(0xC2, 0xC6, 0xD4);
            p.scroll_thumb_hover = RGB(0x9A, 0xA0, 0xB2);
            p.weekend_tint = RGB(0x9A, 0x52, 0x4B);
            return p;
        }
        // Dark theme (default, matches ProFlyouts.dc.html #202128 surface)
        p.window_bg = RGB(0x20, 0x21, 0x28);
        p.card_bg = RGB(0x28, 0x29, 0x32);
        p.card_hover = RGB(0x30, 0x31, 0x3D);
        p.seg_bg = RGB(0x2A, 0x2C, 0x36);
        p.seg_active = RGB(0x3A, 0x3C, 0x49);
        p.btn_bg = RGB(0x2D, 0x2E, 0x38);
        p.btn_hover = RGB(0x38, 0x3A, 0x47);
        p.border = RGB(0x36, 0x38, 0x44);
        p.border_strong = RGB(0x4A, 0x4D, 0x5D);
        p.grid_line = RGB(0x32, 0x34, 0x40);
        p.text_primary = RGB(0xF4, 0xF5, 0xF8);
        p.text_secondary = RGB(0xA9, 0xAE, 0xBB);
        p.text_muted = RGB(0x8E, 0x94, 0xA3);
        p.accent = Fluent::GetAccent(true);      // the live Windows accent
        p.accent_text = RGB(0x0E, 0x11, 0x17);
        p.down_bar = RGB(0xFF, 0x42, 0x00);
        p.down_text = RGB(0xFF, 0x70, 0x38);
        p.up_bar = RGB(0xFF, 0xC0, 0x00);
        p.up_text = RGB(0xFF, 0xC0, 0x00);
        p.tooltip_bg = RGB(0x2D, 0x2F, 0x3A);
        p.tooltip_border = RGB(0x4B, 0x4E, 0x5E);
        p.row_hover = RGB(0x30, 0x32, 0x3E);
        p.row_selected = RGB(0x2C, 0x39, 0x4B);
        p.toast_bg = RGB(0x13, 0x8A, 0x13);
        p.toast_text = RGB(0xFF, 0xFF, 0xFF);
        p.heat[0] = RGB(0x23, 0x24, 0x2D);
        p.heat[1] = RGB(0x3E, 0x2B, 0x24);
        p.heat[2] = RGB(0x63, 0x34, 0x20);
        p.heat[3] = RGB(0x94, 0x3C, 0x19);
        p.heat[4] = RGB(0xC7, 0x44, 0x10);
        p.heat[5] = RGB(0xF0, 0x4A, 0x06);
        p.heat_text[0] = RGB(0x8E, 0x94, 0xA3);
        p.heat_text[1] = RGB(0xF4, 0xF5, 0xF8);
        p.heat_text[2] = RGB(0xF4, 0xF5, 0xF8);
        p.heat_text[3] = RGB(0xFF, 0xFF, 0xFF);
        p.heat_text[4] = RGB(0xFF, 0xFF, 0xFF);
        p.heat_text[5] = RGB(0xFF, 0xFF, 0xFF);
        p.heat_sub[0] = RGB(0x74, 0x7A, 0x8A);
        p.heat_sub[1] = RGB(0xD8, 0xC7, 0xBE);
        p.heat_sub[2] = RGB(0xEF, 0xD3, 0xC2);
        p.heat_sub[3] = RGB(0xFF, 0xE4, 0xD6);
        p.heat_sub[4] = RGB(0xFF, 0xEE, 0xE5);
        p.heat_sub[5] = RGB(0xFF, 0xF4, 0xEE);
        p.scroll_track = RGB(0x23, 0x24, 0x2D);
        p.scroll_thumb = RGB(0x4A, 0x4D, 0x5D);
        p.scroll_thumb_hover = RGB(0x64, 0x68, 0x7C);
        p.weekend_tint = RGB(0xE8, 0x94, 0x8A);
        return p;
    }

    D2D1_COLOR_F ToD2D(COLORREF c, float alpha = 1.f)
    {
        return D2D1::ColorF(GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f, alpha);
    }

    bool PtInRectF(const D2D1_RECT_F& r, float x, float y)
    {
        return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
    }

    /////////////////////////////////////////////////////////////////////////
    // Data Structures

    enum class ViewMode { Chart = 0, Table = 1, Calendar = 2 };
    enum class ChartGranularity { Days = 0, Weeks = 1, Months = 2, Years = 3 };
    enum class WeekStartPref { Locale = 0, Sunday = 1, Monday = 2 };
    enum class TableSortCol { Date = 0, Download = 1, Upload = 2, Total = 3 };

    struct DayRecord
    {
        SimpleDate date;
        unsigned __int64 up_kb{};
        unsigned __int64 down_kb{};
        bool mixed{};
        unsigned __int64 Total() const { return up_kb + down_kb; }
    };

    struct SummaryBucket
    {
        std::wstring label;
        unsigned __int64 down_kb{};
        unsigned __int64 up_kb{};
        bool is_today{};
        unsigned __int64 Total() const { return down_kb + up_kb; }
    };

    struct ChartBar
    {
        std::wstring x_label;       // compact X-axis label
        std::wstring title;         // full period label for tooltip & selection bar
        SimpleDate ref_date{};
        unsigned __int64 down_kb{};
        unsigned __int64 up_kb{};
        bool mixed{};
        bool is_current{};
        D2D1_RECT_F slot_rect{};    // full interactive column rect
        D2D1_RECT_F bar_rect{};     // drawn bar rect
        unsigned __int64 Total() const { return down_kb + up_kb; }
    };

    struct TableRow
    {
        int64_t sort_key{};
        std::wstring label;
        unsigned __int64 down_kb{};
        unsigned __int64 up_kb{};
        bool mixed{};
        unsigned __int64 Total() const { return down_kb + up_kb; }
    };

    struct CalCell
    {
        SimpleDate date{};
        int day{};                  // 0 = empty pad cell
        unsigned __int64 down_kb{};
        unsigned __int64 up_kb{};
        bool mixed{};
        bool is_today{};
        int heat_level{};           // 0..5
        D2D1_RECT_F rect{};
        unsigned __int64 Total() const { return down_kb + up_kb; }
    };

    // Unified hit/focus targets for buttons, segmented pills, headers, etc.
    enum class HitKind
    {
        None = 0,
        ViewTab,        // param: 0=Chart, 1=Table, 2=Calendar
        ChartGran,      // param: 0=Days, 1=Weeks, 2=Months, 3=Years
        NavPrev,
        NavNext,
        NavToday,
        TableGroup,     // param: 0..4 (HistoryTrafficViewType)
        TableScale,     // param: 0=Linear, 1=Log
        TableColHeader, // param: 0..4
        CalOptions,
        BtnCopy,
        BtnExportCsv,
        BtnClose,
        Canvas          // main chart/table/calendar interactive surface (for Tab focus)
    };

    struct HitControl
    {
        HitKind kind{ HitKind::None };
        int param{};
        D2D1_RECT_F rect{};
        bool enabled{ true };
        std::wstring acc_name;
    };

    enum TextStyle
    {
        TS_TITLE = 0,       // 20 DIP SemiBold (Display)
        TS_SUBTITLE,        // 12.5 DIP Regular
        TS_CARD_LABEL,      // 11.5 DIP Regular
        TS_CARD_VALUE,      // 19 DIP SemiBold
        TS_CARD_SUB,        // 11.5 DIP SemiBold
        TS_SEG,             // 12.5 DIP Regular
        TS_SEG_ON,          // 12.5 DIP SemiBold
        TS_BTN,             // 12.5 DIP SemiBold
        TS_NAV_TITLE,       // 14 DIP SemiBold
        TS_AXIS,            // 11 DIP Regular
        TS_BODY,            // 12.5 DIP Regular
        TS_BODY_BOLD,       // 12.5 DIP SemiBold
        TS_TABLE_HDR,       // 11.5 DIP SemiBold
        TS_CAL_DAY,         // 13 DIP SemiBold
        TS_CAL_VAL,         // 11 DIP Regular
        TS_SMALL,           // 11.5 DIP Regular
        TS_COUNT
    };

    struct StyleSpec
    {
        float size;
        DWRITE_FONT_WEIGHT weight;
        bool display_face;
    };

    const StyleSpec STYLE_SPECS[TS_COUNT]{
        { 20.f,  DWRITE_FONT_WEIGHT_SEMI_BOLD, true  }, // TS_TITLE
        { 12.5f, DWRITE_FONT_WEIGHT_NORMAL,    false }, // TS_SUBTITLE
        { 11.5f, DWRITE_FONT_WEIGHT_NORMAL,    false }, // TS_CARD_LABEL
        { 19.f,  DWRITE_FONT_WEIGHT_SEMI_BOLD, false }, // TS_CARD_VALUE
        { 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false }, // TS_CARD_SUB
        { 12.5f, DWRITE_FONT_WEIGHT_NORMAL,    false }, // TS_SEG
        { 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false }, // TS_SEG_ON
        { 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false }, // TS_BTN
        { 14.f,  DWRITE_FONT_WEIGHT_SEMI_BOLD, false }, // TS_NAV_TITLE
        { 11.f,  DWRITE_FONT_WEIGHT_NORMAL,    false }, // TS_AXIS
        { 12.5f, DWRITE_FONT_WEIGHT_NORMAL,    false }, // TS_BODY
        { 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false }, // TS_BODY_BOLD
        { 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false }, // TS_TABLE_HDR
        { 13.f,  DWRITE_FONT_WEIGHT_SEMI_BOLD, false }, // TS_CAL_DAY
        { 11.f,  DWRITE_FONT_WEIGHT_NORMAL,    false }, // TS_CAL_VAL
        { 11.5f, DWRITE_FONT_WEIGHT_NORMAL,    false }, // TS_SMALL
    };

    /////////////////////////////////////////////////////////////////////////
    // Font helpers

    bool HasDWriteFontFamily(IDWriteFactory* factory, const wchar_t* name)
    {
        ComPtr<IDWriteFontCollection> collection;
        if (FAILED(factory->GetSystemFontCollection(&collection)) || !collection)
            return false;
        UINT32 idx = 0;
        BOOL exists = FALSE;
        return SUCCEEDED(collection->FindFamilyName(name, &idx, &exists)) && exists;
    }

    std::wstring ChooseTextFont(IDWriteFactory* factory)
    {
        CString dlg_font = CBaseDialog::GetDialogFontName();
        if (!dlg_font.IsEmpty() && HasDWriteFontFamily(factory, dlg_font.GetString()))
            return std::wstring(dlg_font.GetString());
        if (HasDWriteFontFamily(factory, L"Segoe UI Variable Text"))
            return L"Segoe UI Variable Text";
        return L"Segoe UI";
    }

    std::wstring ChooseDisplayFont(IDWriteFactory* factory, const std::wstring& fallback)
    {
        const std::wstring& bcp = theApp.m_str_table.GetLanguageInfo().bcp_47;
        const bool is_cjk = (bcp.rfind(L"zh", 0) == 0 || bcp.rfind(L"ja", 0) == 0 || bcp.rfind(L"ko", 0) == 0);
        if (!is_cjk && HasDWriteFontFamily(factory, L"Segoe UI Variable Display"))
            return L"Segoe UI Variable Display";
        return fallback;
    }

    UINT32 FindUnitStart(const std::wstring& value)
    {
        const size_t sp = value.rfind(L' ');
        if (sp == std::wstring::npos || sp == 0 || sp + 1 >= value.size())
            return UINT32_MAX;
        if (!std::iswdigit(value[sp - 1]) || value.find_first_of(L"0123456789", sp) != std::wstring::npos)
            return UINT32_MAX;
        return static_cast<UINT32>(sp);
    }

    /////////////////////////////////////////////////////////////////////////
    // WIC PNG writer for --render-history

    bool SaveWicBitmapPng(const std::wstring& path, IWICBitmapSource* source)
    {
        IWICImagingFactory* wic = CWICFactory::GetWIC();
        if (wic == nullptr || source == nullptr)
            return false;
        ComPtr<IWICFormatConverter> converter;
        if (FAILED(wic->CreateFormatConverter(&converter))
            || FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
            return false;
        UINT w = 0, h = 0;
        converter->GetSize(&w, &h);
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        if (FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
            || FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
            || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))
            || FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr))
            || FAILED(frame->SetSize(w, h)))
            return false;
        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&fmt)) || FAILED(frame->WriteSource(converter.Get(), nullptr))
            || FAILED(frame->Commit()) || FAILED(encoder->Commit()))
            return false;
        return true;
    }

    std::string Utf8Encode(const std::wstring& s)
    {
        if (s.empty()) return {};
        const int len = ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
        if (len <= 0) return {};
        std::string out(static_cast<size_t>(len), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len, nullptr, nullptr);
        return out;
    }

    std::wstring EscapeCsvField(const std::wstring& field)
    {
        if (field.find_first_of(L",\"\r\n") == std::wstring::npos)
            return field;
        std::wstring out = L"\"";
        for (wchar_t ch : field)
        {
            if (ch == L'"') out += L"\"\"";
            else out += ch;
        }
        out += L"\"";
        return out;
    }
}

/////////////////////////////////////////////////////////////////////////////
// CHistoryTrafficDlg::Impl

struct CHistoryTrafficDlg::Impl
{
    CHistoryTrafficDlg* owner{};
    deque<HistoryTraffic>& source_traffics;

    // Mode & test flags
    bool test_mode{ false };
    std::wstring test_connection_override;
    SimpleDate today{};
    int locale_first_dow{ 1 };
    WeekStartPref week_start_pref{ WeekStartPref::Locale };

    // Theme & DPI
    ThemeMode theme{ ThemeMode::Dark };
    Palette pal{};
    UINT dpi{ 96 };
    float scale{ 1.f };
    float view_w{ static_cast<float>(DEFAULT_W_DIP) };
    float view_h{ static_cast<float>(DEFAULT_H_DIP) };

    // Snapshot data (sorted ascending by date for fast lookup & range queries)
    std::map<int, DayRecord> by_date;
    SimpleDate earliest_date{};
    SimpleDate latest_date{};
    int recorded_days{ 0 };
    unsigned __int64 last_live_up_kb{ 0 };
    unsigned __int64 last_live_down_kb{ 0 };

    // Summary cards (Today, This week, This month, This year, All time)
    SummaryBucket summaries[5];
    D2D1_RECT_F summary_rects[5]{};

    // Active view state
    ViewMode view_mode{ ViewMode::Chart };
    ChartGranularity chart_gran{ ChartGranularity::Days };

    // Chart navigation & data
    int chart_year{ 2026 };
    int chart_month{ 11 };          // for Days mode
    int64_t chart_week_end{ 0 };    // end week start-day for Weeks mode
    int chart_month_end_ym{ 0 };    // year*12 + (month-1) for Months mode (12-month window)
    int chart_year_end{ 2026 };     // end year for Years mode (up to 12 years)
    std::vector<ChartBar> chart_bars;
    AxisScale chart_axis{};
    int chart_selected{ -1 };
    int chart_hover{ -1 };
    std::wstring chart_period_label;
    std::wstring chart_avg_label;
    D2D1_RECT_F chart_plot_rect{};

    // Table state & data
    HistoryTrafficViewType table_group{ HistoryTrafficViewType::HV_DAY };
    bool table_log_scale{ false };
    TableSortCol table_sort_col{ TableSortCol::Date };
    bool table_sort_desc{ true };
    std::vector<TableRow> table_rows;
    unsigned __int64 table_max_total{ 0 };
    int table_selected{ 0 };
    int table_hover{ -1 };
    float table_scroll_y{ 0.f };
    float table_max_scroll{ 0.f };
    D2D1_RECT_F table_body_rect{};
    D2D1_RECT_F table_scroll_track{};
    D2D1_RECT_F table_scroll_thumb{};
    bool dragging_scroll{ false };
    float drag_start_y{ 0.f };
    float drag_start_scroll{ 0.f };
    bool scroll_hover{ false };

    // Calendar state & data
    int cal_year{ 2026 };
    int cal_month{ 11 };
    int cal_rows{ 5 };
    CalCell cal_grid[6][7]{};
    SimpleDate cal_selected{};
    int cal_hover_r{ -1 };
    int cal_hover_c{ -1 };
    unsigned __int64 cal_month_down_kb{ 0 };
    unsigned __int64 cal_month_up_kb{ 0 };
    D2D1_RECT_F cal_grid_rect{};

    // Interactive controls & keyboard focus
    std::vector<HitControl> controls;
    HitKind hover_kind{ HitKind::None };
    int hover_param{ 0 };
    bool focus_visible{ false };
    bool has_window_focus{ false };
    int focus_index{ -1 }; // index into controls (or Canvas)
    HitKind focus_kind{ HitKind::Canvas };
    int focus_param{ 0 };
    bool tracking_mouse{ false };

    // Transient toast feedback ("Copied" / "Exported CSV")
    std::wstring toast_text;

    // Direct2D / DirectWrite objects
    ComPtr<ID2D1Factory> d2d_factory;
    ComPtr<ID2D1HwndRenderTarget> hwnd_rt;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1StrokeStyle> round_stroke;
    ComPtr<ID2D1StrokeStyle> dash_stroke;
    ComPtr<IDWriteTextFormat> formats[TS_COUNT];
    ComPtr<IDWriteInlineObject> ellipsis[TS_COUNT];
    ComPtr<IDWriteTypography> tabular_typo;
    std::wstring text_font;
    std::wstring display_font;

    Impl(CHistoryTrafficDlg* dlg, deque<HistoryTraffic>& traffics)
        : owner(dlg), source_traffics(traffics)
    {
        locale_first_dow = QueryLocaleFirstDayOfWeek();
        table_group = theApp.m_cfg_data.m_view_type;
        table_log_scale = theApp.m_cfg_data.m_use_log_scale;
        today = LocalToday();
    }

    int EffectiveFirstDow() const
    {
        switch (week_start_pref)
        {
        case WeekStartPref::Sunday: return 0;
        case WeekStartPref::Monday: return 1;
        default: return locale_first_dow;
        }
    }

    std::wstring GetConnectionSubtitle() const
    {
        if (!test_connection_override.empty())
            return test_connection_override;
        const NetDetail net = CDetailData::Instance().GetNet();
        if (net.all_connections || theApp.m_cfg_data.m_select_all)
            return LangText(IDS_FLY_ALL_CONNECTIONS);
        if (net.adapter.valid)
        {
            std::wstring s = net.adapter.value.friendly_name;
            if (!net.adapter.value.description.empty() && net.adapter.value.description != s)
            {
                if (!s.empty()) s += L" · ";
                s += net.adapter.value.description;
            }
            if (!s.empty())
                return s;
        }
        if (!theApp.m_cfg_data.m_connection_name.empty())
            return CCommon::StrToUnicode(theApp.m_cfg_data.m_connection_name.c_str());
        return LangText(theApp.m_cfg_data.m_auto_select ? IDS_AUTO : IDS_NO_CONNECTION);
    }

    /////////////////////////////////////////////////////////////////////////
    // Data Snapshot & Aggregation

    void LoadSnapshot(bool preserve_nav)
    {
        by_date.clear();
        for (const auto& h : source_traffics)
        {
            if (h.year < 1970 || h.year > 3000 || h.month < 1 || h.month > 12 || h.day < 1 || h.day > 31)
                continue;
            const SimpleDate d{ h.year, h.month, h.day };
            auto& rec = by_date[d.Key()];
            if (rec.date.year == 0 || rec.date != d)
            {
                rec.date = d;
                rec.up_kb = h.up_kBytes;
                rec.down_kb = h.down_kBytes;
                rec.mixed = h.mixed;
            }
            else
            {
                rec.up_kb += h.up_kBytes;
                rec.down_kb += h.down_kBytes;
                rec.mixed = rec.mixed && h.mixed;
            }
        }

        if (!test_mode)
        {
            today = LocalToday();
            const unsigned __int64 live_up_kb = theApp.m_today_up_traffic / 1024ULL;
            const unsigned __int64 live_down_kb = theApp.m_today_down_traffic / 1024ULL;
            last_live_up_kb = live_up_kb;
            last_live_down_kb = live_down_kb;
            auto& rec = by_date[today.Key()];
            rec.date = today;
            if (live_up_kb > rec.up_kb) rec.up_kb = live_up_kb;
            if (live_down_kb > rec.down_kb) rec.down_kb = live_down_kb;
            if (live_up_kb > 0 || live_down_kb > 0) rec.mixed = false;
        }
        else if (!by_date.empty())
        {
            today = by_date.rbegin()->second.date;
        }

        recorded_days = 0;
        earliest_date = today;
        latest_date = today;
        bool first_non_empty = true;
        for (const auto& kv : by_date)
        {
            if (kv.second.Total() > 0)
            {
                recorded_days++;
                if (first_non_empty)
                {
                    earliest_date = kv.second.date;
                    first_non_empty = false;
                }
                latest_date = kv.second.date;
            }
        }
        if (first_non_empty && !by_date.empty())
        {
            earliest_date = by_date.begin()->second.date;
            latest_date = by_date.rbegin()->second.date;
        }

        if (!preserve_nav)
        {
            chart_year = today.year;
            chart_month = today.month;
            chart_week_end = WeekStartDays(DaysFromCivil(today), EffectiveFirstDow());
            chart_month_end_ym = today.year * 12 + (today.month - 1);
            chart_year_end = today.year;
            cal_year = today.year;
            cal_month = today.month;
            cal_selected = today;
        }

        ComputeSummaries();
        BuildChartBars(!preserve_nav);
        BuildTableRows();
        BuildCalendarGrid();
    }

    bool RefreshLiveTodayIfChanged()
    {
        if (test_mode)
            return false;
        const SimpleDate now_today = LocalToday();
        const unsigned __int64 live_up_kb = theApp.m_today_up_traffic / 1024ULL;
        const unsigned __int64 live_down_kb = theApp.m_today_down_traffic / 1024ULL;
        if (now_today == today && live_up_kb == last_live_up_kb && live_down_kb == last_live_down_kb)
            return false;
        LoadSnapshot(true);
        return true;
    }

    void ComputeSummaries()
    {
        const wchar_t* labels[5]{
            IDS_NET_USAGE_TODAY, IDS_NET_USAGE_THIS_WEEK, IDS_NET_USAGE_THIS_MONTH,
            IDS_NET_USAGE_THIS_YEAR, IDS_NET_USAGE_ALL_TIME
        };
        for (int i = 0; i < 5; i++)
        {
            summaries[i] = SummaryBucket{};
            summaries[i].label = LangText(labels[i]);
            summaries[i].is_today = (i == 0);
        }

        const int64_t today_days = DaysFromCivil(today);
        const int64_t week_start = WeekStartDays(today_days, EffectiveFirstDow());
        const int64_t week_end = week_start + 6;

        for (const auto& kv : by_date)
        {
            const DayRecord& r = kv.second;
            const int64_t d = DaysFromCivil(r.date);
            // All time
            summaries[4].down_kb += r.down_kb;
            summaries[4].up_kb += r.up_kb;
            // This year
            if (r.date.year == today.year)
            {
                summaries[3].down_kb += r.down_kb;
                summaries[3].up_kb += r.up_kb;
            }
            // This month
            if (r.date.year == today.year && r.date.month == today.month)
            {
                summaries[2].down_kb += r.down_kb;
                summaries[2].up_kb += r.up_kb;
            }
            // This week
            if (d >= week_start && d <= week_end)
            {
                summaries[1].down_kb += r.down_kb;
                summaries[1].up_kb += r.up_kb;
            }
            // Today
            if (r.date == today)
            {
                summaries[0].down_kb += r.down_kb;
                summaries[0].up_kb += r.up_kb;
            }
        }
    }

    void BuildChartBars(bool reset_selection = true)
    {
        chart_bars.clear();
        chart_hover = -1;
        unsigned __int64 max_total = 0;
        unsigned __int64 sum_total = 0;
        int active_count = 0;

        const int first_dow = EffectiveFirstDow();
        const int64_t today_days = DaysFromCivil(today);
        const int64_t cur_week_start = WeekStartDays(today_days, first_dow);

        if (chart_gran == ChartGranularity::Days)
        {
            const int dim = CCalendarHelper::DaysInMonth(chart_year, chart_month);
            chart_period_label = FormatMonthYear(chart_year, chart_month);
            for (int day = 1; day <= dim; day++)
            {
                const SimpleDate d{ chart_year, chart_month, day };
                ChartBar b;
                b.ref_date = d;
                b.x_label = std::to_wstring(day);
                b.title = FormatFullDate(d);
                b.is_current = (d == today);
                auto it = by_date.find(d.Key());
                if (it != by_date.end())
                {
                    b.down_kb = it->second.down_kb;
                    b.up_kb = it->second.up_kb;
                    b.mixed = it->second.mixed;
                }
                if (b.Total() > max_total) max_total = b.Total();
                if (b.Total() > 0) { sum_total += b.Total(); active_count++; }
                chart_bars.push_back(std::move(b));
            }
            const unsigned __int64 avg = active_count > 0 ? (sum_total / static_cast<unsigned __int64>(active_count)) : 0;
            chart_avg_label = LangFormat(IDS_NET_USAGE_AVG_DAY, { FormatKBytesCompact(avg).c_str() });
        }
        else if (chart_gran == ChartGranularity::Weeks)
        {
            constexpr int NUM_WEEKS = 12;
            const int64_t first_ws = chart_week_end - (NUM_WEEKS - 1) * 7;
            const SimpleDate range_start = CivilFromDays(first_ws);
            const SimpleDate range_end = CivilFromDays(chart_week_end + 6);
            chart_period_label = FormatShortDayMonth(range_start) + L" – " + FormatShortDayMonth(range_end) + L", " + std::to_wstring(range_end.year);

            for (int w = 0; w < NUM_WEEKS; w++)
            {
                const int64_t ws = first_ws + w * 7;
                const SimpleDate sd = CivilFromDays(ws);
                const SimpleDate ed = CivilFromDays(ws + 6);
                ChartBar b;
                b.ref_date = sd;
                b.x_label = FormatShortDayMonth(sd);
                b.title = FormatShortDayMonth(sd) + L" – " + FormatShortDayMonth(ed) + L", " + std::to_wstring(ed.year);
                b.is_current = (ws == cur_week_start);
                bool any_data = false, all_mixed = true;
                for (int off = 0; off < 7; off++)
                {
                    const SimpleDate dd = CivilFromDays(ws + off);
                    auto it = by_date.find(dd.Key());
                    if (it != by_date.end() && it->second.Total() > 0)
                    {
                        b.down_kb += it->second.down_kb;
                        b.up_kb += it->second.up_kb;
                        any_data = true;
                        if (!it->second.mixed) all_mixed = false;
                    }
                }
                b.mixed = any_data && all_mixed;
                if (b.Total() > max_total) max_total = b.Total();
                if (b.Total() > 0) { sum_total += b.Total(); active_count++; }
                chart_bars.push_back(std::move(b));
            }
            const unsigned __int64 avg = active_count > 0 ? (sum_total / static_cast<unsigned __int64>(active_count)) : 0;
            chart_avg_label = LangFormat(IDS_NET_USAGE_AVG_WEEK, { FormatKBytesCompact(avg).c_str() });
        }
        else if (chart_gran == ChartGranularity::Months)
        {
            constexpr int NUM_MONTHS = 12;
            const int start_ym = chart_month_end_ym - (NUM_MONTHS - 1);
            const SimpleDate sd{ start_ym / 12, (start_ym % 12) + 1, 1 };
            const SimpleDate ed{ chart_month_end_ym / 12, (chart_month_end_ym % 12) + 1, 1 };
            chart_period_label = FormatShortMonth(sd.year, sd.month) + L" " + std::to_wstring(sd.year)
                + L" – " + FormatShortMonth(ed.year, ed.month) + L" " + std::to_wstring(ed.year);

            for (int i = 0; i < NUM_MONTHS; i++)
            {
                const int ym = start_ym + i;
                const int y = ym / 12;
                const int m = (ym % 12) + 1;
                ChartBar b;
                b.ref_date = { y, m, 1 };
                b.x_label = FormatShortMonth(y, m);
                b.title = FormatMonthYear(y, m);
                b.is_current = (y == today.year && m == today.month);
                bool any_data = false, all_mixed = true;
                for (const auto& kv : by_date)
                {
                    if (kv.second.date.year == y && kv.second.date.month == m && kv.second.Total() > 0)
                    {
                        b.down_kb += kv.second.down_kb;
                        b.up_kb += kv.second.up_kb;
                        any_data = true;
                        if (!kv.second.mixed) all_mixed = false;
                    }
                }
                b.mixed = any_data && all_mixed;
                if (b.Total() > max_total) max_total = b.Total();
                if (b.Total() > 0) { sum_total += b.Total(); active_count++; }
                chart_bars.push_back(std::move(b));
            }
            const unsigned __int64 avg = active_count > 0 ? (sum_total / static_cast<unsigned __int64>(active_count)) : 0;
            chart_avg_label = LangFormat(IDS_NET_USAGE_AVG_MONTH, { FormatKBytesCompact(avg).c_str() });
        }
        else // Years
        {
            const int min_y = earliest_date.year;
            const int max_y = (std::max)(today.year, latest_date.year);
            const int span = (std::min)(12, (std::max)(1, max_y - min_y + 1));
            const int end_y = (std::max)(min_y, (std::min)(chart_year_end, max_y));
            const int start_y = (std::max)(min_y, end_y - span + 1);
            chart_period_label = (start_y == end_y)
                ? std::to_wstring(start_y)
                : (std::to_wstring(start_y) + L" – " + std::to_wstring(end_y));

            for (int y = start_y; y <= end_y; y++)
            {
                ChartBar b;
                b.ref_date = { y, 1, 1 };
                b.x_label = std::to_wstring(y);
                b.title = std::to_wstring(y);
                b.is_current = (y == today.year);
                bool any_data = false, all_mixed = true;
                for (const auto& kv : by_date)
                {
                    if (kv.second.date.year == y && kv.second.Total() > 0)
                    {
                        b.down_kb += kv.second.down_kb;
                        b.up_kb += kv.second.up_kb;
                        any_data = true;
                        if (!kv.second.mixed) all_mixed = false;
                    }
                }
                b.mixed = any_data && all_mixed;
                if (b.Total() > max_total) max_total = b.Total();
                if (b.Total() > 0) { sum_total += b.Total(); active_count++; }
                chart_bars.push_back(std::move(b));
            }
            const unsigned __int64 avg = active_count > 0 ? (sum_total / static_cast<unsigned __int64>(active_count)) : 0;
            chart_avg_label = LangFormat(IDS_NET_USAGE_AVG_YEAR, { FormatKBytesCompact(avg).c_str() });
        }

        chart_axis = ComputeNiceAxisScale(max_total);

        if (reset_selection || chart_selected < 0 || chart_selected >= static_cast<int>(chart_bars.size()))
        {
            chart_selected = -1;
            // Prefer current period (Today / This week / This month / This year)
            for (int i = static_cast<int>(chart_bars.size()) - 1; i >= 0; i--)
            {
                if (chart_bars[static_cast<size_t>(i)].is_current)
                {
                    chart_selected = i;
                    break;
                }
            }
            // Otherwise select the latest non-empty bar
            if (chart_selected < 0)
            {
                for (int i = static_cast<int>(chart_bars.size()) - 1; i >= 0; i--)
                {
                    if (chart_bars[static_cast<size_t>(i)].Total() > 0)
                    {
                        chart_selected = i;
                        break;
                    }
                }
            }
            if (chart_selected < 0 && !chart_bars.empty())
                chart_selected = static_cast<int>(chart_bars.size()) - 1;
        }
    }

    void BuildTableRows()
    {
        table_rows.clear();
        table_max_total = 0;
        const int first_dow = EffectiveFirstDow();

        if (table_group == HistoryTrafficViewType::HV_DAY)
        {
            for (const auto& kv : by_date)
            {
                const DayRecord& r = kv.second;
                if (r.Total() == 0 && r.date != today)
                    continue;
                TableRow row;
                row.sort_key = DaysFromCivil(r.date);
                const int dow = WeekdayFromDays(row.sort_key);
                row.label = FormatIsoDate(r.date) + L" (" + WeekdayShortName(dow) + L")";
                row.down_kb = r.down_kb;
                row.up_kb = r.up_kb;
                row.mixed = r.mixed;
                if (row.Total() > table_max_total) table_max_total = row.Total();
                table_rows.push_back(std::move(row));
            }
        }
        else
        {
            struct Agg
            {
                int64_t key{};
                std::wstring label;
                unsigned __int64 down_kb{};
                unsigned __int64 up_kb{};
                bool all_mixed{ true };
            };
            std::map<int64_t, Agg> groups;
            for (const auto& kv : by_date)
            {
                const DayRecord& r = kv.second;
                if (r.Total() == 0 && r.date != today)
                    continue;
                int64_t gk = 0;
                std::wstring glabel;
                if (table_group == HistoryTrafficViewType::HV_WEEK)
                {
                    const int64_t ws = WeekStartDays(DaysFromCivil(r.date), first_dow);
                    gk = ws;
                    const SimpleDate sd = CivilFromDays(ws);
                    const SimpleDate ed = CivilFromDays(ws + 6);
                    glabel = FormatIsoDate(sd) + L" – " + FormatShortDayMonth(ed);
                }
                else if (table_group == HistoryTrafficViewType::HV_MONTH)
                {
                    gk = static_cast<int64_t>(r.date.year) * 100 + r.date.month;
                    wchar_t buf[16]{};
                    swprintf_s(buf, L"%04d-%02d", r.date.year, r.date.month);
                    glabel = buf;
                }
                else if (table_group == HistoryTrafficViewType::HV_QUARTER)
                {
                    const int q = (r.date.month - 1) / 3 + 1;
                    gk = static_cast<int64_t>(r.date.year) * 10 + q;
                    wchar_t buf[16]{};
                    swprintf_s(buf, L"%04d Q%d", r.date.year, q);
                    glabel = buf;
                }
                else // HV_YEAR
                {
                    gk = r.date.year;
                    glabel = std::to_wstring(r.date.year);
                }
                auto& a = groups[gk];
                if (a.label.empty())
                {
                    a.key = gk;
                    a.label = glabel;
                }
                a.down_kb += r.down_kb;
                a.up_kb += r.up_kb;
                if (!r.mixed) a.all_mixed = false;
            }
            for (const auto& kv : groups)
            {
                TableRow row;
                row.sort_key = kv.second.key;
                row.label = kv.second.label;
                row.down_kb = kv.second.down_kb;
                row.up_kb = kv.second.up_kb;
                row.mixed = kv.second.all_mixed;
                if (row.Total() > table_max_total) table_max_total = row.Total();
                table_rows.push_back(std::move(row));
            }
        }

        SortTableRows();
        if (table_selected >= static_cast<int>(table_rows.size()))
            table_selected = table_rows.empty() ? -1 : static_cast<int>(table_rows.size()) - 1;
        if (table_selected < 0 && !table_rows.empty())
            table_selected = 0;
        ClampTableScroll();
    }

    void SortTableRows()
    {
        std::stable_sort(table_rows.begin(), table_rows.end(), [&](const TableRow& a, const TableRow& b) {
            int cmp = 0;
            switch (table_sort_col)
            {
            case TableSortCol::Download:
                cmp = (a.down_kb < b.down_kb) ? -1 : (a.down_kb > b.down_kb) ? 1 : 0;
                break;
            case TableSortCol::Upload:
                cmp = (a.up_kb < b.up_kb) ? -1 : (a.up_kb > b.up_kb) ? 1 : 0;
                break;
            case TableSortCol::Total:
                cmp = (a.Total() < b.Total()) ? -1 : (a.Total() > b.Total()) ? 1 : 0;
                break;
            default:
                cmp = (a.sort_key < b.sort_key) ? -1 : (a.sort_key > b.sort_key) ? 1 : 0;
                break;
            }
            if (cmp == 0)
                cmp = (a.sort_key < b.sort_key) ? -1 : (a.sort_key > b.sort_key) ? 1 : 0;
            return table_sort_desc ? (cmp > 0) : (cmp < 0);
        });
    }

    void ClampTableScroll()
    {
        const float body_h = (std::max)(0.f, table_body_rect.bottom - table_body_rect.top);
        const float content_h = static_cast<float>(table_rows.size()) * TABLE_ROW_H;
        table_max_scroll = (std::max)(0.f, content_h - body_h);
        if (table_scroll_y < 0.f) table_scroll_y = 0.f;
        if (table_scroll_y > table_max_scroll) table_scroll_y = table_max_scroll;
    }

    void EnsureTableRowVisible(int idx)
    {
        if (idx < 0 || idx >= static_cast<int>(table_rows.size()))
            return;
        const float body_h = (std::max)(TABLE_ROW_H, table_body_rect.bottom - table_body_rect.top);
        const float row_top = static_cast<float>(idx) * TABLE_ROW_H;
        const float row_bot = row_top + TABLE_ROW_H;
        if (row_top < table_scroll_y)
            table_scroll_y = row_top;
        else if (row_bot > table_scroll_y + body_h)
            table_scroll_y = row_bot - body_h;
        ClampTableScroll();
    }

    void BuildCalendarGrid()
    {
        for (int r = 0; r < 6; r++)
            for (int c = 0; c < 7; c++)
                cal_grid[r][c] = CalCell{};

        cal_month_down_kb = 0;
        cal_month_up_kb = 0;
        cal_hover_r = -1;
        cal_hover_c = -1;

        const int dim = CCalendarHelper::DaysInMonth(cal_year, cal_month);
        const int first_dow = EffectiveFirstDow();
        const int first_weekday = WeekdayFromDays(DaysFromCivil(cal_year, cal_month, 1));
        const int lead = (first_weekday - first_dow + 7) % 7;
        cal_rows = ((lead + dim) <= 35) ? 5 : 6;

        unsigned __int64 month_peak = 0;
        for (int day = 1; day <= dim; day++)
        {
            const int idx = lead + (day - 1);
            const int r = idx / 7;
            const int c = idx % 7;
            if (r >= 6) break;
            CalCell& cell = cal_grid[r][c];
            cell.day = day;
            cell.date = { cal_year, cal_month, day };
            cell.is_today = (cell.date == today);
            auto it = by_date.find(cell.date.Key());
            if (it != by_date.end())
            {
                cell.down_kb = it->second.down_kb;
                cell.up_kb = it->second.up_kb;
                cell.mixed = it->second.mixed;
                cal_month_down_kb += cell.down_kb;
                cal_month_up_kb += cell.up_kb;
                if (cell.Total() > month_peak)
                    month_peak = cell.Total();
            }
        }

        // Compute heat levels 0..5 relative to month peak (linear buckets so low/medium/peak days
        // span all five shades cleanly instead of compressing near the top)
        const double ref_peak = (std::max)(static_cast<double>(month_peak), 1024.0);
        for (int r = 0; r < cal_rows; r++)
        {
            for (int c = 0; c < 7; c++)
            {
                CalCell& cell = cal_grid[r][c];
                if (cell.day == 0 || cell.Total() == 0)
                {
                    cell.heat_level = 0;
                    continue;
                }
                const double ratio = static_cast<double>(cell.Total()) / ref_peak;
                if (ratio < 0.22) cell.heat_level = 1;
                else if (ratio < 0.42) cell.heat_level = 2;
                else if (ratio < 0.64) cell.heat_level = 3;
                else if (ratio < 0.84) cell.heat_level = 4;
                else cell.heat_level = 5;
            }
        }

        if (cal_selected.year != cal_year || cal_selected.month != cal_month)
        {
            if (today.year == cal_year && today.month == cal_month)
                cal_selected = today;
            else
                cal_selected = { cal_year, cal_month, 1 };
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Navigation Actions

    bool CanGoNext() const
    {
        if (view_mode == ViewMode::Calendar)
            return (cal_year < today.year) || (cal_year == today.year && cal_month < today.month);
        if (view_mode == ViewMode::Chart)
        {
            switch (chart_gran)
            {
            case ChartGranularity::Days:
                return (chart_year < today.year) || (chart_year == today.year && chart_month < today.month);
            case ChartGranularity::Weeks:
                return chart_week_end < WeekStartDays(DaysFromCivil(today), EffectiveFirstDow());
            case ChartGranularity::Months:
                return chart_month_end_ym < (today.year * 12 + (today.month - 1));
            case ChartGranularity::Years:
                return chart_year_end < (std::max)(today.year, latest_date.year);
            }
        }
        return false;
    }

    bool CanGoPrev() const
    {
        if (view_mode == ViewMode::Calendar)
            return (cal_year > earliest_date.year) || (cal_year == earliest_date.year && cal_month > 1);
        if (view_mode == ViewMode::Chart)
        {
            switch (chart_gran)
            {
            case ChartGranularity::Days:
                return (chart_year > earliest_date.year) || (chart_year == earliest_date.year && chart_month > 1);
            case ChartGranularity::Weeks:
                return (chart_week_end - 11 * 7) > WeekStartDays(DaysFromCivil(earliest_date), EffectiveFirstDow());
            case ChartGranularity::Months:
                return (chart_month_end_ym - 11) > (earliest_date.year * 12 + (earliest_date.month - 1));
            case ChartGranularity::Years:
                return (chart_year_end - 11) > earliest_date.year;
            }
        }
        return false;
    }

    bool IsAtTodayPeriod() const
    {
        if (view_mode == ViewMode::Calendar)
            return cal_year == today.year && cal_month == today.month;
        if (view_mode == ViewMode::Chart)
        {
            switch (chart_gran)
            {
            case ChartGranularity::Days: return chart_year == today.year && chart_month == today.month;
            case ChartGranularity::Weeks: return chart_week_end == WeekStartDays(DaysFromCivil(today), EffectiveFirstDow());
            case ChartGranularity::Months: return chart_month_end_ym == (today.year * 12 + (today.month - 1));
            case ChartGranularity::Years: return chart_year_end == (std::max)(today.year, latest_date.year);
            }
        }
        return true;
    }

    void StepPeriod(int delta)
    {
        if (delta < 0 && !CanGoPrev()) return;
        if (delta > 0 && !CanGoNext()) return;

        if (view_mode == ViewMode::Calendar)
        {
            int ym = cal_year * 12 + (cal_month - 1) + delta;
            cal_year = ym / 12;
            cal_month = (ym % 12) + 1;
            BuildCalendarGrid();
        }
        else if (view_mode == ViewMode::Chart)
        {
            switch (chart_gran)
            {
            case ChartGranularity::Days:
            {
                int ym = chart_year * 12 + (chart_month - 1) + delta;
                chart_year = ym / 12;
                chart_month = (ym % 12) + 1;
                break;
            }
            case ChartGranularity::Weeks:
            {
                const int64_t cur_ws = WeekStartDays(DaysFromCivil(today), EffectiveFirstDow());
                chart_week_end += static_cast<int64_t>(delta) * 12 * 7;
                if (chart_week_end > cur_ws) chart_week_end = cur_ws;
                break;
            }
            case ChartGranularity::Months:
            {
                const int cur_ym = today.year * 12 + (today.month - 1);
                chart_month_end_ym += delta * 12;
                if (chart_month_end_ym > cur_ym) chart_month_end_ym = cur_ym;
                break;
            }
            case ChartGranularity::Years:
            {
                const int max_y = (std::max)(today.year, latest_date.year);
                chart_year_end += delta * 12;
                if (chart_year_end > max_y) chart_year_end = max_y;
                break;
            }
            }
            BuildChartBars(true);
        }
        UpdateAccessibility();
        Invalidate();
    }

    void JumpToToday()
    {
        chart_year = today.year;
        chart_month = today.month;
        chart_week_end = WeekStartDays(DaysFromCivil(today), EffectiveFirstDow());
        chart_month_end_ym = today.year * 12 + (today.month - 1);
        chart_year_end = (std::max)(today.year, latest_date.year);
        cal_year = today.year;
        cal_month = today.month;
        cal_selected = today;
        BuildChartBars(true);
        BuildCalendarGrid();
        UpdateAccessibility();
        Invalidate();
    }

    /////////////////////////////////////////////////////////////////////////
    // Copy & CSV Export

    std::wstring FormatCurrentSelectionForCopy() const
    {
        if (view_mode == ViewMode::Chart)
        {
            if (chart_selected >= 0 && chart_selected < static_cast<int>(chart_bars.size()))
            {
                const ChartBar& b = chart_bars[static_cast<size_t>(chart_selected)];
                if (b.mixed)
                    return b.title + L"\t" + LangText(IDS_NET_USAGE_TOTAL) + L": " + FormatKBytesStandard(b.Total());
                return b.title + L"\t" + LangText(IDS_DOWNLOAD) + L": " + FormatKBytesStandard(b.down_kb)
                    + L"\t" + LangText(IDS_UPLOAD) + L": " + FormatKBytesStandard(b.up_kb)
                    + L"\t" + LangText(IDS_NET_USAGE_TOTAL) + L": " + FormatKBytesStandard(b.Total());
            }
        }
        else if (view_mode == ViewMode::Table)
        {
            if (table_selected >= 0 && table_selected < static_cast<int>(table_rows.size()))
            {
                const TableRow& r = table_rows[static_cast<size_t>(table_selected)];
                const std::wstring dn = r.mixed ? L"-" : FormatKBytesStandard(r.down_kb);
                const std::wstring up = r.mixed ? L"-" : FormatKBytesStandard(r.up_kb);
                return r.label + L"\t" + dn + L"\t" + up + L"\t" + FormatKBytesStandard(r.Total());
            }
        }
        else if (view_mode == ViewMode::Calendar)
        {
            auto it = by_date.find(cal_selected.Key());
            const unsigned __int64 dn = (it != by_date.end()) ? it->second.down_kb : 0;
            const unsigned __int64 up = (it != by_date.end()) ? it->second.up_kb : 0;
            const bool mixed = (it != by_date.end()) && it->second.mixed;
            if (mixed)
                return FormatFullDate(cal_selected) + L"\t" + LangText(IDS_NET_USAGE_TOTAL) + L": " + FormatKBytesStandard(dn + up);
            return FormatFullDate(cal_selected) + L"\t" + LangText(IDS_DOWNLOAD) + L": " + FormatKBytesStandard(dn)
                + L"\t" + LangText(IDS_UPLOAD) + L": " + FormatKBytesStandard(up)
                + L"\t" + LangText(IDS_NET_USAGE_TOTAL) + L": " + FormatKBytesStandard(dn + up);
        }
        return {};
    }

    void ShowToast(const std::wstring& msg)
    {
        toast_text = msg;
        if (owner != nullptr && owner->GetSafeHwnd() != nullptr)
        {
            owner->KillTimer(TOAST_TIMER_ID);
            owner->SetTimer(TOAST_TIMER_ID, TOAST_DURATION_MS, nullptr);
            Invalidate();
        }
    }

    void CopySelection()
    {
        const std::wstring text = FormatCurrentSelectionForCopy();
        if (!text.empty() && CCommon::CopyStringToClipboard(text))
            ShowToast(LangText(IDS_NET_USAGE_COPIED));
    }

    void CopyAllTableText()
    {
        if (table_rows.empty())
            return;
        std::wstring out = LangText(IDS_DATE) + L"\t" + LangText(IDS_DOWNLOAD) + L"\t"
            + LangText(IDS_UPLOAD) + L"\t" + LangText(IDS_NET_USAGE_TOTAL) + L"\r\n";
        for (const auto& r : table_rows)
        {
            out += r.label + L"\t" + (r.mixed ? L"-" : FormatKBytesStandard(r.down_kb))
                + L"\t" + (r.mixed ? L"-" : FormatKBytesStandard(r.up_kb))
                + L"\t" + FormatKBytesStandard(r.Total()) + L"\r\n";
        }
        if (CCommon::CopyStringToClipboard(out))
            ShowToast(LangText(IDS_NET_USAGE_COPIED));
    }

    void ExportCsv()
    {
        if (owner == nullptr || owner->GetSafeHwnd() == nullptr)
            return;
        const std::wstring default_name = L"network_usage_" + FormatIsoDate(today) + L".csv";
        const std::wstring filter = LangText(IDS_NET_USAGE_EXPORT_FILTER);
        CFileDialog dlg(FALSE, _T("csv"), default_name.c_str(),
            OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT, filter.c_str(), owner);
        if (dlg.DoModal() != IDOK)
            return;

        std::wstring csv = L"Period,Download (KB),Upload (KB),Total (KB),Download,Upload,Total\r\n";
        for (const auto& r : table_rows)
        {
            csv += EscapeCsvField(r.label) + L","
                + (r.mixed ? L"" : std::to_wstring(r.down_kb)) + L","
                + (r.mixed ? L"" : std::to_wstring(r.up_kb)) + L","
                + std::to_wstring(r.Total()) + L","
                + EscapeCsvField(r.mixed ? L"-" : FormatKBytesStandard(r.down_kb)) + L","
                + EscapeCsvField(r.mixed ? L"-" : FormatKBytesStandard(r.up_kb)) + L","
                + EscapeCsvField(FormatKBytesStandard(r.Total())) + L"\r\n";
        }

        const std::string utf8 = "\xEF\xBB\xBF" + Utf8Encode(csv);
        HANDLE hFile = ::CreateFileW(dlg.GetPathName().GetString(), GENERIC_WRITE, 0, nullptr,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        bool ok = false;
        if (hFile != INVALID_HANDLE_VALUE)
        {
            DWORD written = 0;
            ok = (::WriteFile(hFile, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr) != FALSE)
                && (written == utf8.size());
            ::CloseHandle(hFile);
        }
        if (ok)
            ShowToast(LangText(IDS_NET_USAGE_EXPORT_DONE));
        else
            CheckitMessageBox(owner->GetSafeHwnd(), LangText(IDS_NET_USAGE_TITLE), LangText(IDS_NET_USAGE_EXPORT_FAILED), MB_OK | MB_ICONWARNING);
    }

    /////////////////////////////////////////////////////////////////////////
    // Direct2D & DirectWrite Resource Management

    bool EnsureFactory()
    {
        if (d2d_factory)
            return true;
        ID2D1Factory* f = CD2D1Support::GetFactory();
        if (f == nullptr)
            return false;
        d2d_factory = f;
        d2d_factory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
            nullptr, 0, &round_stroke);
        const float dashes[]{ 3.f, 3.f };
        d2d_factory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10.f, D2D1_DASH_STYLE_CUSTOM, 0.f),
            dashes, 2, &dash_stroke);
        return true;
    }

    bool EnsureTextFormats()
    {
        if (formats[0])
            return true;
        IDWriteFactory* dw = CDWriteSupport::GetFactory();
        if (dw == nullptr)
            return false;
        text_font = ChooseTextFont(dw);
        display_font = ChooseDisplayFont(dw, text_font);
        const float text_scale = test_mode ? 1.f : (static_cast<float>(CBaseDialog::GetTextScalePercent()) / 100.f);
        for (int i = 0; i < TS_COUNT; i++)
        {
            const std::wstring& face = STYLE_SPECS[i].display_face ? display_font : text_font;
            const float sz = STYLE_SPECS[i].size * (std::min)(text_scale, 1.35f);
            if (FAILED(dw->CreateTextFormat(face.c_str(), nullptr, STYLE_SPECS[i].weight,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sz, L"", &formats[i])))
                return false;
            formats[i]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            formats[i]->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(formats[i].Get(), &ellipsis[i])))
            {
                const DWRITE_TRIMMING trimming{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                formats[i]->SetTrimming(&trimming, ellipsis[i].Get());
            }
        }
        if (SUCCEEDED(dw->CreateTypography(&tabular_typo)))
            tabular_typo->AddFontFeature({ DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1 });
        return true;
    }

    bool EnsureHwndTarget()
    {
        if (hwnd_rt)
            return true;
        if (owner == nullptr || owner->GetSafeHwnd() == nullptr || !EnsureFactory() || !EnsureTextFormats())
            return false;
        CRect rc;
        owner->GetClientRect(&rc);
        const UINT32 pw = static_cast<UINT32>((std::max)(1, rc.Width()));
        const UINT32 ph = static_cast<UINT32>((std::max)(1, rc.Height()));
        const auto rt_props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
            static_cast<float>(dpi), static_cast<float>(dpi));
        const auto hwnd_props = D2D1::HwndRenderTargetProperties(owner->GetSafeHwnd(), D2D1::SizeU(pw, ph));
        if (FAILED(d2d_factory->CreateHwndRenderTarget(rt_props, hwnd_props, &hwnd_rt)))
            return false;
        hwnd_rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        if (FAILED(hwnd_rt->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), &brush)))
        {
            hwnd_rt.Reset();
            return false;
        }
        return true;
    }

    void DiscardTarget()
    {
        brush.Reset();
        hwnd_rt.Reset();
    }

    ID2D1SolidColorBrush* Brush(COLORREF c, float alpha = 1.f)
    {
        brush->SetColor(ToD2D(c, alpha));
        return brush.Get();
    }

    void Invalidate()
    {
        if (owner != nullptr && owner->GetSafeHwnd() != nullptr)
            owner->Invalidate(FALSE);
    }

    void UpdateAccessibility()
    {
        if (owner == nullptr || owner->GetSafeHwnd() == nullptr)
            return;
        std::wstring desc = LangText(IDS_NET_USAGE_TITLE) + L": " + GetConnectionSubtitle();
        const std::wstring sel = FormatCurrentSelectionForCopy();
        if (!sel.empty())
            desc += L" — " + sel;
        CAccHelper::SetName(owner->GetSafeHwnd(), LangText(IDS_NET_USAGE_TITLE).c_str());
        CAccHelper::SetDescription(owner->GetSafeHwnd(), desc.c_str());
    }

    /////////////////////////////////////////////////////////////////////////
    // DirectWrite Text Drawing Helpers

    float MeasureTextWidth(TextStyle style, const std::wstring& text, float font_scale = 1.f)
    {
        IDWriteFactory* dw = CDWriteSupport::GetFactory();
        if (text.empty() || dw == nullptr || !formats[style])
            return 0.f;
        ComPtr<IDWriteTextLayout> layout;
        const UINT32 len = static_cast<UINT32>(text.size());
        if (FAILED(dw->CreateTextLayout(text.c_str(), len, formats[style].Get(), 4096.f, 128.f, &layout)))
            return 0.f;
        const DWRITE_TEXT_RANGE rng{ 0, len };
        if (font_scale < 0.999f)
            layout->SetFontSize(formats[style]->GetFontSize() * font_scale, rng);
        if (tabular_typo)
            layout->SetTypography(tabular_typo.Get(), rng);
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        return m.widthIncludingTrailingWhitespace;
    }

    void DrawTextBox(ID2D1RenderTarget* rt, TextStyle style, const std::wstring& text,
        const D2D1_RECT_F& rect, COLORREF color,
        DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
        float font_scale = 1.f, bool shrink_unit = false, float alpha = 1.f)
    {
        IDWriteFactory* dw = CDWriteSupport::GetFactory();
        const float w = rect.right - rect.left;
        const float h = rect.bottom - rect.top;
        if (text.empty() || dw == nullptr || !formats[style] || w <= 0.5f || h <= 0.5f)
            return;
        ComPtr<IDWriteTextLayout> layout;
        const UINT32 len = static_cast<UINT32>(text.size());
        if (FAILED(dw->CreateTextLayout(text.c_str(), len, formats[style].Get(), w, h, &layout)))
            return;
        const DWRITE_TEXT_RANGE rng{ 0, len };
        layout->SetTextAlignment(align);
        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const float base_sz = formats[style]->GetFontSize() * font_scale;
        if (font_scale < 0.999f)
            layout->SetFontSize(base_sz, rng);
        if (shrink_unit)
        {
            const UINT32 u = FindUnitStart(text);
            if (u < len)
            {
                const DWRITE_TEXT_RANGE ur{ u, len - u };
                layout->SetFontSize(base_sz * 0.70f, ur);
                layout->SetFontWeight(DWRITE_FONT_WEIGHT_NORMAL, ur);
            }
        }
        if (tabular_typo)
            layout->SetTypography(tabular_typo.Get(), rng);
        rt->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), Brush(color, alpha), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    /////////////////////////////////////////////////////////////////////////
    // Crisp Vector Icon Primitives (resolution-independent, zero missing glyph risk)

    void DrawNetworkEmblem(ID2D1RenderTarget* rt, float cx, float cy, float size)
    {
        const float r_outer = size * 0.43f;
        const float r_inner = size * 0.30f;
        const float stroke = size * 0.088f;

        // Outer ring (Upload amber)
        const COLORREF up_col = (pal.mode == ThemeMode::HighContrast) ? pal.text_primary : pal.up_bar;
        const COLORREF dn_col = (pal.mode == ThemeMode::HighContrast) ? pal.accent : pal.down_bar;
        const float track_a = (pal.mode == ThemeMode::HighContrast) ? 0.35f : 0.24f;
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r_outer, r_outer), Brush(up_col, track_a), stroke);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r_inner, r_inner), Brush(dn_col, track_a), stroke);

        auto draw_arc = [&](float r, float frac, COLORREF col) {
            ComPtr<ID2D1PathGeometry> geo;
            ComPtr<ID2D1GeometrySink> sink;
            if (!d2d_factory || FAILED(d2d_factory->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink)))
                return;
            const float ang = frac * 6.2831853f;
            sink->BeginFigure(D2D1::Point2F(cx, cy - r), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx + r * std::sin(ang), cy - r * std::cos(ang)),
                D2D1::SizeF(r, r), 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE,
                frac > 0.5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (SUCCEEDED(sink->Close()))
                rt->DrawGeometry(geo.Get(), Brush(col), stroke, round_stroke.Get());
        };
        draw_arc(r_outer, 0.28f, up_col);
        draw_arc(r_inner, 0.64f, dn_col);

        // Center up/down arrows
        const float ax1 = cx - size * 0.085f;
        const float ax2 = cx + size * 0.085f;
        const float ay_top = cy - size * 0.11f;
        const float ay_bot = cy + size * 0.11f;
        const float head = size * 0.065f;
        const float as = 1.5f;
        // Up arrow (left)
        rt->DrawLine(D2D1::Point2F(ax1, ay_bot), D2D1::Point2F(ax1, ay_top), Brush(up_col), as, round_stroke.Get());
        rt->DrawLine(D2D1::Point2F(ax1 - head, ay_top + head), D2D1::Point2F(ax1, ay_top), Brush(up_col), as, round_stroke.Get());
        rt->DrawLine(D2D1::Point2F(ax1 + head, ay_top + head), D2D1::Point2F(ax1, ay_top), Brush(up_col), as, round_stroke.Get());
        // Down arrow (right)
        rt->DrawLine(D2D1::Point2F(ax2, ay_top), D2D1::Point2F(ax2, ay_bot), Brush(dn_col), as, round_stroke.Get());
        rt->DrawLine(D2D1::Point2F(ax2 - head, ay_bot - head), D2D1::Point2F(ax2, ay_bot), Brush(dn_col), as, round_stroke.Get());
        rt->DrawLine(D2D1::Point2F(ax2 + head, ay_bot - head), D2D1::Point2F(ax2, ay_bot), Brush(dn_col), as, round_stroke.Get());
    }

    void DrawTabIcon(ID2D1RenderTarget* rt, ViewMode vm, float x, float cy, COLORREF col)
    {
        if (vm == ViewMode::Chart)
        {
            // 3 crisp bars
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 1.f, cy - 0.5f, x + 3.8f, cy + 5.5f), 1.f, 1.f), Brush(col));
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 5.2f, cy - 5.5f, x + 8.0f, cy + 5.5f), 1.f, 1.f), Brush(col));
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 9.4f, cy - 2.5f, x + 12.2f, cy + 5.5f), 1.f, 1.f), Brush(col));
        }
        else if (vm == ViewMode::Table)
        {
            // 3 crisp horizontal lines with leading bullets
            for (int i = -1; i <= 1; i++)
            {
                const float y = cy + static_cast<float>(i) * 4.f;
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 2.f, y), 1.1f, 1.1f), Brush(col));
                rt->DrawLine(D2D1::Point2F(x + 5.f, y), D2D1::Point2F(x + 12.5f, y), Brush(col), 1.3f, round_stroke.Get());
            }
        }
        else
        {
            // Mini calendar outline
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 1.f, cy - 4.5f, x + 12.f, cy + 5.5f), 1.8f, 1.8f), Brush(col), 1.2f);
            rt->DrawLine(D2D1::Point2F(x + 1.5f, cy - 1.2f), D2D1::Point2F(x + 11.5f, cy - 1.2f), Brush(col), 1.1f);
            rt->DrawLine(D2D1::Point2F(x + 4.f, cy - 6.f), D2D1::Point2F(x + 4.f, cy - 3.5f), Brush(col), 1.2f, round_stroke.Get());
            rt->DrawLine(D2D1::Point2F(x + 9.f, cy - 6.f), D2D1::Point2F(x + 9.f, cy - 3.5f), Brush(col), 1.2f, round_stroke.Get());
        }
    }

    void DrawChevron(ID2D1RenderTarget* rt, float cx, float cy, bool left, COLORREF col, float alpha = 1.f)
    {
        const float dx = left ? 2.5f : -2.5f;
        rt->DrawLine(D2D1::Point2F(cx + dx, cy - 4.f), D2D1::Point2F(cx - dx, cy), Brush(col, alpha), 1.5f, round_stroke.Get());
        rt->DrawLine(D2D1::Point2F(cx - dx, cy), D2D1::Point2F(cx + dx, cy + 4.f), Brush(col, alpha), 1.5f, round_stroke.Get());
    }

    void DrawMoreDots(ID2D1RenderTarget* rt, float cx, float cy, COLORREF col)
    {
        for (int i = -1; i <= 1; i++)
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + static_cast<float>(i) * 4.5f, cy), 1.3f, 1.3f), Brush(col));
    }

    void DrawFocusRing(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, float radius)
    {
        if (!focus_visible || !has_window_focus)
            return;
        const D2D1_RECT_F fr = D2D1::RectF(r.left - 1.5f, r.top - 1.5f, r.right + 1.5f, r.bottom + 1.5f);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(fr, radius + 1.5f, radius + 1.5f), Brush(pal.accent), 2.f);
    }

    bool IsHovered(HitKind k, int p = 0) const
    {
        return hover_kind == k && hover_param == p;
    }

    bool IsFocused(HitKind k, int p = 0) const
    {
        return focus_visible && has_window_focus && focus_kind == k && focus_param == p;
    }

    void RegisterControl(HitKind k, int p, const D2D1_RECT_F& r, bool enabled, const std::wstring& acc)
    {
        controls.push_back({ k, p, r, enabled, acc });
    }

    /////////////////////////////////////////////////////////////////////////
    // UI Component Helpers

    void DrawButton(ID2D1RenderTarget* rt, HitKind kind, int param, const D2D1_RECT_F& r,
        const std::wstring& text, bool enabled = true, bool accent_primary = false)
    {
        RegisterControl(kind, param, r, enabled, text);
        const bool hov = enabled && IsHovered(kind, param);
        COLORREF bg = accent_primary ? pal.accent : (hov ? pal.btn_hover : pal.btn_bg);
        COLORREF fg = accent_primary ? pal.accent_text : (enabled ? pal.text_primary : pal.text_muted);
        if (pal.mode == ThemeMode::HighContrast && hov)
        {
            bg = pal.accent;
            fg = pal.accent_text;
        }
        const float alpha = enabled ? 1.f : 0.55f;
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, PILL_RADIUS, PILL_RADIUS), Brush(bg, alpha));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(r, PILL_RADIUS, PILL_RADIUS),
            Brush(accent_primary ? pal.accent : (hov ? pal.border_strong : pal.border), alpha), 1.f);
        DrawTextBox(rt, TS_BTN, text, r, fg, DWRITE_TEXT_ALIGNMENT_CENTER, 1.f, false, alpha);
        if (IsFocused(kind, param))
            DrawFocusRing(rt, r, PILL_RADIUS);
    }

    void DrawIconButton(ID2D1RenderTarget* rt, HitKind kind, int param, const D2D1_RECT_F& r,
        int icon_type, bool enabled, const std::wstring& acc_name)
    {
        // icon_type: 0=prev chevron, 1=next chevron, 2=more dots
        RegisterControl(kind, param, r, enabled, acc_name);
        const bool hov = enabled && IsHovered(kind, param);
        COLORREF bg = hov ? pal.btn_hover : pal.btn_bg;
        COLORREF fg = enabled ? pal.text_primary : pal.text_muted;
        if (pal.mode == ThemeMode::HighContrast && hov)
        {
            bg = pal.accent;
            fg = pal.accent_text;
        }
        const float alpha = enabled ? 1.f : 0.42f;
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, PILL_RADIUS, PILL_RADIUS), Brush(bg, alpha));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(r, PILL_RADIUS, PILL_RADIUS),
            Brush(hov ? pal.border_strong : pal.border, alpha), 1.f);
        const float cx = (r.left + r.right) * 0.5f;
        const float cy = (r.top + r.bottom) * 0.5f;
        if (icon_type == 0) DrawChevron(rt, cx, cy, true, fg, alpha);
        else if (icon_type == 1) DrawChevron(rt, cx, cy, false, fg, alpha);
        else DrawMoreDots(rt, cx, cy, fg);
        if (IsFocused(kind, param))
            DrawFocusRing(rt, r, PILL_RADIUS);
    }

    // Draws a Win11 segmented pill strip and returns its right edge X
    float DrawSegmented(ID2D1RenderTarget* rt, float x, float y, float h, HitKind kind,
        const std::vector<std::wstring>& items, int active_idx, bool with_view_icons = false)
    {
        const float pad = 3.f;
        const float gap = 2.f;
        const float item_pad_x = with_view_icons ? 12.f : 11.f;
        const float icon_w = with_view_icons ? 18.f : 0.f;

        std::vector<float> widths(items.size(), 0.f);
        float total_w = pad * 2.f;
        for (size_t i = 0; i < items.size(); i++)
        {
            const float tw = MeasureTextWidth(TS_SEG_ON, items[i]);
            widths[i] = std::ceil(tw) + item_pad_x * 2.f + icon_w;
            total_w += widths[i];
            if (i + 1 < items.size()) total_w += gap;
        }

        const D2D1_RECT_F track = D2D1::RectF(x, y, x + total_w, y + h);
        rt->FillRoundedRectangle(D2D1::RoundedRect(track, CARD_RADIUS, CARD_RADIUS), Brush(pal.seg_bg));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(track, CARD_RADIUS, CARD_RADIUS), Brush(pal.border), 1.f);

        float cx = x + pad;
        for (int i = 0; i < static_cast<int>(items.size()); i++)
        {
            const float w = widths[static_cast<size_t>(i)];
            const D2D1_RECT_F ir = D2D1::RectF(cx, y + pad, cx + w, y + h - pad);
            RegisterControl(kind, i, ir, true, items[static_cast<size_t>(i)]);
            const bool active = (i == active_idx);
            const bool hov = IsHovered(kind, i);
            if (active)
            {
                rt->FillRoundedRectangle(D2D1::RoundedRect(ir, PILL_RADIUS, PILL_RADIUS), Brush(pal.seg_active));
                if (pal.mode == ThemeMode::Light || pal.mode == ThemeMode::HighContrast)
                    rt->DrawRoundedRectangle(D2D1::RoundedRect(ir, PILL_RADIUS, PILL_RADIUS), Brush(pal.border), 1.f);
            }
            else if (hov)
            {
                rt->FillRoundedRectangle(D2D1::RoundedRect(ir, PILL_RADIUS, PILL_RADIUS), Brush(pal.btn_hover, 0.7f));
            }
            COLORREF fg = active
                ? (pal.mode == ThemeMode::HighContrast ? pal.accent_text : pal.text_primary)
                : (hov ? pal.text_primary : pal.text_secondary);
            if (with_view_icons)
            {
                const float ic_x = ir.left + item_pad_x - 2.f;
                const float ic_y = (ir.top + ir.bottom) * 0.5f;
                DrawTabIcon(rt, static_cast<ViewMode>(i), ic_x, ic_y, active && pal.mode != ThemeMode::HighContrast ? pal.accent : fg);
                DrawTextBox(rt, active ? TS_SEG_ON : TS_SEG, items[static_cast<size_t>(i)],
                    D2D1::RectF(ic_x + 18.f, ir.top, ir.right - 4.f, ir.bottom), fg, DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            else
            {
                DrawTextBox(rt, active ? TS_SEG_ON : TS_SEG, items[static_cast<size_t>(i)], ir, fg, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            if (IsFocused(kind, i))
                DrawFocusRing(rt, ir, PILL_RADIUS);
            cx += w + gap;
        }
        return x + total_w;
    }

    /////////////////////////////////////////////////////////////////////////
    // Floating Tooltip Helper (drawn in D2D inside plot/calendar area)

    void DrawTooltip(ID2D1RenderTarget* rt, const D2D1_RECT_F& bounds, float anchor_left, float anchor_right, float anchor_y,
        const std::wstring& header, unsigned __int64 down_kb, unsigned __int64 up_kb, bool mixed)
    {
        const std::wstring lbl_dn = L"↓ " + LangText(IDS_DOWNLOAD);
        const std::wstring lbl_up = L"↑ " + LangText(IDS_UPLOAD);
        const std::wstring lbl_tot = LangText(IDS_NET_USAGE_TOTAL);
        const std::wstring val_dn = FormatKBytesStandard(down_kb);
        const std::wstring val_up = FormatKBytesStandard(up_kb);
        const std::wstring val_tot = FormatKBytesStandard(down_kb + up_kb);
        const std::wstring mixed_note = LangText(IDS_NET_USAGE_MIXED_NOTE);

        const float pad_x = 12.f;
        const float pad_y = 9.f;
        const float row_h = 18.f;
        float content_w = MeasureTextWidth(TS_BODY_BOLD, header);
        if (mixed)
        {
            content_w = (std::max)(content_w, MeasureTextWidth(TS_SMALL, mixed_note));
            content_w = (std::max)(content_w, MeasureTextWidth(TS_SMALL, lbl_tot) + 18.f + MeasureTextWidth(TS_BODY_BOLD, val_tot));
        }
        else
        {
            content_w = (std::max)(content_w, MeasureTextWidth(TS_SMALL, lbl_dn) + 18.f + MeasureTextWidth(TS_BODY_BOLD, val_dn));
            content_w = (std::max)(content_w, MeasureTextWidth(TS_SMALL, lbl_up) + 18.f + MeasureTextWidth(TS_BODY_BOLD, val_up));
            content_w = (std::max)(content_w, MeasureTextWidth(TS_SMALL, lbl_tot) + 18.f + MeasureTextWidth(TS_BODY_BOLD, val_tot));
        }

        const float tip_w = (std::max)(178.f, std::ceil(content_w) + pad_x * 2.f);
        const float tip_h = pad_y * 2.f + 20.f + 7.f + (mixed ? 2.f : 3.f) * row_h;

        // Smart placement: right of anchor rect when it fits, else cleanly to the left of anchor rect
        float tx = anchor_right + 10.f;
        if (tx + tip_w > bounds.right - 4.f)
            tx = anchor_left - tip_w - 10.f;
        if (tx < bounds.left + 4.f)
            tx = bounds.left + 4.f;

        float ty = anchor_y - tip_h * 0.35f;
        if (ty + tip_h > bounds.bottom - 6.f)
            ty = bounds.bottom - tip_h - 6.f;
        if (ty < bounds.top + 6.f)
            ty = bounds.top + 6.f;

        const D2D1_RECT_F tr = D2D1::RectF(tx, ty, tx + tip_w, ty + tip_h);
        // Soft drop shadow (skipped in High Contrast)
        if (pal.mode != ThemeMode::HighContrast)
        {
            const float sh_a = (pal.mode == ThemeMode::Dark) ? 0.36f : 0.14f;
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left + 2.f, tr.top + 4.f, tr.right + 2.f, tr.bottom + 5.f), CARD_RADIUS, CARD_RADIUS),
                Brush(RGB(0, 0, 0), sh_a));
        }
        rt->FillRoundedRectangle(D2D1::RoundedRect(tr, CARD_RADIUS, CARD_RADIUS), Brush(pal.tooltip_bg));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(tr, CARD_RADIUS, CARD_RADIUS), Brush(pal.tooltip_border), 1.f);

        float cy = tr.top + pad_y;
        DrawTextBox(rt, TS_BODY_BOLD, header, D2D1::RectF(tr.left + pad_x, cy, tr.right - pad_x, cy + 18.f), pal.text_primary);
        cy += 21.f;
        rt->DrawLine(D2D1::Point2F(tr.left + pad_x, cy), D2D1::Point2F(tr.right - pad_x, cy), Brush(pal.border), 1.f);
        cy += 5.f;

        auto draw_kv = [&](const std::wstring& k, const std::wstring& v, COLORREF kc, COLORREF vc) {
            const D2D1_RECT_F rr = D2D1::RectF(tr.left + pad_x, cy, tr.right - pad_x, cy + row_h);
            DrawTextBox(rt, TS_SMALL, k, rr, kc, DWRITE_TEXT_ALIGNMENT_LEADING);
            DrawTextBox(rt, TS_BODY_BOLD, v, rr, vc, DWRITE_TEXT_ALIGNMENT_TRAILING);
            cy += row_h;
        };

        if (mixed)
        {
            draw_kv(lbl_tot, val_tot, pal.text_secondary, pal.text_primary);
            DrawTextBox(rt, TS_SMALL, mixed_note, D2D1::RectF(tr.left + pad_x, cy, tr.right - pad_x, cy + row_h), pal.text_muted);
        }
        else
        {
            draw_kv(lbl_dn, val_dn, pal.down_text, pal.text_primary);
            draw_kv(lbl_up, val_up, pal.up_text, pal.text_primary);
            draw_kv(lbl_tot, val_tot, pal.text_secondary, pal.text_primary);
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Main Render Pipeline (shared between HwndRenderTarget and WIC offscreen render)

    void Render(ID2D1RenderTarget* rt, float w, float h)
    {
        view_w = w;
        view_h = h;
        controls.clear();

        rt->Clear(ToD2D(pal.window_bg));

        const float left = OUTER_PAD_X;
        const float right = w - OUTER_PAD_X;
        const float content_w = (std::max)(200.f, right - left);
        float y = OUTER_PAD_TOP;

        // 1. Header: emblem + title + monitored connection + View Switcher
        {
            const std::vector<std::wstring> view_tabs{
                LangText(IDS_NET_USAGE_CHART),
                LangText(IDS_NET_USAGE_TABLE),
                LangText(IDS_NET_USAGE_CALENDAR)
            };
            // Pre-measure right-aligned view switcher so subtitle never collides with it
            float seg_w = 6.f;
            for (size_t i = 0; i < view_tabs.size(); i++)
            {
                seg_w += std::ceil(MeasureTextWidth(TS_SEG_ON, view_tabs[i])) + 42.f;
                if (i + 1 < view_tabs.size()) seg_w += 2.f;
            }
            const float seg_x = right - seg_w;
            DrawSegmented(rt, seg_x, y + (HEADER_H - 34.f) * 0.5f, 34.f, HitKind::ViewTab, view_tabs, static_cast<int>(view_mode), true);

            const float emblem_sz = 38.f;
            DrawNetworkEmblem(rt, left + emblem_sz * 0.5f, y + HEADER_H * 0.5f, emblem_sz);

            const float text_x = left + emblem_sz + 12.f;
            const float text_right = (std::max)(text_x + 80.f, seg_x - 16.f);
            DrawTextBox(rt, TS_TITLE, LangText(IDS_NET_USAGE_TITLE),
                D2D1::RectF(text_x, y - 1.f, text_right, y + 25.f), pal.text_primary);
            DrawTextBox(rt, TS_SUBTITLE, GetConnectionSubtitle(),
                D2D1::RectF(text_x, y + 25.f, text_right, y + HEADER_H), pal.text_secondary);
            y += HEADER_H + SECTION_GAP;
        }

        // 2. Five Summary Cards: Today, This week, This month, This year, All time
        {
            const float card_w = (content_w - CARD_GAP * 4.f) / 5.f;
            for (int i = 0; i < 5; i++)
            {
                const float cx = left + static_cast<float>(i) * (card_w + CARD_GAP);
                const D2D1_RECT_F cr = D2D1::RectF(cx, y, cx + card_w, y + CARDS_H);
                summary_rects[i] = cr;
                rt->FillRoundedRectangle(D2D1::RoundedRect(cr, CARD_RADIUS, CARD_RADIUS), Brush(pal.card_bg));
                rt->DrawRoundedRectangle(D2D1::RoundedRect(cr, CARD_RADIUS, CARD_RADIUS),
                    Brush(summaries[i].is_today && pal.mode != ThemeMode::HighContrast ? pal.border_strong : pal.border), 1.f);

                // Subtle top accent bar on "Today" card
                if (summaries[i].is_today)
                {
                    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cr.left + 12.f, cr.top, cr.left + 40.f, cr.top + 2.5f), 1.2f, 1.2f),
                        Brush(pal.accent));
                }

                const float px = 12.f;
                const float inner_l = cr.left + px;
                const float inner_r = cr.right - px;
                const float inner_w = (std::max)(40.f, inner_r - inner_l);

                // Label
                DrawTextBox(rt, TS_CARD_LABEL, summaries[i].label,
                    D2D1::RectF(inner_l, cr.top + 9.f, inner_r, cr.top + 25.f), pal.text_secondary);

                // Hero total (auto-scales down smoothly if card is narrow)
                const std::wstring total_str = FormatKBytesCompact(summaries[i].Total());
                const float nat_w = MeasureTextWidth(TS_CARD_VALUE, total_str);
                const float val_scale = (nat_w > inner_w && nat_w > 1.f) ? (std::max)(0.72f, inner_w / nat_w) : 1.f;
                DrawTextBox(rt, TS_CARD_VALUE, total_str,
                    D2D1::RectF(inner_l, cr.top + 25.f, inner_r, cr.top + 53.f),
                    pal.text_primary, DWRITE_TEXT_ALIGNMENT_LEADING, val_scale, true);

                // Bottom ↓ Download / ↑ Upload split
                const std::wstring dn_str = L"↓ " + FormatKBytesCompact(summaries[i].down_kb);
                const std::wstring up_str = L"↑ " + FormatKBytesCompact(summaries[i].up_kb);
                const float dn_w = MeasureTextWidth(TS_CARD_SUB, dn_str);
                const float up_w = MeasureTextWidth(TS_CARD_SUB, up_str);
                const float sub_y0 = cr.top + 56.f;
                const float sub_y1 = cr.bottom - 8.f;
                if (dn_w + up_w + 6.f <= inner_w)
                {
                    DrawTextBox(rt, TS_CARD_SUB, dn_str, D2D1::RectF(inner_l, sub_y0, inner_r, sub_y1), pal.down_text, DWRITE_TEXT_ALIGNMENT_LEADING);
                    DrawTextBox(rt, TS_CARD_SUB, up_str, D2D1::RectF(inner_l, sub_y0, inner_r, sub_y1), pal.up_text, DWRITE_TEXT_ALIGNMENT_TRAILING);
                }
                else
                {
                    // Narrow card: slightly smaller font so both numbers fit without collision
                    const float sf = (std::max)(0.78f, (inner_w - 4.f) / (std::max)(1.f, dn_w + up_w));
                    const float split_x = inner_l + inner_w * (dn_w / (std::max)(1.f, dn_w + up_w));
                    DrawTextBox(rt, TS_CARD_SUB, dn_str, D2D1::RectF(inner_l, sub_y0, split_x, sub_y1), pal.down_text, DWRITE_TEXT_ALIGNMENT_LEADING, sf);
                    DrawTextBox(rt, TS_CARD_SUB, up_str, D2D1::RectF(split_x, sub_y0, inner_r, sub_y1), pal.up_text, DWRITE_TEXT_ALIGNMENT_TRAILING, sf);
                }
            }
            y += CARDS_H + SECTION_GAP;
        }

        // 3. Main Content Card
        const float footer_top = h - OUTER_PAD_BOTTOM - FOOTER_H;
        const D2D1_RECT_F main_card = D2D1::RectF(left, y, right, (std::max)(y + 180.f, footer_top - 10.f));
        rt->FillRoundedRectangle(D2D1::RoundedRect(main_card, CARD_RADIUS, CARD_RADIUS), Brush(pal.card_bg));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(main_card, CARD_RADIUS, CARD_RADIUS), Brush(pal.border), 1.f);

        if (view_mode == ViewMode::Chart)
            RenderChartCard(rt, main_card);
        else if (view_mode == ViewMode::Table)
            RenderTableCard(rt, main_card);
        else
            RenderCalendarCard(rt, main_card);

        // 4. Window Footer Bar
        RenderFooter(rt, D2D1::RectF(left, footer_top, right, h - OUTER_PAD_BOTTOM));
    }

    /////////////////////////////////////////////////////////////////////////
    // View 1: Chart Card

    void RenderChartCard(ID2D1RenderTarget* rt, const D2D1_RECT_F& card)
    {
        const float pad_x = 16.f;
        const float tb_top = card.top;
        const float tb_bot = card.top + TOOLBAR_H;
        const float tb_cy = (tb_top + tb_bot) * 0.5f;

        // Toolbar left: Days / Weeks / Months / Years segmented switch
        const std::vector<std::wstring> grans{
            LangText(IDS_NET_USAGE_DAYS), LangText(IDS_NET_USAGE_WEEKS),
            LangText(IDS_NET_USAGE_MONTHS), LangText(IDS_NET_USAGE_YEARS)
        };
        const float seg_right = DrawSegmented(rt, card.left + pad_x, tb_cy - 15.f, 30.f, HitKind::ChartGran, grans, static_cast<int>(chart_gran));

        // Toolbar right: [Today] [‹]  Period Label  [›]
        const float btn_h = 28.f;
        const float icon_w = 28.f;
        float rx = card.right - pad_x;

        // Today button
        const std::wstring today_txt = LangText(IDS_NET_USAGE_TODAY);
        const float today_w = std::ceil(MeasureTextWidth(TS_BTN, today_txt)) + 20.f;
        const D2D1_RECT_F rc_today = D2D1::RectF(rx - today_w, tb_cy - btn_h * 0.5f, rx, tb_cy + btn_h * 0.5f);
        DrawButton(rt, HitKind::NavToday, 0, rc_today, today_txt, !IsAtTodayPeriod());
        rx = rc_today.left - 8.f;

        // Next button
        const D2D1_RECT_F rc_next = D2D1::RectF(rx - icon_w, tb_cy - btn_h * 0.5f, rx, tb_cy + btn_h * 0.5f);
        DrawIconButton(rt, HitKind::NavNext, 0, rc_next, 1, CanGoNext(), LangText(IDS_NET_USAGE_NEXT));
        rx = rc_next.left - 8.f;

        // Period title label
        const float period_w = (std::min)(210.f, (std::max)(110.f, std::ceil(MeasureTextWidth(TS_NAV_TITLE, chart_period_label)) + 10.f));
        const float avail_label_w = (std::max)(60.f, rx - (seg_right + icon_w + 24.f));
        const float used_label_w = (std::min)(period_w, avail_label_w);
        const D2D1_RECT_F rc_period = D2D1::RectF(rx - used_label_w, tb_top, rx, tb_bot);
        DrawTextBox(rt, TS_NAV_TITLE, chart_period_label, rc_period, pal.text_primary, DWRITE_TEXT_ALIGNMENT_CENTER);
        rx = rc_period.left - 8.f;

        // Prev button
        const D2D1_RECT_F rc_prev = D2D1::RectF(rx - icon_w, tb_cy - btn_h * 0.5f, rx, tb_cy + btn_h * 0.5f);
        DrawIconButton(rt, HitKind::NavPrev, 0, rc_prev, 0, CanGoPrev(), LangText(IDS_NET_USAGE_PREV));

        // Toolbar divider
        rt->DrawLine(D2D1::Point2F(card.left, tb_bot), D2D1::Point2F(card.right, tb_bot), Brush(pal.border), 1.f);

        // Plot area
        const float bot_strip_top = card.bottom - CARD_BOTTOM_H;
        const D2D1_RECT_F canvas_rect = D2D1::RectF(card.left + 2.f, tb_bot + 2.f, card.right - 2.f, bot_strip_top - 2.f);
        RegisterControl(HitKind::Canvas, 0, canvas_rect, true, LangText(IDS_NET_USAGE_CHART));

        const float y_axis_w = 64.f;
        const float plot_l = card.left + pad_x + y_axis_w;
        const float plot_r = card.right - pad_x - 8.f;
        const float plot_t = tb_bot + 20.f;
        const float plot_b = bot_strip_top - 28.f;
        chart_plot_rect = D2D1::RectF(plot_l, plot_t, plot_r, plot_b);
        const float plot_w = (std::max)(40.f, plot_r - plot_l);
        const float plot_h = (std::max)(40.f, plot_b - plot_t);

        // Horizontal gridlines & Y-axis labels
        for (int t = 0; t <= chart_axis.ticks; t++)
        {
            const float frac = static_cast<float>(t) / static_cast<float>(chart_axis.ticks);
            const float gy = std::round(plot_b - frac * plot_h) + 0.5f;
            if (t == 0)
                rt->DrawLine(D2D1::Point2F(plot_l, gy), D2D1::Point2F(plot_r, gy), Brush(pal.border_strong), 1.f);
            else
                rt->DrawLine(D2D1::Point2F(plot_l, gy), D2D1::Point2F(plot_r, gy), Brush(pal.grid_line), 1.f, dash_stroke.Get());

            const std::wstring tick_lbl = FormatAxisTick(chart_axis, t);
            DrawTextBox(rt, TS_AXIS, tick_lbl,
                D2D1::RectF(card.left + 6.f, gy - 9.f, plot_l - 10.f, gy + 9.f),
                pal.text_muted, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        // Stacked bars
        const int count = static_cast<int>(chart_bars.size());
        bool any_bar_data = false;
        for (const auto& b : chart_bars)
            if (b.Total() > 0) { any_bar_data = true; break; }

        if (count > 0 && any_bar_data)
        {
            const float slot_w = plot_w / static_cast<float>(count);
            const float bar_ratio = (count >= 25) ? 0.64f : (count >= 10 ? 0.48f : 0.34f);
            const float max_bw = (count >= 25) ? 24.f : (count >= 10 ? 40.f : 64.f);
            const float bar_w = (std::max)(5.f, (std::min)(max_bw, slot_w * bar_ratio));

            // Decide X-axis label thinning stride so labels never overlap
            float max_lbl_w = 0.f;
            for (const auto& b : chart_bars)
                max_lbl_w = (std::max)(max_lbl_w, MeasureTextWidth(TS_AXIS, b.x_label));
            const int stride = (std::max)(1, static_cast<int>(std::ceil((max_lbl_w + 10.f) / (std::max)(1.f, slot_w))));
            // Pre-select visible X labels: priority to selected & current bars, then stride-aligned labels without collisions
            std::vector<bool> show_x(static_cast<size_t>(count), false);
            if (chart_selected >= 0 && chart_selected < count)
                show_x[static_cast<size_t>(chart_selected)] = true;
            for (int i = 0; i < count; i++)
            {
                if (chart_bars[static_cast<size_t>(i)].is_current)
                {
                    if (chart_selected < 0 || std::abs(i - chart_selected) >= stride)
                        show_x[static_cast<size_t>(i)] = true;
                }
            }
            for (int i = 0; i < count; i++)
            {
                if ((i % stride != 0) && (i != count - 1))
                    continue;
                bool clash = false;
                for (int j = (std::max)(0, i - stride + 1); j <= (std::min)(count - 1, i + stride - 1); j++)
                {
                    if (j != i && show_x[static_cast<size_t>(j)])
                    {
                        clash = true;
                        break;
                    }
                }
                if (!clash)
                    show_x[static_cast<size_t>(i)] = true;
            }

            for (int i = 0; i < count; i++)
            {
                ChartBar& b = chart_bars[static_cast<size_t>(i)];
                const float sl = plot_l + static_cast<float>(i) * slot_w;
                const float sr = sl + slot_w;
                const float bx = sl + (slot_w - bar_w) * 0.5f;
                b.slot_rect = D2D1::RectF(sl, plot_t, sr, plot_b + 24.f);

                const bool hov = (i == chart_hover);
                const bool sel = (i == chart_selected);

                // Subtle column highlight hugging the bar cleanly even when few bars exist (e.g. Years)
                if (hov || sel)
                {
                    const float hl_pad = (std::min)(12.f, (std::max)(3.f, (slot_w - bar_w) * 0.25f));
                    const D2D1_RECT_F col_bg = D2D1::RectF(bx - hl_pad, plot_t, bx + bar_w + hl_pad, plot_b);
                    rt->FillRoundedRectangle(D2D1::RoundedRect(col_bg, 4.f, 4.f),
                        Brush(sel ? pal.accent : pal.text_primary, sel ? 0.08f : 0.05f));
                }

                const double total_kb = static_cast<double>(b.Total());
                float total_h = 0.f;
                if (total_kb > 0.0 && chart_axis.max_kb > 0.0)
                {
                    total_h = static_cast<float>((total_kb / chart_axis.max_kb) * static_cast<double>(plot_h));
                    total_h = (std::min)(plot_h, (std::max)(2.5f, total_h));
                }
                const float by_top = plot_b - total_h;
                b.bar_rect = D2D1::RectF(bx, by_top, bx + bar_w, plot_b);

                if (total_h > 0.f)
                {
                    float dn_h = 0.f;
                    float up_h = 0.f;
                    if (b.mixed)
                    {
                        dn_h = total_h;
                    }
                    else
                    {
                        dn_h = static_cast<float>((static_cast<double>(b.down_kb) / total_kb) * static_cast<double>(total_h));
                        up_h = total_h - dn_h;
                        if (b.up_kb > 0 && up_h < 1.8f && total_h > 4.f)
                        {
                            up_h = 1.8f;
                            dn_h = total_h - up_h;
                        }
                    }

                    const float rad = (std::min)(3.5f, (std::min)(bar_w * 0.35f, total_h * 0.5f));
                    // Rounded top corners via clip geometry (clean stacked pillar!)
                    ComPtr<ID2D1RoundedRectangleGeometry> bar_geo;
                    const D2D1_RECT_F clip_r = D2D1::RectF(bx, by_top, bx + bar_w, plot_b + rad);
                    if (d2d_factory && SUCCEEDED(d2d_factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(clip_r, rad, rad), &bar_geo)))
                    {
                        ComPtr<ID2D1Layer> layer;
                        if (SUCCEEDED(rt->CreateLayer(&layer)))
                        {
                            rt->PushLayer(D2D1::LayerParameters(D2D1::RectF(bx, by_top, bx + bar_w, plot_b), bar_geo.Get()), layer.Get());
                            if (dn_h > 0.f)
                            {
                                rt->FillRectangle(D2D1::RectF(bx, plot_b - dn_h, bx + bar_w, plot_b),
                                    Brush(pal.down_bar, b.is_current && pal.mode != ThemeMode::HighContrast ? 0.90f : 1.f));
                            }
                            if (up_h > 0.f)
                            {
                                if (pal.mode == ThemeMode::HighContrast)
                                {
                                    // High contrast: upload cap outlined in WINDOWTEXT so it stands apart from download
                                    const D2D1_RECT_F ur = D2D1::RectF(bx, by_top, bx + bar_w, plot_b - dn_h);
                                    rt->FillRectangle(ur, Brush(pal.window_bg));
                                    rt->DrawRectangle(D2D1::RectF(ur.left + 0.5f, ur.top + 0.5f, ur.right - 0.5f, ur.bottom), Brush(pal.text_primary), 1.5f);
                                }
                                else
                                {
                                    rt->FillRectangle(D2D1::RectF(bx, by_top, bx + bar_w, plot_b - dn_h), Brush(pal.up_bar));
                                }
                            }
                            rt->PopLayer();
                        }
                    }

                    // Selection / Hover border around bar
                    if (sel || hov)
                    {
                        const D2D1_RECT_F out_r = D2D1::RectF(bx - 1.5f, by_top - 1.5f, bx + bar_w + 1.5f, plot_b);
                        rt->DrawRoundedRectangle(D2D1::RoundedRect(out_r, rad + 1.f, rad + 1.f),
                            Brush(sel ? pal.accent : pal.text_primary, sel ? 1.f : 0.72f), sel ? 1.8f : 1.2f);
                    }
                }
                else if (sel)
                {
                    // Selected zero-traffic day: subtle baseline marker
                    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, plot_b - 3.f, bx + bar_w, plot_b), 1.5f, 1.5f), Brush(pal.accent));
                }

                // X-axis label
                if (show_x[static_cast<size_t>(i)])
                {
                    const float lbl_w = (std::max)(slot_w, max_lbl_w + 4.f);
                    const float lx = (sl + sr) * 0.5f - lbl_w * 0.5f;
                    const COLORREF lc = sel ? pal.accent : (b.is_current ? pal.text_primary : pal.text_muted);
                    DrawTextBox(rt, (sel || b.is_current) ? TS_TABLE_HDR : TS_AXIS, b.x_label,
                        D2D1::RectF(lx, plot_b + 5.f, lx + lbl_w, plot_b + 23.f), lc, DWRITE_TEXT_ALIGNMENT_CENTER);
                    if (sel)
                    {
                        const float pw = (std::min)(18.f, bar_w);
                        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF((sl + sr - pw) * 0.5f, plot_b + 23.f, (sl + sr + pw) * 0.5f, plot_b + 25.5f), 1.2f, 1.2f), Brush(pal.accent));
                    }
                }
            }

            // Floating hover tooltip
            if (chart_hover >= 0 && chart_hover < count)
            {
                const ChartBar& hb = chart_bars[static_cast<size_t>(chart_hover)];
                const float ay = (std::min)(hb.bar_rect.top, plot_b - 48.f);
                DrawTooltip(rt, D2D1::RectF(plot_l, plot_t - 8.f, plot_r, plot_b), hb.bar_rect.left, hb.bar_rect.right, ay,
                    hb.title, hb.down_kb, hb.up_kb, hb.mixed);
            }
        }
        else
        {
            const std::wstring empty_msg = by_date.empty() ? LangText(IDS_NET_USAGE_NO_DATA) : LangText(IDS_NET_USAGE_NO_PERIOD_DATA);
            DrawTextBox(rt, TS_BODY, empty_msg, chart_plot_rect, pal.text_muted, DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        if (IsFocused(HitKind::Canvas, 0))
            DrawFocusRing(rt, D2D1::RectF(card.left + 4.f, tb_bot + 4.f, card.right - 4.f, bot_strip_top - 4.f), 6.f);

        // Card bottom strip: Selected period details (left) + Legend & Average (right)
        rt->DrawLine(D2D1::Point2F(card.left, bot_strip_top), D2D1::Point2F(card.right, bot_strip_top), Brush(pal.border), 1.f);
        const float sy_mid = (bot_strip_top + card.bottom) * 0.5f;

        // Right side: Legend swatches + Average
        float rx_leg = card.right - pad_x;
        const float avg_w = std::ceil(MeasureTextWidth(TS_SMALL, chart_avg_label));
        DrawTextBox(rt, TS_SMALL, chart_avg_label, D2D1::RectF(rx_leg - avg_w - 4.f, bot_strip_top, rx_leg, card.bottom),
            pal.text_muted, DWRITE_TEXT_ALIGNMENT_TRAILING);
        rx_leg -= (avg_w + 18.f);

        auto draw_legend_item = [&](const std::wstring& txt, COLORREF swatch_col, bool outline_hc) {
            const float tw = std::ceil(MeasureTextWidth(TS_SMALL, txt));
            DrawTextBox(rt, TS_SMALL, txt, D2D1::RectF(rx_leg - tw - 2.f, bot_strip_top, rx_leg, card.bottom),
                pal.text_secondary, DWRITE_TEXT_ALIGNMENT_TRAILING);
            const D2D1_RECT_F sw = D2D1::RectF(rx_leg - tw - 15.f, sy_mid - 4.5f, rx_leg - tw - 6.f, sy_mid + 4.5f);
            if (outline_hc && pal.mode == ThemeMode::HighContrast)
            {
                rt->FillRoundedRectangle(D2D1::RoundedRect(sw, 2.f, 2.f), Brush(pal.window_bg));
                rt->DrawRoundedRectangle(D2D1::RoundedRect(sw, 2.f, 2.f), Brush(pal.text_primary), 1.3f);
            }
            else
            {
                rt->FillRoundedRectangle(D2D1::RoundedRect(sw, 2.f, 2.f), Brush(swatch_col));
            }
            rx_leg -= (tw + 26.f);
        };
        draw_legend_item(LangText(IDS_UPLOAD), pal.up_bar, true);
        draw_legend_item(LangText(IDS_DOWNLOAD), pal.down_bar, false);

        // Left side: Selected bar details
        if (chart_selected >= 0 && chart_selected < count)
        {
            const ChartBar& sb = chart_bars[static_cast<size_t>(chart_selected)];
            float lx = card.left + pad_x;
            const float max_x = (std::max)(lx + 100.f, rx_leg - 8.f);

            const std::wstring title_part = sb.title;
            const float tw = (std::min)(max_x - lx, std::ceil(MeasureTextWidth(TS_BODY_BOLD, title_part)) + 4.f);
            DrawTextBox(rt, TS_BODY_BOLD, title_part, D2D1::RectF(lx, bot_strip_top, lx + tw, card.bottom), pal.text_primary);
            lx += tw + 12.f;

            if (sb.mixed)
            {
                const std::wstring tot = LangText(IDS_NET_USAGE_TOTAL) + L" " + FormatKBytesStandard(sb.Total());
                DrawTextBox(rt, TS_BODY, tot, D2D1::RectF(lx, bot_strip_top, max_x, card.bottom), pal.text_secondary);
            }
            else
            {
                const std::wstring dn = L"↓ " + FormatKBytesStandard(sb.down_kb);
                const std::wstring up = L"↑ " + FormatKBytesStandard(sb.up_kb);
                const std::wstring tot = LangText(IDS_NET_USAGE_TOTAL) + L" " + FormatKBytesStandard(sb.Total());
                const float dnw = std::ceil(MeasureTextWidth(TS_BODY_BOLD, dn)) + 4.f;
                const float upw = std::ceil(MeasureTextWidth(TS_BODY_BOLD, up)) + 4.f;
                if (lx + dnw < max_x)
                {
                    DrawTextBox(rt, TS_BODY_BOLD, dn, D2D1::RectF(lx, bot_strip_top, (std::min)(max_x, lx + dnw), card.bottom), pal.down_text);
                    lx += dnw + 10.f;
                }
                if (lx + upw < max_x)
                {
                    DrawTextBox(rt, TS_BODY_BOLD, up, D2D1::RectF(lx, bot_strip_top, (std::min)(max_x, lx + upw), card.bottom), pal.up_text);
                    lx += upw + 12.f;
                }
                if (lx + 40.f < max_x)
                {
                    DrawTextBox(rt, TS_BODY, tot, D2D1::RectF(lx, bot_strip_top, max_x, card.bottom), pal.text_secondary);
                }
            }
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // View 2: Table Card

    void RenderTableCard(ID2D1RenderTarget* rt, const D2D1_RECT_F& card)
    {
        const float pad_x = 16.f;
        const float tb_top = card.top;
        const float tb_bot = card.top + TOOLBAR_H;
        const float tb_cy = (tb_top + tb_bot) * 0.5f;

        // Toolbar left: Grouping segmented control (Day / Week / Month / Quarter / Year)
        const std::vector<std::wstring> groups{
            LangText(IDS_NET_USAGE_DAYS), LangText(IDS_NET_USAGE_WEEKS),
            LangText(IDS_NET_USAGE_MONTHS), LangText(IDS_NET_USAGE_QUARTERS),
            LangText(IDS_NET_USAGE_YEARS)
        };
        DrawSegmented(rt, card.left + pad_x, tb_cy - 15.f, 30.f, HitKind::TableGroup, groups, static_cast<int>(table_group));

        // Toolbar right: Scale toggle (Linear / Log)
        const std::vector<std::wstring> scales{ LangText(IDS_NET_USAGE_LINEAR), LangText(IDS_NET_USAGE_LOG) };
        float scale_w = 6.f;
        for (size_t i = 0; i < scales.size(); i++)
        {
            scale_w += std::ceil(MeasureTextWidth(TS_SEG_ON, scales[i])) + 22.f;
            if (i + 1 < scales.size()) scale_w += 2.f;
        }
        DrawSegmented(rt, card.right - pad_x - scale_w, tb_cy - 15.f, 30.f, HitKind::TableScale, scales, table_log_scale ? 1 : 0);

        rt->DrawLine(D2D1::Point2F(card.left, tb_bot), D2D1::Point2F(card.right, tb_bot), Brush(pal.border), 1.f);

        // Column geometry
        const float bot_strip_top = card.bottom - CARD_BOTTOM_H;
        const float hdr_top = tb_bot;
        const float hdr_bot = hdr_top + TABLE_HEADER_H;
        const float body_l = card.left;
        const float body_r = card.right - SCROLLBAR_W - 4.f;
        const float avail_w = (std::max)(300.f, body_r - body_l);

        float col_w[5]{};
        col_w[0] = (std::max)(150.f, (std::min)(220.f, avail_w * 0.25f)); // Date / Period
        col_w[1] = (std::max)(98.f,  (std::min)(130.f, avail_w * 0.16f)); // Download
        col_w[2] = (std::max)(98.f,  (std::min)(130.f, avail_w * 0.16f)); // Upload
        col_w[3] = (std::max)(100.f, (std::min)(134.f, avail_w * 0.16f)); // Total
        col_w[4] = (std::max)(60.f, avail_w - col_w[0] - col_w[1] - col_w[2] - col_w[3]); // Usage bar

        float col_x[6]{};
        col_x[0] = body_l;
        for (int c = 0; c < 5; c++) col_x[c + 1] = col_x[c] + col_w[c];

        // Column headers (sortable)
        const std::wstring col_titles[5]{
            LangText(IDS_DATE),
            L"↓ " + LangText(IDS_DOWNLOAD),
            L"↑ " + LangText(IDS_UPLOAD),
            LangText(IDS_NET_USAGE_TOTAL),
            LangText(IDS_NET_USAGE_USAGE_COL)
        };
        const TableSortCol col_sort_map[5]{
            TableSortCol::Date, TableSortCol::Download, TableSortCol::Upload, TableSortCol::Total, TableSortCol::Total
        };

        for (int c = 0; c < 5; c++)
        {
            const D2D1_RECT_F hr = D2D1::RectF(col_x[c], hdr_top, col_x[c + 1], hdr_bot);
            RegisterControl(HitKind::TableColHeader, c, hr, true, col_titles[c]);
            const bool hov = IsHovered(HitKind::TableColHeader, c);
            if (hov)
                rt->FillRectangle(hr, Brush(pal.row_hover));

            const bool is_sorted = (c < 4 && table_sort_col == col_sort_map[c]);
            std::wstring label = col_titles[c];
            if (is_sorted)
                label += table_sort_desc ? L" ▾" : L" ▴";

            const DWRITE_TEXT_ALIGNMENT al = (c >= 1 && c <= 3) ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING;
            COLORREF hc = is_sorted ? pal.accent : pal.text_muted;
            if (!is_sorted && c == 1) hc = pal.down_text;
            if (!is_sorted && c == 2) hc = pal.up_text;
            const float lp = (c == 0 || c == 4) ? pad_x : 8.f;
            const float rp = (c >= 1 && c <= 3) ? 10.f : 8.f;
            DrawTextBox(rt, TS_TABLE_HDR, label, D2D1::RectF(hr.left + lp, hr.top, hr.right - rp, hr.bottom), hc, al);
            if (IsFocused(HitKind::TableColHeader, c))
                DrawFocusRing(rt, D2D1::RectF(hr.left + 2.f, hr.top + 2.f, hr.right - 2.f, hr.bottom - 2.f), 4.f);
        }
        rt->DrawLine(D2D1::Point2F(card.left, hdr_bot), D2D1::Point2F(card.right, hdr_bot), Brush(pal.border), 1.f);

        // Scrollable body
        table_body_rect = D2D1::RectF(card.left, hdr_bot + 1.f, body_r, bot_strip_top);
        RegisterControl(HitKind::Canvas, 0, table_body_rect, true, LangText(IDS_NET_USAGE_TABLE));
        ClampTableScroll();

        const float body_h = (std::max)(1.f, table_body_rect.bottom - table_body_rect.top);
        if (table_rows.empty())
        {
            DrawTextBox(rt, TS_BODY, LangText(IDS_NET_USAGE_NO_DATA), table_body_rect, pal.text_muted, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        else
        {
            rt->PushAxisAlignedClip(table_body_rect, D2D1_ANTIALIAS_MODE_ALIASED);
            const int first_row = (std::max)(0, static_cast<int>(std::floor(table_scroll_y / TABLE_ROW_H)));
            const int last_row = (std::min)(static_cast<int>(table_rows.size()) - 1,
                static_cast<int>(std::ceil((table_scroll_y + body_h) / TABLE_ROW_H)));

            const double log_max = std::log1p(static_cast<double>(table_max_total));

            for (int i = first_row; i <= last_row; i++)
            {
                const TableRow& r = table_rows[static_cast<size_t>(i)];
                const float ry = table_body_rect.top + static_cast<float>(i) * TABLE_ROW_H - table_scroll_y;
                const D2D1_RECT_F rr = D2D1::RectF(body_l + 4.f, ry + 1.f, body_r - 2.f, ry + TABLE_ROW_H - 1.f);
                const bool sel = (i == table_selected);
                const bool hov = (i == table_hover);

                if (sel)
                {
                    // The selected row: its fill only (no accent bar at the left)
                    rt->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.f, 5.f), Brush(pal.row_selected));
                }
                else if (hov)
                {
                    rt->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.f, 5.f), Brush(pal.row_hover));
                }

                // Hairline row divider
                if (i > first_row && !sel)
                    rt->DrawLine(D2D1::Point2F(body_l + pad_x, ry), D2D1::Point2F(body_r - 8.f, ry), Brush(pal.grid_line, 0.7f), 1.f);

                const bool hc_sel = (pal.mode == ThemeMode::HighContrast && sel);
                const COLORREF c_prim = hc_sel ? pal.accent_text : pal.text_primary;
                const COLORREF c_dn = hc_sel ? pal.accent_text : pal.down_text;
                const COLORREF c_up = hc_sel ? pal.accent_text : pal.up_text;

                const std::wstring dn_str = r.mixed ? L"—" : FormatKBytesStandard(r.down_kb);
                const std::wstring up_str = r.mixed ? L"—" : FormatKBytesStandard(r.up_kb);
                const std::wstring tot_str = FormatKBytesStandard(r.Total());

                DrawTextBox(rt, sel ? TS_BODY_BOLD : TS_BODY, r.label,
                    D2D1::RectF(col_x[0] + pad_x, ry, col_x[1] - 6.f, ry + TABLE_ROW_H), c_prim);
                DrawTextBox(rt, TS_BODY, dn_str,
                    D2D1::RectF(col_x[1] + 6.f, ry, col_x[2] - 10.f, ry + TABLE_ROW_H),
                    r.mixed ? (hc_sel ? pal.accent_text : pal.text_muted) : c_dn, DWRITE_TEXT_ALIGNMENT_TRAILING);
                DrawTextBox(rt, TS_BODY, up_str,
                    D2D1::RectF(col_x[2] + 6.f, ry, col_x[3] - 10.f, ry + TABLE_ROW_H),
                    r.mixed ? (hc_sel ? pal.accent_text : pal.text_muted) : c_up, DWRITE_TEXT_ALIGNMENT_TRAILING);
                DrawTextBox(rt, TS_BODY_BOLD, tot_str,
                    D2D1::RectF(col_x[3] + 6.f, ry, col_x[4] - 10.f, ry + TABLE_ROW_H), c_prim, DWRITE_TEXT_ALIGNMENT_TRAILING);

                // Stacked Usage Bar (Linear or Log scale)
                const float track_l = col_x[4] + pad_x;
                const float track_r = col_x[5] - 10.f;
                const float track_w = (std::max)(10.f, track_r - track_l);
                const float bar_h = 7.f;
                const float bar_y = ry + (TABLE_ROW_H - bar_h) * 0.5f;
                const D2D1_RECT_F tr = D2D1::RectF(track_l, bar_y, track_r, bar_y + bar_h);
                rt->FillRoundedRectangle(D2D1::RoundedRect(tr, 3.5f, 3.5f), Brush(pal.grid_line));

                if (r.Total() > 0 && table_max_total > 0)
                {
                    double frac = 0.0;
                    if (table_log_scale)
                        frac = (log_max > 0.0) ? (std::log1p(static_cast<double>(r.Total())) / log_max) : 0.0;
                    else
                        frac = static_cast<double>(r.Total()) / static_cast<double>(table_max_total);
                    const float fw = (std::max)(4.f, (std::min)(track_w, static_cast<float>(frac * static_cast<double>(track_w))));

                    if (r.mixed || r.up_kb == 0)
                    {
                        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(track_l, bar_y, track_l + fw, bar_y + bar_h), 3.5f, 3.5f),
                            Brush(hc_sel ? pal.accent_text : pal.down_bar));
                    }
                    else
                    {
                        const float dn_w = fw * static_cast<float>(static_cast<double>(r.down_kb) / static_cast<double>(r.Total()));
                        ComPtr<ID2D1RoundedRectangleGeometry> bar_geo;
                        if (d2d_factory && SUCCEEDED(d2d_factory->CreateRoundedRectangleGeometry(
                            D2D1::RoundedRect(D2D1::RectF(track_l, bar_y, track_l + fw, bar_y + bar_h), 3.5f, 3.5f), &bar_geo)))
                        {
                            ComPtr<ID2D1Layer> layer;
                            if (SUCCEEDED(rt->CreateLayer(&layer)))
                            {
                                rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), bar_geo.Get()), layer.Get());
                                rt->FillRectangle(D2D1::RectF(track_l, bar_y, track_l + dn_w, bar_y + bar_h),
                                    Brush(hc_sel ? pal.accent_text : pal.down_bar));
                                rt->FillRectangle(D2D1::RectF(track_l + dn_w, bar_y, track_l + fw, bar_y + bar_h),
                                    Brush(hc_sel ? pal.text_primary : pal.up_bar));
                                rt->PopLayer();
                            }
                        }
                    }
                }
            }
            rt->PopAxisAlignedClip();
        }

        // Scrollbar
        table_scroll_track = D2D1::RectF(card.right - SCROLLBAR_W - 2.f, table_body_rect.top + 4.f, card.right - 3.f, table_body_rect.bottom - 4.f);
        table_scroll_thumb = D2D1::RectF(0.f, 0.f, 0.f, 0.f);
        if (table_max_scroll > 0.5f)
        {
            const float track_h = table_scroll_track.bottom - table_scroll_track.top;
            const float total_h = static_cast<float>(table_rows.size()) * TABLE_ROW_H;
            const float thumb_h = (std::max)(28.f, track_h * (body_h / total_h));
            const float thumb_y = table_scroll_track.top + (track_h - thumb_h) * (table_scroll_y / table_max_scroll);
            const float thumb_w = (scroll_hover || dragging_scroll) ? 7.f : 5.f;
            const float tx = (table_scroll_track.left + table_scroll_track.right - thumb_w) * 0.5f;
            table_scroll_thumb = D2D1::RectF(tx, thumb_y, tx + thumb_w, thumb_y + thumb_h);
            rt->FillRoundedRectangle(D2D1::RoundedRect(table_scroll_thumb, thumb_w * 0.5f, thumb_w * 0.5f),
                Brush((scroll_hover || dragging_scroll) ? pal.scroll_thumb_hover : pal.scroll_thumb));
        }

        if (IsFocused(HitKind::Canvas, 0))
            DrawFocusRing(rt, D2D1::RectF(card.left + 4.f, hdr_bot + 3.f, card.right - 4.f, bot_strip_top - 3.f), 6.f);

        // Card bottom strip
        rt->DrawLine(D2D1::Point2F(card.left, bot_strip_top), D2D1::Point2F(card.right, bot_strip_top), Brush(pal.border), 1.f);
        const std::wstring rows_txt = LangFormat(IDS_NET_USAGE_ROWS_FMT, { static_cast<int>(table_rows.size()) });
        std::wstring left_info = rows_txt;
        if (table_selected >= 0 && table_selected < static_cast<int>(table_rows.size()))
        {
            const TableRow& sr = table_rows[static_cast<size_t>(table_selected)];
            left_info += L"  ·  " + sr.label + L": " + FormatKBytesStandard(sr.Total());
        }
        const std::wstring hint = LangText(IDS_NET_USAGE_RIGHT_CLICK_HINT);
        const float hint_w = std::ceil(MeasureTextWidth(TS_SMALL, hint)) + 10.f;
        DrawTextBox(rt, TS_SMALL, left_info, D2D1::RectF(card.left + pad_x, bot_strip_top, card.right - pad_x - hint_w, card.bottom), pal.text_secondary);
        DrawTextBox(rt, TS_SMALL, hint, D2D1::RectF(card.right - pad_x - hint_w, bot_strip_top, card.right - pad_x, card.bottom),
            pal.text_muted, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    /////////////////////////////////////////////////////////////////////////
    // View 3: Calendar Heat-Map Card

    void RenderCalendarCard(ID2D1RenderTarget* rt, const D2D1_RECT_F& card)
    {
        const float pad_x = 16.f;
        const float tb_top = card.top;
        const float tb_bot = card.top + TOOLBAR_H;
        const float tb_cy = (tb_top + tb_bot) * 0.5f;
        const float btn_h = 28.f;
        const float icon_w = 28.f;

        // Toolbar left: [‹]  November 2026  [›]  [Today]
        float lx = card.left + pad_x;
        const D2D1_RECT_F rc_prev = D2D1::RectF(lx, tb_cy - btn_h * 0.5f, lx + icon_w, tb_cy + btn_h * 0.5f);
        DrawIconButton(rt, HitKind::NavPrev, 0, rc_prev, 0, CanGoPrev(), LangText(IDS_NET_USAGE_PREV));
        lx = rc_prev.right + 8.f;

        const std::wstring month_title = FormatMonthYear(cal_year, cal_month);
        const float mt_w = (std::max)(124.f, std::ceil(MeasureTextWidth(TS_NAV_TITLE, month_title)) + 12.f);
        DrawTextBox(rt, TS_NAV_TITLE, month_title, D2D1::RectF(lx, tb_top, lx + mt_w, tb_bot), pal.text_primary, DWRITE_TEXT_ALIGNMENT_CENTER);
        lx += mt_w + 8.f;

        const D2D1_RECT_F rc_next = D2D1::RectF(lx, tb_cy - btn_h * 0.5f, lx + icon_w, tb_cy + btn_h * 0.5f);
        DrawIconButton(rt, HitKind::NavNext, 0, rc_next, 1, CanGoNext(), LangText(IDS_NET_USAGE_NEXT));
        lx = rc_next.right + 10.f;

        const std::wstring today_txt = LangText(IDS_NET_USAGE_TODAY);
        const float today_w = std::ceil(MeasureTextWidth(TS_BTN, today_txt)) + 20.f;
        const D2D1_RECT_F rc_today = D2D1::RectF(lx, tb_cy - btn_h * 0.5f, lx + today_w, tb_cy + btn_h * 0.5f);
        DrawButton(rt, HitKind::NavToday, 0, rc_today, today_txt, !IsAtTodayPeriod());
        lx = rc_today.right + 12.f;

        // Toolbar right: Month summary + Options [⋯] button
        float rx = card.right - pad_x;
        const D2D1_RECT_F rc_opts = D2D1::RectF(rx - icon_w, tb_cy - btn_h * 0.5f, rx, tb_cy + btn_h * 0.5f);
        DrawIconButton(rt, HitKind::CalOptions, 0, rc_opts, 2, true, LangText(L"TXT_ACC_CALENDAR_OPTIONS"));
        rx = rc_opts.left - 14.f;

        const unsigned __int64 mtot = cal_month_down_kb + cal_month_up_kb;
        const std::wstring m_up = L"↑ " + FormatKBytesCompact(cal_month_up_kb);
        const std::wstring m_dn = L"↓ " + FormatKBytesCompact(cal_month_down_kb);
        const std::wstring m_all = LangText(IDS_NET_USAGE_MONTH_TOTAL) + L": " + FormatKBytesCompact(mtot);
        const float up_w = std::ceil(MeasureTextWidth(TS_BODY_BOLD, m_up)) + 4.f;
        const float dn_w = std::ceil(MeasureTextWidth(TS_BODY_BOLD, m_dn)) + 4.f;
        const float all_w = std::ceil(MeasureTextWidth(TS_BODY_BOLD, m_all)) + 4.f;
        if (rx - up_w - dn_w - all_w - 20.f > lx)
        {
            DrawTextBox(rt, TS_BODY_BOLD, m_up, D2D1::RectF(rx - up_w, tb_top, rx, tb_bot), pal.up_text, DWRITE_TEXT_ALIGNMENT_TRAILING);
            rx -= (up_w + 10.f);
            DrawTextBox(rt, TS_BODY_BOLD, m_dn, D2D1::RectF(rx - dn_w, tb_top, rx, tb_bot), pal.down_text, DWRITE_TEXT_ALIGNMENT_TRAILING);
            rx -= (dn_w + 14.f);
            DrawTextBox(rt, TS_BODY_BOLD, m_all, D2D1::RectF(lx, tb_top, rx, tb_bot), pal.text_primary, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        else if (rx - all_w > lx)
        {
            DrawTextBox(rt, TS_BODY_BOLD, m_all, D2D1::RectF(lx, tb_top, rx, tb_bot), pal.text_primary, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        rt->DrawLine(D2D1::Point2F(card.left, tb_bot), D2D1::Point2F(card.right, tb_bot), Brush(pal.border), 1.f);

        // Weekday header + Heat-map grid
        const float bot_strip_top = card.bottom - CARD_BOTTOM_H;
        const float grid_l = card.left + pad_x;
        const float grid_r = card.right - pad_x;
        const float hdr_y = tb_bot + 6.f;
        const float hdr_h = 22.f;
        const float grid_t = hdr_y + hdr_h + 4.f;
        const float grid_b = bot_strip_top - 12.f;
        cal_grid_rect = D2D1::RectF(grid_l, grid_t, grid_r, grid_b);
        RegisterControl(HitKind::Canvas, 0, cal_grid_rect, true, LangText(IDS_NET_USAGE_CALENDAR));

        const float gap = 6.f;
        const float cell_w = (grid_r - grid_l - gap * 6.f) / 7.f;
        const float cell_h = (std::max)(28.f, (grid_b - grid_t - gap * static_cast<float>(cal_rows - 1)) / static_cast<float>(cal_rows));
        const int first_dow = EffectiveFirstDow();

        // Weekday labels
        for (int c = 0; c < 7; c++)
        {
            const int dow = (first_dow + c) % 7;
            const bool weekend = (dow == 0 || dow == 6);
            const float cx = grid_l + static_cast<float>(c) * (cell_w + gap);
            DrawTextBox(rt, TS_TABLE_HDR, WeekdayShortName(dow),
                D2D1::RectF(cx, hdr_y, cx + cell_w, hdr_y + hdr_h),
                weekend && pal.mode != ThemeMode::HighContrast ? pal.weekend_tint : pal.text_muted,
                DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        // Day cells
        for (int r = 0; r < cal_rows; r++)
        {
            for (int c = 0; c < 7; c++)
            {
                CalCell& cell = cal_grid[r][c];
                const float cx = grid_l + static_cast<float>(c) * (cell_w + gap);
                const float cy = grid_t + static_cast<float>(r) * (cell_h + gap);
                cell.rect = D2D1::RectF(cx, cy, cx + cell_w, cy + cell_h);

                if (cell.day == 0)
                {
                    // Subtle out-of-month ghost cell
                    rt->FillRoundedRectangle(D2D1::RoundedRect(cell.rect, PILL_RADIUS, PILL_RADIUS),
                        Brush(pal.window_bg, pal.mode == ThemeMode::HighContrast ? 0.f : 0.45f));
                    continue;
                }

                const bool sel = (cell.date == cal_selected);
                const bool hov = (r == cal_hover_r && c == cal_hover_c);
                const int lv = cell.heat_level;

                rt->FillRoundedRectangle(D2D1::RoundedRect(cell.rect, PILL_RADIUS, PILL_RADIUS), Brush(pal.heat[lv]));

                // High contrast: crisp proportional meter along bottom edge (never sits behind text)
                if (pal.mode == ThemeMode::HighContrast && lv > 0)
                {
                    const float ml = cell.rect.left + 8.f;
                    const float mr = cell.rect.right - 8.f;
                    const float my = cell.rect.bottom - 7.f;
                    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(ml, my, mr, my + 4.f), 2.f, 2.f), Brush(pal.grid_line));
                    const float fw = (mr - ml) * (static_cast<float>(lv) / 5.f);
                    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(ml, my, ml + fw, my + 4.f), 2.f, 2.f), Brush(pal.accent));
                }

                // Cell border
                if (sel)
                {
                    rt->DrawRoundedRectangle(D2D1::RoundedRect(cell.rect, PILL_RADIUS, PILL_RADIUS), Brush(pal.accent), 2.f);
                }
                else if (hov)
                {
                    rt->DrawRoundedRectangle(D2D1::RoundedRect(cell.rect, PILL_RADIUS, PILL_RADIUS), Brush(pal.text_primary, 0.7f), 1.4f);
                }
                else if (lv == 0 || pal.mode == ThemeMode::HighContrast)
                {
                    rt->DrawRoundedRectangle(D2D1::RoundedRect(cell.rect, PILL_RADIUS, PILL_RADIUS), Brush(pal.border), 1.f);
                }

                // Day number (top-left; Today gets an accent badge!)
                const std::wstring day_str = std::to_wstring(cell.day);
                if (cell.is_today)
                {
                    const D2D1_RECT_F badge = D2D1::RectF(cx + 6.f, cy + 5.f, cx + 28.f, cy + 23.f);
                    rt->FillRoundedRectangle(D2D1::RoundedRect(badge, 9.f, 9.f), Brush(pal.accent));
                    DrawTextBox(rt, TS_CAL_DAY, day_str, badge, pal.accent_text, DWRITE_TEXT_ALIGNMENT_CENTER, 0.90f);
                }
                else
                {
                    DrawTextBox(rt, TS_CAL_DAY, day_str,
                        D2D1::RectF(cx + 8.f, cy + 4.f, cx + 34.f, cy + 22.f), pal.heat_text[lv]);
                }

                // Traffic value & micro down/up bar
                if (cell.Total() > 0)
                {
                    const std::wstring val_str = FormatKBytesCompact(cell.Total());
                    const float val_top = (cell_h >= 46.f) ? (cy + cell_h - 24.f) : (cy + 5.f);
                    const float val_l = (cell_h >= 46.f) ? (cx + 8.f) : (cx + 32.f);
                    DrawTextBox(rt, TS_CAL_VAL, val_str,
                        D2D1::RectF(val_l, val_top, cx + cell_w - 8.f, cy + cell_h - 8.f),
                        pal.heat_sub[lv], DWRITE_TEXT_ALIGNMENT_TRAILING);

                    // 2.5 DIP stacked download/upload micro-bar along bottom edge
                    if (pal.mode != ThemeMode::HighContrast && !cell.mixed && cell_h >= 42.f)
                    {
                        const float ml = cx + 8.f;
                        const float mr = cx + cell_w - 8.f;
                        const float mw = mr - ml;
                        const float my = cy + cell_h - 5.5f;
                        const float dn_frac = static_cast<float>(static_cast<double>(cell.down_kb) / static_cast<double>(cell.Total()));
                        const float dnw = mw * dn_frac;
                        if (dnw > 0.5f)
                            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(ml, my, ml + dnw, my + 2.5f), 1.f, 1.f),
                                Brush(lv >= 4 ? RGB(255, 255, 255) : pal.down_bar, lv >= 4 ? 0.70f : 0.90f));
                        if (mw - dnw > 0.5f)
                            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(ml + dnw + 1.f, my, mr, my + 2.5f), 1.f, 1.f),
                                Brush(pal.up_bar, 0.95f));
                    }
                }
            }
        }

        // Hover tooltip
        if (cal_hover_r >= 0 && cal_hover_r < cal_rows && cal_hover_c >= 0 && cal_hover_c < 7)
        {
            const CalCell& hc = cal_grid[cal_hover_r][cal_hover_c];
            if (hc.day > 0)
            {
                const float ay = (hc.rect.top + hc.rect.bottom) * 0.5f;
                DrawTooltip(rt, cal_grid_rect, hc.rect.left, hc.rect.right, ay, FormatFullDate(hc.date), hc.down_kb, hc.up_kb, hc.mixed);
            }
        }

        if (IsFocused(HitKind::Canvas, 0))
            DrawFocusRing(rt, D2D1::RectF(grid_l - 3.f, grid_t - 3.f, grid_r + 3.f, grid_b + 3.f), 6.f);

        // Card bottom strip: Selected day breakdown (left) + Heat-map legend (right)
        rt->DrawLine(D2D1::Point2F(card.left, bot_strip_top), D2D1::Point2F(card.right, bot_strip_top), Brush(pal.border), 1.f);
        const float sy_mid = (bot_strip_top + card.bottom) * 0.5f;

        // Right: Less [0][1][2][3][4][5] More
        float rx_leg = card.right - pad_x;
        const std::wstring more_txt = LangText(IDS_NET_USAGE_MORE);
        const std::wstring less_txt = LangText(IDS_NET_USAGE_LESS);
        const float more_w = std::ceil(MeasureTextWidth(TS_SMALL, more_txt)) + 2.f;
        const float less_w = std::ceil(MeasureTextWidth(TS_SMALL, less_txt)) + 2.f;
        DrawTextBox(rt, TS_SMALL, more_txt, D2D1::RectF(rx_leg - more_w, bot_strip_top, rx_leg, card.bottom),
            pal.text_muted, DWRITE_TEXT_ALIGNMENT_TRAILING);
        rx_leg -= (more_w + 6.f);

        const float sw_sz = 12.f;
        const float sw_gap = 3.f;
        for (int lv = 5; lv >= 0; lv--)
        {
            const D2D1_RECT_F sr = D2D1::RectF(rx_leg - sw_sz, sy_mid - sw_sz * 0.5f, rx_leg, sy_mid + sw_sz * 0.5f);
            rt->FillRoundedRectangle(D2D1::RoundedRect(sr, 2.5f, 2.5f), Brush(pal.heat[lv]));
            if (pal.mode == ThemeMode::HighContrast && lv > 0)
            {
                const float fh = sw_sz * static_cast<float>(lv) / 5.f;
                rt->FillRectangle(D2D1::RectF(sr.left + 1.f, sr.bottom - fh, sr.right - 1.f, sr.bottom - 1.f), Brush(pal.accent));
            }
            if (lv == 0 || pal.mode == ThemeMode::HighContrast)
                rt->DrawRoundedRectangle(D2D1::RoundedRect(sr, 2.5f, 2.5f), Brush(pal.border), 1.f);
            rx_leg -= (sw_sz + sw_gap);
        }
        rx_leg -= 3.f;
        DrawTextBox(rt, TS_SMALL, less_txt, D2D1::RectF(rx_leg - less_w, bot_strip_top, rx_leg, card.bottom),
            pal.text_muted, DWRITE_TEXT_ALIGNMENT_TRAILING);
        rx_leg -= (less_w + 14.f);

        // Left: Selected day details
        auto it = by_date.find(cal_selected.Key());
        const unsigned __int64 s_dn = (it != by_date.end()) ? it->second.down_kb : 0;
        const unsigned __int64 s_up = (it != by_date.end()) ? it->second.up_kb : 0;
        const bool s_mix = (it != by_date.end()) && it->second.mixed;

        float sx = card.left + pad_x;
        const std::wstring dtitle = FormatFullDate(cal_selected);
        const float dtw = (std::min)(rx_leg - sx, std::ceil(MeasureTextWidth(TS_BODY_BOLD, dtitle)) + 4.f);
        DrawTextBox(rt, TS_BODY_BOLD, dtitle, D2D1::RectF(sx, bot_strip_top, sx + dtw, card.bottom), pal.text_primary);
        sx += dtw + 12.f;

        if (s_mix)
        {
            DrawTextBox(rt, TS_BODY, LangText(IDS_NET_USAGE_TOTAL) + L" " + FormatKBytesStandard(s_dn + s_up),
                D2D1::RectF(sx, bot_strip_top, rx_leg, card.bottom), pal.text_secondary);
        }
        else
        {
            const std::wstring dn = L"↓ " + FormatKBytesStandard(s_dn);
            const std::wstring up = L"↑ " + FormatKBytesStandard(s_up);
            const std::wstring tot = LangText(IDS_NET_USAGE_TOTAL) + L" " + FormatKBytesStandard(s_dn + s_up);
            const float dnw = std::ceil(MeasureTextWidth(TS_BODY_BOLD, dn)) + 4.f;
            const float upw = std::ceil(MeasureTextWidth(TS_BODY_BOLD, up)) + 4.f;
            if (sx + dnw < rx_leg)
            {
                DrawTextBox(rt, TS_BODY_BOLD, dn, D2D1::RectF(sx, bot_strip_top, (std::min)(rx_leg, sx + dnw), card.bottom), pal.down_text);
                sx += dnw + 10.f;
            }
            if (sx + upw < rx_leg)
            {
                DrawTextBox(rt, TS_BODY_BOLD, up, D2D1::RectF(sx, bot_strip_top, (std::min)(rx_leg, sx + upw), card.bottom), pal.up_text);
                sx += upw + 12.f;
            }
            if (sx + 40.f < rx_leg)
            {
                DrawTextBox(rt, TS_BODY, tot, D2D1::RectF(sx, bot_strip_top, rx_leg, card.bottom), pal.text_secondary);
            }
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Window Footer

    void RenderFooter(ID2D1RenderTarget* rt, const D2D1_RECT_F& footer)
    {
        const float cy = (footer.top + footer.bottom) * 0.5f;
        const float btn_h = 30.f;
        float rx = footer.right;

        // Close button
        const std::wstring close_txt = LangText(TXT_CLOSE);
        const float close_w = (std::max)(78.f, std::ceil(MeasureTextWidth(TS_BTN, close_txt)) + 28.f);
        const D2D1_RECT_F rc_close = D2D1::RectF(rx - close_w, cy - btn_h * 0.5f, rx, cy + btn_h * 0.5f);
        DrawButton(rt, HitKind::BtnClose, 0, rc_close, close_txt);
        rx = rc_close.left - 8.f;

        // Export CSV… button
        const std::wstring exp_txt = LangText(IDS_NET_USAGE_EXPORT_CSV);
        const float exp_w = (std::max)(96.f, std::ceil(MeasureTextWidth(TS_BTN, exp_txt)) + 24.f);
        const D2D1_RECT_F rc_exp = D2D1::RectF(rx - exp_w, cy - btn_h * 0.5f, rx, cy + btn_h * 0.5f);
        DrawButton(rt, HitKind::BtnExportCsv, 0, rc_exp, exp_txt, !table_rows.empty());
        rx = rc_exp.left - 8.f;

        // Copy button
        const std::wstring copy_txt = LangText(IDS_NET_USAGE_COPY);
        const float copy_w = (std::max)(68.f, std::ceil(MeasureTextWidth(TS_BTN, copy_txt)) + 24.f);
        const D2D1_RECT_F rc_copy = D2D1::RectF(rx - copy_w, cy - btn_h * 0.5f, rx, cy + btn_h * 0.5f);
        DrawButton(rt, HitKind::BtnCopy, 0, rc_copy, copy_txt, !by_date.empty());
        rx = rc_copy.left - 12.f;

        // Left metadata + optional transient "Copied" pill
        float lx = footer.left;
        if (!toast_text.empty())
        {
            const float tw = std::ceil(MeasureTextWidth(TS_TABLE_HDR, toast_text)) + 18.f;
            const D2D1_RECT_F tr = D2D1::RectF(lx, cy - 11.f, lx + tw, cy + 11.f);
            rt->FillRoundedRectangle(D2D1::RoundedRect(tr, 11.f, 11.f), Brush(pal.toast_bg));
            DrawTextBox(rt, TS_TABLE_HDR, toast_text, tr, pal.toast_text, DWRITE_TEXT_ALIGNMENT_CENTER);
            lx = tr.right + 10.f;
        }
        std::wstring meta;
        if (recorded_days > 0)
        {
            const std::wstring since_str = FormatShortDayMonth(earliest_date) + L" " + std::to_wstring(earliest_date.year);
            meta = LangFormat(IDS_NET_USAGE_RECORDED_SINCE, { since_str.c_str(), recorded_days });
        }
        else
        {
            meta = LangText(IDS_NET_USAGE_NO_DATA);
        }
        if (lx + 40.f < rx)
            DrawTextBox(rt, TS_SMALL, meta, D2D1::RectF(lx, footer.top, rx, footer.bottom), pal.text_muted);
    }

    /////////////////////////////////////////////////////////////////////////
    // Paint & Offscreen Render

    void Paint()
    {
        if (!EnsureHwndTarget())
            return;
        const D2D1_SIZE_F sz = hwnd_rt->GetSize();
        hwnd_rt->BeginDraw();
        hwnd_rt->SetTransform(D2D1::Matrix3x2F::Identity());
        Render(hwnd_rt.Get(), sz.width, sz.height);
        const HRESULT hr = hwnd_rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET)
        {
            DiscardTarget();
            Invalidate();
        }
    }

    bool RenderToWicBitmap(IWICBitmap** out_bitmap, int logical_w, int logical_h, UINT target_dpi, ThemeMode mode)
    {
        IWICImagingFactory* wic = CWICFactory::GetWIC();
        if (wic == nullptr || out_bitmap == nullptr || !EnsureFactory() || !EnsureTextFormats())
            return false;

        dpi = target_dpi > 0 ? target_dpi : 96;
        scale = static_cast<float>(dpi) / 96.f;
        theme = mode;
        pal = BuildPalette(mode);

        const UINT pw = static_cast<UINT>(std::lround(static_cast<float>(logical_w) * scale));
        const UINT ph = static_cast<UINT>(std::lround(static_cast<float>(logical_h) * scale));
        ComPtr<IWICBitmap> bmp;
        if (FAILED(wic->CreateBitmap(pw, ph, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp)))
            return false;
        const auto rt_props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            static_cast<float>(dpi), static_cast<float>(dpi));
        ComPtr<ID2D1RenderTarget> rt;
        if (FAILED(d2d_factory->CreateWicBitmapRenderTarget(bmp.Get(), rt_props, &rt)))
            return false;
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ComPtr<ID2D1SolidColorBrush> old_brush = brush;
        if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), &brush)))
        {
            brush = old_brush;
            return false;
        }

        // First dry-pass lays out rects (so table_body_rect / chart_bars are populated for any hover/scroll state)
        rt->BeginDraw();
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
        Render(rt.Get(), static_cast<float>(logical_w), static_cast<float>(logical_h));
        const HRESULT hr = rt->EndDraw();
        brush = old_brush;
        if (FAILED(hr))
            return false;
        *out_bitmap = bmp.Detach();
        return true;
    }

    /////////////////////////////////////////////////////////////////////////
    // Mouse & Keyboard Input

    void ActivateControl(HitKind kind, int param)
    {
        switch (kind)
        {
        case HitKind::ViewTab:
            view_mode = static_cast<ViewMode>(param);
            hover_kind = HitKind::None;
            chart_hover = -1;
            table_hover = -1;
            cal_hover_r = cal_hover_c = -1;
            UpdateAccessibility();
            Invalidate();
            break;
        case HitKind::ChartGran:
            chart_gran = static_cast<ChartGranularity>(param);
            BuildChartBars(true);
            UpdateAccessibility();
            Invalidate();
            break;
        case HitKind::NavPrev:
            StepPeriod(-1);
            break;
        case HitKind::NavNext:
            StepPeriod(1);
            break;
        case HitKind::NavToday:
            JumpToToday();
            break;
        case HitKind::TableGroup:
            table_group = static_cast<HistoryTrafficViewType>(param);
            theApp.m_cfg_data.m_view_type = table_group;
            table_scroll_y = 0.f;
            table_selected = 0;
            BuildTableRows();
            UpdateAccessibility();
            Invalidate();
            break;
        case HitKind::TableScale:
            table_log_scale = (param != 0);
            theApp.m_cfg_data.m_use_log_scale = table_log_scale;
            Invalidate();
            break;
        case HitKind::TableColHeader:
        {
            const TableSortCol clicked = (param == 0) ? TableSortCol::Date
                : (param == 1) ? TableSortCol::Download
                : (param == 2) ? TableSortCol::Upload : TableSortCol::Total;
            if (table_sort_col == clicked)
                table_sort_desc = !table_sort_desc;
            else
            {
                table_sort_col = clicked;
                table_sort_desc = true;
            }
            SortTableRows();
            Invalidate();
            break;
        }
        case HitKind::CalOptions:
            ShowCalendarOptionsMenu();
            break;
        case HitKind::BtnCopy:
            CopySelection();
            break;
        case HitKind::BtnExportCsv:
            ExportCsv();
            break;
        case HitKind::BtnClose:
            if (owner != nullptr)
                owner->EndDialog(IDCANCEL);
            break;
        default:
            break;
        }
    }

    void ShowCalendarOptionsMenu()
    {
        if (owner == nullptr || owner->GetSafeHwnd() == nullptr)
            return;
        CMenu menu;
        menu.CreatePopupMenu();

        CMenu week_sub;
        week_sub.CreatePopupMenu();
        const std::wstring locale_lbl = LangText(IDS_NET_USAGE_WEEK_LOCALE) + L" (" + WeekdayShortName(locale_first_dow) + L")";
        week_sub.AppendMenu(MF_STRING | (week_start_pref == WeekStartPref::Locale ? MF_CHECKED : 0), ID_HIST_WEEK_LOCALE, locale_lbl.c_str());
        week_sub.AppendMenu(MF_STRING | (week_start_pref == WeekStartPref::Sunday ? MF_CHECKED : 0), ID_HIST_WEEK_SUNDAY, LangText(L"TXT_SUNDAY").c_str());
        week_sub.AppendMenu(MF_STRING | (week_start_pref == WeekStartPref::Monday ? MF_CHECKED : 0), ID_HIST_WEEK_MONDAY, LangText(L"TXT_MONDAY").c_str());

        menu.AppendMenu(MF_POPUP, reinterpret_cast<UINT_PTR>(week_sub.GetSafeHmenu()), LangText(IDS_NET_USAGE_WEEK_START).c_str());
        menu.AppendMenu(MF_SEPARATOR);
        menu.AppendMenu(MF_STRING, ID_HIST_JUMP_TODAY, LangText(L"TXT_GO_TO_TODAY").c_str());

        // Position below the options button
        POINT pt{};
        bool found = false;
        for (const auto& c : controls)
        {
            if (c.kind == HitKind::CalOptions)
            {
                pt.x = static_cast<LONG>(std::lround(c.rect.left * scale));
                pt.y = static_cast<LONG>(std::lround(c.rect.bottom * scale));
                ::ClientToScreen(owner->GetSafeHwnd(), &pt);
                found = true;
                break;
            }
        }
        if (!found) ::GetCursorPos(&pt);
        menu.TrackPopupMenu(TPM_LEFTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, owner);
    }

    void ShowTableContextMenu(CPoint client_pt)
    {
        if (owner == nullptr || owner->GetSafeHwnd() == nullptr)
            return;
        CMenu menu;
        menu.CreatePopupMenu();
        const UINT has_sel = (table_selected >= 0 && table_selected < static_cast<int>(table_rows.size())) ? MF_ENABLED : MF_GRAYED;
        const UINT has_rows = !table_rows.empty() ? MF_ENABLED : MF_GRAYED;
        menu.AppendMenu(MF_STRING | has_sel, ID_HIST_COPY_ROW, (LangText(IDS_NET_USAGE_COPY_ROW) + L"\tCtrl+C").c_str());
        menu.AppendMenu(MF_STRING | has_rows, ID_HIST_COPY_ALL, LangText(IDS_NET_USAGE_COPY_ALL).c_str());
        menu.AppendMenu(MF_STRING | has_rows, ID_HIST_EXPORT_CSV, LangText(IDS_NET_USAGE_EXPORT_CSV).c_str());
        menu.AppendMenu(MF_SEPARATOR);
        menu.AppendMenu(MF_STRING | (!table_log_scale ? MF_CHECKED : 0), ID_HIST_SCALE_LINEAR, LangText(L"TXT_USE_LINEAR_SCALE").c_str());
        menu.AppendMenu(MF_STRING | (table_log_scale ? MF_CHECKED : 0), ID_HIST_SCALE_LOG, LangText(L"TXT_USE_LOG_SCALE").c_str());

        POINT pt = client_pt;
        ::ClientToScreen(owner->GetSafeHwnd(), &pt);
        menu.TrackPopupMenu(TPM_LEFTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, owner);
    }

    bool HitTestControl(float x, float y, HitKind& out_kind, int& out_param) const
    {
        // Reverse order so foreground buttons win over Canvas
        for (int i = static_cast<int>(controls.size()) - 1; i >= 0; i--)
        {
            const auto& c = controls[static_cast<size_t>(i)];
            if (c.kind == HitKind::Canvas)
                continue;
            if (c.enabled && PtInRectF(c.rect, x, y))
            {
                out_kind = c.kind;
                out_param = c.param;
                return true;
            }
        }
        out_kind = HitKind::None;
        out_param = 0;
        return false;
    }

    void OnMouseMove(CPoint pt)
    {
        if (!tracking_mouse && owner != nullptr && owner->GetSafeHwnd() != nullptr)
        {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, owner->GetSafeHwnd(), 0 };
            tracking_mouse = (::TrackMouseEvent(&tme) != FALSE);
        }
        const float x = static_cast<float>(pt.x) / scale;
        const float y = static_cast<float>(pt.y) / scale;

        if (dragging_scroll && view_mode == ViewMode::Table)
        {
            const float track_h = table_scroll_track.bottom - table_scroll_track.top;
            const float thumb_h = table_scroll_thumb.bottom - table_scroll_thumb.top;
            const float denom = (std::max)(1.f, track_h - thumb_h);
            const float delta = (y - drag_start_y) / denom * table_max_scroll;
            table_scroll_y = drag_start_scroll + delta;
            ClampTableScroll();
            Invalidate();
            return;
        }

        bool dirty = false;
        HitKind nk = HitKind::None;
        int np = 0;
        HitTestControl(x, y, nk, np);
        if (nk != hover_kind || np != hover_param)
        {
            hover_kind = nk;
            hover_param = np;
            dirty = true;
        }

        if (view_mode == ViewMode::Chart)
        {
            int nh = -1;
            if (nk == HitKind::None)
            {
                for (int i = 0; i < static_cast<int>(chart_bars.size()); i++)
                {
                    if (PtInRectF(chart_bars[static_cast<size_t>(i)].slot_rect, x, y))
                    {
                        nh = i;
                        break;
                    }
                }
            }
            if (nh != chart_hover)
            {
                chart_hover = nh;
                dirty = true;
            }
        }
        else if (view_mode == ViewMode::Table)
        {
            const bool sh = (table_max_scroll > 0.5f) && PtInRectF(table_scroll_track, x, y);
            if (sh != scroll_hover) { scroll_hover = sh; dirty = true; }
            int nh = -1;
            if (nk == HitKind::None && PtInRectF(table_body_rect, x, y))
            {
                const int idx = static_cast<int>(std::floor((y - table_body_rect.top + table_scroll_y) / TABLE_ROW_H));
                if (idx >= 0 && idx < static_cast<int>(table_rows.size()))
                    nh = idx;
            }
            if (nh != table_hover)
            {
                table_hover = nh;
                dirty = true;
            }
        }
        else if (view_mode == ViewMode::Calendar)
        {
            int nr = -1, nc = -1;
            if (nk == HitKind::None && PtInRectF(cal_grid_rect, x, y))
            {
                for (int r = 0; r < cal_rows && nr < 0; r++)
                {
                    for (int c = 0; c < 7; c++)
                    {
                        if (cal_grid[r][c].day > 0 && PtInRectF(cal_grid[r][c].rect, x, y))
                        {
                            nr = r;
                            nc = c;
                            break;
                        }
                    }
                }
            }
            if (nr != cal_hover_r || nc != cal_hover_c)
            {
                cal_hover_r = nr;
                cal_hover_c = nc;
                dirty = true;
            }
        }

        if (dirty)
            Invalidate();
    }

    void OnMouseLeave()
    {
        tracking_mouse = false;
        bool dirty = (hover_kind != HitKind::None || chart_hover != -1 || table_hover != -1
            || cal_hover_r != -1 || scroll_hover);
        hover_kind = HitKind::None;
        hover_param = 0;
        chart_hover = -1;
        table_hover = -1;
        cal_hover_r = cal_hover_c = -1;
        scroll_hover = false;
        if (dirty)
            Invalidate();
    }

    void OnLButtonDown(CPoint pt)
    {
        if (owner != nullptr)
            owner->SetFocus();
        focus_visible = false;
        const float x = static_cast<float>(pt.x) / scale;
        const float y = static_cast<float>(pt.y) / scale;

        HitKind k = HitKind::None;
        int p = 0;
        if (HitTestControl(x, y, k, p))
        {
            focus_kind = k;
            focus_param = p;
            ActivateControl(k, p);
            return;
        }

        if (view_mode == ViewMode::Chart)
        {
            for (int i = 0; i < static_cast<int>(chart_bars.size()); i++)
            {
                if (PtInRectF(chart_bars[static_cast<size_t>(i)].slot_rect, x, y))
                {
                    chart_selected = i;
                    focus_kind = HitKind::Canvas;
                    focus_param = 0;
                    UpdateAccessibility();
                    Invalidate();
                    return;
                }
            }
        }
        else if (view_mode == ViewMode::Table)
        {
            if (table_max_scroll > 0.5f && PtInRectF(table_scroll_track, x, y))
            {
                if (PtInRectF(table_scroll_thumb, x, y))
                {
                    dragging_scroll = true;
                    drag_start_y = y;
                    drag_start_scroll = table_scroll_y;
                    if (owner != nullptr) owner->SetCapture();
                }
                else
                {
                    const float body_h = table_body_rect.bottom - table_body_rect.top;
                    table_scroll_y += (y < table_scroll_thumb.top) ? -body_h : body_h;
                    ClampTableScroll();
                    Invalidate();
                }
                return;
            }
            if (PtInRectF(table_body_rect, x, y))
            {
                const int idx = static_cast<int>(std::floor((y - table_body_rect.top + table_scroll_y) / TABLE_ROW_H));
                if (idx >= 0 && idx < static_cast<int>(table_rows.size()))
                {
                    table_selected = idx;
                    focus_kind = HitKind::Canvas;
                    focus_param = 0;
                    UpdateAccessibility();
                    Invalidate();
                }
            }
        }
        else if (view_mode == ViewMode::Calendar)
        {
            for (int r = 0; r < cal_rows; r++)
            {
                for (int c = 0; c < 7; c++)
                {
                    if (cal_grid[r][c].day > 0 && PtInRectF(cal_grid[r][c].rect, x, y))
                    {
                        cal_selected = cal_grid[r][c].date;
                        focus_kind = HitKind::Canvas;
                        focus_param = 0;
                        UpdateAccessibility();
                        Invalidate();
                        return;
                    }
                }
            }
        }
    }

    void OnLButtonUp()
    {
        if (dragging_scroll)
        {
            dragging_scroll = false;
            if (owner != nullptr && ::GetCapture() == owner->GetSafeHwnd())
                ::ReleaseCapture();
            Invalidate();
        }
    }

    void OnRButtonUp(CPoint pt)
    {
        const float x = static_cast<float>(pt.x) / scale;
        const float y = static_cast<float>(pt.y) / scale;
        if (view_mode == ViewMode::Table)
        {
            if (PtInRectF(table_body_rect, x, y))
            {
                const int idx = static_cast<int>(std::floor((y - table_body_rect.top + table_scroll_y) / TABLE_ROW_H));
                if (idx >= 0 && idx < static_cast<int>(table_rows.size()))
                {
                    table_selected = idx;
                    Invalidate();
                }
            }
            ShowTableContextMenu(pt);
        }
        else if (view_mode == ViewMode::Calendar && PtInRectF(cal_grid_rect, x, y))
        {
            ShowCalendarOptionsMenu();
        }
    }

    void OnMouseWheel(short zDelta)
    {
        if (view_mode == ViewMode::Table)
        {
            const float step = TABLE_ROW_H * 3.f;
            table_scroll_y -= (static_cast<float>(zDelta) / 120.f) * step;
            ClampTableScroll();
            Invalidate();
        }
        else if (view_mode == ViewMode::Calendar)
        {
            if (zDelta > 0) StepPeriod(-1);
            else if (zDelta < 0) StepPeriod(1);
        }
    }

    bool WantHandCursor(CPoint pt) const
    {
        const float x = static_cast<float>(pt.x) / scale;
        const float y = static_cast<float>(pt.y) / scale;
        HitKind k = HitKind::None;
        int p = 0;
        if (HitTestControl(x, y, k, p))
            return true;
        if (view_mode == ViewMode::Chart)
        {
            for (const auto& b : chart_bars)
                if (PtInRectF(b.slot_rect, x, y)) return true;
        }
        else if (view_mode == ViewMode::Calendar)
        {
            for (int r = 0; r < cal_rows; r++)
                for (int c = 0; c < 7; c++)
                    if (cal_grid[r][c].day > 0 && PtInRectF(cal_grid[r][c].rect, x, y)) return true;
        }
        return false;
    }

    bool OnKeyDown(WPARAM vk)
    {
        const bool ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;

        if (vk == VK_ESCAPE)
        {
            if (owner != nullptr)
                owner->EndDialog(IDCANCEL);
            return true;
        }
        if (ctrl && (vk == 'C' || vk == VK_INSERT))
        {
            CopySelection();
            return true;
        }

        // Tab / Shift+Tab cycles cleanly across all enabled controls (including Canvas)
        if (vk == VK_TAB)
        {
            focus_visible = true;
            std::vector<int> enabled_indices;
            int cur_pos = -1;
            for (int i = 0; i < static_cast<int>(controls.size()); i++)
            {
                const auto& c = controls[static_cast<size_t>(i)];
                if (!c.enabled) continue;
                if (c.kind == focus_kind && c.param == focus_param)
                    cur_pos = static_cast<int>(enabled_indices.size());
                enabled_indices.push_back(i);
            }
            if (!enabled_indices.empty())
            {
                int next_pos = 0;
                if (cur_pos < 0)
                    next_pos = shift ? static_cast<int>(enabled_indices.size()) - 1 : 0;
                else
                    next_pos = (cur_pos + (shift ? -1 : 1) + static_cast<int>(enabled_indices.size())) % static_cast<int>(enabled_indices.size());
                const auto& nc = controls[static_cast<size_t>(enabled_indices[static_cast<size_t>(next_pos)])];
                focus_kind = nc.kind;
                focus_param = nc.param;
                if (!nc.acc_name.empty() && owner != nullptr && owner->GetSafeHwnd() != nullptr)
                    CAccHelper::SetValue(owner->GetSafeHwnd(), nc.acc_name.c_str());
                Invalidate();
            }
            return true;
        }

        if ((vk == VK_RETURN || vk == VK_SPACE) && focus_kind != HitKind::Canvas && focus_kind != HitKind::None)
        {
            focus_visible = true;
            ActivateControl(focus_kind, focus_param);
            return true;
        }

        // Arrow navigation inside active view (works whenever Canvas is focused OR directly with arrows)
        if (view_mode == ViewMode::Chart)
        {
            const int n = static_cast<int>(chart_bars.size());
            if (n > 0)
            {
                if (vk == VK_LEFT)
                {
                    if (chart_selected > 0) chart_selected--;
                    else if (CanGoPrev()) { StepPeriod(-1); chart_selected = static_cast<int>(chart_bars.size()) - 1; }
                    UpdateAccessibility();
                    Invalidate();
                    return true;
                }
                if (vk == VK_RIGHT)
                {
                    if (chart_selected + 1 < n) chart_selected++;
                    else if (CanGoNext()) { StepPeriod(1); chart_selected = 0; }
                    UpdateAccessibility();
                    Invalidate();
                    return true;
                }
                if (vk == VK_HOME) { chart_selected = 0; UpdateAccessibility(); Invalidate(); return true; }
                if (vk == VK_END) { chart_selected = n - 1; UpdateAccessibility(); Invalidate(); return true; }
                if (vk == VK_PRIOR) { StepPeriod(-1); return true; }
                if (vk == VK_NEXT) { StepPeriod(1); return true; }
            }
        }
        else if (view_mode == ViewMode::Table)
        {
            const int n = static_cast<int>(table_rows.size());
            if (n > 0)
            {
                const int page = (std::max)(1, static_cast<int>((table_body_rect.bottom - table_body_rect.top) / TABLE_ROW_H));
                int next = table_selected;
                if (vk == VK_UP) next = (std::max)(0, table_selected - 1);
                else if (vk == VK_DOWN) next = (std::min)(n - 1, table_selected + 1);
                else if (vk == VK_PRIOR) next = (std::max)(0, table_selected - page);
                else if (vk == VK_NEXT) next = (std::min)(n - 1, table_selected + page);
                else if (vk == VK_HOME) next = 0;
                else if (vk == VK_END) next = n - 1;
                else return false;
                if (next != table_selected)
                {
                    table_selected = next;
                    EnsureTableRowVisible(table_selected);
                    UpdateAccessibility();
                    Invalidate();
                }
                return true;
            }
        }
        else if (view_mode == ViewMode::Calendar)
        {
            int delta_days = 0;
            if (vk == VK_LEFT) delta_days = -1;
            else if (vk == VK_RIGHT) delta_days = 1;
            else if (vk == VK_UP) delta_days = -7;
            else if (vk == VK_DOWN) delta_days = 7;
            else if (vk == VK_PRIOR) { StepPeriod(-1); return true; }
            else if (vk == VK_NEXT) { StepPeriod(1); return true; }
            else return false;

            const SimpleDate nd = CivilFromDays(DaysFromCivil(cal_selected) + delta_days);
            if (nd.year >= earliest_date.year && nd <= today)
            {
                cal_selected = nd;
                if (nd.year != cal_year || nd.month != cal_month)
                {
                    cal_year = nd.year;
                    cal_month = nd.month;
                    BuildCalendarGrid();
                }
                UpdateAccessibility();
                Invalidate();
            }
            return true;
        }
        return false;
    }
};

/////////////////////////////////////////////////////////////////////////////
// CHistoryTrafficDlg MFC Wrapper

IMPLEMENT_DYNAMIC(CHistoryTrafficDlg, CBaseDialog)

CHistoryTrafficDlg::CHistoryTrafficDlg(deque<HistoryTraffic>& history_traffics, CWnd* pParent /*=NULL*/)
    : CBaseDialog(IDD_HISTORY_TRAFFIC_DIALOG, pParent)
    , m_history_traffics(history_traffics)
    , m_impl(std::make_unique<Impl>(this, history_traffics))
{
}

CHistoryTrafficDlg::~CHistoryTrafficDlg()
{
}

CString CHistoryTrafficDlg::GetDialogName() const
{
    return _T("HistoryTrafficDlg");
}

void CHistoryTrafficDlg::DoDataExchange(CDataExchange* pDX)
{
    CBaseDialog::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CHistoryTrafficDlg, CBaseDialog)
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_RBUTTONUP()
    ON_WM_MOUSEWHEEL()
    ON_WM_SETCURSOR()
    ON_WM_TIMER()
    ON_WM_SETFOCUS()
    ON_WM_KILLFOCUS()
    ON_WM_CAPTURECHANGED()
    ON_MESSAGE(WM_DPICHANGED, &CHistoryTrafficDlg::OnDpiChanged)
    ON_COMMAND(ID_HIST_COPY_ROW, &CHistoryTrafficDlg::OnHistCopyRow)
    ON_COMMAND(ID_HIST_COPY_ALL, &CHistoryTrafficDlg::OnHistCopyAll)
    ON_COMMAND(ID_HIST_EXPORT_CSV, &CHistoryTrafficDlg::OnHistExportCsv)
    ON_COMMAND(ID_HIST_SCALE_LINEAR, &CHistoryTrafficDlg::OnHistScaleLinear)
    ON_COMMAND(ID_HIST_SCALE_LOG, &CHistoryTrafficDlg::OnHistScaleLog)
    ON_COMMAND(ID_HIST_WEEK_LOCALE, &CHistoryTrafficDlg::OnHistWeekLocale)
    ON_COMMAND(ID_HIST_WEEK_SUNDAY, &CHistoryTrafficDlg::OnHistWeekSunday)
    ON_COMMAND(ID_HIST_WEEK_MONDAY, &CHistoryTrafficDlg::OnHistWeekMonday)
    ON_COMMAND(ID_HIST_JUMP_TODAY, &CHistoryTrafficDlg::OnHistJumpToday)
END_MESSAGE_MAP()

BOOL CHistoryTrafficDlg::OnInitDialog()
{
    // Set minimum size BEFORE CBaseDialog::OnInitDialog so it uses our modern minimum instead of the old template size
    SetMinSize(MIN_W_DIP, MIN_H_DIP);

    CBaseDialog::OnInitDialog();

    SetIcon(theApp.GetMenuIcon(IDI_STATISTICS), FALSE);
    SetWindowText(CCommon::LoadText(IDS_NET_USAGE_TITLE));

    // Destroy the legacy template child controls (IDC_TAB1, IDOK) so Direct2D owns the full client surface cleanly
    EnableDynamicLayout(FALSE);
    if (CWnd* pTab = GetDlgItem(IDC_TAB1))
        pTab->DestroyWindow();
    if (CWnd* pOk = GetDlgItem(IDOK))
        pOk->DestroyWindow();

    // Update DPI & ensure window starts at a clean modern size (upgrading tiny legacy saved sizes)
    UINT win_dpi = CDllFunctions::GetWindowDpi(m_hWnd);
    if (win_dpi == 0)
        win_dpi = static_cast<UINT>(theApp.GetDpi() > 0 ? theApp.GetDpi() : 96);
    m_impl->dpi = win_dpi;
    m_impl->scale = static_cast<float>(win_dpi) / 96.f;

    CRect wr;
    GetWindowRect(&wr);
    const int min_px_w = DPI(MIN_W_DIP);
    const int min_px_h = DPI(MIN_H_DIP);
    const int def_px_w = DPI(DEFAULT_W_DIP);
    const int def_px_h = DPI(DEFAULT_H_DIP);
    if (wr.Width() < min_px_w || wr.Height() < min_px_h)
    {
        HMONITOR mon = ::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{ sizeof(mi) };
        int target_w = def_px_w;
        int target_h = def_px_h;
        int x = wr.left;
        int y = wr.top;
        if (::GetMonitorInfoW(mon, &mi))
        {
            const CRect work{ mi.rcWork };
            target_w = (std::min)(target_w, work.Width() - DPI(32));
            target_h = (std::min)(target_h, work.Height() - DPI(32));
            target_w = (std::max)(target_w, min_px_w);
            target_h = (std::max)(target_h, min_px_h);
            x = work.left + (work.Width() - target_w) / 2;
            y = work.top + (work.Height() - target_h) / 2;
        }
        SetWindowPos(nullptr, x, y, target_w, target_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // Apply theme palette
    OnApplyTheme();

    // Build data snapshot (including today's live unsaved traffic)
    m_impl->LoadSnapshot(false);
    m_impl->UpdateAccessibility();

    // Live refresh timer (lightweight: skips work when today's traffic hasn't changed)
    SetTimer(LIVE_REFRESH_TIMER_ID, LIVE_REFRESH_MS, nullptr);

    SetFocus();
    return FALSE; // we explicitly set focus to the dialog surface
}

void CHistoryTrafficDlg::OnApplyTheme()
{
    if (!m_impl)
        return;
    if (IsHighContrastTheme())
        m_impl->theme = ThemeMode::HighContrast;
    else if (IsDarkTheme())
        m_impl->theme = ThemeMode::Dark;
    else
        m_impl->theme = ThemeMode::Light;
    m_impl->pal = BuildPalette(m_impl->theme);
    m_impl->Invalidate();
}

void CHistoryTrafficDlg::OnDestroy()
{
    KillTimer(LIVE_REFRESH_TIMER_ID);
    KillTimer(TOAST_TIMER_ID);
    if (m_impl)
        m_impl->DiscardTarget();
    CBaseDialog::OnDestroy();
}

BOOL CHistoryTrafficDlg::OnEraseBkgnd(CDC* /*pDC*/)
{
    return TRUE; // Direct2D paints the entire client area (zero flicker)
}

void CHistoryTrafficDlg::OnPaint()
{
    CPaintDC dc(this);
    if (m_impl)
        m_impl->Paint();
}

void CHistoryTrafficDlg::OnSize(UINT nType, int cx, int cy)
{
    CBaseDialog::OnSize(nType, cx, cy);
    if (m_impl && nType != SIZE_MINIMIZED && cx > 0 && cy > 0)
    {
        if (m_impl->hwnd_rt)
            m_impl->hwnd_rt->Resize(D2D1::SizeU(static_cast<UINT32>(cx), static_cast<UINT32>(cy)));
        Invalidate(FALSE);
    }
}

void CHistoryTrafficDlg::OnMouseMove(UINT /*nFlags*/, CPoint point)
{
    if (m_impl) m_impl->OnMouseMove(point);
}

void CHistoryTrafficDlg::OnMouseLeave()
{
    if (m_impl) m_impl->OnMouseLeave();
}

void CHistoryTrafficDlg::OnLButtonDown(UINT /*nFlags*/, CPoint point)
{
    if (m_impl) m_impl->OnLButtonDown(point);
}

void CHistoryTrafficDlg::OnLButtonUp(UINT /*nFlags*/, CPoint /*point*/)
{
    if (m_impl) m_impl->OnLButtonUp();
}

void CHistoryTrafficDlg::OnRButtonUp(UINT /*nFlags*/, CPoint point)
{
    if (m_impl) m_impl->OnRButtonUp(point);
}

BOOL CHistoryTrafficDlg::OnMouseWheel(UINT /*nFlags*/, short zDelta, CPoint /*pt*/)
{
    if (m_impl) m_impl->OnMouseWheel(zDelta);
    return TRUE;
}

BOOL CHistoryTrafficDlg::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
    if (nHitTest == HTCLIENT && m_impl)
    {
        POINT pt{};
        ::GetCursorPos(&pt);
        ScreenToClient(&pt);
        if (m_impl->WantHandCursor(CPoint(pt)))
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    return CBaseDialog::OnSetCursor(pWnd, nHitTest, message);
}

void CHistoryTrafficDlg::OnTimer(UINT_PTR nIDEvent)
{
    if (!m_impl)
    {
        CBaseDialog::OnTimer(nIDEvent);
        return;
    }
    if (nIDEvent == LIVE_REFRESH_TIMER_ID)
    {
        if (m_impl->RefreshLiveTodayIfChanged())
            m_impl->Invalidate();
        return;
    }
    if (nIDEvent == TOAST_TIMER_ID)
    {
        KillTimer(TOAST_TIMER_ID);
        m_impl->toast_text.clear();
        m_impl->Invalidate();
        return;
    }
    CBaseDialog::OnTimer(nIDEvent);
}

void CHistoryTrafficDlg::OnSetFocus(CWnd* pOldWnd)
{
    CBaseDialog::OnSetFocus(pOldWnd);
    if (m_impl)
    {
        m_impl->has_window_focus = true;
        m_impl->Invalidate();
    }
}

void CHistoryTrafficDlg::OnKillFocus(CWnd* pNewWnd)
{
    CBaseDialog::OnKillFocus(pNewWnd);
    if (m_impl)
    {
        m_impl->has_window_focus = false;
        m_impl->Invalidate();
    }
}

void CHistoryTrafficDlg::OnCaptureChanged(CWnd* pWnd)
{
    CBaseDialog::OnCaptureChanged(pWnd);
    if (m_impl && m_impl->dragging_scroll)
    {
        m_impl->dragging_scroll = false;
        m_impl->Invalidate();
    }
}

LRESULT CHistoryTrafficDlg::OnDpiChanged(WPARAM wParam, LPARAM lParam)
{
    LRESULT res = CBaseDialog::OnDpiChanged(wParam, lParam);
    if (m_impl)
    {
        const UINT new_dpi = HIWORD(wParam);
        if (new_dpi > 0 && new_dpi != m_impl->dpi)
        {
            m_impl->dpi = new_dpi;
            m_impl->scale = static_cast<float>(new_dpi) / 96.f;
            m_impl->DiscardTarget();
            m_impl->Invalidate();
        }
    }
    return res;
}

BOOL CHistoryTrafficDlg::PreTranslateMessage(MSG* pMsg)
{
    if (m_impl && pMsg->message == WM_KEYDOWN)
    {
        if (m_impl->OnKeyDown(pMsg->wParam))
            return TRUE;
    }
    return CBaseDialog::PreTranslateMessage(pMsg);
}

void CHistoryTrafficDlg::OnHistCopyRow()     { if (m_impl) m_impl->CopySelection(); }
void CHistoryTrafficDlg::OnHistCopyAll()     { if (m_impl) m_impl->CopyAllTableText(); }
void CHistoryTrafficDlg::OnHistExportCsv()   { if (m_impl) m_impl->ExportCsv(); }
void CHistoryTrafficDlg::OnHistScaleLinear() { if (m_impl) m_impl->ActivateControl(HitKind::TableScale, 0); }
void CHistoryTrafficDlg::OnHistScaleLog()    { if (m_impl) m_impl->ActivateControl(HitKind::TableScale, 1); }

void CHistoryTrafficDlg::OnHistWeekLocale()
{
    if (!m_impl) return;
    m_impl->week_start_pref = WeekStartPref::Locale;
    m_impl->ComputeSummaries();
    m_impl->BuildChartBars(true);
    m_impl->BuildTableRows();
    m_impl->BuildCalendarGrid();
    m_impl->Invalidate();
}

void CHistoryTrafficDlg::OnHistWeekSunday()
{
    if (!m_impl) return;
    m_impl->week_start_pref = WeekStartPref::Sunday;
    theApp.m_cfg_data.m_sunday_first = true;
    m_impl->ComputeSummaries();
    m_impl->BuildChartBars(true);
    m_impl->BuildTableRows();
    m_impl->BuildCalendarGrid();
    m_impl->Invalidate();
}

void CHistoryTrafficDlg::OnHistWeekMonday()
{
    if (!m_impl) return;
    m_impl->week_start_pref = WeekStartPref::Monday;
    theApp.m_cfg_data.m_sunday_first = false;
    m_impl->ComputeSummaries();
    m_impl->BuildChartBars(true);
    m_impl->BuildTableRows();
    m_impl->BuildCalendarGrid();
    m_impl->Invalidate();
}

void CHistoryTrafficDlg::OnHistJumpToday()
{
    if (m_impl) m_impl->JumpToToday();
}

/////////////////////////////////////////////////////////////////////////////
// Visual Verification Harness: --render-history <outdir>

namespace
{
    // Deterministic 400-day fake network usage dataset ending 2026-11-27 (never reads real history)
    deque<HistoryTraffic> BuildFakeHistory400Days()
    {
        deque<HistoryTraffic> out;
        const int64_t end_day = DaysFromCivil(2026, 11, 27);
        constexpr int TOTAL_DAYS = 400;
        for (int i = 0; i < TOTAL_DAYS; i++)
        {
            const int64_t d = end_day - i;
            const SimpleDate sd = CivilFromDays(d);
            const int dow = WeekdayFromDays(d);

            // Leave a couple of realistic zero-traffic days (e.g. away for weekend)
            if (sd.year == 2026 && sd.month == 11 && (sd.day == 8 || sd.day == 9))
                continue;

            // Deterministic rhythmic traffic (5 GB to 42 GB/day) with realistic weekend/weekday variation
            const double wave1 = std::sin(static_cast<double>(i) * 0.37 + 0.5);
            const double wave2 = std::sin(static_cast<double>(i) * 1.13 + 1.9);
            const double weekend_boost = (dow == 0 || dow == 6) ? 1.32 : 1.0;
            double down_gb = (12.5 + 7.2 * wave1 + 4.4 * wave2) * weekend_boost;
            if (down_gb < 1.8) down_gb = 1.8 + 0.7 * std::fabs(wave2);

            // Occasional heavy download spike (game install / OS image / backup)
            if (i % 19 == 8)
                down_gb += 19.5;
            else if (i % 31 == 13)
                down_gb += 28.0;

            // Fixed memorable numbers for today (2026-11-27) & hovered day (2026-11-19)
            double up_gb = down_gb * (0.11 + 0.04 * std::fabs(std::cos(static_cast<double>(i) * 0.73)));
            if (i == 0)
            {
                down_gb = 8.70;
                up_gb = 1.22;
            }
            else if (sd.year == 2026 && sd.month == 11 && sd.day == 19)
            {
                down_gb = 31.42;
                up_gb = 2.24;
            }

            HistoryTraffic h{};
            h.year = sd.year;
            h.month = sd.month;
            h.day = sd.day;
            h.down_kBytes = static_cast<unsigned __int64>(std::llround(down_gb * 1024.0 * 1024.0));
            h.up_kBytes = static_cast<unsigned __int64>(std::llround(up_gb * 1024.0 * 1024.0));
            h.mixed = false;
            out.push_back(h);
        }
        return out;
    }

    bool WriteUtf8TextFile(const std::wstring& path, const std::wstring& text)
    {
        const std::string data = Utf8Encode(text);
        HANDLE h = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            return false;
        DWORD written = 0;
        const BOOL ok = ::WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
        ::CloseHandle(h);
        return ok != FALSE && written == data.size();
    }
}

int CHistoryTrafficDlg::RunRenderHistory(const std::wstring& out_dir)
{
    wchar_t full[MAX_PATH]{};
    if (::GetFullPathNameW(out_dir.c_str(), MAX_PATH, full, nullptr) == 0)
        return 2;
    std::wstring dir = full;
    if (!dir.empty() && dir.back() != L'\\')
        dir += L'\\';
    const int created = ::SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    if (created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS && created != ERROR_FILE_EXISTS)
        return 2;
    if (CWICFactory::GetWIC() == nullptr || !CD2D1Support::CheckSupport() || !CDWriteSupport::CheckSupport())
        return 2;

    deque<HistoryTraffic> fake = BuildFakeHistory400Days();
    CHistoryTrafficDlg dlg(fake);
    Impl& impl = *dlg.m_impl;
    impl.test_mode = true;
    impl.test_connection_override = L"Ethernet · Realtek PCIe 5GbE Family Controller · 1 Gbps";
    impl.LoadSnapshot(false);

    struct RenderEntry
    {
        std::wstring file;
        std::wstring label;
        int width{};
        int height{};
        bool ok{};
    };
    std::vector<RenderEntry> entries;
    int failures = 0;

    auto render_case = [&](const std::wstring& name, const std::wstring& label,
        ViewMode vm, ChartGranularity gran, HistoryTrafficViewType tbl_grp,
        bool hover_item, ThemeMode mode, UINT target_dpi)
    {
        impl.view_mode = vm;
        impl.chart_gran = gran;
        impl.table_group = tbl_grp;
        impl.table_log_scale = false;
        impl.table_sort_col = TableSortCol::Date;
        impl.table_sort_desc = true;
        impl.table_scroll_y = 0.f;
        impl.toast_text.clear();
        impl.hover_kind = HitKind::None;
        impl.focus_visible = false;
        impl.chart_hover = -1;
        impl.table_hover = -1;
        impl.cal_hover_r = impl.cal_hover_c = -1;

        impl.BuildChartBars(true);
        impl.BuildTableRows();
        impl.BuildCalendarGrid();

        if (vm == ViewMode::Chart && gran == ChartGranularity::Days)
        {
            impl.chart_selected = 18; // Nov 19 (31.42 GB down / 2.24 GB up)
            if (hover_item)
                impl.chart_hover = 18;
        }
        else if (vm == ViewMode::Table)
        {
            impl.table_selected = 0;
            if (hover_item && impl.table_rows.size() > 3)
                impl.table_hover = 3;
        }
        else if (vm == ViewMode::Calendar)
        {
            impl.cal_selected = { 2026, 11, 27 };
            if (hover_item)
            {
                for (int r = 0; r < impl.cal_rows; r++)
                    for (int c = 0; c < 7; c++)
                        if (impl.cal_grid[r][c].day == 19)
                        {
                            impl.cal_hover_r = r;
                            impl.cal_hover_c = c;
                        }
            }
        }

        // First render pass populates chart_bars[].bar_rect & cal_grid[][].rect so tooltips anchor cleanly
        ComPtr<IWICBitmap> warm;
        impl.RenderToWicBitmap(&warm, DEFAULT_W_DIP, DEFAULT_H_DIP, target_dpi, mode);

        ComPtr<IWICBitmap> bmp;
        RenderEntry e;
        e.file = name;
        e.label = label;
        if (impl.RenderToWicBitmap(&bmp, DEFAULT_W_DIP, DEFAULT_H_DIP, target_dpi, mode) && bmp)
        {
            UINT bw = 0, bh = 0;
            bmp->GetSize(&bw, &bh);
            e.width = static_cast<int>(bw);
            e.height = static_cast<int>(bh);
            e.ok = SaveWicBitmapPng(dir + name, bmp.Get());
        }
        if (!e.ok) failures++;
        entries.push_back(std::move(e));
    };

    const UINT dpis[]{ 96, 144 };
    struct ThemeDef { ThemeMode mode; const wchar_t* tag; };
    const ThemeDef themes[]{ { ThemeMode::Dark, L"dark" }, { ThemeMode::Light, L"light" } };

    for (const auto& t : themes)
    {
        for (UINT d : dpis)
        {
            const std::wstring sfx = std::wstring(L"_") + t.tag + L"_" + std::to_wstring(d) + L".png";
            const std::wstring meta = std::wstring(t.tag) + L" · " + std::to_wstring(d) + L" dpi";
            render_case(L"history_chart_days" + sfx,       L"Chart · Days · " + meta,         ViewMode::Chart, ChartGranularity::Days,   HistoryTrafficViewType::HV_DAY,   false, t.mode, d);
            render_case(L"history_chart_days_hover" + sfx, L"Chart · Days (hover) · " + meta, ViewMode::Chart, ChartGranularity::Days,   HistoryTrafficViewType::HV_DAY,   true,  t.mode, d);
            render_case(L"history_chart_weeks" + sfx,      L"Chart · Weeks · " + meta,        ViewMode::Chart, ChartGranularity::Weeks,  HistoryTrafficViewType::HV_DAY,   false, t.mode, d);
            render_case(L"history_chart_months" + sfx,     L"Chart · Months · " + meta,       ViewMode::Chart, ChartGranularity::Months, HistoryTrafficViewType::HV_DAY,   false, t.mode, d);
            render_case(L"history_chart_years" + sfx,      L"Chart · Years · " + meta,        ViewMode::Chart, ChartGranularity::Years,  HistoryTrafficViewType::HV_DAY,   false, t.mode, d);
            render_case(L"history_table_days" + sfx,       L"Table · Days · " + meta,         ViewMode::Table, ChartGranularity::Days,   HistoryTrafficViewType::HV_DAY,   true,  t.mode, d);
            render_case(L"history_table_months" + sfx,     L"Table · Months · " + meta,       ViewMode::Table, ChartGranularity::Days,   HistoryTrafficViewType::HV_MONTH, false, t.mode, d);
            render_case(L"history_calendar" + sfx,         L"Calendar · Heat-map · " + meta,  ViewMode::Calendar, ChartGranularity::Days, HistoryTrafficViewType::HV_DAY,  false, t.mode, d);
            render_case(L"history_calendar_hover" + sfx,   L"Calendar · Hover · " + meta,     ViewMode::Calendar, ChartGranularity::Days, HistoryTrafficViewType::HV_DAY,  true,  t.mode, d);
        }
    }

    // Also render High Contrast samples at 96 DPI and a narrow 680x500 minimum-size check
    render_case(L"history_chart_days_hc_96.png", L"Chart · Days · high contrast · 96 dpi", ViewMode::Chart, ChartGranularity::Days, HistoryTrafficViewType::HV_DAY, true, ThemeMode::HighContrast, 96);
    render_case(L"history_table_days_hc_96.png", L"Table · Days · high contrast · 96 dpi", ViewMode::Table, ChartGranularity::Days, HistoryTrafficViewType::HV_DAY, false, ThemeMode::HighContrast, 96);
    render_case(L"history_calendar_hc_96.png",   L"Calendar · high contrast · 96 dpi",     ViewMode::Calendar, ChartGranularity::Days, HistoryTrafficViewType::HV_DAY, false, ThemeMode::HighContrast, 96);

    // Minimum-size 680x500 check (dark, 96 dpi)
    {
        impl.view_mode = ViewMode::Chart;
        impl.chart_gran = ChartGranularity::Days;
        impl.BuildChartBars(true);
        impl.chart_selected = 18;
        impl.chart_hover = -1;
        ComPtr<IWICBitmap> bmp;
        RenderEntry e{ L"history_minsize_dark_96.png", L"Chart · Days · min size 680×500 · dark · 96 dpi", 0, 0, false };
        if (impl.RenderToWicBitmap(&bmp, MIN_W_DIP, MIN_H_DIP, 96, ThemeMode::Dark) && bmp)
        {
            UINT bw = 0, bh = 0;
            bmp->GetSize(&bw, &bh);
            e.width = static_cast<int>(bw);
            e.height = static_cast<int>(bh);
            e.ok = SaveWicBitmapPng(dir + e.file, bmp.Get());
        }
        if (!e.ok) failures++;
        entries.push_back(std::move(e));
    }

    // Write index.html contact sheet
    std::wstring html = L"<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>Network usage renders</title>"
        L"<style>body{margin:0;padding:20px;background:#14151a;color:#e8eaf0;font:13px/1.45 'Segoe UI',sans-serif}"
        L"h1{margin:0 0 12px;font-size:20px}.grid{display:flex;flex-wrap:wrap;gap:18px}"
        L"figure{margin:0;max-width:100%}img{display:block;max-width:940px;height:auto;border:1px solid #333;border-radius:8px}"
        L"figcaption{margin-top:4px;font:12px Consolas,monospace;color:#9aa0b0}</style></head><body>"
        L"<h1>CheckIT Network usage — render verification</h1><div class=\"grid\">";
    for (const auto& e : entries)
    {
        html += L"<figure><img src=\"" + e.file + L"\" alt=\"" + e.label + L"\"><figcaption><b>"
            + e.file + L"</b> (" + std::to_wstring(e.width) + L"×" + std::to_wstring(e.height) + L") — " + e.label + L"</figcaption></figure>";
    }
    html += L"</div></body></html>";
    WriteUtf8TextFile(dir + L"index.html", html);

    return failures == 0 ? 0 : 1;
}
