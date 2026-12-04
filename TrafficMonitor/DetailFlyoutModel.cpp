// DetailFlyoutModel.cpp: the content of the details flyout, see DetailFlyoutModel.h
#include "stdafx.h"
#include "DetailFlyoutModel.h"
#include "TrafficMonitor.h"
#include "TaskBarModernLayout.h"
#include "TaskbarDefaultStyle.h"
#include "CheckitRings.h"
#include "DetailFormat.h"
#include "UsageHistory.h"
#include "FluentControls.h"
#include <shellapi.h>       // SHSTOCKICONID (TOP APPS stock icons)
#include <cstdarg>
#include <cmath>
#include <cwctype>
#include <algorithm>
#include <map>

namespace DF = DetailFormat;

namespace DetailFly
{
    Palette GetPalette(bool light)
    {
        // The SaaS look (Figma "SaaS concept v1.3", CheckIT SaaS variables): zinc neutrals, solid bordered cards, an indigo
        // accent for the tab indicator, links and the pinned pin
        if (light)
            return { RGB(0xFF, 0xFF, 0xFF), RGB(0xD6, 0xD6, 0xDE), RGB(0x0A, 0x0A, 0x0C), RGB(0x52, 0x52, 0x5B), RGB(0x6B, 0x6B, 0x76),
                RGB(0, 0, 0), 9, 16, 18, 10, 12, RGB(0xFF, 0xFF, 0xFF), 255, RGB(0x4F, 0x46, 0xE5), RGB(0x1D, 0x4E, 0xD8), RGB(0x3B, 0x82, 0xF6),
                RGB(0x05, 0x96, 0x69), RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF), RGB(0xE7, 0xE7, 0xEC), RGB(0xFA, 0xFA, 0xFB) };
        return { RGB(0x0E, 0x0E, 0x12), RGB(0x2E, 0x2E, 0x37), RGB(0xFA, 0xFA, 0xFA), RGB(0xA1, 0xA1, 0xAA), RGB(0x80, 0x80, 0x8C),
            RGB(0xFF, 0xFF, 0xFF), 13, 20, 18, 14, 16, RGB(0x22, 0x22, 0x2A), 255, RGB(0x8B, 0x93, 0xFF), RGB(0x25, 0x63, 0xEB), RGB(0x60, 0xA5, 0xFA),
            RGB(0x05, 0x96, 0x69), RGB(0x18, 0x18, 0x1E), RGB(0x16, 0x16, 0x1C), RGB(0x26, 0x26, 0x2E), RGB(0x12, 0x12, 0x17) };
    }

    std::wstring Fmt(const wchar_t* format, ...)
    {
        wchar_t buffer[512];
        va_list args;
        va_start(args, format);
        _vsnwprintf_s(buffer, _countof(buffer), _TRUNCATE, format, args);
        va_end(args);
        return buffer;
    }

    std::wstring Tx(const wchar_t* id, const wchar_t* english)
    {
        const CString text = CCommon::LoadText(id);
        return text.IsEmpty() ? std::wstring(english) : std::wstring(text.GetString());
    }

    std::wstring TxFormat(const wchar_t* id, const wchar_t* english, const std::initializer_list<std::wstring>& paras)
    {
        std::wstring text = Tx(id, english);
        int index = 1;
        for (const auto& para : paras)
        {
            const std::wstring token = L"<%" + std::to_wstring(index++) + L"%>";
            for (size_t pos = text.find(token); pos != std::wstring::npos; pos = text.find(token, pos + para.size()))
                text.replace(pos, token.size(), para);
        }
        return text;
    }

    std::wstring DeviceName(DetailDevice device)
    {
        switch (device)
        {
        case DetailDevice::CPU: return L"CPU";
        case DetailDevice::GPU: return L"GPU";
        case DetailDevice::RAM: return L"RAM";
        case DetailDevice::BOARD: return Tx(IDS_FLY_MAINBOARD, L"Mainboard");
        case DetailDevice::FAN: return Tx(IDS_FLY_FAN, L"Fan");
        case DetailDevice::SENSOR: return Tx(IDS_RING_SENSOR, L"Sensor");
        case DetailDevice::DISK: return Tx(L"IDS_FLY_DISKS", L"Disks");
        default: return Tx(IDS_FLY_NETWORK, L"Network");
        }
    }

    const wchar_t* DeviceKey(DetailDevice device)
    {
        switch (device)
        {
        case DetailDevice::CPU: return L"cpu";
        case DetailDevice::GPU: return L"gpu";
        case DetailDevice::RAM: return L"ram";
        case DetailDevice::BOARD: return L"mb";
        case DetailDevice::FAN: return L"fan";
        case DetailDevice::SENSOR: return L"sensor";
        case DetailDevice::DISK: return L"disk";
        default: return L"net";
        }
    }

    // Every tab a device has; TabKeys leaves out the wireless ones turned off in the settings
    static std::vector<std::wstring> AllTabKeys(DetailDevice device)
    {
        switch (device)
        {
        case DetailDevice::CPU: return { L"overview", L"threads", L"processes" };
        case DetailDevice::GPU: return { L"overview", L"engines" };
        case DetailDevice::RAM: return { L"overview", L"modules", L"processes" };
        case DetailDevice::BOARD: return { L"overview", L"sensors", L"voltages", L"drives", L"bluetooth" };
        case DetailDevice::NET: return { L"live", L"usage", L"adapters", L"wifi", L"devices" };
        case DetailDevice::DISK: return {};
        default: return {};
        }
    }

    std::vector<std::wstring> TabKeys(DetailDevice device)
    {
        std::vector<std::wstring> keys = AllTabKeys(device);
        const GeneralSettingData& g = theApp.m_general_data;
        keys.erase(std::remove_if(keys.begin(), keys.end(), [&g](const std::wstring& k)
        {
            return (k == L"bluetooth" && !g.wireless_bluetooth) || (k == L"wifi" && !g.wireless_wifi) || (k == L"devices" && !g.wireless_lan);
        }), keys.end());
        return keys;
    }

    int LogicalTab(DetailDevice device, int tab)
    {
        const std::vector<std::wstring> keys = TabKeys(device);
        if (keys.empty())
            return 0;
        const std::wstring& key = keys[static_cast<size_t>((std::max)(0, (std::min)(static_cast<int>(keys.size()) - 1, tab)))];
        const std::vector<std::wstring> all = AllTabKeys(device);
        return static_cast<int>(std::find(all.begin(), all.end(), key) - all.begin());
    }

    int TabCount(DetailDevice device)
    {
        return static_cast<int>(TabKeys(device).size());
    }

namespace
{
    /////////////////////////////////////////////////////////////////////////
    // Helpers

    COLORREF Vivid(DisplayItem item, bool light)
    {
        return CTaskbarDefaultStyle::GetVividMetricColor(item, light);
    }

    // The colour of the device's ring: the user's own colour from the ring settings, else the brand colour
    COLORREF RingAccent(RingKind kind, COLORREF fallback, bool light)
    {
        CRingEngine& engine = CRingEngine::Instance();
        const int count = engine.GetGroupCount();
        for (int i = 0; i < count; i++)
        {
            RingGroupConfig group;
            if (engine.GetGroup(i, group) && group.kind == kind)
                return group.custom_color ? CTaskBarModernLayout::ReadableColor(group.color, light, CTaskBarModernLayout::GRAPHIC_CONTRAST) : fallback;
        }
        return fallback;
    }

    COLORREF Blend(COLORREF a, COLORREF b, float t)
    {
        auto mix = [t](int x, int y) { return static_cast<BYTE>(std::lround(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t)); };
        return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)), mix(GetBValue(a), GetBValue(b)));
    }

    int ClampPercent(float value)
    {
        return static_cast<int>((std::max)(0L, (std::min)(100L, std::lround(value))));
    }

    std::wstring Percent(float value) { return Fmt(L"%.0f%%", value); }
    std::wstring Percent1(float value) { return Fmt(L"%.1f%%", value); }
    std::wstring Temp(float celsius) { return DF::Temperature(celsius); }
    std::wstring Count(unsigned long long value) { return DF::GroupDigits(value); }

    std::wstring LinkText(const wchar_t* id, const wchar_t* english) { return Tx(id, english) + L" ›"; }

    Row MakeRow(const std::wstring& key, const std::wstring& value, COLORREF color, const std::wstring& copy = {})
    {
        Row row;
        row.key = key;
        row.value = value;
        row.color = color;
        row.copy = copy;
        return row;
    }

    Row MakeHint(const std::wstring& text)
    {
        Row row;
        row.key = text;
        row.hint = true;
        return row;
    }

    Row MakeBarRow(const std::wstring& key, const std::wstring& value, COLORREF color, float fraction, COLORREF bar_color, bool main_bar = false)
    {
        Row row = MakeRow(key, value, color);
        row.bar = (std::max)(0.f, (std::min)(1.f, fraction));
        row.bar_color = bar_color;
        row.main_bar = main_bar;
        return row;
    }

    Block MakeSection(const std::wstring& caption, const std::wstring& note = {})
    {
        Block block;
        block.kind = BlockKind::Section;
        block.caption = caption;
        block.note = note;
        return block;
    }

    bool HasContent(const Block& b)
    {
        switch (b.kind)
        {
        case BlockKind::Graph: return true;
        case BlockKind::Tiles: return !b.tiles.empty();
        case BlockKind::Heat: return !b.loads.empty();
        case BlockKind::Table: return !b.table.empty();
        case BlockKind::Cores: return !b.cores.empty();
        case BlockKind::Chart: return !b.bars.empty();
        case BlockKind::Composition: return !b.parts.empty();
        case BlockKind::Empty: return !b.note.empty() || !b.actions.empty();
        case BlockKind::Apps: return !b.apps.empty();
        case BlockKind::List: return !b.items.empty() || !b.caption.empty();
        case BlockKind::Banner: return !b.items.empty();
        case BlockKind::Spark: return !b.spark.empty();
        case BlockKind::Bars: return !b.column_bars.empty();
        default: return !b.rows.empty();
        }
    }

    Block MakeEmpty(const std::wstring& caption, const std::wstring& message, std::vector<ActionButton>&& actions = {})
    {
        Block block;
        block.kind = BlockKind::Empty;
        block.caption = caption;
        block.note = message;
        block.actions = std::move(actions);
        return block;
    }

    bool NeedsAdminOrDriver(DetailSensorState state)
    {
        if (state != DetailSensorState::Ready && state != DetailSensorState::Waiting && state != DetailSensorState::Idle)
            return false;
        const DetailDriverState drv = CDetailData::Instance().GetDriverState();
        return drv == DetailDriverState::NotAccessible || drv == DetailDriverState::NotInstalled;
    }

    ActionButton RestartAdminButton()
    {
        return { EmptyAction::RestartAdmin, Tx(L"IDS_FLY_RESTART_ADMIN", L"Restart as administrator") };
    }

    ActionButton ChooseSensorButton()
    {
        return { EmptyAction::OpenRingsSettings, Tx(L"IDS_FLY_CHOOSE_SENSOR", L"Choose another sensor") };
    }

    // Matches per-core sensor names ("Core #3", "CPU Core #3", "P-Core #3", "E-Core #3", with optional " (SMU)" or " VID").
    // Returns the 1-based core number, or 0 for package-level sensors.
    int ParseCoreSensorNumber(const std::wstring& name)
    {
        int n = 0;
        wchar_t tail = 0;
        static const wchar_t* const FORMATS[]{
            L"Core #%d%lc", L"CPU Core #%d%lc", L"P-Core #%d%lc", L"E-Core #%d%lc",
            L"Core #%d (SMU)%lc", L"CPU Core #%d (SMU)%lc", L"P-Core #%d (SMU)%lc", L"E-Core #%d (SMU)%lc",
            L"Core #%d VID%lc", L"CPU Core #%d VID%lc", L"P-Core #%d VID%lc", L"E-Core #%d VID%lc",
        };
        for (const wchar_t* fmt : FORMATS)
        {
            if (swscanf_s(name.c_str(), fmt, &n, &tail, 1) == 1 && n > 0)
                return n;
        }
        return 0;
    }

    void Add(std::vector<Block>& column, Block&& block)
    {
        if (HasContent(block))
            column.push_back(std::move(block));
    }

    std::wstring PeakText(const DetailPeak& peak, const std::wstring& value)
    {
        if (!peak.valid)
            return {};
        if (peak.hour >= 0 && peak.minute >= 0)
            return TxFormat(IDS_FLY_PEAK_AT, L"Peak today <%1%> at <%2%>", { value, DetailFormat::ClockTime(peak.hour, peak.minute) });
        return TxFormat(IDS_FLY_PEAK, L"Peak today <%1%>", { value });
    }

    std::wstring AdapterKindText(DetailAdapterKind kind)
    {
        switch (kind)
        {
        case DetailAdapterKind::Ethernet: return Tx(IDS_FLY_ETHERNET, L"Ethernet");
        case DetailAdapterKind::WiFi: return Tx(IDS_FLY_WIFI, L"Wi-Fi");
        case DetailAdapterKind::Virtual: return Tx(IDS_FLY_VIRTUAL, L"Virtual");
        default: return Tx(IDS_FLY_OTHER, L"Other");
        }
    }

    wchar_t AdapterGlyph(DetailAdapterKind kind)
    {
        switch (kind)
        {
        case DetailAdapterKind::Ethernet: return 0xE839;    // Ethernet
        case DetailAdapterKind::WiFi: return 0xE701;        // Wifi
        case DetailAdapterKind::Virtual: return 0xE774;     // Globe
        default: return 0xE968;                             // NetworkTower
        }
    }

    std::wstring ProcessName(const DetailProcess& process)
    {
        std::wstring name = process.name.empty() ? process.exe_name : process.name;
        if (process.instance_count > 1)
            name += Fmt(L" (%d)", process.instance_count);
        return name;
    }

    std::wstring Join(const std::vector<std::wstring>& items, const wchar_t* separator)
    {
        std::wstring text;
        for (const auto& item : items)
        {
            if (!text.empty())
                text += separator;
            text += item;
        }
        return text;
    }

    // "192.168.0.10/24" -> "192.168.0.10"
    std::wstring WithoutPrefix(const std::wstring& address)
    {
        const size_t slash = address.find(L'/');
        return slash == std::wstring::npos ? address : address.substr(0, slash);
    }

    // A grey note for the sensor-based fields, or nothing when they are (or will be) there
    void AddSensorHint(std::vector<Row>& rows, DetailSensorState state, bool anything_shown, const wchar_t* not_running_id, const wchar_t* not_running_en)
    {
        switch (state)
        {
        case DetailSensorState::NotInBuild:
            if (!anything_shown)
                rows.push_back(MakeHint(Tx(IDS_FLY_NEED_FULL, L"Sensor details need the full version of CheckIT")));
            break;
        case DetailSensorState::NotRunning:
            if (!anything_shown)
                rows.push_back(MakeHint(Tx(not_running_id, not_running_en)));
            break;
        case DetailSensorState::Waiting:
            rows.push_back(MakeHint(Tx(IDS_FLY_READING_SENSORS, L"Reading sensors…")));
            break;
        default:
            break;
        }
    }

    // Why the PawnIO-based fields are missing, or nothing when that is not the reason (see the data layer)
    std::wstring DriverHint(DetailSensorState state, const wchar_t* need_admin_id, const wchar_t* need_admin_en, const wchar_t* need_driver_id, const wchar_t* need_driver_en)
    {
        if (state != DetailSensorState::Ready && state != DetailSensorState::Waiting && state != DetailSensorState::Idle)
            return {};
        switch (CDetailData::Instance().GetDriverState())
        {
        case DetailDriverState::NotAccessible: return Tx(need_admin_id, need_admin_en);
        case DetailDriverState::NotInstalled: return Tx(need_driver_id, need_driver_en);
        default: return {};
        }
    }

    // The CPU's temperature / power reason (also used by the mainboard's CPU-related rows)
    std::wstring CpuDriverHint(DetailSensorState state)
    {
        return DriverHint(state, IDS_FLY_CPU_NEED_ADMIN, L"Temperature and power need CheckIT to run as administrator (PawnIO driver)",
            IDS_FLY_CPU_NEED_PAWNIO, L"Temperature and power need the PawnIO driver (pawnio.eu)");
    }

    bool HasSample(const std::vector<float>& values)
    {
        for (float value : values)
        {
            if (!DetailHistory::IsGap(value))
                return true;
        }
        return false;
    }

    // min / average / max of the real samples
    bool Stats(const std::vector<float>& values, float& low, float& average, float& high)
    {
        double sum = 0.0;
        int count = 0;
        for (float value : values)
        {
            if (DetailHistory::IsGap(value))
                continue;
            if (count == 0)
                low = high = value;
            low = (std::min)(low, value);
            high = (std::max)(high, value);
            sum += value;
            count++;
        }
        if (count == 0)
            return false;
        average = static_cast<float>(sum / count);
        return true;
    }

    std::wstring SpanText(const DetailHistory& history)
    {
        const int seconds = (std::max)(1, history.capacity * history.interval_ms / 1000);
        return seconds >= 120 ? Fmt(L"%d min", seconds / 60) : Fmt(L"%d s", seconds);
    }

    using ValueText = std::wstring(*)(float);

    void SetGraph(Model& m, const DetailHistory& history, COLORREF color, float max_value, ValueText text, const wchar_t* name_id, const wchar_t* name_en)
    {
        m.series.push_back({ history.values, color });
        m.capacity = history.capacity;
        m.graph_max = max_value;
        m.graph_name = Tx(name_id, name_en);
        m.graph_span = SpanText(history);
        m.graph_scale = text(max_value);
        float low{}, average{}, high{};
        if (Stats(history.values, low, average, high))
            m.graph_legend = TxFormat(L"IDS_FLY_GRAPH_LEGEND", L"min <%1%> · avg <%2%> · max <%3%>", { text(low), text(average), text(high) });
    }

    std::wstring PercentValue(float value) { return Fmt(L"%.0f%%", value); }

    Block GraphBlock()
    {
        Block block;
        block.kind = BlockKind::Graph;
        return block;
    }

    Block TilesBlock(std::vector<Tile>&& tiles, int columns = 2)
    {
        Block block;
        block.kind = BlockKind::Tiles;
        block.tiles = std::move(tiles);
        block.tile_columns = columns;
        return block;
    }

    // A list of sensors as rows ("Core (Tctl/Tdie)  52 °C")
    void SensorRows(std::vector<Row>& rows, const std::vector<DetailSensorValue>& sensors, std::wstring(*text)(float), bool temperature, bool light, COLORREF primary)
    {
        for (const auto& sensor : sensors)
            rows.push_back(MakeRow(sensor.name, text(sensor.value), temperature ? CTaskBarModernLayout::TemperatureColor(sensor.value, light) : primary));
    }

    std::wstring VoltText(float value) { return DF::Voltage(value); }
    std::wstring PowerText(float value) { return DF::Power(value); }
    std::wstring MhzText(float value) { return DF::ClockMhz(value); }
    std::wstring LoadText(float value) { return Fmt(L"%.0f%%", value); }
    std::wstring FanText(float rpm) { return rpm < 1.f ? Tx(IDS_RING_STOPPED, L"Stopped") : DF::Rpm(rpm); }

    std::wstring FanValue(const DetailSensorValue& fan)
    {
        std::wstring value = FanText(fan.value);
        if (fan.percent)
            value += L" · " + Fmt(L"%.0f%%", fan.percent.value);
        return value;
    }

    /////////////////////////////////////////////////////////////////////////
    // Processes

    // reserve: the flyout was just opened and the first samples are still coming (CPU times need two ticks): keep the
    // table's place with skeleton rows, so the window does not grow under the mouse a second later
    Block ProcessTable(const std::vector<DetailProcess>& processes, bool by_cpu, bool reserve, const std::wstring& note)
    {
        Block block;
        block.kind = BlockKind::Table;
        block.caption = Tx(IDS_FLY_TOP_PROCESSES, L"TOP PROCESSES");
        block.note = note;
        block.icons = true;         //each app's own icon before its name
        const std::wstring name = Tx(IDS_FLY_NAME, L"Name");
        const std::wstring pid = Tx(L"IDS_FLY_COL_PID", L"PID");
        const std::wstring cpu = L"CPU";
        const std::wstring memory = Tx(L"IDS_FLY_COL_MEMORY", L"Memory");
        const std::wstring commit = Tx(L"IDS_FLY_COL_COMMIT", L"Commit");
        const std::wstring threads = Tx(IDS_FLY_THREADS_ROW, L"Threads");
        if (by_cpu)
            block.columns = { { name, 0.f }, { pid, 64.f }, { cpu, 64.f }, { memory, 84.f }, { threads, 72.f } };
        else
            block.columns = { { name, 0.f }, { pid, 64.f }, { memory, 84.f }, { commit, 84.f }, { threads, 72.f } };
        if (processes.empty() && reserve)
        {
            TableRow row;
            row.placeholder = true;
            for (int i = 0; i < 5; i++)
            {
                row.id = L"placeholder" + std::to_wstring(i);
                block.table.push_back(row);
            }
            return block;
        }
        //A column no process has a value for (an older data source, a process that could not be opened) is left out;
        //a single missing value shows as a dash, never as a misleading 0
        bool any_commit = false, any_threads = false, any_pid = false;
        for (const auto& process : processes)
        {
            any_commit = any_commit || process.commit_bytes > 0;
            any_threads = any_threads || process.thread_count > 0;
            any_pid = any_pid || process.pid > 0;
        }
        const wchar_t* dash = L"–";
        for (const auto& process : processes)
        {
            TableRow row;
            const std::wstring display = ProcessName(process);
            const std::wstring cpu_text = Fmt(L"%.1f%%", process.cpu_percent);
            const std::wstring memory_text = DF::Bytes(process.private_bytes);
            const std::wstring commit_text = process.commit_bytes > 0 ? DF::Bytes(process.commit_bytes) : dash;
            const std::wstring threads_text = process.thread_count > 0 ? Count(static_cast<unsigned long long>(process.thread_count)) : dash;
            const std::wstring pid_text = process.pid > 0 ? std::to_wstring(process.pid) : dash;
            row.cells = { display };
            row.icon_path = process.image_path;
            if (any_pid)
                row.cells.push_back(pid_text);
            if (by_cpu)
                row.cells.push_back(cpu_text);
            row.cells.push_back(memory_text);
            if (!by_cpu && any_commit)
                row.cells.push_back(commit_text);
            if (any_threads)
                row.cells.push_back(threads_text);
            row.id = L"proc:" + process.exe_name;
            row.copy_value = process.name.empty() ? process.exe_name : process.name;
            row.copy_row = display + L" (" + process.exe_name + L")";
            if (any_pid)
                row.copy_row += L" · " + pid + L" " + pid_text;
            row.copy_row += L" · CPU " + cpu_text + L" · " + memory + L" " + memory_text;
            if (any_commit)
                row.copy_row += L" · " + commit + L" " + commit_text;
            if (any_threads)
                row.copy_row += L" · " + threads + L" " + threads_text;
            block.table.push_back(std::move(row));
        }
        if (!processes.empty())
        {
            block.columns = { { name, 0.f } };
            if (any_pid)
                block.columns.push_back({ pid, 64.f });
            if (by_cpu)
                block.columns.push_back({ cpu, 64.f });
            block.columns.push_back({ memory, 84.f });
            if (!by_cpu && any_commit)
                block.columns.push_back({ commit, 84.f });
            if (any_threads)
                block.columns.push_back({ threads, 72.f });
        }
        return block;
    }

    /////////////////////////////////////////////////////////////////////////
    // CPU

    // Logical processors grouped by physical core. Windows numbers the logical processors core by core (SMT siblings
    // next to each other) and, on hybrid Intel CPUs, the P-cores (two threads) before the E-cores (one thread).
    std::vector<CoreCard> CoreCards(const CpuDetail& cpu, bool light)
    {
        std::vector<CoreCard> cards;
        const int threads = static_cast<int>(cpu.thread_loads.size());
        if (threads == 0)
            return cards;
        int cores = cpu.cores ? cpu.cores.value : threads;
        if (cores <= 0 || cores > threads)
            cores = threads;
        const int two_thread_cores = (std::min)(cores, threads - cores);      // P-cores with SMT (all cores on most CPUs)
        int next = 0;
        for (int core = 0; core < cores && next < threads; core++)
        {
            CoreCard card;
            card.name = TxFormat(L"IDS_FLY_CORE_N", L"Core <%1%>", { std::to_wstring(core + 1) });
            const int count = (core < two_thread_cores) ? 2 : 1;
            for (int t = 0; t < count && next < threads; t++, next++)
                card.threads.push_back({ next, cpu.thread_loads[static_cast<size_t>(next)] });
            if (static_cast<size_t>(core) < cpu.core_clocks.size())
                card.clock = DF::ClockGhz(cpu.core_clocks[static_cast<size_t>(core)].value / 1000.f);
            const std::wstring n = std::to_wstring(core + 1);
            for (const auto& sensor : cpu.temperatures)
            {
                if (sensor.name == L"Core #" + n || sensor.name == L"CPU Core #" + n || sensor.name == L"P-Core #" + n || sensor.name == L"E-Core #" + n)
                {
                    card.temperature = Temp(sensor.value);
                    card.temperature_color = CTaskBarModernLayout::TemperatureColor(sensor.value, light);
                    break;
                }
            }
            cards.push_back(std::move(card));
        }
        //Threads left over (an unusual topology): one card each
        for (; next < threads; next++)
        {
            CoreCard card;
            card.name = Fmt(L"T%d", next);
            card.threads.push_back({ next, cpu.thread_loads[static_cast<size_t>(next)] });
            cards.push_back(std::move(card));
        }
        return cards;
    }

    void CpuOverview(Model& m, const BuildContext& c, const CpuDetail& cpu, COLORREF accent)
    {
        const Palette& pal = c.pal;
        const bool light = c.light;
        SetGraph(m, cpu.usage_history, accent, 100.f, PercentValue, IDS_FLY_GRAPH_CPU, L"CPU usage, last 60 seconds");
        m.left.push_back(GraphBlock());

        const std::wstring driver_hint = CpuDriverHint(c.state);
        std::vector<Tile> tiles;
        if (cpu.usage)
            tiles.push_back({ Tx(IDS_FLY_USAGE, L"Usage"), Percent(cpu.usage.value), CTaskBarModernLayout::UsageColor(ClampPercent(cpu.usage.value), light) });
        if (cpu.temperature)
            tiles.push_back({ Tx(IDS_FLY_TEMPERATURE, L"Temperature"), Temp(cpu.temperature.value), CTaskBarModernLayout::TemperatureColor(cpu.temperature.value, light) });
        else if (!driver_hint.empty())
            tiles.push_back({ Tx(IDS_FLY_TEMPERATURE, L"Temperature"), L"--", pal.subtitle });
        if (cpu.clock_ghz)
            tiles.push_back({ Tx(IDS_FLY_CLOCK, L"Clock"), DF::ClockGhz(cpu.clock_ghz.value), pal.primary });
        bool pkg_power_in_tiles = false;
        if (tiles.size() < 4 && cpu.package_power)
        {
            tiles.push_back({ Tx(IDS_FLY_PACKAGE_POWER, L"Package power"), DF::Power(cpu.package_power.value), pal.primary });
            pkg_power_in_tiles = true;
        }
        if (tiles.size() < 4 && cpu.process_count)
            tiles.push_back({ Tx(L"IDS_FLY_PROCESSES", L"Processes"), Count(static_cast<unsigned long long>(cpu.process_count.value)), pal.primary });
        if (tiles.size() < 4 && cpu.uptime_seconds)
            tiles.push_back({ Tx(L"IDS_FLY_UP_TIME", L"Up time"), DF::Duration(cpu.uptime_seconds.value), pal.primary });
        Add(m.left, TilesBlock(std::move(tiles)));

        if (!cpu.thread_loads.empty())
        {
            Block heat;
            heat.kind = BlockKind::Heat;
            heat.caption = Tx(IDS_FLY_THREADS, L"THREADS");
            heat.note = TxFormat(IDS_FLY_LOGICAL_PROCESSORS, L"<%1%> logical processors", { std::to_wstring(cpu.thread_loads.size()) });
            heat.loads = cpu.thread_loads;
            m.left.push_back(std::move(heat));
        }

        Block processor = MakeSection(Tx(L"IDS_FLY_PROCESSOR", L"PROCESSOR"));
        if (cpu.cores && cpu.threads)
            processor.rows.push_back(MakeRow(Tx(IDS_FLY_CORES, L"Cores"), TxFormat(IDS_FLY_CORES_THREADS, L"<%1%> cores · <%2%> threads",
                { std::to_wstring(cpu.cores.value), std::to_wstring(cpu.threads.value) }), pal.primary));
        else if (cpu.threads)
            processor.rows.push_back(MakeRow(Tx(IDS_FLY_THREADS_ROW, L"Threads"), std::to_wstring(cpu.threads.value), pal.primary));
        if (cpu.base_clock_mhz)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_BASE_CLOCK", L"Base clock"), DF::ClockGhz(cpu.base_clock_mhz.value / 1000.f), pal.primary));
        if (cpu.max_clock_seen_mhz)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_MAX_CLOCK_SEEN", L"Highest clock seen"), DF::ClockGhz(cpu.max_clock_seen_mhz.value / 1000.f), pal.primary));
        if (cpu.bus_clock_mhz)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_BUS_CLOCK", L"Bus clock"), Fmt(L"%.1f MHz", cpu.bus_clock_mhz.value), pal.primary));
        if (cpu.l1_data_cache)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_L1D", L"L1 data cache"), DF::Cache(cpu.l1_data_cache.value), pal.primary));
        if (cpu.l1_instruction_cache)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_L1I", L"L1 instruction cache"), DF::Cache(cpu.l1_instruction_cache.value), pal.primary));
        if (cpu.l2_cache)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_L2", L"L2 cache"), DF::Cache(cpu.l2_cache.value), pal.primary));
        if (cpu.l3_cache)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_L3", L"L3 cache"), DF::Cache(cpu.l3_cache.value), pal.primary));
        if (cpu.socket)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_SOCKET_ROW", L"Socket"), cpu.socket.value, pal.primary));
        if (cpu.vendor || cpu.architecture)
        {
            std::wstring value = cpu.vendor ? cpu.vendor.value : L"";
            if (cpu.architecture)
                value += (value.empty() ? L"" : L" · ") + cpu.architecture.value;
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_VENDOR", L"Vendor"), value, pal.primary));
        }
        if (cpu.identifier)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_IDENTIFIER", L"Identifier"), cpu.identifier.value, pal.primary));
        if (cpu.full_name && cpu.name && cpu.full_name.value != cpu.name.value)
            processor.rows.push_back(MakeRow(Tx(L"IDS_FLY_FULL_NAME", L"Full name"), cpu.full_name.value, pal.primary));
        Add(m.right, std::move(processor));

        Block power = MakeSection(Tx(L"IDS_FLY_POWER_CAPTION", L"POWER"));
        if (cpu.package_power && !pkg_power_in_tiles)
            power.rows.push_back(MakeRow(Tx(L"IDS_FLY_PACKAGE", L"Package"), DF::Power(cpu.package_power.value), pal.primary));
        if (cpu.cores_power)
            power.rows.push_back(MakeRow(Tx(IDS_FLY_CORES, L"Cores"), DF::Power(cpu.cores_power.value), pal.primary));
        if (cpu.soc_power)
            power.rows.push_back(MakeRow(L"SoC", DF::Power(cpu.soc_power.value), pal.primary));
        if (cpu.core_voltage)
            power.rows.push_back(MakeRow(Tx(L"IDS_FLY_CORE_VOLTAGE", L"Core voltage"), DF::Voltage(cpu.core_voltage.value), pal.primary));
        if (power.rows.empty() && !pkg_power_in_tiles)
        {
            if (!driver_hint.empty())
                power.rows.push_back(MakeHint(driver_hint));
            else
                AddSensorHint(power.rows, c.state, false, IDS_FLY_TURN_ON_HW, L"Turn on hardware monitoring in the options for sensor details");
        }
        else if (!power.rows.empty() && c.state == DetailSensorState::Waiting)
            power.rows.push_back(MakeHint(Tx(IDS_FLY_READING_SENSORS, L"Reading sensors…")));
        Add(m.right, std::move(power));

        Block system = MakeSection(Tx(L"IDS_FLY_SYSTEM", L"SYSTEM"));
        if (cpu.process_count)
            system.rows.push_back(MakeRow(Tx(L"IDS_FLY_PROCESSES", L"Processes"), Count(static_cast<unsigned long long>(cpu.process_count.value)), pal.primary));
        if (cpu.thread_count)
            system.rows.push_back(MakeRow(Tx(IDS_FLY_THREADS_ROW, L"Threads"), Count(static_cast<unsigned long long>(cpu.thread_count.value)), pal.primary));
        if (cpu.handle_count)
            system.rows.push_back(MakeRow(Tx(L"IDS_FLY_HANDLES", L"Handles"), Count(static_cast<unsigned long long>(cpu.handle_count.value)), pal.primary));
        if (cpu.uptime_seconds)
            system.rows.push_back(MakeRow(Tx(L"IDS_FLY_UP_TIME", L"Up time"), DF::Duration(cpu.uptime_seconds.value), pal.primary));
        Add(m.right, std::move(system));
    }

    void CpuThreads(Model& m, const BuildContext& c, const CpuDetail& cpu)
    {
        const Palette& pal = c.pal;
        const bool light = c.light;
        const std::vector<CoreCard> cards = CoreCards(cpu, light);
        if (cards.size() > 32 || cards.empty())
        {
            //Very many cores: one compact cell per logical processor
            if (!cpu.thread_loads.empty())
            {
                Block heat;
                heat.kind = BlockKind::Heat;
                heat.caption = Tx(IDS_FLY_THREADS, L"THREADS");
                heat.note = TxFormat(IDS_FLY_LOGICAL_PROCESSORS, L"<%1%> logical processors", { std::to_wstring(cpu.thread_loads.size()) });
                heat.loads = cpu.thread_loads;
                m.top.push_back(std::move(heat));
            }
        }
        else
        {
            //AMD: one group per CCD (one L3 per CCD); other CPUs: one group
            const int groups = (cpu.l3_cache && cpu.l3_cache.value.instances > 1 && cpu.l3_cache.value.instances <= 16
                && cards.size() % static_cast<size_t>(cpu.l3_cache.value.instances) == 0) ? cpu.l3_cache.value.instances : 1;
            const size_t per_group = cards.size() / static_cast<size_t>(groups);
            const bool amd = cpu.vendor && cpu.vendor.value == L"AMD";
            for (int g = 0; g < groups; g++)
            {
                Block block;
                block.kind = BlockKind::Cores;
                if (groups == 1)
                {
                    block.caption = Tx(L"IDS_FLY_CORES_CAPTION", L"CORES");
                    if (cpu.cores && cpu.threads)
                        block.note = TxFormat(IDS_FLY_CORES_THREADS, L"<%1%> cores · <%2%> threads", { std::to_wstring(cpu.cores.value), std::to_wstring(cpu.threads.value) });
                }
                else
                {
                    block.caption = amd ? TxFormat(L"IDS_FLY_CCD_N", L"CCD <%1%>", { std::to_wstring(g + 1) })
                        : TxFormat(L"IDS_FLY_CLUSTER_N", L"CLUSTER <%1%>", { std::to_wstring(g + 1) });
                    block.note = TxFormat(L"IDS_FLY_N_CORES", L"<%1%> cores", { std::to_wstring(per_group) });
                }
                block.cores.assign(cards.begin() + static_cast<std::ptrdiff_t>(per_group * static_cast<size_t>(g)),
                    cards.begin() + static_cast<std::ptrdiff_t>(per_group * static_cast<size_t>(g + 1)));
                m.top.push_back(std::move(block));
            }
        }

        // Separate per-core sensors from package-level sensors so the two columns stay compact and balanced,
        // per-core temperatures are not repeated under TEMPERATURES, and per-core clocks/temps/power/VID sit
        // in one full-width table below.
        struct PerCoreRow
        {
            DetailFloat clock_mhz;
            DetailFloat temp_c;
            DetailFloat power_w;
            DetailFloat vid_v;
        };
        std::map<int, PerCoreRow> per_core;
        bool any_core_clock = false, any_core_temp = false, any_core_power = false, any_core_vid = false;
        for (size_t i = 0; i < cpu.core_clocks.size(); i++)
        {
            const int n = ParseCoreSensorNumber(cpu.core_clocks[i].name);
            const int key = (n > 0) ? n : static_cast<int>(i + 1);
            per_core[key].clock_mhz.Set(cpu.core_clocks[i].value);
            any_core_clock = true;
        }
        std::vector<DetailSensorValue> pkg_temps;
        for (const auto& s : cpu.temperatures)
        {
            const int n = ParseCoreSensorNumber(s.name);
            if (n > 0)
            {
                per_core[n].temp_c.Set(s.value);
                any_core_temp = true;
            }
            else
                pkg_temps.push_back(s);
        }
        std::vector<DetailSensorValue> pkg_powers;
        for (const auto& s : cpu.powers)
        {
            const int n = ParseCoreSensorNumber(s.name);
            if (n > 0)
            {
                per_core[n].power_w.Set(s.value);
                any_core_power = true;
            }
            else
                pkg_powers.push_back(s);
        }
        std::vector<DetailSensorValue> pkg_voltages;
        for (const auto& s : cpu.voltages)
        {
            const int n = ParseCoreSensorNumber(s.name);
            if (n > 0)
            {
                per_core[n].vid_v.Set(s.value);
                any_core_vid = true;
            }
            else
                pkg_voltages.push_back(s);
        }

        Block temperatures = MakeSection(Tx(IDS_FLY_TEMPERATURES, L"TEMPERATURES"));
        SensorRows(temperatures.rows, pkg_temps, Temp, true, light, pal.primary);
        if (temperatures.rows.empty() && !any_core_temp)
        {
            const std::wstring hint = CpuDriverHint(c.state);
            if (!hint.empty())
                temperatures.rows.push_back(MakeHint(hint));
            else
                AddSensorHint(temperatures.rows, c.state, false, IDS_FLY_TURN_ON_HW, L"Turn on hardware monitoring in the options for sensor details");
        }
        Add(m.left, std::move(temperatures));

        Block clocks = MakeSection(Tx(L"IDS_FLY_CLOCKS", L"CLOCKS"));
        if (cpu.clock_ghz)
            clocks.rows.push_back(MakeRow(Tx(L"IDS_FLY_AVERAGE_CLOCK", L"Average"), DF::ClockGhz(cpu.clock_ghz.value), pal.primary));
        if (cpu.max_clock_seen_mhz)
            clocks.rows.push_back(MakeRow(Tx(L"IDS_FLY_MAX_CLOCK_SEEN", L"Highest clock seen"), DF::ClockGhz(cpu.max_clock_seen_mhz.value / 1000.f), pal.primary));
        if (cpu.base_clock_mhz)
            clocks.rows.push_back(MakeRow(Tx(L"IDS_FLY_BASE_CLOCK", L"Base clock"), DF::ClockGhz(cpu.base_clock_mhz.value / 1000.f), pal.primary));
        if (cpu.bus_clock_mhz)
            clocks.rows.push_back(MakeRow(Tx(L"IDS_FLY_BUS_CLOCK", L"Bus clock"), Fmt(L"%.1f MHz", cpu.bus_clock_mhz.value), pal.primary));
        Add(m.left, std::move(clocks));

        Block powers = MakeSection(Tx(L"IDS_FLY_POWER_CAPTION", L"POWER"));
        SensorRows(powers.rows, pkg_powers, PowerText, false, light, pal.primary);
        Add(m.right, std::move(powers));
        Block voltages = MakeSection(Tx(IDS_FLY_VOLTAGES, L"VOLTAGES"));
        SensorRows(voltages.rows, pkg_voltages, VoltText, false, light, pal.primary);
        Add(m.right, std::move(voltages));
        if (pkg_powers.empty() && pkg_voltages.empty() && !any_core_power && !any_core_vid)
        {
            Block power = MakeSection(Tx(L"IDS_FLY_POWER_CAPTION", L"POWER"));
            const std::wstring hint = CpuDriverHint(c.state);
            if (!hint.empty())
                power.rows.push_back(MakeHint(hint));
            else
                AddSensorHint(power.rows, c.state, false, IDS_FLY_TURN_ON_HW, L"Turn on hardware monitoring in the options for sensor details");
            Add(m.right, std::move(power));
        }

        // Full-width per-core table when per-core power/VID exist (or >32 cores without core cards)
        if (!per_core.empty() && (any_core_power || any_core_vid || (cards.size() > 32 && (any_core_clock || any_core_temp))))
        {
            Block table;
            table.kind = BlockKind::Table;
            table.caption = Tx(L"IDS_FLY_PER_CORE_CAPTION", L"PER-CORE READINGS");
            table.note = TxFormat(L"IDS_FLY_N_CORES", L"<%1%> cores", { std::to_wstring(per_core.size()) });
            const std::wstring col_core = Tx(L"IDS_FLY_COL_CORE", L"Core");
            const std::wstring col_clock = Tx(IDS_FLY_CLOCK, L"Clock");
            const std::wstring col_temp = Tx(L"IDS_FLY_COL_TEMP", L"Temp");
            const std::wstring col_power = Tx(IDS_FLY_POWER, L"Power");
            const std::wstring col_vid = L"VID";
            table.columns = { { col_core, 0.f } };
            if (any_core_clock) table.columns.push_back({ col_clock, 84.f });
            if (any_core_temp)  table.columns.push_back({ col_temp, 68.f });
            if (any_core_power) table.columns.push_back({ col_power, 72.f });
            if (any_core_vid)   table.columns.push_back({ col_vid, 72.f });
            const wchar_t* dash = L"–";
            for (const auto& kv : per_core)
            {
                const int core_num = kv.first;
                const PerCoreRow& pc = kv.second;
                TableRow row;
                const std::wstring name = TxFormat(L"IDS_FLY_CORE_N", L"Core <%1%>", { std::to_wstring(core_num) });
                row.id = L"core:" + std::to_wstring(core_num);
                row.cells.push_back(name);
                std::wstring copy_parts = name;
                auto add_part = [&](const std::wstring& val)
                {
                    row.cells.push_back(val);
                    copy_parts += L" · " + val;
                };
                if (any_core_clock) add_part(pc.clock_mhz ? DF::ClockGhz(pc.clock_mhz.value / 1000.f) : dash);
                if (any_core_temp)  add_part(pc.temp_c ? Temp(pc.temp_c.value) : dash);
                if (any_core_power) add_part(pc.power_w ? PowerText(pc.power_w.value) : dash);
                if (any_core_vid)   add_part(pc.vid_v ? VoltText(pc.vid_v.value) : dash);
                row.copy_value = copy_parts;
                row.copy_row = copy_parts;
                table.table.push_back(std::move(row));
            }
            Add(m.bottom, std::move(table));
        }

        //Footer: the busiest thread
        int busiest = -1;
        for (size_t i = 0; i < cpu.thread_loads.size(); i++)
        {
            if (busiest < 0 || cpu.thread_loads[i] > cpu.thread_loads[static_cast<size_t>(busiest)])
                busiest = static_cast<int>(i);
        }
        if (busiest >= 0)
            m.footer = TxFormat(L"IDS_FLY_BUSIEST_THREAD", L"Busiest thread: T<%1%> · <%2%>", { std::to_wstring(busiest), Percent(cpu.thread_loads[static_cast<size_t>(busiest)]) });
    }

    void CpuProcesses(Model& m, const BuildContext& c, const CpuDetail& cpu)
    {
        const Palette& pal = c.pal;
        const std::wstring note = cpu.process_count ? TxFormat(L"IDS_FLY_BY_CPU_OF", L"by CPU · <%1%> running", { Count(static_cast<unsigned long long>(cpu.process_count.value)) })
            : Tx(L"IDS_FLY_BY_CPU", L"by CPU");
        Block table = ProcessTable(cpu.top_processes, true, c.just_opened, note);
        Add(m.top, std::move(table));

        Block system = MakeSection(Tx(L"IDS_FLY_SYSTEM", L"SYSTEM"));
        if (cpu.process_count)
            system.rows.push_back(MakeRow(Tx(L"IDS_FLY_PROCESSES", L"Processes"), Count(static_cast<unsigned long long>(cpu.process_count.value)), pal.primary));
        if (cpu.thread_count)
            system.rows.push_back(MakeRow(Tx(IDS_FLY_THREADS_ROW, L"Threads"), Count(static_cast<unsigned long long>(cpu.thread_count.value)), pal.primary));
        if (cpu.handle_count)
            system.rows.push_back(MakeRow(Tx(L"IDS_FLY_HANDLES", L"Handles"), Count(static_cast<unsigned long long>(cpu.handle_count.value)), pal.primary));
        Add(m.left, std::move(system));

        Block now = MakeSection(Tx(L"IDS_FLY_NOW", L"NOW"));
        if (cpu.usage)
            now.rows.push_back(MakeRow(Tx(IDS_FLY_USAGE, L"Usage"), Percent(cpu.usage.value), CTaskBarModernLayout::UsageColor(ClampPercent(cpu.usage.value), c.light)));
        if (cpu.clock_ghz)
            now.rows.push_back(MakeRow(Tx(IDS_FLY_CLOCK, L"Clock"), DF::ClockGhz(cpu.clock_ghz.value), pal.primary));
        if (cpu.uptime_seconds)
            now.rows.push_back(MakeRow(Tx(L"IDS_FLY_UP_TIME", L"Up time"), DF::Duration(cpu.uptime_seconds.value), pal.primary));
        Add(m.right, std::move(now));
    }

    void BuildCpu(Model& m, const BuildContext& c)
    {
        const CpuDetail cpu = CDetailData::Instance().GetCpu();
        const COLORREF accent = RingAccent(RingKind::CPU, Vivid(TDI_CPU, c.light), c.light);
        m.title = L"CPU";
        m.title_color = c.pal.primary;
        m.subtitle = cpu.name ? cpu.name.value : (cpu.full_name ? cpu.full_name.value : L"");
        if (cpu.cores && cpu.threads)
            m.subtitle += (m.subtitle.empty() ? L"" : L" · ") + TxFormat(IDS_FLY_CORES_THREADS, L"<%1%> cores · <%2%> threads",
                { std::to_wstring(cpu.cores.value), std::to_wstring(cpu.threads.value) });
        m.ring_kind = HeaderRing::Usage;
        m.ring_color = accent;
        if (cpu.usage)
        {
            m.ring_percent = ClampPercent(cpu.usage.value);
            m.ring_text = std::to_wstring(m.ring_percent);
            m.ring_text_color = CTaskBarModernLayout::UsageColor(m.ring_percent, c.light);
        }
        m.tabs = { Tx(L"IDS_FLY_TAB_OVERVIEW", L"Overview"), Tx(L"IDS_FLY_TAB_THREADS", L"Threads"), Tx(L"IDS_FLY_TAB_PROCESSES", L"Processes") };
        m.no_graph = true;
        if (cpu.peak_usage.valid)
        {
            m.footer = PeakText(cpu.peak_usage, Percent(cpu.peak_usage.value));
            if (cpu.peak_temperature.valid)
                m.footer += L" · " + Temp(cpu.peak_temperature.value);
        }
        m.link = LinkText(IDS_FLY_TASK_MANAGER, L"Task Manager");
        m.link_action = LINK_TASK_MANAGER;
        switch (c.tab)
        {
        case 1: CpuThreads(m, c, cpu); break;
        case 2: CpuProcesses(m, c, cpu); break;
        default: m.no_graph = false; CpuOverview(m, c, cpu, accent); break;
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // GPU

    void BuildGpu(Model& m, const BuildContext& c)
    {
        const GpuDetail gpu = CDetailData::Instance().GetGpu();
        const Palette& pal = c.pal;
        const bool light = c.light;
        const COLORREF accent = RingAccent(RingKind::GPU, Vivid(TDI_GPU_USAGE, light), light);
        m.title = L"GPU";
        m.title_color = pal.primary;
        if (gpu.name)
            m.subtitle = gpu.name.value;
        if (gpu.vram_total)
            m.subtitle += (m.subtitle.empty() ? L"" : L" · ") + DF::Bytes(gpu.vram_total.value);
        m.ring_kind = HeaderRing::Usage;
        m.ring_color = accent;
        if (gpu.usage)
        {
            m.ring_percent = ClampPercent(gpu.usage.value);
            m.ring_text = std::to_wstring(m.ring_percent);
            m.ring_text_color = CTaskBarModernLayout::UsageColor(m.ring_percent, light);
        }
        m.tabs = { Tx(L"IDS_FLY_TAB_OVERVIEW", L"Overview"), Tx(L"IDS_FLY_TAB_ENGINES", L"Engines") };
        if (gpu.peak_usage.valid)
        {
            m.footer = PeakText(gpu.peak_usage, Percent(gpu.peak_usage.value));
            if (gpu.peak_temperature.valid)
                m.footer += L" · " + Temp(gpu.peak_temperature.value);
        }
        m.link = LinkText(IDS_FLY_GRAPHICS_SETTINGS, L"Graphics settings");
        m.link_action = LINK_GRAPHICS_SETTINGS;
        const bool sensors_shown = gpu.temperature || gpu.power || gpu.hot_spot || gpu.vram_used || gpu.core_clock_mhz;

        if (c.tab == 1)
        {
            m.no_graph = true;
            Block engines = MakeSection(Tx(L"IDS_FLY_ENGINES", L"ENGINES"));
            auto engine = [&](const std::wstring& name, const DetailFloat& value)
            {
                if (value)
                    engines.rows.push_back(MakeBarRow(name, Percent(value.value), pal.primary, value.value / 100.f, accent));
            };
            if (!gpu.loads.empty())
            {
                for (const auto& load : gpu.loads)
                    engines.rows.push_back(MakeBarRow(load.name, Percent(load.value), pal.primary, load.value / 100.f, accent));
            }
            else
            {
                engine(L"3D", gpu.load_3d);
                engine(Tx(L"IDS_FLY_ENGINE_COPY", L"Copy"), gpu.load_copy);
                engine(Tx(L"IDS_FLY_ENGINE_DECODE", L"Video decode"), gpu.load_video_decode);
                engine(Tx(L"IDS_FLY_ENGINE_ENCODE", L"Video encode"), gpu.load_video_encode);
                engine(Tx(L"IDS_FLY_ENGINE_VIDEO", L"Video engine"), gpu.load_video_engine);
                engine(Tx(L"IDS_FLY_ENGINE_MEMORY", L"Memory controller"), gpu.load_memory_controller);
                engine(Tx(L"IDS_FLY_ENGINE_BUS", L"Bus interface"), gpu.load_bus);
            }
            if (engines.rows.empty())
                AddSensorHint(engines.rows, c.state, false, IDS_FLY_TURN_ON_HW, L"Turn on hardware monitoring in the options for sensor details");
            if (engines.rows.empty())
                engines.rows.push_back(MakeHint(Tx(L"IDS_FLY_NO_ENGINE_LOADS", L"This GPU reports no engine loads")));
            Add(m.left, std::move(engines));

            Block temperatures = MakeSection(Tx(IDS_FLY_TEMPERATURES, L"TEMPERATURES"));
            SensorRows(temperatures.rows, gpu.temperatures, Temp, true, light, pal.primary);
            Add(m.right, std::move(temperatures));
            Block clocks = MakeSection(Tx(L"IDS_FLY_CLOCKS", L"CLOCKS"));
            SensorRows(clocks.rows, gpu.clocks, MhzText, false, light, pal.primary);
            Add(m.right, std::move(clocks));
            Block powers = MakeSection(Tx(L"IDS_FLY_POWER_CAPTION", L"POWER"));
            SensorRows(powers.rows, gpu.powers, PowerText, false, light, pal.primary);
            Add(m.right, std::move(powers));
            Block fans = MakeSection(Tx(IDS_RING_FANS, L"FANS"));
            for (const auto& fan : gpu.fans)
                fans.rows.push_back(MakeRow(fan.name, FanValue(fan), pal.primary));
            Add(m.right, std::move(fans));
            return;
        }

        SetGraph(m, gpu.usage_history, accent, 100.f, PercentValue, IDS_FLY_GRAPH_GPU, L"GPU usage, last 60 seconds");
        m.left.push_back(GraphBlock());
        std::vector<Tile> tiles;
        if (gpu.usage)
            tiles.push_back({ Tx(IDS_FLY_USAGE, L"Usage"), Percent(gpu.usage.value), CTaskBarModernLayout::UsageColor(ClampPercent(gpu.usage.value), light) });
        if (gpu.temperature)
            tiles.push_back({ Tx(IDS_FLY_TEMPERATURE, L"Temperature"), Temp(gpu.temperature.value), CTaskBarModernLayout::TemperatureColor(gpu.temperature.value, light) });
        if (gpu.power)
            tiles.push_back({ Tx(IDS_FLY_POWER, L"Power"), DF::Power(gpu.power.value), pal.primary });
        if (gpu.vram_used)
            tiles.push_back({ Tx(L"IDS_FLY_VIDEO_MEMORY", L"Video memory"), DF::Bytes(gpu.vram_used.value), pal.primary });
        if (tiles.size() < 4 && gpu.hot_spot)
            tiles.push_back({ Tx(IDS_FLY_HOT_SPOT, L"Hot spot"), Temp(gpu.hot_spot.value), CTaskBarModernLayout::TemperatureColor(gpu.hot_spot.value, light) });
        if (tiles.size() < 4 && gpu.core_clock_mhz)
            tiles.push_back({ Tx(IDS_FLY_CORE_CLOCK, L"Core clock"), DF::ClockMhz(gpu.core_clock_mhz.value), pal.primary });
        if (tiles.size() > 4)
            tiles.resize(4);
        Add(m.left, TilesBlock(std::move(tiles)));

        Block memory = MakeSection(Tx(IDS_FLY_MEMORY, L"MEMORY"));
        if (gpu.vram_used && gpu.vram_total)
        {
            const float fraction = gpu.vram_used_percent ? gpu.vram_used_percent.value / 100.f
                : static_cast<float>(static_cast<double>(gpu.vram_used.value) / static_cast<double>((std::max)(1ULL, gpu.vram_total.value)));
            memory.rows.push_back(MakeBarRow(Tx(IDS_FLY_DEDICATED, L"Dedicated"), DF::BytesPair(gpu.vram_used.value, gpu.vram_total.value), pal.primary, fraction, accent));
        }
        else if (gpu.vram_used)
            memory.rows.push_back(MakeRow(Tx(IDS_FLY_DEDICATED_USED, L"Dedicated used"), DF::Bytes(gpu.vram_used.value), pal.primary));
        else if (gpu.vram_total)
            memory.rows.push_back(MakeRow(Tx(IDS_FLY_DEDICATED, L"Dedicated"), DF::Bytes(gpu.vram_total.value), pal.primary));
        if (gpu.shared_memory_used && gpu.shared_memory_total)
            memory.rows.push_back(MakeRow(Tx(L"IDS_FLY_SHARED", L"Shared"), DF::BytesPair(gpu.shared_memory_used.value, gpu.shared_memory_total.value), pal.primary));
        else if (gpu.shared_memory_total)
            memory.rows.push_back(MakeRow(Tx(L"IDS_FLY_SHARED", L"Shared"), DF::Bytes(gpu.shared_memory_total.value), pal.primary));
        Add(m.right, std::move(memory));

        Block clocks = MakeSection(Tx(L"IDS_FLY_CLOCKS", L"CLOCKS"));
        if (gpu.core_clock_mhz)
            clocks.rows.push_back(MakeRow(Tx(IDS_FLY_CORE_CLOCK, L"Core clock"), DF::ClockMhz(gpu.core_clock_mhz.value), pal.primary));
        if (gpu.memory_clock_mhz)
            clocks.rows.push_back(MakeRow(Tx(IDS_FLY_MEMORY_CLOCK, L"Memory clock"), DF::ClockMhz(gpu.memory_clock_mhz.value), pal.primary));
        Add(m.right, std::move(clocks));

        Block thermals = MakeSection(Tx(L"IDS_FLY_THERMALS", L"THERMALS AND FAN"));
        if (gpu.hot_spot)
            thermals.rows.push_back(MakeRow(Tx(IDS_FLY_HOT_SPOT, L"Hot spot"), Temp(gpu.hot_spot.value), CTaskBarModernLayout::TemperatureColor(gpu.hot_spot.value, light)));
        if (gpu.memory_junction)
            thermals.rows.push_back(MakeRow(Tx(L"IDS_FLY_MEMORY_JUNCTION", L"Memory junction"), Temp(gpu.memory_junction.value), CTaskBarModernLayout::TemperatureColor(gpu.memory_junction.value, light)));
        if (gpu.fan_rpm)
        {
            std::wstring value = FanText(gpu.fan_rpm.value);
            if (gpu.fan_percent)
                value += L" · " + TxFormat(L"IDS_FLY_DUTY_VALUE", L"<%1%>% duty", { Fmt(L"%.0f", gpu.fan_percent.value) });
            thermals.rows.push_back(MakeRow(Tx(IDS_FLY_FAN, L"Fan"), value, pal.primary));
        }
        AddSensorHint(thermals.rows, c.state, sensors_shown, IDS_FLY_TURN_ON_HW, L"Turn on hardware monitoring in the options for sensor details");
        Add(m.right, std::move(thermals));

        if (gpu.power_limit)
        {
            Block power = MakeSection(Tx(L"IDS_FLY_POWER_CAPTION", L"POWER"));
            power.rows.push_back(MakeRow(Tx(L"IDS_FLY_POWER_LIMIT", L"Power limit"), DF::Power(gpu.power_limit.value), pal.primary));
            Add(m.right, std::move(power));
        }

        Block bus = MakeSection(Tx(L"IDS_FLY_PCIE", L"PCI EXPRESS"));
        if (gpu.pcie_current_gen && gpu.pcie_current_width)
            bus.rows.push_back(MakeRow(Tx(L"IDS_FLY_LINK_NOW", L"Link now"), DF::Pcie(gpu.pcie_current_gen.value, gpu.pcie_current_width.value), pal.primary));
        if (gpu.pcie_max_gen && gpu.pcie_max_width)
            bus.rows.push_back(MakeRow(Tx(L"IDS_FLY_LINK_MAX", L"Link maximum"), DF::Pcie(gpu.pcie_max_gen.value, gpu.pcie_max_width.value), pal.primary));
        if (gpu.pcie_rx)
            bus.rows.push_back(MakeRow(Tx(L"IDS_FLY_PCIE_RX", L"Receive"), DF::Speed(gpu.pcie_rx.value), pal.primary));
        if (gpu.pcie_tx)
            bus.rows.push_back(MakeRow(Tx(L"IDS_FLY_PCIE_TX", L"Transmit"), DF::Speed(gpu.pcie_tx.value), pal.primary));
        if (gpu.load_bus)
            bus.rows.push_back(MakeRow(Tx(L"IDS_FLY_BUS_LOAD", L"Bus load"), Percent(gpu.load_bus.value), pal.primary));
        Add(m.right, std::move(bus));

        Block driver = MakeSection(Tx(L"IDS_FLY_DRIVER", L"DRIVER"));
        if (gpu.driver_version_vendor)
            driver.rows.push_back(MakeRow(Tx(L"IDS_FLY_VERSION", L"Version"), gpu.driver_version_vendor.value, pal.primary));
        if (gpu.driver_version)
            driver.rows.push_back(MakeRow(Tx(L"IDS_FLY_WINDOWS_VERSION", L"Windows version"), gpu.driver_version.value, pal.primary));
        if (gpu.driver_date)
            driver.rows.push_back(MakeRow(Tx(L"IDS_FLY_DATE", L"Date"), gpu.driver_date.value, pal.primary));
        if (gpu.vendor)
            driver.rows.push_back(MakeRow(Tx(L"IDS_FLY_VENDOR", L"Vendor"), gpu.vendor.value + L" · " + (gpu.integrated ? Tx(L"IDS_FLY_INTEGRATED", L"integrated")
                : Tx(L"IDS_FLY_DEDICATED_GPU", L"dedicated")), pal.primary));
        Add(m.right, std::move(driver));
    }

    /////////////////////////////////////////////////////////////////////////
    // RAM

    std::wstring MemoryTypeName(int smbios_type)
    {
        switch (smbios_type)
        {
        case 20: return L"DDR";
        case 21: return L"DDR2";
        case 24: return L"DDR3";
        case 26: return L"DDR4";
        case 27: return L"LPDDR";
        case 28: return L"LPDDR2";
        case 29: return L"LPDDR3";
        case 30: return L"LPDDR4";
        case 34: return L"DDR5";
        case 35: return L"LPDDR5";
        default: return {};
        }
    }

    void BuildRam(Model& m, const BuildContext& c)
    {
        const RamDetail ram = CDetailData::Instance().GetRam();
        const Palette& pal = c.pal;
        const bool light = c.light;
        const COLORREF accent = RingAccent(RingKind::RAM, Vivid(TDI_MEMORY, light), light);
        m.title = L"RAM";
        m.title_color = pal.primary;
        if (ram.description)
            m.subtitle = ram.description.value;
        else if (ram.total)
            m.subtitle = DF::Bytes(ram.total.value);
        m.ring_kind = HeaderRing::Usage;
        m.ring_color = accent;
        const int percent = ram.used_percent ? ClampPercent(ram.used_percent.value) : -1;
        if (percent >= 0)
        {
            m.ring_percent = percent;
            m.ring_text = std::to_wstring(percent);
            m.ring_text_color = CTaskBarModernLayout::RamUsageColor(percent, light);
        }
        m.tabs = { Tx(L"IDS_FLY_TAB_OVERVIEW", L"Overview"), Tx(L"IDS_FLY_TAB_MODULES", L"Modules"), Tx(L"IDS_FLY_TAB_PROCESSES", L"Processes") };
        if (ram.peak_usage.valid)
            m.footer = PeakText(ram.peak_usage, Percent(ram.peak_usage.value));
        m.link = LinkText(IDS_FLY_TASK_MANAGER, L"Task Manager");
        m.link_action = LINK_TASK_MANAGER;
        m.no_graph = true;
        const std::wstring dimm_hint = ram.dimm_temperatures.empty() ? DriverHint(c.state, IDS_FLY_DIMM_NEED_ADMIN,
            L"Module temperatures need CheckIT to run as administrator (PawnIO driver)", IDS_FLY_DIMM_NEED_PAWNIO, L"Module temperatures need the PawnIO driver (pawnio.eu)") : std::wstring{};

        if (c.tab == 1)
        {
            //Modules: a summary, then one card per module
            std::vector<Tile> tiles;
            if (ram.installed)
                tiles.push_back({ Tx(L"IDS_FLY_INSTALLED", L"Installed"), DF::Bytes(ram.installed.value), pal.primary });
            if (ram.memory_type)
                tiles.push_back({ Tx(IDS_RING_TYPE, L"Type"), ram.memory_type.value, pal.primary });
            if (ram.configured_speed_mts)
                tiles.push_back({ Tx(IDS_RING_SPEED, L"Speed"), Fmt(L"%d MT/s", ram.configured_speed_mts.value), pal.primary });
            if (ram.module_count)
                tiles.push_back({ Tx(IDS_FLY_MODULES, L"Modules"), ram.module_size ? Fmt(L"%d × ", ram.module_count.value) + DF::Bytes(ram.module_size.value)
                    : std::to_wstring(ram.module_count.value), pal.primary });
            Add(m.top, TilesBlock(std::move(tiles), 4));
            for (size_t i = 0; i < ram.modules.size(); i++)
            {
                const DetailMemoryModule& module = ram.modules[i];
                Block card;
                card.kind = BlockKind::Card;
                card.caption = module.locator.empty() ? TxFormat(L"IDS_FLY_MODULE_N", L"Module <%1%>", { std::to_wstring(i + 1) }) : module.locator;
                card.id = L"dimm:" + card.caption + std::to_wstring(i);
                card.icon = 0xEEA0;     // Memory chip (Segoe Fluent Icons); Segoe MDL2 Assets has no such glyph: no icon there
                //The module's own temperature on its title (heat-coloured, with a thermometer); without one, its size
                const bool has_temperature = ram.dimm_temperatures.size() == ram.modules.size();
                if (has_temperature)
                {
                    const float t = ram.dimm_temperatures[i].value;
                    card.badge = Temp(t);
                    card.badge_temperature = true;
                    card.badge_color = CTaskBarModernLayout::TemperatureColor(t, light);
                    if (module.capacity > 0)
                        card.rows.push_back(MakeRow(Tx(L"IDS_FLY_SIZE", L"Size"), DF::Bytes(module.capacity), pal.primary));
                }
                else
                    card.badge = DF::Bytes(module.capacity);
                if (!module.bank.empty())
                    card.rows.push_back(MakeRow(Tx(L"IDS_FLY_BANK", L"Bank"), module.bank, pal.primary));
                if (!module.manufacturer.empty())
                    card.rows.push_back(MakeRow(Tx(L"IDS_FLY_MANUFACTURER", L"Manufacturer"), module.manufacturer, pal.primary));
                if (!module.part_number.empty())
                    card.rows.push_back(MakeRow(Tx(L"IDS_FLY_PART_NUMBER", L"Part number"), module.part_number, pal.primary));
                const std::wstring type = MemoryTypeName(module.smbios_type);
                if (!type.empty())
                    card.rows.push_back(MakeRow(Tx(IDS_RING_TYPE, L"Type"), type, pal.primary));
                if (module.configured_speed_mts > 0)
                {
                    std::wstring speed = Fmt(L"%d MT/s", module.configured_speed_mts);
                    if (module.speed_mts > 0 && module.speed_mts != module.configured_speed_mts)
                        speed += L" · " + TxFormat(L"IDS_FLY_RATED", L"rated <%1%>", { Fmt(L"%d", module.speed_mts) });
                    card.rows.push_back(MakeRow(Tx(IDS_RING_SPEED, L"Speed"), speed, pal.primary));
                }
                else if (module.speed_mts > 0)
                    card.rows.push_back(MakeRow(Tx(IDS_RING_SPEED, L"Speed"), Fmt(L"%d MT/s", module.speed_mts), pal.primary));
                if (module.configured_voltage > 0.f)
                    card.rows.push_back(MakeRow(Tx(L"IDS_FLY_VOLTAGE", L"Voltage"), Fmt(L"%.2f V", module.configured_voltage), pal.primary));
                Add(i % 2 == 0 ? m.left : m.right, std::move(card));
            }
            if (!ram.dimm_temperatures.empty() && ram.dimm_temperatures.size() != ram.modules.size())
            {
                Block temps = MakeSection(Tx(IDS_FLY_MODULE_TEMPS, L"MODULE TEMPERATURES"));
                SensorRows(temps.rows, ram.dimm_temperatures, Temp, true, light, pal.primary);
                Add(m.left, std::move(temps));
            }
            if (ram.modules.empty())
            {
                std::wstring msg = CDetailData::Instance().IsStaticInfoReady()
                    ? Tx(L"IDS_FLY_NO_MODULES", L"Windows reports no memory modules on this PC")
                    : Tx(L"IDS_FLY_READING_INFO", L"Reading hardware information…");
                std::vector<ActionButton> actions;
                if (!dimm_hint.empty())
                {
                    msg += L"\n" + dimm_hint;
                    if (NeedsAdminOrDriver(c.state))
                        actions.push_back(RestartAdminButton());
                }
                Add(m.bottom, MakeEmpty(Tx(L"IDS_FLY_MODULES_CAPTION", L"MODULES"), msg, std::move(actions)));
            }
            else if (!dimm_hint.empty())
            {
                std::vector<ActionButton> actions;
                if (NeedsAdminOrDriver(c.state))
                    actions.push_back(RestartAdminButton());
                Add(m.bottom, MakeEmpty(Tx(IDS_FLY_MODULE_TEMPS, L"MODULE TEMPERATURES"), dimm_hint, std::move(actions)));
            }
            return;
        }
        if (c.tab == 2)
        {
            const std::wstring note = Tx(L"IDS_FLY_BY_MEMORY", L"by memory (private working set)");
            Add(m.top, ProcessTable(ram.top_processes, false, c.just_opened, note));
            Block left = MakeSection(Tx(IDS_FLY_MEMORY, L"MEMORY"));
            if (ram.used)
                left.rows.push_back(MakeRow(Tx(IDS_FLY_IN_USE, L"In use"), DF::Bytes(ram.used.value), CTaskBarModernLayout::RamUsageColor(percent, light)));
            if (ram.available)
                left.rows.push_back(MakeRow(Tx(IDS_FLY_AVAILABLE, L"Available"), DF::Bytes(ram.available.value), pal.primary));
            if (ram.cached)
                left.rows.push_back(MakeRow(Tx(IDS_FLY_CACHED, L"Cached"), DF::Bytes(ram.cached.value), pal.primary));
            Add(m.left, std::move(left));
            Block right = MakeSection(Tx(L"IDS_FLY_COMMIT_CAPTION", L"COMMIT"));
            if (ram.committed && ram.commit_limit)
                right.rows.push_back(MakeRow(Tx(IDS_FLY_COMMITTED, L"Committed"), DF::BytesPair(ram.committed.value, ram.commit_limit.value), pal.primary));
            Add(m.right, std::move(right));
            return;
        }

        m.no_graph = false;
        SetGraph(m, ram.usage_history, accent, 100.f, PercentValue, IDS_FLY_GRAPH_RAM, L"Memory in use, last 60 seconds");
        m.left.push_back(GraphBlock());
        std::vector<Tile> tiles;
        if (ram.used)
            tiles.push_back({ Tx(IDS_FLY_IN_USE, L"In use"), DF::Bytes(ram.used.value), CTaskBarModernLayout::RamUsageColor(percent, light) });
        if (ram.available)
            tiles.push_back({ Tx(IDS_FLY_AVAILABLE, L"Available"), DF::Bytes(ram.available.value), pal.primary });
        else if (ram.used && ram.total)
            tiles.push_back({ Tx(IDS_FLY_AVAILABLE, L"Available"), DF::Bytes(ram.total.value - (std::min)(ram.used.value, ram.total.value)), pal.primary });
        if (ram.committed)
            tiles.push_back({ Tx(IDS_FLY_COMMITTED, L"Committed"), DF::Bytes(ram.committed.value), pal.primary });
        if (ram.cached)
            tiles.push_back({ Tx(IDS_FLY_CACHED, L"Cached"), DF::Bytes(ram.cached.value), pal.primary });
        else if (ram.compressed)
            tiles.push_back({ Tx(L"IDS_FLY_COMPRESSED", L"Compressed"), DF::Bytes(ram.compressed.value), pal.primary });
        Add(m.left, TilesBlock(std::move(tiles)));

        if (ram.in_use && ram.modified && ram.standby && ram.free)
        {
            Block composition;
            composition.kind = BlockKind::Composition;
            composition.caption = Tx(L"IDS_FLY_COMPOSITION", L"COMPOSITION");
            const COLORREF modified_color = light ? RGB(0xB4, 0x5A, 0x00) : RGB(0xF5, 0xA5, 0x24);
            const COLORREF standby_color = Blend(accent, pal.background, 0.55f);
            const COLORREF free_color = Blend(pal.subtitle, pal.background, 0.45f);
            composition.parts = { { static_cast<double>(ram.in_use.value), accent }, { static_cast<double>(ram.modified.value), modified_color },
                { static_cast<double>(ram.standby.value), standby_color }, { static_cast<double>(ram.free.value), free_color } };
            auto legend = [&](const std::wstring& key, unsigned long long value, COLORREF dot)
            {
                Row row = MakeRow(key, DF::Bytes(value), pal.primary);
                row.has_dot = true;
                row.dot = dot;
                composition.rows.push_back(row);
            };
            legend(Tx(IDS_FLY_IN_USE, L"In use"), ram.in_use.value, accent);
            legend(Tx(L"IDS_FLY_MODIFIED", L"Modified"), ram.modified.value, modified_color);
            legend(Tx(L"IDS_FLY_STANDBY", L"Standby"), ram.standby.value, standby_color);
            legend(Tx(L"IDS_FLY_FREE", L"Free"), ram.free.value, free_color);
            m.left.push_back(std::move(composition));
        }

        Block memory = MakeSection(Tx(IDS_FLY_MEMORY, L"MEMORY"));
        if (ram.used && ram.total)
        {
            const float fraction = percent >= 0 ? static_cast<float>(percent) / 100.f
                : static_cast<float>(static_cast<double>(ram.used.value) / static_cast<double>((std::max)(1ULL, ram.total.value)));
            memory.rows.push_back(MakeBarRow(Tx(IDS_FLY_IN_USE, L"In use"), DF::BytesPair(ram.used.value, ram.total.value) + (percent >= 0 ? Fmt(L" (%d%%)", percent) : L""),
                pal.primary, fraction, accent, true));
        }
        if (ram.committed && ram.commit_limit)
            memory.rows.push_back(MakeBarRow(Tx(IDS_FLY_COMMITTED, L"Committed"), DF::BytesPair(ram.committed.value, ram.commit_limit.value), pal.primary,
                static_cast<float>(static_cast<double>(ram.committed.value) / static_cast<double>((std::max)(1ULL, ram.commit_limit.value))), accent));
        else if (ram.committed)
            memory.rows.push_back(MakeRow(Tx(IDS_FLY_COMMITTED, L"Committed"), DF::Bytes(ram.committed.value), pal.primary));
        if (ram.cached)
            memory.rows.push_back(MakeRow(Tx(IDS_FLY_CACHED, L"Cached"), DF::Bytes(ram.cached.value), pal.primary));
        if (ram.compressed)
            memory.rows.push_back(MakeRow(Tx(L"IDS_FLY_COMPRESSED", L"Compressed"), DF::Bytes(ram.compressed.value), pal.primary));
        if (ram.paged_pool)
            memory.rows.push_back(MakeRow(Tx(L"IDS_FLY_PAGED_POOL", L"Paged pool"), DF::Bytes(ram.paged_pool.value), pal.primary));
        if (ram.non_paged_pool)
            memory.rows.push_back(MakeRow(Tx(L"IDS_FLY_NON_PAGED_POOL", L"Non-paged pool"), DF::Bytes(ram.non_paged_pool.value), pal.primary));
        Add(m.right, std::move(memory));

        Block page = MakeSection(Tx(L"IDS_FLY_PAGE_FILE", L"PAGE FILE"));
        if (ram.page_file_count && ram.page_file_count.value == 0)
            page.rows.push_back(MakeHint(Tx(L"IDS_FLY_NO_PAGE_FILE", L"No page file")));
        else
        {
            if (ram.page_file_used && ram.page_file_total)
                page.rows.push_back(MakeRow(Tx(IDS_FLY_IN_USE, L"In use"), DF::BytesPair(ram.page_file_used.value, ram.page_file_total.value), pal.primary));
            if (ram.page_file_peak)
                page.rows.push_back(MakeRow(Tx(L"IDS_FLY_PEAK_ROW", L"Peak"), DF::Bytes(ram.page_file_peak.value), pal.primary));
            if (ram.page_file_count && ram.page_file_count.value > 1)
                page.rows.push_back(MakeRow(Tx(L"IDS_FLY_FILES", L"Files"), std::to_wstring(ram.page_file_count.value), pal.primary));
        }
        Add(m.right, std::move(page));

        Block hardware = MakeSection(Tx(L"IDS_FLY_HARDWARE", L"HARDWARE"));
        if (ram.installed)
            hardware.rows.push_back(MakeRow(Tx(L"IDS_FLY_INSTALLED", L"Installed"), DF::Bytes(ram.installed.value), pal.primary));
        if (ram.hardware_reserved && ram.hardware_reserved.value > 0)
            hardware.rows.push_back(MakeRow(Tx(L"IDS_FLY_HW_RESERVED", L"Hardware reserved"), DF::Bytes(ram.hardware_reserved.value), pal.primary));
        if (ram.memory_type || ram.configured_speed_mts)
        {
            std::wstring value = ram.memory_type ? ram.memory_type.value : L"";
            if (ram.configured_speed_mts)
                value += (value.empty() ? L"" : L" · ") + Fmt(L"%d MT/s", ram.configured_speed_mts.value);
            hardware.rows.push_back(MakeRow(Tx(IDS_RING_SPEED, L"Speed"), value, pal.primary));
        }
        if (ram.module_count && ram.module_size)
            hardware.rows.push_back(MakeRow(Tx(IDS_FLY_MODULES, L"Modules"), Fmt(L"%d × ", ram.module_count.value) + DF::Bytes(ram.module_size.value), pal.primary));
        else if (ram.module_count)
            hardware.rows.push_back(MakeRow(Tx(IDS_FLY_MODULES, L"Modules"), std::to_wstring(ram.module_count.value), pal.primary));
        if (ram.brand)
            hardware.rows.push_back(MakeRow(Tx(L"IDS_FLY_BRAND", L"Brand"), ram.brand.value, pal.primary));
        for (const auto& sensor : ram.dimm_temperatures)
            hardware.rows.push_back(MakeRow(sensor.name, Temp(sensor.value), CTaskBarModernLayout::TemperatureColor(sensor.value, light)));
        if (!dimm_hint.empty())
            hardware.rows.push_back(MakeHint(dimm_hint));
        else if (c.state == DetailSensorState::Waiting)
            hardware.rows.push_back(MakeHint(Tx(IDS_FLY_READING_SENSORS, L"Reading sensors…")));
        Add(m.right, std::move(hardware));
    }

    // Every connected drive, one card each: model, bus, SSD / HDD, size, temperature, health, read / write, activity
    // and its volumes (the Mainboard flyout's Drives tab and the Disks flyout)
    void AddDrives(Model& m, const BoardDetail& board, const BuildContext& c)
    {
        const Palette& pal = c.pal;
        const bool light = c.light;
        if (board.drives.empty())
        {
            Add(m.top, MakeEmpty(Tx(L"IDS_FLY_DRIVES_CAPTION", L"DRIVES"), Tx(L"IDS_FLY_NO_DRIVES", L"No drives found"), {}));
            return;
        }
        for (size_t i = 0; i < board.drives.size(); i++)
        {
            const DetailDrive& d = board.drives[i];
            std::wstring note = d.bus;
            if (d.media_known)
                note += (note.empty() ? L"" : L" · ") + std::wstring(d.ssd ? L"SSD" : L"HDD");
            if (d.size > 0)
                note += (note.empty() ? L"" : L" · ") + DF::Bytes(d.size);
            Block block = MakeSection(d.model, note);
            if (d.temperature)
                block.rows.push_back(MakeRow(Tx(IDS_FLY_TEMPERATURE, L"Temperature"), Temp(d.temperature.value),
                    CTaskBarModernLayout::TemperatureColor(d.temperature.value, light)));
            if (d.life)
                block.rows.push_back(MakeRow(Tx(L"IDS_FLY_DRIVE_HEALTH", L"Health"), DF::Percent(d.life.value), pal.primary));
            if (d.read_rate || d.write_rate)
                block.rows.push_back(MakeRow(Tx(L"IDS_FLY_DRIVE_RW", L"Read / write"),
                    DF::Speed(static_cast<unsigned long long>(d.read_rate.valid ? d.read_rate.value : 0.f)) + L" / "
                    + DF::Speed(static_cast<unsigned long long>(d.write_rate.valid ? d.write_rate.value : 0.f)), pal.primary));
            if (d.activity)
                block.rows.push_back(MakeRow(Tx(L"IDS_FLY_DRIVE_ACTIVITY", L"Activity"), DF::Percent(d.activity.value), pal.primary));
            for (const auto& v : d.volumes)
            {
                const std::wstring key = v.label.empty() ? v.root : v.root + L"  " + v.label;
                const std::wstring value = v.total > 0
                    ? TxFormat(L"IDS_FLY_VOLUME_FREE", L"<%1%> free of <%2%>", { DF::Bytes(v.free), DF::Bytes(v.total) })
                    : std::wstring(L"—");
                block.rows.push_back(MakeRow(key, value, pal.primary));
            }
            if (d.removable)
                block.rows.push_back(MakeRow(Tx(L"IDS_FLY_DRIVE_REMOVABLE", L"Removable"), Tx(L"IDS_YES", L"Yes"), pal.primary));
            if (block.rows.empty())
                block.rows.push_back(MakeHint(Tx(L"IDS_FLY_DRIVE_NO_VOLUMES", L"No volumes")));
            Add(i % 2 == 0 ? m.left : m.right, std::move(block));
        }
        if (std::none_of(board.drives.begin(), board.drives.end(), [](const DetailDrive& d) { return d.temperature.valid || d.life.valid; }))
            m.footer = Tx(L"IDS_FLY_DRIVES_NOTE", L"Temperature, health and activity need hard disk monitoring (General > Read sensors for)");
    }

    /////////////////////////////////////////////////////////////////////////
    // Disks: the drives on their own (a click on the taskbar's disk reading)

    void BuildDisk(Model& m, const BuildContext& c)
    {
        const BoardDetail board = CDetailData::Instance().GetBoard();
        const bool light = c.light;
        m.title = Tx(L"IDS_FLY_DISKS", L"Disks");
        m.title_color = c.pal.primary;
        //Subtitle: "2 drives · 2.5 TB"
        unsigned long long total = 0;
        for (const auto& d : board.drives)
            total += d.size;
        if (!board.drives.empty())
            m.subtitle = TxFormat(L"IDS_FLY_N_DRIVES", L"<%1%> drives", { std::to_wstring(board.drives.size()) })
                + (total > 0 ? L" · " + DF::Bytes(total) : std::wstring{});
        //Header ring: the hottest drive
        float hottest = -1.f;
        for (const auto& d : board.drives)
            if (d.temperature && d.temperature.value > hottest)
                hottest = d.temperature.value;
        m.ring_kind = HeaderRing::Temperature;
        if (hottest > 0.f)
        {
            m.ring_percent = ClampPercent(hottest);
            m.ring_color = CTaskBarModernLayout::HeatRingColor(hottest, light);
        }
        else
            m.ring_color = DeviceColor(DetailDevice::DISK, light);
        m.no_graph = true;
        AddDrives(m, board, c);
    }

    /////////////////////////////////////////////////////////////////////////
    // Mainboard

    void BuildBoard(Model& m, const BuildContext& c)
    {
        const BoardDetail board = CDetailData::Instance().GetBoard();
        const Palette& pal = c.pal;
        const bool light = c.light;
        const COLORREF violet = RingAccent(RingKind::BOARD, CTaskBarModernLayout::BoardColor(light), light);
        m.title = Tx(IDS_FLY_MAINBOARD, L"Mainboard");
        m.title_color = pal.primary;
        if (board.name)
            m.subtitle = board.name.value;
        m.ring_kind = HeaderRing::Temperature;
        if (board.temperature)
        {
            m.ring_percent = ClampPercent(board.temperature.value);
            m.ring_color = CTaskBarModernLayout::HeatRingColor(board.temperature.value, light);
        }
        else
            m.ring_color = violet;
        m.tabs = { Tx(L"IDS_FLY_TAB_OVERVIEW", L"Overview"), Tx(L"IDS_FLY_TAB_SENSORS", L"Sensors"), Tx(L"IDS_FLY_TAB_VOLTAGES", L"Voltages"), Tx(L"IDS_FLY_TAB_DRIVES", L"Drives") };
        if (theApp.m_general_data.wireless_bluetooth)
            m.tabs.push_back(Tx(L"IDS_FLY_TAB_BLUETOOTH", L"Bluetooth"));
        m.no_graph = true;
        if (c.tab == BOARD_TAB_BLUETOOTH)
        {
            BuildBluetoothTab(m, c);
            return;
        }
        if (board.peak_temperature.valid)
            m.footer = PeakText(board.peak_temperature, Temp(board.peak_temperature.value));

        const bool anything = board.temperature || !board.temperatures.empty() || !board.fans.empty() || !board.voltages.empty();
        //Never a blank card: the driver is the usual reason (known from the first frame), else this board has no
        //readable sensor chip (known once a snapshot is Ready)
        std::vector<Row> reasons;
        const std::wstring driver_hint = anything ? std::wstring{} : DriverHint(c.state, IDS_FLY_BOARD_NEED_ADMIN,
            L"Mainboard sensors need CheckIT to run as administrator (PawnIO driver)", IDS_FLY_BOARD_NEED_PAWNIO, L"Mainboard sensors need the PawnIO driver (pawnio.eu)");
        if (!driver_hint.empty())
            reasons.push_back(MakeHint(driver_hint));
        else
        {
            AddSensorHint(reasons, c.state, anything, IDS_FLY_TURN_ON_MB, L"Turn on mainboard monitoring in the options for sensor details");
            if (!anything && c.state == DetailSensorState::Ready)
                reasons.push_back(MakeHint(Tx(IDS_FLY_BOARD_NONE, L"No mainboard sensors found")));
        }

        if (c.tab == 3)
        {
            AddDrives(m, board, c);
            return;
        }
        if (c.tab == 1)
        {
            if (board.temperatures.empty() && board.fans.empty())
            {
                const std::wstring msg = !reasons.empty() ? reasons.front().key : Tx(IDS_FLY_BOARD_NONE, L"No mainboard sensors found");
                std::vector<ActionButton> actions;
                if (NeedsAdminOrDriver(c.state))
                    actions.push_back(RestartAdminButton());
                Add(m.top, MakeEmpty(Tx(L"IDS_FLY_SENSORS_CAPTION", L"SENSORS"), msg, std::move(actions)));
                return;
            }
            Block temperatures = MakeSection(Tx(IDS_FLY_TEMPERATURES, L"TEMPERATURES"), board.chip ? board.chip.value : L"");
            SensorRows(temperatures.rows, board.temperatures, Temp, true, light, pal.primary);
            if (temperatures.rows.empty())
                temperatures.rows.push_back(MakeHint(Tx(IDS_FLY_BOARD_NONE, L"No mainboard sensors found")));
            Add(m.left, std::move(temperatures));
            Block fans = MakeSection(Tx(IDS_RING_FANS, L"FANS"));
            for (const auto& fan : board.fans)
                fans.rows.push_back(MakeRow(fan.name, FanValue(fan), pal.primary));
            if (fans.rows.empty())
                fans.rows.push_back(MakeHint(Tx(L"IDS_FLY_NO_FAN_READINGS", L"No fan readings")));
            Add(m.right, std::move(fans));
            return;
        }
        if (c.tab == 2)
        {
            std::vector<Tile> tiles;
            for (const auto& voltage : board.voltages)
                tiles.push_back({ voltage.name, DF::Voltage(voltage.value), pal.primary });
            Add(m.top, TilesBlock(std::move(tiles), 3));
            const std::vector<DetailSensorValue>& all = board.all_voltages.empty() ? board.voltages : board.all_voltages;
            if (all.empty())
            {
                const std::wstring msg = !reasons.empty() ? reasons.front().key : Tx(IDS_FLY_BOARD_NONE, L"No mainboard sensors found");
                std::vector<ActionButton> actions;
                if (NeedsAdminOrDriver(c.state))
                    actions.push_back(RestartAdminButton());
                Add(m.top, MakeEmpty(Tx(L"IDS_FLY_ALL_VOLTAGES", L"ALL CHANNELS"), msg, std::move(actions)));
                return;
            }
            const std::wstring chip_note = board.chip ? board.chip.value : L"";
            Block first = MakeSection(Tx(L"IDS_FLY_ALL_VOLTAGES", L"ALL CHANNELS"));
            Block second = MakeSection(L"");
            const size_t half = (all.size() + 1) / 2;
            bool any_key = false;
            for (size_t i = 0; i < all.size(); i++)
            {
                Row row = MakeRow(all[i].name, DF::Voltage(all[i].value), pal.primary);
                if (all[i].key)
                {
                    row.has_dot = true;
                    row.dot = violet;
                    any_key = true;
                }
                (i < half ? first : second).rows.push_back(row);
            }
            first.reserve_dot = any_key;
            second.reserve_dot = any_key;
            if (!second.rows.empty())
            {
                second.caption = L" ";     //no caption of its own, but its rows line up with the first half's
                second.note = chip_note;   //right-aligned to the full two-column width
            }
            else
                first.note = chip_note;
            Add(m.left, std::move(first));
            Add(m.right, std::move(second));
            if (!board.voltages.empty())
                m.footer = Tx(L"IDS_FLY_KEY_VOLTAGE_NOTE", L"● key voltages (also shown as tiles)");
            return;
        }

        m.no_graph = !board.temperature && (c.board_history == nullptr || !HasSample(*c.board_history));
        m.series.push_back({ c.board_history != nullptr ? *c.board_history : std::vector<float>{}, violet });
        m.capacity = c.board_capacity;
        m.graph_max = 100.f;
        m.graph_name = Tx(IDS_FLY_GRAPH_MB, L"Mainboard temperature since the details opened");
        m.graph_span = Fmt(L"%d s", c.board_capacity);
        m.graph_scale = Temp(100.f);
        float low{}, average{}, high{};
        if (c.board_history != nullptr && Stats(*c.board_history, low, average, high))
            m.graph_legend = TxFormat(L"IDS_FLY_GRAPH_LEGEND", L"min <%1%> · avg <%2%> · max <%3%>", { Temp(low), Temp(average), Temp(high) });
        if (!m.no_graph)
            m.left.push_back(GraphBlock());

        std::vector<Tile> tiles;
        if (board.temperature)
            tiles.push_back({ Tx(IDS_FLY_TEMPERATURE, L"Temperature"), Temp(board.temperature.value), CTaskBarModernLayout::TemperatureColor(board.temperature.value, light) });
        const DetailSensorValue* fastest{};
        for (const auto& fan : board.fans)
        {
            if (fastest == nullptr || fan.value > fastest->value)
                fastest = &fan;
        }
        if (fastest != nullptr)
            tiles.push_back({ Tx(IDS_FLY_FASTEST_FAN, L"Fastest fan"), DF::Rpm(fastest->value), pal.primary });
        for (const auto& voltage : board.voltages)
        {
            if (voltage.name == L"CPU core")
            {
                tiles.push_back({ Tx(IDS_FLY_CPU_CORE_VOLTAGE, L"CPU core"), DF::Voltage(voltage.value), pal.primary });
                break;
            }
        }
        const DetailSensorValue* hottest{};
        for (const auto& sensor : board.temperatures)
        {
            if (hottest == nullptr || sensor.value > hottest->value)
                hottest = &sensor;
        }
        if (hottest != nullptr)
            tiles.push_back({ Tx(L"IDS_FLY_HOTTEST", L"Hottest sensor"), Temp(hottest->value), CTaskBarModernLayout::TemperatureColor(hottest->value, light) });
        Add(m.left, TilesBlock(std::move(tiles)));
        if (!reasons.empty())
        {
            Block sensors = MakeSection(Tx(L"IDS_FLY_SENSORS_CAPTION", L"SENSORS"));
            sensors.rows = reasons;
            Add(m.left, std::move(sensors));
        }

        Block identity = MakeSection(Tx(L"IDS_FLY_BOARD", L"BOARD"));
        if (board.manufacturer)
            identity.rows.push_back(MakeRow(Tx(L"IDS_FLY_MANUFACTURER", L"Manufacturer"), board.manufacturer.value, pal.primary));
        if (board.product)
            identity.rows.push_back(MakeRow(Tx(L"IDS_FLY_PRODUCT", L"Product"), board.product.value, pal.primary));
        if (board.version)
            identity.rows.push_back(MakeRow(Tx(L"IDS_FLY_VERSION", L"Version"), board.version.value, pal.primary));
        if (board.system_manufacturer || board.system_product)
        {
            std::wstring value = board.system_manufacturer ? board.system_manufacturer.value : L"";
            if (board.system_product)
                value += (value.empty() ? L"" : L" · ") + board.system_product.value;
            identity.rows.push_back(MakeRow(Tx(L"IDS_FLY_SYSTEM_ROW", L"System"), value, pal.primary));
        }
        if (board.chip)
            identity.rows.push_back(MakeRow(Tx(L"IDS_FLY_SENSOR_CHIP", L"Sensor chip"), board.chip.value, pal.primary));
        const bool identity_known = !identity.rows.empty() || board.bios_vendor || board.bios_version || board.bios_date;
        Add(m.right, std::move(identity));

        Block bios = MakeSection(L"BIOS");
        if (board.bios_vendor)
            bios.rows.push_back(MakeRow(Tx(L"IDS_FLY_VENDOR", L"Vendor"), board.bios_vendor.value, pal.primary));
        if (board.bios_version)
            bios.rows.push_back(MakeRow(Tx(L"IDS_FLY_VERSION", L"Version"), board.bios_version.value, pal.primary));
        if (board.bios_date)
            bios.rows.push_back(MakeRow(Tx(L"IDS_FLY_DATE", L"Date"), board.bios_date.value, pal.primary));
        Add(m.right, std::move(bios));

        if (!identity_known && !CDetailData::Instance().IsStaticInfoReady())
        {
            Block wait = MakeSection(Tx(L"IDS_FLY_BOARD", L"BOARD"));
            wait.rows.push_back(MakeHint(Tx(L"IDS_FLY_READING_INFO", L"Reading hardware information…")));
            Add(m.right, std::move(wait));
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Network

    enum class AdapterPart { All, Identity, Addresses };

    // The rows of an adapter: all of them, or only its identity (name, link, Wi-Fi, counters) or only its addresses
    void AdapterRows(std::vector<Row>& rows, const DetailAdapter& a, const Palette& pal, bool full, AdapterPart part = AdapterPart::All)
    {
        std::vector<Row> identity, addresses;
        if (full && !a.friendly_name.empty())
            identity.push_back(MakeRow(Tx(IDS_FLY_NAME, L"Name"), a.friendly_name, pal.primary));
        if (!a.description.empty())
            identity.push_back(MakeRow(Tx(L"IDS_FLY_ADAPTER_ROW", L"Adapter"), a.description, pal.primary));
        identity.push_back(MakeRow(Tx(IDS_RING_TYPE, L"Type"), a.media_type ? a.media_type.value : AdapterKindText(a.kind), pal.primary));
        if (a.receive_link_bps && a.transmit_link_bps && a.receive_link_bps.value != a.transmit_link_bps.value)
            identity.push_back(MakeRow(Tx(IDS_FLY_LINK_SPEED, L"Link speed"), L"▼ " + DF::LinkSpeed(a.receive_link_bps.value) + L" · ▲ " + DF::LinkSpeed(a.transmit_link_bps.value), pal.primary));
        else if (a.receive_link_bps)
            identity.push_back(MakeRow(Tx(IDS_FLY_LINK_SPEED, L"Link speed"), DF::LinkSpeed(a.receive_link_bps.value), pal.primary));
        if (a.mac)
            identity.push_back(MakeRow(Tx(L"IDS_FLY_MAC", L"MAC address"), a.mac.value, pal.primary));
        if (a.ipv4)
            addresses.push_back(MakeRow(Tx(L"IDS_FLY_IPV4_ADDRESS", L"IPv4 address"), a.ipv4.value + (a.ipv4_prefix ? Fmt(L"/%d", a.ipv4_prefix.value) : L""), pal.primary, a.ipv4.value));
        if (a.subnet_mask && full)
            addresses.push_back(MakeRow(Tx(L"IDS_FLY_SUBNET_MASK", L"Subnet mask"), a.subnet_mask.value, pal.primary));
        for (size_t i = 1; i < a.ipv4_addresses.size() && full; i++)
            addresses.push_back(MakeRow(Tx(L"IDS_FLY_IPV4_ADDRESS", L"IPv4 address"), a.ipv4_addresses[i], pal.primary, WithoutPrefix(a.ipv4_addresses[i])));
        for (size_t i = 0; i < a.ipv6_addresses.size() && (full || i == 0); i++)
            addresses.push_back(MakeRow(Tx(L"IDS_FLY_IPV6_ADDRESS", L"IPv6 address"), a.ipv6_addresses[i], pal.primary, WithoutPrefix(a.ipv6_addresses[i])));
        if (a.ipv6_link_local && full)
            addresses.push_back(MakeRow(Tx(L"IDS_FLY_LINK_LOCAL", L"Link-local"), a.ipv6_link_local.value, pal.primary));
        if (!a.gateways.empty())
            addresses.push_back(MakeRow(Tx(L"IDS_FLY_GATEWAY", L"Default gateway"), Join(a.gateways, L" · "), pal.primary, Join(a.gateways, L", ")));
        if (!a.dns_servers.empty())
            addresses.push_back(MakeRow(Tx(L"IDS_FLY_DNS", L"DNS servers"), Join(a.dns_servers, L" · "), pal.primary, Join(a.dns_servers, L", ")));
        if (a.dns_suffix && full)
            addresses.push_back(MakeRow(Tx(L"IDS_FLY_DNS_SUFFIX", L"DNS suffix"), a.dns_suffix.value, pal.primary));
        if (a.dhcp_enabled && full)
        {
            std::wstring value = a.dhcp_enabled.value ? Tx(L"IDS_FLY_ON", L"On") : Tx(L"IDS_FLY_OFF", L"Off");
            if (a.dhcp_enabled.value && a.dhcp_server)
                value += L" · " + TxFormat(L"IDS_FLY_FROM", L"from <%1%>", { a.dhcp_server.value });
            addresses.push_back(MakeRow(L"DHCP", value, pal.primary, a.dhcp_server ? a.dhcp_server.value : value));
        }
        if (a.mtu && full)
            identity.push_back(MakeRow(L"MTU", std::to_wstring(a.mtu.value), pal.primary));
        if (a.if_index && full)
            identity.push_back(MakeRow(Tx(L"IDS_FLY_IF_INDEX", L"Interface index"), std::to_wstring(a.if_index.value), pal.primary));
        if (a.bytes_received && a.bytes_sent && full)
            identity.push_back(MakeRow(Tx(L"IDS_FLY_SINCE_BOOT", L"Since connected"), L"▼ " + DF::Bytes(a.bytes_received.value) + L" · ▲ " + DF::Bytes(a.bytes_sent.value), pal.primary));
        if (a.wifi)
        {
            const DetailWifi& w = a.wifi.value;
            if (w.ssid)
                identity.push_back(MakeRow(Tx(L"IDS_FLY_SSID", L"Network (SSID)"), w.ssid.value, pal.primary));
            if (w.bssid && full)
                identity.push_back(MakeRow(Tx(L"IDS_FLY_BSSID", L"Access point (BSSID)"), w.bssid.value, pal.primary));
            if (w.signal_percent || w.rssi_dbm)
            {
                std::wstring value = w.signal_percent ? Fmt(L"%d%%", w.signal_percent.value) : L"";
                if (w.rssi_dbm)
                    value += (value.empty() ? L"" : L" · ") + Fmt(L"%d dBm", w.rssi_dbm.value);
                identity.push_back(MakeRow(Tx(L"IDS_FLY_SIGNAL", L"Signal"), value, pal.primary));
            }
            if (w.band || w.channel)
            {
                std::wstring value = w.band ? w.band.value : L"";
                if (w.channel)
                    value += (value.empty() ? L"" : L" · ") + TxFormat(L"IDS_FLY_CHANNEL_N", L"channel <%1%>", { std::to_wstring(w.channel.value) });
                identity.push_back(MakeRow(Tx(L"IDS_FLY_BAND", L"Band"), value, pal.primary));
            }
            if (w.phy)
                identity.push_back(MakeRow(Tx(L"IDS_FLY_STANDARD", L"Standard"), w.phy.value, pal.primary));
            if (w.security && full)
                identity.push_back(MakeRow(Tx(L"IDS_FLY_SECURITY", L"Security"), w.security.value, pal.primary));
            if (w.rx_rate_bps && w.tx_rate_bps && full)
                identity.push_back(MakeRow(Tx(L"IDS_FLY_RATE", L"Link rate"), L"▼ " + DF::LinkSpeed(w.rx_rate_bps.value) + L" · ▲ " + DF::LinkSpeed(w.tx_rate_bps.value), pal.primary));
        }
        if (part != AdapterPart::Addresses)
            rows.insert(rows.end(), identity.begin(), identity.end());
        if (part != AdapterPart::Identity)
            rows.insert(rows.end(), addresses.begin(), addresses.end());
    }

    std::wstring DateText(const UsageDate& date, const wchar_t* pattern)
    {
        if (!date.IsValid())
            return {};
        SYSTEMTIME st{};
        st.wYear = static_cast<WORD>(date.year);
        st.wMonth = static_cast<WORD>(date.month);
        st.wDay = static_cast<WORD>(date.day);
        wchar_t buffer[80]{};
        if (::GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, pattern, buffer, _countof(buffer), nullptr) == 0)
            return date.ToIso();
        return buffer;
    }

    std::wstring LongDate(const UsageDate& date) { return DateText(date, L"d MMM yyyy"); }

    // The icon of an application: its exe, or a stock icon for the kernel ("System") and the summed small ones
    std::wstring AppIconPath(const CNetAppTracker::AppUsage& app)
    {
        switch (app.kind)
        {
        case CNetAppTracker::Kind::App: return app.exe_path;
        case CNetAppTracker::Kind::System: return L"*stock:" + std::to_wstring(static_cast<int>(SIID_DESKTOPPC));
        case CNetAppTracker::Kind::Other: return L"*stock:" + std::to_wstring(static_cast<int>(SIID_STACK));
        default: return L"";    //the stock application icon
        }
    }

    // TOP APPS (Usage tab): the five applications that moved the most bytes in the chart's period (Days -> today,
    // Weeks -> this week, Months -> this month), or why there are none
    Block TopAppsBlock(const BuildContext& c, COLORREF up, COLORREF down)
    {
        using Status = CNetAppTracker::Status;
        const CNetAppTracker::Period period = AppPeriodForRange(c.chart_range);
        const AppUsageSnapshot s = GetAppUsage(period, 5);
        const std::wstring caption = Tx(L"IDS_FLY_TOP_APPS", L"TOP APPS");
        if (s.top.empty())
        {
            std::wstring message;
            std::vector<ActionButton> actions;
            switch (s.status)
            {
            case Status::NotElevated:
                message = Tx(L"IDS_FLY_APPS_NEED_ADMIN", L"Per-app usage needs CheckIT to run as administrator");
                actions.push_back(RestartAdminButton());
                break;
            case Status::Disabled:
                message = Tx(L"IDS_FLY_APPS_OFF", L"Per-app tracking is off ([network] track_app_usage)");
                break;
            case Status::Failed:
                message = TxFormat(L"IDS_FLY_APPS_FAILED", L"Per-app tracking could not start (error <%1%>)", { std::to_wstring(s.last_error) });
                break;
            default:
                message = Tx(L"IDS_FLY_APPS_COLLECTING", L"Collecting… check back in a minute");
                break;
            }
            return MakeEmpty(caption, message, std::move(actions));
        }
        Block block;
        block.kind = BlockKind::Apps;
        block.caption = caption;
        block.up_bar = up;
        block.down_bar = down;
        //The caption's note: the period, or the day tracking began when that is later than the period's start
        const bool late = s.since.IsValid() && s.period_start.IsValid() && CUsageHistory::DayNumber(s.since) > CUsageHistory::DayNumber(s.period_start);
        if (late)
            block.note = TxFormat(L"IDS_FLY_APPS_SINCE", L"since <%1%>", { DateText(s.since, L"d MMM") });
        else
            block.note = period == CNetAppTracker::Period::Today ? Tx(L"IDS_FLY_APPS_TODAY", L"today")
                : (period == CNetAppTracker::Period::ThisWeek ? Tx(L"IDS_FLY_APPS_WEEK", L"this week") : Tx(L"IDS_FLY_APPS_MONTH", L"this month"));
        const double largest = static_cast<double>((std::max)(1ULL, s.top.front().total));
        const std::wstring down_name = Tx(IDS_FLY_DOWNLOADED, L"Downloaded"), up_name = Tx(IDS_FLY_UPLOADED, L"Uploaded"), total_name = Tx(IDS_FLY_TOTAL, L"Total");
        for (const auto& app : s.top)
        {
            AppRow row;
            row.name = AppDisplayName(app);
            row.icon_path = AppIconPath(app);
            row.id = L"app:" + (app.exe_path.empty() ? row.name : app.exe_path);
            row.total = DF::Bytes(app.total);
            row.detail = L"▼ " + DF::Bytes(app.down) + L" · ▲ " + DF::Bytes(app.up);
            row.share = static_cast<float>(static_cast<double>(app.total) / largest);
            row.up_share = app.total > 0 ? static_cast<float>(static_cast<double>(app.up) / static_cast<double>(app.total)) : 0.f;
            row.copy_value = row.total;
            row.copy_row = row.name + L": " + down_name + L" " + DF::Bytes(app.down) + L", " + up_name + L" " + DF::Bytes(app.up) + L", " + total_name + L" " + row.total;
            block.apps.push_back(std::move(row));
        }
        //Saved data while nothing records now; else the note that payload bytes are counted (about 90 % of the adapter's)
        if (s.status == Status::NotElevated)
            block.rows.push_back(MakeHint(Tx(L"IDS_FLY_APPS_NOT_RECORDING", L"Not recording now: needs CheckIT to run as administrator")));
        else if (s.status == Status::Disabled)
            block.rows.push_back(MakeHint(Tx(L"IDS_FLY_APPS_OFF", L"Per-app tracking is off ([network] track_app_usage)")));
        else
            block.rows.push_back(MakeHint(Tx(L"IDS_FLY_APPS_PAYLOAD", L"Excludes packet overhead")));
        return block;
    }

    Block UsageChart(const UsageSummary& s, int range, COLORREF up, COLORREF down)
    {
        Block block;
        block.kind = BlockKind::Chart;
        block.caption = Tx(L"IDS_FLY_HISTORY", L"HISTORY");
        block.ranges = { Tx(L"IDS_FLY_RANGE_DAYS", L"Days"), Tx(L"IDS_FLY_RANGE_WEEKS", L"Weeks"), Tx(L"IDS_FLY_RANGE_MONTHS", L"Months") };
        block.range = (std::max)(0, (std::min)(2, range));
        block.up_color = up;
        block.down_color = down;
        const std::vector<UsageBucket>& buckets = block.range == 0 ? s.last_30_days : (block.range == 1 ? s.last_12_weeks : s.last_12_months);
        block.range_note = block.range == 0 ? Tx(L"IDS_FLY_LAST_30_DAYS", L"last 30 days") : (block.range == 1 ? Tx(L"IDS_FLY_LAST_12_WEEKS", L"last 12 weeks")
            : Tx(L"IDS_FLY_LAST_12_MONTHS", L"last 12 months"));
        auto label = [&](const UsageBucket& b)
        {
            if (block.range == 0)
                return DateText(b.first, L"ddd d MMM");
            if (block.range == 1)
                return DateText(b.first, L"d MMM") + L" – " + DateText(b.last, L"d MMM");
            return DateText(b.first, L"MMMM yyyy");
        };
        unsigned long long total = 0, max_total = 0;
        for (const UsageBucket& b : buckets)
        {
            ChartBar bar;
            bar.up = static_cast<double>(b.totals.up);
            bar.down = static_cast<double>(b.totals.down);
            bar.unsplit = static_cast<double>(b.totals.unsplit);
            bar.current = b.current;
            bar.readout = label(b) + L" · ▼ " + DF::Bytes(b.totals.down) + L" · ▲ " + DF::Bytes(b.totals.up);
            if (b.totals.unsplit > 0)
                bar.readout += L" · " + TxFormat(L"IDS_FLY_UNSPLIT", L"<%1%> not split", { DF::Bytes(b.totals.unsplit) });
            bar.readout += L" · " + Tx(IDS_FLY_TOTAL, L"Total") + L" " + DF::Bytes(b.totals.Total());
            total += b.totals.Total();
            max_total = (std::max)(max_total, b.totals.Total());
            block.bars.push_back(std::move(bar));
        }
        if (!buckets.empty())
        {
            block.axis[0] = block.range == 2 ? DateText(buckets.front().first, L"MMM yy") : DateText(buckets.front().first, L"d MMM");
            const UsageBucket& middle = buckets[buckets.size() / 2];
            block.axis[1] = block.range == 2 ? DateText(middle.first, L"MMM yy") : DateText(middle.first, L"d MMM");
            block.axis[2] = block.range == 0 ? Tx(L"IDS_FLY_TODAY_ROW", L"Today") : (block.range == 1 ? Tx(L"IDS_FLY_THIS_WEEK", L"This week") : Tx(L"IDS_FLY_THIS_MONTH", L"This month"));
            const unsigned long long average = total / buckets.size();
            block.average = block.range == 0 ? TxFormat(L"IDS_FLY_AVG_DAY", L"avg <%1%>/day", { DF::Bytes(average) })
                : (block.range == 1 ? TxFormat(L"IDS_FLY_AVG_WEEK", L"avg <%1%>/week", { DF::Bytes(average) }) : TxFormat(L"IDS_FLY_AVG_MONTH", L"avg <%1%>/month", { DF::Bytes(average) }));
        }
        block.scale = (std::max)(1024.0 * 1024.0, static_cast<double>(max_total) * 1.08);
        block.scale_text = DF::Bytes(static_cast<unsigned long long>(block.scale));
        return block;
    }

    void BuildNet(Model& m, const BuildContext& c)
    {
        const NetDetail net = CDetailData::Instance().GetNet();
        const Palette& pal = c.pal;
        const bool light = c.light;
        const COLORREF up = Vivid(TDI_UP, light), down = Vivid(TDI_DOWN, light);
        m.title = Tx(IDS_FLY_NETWORK, L"Network");
        m.title_color = pal.primary;
        if (net.adapter)
        {
            const DetailAdapter& a = net.adapter.value;
            m.subtitle = !a.friendly_name.empty() ? a.friendly_name : AdapterKindText(a.kind);
            if (!a.description.empty())
                m.subtitle += L" · " + a.description;
            if (a.receive_link_bps)
                m.subtitle += L" · " + DF::LinkSpeed(a.receive_link_bps.value);
        }
        else if (net.all_connections)
            m.subtitle = Tx(IDS_FLY_ALL_CONNECTIONS, L"All connections");
        m.ring_kind = HeaderRing::Net;
        m.net_percent[0] = net.up_speed ? CheckitNetSpeedPercent(net.up_speed.value, theApp.m_link_tx_bps) : 0;
        m.net_percent[1] = net.down_speed ? CheckitNetSpeedPercent(net.down_speed.value, theApp.m_link_rx_bps) : 0;
        m.net_color[0] = up;
        m.net_color[1] = down;
        m.tabs = { Tx(L"IDS_FLY_TAB_LIVE", L"Live"), Tx(L"IDS_FLY_TAB_USAGE", L"Usage"), Tx(L"IDS_FLY_TAB_ADAPTERS", L"Adapters") };
        if (theApp.m_general_data.wireless_wifi)
            m.tabs.push_back(Tx(L"IDS_FLY_TAB_WIFI", L"Wi-Fi"));
        if (theApp.m_general_data.wireless_lan)
            m.tabs.push_back(Tx(L"IDS_FLY_TAB_DEVICES", L"Devices"));
        m.link = LinkText(IDS_FLY_NETWORK_SETTINGS, L"Network settings");
        m.link_action = LINK_NETWORK_SETTINGS;
        m.no_graph = true;
        if (c.tab == NET_TAB_WIFI)
        {
            BuildWifiTab(m, c);
            return;
        }
        if (c.tab == NET_TAB_DEVICES)
        {
            BuildDevicesTab(m, c);
            return;
        }

        if (c.tab == 1)
        {
            m.left_fraction = 0.65f;     // SaaS cards: the usage table needs the room for its row names
            const UsageSummary s = CUsageHistory::Instance().GetSummary();
            m.link = LinkText(L"IDS_FLY_DETAILED_HISTORY", L"Detailed history");
            m.link_action = LINK_TRAFFIC_HISTORY;
            if (!s.valid)
            {
                Block none = MakeSection(Tx(L"IDS_FLY_USAGE_CAPTION", L"USAGE"));
                none.rows.push_back(MakeHint(Tx(L"IDS_FLY_NO_USAGE", L"No usage history yet: it starts with the first day CheckIT runs")));
                Add(m.left, std::move(none));
                Add(m.right, TopAppsBlock(c, up, down));
                return;
            }
            //SaaS layout (Figma "SaaS concept v1.3"): four tiles across the top (the live speeds, today, this month), the
            //history chart full width under them, then the totals table on the left and TOP APPS / RECORDS on the right
            {
                std::vector<Tile> tiles;
                auto speed_tile = [&](bool is_up, unsigned long long speed)
                {
                    Tile tile;
                    tile.caption = (is_up ? L"▲ " + Tx(IDS_FLY_UPLOAD, L"Upload") : L"▼ " + Tx(IDS_FLY_DOWNLOAD, L"Download"));
                    tile.value = DF::Speed(speed);
                    tile.color = is_up ? up : down;
                    tile.muted_unit = true;
                    return tile;
                };
                if (net.down_speed)
                    tiles.push_back(speed_tile(false, net.down_speed.value));
                if (net.up_speed)
                    tiles.push_back(speed_tile(true, net.up_speed.value));
                tiles.push_back({ Tx(L"IDS_FLY_TODAY_ROW", L"Today"), DF::Bytes(s.today.Total()), pal.primary });
                tiles.push_back({ Tx(L"IDS_FLY_THIS_MONTH", L"This month"), DF::Bytes(s.this_month.Total()), pal.primary });
                Block block = TilesBlock(std::move(tiles));
                block.tile_columns = 4;
                Add(m.top, std::move(block));
                Add(m.top, UsageChart(s, c.chart_range, up, down));
            }
            Block table;
            table.kind = BlockKind::Table;
            table.caption = Tx(L"IDS_FLY_USAGE_CAPTION", L"USAGE");
            TableColumn up_column{ L"▲ " + Tx(IDS_FLY_UPLOAD, L"Upload"), 70.f, up, true };
            TableColumn down_column{ L"▼ " + Tx(IDS_FLY_DOWNLOAD, L"Download"), 78.f, down, true };
            table.columns = { { L"", 0.f }, down_column, up_column, { Tx(IDS_FLY_TOTAL, L"Total"), 70.f } };     // download first, as Windows lists them
            bool unsplit_marked = false;
            const std::wstring up_name = Tx(IDS_FLY_UPLOADED, L"Uploaded"), down_name = Tx(IDS_FLY_DOWNLOADED, L"Downloaded"), total_name = Tx(IDS_FLY_TOTAL, L"Total");
            auto period = [&](const wchar_t* id, const wchar_t* english, const UsageTotals& t, bool strong)
            {
                TableRow row;
                const std::wstring name = Tx(id, english);
                // A total with bytes that have no up / down split (imported TrafficMonitor days) is marked; the footer says why
                row.cells = { name, DF::Bytes(t.down), DF::Bytes(t.up), DF::Bytes(t.Total()) + (t.unsplit > 0 ? L" *" : L"") };
                if (t.unsplit > 0)
                    unsplit_marked = true;
                row.id = std::wstring(L"usage:") + id;
                row.copy_value = DF::Bytes(t.Total());
                row.copy_row = name + L": " + down_name + L" " + DF::Bytes(t.down) + L", " + up_name + L" " + DF::Bytes(t.up) + L", " + total_name + L" " + DF::Bytes(t.Total());
                row.strong = strong;
                table.table.push_back(std::move(row));
            };
            period(L"IDS_FLY_TODAY_ROW", L"Today", s.today, true);
            period(L"IDS_FLY_YESTERDAY", L"Yesterday", s.yesterday, false);
            period(L"IDS_FLY_THIS_WEEK", L"This week", s.this_week, false);
            period(L"IDS_FLY_LAST_WEEK", L"Last week", s.last_week, false);
            period(L"IDS_FLY_THIS_MONTH", L"This month", s.this_month, false);
            period(L"IDS_FLY_LAST_MONTH", L"Last month", s.last_month, false);
            period(L"IDS_FLY_THIS_YEAR", L"This year", s.this_year, false);
            if (s.last_year.days_with_data > 0)
                period(L"IDS_FLY_LAST_YEAR", L"Last year", s.last_year, false);
            period(L"IDS_FLY_ALL_TIME", L"All time", s.all_time, false);
            Add(m.left, std::move(table));

            Block facts = MakeSection(Tx(L"IDS_FLY_RECORDS", L"RECORDS"));
            if (s.busiest_day.IsValid() && s.busiest_day_totals.Total() > 0)
                facts.rows.push_back(MakeRow(Tx(L"IDS_FLY_BUSIEST_DAY", L"Busiest day"), LongDate(s.busiest_day) + L" (" + DF::Bytes(s.busiest_day_totals.Total()) + L")", pal.primary));
            if (s.all_time.days_with_data > 0 && s.first_day.IsValid())
            {
                facts.rows.push_back(MakeRow(Tx(L"IDS_FLY_RECORDED_SINCE_ROW", L"Recorded since"), LongDate(s.first_day), pal.primary));
                facts.rows.push_back(MakeRow(Tx(L"IDS_FLY_DAYS_WITH_DATA", L"Days with traffic"), Count(static_cast<unsigned long long>(s.all_time.days_with_data)), pal.primary));
                facts.rows.push_back(MakeRow(Tx(L"IDS_FLY_DAILY_AVERAGE", L"Daily average"), DF::Bytes(s.all_time.Total() / static_cast<unsigned long long>(s.all_time.days_with_data)), pal.primary));
            }
            Add(m.left, std::move(facts));      //under the totals: the wider column keeps its labels whole
            Add(m.right, TopAppsBlock(c, up, down));
            // "Recorded since" is a Records row; the footer explains the * of the table instead
            if (unsplit_marked)
                m.footer = Tx(L"IDS_FLY_UNSPLIT_NOTE", L"* imported days have no upload / download split");
            return;
        }
        if (c.tab == 2)
        {
            m.left_fraction = 0.5f;
            if (net.adapter)
            {
                const DetailAdapter& a = net.adapter.value;
                Block monitored = MakeSection(AdapterKindText(a.kind) + L" · " + Tx(L"IDS_FLY_MONITORED", L"MONITORED"));
                for (auto& ch : monitored.caption)
                    ch = static_cast<wchar_t>(std::towupper(ch));
                monitored.has_dot = true;
                monitored.dot = light ? RGB(0x0F, 0x7B, 0x0F) : RGB(0x6C, 0xCB, 0x5F);
                AdapterRows(monitored.rows, a, pal, true, AdapterPart::Identity);
                //Its addresses beside it: a caption-less section whose rows line up with the identity's
                Block addresses = MakeSection(L" ");
                if (net.all_connections)
                    addresses.note = Tx(IDS_FLY_ALL_CONNECTIONS_NOTE, L"all connections monitored");
                AdapterRows(addresses.rows, a, pal, true, AdapterPart::Addresses);
                Add(m.left, std::move(monitored));
                Add(m.right, std::move(addresses));
            }
            else
            {
                Block none = MakeSection(Tx(IDS_FLY_ADAPTER, L"ADAPTER"));
                none.rows.push_back(MakeHint(net.all_connections ? Tx(L"IDS_FLY_ALL_CONNECTIONS_COMBINED", L"Traffic from all active adapters is combined")
                    : Tx(L"IDS_FLY_NO_ADAPTER", L"No connected adapter")));
                Add(m.left, std::move(none));
            }
            const bool expand_default = net.other_adapters.size() <= 2;
            for (size_t i = 0; i < net.other_adapters.size(); i++)
            {
                const DetailAdapter& a = net.other_adapters[i];
                Block card;
                card.kind = BlockKind::Card;
                card.caption = a.friendly_name.empty() ? a.description : a.friendly_name;
                card.id = L"adapter:" + (a.guid.empty() ? card.caption : a.guid);
                card.icon = AdapterGlyph(a.kind);
                card.badge = a.wifi && a.wifi.value.signal_percent ? Fmt(L"%d%%", a.wifi.value.signal_percent.value)
                    : (a.ipv4 ? a.ipv4.value : AdapterKindText(a.kind));
                card.collapsible = true;
                card.expanded = c.is_expanded ? c.is_expanded(card.id, expand_default) : expand_default;
                AdapterRows(card.rows, a, pal, false);
                if (i == 0)
                    card.note = Tx(IDS_FLY_OTHER_ADAPTERS, L"OTHER ADAPTERS");    //the caption over the first card
                Add(m.bottom, std::move(card));     //full width: every value on one line
            }
            if (net.session_up && net.session_down)
                m.footer = TxFormat(L"IDS_FLY_SESSION_FOOTER", L"Since CheckIT started: ▼ <%1%> · ▲ <%2%>", { DF::Bytes(net.session_down.value), DF::Bytes(net.session_up.value) });
            return;
        }

        //Live
        m.no_graph = false;
        m.series.push_back({ net.down_history.values, down });
        m.series.push_back({ net.up_history.values, up });
        m.capacity = net.down_history.capacity;
        float max_value = 1024.f;
        for (const auto& series : m.series)
        {
            for (float value : series.values)
                max_value = (std::max)(max_value, value);
        }
        m.graph_max = max_value * 1.15f;
        m.graph_name = Tx(IDS_FLY_GRAPH_NET, L"Upload and download speed, last 60 seconds");
        m.graph_span = SpanText(net.down_history);
        m.graph_scale = DF::Speed(static_cast<unsigned long long>(m.graph_max));
        float low{}, down_avg{}, down_max{}, up_avg{}, up_max{};
        if (Stats(net.down_history.values, low, down_avg, down_max) && Stats(net.up_history.values, low, up_avg, up_max))
            m.graph_legend = TxFormat(L"IDS_FLY_NET_LEGEND", L"▼ max <%1%> · ▲ max <%2%>", { DF::Speed(static_cast<unsigned long long>(down_max)), DF::Speed(static_cast<unsigned long long>(up_max)) });
        m.left.push_back(GraphBlock());

        std::vector<Tile> tiles;
        //The speeds in their own colours (the taskbar ring, the graph, the Usage table), with the classic triangles
        //(the flyout tints every ▲ / ▼ in those colours); the unit stays muted
        auto speed_tile = [&](bool is_up, unsigned long long speed)
        {
            Tile tile;
            tile.caption = (is_up ? L"▲ " + Tx(IDS_FLY_UPLOAD, L"Upload") : L"▼ " + Tx(IDS_FLY_DOWNLOAD, L"Download"));
            tile.value = DF::Speed(speed);
            tile.color = is_up ? up : down;
            tile.muted_unit = true;
            return tile;
        };
        if (net.up_speed)
            tiles.push_back(speed_tile(true, net.up_speed.value));
        if (net.down_speed)
            tiles.push_back(speed_tile(false, net.down_speed.value));
        if (net.today_up && net.today_down)
            tiles.push_back({ Tx(L"IDS_FLY_TODAY_ROW", L"Today"), DF::Bytes(net.today_up.value + net.today_down.value), pal.primary });
        if (net.session_up && net.session_down)
            tiles.push_back({ Tx(L"IDS_FLY_SINCE_START", L"Since start"), DF::Bytes(net.session_up.value + net.session_down.value), pal.primary });
        Add(m.left, TilesBlock(std::move(tiles)));

        Block today = MakeSection(Tx(IDS_FLY_TODAY, L"TODAY"));
        if (net.today_up)
            today.rows.push_back(MakeRow(Tx(IDS_FLY_UPLOADED, L"Uploaded"), DF::Bytes(net.today_up.value), pal.primary));
        if (net.today_down)
            today.rows.push_back(MakeRow(Tx(IDS_FLY_DOWNLOADED, L"Downloaded"), DF::Bytes(net.today_down.value), pal.primary));
        if (net.today_up && net.today_down)
            today.rows.push_back(MakeRow(Tx(IDS_FLY_TOTAL, L"Total"), DF::Bytes(net.today_up.value + net.today_down.value), pal.primary));
        Add(m.right, std::move(today));

        Block session = MakeSection(Tx(L"IDS_FLY_SESSION", L"SINCE CHECKIT STARTED"));
        if (net.session_up)
            session.rows.push_back(MakeRow(Tx(IDS_FLY_UPLOADED, L"Uploaded"), DF::Bytes(net.session_up.value), pal.primary));
        if (net.session_down)
            session.rows.push_back(MakeRow(Tx(IDS_FLY_DOWNLOADED, L"Downloaded"), DF::Bytes(net.session_down.value), pal.primary));
        if (net.session_seconds)
            session.rows.push_back(MakeRow(Tx(L"IDS_FLY_DURATION", L"Duration"), DF::Duration(net.session_seconds.value), pal.primary));
        Add(m.right, std::move(session));

        Block peaks = MakeSection(Tx(L"IDS_FLY_PEAKS", L"PEAKS TODAY"));
        auto peak_row = [&](const std::wstring& key, const DetailPeak& peak)
        {
            if (!peak.valid)
                return;
            std::wstring value = DF::Speed(static_cast<unsigned long long>(peak.value));
            if (peak.hour >= 0 && peak.minute >= 0)
                value += L" · " + DetailFormat::ClockTime(peak.hour, peak.minute);
            peaks.rows.push_back(MakeRow(key, value, pal.primary, DF::Speed(static_cast<unsigned long long>(peak.value))));
        };
        peak_row(Tx(IDS_FLY_DOWNLOAD, L"Download"), net.peak_down);
        peak_row(Tx(IDS_FLY_UPLOAD, L"Upload"), net.peak_up);
        Add(m.right, std::move(peaks));

        Block connection = MakeSection(Tx(L"IDS_FLY_CONNECTION", L"CONNECTION"));
        if (net.all_connections)
            connection.note = Tx(IDS_FLY_ALL_CONNECTIONS_NOTE, L"all connections monitored");
        if (net.adapter)
        {
            const DetailAdapter& a = net.adapter.value;
            if (!a.friendly_name.empty())
                connection.rows.push_back(MakeRow(Tx(IDS_FLY_NAME, L"Name"), a.friendly_name, pal.primary));
            if (a.ipv4)
                connection.rows.push_back(MakeRow(Tx(L"IDS_FLY_IPV4_ADDRESS", L"IPv4 address"), a.ipv4.value, pal.primary));
            if (!a.gateways.empty())
                connection.rows.push_back(MakeRow(Tx(L"IDS_FLY_GATEWAY", L"Default gateway"), a.gateways.front(), pal.primary));
            if (a.wifi && a.wifi.value.ssid)
                connection.rows.push_back(MakeRow(Tx(L"IDS_FLY_SSID", L"Network (SSID)"), a.wifi.value.ssid.value
                    + (a.wifi.value.signal_percent ? Fmt(L" · %d%%", a.wifi.value.signal_percent.value) : L""), pal.primary, a.wifi.value.ssid.value));
        }
        Add(m.right, std::move(connection));

        if (net.peak_down.valid)
            m.footer = PeakText(net.peak_down, L"▼ " + DF::Speed(static_cast<unsigned long long>(net.peak_down.value)));
    }

    /////////////////////////////////////////////////////////////////////////
    // Ring model groups (CheckitRings.h): FAN and SENSOR

    float GraphMax(const std::vector<float>& values, float floor_value)
    {
        float max_value = floor_value;
        for (float value : values)
        {
            if (!DetailHistory::IsGap(value))
                max_value = (std::max)(max_value, value);
        }
        return max_value * 1.15f;
    }

    bool LoadLike(RingSensorKind type)
    {
        return type == RingSensorKind::Load || type == RingSensorKind::Control || type == RingSensorKind::Level || type == RingSensorKind::Humidity;
    }

    std::wstring RpmValue(float value) { return DF::Rpm(value); }

    void BuildFan(Model& m, const BuildContext& c)
    {
        const Palette& pal = c.pal;
        const bool light = c.light;
        CRingEngine& engine = CRingEngine::Instance();
        RingGroupConfig cfg = CRingEngine::DefaultGroup(::RingKind::FAN);
        engine.GetGroup(c.group, cfg);
        RingGroupValue v;
        const bool have_value = engine.GetGroupValue(c.group, v, true);
        const COLORREF accent = cfg.custom_color ? CTaskBarModernLayout::ReadableColor(cfg.color, light, CTaskBarModernLayout::GRAPHIC_CONTRAST) : CRingEngine::DefaultColor(::RingKind::FAN, light);
        m.title = cfg.label.empty() ? Tx(L"IDS_FLY_FANS_TITLE", L"Fans") : cfg.label;
        m.title_color = pal.primary;
        if (have_value && v.valid)
            m.subtitle = v.name + (v.hardware_name.empty() ? L"" : L" · " + v.hardware_name);
        m.ring_kind = HeaderRing::Fan;
        m.ring_color = accent;
        m.ring_percent = (have_value && v.valid && v.percent >= 0.f) ? ClampPercent(v.percent) : 0;
        m.series.push_back({ v.history.values, accent });
        m.capacity = v.history.capacity;
        m.graph_max = GraphMax(v.history.values, (std::max)(v.max_seen, 1000.f) / 1.15f);
        m.graph_name = Tx(IDS_RING_FAN_GRAPH, L"Fan speed, last 60 seconds");
        m.graph_span = SpanText(v.history);
        m.graph_scale = DF::Rpm(m.graph_max);
        float low{}, average{}, high{};
        if (Stats(v.history.values, low, average, high))
            m.graph_legend = TxFormat(L"IDS_FLY_GRAPH_LEGEND", L"min <%1%> · avg <%2%> · max <%3%>", { RpmValue(low), RpmValue(average), RpmValue(high) });
        m.left.push_back(GraphBlock());

        std::vector<Tile> tiles;
        if (have_value && v.valid)
            tiles.push_back({ Tx(IDS_RING_SPEED, L"Speed"), (v.type == RingSensorKind::Fan) ? DF::Rpm(v.value) : CRingEngine::FormatValueText(v.type, v.value, -1), pal.primary });
        if (have_value && v.valid2)
            tiles.push_back({ Tx(IDS_RING_DUTY, L"Duty"), v.text2, pal.primary });
        if (have_value && v.max_seen > 0.f)
            tiles.push_back({ Tx(IDS_RING_HIGHEST_SEEN, L"Highest seen"), DF::Rpm(v.max_seen), pal.primary });
        //The headline is the fastest fan: say how many spin, so one number is not read as "CheckIT sees one fan"
        const std::vector<FanInfo> list = engine.GetFans();
        {
            int spinning = 0, with_rpm = 0;
            for (const auto& fan : list)
            {
                if (!fan.rpm)
                    continue;
                ++with_rpm;
                if (fan.rpm.value >= 1.f)
                    ++spinning;
            }
            if (with_rpm > 0)
                tiles.push_back({ Tx(L"IDS_FLY_FANS_SPINNING", L"Spinning"), TxFormat(L"IDS_FLY_N_OF_M", L"<%1%> of <%2%>", { std::to_wstring(spinning), std::to_wstring(with_rpm) }), pal.primary });
            else if (have_value && v.sensor_count > 0)
                tiles.push_back({ Tx(L"IDS_FLY_FANS_READ", L"Fans read"), std::to_wstring(v.sensor_count), pal.primary });
        }
        Add(m.left, TilesBlock(std::move(tiles)));

        //Every fan the sensors report, the selected ones first, in one section per chip (its name on the caption line)
        std::vector<Block> sections;
        bool board_fan = false, board_stopped = false;
        const COLORREF warn = CTaskBarModernLayout::TemperatureColor(95.f, light);
        auto add_fan = [&](const FanInfo& fan)
        {
            // One format: "1,040 RPM · 45% duty", "Stopped · 30% duty", "Stopped (zero-RPM mode) · 30% duty"
            std::wstring value;
            const bool stopped = fan.stopped || (fan.rpm && fan.rpm.value < 1.f);
            if (fan.rpm)
                value = stopped ? Tx(IDS_RING_STOPPED, L"Stopped") : DF::Rpm(fan.rpm.value);
            if (stopped && fan.idle_stop)
                value += L" " + Tx(L"IDS_FLY_ZERO_RPM_MODE", L"(zero-RPM mode)");
            if (fan.duty)
                value += (value.empty() ? L"" : L" · ") + TxFormat(L"IDS_FLY_DUTY_VALUE", L"<%1%>% duty", { Fmt(L"%.0f", fan.duty.value) });
            if (value.empty())
                value = L"--";
            auto section = std::find_if(sections.begin(), sections.end(), [&](const Block& s) { return s.note == fan.hardware_name; });
            if (section == sections.end())
            {
                sections.push_back(MakeSection(Tx(IDS_RING_FANS, L"FANS"), fan.hardware_name));
                section = sections.end() - 1;
            }
            //0 RPM while the header is driven hard: a stalled pump or fan (or nothing that reports speed). Warn.
            const bool stalled = stopped && !fan.idle_stop && fan.duty && fan.duty.value >= 60.f;
            section->rows.push_back(MakeRow(fan.name, value, stalled ? warn : pal.primary));
            if (!fan.gpu)
            {
                board_fan = true;
                if (stopped)
                    board_stopped = true;
            }
        };
        for (const auto& fan : list)
        {
            if (std::find(cfg.sources.begin(), cfg.sources.end(), fan.identifier) != cfg.sources.end())
                add_fan(fan);
        }
        for (const auto& fan : list)
        {
            if (std::find(cfg.sources.begin(), cfg.sources.end(), fan.identifier) == cfg.sources.end())
                add_fan(fan);
        }
        if (sections.empty())
            sections.push_back(MakeSection(Tx(IDS_RING_FANS, L"FANS")));
        const RingSensorState state = engine.GetFanState();
        if (list.empty())
        {
            const CString text = CRingEngine::GetStateText(state, true);
            if (!text.IsEmpty())
                sections.back().rows.push_back(MakeHint(text.GetString()));
        }
        if ((state == RingSensorState::Found || state == RingSensorState::NotFound) && !board_fan)
            sections.back().rows.push_back(MakeHint(Tx(IDS_RING_FANS_NEED_DRIVER, L"Mainboard fans need PawnIO and admin rights")));
        if (board_stopped)
            sections.back().rows.push_back(MakeHint(Tx(L"IDS_FLY_FAN_STOPPED_HINT",
                L"Stopped = no speed signal: an empty header, fans on a hub (only one reports), or a fan without a speed wire.")));
        for (auto& section : sections)
            Add(m.right, std::move(section));

        if (have_value && v.peak.valid && v.peak.value >= 1.f)      //a fan that never spun today has no peak worth showing
            m.footer = PeakText(v.peak, DF::Rpm(v.peak.value));
    }

    void BuildSensor(Model& m, const BuildContext& c)
    {
        const Palette& pal = c.pal;
        const bool light = c.light;
        CRingEngine& engine = CRingEngine::Instance();
        RingGroupConfig cfg = CRingEngine::DefaultGroup(::RingKind::SENSOR);
        engine.GetGroup(c.group, cfg);
        RingGroupValue v;
        const bool have_value = engine.GetGroupValue(c.group, v, true);
        const COLORREF accent = cfg.custom_color ? CTaskBarModernLayout::ReadableColor(cfg.color, light, CTaskBarModernLayout::GRAPHIC_CONTRAST) : CRingEngine::DefaultColor(::RingKind::SENSOR, light);
        const int decimals = cfg.decimals;
        m.title = !cfg.label.empty() ? cfg.label : (!v.name.empty() ? v.name : Tx(IDS_RING_SENSOR, L"Sensor"));
        m.title_color = pal.primary;
        m.subtitle = v.hardware_name;
        switch (v.type)
        {
        case RingSensorKind::Temperature: m.ring_kind = HeaderRing::Temperature; break;
        case RingSensorKind::Fan: m.ring_kind = HeaderRing::Fan; break;
        default: m.ring_kind = HeaderRing::Usage; break;
        }
        m.ring_color = accent;
        if (have_value && v.valid)
        {
            m.ring_percent = v.percent >= 0.f ? ClampPercent(v.percent) : 0;
            if (LoadLike(v.type))
                m.ring_text = v.number;
        }
        m.series.push_back({ v.history.values, accent });
        m.capacity = v.history.capacity;
        m.no_graph = !(have_value && v.valid) && !HasSample(v.history.values);
        const bool percent_scale = LoadLike(v.type) || v.type == RingSensorKind::Temperature;
        m.graph_max = percent_scale ? 100.f : GraphMax(v.history.values, (std::max)(v.max_seen, 0.001f) / 1.15f);
        m.graph_name = Tx(IDS_RING_SENSOR_GRAPH, L"Sensor value, last 60 seconds");
        m.graph_span = SpanText(v.history);
        auto value_text = [&](float value) { return CRingEngine::FormatValueText(v.type, value, decimals); };
        m.graph_scale = value_text(m.graph_max);
        float low{}, average{}, high{};
        if (Stats(v.history.values, low, average, high))
            m.graph_legend = TxFormat(L"IDS_FLY_GRAPH_LEGEND", L"min <%1%> · avg <%2%> · max <%3%>", { value_text(low), value_text(average), value_text(high) });
        if (!m.no_graph)
            m.left.push_back(GraphBlock());

        auto value_color = [&](float value)
        {
            if (!cfg.reactive)
                return pal.primary;
            if (v.type == RingSensorKind::Temperature)
                return CTaskBarModernLayout::TemperatureColor(value, light);
            if (LoadLike(v.type))
                return CTaskBarModernLayout::UsageColor(ClampPercent(value), light);
            return pal.primary;
        };
        std::vector<Tile> tiles;
        if (have_value && v.valid)
            tiles.push_back({ Tx(IDS_RING_NOW, L"Now"), value_text(v.value), value_color(v.value) });
        if (have_value && v.has_min)
            tiles.push_back({ Tx(IDS_RING_LOWEST, L"Lowest"), value_text(v.min), value_color(v.min) });
        // LibreHardwareMonitor's Max restarts when it starts polling: never show a highest below CheckIT's own peak today
        const float highest = (v.peak.valid && (!v.has_max || v.peak.value > v.max)) ? v.peak.value : v.max;
        if (have_value && v.has_max)
            tiles.push_back({ Tx(IDS_RING_HIGHEST, L"Highest"), value_text(highest), value_color(highest) });
        if (have_value && v.peak.valid)
            tiles.push_back({ Tx(L"IDS_FLY_PEAK_TODAY_TILE", L"Peak today"), value_text(v.peak.value), value_color(v.peak.value) });
        Add(m.left, TilesBlock(std::move(tiles)));

        Block details = MakeSection(Tx(IDS_RING_DETAILS, L"DETAILS"));
        if (!v.name.empty())
            details.rows.push_back(MakeRow(Tx(IDS_RING_SENSOR, L"Sensor"), v.name, pal.primary));
        if (!v.hardware_name.empty())
            details.rows.push_back(MakeRow(Tx(IDS_RING_HARDWARE, L"Hardware"), v.hardware_name, pal.primary));
        if (v.sensor_count > 0)
            details.rows.push_back(MakeRow(Tx(IDS_RING_TYPE, L"Type"), std::wstring(CRingEngine::SensorKindDisplayName(v.type).GetString()), pal.primary));
        if (!cfg.sources.empty())
            details.rows.push_back(MakeRow(Tx(L"IDS_FLY_IDENTIFIER", L"Identifier"), cfg.sources.front(), pal.primary));
        if (!have_value || v.sensor_count == 0)
        {
            const RingSensorState state = engine.GetCatalogState();
            const CString text = CRingEngine::GetStateText(state == RingSensorState::Found || state == RingSensorState::Unknown ? RingSensorState::Found : state, false);
            std::wstring msg = text.IsEmpty() ? Tx(IDS_RING_SENSOR_MISSING, L"This sensor is not available right now") : std::wstring(text.GetString());
            std::vector<ActionButton> actions;
            if (NeedsAdminOrDriver(c.state))
            {
                const std::wstring drv = DriverHint(c.state, IDS_FLY_BOARD_NEED_ADMIN,
                    L"Mainboard sensors need CheckIT to run as administrator (PawnIO driver)", IDS_FLY_BOARD_NEED_PAWNIO, L"Mainboard sensors need the PawnIO driver (pawnio.eu)");
                if (!drv.empty() && msg.find(drv) == std::wstring::npos)
                    msg += L"\n" + drv;
                actions.push_back(RestartAdminButton());
            }
            actions.push_back(ChooseSensorButton());
            Add(m.top, MakeEmpty(Tx(L"IDS_FLY_STATUS", L"STATUS"), msg, std::move(actions)));
            Add(m.bottom, std::move(details));
        }
        else
            Add(m.right, std::move(details));

        if (have_value && v.peak.valid)
            m.footer = PeakText(v.peak, value_text(v.peak.value));
    }
}

    void Build(Model& model, const BuildContext& context)
    {
        model = Model{};
        model.device = context.device;
        const int tabs = TabCount(context.device);
        BuildContext c = context;
        const int shown_tab = tabs > 0 ? (std::max)(0, (std::min)(tabs - 1, context.tab)) : 0;
        c.tab = LogicalTab(context.device, shown_tab);     //the builders branch on the full tab list
        switch (context.device)
        {
        case DetailDevice::CPU: BuildCpu(model, c); break;
        case DetailDevice::GPU: BuildGpu(model, c); break;
        case DetailDevice::RAM: BuildRam(model, c); break;
        case DetailDevice::BOARD: BuildBoard(model, c); break;
        case DetailDevice::FAN: BuildFan(model, c); break;
        case DetailDevice::SENSOR: BuildSensor(model, c); break;
        case DetailDevice::DISK: BuildDisk(model, c); break;
        default: BuildNet(model, c); break;
        }
        model.tab = shown_tab;
        model.name = TxFormat(IDS_FLY_WINDOW_NAME, L"CheckIT – <%1%> details", { DeviceName(context.device) });
        model.identity_color = DeviceColor(context.device, context.light, context.group);
        if (model.capacity < 2)
            model.capacity = 2;
    }

    COLORREF DeviceColor(DetailDevice device, bool light, int group)
    {
        switch (device)
        {
        case DetailDevice::CPU: return RingAccent(RingKind::CPU, Vivid(TDI_CPU, light), light);
        case DetailDevice::GPU: return RingAccent(RingKind::GPU, Vivid(TDI_GPU_USAGE, light), light);
        case DetailDevice::RAM: return RingAccent(RingKind::RAM, Vivid(TDI_MEMORY, light), light);
        case DetailDevice::BOARD: return RingAccent(RingKind::BOARD, CTaskBarModernLayout::BoardColor(light), light);
        case DetailDevice::DISK: return RingAccent(RingKind::DISK, Vivid(TDI_HDD_USAGE, light), light);
        case DetailDevice::FAN:
        case DetailDevice::SENSOR:
        {
            const ::RingKind kind = (device == DetailDevice::FAN) ? ::RingKind::FAN : ::RingKind::SENSOR;
            RingGroupConfig cfg = CRingEngine::DefaultGroup(kind);
            if (group >= 0)
                CRingEngine::Instance().GetGroup(group, cfg);
            return cfg.custom_color ? CTaskBarModernLayout::ReadableColor(cfg.color, light, CTaskBarModernLayout::GRAPHIC_CONTRAST)
                : CRingEngine::DefaultColor(kind, light);
        }
        default: return NetColor(false, light);     //the speed ring's inner (download) arc
        }
    }

    COLORREF NetColor(bool up, bool light)
    {
        //CTaskBarModernLayout::GetNetColor: the taskbar speed ring's colours
        return Vivid(up ? TDI_UP : TDI_DOWN, light);
    }

    namespace
    {
        AppUsageSource s_app_source{};

        // The first day a period counts by the calendar (today, the week's first day, the 1st)
        UsageDate NominalStart(CNetAppTracker::Period period)
        {
            const UsageDate today = CUsageHistory::Today();
            if (period == CNetAppTracker::Period::ThisMonth)
                return UsageDate{ today.year, today.month, 1 };
            if (period != CNetAppTracker::Period::ThisWeek)
                return today;
            const int day = CUsageHistory::DayNumber(today);
            const int weekday = ((day + 3) % 7 + 7) % 7;        //1970-01-01 was a Thursday; 0 = Monday
            return CUsageHistory::FromDayNumber(day - (weekday - CUsageHistory::FirstDayOfWeek() + 7) % 7);
        }
    }

    void SetAppUsageSource(AppUsageSource source)
    {
        s_app_source = source;
    }

    CNetAppTracker::Period AppPeriodForRange(int chart_range)
    {
        return chart_range == 1 ? CNetAppTracker::Period::ThisWeek : (chart_range == 2 ? CNetAppTracker::Period::ThisMonth : CNetAppTracker::Period::Today);
    }

    AppUsageSnapshot GetAppUsage(CNetAppTracker::Period period, size_t n)
    {
        if (s_app_source != nullptr)
            return s_app_source(period, n);
        //(UI thread: the flyout's model and its report)
        struct Cache
        {
            bool valid{};
            CNetAppTracker::Period period{};
            size_t n{};
            unsigned long long generation{};
            int today{};
            AppUsageSnapshot snapshot;
        };
        static Cache cache;
        CNetAppTracker& tracker = CNetAppTracker::Instance();
        const unsigned long long generation = tracker.Generation();
        const int today = CUsageHistory::DayNumber(CUsageHistory::Today());
        if (!cache.valid || cache.period != period || cache.n != n || cache.generation != generation || cache.today != today)
        {
            cache.snapshot.top = tracker.TopApps(period, n);
            cache.snapshot.total = tracker.PeriodTotal(period);
            cache.snapshot.since = tracker.TrackedSince();
            cache.snapshot.period_start = NominalStart(period);
            cache.valid = true;
            cache.period = period;
            cache.n = n;
            cache.generation = generation;
            cache.today = today;
        }
        AppUsageSnapshot snapshot = cache.snapshot;
        snapshot.status = tracker.GetStatus();
        snapshot.last_error = tracker.LastError();
        return snapshot;
    }

    std::wstring AppDisplayName(const CNetAppTracker::AppUsage& app)
    {
        switch (app.kind)
        {
        case CNetAppTracker::Kind::System: return Tx(L"IDS_FLY_APP_SYSTEM", L"System");
        case CNetAppTracker::Kind::Other: return Tx(L"IDS_FLY_APP_OTHER", L"Other apps");
        case CNetAppTracker::Kind::Unknown: return Tx(L"IDS_FLY_APP_UNKNOWN", L"Unknown app");
        default: return app.display_name.empty() ? app.exe_path : app.display_name;
        }
    }
}
