// CheckitRings.h: the CheckIT ring model engine: the configurable groups ("rings") of the modern taskbar styles,
// FAN rings, rings fed by any sensor, the sensor catalog and the temperature unit. The settings page uses this API.
//
// MODEL (CommonData.h: RingKind, RingGroupConfig, RingSettings)
//   An ordered list of groups. Built-in kinds (CPU, GPU, RAM, BOARD, NET, DISK, TODAY) show the displayed taskbar items
//   of their device (tbar_display_item), as before; the group adds label, colour, value sources, range, decimals and
//   reactive colours on top. FAN and SENSOR groups have no taskbar item of their own: they are drawn only by the modern
//   styles (Tiles, Rings, Capsule), never by Classic, and only in the full build (they need LibreHardwareMonitor).
//   A built-in group is shown when it is enabled AND at least one of its items is displayed.
//
// INI ([rings] in config.ini; strings written in quotes)
//   version = 1
//   count = N                  number of groups. Absent: no list, the groups are derived from item_order /
//                              tbar_display_item every time (identical to the layout before the ring model)
//   gK_kind = cpu|gpu|ram|board|net|disk|today|fan|sensor
//   gK_enabled = true|false
//   gK_label = "..."           empty: the default label
//   gK_color = "#RRGGBB"       empty: the default colour (brand / device palette, with its light-taskbar variant)
//   gK_source = "id|id|..."    LHM sensor identifiers, '|' separated. Empty: the built-in value. FAN: the fans to
//                              show (several: the fastest), empty = every fan. SENSOR: exactly one sensor
//   gK_source2 = "..."         second line: empty = built-in, "none" = hidden, else a sensor identifier
//   gK_range = auto | "min,max"
//   gK_decimals = -1           -1: the default of the value type
//   gK_reactive = true|false   reactive colour scales (usage / temperature colours)
//   gK_fan_mode = speed|duty|none
//   gK_max_seen = 2150         FAN / SENSOR: highest value seen (auto range of the ring)
//   [general] temperature_unit = C|F   applies everywhere (taskbar, main window, tooltips, flyouts); colour scales and
//                              the temperature ring range stay in °C internally.
//   [task_bar] net_ring_full_scale is unchanged (the NET ring's full speed).
//
// MIGRATION
//   Without gK keys nothing is written and the layout takes the pre-ring-model path, so an existing config renders
//   pixel-identically. The first change through this API (SetSettings, SetGroup, AddGroup...) writes the list derived
//   by DeriveSettings(): built-in kinds ordered by their first displayed item in item_order, then the kinds with no
//   displayed item (in item order), then FAN (disabled). Once written, item_order no longer orders the modern groups.
//
// WIDTH RULE (modern styles, CTaskBarDlg::ApplyModernLayout)
//   A modern style may be round(classic width x 1.10) wide (lite build: x 1.25, CTaskBarModernLayout::WIDTH_ALLOWANCE_PERCENT);
//   beyond that its spacing is tightened (levels 1-4), and if it
//   still does not fit, Classic is used. FAN and SENSOR groups have no classic counterpart, so the classic width cannot
//   account for them: the allowance grows by the width those groups take at the same tighten level (including their
//   gap / divider). Adding groups therefore never makes the other groups fall back to Classic; tightening still applies.
//
// THREADS
//   Settings, catalog, fans and values: any thread (copies under one internal lock, held only for the copy).
//   GetWatchRequest / OnMonitorTick: the monitor thread only (CTrafficMonitorDlg::DoMonitorAcquisition).
//   Apply* / Save / Export / Import: the UI thread (they relayout the taskbar window / write config.ini).
//
// COST
//   Nothing extra runs unless a FAN / SENSOR group (or a built-in group with a sensor source) is enabled: then only those
//   sensors are read each tick (IOpenHardwareMonitor::SetSensorWatch), plus their hardware groups. The full catalog is
//   only built while SetCatalogWanted(true) (settings page open) or a FAN / SENSOR flyout is open.
#pragma once
#include "CommonData.h"
#include "DetailData.h"
#include "OpenHardwareMonitor/OpenHardwareMonitorApi.h"
#include <memory>

class CIniHelper;
using RingSensorKind = OpenHardwareMonitorApi::SensorKind;
using RingHardwareKind = OpenHardwareMonitorApi::HardwareKind;

// One sensor of the catalog
struct CatalogSensor
{
    std::wstring identifier;            // stable LHM identifier, e.g. "/lpc/nct6687d/0/fan/1"
    std::wstring name;                  // "CPU Fan", "GPU Package", "Core (Tctl/Tdie)"
    RingSensorKind type{ RingSensorKind::Other };
    RingHardwareKind hardware_type{ RingHardwareKind::Other };
    std::wstring hardware_name;         // "Nuvoton NCT6687D", "AMD Ryzen 5 9600X"
    std::wstring hardware_identifier;
    DetailFloat value;                  // LHM units (temperature °C, clock MHz, power W, fan RPM, control %, data GB...)
    DetailFloat min;                    // lowest / highest LHM has seen since the sensor was created
    DetailFloat max;
};

// Why a list (catalog, fans) is or is not there
enum class RingSensorState
{
    NotInBuild,     // lite build: no LibreHardwareMonitor
    MonitoringOff,  // LibreHardwareMonitor is not running (all hardware monitoring is off in the options, or it failed)
    Unknown,        // not scanned yet: call SetCatalogWanted(true) (or enable a FAN group) and ask again after a tick
    NotFound,       // scanned: none on this PC (fans: "No fan sensors found")
    Found,
};

struct FanInfo
{
    std::wstring identifier;            // the RPM sensor (the control sensor when the fan has no RPM sensor)
    std::wstring control_identifier;    // the duty sensor, empty if none
    std::wstring name;                  // "CPU Fan", "System Fan #1", "GPU Fan 1"
    std::wstring hardware_name;         // "Nuvoton NCT6687D", "NVIDIA GeForce RTX 5060 Ti"
    RingHardwareKind hardware_type{ RingHardwareKind::Other };
    DetailFloat rpm;
    DetailFloat duty;                   // %, fan control
    float max_rpm{};                    // highest RPM LHM has seen
    bool gpu{};
    bool idle_stop{};                   // a GPU fan at 0 RPM while the GPU is cool (zero-RPM mode)
    bool stopped{};                     // not a GPU fan, 0 RPM (stopped, or nothing connected to the header)
};

// The live value of one group (copied once per monitor tick). Built-in groups without a sensor source have no value
// here (valid false): the taskbar uses the app's own readings for them.
struct RingGroupValue
{
    bool valid{};                       // the primary value has a reading
    float value{};                      // LHM units (temperature °C)
    float percent{ -1.f };              // 0-100 position on the ring; < 0: no ring position (no reading, fan mode none)
    RingSensorKind type{ RingSensorKind::Other };
    std::wstring number;                // formatted for the taskbar: "1040", "145", "45" (temperatures in the user's unit)
    std::wstring unit;                  // "RPM", "W", "°", "%", "GHz", "V", "GB"
    std::wstring name;                  // sensor name ("CPU Fan"; several fans: the fastest one's name)
    std::wstring hardware_name;
    bool idle_stop{};                   // FAN: a GPU fan in zero-RPM mode
    int sensor_count{};                 // FAN: fans the group reads; SENSOR: 0 or 1
    // Second line: a sensor source2 of a built-in group, or the duty of a FAN group
    bool valid2{};
    float value2{};
    RingSensorKind type2{ RingSensorKind::Other };
    std::wstring text2;                 // "45°", "38 %"
    float max_seen{};                   // FAN / SENSOR: highest value seen (auto range)
    bool has_min{}, has_max{};          // the sensor's own lowest / highest since LHM started (SENSOR)
    float min{}, max{};
    DetailPeak peak;                    // FAN / SENSOR: today's peak
    DetailHistory history;              // FAN / SENSOR: 60 s (only filled by GetGroupValue(..., true))
};

class CRingEngine
{
public:
    static CRingEngine& Instance();

    // ---- Settings (UI thread for the Apply / Save calls) -------------------------------------------------------

    RingSettings GetSettings() const;                   // the effective groups (derived when not configured)
    bool IsConfigured() const;
    unsigned long long GetVersion() const;              // +1 on every change of the groups (the layout caches by it)
    int GetGroupCount() const;
    bool GetGroup(int index, RingGroupConfig& group) const;

    // Each of these applies at once and relayouts / redraws the taskbar window (live preview). Nothing is written to
    // config.ini until Save(). The first call turns a derived list into a configured one.
    void SetSettings(const RingSettings& settings);
    bool SetGroup(int index, const RingGroupConfig& group);
    int AddGroup(RingKind kind, const std::vector<std::wstring>& sources = {});    // appended, enabled; returns its index
    bool RemoveGroup(int index);
    bool MoveGroup(int from, int to);
    bool ResetGroup(int index);                         // DefaultGroup(kind); FAN / SENSOR keep their sources
    void ResetAll();                                    // forget the list: derived from the item order again (owner defaults)
    void Save();                                        // writes config.ini (theApp.SaveConfig)

    static RingGroupConfig DefaultGroup(RingKind kind); // label empty, default colour, built-in sources, auto range
    static RingSettings DeriveSettings();               // the migration (see above), from theApp.m_taskbar_data
    static const wchar_t* KindKey(RingKind kind);       // "cpu", "fan"... (ini values)
    static bool KindFromKey(const std::wstring& key, RingKind& kind);
    static COLORREF DefaultColor(RingKind kind, bool light);        // the brand / device colour (FAN: cyan #22D3EE)
    std::wstring GetDefaultLabel(int index) const;      // "CPU", "FAN", the sensor's name (short)...
    static const wchar_t* SensorLabel(RingSensorKind type);         // SENSOR default label by type: "TEMP", "PWR", "CLK"...

    // Temperature unit (applies everywhere)
    static bool IsFahrenheit();
    void SetFahrenheit(bool fahrenheit);                // applies + redraws (Save() to keep it)
    static float ToDisplayTemperature(float celsius);   // the user's unit
    static const wchar_t* TemperatureUnit();            // L"°C" / L"°F"

    // Value formatting (the taskbar's, also for the settings preview). decimals < 0: the type's default.
    // Temperatures are converted to the user's unit; units: "°", "%", "MHz"/"GHz", "W", "RPM", "V", "A", "GB", "MB"...
    static void FormatValue(RingSensorKind type, float value, int decimals, std::wstring& number, std::wstring& unit);
    static std::wstring FormatValueText(RingSensorKind type, float value, int decimals);     // number + (thin space) + unit
    static const wchar_t* SensorKindName(RingSensorKind type);      // "Temperature", "Load", "Fan"... (English, for logs)
    static CString SensorKindDisplayName(RingSensorKind type);      // the same in the user's language (language file)

    // Settings file
    void Load(const CIniHelper& ini);                   // [rings] and [general] temperature_unit (LoadConfig)
    void SaveTo(CIniHelper& ini) const;                 // (SaveConfig)
    bool ExportSettings(const std::wstring& path);      // every CheckIT setting: config.ini, saved first
    // Replaces config.ini with `path` (the old one is kept as config.ini.bak), reloads the settings and redraws.
    // Settings that need new windows (fonts, skins, the main window) take full effect after a restart: restart_needed.
    bool ImportSettings(const std::wstring& path, bool& restart_needed, std::wstring* error = nullptr);

    // ---- Sensors (any thread) -------------------------------------------------------------------------------

    // The settings page is open: take the full sensor snapshot each tick (catalog and every fan). Close it again.
    void SetCatalogWanted(bool wanted);
    bool IsCatalogWanted() const;
    // Every sensor (kind_mask: OpenHardwareMonitorApi::SensorKindBit bits; ~0u = all), in catalog order
    std::vector<CatalogSensor> GetCatalog(unsigned int kind_mask = ~0u) const;
    RingSensorState GetCatalogState() const;
    std::vector<FanInfo> GetFans() const;               // every fan found (SuperIO, GPU, embedded controller, coolers)
    RingSensorState GetFanState() const;
    static CString GetStateText(RingSensorState state, bool fans);  // "No fan sensors found", ... (language file)

    // The live value of group `index` (with_history: also its 60 s history). False when the group has no live value.
    bool GetGroupValue(int index, RingGroupValue& value, bool with_history = false) const;

    // ---- Monitor thread ----------------------------------------------------------------------------------------

    // The sensors the enabled groups read. True (and the request) when it changed since `version` (in/out).
    bool GetWatchRequest(std::vector<std::wstring>& identifiers, unsigned int& kind_mask, unsigned long long& version) const;
    bool IsSnapshotWanted() const;                      // catalog wanted (the FAN / SENSOR flyouts ask CDetailData)

    struct TickInput
    {
        int monitor_interval_ms{ 1000 };
        bool lhm_running{};                                             // full build: LHM ran this tick
        const std::vector<OpenHardwareMonitorApi::WatchedSensor>* watched{};   // the watch readings, or nullptr
        unsigned long long watch_generation{};
        const OpenHardwareMonitorApi::SensorSnapshot* snapshot{};      // the full snapshot of this tick, or nullptr
        float gpu_temperature{ -1.f };                                  // °C, <= 0 unknown (fan idle-stop state)
        const SYSTEMTIME* fixed_time{};                                 // render test: this clock instead of the local time (peaks)
    };
    void OnMonitorTick(const TickInput& input);

    CRingEngine(const CRingEngine&) = delete;
    CRingEngine& operator=(const CRingEngine&) = delete;

private:
    CRingEngine();
    ~CRingEngine();
    void Changed(bool relayout);                        // version++, watch request rebuilt, taskbar relayout

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
