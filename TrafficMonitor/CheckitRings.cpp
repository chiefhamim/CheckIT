// CheckitRings.cpp: the CheckIT ring model engine, see CheckitRings.h
#include "stdafx.h"
#include "CheckitRings.h"
#include "TrafficMonitor.h"
#include "TrafficMonitorDlg.h"
#include "TaskBarDlg.h"
#include "TaskBarModernLayout.h"
#include "TaskbarDefaultStyle.h"
#include "IniHelper.h"
#include <mutex>
#include <atomic>
#include <algorithm>
#include <cmath>

using OpenHardwareMonitorApi::SensorKind;
using OpenHardwareMonitorApi::HardwareKind;
using OpenHardwareMonitorApi::SensorKindBit;
using OpenHardwareMonitorApi::WatchedSensor;
using OpenHardwareMonitorApi::SensorSnapshot;

namespace
{
    const wchar_t* const RINGS_SECTION = L"rings";
    const wchar_t* const SOURCE_NONE = L"none";
    constexpr int RINGS_VERSION = 1;
    constexpr float GPU_FAN_IDLE_TEMPERATURE = 60.f;    // a GPU fan at 0 RPM below this is in zero-RPM ("idle stop") mode

    struct KindInfo { RingKind kind; const wchar_t* key; };
    const KindInfo KINDS[]{
        { RingKind::CPU, L"cpu" }, { RingKind::GPU, L"gpu" }, { RingKind::RAM, L"ram" }, { RingKind::BOARD, L"board" },
        { RingKind::NET, L"net" }, { RingKind::DISK, L"disk" }, { RingKind::TODAY, L"today" }, { RingKind::FAN, L"fan" },
        { RingKind::SENSOR, L"sensor" },
    };

    bool IsGpuHardware(HardwareKind kind)
    {
        return kind == HardwareKind::GpuNvidia || kind == HardwareKind::GpuAmd || kind == HardwareKind::GpuIntel;
    }

    // "/lpc/nct6687d/0/fan/1" -> "/lpc/nct6687d/0/control/1" (LHM names a fan's duty sensor this way)
    std::wstring ControlIdentifierOf(const std::wstring& fan_identifier)
    {
        const size_t pos = fan_identifier.rfind(L"/fan/");
        if (pos == std::wstring::npos)
            return {};
        return fan_identifier.substr(0, pos) + L"/control/" + fan_identifier.substr(pos + 5);
    }

    bool Contains(const std::vector<std::wstring>& list, const std::wstring& value)
    {
        return std::find(list.begin(), list.end(), value) != list.end();
    }

    // Kind of a built-in taskbar item
    bool KindOfItem(DisplayItem item, RingKind& kind)
    {
        switch (item)
        {
        case TDI_CPU: case TDI_CPU_TEMP: case TDI_CPU_FREQ: kind = RingKind::CPU; return true;
        case TDI_GPU_USAGE: case TDI_GPU_TEMP: case TDI_GPU_VRAM: kind = RingKind::GPU; return true;
        case TDI_MEMORY: kind = RingKind::RAM; return true;
        case TDI_UP: case TDI_DOWN: case TDI_TOTAL_SPEED: kind = RingKind::NET; return true;
        case TDI_HDD_USAGE: case TDI_HDD_TEMP: kind = RingKind::DISK; return true;
        case TDI_MAIN_BOARD_TEMP: kind = RingKind::BOARD; return true;
        case TDI_TODAY_TRAFFIC: kind = RingKind::TODAY; return true;
        default: return false;
        }
    }

    std::wstring ColorToString(COLORREF color)
    {
        wchar_t buff[16];
        swprintf_s(buff, L"#%02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
        return buff;
    }

    bool ColorFromString(const std::wstring& text, COLORREF& color)
    {
        std::wstring hex = text;
        if (!hex.empty() && hex[0] == L'#')
            hex.erase(0, 1);
        if (hex.size() != 6)
            return false;
        wchar_t* end{};
        const unsigned long value = wcstoul(hex.c_str(), &end, 16);
        if (end == hex.c_str() || *end != L'\0')
            return false;
        color = RGB((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
        return true;
    }

    std::vector<std::wstring> SplitSources(const std::wstring& text)
    {
        std::vector<std::wstring> list;
        size_t start = 0;
        while (start <= text.size())
        {
            size_t end = text.find(L'|', start);
            if (end == std::wstring::npos)
                end = text.size();
            std::wstring item = text.substr(start, end - start);
            while (!item.empty() && item.front() == L' ')
                item.erase(0, 1);
            while (!item.empty() && item.back() == L' ')
                item.pop_back();
            if (!item.empty() && !Contains(list, item))
                list.push_back(item);
            start = end + 1;
        }
        return list;
    }

    std::wstring JoinSources(const std::vector<std::wstring>& list)
    {
        std::wstring text;
        for (const auto& item : list)
        {
            if (!text.empty())
                text += L'|';
            text += item;
        }
        return text;
    }

    float ClampPercent(float value)
    {
        return (std::max)(0.f, (std::min)(100.f, value));
    }

    // Ring position of a value: the custom range, else auto per type (% as is, temperature 0-100 °C, others: highest seen)
    float RangePercent(const RingGroupConfig& group, SensorKind type, float value, float max_seen)
    {
        if (group.custom_range && group.range_max > group.range_min)
            return ClampPercent((value - group.range_min) * 100.f / (group.range_max - group.range_min));
        switch (type)
        {
        case SensorKind::Load: case SensorKind::Control: case SensorKind::Level: case SensorKind::Humidity:
        case SensorKind::Temperature:
            return ClampPercent(value);
        default:
            return max_seen > 0.f ? ClampPercent(value * 100.f / max_seen) : 0.f;
        }
    }

    void Push(DetailHistory& history, float value, int interval_ms)
    {
        const int capacity = (std::max)(2, 60000 / (std::max)(1, interval_ms));
        if (history.capacity != capacity || history.interval_ms != interval_ms)
        {
            history.capacity = capacity;
            history.interval_ms = interval_ms;
            history.values.clear();
            history.values.reserve(static_cast<size_t>(capacity));
        }
        if (history.values.size() >= static_cast<size_t>(capacity))
            history.values.erase(history.values.begin());
        history.values.push_back(value);
    }

    void UpdatePeak(DetailPeak& peak, float value, const SYSTEMTIME& now)
    {
        if (!peak.valid || value > peak.value)
        {
            peak.valid = true;
            peak.value = value;
            peak.hour = now.wHour;
            peak.minute = now.wMinute;
        }
    }
}

/////////////////////////////////////////////////////////////////////////////

struct CRingEngine::Impl
{
    mutable std::mutex lock;
    RingSettings settings;                      // the configured list (settings.configured), else empty
    unsigned long long version{ 1 };
    std::vector<std::wstring> watch_ids;
    unsigned int watch_kinds{};
    unsigned long long watch_version{ 1 };
    std::vector<RingGroupValue> values;         // one per configured group
    std::vector<RingGroupConfig> values_groups; // the groups "values" belong to
    std::vector<CatalogSensor> catalog;
    RingSensorState catalog_state{ RingSensorState::Unknown };
    std::vector<FanInfo> fans;
    RingSensorState fan_state{ RingSensorState::Unknown };
    std::atomic<bool> catalog_wanted{};

    // Monitor thread only
    RingSettings tick_settings;
    unsigned long long tick_version{};
    unsigned long long fans_generation{ ~0ULL };
    std::vector<size_t> fan_rpm_index, fan_duty_index;     // fans from the watch: their sensors' indexes
    int peak_day{ -1 };
};

CRingEngine& CRingEngine::Instance()
{
    static CRingEngine instance;
    return instance;
}

CRingEngine::CRingEngine()
    : m_impl(std::make_unique<Impl>())
{
#ifdef WITHOUT_TEMPERATURE
    m_impl->catalog_state = RingSensorState::NotInBuild;
    m_impl->fan_state = RingSensorState::NotInBuild;
#endif
}

CRingEngine::~CRingEngine()
{
}

/////////////////////////////////////////////////////////////////////////////
// Settings

const wchar_t* CRingEngine::KindKey(RingKind kind)
{
    for (const auto& info : KINDS)
    {
        if (info.kind == kind)
            return info.key;
    }
    return L"sensor";
}

bool CRingEngine::KindFromKey(const std::wstring& key, RingKind& kind)
{
    for (const auto& info : KINDS)
    {
        if (_wcsicmp(info.key, key.c_str()) == 0)
        {
            kind = info.kind;
            return true;
        }
    }
    return false;
}

COLORREF CRingEngine::DefaultColor(RingKind kind, bool light)
{
    switch (kind)
    {
    case RingKind::CPU: return CTaskbarDefaultStyle::GetVividMetricColor(TDI_CPU, light);
    case RingKind::GPU: return CTaskbarDefaultStyle::GetVividMetricColor(TDI_GPU_USAGE, light);
    case RingKind::RAM: return CTaskbarDefaultStyle::GetVividMetricColor(TDI_MEMORY, light);
    case RingKind::DISK: return CTaskbarDefaultStyle::GetVividMetricColor(TDI_HDD_USAGE, light);
    case RingKind::TODAY: return CTaskbarDefaultStyle::GetVividMetricColor(TDI_TODAY_TRAFFIC, light);
    case RingKind::NET: return CTaskbarDefaultStyle::GetVividMetricColor(TDI_DOWN, light);
    case RingKind::BOARD: return CTaskBarModernLayout::BoardColor(light);
    case RingKind::FAN: return light ? RGB(0x0E, 0x74, 0x90) : RGB(0x22, 0xD3, 0xEE);      // cyan
    default: return light ? RGB(0x00, 0x5F, 0xB8) : RGB(0x60, 0xCD, 0xFF);                 // sky blue
    }
}

RingGroupConfig CRingEngine::DefaultGroup(RingKind kind)
{
    RingGroupConfig group;
    group.kind = kind;
    return group;
}

RingSettings CRingEngine::DeriveSettings()
{
    //Built-in kinds by their first displayed item (the order the layout used before the ring model), then the kinds
    //without a displayed item, in item order, then FAN (off)
    RingSettings settings;
    std::vector<RingKind> displayed, hidden;
    for (const auto& item : theApp.m_taskbar_data.item_order.GetAllDisplayItemsWithOrder())
    {
        if (item.IsPlugin())
            continue;
        RingKind kind{};
        if (!KindOfItem(item.ItemType(), kind))
            continue;
        const bool shown = theApp.IsTaksbarItemDisplayed(item);
        auto& list = shown ? displayed : hidden;
        if (std::find(displayed.begin(), displayed.end(), kind) == displayed.end() && std::find(list.begin(), list.end(), kind) == list.end())
            list.push_back(kind);
    }
    for (RingKind kind : hidden)
    {
        if (std::find(displayed.begin(), displayed.end(), kind) == displayed.end())
            displayed.push_back(kind);
    }
    for (RingKind kind : { RingKind::CPU, RingKind::GPU, RingKind::RAM, RingKind::BOARD, RingKind::NET, RingKind::DISK, RingKind::TODAY })
    {
        if (std::find(displayed.begin(), displayed.end(), kind) == displayed.end())
            displayed.push_back(kind);
    }
    for (RingKind kind : displayed)
        settings.groups.push_back(DefaultGroup(kind));
    RingGroupConfig fan = DefaultGroup(RingKind::FAN);
    fan.enabled = false;
    settings.groups.push_back(fan);
    return settings;
}

RingSettings CRingEngine::GetSettings() const
{
    {
        std::lock_guard<std::mutex> lock(m_impl->lock);
        if (m_impl->settings.configured)
            return m_impl->settings;
    }
    return DeriveSettings();
}

bool CRingEngine::IsConfigured() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    return m_impl->settings.configured;
}

unsigned long long CRingEngine::GetVersion() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    return m_impl->version;
}

int CRingEngine::GetGroupCount() const
{
    return static_cast<int>(GetSettings().groups.size());
}

bool CRingEngine::GetGroup(int index, RingGroupConfig& group) const
{
    const RingSettings settings = GetSettings();
    if (index < 0 || index >= static_cast<int>(settings.groups.size()))
        return false;
    group = settings.groups[static_cast<size_t>(index)];
    return true;
}

std::wstring CRingEngine::GetDefaultLabel(int index) const
{
    RingGroupConfig group;
    if (!GetGroup(index, group))
        return {};
    switch (group.kind)
    {
    case RingKind::CPU: return L"CPU";
    case RingKind::GPU: return L"GPU";
    case RingKind::RAM: return L"RAM";
    case RingKind::BOARD: return L"MB";
    case RingKind::NET: return L"NET";
    case RingKind::DISK: return L"DISK";
    case RingKind::FAN: return L"FAN";
    case RingKind::TODAY:
    {
        std::wstring label{ theApp.m_taskbar_data.disp_str.GetConst(TDI_TODAY_TRAFFIC) };
        while (!label.empty() && (label.back() == L' ' || label.back() == L':' || label.back() == L'：'))
            label.pop_back();
        return label;
    }
    default:
    {
        //A short tag of the sensor's type (like "CPU"): the full sensor name is in the flyout
        RingGroupValue value;
        SensorKind type = SensorKind::Other;
        if (GetGroupValue(index, value))
            type = value.type;
        else
        {
            for (const auto& sensor : GetCatalog())
            {
                if (!group.sources.empty() && sensor.identifier == group.sources.front())
                    type = sensor.type;
            }
        }
        return SensorLabel(type);
    }
    }
}

const wchar_t* CRingEngine::SensorLabel(RingSensorKind type)
{
    switch (type)
    {
    case SensorKind::Temperature: return L"TEMP";
    case SensorKind::Power: return L"PWR";
    case SensorKind::Clock: case SensorKind::Frequency: return L"CLK";
    case SensorKind::Voltage: return L"VOLT";
    case SensorKind::Current: return L"AMP";
    case SensorKind::Load: return L"LOAD";
    case SensorKind::Fan: return L"FAN";
    case SensorKind::Control: return L"DUTY";
    case SensorKind::Data: case SensorKind::SmallData: return L"DATA";
    case SensorKind::Throughput: return L"I/O";
    case SensorKind::Flow: return L"FLOW";
    case SensorKind::Level: return L"LVL";
    default: return L"SENS";
    }
}

void CRingEngine::SetSettings(const RingSettings& settings)
{
    {
        std::lock_guard<std::mutex> lock(m_impl->lock);
        m_impl->settings = settings;
        m_impl->settings.configured = true;
    }
    Changed(true);
}

bool CRingEngine::SetGroup(int index, const RingGroupConfig& group)
{
    RingSettings settings = GetSettings();
    if (index < 0 || index >= static_cast<int>(settings.groups.size()))
        return false;
    settings.groups[static_cast<size_t>(index)] = group;
    SetSettings(settings);
    return true;
}

int CRingEngine::AddGroup(RingKind kind, const std::vector<std::wstring>& sources)
{
    RingSettings settings = GetSettings();
    RingGroupConfig group = DefaultGroup(kind);
    group.sources = sources;
    settings.groups.push_back(group);
    SetSettings(settings);
    return static_cast<int>(settings.groups.size()) - 1;
}

bool CRingEngine::RemoveGroup(int index)
{
    RingSettings settings = GetSettings();
    if (index < 0 || index >= static_cast<int>(settings.groups.size()))
        return false;
    settings.groups.erase(settings.groups.begin() + index);
    SetSettings(settings);
    return true;
}

bool CRingEngine::MoveGroup(int from, int to)
{
    RingSettings settings = GetSettings();
    const int count = static_cast<int>(settings.groups.size());
    if (from < 0 || from >= count || to < 0 || to >= count)
        return false;
    if (from == to)
        return true;
    RingGroupConfig group = settings.groups[static_cast<size_t>(from)];
    settings.groups.erase(settings.groups.begin() + from);
    settings.groups.insert(settings.groups.begin() + to, group);
    SetSettings(settings);
    return true;
}

bool CRingEngine::ResetGroup(int index)
{
    RingGroupConfig group;
    if (!GetGroup(index, group))
        return false;
    RingGroupConfig reset = DefaultGroup(group.kind);
    reset.enabled = group.enabled;
    if (group.kind == RingKind::FAN || group.kind == RingKind::SENSOR)
    {
        reset.sources = group.sources;
        reset.max_seen = group.max_seen;
    }
    return SetGroup(index, reset);
}

void CRingEngine::ResetAll()
{
    {
        std::lock_guard<std::mutex> lock(m_impl->lock);
        m_impl->settings = RingSettings{};
    }
    Changed(true);
}

void CRingEngine::Save()
{
    theApp.SaveConfig();
}

void CRingEngine::Changed(bool relayout)
{
    {
        std::lock_guard<std::mutex> lock(m_impl->lock);
        Impl& impl = *m_impl;
        impl.version++;
        //The sensors the enabled groups read
        std::vector<std::wstring> ids;
        unsigned int kinds = 0;
        for (const auto& group : impl.settings.groups)
        {
            if (!group.enabled)
                continue;
            if (group.kind == RingKind::FAN)
            {
                if (group.sources.empty())
                    kinds |= SensorKindBit(SensorKind::Fan) | SensorKindBit(SensorKind::Control);
                for (const auto& id : group.sources)
                {
                    if (!Contains(ids, id))
                        ids.push_back(id);
                    const std::wstring control = ControlIdentifierOf(id);
                    if (!control.empty() && !Contains(ids, control))
                        ids.push_back(control);
                }
                continue;
            }
            if (!group.sources.empty() && !Contains(ids, group.sources.front()))
                ids.push_back(group.sources.front());
            if (group.kind != RingKind::SENSOR && !group.source2.empty() && group.source2 != SOURCE_NONE && !Contains(ids, group.source2))
                ids.push_back(group.source2);
        }
        if (ids != impl.watch_ids || kinds != impl.watch_kinds)
        {
            impl.watch_ids = ids;
            impl.watch_kinds = kinds;
            impl.watch_version++;
        }
        //Keep the live values of groups that are still there (same kind and sources), so a live preview does not blank them
        std::vector<RingGroupValue> values(impl.settings.groups.size());
        std::vector<bool> used(impl.values.size());
        const std::vector<RingGroupConfig>& old_groups = impl.values_groups;
        for (size_t i = 0; i < values.size(); i++)
        {
            for (size_t k = 0; k < impl.values.size() && k < old_groups.size(); k++)
            {
                if (!used[k] && old_groups[k].kind == impl.settings.groups[i].kind && old_groups[k].sources == impl.settings.groups[i].sources)
                {
                    values[i] = std::move(impl.values[k]);
                    used[k] = true;
                    break;
                }
            }
        }
        impl.values.swap(values);
        impl.values_groups = impl.settings.groups;
    }
    if (!relayout)
        return;
    CTrafficMonitorDlg* dlg = CTrafficMonitorDlg::Instance();
    if (dlg != nullptr && ::IsWindow(dlg->GetSafeHwnd()))
    {
        dlg->Invalidate(FALSE);
        if (dlg->IsTaskbarWndValid())
        {
            CTaskBarDlg* taskbar = dlg->GetTaskbarWindow();
            taskbar->ApplySettings();
            taskbar->WidthChanged();
            taskbar->AdjustWindowPos();
            taskbar->Invalidate(FALSE);
        }
    }
}

/////////////////////////////////////////////////////////////////////////////
// Temperature unit and formatting

bool CRingEngine::IsFahrenheit()
{
    return theApp.m_general_data.temperature_fahrenheit;
}

void CRingEngine::SetFahrenheit(bool fahrenheit)
{
    if (theApp.m_general_data.temperature_fahrenheit == fahrenheit)
        return;
    theApp.m_general_data.temperature_fahrenheit = fahrenheit;
    Changed(true);
}

float CRingEngine::ToDisplayTemperature(float celsius)
{
    return IsFahrenheit() ? celsius * 9.f / 5.f + 32.f : celsius;
}

const wchar_t* CRingEngine::TemperatureUnit()
{
    return IsFahrenheit() ? L"°F" : L"°C";
}

void CRingEngine::FormatValue(RingSensorKind type, float value, int decimals, std::wstring& number, std::wstring& unit)
{
    int digits = 0;
    switch (type)
    {
    case SensorKind::Temperature:
        value = ToDisplayTemperature(value);
        unit = L"°";
        digits = 0;
        break;
    case SensorKind::Load: case SensorKind::Control: case SensorKind::Level: case SensorKind::Humidity:
        unit = L"%";
        digits = 0;
        break;
    case SensorKind::Clock:
        if (decimals < 0 && value >= 1000.f)
        {
            value /= 1000.f;
            unit = L"GHz";
            digits = 2;
        }
        else
        {
            unit = L"MHz";
            digits = 0;
        }
        break;
    case SensorKind::Frequency: unit = L"Hz"; digits = 0; break;
    case SensorKind::Power: unit = L"W"; digits = (value < 10.f ? 1 : 0); break;
    case SensorKind::Voltage: unit = L"V"; digits = 3; break;
    case SensorKind::Current: unit = L"A"; digits = 2; break;
    case SensorKind::Fan: unit = L"RPM"; digits = 0; break;
    case SensorKind::Flow: unit = L"L/h"; digits = 0; break;
    case SensorKind::Data: unit = L"GB"; digits = 1; break;
    case SensorKind::SmallData: unit = L"MB"; digits = 0; break;
    case SensorKind::Throughput:
    {
        static const wchar_t* UNITS[]{ L"B/s", L"KB/s", L"MB/s", L"GB/s" };
        int u = 0;
        while (value >= 1000.f && u < 3)
        {
            value /= 1024.f;
            u++;
        }
        unit = UNITS[u];
        digits = (u == 0 ? 0 : (value < 100.f ? 2 : 1));
        break;
    }
    case SensorKind::TimeSpan: unit = L"s"; digits = 0; break;
    case SensorKind::Timing: unit = L"ns"; digits = 1; break;
    case SensorKind::Energy: unit = L"mWh"; digits = 0; break;
    case SensorKind::Noise: unit = L"dBA"; digits = 0; break;
    case SensorKind::Conductivity: unit = L"µS/cm"; digits = 0; break;
    case SensorKind::Factor: unit.clear(); digits = 2; break;
    default: unit.clear(); digits = 1; break;
    }
    if (decimals >= 0)
        digits = (std::min)(decimals, 3);
    wchar_t buff[32];
    swprintf_s(buff, L"%.*f", digits, value);
    number = buff;
    if (number == L"-0")
        number = L"0";
}

std::wstring CRingEngine::FormatValueText(RingSensorKind type, float value, int decimals)
{
    std::wstring number, unit;
    FormatValue(type, value, decimals, number, unit);
    if (unit.empty())
        return number;
    if (type == SensorKind::Temperature)
        return number + TemperatureUnit();
    if (unit == L"%")
        return number + unit;
    return number + L' ' + unit;
}

const wchar_t* CRingEngine::SensorKindName(RingSensorKind type)
{
    switch (type)
    {
    case SensorKind::Voltage: return L"Voltage";
    case SensorKind::Current: return L"Current";
    case SensorKind::Power: return L"Power";
    case SensorKind::Clock: return L"Clock";
    case SensorKind::Temperature: return L"Temperature";
    case SensorKind::Load: return L"Load";
    case SensorKind::Frequency: return L"Frequency";
    case SensorKind::Fan: return L"Fan";
    case SensorKind::Flow: return L"Flow";
    case SensorKind::Control: return L"Control";
    case SensorKind::Level: return L"Level";
    case SensorKind::Factor: return L"Factor";
    case SensorKind::Data: return L"Data";
    case SensorKind::SmallData: return L"SmallData";
    case SensorKind::Throughput: return L"Throughput";
    case SensorKind::TimeSpan: return L"TimeSpan";
    case SensorKind::Timing: return L"Timing";
    case SensorKind::Energy: return L"Energy";
    case SensorKind::Noise: return L"Noise";
    case SensorKind::Conductivity: return L"Conductivity";
    case SensorKind::Humidity: return L"Humidity";
    default: return L"Other";
    }
}

CString CRingEngine::SensorKindDisplayName(RingSensorKind type)
{
    switch (type)
    {
    case SensorKind::Temperature: return CCommon::LoadText(IDS_SENSOR_TYPE_TEMPERATURE);
    case SensorKind::Load: return CCommon::LoadText(IDS_SENSOR_TYPE_LOAD);
    case SensorKind::Clock: return CCommon::LoadText(IDS_SENSOR_TYPE_CLOCK);
    case SensorKind::Power: return CCommon::LoadText(IDS_SENSOR_TYPE_POWER);
    case SensorKind::Voltage: return CCommon::LoadText(IDS_SENSOR_TYPE_VOLTAGE);
    case SensorKind::Current: return CCommon::LoadText(IDS_SENSOR_TYPE_CURRENT);
    case SensorKind::Fan: return CCommon::LoadText(IDS_SENSOR_TYPE_FAN);
    case SensorKind::Control: return CCommon::LoadText(IDS_SENSOR_TYPE_CONTROL);
    case SensorKind::Data: case SensorKind::SmallData: return CCommon::LoadText(IDS_SENSOR_TYPE_DATA);
    case SensorKind::Throughput: return CCommon::LoadText(IDS_SENSOR_TYPE_THROUGHPUT);
    case SensorKind::Level: return CCommon::LoadText(IDS_SENSOR_TYPE_LEVEL);
    case SensorKind::Frequency: return CCommon::LoadText(IDS_SENSOR_TYPE_FREQUENCY);
    default: return CCommon::LoadText(IDS_SENSOR_TYPE_OTHER);
    }
}

/////////////////////////////////////////////////////////////////////////////
// Settings file

void CRingEngine::Load(const CIniHelper& ini)
{
    std::wstring unit = ini.GetString(L"general", L"temperature_unit", L"C");
    theApp.m_general_data.temperature_fahrenheit = (!unit.empty() && (unit[0] == L'F' || unit[0] == L'f'));

    RingSettings settings;
    const int count = ini.GetInt(RINGS_SECTION, L"count", -1);
    if (count >= 0)
    {
        settings.configured = true;
        for (int i = 0; i < count && i < 64; i++)
        {
            auto key = [i](const wchar_t* name) { return L"g" + std::to_wstring(i) + L"_" + name; };
            RingKind kind{};
            if (!KindFromKey(ini.GetString(RINGS_SECTION, key(L"kind").c_str(), L""), kind))
                continue;
            RingGroupConfig group = DefaultGroup(kind);
            group.enabled = ini.GetBool(RINGS_SECTION, key(L"enabled").c_str(), true);
            group.label = ini.GetString(RINGS_SECTION, key(L"label").c_str(), L"");
            COLORREF color{};
            if (ColorFromString(ini.GetString(RINGS_SECTION, key(L"color").c_str(), L""), color))
            {
                group.custom_color = true;
                group.color = color;
            }
            group.sources = SplitSources(ini.GetString(RINGS_SECTION, key(L"source").c_str(), L""));
            group.source2 = ini.GetString(RINGS_SECTION, key(L"source2").c_str(), L"");
            const std::wstring range = ini.GetString(RINGS_SECTION, key(L"range").c_str(), L"auto");
            const size_t comma = range.find(L',');
            if (comma != std::wstring::npos)
            {
                const float min_value = static_cast<float>(_wtof(range.substr(0, comma).c_str()));
                const float max_value = static_cast<float>(_wtof(range.substr(comma + 1).c_str()));
                if (max_value > min_value)
                {
                    group.custom_range = true;
                    group.range_min = min_value;
                    group.range_max = max_value;
                }
            }
            group.decimals = (std::max)(-1, (std::min)(3, ini.GetInt(RINGS_SECTION, key(L"decimals").c_str(), -1)));
            group.reactive = ini.GetBool(RINGS_SECTION, key(L"reactive").c_str(), true);
            const std::wstring mode = ini.GetString(RINGS_SECTION, key(L"fan_mode").c_str(), L"speed");
            group.fan_mode = (mode == L"duty" ? RingFanMode::DUTY : (mode == L"none" ? RingFanMode::NONE : RingFanMode::SPEED));
            group.max_seen = (std::max)(0.f, static_cast<float>(_wtof(ini.GetString(RINGS_SECTION, key(L"max_seen").c_str(), L"0").c_str())));
            settings.groups.push_back(std::move(group));
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_impl->lock);
        m_impl->settings = settings;
    }
    Changed(false);
}

void CRingEngine::SaveTo(CIniHelper& ini) const
{
    ini.WriteString(L"general", L"temperature_unit", IsFahrenheit() ? L"F" : L"C");
    RingSettings settings;
    std::vector<float> max_seen;
    {
        std::lock_guard<std::mutex> lock(m_impl->lock);
        settings = m_impl->settings;
        for (const auto& value : m_impl->values)
            max_seen.push_back(value.max_seen);
    }
    ini.RemoveSection(RINGS_SECTION);
    if (!settings.configured)
        return;
    ini.WriteInt(RINGS_SECTION, L"version", RINGS_VERSION);
    ini.WriteInt(RINGS_SECTION, L"count", static_cast<int>(settings.groups.size()));
    for (size_t i = 0; i < settings.groups.size(); i++)
    {
        const RingGroupConfig& group = settings.groups[i];
        auto key = [i](const wchar_t* name) { return L"g" + std::to_wstring(i) + L"_" + name; };
        auto quoted = [](const std::wstring& text) { return DEF_CH + text + DEF_CH; };
        ini.WriteString(RINGS_SECTION, key(L"kind").c_str(), KindKey(group.kind));
        ini.WriteBool(RINGS_SECTION, key(L"enabled").c_str(), group.enabled);
        ini.WriteString(RINGS_SECTION, key(L"label").c_str(), quoted(group.label));
        ini.WriteString(RINGS_SECTION, key(L"color").c_str(), group.custom_color ? ColorToString(group.color) : std::wstring());
        ini.WriteString(RINGS_SECTION, key(L"source").c_str(), quoted(JoinSources(group.sources)));
        ini.WriteString(RINGS_SECTION, key(L"source2").c_str(), quoted(group.source2));
        if (group.custom_range)
        {
            wchar_t buff[64];
            swprintf_s(buff, L"%g,%g", group.range_min, group.range_max);
            ini.WriteString(RINGS_SECTION, key(L"range").c_str(), buff);
        }
        else
        {
            ini.WriteString(RINGS_SECTION, key(L"range").c_str(), L"auto");
        }
        ini.WriteInt(RINGS_SECTION, key(L"decimals").c_str(), group.decimals);
        ini.WriteBool(RINGS_SECTION, key(L"reactive").c_str(), group.reactive);
        if (group.kind == RingKind::FAN)
            ini.WriteString(RINGS_SECTION, key(L"fan_mode").c_str(), group.fan_mode == RingFanMode::DUTY ? L"duty" : (group.fan_mode == RingFanMode::NONE ? L"none" : L"speed"));
        if (group.kind == RingKind::FAN || group.kind == RingKind::SENSOR)
        {
            const float seen = (std::max)(group.max_seen, i < max_seen.size() ? max_seen[i] : 0.f);
            wchar_t buff[32];
            swprintf_s(buff, L"%g", std::round(seen * 10.f) / 10.f);
            ini.WriteString(RINGS_SECTION, key(L"max_seen").c_str(), buff);
        }
    }
}

bool CRingEngine::ExportSettings(const std::wstring& path)
{
    if (path.empty())
        return false;
    theApp.SaveConfig();
    return ::CopyFileW(theApp.m_config_path.c_str(), path.c_str(), FALSE) != FALSE;
}

bool CRingEngine::ImportSettings(const std::wstring& path, bool& restart_needed, std::wstring* error)
{
    restart_needed = false;
    auto fail = [error](const wchar_t* text) { if (error != nullptr) *error = text; return false; };
    if (path.empty() || !CCommon::FileExist(path.c_str()))
        return fail(L"file not found");
    //It must look like a CheckIT / TrafficMonitor config file
    CIniHelper source{ path };
    std::map<std::wstring, std::wstring> task_bar, general;
    source.GetAllKeyValues(L"task_bar", task_bar);
    source.GetAllKeyValues(L"general", general);
    if (task_bar.empty() && general.empty())
        return fail(L"not a CheckIT settings file");
    const std::wstring config = theApp.m_config_path;
    ::CopyFileW(config.c_str(), (config + L".bak").c_str(), FALSE);
    if (!::CopyFileW(path.c_str(), config.c_str(), FALSE))
        return fail(L"config.ini could not be written");
    //Reload everything from the new file (LoadConfig also loads the rings), so the next SaveConfig keeps it
    theApp.LoadConfig();
    Changed(true);
    restart_needed = true;
    return true;
}

/////////////////////////////////////////////////////////////////////////////
// Sensors

void CRingEngine::SetCatalogWanted(bool wanted)
{
    m_impl->catalog_wanted = wanted;
}

bool CRingEngine::IsCatalogWanted() const
{
    return m_impl->catalog_wanted.load();
}

bool CRingEngine::IsSnapshotWanted() const
{
#ifdef WITHOUT_TEMPERATURE
    return false;
#else
    return m_impl->catalog_wanted.load();
#endif
}

bool CheckitRingsSnapshotWanted()
{
    return CRingEngine::Instance().IsSnapshotWanted();
}

std::vector<CatalogSensor> CRingEngine::GetCatalog(unsigned int kind_mask) const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    if (kind_mask == ~0u)
        return m_impl->catalog;
    std::vector<CatalogSensor> list;
    for (const auto& sensor : m_impl->catalog)
    {
        if (kind_mask & SensorKindBit(sensor.type))
            list.push_back(sensor);
    }
    return list;
}

RingSensorState CRingEngine::GetCatalogState() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    return m_impl->catalog_state;
}

std::vector<FanInfo> CRingEngine::GetFans() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    return m_impl->fans;
}

RingSensorState CRingEngine::GetFanState() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    return m_impl->fan_state;
}

CString CRingEngine::GetStateText(RingSensorState state, bool fans)
{
    switch (state)
    {
    case RingSensorState::NotInBuild: return CCommon::LoadText(IDS_RING_NOT_IN_BUILD);
    case RingSensorState::MonitoringOff: return CCommon::LoadText(IDS_RING_MONITORING_OFF);
    case RingSensorState::Unknown: return CCommon::LoadText(IDS_RING_SCANNING);
    case RingSensorState::NotFound: return CCommon::LoadText(fans ? IDS_RING_NO_FANS : IDS_RING_NO_SENSORS);
    default: return CString();
    }
}

bool CRingEngine::GetGroupValue(int index, RingGroupValue& value, bool with_history) const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    if (index < 0 || index >= static_cast<int>(m_impl->values.size()))
        return false;
    const RingGroupValue& source = m_impl->values[static_cast<size_t>(index)];
    //Without the history unless asked (the taskbar reads the values every frame: no copy of 60 samples)
    value.valid = source.valid;
    value.value = source.value;
    value.percent = source.percent;
    value.type = source.type;
    value.number = source.number;
    value.unit = source.unit;
    value.name = source.name;
    value.hardware_name = source.hardware_name;
    value.idle_stop = source.idle_stop;
    value.sensor_count = source.sensor_count;
    value.valid2 = source.valid2;
    value.value2 = source.value2;
    value.type2 = source.type2;
    value.text2 = source.text2;
    value.max_seen = source.max_seen;
    value.has_min = source.has_min;
    value.has_max = source.has_max;
    value.min = source.min;
    value.max = source.max;
    value.peak = source.peak;
    if (with_history)
        value.history = source.history;
    else
        value.history.values.clear();
    return true;
}

/////////////////////////////////////////////////////////////////////////////
// Monitor thread

bool CRingEngine::GetWatchRequest(std::vector<std::wstring>& identifiers, unsigned int& kind_mask, unsigned long long& version) const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    if (version == m_impl->watch_version)
        return false;
    identifiers = m_impl->watch_ids;
    kind_mask = m_impl->watch_kinds;
    version = m_impl->watch_version;
    return true;
}

namespace
{
    // A flat sensor list: the watch readings or the catalog, seen the same way
    struct FlatSensor
    {
        const OpenHardwareMonitorApi::SensorReading* reading;
        HardwareKind hardware_type;
        const std::wstring* hardware_name;
        const std::wstring* hardware_identifier;
    };

    // The duty sensor of the fan at `fan` in `sensors`: "/fan/N" -> "/control/N", else a control of the same hardware and name
    int FindControl(const std::vector<FlatSensor>& sensors, size_t fan)
    {
        const std::wstring& id = sensors[fan].reading->identifier;
        const size_t pos = id.rfind(L"/fan/");
        for (size_t i = 0; i < sensors.size(); i++)
        {
            const auto& s = sensors[i];
            if (s.reading->type != SensorKind::Control || *s.hardware_identifier != *sensors[fan].hardware_identifier)
                continue;
            const std::wstring& cid = s.reading->identifier;
            if (pos != std::wstring::npos && cid.size() == id.size() + 4 && cid.compare(0, pos, id, 0, pos) == 0
                && cid.compare(pos, 9, L"/control/") == 0 && cid.compare(pos + 9, std::wstring::npos, id, pos + 5, std::wstring::npos) == 0)
                return static_cast<int>(i);
        }
        for (size_t i = 0; i < sensors.size(); i++)
        {
            const auto& s = sensors[i];
            if (s.reading->type == SensorKind::Control && *s.hardware_identifier == *sensors[fan].hardware_identifier && s.reading->name == sensors[fan].reading->name)
                return static_cast<int>(i);
        }
        return -1;
    }

    void BuildFans(const std::vector<FlatSensor>& sensors, float gpu_temperature, std::vector<FanInfo>& fans,
        std::vector<size_t>* rpm_index, std::vector<size_t>* duty_index)
    {
        fans.clear();
        if (rpm_index != nullptr)
            rpm_index->clear();
        if (duty_index != nullptr)
            duty_index->clear();
        std::vector<bool> control_used(sensors.size());
        auto add = [&](size_t rpm, int duty)
        {
            FanInfo fan;
            const FlatSensor& main = sensors[rpm];
            fan.identifier = main.reading->identifier;
            fan.name = main.reading->name;
            fan.hardware_name = *main.hardware_name;
            fan.hardware_type = main.hardware_type;
            fan.gpu = IsGpuHardware(main.hardware_type);
            if (main.reading->type == SensorKind::Fan)
            {
                if (main.reading->has_value)
                    fan.rpm.Set((std::max)(0.f, main.reading->value));
                if (main.reading->has_max)
                    fan.max_rpm = main.reading->max;
            }
            if (duty >= 0)
            {
                fan.control_identifier = sensors[static_cast<size_t>(duty)].reading->identifier;
                if (sensors[static_cast<size_t>(duty)].reading->has_value)
                    fan.duty.Set(ClampPercent(sensors[static_cast<size_t>(duty)].reading->value));
            }
            if (fan.rpm && fan.rpm.value < 1.f)
            {
                if (fan.gpu && (gpu_temperature <= 0.f || gpu_temperature < GPU_FAN_IDLE_TEMPERATURE))
                    fan.idle_stop = true;
                else if (!fan.gpu)
                    fan.stopped = true;
            }
            fans.push_back(std::move(fan));
            if (rpm_index != nullptr)
                rpm_index->push_back(rpm);
            if (duty_index != nullptr)
                duty_index->push_back(duty >= 0 ? static_cast<size_t>(duty) : SIZE_MAX);
        };
        for (size_t i = 0; i < sensors.size(); i++)
        {
            if (sensors[i].reading->type != SensorKind::Fan)
                continue;
            const int control = FindControl(sensors, i);
            if (control >= 0)
                control_used[static_cast<size_t>(control)] = true;
            add(i, control);
        }
        //A fan with a duty sensor only (some GPUs, controllers)
        for (size_t i = 0; i < sensors.size(); i++)
        {
            if (sensors[i].reading->type == SensorKind::Control && !control_used[i])
                add(i, static_cast<int>(i));
        }
    }
}

void CRingEngine::OnMonitorTick(const TickInput& input)
{
    Impl& impl = *m_impl;
#ifdef WITHOUT_TEMPERATURE
    (void)input;
    (void)impl;
#else
    //The settings as of this tick (copied only when they changed)
    {
        std::lock_guard<std::mutex> lock(impl.lock);
        if (impl.tick_version != impl.version)
        {
            impl.tick_settings = impl.settings;
            impl.tick_version = impl.version;
        }
    }
    SYSTEMTIME now{};
    if (input.fixed_time != nullptr)
        now = *input.fixed_time;
    else
        GetLocalTime(&now);
    const bool new_day = (impl.peak_day != now.wDay);       //impl.peak_day is updated with the values below

    //Flat views of the watch readings and of the snapshot
    std::vector<FlatSensor> watched;
    if (input.watched != nullptr)
    {
        watched.reserve(input.watched->size());
        for (const auto& s : *input.watched)
            watched.push_back({ &s.reading, s.hardware_type, &s.hardware_name, &s.hardware_identifier });
    }

    //Catalog and every fan: from the full snapshot (settings page or a FAN / SENSOR flyout open)
    std::vector<CatalogSensor> catalog;
    std::vector<FanInfo> fans;
    bool have_catalog = false, have_fans = false;
    const SensorSnapshot* snapshot = (input.snapshot != nullptr && input.snapshot->sequence != 0) ? input.snapshot : nullptr;
    if (snapshot != nullptr)
    {
        std::vector<FlatSensor> flat;
        for (const auto& hardware : snapshot->hardware)
        {
            for (const auto& reading : hardware.sensors)
            {
                flat.push_back({ &reading, hardware.type, &hardware.name, &hardware.identifier });
                CatalogSensor sensor;
                sensor.identifier = reading.identifier;
                sensor.name = reading.name;
                sensor.type = reading.type;
                sensor.hardware_type = hardware.type;
                sensor.hardware_name = hardware.name;
                sensor.hardware_identifier = hardware.identifier;
                if (reading.has_value)
                    sensor.value.Set(reading.value);
                if (reading.has_min)
                    sensor.min.Set(reading.min);
                if (reading.has_max)
                    sensor.max.Set(reading.max);
                catalog.push_back(std::move(sensor));
            }
        }
        BuildFans(flat, input.gpu_temperature, fans, nullptr, nullptr);
        have_catalog = have_fans = true;
    }

    //Fans from the watch (a FAN group that reads every fan): the strings only when the watched sensors changed
    bool watch_has_all_fans = false;
    for (const auto& group : impl.tick_settings.groups)
    {
        if (group.enabled && group.kind == RingKind::FAN && group.sources.empty())
            watch_has_all_fans = true;
    }

    std::lock_guard<std::mutex> lock(impl.lock);
    if (have_catalog)
    {
        impl.catalog.swap(catalog);
        impl.catalog_state = impl.catalog.empty() ? RingSensorState::NotFound : RingSensorState::Found;
        impl.fans.swap(fans);
        impl.fan_state = impl.fans.empty() ? RingSensorState::NotFound : RingSensorState::Found;
        impl.fans_generation = ~0ULL;
    }
    else if (watch_has_all_fans && input.watched != nullptr)
    {
        if (impl.fans_generation != input.watch_generation)
        {
            BuildFans(watched, input.gpu_temperature, impl.fans, &impl.fan_rpm_index, &impl.fan_duty_index);
            impl.fans_generation = input.watch_generation;
        }
        else
        {
            for (size_t i = 0; i < impl.fans.size() && i < impl.fan_rpm_index.size(); i++)
            {
                FanInfo& fan = impl.fans[i];
                const auto* rpm = watched[impl.fan_rpm_index[i]].reading;
                if (rpm->type == SensorKind::Fan)
                {
                    if (rpm->has_value) fan.rpm.Set((std::max)(0.f, rpm->value)); else fan.rpm.Reset();
                    if (rpm->has_max) fan.max_rpm = rpm->max;
                }
                const size_t d = impl.fan_duty_index[i];
                if (d != SIZE_MAX && watched[d].reading->has_value) fan.duty.Set(ClampPercent(watched[d].reading->value)); else fan.duty.Reset();
                fan.idle_stop = fan.stopped = false;
                if (fan.rpm && fan.rpm.value < 1.f)
                {
                    if (fan.gpu && (input.gpu_temperature <= 0.f || input.gpu_temperature < GPU_FAN_IDLE_TEMPERATURE))
                        fan.idle_stop = true;
                    else if (!fan.gpu)
                        fan.stopped = true;
                }
            }
        }
        impl.fan_state = impl.fans.empty() ? RingSensorState::NotFound : RingSensorState::Found;
    }
    if (!input.lhm_running)
    {
        impl.catalog_state = RingSensorState::MonitoringOff;
        impl.fan_state = RingSensorState::MonitoringOff;
    }

    //The groups changed while this tick ran (Changed() re-aligned impl.values to the new list): the values of this tick
    //belong to the old list, so writing them by index would put one group's reading (and today's peak, max_seen) into
    //another group. The next tick reads the new list.
    if (impl.tick_version != impl.version)
        return;
    impl.peak_day = now.wDay;

    //Live values of the groups
    const auto& groups = impl.tick_settings.groups;
    if (impl.values.size() != groups.size())
        impl.values.resize(groups.size());
    auto find = [&watched](const std::wstring& id) -> const FlatSensor*
    {
        for (const auto& s : watched)
        {
            if (s.reading->identifier == id)
                return &s;
        }
        return nullptr;
    };
    for (size_t g = 0; g < groups.size(); g++)
    {
        const RingGroupConfig& group = groups[g];
        RingGroupValue& v = impl.values[g];
        if (new_day)
            v.peak = DetailPeak{};
        v.max_seen = (std::max)(v.max_seen, group.max_seen);
        const bool custom = (group.kind == RingKind::FAN || group.kind == RingKind::SENSOR);
        if (!group.enabled || (!custom && group.sources.empty() && (group.source2.empty() || group.source2 == SOURCE_NONE)))
        {
            v.valid = v.valid2 = false;
            v.sensor_count = 0;
            continue;
        }
        v.valid = false;
        v.idle_stop = false;
        v.percent = -1.f;
        if (group.kind == RingKind::FAN)
        {
            //The fastest selected fan (every fan when none is selected); a fan with a duty sensor only shows its duty
            const FlatSensor* best = nullptr;
            const FlatSensor* duty_only = nullptr;
            int count = 0;
            for (size_t i = 0; i < watched.size(); i++)
            {
                const auto& s = watched[i];
                const bool selected = group.sources.empty() ? true : Contains(group.sources, s.reading->identifier);
                if (!selected)
                    continue;
                if (s.reading->type == SensorKind::Fan)
                {
                    count++;
                    if (s.reading->has_value && (best == nullptr || s.reading->value > best->reading->value))
                        best = &s;
                }
                else if (s.reading->type == SensorKind::Control && !group.sources.empty() && duty_only == nullptr)
                {
                    duty_only = &s;
                }
            }
            if (best == nullptr && duty_only != nullptr)
                count++;
            v.sensor_count = count;
            v.type = SensorKind::Fan;
            v.valid2 = false;
            if (best != nullptr)
            {
                const float rpm = (std::max)(0.f, best->reading->value);
                v.valid = true;
                v.value = rpm;
                v.name = best->reading->name;
                v.hardware_name = *best->hardware_name;
                v.max_seen = (std::max)(v.max_seen, rpm);
                if (best->reading->has_max)
                    v.max_seen = (std::max)(v.max_seen, best->reading->max);
                FormatValue(SensorKind::Fan, rpm, group.decimals, v.number, v.unit);
                const int control = FindControl(watched, static_cast<size_t>(best - watched.data()));
                if (control >= 0 && watched[static_cast<size_t>(control)].reading->has_value)
                {
                    v.valid2 = true;
                    v.value2 = ClampPercent(watched[static_cast<size_t>(control)].reading->value);
                    v.type2 = SensorKind::Control;
                    v.text2 = FormatValueText(SensorKind::Control, v.value2, -1);
                }
                v.idle_stop = rpm < 1.f && IsGpuHardware(best->hardware_type)
                    && (input.gpu_temperature <= 0.f || input.gpu_temperature < GPU_FAN_IDLE_TEMPERATURE);
                switch (group.fan_mode)
                {
                case RingFanMode::DUTY: v.percent = v.valid2 ? v.value2 : RangePercent(group, SensorKind::Fan, rpm, v.max_seen); break;
                case RingFanMode::NONE: v.percent = -1.f; break;
                default: v.percent = RangePercent(group, SensorKind::Fan, rpm, v.max_seen); break;
                }
            }
            else if (duty_only != nullptr && duty_only->reading->has_value)
            {
                v.valid = true;
                v.type = SensorKind::Control;
                v.value = ClampPercent(duty_only->reading->value);
                v.name = duty_only->reading->name;
                v.hardware_name = *duty_only->hardware_name;
                FormatValue(SensorKind::Control, v.value, group.decimals, v.number, v.unit);
                v.percent = (group.fan_mode == RingFanMode::NONE ? -1.f : v.value);
            }
            if (!v.valid)
            {
                v.number = L"--";
                v.unit = L"RPM";
            }
        }
        else
        {
            //SENSOR, or a built-in group with a sensor source (primary and / or second line)
            const FlatSensor* primary = group.sources.empty() ? nullptr : find(group.sources.front());
            v.sensor_count = (primary != nullptr ? 1 : 0);
            if (primary != nullptr)
            {
                v.type = primary->reading->type;
                v.name = primary->reading->name;
                v.hardware_name = *primary->hardware_name;
                v.has_min = primary->reading->has_min;
                v.has_max = primary->reading->has_max;
                v.min = primary->reading->min;
                v.max = primary->reading->max;
                if (primary->reading->has_value)
                {
                    v.valid = true;
                    v.value = primary->reading->value;
                    v.max_seen = (std::max)(v.max_seen, v.value);
                    FormatValue(v.type, v.value, group.decimals, v.number, v.unit);
                    v.percent = RangePercent(group, v.type, v.value, v.max_seen);
                }
            }
            if (!v.valid)
            {
                v.number = L"--";
                if (primary == nullptr)
                    v.unit.clear();
            }
            v.valid2 = false;
            if (group.kind != RingKind::SENSOR && !group.source2.empty() && group.source2 != SOURCE_NONE)
            {
                const FlatSensor* second = find(group.source2);
                v.type2 = (second != nullptr ? second->reading->type : SensorKind::Other);
                if (second != nullptr && second->reading->has_value)
                {
                    v.valid2 = true;
                    v.value2 = second->reading->value;
                    v.text2 = (v.type2 == SensorKind::Temperature)
                        ? FormatValueText(SensorKind::Other, ToDisplayTemperature(v.value2), group.decimals < 0 ? 0 : group.decimals) + L"°"
                        : FormatValueText(v.type2, v.value2, group.decimals);
                }
                else
                {
                    v.text2 = L"--";
                }
            }
        }
        if (custom)
        {
            Push(v.history, v.valid ? v.value : DetailHistory::GAP, input.monitor_interval_ms);
            if (v.valid)
                UpdatePeak(v.peak, v.value, now);
        }
    }
#endif
}
