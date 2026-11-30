// DetailFormat.h: text formatting shared by the flyouts (DetailFlyout.cpp) and the plain-text "Copy report", and the
// report builder itself. Units follow the app's settings: temperatures in [general] temperature_unit (°C / °F),
// network speeds in the taskbar's byte/bit unit. Sizes are 1024-based like Task Manager ("16.0 GB").
// Every function is safe from any thread (they read settings the UI thread writes; a half-updated unit is harmless).

#pragma once
#include <string>
#include "DetailData.h"

struct UsageTotals;
struct UsageSummary;

namespace DetailFormat
{
    std::wstring Fmt(const wchar_t* format, ...);           // swprintf into a std::wstring (up to 512 characters)

    std::wstring Percent(float value, int decimals = 0);    // "42%", "4.2%"
    float ToDisplayTemperature(float celsius);              // in the user's unit
    const wchar_t* TemperatureUnit();                       // L"°C" / L"°F"
    std::wstring Temperature(float celsius, int decimals = 0);  // "52 °C" / "126 °F"
    std::wstring Power(float watts);                        // "4.2 W" below 10 W, "45 W" from 10 W
    std::wstring Voltage(float volts);                      // "1.236 V" (3 decimals below 10 V, 2 from 10 V)
    std::wstring ClockMhz(float mhz);                       // "5,412 MHz"
    std::wstring ClockGhz(float ghz);                       // "4.85 GHz"
    std::wstring Rpm(float rpm);                            // "1,040 RPM"
    std::wstring GroupDigits(unsigned long long number);    // "1,048,576"

    // 1024-based: "512 MB", "5.2 GB", "16.0 GB"; force_unit 0..4 = B, KB, MB, GB, TB
    std::wstring Bytes(unsigned long long bytes, int force_unit = -1, bool with_unit = true);
    int BytesUnit(unsigned long long bytes);
    std::wstring BytesPair(unsigned long long used, unsigned long long total);  // "5.2 / 16.0 GB"
    std::wstring Speed(unsigned long long bytes_per_second);    // taskbar unit family: "1.56 MB/s" or "12.5 Mb/s"
    std::wstring LinkSpeed(unsigned long long bits_per_second); // "1 Gbps", "2.5 Gbps", "866.7 Mbps"

    // Reports ("Copy report", "All readings as text") leave out the MAC address, the global IPv6 addresses, the Wi-Fi name
    // (SSID, profile) and the access point (BSSID, which can locate a home) unless this is on: Copy menu, "Include
    // network identifiers in reports", for this session. Copying one value (Copy > MAC address) is explicit and unaffected.
    bool IncludeNetworkIdentifiers();
    void SetIncludeNetworkIdentifiers(bool include);
    std::wstring Duration(unsigned long long seconds);      // "3 d 4 h", "4 h 12 min", "12 min 5 s"
    std::wstring Cache(const DetailCache& cache);           // "6 × 1 MB (6 MB)", "32 MB"; non-uniform: "12 MB total (8 instances)"
    std::wstring Pcie(int generation, int width);           // "PCIe 5.0 x8"
    std::wstring AdapterKind(DetailAdapterKind kind);       // "Ethernet", "Wi-Fi", "Virtual", "Other"
    std::wstring UsageTotalsText(const UsageTotals& totals);    // "12.4 GB (▲ 1.2 GB, ▼ 11.2 GB)"
    std::wstring NowText();                                 // local "2026-11-27 14:03:05" (the time in [general] time_format)
    // A clock time in [general] time_format: Windows' short time format (0), "2:05 PM" (1) or "14:05" (2);
    // second >= 0 adds the seconds ("2:05:09 PM", "14:05:09")
    std::wstring ClockTime(int hour, int minute, int second = -1);
}

// The plain-text report of one device (every field that is valid, labelled, with units, the time and the CheckIT
// version), with CRLF line ends: what "Copy report" puts on the clipboard. NET includes the usage summary
// (UsageHistory.h); FAN and SENSOR list the ring engine's fans / sensor catalog. Reads CDetailData's current copies.
// net_app_range: NET's TOP APPS period (0 today, 1 this week, 2 this month; -1: all three).
std::wstring BuildDetailReport(DetailDevice device, int net_app_range = -1);

// Every device in one report (--dump-details, "Copy all").
std::wstring BuildFullReport();

// BuildDetailReport + clipboard. UI thread (the clipboard belongs to a window).
bool CopyDetailReport(DetailDevice device, int net_app_range = -1);
