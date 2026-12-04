// HoverCard.cpp: see HoverCard.h
//
// Geometry (DIP): 300 wide, 16 padding. Header 44 (a 44 ring with the value inside, the device name and a secondary
// line), 12 gap, a 52 high sparkline on a card, 12 gap, a 2-column grid of readings (36 per row: caption over value),
// optional sensor rows (22 each, under a hairline), the "Click for details" line. Surface: DWM transient acrylic with
// the flyout colour at ~91 % over it (the details flyout's look), rounded corners and the system border.
#include "stdafx.h"
#include "HoverCard.h"
#include "DetailFormat.h"
#include "DetailFlyoutModel.h"
#include "ReadingsLog.h"
#include "DeviceBattery.h"
#include "TaskBarModernLayout.h"
#include "FluentControls.h"
#include "TrafficMonitor.h"
#include "Common.h"
#include "D2D1Support.h"
#include "WIC.h"
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <wrl/client.h>
#include <deque>
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>

#pragma comment(lib, "Dwmapi.lib")

using Microsoft::WRL::ComPtr;

namespace
{
    // ---- content ---------------------------------------------------------------------------------------------

    enum class StatIcon { None, Cpu, Gpu, Ram, Storage, Board, Today, Peak, Log, Fan };

    struct Stat
    {
        std::wstring label;
        std::wstring value;
        COLORREF color{};       // 0: the primary text colour (net speeds: the taskbar ring's download / upload colour)
        int arrow{};            // a direction mark before the caption: 0 none, 1 download, 2 upload
        StatIcon icon{ StatIcon::None };
        COLORREF icon_color{};  // 0: uses color or subtitle
        std::wstring sub;       // rows only: a second, muted line under the label (drives: read / write speed)
    };

    struct Content
    {
        bool is_summary{};              // tray / classic summary card uses tile cards, brand emblem and mini-icons
        std::wstring title;             // "AMD Ryzen 7 5800X"
        std::wstring subtitle;          // "8 cores · 16 threads"
        float ring{ -1.f };             // 0..100, <0: no ring
        std::wstring ring_text;         // "42%", "61°"
        bool ring_warn{};               // hot: the ring in the warning colour
        std::vector<float> spark;       // 0..1, oldest first; gap samples < 0
        std::vector<float> spark2;      // a second series (NET upload), same scale
        std::wstring spark_caption;     // "Usage · 60 s"
        std::wstring spark_value;       // "max 63%"
        std::vector<Stat> stats;        // the grid, up to 6
        std::vector<Stat> rows;         // sensor rows (fans), up to 7
        std::wstring hint;
        bool hint_chevron{ true };
        COLORREF accent{};              // the ring and the main sparkline: the device colour (0: the Windows accent)
        COLORREF spark2_color{};        // the second series (NET upload); 0: the secondary text colour
        COLORREF identity{};            // the soft glow behind the header (0: none)
    };

    struct State
    {
        HWND hwnd{};
        CheckitHoverCard::Kind kind{};
        DetailDevice device{};
        int group{ -1 };
        CRect anchor;
        bool click_hint{};
        Content content;
        UINT dpi{ 96 };
        bool light{};
        bool backdrop{};
        ULONGLONG anim_start{};
        bool animating{};
        std::deque<float> board_temps;      // the mainboard temperature, 60 s (DetailData keeps no history of it)
        std::deque<float> disk_usage;       // the disk activity (%), 60 s
        ComPtr<ID2D1HwndRenderTarget> rt;
    } g;

    constexpr const wchar_t* CLASS_NAME = L"CheckIT.HoverCard";
    constexpr UINT_PTR ANIM_TIMER = 1;
    constexpr double ANIM_MS = 160.0;
    constexpr float W_DIP = 300.f, PAD = 16.f, HEADER_H = 44.f, GAP = 12.f, SPARK_H = 60.f, STAT_H = 36.f, ROW_H = 22.f, SUB_H = 15.f, HINT_H = 18.f;
    constexpr float SUM_TILE_H = 48.f, SUM_TILE_GAP = 12.f, SUM_ROW_PAD = 12.f;
    // SaaS look (Figma "SaaS concept v1.3"): every ring's card shows its readings as bordered tiles and its sensor rows
    // in a bordered card, like the summary card does (before: a plain caption-over-value grid)
    constexpr bool SAAS_TILES = true;
    constexpr float SAAS_RADIUS = 8.f;
    constexpr BYTE TINT_DARK = 232, TINT_LIGHT = 236;
    // The device glow behind the header (see DetailFlyout.cpp): radius as a share of the card width, centre alpha
    constexpr float GLOW_RADIUS_SHARE = 0.62f, GLOW_ALPHA_DARK = 0.19f, GLOW_ALPHA_LIGHT = 0.13f;

    std::wstring T(const wchar_t* key, const wchar_t* fallback)
    {
        CString text = CCommon::LoadText(key);
        if (text.IsEmpty() || text == key)
            return fallback;
        return std::wstring(text.GetString());
    }

    // A fan at 0 RPM reads "Stopped", as in the details flyout (it said "0 RPM" here)
    std::wstring FanRpm(float rpm)
    {
        return rpm < 1.f ? std::wstring(CCommon::LoadText(IDS_RING_STOPPED).GetString()) : DetailFormat::Rpm(rpm);
    }

    bool SystemUsesLight()
    {
        DWORD value = 0, size = sizeof(value);
        if (::RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS)
            return value != 0;
        return false;
    }

    bool HighContrast()
    {
        HIGHCONTRASTW hc{ sizeof(hc) };
        return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
    }

    std::vector<float> Scale(const std::vector<float>& values, float lo, float hi)
    {
        std::vector<float> out;
        out.reserve(values.size());
        const float range = (std::max)(hi - lo, 0.0001f);
        for (float v : values)
            out.push_back(DetailHistory::IsGap(v) ? -1.f : (std::min)(1.f, (std::max)(0.f, (v - lo) / range)));
        return out;
    }

    std::wstring PeakText(const DetailPeak& peak, const std::wstring& value)
    {
        if (!peak.valid)
            return L"";
        if (peak.hour >= 0)
            return value + L" at " + DetailFormat::ClockTime(peak.hour, peak.minute);
        return value;
    }

    void AddStat(std::vector<Stat>& stats, const wchar_t* key, const wchar_t* fallback, const std::wstring& value)
    {
        if (!value.empty() && stats.size() < 6)
            stats.push_back({ T(key, fallback), value });
    }

    // A peak tile: the time goes on the caption line ("Peak download · 2:32 PM"), the value alone below it. In one
    // line ("112 MB/s at 2:32 PM") it was cut off in the half-width tiles.
    void AddPeakStat(std::vector<Stat>& stats, const wchar_t* key, const wchar_t* fallback, const DetailPeak& peak, const std::wstring& value)
    {
        if (!peak.valid || value.empty() || stats.size() >= 6)
            return;
        std::wstring caption = T(key, fallback);
        if (peak.hour >= 0)
            caption += L" · " + DetailFormat::ClockTime(peak.hour, peak.minute);
        stats.push_back({ caption, value });
    }

    // A speed reading in the taskbar speed ring's colour, with its direction mark
    void AddSpeedStat(std::vector<Stat>& stats, bool up, const std::wstring& value)
    {
        if (value.empty() || stats.size() >= 6)
            return;
        Stat stat{ up ? T(L"TXT_HC_UPLOAD", L"Upload") : T(L"TXT_HC_DOWNLOAD", L"Download"), value };
        stat.color = DetailFly::NetColor(up, g.light);
        stat.arrow = up ? 2 : 1;
        stats.push_back(stat);
    }

    std::wstring ComputerDisplayName()
    {
        if (theApp.IsRenderTest())          //sample images: never the real machine name, and the same on every PC
            return L"DESKTOP-CHECKIT";
        wchar_t name[MAX_COMPUTERNAME_LENGTH + 1]{};
        DWORD len = MAX_COMPUTERNAME_LENGTH + 1;
        if (::GetComputerNameW(name, &len) && len > 0)
            return std::wstring(name, len);
        return T(L"TXT_HC_SUMMARY", L"This PC");
    }

    // Connected drives (at most `limit`): name and temperature, and under it the live read / write speed and the free space
    void AddDriveRows(std::vector<Stat>& rows, const std::vector<DetailDrive>& drives, int limit)
    {
        using namespace DetailFormat;
        int shown = 0;
        for (const auto& d : drives)
        {
            if (shown++ >= limit)
                break;
            unsigned long long free_bytes = 0;
            for (const auto& v : d.volumes)
                free_bytes += v.free;
            std::wstring space;
            if (!d.volumes.empty())
                space = Bytes(free_bytes) + L" " + T(L"TXT_HC_FREE", L"free");
            else if (d.size > 0)
                space = Bytes(d.size);
            Stat row{ d.model, d.temperature ? Temperature(d.temperature.value) : space };
            std::wstring sub;
            if (d.read_rate || d.write_rate)
                sub = T(L"TXT_HC_DRIVE_READ", L"Read") + L" " + Speed(static_cast<unsigned long long>(d.read_rate.valid ? d.read_rate.value : 0.f))
                    + L"  ·  " + T(L"TXT_HC_DRIVE_WRITE", L"Write") + L" " + Speed(static_cast<unsigned long long>(d.write_rate.valid ? d.write_rate.value : 0.f));
            if (d.temperature && !space.empty())
                sub += (sub.empty() ? L"" : L"  ·  ") + space;
            row.sub = sub;
            rows.push_back(row);
        }
    }

    // Free space on the Windows system drive (fast kernel query; used when BoardDetail::drives has not been populated yet)
    unsigned long long SystemDriveFreeBytes(std::wstring* out_letter = nullptr)
    {
        wchar_t sys_dir[MAX_PATH]{};
        wchar_t root[4]{ L'C', L':', L'\\', L'\0' };
        if (::GetSystemDirectoryW(sys_dir, MAX_PATH) >= 2 && sys_dir[1] == L':')
            root[0] = sys_dir[0];
        if (out_letter != nullptr)
            *out_letter = std::wstring(1, root[0]) + L":";
        ULARGE_INTEGER avail{}, total{};
        if (::GetDiskFreeSpaceExW(root, &avail, &total, nullptr) && total.QuadPart > 0)
            return avail.QuadPart;
        return 0;
    }

    Content Build()
    {
        using namespace DetailFormat;
        Content c;
        CDetailData& data = CDetailData::Instance();
        if (g.kind == CheckitHoverCard::Kind::Summary)
        {
            c.is_summary = true;
            const CpuDetail cpu = data.GetCpu();
            const BoardDetail board = data.GetBoard();
            const NetDetail net = data.GetNet();

            c.title = ComputerDisplayName();
            if (cpu.uptime_seconds)
                c.subtitle = T(L"TXT_HC_UPTIME", L"Up") + L" " + Duration(cpu.uptime_seconds.value) + L" · CheckIT " + VERSION;
            else
                c.subtitle = std::wstring(L"CheckIT ") + VERSION;

            if (theApp.m_cpu_usage >= 0)
            {
                c.ring = static_cast<float>(theApp.m_cpu_usage);
                c.ring_text = Percent(c.ring);
                c.ring_warn = (theApp.m_cpu_temperature >= 85.f);
            }
            c.accent = DetailFly::DeviceColor(DetailDevice::CPU, g.light, -1);
            c.identity = c.accent;

            c.spark = Scale(cpu.usage_history.values, 0.f, 100.f);
            c.spark_caption = T(L"TXT_HC_CPU", L"Processor") + L" · 60 s";
            float mx = -1.f;
            for (float v : c.spark)
                mx = (std::max)(mx, v);
            if (mx >= 0.f)
                c.spark_value = Fmt(L"max %.0f%%", mx * 100.f);

            // Row 1: Processor (temp + clock, since % is in the ring) | Graphics (% + temp)
            {
                std::wstring cpu_val;
                if (theApp.m_cpu_temperature > 0)
                    cpu_val = Temperature(theApp.m_cpu_temperature);
                if (theApp.m_cpu_freq > 0)
                    cpu_val += (cpu_val.empty() ? L"" : L" · ") + ClockGhz(theApp.m_cpu_freq);
                if (!cpu_val.empty() && c.stats.size() < 6)
                {
                    Stat st{ T(L"TXT_HC_CPU", L"Processor"), cpu_val };
                    st.icon = StatIcon::Cpu;
                    st.icon_color = DetailFly::DeviceColor(DetailDevice::CPU, g.light, -1);
                    c.stats.push_back(st);
                }
            }
            {
                std::wstring gpu_val;
                if (theApp.m_gpu_usage >= 0)
                    gpu_val = Percent(static_cast<float>(theApp.m_gpu_usage));
                if (theApp.m_gpu_temperature > 0)
                    gpu_val += (gpu_val.empty() ? L"" : L" · ") + Temperature(theApp.m_gpu_temperature);
                if (!gpu_val.empty() && c.stats.size() < 6)
                {
                    Stat st{ T(L"TXT_HC_GPU", L"Graphics"), gpu_val };
                    st.icon = StatIcon::Gpu;
                    st.icon_color = DetailFly::DeviceColor(DetailDevice::GPU, g.light, -1);
                    c.stats.push_back(st);
                }
            }

            // Row 2: Memory (GB used/total, % in caption) | Storage (free space, temp in caption)
            if (theApp.m_total_memory > 0)
            {
                const unsigned long long used = static_cast<unsigned long long>(theApp.m_used_memory) * 1024ull;
                const unsigned long long total = static_cast<unsigned long long>(theApp.m_total_memory) * 1024ull;
                std::wstring label = T(L"TXT_HC_RAM", L"Memory");
                if (theApp.m_memory_usage >= 0)
                    label += L" · " + Percent(static_cast<float>(theApp.m_memory_usage));
                if (c.stats.size() < 6)
                {
                    Stat st{ label, BytesPair(used, total) };
                    st.icon = StatIcon::Ram;
                    st.icon_color = DetailFly::DeviceColor(DetailDevice::RAM, g.light, -1);
                    c.stats.push_back(st);
                }
            }
            else if (theApp.m_memory_usage >= 0)
            {
                if (c.stats.size() < 6)
                {
                    Stat st{ T(L"TXT_HC_RAM", L"Memory"), Percent(static_cast<float>(theApp.m_memory_usage)) };
                    st.icon = StatIcon::Ram;
                    st.icon_color = DetailFly::DeviceColor(DetailDevice::RAM, g.light, -1);
                    c.stats.push_back(st);
                }
            }
            {
                unsigned long long free_bytes = 0;
                float drive_temp = theApp.m_hdd_temperature;
                for (const auto& d : board.drives)
                {
                    if (!d.volumes.empty())
                    {
                        for (const auto& v : d.volumes)
                            free_bytes += v.free;
                        if (d.temperature && drive_temp <= 0)
                            drive_temp = d.temperature.value;
                        break;
                    }
                }
                if (free_bytes == 0)
                    free_bytes = SystemDriveFreeBytes();
                if (free_bytes > 0)
                {
                    std::wstring label = T(L"TXT_HC_STORAGE", L"Storage");
                    if (drive_temp > 0)
                        label += L" · " + Temperature(drive_temp);
                    if (c.stats.size() < 6)
                    {
                        Stat st{ label, Bytes(free_bytes) + L" " + T(L"TXT_HC_FREE", L"free") };
                        st.icon = StatIcon::Storage;
                        st.icon_color = DetailFly::DeviceColor(DetailDevice::BOARD, g.light, -1);
                        c.stats.push_back(st);
                    }
                }
                else if (drive_temp > 0)
                {
                    if (c.stats.size() < 6)
                    {
                        Stat st{ T(L"TXT_HC_STORAGE", L"Storage"), Temperature(drive_temp) };
                        st.icon = StatIcon::Storage;
                        st.icon_color = DetailFly::DeviceColor(DetailDevice::BOARD, g.light, -1);
                        c.stats.push_back(st);
                    }
                }
                else if (theApp.m_main_board_temperature > 0)
                {
                    if (c.stats.size() < 6)
                    {
                        Stat st{ T(L"TXT_HC_BOARD_TEMP", L"Motherboard"), Temperature(theApp.m_main_board_temperature) };
                        st.icon = StatIcon::Board;
                        st.icon_color = DetailFly::DeviceColor(DetailDevice::BOARD, g.light, -1);
                        c.stats.push_back(st);
                    }
                }
            }

            // Row 3: Coloured Download / Upload live speeds
            AddSpeedStat(c.stats, false, Speed(theApp.m_in_speed));
            AddSpeedStat(c.stats, true, Speed(theApp.m_out_speed));

            // Summary rows below the tiles: information not shown on the taskbar
            {
                const unsigned long long down = theApp.m_today_down_traffic;
                const unsigned long long up = theApp.m_today_up_traffic;
                Stat today_row{ T(L"TXT_HC_TODAY", L"Used today"), Bytes(down + up) };
                today_row.icon = StatIcon::Today;
                today_row.icon_color = DetailFly::NetColor(false, g.light);
                today_row.sub = L"▼ " + Bytes(down) + L"  ·  ▲ " + Bytes(up);
                if (net.session_up && net.session_down && (net.session_up.value + net.session_down.value) > 0)
                    today_row.sub += L"  ·  " + T(L"TXT_HC_SESSION", L"Since start") + L" " + Bytes(net.session_up.value + net.session_down.value);
                c.rows.push_back(today_row);
            }
            // Bluetooth devices that report a battery (mouse, keyboard, headset): one row each, low ones in red
            {
                const auto devices = CDeviceBattery::Instance().GetDevices();
                const int limit = theApp.m_general_data.device_battery_tip.tip_value;
                size_t shown = 0;
                for (const auto& device : devices)
                {
                    if (shown == 3 && devices.size() > 4)
                    {
                        c.rows.push_back({ Fmt(L"+%d", static_cast<int>(devices.size() - 3)), T(L"TXT_HC_DEVICES", L"Devices") });
                        break;
                    }
                    Stat row{ device.name, Fmt(device.step > 0 ? L"~%d%%" : L"%d%%", device.percent) };     //~: reported in steps
                    if (device.percent <= limit)
                        row.color = CTaskBarModernLayout::TemperatureColor(95.f, g.light);
                    c.rows.push_back(row);
                    shown++;
                }
            }
            // Fans: the CPU fan (or the fastest one) as the value, the next three (GPU fan included) under it
            {
                struct FanReading { std::wstring name; float rpm; };
                std::vector<FanReading> fans;
                for (const auto& f : board.fans)
                    fans.push_back({ f.name, f.value });
                const GpuDetail gpu = data.GetGpu();
                if (gpu.fan_rpm)
                    fans.push_back({ T(L"TXT_HC_GPU_FAN", L"GPU fan"), gpu.fan_rpm.value });
                if (!fans.empty())
                {
                    auto main_it = std::find_if(fans.begin(), fans.end(), [](const FanReading& f)
                        { return f.name.find(L"CPU") != std::wstring::npos && f.rpm > 0; });
                    if (main_it == fans.end())
                        main_it = std::max_element(fans.begin(), fans.end(), [](const FanReading& a, const FanReading& b)
                            { return a.rpm < b.rpm; });
                    Stat fan_row{ T(L"TXT_HC_FANS", L"Fans") + L" · " + main_it->name, FanRpm(main_it->rpm) };
                    fan_row.icon = StatIcon::Fan;
                    fan_row.icon_color = DetailFly::DeviceColor(DetailDevice::BOARD, g.light, -1);
                    int listed = 0;
                    for (auto it = fans.begin(); it != fans.end() && listed < 3; ++it)
                    {
                        if (it == main_it)
                            continue;
                        //Each fan with its own unit: a stopped one reads "Stopped", not "Stopped RPM"
                        fan_row.sub += (fan_row.sub.empty() ? L"" : L"  ·  ") + it->name + L" " + FanRpm(it->rpm);
                        ++listed;
                    }
                    c.rows.push_back(fan_row);
                }
            }
            if (cpu.peak_usage.valid)
            {
                Stat peak_row{ T(L"TXT_HC_PEAK_CPU", L"CPU peak today"), PeakText(cpu.peak_usage, Percent(cpu.peak_usage.value)) };
                peak_row.icon = StatIcon::Peak;
                peak_row.icon_color = g.light ? RGB(0xB8, 0x6B, 0x00) : RGB(0xFC, 0xD1, 0x4D);
                c.rows.push_back(peak_row);
            }
            if (CReadingsLogger::Instance().IsEnabled())
            {
                const ReadingsLogSettings log = CReadingsLogger::Instance().GetSettings();
                Stat log_row{ T(L"TXT_HC_LOGGING", L"CSV logging"),
                    Fmt(L"%s · %d s", T(L"TXT_HC_LOGGING_ON", L"Active").c_str(), log.interval_s) };
                log_row.icon = StatIcon::Log;
                log_row.icon_color = g.light ? RGB(0x7C, 0x3A, 0xED) : RGB(0xC0, 0x84, 0xFC);
                c.rows.push_back(log_row);
            }

            // Plugin items: "Name: value" lines
            const std::wstring plugin = theApp.GetPlauginTooltipInfo();
            size_t start = 0;
            while (start < plugin.size() && c.rows.size() < 7)
            {
                size_t end = plugin.find(L'\n', start);
                if (end == std::wstring::npos)
                    end = plugin.size();
                std::wstring line = plugin.substr(start, end - start);
                line.erase(std::remove(line.begin(), line.end(), L'\r'), line.end());
                while (!line.empty() && line.front() == L' ')
                    line.erase(0, 1);
                const size_t colon = line.find(L": ");
                if (colon != std::wstring::npos)
                    c.rows.push_back({ line.substr(0, colon), line.substr(colon + 2) });
                start = end + 1;
            }

            c.hint = T(L"TXT_HC_TRAY_HINT", L"Right-click for menu · Double-click to open");
            c.hint_chevron = false;
            return c;
        }

        bool percent_spark = true;
        switch (g.device)
        {
        case DetailDevice::CPU:
        {
            const CpuDetail cpu = data.GetCpu();
            c.title = cpu.name ? cpu.name.value : T(L"TXT_HC_CPU", L"Processor");
            if (cpu.cores && cpu.threads)
                c.subtitle = Fmt(L"%d cores · %d threads", cpu.cores.value, cpu.threads.value);
            if (theApp.m_cpu_usage >= 0)
            {
                c.ring = static_cast<float>(theApp.m_cpu_usage);
                c.ring_text = Percent(c.ring);
            }
            c.spark = Scale(cpu.usage_history.values, 0.f, 100.f);
            c.spark_caption = T(L"TXT_HC_USAGE", L"Usage") + L" · 60 s";
            if (theApp.m_cpu_temperature > 0)
                AddStat(c.stats, L"TXT_HC_TEMP", L"Temperature", Temperature(theApp.m_cpu_temperature));
            if (theApp.m_cpu_freq > 0)
                AddStat(c.stats, L"TXT_HC_CLOCK", L"Clock", ClockGhz(theApp.m_cpu_freq));
            if (cpu.package_power)
                AddStat(c.stats, L"TXT_HC_POWER", L"Power", Power(cpu.package_power.value));
            AddPeakStat(c.stats, L"TXT_HC_PEAK", L"Peak today", cpu.peak_usage, Percent(cpu.peak_usage.value));
            break;
        }
        case DetailDevice::GPU:
        {
            const GpuDetail gpu = data.GetGpu();
            c.title = gpu.name ? gpu.name.value : T(L"TXT_HC_GPU", L"Graphics");
            if (gpu.vram_total)
                c.subtitle = Bytes(gpu.vram_total.value) + L" " + T(L"TXT_HC_VRAM", L"Video memory");
            if (theApp.m_gpu_usage >= 0)
            {
                c.ring = static_cast<float>(theApp.m_gpu_usage);
                c.ring_text = Percent(c.ring);
            }
            c.spark = Scale(gpu.usage_history.values, 0.f, 100.f);
            c.spark_caption = T(L"TXT_HC_USAGE", L"Usage") + L" · 60 s";
            if (theApp.m_gpu_temperature > 0)
                AddStat(c.stats, L"TXT_HC_TEMP", L"Temperature", Temperature(theApp.m_gpu_temperature));
            if (gpu.vram_used && gpu.vram_total)
                AddStat(c.stats, L"TXT_HC_VRAM", L"Video memory", BytesPair(gpu.vram_used.value, gpu.vram_total.value));
            if (gpu.core_clock_mhz)
                AddStat(c.stats, L"TXT_HC_CLOCK", L"Clock", ClockMhz(gpu.core_clock_mhz.value));
            if (gpu.power)
                AddStat(c.stats, L"TXT_HC_POWER", L"Power", Power(gpu.power.value));
            if (gpu.fan_rpm)
                AddStat(c.stats, L"TXT_HC_FAN", L"Fan", FanRpm(gpu.fan_rpm.value));
            AddPeakStat(c.stats, L"TXT_HC_PEAK", L"Peak today", gpu.peak_usage, Percent(gpu.peak_usage.value));
            break;
        }
        case DetailDevice::RAM:
        {
            const RamDetail ram = data.GetRam();
            c.title = ram.description ? ram.description.value : T(L"TXT_HC_RAM", L"Memory");
            const unsigned long long used = static_cast<unsigned long long>(theApp.m_used_memory) * 1024ull;
            const unsigned long long total = static_cast<unsigned long long>(theApp.m_total_memory) * 1024ull;
            if (total > 0)
                c.subtitle = BytesPair(used, total);
            if (theApp.m_memory_usage >= 0)
            {
                c.ring = static_cast<float>(theApp.m_memory_usage);
                c.ring_text = Percent(c.ring);
            }
            c.spark = Scale(ram.usage_history.values, 0.f, 100.f);
            c.spark_caption = T(L"TXT_HC_USED", L"In use") + L" · 60 s";
            if (total > 0)
            {
                AddStat(c.stats, L"TXT_HC_USED", L"In use", Bytes(used));
                AddStat(c.stats, L"TXT_HC_AVAILABLE", L"Available", Bytes(total > used ? total - used : 0));
            }
            if (ram.configured_speed_mts)
                AddStat(c.stats, L"TXT_HC_SPEED", L"Speed", Fmt(L"%d MT/s", ram.configured_speed_mts.value));
            if (theApp.m_memory_temperature > 0)
                AddStat(c.stats, L"TXT_HC_TEMP", L"Temperature", Temperature(theApp.m_memory_temperature));
            AddPeakStat(c.stats, L"TXT_HC_PEAK", L"Peak today", ram.peak_usage, Percent(ram.peak_usage.value));
            break;
        }
        case DetailDevice::BOARD:
        case DetailDevice::FAN:
        case DetailDevice::SENSOR:
        {
            percent_spark = false;
            const BoardDetail board = data.GetBoard();
            c.title = board.name ? board.name.value : T(L"TXT_HC_BOARD", L"Motherboard");
            if (board.chip)
                c.subtitle = board.chip.value;
            const float t = theApp.m_main_board_temperature;
            if (t > 0)
            {
                c.ring = (std::min)(100.f, t);
                c.ring_text = Fmt(L"%.0f°", DetailFormat::ToDisplayTemperature(t));
                c.ring_warn = t >= 80.f;
            }
            std::vector<float> temps(g.board_temps.begin(), g.board_temps.end());
            c.spark = Scale(temps, 20.f, 100.f);
            c.spark_caption = T(L"TXT_HC_TEMP", L"Temperature") + L" · 60 s";
            for (const auto& s : board.temperatures)
            {
                if (c.stats.size() >= 4)
                    break;
                c.stats.push_back({ s.name, Temperature(s.value) });
            }
            if (c.stats.empty() && t > 0)
                AddStat(c.stats, L"TXT_HC_TEMP", L"Temperature", Temperature(t));
            // Every fan the board reports (custom loops: pump and radiator fans too)
            for (const auto& fan : board.fans)
            {
                if (c.rows.size() >= 6)
                    break;
                c.rows.push_back({ fan.name, FanRpm(fan.value) });
            }
            if (board.fans.size() > 6)
                c.rows.push_back({ Fmt(L"+%d", static_cast<int>(board.fans.size() - 6)), T(L"TXT_HC_MORE", L"more in details") });
            AddDriveRows(c.rows, board.drives, 4);
            break;
        }
        case DetailDevice::DISK:
        {
            // The drives on their own: activity graph, the hottest drive in the ring, a row per drive
            const BoardDetail board = data.GetBoard();
            c.title = T(L"TXT_HC_DISKS", L"Disks");
            unsigned long long total = 0;
            float hottest = theApp.m_hdd_temperature;
            for (const auto& d : board.drives)
            {
                total += d.size;
                if (d.temperature && d.temperature.value > hottest)
                    hottest = d.temperature.value;
            }
            if (!board.drives.empty())
                c.subtitle = Fmt(L"%d ", static_cast<int>(board.drives.size())) + T(L"TXT_HC_DRIVES", L"drives") + (total > 0 ? L" · " + Bytes(total) : L"");
            if (hottest > 0)
            {
                c.ring = (std::min)(100.f, hottest);
                c.ring_text = Fmt(L"%.0f°", DetailFormat::ToDisplayTemperature(hottest));
                c.ring_warn = hottest >= 60.f;
            }
            else if (theApp.m_hdd_usage >= 0)
            {
                c.ring = static_cast<float>(theApp.m_hdd_usage);
                c.ring_text = Percent(c.ring);
            }
            std::vector<float> usage(g.disk_usage.begin(), g.disk_usage.end());
            c.spark = Scale(usage, 0.f, 100.f);
            c.spark_caption = T(L"TXT_HC_DISK_ACTIVITY", L"Activity") + L" · 60 s";
            if (theApp.m_hdd_usage >= 0)
                AddStat(c.stats, L"TXT_HC_DISK_ACTIVITY", L"Activity", Percent(static_cast<float>(theApp.m_hdd_usage)));
            if (hottest > 0)
                AddStat(c.stats, L"TXT_HC_HOTTEST", L"Hottest drive", Temperature(hottest));
            AddDriveRows(c.rows, board.drives, 6);
            break;
        }
        case DetailDevice::NET:
        {
            percent_spark = false;
            const NetDetail net = data.GetNet();
            c.title = net.adapter ? net.adapter.value.friendly_name : T(L"TXT_HC_NET", L"Network");
            c.subtitle = T(L"TXT_HC_TODAY", L"Used today") + L"  " + Bytes(theApp.m_today_up_traffic + theApp.m_today_down_traffic);
            float hi = 1024.f;
            for (float v : net.down_history.values)
                hi = (std::max)(hi, v);
            for (float v : net.up_history.values)
                hi = (std::max)(hi, v);
            c.spark = Scale(net.down_history.values, 0.f, hi * 1.1f);
            c.spark2 = Scale(net.up_history.values, 0.f, hi * 1.1f);
            c.spark_caption = T(L"TXT_HC_DOWNLOAD", L"Download") + L" / " + T(L"TXT_HC_UPLOAD", L"Upload") + L" · 60 s";
            c.spark_value = Speed(static_cast<unsigned long long>(hi));
            c.spark2_color = DetailFly::NetColor(true, g.light);
            AddSpeedStat(c.stats, false, Speed(theApp.m_in_speed));
            AddSpeedStat(c.stats, true, Speed(theApp.m_out_speed));
            AddPeakStat(c.stats, L"TXT_HC_PEAK_DOWN", L"Peak download", net.peak_down, Speed(static_cast<unsigned long long>(net.peak_down.value)));
            if (net.session_up && net.session_down)
                AddStat(c.stats, L"TXT_HC_SESSION", L"Since start", Bytes(net.session_up.value + net.session_down.value));
            break;
        }
        }
        if (c.title.empty())
            c.title = T(L"TXT_HC_SUMMARY", L"This PC");
        // The device's identity, as on its taskbar ring and in its details flyout: the ring, the sparkline (NET: the
        // download line) and a soft glow behind the header in the device colour
        c.accent = DetailFly::DeviceColor(g.device, g.light, g.group);
        c.identity = c.accent;
        if (percent_spark && c.spark_value.empty())
        {
            float mx = -1.f;
            for (float v : c.spark)
                mx = (std::max)(mx, v);
            if (mx >= 0.f)
                c.spark_value = Fmt(L"max %.0f%%", mx * 100.f);
        }
        if (g.click_hint)
            c.hint = theApp.m_taskbar_data.laptop_mode ? T(L"TXT_HC_CLICK_ALL_HINT", L"Click for all 5 readings") : T(L"TXT_HC_HINT", L"Click for details");
        return c;
    }

    // ---- layout and drawing (DIP) -----------------------------------------------------------------------------

    float ContentHeight(const Content& c)
    {
        float h = PAD + HEADER_H + GAP + SPARK_H;
        if (SAAS_TILES || c.is_summary)
        {
            if (!c.stats.empty())
            {
                const size_t nrows = (c.stats.size() + 1) / 2;
                h += GAP + static_cast<float>(nrows) * SUM_TILE_H + static_cast<float>(nrows - 1) * SUM_TILE_GAP;
            }
            if (!c.rows.empty())
            {
                h += GAP + SUM_ROW_PAD * 2.f;
                for (size_t i = 0; i < c.rows.size(); i++)
                {
                    if (i > 0)
                        h += 7.f;
                    h += ROW_H + (c.rows[i].sub.empty() ? 0.f : SUB_H);
                }
            }
            if (!c.hint.empty())
                h += 10.f + 1.f + 8.f + HINT_H;
            return h + PAD - 2.f;
        }
        if (!c.stats.empty())
            h += GAP + static_cast<float>((c.stats.size() + 1) / 2) * STAT_H;
        if (!c.rows.empty())
        {
            h += 10.f + 1.f + 4.f;
            for (const auto& r : c.rows)
                h += ROW_H + (r.sub.empty() ? 0.f : SUB_H);
        }
        if (!c.hint.empty())
            h += 8.f + HINT_H;
        return h + PAD - 2.f;
    }

    D2D1_COLOR_F Color(COLORREF c, float a = 1.f)
    {
        return D2D1::ColorF(GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f, a);
    }

    // CheckIT's brand emblem (18x18 DIP, matching the right-click menu header logo)
    void DrawBrandEmblem(ID2D1RenderTarget* rt, ID2D1Factory* factory, ID2D1SolidColorBrush* brush,
        float left, float top, float size, float opacity, COLORREF fg_hc, COLORREF bg_hc)
    {
        if (rt == nullptr || factory == nullptr || brush == nullptr)
            return;
        const float k = size / 256.f;
        auto P = [&](float x, float y) { return D2D1::Point2F(left + x * k, top + y * k); };
        const bool hc = HighContrast();
        brush->SetColor(Color(hc ? fg_hc : RGB(0x00, 0x5F, 0xB8), opacity));
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, top, left + size, top + size), 56.f * k, 56.f * k), brush);
        ComPtr<ID2D1StrokeStyle> round{};
        factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
            D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);
        brush->SetColor(hc ? Color(bg_hc, opacity) : D2D1::ColorF(1.f, 1.f, 1.f, opacity));
        ComPtr<ID2D1PathGeometry> ring{};
        ComPtr<ID2D1GeometrySink> sink{};
        if (SUCCEEDED(factory->CreatePathGeometry(&ring)) && SUCCEEDED(ring->Open(&sink)))
        {
            sink->BeginFigure(P(201.41f, 108.33f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(P(147.67f, 54.59f), D2D1::SizeF(76.f * k, 76.f * k), 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            rt->DrawGeometry(ring.Get(), brush, 24.f * k, round.Get());
        }
        ComPtr<ID2D1PathGeometry> tick{};
        sink.Reset();
        if (SUCCEEDED(factory->CreatePathGeometry(&tick)) && SUCCEEDED(tick->Open(&sink)))
        {
            sink->BeginFigure(P(86.f, 132.f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(P(114.f, 160.f));
            sink->AddLine(P(181.74f, 74.26f));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            rt->DrawGeometry(tick.Get(), brush, 24.f * k, round.Get());
        }
    }

    // Crisp 12x12 DIP Fluent-style vector icons for tray hover tiles and rows
    void DrawMiniIcon(ID2D1RenderTarget* rt, ID2D1Factory* factory, ID2D1SolidColorBrush* brush,
        StatIcon icon, float x, float cy, COLORREF color, float opacity)
    {
        if (icon == StatIcon::None || rt == nullptr || brush == nullptr)
            return;
        const float top = cy - 5.5f;
        const D2D1_COLOR_F col = Color(color, opacity);
        const D2D1_COLOR_F soft = Color(color, 0.22f * opacity);
        brush->SetColor(col);
        switch (icon)
        {
        case StatIcon::Cpu:
        {
            const D2D1_RECT_F body = D2D1::RectF(x + 2.2f, top + 2.2f, x + 8.8f, top + 8.8f);
            brush->SetColor(soft);
            rt->FillRoundedRectangle(D2D1::RoundedRect(body, 1.5f, 1.5f), brush);
            brush->SetColor(col);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(body, 1.5f, 1.5f), brush, 1.15f);
            rt->FillRectangle(D2D1::RectF(x + 4.3f, top + 4.3f, x + 6.7f, top + 6.7f), brush);
            for (float d : { 4.f, 7.f })
            {
                rt->DrawLine(D2D1::Point2F(x + d, top + 0.5f), D2D1::Point2F(x + d, top + 2.1f), brush, 1.f);
                rt->DrawLine(D2D1::Point2F(x + d, top + 8.9f), D2D1::Point2F(x + d, top + 10.5f), brush, 1.f);
                rt->DrawLine(D2D1::Point2F(x + 0.5f, top + d), D2D1::Point2F(x + 2.1f, top + d), brush, 1.f);
                rt->DrawLine(D2D1::Point2F(x + 8.9f, top + d), D2D1::Point2F(x + 10.5f, top + d), brush, 1.f);
            }
            break;
        }
        case StatIcon::Gpu:
        {
            const D2D1_RECT_F card = D2D1::RectF(x + 0.8f, top + 2.0f, x + 10.4f, top + 8.4f);
            brush->SetColor(soft);
            rt->FillRoundedRectangle(D2D1::RoundedRect(card, 1.6f, 1.6f), brush);
            brush->SetColor(col);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(card, 1.6f, 1.6f), brush, 1.15f);
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x + 4.2f, top + 5.2f), 1.8f, 1.8f), brush, 1.05f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 8.1f, top + 5.2f), 1.0f, 1.0f), brush);
            rt->DrawLine(D2D1::Point2F(x + 2.5f, top + 9.6f), D2D1::Point2F(x + 7.5f, top + 9.6f), brush, 1.1f);
            break;
        }
        case StatIcon::Ram:
        {
            const D2D1_RECT_F dimm = D2D1::RectF(x + 0.8f, top + 2.4f, x + 10.4f, top + 7.8f);
            brush->SetColor(soft);
            rt->FillRoundedRectangle(D2D1::RoundedRect(dimm, 1.4f, 1.4f), brush);
            brush->SetColor(col);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(dimm, 1.4f, 1.4f), brush, 1.15f);
            rt->FillRectangle(D2D1::RectF(x + 2.6f, top + 4.0f, x + 4.6f, top + 6.2f), brush);
            rt->FillRectangle(D2D1::RectF(x + 6.4f, top + 4.0f, x + 8.4f, top + 6.2f), brush);
            for (float dx : { 2.5f, 4.5f, 6.7f, 8.7f })
                rt->DrawLine(D2D1::Point2F(x + dx, top + 8.1f), D2D1::Point2F(x + dx, top + 9.7f), brush, 1.05f);
            break;
        }
        case StatIcon::Storage:
        {
            const D2D1_RECT_F drv = D2D1::RectF(x + 1.0f, top + 2.2f, x + 10.2f, top + 8.8f);
            brush->SetColor(soft);
            rt->FillRoundedRectangle(D2D1::RoundedRect(drv, 1.8f, 1.8f), brush);
            brush->SetColor(col);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(drv, 1.8f, 1.8f), brush, 1.15f);
            rt->DrawLine(D2D1::Point2F(x + 1.4f, top + 6.3f), D2D1::Point2F(x + 9.8f, top + 6.3f), brush, 0.9f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 7.9f, top + 7.5f), 0.85f, 0.85f), brush);
            break;
        }
        case StatIcon::Board:
        {
            const D2D1_RECT_F brd = D2D1::RectF(x + 1.2f, top + 1.2f, x + 9.8f, top + 9.8f);
            brush->SetColor(soft);
            rt->FillRoundedRectangle(D2D1::RoundedRect(brd, 1.8f, 1.8f), brush);
            brush->SetColor(col);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(brd, 1.8f, 1.8f), brush, 1.15f);
            rt->FillRectangle(D2D1::RectF(x + 3.2f, top + 3.2f, x + 6.0f, top + 6.0f), brush);
            rt->DrawLine(D2D1::Point2F(x + 7.5f, top + 3.0f), D2D1::Point2F(x + 7.5f, top + 8.0f), brush, 1.1f);
            break;
        }
        case StatIcon::Today:
        {
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 1.2f, top + 5.8f, x + 3.4f, top + 9.8f), 0.8f, 0.8f), brush);
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 4.4f, top + 2.0f, x + 6.6f, top + 9.8f), 0.8f, 0.8f), brush);
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 7.6f, top + 4.0f, x + 9.8f, top + 9.8f), 0.8f, 0.8f), brush);
            break;
        }
        case StatIcon::Peak:
        {
            if (factory != nullptr)
            {
                ComPtr<ID2D1PathGeometry> p;
                ComPtr<ID2D1GeometrySink> s;
                if (SUCCEEDED(factory->CreatePathGeometry(&p)) && SUCCEEDED(p->Open(&s)))
                {
                    s->BeginFigure(D2D1::Point2F(x + 0.8f, top + 6.8f), D2D1_FIGURE_BEGIN_HOLLOW);
                    s->AddLine(D2D1::Point2F(x + 3.2f, top + 6.8f));
                    s->AddLine(D2D1::Point2F(x + 5.0f, top + 1.8f));
                    s->AddLine(D2D1::Point2F(x + 7.0f, top + 8.8f));
                    s->AddLine(D2D1::Point2F(x + 8.5f, top + 5.6f));
                    s->AddLine(D2D1::Point2F(x + 10.4f, top + 5.6f));
                    s->EndFigure(D2D1_FIGURE_END_OPEN);
                    if (SUCCEEDED(s->Close()))
                        rt->DrawGeometry(p.Get(), brush, 1.35f);
                }
            }
            break;
        }
        case StatIcon::Log:
        {
            const D2D1_RECT_F doc = D2D1::RectF(x + 2.0f, top + 1.0f, x + 9.2f, top + 10.0f);
            brush->SetColor(soft);
            rt->FillRoundedRectangle(D2D1::RoundedRect(doc, 1.4f, 1.4f), brush);
            brush->SetColor(col);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(doc, 1.4f, 1.4f), brush, 1.1f);
            rt->DrawLine(D2D1::Point2F(x + 3.6f, top + 4.0f), D2D1::Point2F(x + 7.6f, top + 4.0f), brush, 1.f);
            rt->DrawLine(D2D1::Point2F(x + 3.6f, top + 6.6f), D2D1::Point2F(x + 6.8f, top + 6.6f), brush, 1.f);
            break;
        }
        case StatIcon::Fan:
        {
            // A ring with three blades around a hub
            const D2D1_POINT_2F c = D2D1::Point2F(x + 5.6f, cy);
            brush->SetColor(soft);
            rt->FillEllipse(D2D1::Ellipse(c, 5.0f, 5.0f), brush);
            brush->SetColor(col);
            rt->DrawEllipse(D2D1::Ellipse(c, 5.0f, 5.0f), brush, 1.1f);
            D2D1_MATRIX_3X2_F old{};
            rt->GetTransform(&old);
            for (float angle : { 0.f, 120.f, 240.f })
            {
                rt->SetTransform(D2D1::Matrix3x2F::Rotation(angle, c) * old);
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x, c.y - 2.2f), 1.25f, 2.1f), brush);
            }
            rt->SetTransform(old);
            rt->FillEllipse(D2D1::Ellipse(c, 0.9f, 0.9f), brush);
            break;
        }
        default:
            break;
        }
    }

    ComPtr<IDWriteTextFormat> Format(float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING)
    {
        ComPtr<IDWriteTextFormat> format;
        IDWriteFactory* dw = CDWriteSupport::GetFactory();
        if (dw == nullptr)
            return format;
        if (FAILED(dw->CreateTextFormat(L"Segoe UI Variable Text", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &format)))
            return format;
        format->SetTextAlignment(align);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trimming{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        ComPtr<IDWriteInlineObject> sign;
        if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(format.Get(), &sign)))
            format->SetTrimming(&trimming, sign.Get());
        return format;
    }

    // The width of one line of text in a format (DIP), untrimmed
    float Measure(IDWriteTextFormat* f, const std::wstring& s)
    {
        IDWriteFactory* dw = CDWriteSupport::GetFactory();
        if (f == nullptr || dw == nullptr || s.empty())
            return 0.f;
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(dw->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), f, 4096.f, 64.f, &layout)))
            return 0.f;
        DWRITE_TEXT_METRICS m{};
        if (FAILED(layout->GetMetrics(&m)))
            return 0.f;
        return std::ceil(m.widthIncludingTrailingWhitespace) + 1.f;
    }

    void Draw(ID2D1RenderTarget* rt, const Content& c, const DetailFly::Palette& pal, bool light, float width, float opacity, float dy)
    {
        ComPtr<ID2D1SolidColorBrush> brush;
        if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &brush)))
            return;
        auto use = [&](COLORREF col, float a = 1.f) -> ID2D1SolidColorBrush* { brush->SetColor(Color(col, a * opacity)); return brush.Get(); };
        auto overlay = [&](int alpha) { return use(pal.overlay, (std::min)(255, alpha) / 255.f); };
        const COLORREF accent = c.accent != 0 ? c.accent : pal.link;
        const COLORREF warn = light ? RGB(0xC4, 0x5A, 0x00) : RGB(0xFF, 0xB0, 0x4A);
        auto text = [&](IDWriteTextFormat* f, const std::wstring& s, float x0, float y0, float x1, float y1, COLORREF col) {
            if (f != nullptr && !s.empty())
                rt->DrawTextW(s.c_str(), static_cast<UINT32>(s.size()), f, D2D1::RectF(x0, y0 + dy, x1, y1 + dy), use(col), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        auto f_title = Format(14.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        auto f_sub = Format(12.f, DWRITE_FONT_WEIGHT_NORMAL);
        auto f_ring = Format(12.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
        auto f_caption = Format(11.f, DWRITE_FONT_WEIGHT_NORMAL);
        auto f_caption_r = Format(11.f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
        auto f_value = Format(14.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        auto f_value_r = Format(14.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
        auto f_row = Format(12.f, DWRITE_FONT_WEIGHT_NORMAL);
        auto f_row_v = Format(12.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
        ID2D1Factory* factory = CD2D1Support::GetFactory();
        ComPtr<ID2D1StrokeStyle> round;
        if (factory != nullptr)
            factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);

        const float left = PAD, right = width - PAD;
        float y = PAD;

        // The device's soft glow, centred on the header ring (or where it would be), under everything else: the
        // details flyout's identity glow at the card's smaller scale. Not in high contrast.
        if (c.identity != 0 && !HighContrast())
        {
            const float gx = left + HEADER_H / 2.f, gy = y + HEADER_H / 2.f + dy;
            const float radius = width * GLOW_RADIUS_SHARE;
            const float a = (light ? GLOW_ALPHA_LIGHT : GLOW_ALPHA_DARK) * opacity;
            const D2D1_COLOR_F gc = Color(c.identity);
            auto stop = [&](float position, float share) { return D2D1::GradientStop(position, D2D1::ColorF(gc.r, gc.g, gc.b, a * share)); };
            const D2D1_GRADIENT_STOP stops[]{ stop(0.f, 1.f), stop(0.18f, 0.86f), stop(0.38f, 0.56f), stop(0.58f, 0.27f), stop(0.78f, 0.08f), stop(1.f, 0.f) };
            ComPtr<ID2D1GradientStopCollection> collection;
            ComPtr<ID2D1RadialGradientBrush> glow;
            if (SUCCEEDED(rt->CreateGradientStopCollection(stops, static_cast<UINT32>(_countof(stops)), &collection))
                && SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(gx, gy), D2D1::Point2F(0.f, 0.f), radius, radius),
                    collection.Get(), &glow)))
                rt->FillRectangle(D2D1::RectF(0.f, 0.f, (std::min)(width, gx + radius), gy + radius), glow.Get());
        }

        // Header: the ring, the name, the secondary line
        float text_left = left;
        if (c.ring >= 0.f && factory != nullptr)
        {
            const float r = HEADER_H / 2.f - 2.5f;
            const D2D1_POINT_2F center = D2D1::Point2F(left + HEADER_H / 2.f, y + HEADER_H / 2.f + dy);
            const COLORREF ring_col = c.ring_warn ? warn : accent;
            rt->DrawEllipse(D2D1::Ellipse(center, r, r), overlay(pal.track_alpha + 10), 4.f);
            const float frac = (std::min)(1.f, (std::max)(0.f, c.ring / 100.f));
            if (frac >= 0.999f)
                rt->DrawEllipse(D2D1::Ellipse(center, r, r), use(ring_col), 4.f);
            else if (frac > 0.005f)
            {
                const float a0 = -3.14159265f / 2.f, a1 = a0 + frac * 2.f * 3.14159265f;
                ComPtr<ID2D1PathGeometry> path;
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(factory->CreatePathGeometry(&path)) && SUCCEEDED(path->Open(&sink)))
                {
                    sink->BeginFigure(D2D1::Point2F(center.x + r * std::cos(a0), center.y + r * std::sin(a0)), D2D1_FIGURE_BEGIN_HOLLOW);
                    sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(center.x + r * std::cos(a1), center.y + r * std::sin(a1)), D2D1::SizeF(r, r), 0.f,
                        D2D1_SWEEP_DIRECTION_CLOCKWISE, frac > 0.5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
                    sink->EndFigure(D2D1_FIGURE_END_OPEN);
                    sink->Close();
                    rt->DrawGeometry(path.Get(), use(ring_col), 4.f, round.Get());
                }
            }
            text(f_ring.Get(), c.ring_text, left, y, left + HEADER_H, y + HEADER_H, pal.primary);
            text_left = left + HEADER_H + 12.f;
        }
        const float title_right = c.is_summary ? (right - 24.f) : right;
        if (c.subtitle.empty())
            text(f_title.Get(), c.title, text_left, y, title_right, y + HEADER_H, pal.primary);
        else
        {
            text(f_title.Get(), c.title, text_left, y + 3.f, title_right, y + 23.f, pal.primary);
            text(f_sub.Get(), c.subtitle, text_left, y + 23.f, right, y + 41.f, pal.subtitle);
        }
        if (c.is_summary)
            DrawBrandEmblem(rt, factory, brush.Get(), right - 18.f, y + 4.f + dy, 18.f, opacity, pal.primary, pal.background);
        y += HEADER_H + GAP;

        // Sparkline card
        const D2D1_RECT_F card = D2D1::RectF(left, y + dy, right, y + SPARK_H + dy);
        rt->FillRoundedRectangle(D2D1::RoundedRect(card, SAAS_RADIUS, SAAS_RADIUS), use(pal.card));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(card.left + 0.5f, card.top + 0.5f, card.right - 0.5f, card.bottom - 0.5f),
            SAAS_RADIUS - 0.5f, SAAS_RADIUS - 0.5f), use(pal.card_border), 1.f);
        text(f_caption.Get(), c.spark_caption, left + 10.f, y + 6.f, right - 10.f, y + 20.f, pal.subtitle);
        text(f_caption_r.Get(), c.spark_value, left + 10.f, y + 6.f, right - 10.f, y + 20.f, pal.primary);
        const float gx0 = left + 10.f, gx1 = right - 10.f, gy0 = y + 24.f + dy, gy1 = y + SPARK_H - 8.f + dy;
        rt->FillRectangle(D2D1::RectF(gx0, gy1, gx1, gy1 + 1.f), overlay(pal.line_alpha));
        auto series = [&](const std::vector<float>& values, COLORREF col, bool fill) {
            if (values.size() < 2 || factory == nullptr)
                return;
            const size_t n = values.size();
            const float step = (gx1 - gx0) / 59.f;
            const float x_start = gx1 - step * static_cast<float>(n - 1);
            auto pt = [&](size_t k) { return D2D1::Point2F(x_start + step * static_cast<float>(k), gy1 - (gy1 - gy0) * values[k]); };
            size_t i = 0;
            while (i < n)       // runs of real samples, split at gaps
            {
                while (i < n && values[i] < 0.f)
                    i++;
                size_t j = i;
                while (j < n && values[j] >= 0.f)
                    j++;
                if (j - i >= 2)
                {
                    ComPtr<ID2D1PathGeometry> line, area;
                    ComPtr<ID2D1GeometrySink> s1, s2;
                    if (fill && SUCCEEDED(factory->CreatePathGeometry(&area)) && SUCCEEDED(area->Open(&s2)))
                    {
                        s2->BeginFigure(D2D1::Point2F(pt(i).x, gy1), D2D1_FIGURE_BEGIN_FILLED);
                        for (size_t k = i; k < j; k++)
                            s2->AddLine(pt(k));
                        s2->AddLine(D2D1::Point2F(pt(j - 1).x, gy1));
                        s2->EndFigure(D2D1_FIGURE_END_CLOSED);
                        s2->Close();
                        ComPtr<ID2D1LinearGradientBrush> grad;
                        ComPtr<ID2D1GradientStopCollection> stops;
                        D2D1_GRADIENT_STOP gs[2]{ { 0.f, Color(col, 0.30f * opacity) }, { 1.f, Color(col, 0.f) } };
                        if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 2, &stops)) &&
                            SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, gy0), D2D1::Point2F(0, gy1)), stops.Get(), &grad)))
                            rt->FillGeometry(area.Get(), grad.Get());
                    }
                    if (SUCCEEDED(factory->CreatePathGeometry(&line)) && SUCCEEDED(line->Open(&s1)))
                    {
                        s1->BeginFigure(pt(i), D2D1_FIGURE_BEGIN_HOLLOW);
                        for (size_t k = i + 1; k < j; k++)
                            s1->AddLine(pt(k));
                        s1->EndFigure(D2D1_FIGURE_END_OPEN);
                        s1->Close();
                        rt->DrawGeometry(line.Get(), use(col), 1.5f, round.Get());
                    }
                }
                i = j;
            }
            // the newest sample: a dot
            if (values.back() >= 0.f)
                rt->FillEllipse(D2D1::Ellipse(pt(n - 1), 2.5f, 2.5f), use(col));
        };
        series(c.spark2, c.spark2_color != 0 ? c.spark2_color : pal.subtitle, false);
        series(c.spark, c.ring_warn ? warn : accent, true);
        y += SPARK_H;

        if (SAAS_TILES || c.is_summary)
        {
            auto fill_sum_card = [&](const D2D1_RECT_F& rect) {
                rt->FillRoundedRectangle(D2D1::RoundedRect(rect, SAAS_RADIUS, SAAS_RADIUS), use(pal.card));
                const D2D1_RECT_F sr = D2D1::RectF(rect.left + 0.5f, rect.top + 0.5f, rect.right - 0.5f, rect.bottom - 0.5f);
                rt->DrawRoundedRectangle(D2D1::RoundedRect(sr, SAAS_RADIUS - 0.5f, SAAS_RADIUS - 0.5f), use(pal.card_border), 1.f);
            };
            if (!c.stats.empty())
            {
                y += GAP;
                auto f_val_sum = Format(15.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
                constexpr float TILE_PAD_X = 12.f, MARK_W = 12.f, ICON_W = 15.f;
                const float total = right - left;
                auto lead_w = [&](const Stat& s) { return s.arrow != 0 ? MARK_W : (s.icon != StatIcon::None ? ICON_W : 0.f); };
                auto cell_need = [&](const Stat& s) {
                    const float cap = Measure(f_caption.Get(), s.label) + lead_w(s);
                    return (std::max)(cap, Measure(f_val_sum.Get(), s.value)) + 2.f * TILE_PAD_X;
                };
                auto draw_mark = [&](const Stat& stat, float ax, float cy_cap) {
                    if (stat.arrow == 0 || factory == nullptr)
                        return;
                    const bool up = (stat.arrow == 2);
                    const float ay = cy_cap + dy, half_w = 3.8f, half_h = 3.2f;
                    const float tip = up ? ay - half_h : ay + half_h, base = up ? ay + half_h : ay - half_h;
                    ComPtr<ID2D1PathGeometry> mark;
                    ComPtr<ID2D1GeometrySink> sink;
                    if (SUCCEEDED(factory->CreatePathGeometry(&mark)) && SUCCEEDED(mark->Open(&sink)))
                    {
                        sink->BeginFigure(D2D1::Point2F(ax, tip), D2D1_FIGURE_BEGIN_FILLED);
                        sink->AddLine(D2D1::Point2F(ax + half_w, base));
                        sink->AddLine(D2D1::Point2F(ax - half_w, base));
                        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                        if (SUCCEEDED(sink->Close()))
                            rt->FillGeometry(mark.Get(), use(stat.color != 0 ? stat.color : pal.subtitle));
                    }
                };
                auto caption_color = [&](const Stat& s) { return s.arrow != 0 && s.color != 0 ? s.color : pal.subtitle; };
                auto value_color = [&](const Stat& s) { return s.color != 0 ? s.color : pal.primary; };
                auto draw_tile = [&](const Stat& st, float x0, float x1, float top) {
                    fill_sum_card(D2D1::RectF(x0, top + dy, x1, top + SUM_TILE_H + dy));
                    const float ix = x0 + TILE_PAD_X;
                    const float cap_top = top + 7.f, cap_bot = top + 21.f;
                    const float cap_cy = (cap_top + cap_bot) / 2.f;
                    if (st.arrow != 0)
                        draw_mark(st, ix + 4.f, cap_cy);
                    else if (st.icon != StatIcon::None)
                        DrawMiniIcon(rt, factory, brush.Get(), st.icon, ix, cap_cy + dy,
                            st.icon_color != 0 ? st.icon_color : pal.subtitle, opacity);
                    text(f_caption.Get(), st.label, ix + lead_w(st), cap_top, x1 - TILE_PAD_X, cap_bot, caption_color(st));
                    text(f_val_sum.Get(), st.value, ix, top + 22.f, x1 - TILE_PAD_X, top + 43.f, value_color(st));
                };
                const size_t nrows = (c.stats.size() + 1) / 2;
                for (size_t row = 0; row < nrows; row++)
                {
                    const size_t i = row * 2;
                    const float top = y + static_cast<float>(row) * (SUM_TILE_H + SUM_TILE_GAP);
                    const Stat& l = c.stats[i];
                    const Stat* r = (i + 1 < c.stats.size()) ? &c.stats[i + 1] : nullptr;
                    if (r == nullptr)
                        draw_tile(l, left, right, top);
                    else
                    {
                        const float half = (total - SUM_TILE_GAP) / 2.f;
                        const float nl = cell_need(l), nr = cell_need(*r);
                        float left_w = half;
                        if (nl > half && nr < half)
                            left_w = (std::min)(nl, total - SUM_TILE_GAP - (std::max)(nr, total * 0.36f));
                        else if (nr > half && nl < half)
                            left_w = total - SUM_TILE_GAP - (std::min)(nr, total - SUM_TILE_GAP - (std::max)(nl, total * 0.36f));
                        draw_tile(l, left, left + left_w, top);
                        draw_tile(*r, left + left_w + SUM_TILE_GAP, right, top);
                    }
                }
                y += static_cast<float>(nrows) * SUM_TILE_H + static_cast<float>(nrows - 1) * SUM_TILE_GAP;
            }
            if (!c.rows.empty())
            {
                y += GAP;
                float rows_h = SUM_ROW_PAD * 2.f;
                for (size_t i = 0; i < c.rows.size(); i++)
                {
                    if (i > 0)
                        rows_h += 7.f;
                    rows_h += ROW_H + (c.rows[i].sub.empty() ? 0.f : SUB_H);
                }
                fill_sum_card(D2D1::RectF(left, y + dy, right, y + rows_h + dy));
                float ry = y + SUM_ROW_PAD;
                const float rl = left + 10.f, rr = right - 10.f;
                for (size_t i = 0; i < c.rows.size(); i++)
                {
                    if (i > 0)
                    {
                        rt->FillRectangle(D2D1::RectF(rl, ry + 3.f + dy, rr, ry + 4.f + dy), overlay(pal.line_alpha));
                        ry += 7.f;
                    }
                    const Stat& r = c.rows[i];
                    const float icon_pad = (r.icon != StatIcon::None) ? 16.f : 0.f;
                    const float value_w = (std::min)(Measure(f_row_v.Get(), r.value), (rr - rl - icon_pad) * 0.58f);
                    const float label_end = rr - value_w - (r.value.empty() ? 0.f : 10.f);
                    if (r.icon != StatIcon::None)
                        DrawMiniIcon(rt, factory, brush.Get(), r.icon, rl, ry + ROW_H / 2.f + dy,
                            r.icon_color != 0 ? r.icon_color : pal.subtitle, opacity);
                    text(f_row.Get(), r.label, rl + icon_pad, ry, label_end, ry + ROW_H, pal.subtitle);
                    text(f_row_v.Get(), r.value, rr - value_w, ry, rr, ry + ROW_H, r.color != 0 ? r.color : pal.primary);
                    ry += ROW_H;
                    if (!r.sub.empty())
                    {
                        text(f_caption.Get(), r.sub, rl + icon_pad, ry - 2.f, rr, ry - 2.f + SUB_H, pal.caps);
                        ry += SUB_H;
                    }
                }
                y += rows_h;
            }
            if (!c.hint.empty())
            {
                y += 10.f;
                rt->FillRectangle(D2D1::RectF(left, y + dy, right, y + 1.f + dy), overlay(pal.line_alpha));
                y += 1.f + 8.f;
                text(f_caption.Get(), c.hint_chevron ? (c.hint + L"  \x203A") : c.hint, left, y, right, y + HINT_H, pal.caps);
            }
            return;
        }

        // Readings grid: two columns, caption over value. The left column starts at the left edge, the right column ends
        // at the right edge (right-aligned), and each row gives the left cell all the room the right cell doesn't need,
        // so a long left value ("16.0 MB/s at 12:26 PM") is not cut while the right half sits half empty.
        if (!c.stats.empty())
        {
            y += GAP;
            constexpr float COL_GAP = 12.f, MARK_W = 12.f;
            const float total = right - left;
            auto cell_width = [&](const Stat& s) {
                const float caption = Measure(f_caption.Get(), s.label) + (s.arrow != 0 ? MARK_W : 0.f);
                return (std::max)(caption, Measure(f_value.Get(), s.value));
            };
            auto draw_mark = [&](const Stat& stat, float ax, float top) {
                if (stat.arrow == 0 || factory == nullptr)
                    return;
                // The taskbar's direction mark: a solid triangle (▲ upload, ▼ download) in the speed's colour
                const bool up = (stat.arrow == 2);
                const float ay = top + 7.5f + dy, half_w = 4.f, half_h = 3.4f;
                const float tip = up ? ay - half_h : ay + half_h, base = up ? ay + half_h : ay - half_h;
                ComPtr<ID2D1PathGeometry> mark;
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(factory->CreatePathGeometry(&mark)) && SUCCEEDED(mark->Open(&sink)))
                {
                    sink->BeginFigure(D2D1::Point2F(ax, tip), D2D1_FIGURE_BEGIN_FILLED);
                    sink->AddLine(D2D1::Point2F(ax + half_w, base));
                    sink->AddLine(D2D1::Point2F(ax - half_w, base));
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    if (SUCCEEDED(sink->Close()))
                        rt->FillGeometry(mark.Get(), use(stat.color != 0 ? stat.color : pal.subtitle));
                }
            };
            // The caption takes the speed's colour too ("Download" / "Upload"), like its value
            auto caption_color = [&](const Stat& s) { return s.arrow != 0 && s.color != 0 ? s.color : pal.subtitle; };
            auto value_color = [&](const Stat& s) { return s.color != 0 ? s.color : pal.primary; };
            for (size_t i = 0; i < c.stats.size(); i += 2)
            {
                const float top = y + static_cast<float>(i / 2) * STAT_H;
                const Stat& l = c.stats[i];
                const Stat* r = (i + 1 < c.stats.size()) ? &c.stats[i + 1] : nullptr;
                float left_end = right;
                if (r != nullptr)
                {
                    // The right cell takes what it needs (at most half); when both fit, the left gets the rest
                    const float need_r = (std::min)(cell_width(*r), total / 2.f);
                    const float need_l = cell_width(l);
                    float right_w = need_r;
                    if (need_l + COL_GAP + need_r > total)        // both too long: share the shortfall
                        right_w = (std::max)(total * 0.38f, total - COL_GAP - need_l);
                    right_w = (std::min)(right_w, total / 2.f);
                    left_end = right - right_w - COL_GAP;
                    const float rx = right - right_w;
                    // Right-aligned cell: the mark sits just left of the caption's text
                    const float caption_w = (std::min)(Measure(f_caption.Get(), r->label), right_w - (r->arrow != 0 ? MARK_W : 0.f));
                    draw_mark(*r, right - caption_w - MARK_W + 4.f, top);
                    text(f_caption_r.Get(), r->label, rx, top, right, top + 15.f, caption_color(*r));
                    text(f_value_r.Get(), r->value, rx, top + 14.f, right, top + 33.f, value_color(*r));
                }
                draw_mark(l, left + 4.f, top);
                text(f_caption.Get(), l.label, left + (l.arrow != 0 ? MARK_W : 0.f), top, left_end, top + 15.f, caption_color(l));
                text(f_value.Get(), l.value, left, top + 14.f, left_end, top + 33.f, value_color(l));
            }
            y += static_cast<float>((c.stats.size() + 1) / 2) * STAT_H;
        }

        // Sensor rows (fans, pumps, drives): the label gets all the room the right-aligned value doesn't need
        if (!c.rows.empty())
        {
            y += 10.f;
            rt->FillRectangle(D2D1::RectF(left, y + dy, right, y + 1.f + dy), overlay(pal.line_alpha));
            y += 1.f + 4.f;
            for (const auto& r : c.rows)
            {
                const float value_w = (std::min)(Measure(f_row_v.Get(), r.value), (right - left) * 0.6f);
                const float label_end = right - value_w - (r.value.empty() ? 0.f : 12.f);
                text(f_row.Get(), r.label, left, y, label_end, y + ROW_H, pal.subtitle);
                text(f_row_v.Get(), r.value, right - value_w, y, right, y + ROW_H, pal.primary);
                y += ROW_H;
                if (!r.sub.empty())
                {
                    text(f_caption.Get(), r.sub, left, y - 3.f, right, y - 3.f + SUB_H, pal.caps);
                    y += SUB_H;
                }
            }
        }

        if (!c.hint.empty())
        {
            y += 8.f;
            text(f_caption.Get(), c.hint_chevron ? (c.hint + L"  ›") : c.hint, left, y, right, y + HINT_H, pal.caps);
        }
    }

    // ---- window ------------------------------------------------------------------------------------------------

    float AnimProgress()
    {
        if (!g.animating)
            return 1.f;
        const double t = (std::min)(1.0, static_cast<double>(::GetTickCount64() - g.anim_start) / ANIM_MS);
        return static_cast<float>(1.0 - std::pow(1.0 - t, 3.0));
    }

    void Paint()
    {
        if (g.hwnd == nullptr)
            return;
        RECT rc{};
        ::GetClientRect(g.hwnd, &rc);
        const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>((std::max)(1L, rc.right)), static_cast<UINT32>((std::max)(1L, rc.bottom)));
        if (!g.rt)
        {
            const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, g.backdrop ? D2D1_ALPHA_MODE_PREMULTIPLIED : D2D1_ALPHA_MODE_IGNORE),
                static_cast<float>(g.dpi), static_cast<float>(g.dpi));
            ID2D1Factory* factory = CD2D1Support::GetFactory();
            if (factory == nullptr || FAILED(factory->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(g.hwnd, size), &g.rt)))
                return;
            g.rt->SetTextAntialiasMode(g.backdrop ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
        }
        else
            g.rt->Resize(size);
        const DetailFly::Palette pal = DetailFly::GetPalette(g.light);
        const float p = AnimProgress();
        g.rt->BeginDraw();
        g.rt->Clear(g.backdrop ? Color(pal.background, (g.light ? TINT_LIGHT : TINT_DARK) / 255.f) : Color(pal.background));
        Draw(g.rt.Get(), g.content, pal, g.light, static_cast<float>(rc.right) * 96.f / static_cast<float>(g.dpi), p, (1.f - p) * 6.f);
        if (g.rt->EndDraw() == D2DERR_RECREATE_TARGET)
            g.rt.Reset();
    }

    void ApplyAppearance()
    {
        const BOOL dark = g.light ? FALSE : TRUE;
        ::DwmSetWindowAttribute(g.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
        ::DwmSetWindowAttribute(g.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        const COLORREF border = DetailFly::GetPalette(g.light).border;
        ::DwmSetWindowAttribute(g.hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border));
        bool backdrop = false;
        if (!HighContrast())
        {
            const DWM_SYSTEMBACKDROP_TYPE type = DWMSBT_TRANSIENTWINDOW;
            backdrop = SUCCEEDED(::DwmSetWindowAttribute(g.hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &type, sizeof(type)));
        }
        else
        {
            const DWM_SYSTEMBACKDROP_TYPE type = DWMSBT_NONE;      // high contrast turned on: a solid card
            ::DwmSetWindowAttribute(g.hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &type, sizeof(type));
        }
        if (backdrop != g.backdrop)
        {
            g.backdrop = backdrop;
            g.rt.Reset();
        }
        const MARGINS margins = backdrop ? MARGINS{ -1, -1, -1, -1 } : MARGINS{ 0, 0, 0, 0 };
        ::DwmExtendFrameIntoClientArea(g.hwnd, &margins);
    }

    void Place(bool show);

    LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return TRUE;
        case WM_PAINT:
        {
            PAINTSTRUCT ps{};
            ::BeginPaint(hwnd, &ps);
            Paint();
            ::EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wp == ANIM_TIMER)
            {
                if (::GetTickCount64() - g.anim_start >= static_cast<ULONGLONG>(ANIM_MS))
                {
                    g.animating = false;
                    ::KillTimer(hwnd, ANIM_TIMER);
                }
                ::InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_NCDESTROY:
            g.rt.Reset();
            g.hwnd = nullptr;
            break;
        default:
            if (msg == Fluent::ThemeChangedMessage())
            {
                // The Windows appearance changed (posted by the main dialog): theme, backdrop and the device colours
                g.light = SystemUsesLight();
                ApplyAppearance();
                g.rt.Reset();
                if (::IsWindowVisible(hwnd))
                {
                    g.content = Build();
                    Place(false);
                }
                return 0;
            }
            break;
        }
        return ::DefWindowProcW(hwnd, msg, wp, lp);
    }

    bool EnsureWindow()
    {
        if (g.hwnd != nullptr && ::IsWindow(g.hwnd))
            return true;
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = AfxGetInstanceHandle();
        wc.hCursor = ::LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = CLASS_NAME;
        ::RegisterClassExW(&wc);
        g.hwnd = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, CLASS_NAME, L"CheckIT", WS_POPUP,
            0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
        g.backdrop = false;
        return g.hwnd != nullptr;
    }

    void Place(bool show)
    {
        const float s = static_cast<float>(g.dpi) / 96.f;
        const int cx = static_cast<int>(std::ceil(W_DIP * s));
        const int cy = static_cast<int>(std::ceil(ContentHeight(g.content) * s));
        MONITORINFO mi{ sizeof(mi) };
        ::GetMonitorInfoW(::MonitorFromRect(&g.anchor, MONITOR_DEFAULTTONEAREST), &mi);
        const CRect work(mi.rcWork), mon(mi.rcMonitor);
        const int gap = static_cast<int>(10 * s);
        int x = g.anchor.CenterPoint().x - cx / 2;
        x = (std::max)(static_cast<int>(work.left) + gap, (std::min)(x, static_cast<int>(work.right) - gap - cx));
        int y;
        if (g.anchor.CenterPoint().y > mon.CenterPoint().y)
            y = (std::min)(static_cast<int>(g.anchor.top), static_cast<int>(work.bottom)) - gap - cy;     // taskbar at the bottom
        else
            y = (std::max)(static_cast<int>(g.anchor.bottom), static_cast<int>(work.top)) + gap;          // taskbar at the top
        ::SetWindowPos(g.hwnd, HWND_TOPMOST, x, y, cx, cy, SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : 0));
        ::InvalidateRect(g.hwnd, nullptr, FALSE);
    }

    void RecordHistories()
    {
        const float t = theApp.m_main_board_temperature;
        g.board_temps.push_back(t > 0 ? t : DetailHistory::GAP);
        while (g.board_temps.size() > 60)
            g.board_temps.pop_front();
        g.disk_usage.push_back(theApp.m_hdd_usage >= 0 ? static_cast<float>(theApp.m_hdd_usage) : DetailHistory::GAP);
        while (g.disk_usage.size() > 60)
            g.disk_usage.pop_front();
    }
}

// The tray card's Fans row needs the sensor snapshot (fan speeds), which the monitor thread only takes on request.
// Wanted while the card is up and for a minute after it closes, so hovering again shows the fans at once.
namespace
{
    std::atomic<unsigned long long> g_sensors_wanted_until{ 0 };
    constexpr unsigned long long SENSOR_LINGER_MS = 60 * 1000;
}

bool CheckitHoverCardSensorsWanted()
{
    return ::GetTickCount64() < g_sensors_wanted_until.load();
}

namespace CheckitHoverCard
{
    void Show(HWND owner, Kind kind, DetailDevice device, int group, const CRect& anchor, bool click_hint)
    {
        if (!EnsureWindow())
            return;
        const bool was_visible = IsVisible();
        g.kind = kind;
        g.device = device;
        g.group = group;
        g.anchor = anchor;
        g.click_hint = click_hint;
        g_sensors_wanted_until.store(::GetTickCount64() + SENSOR_LINGER_MS);
        UINT dpi = (owner != nullptr) ? ::GetDpiForWindow(owner) : 96;
        if (dpi == 0)
            dpi = 96;
        if (dpi != g.dpi)
            g.rt.Reset();
        g.dpi = dpi;
        g.light = SystemUsesLight();
        ApplyAppearance();
        g.content = Build();
        if (!was_visible && Fluent::AnimationsEnabled())
        {
            g.animating = true;
            g.anim_start = ::GetTickCount64();
            ::SetTimer(g.hwnd, ANIM_TIMER, 10, nullptr);
        }
        Place(true);
    }

    void Refresh()
    {
        RecordHistories();
        if (!IsVisible())
            return;
        g_sensors_wanted_until.store(::GetTickCount64() + SENSOR_LINGER_MS);
        const bool light = SystemUsesLight();
        if (light != g.light)
        {
            g.light = light;
            ApplyAppearance();
        }
        g.content = Build();
        Place(false);
    }

    void Hide()
    {
        if (g.hwnd != nullptr && ::IsWindowVisible(g.hwnd))
        {
            ::ShowWindow(g.hwnd, SW_HIDE);
            g.animating = false;
            ::KillTimer(g.hwnd, ANIM_TIMER);
        }
    }

    bool IsVisible()
    {
        return g.hwnd != nullptr && ::IsWindowVisible(g.hwnd);
    }

    bool RenderToFile(Kind kind, DetailDevice device, bool light, UINT dpi, const std::wstring& path)
    {
        g.kind = kind;
        g.device = device;
        g.click_hint = (kind == Kind::Device);
        g.light = light;
        const Content content = Build();
        const float s = static_cast<float>(dpi) / 96.f;
        const UINT cx = static_cast<UINT>(std::ceil(W_DIP * s)), cy = static_cast<UINT>(std::ceil(ContentHeight(content) * s));
        IWICImagingFactory* wic = CWICFactory::GetWIC();
        ID2D1Factory* factory = CD2D1Support::GetFactory();
        if (wic == nullptr || factory == nullptr)
            return false;
        ComPtr<IWICBitmap> bitmap;
        if (FAILED(wic->CreateBitmap(cx, cy, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap)))
            return false;
        ComPtr<ID2D1RenderTarget> rt;
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), static_cast<float>(dpi), static_cast<float>(dpi));
        if (FAILED(factory->CreateWicBitmapRenderTarget(bitmap.Get(), props, &rt)))
            return false;
        const DetailFly::Palette pal = DetailFly::GetPalette(light);
        rt->BeginDraw();
        rt->Clear(Color(pal.background));
        Draw(rt.Get(), content, pal, light, W_DIP, 1.f, 0.f);
        ComPtr<ID2D1SolidColorBrush> border;       // the DWM border
        rt->CreateSolidColorBrush(Color(pal.border), &border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, cx / s - 0.5f, cy / s - 0.5f), 8.f, 8.f), border.Get(), 1.f);
        if (FAILED(rt->EndDraw()))
            return false;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        if (FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
            FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
            FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) || FAILED(frame->WriteSource(bitmap.Get(), nullptr)) ||
            FAILED(frame->Commit()) || FAILED(encoder->Commit()))
            return false;
        return true;
    }
}
