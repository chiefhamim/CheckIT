// NetAppTracker.h: network usage per application (bytes sent / received per program, per day).
//
// SOURCE
//   A private real-time ETW session ("CheckIT-NetApps") with two manifest providers:
//     Microsoft-Windows-Kernel-Network {7DD42A49-5329-4832-8DFD-43D979153A88}, keywords IPV4 (0x10) | IPV6 (0x20):
//       10 / 11 TCPv4 send / receive, 26 / 27 TCPv6, 42 / 43 UDPv4, 58 / 59 UDPv6. Every one of these templates starts
//       PID (UInt32) @0, size (UInt32) @4, daddr @8, saddr @12 (IPv4, UInt32) or @8 / @24 (IPv6, 16 bytes).
//       `size` is the transport payload (no IP / TCP / UDP headers, no ACK-only packets, no retransmissions).
//     Microsoft-Windows-Kernel-Process {22FB2CD6-0E7B-422B-A0C7-2FAD1FD0E716}, keyword PROCESS (0x10):
//       1 ProcessStart (ImageName = NT path, so a program that exits before the next tick is still named),
//       2 ProcessStop (the PID's cache entry is dropped a few seconds later: PID reuse).
//   Loopback traffic (127.0.0.0/8, ::1, ::ffff:127.x, and source == destination) is not counted, so the totals
//   resemble what the network adapters carry.
//   The event callback only adds the size to a per-PID pair (up, down) under an SRW lock. Once per monitor tick
//   (OnTick, the monitor thread) the PIDs are folded into applications: the key is the program's full path, lower
//   case (QueryFullProcessImageName, cached per PID with the process creation time); PID 0 / 4 = "System".
//   The display name is the FileDescription of the version resource, else the file name, shortened for the lists by
//   CheckitShortAppName (the saved file keeps the full description; the short form is recomputed on load).
//
// PRIVILEGES
//   Starting an ETW session needs administrator rights (CheckIT's full build runs elevated). Without them the status is
//   NotElevated and nothing is recorded; the saved history can still be read.
//
// STORAGE
//   app_traffic.dat next to history_traffic.dat (UTF-8 text, versioned, see NetAppTracker.cpp): per local calendar day
//   and per application the bytes sent and received. 400 days are kept; a finished day keeps its 200 largest
//   applications, the rest are summed into "Other". Written every 5 minutes when something changed, at the day change
//   and at exit, through a temporary file and MoveFileEx (an interrupted write leaves the previous file).
//
// WEEKS / MONTHS
//   Local calendar days; a week starts on CUsageHistory::FirstDayOfWeek() (the same rule as the Usage tab totals).
//
// THREADS
//   Every public function is safe from any thread. TopApps / TrackedSince / PeriodStart / GetStatus take one short lock
//   and only sum at most 31 days of a few dozen applications: cheap enough for every repaint.
//
// COST
//   Disabled ([network] track_app_usage = false) or not elevated: no session, no thread, no per-tick work.
//   Running: one thread blocked in ProcessTrace, a few hundred nanoseconds per network event, one fold per tick.
//
// TEST
//   CheckIT.exe --netapps-test <seconds> [--out <file>]: runs the tracker alone (no window, a temporary data file),
//   compares the per-application sum with the adapters' counters, measures its CPU time and writes a report.
#pragma once
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <mutex>
#include <atomic>
#include "UsageHistory.h"       //UsageDate, CUsageHistory date helpers

struct _EVENT_RECORD;

class CNetAppTracker
{
public:
    enum class Status
    {
        Disabled,       //[network] track_app_usage = false, or not started yet
        Starting,       //the session is being created (worker thread)
        Running,        //events are being received
        NotElevated,    //StartTrace: access denied (not an administrator)
        Failed,         //another error (LastError() has the Win32 code)
    };

    enum class Period
    {
        Today,
        ThisWeek,       //from CUsageHistory::FirstDayOfWeek() to today
        ThisMonth,      //from the 1st to today
        Live,           //the last tick: up / down / total are BYTES PER SECOND
    };

    enum class Kind
    {
        App,            //a program: exe_path is its full path
        System,         //PID 0 / 4 (kernel: SMB, other drivers' traffic)
        Other,          //the small applications of a finished day, summed (kept to 200 per day)
        Unknown,        //the process had exited before its path could be read and no start event named it
    };

    struct AppUsage
    {
        std::wstring display_name;      //short FileDescription (CheckitShortAppName), else the file name; "System" / "Other" / "Unknown" for those kinds
        std::wstring description;       //the full FileDescription when display_name shortened it (tooltips), else empty
        std::wstring exe_path;          //full path (original case); empty unless kind == App
        Kind kind{ Kind::App };
        unsigned long long up{};        //bytes sent (Live: bytes per second)
        unsigned long long down{};      //bytes received
        unsigned long long total{};     //up + down
    };

    struct Stats
    {
        unsigned long long events{};            //counted network events
        unsigned long long local_events{};      //loopback / same-address events skipped
        unsigned long long process_starts{};
        unsigned long long process_stops{};
        unsigned long long folds{};
        unsigned long long fold_us_total{};     //time spent in OnTick's fold
        unsigned long long unknown_pids{};      //PIDs whose path could not be found (counted as Unknown)
        unsigned long events_lost{};            //ETW: events the session dropped (ControlTrace query)
        unsigned long buffers_lost{};           //ETW: real-time buffers dropped
    };

    static CNetAppTracker& Instance();
    CNetAppTracker();
    ~CNetAppTracker();
    CNetAppTracker(const CNetAppTracker&) = delete;
    CNetAppTracker& operator=(const CNetAppTracker&) = delete;

    // Loads data_path (app_traffic.dat) and, when enabled, starts the session on a worker thread (returns at once).
    // Call once (UI thread, start-up). A second call only applies `enabled`.
    void Start(const std::wstring& data_path, bool enabled);
    // Starts or stops the session (the setting changed). Stopping waits for the worker at most about 2 s.
    void SetEnabled(bool enabled);
    // Stops the session (bounded wait), folds what is pending and saves. Idempotent; call at exit / end of session.
    void Shutdown();
    // Monitor tick (any one thread): folds the pending per-PID bytes into today's per-application totals, handles the
    // day change and saves every 5 minutes. Cheap when nothing happened.
    void OnTick();
    // Writes the data file now (atomic). False when it could not be written.
    bool Save();

    Status GetStatus() const { return m_status.load(); }
    unsigned long LastError() const { return m_last_error.load(); }
    static const wchar_t* StatusName(Status status);

    // The n largest applications of the period by total (n == 0: all), largest first. Today / ThisWeek / ThisMonth:
    // bytes, from the period's first day (local time) to now. Live: bytes per second over the last tick.
    std::vector<AppUsage> TopApps(Period period, size_t n) const;
    // Sum of every application in the period (bytes; Live: bytes per second).
    AppUsage PeriodTotal(Period period) const;
    // The first day with recorded data (invalid date: nothing recorded yet), for "since 28 Nov".
    UsageDate TrackedSince() const;
    // The first day the period counts: the period's own start, or TrackedSince() when tracking began later.
    UsageDate PeriodStart(Period period) const;
    // Increments whenever a tick added bytes or the day changed: a UI can skip work while it is unchanged.
    unsigned long long Generation() const { return m_generation.load(); }
    Stats GetStats() const;

    // --netapps-test runs its own session, so a test never stops the one of a running CheckIT
    static const wchar_t* SessionName() { return s_test_session ? L"CheckIT-NetApps-Test" : L"CheckIT-NetApps"; }
    static inline bool s_test_session{};

    // --netapps-test <seconds> [--out <file>] (TrafficMonitor.cpp InitInstance): parse / run. Exit code: 0 = the
    // session ran, 1 = not elevated, 2 = another failure.
    static bool ParseTestCommandLine(int& seconds, std::wstring& out_path);
    static int RunTest(int seconds, const std::wstring& out_path);

private:
    struct PendingBytes { unsigned long long up{}; unsigned long long down{}; };
    struct PendingStart { unsigned long long create_time{}; std::wstring nt_path; };
    struct PidEntry
    {
        int app{ -1 };
        unsigned long long create_time{};   //FILETIME of the process; 0 = unknown
        unsigned long long expire_tick{};   //0 = live; else drop after this GetTickCount64()
        unsigned long long last_used{};
    };
    struct App
    {
        std::wstring key;           //lower-case path, or "<system>" / "<other>" / "<unknown>"
        std::wstring path;
        std::wstring display;       //full FileDescription (saved), else the file name
        std::wstring short_name;    //CheckitShortAppName(display): what the lists show (empty = display)
        Kind kind{ Kind::App };
        bool described{};           //display name read from the file in this run
    };
    struct Totals { unsigned long long up{}; unsigned long long down{}; };
    using DayMap = std::unordered_map<int, Totals>;     //app index -> bytes

    // ETW (worker thread)
    static DWORD WINAPI ThreadProc(LPVOID param);
    void RunSession();
    static void WINAPI EventCallback(struct _EVENT_RECORD* record);
    void OnNetworkEvent(const struct _EVENT_RECORD* record);
    void OnProcessEvent(const struct _EVENT_RECORD* record);
    void StartSession();
    void StopSession();
    static void StopSessionByName();

    // Fold (m_fold_lock held)
    void FoldLocked(bool final_fold);
    int ResolvePid(unsigned long pid, unsigned long long now, const std::unordered_map<unsigned long, PendingStart>& starts);
    int AppIndexLocked(Kind kind, const std::wstring& path);      //m_data_lock held
    void DescribeLocked(int app);
    void SweepPidCache(unsigned long long now);
    std::wstring NtPathToDosPath(const std::wstring& nt_path);

    // Data (m_data_lock held)
    void OnDayChangedLocked(int today);
    void PruneLocked(int today);
    void CapDayLocked(DayMap& day);
    bool LoadFile();
    std::string SerializeLocked() const;
    bool SaveLocked(bool force);                            //m_fold_lock held
    void Accumulate(const std::vector<std::pair<int, Totals>>& add, unsigned long long elapsed_ms);
    int PeriodStartDay(Period period, int today) const;     //m_data_lock held

    // ETW state
    std::mutex m_session_lock;
    HANDLE m_thread{};
    unsigned long long m_trace{};       //TRACEHANDLE of OpenTrace (INVALID_PROCESSTRACE_HANDLE when none)
    unsigned long long m_session{};     //TRACEHANDLE of StartTrace
    bool m_stop_requested{};
    std::atomic<Status> m_status{ Status::Disabled };
    std::atomic<unsigned long> m_last_error{};
    std::atomic<bool> m_enabled{ false };
    std::atomic<bool> m_started{ false };
    std::atomic<bool> m_fold_needed{ false };          //a session ran since the last final fold

    // Callback -> fold hand-off (SRWLOCK: the callback must not wait long)
    SRWLOCK m_pending_lock = SRWLOCK_INIT;
    std::unordered_map<unsigned long, PendingBytes> m_pending;
    std::unordered_map<unsigned long, PendingStart> m_pending_starts;
    std::vector<unsigned long> m_pending_stops;
    std::atomic<unsigned long long> m_events{}, m_local_events{}, m_process_starts{}, m_process_stops{};

    // Fold state (m_fold_lock)
    mutable std::mutex m_fold_lock;
    std::unordered_map<unsigned long, PidEntry> m_pid_cache;
    std::vector<std::pair<std::wstring, std::wstring>> m_dos_devices;   //"\Device\HarddiskVolume3\" -> "C:\"
    unsigned long long m_dos_devices_tick{};
    unsigned long long m_last_fold_tick{};
    unsigned long long m_last_sweep_tick{};
    unsigned long long m_last_save_tick{};
    unsigned long long m_folds{}, m_fold_us{}, m_unknown_pids{};

    // Data (m_data_lock)
    mutable std::mutex m_data_lock;
    std::wstring m_path;
    std::vector<App> m_apps;
    std::unordered_map<std::wstring, int> m_app_index;
    std::map<int, DayMap> m_days;                   //day number (CUsageHistory::DayNumber) -> apps
    int m_today{};
    int m_since{ -1 };                              //first day with data; -1 = none
    std::vector<std::pair<int, Totals>> m_live;     //last tick, bytes per second
    bool m_dirty{};
    bool m_save_now{};                              //the day changed: write at the end of this tick
    std::atomic<unsigned long long> m_generation{};
};

// A short name for a program in the lists (Top apps, top processes): its FileDescription without a trailing
// " - tagline" ("qBittorrent - A Bittorrent Client" -> "qBittorrent"); svchost.exe -> "Windows services"; a description
// longer than 28 characters drops a leading "Microsoft " or, failing that, uses a short ProductName. Short names are kept.
std::wstring CheckitShortAppName(const std::wstring& description, const std::wstring& exe_path, const std::wstring& product_name = std::wstring());
// FileDescription and ProductName of a file's version resource (empty when missing). File I/O.
void CheckitReadVersionNames(const std::wstring& path, std::wstring& description, std::wstring& product_name);
