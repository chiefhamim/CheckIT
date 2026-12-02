// ReadingsLog.h: the optional CSV log of readings ("keep data"). Off by default.
//
// FILES
//   One file per local day, <folder>\CheckIT-YYYY-MM-DD.csv, UTF-8 with BOM, comma separated, '.' as the decimal point,
//   first line = the column names. If the columns change during a day, the next file of that day is
//   CheckIT-YYYY-MM-DD-2.csv (and so on), so every file has one header. Files older than max_days are deleted.
//
// COLUMNS ([logging] columns = all, or a comma separated list of these keys; "time" is always first)
//   time         local time "YYYY-MM-DD HH:MM:SS"
//   up, down     network speed, bytes/s (the monitored connection(s), as the taskbar shows)
//   today_up, today_down   bytes since local midnight (the usage counter)
//   cpu          CPU usage %             cpu_clock   GHz              cpu_temp    degrees C
//   gpu          GPU usage %             gpu_temp    degrees C
//   ram          memory usage %          ram_used    bytes            ram_temp    hottest DIMM, degrees C
//   disk         disk usage %            disk_temp   degrees C        board_temp  degrees C
//   fans         "name=rpm;name=rpm" for every fan the ring engine reads (FAN rings / settings page); empty otherwise
//   Temperatures are always Celsius in the log (machine readable, whatever [general] temperature_unit says).
//   A reading the app does not have is an empty cell.
//
// COST
//   Nothing at all while logging is off. While on: the monitor thread formats one line per interval into memory
//   (no file I/O there); a writer thread, started on the first write, appends the lines every 30 s, when 32 KB are
//   waiting, at midnight, when logging is stopped and at exit (Shutdown).
//
// THREADS
//   OnMonitorTick: monitor thread. Everything else: any thread.

#pragma once
#include <string>
#include <vector>
#include <memory>

class CIniHelper;

struct ReadingsLogSettings
{
    bool enabled{};                 // [logging] enabled (false)
    int interval_s{ 5 };            // [logging] interval_s (5), 1-3600: seconds between two lines
    std::wstring folder;            // [logging] folder; empty: <config folder>\logs
    std::wstring columns{ L"all" }; // [logging] columns: "all" or a comma separated list of column keys (see above)
    int max_days{ 30 };             // [logging] max_days (30): delete log files older than this; 0 keeps every file
};

class CReadingsLogger
{
public:
    static CReadingsLogger& Instance();

    // Settings (config.ini [logging]); Load in LoadConfig, SaveTo in SaveConfig
    void Load(const CIniHelper& ini);
    void SaveTo(CIniHelper& ini) const;
    ReadingsLogSettings GetSettings() const;
    void SetSettings(const ReadingsLogSettings& settings);  // applies at once; theApp.SaveConfig() keeps it

    // The start/stop toggle (menu). Applies at once; theApp.SaveConfig() keeps it.
    bool IsEnabled() const;
    void SetEnabled(bool enabled);
    // Logging with the "fans" column: the fan speeds need the sensor snapshot (CDetailData::IsSensorSnapshotWanted)
    bool WantsSensorSnapshot() const;

    std::wstring GetFolder() const;         // the resolved folder, with a trailing backslash
    std::wstring GetCurrentFile() const;    // the file being written today (empty before the first write)
    bool OpenFolder() const;                // creates the folder if needed and opens it in Explorer (a user action)

    struct ColumnInfo
    {
        const wchar_t* key;                 // "cpu_temp"
        const char* header;                 // "cpu_temp_c" (the CSV header, with the unit)
    };
    static std::vector<ColumnInfo> AllColumns();

    // Monitor thread: once per tick, after theApp's readings are updated (CTrafficMonitorDlg::DoMonitorAcquisition)
    void OnMonitorTick();

    // Writes what is waiting and stops the writer thread (ExitInstance). Logging can start again afterwards.
    void Shutdown();

    CReadingsLogger(const CReadingsLogger&) = delete;
    CReadingsLogger& operator=(const CReadingsLogger&) = delete;

private:
    CReadingsLogger();
    ~CReadingsLogger();

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
