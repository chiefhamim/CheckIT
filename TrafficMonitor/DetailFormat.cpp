// DetailFormat.cpp: see DetailFormat.h.
#include "stdafx.h"
#include "DetailFormat.h"
#include "UsageHistory.h"
#include "DetailFlyoutModel.h"     //TOP APPS (DetailFly::GetAppUsage)
#include "CheckitRings.h"
#include "TrafficMonitor.h"
#include "Common.h"
#include <cstdarg>

///////////////////////////////////////////////////////////////////////////////////////////////////
// Formatting

namespace DetailFormat
{
    std::wstring Fmt(const wchar_t* format, ...)
    {
        wchar_t buffer[512];
        va_list args;
        va_start(args, format);
        _vsnwprintf_s(buffer, _countof(buffer), _TRUNCATE, format, args);
        va_end(args);
        return buffer;
    }

    std::wstring Percent(float value, int decimals)
    {
        return Fmt(L"%.*f%%", decimals, value);
    }

    float ToDisplayTemperature(float celsius)
    {
        return CRingEngine::ToDisplayTemperature(celsius);
    }

    const wchar_t* TemperatureUnit()
    {
        return CRingEngine::TemperatureUnit();
    }

    std::wstring Temperature(float celsius, int decimals)
    {
        return Fmt(L"%.*f %s", decimals, ToDisplayTemperature(celsius), TemperatureUnit());
    }

    std::wstring Power(float watts)
    {
        return Fmt(watts < 10.f ? L"%.1f W" : L"%.0f W", watts);
    }

    std::wstring Voltage(float volts)
    {
        return Fmt(volts < 10.f ? L"%.3f V" : L"%.2f V", volts);
    }

    std::wstring GroupDigits(unsigned long long number)
    {
        std::wstring digits = std::to_wstring(number);
        for (int pos = static_cast<int>(digits.size()) - 3; pos > 0; pos -= 3)
            digits.insert(static_cast<size_t>(pos), 1, L',');
        return digits;
    }

    std::wstring ClockMhz(float mhz)
    {
        return GroupDigits(static_cast<unsigned long long>(std::lround((std::max)(0.f, mhz)))) + L" MHz";
    }

    std::wstring ClockGhz(float ghz)
    {
        return Fmt(L"%.2f GHz", ghz);
    }

    std::wstring Rpm(float rpm)
    {
        return GroupDigits(static_cast<unsigned long long>(std::lround((std::max)(0.f, rpm)))) + L" RPM";
    }

    int BytesUnit(unsigned long long bytes)
    {
        double value = static_cast<double>(bytes);
        int unit = 0;
        while (value >= 1000.0 && unit < 4)
        {
            value /= 1024.0;
            unit++;
        }
        return unit;
    }

    std::wstring Bytes(unsigned long long bytes, int force_unit, bool with_unit)
    {
        static const wchar_t* UNITS[]{ L"B", L"KB", L"MB", L"GB", L"TB" };
        double value = static_cast<double>(bytes);
        const int unit = force_unit >= 0 ? (std::min)(force_unit, 4) : BytesUnit(bytes);
        for (int i = 0; i < unit; i++)
            value /= 1024.0;
        std::wstring number = (unit == 0 ? Fmt(L"%.0f", value) : Fmt(value < 100.0 ? L"%.1f" : L"%.0f", value));
        return with_unit ? number + L" " + UNITS[unit] : number;
    }

    std::wstring BytesPair(unsigned long long used, unsigned long long total)
    {
        const int unit = BytesUnit(total);
        return Bytes(used, unit, false) + L" / " + Bytes(total, unit, true);
    }

    std::wstring Speed(unsigned long long bytes_per_second)
    {
        const bool bytes = theApp.m_taskbar_data.unit_byte;
        double value = static_cast<double>(bytes_per_second) * (bytes ? 1.0 : 8.0);
        const double base = (bytes ? 1024.0 : 1000.0);
        static const wchar_t* BYTE_UNITS[]{ L"B/s", L"KB/s", L"MB/s", L"GB/s" };
        static const wchar_t* BIT_UNITS[]{ L"b/s", L"Kb/s", L"Mb/s", L"Gb/s" };
        int unit = 0;
        while (value >= 999.95 && unit < 3)
        {
            value /= base;
            unit++;
        }
        // Three significant digits everywhere: "112 MB/s", "11.8 MB/s", "1.18 MB/s"
        const wchar_t* format = (unit == 0 || value >= 99.95) ? L"%.0f %s" : (value >= 9.995 ? L"%.1f %s" : L"%.2f %s");
        return Fmt(format, value, bytes ? BYTE_UNITS[unit] : BIT_UNITS[unit]);
    }

    static std::atomic<bool> s_include_network_identifiers{ false };
    bool IncludeNetworkIdentifiers() { return s_include_network_identifiers.load(); }
    void SetIncludeNetworkIdentifiers(bool include) { s_include_network_identifiers = include; }

    std::wstring LinkSpeed(unsigned long long bits_per_second)
    {
        const double bps = static_cast<double>(bits_per_second);
        if (bps >= 1e9)
            return Fmt(L"%g Gbps", std::round(bps / 1e8) / 10.0);
        if (bps >= 1e6)
            return Fmt(bps >= 1e8 ? L"%.0f Mbps" : L"%.1f Mbps", bps / 1e6);
        return Fmt(L"%.0f Kbps", bps / 1e3);
    }

    std::wstring Duration(unsigned long long seconds)
    {
        const unsigned long long days = seconds / 86400, hours = (seconds / 3600) % 24, minutes = (seconds / 60) % 60, secs = seconds % 60;
        if (days > 0)
            return Fmt(L"%llu d %llu h", days, hours);
        if (hours > 0)
            return Fmt(L"%llu h %llu min", hours, minutes);
        if (minutes > 0)
            return Fmt(L"%llu min %llu s", minutes, secs);
        return Fmt(L"%llu s", secs);
    }

    std::wstring Cache(const DetailCache& cache)
    {
        if (!cache.uniform)
            return Bytes(cache.total) + Fmt(L" total (%d instances)", cache.instances);
        if (cache.instances <= 1)
            return Bytes(cache.size);
        return Fmt(L"%d × ", cache.instances) + Bytes(cache.size) + L" (" + Bytes(cache.total) + L")";
    }

    std::wstring Pcie(int generation, int width)
    {
        return Fmt(L"PCIe %d.0 x%d", generation, width);
    }

    std::wstring AdapterKind(DetailAdapterKind kind)
    {
        switch (kind)
        {
        case DetailAdapterKind::Ethernet: return L"Ethernet";
        case DetailAdapterKind::WiFi: return L"Wi-Fi";
        case DetailAdapterKind::Virtual: return L"Virtual";
        default: return L"Other";
        }
    }

    std::wstring UsageTotalsText(const UsageTotals& totals)
    {
        std::wstring text = Bytes(totals.Total());
        if (totals.Total() == 0)
            return text;
        text += L" (▲ " + Bytes(totals.up) + L", ▼ " + Bytes(totals.down);
        if (totals.unsplit > 0)
            text += L", " + Bytes(totals.unsplit) + L" not split";
        return text + L")";
    }

    std::wstring NowText()
    {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        return Fmt(L"%04u-%02u-%02u ", now.wYear, now.wMonth, now.wDay) + ClockTime(now.wHour, now.wMinute, now.wSecond);
    }

    std::wstring ClockTime(int hour, int minute, int second)
    {
        SYSTEMTIME st{};
        st.wYear = 2000;
        st.wMonth = 1;
        st.wDay = 1;
        st.wHour = static_cast<WORD>((std::max)(0, (std::min)(hour, 23)));
        st.wMinute = static_cast<WORD>((std::max)(0, (std::min)(minute, 59)));
        st.wSecond = static_cast<WORD>((std::max)(0, (std::min)(second, 59)));
        const bool seconds = (second >= 0);
        const int format = theApp.m_general_data.time_format;
        const wchar_t* picture = nullptr;           //nullptr: the user's Windows format
        if (format == GeneralSettingData::TIME_FORMAT_12H)
            picture = seconds ? L"h:mm:ss tt" : L"h:mm tt";
        else if (format == GeneralSettingData::TIME_FORMAT_24H)
            picture = seconds ? L"HH:mm:ss" : L"HH:mm";
        wchar_t buffer[64]{};
        const DWORD flags = (picture == nullptr && !seconds) ? TIME_NOSECONDS : 0;
        if (::GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, flags, &st, picture, buffer, _countof(buffer)) > 0)
        {
            std::wstring text{ buffer };
            //A locale without AM/PM designators leaves a trailing space for "tt"
            while (!text.empty() && text.back() == L' ')
                text.pop_back();
            if (!text.empty())
                return text;
        }
        if (format == GeneralSettingData::TIME_FORMAT_12H)
        {
            const int h12 = (st.wHour % 12 == 0) ? 12 : st.wHour % 12;
            return seconds ? Fmt(L"%d:%02d:%02d %s", h12, st.wMinute, st.wSecond, st.wHour < 12 ? L"AM" : L"PM")
                : Fmt(L"%d:%02d %s", h12, st.wMinute, st.wHour < 12 ? L"AM" : L"PM");
        }
        return seconds ? Fmt(L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond) : Fmt(L"%02d:%02d", st.wHour, st.wMinute);
    }
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Report

namespace
{
    using namespace DetailFormat;

    class Report
    {
    public:
        void Title(const std::wstring& device)
        {
            m_text += L"CheckIT " + std::wstring(VERSION) + L" – " + device + L" report\r\n";
            m_text += L"Generated " + NowText() + L" (local time)\r\n";
        }
        void Heading(const std::wstring& text)
        {
            m_text += L"\r\n" + text + L"\r\n" + std::wstring(text.size(), L'-') + L"\r\n";
        }
        void Row(const std::wstring& label, const std::wstring& value)
        {
            std::wstring line = L"  " + label + L":";
            if (line.size() < 28)
                line.append(28 - line.size(), L' ');
            else
                line += L' ';
            m_text += line + value + L"\r\n";
        }
        template <class T, class F>
        void Row(const std::wstring& label, const DetailValue<T>& value, F format)
        {
            if (value.valid)
                Row(label, format(value.value));
        }
        void Text(const std::wstring& label, const DetailText& value)
        {
            if (value.valid && !value.value.empty())
                Row(label, value.value);
        }
        void Line(const std::wstring& text)
        {
            m_text += L"  " + text + L"\r\n";
        }
        void Sensors(const std::wstring& heading, const std::vector<DetailSensorValue>& sensors, std::wstring (*format)(float))
        {
            if (sensors.empty())
                return;
            Heading(heading);
            for (const auto& sensor : sensors)
            {
                std::wstring value = format(sensor.value);
                if (sensor.percent.valid)
                    value += L"  (" + Percent(sensor.percent.value) + L")";
                if (sensor.min.valid && sensor.max.valid)
                    value += L"   min " + format(sensor.min.value) + L", max " + format(sensor.max.value);
                if (sensor.key)
                    value += L"   [key]";
                Row(sensor.name, value);
            }
        }
        void Peak(const std::wstring& label, const DetailPeak& peak, const std::wstring& value)
        {
            if (peak.valid)
                Row(label, value + L" at " + ClockTime(peak.hour, peak.minute));
        }
        void Processes(const std::wstring& heading, const std::vector<DetailProcess>& processes)
        {
            if (processes.empty())
                return;
            Heading(heading);
            Line(Fmt(L"%-32s %6s %8s %10s %8s %8s", L"Name", L"PID", L"CPU", L"Memory", L"Threads", L"Handles"));
            for (const auto& process : processes)
            {
                std::wstring name = process.name;
                if (process.instance_count > 1)
                    name += Fmt(L" (%d)", process.instance_count);
                if (name.size() > 32)
                    name = name.substr(0, 31) + L"…";
                Line(Fmt(L"%-32s %6lu %7.1f%% %10s %8d %8lu", name.c_str(), process.pid, process.cpu_percent, Bytes(process.private_bytes).c_str(),
                    process.thread_count, process.handle_count));
            }
        }
        const std::wstring& Get() const { return m_text; }

    private:
        std::wstring m_text;
    };

    std::wstring TemperatureValue(float value) { return Temperature(value, 1); }
    std::wstring VoltageValue(float value) { return Voltage(value); }
    std::wstring PowerValue(float value) { return Power(value); }
    std::wstring ClockValue(float value) { return ClockMhz(value); }
    std::wstring RpmValue(float value) { return Rpm(value); }
    std::wstring PercentValue(float value) { return Percent(value, 1); }

    std::wstring SensorStateText()
    {
        switch (CDetailData::Instance().GetSensorState())
        {
        case DetailSensorState::NotInBuild: return L"not in this build (lite)";
        case DetailSensorState::NotRunning: return L"hardware monitoring is off";
        case DetailSensorState::Idle: return L"idle (no flyout open)";
        case DetailSensorState::Waiting: return L"waiting for the first reading";
        case DetailSensorState::Ready: break;
        }
        switch (CDetailData::Instance().GetDriverState())
        {
        case DetailDriverState::NotInstalled: return L"ready; PawnIO driver not installed (no CPU / board sensors)";
        case DetailDriverState::NotAccessible: return L"ready; PawnIO driver not accessible, CheckIT is not elevated (no CPU / board sensors)";
        default: return L"ready";
        }
    }

    void CpuReport(Report& r)
    {
        const CpuDetail cpu = CDetailData::Instance().GetCpu();
        r.Title(L"CPU");
        r.Heading(L"Processor");
        r.Text(L"Name", cpu.name);
        r.Text(L"Full name", cpu.full_name);
        r.Text(L"Vendor", cpu.vendor);
        r.Text(L"Architecture", cpu.architecture);
        r.Text(L"Identifier", cpu.identifier);
        r.Text(L"Socket", cpu.socket);
        r.Row(L"Packages", cpu.packages, [](int v) { return std::to_wstring(v); });
        r.Row(L"Cores", cpu.cores, [](int v) { return std::to_wstring(v); });
        r.Row(L"Threads", cpu.threads, [](int v) { return std::to_wstring(v); });
        r.Row(L"Base clock", cpu.base_clock_mhz, ClockMhz);
        r.Row(L"L1 data cache", cpu.l1_data_cache, Cache);
        r.Row(L"L1 instruction cache", cpu.l1_instruction_cache, Cache);
        r.Row(L"L2 cache", cpu.l2_cache, Cache);
        r.Row(L"L3 cache", cpu.l3_cache, Cache);
        r.Heading(L"Now");
        r.Row(L"Usage", cpu.usage, [](float v) { return Percent(v); });
        r.Row(L"Clock", cpu.clock_ghz, ClockGhz);
        r.Row(L"Highest core clock seen", cpu.max_clock_seen_mhz, ClockMhz);
        r.Row(L"Bus clock", cpu.bus_clock_mhz, [](float v) { return Fmt(L"%.1f MHz", v); });
        r.Row(L"Temperature", cpu.temperature, TemperatureValue);
        r.Row(L"Package power", cpu.package_power, Power);
        r.Row(L"Cores power", cpu.cores_power, Power);
        r.Row(L"SoC power", cpu.soc_power, Power);
        r.Row(L"Core voltage", cpu.core_voltage, Voltage);
        r.Row(L"Processes", cpu.process_count, [](int v) { return GroupDigits(static_cast<unsigned long long>(v)); });
        r.Row(L"Threads (all processes)", cpu.thread_count, [](int v) { return GroupDigits(static_cast<unsigned long long>(v)); });
        r.Row(L"Handles", cpu.handle_count, [](int v) { return GroupDigits(static_cast<unsigned long long>(v)); });
        r.Row(L"Up time", cpu.uptime_seconds, Duration);
        r.Peak(L"Peak usage today", cpu.peak_usage, Percent(cpu.peak_usage.value));
        r.Peak(L"Peak temperature today", cpu.peak_temperature, Temperature(cpu.peak_temperature.value));
        r.Row(L"Sensors", SensorStateText());
        if (!cpu.thread_loads.empty())
        {
            r.Heading(cpu.thread_loads_from_lhm ? L"Thread loads (LibreHardwareMonitor)" : L"Thread loads");
            std::wstring line;
            for (size_t i = 0; i < cpu.thread_loads.size(); i++)
            {
                line += Fmt(L"#%-3u %5.1f%%   ", static_cast<unsigned>(i + 1), cpu.thread_loads[i]);
                if (i % 8 == 7 || i + 1 == cpu.thread_loads.size())
                {
                    line.erase(line.find_last_not_of(L' ') + 1);
                    r.Line(line);
                    line.clear();
                }
            }
        }
        r.Sensors(L"Core clocks", cpu.core_clocks, ClockValue);
        r.Sensors(L"Temperatures", cpu.temperatures, TemperatureValue);
        r.Sensors(L"Voltages", cpu.voltages, VoltageValue);
        r.Sensors(L"Power", cpu.powers, PowerValue);
        r.Processes(L"Top processes by CPU", cpu.top_processes);
    }

    void GpuReport(Report& r)
    {
        const GpuDetail gpu = CDetailData::Instance().GetGpu();
        r.Title(L"GPU");
        r.Heading(L"Graphics card");
        r.Text(L"Name", gpu.name);
        r.Text(L"Vendor", gpu.vendor);
        if (gpu.driver_version.valid)
            r.Row(L"Driver", gpu.driver_version_vendor.valid ? gpu.driver_version_vendor.value + L" (" + gpu.driver_version.value + L")" : gpu.driver_version.value);
        r.Text(L"Driver date", gpu.driver_date);
        r.Row(L"Dedicated memory", gpu.vram_total, [](unsigned long long v) { return Bytes(v); });
        r.Row(L"Shared memory", gpu.shared_memory_total, [](unsigned long long v) { return Bytes(v); });
        if (gpu.pcie_max_gen.valid && gpu.pcie_max_width.valid)
            r.Row(L"PCIe link (max)", Pcie(gpu.pcie_max_gen.value, gpu.pcie_max_width.value));
        if (gpu.pcie_current_gen.valid && gpu.pcie_current_width.valid)
            r.Row(L"PCIe link (now)", Pcie(gpu.pcie_current_gen.value, gpu.pcie_current_width.value));
        r.Heading(L"Now");
        r.Row(L"Usage", gpu.usage, [](float v) { return Percent(v); });
        r.Row(L"Temperature", gpu.temperature, TemperatureValue);
        r.Row(L"Hot spot", gpu.hot_spot, TemperatureValue);
        r.Row(L"Memory junction", gpu.memory_junction, TemperatureValue);
        r.Row(L"Power", gpu.power, Power);
        r.Row(L"Power limit", gpu.power_limit, Power);
        if (gpu.vram_used.valid)
            r.Row(L"Dedicated memory used", gpu.vram_total.valid ? BytesPair(gpu.vram_used.value, gpu.vram_total.value) : Bytes(gpu.vram_used.value));
        r.Row(L"Shared memory used", gpu.shared_memory_used, [](unsigned long long v) { return Bytes(v); });
        r.Row(L"Core clock", gpu.core_clock_mhz, ClockMhz);
        r.Row(L"Memory clock", gpu.memory_clock_mhz, ClockMhz);
        r.Row(L"Fan", gpu.fan_rpm, Rpm);
        r.Row(L"Fan duty", gpu.fan_percent, [](float v) { return Percent(v); });
        r.Row(L"3D", gpu.load_3d, PercentValue);
        r.Row(L"Copy", gpu.load_copy, PercentValue);
        r.Row(L"Video decode", gpu.load_video_decode, PercentValue);
        r.Row(L"Video encode", gpu.load_video_encode, PercentValue);
        r.Row(L"Memory controller", gpu.load_memory_controller, PercentValue);
        r.Row(L"Video engine", gpu.load_video_engine, PercentValue);
        r.Row(L"Bus", gpu.load_bus, PercentValue);
        r.Row(L"PCIe receive", gpu.pcie_rx, Speed);
        r.Row(L"PCIe send", gpu.pcie_tx, Speed);
        r.Peak(L"Peak usage today", gpu.peak_usage, Percent(gpu.peak_usage.value));
        r.Peak(L"Peak temperature today", gpu.peak_temperature, Temperature(gpu.peak_temperature.value));
        r.Row(L"Sensors", SensorStateText());
        r.Sensors(L"Fans", gpu.fans, RpmValue);
        r.Sensors(L"Temperatures", gpu.temperatures, TemperatureValue);
        r.Sensors(L"Clocks", gpu.clocks, ClockValue);
        r.Sensors(L"Loads", gpu.loads, PercentValue);
        r.Sensors(L"Power", gpu.powers, PowerValue);
    }

    void RamReport(Report& r)
    {
        const RamDetail ram = CDetailData::Instance().GetRam();
        auto bytes = [](unsigned long long v) { return Bytes(v); };
        r.Title(L"Memory");
        r.Heading(L"Memory");
        r.Text(L"Description", ram.description);
        r.Text(L"Brand", ram.brand);
        r.Text(L"Type", ram.memory_type);
        r.Row(L"Speed", ram.configured_speed_mts, [](int v) { return std::to_wstring(v) + L" MT/s"; });
        r.Row(L"Modules", ram.module_count, [](int v) { return std::to_wstring(v); });
        r.Row(L"Installed", ram.installed, bytes);
        r.Row(L"Usable", ram.total, bytes);
        r.Row(L"Hardware reserved", ram.hardware_reserved, bytes);
        r.Heading(L"Now");
        r.Row(L"Usage", ram.used_percent, [](float v) { return Percent(v); });
        r.Row(L"Used", ram.used, bytes);
        r.Row(L"Available", ram.available, bytes);
        r.Row(L"In use", ram.in_use, bytes);
        r.Row(L"Modified", ram.modified, bytes);
        r.Row(L"Standby", ram.standby, bytes);
        r.Row(L"Free", ram.free, bytes);
        r.Row(L"Compressed", ram.compressed, bytes);
        r.Row(L"Cached", ram.cached, bytes);
        if (ram.committed.valid && ram.commit_limit.valid)
            r.Row(L"Committed", BytesPair(ram.committed.value, ram.commit_limit.value));
        r.Row(L"Paged pool", ram.paged_pool, bytes);
        r.Row(L"Non-paged pool", ram.non_paged_pool, bytes);
        if (ram.page_file_count.valid)
        {
            if (ram.page_file_count.value == 0)
                r.Row(L"Page file", L"none");
            else
                r.Row(L"Page file", BytesPair(ram.page_file_used.value, ram.page_file_total.value) + L" (peak " + Bytes(ram.page_file_peak.value)
                    + Fmt(L", %d file%s)", ram.page_file_count.value, ram.page_file_count.value == 1 ? L"" : L"s"));
        }
        r.Peak(L"Peak usage today", ram.peak_usage, Percent(ram.peak_usage.value));
        r.Peak(L"Peak DIMM temperature today", ram.peak_temperature, Temperature(ram.peak_temperature.value));
        if (!ram.modules.empty())
        {
            r.Heading(L"Modules");
            for (const auto& module : ram.modules)
            {
                std::wstring text = Bytes(module.capacity);
                if (module.configured_speed_mts > 0)
                    text += Fmt(L", %d MT/s", module.configured_speed_mts);
                if (module.speed_mts > 0 && module.speed_mts != module.configured_speed_mts)
                    text += Fmt(L" (rated %d)", module.speed_mts);
                if (module.configured_voltage > 0.f)
                    text += L", " + Voltage(module.configured_voltage);
                if (!module.manufacturer.empty())
                    text += L", " + module.manufacturer;
                if (!module.part_number.empty())
                    text += L", " + module.part_number;
                std::wstring slot = module.locator.empty() ? L"Module" : module.locator;
                if (!module.bank.empty())
                    slot += L" (" + module.bank + L")";
                r.Row(slot, text);
            }
        }
        r.Sensors(L"Module temperatures", ram.dimm_temperatures, TemperatureValue);
        r.Processes(L"Top processes by memory", ram.top_processes);
    }

    void BoardReport(Report& r)
    {
        const BoardDetail board = CDetailData::Instance().GetBoard();
        r.Title(L"Mainboard");
        r.Heading(L"Mainboard");
        r.Text(L"Name", board.name);
        r.Text(L"Manufacturer", board.manufacturer);
        r.Text(L"Product", board.product);
        r.Text(L"Version", board.version);
        r.Text(L"System manufacturer", board.system_manufacturer);
        r.Text(L"System product", board.system_product);
        r.Text(L"BIOS vendor", board.bios_vendor);
        r.Text(L"BIOS version", board.bios_version);
        r.Text(L"BIOS date", board.bios_date);
        r.Text(L"Sensor chip", board.chip);
        r.Row(L"Temperature", board.temperature, TemperatureValue);
        r.Peak(L"Peak temperature today", board.peak_temperature, Temperature(board.peak_temperature.value));
        r.Row(L"Sensors", SensorStateText());
        r.Sensors(L"Temperatures", board.temperatures, TemperatureValue);
        r.Sensors(L"Fans", board.fans, RpmValue);
        r.Sensors(L"Key voltages", board.voltages, VoltageValue);
        r.Sensors(L"All voltages", board.all_voltages, VoltageValue);
    }

    void AdapterReport(Report& r, const DetailAdapter& adapter, const std::wstring& heading)
    {
        r.Heading(heading + L": " + adapter.friendly_name);
        if (!adapter.description.empty())
            r.Row(L"Description", adapter.description);
        r.Row(L"Kind", AdapterKind(adapter.kind));
        r.Text(L"Media", adapter.media_type);
        // Identifiers are left out unless the user asked for them (IncludeNetworkIdentifiers)
        const bool ids = IncludeNetworkIdentifiers();
        const std::wstring hidden = L"(hidden; Copy > Include network identifiers)";
        if (adapter.mac.valid && !adapter.mac.value.empty())
            r.Row(L"MAC address", ids ? adapter.mac.value : hidden);
        r.Text(L"IPv4 address", adapter.ipv4);
        r.Text(L"Subnet mask", adapter.subnet_mask);
        for (size_t i = 0; i < adapter.ipv4_addresses.size(); i++)
            r.Row(i == 0 ? L"IPv4 addresses" : L"", adapter.ipv4_addresses[i]);
        for (size_t i = 0; i < adapter.ipv6_addresses.size(); i++)
            r.Row(i == 0 ? L"IPv6 addresses" : L"", ids ? adapter.ipv6_addresses[i] : hidden);
        r.Text(L"IPv6 link-local", adapter.ipv6_link_local);
        for (size_t i = 0; i < adapter.gateways.size(); i++)
            r.Row(i == 0 ? L"Default gateway" : L"", adapter.gateways[i]);
        for (size_t i = 0; i < adapter.dns_servers.size(); i++)
            r.Row(i == 0 ? L"DNS servers" : L"", adapter.dns_servers[i]);
        r.Text(L"DNS suffix", adapter.dns_suffix);
        r.Row(L"DHCP", adapter.dhcp_enabled, [](bool v) { return std::wstring(v ? L"enabled" : L"disabled"); });
        r.Text(L"DHCP server", adapter.dhcp_server);
        r.Row(L"MTU", adapter.mtu, [](int v) { return std::to_wstring(v) + L" bytes"; });
        if (adapter.receive_link_bps.valid && adapter.transmit_link_bps.valid && adapter.receive_link_bps.value != adapter.transmit_link_bps.value)
            r.Row(L"Link speed", L"▼ " + LinkSpeed(adapter.receive_link_bps.value) + L", ▲ " + LinkSpeed(adapter.transmit_link_bps.value));
        else
            r.Row(L"Link speed", adapter.receive_link_bps, LinkSpeed);
        r.Row(L"Received since up", adapter.bytes_received, [](unsigned long long v) { return Bytes(v); });
        r.Row(L"Sent since up", adapter.bytes_sent, [](unsigned long long v) { return Bytes(v); });
        r.Row(L"Interface index", adapter.if_index, [](int v) { return std::to_wstring(v); });
        if (!adapter.guid.empty())
            r.Row(L"Interface GUID", adapter.guid);
        if (adapter.wifi.valid)
        {
            const DetailWifi& wifi = adapter.wifi.value;
            if (wifi.ssid.valid && !wifi.ssid.value.empty())
                r.Row(L"Wi-Fi network (SSID)", ids ? wifi.ssid.value : hidden);
            if (wifi.profile.valid && !wifi.profile.value.empty())
                r.Row(L"Wi-Fi profile", ids ? wifi.profile.value : hidden);
            if (wifi.bssid.valid && !wifi.bssid.value.empty())
                r.Row(L"Access point (BSSID)", ids ? wifi.bssid.value : hidden);
            r.Row(L"Signal", wifi.signal_percent, [](int v) { return std::to_wstring(v) + L"%"; });
            r.Row(L"RSSI", wifi.rssi_dbm, [](int v) { return std::to_wstring(v) + L" dBm"; });
            r.Text(L"Band", wifi.band);
            r.Row(L"Channel", wifi.channel, [](int v) { return std::to_wstring(v); });
            r.Row(L"Frequency", wifi.frequency_mhz, [](int v) { return GroupDigits(static_cast<unsigned long long>(v)) + L" MHz"; });
            r.Text(L"Standard", wifi.phy);
            r.Text(L"Security", wifi.security);
            r.Row(L"Receive rate", wifi.rx_rate_bps, LinkSpeed);
            r.Row(L"Transmit rate", wifi.tx_rate_bps, LinkSpeed);
        }
    }

    // The largest applications of one period (Today / ThisWeek / ThisMonth) by the per-app tracker
    void AppsReport(Report& r, CNetAppTracker::Period period, const wchar_t* name)
    {
        const DetailFly::AppUsageSnapshot s = DetailFly::GetAppUsage(period, 10);
        std::wstring heading = std::wstring(L"Top apps, ") + name;
        if (s.since.IsValid() && s.period_start.IsValid() && CUsageHistory::DayNumber(s.since) > CUsageHistory::DayNumber(s.period_start))
            heading += L" (since " + s.since.ToIso() + L")";
        r.Heading(heading);
        if (s.status != CNetAppTracker::Status::Running)
            r.Row(L"Per-app tracking", CNetAppTracker::StatusName(s.status));
        if (s.top.empty())
        {
            r.Line(L"No per-app data");
            return;
        }
        for (const auto& app : s.top)
        {
            UsageTotals totals;
            totals.up = app.up;
            totals.down = app.down;
            r.Row(DetailFly::AppDisplayName(app), UsageTotalsText(totals) + (app.exe_path.empty() ? L"" : L"  " + app.exe_path));
        }
        UsageTotals all;
        all.up = s.total.up;
        all.down = s.total.down;
        r.Row(L"All apps", UsageTotalsText(all) + L" (payload bytes, without packet overhead)");
    }

    void NetReport(Report& r, int app_range)
    {
        const NetDetail net = CDetailData::Instance().GetNet();
        auto bytes = [](unsigned long long v) { return Bytes(v); };
        r.Title(L"Network");
        r.Heading(L"Now");
        r.Row(L"Upload", net.up_speed, Speed);
        r.Row(L"Download", net.down_speed, Speed);
        r.Peak(L"Peak upload today", net.peak_up, Speed(static_cast<unsigned long long>(net.peak_up.value)));
        r.Peak(L"Peak download today", net.peak_down, Speed(static_cast<unsigned long long>(net.peak_down.value)));
        r.Row(L"Today sent", net.today_up, bytes);
        r.Row(L"Today received", net.today_down, bytes);
        r.Row(L"This session sent", net.session_up, bytes);
        r.Row(L"This session received", net.session_down, bytes);
        r.Row(L"Session length", net.session_seconds, Duration);
        r.Row(L"Monitoring", net.all_connections ? L"all connections" : L"one connection");

        const UsageSummary usage = CUsageHistory::Instance().GetSummary();
        if (usage.valid)
        {
            r.Heading(L"Usage");
            r.Row(L"Today", UsageTotalsText(usage.today));
            r.Row(L"Yesterday", UsageTotalsText(usage.yesterday));
            r.Row(L"This week", UsageTotalsText(usage.this_week) + L" (since " + usage.week_first.ToIso() + L")");
            r.Row(L"Last week", UsageTotalsText(usage.last_week));
            r.Row(L"This month", UsageTotalsText(usage.this_month));
            r.Row(L"Last month", UsageTotalsText(usage.last_month));
            r.Row(L"This year", UsageTotalsText(usage.this_year));
            r.Row(L"Last year", UsageTotalsText(usage.last_year));
            r.Row(L"All time", UsageTotalsText(usage.all_time) + Fmt(L", %d days", usage.all_time.days_with_data));
            if (usage.first_day.IsValid())
                r.Row(L"Recorded since", usage.first_day.ToIso());
            if (usage.busiest_day.IsValid())
                r.Row(L"Busiest day", usage.busiest_day.ToIso() + L": " + UsageTotalsText(usage.busiest_day_totals));
            r.Heading(L"Last 30 days");
            for (const auto& day : usage.last_30_days)
                r.Row(day.first.ToIso(), UsageTotalsText(day.totals));
            r.Heading(L"Last 12 weeks");
            for (const auto& week : usage.last_12_weeks)
                r.Row(week.first.ToIso(), UsageTotalsText(week.totals));
            r.Heading(L"Last 12 months");
            for (const auto& month : usage.last_12_months)
                r.Row(Fmt(L"%04d-%02d", month.first.year, month.first.month), UsageTotalsText(month.totals));
        }
        //Per application: the period the Usage tab shows, else (a full report) all three
        static const wchar_t* const PERIOD_NAMES[3]{ L"today", L"this week", L"this month" };
        for (int range = 0; range < 3; range++)
        {
            if (app_range < 0 || range == app_range)
                AppsReport(r, DetailFly::AppPeriodForRange(range), PERIOD_NAMES[range]);
        }
        if (net.adapter.valid)
            AdapterReport(r, net.adapter.value, net.all_connections ? L"Default connection" : L"Monitored connection");
        for (const auto& adapter : net.other_adapters)
            AdapterReport(r, adapter, L"Other connection");
    }

    void FanReport(Report& r)
    {
        r.Title(L"Fans");
        r.Heading(L"Fans");
        const auto fans = CRingEngine::Instance().GetFans();
        if (fans.empty())
            r.Line(std::wstring(CRingEngine::GetStateText(CRingEngine::Instance().GetFanState(), true).GetString()));
        for (const auto& fan : fans)
        {
            std::wstring value = fan.rpm.valid ? Rpm(fan.rpm.value) : std::wstring(L"–");
            if (fan.duty.valid)
                value += L"  (" + Percent(fan.duty.value) + L")";
            if (fan.max_rpm > 0.f)
                value += L"   max " + Rpm(fan.max_rpm);
            if (fan.idle_stop)
                value += L"   idle stop";
            r.Row(fan.name + L" – " + fan.hardware_name, value);
        }
    }

    void SensorReport(Report& r)
    {
        r.Title(L"Sensors");
        const auto catalog = CRingEngine::Instance().GetCatalog();
        std::wstring hardware;
        if (catalog.empty())
        {
            r.Heading(L"Sensors");
            r.Line(std::wstring(CRingEngine::GetStateText(CRingEngine::Instance().GetCatalogState(), false).GetString()));
        }
        for (const auto& sensor : catalog)
        {
            if (sensor.hardware_name != hardware)
            {
                hardware = sensor.hardware_name;
                r.Heading(hardware);
            }
            std::wstring value = sensor.value.valid ? CRingEngine::FormatValueText(sensor.type, sensor.value.value, -1) : std::wstring(L"–");
            r.Row(sensor.name, value + L"   (" + CRingEngine::SensorKindName(sensor.type) + L")");
        }
    }
}

std::wstring BuildDetailReport(DetailDevice device, int net_app_range)
{
    Report report;
    switch (device)
    {
    case DetailDevice::CPU: CpuReport(report); break;
    case DetailDevice::GPU: GpuReport(report); break;
    case DetailDevice::RAM: RamReport(report); break;
    case DetailDevice::BOARD: BoardReport(report); break;
    case DetailDevice::NET: NetReport(report, net_app_range); break;
    case DetailDevice::FAN: FanReport(report); break;
    case DetailDevice::SENSOR: SensorReport(report); break;
    }
    return report.Get();
}

std::wstring BuildFullReport()
{
    std::wstring text;
    for (DetailDevice device : { DetailDevice::CPU, DetailDevice::GPU, DetailDevice::RAM, DetailDevice::BOARD, DetailDevice::NET, DetailDevice::FAN })
    {
        if (!text.empty())
            text += L"\r\n\r\n";
        text += BuildDetailReport(device);
    }
    return text;
}

bool CopyDetailReport(DetailDevice device, int net_app_range)
{
    return CCommon::CopyStringToClipboard(BuildDetailReport(device, net_app_range));
}
