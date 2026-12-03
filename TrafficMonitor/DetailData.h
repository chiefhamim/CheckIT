// DetailData.h: data layer for the taskbar ring flyouts (CPU, GPU, RAM, board, network details).
//
// RELATED DATA LAYERS (same rules: copies, any thread, no waiting)
//   UsageHistory.h   daily / weekly / monthly / yearly network usage from history_traffic.dat + the live "today"
//                    counter, chart arrays, and the TrafficMonitor history import (CUsageHistory).
//   ReadingsLog.h    the optional CSV logger of readings ([logging] in config.ini, CReadingsLogger).
//   DetailFormat.h   formatting shared by the flyouts and the plain-text "Copy report" (bytes, speeds, temperatures
//                    in the user's unit, dates), and BuildDetailReport(device).
//
// THREADS
//   - The monitor tick runs on the monitor worker thread (CTrafficMonitorDlg::MonitorThreadCallback ->
//     DoMonitorAcquisition). That thread, and only that thread, calls IsSensorSnapshotWanted() and
//     OnMonitorTick(). DoMonitorAcquisition then SendMessage()s WM_MONITOR_INFO_UPDATED to the main window,
//     so a UI that refreshes on that message (or on its own timer) always sees the data of a finished tick.
//   - Everything else in CDetailData is safe from any thread. The UI thread normally calls SetFlyoutOpen()
//     when a flyout opens/closes and the Get*() functions to read the data. The getters return copies made
//     under an internal lock that is only held for the copy, so they never wait for WMI, LHM or a tick.
//   - Static information (names, caches, BIOS, driver versions, memory modules...) is gathered once by a
//     background thread started with the first tick. WMI and SetupAPI are never used on the UI thread or the
//     monitor thread. IsStaticInfoReady() tells when it is in (normally within a second of start-up).
//
// VALIDITY
//   Every reading is a DetailValue (value + valid). A field that is not valid has no source on this PC,
//   in this build, or at this moment: hide its row instead of showing 0. Lists (thread loads, fans,
//   temperatures, processes, adapters, addresses) are simply empty when there is nothing to show.
//   "LHM" below = LibreHardwareMonitor sensor snapshot: full build only, and only while a CPU/GPU/RAM/BOARD/FAN/
//   SENSOR flyout is open (see COST). Not elevated (PawnIO closed, GetDriverState() == NotAccessible): no CPU
//   temperatures / voltages / power, no board sensors, no DIMM temperatures; GPU sensors still work.
//
// UNITS
//   Bytes are bytes (DetailBytes), speeds are bytes/s unless the name says _bps (bits per second), clocks are MHz
//   unless the name says _ghz, temperatures are always degrees Celsius (convert for display with DetailFormat.h,
//   which honours [general] temperature_unit), power W, voltage V, fans RPM, percentages 0-100.
//
// COST
//   Always (every tick, cheap): 60 s histories, today's peaks, per-thread CPU load (one NtQuerySystemInformation),
//     GlobalMemoryStatusEx, system uptime, session traffic totals.
//   Once (static-information thread): registry CPU/BIOS/system strings, GetLogicalProcessorInformationEx (cores,
//     caches, packages), DXGI adapters, SetupAPI GPU driver version/date, WMI Win32_PhysicalMemory / Win32_BaseBoard /
//     Win32_Processor / Win32_BIOS.
//   Only while a flyout is open (SetFlyoutOpen):
//     CPU or RAM: process list (NtQuerySystemInformation(SystemProcessInformation)) for the top processes,
//                 GetPerformanceInfo (process / thread / handle counts, kernel pools, commit).
//     CPU, GPU, RAM or BOARD: the LibreHardwareMonitor sensor snapshot (full build only).
//     RAM: memory composition (PDH memory list counters), page file usage (NtQuerySystemInformation).
//     GPU: PCIe link state (CM_Get_DevNode_PropertyW, every 5 s).
//     NET: adapter details (GetAdaptersAddresses every 5 s, GetIfEntry2 every tick), Wi-Fi connection
//          (wlanapi.dll, loaded on first use, queried every 5 s).

#pragma once
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <atomic>

namespace OpenHardwareMonitorApi
{
    struct SensorSnapshot;
}

// A reading that may be missing. Hide the field when !valid.
template <class T>
struct DetailValue
{
    T value{};
    bool valid{};

    void Set(const T& v) { value = v; valid = true; }
    void Reset() { value = T{}; valid = false; }
    explicit operator bool() const { return valid; }
};

using DetailFloat = DetailValue<float>;
using DetailInt = DetailValue<int>;
using DetailBytes = DetailValue<unsigned long long>;
using DetailText = DetailValue<std::wstring>;
using DetailBool = DetailValue<bool>;

// Highest value since local midnight (kept in memory only; it restarts with the program and resets at 00:00).
struct DetailPeak
{
    float value{};
    bool valid{};       // false until the first valid sample of the day
    int hour{ -1 };     // local time of the peak
    int minute{ -1 };
};

// 60 seconds of samples, one per monitor tick.
struct DetailHistory
{
    static constexpr float GAP = -1.0f;     // a sample with no reading (draw a gap); every real sample is >= 0
    static bool IsGap(float value) { return value < 0.0f; }

    std::vector<float> values;      // oldest first, newest last; values.size() <= capacity
    int interval_ms{ 1000 };        // time between two samples (the monitor interval)
    int capacity{ 60 };             // number of samples that cover 60 s (60000 / interval_ms)
};

// A named sensor reading (temperatures, fans, voltages, clocks, loads, powers, DIMM temperatures).
struct DetailSensorValue
{
    std::wstring name;          // label to show, e.g. "System", "CPU Fan #1", "CPU core", "+12V", "DIMM #2", "Core #3"
    std::wstring source_name;   // the LHM sensor name it came from (same as name unless it was renamed)
    float value{};              // in the unit of the list it is in (see the list's comment)
    DetailFloat min;            // lowest/highest value LHM has seen since the sensor was created
    DetailFloat max;
    bool key{};                 // BoardDetail::all_voltages: one of the key voltages (also listed in BoardDetail::voltages)
    DetailFloat percent;        // fans only: the duty %, from the LHM "Control" sensor of the same fan, if it has one
};

struct DetailProcess
{
    std::wstring name;          // display name: the exe's FileDescription ("Google Chrome"), or the exe name without .exe
    std::wstring exe_name;      // "chrome.exe" (or the kernel's name for System, Registry, Memory Compression...)
    std::wstring image_path;    // "C:\Program Files\...\chrome.exe" (empty when the process could not be opened)
    unsigned long pid{};        // the largest instance (by the value the list is sorted by)
    int instance_count{};       // processes with this exe name, summed into this entry
    float cpu_percent{};        // share of all logical processors, 0-100 (the sum over the instances)
    unsigned long long private_bytes{};     // private working set, bytes (Task Manager "Memory"; the sum over the instances)
    int thread_count{};         // threads (the sum over the instances)
    unsigned long handle_count{};           // handles (the sum over the instances)
    unsigned long long working_set{};       // full working set (private + shared), bytes (the sum over the instances)
    unsigned long long commit_bytes{};      // private commit (Task Manager "Commit size"), bytes (the sum over the instances)
};

// One cache level, over the whole processor (GetLogicalProcessorInformationEx(RelationCache)).
struct DetailCache
{
    unsigned long long size{};  // bytes of one instance ("1 MB" per core for L2); the largest one if they differ
    unsigned long long total{}; // bytes, all instances together
    int instances{};            // how many there are (L2: one per core; L3: one per CCD/CCX or one per die)
    bool uniform{ true };       // false: the instances differ in size (hybrid CPUs: P-cores and E-cores)
    int associativity{};        // ways of the largest instance, 0 = unknown, 0xFF = fully associative
    int line_size{};            // bytes
};

struct CpuDetail
{
    // ---- identity (static thread) ----
    DetailText name;            // "AMD Ryzen 5 9600X" (registry ProcessorNameString, cleaned; LHM CPU name as a fallback)
    DetailText full_name;       // the unmodified ProcessorNameString / LHM name
    DetailText vendor;          // "AMD", "Intel", "Qualcomm"... (registry VendorIdentifier, mapped; the raw id if unknown)
    DetailText architecture;    // "x64", "ARM64", "x86" (GetNativeSystemInfo)
    DetailText identifier;      // "AMD64 Family 26 Model 68 Stepping 0" (registry Identifier)
    DetailText socket;          // "AM5", "LGA1700" (WMI Win32_Processor.SocketDesignation; laptops often report "FP8" or "U3E1")
    DetailInt packages;         // physical processors (sockets in use), normally 1
    DetailInt cores;            // physical cores (GetLogicalProcessorInformationEx)
    DetailInt threads;          // logical processors
    DetailFloat base_clock_mhz; // nominal clock (registry "~MHz" of processor 0; WMI MaxClockSpeed as a fallback)
    DetailValue<DetailCache> l1_data_cache;         // per core
    DetailValue<DetailCache> l1_instruction_cache;  // per core
    DetailValue<DetailCache> l2_cache;
    DetailValue<DetailCache> l3_cache;

    // ---- live, every tick ----
    DetailFloat usage;          // %, the value the taskbar shows (theApp.m_cpu_usage)
    DetailFloat temperature;    // degrees C, the sensor chosen in the settings (theApp.m_cpu_temperature); LHM preferred sensor otherwise
    DetailFloat clock_ghz;      // GHz (theApp.m_cpu_freq: PDH, or LHM)
    std::vector<float> thread_loads;    // %, one per logical processor; empty if unknown
    bool thread_loads_from_lhm{};       // true: LHM "CPU Core #n Thread #m"; false: NtQuerySystemInformation
    DetailValue<unsigned long long> uptime_seconds;     // time since Windows started (GetTickCount64)

    // ---- CPU or RAM flyout open (GetPerformanceInfo) ----
    DetailInt process_count;    // processes running
    DetailInt thread_count;     // threads, all processes
    DetailInt handle_count;     // handles, all processes

    // ---- CPU flyout open ----
    std::vector<DetailProcess> top_processes;   // up to 10, by cpu_percent (first values one tick after opening)

    // ---- LHM (full build, snapshot) ----
    // Powers and voltages need the PawnIO driver: without it (GetDriverState() NotInstalled / NotAccessible) they stay
    // invalid / empty, because LHM then reports 0 W and a fixed VID. Clocks and temperatures follow what LHM reads.
    DetailFloat package_power;  // W, LHM CPU Power "Package" / "CPU Package" (needs PawnIO)
    DetailFloat cores_power;    // W, "Core (SVI3 TFN)" / "Core (SVI2 TFN)" / "CPU Cores" / "Cores", else the sum of "Core #n (SMU)"
    DetailFloat soc_power;      // W, "SoC (SVI3 TFN)" / "SoC (SVI2 TFN)" / "SoC" (AMD); Intel has no SoC rail ("CPU Graphics" is in powers)
    DetailFloat core_voltage;   // V, "Core (SVI3 TFN)" / "Core (SVI2 TFN)" / "CPU Core" / "Core VID", else the average "Core #n VID"
    DetailFloat bus_clock_mhz;  // MHz, LHM "Bus Speed"
    DetailFloat max_clock_seen_mhz;     // MHz, the highest per-core clock LHM has seen since it started (the boost clock reached)
    std::vector<DetailSensorValue> core_clocks;     // MHz, one per physical core in core order ("Core #1"...; Intel "CPU Core #1")
    std::vector<DetailSensorValue> temperatures;    // degrees C, every CPU temperature LHM has: "Core (Tctl/Tdie)", "CCD1 (Tdie)",
                                                    // "CCDs Max (Tdie)" (AMD), "CPU Package", "CPU Core #1", "Core Max" (Intel)...
    std::vector<DetailSensorValue> voltages;        // V, every CPU voltage ("Core (SVI3 TFN)", "SoC (SVI3 TFN)", "Core #1 VID"...)
    std::vector<DetailSensorValue> powers;          // W, every CPU power ("Package", "Core #1 (SMU)", "CPU Graphics"...)

    // ---- histories / peaks (every tick) ----
    DetailHistory usage_history;
    DetailPeak peak_usage;
    DetailPeak peak_temperature;
};

struct GpuDetail
{
    // ---- identity (static thread) ----
    DetailText name;            // LHM GPU name, or the DXGI adapter description (lite)
    DetailText vendor;          // "NVIDIA", "AMD", "Intel" (DXGI VendorId)
    DetailText driver_version;  // "32.0.15.7680": SetupAPI DEVPKEY_Device_DriverVersion; DXGI UMD version as a fallback
    DetailText driver_version_vendor;   // the version as the vendor shows it: NVIDIA "576.80"; not valid for other vendors
    DetailText driver_date;     // "2025-06-12" (ISO 8601, DEVPKEY_Device_DriverDate)
    DetailBytes vram_total;     // bytes: DXGI DedicatedVideoMemory, or LHM "GPU Memory Total"
    DetailBytes shared_memory_total;    // bytes, DXGI SharedSystemMemory (system RAM the GPU may borrow)
    DetailInt pcie_max_gen;     // PCIe generation the link supports (1..6) (SetupAPI DEVPKEY_PciDevice_MaxLinkSpeed)
    DetailInt pcie_max_width;   // lanes the link supports (x16)
    bool integrated{};          // DXGI: no dedicated memory beyond 512 MB and shared memory (an iGPU); a hint only

    // ---- live, every tick ----
    DetailFloat usage;          // %, the value the taskbar shows (theApp.m_gpu_usage); LHM "GPU Core" load otherwise
    DetailFloat temperature;    // degrees C, LHM "GPU Core" temperature (theApp.m_gpu_temperature)

    // ---- GPU flyout open ----
    DetailInt pcie_current_gen; // current PCIe generation (drops to 1 at idle on most cards), every 5 s
    DetailInt pcie_current_width;

    // ---- LHM (full build, snapshot) ----
    DetailFloat hot_spot;       // degrees C, LHM "GPU Hot Spot"
    DetailFloat memory_junction;    // degrees C, LHM "GPU Memory Junction" (GDDR6X/GDDR7 cards)
    DetailFloat power;          // W, LHM "GPU Package" / "GPU Power" / "GPU Board Power"
    DetailFloat power_limit;    // W, an LHM power sensor named "... Limit" (few drivers report one)
    DetailBytes vram_used;      // bytes, LHM "GPU Memory Used" (or "D3D Dedicated Memory Used")
    DetailFloat vram_used_percent;  // vram_used / total (the LHM total if it has one, else vram_total)
    DetailBytes shared_memory_used; // bytes, LHM "D3D Shared Memory Used"
    DetailFloat core_clock_mhz;     // LHM Clock "GPU Core"
    DetailFloat memory_clock_mhz;   // LHM Clock "GPU Memory"
    DetailFloat fan_rpm;        // highest LHM "GPU Fan" reading; 0 is valid (fans stopped at idle)
    DetailFloat fan_percent;    // highest LHM Control "GPU Fan" duty %
    DetailFloat load_3d;        // %, LHM "D3D 3D" (the highest instance)
    DetailFloat load_copy;      // %, LHM "D3D Copy"
    DetailFloat load_video_decode;  // %, LHM "D3D Video Decode"
    DetailFloat load_video_encode;  // %, LHM "D3D Video Encode"
    DetailFloat load_memory_controller; // %, LHM "GPU Memory Controller"
    DetailFloat load_video_engine;  // %, LHM "GPU Video Engine" (NVIDIA NVENC/NVDEC)
    DetailFloat load_bus;       // %, LHM "GPU Bus" (PCIe bus load)
    DetailBytes pcie_rx;        // bytes/s, LHM Throughput "GPU PCIe Rx"
    DetailBytes pcie_tx;        // bytes/s, LHM Throughput "GPU PCIe Tx"
    std::vector<DetailSensorValue> fans;            // RPM in value, duty % in percent (when the fan has a Control sensor)
    std::vector<DetailSensorValue> temperatures;    // degrees C, every GPU temperature
    std::vector<DetailSensorValue> clocks;          // MHz, every GPU clock
    std::vector<DetailSensorValue> loads;           // %, every GPU load (including each D3D engine)
    std::vector<DetailSensorValue> powers;          // W, every GPU power

    // ---- histories / peaks (every tick) ----
    DetailHistory usage_history;
    DetailPeak peak_usage;
    DetailPeak peak_temperature;
};

struct DetailMemoryModule
{
    std::wstring locator;           // "DIMMA2" (Win32_PhysicalMemory.DeviceLocator)
    std::wstring bank;              // "P0 CHANNEL A" (Win32_PhysicalMemory.BankLabel), may be empty
    std::wstring manufacturer;      // as reported; often "Unknown"
    std::wstring part_number;       // "UD5-6000" (trimmed)
    unsigned long long capacity{};  // bytes
    int speed_mts{};                // rated speed, MT/s (0 if unknown)
    int configured_speed_mts{};     // configured speed, MT/s (0 if unknown)
    int smbios_type{};              // SMBIOSMemoryType: 26 DDR4, 34 DDR5, ...
    float configured_voltage{};     // V (Win32_PhysicalMemory.ConfiguredVoltage, mV / 1000), 0 if unknown
};

struct RamDetail
{
    // ---- identity (static thread) ----
    DetailText description;         // "T-FORCE DDR5-6000 · 2 × 16 GB"
    DetailText brand;               // "T-FORCE": WMI manufacturer, else a part-number hint, else the LHM DIMM name
    DetailText memory_type;         // "DDR5"
    DetailInt configured_speed_mts; // 6000
    DetailInt module_count;         // 2
    DetailBytes module_size;        // 16 GiB, only if every module has the same size
    std::vector<DetailMemoryModule> modules;
    DetailBytes installed;          // GetPhysicallyInstalledSystemMemory (what the modules add up to)
    DetailBytes hardware_reserved;  // installed - total (firmware, iGPU carve-out)

    // ---- live, every tick ----
    DetailBytes total;              // GlobalMemoryStatusEx ullTotalPhys (usable)
    DetailBytes used;               // total - available
    DetailBytes available;          // GlobalMemoryStatusEx ullAvailPhys (standby + free)
    DetailFloat used_percent;       // used / total * 100

    // ---- RAM flyout open ----
    DetailBytes committed;          // GetPerformanceInfo CommitTotal
    DetailBytes commit_limit;       // GetPerformanceInfo CommitLimit
    DetailBytes cached;             // standby + modified lists (PDH), like Task Manager's "Cached"
    // Task Manager's "Memory composition" bar: in_use + modified + standby + free = total
    DetailBytes in_use;             // total - available - modified
    DetailBytes modified;           // PDH \Memory\Modified Page List Bytes
    DetailBytes standby;            // PDH \Memory\Standby Cache Core + Normal Priority + Reserve Bytes
    DetailBytes free;               // PDH \Memory\Free & Zero Page List Bytes
    DetailBytes compressed;         // working set of the "Memory Compression" process (close to Task Manager's "compressed")
    DetailBytes paged_pool;         // GetPerformanceInfo KernelPaged
    DetailBytes non_paged_pool;     // GetPerformanceInfo KernelNonpaged
    DetailBytes page_file_total;    // all page files, bytes (NtQuerySystemInformation SystemPageFileInformation)
    DetailBytes page_file_used;
    DetailBytes page_file_peak;
    DetailInt page_file_count;      // number of page files (0 is valid: no page file)
    std::vector<DetailProcess> top_processes;   // up to 10, by private_bytes (private working set)

    // ---- LHM ----
    std::vector<DetailSensorValue> dimm_temperatures;  // degrees C, one per module that reports one

    // ---- histories / peaks (every tick) ----
    DetailHistory usage_history;    // % used
    DetailPeak peak_usage;          // % used
    DetailPeak peak_temperature;    // hottest DIMM (theApp.m_memory_temperature)
};

// A volume (drive letter) on a physical drive
struct DetailVolume
{
    std::wstring root;              // "C:"
    std::wstring label;             // "Windows" (may be empty)
    unsigned long long total{};     // bytes
    unsigned long long free{};      // bytes available to the user
};

// A connected physical drive: Windows storage queries (no admin needed) plus the sensor library's storage readings
struct DetailDrive
{
    int number{ -1 };               // \\.\PhysicalDriveN
    std::wstring model;             // "Samsung SSD 980 PRO 1TB"
    std::wstring bus;               // "NVMe", "SATA", "USB", ...
    bool media_known{};
    bool ssd{};
    bool removable{};
    unsigned long long size{};      // bytes
    std::vector<DetailVolume> volumes;
    DetailFloat temperature;        // degrees C (LHM)
    DetailFloat life;               // % remaining life (LHM: 100 - "Percentage Used", or "Remaining Life")
    DetailFloat read_rate;          // B/s (LHM)
    DetailFloat write_rate;         // B/s (LHM)
    DetailFloat activity;           // % total activity (LHM)
};

struct BoardDetail
{
    // ---- identity (static thread) ----
    DetailText name;                // "MSI B850M GAMING PLUS WIFI (MS-7E66)": LHM motherboard name, else vendor + Win32_BaseBoard product
    DetailText manufacturer;        // "Micro-Star International Co., Ltd." (registry BaseBoardManufacturer / Win32_BaseBoard)
    DetailText product;             // "B850M GAMING PLUS WIFI (MS-7E66)"
    DetailText version;             // board revision "1.0" (registry BaseBoardVersion / Win32_BaseBoard.Version)
    DetailText system_manufacturer; // "Micro-Star International Co., Ltd." / "LENOVO" (registry SystemManufacturer)
    DetailText system_product;      // "MS-7E66" / "21K5CTO1WW" (registry SystemProductName)
    DetailText bios_vendor;         // "American Megatrends International, LLC." (registry BIOSVendor / Win32_BIOS)
    DetailText bios_version;        // "1.A60" (registry BIOSVersion / Win32_BIOS.SMBIOSBIOSVersion)
    DetailText bios_date;           // "2025-06-04" (ISO 8601, registry BIOSReleaseDate / Win32_BIOS.ReleaseDate)

    // ---- live ----
    DetailFloat temperature;        // degrees C, the value the taskbar shows (theApp.m_main_board_temperature)

    // ---- LHM ----
    DetailText chip;                // SuperIO chip, e.g. "Nuvoton NCT6687D"
    std::vector<DetailSensorValue> temperatures;    // degrees C, SuperIO / EC temperatures (named channels; 0 < t < 125)
    std::vector<DetailSensorValue> fans;            // RPM, duty % in percent; 0-RPM headers left out unless no fan spins (then the first one)
    std::vector<DetailSensorValue> voltages;        // key voltages, in this order when present, named by their key label:
                                                    // "CPU core", "CPU SoC", "DRAM", "+12V", "+5V", "+3.3V"
    std::vector<DetailSensorValue> all_voltages;    // V, every voltage channel with a value (LHM order, LHM names);
                                                    // key = true on the channels that are also in 'voltages'

    DetailPeak peak_temperature;

    // ---- drives (GetBoard: Windows storage queries every few seconds, merged with the LHM storage items) ----
    std::vector<DetailDrive> drives;
    std::vector<DetailDrive> storage_sensors;   // LHM storage items (model + readings), matched to 'drives' by model
};

enum class DetailAdapterKind { Ethernet, WiFi, Virtual, Other };

// The Wi-Fi connection of an adapter (wlanapi). Every field may be missing on its own: since Windows 11 24H2 the
// SSID / BSSID need the location permission for desktop apps (Settings > Privacy > Location); the rest still works.
struct DetailWifi
{
    DetailText ssid;                // network name
    DetailText bssid;               // access point MAC "AA:BB:CC:DD:EE:FF"
    DetailText profile;             // the Windows profile name (usually the SSID)
    DetailInt signal_percent;       // 0-100 (wlanSignalQuality)
    DetailInt rssi_dbm;             // dBm of the connected access point (BSS list)
    DetailInt channel;              // 1-233
    DetailInt frequency_mhz;        // centre frequency, e.g. 5180
    DetailText band;                // "2.4 GHz", "5 GHz", "6 GHz" (from the frequency, else the channel)
    DetailText phy;                 // "802.11ax (Wi-Fi 6)", "802.11be (Wi-Fi 7)"...
    DetailText security;            // "WPA3-Personal", "WPA2-Personal", "Open"...
    DetailBytes rx_rate_bps;        // link rate, bits per second
    DetailBytes tx_rate_bps;
};

struct DetailAdapter
{
    unsigned long long luid{};      // NET_LUID.Value
    std::wstring friendly_name;     // "Ethernet"
    std::wstring description;       // "Realtek PCIe 5GbE Family Controller"
    std::wstring guid;              // "{4D36E972-...}" (IP_ADAPTER_ADDRESSES.AdapterName)
    DetailAdapterKind kind{ DetailAdapterKind::Other };
    DetailInt if_index;             // IPv4 interface index (route print / netsh)
    DetailText media_type;          // "Ethernet", "Wi-Fi", "Tunnel", "PPP", "Mobile broadband"... (IfType)
    DetailText mac;                 // "AA-BB-CC-DD-EE-FF" (as ipconfig shows it)
    DetailText ipv4;                // first unicast IPv4 (link-local 169.254.x.x only if there is no other)
    DetailInt ipv4_prefix;          // prefix length of 'ipv4' (24)
    DetailText subnet_mask;         // "255.255.255.0" (from the prefix)
    std::vector<std::wstring> ipv4_addresses;   // every unicast IPv4 with its prefix: "192.168.0.10/24"
    std::vector<std::wstring> ipv6_addresses;   // global / unique-local IPv6 with prefix: "2001:db8::10/64" (temporary ones too)
    DetailText ipv6_link_local;     // "fe80::1c2b:3a4d:5e6f:7081" (no zone id)
    std::vector<std::wstring> gateways;         // default gateways, IPv4 first ("192.168.0.1", "fe80::1")
    std::vector<std::wstring> dns_servers;      // in the order Windows uses them
    DetailText dns_suffix;          // connection-specific DNS suffix ("lan")
    DetailBool dhcp_enabled;        // IPv4 DHCP
    DetailText dhcp_server;         // "192.168.0.1" (valid only with DHCP)
    DetailInt mtu;                  // bytes
    DetailBytes receive_link_bps;   // bits per second (GetIfEntry2, else IP_ADAPTER_ADDRESSES)
    DetailBytes transmit_link_bps;
    DetailBytes bytes_received;     // since the interface came up (usually since boot), GetIfEntry2 InOctets
    DetailBytes bytes_sent;         // GetIfEntry2 OutOctets
    DetailValue<DetailWifi> wifi;   // Wi-Fi adapters that are connected (every 5 s)
};

struct NetDetail
{
    DetailBytes up_speed;           // bytes/s (theApp.m_out_speed)
    DetailBytes down_speed;         // bytes/s (theApp.m_in_speed)
    DetailBytes today_up;           // bytes since local midnight (theApp.m_today_up_traffic, the app's own counter)
    DetailBytes today_down;
    DetailBytes session_up;         // bytes since CheckIT started (the same counter, summed over the days)
    DetailBytes session_down;
    DetailValue<unsigned long long> session_seconds;    // seconds since CheckIT's first tick
    DetailHistory up_history;       // bytes/s
    DetailHistory down_history;     // bytes/s
    DetailPeak peak_up;             // bytes/s
    DetailPeak peak_down;           // bytes/s
    bool all_connections{};         // the app sums all adapters ("select all"); adapter is then the default-route adapter
    DetailValue<DetailAdapter> adapter;         // the monitored adapter (NET flyout open only)
    std::vector<DetailAdapter> other_adapters;  // other adapters that are up, loopback excluded (NET flyout open only)
    // Daily / weekly / monthly usage: UsageHistory.h (CUsageHistory::Instance().GetSummary()).
};

// FAN and SENSOR: the flyouts of the ring model's FAN / SENSOR groups (their data comes from CRingEngine, CheckitRings.h;
// while one is open the sensor snapshot is taken, so the fan list has every fan)
// DISK: the drives (model, SSD / HDD, size, temperature, health, read / write, volumes), from GetBoard().drives
enum class DetailDevice { CPU, GPU, RAM, BOARD, NET, FAN, SENSOR, DISK };

// Where the LibreHardwareMonitor based fields stand.
enum class DetailSensorState
{
    NotInBuild,     // lite build: no LHM, those fields are never valid
    NotRunning,     // LHM is not loaded (all hardware monitoring is off in the settings, or it failed to start)
    Idle,           // no CPU/GPU/RAM/BOARD flyout is open, so no snapshot is taken
    Waiting,        // a flyout is open, the first snapshot is not in yet (normally one tick)
    Ready,          // the fields come from a snapshot of the last tick
};

// The PawnIO driver LibreHardwareMonitor needs for CPU temperature / power, mainboard sensors and DIMM temperatures:
// why those fields are missing while the GPU ones are there.
enum class DetailDriverState
{
    Unknown,        // not checked yet, or the lite build
    Available,
    NotInstalled,   // PawnIO is not installed
    NotAccessible,  // installed, but it could not be opened (CheckIT is not running as administrator)
};

class CDetailData
{
public:
    static CDetailData& Instance();

    // ---- UI side: any thread -------------------------------------------------------------------------

    // A flyout opened or closed. Turns on the extra sampling listed under COST for that device.
    // Several devices may be open at once; close each one you opened.
    void SetFlyoutOpen(DetailDevice device, bool open);
    bool IsFlyoutOpen(DetailDevice device) const;

    // Copies of the latest data (as of the last finished monitor tick).
    CpuDetail GetCpu() const;
    GpuDetail GetGpu() const;
    // The video memory counter of the taskbar item (PDH): shown when the sensors give none (percent < 0: no reading)
    void SetPdhVram(unsigned long long used, unsigned long long total, int percent);
    RamDetail GetRam() const;
    BoardDetail GetBoard() const;
    NetDetail GetNet() const;

    unsigned long long GetTickSequence() const;     // +1 per finished tick: compare to know whether anything changed
    DetailSensorState GetSensorState() const;
    DetailDriverState GetDriverState() const;
    bool IsStaticInfoReady() const;                // names/modules gathered (normally within a second of start-up)

    // ---- Monitor side: monitor thread only -----------------------------------------------------------

    struct TickInput
    {
        int monitor_interval_ms{ 1000 };
        int cpu_usage{ -1 };            // %, <0 unknown
        float cpu_freq_ghz{ -1 };       // <=0 unknown
        float cpu_temperature{ -1 };    // <=0 unknown
        int gpu_usage{ -1 };
        float gpu_temperature{ -1 };
        float board_temperature{ -1 };
        float memory_temperature{ -1 };
        unsigned long long in_speed{};  // bytes/s
        unsigned long long out_speed{};
        unsigned long long today_up{};  // bytes
        unsigned long long today_down{};
        bool select_all_connections{};
        unsigned long long selected_luid{};     // NET_LUID.Value of the monitored adapter, 0 if none / select all
        bool lhm_running{};                     // full build: LHM is loaded and GetHardwareInfo ran this tick
        const OpenHardwareMonitorApi::SensorSnapshot* sensors{};   // full build: the snapshot of this tick, or nullptr
    };

    // True while a CPU/GPU/RAM/BOARD flyout is open: pass it to IOpenHardwareMonitor::SetDetailSnapshotWanted().
    bool IsSensorSnapshotWanted() const;
    void OnMonitorTick(const TickInput& input);

    // Starts the static-information thread (idempotent; OnMonitorTick calls it too).
    void StartStaticInfo();
    // Blocks until the static information is in or timeout_ms passed (--dump-details only; never on the UI thread).
    bool WaitStaticInfo(unsigned int timeout_ms);
    // Today's traffic counter changed by something else than traffic (UsageHistory.h import raised it): the next tick
    // takes the new value as its base instead of counting the jump into the session totals. Any thread.
    void OnTodayCounterChanged();

    // ---- Render test only (RenderTest.cpp, --render-test): publish fake data as if a tick had produced it ----
    // Nothing is sampled and the static-information thread is never started afterwards.
    void SetTestData(const CpuDetail& cpu, const GpuDetail& gpu, const RamDetail& ram, const BoardDetail& board,
        const NetDetail& net, DetailSensorState state, DetailDriverState driver = DetailDriverState::Available);

    CDetailData(const CDetailData&) = delete;
    CDetailData& operator=(const CDetailData&) = delete;

private:
    CDetailData();
    ~CDetailData();

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
