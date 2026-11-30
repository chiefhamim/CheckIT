// UsageHistory.h: network usage per day / week / month / year, and the TrafficMonitor history import.
//
// SOURCE
//   CheckIT's daily traffic history (history_traffic.dat in the config folder, one record per day in kB, kept by
//   CTrafficMonitorDlg::m_history_traffic) for the days before today, plus today's live counter
//   (theApp.m_today_up_traffic / m_today_down_traffic, bytes) for today. "Today" is therefore always the same number
//   the taskbar tooltip and the NET flyout show, and every period that contains today includes it.
//
// COST
//   GetSummary() re-reads the past days (a copy under the history lock) at most once per minute, when the date
//   changed, after Invalidate() or with force_refresh; otherwise it only adds today's live counter to the cached
//   totals (a few additions and a copy of three short arrays). Nothing runs unless someone calls GetSummary().
//
// THREADS
//   Every function is safe from any thread, except the *Interactive helper (UI thread: it shows dialogs).
//
// WEEKS
//   A week starts on the user's first day of the week (LOCALE_IFIRSTDAYOFWEEK of the user locale: Monday in most
//   of the world, Sunday in the US, Saturday in some regions). All dates are local calendar dates.

#pragma once
#include <string>
#include <vector>
#include <functional>
#include <mutex>
#include "CommonData.h"

class CHistoryTrafficFile;

struct UsageDate
{
    int year{};
    int month{};        // 1-12
    int day{};          // 1-31
    bool IsValid() const { return year > 0; }
    std::wstring ToIso() const;         // "2026-11-27"
};

struct UsageTotals
{
    unsigned long long up{};        // bytes sent
    unsigned long long down{};      // bytes received
    unsigned long long unsplit{};   // bytes known only as a total (old TrafficMonitor records without the up/down split)
    int days_with_data{};           // days in the period with traffic > 0
    unsigned long long Total() const { return up + down + unsplit; }
    void Add(const UsageTotals& other)
    {
        up += other.up;
        down += other.down;
        unsplit += other.unsplit;
        days_with_data += other.days_with_data;
    }
};

// One bar of a chart
struct UsageBucket
{
    UsageDate first;                // first day of the bucket: the day / the week's first day / the 1st of the month
    UsageDate last;                 // last day of the bucket (== first for a day; may be after today for the current bucket)
    UsageTotals totals;
    bool current{};                 // the bucket that contains today (still growing)
};

struct UsageSummary
{
    bool valid{};                   // false: no history yet (the main window is not up) - hide the usage section
    UsageDate date;                 // today, local
    int first_day_of_week{};        // 0 = Monday ... 6 = Sunday
    UsageDate week_first;           // first day of this week

    UsageTotals today;              // the live counter
    UsageTotals yesterday;
    UsageTotals this_week;          // since week_first, today included
    UsageTotals last_week;
    UsageTotals this_month;         // since the 1st, today included
    UsageTotals last_month;
    UsageTotals this_year;          // since 1 January, today included
    UsageTotals last_year;
    UsageTotals all_time;           // every record in the history, today included

    UsageDate first_day;            // the oldest day with data (valid if all_time.days_with_data > 0)
    UsageDate busiest_day;          // the day with the highest total (today included)
    UsageTotals busiest_day_totals;

    std::vector<UsageBucket> last_30_days;      // 30 buckets, oldest first; the last one is today
    std::vector<UsageBucket> last_12_weeks;     // 12 buckets, oldest first; the last one is this week
    std::vector<UsageBucket> last_12_months;    // 12 buckets, oldest first; the last one is this month

    unsigned long long history_read_tick{};     // GetTickCount64() of the last read of the past days
};

class CUsageHistory
{
public:
    static CUsageHistory& Instance();

    // The usage summary (see COST). Any thread.
    UsageSummary GetSummary(bool force_refresh = false);
    // The history changed (import): the next GetSummary() re-reads it.
    void Invalidate();

    // Where the history comes from. The default (nullptr) is the main window's history (CTrafficMonitorDlg); the
    // render test and --dump-details set their own. past_days == nullptr: only today's live counters are wanted.
    // Returns false if there is no history (yet).
    using SourceFunc = std::function<bool(std::vector<HistoryTraffic>* past_days, unsigned long long& today_up, unsigned long long& today_down)>;
    void SetSource(SourceFunc source);

    // ---- TrafficMonitor import ---------------------------------------------------------------------------------

    struct ImportResult
    {
        bool ok{};
        std::wstring error;         // why it failed (English, for logs; the interactive helper shows its own text)
        int days_read{};            // records with traffic in the file
        int days_added{};           // days CheckIT had no record of
        int days_updated{};         // days where the file had more (up or down) than CheckIT
        int days_unchanged{};       // days CheckIT already had with the same or more traffic
        UsageDate first, last;      // the date range of the file
    };

    // history_traffic.dat files of TrafficMonitor on this PC, existing files only, best first, CheckIT's own excluded:
    // %AppData%\TrafficMonitor\, the folder of a running TrafficMonitor.exe, the folder of TrafficMonitor's autostart
    // entry (HKCU/HKLM ...\CurrentVersion\Run). No network, no search of whole drives.
    static std::vector<std::wstring> FindTrafficMonitorHistoryFiles();

    // Reads a TrafficMonitor (or CheckIT) history_traffic.dat. Days with no traffic are left out, duplicate dates are
    // summed (TrafficMonitor's own rule). False with an error if the file cannot be read or has no record.
    static bool ReadHistoryFile(const std::wstring& path, std::vector<HistoryTraffic>& days, std::wstring* error = nullptr);

    // The dialog-free core: reads `path` and merges it into CheckIT's history, per day the larger up and the larger down
    // value (never the sum, so importing twice changes nothing), then saves the history file. target == nullptr: the
    // main window's live history (today's counter is raised if the file has more for today); otherwise that file
    // object (tests), which the caller saves. Refuses CheckIT's own history file.
    ImportResult ImportTrafficMonitorHistory(const std::wstring& path, CHistoryTrafficFile* target = nullptr);

    // Menu command helper ("Import TrafficMonitor usage history..."): an open-file dialog that starts at the first file
    // FindTrafficMonitorHistoryFiles() finds, the import, and a message box with the result. UI thread.
    void ImportTrafficMonitorHistoryInteractive(HWND owner);

    // First run: when FindTrafficMonitorHistoryFiles() finds a file, asks once ([usage] import_offered) whether to
    // import it, and shows the result. UI thread, a few seconds after start (the main window).
    void OfferTrafficMonitorImport(HWND owner);
    // The last successful import of the live history ([usage] last_import_*). False: never imported.
    static bool GetLastImport(std::wstring& date, int& days, int& added, int& updated);

    // ---- Date helpers (shared with the render test) ------------------------------------------------------------
    static int DayNumber(const UsageDate& date);       // days since 1970-01-01
    static UsageDate FromDayNumber(int day_number);
    static UsageDate Today();
    static int FirstDayOfWeek();                        // 0 = Monday ... 6 = Sunday (user locale)

private:
    CUsageHistory() = default;

    struct Base                     // the past days, summed (today not included)
    {
        bool valid{};
        UsageDate date;             // the "today" it was computed for
        UsageSummary summary;
        unsigned long long tick{};
    };
    std::mutex m_lock;
    Base m_base;
    bool m_dirty{ true };
    SourceFunc m_source;

    static void SaveLastImport(const ImportResult& result);
    UsageSummary ComputeBase(const std::vector<HistoryTraffic>& past_days, const UsageDate& today, int first_day_of_week) const;
};
