// DetailDump.cpp: see DetailDump.h.
#include "stdafx.h"
#include "DetailDump.h"
#include "DetailData.h"
#include "DetailFormat.h"
#include "UsageHistory.h"
#include "HistoryTrafficFile.h"
#include "ReadingsLog.h"
#include "TrafficMonitor.h"
#include "OpenHardwareMonitor/OpenHardwareMonitorApi.h"
#include <ShlObj.h>

namespace
{
    class Dump
    {
    public:
        void Heading(const char* text)
        {
            m_text += L"\r\n[" + std::wstring(CA2W(text)) + L"]\r\n";
        }
        void Field(const char* name, const std::wstring& value)
        {
            m_text += std::wstring(CA2W(name)) + L" = " + value + L"\r\n";
        }
        void Raw(const std::wstring& text) { m_text += text; }
        const std::wstring& Get() const { return m_text; }

    private:
        std::wstring m_text;
    };

    std::wstring Text(float value) { return DetailFormat::Fmt(L"%.3f", value); }
    std::wstring Text(int value) { return std::to_wstring(value); }
    std::wstring Text(unsigned long long value) { return std::to_wstring(value); }
    std::wstring Text(bool value) { return value ? L"true" : L"false"; }
    std::wstring Text(const std::wstring& value) { return L"\"" + value + L"\""; }
    std::wstring Text(const DetailCache& cache)
    {
        return DetailFormat::Fmt(L"size %llu, instances %d, total %llu, uniform %d, ways %d, line %d", cache.size, cache.instances, cache.total,
            cache.uniform ? 1 : 0, cache.associativity, cache.line_size);
    }

    template <class T>
    std::wstring Value(const DetailValue<T>& value)
    {
        return value.valid ? Text(value.value) : std::wstring(L"<invalid>");
    }

    std::wstring Sensors(const std::vector<DetailSensorValue>& sensors)
    {
        std::wstring text = std::to_wstring(sensors.size()) + L" [";
        for (size_t i = 0; i < sensors.size(); i++)
        {
            const auto& sensor = sensors[i];
            text += (i == 0 ? L"" : L"; ") + sensor.name + L"=" + Text(sensor.value);
            if (sensor.percent.valid)
                text += L" (" + Text(sensor.percent.value) + L"%)";
            if (sensor.key)
                text += L" key";
        }
        return text + L"]";
    }

    std::wstring Strings(const std::vector<std::wstring>& list)
    {
        std::wstring text = std::to_wstring(list.size()) + L" [";
        for (size_t i = 0; i < list.size(); i++)
            text += (i == 0 ? L"" : L", ") + list[i];
        return text + L"]";
    }

    std::wstring Processes(const std::vector<DetailProcess>& processes)
    {
        std::wstring text = std::to_wstring(processes.size());
        for (const auto& p : processes)
        {
            text += DetailFormat::Fmt(L"\r\n    %s (%s) pid %lu x%d cpu %.1f%% private %llu ws %llu commit %llu threads %d handles %lu",
                p.name.c_str(), p.exe_name.c_str(), p.pid, p.instance_count, p.cpu_percent, p.private_bytes, p.working_set, p.commit_bytes,
                p.thread_count, p.handle_count);
        }
        return text;
    }

#define FIELD(object, field) dump.Field(#object "." #field, Value(object.field))

    void DumpAdapter(Dump& dump, const DetailAdapter& adapter)
    {
        dump.Field("friendly_name", Text(adapter.friendly_name));
        dump.Field("description", Text(adapter.description));
        dump.Field("guid", Text(adapter.guid));
        dump.Field("kind", DetailFormat::AdapterKind(adapter.kind));
        FIELD(adapter, if_index);
        FIELD(adapter, media_type);
        FIELD(adapter, mac);
        FIELD(adapter, ipv4);
        FIELD(adapter, ipv4_prefix);
        FIELD(adapter, subnet_mask);
        dump.Field("adapter.ipv4_addresses", Strings(adapter.ipv4_addresses));
        dump.Field("adapter.ipv6_addresses", Strings(adapter.ipv6_addresses));
        FIELD(adapter, ipv6_link_local);
        dump.Field("adapter.gateways", Strings(adapter.gateways));
        dump.Field("adapter.dns_servers", Strings(adapter.dns_servers));
        FIELD(adapter, dns_suffix);
        FIELD(adapter, dhcp_enabled);
        FIELD(adapter, dhcp_server);
        FIELD(adapter, mtu);
        FIELD(adapter, receive_link_bps);
        FIELD(adapter, transmit_link_bps);
        FIELD(adapter, bytes_received);
        FIELD(adapter, bytes_sent);
        dump.Field("adapter.wifi", adapter.wifi.valid ? L"valid" : L"<invalid>");
        if (adapter.wifi.valid)
        {
            const DetailWifi& wifi = adapter.wifi.value;
            FIELD(wifi, ssid);
            FIELD(wifi, bssid);
            FIELD(wifi, profile);
            FIELD(wifi, signal_percent);
            FIELD(wifi, rssi_dbm);
            FIELD(wifi, channel);
            FIELD(wifi, frequency_mhz);
            FIELD(wifi, band);
            FIELD(wifi, phy);
            FIELD(wifi, security);
            FIELD(wifi, rx_rate_bps);
            FIELD(wifi, tx_rate_bps);
        }
    }

    void DumpFields(Dump& dump)
    {
        CDetailData& data = CDetailData::Instance();
        const CpuDetail cpu = data.GetCpu();
        dump.Heading("cpu");
        FIELD(cpu, name); FIELD(cpu, full_name); FIELD(cpu, vendor); FIELD(cpu, architecture); FIELD(cpu, identifier); FIELD(cpu, socket);
        FIELD(cpu, packages); FIELD(cpu, cores); FIELD(cpu, threads); FIELD(cpu, base_clock_mhz);
        FIELD(cpu, l1_data_cache); FIELD(cpu, l1_instruction_cache); FIELD(cpu, l2_cache); FIELD(cpu, l3_cache);
        FIELD(cpu, usage); FIELD(cpu, temperature); FIELD(cpu, clock_ghz); FIELD(cpu, uptime_seconds);
        dump.Field("cpu.thread_loads", std::to_wstring(cpu.thread_loads.size()) + (cpu.thread_loads_from_lhm ? L" (LHM)" : L" (NtQuerySystemInformation)"));
        FIELD(cpu, process_count); FIELD(cpu, thread_count); FIELD(cpu, handle_count);
        dump.Field("cpu.top_processes", Processes(cpu.top_processes));
        FIELD(cpu, package_power); FIELD(cpu, cores_power); FIELD(cpu, soc_power); FIELD(cpu, core_voltage); FIELD(cpu, bus_clock_mhz);
        FIELD(cpu, max_clock_seen_mhz);
        dump.Field("cpu.core_clocks", Sensors(cpu.core_clocks));
        dump.Field("cpu.temperatures", Sensors(cpu.temperatures));
        dump.Field("cpu.voltages", Sensors(cpu.voltages));
        dump.Field("cpu.powers", Sensors(cpu.powers));
        dump.Field("cpu.usage_history", std::to_wstring(cpu.usage_history.values.size()) + L" samples");

        const GpuDetail gpu = data.GetGpu();
        dump.Heading("gpu");
        FIELD(gpu, name); FIELD(gpu, vendor); FIELD(gpu, driver_version); FIELD(gpu, driver_version_vendor); FIELD(gpu, driver_date);
        FIELD(gpu, vram_total); FIELD(gpu, shared_memory_total); FIELD(gpu, pcie_max_gen); FIELD(gpu, pcie_max_width);
        dump.Field("gpu.integrated", Text(gpu.integrated));
        FIELD(gpu, usage); FIELD(gpu, temperature); FIELD(gpu, pcie_current_gen); FIELD(gpu, pcie_current_width);
        FIELD(gpu, hot_spot); FIELD(gpu, memory_junction); FIELD(gpu, power); FIELD(gpu, power_limit); FIELD(gpu, vram_used);
        FIELD(gpu, vram_used_percent); FIELD(gpu, shared_memory_used); FIELD(gpu, core_clock_mhz); FIELD(gpu, memory_clock_mhz);
        FIELD(gpu, fan_rpm); FIELD(gpu, fan_percent); FIELD(gpu, load_3d); FIELD(gpu, load_copy); FIELD(gpu, load_video_decode);
        FIELD(gpu, load_video_encode); FIELD(gpu, load_memory_controller); FIELD(gpu, load_video_engine); FIELD(gpu, load_bus);
        FIELD(gpu, pcie_rx); FIELD(gpu, pcie_tx);
        dump.Field("gpu.fans", Sensors(gpu.fans));
        dump.Field("gpu.temperatures", Sensors(gpu.temperatures));
        dump.Field("gpu.clocks", Sensors(gpu.clocks));
        dump.Field("gpu.loads", Sensors(gpu.loads));
        dump.Field("gpu.powers", Sensors(gpu.powers));

        const RamDetail ram = data.GetRam();
        dump.Heading("ram");
        FIELD(ram, description); FIELD(ram, brand); FIELD(ram, memory_type); FIELD(ram, configured_speed_mts); FIELD(ram, module_count);
        FIELD(ram, module_size); FIELD(ram, installed); FIELD(ram, hardware_reserved); FIELD(ram, total); FIELD(ram, used); FIELD(ram, available);
        FIELD(ram, used_percent); FIELD(ram, committed); FIELD(ram, commit_limit); FIELD(ram, cached); FIELD(ram, in_use); FIELD(ram, modified);
        FIELD(ram, standby); FIELD(ram, free); FIELD(ram, compressed); FIELD(ram, paged_pool); FIELD(ram, non_paged_pool);
        FIELD(ram, page_file_total); FIELD(ram, page_file_used); FIELD(ram, page_file_peak); FIELD(ram, page_file_count);
        for (const auto& module : ram.modules)
        {
            dump.Field("ram.module", DetailFormat::Fmt(L"%s bank \"%s\" %s %s %llu bytes %d/%d MT/s type %d %.3f V", module.locator.c_str(), module.bank.c_str(),
                module.manufacturer.c_str(), module.part_number.c_str(), module.capacity, module.configured_speed_mts, module.speed_mts, module.smbios_type,
                module.configured_voltage));
        }
        dump.Field("ram.dimm_temperatures", Sensors(ram.dimm_temperatures));
        dump.Field("ram.top_processes", Processes(ram.top_processes));

        const BoardDetail board = data.GetBoard();
        dump.Heading("board");
        FIELD(board, name); FIELD(board, manufacturer); FIELD(board, product); FIELD(board, version); FIELD(board, system_manufacturer);
        FIELD(board, system_product); FIELD(board, bios_vendor); FIELD(board, bios_version); FIELD(board, bios_date); FIELD(board, temperature);
        FIELD(board, chip);
        dump.Field("board.temperatures", Sensors(board.temperatures));
        dump.Field("board.fans", Sensors(board.fans));
        dump.Field("board.voltages", Sensors(board.voltages));
        dump.Field("board.all_voltages", Sensors(board.all_voltages));

        const NetDetail net = data.GetNet();
        dump.Heading("net");
        FIELD(net, up_speed); FIELD(net, down_speed); FIELD(net, today_up); FIELD(net, today_down); FIELD(net, session_up); FIELD(net, session_down);
        FIELD(net, session_seconds);
        dump.Field("net.all_connections", Text(net.all_connections));
        if (net.adapter.valid)
        {
            dump.Heading("net.adapter");
            DumpAdapter(dump, net.adapter.value);
        }
        else
            dump.Field("net.adapter", L"<invalid>");
        for (size_t i = 0; i < net.other_adapters.size(); i++)
        {
            dump.Heading(("net.other_adapters[" + std::to_string(i) + "]").c_str());
            DumpAdapter(dump, net.other_adapters[i]);
        }

        dump.Heading("state");
        dump.Field("sensor_state", std::to_wstring(static_cast<int>(data.GetSensorState())) + L" (0 NotInBuild, 1 NotRunning, 2 Idle, 3 Waiting, 4 Ready)");
        dump.Field("driver_state", std::to_wstring(static_cast<int>(data.GetDriverState())) + L" (0 Unknown, 1 Available, 2 NotInstalled, 3 NotAccessible)");
        dump.Field("static_info_ready", Text(data.IsStaticInfoReady()));
    }

    void DumpUsage(Dump& dump, const UsageSummary& usage)
    {
        dump.Heading("usage");
        dump.Field("valid", Text(usage.valid));
        if (!usage.valid)
            return;
        auto totals = [](const UsageTotals& t) {
            return DetailFormat::Fmt(L"up %llu, down %llu, unsplit %llu, total %llu, days %d", t.up, t.down, t.unsplit, t.Total(), t.days_with_data);
        };
        dump.Field("date", usage.date.ToIso());
        dump.Field("first_day_of_week", std::to_wstring(usage.first_day_of_week) + L" (0 = Monday)");
        dump.Field("week_first", usage.week_first.ToIso());
        dump.Field("today", totals(usage.today));
        dump.Field("yesterday", totals(usage.yesterday));
        dump.Field("this_week", totals(usage.this_week));
        dump.Field("last_week", totals(usage.last_week));
        dump.Field("this_month", totals(usage.this_month));
        dump.Field("last_month", totals(usage.last_month));
        dump.Field("this_year", totals(usage.this_year));
        dump.Field("last_year", totals(usage.last_year));
        dump.Field("all_time", totals(usage.all_time));
        dump.Field("first_day", usage.first_day.IsValid() ? usage.first_day.ToIso() : L"<none>");
        dump.Field("busiest_day", usage.busiest_day.IsValid() ? usage.busiest_day.ToIso() + L" " + totals(usage.busiest_day_totals) : L"<none>");
        for (const auto& bucket : usage.last_30_days)
            dump.Field("day", bucket.first.ToIso() + L" " + totals(bucket.totals) + (bucket.current ? L" current" : L""));
        for (const auto& bucket : usage.last_12_weeks)
            dump.Field("week", bucket.first.ToIso() + L".." + bucket.last.ToIso() + L" " + totals(bucket.totals) + (bucket.current ? L" current" : L""));
        for (const auto& bucket : usage.last_12_months)
            dump.Field("month", bucket.first.ToIso() + L".." + bucket.last.ToIso() + L" " + totals(bucket.totals) + (bucket.current ? L" current" : L""));
    }
#undef FIELD
}

bool CDetailDump::ParseCommandLine(Options& options)
{
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr)
        return false;
    bool found = false;
    for (int i = 1; i < argc; i++)
    {
        const wchar_t* arg = argv[i];
        const bool has_value = (i + 1 < argc);
        if (_wcsicmp(arg, L"--dump-details") == 0)
        {
            found = true;
            if (has_value && argv[i + 1][0] != L'-')
                options.out_file = argv[++i];
        }
        else if (_wcsicmp(arg, L"--config") == 0 && has_value)
            options.config_path = argv[++i];
        else if (_wcsicmp(arg, L"--history") == 0 && has_value)
            options.history_path = argv[++i];
        else if (_wcsicmp(arg, L"--import") == 0 && has_value)
            options.import_path = argv[++i];
        else if (_wcsicmp(arg, L"--log") == 0 && has_value)
            options.log_folder = argv[++i];
        else if (_wcsicmp(arg, L"--ticks") == 0 && has_value)
            options.ticks = (std::max)(1, (std::min)(60, _wtoi(argv[++i])));
    }
    ::LocalFree(argv);
    if (found && options.out_file.empty())
        options.out_file = L"checkit-details.txt";
    return found;
}

int CDetailDump::Run(const Options& options)
{
    Dump dump;
    dump.Raw(L"CheckIT " + std::wstring(VERSION) + L" --dump-details, " + DetailFormat::NowText() + L"\r\n");
#ifdef WITHOUT_TEMPERATURE
    dump.Raw(L"Build: lite (no LibreHardwareMonitor)\r\n");
#else
    dump.Raw(L"Build: full\r\n");
#endif
    dump.Raw(L"Elevated: " + std::wstring(IsUserAnAdmin() ? L"yes" : L"no") + L"\r\n");

    //Usage history: a copy (--history) or the config folder's file, read only unless --import is given
    const std::wstring history_path = options.history_path.empty() ? theApp.m_history_traffic_path : options.history_path;
    CHistoryTrafficFile history(history_path);
    history.Load();
    dump.Raw(L"History: " + history_path + L" (" + std::to_wstring(history.GetHistoryTraffics().size()) + L" past days)\r\n");
    if (!options.import_path.empty())
    {
        dump.Heading("import");
        if (options.history_path.empty())
            dump.Field("result", L"refused: --import needs --history <a copy of the history file>");
        else
        {
            const auto result = CUsageHistory::Instance().ImportTrafficMonitorHistory(options.import_path, &history);
            if (result.ok)
                history.Save();
            dump.Field("file", options.import_path);
            dump.Field("ok", Text(result.ok));
            dump.Field("error", result.error);
            dump.Field("days_read", std::to_wstring(result.days_read));
            dump.Field("days_added", std::to_wstring(result.days_added));
            dump.Field("days_updated", std::to_wstring(result.days_updated));
            dump.Field("days_unchanged", std::to_wstring(result.days_unchanged));
            dump.Field("range", result.first.ToIso() + L".." + result.last.ToIso());
            dump.Field("history_days_after", std::to_wstring(history.GetHistoryTraffics().size()) + L" past days + today");
        }
    }
    CUsageHistory::Instance().SetSource([&history](std::vector<HistoryTraffic>* past_days, unsigned long long& today_up, unsigned long long& today_down) {
        if (past_days != nullptr)
            past_days->assign(history.GetHistoryTraffics().begin(), history.GetHistoryTraffics().end());
        today_up = static_cast<unsigned long long>(history.GetTodayUpTraffic());
        today_down = static_cast<unsigned long long>(history.GetTodayDownTraffic());
        return true;
    });
    dump.Field("candidates (FindTrafficMonitorHistoryFiles)", L"");
    for (const auto& file : CUsageHistory::FindTrafficMonitorHistoryFiles())
        dump.Raw(L"    " + file + L"\r\n");

    CDetailData& data = CDetailData::Instance();
    for (DetailDevice device : { DetailDevice::CPU, DetailDevice::GPU, DetailDevice::RAM, DetailDevice::BOARD, DetailDevice::NET })
        data.SetFlyoutOpen(device, true);
    data.StartStaticInfo();

#ifndef WITHOUT_TEMPERATURE
    std::shared_ptr<OpenHardwareMonitorApi::IOpenHardwareMonitor> lhm;
    try
    {
        lhm = OpenHardwareMonitorApi::CreateInstance();
    }
    catch (...)
    {
    }
    if (lhm != nullptr)
    {
        lhm->SetCpuEnable(true);
        lhm->SetGpuEnable(true);
        lhm->SetHddEnable(false);
        lhm->SetMainboardEnable(true);
        lhm->SetDetailSnapshotWanted(true);
    }
    else
        dump.Raw(L"LibreHardwareMonitor: not loaded (" + OpenHardwareMonitorApi::GetErrorMessage() + L")\r\n");
    OpenHardwareMonitorApi::SensorSnapshot snapshot;
#endif

    if (!options.log_folder.empty())
    {
        ReadingsLogSettings log_settings;
        log_settings.enabled = true;
        log_settings.interval_s = 1;
        log_settings.folder = options.log_folder;
        log_settings.columns = L"all";
        CReadingsLogger::Instance().SetSettings(log_settings);
    }

    for (int tick = 0; tick < options.ticks; tick++)
    {
        if (tick > 0)
            Sleep(1000);
        CDetailData::TickInput input;
        input.monitor_interval_ms = 1000;
        input.select_all_connections = true;
        input.today_up = static_cast<unsigned long long>(history.GetTodayUpTraffic());
        input.today_down = static_cast<unsigned long long>(history.GetTodayDownTraffic());
#ifndef WITHOUT_TEMPERATURE
        if (lhm != nullptr)
        {
            lhm->GetHardwareInfo();
            input.lhm_running = true;
            if (lhm->GetDetailSnapshot(snapshot))
                input.sensors = &snapshot;
            if (lhm->GpuUsage() >= 0.f)
                input.gpu_usage = static_cast<int>(lhm->GpuUsage());
            if (lhm->GpuTemperature() > 0.f)
                input.gpu_temperature = lhm->GpuTemperature();
        }
#endif
        data.OnMonitorTick(input);
        if (!options.log_folder.empty())
            CReadingsLogger::Instance().OnMonitorTick();
        if (tick == 0)
            data.WaitStaticInfo(20000);
    }
    if (!options.log_folder.empty())
    {
        CReadingsLogger::Instance().Shutdown();
        dump.Heading("readings log");
        dump.Field("file", CReadingsLogger::Instance().GetCurrentFile());
        ReadingsLogSettings off = CReadingsLogger::Instance().GetSettings();
        off.enabled = false;
        CReadingsLogger::Instance().SetSettings(off);
    }

    DumpFields(dump);
    DumpUsage(dump, CUsageHistory::Instance().GetSummary(true));
    dump.Raw(L"\r\n\r\n==================== Reports (DetailFormat.h) ====================\r\n\r\n");
    dump.Raw(BuildFullReport());
    dump.Raw(L"\r\n");

    for (DetailDevice device : { DetailDevice::CPU, DetailDevice::GPU, DetailDevice::RAM, DetailDevice::BOARD, DetailDevice::NET })
        data.SetFlyoutOpen(device, false);
    CUsageHistory::Instance().SetSource(nullptr);

    //UTF-8 with BOM
    const std::wstring& text = dump.Get();
    int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8("\xEF\xBB\xBF");
    if (size > 0)
    {
        std::string body(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &body[0], size, nullptr, nullptr);
        utf8 += body;
    }
    HANDLE file = CreateFileW(options.out_file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return 1;
    DWORD written = 0;
    const bool ok = WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr) && written == utf8.size();
    CloseHandle(file);
    return ok ? 0 : 1;
}
