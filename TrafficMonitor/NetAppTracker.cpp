// NetAppTracker.cpp: see NetAppTracker.h.
//
// FILE FORMAT (app_traffic.dat, UTF-8, one record per line, fields separated by TAB)
//   CheckIT app traffic <TAB> 1                         header and format version
//   since <TAB> 2026-11-28                              first day with data (optional)
//   app <TAB> id <TAB> kind <TAB> path <TAB> name       kind: 0 program, 1 System, 2 Other, 3 Unknown; path empty unless 0
//   day <TAB> 2026-11-28                                the following "d" lines belong to this day
//   d <TAB> id <TAB> bytes sent <TAB> bytes received
//   Unknown record types are skipped; a file with a newer version is copied to app_traffic.dat.v<N>.bak and not read.
#include "stdafx.h"
#include "NetAppTracker.h"
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <evntrace.h>
#include <evntcons.h>
#include <tdh.h>
#include <algorithm>
#include <deque>
#include <memory>

#pragma comment(lib, "tdh.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "iphlpapi.lib")

namespace
{
    // Microsoft-Windows-Kernel-Network
    const GUID KERNEL_NETWORK_GUID{ 0x7dd42a49, 0x5329, 0x4832, { 0x8d, 0xfd, 0x43, 0xd9, 0x79, 0x15, 0x3a, 0x88 } };
    // Microsoft-Windows-Kernel-Process
    const GUID KERNEL_PROCESS_GUID{ 0x22fb2cd6, 0x0e7b, 0x422b, { 0xa0, 0xc7, 0x2f, 0xad, 0x1f, 0xd0, 0xe7, 0x16 } };
    const ULONGLONG KERNEL_NETWORK_KEYWORD_IPV4 = 0x10;
    const ULONGLONG KERNEL_NETWORK_KEYWORD_IPV6 = 0x20;
    const ULONGLONG KERNEL_PROCESS_KEYWORD_PROCESS = 0x10;

    const int KEEP_DAYS = 400;
    const size_t MAX_APPS_PER_DAY = 200;
    const ULONGLONG SAVE_INTERVAL_MS = 5 * 60 * 1000;
    const ULONGLONG STOPPED_PID_GRACE_MS = 5000;       //late events of an exited process still find its name
    const ULONGLONG UNKNOWN_PID_RETRY_MS = 30000;
    const ULONGLONG PID_IDLE_DROP_MS = 10 * 60 * 1000;
    const ULONGLONG SWEEP_INTERVAL_MS = 60 * 1000;
    const DWORD STOP_WAIT_MS = 2000;
    const wchar_t* FILE_HEADER = L"CheckIT app traffic";
    const int FILE_VERSION = 1;
    const wchar_t* KEY_SYSTEM = L"<system>";
    const wchar_t* KEY_OTHER = L"<other>";
    const wchar_t* KEY_UNKNOWN = L"<unknown>";

    // EVENT_TRACE_PROPERTIES followed by room for the session name (and the unused log file name)
    struct SessionProperties
    {
        EVENT_TRACE_PROPERTIES props;
        wchar_t logger_name[128];
        wchar_t log_file_name[16];

        SessionProperties()
        {
            ZeroMemory(this, sizeof(*this));
            props.Wnode.BufferSize = sizeof(*this);
            props.LoggerNameOffset = offsetof(SessionProperties, logger_name);
            props.LogFileNameOffset = offsetof(SessionProperties, log_file_name);
        }
    };

    int Weekday(int day_number)     //Monday = 0 ... Sunday = 6 (1970-01-01 was a Thursday)
    {
        return ((day_number % 7) + 7 + 3) % 7;
    }

    int TodayNumber()
    {
        return CUsageHistory::DayNumber(CUsageHistory::Today());
    }

    std::wstring ToLower(std::wstring text)
    {
        if (!text.empty())
            ::CharLowerBuffW(&text[0], static_cast<DWORD>(text.size()));
        return text;
    }

    std::wstring FileNameOf(const std::wstring& path)
    {
        const size_t slash = path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? path : path.substr(slash + 1);
    }

    std::wstring Trim(const std::wstring& text)
    {
        const size_t first = text.find_first_not_of(L" \t\r\n");
        if (first == std::wstring::npos)
            return std::wstring();
        const size_t last = text.find_last_not_of(L" \t\r\n");
        return text.substr(first, last - first + 1);
    }

    std::wstring CleanField(std::wstring text)     //no TAB / line breaks inside a field
    {
        for (auto& ch : text)
        {
            if (ch == L'\t' || ch == L'\r' || ch == L'\n')
                ch = L' ';
        }
        return text;
    }

    // Full Win32 path and creation time of a running (or not yet reaped) process
    bool QueryProcess(DWORD pid, std::wstring& path, ULONGLONG& create_time)
    {
        HANDLE process = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (process == nullptr)
            return false;
        wchar_t buffer[1024];
        DWORD size = static_cast<DWORD>(std::size(buffer));
        const bool ok = ::QueryFullProcessImageNameW(process, 0, buffer, &size) != FALSE && size > 0;
        if (ok)
            path.assign(buffer, size);
        FILETIME creation{}, exit{}, kernel{}, user{};
        create_time = 0;
        if (::GetProcessTimes(process, &creation, &exit, &kernel, &user))
            create_time = (static_cast<ULONGLONG>(creation.dwHighDateTime) << 32) | creation.dwLowDateTime;
        ::CloseHandle(process);
        return ok;
    }

    bool IsLocalV4(const BYTE* a, const BYTE* b)
    {
        return a[0] == 127 || b[0] == 127 || memcmp(a, b, 4) == 0;
    }

    bool IsLoopbackV6(const BYTE* a)
    {
        static const BYTE LOOPBACK[16]{ 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,1 };
        static const BYTE MAPPED_PREFIX[12]{ 0,0,0,0, 0,0,0,0, 0,0,0xff,0xff };
        return memcmp(a, LOOPBACK, 16) == 0 || (memcmp(a, MAPPED_PREFIX, 12) == 0 && a[12] == 127);
    }

    bool IsLocalV6(const BYTE* a, const BYTE* b)
    {
        return IsLoopbackV6(a) || IsLoopbackV6(b) || memcmp(a, b, 16) == 0;
    }

    std::string ToUtf8(const std::wstring& text)
    {
        if (text.empty())
            return std::string();
        const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(size, '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &result[0], size, nullptr, nullptr);
        return result;
    }

    std::wstring FromUtf8(const std::string& text)
    {
        if (text.empty())
            return std::wstring();
        const int size = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring result(size, L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &result[0], size);
        return result;
    }

    std::vector<std::wstring> SplitTabs(const std::wstring& line)
    {
        std::vector<std::wstring> fields;
        size_t start = 0;
        while (true)
        {
            const size_t tab = line.find(L'\t', start);
            fields.push_back(line.substr(start, tab == std::wstring::npos ? std::wstring::npos : tab - start));
            if (tab == std::wstring::npos)
                break;
            start = tab + 1;
        }
        return fields;
    }

    bool ParseIsoDate(const std::wstring& text, int& day_number)
    {
        UsageDate date;
        if (swscanf_s(text.c_str(), L"%d-%d-%d", &date.year, &date.month, &date.day) != 3)
            return false;
        if (date.year < 1970 || date.month < 1 || date.month > 12 || date.day < 1 || date.day > 31)
            return false;
        day_number = CUsageHistory::DayNumber(date);
        return true;
    }

    bool ReadWholeFile(const std::wstring& path, std::string& content)
    {
        HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        LARGE_INTEGER size{};
        bool ok = ::GetFileSizeEx(file, &size) && size.QuadPart < 64 * 1024 * 1024;
        if (ok)
        {
            content.resize(static_cast<size_t>(size.QuadPart));
            DWORD read = 0;
            ok = content.empty() || (::ReadFile(file, &content[0], static_cast<DWORD>(content.size()), &read, nullptr) && read == content.size());
        }
        ::CloseHandle(file);
        return ok;
    }

    bool WriteFileAtomic(const std::wstring& path, const std::string& content)
    {
        const std::wstring temp = path + L".tmp";
        HANDLE file = ::CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        DWORD written = 0;
        bool ok = ::WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) && written == content.size();
        ok = ok && ::FlushFileBuffers(file);
        ::CloseHandle(file);
        if (ok)
            ok = ::MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        if (!ok)
            ::DeleteFileW(temp.c_str());
        return ok;
    }
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Life cycle

CNetAppTracker& CNetAppTracker::Instance()
{
    static CNetAppTracker instance;
    return instance;
}

CNetAppTracker::CNetAppTracker()
{
    m_trace = INVALID_PROCESSTRACE_HANDLE;
}

CNetAppTracker::~CNetAppTracker()
{
    //The singleton is destroyed after ExitInstance: Shutdown() has normally run. A worker that is still blocked is not
    //waited for here (static destruction must not hang).
    if (m_thread != nullptr)
    {
        StopSession();
    }
}

const wchar_t* CNetAppTracker::StatusName(Status status)
{
    switch (status)
    {
    case Status::Disabled: return L"Disabled";
    case Status::Starting: return L"Starting";
    case Status::Running: return L"Running";
    case Status::NotElevated: return L"NotElevated";
    case Status::Failed: return L"Failed";
    }
    return L"?";
}

void CNetAppTracker::Start(const std::wstring& data_path, bool enabled)
{
    if (!m_started.exchange(true))
    {
        std::lock_guard<std::mutex> fold(m_fold_lock);
        {
            std::lock_guard<std::mutex> data(m_data_lock);
            m_path = data_path;
            m_today = TodayNumber();
        }
        LoadFile();
        m_last_save_tick = ::GetTickCount64();
    }
    SetEnabled(enabled);
}

void CNetAppTracker::SetEnabled(bool enabled)
{
    const bool was_enabled = m_enabled.exchange(enabled);
    if (!m_started.load())
        return;     //Start() applies it
    if (enabled)
    {
        //Already enabled: a running session stays (StartSession returns while its worker is alive); a failed or
        //not-elevated one is not retried here (it would fail the same way every time)
        const Status status = m_status.load();
        if (was_enabled && (status == Status::NotElevated || status == Status::Failed))
            return;
        StartSession();
    }
    else
    {
        if (!was_enabled)
            return;
        StopSession();
        std::lock_guard<std::mutex> fold(m_fold_lock);
        FoldLocked(true);
        SaveLocked(false);
    }
}

void CNetAppTracker::Shutdown()
{
    StopSession();
    std::lock_guard<std::mutex> fold(m_fold_lock);
    if (!m_started.load())
        return;
    FoldLocked(true);
    SaveLocked(false);
}

void CNetAppTracker::OnTick()
{
    if (!m_fold_needed.load())
        return;
    std::lock_guard<std::mutex> fold(m_fold_lock);
    FoldLocked(false);
    SaveLocked(false);
}

bool CNetAppTracker::Save()
{
    std::lock_guard<std::mutex> fold(m_fold_lock);
    return SaveLocked(true);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// ETW session

void CNetAppTracker::StopSessionByName()
{
    SessionProperties properties;
    ::ControlTraceW(0, SessionName(), &properties.props, EVENT_TRACE_CONTROL_STOP);
}

void CNetAppTracker::StartSession()
{
    std::lock_guard<std::mutex> lock(m_session_lock);
    if (m_thread != nullptr)
    {
        //a worker of an earlier session is still there (it did not end in time): only start again when it is gone
        if (::WaitForSingleObject(m_thread, 0) != WAIT_OBJECT_0)
            return;
        ::CloseHandle(m_thread);
        m_thread = nullptr;
    }
    m_stop_requested = false;
    m_status = Status::Starting;
    m_last_error = 0;
    m_fold_needed = true;
    m_thread = ::CreateThread(nullptr, 0, ThreadProc, this, 0, nullptr);
    if (m_thread == nullptr)
    {
        m_last_error = ::GetLastError();
        m_status = Status::Failed;
    }
}

void CNetAppTracker::StopSession()
{
    HANDLE thread = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_session_lock);
        m_stop_requested = true;
        if (m_session != 0)
        {
            //Stopping the session makes ProcessTrace deliver what is buffered and return
            SessionProperties properties;
            ::ControlTraceW(static_cast<TRACEHANDLE>(m_session), nullptr, &properties.props, EVENT_TRACE_CONTROL_STOP);
            m_session = 0;
        }
        if (m_trace != INVALID_PROCESSTRACE_HANDLE)
        {
            ::CloseTrace(static_cast<TRACEHANDLE>(m_trace));
            m_trace = INVALID_PROCESSTRACE_HANDLE;
        }
        thread = m_thread;
    }
    if (thread != nullptr)
    {
        //Never block the exit for long: a worker that does not end in time is left behind (the process exits anyway)
        if (::WaitForSingleObject(thread, STOP_WAIT_MS) == WAIT_OBJECT_0)
        {
            std::lock_guard<std::mutex> lock(m_session_lock);
            if (m_thread == thread)
            {
                ::CloseHandle(m_thread);
                m_thread = nullptr;
            }
        }
    }
    const Status status = m_status.load();
    if (status == Status::Running || status == Status::Starting)
        m_status = Status::Disabled;
}

DWORD WINAPI CNetAppTracker::ThreadProc(LPVOID param)
{
    static_cast<CNetAppTracker*>(param)->RunSession();
    return 0;
}

void CNetAppTracker::RunSession()
{
    TRACEHANDLE trace = INVALID_PROCESSTRACE_HANDLE;
    {
        std::lock_guard<std::mutex> lock(m_session_lock);
        if (m_stop_requested)
            return;

        //A session of an earlier run that crashed (sessions outlive their process): stop it
        StopSessionByName();

        auto start = [](TRACEHANDLE& session) -> ULONG
        {
            SessionProperties properties;
            properties.props.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
            properties.props.Wnode.ClientContext = 1;           //QPC time stamps
            properties.props.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
            properties.props.BufferSize = 64;                   //KB
            properties.props.MinimumBuffers = 4;
            properties.props.MaximumBuffers = 64;
            properties.props.FlushTimer = 1;                    //deliver at least every second
            return ::StartTraceW(&session, SessionName(), &properties.props);
        };
        TRACEHANDLE session = 0;
        ULONG error = start(session);
        if (error == ERROR_ALREADY_EXISTS)
        {
            StopSessionByName();
            error = start(session);
        }
        if (error != ERROR_SUCCESS)
        {
            m_last_error = error;
            m_status = (error == ERROR_ACCESS_DENIED) ? Status::NotElevated : Status::Failed;
            m_fold_needed = false;      //no events will come: OnTick has nothing to do
            return;
        }
        m_session = session;

        error = ::EnableTraceEx2(session, &KERNEL_NETWORK_GUID, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION,
            KERNEL_NETWORK_KEYWORD_IPV4 | KERNEL_NETWORK_KEYWORD_IPV6, 0, 0, nullptr);
        if (error == ERROR_SUCCESS)
        {
            //Process start / stop: names of programs that exit before the next tick, PID reuse. Optional.
            ::EnableTraceEx2(session, &KERNEL_PROCESS_GUID, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION,
                KERNEL_PROCESS_KEYWORD_PROCESS, 0, 0, nullptr);

            wchar_t logger_name[128];
            wcscpy_s(logger_name, SessionName());
            EVENT_TRACE_LOGFILEW log{};
            log.LoggerName = logger_name;
            log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
            log.EventRecordCallback = EventCallback;
            log.Context = this;
            trace = ::OpenTraceW(&log);
            if (trace == INVALID_PROCESSTRACE_HANDLE)
                error = ::GetLastError();
        }
        if (trace == INVALID_PROCESSTRACE_HANDLE)
        {
            m_last_error = (error != ERROR_SUCCESS ? error : ERROR_GEN_FAILURE);
            m_status = Status::Failed;
            SessionProperties properties;
            ::ControlTraceW(session, nullptr, &properties.props, EVENT_TRACE_CONTROL_STOP);
            m_session = 0;
            m_fold_needed = false;
            return;
        }
        m_trace = trace;
        m_status = Status::Running;
    }

    const ULONG result = ::ProcessTrace(&trace, 1, nullptr, nullptr);

    std::lock_guard<std::mutex> lock(m_session_lock);
    if (m_trace == trace)
    {
        ::CloseTrace(trace);
        m_trace = INVALID_PROCESSTRACE_HANDLE;
    }
    if (!m_stop_requested)
    {
        //The session ended without us (stopped by another tool, e.g. "logman stop CheckIT-NetApps -ets")
        if (m_session != 0)
        {
            SessionProperties properties;
            ::ControlTraceW(static_cast<TRACEHANDLE>(m_session), nullptr, &properties.props, EVENT_TRACE_CONTROL_STOP);
            m_session = 0;
        }
        m_last_error = (result != ERROR_SUCCESS ? result : ERROR_CANCELLED);
        m_status = Status::Failed;
    }
}

void WINAPI CNetAppTracker::EventCallback(PEVENT_RECORD record)
{
    CNetAppTracker* self = static_cast<CNetAppTracker*>(record->UserContext);
    if (self == nullptr)
        return;
    if (IsEqualGUID(record->EventHeader.ProviderId, KERNEL_NETWORK_GUID))
        self->OnNetworkEvent(record);
    else if (IsEqualGUID(record->EventHeader.ProviderId, KERNEL_PROCESS_GUID))
        self->OnProcessEvent(record);
}

void CNetAppTracker::OnNetworkEvent(const EVENT_RECORD* record)
{
    bool send{}, v6{};
    switch (record->EventHeader.EventDescriptor.Id)
    {
    case 10: case 42: send = true; v6 = false; break;      //TCPv4 / UDPv4 send
    case 11: case 43: send = false; v6 = false; break;     //TCPv4 / UDPv4 receive
    case 26: case 58: send = true; v6 = true; break;       //TCPv6 / UDPv6 send
    case 27: case 59: send = false; v6 = true; break;      //TCPv6 / UDPv6 receive
    default: return;
    }
    //PID @0, size @4, daddr @8, saddr @12 (IPv4) or @24 (IPv6): every one of these templates, version 0
    const BYTE* data = static_cast<const BYTE*>(record->UserData);
    if (data == nullptr || record->UserDataLength < (v6 ? 40u : 16u))
        return;
    const bool local = v6 ? IsLocalV6(data + 8, data + 24) : IsLocalV4(data + 8, data + 12);
    if (local)
    {
        m_local_events.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    const DWORD pid = *reinterpret_cast<const UNALIGNED DWORD*>(data);
    const DWORD size = *reinterpret_cast<const UNALIGNED DWORD*>(data + 4);
    ::AcquireSRWLockExclusive(&m_pending_lock);
    PendingBytes& bytes = m_pending[pid];
    if (send)
        bytes.up += size;
    else
        bytes.down += size;
    ::ReleaseSRWLockExclusive(&m_pending_lock);
    m_events.fetch_add(1, std::memory_order_relaxed);
}

void CNetAppTracker::OnProcessEvent(const EVENT_RECORD* record)
{
    const USHORT id = record->EventHeader.EventDescriptor.Id;
    if ((id != 1 && id != 2) || record->UserData == nullptr || record->UserDataLength < 4)
        return;
    const DWORD pid = *reinterpret_cast<const UNALIGNED DWORD*>(record->UserData);     //ProcessID @0 in every version
    if (id == 2)
    {
        m_process_stops.fetch_add(1, std::memory_order_relaxed);
        ::AcquireSRWLockExclusive(&m_pending_lock);
        m_pending_stops.push_back(pid);
        ::ReleaseSRWLockExclusive(&m_pending_lock);
        return;
    }
    //ProcessStart: the fields move between versions (v3 added a sequence number and a SID), so ask TDH by name.
    //Process starts are rare; this is the only place the callback does more than an addition.
    m_process_starts.fetch_add(1, std::memory_order_relaxed);
    PEVENT_RECORD event = const_cast<PEVENT_RECORD>(record);
    PendingStart start;
    PROPERTY_DATA_DESCRIPTOR descriptor{};
    descriptor.PropertyName = reinterpret_cast<ULONGLONG>(L"ImageName");
    descriptor.ArrayIndex = ULONG_MAX;
    ULONG size = 0;
    if (::TdhGetPropertySize(event, 0, nullptr, 1, &descriptor, &size) != ERROR_SUCCESS || size < sizeof(wchar_t) || size > 4096)
        return;
    std::vector<wchar_t> name(size / sizeof(wchar_t) + 1, L'\0');
    if (::TdhGetProperty(event, 0, nullptr, 1, &descriptor, size, reinterpret_cast<PBYTE>(name.data())) != ERROR_SUCCESS)
        return;
    start.nt_path = name.data();
    if (start.nt_path.empty())
        return;
    descriptor.PropertyName = reinterpret_cast<ULONGLONG>(L"CreateTime");
    ULONGLONG create_time = 0;
    if (::TdhGetProperty(event, 0, nullptr, 1, &descriptor, sizeof(create_time), reinterpret_cast<PBYTE>(&create_time)) == ERROR_SUCCESS)
        start.create_time = create_time;
    ::AcquireSRWLockExclusive(&m_pending_lock);
    m_pending_starts[pid] = std::move(start);
    ::ReleaseSRWLockExclusive(&m_pending_lock);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Fold: PIDs -> applications

std::wstring CNetAppTracker::NtPathToDosPath(const std::wstring& nt_path)
{
    std::wstring path = nt_path;
    if (path.compare(0, 4, L"\\??\\") == 0)
        return path.substr(4);
    if (_wcsnicmp(path.c_str(), L"\\SystemRoot\\", 12) == 0)
    {
        wchar_t windows[MAX_PATH]{};
        ::GetWindowsDirectoryW(windows, MAX_PATH);
        return std::wstring(windows) + path.substr(11);
    }
    for (int attempt = 0; attempt < 2; attempt++)
    {
        for (const auto& device : m_dos_devices)
        {
            if (path.size() > device.first.size() && _wcsnicmp(path.c_str(), device.first.c_str(), device.first.size()) == 0)
                return device.second + path.substr(device.first.size());
        }
        //(Re)build the drive map: at most once a minute
        const ULONGLONG now = ::GetTickCount64();
        if (attempt > 0 || (!m_dos_devices.empty() && now - m_dos_devices_tick < 60000))
            break;
        m_dos_devices_tick = now;
        m_dos_devices.clear();
        wchar_t drives[512]{};
        const DWORD length = ::GetLogicalDriveStringsW(static_cast<DWORD>(std::size(drives)) - 1, drives);
        for (const wchar_t* drive = drives; length > 0 && *drive != L'\0'; drive += wcslen(drive) + 1)
        {
            wchar_t name[3]{ drive[0], L':', L'\0' };
            wchar_t target[MAX_PATH]{};
            if (::QueryDosDeviceW(name, target, MAX_PATH) > 0)
                m_dos_devices.emplace_back(std::wstring(target) + L"\\", std::wstring(name) + L"\\");
        }
    }
    return path;        //no drive letter (network path, unmounted volume): the NT path still names the program
}

int CNetAppTracker::AppIndexLocked(Kind kind, const std::wstring& path)
{
    std::wstring key;
    switch (kind)
    {
    case Kind::System: key = KEY_SYSTEM; break;
    case Kind::Other: key = KEY_OTHER; break;
    case Kind::Unknown: key = KEY_UNKNOWN; break;
    default: key = ToLower(path); break;
    }
    auto iter = m_app_index.find(key);
    if (iter != m_app_index.end())
        return iter->second;
    App app;
    app.key = key;
    app.kind = kind;
    if (kind == Kind::App)
    {
        app.path = path;
        app.display = FileNameOf(path);
    }
    else
    {
        app.described = true;
        app.display = (kind == Kind::System ? L"System" : kind == Kind::Other ? L"Other" : L"Unknown");
    }
    m_apps.push_back(std::move(app));
    const int index = static_cast<int>(m_apps.size()) - 1;
    m_app_index.emplace(key, index);
    return index;
}

void CNetAppTracker::DescribeLocked(int app)
{
    //m_fold_lock held: m_apps only changes under it, so reading the path without m_data_lock is safe
    if (app < 0 || app >= static_cast<int>(m_apps.size()) || m_apps[app].described)
        return;
    const std::wstring path = m_apps[app].path;
    std::wstring description, product;
    CheckitReadVersionNames(path, description, product);      //file I/O: outside m_data_lock
    const std::wstring short_name = description.empty() ? std::wstring() : CleanField(CheckitShortAppName(description, path, product));
    const std::wstring display = description.empty() ? FileNameOf(path) : description;
    std::lock_guard<std::mutex> data(m_data_lock);
    m_apps[app].display = CleanField(display);
    m_apps[app].short_name = short_name;
    m_apps[app].described = true;
}

int CNetAppTracker::ResolvePid(unsigned long pid, unsigned long long now, const std::unordered_map<unsigned long, PendingStart>& starts)
{
    if (pid == 0 || pid == 4)
    {
        std::lock_guard<std::mutex> data(m_data_lock);
        return AppIndexLocked(Kind::System, std::wstring());
    }
    auto iter = m_pid_cache.find(pid);
    if (iter != m_pid_cache.end())
    {
        iter->second.last_used = now;
        return iter->second.app;
    }
    PidEntry entry;
    entry.last_used = now;
    std::wstring path;
    ULONGLONG create_time = 0;
    const bool alive = QueryProcess(pid, path, create_time);
    auto start = starts.find(pid);
    if (start != starts.end() && (!alive || (start->second.create_time != 0 && create_time != start->second.create_time)))
    {
        //exited already (or the PID is a newer process): the start event names it
        path = NtPathToDosPath(start->second.nt_path);
        create_time = start->second.create_time;
    }
    else if (!alive)
    {
        path.clear();
    }
    {
        std::lock_guard<std::mutex> data(m_data_lock);
        if (path.empty())
        {
            entry.app = AppIndexLocked(Kind::Unknown, std::wstring());
            entry.expire_tick = now + UNKNOWN_PID_RETRY_MS;
            m_unknown_pids++;
        }
        else
        {
            entry.app = AppIndexLocked(Kind::App, path);
            entry.create_time = create_time;
        }
    }
    m_pid_cache[pid] = entry;
    return entry.app;
}

void CNetAppTracker::SweepPidCache(unsigned long long now)
{
    for (auto iter = m_pid_cache.begin(); iter != m_pid_cache.end();)
    {
        const PidEntry& entry = iter->second;
        if ((entry.expire_tick != 0 && now > entry.expire_tick) || now - entry.last_used > PID_IDLE_DROP_MS)
            iter = m_pid_cache.erase(iter);
        else
            ++iter;
    }
}

void CNetAppTracker::FoldLocked(bool final_fold)
{
    LARGE_INTEGER begin{}, end{}, frequency{};
    ::QueryPerformanceCounter(&begin);
    const ULONGLONG now = ::GetTickCount64();

    std::unordered_map<unsigned long, PendingBytes> bytes;
    std::unordered_map<unsigned long, PendingStart> starts;
    std::vector<unsigned long> stops;
    ::AcquireSRWLockExclusive(&m_pending_lock);
    bytes.swap(m_pending);
    starts.swap(m_pending_starts);
    stops.swap(m_pending_stops);
    ::ReleaseSRWLockExclusive(&m_pending_lock);

    //A start event means a new process for that PID: forget what the cache knew about the old one.
    //Then resolve the new processes now, while they are alive, so a short-lived one keeps its name.
    for (const auto& start : starts)
        m_pid_cache.erase(start.first);
    for (const auto& start : starts)
    {
        if (bytes.find(start.first) == bytes.end())
            ResolvePid(start.first, now, starts);
    }

    std::unordered_map<int, Totals> per_app;
    for (const auto& item : bytes)
    {
        const int app = ResolvePid(item.first, now, starts);
        Totals& totals = per_app[app];
        totals.up += item.second.up;
        totals.down += item.second.down;
    }

    //Exited processes: keep the entry a little longer for events still in the buffers
    for (unsigned long pid : stops)
    {
        auto iter = m_pid_cache.find(pid);
        if (iter != m_pid_cache.end() && iter->second.expire_tick == 0)
            iter->second.expire_tick = now + STOPPED_PID_GRACE_MS;
    }
    if (now - m_last_sweep_tick >= SWEEP_INTERVAL_MS)
    {
        m_last_sweep_tick = now;
        SweepPidCache(now);
    }

    for (const auto& item : per_app)
        DescribeLocked(item.first);

    std::vector<std::pair<int, Totals>> add(per_app.begin(), per_app.end());
    const ULONGLONG elapsed = (m_last_fold_tick == 0 ? 1000 : now - m_last_fold_tick);
    m_last_fold_tick = now;
    Accumulate(add, elapsed);

    if (final_fold)
        m_fold_needed = false;      //the session is stopped (Shutdown / SetEnabled(false))

    ::QueryPerformanceCounter(&end);
    ::QueryPerformanceFrequency(&frequency);
    m_folds++;
    if (frequency.QuadPart > 0)
        m_fold_us += static_cast<unsigned long long>((end.QuadPart - begin.QuadPart) * 1000000 / frequency.QuadPart);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Data

void CNetAppTracker::Accumulate(const std::vector<std::pair<int, Totals>>& add, unsigned long long elapsed_ms)
{
    std::lock_guard<std::mutex> data(m_data_lock);
    const int today = TodayNumber();
    bool changed = false;
    if (today != m_today)
    {
        OnDayChangedLocked(today);
        changed = true;
    }
    if (!add.empty())
    {
        DayMap& day = m_days[today];
        for (const auto& item : add)
        {
            Totals& totals = day[item.first];
            totals.up += item.second.up;
            totals.down += item.second.down;
        }
        if (m_since < 0 || m_since > today)
            m_since = today;
        m_dirty = true;
        changed = true;
    }
    //Live rates (bytes per second over this tick)
    if (!m_live.empty() || !add.empty())
        changed = true;
    m_live.clear();
    const unsigned long long ms = (std::max<unsigned long long>)(elapsed_ms, 1);
    for (const auto& item : add)
        m_live.emplace_back(item.first, Totals{ item.second.up * 1000 / ms, item.second.down * 1000 / ms });
    if (changed)
        m_generation++;
}

void CNetAppTracker::OnDayChangedLocked(int today)
{
    for (auto& day : m_days)
    {
        if (day.first < today)
            CapDayLocked(day.second);
    }
    PruneLocked(today);
    m_today = today;
    m_dirty = true;
    m_save_now = true;      //write the finished day now (SaveLocked, after the fold)
}

void CNetAppTracker::PruneLocked(int today)
{
    const int first_kept = today - KEEP_DAYS + 1;
    while (!m_days.empty() && m_days.begin()->first < first_kept)
        m_days.erase(m_days.begin());
    if (m_since >= 0 && m_since < first_kept)
        m_since = m_days.empty() ? -1 : m_days.begin()->first;
}

void CNetAppTracker::CapDayLocked(DayMap& day)
{
    if (day.size() <= MAX_APPS_PER_DAY)
        return;
    const int other = AppIndexLocked(Kind::Other, std::wstring());
    std::vector<std::pair<int, Totals>> items;
    Totals other_totals;
    for (const auto& item : day)
    {
        if (item.first == other)
        {
            other_totals.up += item.second.up;
            other_totals.down += item.second.down;
        }
        else
        {
            items.push_back(item);
        }
    }
    std::sort(items.begin(), items.end(), [](const std::pair<int, Totals>& a, const std::pair<int, Totals>& b) {
        return a.second.up + a.second.down > b.second.up + b.second.down;
    });
    const size_t keep = MAX_APPS_PER_DAY - 1;      //+ "Other"
    day.clear();
    for (size_t i = 0; i < items.size(); i++)
    {
        if (i < keep)
        {
            day.emplace(items[i].first, items[i].second);
        }
        else
        {
            other_totals.up += items[i].second.up;
            other_totals.down += items[i].second.down;
        }
    }
    day[other] = other_totals;
}

bool CNetAppTracker::LoadFile()
{
    //m_fold_lock held (Start)
    std::string raw;
    std::wstring path;
    {
        std::lock_guard<std::mutex> data(m_data_lock);
        path = m_path;
    }
    if (path.empty() || !ReadWholeFile(path, raw))
        return false;
    if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF && static_cast<unsigned char>(raw[1]) == 0xBB && static_cast<unsigned char>(raw[2]) == 0xBF)
        raw.erase(0, 3);
    const std::wstring content = FromUtf8(raw);

    std::lock_guard<std::mutex> data(m_data_lock);
    std::unordered_map<int, int> file_ids;       //id in the file -> m_apps index
    int current_day = -1;
    bool header_ok = false;
    size_t pos = 0;
    while (pos < content.size())
    {
        size_t eol = content.find(L'\n', pos);
        if (eol == std::wstring::npos)
            eol = content.size();
        std::wstring line = content.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == L'\r')
            line.pop_back();
        if (line.empty())
            continue;
        const std::vector<std::wstring> f = SplitTabs(line);
        if (!header_ok)
        {
            if (f.size() < 2 || f[0] != FILE_HEADER)
                return false;
            const int version = _wtoi(f[1].c_str());
            if (version != FILE_VERSION)
            {
                //A newer CheckIT wrote it: keep a copy, start a new file
                ::CopyFileW(path.c_str(), (path + L".v" + std::to_wstring(version) + L".bak").c_str(), FALSE);
                return false;
            }
            header_ok = true;
            continue;
        }
        if (f[0] == L"since" && f.size() >= 2)
        {
            int day = 0;
            if (ParseIsoDate(f[1], day))
                m_since = day;
        }
        else if (f[0] == L"app" && f.size() >= 5)
        {
            const int id = _wtoi(f[1].c_str());
            const int kind_value = _wtoi(f[2].c_str());
            const Kind kind = (kind_value >= 0 && kind_value <= 3) ? static_cast<Kind>(kind_value) : Kind::Unknown;
            if (kind == Kind::App && f[3].empty())
                continue;
            const int index = AppIndexLocked(kind, f[3]);
            if (kind == Kind::App && !f[4].empty())
            {
                m_apps[index].display = f[4];       //until the program is seen again in this run (DescribeLocked)
                //(files saved before short names: the full description is saved, the short form is computed here)
                m_apps[index].short_name = CheckitShortAppName(f[4], m_apps[index].path);
            }
            file_ids[id] = index;
        }
        else if (f[0] == L"day" && f.size() >= 2)
        {
            if (!ParseIsoDate(f[1], current_day))
                current_day = -1;
        }
        else if (f[0] == L"d" && f.size() >= 4 && current_day >= 0)
        {
            auto iter = file_ids.find(_wtoi(f[1].c_str()));
            if (iter == file_ids.end())
                continue;
            Totals& totals = m_days[current_day][iter->second];
            totals.up += _wcstoui64(f[2].c_str(), nullptr, 10);
            totals.down += _wcstoui64(f[3].c_str(), nullptr, 10);
        }
    }
    const int today = TodayNumber();
    for (auto& day : m_days)
    {
        if (day.first < today)
            CapDayLocked(day.second);
    }
    PruneLocked(today);
    if (m_since < 0 && !m_days.empty())
        m_since = m_days.begin()->first;
    m_generation++;
    return true;
}

std::string CNetAppTracker::SerializeLocked() const
{
    //Finished days were capped at the day change; today is capped in the copy that is written
    std::vector<std::pair<int, const DayMap*>> days;
    std::deque<DayMap> capped;      //(deque: push_back keeps references valid)
    const int other = [&]() {
        auto iter = m_app_index.find(KEY_OTHER);
        return iter == m_app_index.end() ? -1 : iter->second;
    }();
    for (const auto& day : m_days)
    {
        if (day.second.empty())
            continue;
        if (day.second.size() > MAX_APPS_PER_DAY && other >= 0)
        {
            //cap a copy (needs "Other": CapDayLocked adds it, here only when it exists already; else the day is written whole)
            capped.push_back(day.second);
            const_cast<CNetAppTracker*>(this)->CapDayLocked(capped.back());
            days.emplace_back(day.first, &capped.back());
        }
        else
        {
            days.emplace_back(day.first, &day.second);
        }
    }

    std::unordered_map<int, int> ids;        //m_apps index -> id in the file
    std::vector<int> order;
    for (const auto& day : days)
    {
        for (const auto& item : *day.second)
        {
            if (ids.emplace(item.first, static_cast<int>(order.size())).second)
                order.push_back(item.first);
        }
    }

    std::wstring out;
    out.reserve(64 + order.size() * 96 + days.size() * 16 + days.size() * 24 * 40);
    out += FILE_HEADER;
    out += L"\t" + std::to_wstring(FILE_VERSION) + L"\r\n";
    if (m_since >= 0)
        out += L"since\t" + CUsageHistory::FromDayNumber(m_since).ToIso() + L"\r\n";
    for (size_t i = 0; i < order.size(); i++)
    {
        const App& app = m_apps[order[i]];
        out += L"app\t" + std::to_wstring(i) + L"\t" + std::to_wstring(static_cast<int>(app.kind)) + L"\t" + CleanField(app.path) + L"\t" + CleanField(app.display) + L"\r\n";
    }
    for (const auto& day : days)
    {
        out += L"day\t" + CUsageHistory::FromDayNumber(day.first).ToIso() + L"\r\n";
        for (const auto& item : *day.second)
            out += L"d\t" + std::to_wstring(ids[item.first]) + L"\t" + std::to_wstring(item.second.up) + L"\t" + std::to_wstring(item.second.down) + L"\r\n";
    }
    return ToUtf8(out);
}

bool CNetAppTracker::SaveLocked(bool force)
{
    //m_fold_lock held
    const ULONGLONG now = ::GetTickCount64();
    std::string content;
    std::wstring path;
    {
        std::lock_guard<std::mutex> data(m_data_lock);
        if (m_path.empty())
            return false;
        if (!m_dirty && !force)
            return true;
        const bool due = force || m_save_now || now - m_last_save_tick >= SAVE_INTERVAL_MS || !m_fold_needed.load();
        if (!due)
            return true;
        //A capped copy of today needs "Other" to exist
        if (!m_days.empty() && m_days.rbegin()->second.size() > MAX_APPS_PER_DAY)
            AppIndexLocked(Kind::Other, std::wstring());
        content = SerializeLocked();
        path = m_path;
        m_dirty = false;
        m_save_now = false;
    }
    m_last_save_tick = now;
    const bool ok = WriteFileAtomic(path, content);
    if (!ok)
    {
        std::lock_guard<std::mutex> data(m_data_lock);
        m_dirty = true;     //try again at the next interval
    }
    return ok;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Queries

int CNetAppTracker::PeriodStartDay(Period period, int today) const
{
    switch (period)
    {
    case Period::ThisWeek:
    {
        const int first_day_of_week = CUsageHistory::FirstDayOfWeek();     //0 = Monday
        return today - ((Weekday(today) - first_day_of_week + 7) % 7);
    }
    case Period::ThisMonth:
    {
        UsageDate date = CUsageHistory::FromDayNumber(today);
        date.day = 1;
        return CUsageHistory::DayNumber(date);
    }
    default:
        return today;
    }
}

std::vector<CNetAppTracker::AppUsage> CNetAppTracker::TopApps(Period period, size_t n) const
{
    std::vector<AppUsage> result;
    std::lock_guard<std::mutex> data(m_data_lock);
    auto make = [&](int app, const Totals& totals) {
        AppUsage usage;
        if (app >= 0 && app < static_cast<int>(m_apps.size()))
        {
            const App& info = m_apps[app];
            const std::wstring full = info.display.empty() ? FileNameOf(info.path) : info.display;
            usage.display_name = info.short_name.empty() ? full : info.short_name;
            if (usage.display_name != full)
                usage.description = full;
            usage.exe_path = info.path;
            usage.kind = info.kind;
        }
        usage.up = totals.up;
        usage.down = totals.down;
        usage.total = totals.up + totals.down;
        return usage;
    };
    if (period == Period::Live)
    {
        for (const auto& item : m_live)
            result.push_back(make(item.first, item.second));
    }
    else
    {
        const int today = TodayNumber();
        const int first = PeriodStartDay(period, today);
        std::unordered_map<int, Totals> sums;
        for (auto iter = m_days.lower_bound(first); iter != m_days.end() && iter->first <= today; ++iter)
        {
            for (const auto& item : iter->second)
            {
                Totals& totals = sums[item.first];
                totals.up += item.second.up;
                totals.down += item.second.down;
            }
        }
        result.reserve(sums.size());
        for (const auto& item : sums)
            result.push_back(make(item.first, item.second));
    }
    std::sort(result.begin(), result.end(), [](const AppUsage& a, const AppUsage& b) {
        if (a.total != b.total)
            return a.total > b.total;
        return a.display_name < b.display_name;
    });
    if (n > 0 && result.size() > n)
        result.resize(n);
    return result;
}

CNetAppTracker::AppUsage CNetAppTracker::PeriodTotal(Period period) const
{
    AppUsage sum;
    sum.display_name = L"Total";
    sum.kind = Kind::Other;
    for (const auto& app : TopApps(period, 0))
    {
        sum.up += app.up;
        sum.down += app.down;
    }
    sum.total = sum.up + sum.down;
    return sum;
}

UsageDate CNetAppTracker::TrackedSince() const
{
    std::lock_guard<std::mutex> data(m_data_lock);
    return m_since >= 0 ? CUsageHistory::FromDayNumber(m_since) : UsageDate();
}

UsageDate CNetAppTracker::PeriodStart(Period period) const
{
    std::lock_guard<std::mutex> data(m_data_lock);
    const int today = TodayNumber();
    int first = PeriodStartDay(period == Period::Live ? Period::Today : period, today);
    if (m_since >= 0 && m_since > first)
        first = m_since;
    return CUsageHistory::FromDayNumber(first);
}

CNetAppTracker::Stats CNetAppTracker::GetStats() const
{
    Stats stats;
    stats.events = m_events.load();
    stats.local_events = m_local_events.load();
    stats.process_starts = m_process_starts.load();
    stats.process_stops = m_process_stops.load();
    {
        std::lock_guard<std::mutex> fold(const_cast<std::mutex&>(m_fold_lock));
        stats.folds = m_folds;
        stats.fold_us_total = m_fold_us;
        stats.unknown_pids = m_unknown_pids;
    }
    if (m_status.load() == Status::Running)
    {
        SessionProperties properties;
        if (::ControlTraceW(0, SessionName(), &properties.props, EVENT_TRACE_CONTROL_QUERY) == ERROR_SUCCESS)
        {
            stats.events_lost = properties.props.EventsLost;
            stats.buffers_lost = properties.props.RealTimeBuffersLost;
        }
    }
    return stats;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// --netapps-test <seconds> [--out <file>]

bool CNetAppTracker::ParseTestCommandLine(int& seconds, std::wstring& out_path)
{
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr)
        return false;
    bool found = false;
    seconds = 30;
    for (int i = 1; i < argc; i++)
    {
        if (_wcsicmp(argv[i], L"--netapps-test") == 0)
        {
            found = true;
            if (i + 1 < argc && argv[i + 1][0] != L'-')
                seconds = (std::max)(1, _wtoi(argv[++i]));
        }
        else if (_wcsicmp(argv[i], L"--out") == 0 && i + 1 < argc)
        {
            out_path = argv[++i];
        }
    }
    ::LocalFree(argv);
    if (found && out_path.empty())
    {
        wchar_t temp[MAX_PATH]{};
        ::GetTempPathW(MAX_PATH, temp);
        out_path = std::wstring(temp) + L"CheckIT-netapps-test.txt";
    }
    return found;
}

namespace
{
    // Bytes the physical adapters (hardware interfaces that are up) have received / sent
    void AdapterTotals(ULONG64& in_bytes, ULONG64& out_bytes)
    {
        in_bytes = out_bytes = 0;
        PMIB_IF_TABLE2 table = nullptr;
        if (::GetIfTable2(&table) != NO_ERROR || table == nullptr)
            return;
        for (ULONG i = 0; i < table->NumEntries; i++)
        {
            const MIB_IF_ROW2& row = table->Table[i];
            if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || !row.InterfaceAndOperStatusFlags.HardwareInterface
                || row.InterfaceAndOperStatusFlags.FilterInterface || row.OperStatus != IfOperStatusUp)
                continue;
            in_bytes += row.InOctets;
            out_bytes += row.OutOctets;
        }
        ::FreeMibTable(table);
    }

    // CPU cycles of this process (QueryProcessCycleTime: exact, unlike GetProcessTimes' 15.6 ms clock-tick sampling)
    ULONGLONG ProcessCycles()
    {
        ULONG64 cycles = 0;
        ::QueryProcessCycleTime(::GetCurrentProcess(), &cycles);
        return cycles;
    }

    double CpuMhz()
    {
        DWORD mhz = 0, size = sizeof(mhz);
        if (::RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz", RRF_RT_REG_DWORD, nullptr, &mhz, &size) != ERROR_SUCCESS || mhz == 0)
            mhz = 3000;
        return mhz;
    }

    std::wstring Mb(unsigned long long bytes)
    {
        wchar_t text[64];
        swprintf_s(text, L"%.2f MB", bytes / (1024.0 * 1024.0));
        return text;
    }
}

int CNetAppTracker::RunTest(int seconds, const std::wstring& out_path)
{
    s_test_session = true;      //"CheckIT-NetApps-Test": the live session "CheckIT-NetApps" is never touched
    std::wstring report;
    auto line = [&](const std::wstring& text) { report += text + L"\r\n"; };
    auto write_report = [&]() { WriteFileAtomic(out_path, "\xEF\xBB\xBF" + ToUtf8(report)); };

    wchar_t temp[MAX_PATH]{};
    ::GetTempPathW(MAX_PATH, temp);
    const std::wstring data_path = std::wstring(temp) + L"CheckIT-netapps-test.dat";
    ::DeleteFileW(data_path.c_str());

    BOOL elevated = FALSE;
    {
        HANDLE token = nullptr;
        if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token))
        {
            TOKEN_ELEVATION elevation{};
            DWORD size = 0;
            if (::GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size))
                elevated = elevation.TokenIsElevated;
            ::CloseHandle(token);
        }
    }
    line(L"CheckIT --netapps-test " + std::to_wstring(seconds) + L" s, elevated: " + (elevated ? L"yes" : L"no") + L", data file: " + data_path);
#ifdef _WIN64
    line(L"Build: x64");
#else
    line(L"Build: Win32");
#endif

    //Storage self-test (no session needed): a day change caps yesterday to 200 applications + "Other" and prunes days
    //older than 400, the file round-trips, the period sums add up
    {
        const std::wstring st_path = std::wstring(temp) + L"CheckIT-netapps-selftest.dat";
        ::DeleteFileW(st_path.c_str());
        const int today = TodayNumber();
        unsigned long long yesterday_total = 0;
        std::wstring failures;
        auto check = [&](bool ok, const wchar_t* what) { if (!ok) failures += std::wstring(L" [") + what + L"]"; };
        {
            CNetAppTracker a;
            a.Start(st_path, false);
            {
                std::lock_guard<std::mutex> data(a.m_data_lock);
                a.m_today = today - 1;      //the last tick was yesterday
                for (int i = 0; i < 250; i++)
                {
                    const int app = a.AppIndexLocked(Kind::App, L"C:\\SelfTest\\App" + std::to_wstring(i) + L".exe");
                    a.m_days[today - 1][app] = Totals{ (i + 1) * 1000ULL, (i + 1) * 10ULL };
                    yesterday_total += (i + 1) * 1010ULL;
                }
                const int old = a.AppIndexLocked(Kind::App, L"C:\\SelfTest\\Old.exe");
                a.m_days[today - 500][old] = Totals{ 1, 1 };
                a.m_since = today - 500;
            }
            std::lock_guard<std::mutex> fold(a.m_fold_lock);
            int app_today = 0;
            {
                std::lock_guard<std::mutex> data(a.m_data_lock);
                app_today = a.AppIndexLocked(Kind::App, L"C:\\SelfTest\\Today.exe");
            }
            a.Accumulate({ { app_today, Totals{ 5000, 7000 } } }, 2000);      //today's first fold: the day change
            const auto live = a.TopApps(Period::Live, 0);
            check(live.size() == 1 && live[0].up == 2500 && live[0].down == 3500, L"live rate");
            check(a.SaveLocked(true), L"save");
        }
        CNetAppTracker b;
        b.Start(st_path, false);
        {
            std::lock_guard<std::mutex> data(b.m_data_lock);
            check(b.m_days.count(today - 500) == 0, L"prune 400 days");
            check(b.m_days.count(today - 1) == 1 && b.m_days[today - 1].size() == MAX_APPS_PER_DAY, L"cap 200 per day");
            unsigned long long sum = 0;
            for (const auto& item : b.m_days[today - 1])
                sum += item.second.up + item.second.down;
            check(sum == yesterday_total, L"capped day keeps its total");
            check(b.m_since == today - 1, L"since follows the pruning");
        }
        const auto top_today = b.TopApps(Period::Today, 5);
        check(top_today.size() == 1 && top_today[0].total == 12000 && top_today[0].display_name == L"Today.exe", L"today");
        const auto top_month = b.TopApps(Period::ThisMonth, 0);
        const bool yesterday_in_month = b.PeriodStartDay(Period::ThisMonth, today) <= today - 1;
        check(top_month.size() == (yesterday_in_month ? MAX_APPS_PER_DAY + 1 : 1u), L"month list");
        check(b.PeriodTotal(Period::ThisMonth).total == (yesterday_in_month ? yesterday_total : 0) + 12000, L"month total");
        const auto top_week = b.TopApps(Period::ThisWeek, 3);
        check(top_week.size() >= 1 && top_week.size() <= 3, L"week n");
        check(b.TopApps(Period::ThisWeek, 0).size() == (b.PeriodStartDay(Period::ThisWeek, today) <= today - 1 ? MAX_APPS_PER_DAY + 1 : 1u), L"week list");
        bool other_found = false;
        for (const auto& app : b.TopApps(Period::ThisMonth, 0))
            other_found = other_found || (app.kind == Kind::Other && app.exe_path.empty());
        check(other_found == yesterday_in_month, L"Other row");
        //Short names (the live data file's long ones)
        check(CheckitShortAppName(L"qBittorrent - A Bittorrent Client", L"C:\\Program Files\\qBittorrent\\qbittorrent.exe") == L"qBittorrent", L"short: tagline");
        check(CheckitShortAppName(L"Host Process for Windows Services", L"C:\\Windows\\System32\\svchost.exe") == L"Windows services", L"short: svchost");
        check(CheckitShortAppName(L"Microsoft Defender Antimalware Service", L"C:\\ProgramData\\Microsoft\\Windows Defender\\Platform\\MsMpEng.exe",
            L"Microsoft\u00AE Windows\u00AE Operating System") == L"Defender Antimalware Service", L"short: vendor prefix");
        check(CheckitShortAppName(L"Microsoft Cross Device Service", L"C:\\Windows\\CrossDeviceService.exe") == L"Cross Device Service", L"short: long Microsoft");
        check(CheckitShortAppName(L"NVIDIA App", L"C:\\Program Files\\NVIDIA Corporation\\NVIDIA App\\CEF\\NVIDIA App.exe") == L"NVIDIA App", L"short: kept");
        check(CheckitShortAppName(L"Git for Windows", L"C:\\Program Files\\Git\\git.exe") == L"Git for Windows", L"short: kept 2");
        check(CheckitShortAppName(L"Contoso Super Synchronisation Background Agent", L"C:\\x\\agent.exe", L"Contoso Sync\u2122") == L"Contoso Sync", L"short: product name");
        line(L"Storage self-test: " + (failures.empty() ? std::wstring(L"PASS") : L"FAIL" + failures));
        b.Shutdown();
        ::DeleteFileW(st_path.c_str());
    }

    std::unique_ptr<CNetAppTracker> tracker = std::make_unique<CNetAppTracker>();
    const ULONGLONG cpu_start = ProcessCycles();
    const ULONGLONG start_tick = ::GetTickCount64();
    tracker->Start(data_path, true);
    while (tracker->GetStatus() == Status::Starting && ::GetTickCount64() - start_tick < 5000)
        ::Sleep(20);
    const ULONGLONG startup_ms = ::GetTickCount64() - start_tick;
    line(L"Status: " + std::wstring(StatusName(tracker->GetStatus())) + L" (error " + std::to_wstring(tracker->LastError()) + L"), start-up " + std::to_wstring(startup_ms) + L" ms");
    if (tracker->GetStatus() != Status::Running)
    {
        const int code = (tracker->GetStatus() == Status::NotElevated ? 1 : 2);
        tracker->Shutdown();
        line(L"After Shutdown: " + std::wstring(StatusName(tracker->GetStatus())));
        write_report();
        return code;
    }

    //Baseline: after the first fold (events from before it are not compared)
    ::Sleep(1000);
    tracker->OnTick();
    const AppUsage apps_base = tracker->PeriodTotal(Period::Today);
    ULONG64 adapter_in_base = 0, adapter_out_base = 0;
    AdapterTotals(adapter_in_base, adapter_out_base);
    const ULONGLONG cpu_base = ProcessCycles();
    const ULONGLONG base_tick = ::GetTickCount64();

    line(L"");
    line(L"  t(s)   adapters down / up            apps down / up                top live app");
    for (int s = 1; s <= seconds; s++)
    {
        ::Sleep(1000);
        tracker->OnTick();
        if (s % 5 == 0 || s == seconds)
        {
            ULONG64 in_now = 0, out_now = 0;
            AdapterTotals(in_now, out_now);
            const AppUsage apps = tracker->PeriodTotal(Period::Today);
            const auto live = tracker->TopApps(Period::Live, 1);
            wchar_t text[512];
            swprintf_s(text, L"  %4d   %10s / %-10s   %10s / %-10s   %s %s/s", s,
                Mb(in_now - adapter_in_base).c_str(), Mb(out_now - adapter_out_base).c_str(),
                Mb(apps.down - apps_base.down).c_str(), Mb(apps.up - apps_base.up).c_str(),
                live.empty() ? L"-" : live[0].display_name.c_str(), live.empty() ? L"" : Mb(live[0].total).c_str());
            line(text);
        }
    }
    //Give the last buffers a moment (FlushTimer = 1 s), then the final fold
    ::Sleep(1200);
    tracker->OnTick();
    ULONG64 adapter_in = 0, adapter_out = 0;
    AdapterTotals(adapter_in, adapter_out);
    const ULONGLONG measured_ms = ::GetTickCount64() - base_tick;
    const ULONGLONG cpu_end = ProcessCycles();
    const AppUsage apps_end = tracker->PeriodTotal(Period::Today);
    const ULONG64 adapter_down = adapter_in - adapter_in_base, adapter_up = adapter_out - adapter_out_base;
    const unsigned long long apps_down = apps_end.down - apps_base.down, apps_up = apps_end.up - apps_base.up;

    line(L"");
    wchar_t text[512];
    swprintf_s(text, L"Adapters (hardware, up):   down %s   up %s", Mb(adapter_down).c_str(), Mb(adapter_up).c_str());
    line(text);
    swprintf_s(text, L"Sum of applications:       down %s   up %s   (down %.1f %% of adapters, up %.1f %%)", Mb(apps_down).c_str(), Mb(apps_up).c_str(),
        adapter_down > 0 ? apps_down * 100.0 / adapter_down : 0.0, adapter_up > 0 ? apps_up * 100.0 / adapter_up : 0.0);
    line(text);
    const double mhz = CpuMhz();
    const double cpu_ms = (cpu_end - cpu_base) / (mhz * 1000.0);
    const Stats stats = tracker->GetStats();
    swprintf_s(text, L"CPU of this process (ETW consumer thread + folds + this loop) over %.1f s: %.2f Mcycles = ~%.2f ms at %.0f MHz (%.4f %% of one core, %.2f us per event); start-up %.2f Mcycles",
        measured_ms / 1000.0, (cpu_end - cpu_base) / 1e6, cpu_ms, mhz, measured_ms > 0 ? cpu_ms * 100.0 / measured_ms : 0.0,
        stats.events > 0 ? cpu_ms * 1000.0 / stats.events : 0.0, (cpu_base - cpu_start) / 1e6);
    line(text);
    swprintf_s(text, L"Events: %llu counted, %llu local skipped, %llu process starts, %llu stops; lost %lu events, %lu buffers; %llu unknown PIDs",
        stats.events, stats.local_events, stats.process_starts, stats.process_stops, stats.events_lost, stats.buffers_lost, stats.unknown_pids);
    line(text);
    swprintf_s(text, L"Folds: %llu, %.1f us average", stats.folds, stats.folds > 0 ? static_cast<double>(stats.fold_us_total) / stats.folds : 0.0);
    line(text);

    const ULONGLONG stop_tick = ::GetTickCount64();
    tracker->Shutdown();
    swprintf_s(text, L"Shutdown: %llu ms, status %s", ::GetTickCount64() - stop_tick, StatusName(tracker->GetStatus()));
    line(text);

    //(after Shutdown: its final fold adds what the session still delivered; the saved file has the same)
    line(L"");
    line(L"Top applications today (this run, whole session):");
    const auto top = tracker->TopApps(Period::Today, 15);
    for (const auto& app : top)
    {
        swprintf_s(text, L"  %-40.40s  down %12s  up %12s   %s", app.display_name.c_str(), Mb(app.down).c_str(), Mb(app.up).c_str(), app.exe_path.c_str());
        line(text);
    }
    const UsageDate since = tracker->TrackedSince();
    line(L"Tracked since: " + (since.IsValid() ? since.ToIso() : std::wstring(L"-")) + L", week starts " + tracker->PeriodStart(Period::ThisWeek).ToIso()
        + L", month starts " + tracker->PeriodStart(Period::ThisMonth).ToIso());

    //The leftover check: the session must be gone
    {
        SessionProperties properties;
        const ULONG query = ::ControlTraceW(0, SessionName(), &properties.props, EVENT_TRACE_CONTROL_QUERY);
        line(std::wstring(L"Session after shutdown: ") + (query == ERROR_WMI_INSTANCE_NOT_FOUND ? L"gone" : (L"query returned " + std::to_wstring(query)).c_str()));
    }

    //Persistence: read the file back into a second tracker (not started) and compare
    {
        CNetAppTracker reloaded;
        reloaded.Start(data_path, false);
        const auto again = reloaded.TopApps(Period::Today, 15);
        bool same = again.size() == top.size();
        for (size_t i = 0; same && i < again.size(); i++)
            same = again[i].total == top[i].total && again[i].exe_path == top[i].exe_path;
        line(std::wstring(L"Reload of the data file: ") + (same ? L"identical top list" : L"DIFFERENT top list") + L", status " + StatusName(reloaded.GetStatus()));
        reloaded.Shutdown();
    }
    write_report();
    return 0;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Program names

void CheckitReadVersionNames(const std::wstring& path, std::wstring& description, std::wstring& product_name)
{
    description.clear();
    product_name.clear();
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (size == 0)
        return;
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()))
        return;
    //The file's own languages first, then US English (Unicode / Windows-1252)
    struct LangCodePage { WORD language; WORD code_page; };
    LangCodePage* translations = nullptr;
    UINT length = 0;
    std::vector<std::wstring> blocks;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&translations), &length) && translations != nullptr)
    {
        for (UINT i = 0; i < length / sizeof(LangCodePage); i++)
        {
            wchar_t block[48];
            swprintf_s(block, L"\\StringFileInfo\\%04x%04x\\", translations[i].language, translations[i].code_page);
            blocks.push_back(block);
        }
    }
    blocks.push_back(L"\\StringFileInfo\\040904b0\\");
    blocks.push_back(L"\\StringFileInfo\\040904e4\\");
    auto query = [&](const wchar_t* name) {
        for (const auto& block : blocks)
        {
            wchar_t* value = nullptr;
            UINT value_length = 0;
            if (VerQueryValueW(data.data(), (block + name).c_str(), reinterpret_cast<LPVOID*>(&value), &value_length) && value != nullptr && value_length > 1)
            {
                std::wstring text = Trim(value);
                if (!text.empty())
                    return text;
            }
        }
        return std::wstring();
    };
    description = query(L"FileDescription");
    product_name = query(L"ProductName");
}

std::wstring CheckitShortAppName(const std::wstring& description, const std::wstring& exe_path, const std::wstring& product_name)
{
    const size_t MAX_LENGTH = 28;
    const std::wstring file = ToLower(FileNameOf(exe_path));
    if (file == L"svchost.exe")
        return L"Windows services";
    std::wstring name = Trim(description);
    if (name.empty())
        return name;
    //A trailing tagline: "qBittorrent - A Bittorrent Client", "Foo \x2013 the bar app"
    for (const wchar_t* separator : { L" - ", L" \x2013 ", L" \x2014 " })
    {
        const size_t pos = name.find(separator);
        if (pos != std::wstring::npos && pos >= 2)
        {
            name = Trim(name.substr(0, pos));
            break;
        }
    }
    if (name.size() <= MAX_LENGTH)
        return name;
    //Long: "Microsoft Defender Antimalware Service" -> "Defender Antimalware Service"
    const std::wstring vendor = L"Microsoft ";
    if (name.compare(0, vendor.size(), vendor) == 0 && name.size() > vendor.size() + 3)
    {
        std::wstring rest = Trim(name.substr(vendor.size()));
        if (rest.size() <= MAX_LENGTH)
            return rest;
    }
    //Else a short product name ("Microsoft® Windows® Operating System" says nothing about the program)
    std::wstring product;
    for (wchar_t ch : product_name)
    {
        if (ch != L'\x00AE' && ch != L'\x2122' && ch != L'\x00A9')
            product.push_back(ch);
    }
    for (const wchar_t* mark : { L"(R)", L"(TM)", L"(r)", L"(tm)" })
    {
        size_t pos;
        while ((pos = product.find(mark)) != std::wstring::npos)
            product.erase(pos, wcslen(mark));
    }
    product = Trim(product);
    const std::wstring product_lower = ToLower(product);
    if (!product.empty() && product.size() <= MAX_LENGTH && product.size() < name.size()
        && product_lower.find(L"operating system") == std::wstring::npos && product_lower.find(L"windows") != 0)
        return product;
    return name;
}
