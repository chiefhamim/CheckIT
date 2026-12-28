#pragma once
#include <functional>
#include <unordered_map>
#include <wrl/client.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include "DisplayItem.h"
#include "DetailData.h"
#include "CheckitRings.h"

class CTaskBarDlgDrawCommon;

// Non-classic taskbar window styles: "Tiles", "Rings", "Capsule" and the cell styles "Bars", "Sparkline", "Minimal",
// "Gauge", "Meter", "Columns" (TaskbarStyle in CommonData.h).
// The displayed built-in items are grouped by device (CPU, GPU, RAM, network, disk, mainboard, today's traffic) and
// drawn with Direct2D / DirectWrite. CTaskBarDlg computes the classic layout first, then this class positions the
// groups and returns the width they need. Text is measured with the same DirectWrite formats that draw it, using
// worst-case samples, so no value is ever clipped.
class CTaskBarModernLayout
{
public:
    struct Settings
    {
        int style{};                // a TaskbarStyle other than TASKBAR_STYLE_CLASSIC
        UINT dpi{ 96 };
        int window_height{};        // px
        float font_em{ 12.f };      // em size of the taskbar font in px (abs(lfHeight) of the GDI font)
        CString font_name;
        bool light{};               // light taskbar: light variant of the palette
        int tighten_level{};        // 0: normal spacing; 1: gaps and padding halfway to tight; 2: tight; 3: also without the mainboard label; 4: also smaller rings
        unsigned long long drop_groups{};   // bit i: group i (in the order they are built) is left out, for want of room beside the taskbar buttons
        bool laptop_mode{};
        unsigned int laptop_items{ TaskBarSettingData::LAPTOP_ITEM_ALL };
    };
    static constexpr int MAX_TIGHTEN_LEVEL = 4;
    static constexpr int NO_BOARD_LABEL_LEVEL = 3;  // from this level on the mainboard ring has no label
    // Hard width rule: no style is ever wider than the classic layout of the same items + 10 % (lite build: + 25 %; FAN / SENSOR groups add their
    // own width, see CheckitRings.h), nor wider than the room beside the taskbar buttons (CTaskBarDlg::GetAvailableWidth).
    // A style that does not fit even at the last tighten level falls back to Classic.
    // 10 % (was 8 % up to 1.1) leaves room for the Figma "Premium pass v1.2" 6 px ring-to-text gap in Rings.
    // The lite build (1.0.6): 25 %. Without the temperature columns its classic layout is much narrower (210 px at 96 DPI
    // for network, CPU, GPU and memory), so 10 % left Rings, Capsule, Bars and Meter no room for the fourth reading (Rings
    // needs 249 px there, up to 24.3 % over classic across the render test's DPIs and data sets).
#ifdef WITHOUT_TEMPERATURE
    static constexpr int WIDTH_ALLOWANCE_PERCENT = 25;
#else
    static constexpr int WIDTH_ALLOWANCE_PERCENT = 10;
#endif
    static int GetWidthAllowancePercent(int style) { (void)style; return WIDTH_ALLOWANCE_PERCENT; }
    // round(classic x (100 + allowance) / 100)
    static int GetMaxWidth(int classic_width, int dpi = 96, int style = -1)
    {
        (void)dpi;
        return (classic_width * (100 + GetWidthAllowancePercent(style)) + 50) / 100;
    }
    // Bars, Sparkline, Minimal, Gauge, Meter, Columns: one cell per device (label, value and a level graphic)
    static bool IsCellStyle(int style) { return style >= TASKBAR_STYLE_BARS && style < TASKBAR_STYLE_COUNT; }

    // Sparkline style: the recent values of every reading, one sample per monitor tick (CTaskBarDlg::AddSparklineSample),
    // whatever the style is, so the graphs are full as soon as the style is chosen. FAN / SENSOR groups use the history
    // CRingEngine keeps for them. UI thread.
    static void RecordHistory();
    static void ClearHistory();     // render test

    // Lay out the built-in items of `items` (the displayed items in display order; plugin items are skipped), starting at x.
    // Returns the x after the last group (x itself when there is no group), or -1 when DirectWrite is not available.
    // item_rects gets, for each built-in item, the region the item is drawn in (hit test, tooltips, UI Automation).
    int Layout(const Settings& settings, const std::vector<CommonDisplayItem>& items, int x, std::map<CommonDisplayItem, CRect>& item_rects);

    bool HasGroups() const { return !m_groups.empty(); }
    int GetGroupGap() const;            // px between two groups (also used before the plugin items)
    // px the FAN / SENSOR groups of the last layout take (with their gaps): they have no classic counterpart, so the
    // width allowance grows by this much (see the width rule in CheckitRings.h)
    int GetAddedWidth() const { return static_cast<int>(std::ceil(m_added_width)); }
    // The groups of the last layout as built, before Settings::drop_groups left any out: how many, which is the network
    int GetBuiltGroupCount() const { return static_cast<int>(m_built_net.size()); }
    bool IsBuiltNetGroup(int index) const { return index >= 0 && index < static_cast<int>(m_built_net.size()) && m_built_net[index] != 0; }
    int GetDroppedGroups() const { return m_dropped_groups; }
    // The "+N" chip, in window pixels (empty: none)
    CRect GetMoreChipRect() const { return m_more_w > 0.f ? CRect(static_cast<int>(m_more_x), 0, static_cast<int>(std::ceil(m_more_x + m_more_w)), m_settings.window_height) : CRect(); }
    bool IsLight() const { return m_settings.light; }
    static const wchar_t* GetStyleName(int style);      // "Tiles", "Rings", "Capsule", "Bars"... (for the log)

    // Draws the background series of the network speed into rect (it is already clipped to the group shape)
    using SparklineDrawer = std::function<void(const CRect& rect, BYTE fill_alpha, BYTE stroke_alpha)>;
    void Draw(CTaskBarDlgDrawCommon& drawer, const SparklineDrawer& draw_sparkline);

    // Details flyout: the device group under point (window px) of the last layout. group_rect gets the group's
    // region (full window height), anchor the centre of its ring (or of the group when it has no ring).
    // The disk group has no details (false); the "today" traffic group opens the network details.
    // group_index: the group's index in the ring settings (CRingEngine), -1 when the settings are derived.
    bool HitTestDevice(CPoint point, DetailDevice& device, CRect& group_rect, CPoint& anchor, int* group_index = nullptr) const;
    // The first group that opens `device`'s details (FAN / SENSOR: the group with ring settings index `group_index`,
    // or the first one when it is -1): its anchor as HitTestDevice gives it (client px). False: no such group is shown.
    bool FindDevice(DetailDevice device, int group_index, CPoint& anchor) const;

    // FAN / SENSOR groups of the last layout (they have no display items, so UI Automation lists them from here)
    struct CustomGroupInfo
    {
        int config{ -1 };       // index in the ring settings (CRingEngine::GetGroupValue)
        CRect rect;             // window px, full window height
        std::wstring label;     // the label the group shows
    };
    void GetCustomGroups(std::vector<CustomGroupInfo>& groups) const;

    // Colour scales of the modern styles, shared with the details flyout (light: the light-taskbar variant)
    static COLORREF UsageColor(int usage, bool light);                  // mint (idle) - yellow - orange - red (busy); <0: the value colour
    static COLORREF RamUsageColor(int usage, bool light);               // RAM scale: yellow >= 75 %, orange >= 85 %, red >= 95 %
    static COLORREF TemperatureColor(float temperature, bool light);    // teal (cool) - green - yellow - orange - red (hot); <=0: the unit grey
    static COLORREF HeatRingColor(float temperature, bool light);       // the board violet while cool, then the temperature scale
    static COLORREF LabelTint(COLORREF accent, bool light);             // soft group label tint of a device colour
    static COLORREF BoardColor(bool light);                             // mainboard violet
    static COLORREF UnitColor(bool light);                              // neutral grey of units and missing readings
    // A user colour made readable on the taskbar: darkened (light) or lightened (dark), hue kept, until its WCAG contrast
    // against the taskbar reaches min_ratio; a colour that already passes is returned as it is
    static COLORREF ReadableColor(COLORREF color, bool light, float min_ratio);
    static constexpr float TEXT_CONTRAST = 4.5f;        // WCAG AA, normal text
    static constexpr float GRAPHIC_CONTRAST = 3.f;      // WCAG AA, graphics (rings, icons)

private:
    enum class GroupKind { CPU, GPU, RAM, NET, DISK, BOARD, TODAY, FAN, SENSOR };
    enum TextRole
    {
        ROLE_VALUE,         // primary values, network speeds, ring labels: full size, semibold, tabular digits
        ROLE_UNIT,          // units: smaller, regular
        ROLE_SECONDARY,     // secondary values (temperature, frequency): smaller, regular, tabular digits
        ROLE_LABEL_SMALL,   // labels on the second line ("RAM", "MB"): smaller, semibold
        ROLE_RING,          // usage number inside a ring (Rings style): semibold, tabular digits
        ROLE_LARGE,         // Minimal: the values, a little larger than ROLE_VALUE, semibold, tabular digits
        ROLE_LARGE_SECONDARY,   // Minimal: temperatures and units beside them, regular, tabular digits
        ROLE_GAUGE,         // Gauge: the value inside the half circle, semibold, tabular digits
        ROLE_SMALL_SECONDARY,   // Columns: the temperature under the value, small, regular, tabular digits
        ROLE_GAUGE_UNIT,    // Gauge: the unit beside the value inside the arc, regular
        ROLE_LABEL_TINY,    // Gauge, Columns: the small label (as large as a unit), semibold
        ROLE_COUNT
    };
    enum IconKind { ICON_NONE, ICON_CHIP, ICON_CARD, ICON_STICK, ICON_DRIVE, ICON_THERMOMETER, ICON_FAN, ICON_BOLT, ICON_COUNT };
    enum NetMark { MARK_UP, MARK_DOWN, MARK_TOTAL, MARK_COUNT };       // direction marks inside the speed ring

    struct Run
    {
        std::wstring text;
        TextRole role{};
        COLORREF color{};
        int item{ -1 };             // DisplayItem the run shows, or -1 (labels, separators, arrows)
        float gap_before{};         // px
        float box{};                // px: the text is right-aligned in a box this wide (0: the run is as wide as its text)
    };
    struct Line
    {
        std::vector<Run> runs;
        size_t right_from{ SIZE_MAX };  // runs from this index on are right-aligned in the text column
    };
    struct Group
    {
        GroupKind kind{};
        std::vector<DisplayItem> items;     // shown items in canonical order; items[0] is the primary
        bool ring{};                        // ring gauge: the primary is a usage percentage (Tiles, Rings), or temp_ring
        bool temp_ring{};                   // Rings: the ring is a temperature gauge (mainboard): arc = temperature (0-100 °C), heat colour, a thermometer inside
        bool net_ring{};                    // Rings: the network speed ring: one arc per speed (outer: line 1, inner: line 2), against its recent peak
        bool memory_temperature{};          // RAM: a module temperature sensor exists: shown as a secondary value
        IconKind icon{};                    // Capsule icon
        // Ring model (CheckitRings.h)
        int config{ -1 };                   // index of the group in m_rings, -1: no ring settings (derived, the pre-ring-model layout)
        bool custom{};                      // FAN / SENSOR: no display items, the value comes from CRingEngine
        bool primary_sensor{};              // a built-in group whose primary value is a sensor (RingGroupConfig::sources)
        IconKind ring_icon{};               // custom group, Rings: the icon inside the ring (ICON_NONE: the number, or nothing)
        bool ring_number{};                 // custom group, Rings: the value number inside the ring (load-like sensors)
        RingSensorKind sensor_type{ RingSensorKind::Other };       // custom group: the type of its value (as of the layout)
        // Cell styles (Bars ... Columns): a device cell (BuildCell) rather than lines of text (network, today's traffic)
        bool cell{};
        bool cell_anchor{};                 // the details flyout anchors at ring_cx (the gauge centre)
        float graphic_x{}, graphic_y{}, graphic_w{}, graphic_h{};      // the level bar, graph box, gauge, meter or track
        float line_x[3]{}, line_w[3]{};     // x and width of each text line of the cell
        float cell_baseline[3]{};
        // Geometry in px (window coordinates)
        float left{}, right{};
        float ring_cx{}, ring_cy{};
        float icon_x{}, icon_y{};
        float text_x{}, text_w{};
        int line_count{};
        float baseline[2]{};
    };
    struct Spacing                          // px, resolved for the style, the tighten level and the DPI
    {
        float scale{ 1.f };
        float tile_pad_left{}, tile_pad_right{}, tile_radius{}, tile_inset{};
        float ring_diameter{}, ring_stroke{}, ring_gap{};
        float net_ring_gap{};               // between the speed ring and its right-aligned number column
        float icon_size{}, icon_gap{};
        float group_gap{};
        float capsule_pad{}, divider_margin{}, divider_width{};
        float line_gap{};                   // between the cap height of line 1 and the cap height of line 2
        float split_gap{};                  // minimum gap between the left part and the right-aligned part of a line
        float border_width{};
    };
    struct TextEntry
    {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        float width{};
        float baseline{};
    };

    // Cell styles: the parts of a device cell
    struct Cell
    {
        Line label;                         // the group label (no runs: none)
        Line value;                         // the primary value
        Line secondary;                     // temperature, frequency, a second sensor (no runs: none)
        float level{ -1.f };                // 0-100 position of the level graphic; < 0: no reading (an empty track)
        bool graphic{ true };               // false: no level graphic (today's traffic)
    };
    bool IsCellGroup(const Group& group) const;
    void BuildCell(const Group& group, bool sample, Cell& cell) const;
    void AddCellSecondaryRuns(const Group& group, bool sample, Line& line) const;
    float LayoutCell(Group& group, float x);                    // returns the x after the cell
    float Pick(float normal, float tight) const;
    std::wstring GetMinimalInitial(const Group& group) const;     // Minimal: the device's initial ("C", "G", "M")                // px for the tighten level (normal, halfway, tight), scaled
    // The values the Sparkline graph shows, oldest first (DetailHistory::GAP: no reading). 0: nothing to draw;
    // 1: no history yet, values[0] is the current reading (a flat line); 2: a series
    int GetCellHistory(const Group& group, std::vector<float>& values) const;
    void DrawCell(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group);
    void DrawLevelBar(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const D2D1_RECT_F& rect, COLORREF color, float level, bool vertical);
    void DrawSparkline(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, COLORREF color, float level);
    void DrawGauge(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, COLORREF color, float level);
    ID2D1PathGeometry* GetHalfArcGeometry(float radius, int permille);      // left end, clockwise over the top, centred on (0, 0)

    // Content
    void BuildGroups(const std::vector<CommonDisplayItem>& items);
    void BuildConfiguredGroups(const std::vector<CommonDisplayItem>& items);       // ring settings: their order and options
    void InitBuiltinGroup(Group& group) const;                                      // ring / icon flags of a built-in group
    const RingGroupConfig* GetConfig(const Group& group) const;                     // nullptr: no ring settings for the group
    bool GetLiveValue(const Group& group, RingGroupValue& value) const;             // CRingEngine's value of a configured group
    int BuildCustomLines(const Group& group, bool sample, Line lines[2], std::wstring* ring_text) const;     // FAN / SENSOR
    void CustomSample(const Group& group, std::wstring& number, std::wstring& unit) const;                   // worst-case value text
    void AddSensorValueRuns(const std::wstring& number, const std::wstring& unit, RingSensorKind type, TextRole number_role,
        COLORREF number_color, COLORREF unit_color, int item, Line& line) const;
    int BuildLines(const Group& group, bool sample, Line lines[2], std::wstring* ring_text) const;
    void AddPrimaryRuns(const Group& group, bool sample, Line& line) const;
    void AddSecondaryRuns(const Group& group, size_t first, bool sample, Line& line) const;
    void AddNetRuns(DisplayItem item, bool sample, Line& line) const;
    void AddNetRingRuns(DisplayItem item, bool sample, Line& line) const;      // Rings: "5.1" + "MB/s" beside the speed ring
    COLORREF GetNetColor(DisplayItem item) const;      // upload gold; download (and total) orange-red
    std::wstring SampleNumber(const std::wstring& number, TextRole role) const;
    std::wstring WidestUnit(const std::wstring& unit, TextRole role) const;
    std::wstring GetGroupLabel(const Group& group) const;
    std::wstring GetTemperatureText(float temperature, bool sample) const;     // "45°", "--°"; sample: worst case "100°"
    bool ShowsBoardLabel() const { return m_settings.tighten_level < NO_BOARD_LABEL_LEVEL; }
    static bool HasSecondary(const Group& group) { return group.items.size() > 1 || group.memory_temperature; }
    // Rings: a device column (a usage or temperature ring, the label over the temperature); all of them are equally wide
    static bool IsDeviceColumn(const Group& group) { return group.ring && !group.net_ring && !group.custom; }

    // Colours. One rule for the modern styles: rings, tiles and icons in the device colour; labels neutral;
    // temperatures by heat band; the network keeps its upload/download colours; values white (near-black on light).
    COLORREF GetAccentColor(GroupKind kind) const;
    COLORREF GetAccentColor(const Group& group) const;         // with the group's custom colour / reactive setting
    COLORREF GetDeviceColor(const Group& group) const;         // the group's own colour: custom, else the default of its kind
    bool IsReactive(const Group& group) const;
    COLORREF GetCustomValueColor(const Group& group, const RingGroupValue& value) const;      // FAN / SENSOR number
    COLORREF GetItemColor(DisplayItem item) const;
    COLORREF GetSecondaryColor(DisplayItem item) const;
    COLORREF GetSecondaryColor(const Group& group, DisplayItem item) const;
    COLORREF GetValueColor() const;
    COLORREF GetUnitColor() const;
    COLORREF GetLabelColor(const Group& group) const;
    COLORREF GetBoardColor() const;
    COLORREF GetTemperatureColor(float temperature) const;
    COLORREF GetItemTemperatureColor(DisplayItem item, float temperature) const;   // ...red only at / above the user's alert for that device, if one is set     // smooth scale: teal (cool) - green - yellow - orange - red (hot)
    COLORREF GetUsageColor(int usage) const;                   // smooth scale: mint (idle) - yellow - orange - red (busy)
    COLORREF GetRamUsageColor(int usage) const;                // RAM scale: yellow >= 75 %, orange >= 85 %, red >= 95 %
    COLORREF GetHeatRingColor(float temperature) const;        // temperature ring: the board violet while cool, then the temperature scale
    COLORREF EnsureTileContrast(const Group& group, COLORREF accent, COLORREF color, float min_ratio) const;

    // Text
    bool EnsureTextFormats();
    const TextEntry* GetText(TextRole role, const std::wstring& text) const;
    float MeasureText(TextRole role, const std::wstring& text) const;
    float MeasureRun(const Run& run) const;     // without gap_before; at least run.box
    float MeasureLine(const Line& line) const;
    float GetLineCap(const Line& line) const;
    void TrimTextCache();
    void ResolveSpacing();
    float GetRingsRingDiameter() const;     // px, fitted to the window height

    // Direct2D resources (factory resources: device independent, built once and kept)
    bool EnsureFactoryResources(ID2D1DeviceContext* dc);
    ID2D1PathGeometry* GetArcGeometry(float radius, int percent);
    ID2D1Geometry* GetRoundRectGeometry(const D2D1_ROUNDED_RECT& rect);
    float GetRingRadius() const;            // radius of the ring stroke's centre line, in logical units (DrawRing)
    // A track and an arc of `percent` (clockwise from 12 o'clock) around the group's ring centre; radius in logical units
    void DrawRing(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, float radius, COLORREF color, int percent);
    void DrawNetRing(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group);       // arcs and the ▲/▼ marks inside
    void DrawRingIcon(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, IconKind icon, COLORREF color);
    void DrawIcon(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, COLORREF color);
    void DrawLine(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, const Line& line, float baseline);
    // The line from x; its right-aligned part against x + width
    void DrawLineAt(ID2D1DeviceContext* dc, CTaskBarDlgDrawCommon& drawer, const Group& group, const Line& line, float x, float width, float baseline);

    Settings m_settings{};
    Spacing m_sp{};
    std::vector<Group> m_groups;
    RingSettings m_rings;                   // copy of CRingEngine's settings, refreshed when its version changes
    unsigned long long m_rings_version{};
    float m_added_width{};                  // FAN / SENSOR groups of the last layout, with their gaps (px)
    std::vector<char> m_built_net;          // the groups as built (before drop_groups): 1 for the network group
    int m_dropped_groups{};                 // groups drop_groups left out of the last layout
    float m_capsule_left{}, m_capsule_right{};
    float m_more_x{}, m_more_w{};           // the "+N" chip of groups drop_groups left out (0 wide: none)
    std::wstring m_more_text;

    // DirectWrite text formats, rebuilt when the font, its size or the window height change
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_formats[ROLE_COUNT];
    float m_role_em[ROLE_COUNT]{};
    wchar_t m_widest_digit[ROLE_COUNT]{};
    float m_cap_ratio{ 0.7f };
    CString m_format_font_name;
    float m_format_em{};
    float m_format_max_em{};
    UINT m_format_dpi{};                    // the ring text size depends on the DPI (ring diameter)
    mutable std::unordered_map<std::wstring, TextEntry> m_text_cache;

    // Direct2D geometries, created from the device context's factory
    Microsoft::WRL::ComPtr<ID2D1Factory> m_p_factory;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> m_p_round_stroke;
    std::map<int, Microsoft::WRL::ComPtr<ID2D1PathGeometry>> m_arc_cache;     // key: radius (1/100 px) * 1000 + percent
    std::map<int, Microsoft::WRL::ComPtr<ID2D1PathGeometry>> m_half_arc_cache;    // Gauge; key: radius (1/100 px) * 10000 + permille
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> m_icon_stroke[ICON_COUNT];      // outlines, 15 x 15 logical units
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> m_icon_fill[ICON_COUNT];        // filled parts
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> m_net_marks[MARK_COUNT];        // filled, centred on (0, 0), logical px
    Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> m_p_clip_geometry;  // network tile (sparkline clip)
    D2D1_ROUNDED_RECT m_clip_rect{};
};

//Position (0-100) of a speed on the speed ring: a straight percentage of the configured full speed (or the link speed)
int CheckitNetSpeedPercent(unsigned __int64 speed, ULONG64 link_bps);
