// DetailFlyoutModel.h: the content of the details flyout (DetailFlyout.cpp): what each device and tab shows, built
// from CDetailData (DetailData.h), CUsageHistory (UsageHistory.h) and CRingEngine (CheckitRings.h) once per monitor
// tick or interaction. Pure data: no window and no drawing here, so the render test and the window share it.
//
// LAYOUT MODEL
//   A header (ring, title, hardware name), an optional row of tabs, then the body: `top` blocks across the whole
//   width, followed by two columns (`left`, `right`) and `bottom` blocks across the width. A narrow work area stacks
//   the columns. Two-column layouts are balanced: trailing sections move to the shorter column when that shortens the body. The footer has a note on
//   the left and "Copy report" plus the device's link on the right.
//   Every value (rows, tiles, table rows, core cards) carries the text "Copy value" / "Copy row" put on the clipboard.
//
// Threads: UI thread (the builders read CDetailData copies and the language file).
#pragma once
#include "DetailData.h"
#include "NetAppTracker.h"
#include <string>
#include <vector>
#include <functional>

namespace DetailFly
{
    /////////////////////////////////////////////////////////////////////////
    // Colours

    struct Palette
    {
        COLORREF background;    // fallback (no system backdrop) and the solid surface of menus / tooltips
        COLORREF border;        // DWM border
        COLORREF primary;       // values, titles
        COLORREF subtitle;      // hardware name, row keys, tile captions
        COLORREF caps;          // section captions, footer note, axis labels
        COLORREF overlay;       // white on dark, black on light: cards, tracks, lines, hover at their alpha
        BYTE card_alpha;        // cards and tiles
        BYTE track_alpha;       // bar tracks
        BYTE line_alpha;        // separators, table lines, grid lines
        BYTE hover_alpha;       // a hovered row / button
        BYTE seg_alpha;         // segmented control background, buttons
        COLORREF seg_on;        // the selected segment
        BYTE seg_on_alpha;
        COLORREF link;
        COLORREF bar_from, bar_to;  // RAM main bar gradient
        COLORREF chip;          // "Copied" chip background (white text)
        COLORREF menu;          // menu / tooltip surface
        COLORREF card;          // SaaS look (Figma "SaaS concept v1.3"): solid cards and tiles...
        COLORREF card_border;   // ...with a 1 px border
        COLORREF footer;        // the footer band
    };
    Palette GetPalette(bool light);

    /////////////////////////////////////////////////////////////////////////
    // Content

    enum LinkAction { LINK_NONE, LINK_TASK_MANAGER, LINK_GRAPHICS_SETTINGS, LINK_NETWORK_SETTINGS, LINK_TRAFFIC_HISTORY, LINK_URI };
    enum class EmptyAction { None, RestartAdmin, OpenRingsSettings };
    enum class HeaderRing { Usage, Temperature, Net, Fan };

    struct ActionButton
    {
        EmptyAction action{ EmptyAction::None };
        std::wstring label;
    };

    struct Tile
    {
        std::wstring caption;
        std::wstring value;
        COLORREF color{};
        bool has_mark{};            // network: a direction arrow before the caption
        bool mark_up{};
        COLORREF mark_color{};
        bool muted_unit{};          // the value's unit in the muted caption colour (a coloured speed: "2.69" + " MB/s")
    };

    struct Row
    {
        std::wstring key;
        std::wstring value;
        COLORREF color{};           // value colour
        std::wstring copy;          // "Copy value" text when it differs from value ("192.168.0.20" for "192.168.0.20 /24")
        float bar{ -1.f };          // 0..1: a progress bar under the row; < 0: none
        COLORREF bar_color{};
        bool main_bar{};            // RAM: 10 px with the blue gradient
        bool hint{};                // a grey note across the row (no value, not copyable)
        bool placeholder{};         // a faint skeleton line that keeps the row's place until its data arrives
        bool has_dot{};             // a colour dot before the key (legends)
        COLORREF dot{};
    };

    struct TableColumn
    {
        std::wstring header;        // drawn in caption style
        float width{};              // DIP; 0: the flexible (name) column
        COLORREF header_color{};    // 0 with has_color false: the caption colour
        bool has_color{};
    };

    struct TableRow
    {
        std::vector<std::wstring> cells;
        std::wstring id;            // stable (focus and hover follow it across ticks)
        std::wstring copy_value;
        std::wstring copy_row;
        bool strong{};              // "Today": the first cell in the primary colour
        bool placeholder{};
        std::wstring icon_path;     // Block::icons: the exe whose icon goes before the first cell (empty: the stock app icon)
    };

    struct CoreThread
    {
        int index{};                // logical processor number
        float load{};
    };

    struct CoreCard
    {
        std::wstring name;          // "Core 1"
        std::wstring clock;         // "4.85 GHz" (may be empty)
        std::wstring temperature;   // "54 °C" (may be empty)
        COLORREF temperature_color{};
        std::vector<CoreThread> threads;
    };

    struct ChartBar
    {
        double up{}, down{}, unsplit{};
        std::wstring readout;       // tooltip: "Wed 19 Nov · ▼ 31.4 GB · ▲ 2.2 GB"
        bool current{};             // the bucket with today in it (still growing)
    };

    // One application of the TOP APPS list (NET Usage tab): two lines and a share bar
    struct AppRow
    {
        std::wstring id;            // stable ("app:<path or kind>")
        std::wstring name;
        std::wstring icon_path;     // the exe, or a stock icon ("*stock:<SHSTOCKICONID>")
        std::wstring total;         // "4.8 GB"
        std::wstring detail;        // "▼ 4.6 GB · ▲ 210 MB" (the marks take the net colours)
        float share{};              // 0..1: this app's total against the largest one's
        float up_share{};           // 0..1: the uploaded part of this app's total
        std::wstring copy_value;
        std::wstring copy_row;
    };

    // 1.0.5 (Bluetooth / Wi-Fi / Devices tabs): interactive lists. A button or switch carries a command string
    // ("bt.connect:A1B2C3D4E5F6", "wifi.forget:Home_5G") that the flyout runs (DetailFlyout.cpp RunCommand) without closing.
    enum class Tone { Neutral, Accent, Success, Warn, Danger, Muted };

    struct Pill                     // a small tinted pill: battery level, "Sound output", "Current"
    {
        std::wstring text;
        Tone tone{ Tone::Neutral };
        wchar_t glyph{};            // icon before the text (0: none)
        int battery{ -1 };          // 0..100: a drawn battery icon filled to this level instead of the glyph
    };

    struct ItemButton
    {
        enum class Style { Primary, Secondary, Ghost };
        std::wstring label;
        std::wstring command;
        Style style{ Style::Secondary };
        Tone tone{ Tone::Accent };  // Primary: its tint
        bool enabled{ true };
        wchar_t glyph{};            // icon before the label
    };

    struct ListItem
    {
        std::wstring id;            // stable (hover / focus / copy)
        wchar_t glyph{};            // the icon in the leading tile (0: no tile)
        Tone glyph_tone{ Tone::Neutral };   // Neutral: a plain tile; others: a tile tinted in that tone
        float tile{ 32.f };         // tile size (DIP)
        std::wstring title;
        std::wstring detail;        // the muted second line
        std::vector<Pill> pills;
        std::wstring status;        // muted text before the buttons ("Not connected")
        std::wstring right;         // right column: value (semibold)...
        std::wstring right_sub;     // ...over a small muted line
        Tone right_tone{ Tone::Neutral };
        std::vector<ItemButton> buttons;
        bool has_switch{};          // a toggle switch at the end of the row
        bool switch_on{};
        bool switch_enabled{ true };
        std::wstring switch_label;  // "On" / "Off" before the switch
        std::wstring switch_command;
        std::wstring command;       // clicking the row itself (e.g. pick the device whose history shows); empty: copy
        bool selected{};            // the row whose details show below (a soft highlight)
        bool dim{};                 // drawn at reduced opacity (an example, a disabled entry)
        std::wstring copy;          // the "Copy row" text
    };

    struct SparkStat { std::wstring key, value; Tone tone{ Tone::Neutral }; };

    struct ColumnBar                // Bars: one column (a Wi-Fi channel)
    {
        std::wstring label;
        float value{};              // 0..1 of the plot height
        bool highlight{};           // this PC's channel
        std::wstring tip;
    };

    enum class BlockKind
    {
        Graph,          // the 60 s graph (Model::series) in a card, with its legend
        Tiles,          // stat tiles, `tile_columns` per row
        Heat,           // one cell per logical processor
        Section,        // caption + key / value rows
        Table,          // caption + columns + rows
        Cores,          // caption + one card per physical core with its threads
        Chart,          // usage bars with a Days / Weeks / Months switch
        Composition,    // a stacked bar (RAM composition) + legend rows
        Card,           // a titled card of rows, optionally collapsible (adapters, memory modules)
        Empty,          // a full-width empty-state message card with optional action buttons
        Apps,           // caption + AppRow list (icon, name, total, ▼ / ▲ line, share bar), then `rows` (hints)
        List,           // caption (+ note, header button) + ListItem rows (tile, two lines, pills, buttons, switch) + footnote
        Banner,         // one ListItem in a card tinted in `tone` (a notice with an action)
        Spark,          // caption + a line chart of `spark` (0..1) with a threshold line, axis labels, a range switch and stats
        Bars,           // caption + column bars (Wi-Fi channels) with a band switch and a footnote
    };

    struct Block
    {
        BlockKind kind{ BlockKind::Section };
        std::wstring caption;       // upper case
        std::wstring note;          // right-aligned on the caption line (or message body for Empty)
        std::vector<Row> rows;      // Section, Card, Composition (legend)
        std::vector<ActionButton> actions;  // Empty: action buttons below the message
        bool reserve_dot{};         // Section: reserve the 14 px dot column for every row (aligns dotted & undotted rows)
        std::vector<Tile> tiles;    // Tiles
        int tile_columns{ 2 };
        std::vector<float> loads;   // Heat
        std::vector<TableColumn> columns;   // Table
        std::vector<TableRow> table;
        bool icons{};                       // Table: an app icon (TableRow::icon_path) before each row's name
        std::vector<AppRow> apps;           // Apps
        COLORREF up_bar{}, down_bar{};      // Apps: the share bar's parts (muted net colours)
        std::vector<CoreCard> cores;        // Cores
        // Chart
        std::vector<ChartBar> bars;
        std::vector<std::wstring> ranges;   // "Days", "Weeks", "Months"
        int range{};
        std::wstring range_note;            // "last 30 days"
        std::wstring axis[3];               // first, middle, last bar
        std::wstring average;               // "avg 14.8 GB/day"
        std::wstring scale_text;            // the value at the top of the chart
        double scale{};                     // bytes at the top of the chart
        COLORREF up_color{}, down_color{};
        // Composition: the stacked bar's parts (amount, colour), in order
        std::vector<std::pair<double, COLORREF>> parts;
        // Card
        std::wstring id;                    // stable id (collapse state, focus)
        wchar_t icon{};                     // Segoe Fluent Icons glyph, 0: none
        std::wstring badge;                 // right side of the card title
        bool badge_temperature{};           // the badge is a reading: a thermometer before it, semibold, in badge_color
        COLORREF badge_color{};             // (the temperature scale)
        bool collapsible{};
        bool expanded{ true };
        bool has_dot{};
        COLORREF dot{};
        // List / Banner
        std::vector<ListItem> items;
        ItemButton header_button;           // List: a button on the caption line (label empty: none)
        std::wstring footnote;              // List / Bars: a muted note under the content
        Tone tone{ Tone::Neutral };         // Banner: the tint
        bool busy{};                        // List: a spinner before the caption ("Looking for devices")
        // Spark
        std::vector<float> spark;           // 0..1, oldest first; < 0 for a gap
        Tone spark_tone{ Tone::Success };
        float threshold{ -1.f };            // 0..1: a dashed line (the low-battery alert); < 0: none
        std::wstring spark_axis[3];         // left, middle (e.g. "Low alert 20%"), right
        Tone axis_mid_tone{ Tone::Muted };
        std::vector<SparkStat> stats;       // a row of key / value pairs under the chart
        std::vector<std::wstring> switch_labels;    // Spark / Bars: a small text switch on the caption line ("6 h", "24 h", "7 d")
        std::vector<std::wstring> switch_commands;
        int switch_index{};
        // Bars
        std::vector<ColumnBar> column_bars;
    };

    struct Series
    {
        std::vector<float> values;  // oldest first; DetailHistory::GAP for a missing sample
        COLORREF color{};
    };

    struct Model
    {
        DetailDevice device{};
        std::wstring name;          // accessible name of the window
        std::wstring title;
        std::wstring subtitle;
        COLORREF title_color{};
        HeaderRing ring_kind{};
        int ring_percent{};         // 0..100
        std::wstring ring_text;     // the number inside the ring
        COLORREF ring_color{};
        COLORREF ring_text_color{};
        int net_percent[2]{};       // upload (outer), download (inner)
        COLORREF net_color[2]{};
        COLORREF identity_color{};  // the device's own colour (DeviceColor): the soft glow behind the header

        // The graph block's data
        std::vector<Series> series;
        int capacity{ 60 };
        float graph_max{ 100.f };
        std::wstring graph_name;    // accessible description
        std::wstring graph_span;    // "60 s"
        std::wstring graph_legend;  // "min 4% · avg 11% · max 63%"
        std::wstring graph_scale;   // the value at the top of the graph ("100%", "3.4 MB/s")
        bool no_graph{};

        std::vector<std::wstring> tabs;     // empty: no tab row
        int tab{};
        float left_fraction{ 0.47f };       // share of the body width the left column takes

        std::vector<Block> top;     // across the body
        std::vector<Block> left;
        std::vector<Block> right;
        std::vector<Block> bottom;  // across the body, under the columns

        std::wstring footer;        // the note on the left of the footer
        std::wstring link;          // "Task Manager ›"
        LinkAction link_action{ LINK_NONE };
        std::wstring link_uri;      // LINK_URI: opened with the shell ("ms-settings:bluetooth")
    };

    struct BuildContext
    {
        DetailDevice device{};
        int group{ -1 };            // FAN / SENSOR: the ring group
        int tab{};
        bool light{};
        Palette pal{};
        DetailSensorState state{};
        bool just_opened{};         // the first samples are still on their way: keep their place
        const std::vector<float>* board_history{};
        int board_capacity{ 60 };
        int chart_range{};          // NET usage: 0 days, 1 weeks, 2 months
        std::function<bool(const std::wstring& id, bool default_expanded)> is_expanded;
    };

    void Build(Model& model, const BuildContext& context);

    // 1.0.5 wireless tabs (DetailFlyoutWireless.cpp): Board > Bluetooth, Network > Wi-Fi and Devices
    constexpr int BOARD_TAB_BLUETOOTH = 4;
    constexpr int NET_TAB_WIFI = 3;
    constexpr int NET_TAB_DEVICES = 4;
    void BuildBluetoothTab(Model& m, const BuildContext& c);
    void BuildWifiTab(Model& m, const BuildContext& c);
    void BuildDevicesTab(Model& m, const BuildContext& c);
    // A shown tab (some wireless tabs can be turned off) as its index in the full list, which the constants above use
    int LogicalTab(DetailDevice device, int tab);
    bool IsWirelessTab(DetailDevice device, int tab);
    uint64_t WirelessVersion(DetailDevice device, int tab);    // changes whenever that tab's data changes
    void WirelessFastPolling(DetailDevice device, int tab, bool open);  // the flyout shows (or left) that tab
    void RunWirelessCommand(const std::wstring& command);       // a list button / switch ("bt.connect:<address>")

    // The tabs of a device: their language-independent keys ("overview", "threads"...), used for the
    // [flyout] settings and the render test's file names. FAN and SENSOR have none (one page).
    std::vector<std::wstring> TabKeys(DetailDevice device);
    int TabCount(DetailDevice device);
    const wchar_t* DeviceKey(DetailDevice device);      // "cpu", "gpu", "ram", "mb", "net", "fan", "sensor", "disk"

    /////////////////////////////////////////////////////////////////////////
    // Text helpers (shared with DetailFlyout.cpp)

    std::wstring Fmt(const wchar_t* format, ...);
    // A string of the language file; the English text when the language file has no such key
    std::wstring Tx(const wchar_t* id, const wchar_t* english);
    std::wstring TxFormat(const wchar_t* id, const wchar_t* english, const std::initializer_list<std::wstring>& paras);
    std::wstring DeviceName(DetailDevice device);

    /////////////////////////////////////////////////////////////////////////
    // Device colours (shared with the hover cards and the menu header)

    // The colour of a device's ring and label: the ring group's own colour when the user chose one (made readable on
    // this surface), else the brand colour. FAN / SENSOR: `group` is the ring group; NET: the download colour.
    COLORREF DeviceColor(DetailDevice device, bool light, int group = -1);
    // The taskbar speed ring's colours (CTaskBarModernLayout::GetNetColor): download orange-red, upload gold
    COLORREF NetColor(bool up, bool light);

    /////////////////////////////////////////////////////////////////////////
    // Network usage per application (NetAppTracker.h), for the Usage tab's TOP APPS and the report

    struct AppUsageSnapshot
    {
        CNetAppTracker::Status status{ CNetAppTracker::Status::Disabled };
        unsigned long last_error{};
        std::vector<CNetAppTracker::AppUsage> top;      // largest first
        CNetAppTracker::AppUsage total;                 // every application of the period
        UsageDate since;                                // first day with data (invalid: none)
        UsageDate period_start;                         // the period's own first day
    };
    // The n largest applications of a period (Today / ThisWeek / ThisMonth). Queried again only when the tracker's
    // Generation() (or the period) changed, so a rebuild every tick costs nothing.
    AppUsageSnapshot GetAppUsage(CNetAppTracker::Period period, size_t n);
    // The chart range of the Usage tab (0 days, 1 weeks, 2 months) -> the TOP APPS period
    CNetAppTracker::Period AppPeriodForRange(int chart_range);
    // Render test only: a fake provider instead of CNetAppTracker (nullptr: the tracker)
    using AppUsageSource = AppUsageSnapshot(*)(CNetAppTracker::Period period, size_t n);
    void SetAppUsageSource(AppUsageSource source);
    // A display name for an application (System / Other / Unknown translated)
    std::wstring AppDisplayName(const CNetAppTracker::AppUsage& app);
}
