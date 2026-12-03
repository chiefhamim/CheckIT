// TaskBarModernLayout.cpp: the "Tiles", "Rings", "Capsule", "Bars", "Sparkline", "Minimal", "Gauge", "Meter" and
// "Columns" taskbar window styles
//
#include "stdafx.h"
#include "TaskBarModernLayout.h"
#include <deque>
#include "TrafficMonitor.h"
#include "TaskBarDlgDrawCommon.h"
#include "TaskbarDefaultStyle.h"
#include "SkinFile.h"

using Microsoft::WRL::ComPtr;

namespace
{
    // Sizes in logical pixels (96 DPI)
    // Tiles: compact cards (the owner found the first Tiles far too wide): a 16 px ring, tight padding, 3 px between tiles
    constexpr float TILE_PAD_LEFT = 3.f, TILE_PAD_LEFT_TIGHT = 3.f;
    constexpr float TILE_PAD_RIGHT = 4.f, TILE_PAD_RIGHT_TIGHT = 3.f;
    constexpr float TILE_GAP = 2.5f, TILE_GAP_TIGHT = 2.f;
    constexpr float TILE_RADIUS = 6.f;
    constexpr float TILE_INSET = 1.f;                   // tiles and the capsule are the window height minus 2 px
    constexpr float TILE_RING_DIAMETER = 16.f;
    constexpr float TILE_RING_GAP = 2.5f, TILE_RING_GAP_TIGHT = 3.f;
    constexpr float RINGS_RING_DIAMETER = 25.f;           // refined v1.2: 25 px, 2.4 px stroke
    constexpr float RING_STROKE = 2.4f;
    constexpr float RING_GAP = 5.f, RING_GAP_TIGHT = 3.f;
    constexpr float RINGS_GAP = 6.f, RINGS_GAP_TIGHT = 6.f;           // between groups: the owner's preferred compact spacing
    constexpr float RINGS_RING_GAP = 6.f, RINGS_RING_GAP_TIGHT = 4.f; // ring to its text (Figma "Premium pass v1.2": 6)
    constexpr float CAPSULE_PAD = 10.f, CAPSULE_PAD_TIGHT = 7.f;
    constexpr float DIVIDER_MARGIN = 7.f, DIVIDER_MARGIN_TIGHT = 4.f;
    constexpr float CAPSULE_TRAILING_GAP = 6.f;         // between the capsule and plugin items
    constexpr float ICON_SIZE = 15.f;
    constexpr float ICON_GAP = 4.f, ICON_GAP_TIGHT = 3.f;
    constexpr float ICON_STROKE = 1.25f;                // in the 15 x 15 icon box
    constexpr float UNIT_GAP = 1.f;                     // between a number and its unit
    constexpr float NET_UNIT_GAP = 2.f;
    constexpr float SPLIT_GAP = 3.f;                    // between an arrow and the right-aligned speed
    // Rings speed ring: the number column is right-aligned, so it mostly starts with some air of its own: 1 px less gap
    constexpr float NET_RING_GAP = 4.f, NET_RING_GAP_TIGHT = 2.f;
    constexpr float NET_RING_ARC_GAP = 1.f;             // between the outer (upload) and the inner (download) arc
    //Direction marks inside the speed ring (logical px): two thin rounded arrows side by side (upload ↑ left, download ↓ right),
    //Fluent-style open strokes rather than filled triangles
    constexpr float NET_ARROW_HALF_LENGTH = 4.f;        // stem from -4 to +4
    constexpr float NET_ARROW_HEAD = 2.2f;              // half width and depth of the chevron head
    constexpr float NET_ARROW_SPACING = 2.6f;           // each arrow's stem from the ring centre
    constexpr float NET_ARROW_STROKE = 1.4f;
    constexpr float NET_MARK_EXTENT = 7.3f;             // farthest stroked point from the ring centre (head corner + half stroke)
    constexpr float NET_MARK_CLEARANCE = 1.5f;          // at least, between the marks and the inner edge of the inner arc
    constexpr float RING_ICON_RATIO = 0.6f;             // icon inside a ring (mainboard thermometer): 15-px icon box / inner diameter
    constexpr float RING_TEXT_FIT = 0.66f;            // the number inside a ring: at most this share of the inner diameter wide
    //Speed arcs are a straight percentage of the connection's full speed: see CheckitNetSpeedPercent
    constexpr double NET_RING_DEFAULT_FULL = 125.0 * 1000.0 * 1000.0;  // bytes/s (1 Gbit/s)

    // Font sizes relative to the taskbar font
    constexpr float SMALL_TEXT_RATIO = 0.8125f;         // labels: 9 pt -> about 7.3 pt
    constexpr float UNIT_TEXT_RATIO = 0.74f;            // units (refined v1.2: 8.5 beside an 11.5 value)
    constexpr float SECONDARY_TEXT_RATIO = 0.87f;        // temperatures: 9 pt -> about 8.1 pt, a little larger than units/labels
    constexpr float RING_TEXT_RATIO = 0.83f;            // the number inside a Rings ring (9.5 beside an 11.5 value)
    constexpr float LINE_GAP_RATIO = 0.375f;            // gap between the two lines, relative to the primary size
    constexpr float MAX_EM_RATIO = 0.42f;               // two lines must fit in the window height

    // Alpha values
    // Tiles carry a translucent dark/light surface card under their accent tint so text keeps WCAG contrast
    // even when a transparent taskbar sits over a bright or dark wallpaper.
    constexpr COLORREF TILE_BASE_DARK = RGB(0x16, 0x17, 0x1E);
    constexpr COLORREF TILE_BASE_LIGHT = RGB(0xFD, 0xFD, 0xFF);
    constexpr BYTE TILE_BASE_ALPHA_DARK = 226;          // 89 %
    constexpr BYTE TILE_BASE_ALPHA_LIGHT = 232;         // 91 %
    constexpr BYTE TILE_FILL_ALPHA_DARK = 26;           // 10 %
    constexpr BYTE TILE_FILL_ALPHA_LIGHT = 22;          // 8.6 %
    constexpr BYTE TILE_BORDER_ALPHA_DARK = 84;         // 33 %
    constexpr BYTE TILE_BORDER_ALPHA_LIGHT = 76;        // 30 %
    constexpr BYTE RING_TRACK_ALPHA = 64;               // 25 %
    constexpr BYTE CAPSULE_FILL_ALPHA_DARK = 15;        // white 6 %
    constexpr BYTE CAPSULE_FILL_ALPHA_LIGHT = 13;       // black 5 %
    constexpr BYTE CAPSULE_LINE_ALPHA_DARK = 36, CAPSULE_LINE_ALPHA_LIGHT = 36;     // 14 %
    //The tile sparkline lies under the speed text: a soft area only. An outline (even a faint one) cut through the
    //digits and made them harder to read, so it has none here.
    constexpr BYTE TILE_SPARK_FILL_DARK = 26, TILE_SPARK_FILL_LIGHT = 24;
    constexpr BYTE TILE_SPARK_STROKE_DARK = 0, TILE_SPARK_STROKE_LIGHT = 0;
    constexpr float TILE_SPARK_TOP = 0.42f;             // the tile sparkline fills the tile from here (share of its height) down

    constexpr size_t TEXT_CACHE_LIMIT = 400;
    constexpr size_t ARC_CACHE_LIMIT = 512;

    // Cell styles (Bars, Sparkline, Minimal, Gauge, Meter, Columns), logical px at 96 DPI
    constexpr float LARGE_TEXT_RATIO = 13.f / 12.f;     // Minimal: 13 px values beside a 12 px taskbar font
    constexpr float GAUGE_TEXT_RATIO = 0.73f;           // Gauge: the value centred in the arc (8.4 beside an 11.5 value)
    constexpr float GAUGE_UNIT_RATIO = 0.69f;           // Gauge: its unit, relative to the gauge value
    // Bars: two rows per device, as narrow as Classic: the small label and the value on the first row; the level bar on
    // the second, with the temperature right-aligned beside it (no temperature: the bar spans the cell)
    constexpr float BARS_MIN_WIDTH = 44.f;              // the cell (and its bar) at least this wide
    constexpr float BARS_GAP = 8.f, BARS_GAP_TIGHT = 6.f;
    constexpr float BARS_BAR_HEIGHT = 3.f;
    constexpr float BARS_BAR_GAP = 7.f;                 // no second row: text baseline to the top of the bar
    constexpr float BARS_SPLIT_GAP = 4.f;               // at least, between the label and the value
    constexpr float BARS_TEMP_GAP = 4.f;                // between the bar and the temperature
    constexpr float BARS_MIN_BAR = 20.f;                // the bar beside a temperature is at least this long
    // Sparkline: small label over the value, beside a 24 x 20 box with the last 60 seconds
    constexpr float SPARK_BOX_WIDTH = 23.f, SPARK_BOX_WIDTH_TIGHT = 20.f, SPARK_BOX_HEIGHT = 18.f, SPARK_BOX_RADIUS = 3.f;
    constexpr float SPARK_TEXT_GAP = 6.f, SPARK_TEXT_GAP_TIGHT = 3.f;
    constexpr float SPARK_GAP = 8.f, SPARK_GAP_TIGHT = 5.f;
    constexpr float SPARK_STROKE = 1.4f;
    constexpr float MORE_CHIP_PAD = 4.f;                // the "+N" chip of left-out groups: text padding (DIP)...
    constexpr BYTE MORE_CHIP_ALPHA = 40;                // ...and its 16 % fill
    constexpr float TEMP_LEVEL_LOW = 30.f, TEMP_LEVEL_HIGH = 90.f;    // a temperature bar / meter: empty at 30 °C, full at 90 °C
    constexpr BYTE SPARK_AREA_ALPHA = 56;               // 22 % (fallback when the gradient brush cannot be made)
    constexpr BYTE SPARK_AREA_TOP_ALPHA = 110;          // the area's fade starts at 43 % under the line...
    constexpr BYTE SPARK_BASELINE_ALPHA = 90;           // ...and ends at a 35 % hairline
    constexpr float SPARK_MIN_SCALE = 10.f;             // the graph's top: max(10, peak x 1.3)
    constexpr float SPARK_HEADROOM = 1.3f;
    // Minimal: two lines per device like Classic (the value over the temperature), a small colour dot before them; the
    // network: the coloured ▲ / ▼ over each other
    constexpr float MINIMAL_DOT = 6.f;
    constexpr float MINIMAL_DOT_GAP = 4.f, MINIMAL_DOT_GAP_TIGHT = 3.f;
    constexpr float MINIMAL_GAP = 12.f, MINIMAL_GAP_TIGHT = 7.f;
    // Gauge: a 40 px half circle, the value inside its bottom, the label under it
    constexpr float GAUGE_WIDTH = 33.f, GAUGE_WIDTH_TIGHT = 30.f, GAUGE_STROKE = 2.6f;
    constexpr float GAUGE_OVERSWEEP = 0.42f;            // radians below the horizontal at each end (sweep = pi + 2 x this)
    constexpr float GAUGE_LABEL_GAP = 1.f;              // the gauge's base line to the label's cap height
    constexpr float GAUGE_LABEL_GAP_MIN = 0.f;          // a low window: the gap shrinks to this first, then the gauge
    constexpr float GAUGE_TEXT_FIT = 0.84f;             // the value: at most this share of the inner diameter wide
    constexpr float GAUGE_GAP = 12.f, GAUGE_GAP_TIGHT = 6.f;
    // Meter: label and value over a 10-segment level meter
    constexpr int METER_SEGMENTS = 8;                   // refined: 8 segments spanning the label + value row
    constexpr float METER_SEGMENT_WIDTH = 4.5f, METER_SEGMENT_HEIGHT = 8.f, METER_SEGMENT_RADIUS = 1.f;
    constexpr float METER_SEGMENT_GAP = 1.5f, METER_SEGMENT_GAP_TIGHT = 1.f;
    constexpr float METER_ROW_GAP = 4.f;                // text baseline to the top of the segments
    constexpr float METER_LABEL_GAP = 5.f;
    constexpr float METER_GAP = 14.f, METER_GAP_TIGHT = 7.f;
    // Columns: a 5 x 28 vertical track filled from the bottom, beside label / value / temperature
    constexpr float COLUMN_TRACK_WIDTH = 4.f, COLUMN_TRACK_HEIGHT = 26.f;
    constexpr float COLUMN_TEXT_GAP = 5.f, COLUMN_TEXT_GAP_TIGHT = 4.f;
    constexpr float COLUMN_LINE_GAP_1 = 4.f;            // label + temperature baseline to the value's cap height
    constexpr float COLUMN_TEMP_GAP = 3.5f;              // between the label and the temperature beside it
    constexpr float COLUMN_LINE_GAP_2 = 3.f;            // value baseline to the temperature's cap height
    constexpr float COLUMN_GAP = 9.f, COLUMN_GAP_TIGHT = 6.f;
    bool IsUsageItem(DisplayItem item)
    {
        return item == TDI_CPU || item == TDI_MEMORY || item == TDI_GPU_USAGE || item == TDI_HDD_USAGE;
    }

    bool IsTemperatureItem(DisplayItem item)
    {
        return item == TDI_CPU_TEMP || item == TDI_GPU_TEMP || item == TDI_HDD_TEMP || item == TDI_MAIN_BOARD_TEMP;
    }

    // Order of the items inside their group: the usage first (primary), then temperature, then frequency
    int GetItemRank(DisplayItem item)
    {
        switch (item)
        {
        case TDI_CPU: case TDI_GPU_USAGE: case TDI_MEMORY: case TDI_HDD_USAGE: case TDI_UP:
        case TDI_MAIN_BOARD_TEMP: case TDI_TODAY_TRAFFIC:
            return 0;
        case TDI_CPU_TEMP: case TDI_GPU_TEMP: case TDI_HDD_TEMP: case TDI_DOWN:
            return 1;
        default:    // TDI_CPU_FREQ, TDI_TOTAL_SPEED
            return 2;
        }
    }

    int GetUsageValue(DisplayItem item)
    {
        switch (item)
        {
        case TDI_CPU: return theApp.m_cpu_usage;
        case TDI_MEMORY: return theApp.m_memory_usage;
        case TDI_GPU_USAGE: return theApp.m_gpu_usage;
        case TDI_HDD_USAGE: return theApp.m_hdd_usage;
        default: return -1;
        }
    }

    float GetTemperatureValue(DisplayItem item)
    {
        switch (item)
        {
        case TDI_CPU_TEMP: return theApp.m_cpu_temperature;
        case TDI_GPU_TEMP: return theApp.m_gpu_temperature;
        case TDI_HDD_TEMP: return theApp.m_hdd_temperature;
        case TDI_MAIN_BOARD_TEMP: return theApp.m_main_board_temperature;
        default: return -1.f;
        }
    }


    // "6.20 MB/s" -> "6.20" + "MB/s"; "9%" -> "9" + "%"; "--" -> "--" + ""
    void SplitValue(const CString& text, std::wstring& number, std::wstring& unit)
    {
        const std::wstring str{ text.GetString() };
        size_t i = 0;
        while (i < str.size() && ((str[i] >= L'0' && str[i] <= L'9') || str[i] == L'.' || str[i] == L',' || str[i] == L'-'))
            i++;
        number = str.substr(0, i);
        size_t unit_start = i;
        while (unit_start < str.size() && str[unit_start] == L' ')
            unit_start++;
        unit = str.substr(unit_start);
    }

    // The speed unit as the app writes it for the settings (CCommon::DataSizeToString, then "/s"), prefix letter first:
    // "KB/s" (bytes), "Kb/s" (bits); short mode (no "B"): "K/s", "Kb/s"
    std::wstring SpeedUnitPattern()
    {
        const PublicSettingData& cfg = theApp.m_taskbar_data;
        std::wstring unit(1, L'K');
        if (!cfg.speed_short_mode)
            unit.push_back(cfg.unit_byte ? L'B' : L'b');
        else if (!cfg.unit_byte)
            unit.push_back(L'b');
        unit += L"/s";
        return unit;
    }

    // Speed ring text: at most 3 digits, 1 decimal below 10, and the full unit as the app writes it; when the number rolls
    // over, the prefix moves on and the rest of the unit stays: "5.09 MB/s" -> "5.1" + "MB/s"; "139.0 KB/s" -> "139" + "KB/s";
    // "999.7 KB/s" -> "1.0" + "MB/s"; "26.40 Mb/s" -> "26" + "Mb/s"; "5.1M/s" (short mode) -> "5.1" + "M/s";
    // "1234.5" (fixed KB/s unit, hidden) -> "1.2" + "MB/s". A hidden unit stays hidden unless the value rolls over.
    void CompactSpeed(const CString& text, std::wstring& number, std::wstring& unit)
    {
        std::wstring raw_unit;
        SplitValue(text, number, raw_unit);
        const PublicSettingData& cfg = theApp.m_taskbar_data;
        static const wchar_t PREFIXES[] = L"KMGT";
        const wchar_t* prefix = (raw_unit.empty() ? nullptr : std::wcschr(PREFIXES, raw_unit[0]));
        const bool unit_shown = (prefix != nullptr);
        if (prefix == nullptr)      //hidden unit: the fixed unit of the settings
            prefix = PREFIXES + (cfg.speed_unit == SpeedUnit::MBPS ? 1 : 0);
        std::wstring digits{ number };
        std::replace(digits.begin(), digits.end(), L',', L'.');
        wchar_t* end{};
        double value = std::wcstod(digits.c_str(), &end);
        if (digits.empty() || end == digits.c_str() || value < 0.0)
        {
            unit = raw_unit;        //not a number: as it is
            return;
        }
        const double base = (cfg.unit_byte ? 1024.0 : 1000.0);     //the multiples CCommon::DataSizeToString uses
        bool rolled = false;
        while (value >= 999.5 && prefix[1] != L'\0')
        {
            value /= base;
            prefix++;
            rolled = true;
        }
        wchar_t buff[32];
        //Refined v1.2: three significant digits ("2.69", "37.7", "377")
        swprintf_s(buff, (value < 9.995 ? L"%.2f" : (value < 99.95 ? L"%.1f" : L"%.0f")), value);
        number = buff;
        unit.clear();
        if (unit_shown)
            unit = raw_unit;
        else if (rolled)
            unit = SpeedUnitPattern();
        if (!unit.empty())
            unit[0] = *prefix;
    }

    // Automatic speed unit: the number straight from the byte count (the app's text may carry fewer decimals, e.g. the
    // short mode's "2.7"), three significant digits, the prefix rolling over at 999.5. The unit keeps the app's spelling
    // ("MB/s", "M/s", "Mb/s"); only its prefix letter follows the value. A hidden or fixed unit is left alone.
    void SpeedFromBytes(unsigned long long bytes, std::wstring& number, std::wstring& unit)
    {
        const PublicSettingData& cfg = theApp.m_taskbar_data;
        if (cfg.speed_unit != SpeedUnit::AUTO || unit.empty() || std::wcschr(L"KMGT", unit[0]) == nullptr)
            return;
        static const wchar_t PREFIXES[] = L"KMGT";
        const double base = (cfg.unit_byte ? 1024.0 : 1000.0);
        double value = static_cast<double>(bytes) * (cfg.unit_byte ? 1.0 : 8.0) / base;
        int prefix = 0;
        while (value >= 999.5 && prefix < 3)
        {
            value /= base;
            prefix++;
        }
        wchar_t buff[32];
        swprintf_s(buff, (value < 9.995 ? L"%.2f" : (value < 99.95 ? L"%.1f" : L"%.0f")), value);
        number = buff;
        unit[0] = PREFIXES[prefix];
    }

    unsigned long long SpeedBytes(DisplayItem item)
    {
        switch (item)
        {
        case TDI_UP: return theApp.m_out_speed;
        case TDI_DOWN: return theApp.m_in_speed;
        default: return theApp.m_in_speed + theApp.m_out_speed;
        }
    }

    IDWriteTypography* GetTabularTypography()
    {
        // Device independent, created once
        static ComPtr<IDWriteTypography> s_p_typography = []()
        {
            ComPtr<IDWriteTypography> p_typography{};
            IDWriteFactory* factory = CDWriteSupport::GetFactory();
            if (factory != nullptr && SUCCEEDED(factory->CreateTypography(&p_typography)))
                p_typography->AddFontFeature({ DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1 });
            return p_typography;
        }();
        return s_p_typography.Get();
    }

    // Cap height of a font family relative to its em size
    float GetCapHeightRatio(const wchar_t* family_name)
    {
        IDWriteFactory* factory = CDWriteSupport::GetFactory();
        ComPtr<IDWriteFontCollection> p_collection{};
        if (factory == nullptr || FAILED(factory->GetSystemFontCollection(&p_collection, FALSE)))
            return 0.7f;
        UINT32 index{};
        BOOL exists{};
        if (FAILED(p_collection->FindFamilyName(family_name, &index, &exists)) || !exists)
            return 0.7f;
        ComPtr<IDWriteFontFamily> p_family{};
        ComPtr<IDWriteFont> p_font{};
        if (FAILED(p_collection->GetFontFamily(index, &p_family))
            || FAILED(p_family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &p_font)))
            return 0.7f;
        DWRITE_FONT_METRICS metrics{};
        p_font->GetMetrics(&metrics);
        if (metrics.designUnitsPerEm == 0 || metrics.capHeight == 0)
            return 0.7f;
        return static_cast<float>(metrics.capHeight) / static_cast<float>(metrics.designUnitsPerEm);
    }

    // DirectWrite family of a GDI face name: "Segoe UI Semibold" is a GDI name only, DirectWrite knows it as "Segoe UI"
    CString ResolveFamilyName(const CString& face_name)
    {
        IDWriteFactory* factory = CDWriteSupport::GetFactory();
        ComPtr<IDWriteFontCollection> p_collection{};
        if (factory == nullptr || FAILED(factory->GetSystemFontCollection(&p_collection, FALSE)))
            return face_name;
        UINT32 index{};
        BOOL exists{};
        if (SUCCEEDED(p_collection->FindFamilyName(face_name.GetString(), &index, &exists)) && exists)
            return face_name;
        ComPtr<IDWriteGdiInterop> p_interop{};
        if (FAILED(factory->GetGdiInterop(&p_interop)))
            return face_name;
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(lf.lfFaceName, face_name.GetString(), _TRUNCATE);
        ComPtr<IDWriteFont> p_font{};
        ComPtr<IDWriteFontFamily> p_family{};
        ComPtr<IDWriteLocalizedStrings> p_names{};
        if (FAILED(p_interop->CreateFontFromLOGFONT(&lf, &p_font)) || FAILED(p_font->GetFontFamily(&p_family))
            || FAILED(p_family->GetFamilyNames(&p_names)))
            return face_name;
        UINT32 name_index{};
        BOOL name_exists{};
        if (FAILED(p_names->FindLocaleName(L"en-us", &name_index, &name_exists)) || !name_exists)
            name_index = 0;
        UINT32 length{};
        if (FAILED(p_names->GetStringLength(name_index, &length)))
            return face_name;
        std::wstring name(static_cast<size_t>(length) + 1, L'\0');
        if (FAILED(p_names->GetString(name_index, &name[0], length + 1)))
            return face_name;
        name.resize(length);
        return CString(name.c_str());
    }

    /////////////////////////////////////////////////////////////////////////
    // Path helpers for the vector icons (15 x 15 box)

    void AddRoundRect(ID2D1GeometrySink* sink, float l, float t, float r, float b, float radius, bool filled)
    {
        const D2D1_SIZE_F size{ radius, radius };
        sink->BeginFigure(D2D1::Point2F(l + radius, t), filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine(D2D1::Point2F(r - radius, t));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(r, t + radius), size, 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddLine(D2D1::Point2F(r, b - radius));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(r - radius, b), size, 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddLine(D2D1::Point2F(l + radius, b));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(l, b - radius), size, 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddLine(D2D1::Point2F(l, t + radius));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(l + radius, t), size, 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }

    void AddCircle(ID2D1GeometrySink* sink, float cx, float cy, float radius, bool filled)
    {
        const D2D1_SIZE_F size{ radius, radius };
        sink->BeginFigure(D2D1::Point2F(cx, cy - radius), filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx, cy + radius), size, 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx, cy - radius), size, 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }

    void AddPolyline(ID2D1GeometrySink* sink, std::initializer_list<D2D1_POINT_2F> points)
    {
        auto iter = points.begin();
        sink->BeginFigure(*iter, D2D1_FIGURE_BEGIN_HOLLOW);
        for (++iter; iter != points.end(); ++iter)
            sink->AddLine(*iter);
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
    }

    template <class Builder>
    ComPtr<ID2D1PathGeometry> BuildPath(ID2D1Factory* factory, Builder builder)
    {
        ComPtr<ID2D1PathGeometry> p_geometry{};
        ComPtr<ID2D1GeometrySink> p_sink{};
        if (FAILED(factory->CreatePathGeometry(&p_geometry)) || FAILED(p_geometry->Open(&p_sink)))
            return {};
        builder(p_sink.Get());
        if (FAILED(p_sink->Close()))
            return {};
        return p_geometry;
    }
}

/////////////////////////////////////////////////////////////////////////////
// Layout

const wchar_t* CTaskBarModernLayout::GetStyleName(int style)
{
    switch (style)
    {
    case TASKBAR_STYLE_TILES: return L"Tiles";
    case TASKBAR_STYLE_RINGS: return L"Rings";
    case TASKBAR_STYLE_CAPSULE: return L"Capsule";
    case TASKBAR_STYLE_BARS: return L"Bars";
    case TASKBAR_STYLE_SPARKLINE: return L"Sparkline";
    case TASKBAR_STYLE_MINIMAL: return L"Minimal";
    case TASKBAR_STYLE_GAUGE: return L"Gauge";
    case TASKBAR_STYLE_METER: return L"Meter";
    case TASKBAR_STYLE_COLUMNS: return L"Columns";
    default: return L"Classic";
    }
}

float CTaskBarModernLayout::GetRingsRingDiameter() const
{
    //29 px, or less when the window is lower (1 px clear above and below)
    const float s = static_cast<float>(m_settings.dpi) / 96.f;
    return (std::max)(1.f, (std::min)(RINGS_RING_DIAMETER * s, static_cast<float>(m_settings.window_height) - 2.f * s));
}

int CTaskBarModernLayout::GetGroupGap() const
{
    return static_cast<int>(std::lround(m_sp.group_gap));
}

void CTaskBarModernLayout::ResolveSpacing()
{
    const float s = static_cast<float>(m_settings.dpi) / 96.f;
    //Level 0: normal spacing; 1: halfway to tight (a small overflow costs only a little air); 2 and up: tight
    const int level = m_settings.tighten_level;
    auto pick = [level](float normal, float tight) { return level <= 0 ? normal : (level == 1 ? (normal + tight) / 2.f : tight); };
    Spacing& sp = m_sp;
    sp = Spacing{};
    sp.scale = s;
    sp.tile_pad_left = pick(TILE_PAD_LEFT, TILE_PAD_LEFT_TIGHT) * s;
    sp.tile_pad_right = pick(TILE_PAD_RIGHT, TILE_PAD_RIGHT_TIGHT) * s;
    sp.tile_radius = TILE_RADIUS * s;
    sp.tile_inset = TILE_INSET * s;
    sp.ring_stroke = RING_STROKE * s;
    sp.ring_gap = pick(RING_GAP, RING_GAP_TIGHT) * s;
    sp.net_ring_gap = pick(NET_RING_GAP, NET_RING_GAP_TIGHT) * s;
    //The window keeps the classic height (lower in the horizontal arrangement): rings and icons must fit in it
    const float height = static_cast<float>(m_settings.window_height);
    sp.icon_size = (std::max)(1.f, (std::min)(ICON_SIZE * s, height - 2.f * sp.tile_inset - 4.f * s));
    sp.icon_gap = pick(ICON_GAP, ICON_GAP_TIGHT) * s;
    sp.capsule_pad = pick(CAPSULE_PAD, CAPSULE_PAD_TIGHT) * s;
    sp.divider_margin = pick(DIVIDER_MARGIN, DIVIDER_MARGIN_TIGHT) * s;
    sp.divider_width = (std::max)(1.f, std::floor(s));
    sp.border_width = (std::max)(1.f, std::floor(s));
    sp.split_gap = SPLIT_GAP * s;
    sp.line_gap = std::round(m_role_em[ROLE_VALUE] * LINE_GAP_RATIO);
    switch (m_settings.style)
    {
    case TASKBAR_STYLE_TILES:
        sp.ring_diameter = (std::max)(1.f, (std::min)(TILE_RING_DIAMETER * s, height - 2.f * sp.tile_inset - 2.f * s));
        if (level >= MAX_TIGHTEN_LEVEL)
            sp.ring_diameter = (std::max)(1.f, sp.ring_diameter - 2.f * s);
        sp.ring_gap = pick(TILE_RING_GAP, TILE_RING_GAP_TIGHT) * s;
        sp.group_gap = pick(TILE_GAP, TILE_GAP_TIGHT) * s;
        break;
    case TASKBAR_STYLE_RINGS:
        sp.ring_diameter = GetRingsRingDiameter();
        if (level >= MAX_TIGHTEN_LEVEL)
            sp.ring_diameter = (std::max)(1.f, sp.ring_diameter - 3.f * s);     // the last level: smaller rings
        sp.group_gap = pick(RINGS_GAP, RINGS_GAP_TIGHT) * s;
        sp.ring_gap = pick(RINGS_RING_GAP, RINGS_RING_GAP_TIGHT) * s;
        sp.net_ring_gap = pick(RINGS_RING_GAP, RINGS_RING_GAP_TIGHT) * s;
        break;
    case TASKBAR_STYLE_BARS: sp.group_gap = pick(BARS_GAP, BARS_GAP_TIGHT) * s; break;
    case TASKBAR_STYLE_SPARKLINE: sp.group_gap = pick(SPARK_GAP, SPARK_GAP_TIGHT) * s; break;
    case TASKBAR_STYLE_MINIMAL: sp.group_gap = pick(MINIMAL_GAP, MINIMAL_GAP_TIGHT) * s; break;
    case TASKBAR_STYLE_GAUGE: sp.group_gap = pick(GAUGE_GAP, GAUGE_GAP_TIGHT) * s; break;
    case TASKBAR_STYLE_METER: sp.group_gap = pick(METER_GAP, METER_GAP_TIGHT) * s; break;
    case TASKBAR_STYLE_COLUMNS: sp.group_gap = pick(COLUMN_GAP, COLUMN_GAP_TIGHT) * s; break;
    default:
        sp.ring_diameter = 0.f;
        sp.group_gap = CAPSULE_TRAILING_GAP * s;
        break;
    }
}

void CTaskBarModernLayout::BuildGroups(const std::vector<CommonDisplayItem>& items)
{
    m_groups.clear();
    std::vector<GroupKind> order;
    std::map<GroupKind, std::vector<DisplayItem>> items_of_kind;
    for (const auto& item : items)
    {
        if (item.IsPlugin())
            continue;
        GroupKind kind{};
        switch (item.ItemType())
        {
        case TDI_CPU: case TDI_CPU_TEMP: case TDI_CPU_FREQ: kind = GroupKind::CPU; break;
        case TDI_GPU_USAGE: case TDI_GPU_TEMP: case TDI_GPU_VRAM: kind = GroupKind::GPU; break;
        case TDI_MEMORY: kind = GroupKind::RAM; break;
        case TDI_UP: case TDI_DOWN: case TDI_TOTAL_SPEED: kind = GroupKind::NET; break;
        case TDI_HDD_USAGE: case TDI_HDD_TEMP: kind = GroupKind::DISK; break;
        case TDI_MAIN_BOARD_TEMP: kind = GroupKind::BOARD; break;
        case TDI_TODAY_TRAFFIC: kind = GroupKind::TODAY; break;
        default: continue;
        }
        auto& list = items_of_kind[kind];
        if (list.empty())
            order.push_back(kind);      // groups are ordered by their first item in the item order
        if (std::find(list.begin(), list.end(), item.ItemType()) == list.end())
            list.push_back(item.ItemType());
    }
    for (GroupKind kind : order)
    {
        auto& list = items_of_kind[kind];
        std::stable_sort(list.begin(), list.end(), [](DisplayItem a, DisplayItem b) { return GetItemRank(a) < GetItemRank(b); });
        // A network group holds two lines; a third speed (total) gets a group of its own
        const size_t chunk = (kind == GroupKind::NET ? 2 : list.size());
        for (size_t first = 0; first < list.size(); first += chunk)
        {
            Group group;
            group.kind = kind;
            group.items.assign(list.begin() + first, list.begin() + (std::min)(list.size(), first + chunk));
            InitBuiltinGroup(group);
            m_groups.push_back(std::move(group));
        }
    }
}

void CTaskBarModernLayout::InitBuiltinGroup(Group& group) const
{
    const GroupKind kind = group.kind;
    //A group whose usage item is hidden uses its first shown item as the primary (e.g. the temperature)
    group.ring = IsUsageItem(group.items.front());
    //Rings: the mainboard gets a ring as well (a temperature gauge), so it is drawn like the other devices
    if (!group.ring && kind == GroupKind::BOARD && (m_settings.style == TASKBAR_STYLE_RINGS || m_settings.style == TASKBAR_STYLE_TILES))
        group.ring = group.temp_ring = true;
    //Rings: the network gets a speed ring (upload and download arcs), nothing inside it
    if (kind == GroupKind::NET && m_settings.style == TASKBAR_STYLE_RINGS)
        group.ring = group.net_ring = true;
    //RAM: the module temperature (DIMM SPD sensor) only when one reports a value (never in the lite build).
    //Decided once per layout (every second), so the layout and the drawing agree on the line count.
    group.memory_temperature = (kind == GroupKind::RAM && theApp.m_memory_temperature > 0);
    switch (kind)
    {
    case GroupKind::CPU: group.icon = ICON_CHIP; break;
    case GroupKind::GPU: group.icon = ICON_CARD; break;
    case GroupKind::RAM: group.icon = ICON_STICK; break;
    case GroupKind::DISK: group.icon = ICON_DRIVE; break;
    case GroupKind::BOARD: group.icon = ICON_THERMOMETER; break;
    default: group.icon = ICON_NONE; break;
    }
}

namespace
{
    bool GroupKindOfItem(DisplayItem item, int& kind)
    {
        switch (item)
        {
        case TDI_CPU: case TDI_CPU_TEMP: case TDI_CPU_FREQ: kind = static_cast<int>(RingKind::CPU); return true;
        case TDI_GPU_USAGE: case TDI_GPU_TEMP: case TDI_GPU_VRAM: kind = static_cast<int>(RingKind::GPU); return true;
        case TDI_MEMORY: kind = static_cast<int>(RingKind::RAM); return true;
        case TDI_UP: case TDI_DOWN: case TDI_TOTAL_SPEED: kind = static_cast<int>(RingKind::NET); return true;
        case TDI_HDD_USAGE: case TDI_HDD_TEMP: kind = static_cast<int>(RingKind::DISK); return true;
        case TDI_MAIN_BOARD_TEMP: kind = static_cast<int>(RingKind::BOARD); return true;
        case TDI_TODAY_TRAFFIC: kind = static_cast<int>(RingKind::TODAY); return true;
        default: return false;
        }
    }

    bool IsLoadLike(RingSensorKind type)
    {
        return type == RingSensorKind::Load || type == RingSensorKind::Control || type == RingSensorKind::Level || type == RingSensorKind::Humidity;
    }
}

void CTaskBarModernLayout::BuildConfiguredGroups(const std::vector<CommonDisplayItem>& items)
{
    //The ring settings decide the order and which groups are shown; a built-in group still shows the displayed items of its device
    m_groups.clear();
    std::vector<DisplayItem> items_of_kind[static_cast<int>(RingKind::COUNT)];
    std::vector<int> kind_order;        //built-in kinds by their first displayed item (for kinds the settings do not list)
    for (const auto& item : items)
    {
        int kind{};
        if (item.IsPlugin() || !GroupKindOfItem(item.ItemType(), kind))
            continue;
        auto& list = items_of_kind[kind];
        if (list.empty())
            kind_order.push_back(kind);
        if (std::find(list.begin(), list.end(), item.ItemType()) == list.end())
            list.push_back(item.ItemType());
    }
    static const GroupKind GROUP_KIND[]{ GroupKind::CPU, GroupKind::GPU, GroupKind::RAM, GroupKind::BOARD, GroupKind::NET, GroupKind::DISK,
        GroupKind::TODAY, GroupKind::FAN, GroupKind::SENSOR };
    bool listed[static_cast<int>(RingKind::COUNT)]{};
    auto add_builtin = [&](int kind, int config)
    {
        auto list = items_of_kind[kind];
        if (list.empty())
            return;
        std::stable_sort(list.begin(), list.end(), [](DisplayItem a, DisplayItem b) { return GetItemRank(a) < GetItemRank(b); });
        const GroupKind group_kind = GROUP_KIND[kind];
        const size_t chunk = (group_kind == GroupKind::NET ? 2 : list.size());
        const RingGroupConfig* cfg = (config >= 0 ? &m_rings.groups[static_cast<size_t>(config)] : nullptr);
        for (size_t first = 0; first < list.size(); first += chunk)
        {
            Group group;
            group.kind = group_kind;
            group.config = config;
            group.items.assign(list.begin() + first, list.begin() + (std::min)(list.size(), first + chunk));
            InitBuiltinGroup(group);
            if (cfg != nullptr && group_kind != GroupKind::NET && group_kind != GroupKind::TODAY)
            {
#ifndef WITHOUT_TEMPERATURE
                //A sensor as the primary value: a value ring (Tiles, Rings)
                if (!cfg->sources.empty())
                {
                    group.primary_sensor = true;
                    group.ring = (m_settings.style != TASKBAR_STYLE_CAPSULE) || group.ring;
                    group.temp_ring = false;
                }
#endif
                //Second line hidden
                if (cfg->source2 == L"none" && !group.temp_ring)
                {
                    group.items.resize(1);
                    group.memory_temperature = false;
                }
            }
            m_groups.push_back(std::move(group));
        }
    };
    auto laptop_bit_for = [](RingKind rk) -> unsigned int
    {
        switch (rk)
        {
        case RingKind::CPU: return TaskBarSettingData::LAPTOP_ITEM_CPU;
        case RingKind::GPU: return TaskBarSettingData::LAPTOP_ITEM_GPU;
        case RingKind::RAM: return TaskBarSettingData::LAPTOP_ITEM_RAM;
        case RingKind::BOARD: return TaskBarSettingData::LAPTOP_ITEM_BOARD;
        case RingKind::NET: return TaskBarSettingData::LAPTOP_ITEM_NET;
        default: return 0;
        }
    };
    for (size_t c = 0; c < m_rings.groups.size(); c++)
    {
        const RingGroupConfig& cfg = m_rings.groups[c];
        const int kind = static_cast<int>(cfg.kind);
        if (kind < 0 || kind >= static_cast<int>(RingKind::COUNT))
            continue;
        listed[kind] = true;
        if (m_settings.laptop_mode)
        {
            const unsigned int bit = laptop_bit_for(cfg.kind);
            if (bit == 0 || (m_settings.laptop_items & bit) == 0)
                continue;
            add_builtin(kind, static_cast<int>(c));
            continue;
        }
        if (!cfg.enabled)
            continue;
        if (cfg.kind != RingKind::FAN && cfg.kind != RingKind::SENSOR)
        {
            add_builtin(kind, static_cast<int>(c));
            continue;
        }
#ifdef WITHOUT_TEMPERATURE
        continue;       //FAN / SENSOR groups need LibreHardwareMonitor
#else
        if (cfg.kind == RingKind::SENSOR && cfg.sources.empty())
            continue;
        Group group;
        group.kind = GROUP_KIND[kind];
        group.custom = true;
        group.config = static_cast<int>(c);
        RingGroupValue value;
        GetLiveValue(group, value);
        group.sensor_type = value.type;
        if (cfg.kind == RingKind::FAN)
        {
            group.ring = (cfg.fan_mode != RingFanMode::NONE) && m_settings.style != TASKBAR_STYLE_CAPSULE;
            group.ring_icon = group.icon = ICON_FAN;
        }
        else
        {
            group.ring = (m_settings.style != TASKBAR_STYLE_CAPSULE);
            switch (value.type)
            {
            case RingSensorKind::Temperature: group.ring_icon = group.icon = ICON_THERMOMETER; break;
            case RingSensorKind::Fan: group.ring_icon = group.icon = ICON_FAN; break;
            case RingSensorKind::Power: case RingSensorKind::Voltage: case RingSensorKind::Current: case RingSensorKind::Energy:
                group.ring_icon = group.icon = ICON_BOLT; break;
            case RingSensorKind::Clock: case RingSensorKind::Frequency: group.ring_icon = group.icon = ICON_CHIP; break;
            case RingSensorKind::Data: case RingSensorKind::SmallData: group.ring_icon = group.icon = ICON_STICK; break;
            case RingSensorKind::Throughput: group.ring_icon = group.icon = ICON_DRIVE; break;
            default:
                group.ring_icon = ICON_NONE;
                group.icon = ICON_CHIP;
                group.ring_number = IsLoadLike(value.type);
                break;
            }
        }
        m_groups.push_back(std::move(group));
#endif
    }
    //Displayed built-in devices the settings do not list (an older list): after the listed groups, with their defaults
    for (int kind : kind_order)
    {
        if (!listed[kind])
            add_builtin(kind, -1);
    }
}

const RingGroupConfig* CTaskBarModernLayout::GetConfig(const Group& group) const
{
    if (group.config < 0 || group.config >= static_cast<int>(m_rings.groups.size()))
        return nullptr;
    return &m_rings.groups[static_cast<size_t>(group.config)];
}

bool CTaskBarModernLayout::GetLiveValue(const Group& group, RingGroupValue& value) const
{
    if (group.config < 0)
        return false;
    return CRingEngine::Instance().GetGroupValue(group.config, value);
}

int CTaskBarModernLayout::Layout(const Settings& settings, const std::vector<CommonDisplayItem>& items, int x, std::map<CommonDisplayItem, CRect>& item_rects)
{
    m_settings = settings;
    if (!EnsureTextFormats())
    {
        m_groups.clear();
        return -1;
    }
    TrimTextCache();
    ResolveSpacing();
    //Ring settings (CheckitRings.h): without them the groups follow the item order exactly as before the ring model
    CRingEngine& engine = CRingEngine::Instance();
    const unsigned long long rings_version = engine.GetVersion();
    if (rings_version != m_rings_version)
    {
        m_rings_version = rings_version;
        m_rings = engine.IsConfigured() ? engine.GetSettings() : RingSettings{};
    }
    if (m_rings.configured)
        BuildConfiguredGroups(items);
    else
        BuildGroups(items);
    m_added_width = 0.f;
    //Groups left out for want of room beside the taskbar buttons (CTaskBarDlg::ApplyModernLayout): not laid out, not drawn,
    //their items own no region
    m_built_net.clear();
    for (const Group& group : m_groups)
        m_built_net.push_back(group.kind == GroupKind::NET ? 1 : 0);
    m_dropped_groups = 0;
    if (m_settings.drop_groups != 0)
    {
        std::vector<Group> kept;
        for (size_t i = 0; i < m_groups.size(); i++)
        {
            if (i < 64 && ((m_settings.drop_groups >> i) & 1ULL) != 0)
            {
                for (DisplayItem item : m_groups[i].items)
                    item_rects[item] = CRect();
                m_dropped_groups++;
            }
            else
            {
                kept.push_back(std::move(m_groups[i]));
            }
        }
        m_groups.swap(kept);
    }

    const int style = m_settings.style;
    const bool tiles = (style == TASKBAR_STYLE_TILES);
    const bool rings = (style == TASKBAR_STYLE_RINGS);
    const bool capsule = (style == TASKBAR_STYLE_CAPSULE);
    const bool cell_style = IsCellStyle(style);
    const float height = static_cast<float>(m_settings.window_height);

    //Rings: the device columns (ring, then the label over the temperature) are all as wide as the widest of them,
    //so their rings are evenly spaced. The speed ring keeps its own width.
    float device_text_width = 0.f;
    if (rings)
    {
        for (const Group& group : m_groups)
        {
            if (!IsDeviceColumn(group))
                continue;
            Line lines[2];
            const int line_count = BuildLines(group, true, lines, nullptr);
            for (int l = 0; l < line_count; l++)
                device_text_width = (std::max)(device_text_width, MeasureLine(lines[l]));
        }
    }

    float cur = static_cast<float>(x);
    if (capsule && !m_groups.empty())
    {
        m_capsule_left = cur;
        cur += m_sp.capsule_pad;
    }
    for (size_t i = 0; i < m_groups.size(); i++)
    {
        Group& group = m_groups[i];
        const float group_start = cur;
        if (i > 0)
            cur += (capsule ? m_sp.divider_margin * 2.f + m_sp.divider_width : m_sp.group_gap);
        group.left = cur;

        //Cell styles: a device cell (label, value and its level graphic); the network and today's traffic stay text below
        if (cell_style && IsCellGroup(group))
        {
            group.cell = true;
            cur = LayoutCell(group, cur);
            group.right = cur;
            if (group.custom)
            {
                m_added_width += cur - group_start + (i == 0 && m_groups.size() > 1 ? m_sp.group_gap : 0.f);
                continue;
            }
            const int window_height = m_settings.window_height;
            const CRect group_rect{ static_cast<int>(std::floor(group.left)), 0, static_cast<int>(std::ceil(group.right)), window_height };
            for (size_t k = 0; k < group.items.size(); k++)
            {
                CRect rect{ group_rect };
                if (group.kind == GroupKind::NET && k < 2 && group.line_w[k] > 0.f)     //Minimal: each speed owns its part of the line
                    rect.SetRect(static_cast<int>(std::floor(group.line_x[k])), 0, static_cast<int>(std::ceil(group.line_x[k] + group.line_w[k])), window_height);
                item_rects[group.items[k]] = rect;
            }
            continue;
        }

        //Worst-case content: the column is as wide as the widest value it can show
        Line lines[2];
        group.line_count = BuildLines(group, true, lines, nullptr);
        float text_width = 0.f;
        for (int l = 0; l < group.line_count; l++)
            text_width = (std::max)(text_width, MeasureLine(lines[l]));
        if (rings && IsDeviceColumn(group))
            text_width = device_text_width;
        //FAN / SENSOR in Rings: at least as wide as the device columns (evenly spaced rings), never widening them
        if (rings && group.custom && group.ring)
            text_width = (std::max)(text_width, device_text_width);

        float content_x = cur;
        if (tiles)
            content_x += m_sp.tile_pad_left;
        const bool has_ring = group.ring && (tiles || rings);
        if (has_ring)
        {
            group.ring_cx = content_x + m_sp.ring_diameter / 2.f;
            group.ring_cy = height / 2.f;
            const float gap = (group.net_ring ? m_sp.net_ring_gap : m_sp.ring_gap);
            content_x += m_sp.ring_diameter + (group.line_count > 0 ? gap : 0.f);     //a ring without text (mainboard at the last tighten level)
        }
        const bool has_icon = (capsule && group.icon != ICON_NONE);
        if (has_icon)
        {
            group.icon_x = std::round(content_x);
            group.icon_y = std::round((height - m_sp.icon_size) / 2.f);
            content_x += m_sp.icon_size + m_sp.icon_gap;
        }
        group.text_x = content_x;
        group.text_w = std::ceil(text_width);
        cur = content_x + group.text_w;
        if (tiles)
            cur += m_sp.tile_pad_right;
        group.right = cur;

        //Baselines: the lines are centred vertically on their cap heights
        if (group.line_count == 2)
        {
            const float cap1 = GetLineCap(lines[0]);
            const float cap2 = GetLineCap(lines[1]);
            const float top = (height - (cap1 + m_sp.line_gap + cap2)) / 2.f;
            group.baseline[0] = std::round(top + cap1);
            group.baseline[1] = std::round(top + cap1 + m_sp.line_gap + cap2);
        }
        else if (group.line_count == 1)
        {
            group.baseline[0] = std::round((height + GetLineCap(lines[0])) / 2.f);
        }

        //FAN / SENSOR: no display items (no item regions); their width (with the gap before them) grows the allowance
        if (group.custom)
        {
            m_added_width += cur - group_start + (i == 0 && m_groups.size() > 1 ? (capsule ? m_sp.divider_margin * 2.f + m_sp.divider_width : m_sp.group_gap) : 0.f);
            continue;
        }

        //Region of each item inside its group (hit test, tooltips, UI Automation)
        const int window_height = m_settings.window_height;
        std::map<DisplayItem, CRect> regions;
        auto add_region = [&](DisplayItem item, const CRect& rect)
        {
            auto iter = regions.find(item);
            if (iter == regions.end())
                regions.emplace(item, rect);
            else
                iter->second.UnionRect(iter->second, rect);
        };
        for (int l = 0; l < group.line_count; l++)
        {
            const int band_top = (group.line_count == 2 && l == 1) ? window_height / 2 : 0;
            const int band_bottom = (group.line_count == 2 && l == 0) ? window_height / 2 : window_height;
            const Line& line = lines[l];
            float run_x = group.text_x;
            for (size_t r = 0; r < line.runs.size(); r++)
            {
                const Run& run = line.runs[r];
                if (r == line.right_from)
                    run_x += m_sp.split_gap;
                run_x += run.gap_before;
                const float run_width = MeasureRun(run);
                if (run.item >= 0)
                {
                    CRect rect{ static_cast<int>(std::floor(run_x)), band_top, static_cast<int>(std::ceil(run_x + run_width)), band_bottom };
                    if (line.right_from != SIZE_MAX || group.net_ring)      //speeds: the whole line
                    {
                        rect.left = static_cast<int>(std::floor(group.text_x));
                        rect.right = static_cast<int>(std::ceil(group.text_x + group.text_w));
                    }
                    if (group.net_ring)     //speed ring: each line also owns its half of the ring
                        rect.left = static_cast<int>(std::floor(group.left));
                    add_region(static_cast<DisplayItem>(run.item), rect);
                }
                run_x += run_width;
            }
        }
        const DisplayItem primary = group.items.front();
        if (has_ring && !group.net_ring)       //the speed ring shows both speeds: its halves belong to the lines (above)
        {
            const float radius = m_sp.ring_diameter / 2.f;
            add_region(primary, CRect(static_cast<int>(std::floor(group.ring_cx - radius)), static_cast<int>(std::floor(group.ring_cy - radius)),
                static_cast<int>(std::ceil(group.ring_cx + radius)), static_cast<int>(std::ceil(group.ring_cy + radius))));
        }
        if (has_icon)
        {
            add_region(primary, CRect(static_cast<int>(group.icon_x), static_cast<int>(group.icon_y),
                static_cast<int>(std::ceil(group.icon_x + m_sp.icon_size)), static_cast<int>(std::ceil(group.icon_y + m_sp.icon_size))));
        }
        const CRect group_rect{ static_cast<int>(std::floor(group.left)), 0, static_cast<int>(std::ceil(group.right)), window_height };
        for (DisplayItem item : group.items)
        {
            auto iter = regions.find(item);
            item_rects[item] = (iter != regions.end() ? iter->second : group_rect);
        }
    }
    if (capsule && !m_groups.empty())
    {
        cur += m_sp.capsule_pad;
        m_capsule_right = cur;
    }
    m_more_x = m_more_w = 0.f;
    m_more_text.clear();
    if (m_dropped_groups > 0 && !m_groups.empty())
    {
        m_more_text = L"+" + std::to_wstring(m_dropped_groups);
        const float pad = MORE_CHIP_PAD * m_sp.scale;
        m_more_x = std::round(cur + m_sp.group_gap / 2.f);
        m_more_w = std::ceil(MeasureText(ROLE_LABEL_SMALL, m_more_text) + 2.f * pad);
        cur = m_more_x + m_more_w;
    }
    return static_cast<int>(std::ceil(cur));
}

bool CTaskBarModernLayout::HitTestDevice(CPoint point, DetailDevice& device, CRect& group_rect, CPoint& anchor, int* group_index) const
{
    if (group_index != nullptr)
        *group_index = -1;
    const int window_height = m_settings.window_height;
    if (point.y < 0 || point.y >= window_height)
        return false;
    for (size_t i = 0; i < m_groups.size(); i++)
    {
        const Group& group = m_groups[i];
        //A group owns half of the gap on each side, so a click between two groups still opens the nearer one
        const float half_gap_left = (i > 0 ? (group.left - m_groups[i - 1].right) / 2.f : 0.f);
        const float half_gap_right = (i + 1 < m_groups.size() ? (m_groups[i + 1].left - group.right) / 2.f : 0.f);
        const float left = group.left - half_gap_left;
        const float right = group.right + half_gap_right;
        const float x = static_cast<float>(point.x);
        if (x < left || x >= right)
            continue;
        switch (group.kind)
        {
        case GroupKind::CPU: device = DetailDevice::CPU; break;
        case GroupKind::GPU: device = DetailDevice::GPU; break;
        case GroupKind::RAM: device = DetailDevice::RAM; break;
        case GroupKind::BOARD: device = DetailDevice::BOARD; break;
        case GroupKind::NET: case GroupKind::TODAY: device = DetailDevice::NET; break;
        case GroupKind::FAN: device = DetailDevice::FAN; break;
        case GroupKind::SENSOR: device = DetailDevice::SENSOR; break;
        case GroupKind::DISK: device = DetailDevice::DISK; break;
        default: return false;
        }
        if (group_index != nullptr)
            *group_index = group.config;
        group_rect.SetRect(static_cast<int>(std::floor(group.left)), 0, static_cast<int>(std::ceil(group.right)), window_height);
        const bool has_ring = (group.ring && (m_settings.style == TASKBAR_STYLE_TILES || m_settings.style == TASKBAR_STYLE_RINGS)) || group.cell_anchor;
        anchor.x = static_cast<int>(std::lround(has_ring ? group.ring_cx : (group.left + group.right) / 2.f));
        anchor.y = window_height / 2;
        return true;
    }
    return false;
}

bool CTaskBarModernLayout::FindDevice(DetailDevice device, int group_index, CPoint& anchor) const
{
    const int window_height = m_settings.window_height;
    for (const Group& group : m_groups)
    {
        DetailDevice group_device{};
        switch (group.kind)
        {
        case GroupKind::CPU: group_device = DetailDevice::CPU; break;
        case GroupKind::GPU: group_device = DetailDevice::GPU; break;
        case GroupKind::RAM: group_device = DetailDevice::RAM; break;
        case GroupKind::BOARD: group_device = DetailDevice::BOARD; break;
        case GroupKind::NET: case GroupKind::TODAY: group_device = DetailDevice::NET; break;
        case GroupKind::FAN: group_device = DetailDevice::FAN; break;
        case GroupKind::SENSOR: group_device = DetailDevice::SENSOR; break;
        case GroupKind::DISK: group_device = DetailDevice::DISK; break;
        default: continue;
        }
        if (group_device != device)
            continue;
        if ((device == DetailDevice::FAN || device == DetailDevice::SENSOR) && group_index >= 0 && group.config != group_index)
            continue;
        const bool has_ring = (group.ring && (m_settings.style == TASKBAR_STYLE_TILES || m_settings.style == TASKBAR_STYLE_RINGS)) || group.cell_anchor;
        anchor.x = static_cast<int>(std::lround(has_ring ? group.ring_cx : (group.left + group.right) / 2.f));
        anchor.y = window_height / 2;
        return true;
    }
    return false;
}

void CTaskBarModernLayout::GetCustomGroups(std::vector<CustomGroupInfo>& groups) const
{
    groups.clear();
    const int window_height = m_settings.window_height;
    for (const Group& group : m_groups)
    {
        if (!group.custom)
            continue;
        CustomGroupInfo info;
        info.config = group.config;
        info.rect.SetRect(static_cast<int>(std::floor(group.left)), 0, static_cast<int>(std::ceil(group.right)), window_height);
        info.label = GetGroupLabel(group);
        groups.push_back(std::move(info));
    }
}

/////////////////////////////////////////////////////////////////////////////
// Content

std::wstring CTaskBarModernLayout::SampleNumber(const std::wstring& number, TextRole role) const
{
    //Worst case: every digit is the widest one (with tabular figures they are all equally wide)
    std::wstring sample{ number };
    for (auto& ch : sample)
    {
        if (ch >= L'0' && ch <= L'9')
            ch = m_widest_digit[role];
    }
    return sample;
}

std::wstring CTaskBarModernLayout::WidestUnit(const std::wstring& unit, TextRole role) const
{
    //The unit prefix changes with the value: measure the widest of K, M, G and T
    size_t pos = unit.find_first_of(L"KMGT");
    if (pos == std::wstring::npos)
        return unit;
    std::wstring widest{ unit };
    float widest_width = MeasureText(role, unit);
    for (wchar_t prefix : { L'K', L'M', L'G', L'T' })
    {
        std::wstring candidate{ unit };
        candidate[pos] = prefix;
        const float width = MeasureText(role, candidate);
        if (width > widest_width)
        {
            widest_width = width;
            widest = candidate;
        }
    }
    return widest;
}

std::wstring CTaskBarModernLayout::GetGroupLabel(const Group& group) const
{
    //The user's label of the group (ring settings), else the default of its kind
    const RingGroupConfig* cfg = GetConfig(group);
    if (cfg != nullptr && !cfg->label.empty())
        return cfg->label;
    if (group.custom)
        return group.kind == GroupKind::FAN ? L"FAN" : CRingEngine::SensorLabel(group.sensor_type);
    switch (group.kind)
    {
    case GroupKind::CPU: return L"CPU";
    case GroupKind::GPU: return L"GPU";
    case GroupKind::RAM: return L"RAM";
    case GroupKind::DISK: return L"DISK";
    case GroupKind::BOARD: return L"MB";
    case GroupKind::NET: return L"NET";
    default:
    {
        //Today's traffic: the user's taskbar label, without the trailing colon
        std::wstring label{ theApp.m_taskbar_data.disp_str.GetConst(TDI_TODAY_TRAFFIC) };
        while (!label.empty() && (label.back() == L' ' || label.back() == L':' || label.back() == L'：'))
            label.pop_back();
        return label;
    }
    }
}

std::wstring CTaskBarModernLayout::GetTemperatureText(float temperature, bool sample) const
{
    std::wstring text;
    if (sample)
        text = SampleNumber(L"100", ROLE_SECONDARY);
    else if (temperature <= 0)
        text = L"--";
    else
        text = std::to_wstring(std::lround(CRingEngine::ToDisplayTemperature(temperature)));     //[general] temperature_unit; colours stay in °C. Rounded like the flyouts ("%.0f"), not truncated
    text += L'°';
    return text;
}

void CTaskBarModernLayout::AddPrimaryRuns(const Group& group, bool sample, Line& line) const
{
    const DisplayItem item = group.items.front();
    if (IsTemperatureItem(item) || item == TDI_CPU_FREQ || item == TDI_GPU_VRAM)
    {
        //Compact: "51°", "4.8G", video memory "2.1G"
        Line secondary;
        Group single{ group };
        single.items.assign(1, item);
        single.memory_temperature = false;
        AddSecondaryRuns(single, 0, sample, secondary);
        std::wstring text = secondary.runs.empty() ? std::wstring{} : secondary.runs.front().text;
        if (sample)
            text = SampleNumber(text, ROLE_VALUE);
        //A primary temperature takes the temperature scale colour
        COLORREF color = GetValueColor();
        if (IsTemperatureItem(item) && GetTemperatureValue(item) > 0.f && IsReactive(group))
            color = GetItemTemperatureColor(item, GetTemperatureValue(item));
        line.runs.push_back({ text, ROLE_VALUE, color, item });
        return;
    }
    //Usage, today's traffic: number and a smaller grey unit (respecting "hide percent" and the other value settings)
    CommonDisplayItem display_item{ item };
    std::wstring number, unit;
    SplitValue(sample ? display_item.GetItemValueSampleText(false) : display_item.GetItemValueText(false), number, unit);
    if (sample)
    {
        //Today's traffic goes up to "1023.99 MB" (KBytesToString), one digit more than its "999.99MB" sample
        if (item == TDI_TODAY_TRAFFIC)
            number = L"0000.00";
        number = SampleNumber(number, ROLE_VALUE);
        unit = WidestUnit(unit, ROLE_UNIT);
    }
    line.runs.push_back({ number, ROLE_VALUE, GetValueColor(), item });
    if (!unit.empty())
        line.runs.push_back({ unit, ROLE_UNIT, GetUnitColor(), item, UNIT_GAP * m_sp.scale });
}

void CTaskBarModernLayout::AddSecondaryRuns(const Group& group, size_t first, bool sample, Line& line) const
{
    for (size_t i = first; i < group.items.size(); i++)
    {
        const DisplayItem item = group.items[i];
        std::wstring text;
        if (IsTemperatureItem(item))
        {
            text = GetTemperatureText(GetTemperatureValue(item), sample);
        }
        else if (item == TDI_CPU_FREQ)
        {
            if (sample)
            {
                text = SampleNumber(L"0.0", ROLE_SECONDARY);
            }
            else if (theApp.m_cpu_freq < 0)
            {
                text = L"--";
            }
            else
            {
                wchar_t buff[32];
                swprintf_s(buff, L"%.1f", theApp.m_cpu_freq);
                text = buff;
            }
            text += L'G';
        }
        else if (item == TDI_GPU_VRAM)
        {
            //Video memory in use, GB: "2.1G" (as compact as the CPU clock)
            if (sample)
                text = SampleNumber(L"00.0", ROLE_SECONDARY);
            else if (theApp.m_gpu_vram_usage < 0)
                text = L"--";
            else
            {
                wchar_t buff[32];
                swprintf_s(buff, L"%.1f", static_cast<double>(theApp.m_gpu_vram_used) / (1024.0 * 1024.0 * 1024.0));
                text = buff;
            }
            text += L'G';
        }
        else
        {
            CommonDisplayItem display_item{ item };
            text = (sample ? display_item.GetItemValueSampleText(false) : display_item.GetItemValueText(false)).GetString();
            if (sample)
                text = SampleNumber(text, ROLE_SECONDARY);
        }
        if (!line.runs.empty())
            line.runs.push_back({ L" · ", ROLE_SECONDARY, GetUnitColor() });
        line.runs.push_back({ text, ROLE_SECONDARY, GetSecondaryColor(group, item), item });
    }
    //RAM: the module temperature (not a display item of its own: it belongs to the memory item's region)
    if (group.memory_temperature)
    {
        if (!line.runs.empty())
            line.runs.push_back({ L" · ", ROLE_SECONDARY, GetUnitColor() });
        const float temperature = theApp.m_memory_temperature;
        line.runs.push_back({ GetTemperatureText(temperature, sample), ROLE_SECONDARY, IsReactive(group) ? GetTemperatureColor(temperature) : GetUnitColor(), TDI_MEMORY });
    }
}

void CTaskBarModernLayout::AddNetRuns(DisplayItem item, bool sample, Line& line) const
{
    //A triangle ("▲" upload, "▼" download; the total: both directions, "⇅", like the ring's mark) and the speed in the
    //classic upload/download colour, right-aligned, with a smaller grey unit
    const wchar_t* arrow = (item == TDI_UP ? L"▲" : (item == TDI_DOWN ? L"▼" : L"⇅"));
    const COLORREF net_color = GetNetColor(item);
    //"⇅" is a thin arrow glyph: at the value size it matches the weight of the solid triangles
    line.runs.push_back({ arrow, (item == TDI_UP || item == TDI_DOWN) ? ROLE_UNIT : ROLE_VALUE, net_color, item });
    CommonDisplayItem display_item{ item };
    std::wstring number, unit;
    if (sample)
    {
        //Three significant digits: "9.99" is the widest number; the unit as wide as its widest prefix
        std::wstring sample_number;
        SplitValue(display_item.GetItemValueSampleText(false), sample_number, unit);
        number = SampleNumber(L"9.99", ROLE_VALUE);
        unit = unit.empty() ? std::wstring{} : WidestUnit(unit, ROLE_UNIT);
    }
    else
    {
        CompactSpeed(display_item.GetItemValueText(false), number, unit);
        SpeedFromBytes(SpeedBytes(item), number, unit);
    }
    line.right_from = line.runs.size();
    line.runs.push_back({ number, ROLE_VALUE, net_color, item });
    if (!unit.empty())
        line.runs.push_back({ unit, ROLE_UNIT, net_color, item, NET_UNIT_GAP * m_sp.scale });
}

void CTaskBarModernLayout::AddNetRingRuns(DisplayItem item, bool sample, Line& line) const
{
    //The speed in the value colour, right-aligned in a column as wide as "999" (so the unit never moves), a space,
    //then the full unit ("MB/s", "Kb/s", "M/s") in the upload/download colour, left-aligned in a column as wide as the
    //widest unit of the settings. The direction marks are drawn inside the ring (DrawNetRing).
    const COLORREF net_color = GetNetColor(item);
    const std::wstring widest_number = SampleNumber(L"9.99", ROLE_VALUE);      //three significant digits: "9.99" is the widest
    std::wstring number, unit;
    if (sample)
    {
        //The widest unit a speed can roll to (a hidden unit can still show one after rolling over)
        number = widest_number;
        std::wstring candidate = SpeedUnitPattern();
        float widest = -1.f;
        for (wchar_t prefix : { L'K', L'M', L'G', L'T' })
        {
            candidate[0] = prefix;
            const float width = MeasureText(ROLE_UNIT, candidate);
            if (width > widest)
            {
                widest = width;
                unit = candidate;
            }
        }
    }
    else
    {
        CompactSpeed(CommonDisplayItem{ item }.GetItemValueText(false), number, unit);
        SpeedFromBytes(SpeedBytes(item), number, unit);
    }
    //The number in its ring colour (upload gold, download orange-red), like the unit
    Run number_run{ number, ROLE_VALUE, net_color, item };
    number_run.box = MeasureText(ROLE_VALUE, widest_number);
    line.runs.push_back(number_run);
    if (!unit.empty())
        line.runs.push_back({ unit, ROLE_UNIT, net_color, item, MeasureText(ROLE_VALUE, L" ") });
}

COLORREF CTaskBarModernLayout::GetNetColor(DisplayItem item) const
{
    return GetItemColor(item == TDI_UP ? TDI_UP : TDI_DOWN);
}

void CTaskBarModernLayout::AddSensorValueRuns(const std::wstring& number, const std::wstring& unit, RingSensorKind type, TextRole number_role,
    COLORREF number_color, COLORREF unit_color, int item, Line& line) const
{
    //"45°", "62%" in one run (like the temperatures); "1040" + "RPM", "120" + "W": a smaller grey unit
    (void)type;
    if (unit == L"°" || unit == L"%" || unit.empty())
    {
        line.runs.push_back({ number + unit, number_role, number_color, item });
        return;
    }
    line.runs.push_back({ number, number_role, number_color, item });
    line.runs.push_back({ unit, ROLE_UNIT, unit_color, item, UNIT_GAP * m_sp.scale });
}

void CTaskBarModernLayout::CustomSample(const Group& group, std::wstring& number, std::wstring& unit) const
{
    //The widest value the group can show: a worst case of its type, or more when it has been higher
    RingGroupValue value;
    GetLiveValue(group, value);
    const RingGroupConfig* cfg = GetConfig(group);
    const int decimals = (cfg != nullptr ? cfg->decimals : -1);
    const RingSensorKind type = value.type;
    float worst = 0.f;
    switch (type)
    {
    case RingSensorKind::Temperature: case RingSensorKind::Load: case RingSensorKind::Control: case RingSensorKind::Level:
    case RingSensorKind::Humidity:
        worst = 100.f; break;
    case RingSensorKind::Fan: worst = 9999.f; break;
    case RingSensorKind::Clock: worst = 9999.f; break;
    case RingSensorKind::Power: worst = 999.f; break;
    case RingSensorKind::Voltage: worst = 9.999f; break;
    case RingSensorKind::Current: worst = 99.99f; break;
    case RingSensorKind::Throughput: worst = 999.f * 1024.f; break;
    default: worst = 999.f; break;
    }
    worst = (std::max)(worst, (std::max)(value.max_seen, value.valid ? value.value : 0.f));
    if (type == RingSensorKind::Temperature && worst > 100.f)
        worst = 100.f;      //°F: 212 at most, still 3 digits
    CRingEngine::FormatValue(type, worst, decimals, number, unit);
    if (m_settings.style == TASKBAR_STYLE_RINGS && type == RingSensorKind::Fan && unit == L"RPM")
        unit = L"rpm";
    number = SampleNumber(number, ROLE_VALUE);
    if (type == RingSensorKind::Throughput)
        unit = WidestUnit(unit, ROLE_UNIT);
}

int CTaskBarModernLayout::BuildCustomLines(const Group& group, bool sample, Line lines[2], std::wstring* ring_text) const
{
    //FAN / SENSOR groups (ring model): Rings = the ring (fan glyph, sensor icon, or the load number inside), the label over
    //the value; Tiles and Capsule = the value over the label
    if (GetConfig(group) == nullptr)
        return 0;
    RingGroupValue value;
    GetLiveValue(group, value);
    std::wstring number, unit;
    if (sample)
    {
        CustomSample(group, number, unit);
    }
    else
    {
        number = value.valid ? value.number : std::wstring(L"--");
        unit = value.valid ? value.unit : std::wstring();
    }
    const COLORREF value_color = sample ? GetValueColor() : GetCustomValueColor(group, value);
    const COLORREF label_color = GetLabelColor(group);
    const std::wstring label = GetGroupLabel(group);
    if (ring_text != nullptr)
        ring_text->clear();
    if (m_settings.style == TASKBAR_STYLE_RINGS)
    {
        int count = 0;
        lines[count++].runs.push_back({ label, ROLE_VALUE, label_color });
        if (group.ring && group.ring_number)
        {
            //Load-like sensor: its number inside the ring (no % sign), the label alone beside it
            if (ring_text != nullptr)
                *ring_text = sample ? SampleNumber(L"100", ROLE_RING) : number;
            return count;
        }
        //The value under the label, in the secondary size like the temperatures; fan RPM uses a compact "rpm" unit
        if (sample)
            number = SampleNumber(number, ROLE_SECONDARY);
        if (value.type == RingSensorKind::Fan && unit == L"RPM")
            unit = L"rpm";
        AddSensorValueRuns(number, unit, value.type, ROLE_SECONDARY, value_color, GetUnitColor(), -1, lines[count++]);
        return count;
    }
    AddSensorValueRuns(number, unit, value.type, ROLE_VALUE, value_color, GetUnitColor(), -1, lines[0]);
    lines[1].runs.push_back({ label, ROLE_LABEL_SMALL, label_color });
    return 2;
}

int CTaskBarModernLayout::BuildLines(const Group& group, bool sample, Line lines[2], std::wstring* ring_text) const
{
    if (group.custom)
        return BuildCustomLines(group, sample, lines, ring_text);
    if (group.items.empty())
        return 0;
    if (group.kind == GroupKind::NET)
    {
        int count = 0;
        for (DisplayItem item : group.items)
        {
            if (count >= 2)
                break;
            if (group.net_ring)
                AddNetRingRuns(item, sample, lines[count]);
            else
                AddNetRuns(item, sample, lines[count]);
            count++;
        }
        return count;
    }

    const DisplayItem primary = group.items.front();
    //Ring settings of a built-in group: a sensor as the primary value and / or on the second line (CheckitRings.h)
    const RingGroupConfig* cfg = GetConfig(group);
    const bool sensor2 = (cfg != nullptr && !cfg->source2.empty() && cfg->source2 != L"none" && group.kind != GroupKind::TODAY);
    RingGroupValue live;
    if (sensor2 || group.primary_sensor)
        GetLiveValue(group, live);
    auto add_secondary = [&](size_t first, Line& line)
    {
        if (!sensor2)
        {
            AddSecondaryRuns(group, first, sample, line);
            return;
        }
        std::wstring text = (live.valid2 ? live.text2 : std::wstring(L"--"));
        if (sample)
            text = SampleNumber(live.valid2 ? live.text2 : std::wstring(L"000"), ROLE_SECONDARY);
        COLORREF color = GetUnitColor();
        if (live.valid2 && live.type2 == RingSensorKind::Temperature && IsReactive(group))
            color = GetTemperatureColor(live.value2);
        line.runs.push_back({ text, ROLE_SECONDARY, color, primary });
    };
    if (m_settings.style == TASKBAR_STYLE_RINGS && group.kind != GroupKind::TODAY)
    {
        const bool show_label = (group.kind != GroupKind::BOARD || ShowsBoardLabel());
        if (group.ring)
        {
            //The usage number inside the ring (no % sign); a temperature ring shows a thermometer instead (Draw)
            if (ring_text != nullptr)
            {
                ring_text->clear();
                if (sample)
                {
                    *ring_text = SampleNumber(L"100", ROLE_RING);
                }
                else if (group.primary_sensor)
                {
                    if (IsLoadLike(live.type) || !live.valid)
                        *ring_text = (live.valid ? live.number : std::wstring(L"--"));
                }
                else if (!group.temp_ring)
                {
                    const int usage = GetUsageValue(primary);
                    *ring_text = (usage < 0 ? std::wstring(L"--") : std::to_wstring((std::min)(usage, 999)));
                }
            }
            //The label over the secondary values (temperature), or alone and vertically centred.
            //A temperature ring: the label over its own temperature ("MB" over "45°"), like the other devices.
            int count = 0;
            if (show_label)
                lines[count++].runs.push_back({ GetGroupLabel(group), ROLE_VALUE, GetLabelColor(group), primary });
            if (group.temp_ring)
                add_secondary(0, lines[count++]);
            else if (HasSecondary(group) || sensor2)
                add_secondary(1, lines[count++]);
            return count;
        }
        //No ring (e.g. a disk temperature without the usage): the label over the values
        int count = 0;
        if (show_label)
            lines[count++].runs.push_back({ GetGroupLabel(group), ROLE_VALUE, GetLabelColor(group) });
        add_secondary(0, lines[count++]);
        return count;
    }

    //Tiles, Capsule: the primary value over the secondary values, or over the label
    if (group.primary_sensor)
    {
        std::wstring number, unit;
        if (sample)
        {
            Group probe{ group };
            probe.custom = true;
            CustomSample(probe, number, unit);
        }
        else
        {
            number = (live.valid ? live.number : std::wstring(L"--"));
            unit = live.unit;
        }
        AddSensorValueRuns(number, unit, live.type, ROLE_VALUE, sample ? GetValueColor() : GetCustomValueColor(group, live), GetUnitColor(), primary, lines[0]);
    }
    else
    {
        AddPrimaryRuns(group, sample, lines[0]);
    }
    if (group.items.size() > 1 || sensor2)
    {
        add_secondary(1, lines[1]);
        return 2;
    }
    if (group.kind == GroupKind::BOARD && !ShowsBoardLabel())
        return 1;
    std::wstring label = GetGroupLabel(group);
    if (label.empty())
        return 1;
    //RAM with a module temperature: Tiles shows the temperature alone (the blue ring says RAM, and the tile stays narrow);
    //Capsule keeps "RAM · 38°"
    if (!(group.memory_temperature && m_settings.style == TASKBAR_STYLE_TILES))
        lines[1].runs.push_back({ label, ROLE_LABEL_SMALL, GetLabelColor(group) });
    if (group.memory_temperature)
        AddSecondaryRuns(group, 1, sample, lines[1]);
    return 2;
}

/////////////////////////////////////////////////////////////////////////////
// Colours ("Vivid" palette, light or dark variant)

COLORREF CTaskBarModernLayout::GetItemColor(DisplayItem item) const
{
    return CTaskbarDefaultStyle::GetVividMetricColor(item, m_settings.light);
}

COLORREF CTaskBarModernLayout::GetAccentColor(GroupKind kind) const
{
    switch (kind)
    {
    case GroupKind::CPU: return GetItemColor(TDI_CPU);
    case GroupKind::GPU: return GetItemColor(TDI_GPU_USAGE);
    case GroupKind::RAM: return GetItemColor(TDI_MEMORY);
    case GroupKind::DISK: return GetItemColor(TDI_HDD_USAGE);
    case GroupKind::BOARD: return GetHeatRingColor(theApp.m_main_board_temperature);     //no brand colour: its temperature
    case GroupKind::TODAY: return GetItemColor(TDI_TODAY_TRAFFIC);
    default: return GetItemColor(TDI_DOWN);
    }
}

COLORREF CTaskBarModernLayout::GetDeviceColor(const Group& group) const
{
    const RingGroupConfig* cfg = GetConfig(group);
    if (cfg != nullptr && cfg->custom_color)
        return ReadableColor(cfg->color, m_settings.light, GRAPHIC_CONTRAST);   //a user colour may vanish on this taskbar
    switch (group.kind)
    {
    case GroupKind::FAN: return CRingEngine::DefaultColor(RingKind::FAN, m_settings.light);
    case GroupKind::SENSOR: return CRingEngine::DefaultColor(RingKind::SENSOR, m_settings.light);
    case GroupKind::BOARD: return GetBoardColor();
    default: return GetAccentColor(group.kind);
    }
}

bool CTaskBarModernLayout::IsReactive(const Group& group) const
{
    const RingGroupConfig* cfg = GetConfig(group);
    return cfg == nullptr || cfg->reactive;
}

COLORREF CTaskBarModernLayout::GetAccentColor(const Group& group) const
{
    //Without ring settings: exactly the colours of before. The mainboard follows its temperature while reactive.
    const RingGroupConfig* cfg = GetConfig(group);
    if (cfg == nullptr)
        return GetAccentColor(group.kind);
    if (group.kind == GroupKind::BOARD && cfg->reactive && !group.primary_sensor)
        return (cfg->custom_color && theApp.m_main_board_temperature < 65.f) ? ReadableColor(cfg->color, m_settings.light, GRAPHIC_CONTRAST)
            : GetHeatRingColor(theApp.m_main_board_temperature);
    return GetDeviceColor(group);
}

COLORREF CTaskBarModernLayout::GetCustomValueColor(const Group& group, const RingGroupValue& value) const
{
    //Reactive: a temperature takes the heat scale, a load the usage scale; else the plain value colour
    if (!value.valid || !IsReactive(group))
        return GetValueColor();
    if (value.type == RingSensorKind::Temperature)
        return GetTemperatureColor(value.value);
    if (IsLoadLike(value.type))
        return group.kind == GroupKind::RAM ? GetRamUsageColor(static_cast<int>(value.value)) : GetUsageColor(static_cast<int>(value.value));
    return GetValueColor();
}

COLORREF CTaskBarModernLayout::GetSecondaryColor(const Group& group, DisplayItem item) const
{
    if (!IsReactive(group))
        return GetUnitColor();
    return GetSecondaryColor(item);
}

COLORREF CTaskBarModernLayout::GetSecondaryColor(DisplayItem item) const
{
    //Temperatures by heat band; other secondary values (frequency) in the neutral grey
    if (IsTemperatureItem(item))
        return GetItemTemperatureColor(item, GetTemperatureValue(item));
    return GetUnitColor();
}

COLORREF CTaskBarModernLayout::GetLabelColor(const Group& group) const
{
    //Group labels carry a soft tint of the device colour: CPU red, GPU green, RAM blue, MB violet.
    //Dark taskbar: the colour lifted towards white (pastel); light taskbar: the darker, text-safe colour itself
    COLORREF accent{};
    const RingGroupConfig* cfg = GetConfig(group);
    if ((cfg != nullptr && cfg->custom_color) || group.custom)
        return ReadableColor(LabelTint(GetDeviceColor(group), m_settings.light), m_settings.light, TEXT_CONTRAST);
    switch (group.kind)
    {
    case GroupKind::CPU: case GroupKind::GPU: case GroupKind::RAM: case GroupKind::DISK:
        accent = GetAccentColor(group.kind);
        break;
    case GroupKind::BOARD:
        accent = GetBoardColor();
        break;
    default:
        return m_settings.light ? RGB(0x2A, 0x2A, 0x33) : RGB(0xE8, 0xEA, 0xF0);
    }
    return LabelTint(accent, m_settings.light);
}

COLORREF CTaskBarModernLayout::LabelTint(COLORREF accent, bool light)
{
    if (light)
        return accent;
    auto lift = [](BYTE c) { return static_cast<BYTE>(std::lround(c + (255 - c) * 0.42f)); };
    return RGB(lift(GetRValue(accent)), lift(GetGValue(accent)), lift(GetBValue(accent)));
}

namespace
{
    // WCAG relative luminance of an sRGB colour
    double RelativeLuminance(COLORREF color)
    {
        auto channel = [](BYTE c)
        {
            const double v = c / 255.0;
            return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(GetRValue(color)) + 0.7152 * channel(GetGValue(color)) + 0.0722 * channel(GetBValue(color));
    }

    double ContrastRatio(double l1, double l2)
    {
        return ((std::max)(l1, l2) + 0.05) / ((std::min)(l1, l2) + 0.05);
    }

    COLORREF BlendOver(COLORREF fg, BYTE alpha, COLORREF bg)
    {
        auto ch = [alpha](BYTE f, BYTE b) -> BYTE
        {
            return static_cast<BYTE>((static_cast<int>(f) * alpha + static_cast<int>(b) * (255 - alpha) + 127) / 255);
        };
        return RGB(ch(GetRValue(fg), GetRValue(bg)), ch(GetGValue(fg), GetGValue(bg)), ch(GetBValue(fg), GetBValue(bg)));
    }
}

COLORREF CTaskBarModernLayout::EnsureTileContrast(const Group& group, COLORREF accent, COLORREF color, float min_ratio) const
{
    const bool light = m_settings.light;
    const COLORREF base = light ? TILE_BASE_LIGHT : TILE_BASE_DARK;
    const BYTE base_alpha = light ? TILE_BASE_ALPHA_LIGHT : TILE_BASE_ALPHA_DARK;
    const BYTE fill_alpha = light ? TILE_FILL_ALPHA_LIGHT : TILE_FILL_ALPHA_DARK;
    auto surface_over = [&](COLORREF backdrop) -> double
    {
        COLORREF surf = BlendOver(accent, fill_alpha, BlendOver(base, base_alpha, backdrop));
        if (group.kind == GroupKind::NET)
        {
            const BYTE spark_alpha = light ? TILE_SPARK_FILL_LIGHT : TILE_SPARK_FILL_DARK;
            const COLORREF spark_up = BlendOver(GetNetColor(TDI_UP), spark_alpha, surf);
            const COLORREF spark_dn = BlendOver(GetNetColor(TDI_DOWN), spark_alpha, surf);
            const double lu = RelativeLuminance(spark_up), ld = RelativeLuminance(spark_dn), ls = RelativeLuminance(surf);
            return light ? (std::min)(ls, (std::min)(lu, ld)) : (std::max)(ls, (std::max)(lu, ld));
        }
        return RelativeLuminance(surf);
    };
    const double lum_dark_bg = surface_over(RGB(0x00, 0x00, 0x00));
    const double lum_bright_bg = surface_over(RGB(0xFF, 0xFF, 0xFF));
    auto passes = [&](COLORREF candidate) -> bool
    {
        const double lc = RelativeLuminance(candidate);
        return ContrastRatio(lc, lum_dark_bg) >= min_ratio && ContrastRatio(lc, lum_bright_bg) >= min_ratio;
    };
    if (passes(color))
        return color;

    double lo = 0.0, hi = 1.0;
    COLORREF best = light ? RGB(0, 0, 0) : RGB(255, 255, 255);
    for (int i = 0; i < 16; i++)
    {
        const double mid = (lo + hi) * 0.5;
        auto mix = [mid, light](BYTE c) -> BYTE
        {
            return static_cast<BYTE>(std::lround(light ? c * (1.0 - mid) : c + (255 - c) * mid));
        };
        const COLORREF cand = RGB(mix(GetRValue(color)), mix(GetGValue(color)), mix(GetBValue(color)));
        if (passes(cand))
        {
            best = cand;
            hi = mid;
        }
        else
        {
            lo = mid;
        }
    }
    return best;
}

COLORREF CTaskBarModernLayout::ReadableColor(COLORREF color, bool light, float min_ratio)
{
    //Against the Windows 11 taskbar (dark #1C1C1C, light #F3F3F3): darken (light taskbar) or lighten (dark taskbar) in 4 % steps,
    //keeping the hue, until the WCAG contrast ratio is reached. Colours that already pass come back unchanged.
    const double background = RelativeLuminance(light ? RGB(0xF3, 0xF3, 0xF3) : RGB(0x1C, 0x1C, 0x1C));
    COLORREF result = color;
    for (int step = 1; step <= 25 && ContrastRatio(RelativeLuminance(result), background) < min_ratio; step++)
    {
        const double t = step * 0.04;
        auto mix = [t, light](BYTE c) { return static_cast<BYTE>(std::lround(light ? c * (1.0 - t) : c + (255 - c) * t)); };
        result = RGB(mix(GetRValue(color)), mix(GetGValue(color)), mix(GetBValue(color)));
    }
    return result;
}

COLORREF CTaskBarModernLayout::GetBoardColor() const
{
    return BoardColor(m_settings.light);
}

COLORREF CTaskBarModernLayout::BoardColor(bool light)
{
    return light ? RGB(0x6D, 0x28, 0xD9) : RGB(0xA7, 0x8B, 0xFA);
}

namespace
{
    struct ColorStop { float at; COLORREF dark; COLORREF light; };

    //Piecewise-linear colour scale; values outside the stops take the end colours
    template <size_t N>
    COLORREF ScaleColor(const ColorStop(&stops)[N], float value, bool light)
    {
        auto pick = [light](const ColorStop& s) { return light ? s.light : s.dark; };
        if (value <= stops[0].at)
            return pick(stops[0]);
        for (size_t i = 1; i < N; i++)
        {
            if (value <= stops[i].at)
            {
                const float t = (value - stops[i - 1].at) / (stops[i].at - stops[i - 1].at);
                const COLORREF a = pick(stops[i - 1]), b = pick(stops[i]);
                auto mix = [t](BYTE x, BYTE y) { return static_cast<BYTE>(std::lround(x + (y - x) * t)); };
                return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)), mix(GetBValue(a), GetBValue(b)));
            }
        }
        return pick(stops[N - 1]);
    }

    const ColorStop TEMPERATURE_SCALE[]{
        { 30.f, RGB(0x5E, 0xEA, 0xD4), RGB(0x0F, 0x76, 0x6E) },     //teal
        { 50.f, RGB(0x86, 0xEF, 0xAC), RGB(0x15, 0x80, 0x3D) },     //green
        { 65.f, RGB(0xFD, 0xE0, 0x47), RGB(0xA1, 0x62, 0x07) },     //yellow
        { 78.f, RGB(0xFB, 0x92, 0x3C), RGB(0xC2, 0x41, 0x0C) },     //orange
        { 90.f, RGB(0xF8, 0x71, 0x71), RGB(0xB9, 0x1C, 0x1C) },     //red
    };
    constexpr float TEMPERATURE_ORANGE_AT = 78.f, TEMPERATURE_RED_AT = 90.f;     //the scale's orange and red stops
    const ColorStop USAGE_SCALE[]{
        { 0.f, RGB(0xA7, 0xF3, 0xD0), RGB(0x04, 0x78, 0x57) },      //mint
        { 50.f, RGB(0xFD, 0xE0, 0x47), RGB(0xA1, 0x62, 0x07) },     //yellow
        { 75.f, RGB(0xFB, 0x92, 0x3C), RGB(0xC2, 0x41, 0x0C) },     //orange
        { 92.f, RGB(0xF8, 0x71, 0x71), RGB(0xB9, 0x1C, 0x1C) },     //red
    };
    // RAM normally sits at 40-65 % on Windows; keep it calm until 75 % (yellow >= 75 %, orange >= 85 %, red >= 95 %)
    const ColorStop RAM_USAGE_SCALE[]{
        { 0.f, RGB(0xA7, 0xF3, 0xD0), RGB(0x04, 0x78, 0x57) },      //mint
        { 65.f, RGB(0xA7, 0xF3, 0xD0), RGB(0x04, 0x78, 0x57) },     //mint
        { 75.f, RGB(0xFD, 0xE0, 0x47), RGB(0xA1, 0x62, 0x07) },     //yellow
        { 85.f, RGB(0xFB, 0x92, 0x3C), RGB(0xC2, 0x41, 0x0C) },     //orange
        { 95.f, RGB(0xF8, 0x71, 0x71), RGB(0xB9, 0x1C, 0x1C) },     //red
    };
}

COLORREF CTaskBarModernLayout::GetTemperatureColor(float temperature) const
{
    return TemperatureColor(temperature, m_settings.light);
}

COLORREF CTaskBarModernLayout::GetItemTemperatureColor(DisplayItem item, float temperature) const
{
    //1.0.1 polish P9: with a temperature alert set, red means "the alert is reached": below it the scale stops at
    //orange, at or above it the number is red. No alert: the plain scale (red from 90 C).
    const auto& general = theApp.m_general_data;
    const decltype(general.cpu_temp_tip)* tip = nullptr;
    switch (item)
    {
    case TDI_CPU_TEMP: tip = &general.cpu_temp_tip; break;
    case TDI_GPU_TEMP: tip = &general.gpu_temp_tip; break;
    case TDI_HDD_TEMP: tip = &general.hdd_temp_tip; break;
    case TDI_MAIN_BOARD_TEMP: tip = &general.mainboard_temp_tip; break;
    default: break;
    }
    if (temperature <= 0.f || tip == nullptr || !tip->enable || tip->tip_value <= 0)
        return GetTemperatureColor(temperature);
    if (temperature >= static_cast<float>(tip->tip_value))
        return TemperatureColor(TEMPERATURE_RED_AT, m_settings.light);
    return TemperatureColor((std::min)(temperature, TEMPERATURE_ORANGE_AT), m_settings.light);
}

COLORREF CTaskBarModernLayout::TemperatureColor(float temperature, bool light)
{
    if (temperature <= 0.f)
        return UnitColor(light);    //no reading
    return ScaleColor(TEMPERATURE_SCALE, static_cast<float>(static_cast<int>(temperature)), light);
}

COLORREF CTaskBarModernLayout::GetUsageColor(int usage) const
{
    return UsageColor(usage, m_settings.light);
}

COLORREF CTaskBarModernLayout::UsageColor(int usage, bool light)
{
    if (usage < 0)
        return CTaskbarDefaultStyle::GetVividValueColor(light);     //no reading
    return ScaleColor(USAGE_SCALE, static_cast<float>(usage), light);
}

COLORREF CTaskBarModernLayout::GetRamUsageColor(int usage) const
{
    return RamUsageColor(usage, m_settings.light);
}

COLORREF CTaskBarModernLayout::RamUsageColor(int usage, bool light)
{
    if (usage < 0)
        return CTaskbarDefaultStyle::GetVividValueColor(light);     //no reading
    return ScaleColor(RAM_USAGE_SCALE, static_cast<float>(usage), light);
}

COLORREF CTaskBarModernLayout::GetHeatRingColor(float temperature) const
{
    return HeatRingColor(temperature, m_settings.light);
}

COLORREF CTaskBarModernLayout::HeatRingColor(float temperature, bool light)
{
    //The board violet while cool, so the ring keeps its identity; from warm on it follows the temperature scale
    if (temperature < 65.f)
        return BoardColor(light);
    return TemperatureColor(temperature, light);
}

COLORREF CTaskBarModernLayout::GetValueColor() const
{
    return CTaskbarDefaultStyle::GetVividValueColor(m_settings.light);
}

COLORREF CTaskBarModernLayout::GetUnitColor() const
{
    return UnitColor(m_settings.light);
}

COLORREF CTaskBarModernLayout::UnitColor(bool light)
{
    return light ? RGB(0x52, 0x52, 0x5B) : RGB(0xB4, 0xB9, 0xC6);
}

/////////////////////////////////////////////////////////////////////////////
// Text (DirectWrite)

bool CTaskBarModernLayout::EnsureTextFormats()
{
    IDWriteFactory* factory = CDWriteSupport::GetFactory();
    if (factory == nullptr)
        return false;
    const float scale = static_cast<float>(m_settings.dpi) / 96.f;
    const float max_em = static_cast<float>(m_settings.window_height) * MAX_EM_RATIO;
    const float em = (std::max)(6.f, (std::min)(m_settings.font_em, max_em));
    CString font_name{ m_settings.font_name };
    if (font_name.IsEmpty())
        font_name = _T("Segoe UI");
    if (m_formats[ROLE_VALUE] && m_format_font_name == font_name && m_format_em == em && m_format_max_em == max_em && m_format_dpi == m_settings.dpi)
        return true;

    m_text_cache.clear();
    for (auto& format : m_formats)
        format.Reset();
    const CString family_name = ResolveFamilyName(font_name);
    const float small_em = em * SMALL_TEXT_RATIO;
    m_role_em[ROLE_VALUE] = em;
    m_role_em[ROLE_UNIT] = em * UNIT_TEXT_RATIO;
    m_role_em[ROLE_SECONDARY] = em * SECONDARY_TEXT_RATIO;
    m_role_em[ROLE_LABEL_SMALL] = small_em;
    m_role_em[ROLE_RING] = em * RING_TEXT_RATIO;
    m_role_em[ROLE_LARGE] = em * LARGE_TEXT_RATIO;
    m_role_em[ROLE_LARGE_SECONDARY] = em * LARGE_TEXT_RATIO;
    m_role_em[ROLE_GAUGE] = em * GAUGE_TEXT_RATIO;
    m_role_em[ROLE_SMALL_SECONDARY] = em * SECONDARY_TEXT_RATIO;     //Columns: the temperature beside the label
    m_role_em[ROLE_GAUGE_UNIT] = em * GAUGE_TEXT_RATIO * GAUGE_UNIT_RATIO;
    m_role_em[ROLE_LABEL_TINY] = em * UNIT_TEXT_RATIO;
    auto weight_of = [](int role)
    {
        return (role == ROLE_UNIT || role == ROLE_SECONDARY || role == ROLE_LARGE_SECONDARY || role == ROLE_SMALL_SECONDARY || role == ROLE_GAUGE_UNIT)
            ? DWRITE_FONT_WEIGHT_NORMAL : DWRITE_FONT_WEIGHT_SEMI_BOLD;
    };
    auto create_format = [&](int role, float size) -> bool
    {
        m_formats[role].Reset();
        HRESULT hr = factory->CreateTextFormat(family_name, nullptr, weight_of(role), DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &m_formats[role]);
        if (FAILED(hr))
            hr = factory->CreateTextFormat(L"Segoe UI", nullptr, weight_of(role), DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &m_formats[role]);
        if (FAILED(hr))
            return false;
        m_formats[role]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        m_role_em[role] = size;
        return true;
    };
    for (int role = 0; role < ROLE_COUNT; role++)
    {
        if (!create_format(role, m_role_em[role]))
        {
            for (auto& format : m_formats)
                format.Reset();
            return false;
        }
    }
    //Widest digit of each role (the same for every digit when the font has tabular figures)
    for (int role = 0; role < ROLE_COUNT; role++)
    {
        m_widest_digit[role] = L'0';
        float widest = -1.f;
        for (wchar_t digit = L'0'; digit <= L'9'; digit++)
        {
            const float width = MeasureText(static_cast<TextRole>(role), std::wstring(1, digit));
            if (width > widest)
            {
                widest = width;
                m_widest_digit[role] = digit;
            }
        }
    }
    //The usage number must fit inside the ring of the Rings style
    const float ring_inner = (std::max)(1.f, GetRingsRingDiameter() - (2.f * RING_STROKE + 2.f) * scale);
    const float ring_text_width = MeasureText(ROLE_RING, SampleNumber(L"100", ROLE_RING));
    if (ring_text_width > ring_inner && ring_text_width > 0.f)
    {
        m_text_cache.clear();
        create_format(ROLE_RING, m_role_em[ROLE_RING] * ring_inner / ring_text_width);
    }
    m_cap_ratio = GetCapHeightRatio(family_name);
    m_format_font_name = font_name;
    m_format_em = em;
    m_format_max_em = max_em;
    m_format_dpi = m_settings.dpi;
    return true;
}

const CTaskBarModernLayout::TextEntry* CTaskBarModernLayout::GetText(TextRole role, const std::wstring& text) const
{
    std::wstring key;
    key.reserve(text.size() + 1);
    key.push_back(static_cast<wchar_t>(L'0' + role));
    key += text;
    auto iter = m_text_cache.find(key);
    if (iter != m_text_cache.end())
        return &iter->second;
    IDWriteFactory* factory = CDWriteSupport::GetFactory();
    if (factory == nullptr || !m_formats[role])
        return nullptr;
    const UINT32 length = static_cast<UINT32>(text.size());
    TextEntry entry;
    if (FAILED(factory->CreateTextLayout(text.c_str(), length, m_formats[role].Get(), 8192.f, 1024.f, &entry.layout)))
        return nullptr;
    if (length > 0 && role != ROLE_UNIT && role != ROLE_LABEL_SMALL && role != ROLE_GAUGE_UNIT && role != ROLE_LABEL_TINY)
    {
        //Tabular figures: values do not jitter as they change (the widths above are measured the same way)
        IDWriteTypography* typography = GetTabularTypography();
        if (typography != nullptr)
            entry.layout->SetTypography(typography, DWRITE_TEXT_RANGE{ 0, length });
    }
    DWRITE_TEXT_METRICS metrics{};
    if (SUCCEEDED(entry.layout->GetMetrics(&metrics)))
        entry.width = metrics.widthIncludingTrailingWhitespace;
    DWRITE_LINE_METRICS line_metrics{};
    UINT32 line_count{};
    entry.layout->GetLineMetrics(&line_metrics, 1, &line_count);
    entry.baseline = line_metrics.baseline;
    //unordered_map nodes are stable: the pointer stays valid until the cache is trimmed (only at the start of Layout/Draw)
    return &m_text_cache.emplace(std::move(key), std::move(entry)).first->second;
}

float CTaskBarModernLayout::MeasureText(TextRole role, const std::wstring& text) const
{
    const TextEntry* entry = GetText(role, text);
    return entry != nullptr ? entry->width : 0.f;
}

float CTaskBarModernLayout::MeasureRun(const Run& run) const
{
    return (std::max)(run.box, MeasureText(run.role, run.text));
}

float CTaskBarModernLayout::MeasureLine(const Line& line) const
{
    float width = 0.f;
    for (size_t i = 0; i < line.runs.size(); i++)
    {
        if (i == line.right_from)
            width += m_sp.split_gap;
        width += line.runs[i].gap_before + MeasureRun(line.runs[i]);
    }
    return width;
}

float CTaskBarModernLayout::GetLineCap(const Line& line) const
{
    float em = 0.f;
    for (const auto& run : line.runs)
        em = (std::max)(em, m_role_em[run.role]);
    return em * m_cap_ratio;
}

void CTaskBarModernLayout::TrimTextCache()
{
    //Values change every second: keep the cache bounded (labels and samples are recreated on the next use)
    if (m_text_cache.size() > TEXT_CACHE_LIMIT)
        m_text_cache.clear();
}

/////////////////////////////////////////////////////////////////////////////
// Direct2D

bool CTaskBarModernLayout::EnsureFactoryResources(ID2D1DeviceContext* dc)
{
    ComPtr<ID2D1Factory> p_factory{};
    dc->GetFactory(&p_factory);
    if (!p_factory)
        return false;
    if (p_factory == m_p_factory && m_p_round_stroke)
        return true;

    //Geometries and stroke styles belong to the factory (device independent): built once, kept across frames and devices
    m_p_factory = p_factory;
    m_arc_cache.clear();
    m_half_arc_cache.clear();
    m_p_clip_geometry.Reset();
    m_p_round_stroke.Reset();
    const auto stroke_properties = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
    if (FAILED(m_p_factory->CreateStrokeStyle(stroke_properties, nullptr, 0, &m_p_round_stroke)))
        return false;

    ID2D1Factory* factory = m_p_factory.Get();
    auto pt = [](float x, float y) { return D2D1::Point2F(x, y); };
    //CPU: a chip with two pins per side and a filled core
    m_icon_stroke[ICON_CHIP] = BuildPath(factory, [&](ID2D1GeometrySink* sink)
        {
            AddRoundRect(sink, 3.5f, 3.5f, 11.5f, 11.5f, 1.5f, false);
            for (float p : { 6.f, 9.f })
            {
                AddPolyline(sink, { pt(p, 1.f), pt(p, 3.5f) });
                AddPolyline(sink, { pt(p, 11.5f), pt(p, 14.f) });
                AddPolyline(sink, { pt(1.f, p), pt(3.5f, p) });
                AddPolyline(sink, { pt(11.5f, p), pt(14.f, p) });
            }
        });
    m_icon_fill[ICON_CHIP] = BuildPath(factory, [&](ID2D1GeometrySink* sink) { AddRoundRect(sink, 6.f, 6.f, 9.f, 9.f, 0.75f, true); });
    //GPU: a card with a fan, a vent and the slot tab
    m_icon_stroke[ICON_CARD] = BuildPath(factory, [&](ID2D1GeometrySink* sink)
        {
            AddRoundRect(sink, 1.f, 3.f, 14.f, 11.5f, 1.5f, false);
            AddCircle(sink, 9.5f, 7.25f, 2.4f, false);
            AddPolyline(sink, { pt(4.25f, 5.5f), pt(4.25f, 9.f) });
            AddPolyline(sink, { pt(3.5f, 11.5f), pt(3.5f, 13.75f), pt(8.5f, 13.75f), pt(8.5f, 11.5f) });
        });
    m_icon_fill[ICON_CARD] = BuildPath(factory, [&](ID2D1GeometrySink* sink) { AddCircle(sink, 9.5f, 7.25f, 0.8f, true); });
    //RAM: a memory stick with three chips and contacts
    m_icon_stroke[ICON_STICK] = BuildPath(factory, [&](ID2D1GeometrySink* sink)
        {
            AddRoundRect(sink, 1.f, 3.5f, 14.f, 10.5f, 1.25f, false);
            for (float p : { 3.f, 5.f, 7.f, 10.f, 12.f })
                AddPolyline(sink, { pt(p, 10.5f), pt(p, 12.75f) });
        });
    m_icon_fill[ICON_STICK] = BuildPath(factory, [&](ID2D1GeometrySink* sink)
        {
            for (float p : { 3.f, 6.5f, 10.f })
                AddRoundRect(sink, p, 5.25f, p + 2.f, 8.5f, 0.4f, true);
        });
    //Disk: a drive with an activity light
    m_icon_stroke[ICON_DRIVE] = BuildPath(factory, [&](ID2D1GeometrySink* sink)
        {
            AddRoundRect(sink, 1.5f, 3.5f, 13.5f, 11.5f, 1.75f, false);
            AddPolyline(sink, { pt(3.75f, 7.5f), pt(7.5f, 7.5f) });
        });
    m_icon_fill[ICON_DRIVE] = BuildPath(factory, [&](ID2D1GeometrySink* sink) { AddCircle(sink, 11.f, 7.5f, 1.f, true); });
    //Temperatures: a thermometer (stem and bulb outline, filled mercury)
    m_icon_stroke[ICON_THERMOMETER] = BuildPath(factory, [&](ID2D1GeometrySink* sink)
        {
            const float bulb_y = 11.5f, bulb_r = 2.75f, stem_l = 5.75f, stem_r = 9.25f;
            const float half = (stem_r - stem_l) / 2.f;
            const float join_y = bulb_y - std::sqrt(bulb_r * bulb_r - half * half);
            sink->BeginFigure(pt(stem_l, join_y), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(pt(stem_l, 3.f));
            sink->AddArc(D2D1::ArcSegment(pt(stem_r, 3.f), D2D1::SizeF(half, half), 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            sink->AddLine(pt(stem_r, join_y));
            sink->AddArc(D2D1::ArcSegment(pt(stem_l, join_y), D2D1::SizeF(bulb_r, bulb_r), 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
    m_icon_fill[ICON_THERMOMETER] = BuildPath(factory, [&](ID2D1GeometrySink* sink)
        {
            AddCircle(sink, 7.5f, 11.5f, 1.35f, true);
            AddRoundRect(sink, 6.85f, 5.f, 8.15f, 11.5f, 0.65f, true);
        });
    //Fans: a hub and four curved blades (stroked), like the FAN ring of the design
    m_icon_stroke[ICON_FAN] = BuildPath(factory, [&](ID2D1GeometrySink* sink)
        {
            const float cx = 7.5f, cy = 7.5f;
            auto polar = [&](float r, float degrees)
            {
                const float a = degrees * 3.14159265f / 180.f;
                return pt(cx + r * std::sin(a), cy - r * std::cos(a));
            };
            AddCircle(sink, cx, cy, 1.4f, false);
            for (float a : { 0.f, 90.f, 180.f, 270.f })
            {
                sink->BeginFigure(polar(2.3f, a - 8.f), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddBezier(D2D1::BezierSegment(polar(4.6f, a - 18.f), polar(6.6f, a + 4.f), polar(6.3f, a + 30.f)));
                sink->AddBezier(D2D1::BezierSegment(polar(5.4f, a + 52.f), polar(3.4f, a + 52.f), polar(2.3f, a + 38.f)));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            }
        });
    //Power, voltage, current: a lightning bolt
    m_icon_stroke[ICON_BOLT] = BuildPath(factory, [&](ID2D1GeometrySink* sink)
        {
            sink->BeginFigure(pt(8.75f, 1.25f), D2D1_FIGURE_BEGIN_HOLLOW);
            for (auto p : { pt(3.5f, 8.5f), pt(7.25f, 8.5f), pt(6.25f, 13.75f), pt(11.5f, 6.5f), pt(7.75f, 6.5f) })
                sink->AddLine(p);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
    //Direction marks of the speed ring, centred on the ring in logical px: open, round-capped arrows (stroked, not filled).
    //Upload ↑ sits left of centre, download ↓ right; a lone total speed gets both.
    const float L = NET_ARROW_HALF_LENGTH, H = NET_ARROW_HEAD, S = NET_ARROW_SPACING;
    auto add_arrow = [&](ID2D1GeometrySink* sink, float x, bool up)
    {
        const float tip = up ? -L : L, tail = up ? L : -L, head = up ? -L + H : L - H;
        sink->BeginFigure(pt(x, tail), D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine(pt(x, tip));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->BeginFigure(pt(x - H, head), D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLine(pt(x, tip));
        sink->AddLine(pt(x + H, head));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
    };
    m_net_marks[MARK_UP] = BuildPath(factory, [&](ID2D1GeometrySink* sink) { add_arrow(sink, -S, true); });
    m_net_marks[MARK_DOWN] = BuildPath(factory, [&](ID2D1GeometrySink* sink) { add_arrow(sink, S, false); });
    m_net_marks[MARK_TOTAL] = BuildPath(factory, [&](ID2D1GeometrySink* sink) { add_arrow(sink, -S, true); add_arrow(sink, S, false); });
    return true;
}

ID2D1PathGeometry* CTaskBarModernLayout::GetArcGeometry(float radius, int percent)
{
    //Arc from 12 o'clock, clockwise, centred on (0, 0); cached by value (built at most once per radius and percent)
    const int key = static_cast<int>(std::lround(radius * 100.f)) * 1000 + percent;
    auto iter = m_arc_cache.find(key);
    if (iter != m_arc_cache.end())
        return iter->second.Get();
    if (m_arc_cache.size() > ARC_CACHE_LIMIT)
        m_arc_cache.clear();
    const float angle = static_cast<float>(percent) / 100.f * 6.28318530718f;
    auto p_geometry = BuildPath(m_p_factory.Get(), [&](ID2D1GeometrySink* sink)
        {
            sink->BeginFigure(D2D1::Point2F(0.f, -radius), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(radius * std::sin(angle), -radius * std::cos(angle)), D2D1::SizeF(radius, radius), 0.f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE, percent > 50 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
        });
    auto* p_raw = p_geometry.Get();
    m_arc_cache[key] = std::move(p_geometry);
    return p_raw;
}

ID2D1Geometry* CTaskBarModernLayout::GetRoundRectGeometry(const D2D1_ROUNDED_RECT& rect)
{
    //The network tile only moves when the layout changes
    if (!m_p_clip_geometry || std::memcmp(&rect, &m_clip_rect, sizeof(rect)) != 0)
    {
        m_p_clip_geometry.Reset();
        if (FAILED(m_p_factory->CreateRoundedRectangleGeometry(rect, &m_p_clip_geometry)))
            return nullptr;
        m_clip_rect = rect;
    }
    return m_p_clip_geometry.Get();
}

float CTaskBarModernLayout::GetRingRadius() const
{
    return (m_sp.ring_diameter / m_sp.scale - RING_STROKE) / 2.f;
}

void CTaskBarModernLayout::DrawRing(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, float radius, COLORREF color, int percent)
{
    //Built in logical units and scaled: the same cached arcs serve every DPI
    const float scale = m_sp.scale;
    const float stroke = RING_STROKE;
    if (radius <= 0.f)
        return;
    D2D1_MATRIX_3X2_F base{};
    dc->GetTransform(&base);
    dc->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(group.ring_cx, group.ring_cy) * D2D1::Matrix3x2F::ReinterpretBaseType(&base)[0]);
    const D2D1_ELLIPSE circle = D2D1::Ellipse(D2D1::Point2F(0.f, 0.f), radius, radius);
    dc->DrawEllipse(circle, drawer.GetSolidBrush(color, RING_TRACK_ALPHA), stroke);
    if (percent >= 100)
    {
        dc->DrawEllipse(circle, drawer.GetSolidBrush(color, 255), stroke);
    }
    else if (percent > 0)
    {
        ID2D1PathGeometry* p_arc = GetArcGeometry(radius, percent);
        if (p_arc != nullptr)
            dc->DrawGeometry(p_arc, drawer.GetSolidBrush(color, 255), stroke, m_p_round_stroke.Get());
    }
    dc->SetTransform(base);
}

void CTaskBarModernLayout::DrawNetRing(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group)
{
    //Two concentric arcs, each in its own colour, on a fixed log scale (NET_RING_EMPTY .. NET_RING_FULL):
    //outer = the first line (upload), inner = the second line (download), one stroke and a 1 px gap further in
    const float outer_radius = GetRingRadius();
    for (size_t i = 0; i < group.items.size() && i < 2; i++)
    {
        const DisplayItem item = group.items[i];
        unsigned __int64 speed{};
        switch (item)
        {
        case TDI_UP: speed = theApp.m_out_speed; break;
        case TDI_DOWN: speed = theApp.m_in_speed; break;
        default: speed = theApp.m_in_speed + theApp.m_out_speed; break;
        }
        const ULONG64 link = (item == TDI_UP ? theApp.m_link_tx_bps : (item == TDI_DOWN ? theApp.m_link_rx_bps : theApp.m_link_rx_bps + theApp.m_link_tx_bps));
        const int percent = CheckitNetSpeedPercent(speed, link);
        const float radius = outer_radius - static_cast<float>(i) * (RING_STROKE + NET_RING_ARC_GAP);
        DrawRing(dc, drawer, group, radius, GetNetColor(item), percent);
    }

    //The direction marks in the ring's empty middle: line 1's mark (▲) over line 2's (▼), each in its arc colour.
    //Scaled down only when a low window shrinks the ring, so they always stay NET_MARK_CLEARANCE inside the inner arc.
    const size_t count = (std::min)(group.items.size(), size_t{ 2 });
    if (count == 0)
        return;
    const float inner_edge = outer_radius - static_cast<float>(count - 1) * (RING_STROKE + NET_RING_ARC_GAP) - RING_STROKE / 2.f;
    const float fit = (std::max)(0.f, (std::min)(1.f, (inner_edge - NET_MARK_CLEARANCE) / NET_MARK_EXTENT));
    if (fit <= 0.f)
        return;
    D2D1_MATRIX_3X2_F base{};
    dc->GetTransform(&base);
    const float scale = m_sp.scale * fit;
    for (size_t i = 0; i < count; i++)
    {
        const DisplayItem item = group.items[i];
        const int mark = (item == TDI_UP ? MARK_UP : (item == TDI_DOWN ? MARK_DOWN : MARK_TOTAL));
        if (!m_net_marks[mark])
            continue;
        //Each arrow geometry already carries its side-by-side position
        dc->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale)
            * D2D1::Matrix3x2F::Translation(group.ring_cx, group.ring_cy) * D2D1::Matrix3x2F::ReinterpretBaseType(&base)[0]);
        dc->DrawGeometry(m_net_marks[mark].Get(), drawer.GetSolidBrush(GetNetColor(item), 255), NET_ARROW_STROKE, m_p_round_stroke.Get());
    }
    dc->SetTransform(base);
}

void CTaskBarModernLayout::DrawRingIcon(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, IconKind icon, COLORREF color)
{
    //An icon centred in the ring's empty middle, its 15-px box RING_ICON_RATIO of the inner diameter (15 px in a 29 px ring at 96 DPI)
    if (icon <= ICON_NONE || icon >= ICON_COUNT || !m_icon_stroke[icon])
        return;
    const float inner_diameter = m_sp.ring_diameter - 2.f * m_sp.ring_stroke;
    //Tiles: the small ring holds its icon a little larger (9 px in a 16 px ring)
    const float ratio = (m_settings.style == TASKBAR_STYLE_TILES ? 0.8f : RING_ICON_RATIO);
    const float scale = inner_diameter * ratio / ICON_SIZE;
    if (scale <= 0.f)
        return;
    //Optical centre of the icon: the thermometer runs from y 1.25 (stem top) to 14.25 (bulb bottom)
    const float centre_x = ICON_SIZE / 2.f;
    const float centre_y = (icon == ICON_THERMOMETER ? 7.75f : ICON_SIZE / 2.f);
    D2D1_MATRIX_3X2_F base{};
    dc->GetTransform(&base);
    dc->SetTransform(D2D1::Matrix3x2F::Translation(-centre_x, -centre_y) * D2D1::Matrix3x2F::Scale(scale, scale)
        * D2D1::Matrix3x2F::Translation(group.ring_cx, group.ring_cy) * D2D1::Matrix3x2F::ReinterpretBaseType(&base)[0]);
    ID2D1SolidColorBrush* p_brush = drawer.GetSolidBrush(color, 255);
    if (m_icon_fill[icon])
        dc->FillGeometry(m_icon_fill[icon].Get(), p_brush);
    dc->DrawGeometry(m_icon_stroke[icon].Get(), p_brush, ICON_STROKE, m_p_round_stroke.Get());
    dc->SetTransform(base);
}

void CTaskBarModernLayout::DrawIcon(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, COLORREF color)
{
    if (group.icon <= ICON_NONE || group.icon >= ICON_COUNT)
        return;
    const float scale = m_sp.icon_size / ICON_SIZE;
    D2D1_MATRIX_3X2_F base{};
    dc->GetTransform(&base);
    dc->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(group.icon_x, group.icon_y) * D2D1::Matrix3x2F::ReinterpretBaseType(&base)[0]);
    ID2D1SolidColorBrush* p_brush = drawer.GetSolidBrush(color, 255);
    if (m_icon_fill[group.icon])
        dc->FillGeometry(m_icon_fill[group.icon].Get(), p_brush);
    if (m_icon_stroke[group.icon])
        dc->DrawGeometry(m_icon_stroke[group.icon].Get(), p_brush, ICON_STROKE, m_p_round_stroke.Get());
    dc->SetTransform(base);
}

void CTaskBarModernLayout::DrawLine(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, const Line& line, float baseline)
{
    DrawLineAt(dc, drawer, group, line, group.text_x, group.text_w, baseline);
}

void CTaskBarModernLayout::DrawLineAt(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, const Line& line, float text_x, float text_w, float baseline)
{
    //Left part from the start of the text column, the right-aligned part (speeds) against its end
    float right_width = 0.f;
    for (size_t i = line.right_from; i < line.runs.size(); i++)
        right_width += line.runs[i].gap_before + MeasureRun(line.runs[i]);
    const bool tiles = (m_settings.style == TASKBAR_STYLE_TILES);
    const COLORREF tile_accent = tiles ? GetAccentColor(group) : 0;
    float x = text_x;
    for (size_t i = 0; i < line.runs.size(); i++)
    {
        const Run& run = line.runs[i];
        if (i == line.right_from)
            x = (std::max)(x + m_sp.split_gap, text_x + text_w - right_width);
        x += run.gap_before;
        const TextEntry* entry = GetText(run.role, run.text);
        if (entry == nullptr)
            continue;
        const float box_offset = (std::max)(0.f, run.box - entry->width);      //right-aligned in its box
        COLORREF draw_color = run.color;
        if (tiles)
        {
            const float target_ratio = (run.role == ROLE_LABEL_SMALL) ? 3.05f : 4.55f;
            draw_color = EnsureTileContrast(group, tile_accent, draw_color, target_ratio);
        }
        dc->DrawTextLayout(D2D1::Point2F(x + box_offset, baseline - entry->baseline), entry->layout.Get(), drawer.GetSolidBrush(draw_color, 255));
        x += box_offset + entry->width;
    }
}

void CTaskBarModernLayout::Draw(CTaskBarDlgDrawCommon& drawer, const SparklineDrawer& draw_sparkline)
{
    ID2D1DeviceContext* dc = drawer.GetRawDeviceContext();
    if (dc == nullptr || m_groups.empty() || !m_formats[ROLE_VALUE])
        return;
    if (!EnsureFactoryResources(dc))
        return;
    TrimTextCache();

    const int style = m_settings.style;
    const bool light = m_settings.light;
    const float height = static_cast<float>(m_settings.window_height);
    const float border = m_sp.border_width;
    const float inset = m_sp.tile_inset;

    if (style == TASKBAR_STYLE_CAPSULE)
    {
        //One pill around every group, divided by thin lines
        const COLORREF base = light ? RGB(0, 0, 0) : RGB(255, 255, 255);
        const D2D1_RECT_F pill{ m_capsule_left + border / 2.f, inset + border / 2.f, m_capsule_right - border / 2.f, height - inset - border / 2.f };
        const float radius = (pill.bottom - pill.top) / 2.f;
        const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(pill, radius, radius);
        dc->FillRoundedRectangle(rounded, drawer.GetSolidBrush(base, light ? CAPSULE_FILL_ALPHA_LIGHT : CAPSULE_FILL_ALPHA_DARK));
        const BYTE line_alpha = light ? CAPSULE_LINE_ALPHA_LIGHT : CAPSULE_LINE_ALPHA_DARK;
        dc->DrawRoundedRectangle(rounded, drawer.GetSolidBrush(base, line_alpha), border);
        const float divider_half = std::round(height * 0.3f);
        for (size_t i = 1; i < m_groups.size(); i++)
        {
            const float x = std::floor((m_groups[i - 1].right + m_groups[i].left - m_sp.divider_width) / 2.f);
            const D2D1_RECT_F divider{ x, std::round(height / 2.f) - divider_half, x + m_sp.divider_width, std::round(height / 2.f) + divider_half };
            dc->FillRectangle(divider, drawer.GetSolidBrush(base, line_alpha));
        }
    }

    for (const Group& group : m_groups)
    {
        if (IsCellStyle(style))
        {
            DrawCell(dc, drawer, group);
            continue;
        }
        COLORREF accent = GetAccentColor(group);
        RingGroupValue live;        //FAN / SENSOR, or a built-in group with a sensor as its primary value
        if (group.custom || group.primary_sensor)
            GetLiveValue(group, live);
        if (style == TASKBAR_STYLE_TILES)
        {
            const D2D1_RECT_F tile{ group.left + border / 2.f, inset + border / 2.f, group.right - border / 2.f, height - inset - border / 2.f };
            const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(tile, m_sp.tile_radius, m_sp.tile_radius);
            const COLORREF tile_base = light ? TILE_BASE_LIGHT : TILE_BASE_DARK;
            dc->FillRoundedRectangle(rounded, drawer.GetSolidBrush(tile_base, light ? TILE_BASE_ALPHA_LIGHT : TILE_BASE_ALPHA_DARK));
            dc->FillRoundedRectangle(rounded, drawer.GetSolidBrush(accent, light ? TILE_FILL_ALPHA_LIGHT : TILE_FILL_ALPHA_DARK));
            if (group.kind == GroupKind::NET && draw_sparkline)
            {
                //Speed history as the tile's background, clipped to its rounded shape
                ID2D1Geometry* p_clip = GetRoundRectGeometry(rounded);
                if (p_clip != nullptr)
                {
                    dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), p_clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE), nullptr);
                    //The lower part of the tile only, and faint (TILE_SPARK_*): the speeds stay readable on top of it
                    const float spark_top = tile.top + (tile.bottom - tile.top) * TILE_SPARK_TOP;
                    const CRect area{ static_cast<int>(std::ceil(tile.left)), static_cast<int>(std::ceil(spark_top)),
                        static_cast<int>(std::floor(tile.right)), static_cast<int>(std::floor(tile.bottom)) };
                    draw_sparkline(area, light ? TILE_SPARK_FILL_LIGHT : TILE_SPARK_FILL_DARK, light ? TILE_SPARK_STROKE_LIGHT : TILE_SPARK_STROKE_DARK);
                    dc->PopLayer();
                }
            }
            const COLORREF ring_and_border = EnsureTileContrast(group, accent, accent, GRAPHIC_CONTRAST);
            dc->DrawRoundedRectangle(rounded, drawer.GetSolidBrush(ring_and_border, light ? TILE_BORDER_ALPHA_LIGHT : TILE_BORDER_ALPHA_DARK), border);
            accent = ring_and_border;
        }

        if (group.ring && style != TASKBAR_STYLE_CAPSULE)
        {
            if (group.net_ring)
            {
                DrawNetRing(dc, drawer, group);
            }
            else if (group.custom || group.primary_sensor)
            {
                //Ring model value: its percent of the group's range (none yet: an empty track), the icon of its type inside
                const int percent = (live.valid && live.percent >= 0.f) ? static_cast<int>(std::lround(live.percent)) : 0;
                DrawRing(dc, drawer, group, GetRingRadius(), accent, (std::max)(0, (std::min)(percent, 100)));
                if (style == TASKBAR_STYLE_RINGS && group.custom && !group.ring_number)
                    DrawRingIcon(dc, drawer, group, group.ring_icon, GetLabelColor(group));
                else if (style == TASKBAR_STYLE_TILES)
                    DrawRingIcon(dc, drawer, group, group.custom ? group.ring_icon : group.icon, accent);
                else if (style == TASKBAR_STYLE_RINGS && !group.custom && live.valid && !IsLoadLike(live.type))
                {
                    //A built-in device whose value is a sensor that is not a usage (e.g. the board temperature): the
                    //ring has no number inside (BuildLines), so show the icon of the sensor's type there
                    IconKind icon = ICON_CHIP;
                    switch (live.type)
                    {
                    case RingSensorKind::Temperature: icon = ICON_THERMOMETER; break;
                    case RingSensorKind::Fan: icon = ICON_FAN; break;
                    case RingSensorKind::Power: case RingSensorKind::Voltage: case RingSensorKind::Current: case RingSensorKind::Energy: icon = ICON_BOLT; break;
                    case RingSensorKind::Data: case RingSensorKind::SmallData: icon = ICON_STICK; break;
                    case RingSensorKind::Throughput: icon = ICON_DRIVE; break;
                    default: break;
                    }
                    DrawRingIcon(dc, drawer, group, icon, GetLabelColor(group));
                }
            }
            else if (group.temp_ring)
            {
                //Temperature gauge: 0-100 °C, in the heat colour (no reading: an empty track), a thermometer inside
                const float temperature = GetTemperatureValue(group.items.front());
                const int percent = (temperature <= 0 ? 0 : (std::min)(static_cast<int>(temperature), 100));
                DrawRing(dc, drawer, group, GetRingRadius(), GetConfig(group) != nullptr ? accent : GetHeatRingColor(temperature), percent);
                DrawRingIcon(dc, drawer, group, ICON_THERMOMETER, style == TASKBAR_STYLE_TILES ? accent : GetLabelColor(group));
            }
            else
            {
                const int usage = GetUsageValue(group.items.front());
                DrawRing(dc, drawer, group, GetRingRadius(), accent, (std::max)(0, (std::min)(usage, 100)));
                if (style == TASKBAR_STYLE_TILES)
                    DrawRingIcon(dc, drawer, group, group.icon, accent);     //refined: the device icon inside the tile ring
            }
        }
        if (style == TASKBAR_STYLE_CAPSULE)
            DrawIcon(dc, drawer, group, accent);

        Line lines[2];
        std::wstring ring_text;
        const int line_count = BuildLines(group, false, lines, &ring_text);
        for (int l = 0; l < line_count && l < 2; l++)
            DrawLine(dc, drawer, group, lines[l], group.baseline[l]);

        if (style == TASKBAR_STYLE_RINGS && group.ring && !ring_text.empty())
        {
            const TextEntry* entry = GetText(ROLE_RING, ring_text);
            if (entry != nullptr)
            {
                const float baseline = std::round(group.ring_cy + m_role_em[ROLE_RING] * m_cap_ratio / 2.f);
                //The usage number inside reacts to its value (usage scale); a temperature ring has a thermometer instead
                COLORREF number_color{};
                if (group.custom || group.primary_sensor)
                    number_color = GetCustomValueColor(group, live);
                else
                {
                    const DisplayItem first_item = group.items.front();
                    number_color = IsReactive(group) ? (first_item == TDI_MEMORY ? GetRamUsageColor(GetUsageValue(first_item)) : GetUsageColor(GetUsageValue(first_item))) : GetValueColor();
                }
                //"100" (and wide sensor numbers) would touch the arc: shrink them to RING_TEXT_FIT of the inner diameter,
                //around the ring centre. One and two digits always fit, so the usual numbers stay exactly as they are.
                const float inner_diameter = m_sp.ring_diameter - 2.f * m_sp.ring_stroke;
                const float fit = (entry->width > 0.f ? inner_diameter * RING_TEXT_FIT / entry->width : 1.f);
                if (fit < 1.f)
                {
                    D2D1_MATRIX_3X2_F base{};
                    dc->GetTransform(&base);
                    dc->SetTransform(D2D1::Matrix3x2F::Scale(fit, fit, D2D1::Point2F(group.ring_cx, group.ring_cy)) * D2D1::Matrix3x2F::ReinterpretBaseType(&base)[0]);
                    dc->DrawTextLayout(D2D1::Point2F(group.ring_cx - entry->width / 2.f, baseline - entry->baseline),
                        entry->layout.Get(), drawer.GetSolidBrush(number_color, 255));
                    dc->SetTransform(base);
                }
                else
                {
                    dc->DrawTextLayout(D2D1::Point2F(group.ring_cx - entry->width / 2.f, baseline - entry->baseline),
                        entry->layout.Get(), drawer.GetSolidBrush(number_color, 255));
                }
            }
        }
    }

    //1.0.1 polish P8 (#29): groups left out for want of room show as a "+N" chip at the end (its tooltip names them)
    if (m_more_w > 0.f)
    {
        const TextEntry* entry = GetText(ROLE_LABEL_SMALL, m_more_text);
        if (entry != nullptr)
        {
            const float chip_h = std::round(m_role_em[ROLE_LABEL_SMALL] * 1.5f);
            const float top = std::round((height - chip_h) / 2.f);
            const D2D1_RECT_F chip{ m_more_x, top, m_more_x + m_more_w, top + chip_h };
            const float radius = chip_h / 2.f;
            dc->FillRoundedRectangle(D2D1::RoundedRect(chip, radius, radius), drawer.GetSolidBrush(GetUnitColor(), MORE_CHIP_ALPHA));
            const float baseline = std::round(top + chip_h / 2.f + m_role_em[ROLE_LABEL_SMALL] * m_cap_ratio / 2.f);
            dc->DrawTextLayout(D2D1::Point2F(m_more_x + (m_more_w - entry->width) / 2.f, baseline - entry->baseline),
                entry->layout.Get(), drawer.GetSolidBrush(GetValueColor(), 255));
        }
    }
}

/////////////////////////////////////////////////////////////////////////////
// Cell styles: Bars, Sparkline, Minimal, Gauge, Meter, Columns
//
// Each device group is one cell: its label, its primary value (with the temperature or another secondary value where
// the style has room for it) and a level graphic in the device colour (the accent of the other styles): a bar, a graph
// of the last minute, a half-circle gauge, a segment meter or a vertical track. The groups, their order, labels, colours
// and values are exactly those of Rings / Tiles (the ring settings). The network and today's traffic keep their two
// lines of text (Minimal: one line). Missing readings show "--" over an empty track.

namespace
{
    // Sparkline: recent values, one sample per monitor tick, oldest first (DetailHistory::GAP: no reading)
    struct StyleHistory
    {
        std::map<int, std::deque<float>> series;    // key: the DisplayItem, or HISTORY_SENSOR_KEY + the ring group index
        unsigned long long rings_version{};
    };
    constexpr int HISTORY_SENSOR_KEY = 100000;

    StyleHistory& GetStyleHistory()
    {
        static StyleHistory s_history;
        return s_history;
    }

    size_t HistoryCapacity()
    {
        //60 seconds of samples at the monitor interval
        const int interval = (std::max)(1, theApp.m_general_data.monitor_time_span);
        return static_cast<size_t>((std::max)(2, 60000 / interval));
    }

    float HistoryValue(DisplayItem item)
    {
        if (IsUsageItem(item))
        {
            const int usage = GetUsageValue(item);
            return usage < 0 ? DetailHistory::GAP : static_cast<float>(usage);
        }
        if (IsTemperatureItem(item))
        {
            const float temperature = GetTemperatureValue(item);
            return temperature > 0.f ? temperature : DetailHistory::GAP;
        }
        if (item == TDI_CPU_FREQ)
            return theApp.m_cpu_freq > 0.f ? theApp.m_cpu_freq : DetailHistory::GAP;
        if (item == TDI_GPU_VRAM)
            return theApp.m_gpu_vram_usage >= 0 ? static_cast<float>(theApp.m_gpu_vram_usage) : DetailHistory::GAP;
        return DetailHistory::GAP;
    }

    float ClampLevel(float level)
    {
        return (std::max)(0.f, (std::min)(level, 100.f));
    }
}

void CTaskBarModernLayout::RecordHistory()
{
    StyleHistory& history = GetStyleHistory();
    const size_t capacity = HistoryCapacity();
    auto push = [&](int key, float value)
    {
        auto& series = history.series[key];
        series.push_back(value);
        while (series.size() > capacity)
            series.pop_front();
    };
    for (DisplayItem item : { TDI_CPU, TDI_GPU_USAGE, TDI_MEMORY, TDI_HDD_USAGE, TDI_CPU_TEMP, TDI_GPU_TEMP, TDI_HDD_TEMP, TDI_MAIN_BOARD_TEMP, TDI_CPU_FREQ, TDI_GPU_VRAM })
        push(static_cast<int>(item), HistoryValue(item));
    //Built-in groups whose value is a sensor (FAN / SENSOR groups: CRingEngine keeps their history)
    CRingEngine& engine = CRingEngine::Instance();
    const unsigned long long version = engine.GetVersion();
    if (version != history.rings_version)
    {
        history.rings_version = version;
        for (auto iter = history.series.begin(); iter != history.series.end();)
            iter = (iter->first >= HISTORY_SENSOR_KEY) ? history.series.erase(iter) : std::next(iter);
    }
    if (!engine.IsConfigured())
        return;
    const int count = engine.GetGroupCount();
    for (int i = 0; i < count; i++)
    {
        RingGroupConfig cfg;
        if (!engine.GetGroup(i, cfg) || !cfg.enabled || cfg.sources.empty() || cfg.kind == RingKind::FAN || cfg.kind == RingKind::SENSOR)
            continue;
        RingGroupValue value;
        engine.GetGroupValue(i, value);
        push(HISTORY_SENSOR_KEY + i, value.valid ? value.value : DetailHistory::GAP);
    }
}

void CTaskBarModernLayout::ClearHistory()
{
    GetStyleHistory().series.clear();
}

std::wstring CTaskBarModernLayout::GetMinimalInitial(const Group& group) const
{
    const std::wstring label = GetGroupLabel(group);
    for (wchar_t ch : label)
    {
        if (iswalnum(ch))
            return std::wstring(1, static_cast<wchar_t>(towupper(ch)));
    }
    return std::wstring();
}

float CTaskBarModernLayout::Pick(float normal, float tight) const
{
    const int level = m_settings.tighten_level;
    return (level <= 0 ? normal : (level == 1 ? (normal + tight) / 2.f : tight)) * m_sp.scale;
}

bool CTaskBarModernLayout::IsCellGroup(const Group& group) const
{
    if (!IsCellStyle(m_settings.style))
        return false;
    //The network and today's traffic keep their two lines of text (▲ over ▼) in every cell style
    return group.kind != GroupKind::NET && group.kind != GroupKind::TODAY;
}

void CTaskBarModernLayout::AddCellSecondaryRuns(const Group& group, bool sample, Line& line) const
{
    //What Tiles shows on its second line: a second sensor (ring settings), else the other items of the device
    //(temperature, frequency) and the RAM module temperature
    const RingGroupConfig* cfg = GetConfig(group);
    const bool sensor2 = (cfg != nullptr && !cfg->source2.empty() && cfg->source2 != L"none" && group.kind != GroupKind::TODAY);
    if (!sensor2)
    {
        AddSecondaryRuns(group, 1, sample, line);
        return;
    }
    RingGroupValue live;
    GetLiveValue(group, live);
    std::wstring text = (live.valid2 ? live.text2 : std::wstring(L"--"));
    if (sample)
        text = SampleNumber(live.valid2 ? live.text2 : std::wstring(L"000"), ROLE_SECONDARY);
    COLORREF color = GetUnitColor();
    if (live.valid2 && live.type2 == RingSensorKind::Temperature && IsReactive(group))
        color = GetTemperatureColor(live.value2);
    line.runs.push_back({ text, ROLE_SECONDARY, color, group.items.empty() ? -1 : static_cast<int>(group.items.front()) });
}

void CTaskBarModernLayout::BuildCell(const Group& group, bool sample, Cell& cell) const
{
    cell = Cell{};
    const int style = m_settings.style;
    const TextRole label_role = (style == TASKBAR_STYLE_GAUGE || style == TASKBAR_STYLE_COLUMNS) ? ROLE_LABEL_TINY : ROLE_LABEL_SMALL;
    const TextRole value_role = (style == TASKBAR_STYLE_GAUGE ? ROLE_GAUGE : ROLE_VALUE);
    TextRole secondary_role = ROLE_COUNT;       //Sparkline, Gauge, Meter: no room for a secondary value
    switch (style)
    {
    case TASKBAR_STYLE_BARS: secondary_role = ROLE_SECONDARY; break;
    case TASKBAR_STYLE_MINIMAL: secondary_role = ROLE_SECONDARY; break;
    case TASKBAR_STYLE_COLUMNS: secondary_role = ROLE_SMALL_SECONDARY; break;
    default: break;
    }

    //Label (Minimal has none; the mainboard drops it from tighten level NO_BOARD_LABEL_LEVEL on, as in the other styles)
    if (style != TASKBAR_STYLE_MINIMAL && (group.kind != GroupKind::BOARD || ShowsBoardLabel()))
    {
        const std::wstring label = GetGroupLabel(group);
        if (!label.empty())
            cell.label.runs.push_back({ label, label_role, GetLabelColor(group) });
    }

    if (group.custom || group.primary_sensor)
    {
        //FAN / SENSOR, or a built-in device whose value is a sensor: the ring engine's value and ring position
        RingGroupValue live;
        GetLiveValue(group, live);
        std::wstring number, unit;
        if (sample)
        {
            Group probe{ group };
            probe.custom = true;
            CustomSample(probe, number, unit);
        }
        else
        {
            number = live.valid ? live.number : std::wstring(L"--");
            unit = live.valid ? live.unit : std::wstring();
        }
        if (style == TASKBAR_STYLE_GAUGE && unit != L"%" && unit != L"°")
            unit.clear();       //inside the half circle: the number only ("1040" over "FAN")
        const COLORREF color = sample ? GetValueColor() : GetCustomValueColor(group, live);
        const int item = (group.custom || group.items.empty()) ? -1 : static_cast<int>(group.items.front());
        AddSensorValueRuns(number, unit, live.type, value_role, color, GetUnitColor(), item, cell.value);
        cell.level = (live.valid && live.percent >= 0.f) ? ClampLevel(live.percent) : -1.f;
    }
    else if (!group.items.empty())
    {
        //The primary value as Tiles shows it ("12" + "%", "44°", "4.8G", today's traffic), the "%" joined to the number
        Line primary;
        AddPrimaryRuns(group, sample, primary);
        for (Run run : primary.runs)
        {
            if (run.role == ROLE_VALUE)
                run.role = value_role;
            if (run.role == ROLE_UNIT && style == TASKBAR_STYLE_GAUGE)
            {
                run.role = ROLE_GAUGE_UNIT;
                run.gap_before = 0.5f * m_sp.scale;
            }
            cell.value.runs.push_back(run);
        }
        const DisplayItem item = group.items.front();
        if (IsUsageItem(item))
        {
            const int usage = GetUsageValue(item);
            cell.level = usage < 0 ? -1.f : ClampLevel(static_cast<float>(usage));
        }
        else if (IsTemperatureItem(item))
        {
            //A temperature: its position on 30-90 °C (1.0.1 polish P7: on 0-100 an idle 44 °C board read as a half-full bar)
            const float temperature = GetTemperatureValue(item);
            cell.level = temperature <= 0.f ? -1.f : (std::max)(1.f, ClampLevel((temperature - TEMP_LEVEL_LOW) * 100.f / (TEMP_LEVEL_HIGH - TEMP_LEVEL_LOW)));
        }
        else if (item == TDI_GPU_VRAM)
        {
            //Video memory alone in its group (GPU usage hidden): the share of dedicated memory in use
            cell.level = theApp.m_gpu_vram_usage < 0 ? -1.f : ClampLevel(static_cast<float>(theApp.m_gpu_vram_usage));
        }
        cell.graphic = (group.kind != GroupKind::TODAY);
    }

    if (secondary_role != ROLE_COUNT && !group.custom)
    {
        Line secondary;
        AddCellSecondaryRuns(group, sample, secondary);
        //Columns: the temperature sits beside the label; it stays under 100 C, so two digits are enough (Fahrenheit: three)
        const bool two_digits = (style == TASKBAR_STYLE_COLUMNS && sample && CRingEngine::ToDisplayTemperature(99.f) < 100.f);
        for (Run run : secondary.runs)
        {
            if (run.role == ROLE_SECONDARY)
                run.role = secondary_role;
            if (two_digits && run.item >= 0 && (IsTemperatureItem(static_cast<DisplayItem>(run.item)) || run.item == TDI_MEMORY) && !run.text.empty() && run.text.back() == L'\x00B0')
                run.text = SampleNumber(L"99", secondary_role) + L'\x00B0';
            cell.secondary.runs.push_back(run);
        }
    }
}

float CTaskBarModernLayout::LayoutCell(Group& group, float x)
{
    const int style = m_settings.style;
    const float s = m_sp.scale;
    const float height = static_cast<float>(m_settings.window_height);
    auto cap = [this](TextRole role) { return m_role_em[role] * m_cap_ratio; };
    for (int k = 0; k < 3; k++)
    {
        group.line_x[k] = x;
        group.line_w[k] = 0.f;
        group.cell_baseline[k] = 0.f;
    }
    group.cell_anchor = false;
    group.graphic_x = x;
    group.graphic_y = group.graphic_w = group.graphic_h = 0.f;
    group.text_x = x;
    group.text_w = 0.f;
    group.line_count = 0;

    if (style == TASKBAR_STYLE_MINIMAL)
    {
        //The dot, then the value over the secondary value (temperature), like a Classic column; one value: centred
        Cell cell;
        BuildCell(group, true, cell);
        const float dot = MINIMAL_DOT * s;
        //1.0.1 polish P3: the device's initial in its colour instead of a colour-only dot (colour-blind users)
        const std::wstring initial = GetMinimalInitial(group);
        const float mark_w = initial.empty() ? dot : (std::max)(dot, std::ceil(MeasureText(ROLE_LABEL_SMALL, initial)));
        const float text_x = std::round(x + mark_w + Pick(MINIMAL_DOT_GAP, MINIMAL_DOT_GAP_TIGHT));
        const float value_w = std::ceil(MeasureLine(cell.value));
        const float secondary_w = std::ceil(MeasureLine(cell.secondary));
        float block_top{}, block_bottom{};
        if (!cell.secondary.runs.empty())
        {
            const float cap1 = GetLineCap(cell.value);
            const float cap2 = GetLineCap(cell.secondary);
            const float top = (height - (cap1 + m_sp.line_gap + cap2)) / 2.f;
            group.cell_baseline[0] = std::round(top + cap1);
            group.cell_baseline[1] = std::round(top + cap1 + m_sp.line_gap + cap2);
            group.line_count = 2;
            block_top = group.cell_baseline[0] - cap1;
            block_bottom = group.cell_baseline[1];
        }
        else
        {
            group.cell_baseline[0] = std::round((height + GetLineCap(cell.value)) / 2.f);
            group.line_count = 1;
            block_top = group.cell_baseline[0] - GetLineCap(cell.value);
            block_bottom = group.cell_baseline[0];
        }
        //The dot centred on the block of text
        group.graphic_x = std::round(x);
        group.graphic_y = (block_top + block_bottom) / 2.f - dot / 2.f;
        group.graphic_w = mark_w;
        group.graphic_h = dot;
        group.text_x = text_x;
        group.text_w = (std::max)(value_w, secondary_w);
        for (int k = 0; k < 2; k++)
            group.line_x[k] = text_x;
        group.line_w[0] = group.text_w;
        return std::ceil(text_x + group.text_w);
    }

    Cell cell;
    BuildCell(group, true, cell);
    const float label_w = std::ceil(MeasureLine(cell.label));
    const float value_w = std::ceil(MeasureLine(cell.value));
    const float secondary_w = std::ceil(MeasureLine(cell.secondary));
    float right = x;
    switch (style)
    {
    case TASKBAR_STYLE_BARS:
    {
        //Refined v1.2: two columns. Left: the small label over the level bar; right: the value over the temperature.
        const float bar_w = (cell.graphic ? BARS_MIN_BAR * s : 0.f);
        const float col1_w = std::ceil((std::max)(label_w, bar_w));
        const float col_gap = (col1_w > 0.f ? std::round(5.f * s) : 0.f);
        const float col2_w = std::ceil((std::max)(value_w, secondary_w));
        const float bar_height = BARS_BAR_HEIGHT * s;
        //Left column, centred: label cap, the gap, the bar
        const float label_cap = (label_w > 0.f ? cap(ROLE_LABEL_SMALL) : 0.f);
        const float bar_gap = (label_w > 0.f && cell.graphic ? std::round(4.f * s) : 0.f);
        const float block1 = label_cap + bar_gap + (cell.graphic ? bar_height : 0.f);
        const float top1 = std::round((height - block1) / 2.f);
        group.cell_baseline[2] = top1 + label_cap;
        if (cell.graphic)
        {
            group.graphic_x = x;
            group.graphic_y = top1 + label_cap + bar_gap;
            group.graphic_w = col1_w;
            group.graphic_h = bar_height;
        }
        //Right column, centred: the value over the temperature (or the value alone)
        const float col2_x = x + col1_w + col_gap;
        const float cap_v = GetLineCap(cell.value);
        if (secondary_w > 0.f)
        {
            const float cap2 = GetLineCap(cell.secondary);
            const float top = (height - (cap_v + m_sp.line_gap + cap2)) / 2.f;
            group.cell_baseline[0] = std::round(top + cap_v);
            group.cell_baseline[1] = std::round(top + cap_v + m_sp.line_gap + cap2);
        }
        else
        {
            group.cell_baseline[0] = std::round((height + cap_v) / 2.f);
        }
        group.line_x[1] = col2_x;
        group.line_w[1] = col2_w;
        group.text_x = x;
        group.text_w = col1_w + col_gap + col2_w;
        right = col2_x + col2_w;
        break;
    }
    case TASKBAR_STYLE_SPARKLINE:
    {
        //The label over the value, the graph box beside them
        const float text_w = (std::max)(label_w, value_w);
        if (!cell.label.runs.empty())
        {
            const float cap1 = GetLineCap(cell.label);
            const float cap2 = GetLineCap(cell.value);
            const float top = (height - (cap1 + m_sp.line_gap + cap2)) / 2.f;
            group.cell_baseline[0] = std::round(top + cap1);
            group.cell_baseline[1] = std::round(top + cap1 + m_sp.line_gap + cap2);
        }
        else
        {
            group.cell_baseline[1] = std::round((height + GetLineCap(cell.value)) / 2.f);
        }
        group.line_w[0] = text_w;
        right = x + text_w;
        if (cell.graphic)
        {
            const float box_w = (m_settings.tighten_level >= MAX_TIGHTEN_LEVEL ? SPARK_BOX_WIDTH_TIGHT : SPARK_BOX_WIDTH) * s;
            const float box_h = (std::max)(1.f, (std::min)(std::round(SPARK_BOX_HEIGHT * s), height - 2.f * s));
            group.graphic_x = std::round(x + text_w + Pick(SPARK_TEXT_GAP, SPARK_TEXT_GAP_TIGHT));
            group.graphic_y = std::round((height - box_h) / 2.f);
            group.graphic_w = std::round(box_w);
            group.graphic_h = box_h;
            right = group.graphic_x + group.graphic_w;
        }
        group.text_w = text_w;
        break;
    }
    case TASKBAR_STYLE_GAUGE:
    {
        //Refined v1.2: an open arc (pi + 2 x GAUGE_OVERSWEEP), the value centred on the arc's centre, the label under it.
        //A low window: the label gap goes first, then the gauge shrinks.
        float gauge_w = (m_settings.tighten_level >= MAX_TIGHTEN_LEVEL ? GAUGE_WIDTH_TIGHT : GAUGE_WIDTH) * s;
        const float stroke = GAUGE_STROKE * s;
        const float depth = 1.f + std::sin(GAUGE_OVERSWEEP);        //the arc's height in radii (top to its lower ends)
        auto gauge_h_of = [&](float w) { return stroke + (w - stroke) / 2.f * depth; };
        const float label_cap = GetLineCap(cell.label);
        float label_gap = GAUGE_LABEL_GAP * s;
        const float available = height - 2.f * s;
        const float label_part = (label_w > 0.f ? label_gap + label_cap : 0.f);
        if (gauge_h_of(gauge_w) + label_part > available)
        {
            //Largest width whose height fits: h = stroke + (w - stroke) / 2 x depth
            const float fit_h = (std::max)(4.f * s, available - label_part);
            gauge_w = (std::max)(8.f * s, (fit_h - stroke) * 2.f / depth + stroke);
        }
        const float gauge_h = gauge_h_of(gauge_w);
        const float radius = (gauge_w - stroke) / 2.f;
        const float width = std::ceil((std::max)(gauge_w, (std::max)(label_w, cell.graphic ? 0.f : value_w)));
        const float block = gauge_h + label_part;
        const float top = std::round((height - block) / 2.f);
        const float cy = top + stroke / 2.f + radius;
        group.ring_cx = x + width / 2.f;
        group.ring_cy = cy;
        group.cell_anchor = true;
        group.graphic_x = group.ring_cx - gauge_w / 2.f;
        group.graphic_y = top;
        group.graphic_w = gauge_w;
        group.graphic_h = gauge_h;
        group.cell_baseline[1] = std::round(cy + GetLineCap(cell.value) / 2.f);     //the value centred on the arc's centre
        group.cell_baseline[0] = std::round(top + gauge_h + label_gap + label_cap);
        group.text_w = width;
        right = x + width;
        break;
    }
    case TASKBAR_STYLE_METER:
    {
        //The label and the value on one baseline, the segments under them
        //Refined v1.2: the segments span the whole "CPU 100%" row (at least METER_SEGMENT_WIDTH each)
        const float segment_gap = (m_settings.tighten_level >= MAX_TIGHTEN_LEVEL ? METER_SEGMENT_GAP_TIGHT : METER_SEGMENT_GAP);
        const float min_meter_w = std::round((METER_SEGMENTS * METER_SEGMENT_WIDTH + (METER_SEGMENTS - 1) * segment_gap) * s);
        const float label_gap = (label_w > 0.f ? std::round(METER_LABEL_GAP * s) : 0.f);
        const float row_w = label_w + label_gap + value_w;
        const float width = std::ceil((std::max)(cell.graphic ? min_meter_w : 0.f, row_w));
        const float meter_w = width;
        const float text_cap = cap(ROLE_VALUE);
        const float gap = std::round(METER_ROW_GAP * s);
        const float segment_h = (std::max)(1.f, std::round(METER_SEGMENT_HEIGHT * s));
        const float block = text_cap + (cell.graphic ? gap + segment_h : 0.f);
        const float baseline = std::round((height - block) / 2.f + text_cap);
        group.cell_baseline[0] = baseline;
        group.line_x[0] = x;
        group.line_x[1] = x + label_w + label_gap;
        if (cell.graphic)
        {
            group.graphic_y = baseline + gap;
            group.graphic_w = meter_w;
            group.graphic_h = segment_h;
        }
        group.text_w = width;
        right = x + width;
        break;
    }
    case TASKBAR_STYLE_COLUMNS:
    {
        //Refined v1.2: the vertical track, then "CPU 52°" (label + temperature on one row) over the value
        const float track_w = std::round(COLUMN_TRACK_WIDTH * s);
        const float track_h = (std::max)(1.f, (std::min)(std::round(COLUMN_TRACK_HEIGHT * s), height - 2.f * s));
        float text_x = x;
        if (cell.graphic)
        {
            group.graphic_x = std::round(x);
            group.graphic_y = std::round((height - track_h) / 2.f);
            group.graphic_w = track_w;
            group.graphic_h = track_h;
            text_x = std::round(x + track_w + Pick(COLUMN_TEXT_GAP, COLUMN_TEXT_GAP_TIGHT));
        }
        const bool has_label = !cell.label.runs.empty();
        const bool has_temp = !cell.secondary.runs.empty();
        const float temp_gap = (has_label && has_temp ? std::round(COLUMN_TEMP_GAP * s) : 0.f);
        const float row1_w = label_w + temp_gap + (has_temp ? secondary_w : 0.f);
        const float cap1 = (std::max)(has_label ? GetLineCap(cell.label) : 0.f, has_temp ? GetLineCap(cell.secondary) : 0.f);
        const float cap2 = GetLineCap(cell.value);
        if (cap1 > 0.f)
        {
            float gap = COLUMN_LINE_GAP_1 * s;
            if (cap1 + gap + cap2 > height - 2.f * s)
                gap = s;
            const float top = (height - (cap1 + gap + cap2)) / 2.f;
            group.cell_baseline[0] = std::round(top + cap1);
            group.cell_baseline[1] = std::round(top + cap1 + gap + cap2);
        }
        else
        {
            group.cell_baseline[1] = std::round((height + cap2) / 2.f);
        }
        group.cell_baseline[2] = group.cell_baseline[0];
        group.line_count = has_temp ? 3 : 2;
        const float text_w = (std::max)(row1_w, value_w);
        group.line_x[0] = group.line_x[1] = text_x;
        group.line_x[2] = text_x + label_w + temp_gap;      //the temperature beside the label (sample width: it never moves)
        group.line_w[0] = text_w;
        group.text_x = text_x;
        group.text_w = text_w;
        right = text_x + text_w;
        break;
    }
    default:
        break;
    }
    return std::ceil(right);
}

int CTaskBarModernLayout::GetCellHistory(const Group& group, std::vector<float>& values) const
{
    values.clear();
    float current = DetailHistory::GAP;
    if (group.custom)
    {
        RingGroupValue live;
        if (group.config >= 0 && CRingEngine::Instance().GetGroupValue(group.config, live, true))
        {
            values = live.history.values;
            if (live.valid)
                current = live.value;
        }
    }
    else if (!group.items.empty())
    {
        int key = static_cast<int>(group.items.front());
        if (group.primary_sensor)
        {
            key = HISTORY_SENSOR_KEY + group.config;
            RingGroupValue live;
            if (GetLiveValue(group, live) && live.valid)
                current = live.value;
        }
        else
        {
            current = HistoryValue(group.items.front());
        }
        const auto& series = GetStyleHistory().series;
        auto iter = series.find(key);
        if (iter != series.end())
            values.assign(iter->second.begin(), iter->second.end());
    }
    const size_t capacity = HistoryCapacity();
    if (values.size() > capacity)
        values.erase(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(values.size() - capacity));
    const size_t valid = static_cast<size_t>(std::count_if(values.begin(), values.end(), [](float v) { return !DetailHistory::IsGap(v); }));
    if (valid >= 2)
        return 2;
    //No history yet: a flat line at the current reading (nothing without one)
    if (DetailHistory::IsGap(current))
    {
        values.clear();
        return 0;
    }
    values.assign(1, current);
    return 1;
}

ID2D1PathGeometry* CTaskBarModernLayout::GetHalfArcGeometry(float radius, int permille)
{
    //From the left end (9 o'clock) clockwise over the top, centred on (0, 0); 1000 = the whole half circle
    permille = (std::max)(0, (std::min)(permille, 1000));
    const int key = static_cast<int>(std::lround(radius * 100.f)) * 10000 + permille;
    auto iter = m_half_arc_cache.find(key);
    if (iter != m_half_arc_cache.end())
        return iter->second.Get();
    if (m_half_arc_cache.size() > ARC_CACHE_LIMIT)
        m_half_arc_cache.clear();
    //Refined v1.2: the arc starts GAUGE_OVERSWEEP below the left end and sweeps pi + 2 x GAUGE_OVERSWEEP clockwise
    const float start = 3.14159265358979f - GAUGE_OVERSWEEP;
    const float sweep = static_cast<float>(permille) / 1000.f * (3.14159265358979f + 2.f * GAUGE_OVERSWEEP);
    const float end = start + sweep;
    auto p_geometry = BuildPath(m_p_factory.Get(), [&](ID2D1GeometrySink* sink)
        {
            sink->BeginFigure(D2D1::Point2F(radius * std::cos(start), radius * std::sin(start)), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(radius * std::cos(end), radius * std::sin(end)), D2D1::SizeF(radius, radius), 0.f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE, sweep > 3.14159265358979f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
        });
    auto* p_raw = p_geometry.Get();
    m_half_arc_cache[key] = std::move(p_geometry);
    return p_raw;
}

void CTaskBarModernLayout::DrawLevelBar(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const D2D1_RECT_F& rect, COLORREF color, float level, bool vertical)
{
    //A rounded track in the device colour (the ring track alpha), filled to the level; any reading at all shows at least
    //a full round end
    const float w = rect.right - rect.left, h = rect.bottom - rect.top;
    if (w <= 0.f || h <= 0.f)
        return;
    const float thickness = vertical ? w : h;
    const float radius = thickness / 2.f;
    dc->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), drawer.GetSolidBrush(color, RING_TRACK_ALPHA));
    if (level <= 0.f)
        return;
    D2D1_RECT_F fill{ rect };
    if (vertical)
        fill.top = rect.bottom - (std::min)(h, (std::max)(thickness, h * level / 100.f));
    else
        fill.right = rect.left + (std::min)(w, (std::max)(thickness, w * level / 100.f));
    dc->FillRoundedRectangle(D2D1::RoundedRect(fill, radius, radius), drawer.GetSolidBrush(color, 255));
}

void CTaskBarModernLayout::DrawSparkline(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, COLORREF color, float level)
{
    (void)level;
    const float s = m_sp.scale;
    const D2D1_RECT_F box{ group.graphic_x, group.graphic_y, group.graphic_x + group.graphic_w, group.graphic_y + group.graphic_h };
    const float radius = SPARK_BOX_RADIUS * s;
    const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(box, radius, radius);
    //No box (1.0.1 polish P6: solid boxes looked heavy next to the Windows icons): a baseline hairline, the line,
    //and an area that fades out towards the baseline
    {
        const float hair = (std::max)(1.f, std::round(s));
        dc->FillRectangle(D2D1::RectF(box.left, box.bottom - hair, box.right, box.bottom), drawer.GetSolidBrush(color, SPARK_BASELINE_ALPHA));
    }

    std::vector<float> values;
    const int kind = GetCellHistory(group, values);
    if (kind == 0)
        return;
    //Auto-scaled: the top is max(10, the peak x 1.3), so small values still draw a visible line
    float peak = 0.f;
    for (float v : values)
    {
        if (!DetailHistory::IsGap(v))
            peak = (std::max)(peak, v);
    }
    const float top_value = (std::max)(SPARK_MIN_SCALE, peak * SPARK_HEADROOM);
    const float stroke = SPARK_STROKE * s;
    const float plot_top = box.top + stroke * 1.5f;
    const float plot_bottom = box.bottom - stroke * 0.5f;
    auto y_of = [&](float v) { return plot_bottom - (std::max)(0.f, (std::min)(1.f, v / top_value)) * (plot_bottom - plot_top); };
    //The newest sample at the right edge, 60 seconds across the box (a short history covers its right part only)
    const size_t capacity = HistoryCapacity();
    const float step = (box.right - box.left) / static_cast<float>(capacity - 1);
    const size_t count = values.size();
    auto x_of = [&](size_t i) { return box.right - static_cast<float>(count - 1 - i) * step; };

    ComPtr<ID2D1PathGeometry> p_area{}, p_line{};
    if (FAILED(m_p_factory->CreatePathGeometry(&p_area)) || FAILED(m_p_factory->CreatePathGeometry(&p_line)))
        return;
    ComPtr<ID2D1GeometrySink> area_sink{}, line_sink{};
    if (FAILED(p_area->Open(&area_sink)) || FAILED(p_line->Open(&line_sink)))
        return;
    if (kind == 1)
    {
        //No history yet: a flat line across the box at the current reading
        const float y = y_of(values.front());
        area_sink->BeginFigure(D2D1::Point2F(box.left, box.bottom), D2D1_FIGURE_BEGIN_FILLED);
        area_sink->AddLine(D2D1::Point2F(box.left, y));
        area_sink->AddLine(D2D1::Point2F(box.right, y));
        area_sink->AddLine(D2D1::Point2F(box.right, box.bottom));
        area_sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        line_sink->BeginFigure(D2D1::Point2F(box.left, y), D2D1_FIGURE_BEGIN_HOLLOW);
        line_sink->AddLine(D2D1::Point2F(box.right, y));
        line_sink->EndFigure(D2D1_FIGURE_END_OPEN);
    }
    else
    {
        //One figure per run of samples with a reading: a missing reading leaves a gap
        size_t i = 0;
        while (i < count)
        {
            if (DetailHistory::IsGap(values[i]))
            {
                i++;
                continue;
            }
            size_t end = i;
            while (end + 1 < count && !DetailHistory::IsGap(values[end + 1]))
                end++;
            if (end > i)
            {
                area_sink->BeginFigure(D2D1::Point2F(x_of(i), box.bottom), D2D1_FIGURE_BEGIN_FILLED);
                line_sink->BeginFigure(D2D1::Point2F(x_of(i), y_of(values[i])), D2D1_FIGURE_BEGIN_HOLLOW);
                for (size_t k = i; k <= end; k++)
                {
                    const D2D1_POINT_2F point = D2D1::Point2F(x_of(k), y_of(values[k]));
                    area_sink->AddLine(point);
                    if (k > i)
                        line_sink->AddLine(point);
                }
                area_sink->AddLine(D2D1::Point2F(x_of(end), box.bottom));
                area_sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                line_sink->EndFigure(D2D1_FIGURE_END_OPEN);
            }
            i = end + 1;
        }
    }
    if (FAILED(area_sink->Close()) || FAILED(line_sink->Close()))
        return;
    //Clipped to the rounded box
    ComPtr<ID2D1RoundedRectangleGeometry> p_clip{};
    if (FAILED(m_p_factory->CreateRoundedRectangleGeometry(rounded, &p_clip)))
        return;
    dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), p_clip.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE), nullptr);
    {
        const D2D1_COLOR_F c{ GetRValue(color) / 255.f, GetGValue(color) / 255.f, GetBValue(color) / 255.f, 1.f };
        D2D1_GRADIENT_STOP stops[2]{ { 0.f, { c.r, c.g, c.b, SPARK_AREA_TOP_ALPHA / 255.f } }, { 1.f, { c.r, c.g, c.b, 0.f } } };
        ComPtr<ID2D1GradientStopCollection> p_stops{};
        ComPtr<ID2D1LinearGradientBrush> p_fade{};
        if (SUCCEEDED(dc->CreateGradientStopCollection(stops, 2, &p_stops))
            && SUCCEEDED(dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.f, plot_top), D2D1::Point2F(0.f, box.bottom)), p_stops.Get(), &p_fade)))
            dc->FillGeometry(p_area.Get(), p_fade.Get());
        else
            dc->FillGeometry(p_area.Get(), drawer.GetSolidBrush(color, SPARK_AREA_ALPHA));
    }
    dc->DrawGeometry(p_line.Get(), drawer.GetSolidBrush(color, 255), stroke, m_p_round_stroke.Get());
    dc->PopLayer();
}

void CTaskBarModernLayout::DrawGauge(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, COLORREF color, float level)
{
    //Built in logical units around the gauge centre and scaled, like the rings: the track, then the arc to the level
    const float scale = m_sp.scale;
    const float radius = (group.graphic_w / scale - GAUGE_STROKE) / 2.f;
    if (radius <= 0.f)
        return;
    D2D1_MATRIX_3X2_F base{};
    dc->GetTransform(&base);
    dc->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(group.ring_cx, group.ring_cy) * D2D1::Matrix3x2F::ReinterpretBaseType(&base)[0]);
    ID2D1PathGeometry* p_track = GetHalfArcGeometry(radius, 1000);
    if (p_track != nullptr)
        dc->DrawGeometry(p_track, drawer.GetSolidBrush(color, RING_TRACK_ALPHA), GAUGE_STROKE, m_p_round_stroke.Get());
    if (level > 0.f)
    {
        //Any reading at all shows a short stub
        const int permille = (std::max)(10, static_cast<int>(std::lround(level * 10.f)));
        ID2D1PathGeometry* p_arc = GetHalfArcGeometry(radius, permille);
        if (p_arc != nullptr)
            dc->DrawGeometry(p_arc, drawer.GetSolidBrush(color, 255), GAUGE_STROKE, m_p_round_stroke.Get());
    }
    dc->SetTransform(base);
}

void CTaskBarModernLayout::DrawCell(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group)
{
    const int style = m_settings.style;
    const float s = m_sp.scale;
    if (!group.cell)
    {
        //The network and today's traffic: their lines of text, as in Tiles without the tile
        Line lines[2];
        const int line_count = BuildLines(group, false, lines, nullptr);
        for (int l = 0; l < line_count && l < 2; l++)
            DrawLine(dc, drawer, group, lines[l], group.baseline[l]);
        return;
    }
    Cell cell;
    BuildCell(group, false, cell);
    const COLORREF accent = GetAccentColor(group);
    const D2D1_RECT_F graphic{ group.graphic_x, group.graphic_y, group.graphic_x + group.graphic_w, group.graphic_y + group.graphic_h };
    const bool has_graphic = cell.graphic && group.graphic_w > 0.f && group.graphic_h > 0.f;
    auto draw_right_aligned = [&](const Line& line, float right, float baseline)
    {
        const float width = MeasureLine(line);
        DrawLineAt(dc, drawer, group, line, right - width, width, baseline);
    };
    auto draw_centred = [&](const Line& line, float centre, float baseline)
    {
        const float width = MeasureLine(line);
        DrawLineAt(dc, drawer, group, line, centre - width / 2.f, width, baseline);
    };

    switch (style)
    {
    case TASKBAR_STYLE_MINIMAL:
    {
        const std::wstring initial = GetMinimalInitial(group);
        if (!initial.empty())
        {
            Line mark;
            mark.runs.push_back({ initial, ROLE_LABEL_SMALL, accent });
            const float cy = group.graphic_y + group.graphic_h / 2.f;
            const float width = MeasureLine(mark);
            DrawLineAt(dc, drawer, group, mark, group.graphic_x + (group.graphic_w - width) / 2.f, width, std::round(cy + GetLineCap(mark) / 2.f));
        }
        else
        {
            const float r = group.graphic_h / 2.f;
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(group.graphic_x + group.graphic_w / 2.f, group.graphic_y + r), r, r), drawer.GetSolidBrush(accent, 255));
        }
        DrawLineAt(dc, drawer, group, cell.value, group.text_x, group.text_w, group.cell_baseline[0]);
        if (!cell.secondary.runs.empty() && group.line_count >= 2)
            DrawLineAt(dc, drawer, group, cell.secondary, group.text_x, group.text_w, group.cell_baseline[1]);
        break;
    }
    case TASKBAR_STYLE_BARS:
    {
        if (!cell.label.runs.empty())
            DrawLineAt(dc, drawer, group, cell.label, group.text_x, 0.f, group.cell_baseline[2]);
        DrawLineAt(dc, drawer, group, cell.value, group.line_x[1], 0.f, group.cell_baseline[0]);
        if (!cell.secondary.runs.empty())
            DrawLineAt(dc, drawer, group, cell.secondary, group.line_x[1], 0.f, group.cell_baseline[1]);
        if (has_graphic)
            DrawLevelBar(dc, drawer, graphic, accent, cell.level, false);
        break;
    }
    case TASKBAR_STYLE_SPARKLINE:
    {
        if (!cell.label.runs.empty())
            DrawLineAt(dc, drawer, group, cell.label, group.text_x, group.text_w, group.cell_baseline[0]);
        DrawLineAt(dc, drawer, group, cell.value, group.text_x, group.text_w, group.cell_baseline[1]);
        if (has_graphic)
            DrawSparkline(dc, drawer, group, accent, cell.level);
        break;
    }
    case TASKBAR_STYLE_GAUGE:
    {
        if (has_graphic)
            DrawGauge(dc, drawer, group, accent, cell.level);
        if (!cell.label.runs.empty())
            draw_centred(cell.label, group.ring_cx, group.cell_baseline[0]);
        //The value inside the half circle; a wide one (a sensor) is shrunk to fit around its centre
        const float width = MeasureLine(cell.value);
        const float inner = group.graphic_w - 2.f * GAUGE_STROKE * s;
        const float fit = (has_graphic && width > 0.f) ? (std::min)(1.f, inner * GAUGE_TEXT_FIT / width) : 1.f;
        const float baseline = group.cell_baseline[1];
        if (fit < 1.f)
        {
            D2D1_MATRIX_3X2_F base{};
            dc->GetTransform(&base);
            dc->SetTransform(D2D1::Matrix3x2F::Scale(fit, fit, D2D1::Point2F(group.ring_cx, baseline)) * D2D1::Matrix3x2F::ReinterpretBaseType(&base)[0]);
            draw_centred(cell.value, group.ring_cx, baseline);
            dc->SetTransform(base);
        }
        else
        {
            draw_centred(cell.value, group.ring_cx, baseline);
        }
        break;
    }
    case TASKBAR_STYLE_METER:
    {
        const float baseline = group.cell_baseline[0];
        if (!cell.label.runs.empty())
            DrawLineAt(dc, drawer, group, cell.label, group.line_x[0], 0.f, baseline);
        DrawLineAt(dc, drawer, group, cell.value, group.line_x[1], 0.f, baseline);
        if (has_graphic)
        {
            //Lit segments: one per 100 / METER_SEGMENTS %, at least one for any reading; the segments fill the cell width
            const float per_segment = 100.f / static_cast<float>(METER_SEGMENTS);
            const int lit = cell.level > 0.f ? (std::min)(METER_SEGMENTS, (std::max)(1, static_cast<int>(std::lround(cell.level / per_segment)))) : 0;
            const float gap = (m_settings.tighten_level >= MAX_TIGHTEN_LEVEL ? METER_SEGMENT_GAP_TIGHT : METER_SEGMENT_GAP) * s;
            const float segment_w = (std::max)(1.f, (group.graphic_w - gap * static_cast<float>(METER_SEGMENTS - 1)) / static_cast<float>(METER_SEGMENTS));
            const float radius = METER_SEGMENT_RADIUS * s;
            for (int i = 0; i < METER_SEGMENTS; i++)
            {
                const float left = group.graphic_x + (segment_w + gap) * static_cast<float>(i);
                const D2D1_RECT_F segment{ left, graphic.top, left + segment_w, graphic.bottom };
                const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(segment, radius, radius);
                //GetSolidBrush hands out one shared brush: set its colour right before each fill
                if (i < lit)
                    dc->FillRoundedRectangle(rounded, drawer.GetSolidBrush(accent, 255));
                else
                    dc->FillRoundedRectangle(rounded, drawer.GetSolidBrush(accent, RING_TRACK_ALPHA));
            }
        }
        break;
    }
    case TASKBAR_STYLE_COLUMNS:
    {
        if (has_graphic)
            DrawLevelBar(dc, drawer, graphic, accent, cell.level, true);
        if (!cell.label.runs.empty())
            DrawLineAt(dc, drawer, group, cell.label, group.text_x, group.text_w, group.cell_baseline[0]);
        DrawLineAt(dc, drawer, group, cell.value, group.text_x, group.text_w, group.cell_baseline[1]);
        if (!cell.secondary.runs.empty() && group.line_count >= 3)
            DrawLineAt(dc, drawer, group, cell.secondary, group.line_x[2], 0.f, group.cell_baseline[2]);
        break;
    }
    default:
        break;
    }
}

/////////////////////////////////////////////////////////////////////////////
// Speed ring scale (shared with the detail flyout)

int CheckitNetSpeedPercent(unsigned __int64 speed, ULONG64 link_bps)
{
    //A straight percentage of the connection's full speed: the user's setting ([task_bar] net_ring_full_scale, bytes/s),
    //else the link speed of the counted interface(s), else 1 Gbit/s. Any traffic at all shows at least a sliver.
    double full = static_cast<double>(theApp.m_taskbar_data.net_ring_full_scale);
    if (full <= 0.0)
        full = (link_bps > 0 ? static_cast<double>(link_bps) / 8.0 : NET_RING_DEFAULT_FULL);
    if (speed == 0 || full <= 0.0)
        return 0;
    const double percent = 100.0 * static_cast<double>(speed) / full;
    return (std::max)(1, static_cast<int>(std::lround((std::min)(100.0, percent))));
}
