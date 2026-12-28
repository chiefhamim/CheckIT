// ReadingsLog.cpp: see ReadingsLog.h.
#include "stdafx.h"
#include "ReadingsLog.h"
#include "TrafficMonitor.h"
#include "IniHelper.h"
#include "CheckitRings.h"
#include <mutex>
#include <thread>
#include <condition_variable>
#include <locale.h>

namespace
{
    const ULONGLONG FLUSH_INTERVAL_MS = 30000;
    const size_t FLUSH_BYTES = 32 * 1024;

#ifdef WITHOUT_TEMPERATURE
    // The lite build reads no sensors: the temperature and fan columns do not exist there (not in the settings page, not
    // in the CSV files; their keys in [logging] columns are ignored)
    const CReadingsLogger::ColumnInfo COLUMNS[]{
        { L"up", "up_Bps" }, { L"down", "down_Bps" }, { L"today_up", "today_up_bytes" }, { L"today_down", "today_down_bytes" },
        { L"cpu", "cpu_pct" }, { L"cpu_clock", "cpu_clock_ghz" },
        { L"gpu", "gpu_pct" },
        { L"ram", "ram_pct" }, { L"ram_used", "ram_used_bytes" },
        { L"disk", "disk_pct" },
    };
#else
    const CReadingsLogger::ColumnInfo COLUMNS[]{
        { L"up", "up_Bps" }, { L"down", "down_Bps" }, { L"today_up", "today_up_bytes" }, { L"today_down", "today_down_bytes" },
        { L"cpu", "cpu_pct" }, { L"cpu_clock", "cpu_clock_ghz" }, { L"cpu_temp", "cpu_temp_c" },
        { L"gpu", "gpu_pct" }, { L"gpu_temp", "gpu_temp_c" },
        { L"ram", "ram_pct" }, { L"ram_used", "ram_used_bytes" }, { L"ram_temp", "ram_temp_c" },
        { L"disk", "disk_pct" }, { L"disk_temp", "disk_temp_c" }, { L"board_temp", "board_temp_c" },
        { L"fans", "fans_rpm" },
    };
#endif
    const size_t COLUMN_COUNT = sizeof(COLUMNS) / sizeof(COLUMNS[0]);

    _locale_t CLocale()
    {
        static _locale_t locale = _create_locale(LC_ALL, "C");
        return locale;
    }

    void AppendFormat(std::string& out, const char* format, ...)
    {
        char buff[128];
        va_list args;
        va_start(args, format);
        int count = _vsnprintf_s_l(buff, sizeof(buff), _TRUNCATE, format, CLocale(), args);
        va_end(args);
        if (count > 0)
            out.append(buff, static_cast<size_t>(count));
    }

    std::string ToUtf8(const std::wstring& text)
    {
        if (text.empty())
            return std::string();
        int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<size_t>((std::max)(0, size)), '\0');
        if (size > 0)
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &result[0], size, nullptr, nullptr);
        return result;
    }

    // A CSV cell: quoted when it has a separator, a quote or a line break
    std::string CsvCell(const std::string& text)
    {
        if (text.find_first_of(",\"\r\n;") == std::string::npos)
            return text;
        std::string result = "\"";
        for (char ch : text)
        {
            if (ch == '"')
                result += '"';
            result += ch;
        }
        result += '"';
        return result;
    }

    bool CreateFolderTree(const std::wstring& folder)
    {
        if (folder.empty())
            return false;
        DWORD attributes = GetFileAttributesW(folder.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES)
            return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        std::wstring path = folder;
        while (!path.empty() && (path.back() == L'\\' || path.back() == L'/'))
            path.pop_back();
        size_t slash = path.find_last_of(L"\\/");
        if (slash != std::wstring::npos && slash > 2)
            CreateFolderTree(path.substr(0, slash));
        return CreateDirectoryW(path.c_str(), nullptr) != FALSE || GetLastError() == ERROR_ALREADY_EXISTS;
    }

    // The first line of a file (UTF-8, BOM removed), empty if it cannot be read
    std::string ReadFirstLine(const std::wstring& path)
    {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return std::string();
        char buff[2048]{};
        DWORD read = 0;
        ReadFile(file, buff, sizeof(buff) - 1, &read, nullptr);
        CloseHandle(file);
        std::string text(buff, read);
        if (text.compare(0, 3, "\xEF\xBB\xBF") == 0)
            text.erase(0, 3);
        size_t end = text.find_first_of("\r\n");
        return end == std::string::npos ? text : text.substr(0, end);
    }

    bool AppendToFile(const std::wstring& path, const std::string& data)
    {
        HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        DWORD written = 0;
        bool ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
        CloseHandle(file);
        return ok;
    }
}

struct CReadingsLogger::Impl
{
    mutable std::mutex lock;            // settings, pending, queue, writer state
    ReadingsLogSettings settings;
    std::vector<size_t> columns;        // indexes into COLUMNS
    std::string header;                 // "time,up_Bps,..." + "\r\n"

    // Monitor side
    ULONGLONG last_sample_tick{};
    ULONGLONG last_flush_tick{};
    std::string pending;                // lines of pending_day not handed to the writer yet
    std::wstring pending_day;           // "2026-11-27"
    std::string pending_header;

    // Writer
    struct Batch
    {
        std::wstring day;
        std::string header;
        std::string lines;
        std::wstring folder;
        int max_days{};
    };
    std::vector<Batch> queue;
    std::condition_variable wake;
    std::condition_variable idle;
    std::thread writer;
    bool stop{};
    bool busy{};
    std::wstring current_file;          // written last
    std::wstring current_day;
    std::string current_header;
    std::wstring last_cleanup_day;

    void ParseColumns()
    {
        columns.clear();
        std::wstring text = settings.columns;
        for (auto& ch : text)
            ch = static_cast<wchar_t>(towlower(ch));
        bool all = text.empty() || text == L"all";
        for (size_t i = 0; i < COLUMN_COUNT; i++)
        {
            if (all)
            {
                columns.push_back(i);
                continue;
            }
            //whole keys in the comma separated list
            std::wstring key = COLUMNS[i].key;
            size_t pos = 0;
            while ((pos = text.find(key, pos)) != std::wstring::npos)
            {
                bool start_ok = (pos == 0 || text[pos - 1] == L',' || text[pos - 1] == L' ');
                size_t end = pos + key.size();
                bool end_ok = (end == text.size() || text[end] == L',' || text[end] == L' ');
                if (start_ok && end_ok)
                {
                    columns.push_back(i);
                    break;
                }
                pos = end;
            }
        }
        header = "time";
        for (size_t index : columns)
        {
            header += ',';
            header += COLUMNS[index].header;
        }
        header += "\r\n";
    }

    std::wstring Folder() const
    {
        std::wstring folder = settings.folder;
        if (folder.empty())
            folder = theApp.m_config_dir + L"logs\\";
        else
        {
            wchar_t expanded[MAX_PATH * 2]{};
            if (ExpandEnvironmentStringsW(folder.c_str(), expanded, static_cast<DWORD>(std::size(expanded))) > 0)
                folder = expanded;
        }
        if (!folder.empty() && folder.back() != L'\\' && folder.back() != L'/')
            folder += L'\\';
        return folder;
    }

    // Hands the pending lines to the writer (lock held)
    void HandOff()
    {
        if (pending.empty())
            return;
        Batch batch;
        batch.day = pending_day;
        batch.header = pending_header;
        batch.lines.swap(pending);
        batch.folder = Folder();
        batch.max_days = settings.max_days;
        queue.push_back(std::move(batch));
        if (!writer.joinable())
        {
            stop = false;
            try
            {
                writer = std::thread([this]() { WriterLoop(); });
            }
            catch (...)
            {
                queue.clear();      //no thread: the lines are dropped rather than written on the monitor thread
                return;
            }
        }
        wake.notify_one();
    }

    void WriterLoop()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::unique_lock<std::mutex> guard(lock);
        while (true)
        {
            wake.wait(guard, [&]() { return stop || !queue.empty(); });
            if (queue.empty() && stop)
                break;
            std::vector<Batch> batches;
            batches.swap(queue);
            busy = true;
            guard.unlock();
            for (const Batch& batch : batches)
                Write(batch);
            guard.lock();
            busy = false;
            idle.notify_all();
        }
    }

    // Writer thread
    void Write(const Batch& batch)
    {
        if (!CreateFolderTree(batch.folder))
            return;
        std::wstring path;
        {
            std::lock_guard<std::mutex> guard(lock);
            if (batch.day == current_day && batch.header == current_header && !current_file.empty())
                path = current_file;
        }
        if (path.empty())
        {
            //Today's file; a -2, -3... file when an existing one has other columns
            for (int number = 1; number < 100; number++)
            {
                std::wstring candidate = batch.folder + L"CheckIT-" + batch.day + (number == 1 ? std::wstring() : L"-" + std::to_wstring(number)) + L".csv";
                if (GetFileAttributesW(candidate.c_str()) == INVALID_FILE_ATTRIBUTES)
                {
                    path = candidate;
                    break;
                }
                std::string first = ReadFirstLine(candidate);
                if (first + "\r\n" == batch.header)
                {
                    path = candidate;
                    break;
                }
            }
            if (path.empty())
                return;
        }
        std::string data;
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
            data = "\xEF\xBB\xBF" + batch.header;
        data += batch.lines;
        if (AppendToFile(path, data))
        {
            std::lock_guard<std::mutex> guard(lock);
            current_file = path;
            current_day = batch.day;
            current_header = batch.header;
        }
        if (batch.max_days > 0 && batch.day != last_cleanup_day)
        {
            last_cleanup_day = batch.day;
            DeleteOldFiles(batch.folder, batch.max_days);
        }
    }

    // Writer thread: CheckIT-*.csv files last written more than max_days ago
    static void DeleteOldFiles(const std::wstring& folder, int max_days)
    {
        FILETIME now_file{};
        GetSystemTimeAsFileTime(&now_file);
        ULARGE_INTEGER now{};
        now.LowPart = now_file.dwLowDateTime;
        now.HighPart = now_file.dwHighDateTime;
        const unsigned long long limit = static_cast<unsigned long long>(max_days) * 24ULL * 3600ULL * 10000000ULL;
        WIN32_FIND_DATAW data{};
        HANDLE find = FindFirstFileW((folder + L"CheckIT-*.csv").c_str(), &data);
        if (find == INVALID_HANDLE_VALUE)
            return;
        do
        {
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
                continue;
            ULARGE_INTEGER written{};
            written.LowPart = data.ftLastWriteTime.dwLowDateTime;
            written.HighPart = data.ftLastWriteTime.dwHighDateTime;
            if (now.QuadPart > written.QuadPart && now.QuadPart - written.QuadPart > limit)
                DeleteFileW((folder + data.cFileName).c_str());
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }

    void FlushAndWait()
    {
        std::unique_lock<std::mutex> guard(lock);
        HandOff();
        if (writer.joinable())
            idle.wait_for(guard, std::chrono::seconds(5), [&]() { return queue.empty() && !busy; });
    }
};

CReadingsLogger& CReadingsLogger::Instance()
{
    static CReadingsLogger instance;
    return instance;
}

CReadingsLogger::CReadingsLogger()
    : m_impl(std::make_unique<Impl>())
{
    m_impl->ParseColumns();
}

CReadingsLogger::~CReadingsLogger()
{
    Shutdown();
}

std::vector<CReadingsLogger::ColumnInfo> CReadingsLogger::AllColumns()
{
    return std::vector<ColumnInfo>(std::begin(COLUMNS), std::end(COLUMNS));
}

void CReadingsLogger::Load(const CIniHelper& ini)
{
    ReadingsLogSettings settings;
    settings.enabled = ini.GetBool(L"logging", L"enabled", false);
    settings.interval_s = ini.GetInt(L"logging", L"interval_s", 5);
    settings.folder = ini.GetString(L"logging", L"folder", L"");
    settings.columns = ini.GetString(L"logging", L"columns", L"all");
    settings.max_days = ini.GetInt(L"logging", L"max_days", 30);
    SetSettings(settings);
}

void CReadingsLogger::SaveTo(CIniHelper& ini) const
{
    ReadingsLogSettings settings = GetSettings();
    ini.WriteBool(L"logging", L"enabled", settings.enabled);
    ini.WriteInt(L"logging", L"interval_s", settings.interval_s);
    ini.WriteString(L"logging", L"folder", settings.folder);
    ini.WriteString(L"logging", L"columns", settings.columns);
    ini.WriteInt(L"logging", L"max_days", settings.max_days);
}

ReadingsLogSettings CReadingsLogger::GetSettings() const
{
    std::lock_guard<std::mutex> guard(m_impl->lock);
    return m_impl->settings;
}

void CReadingsLogger::SetSettings(const ReadingsLogSettings& settings)
{
    std::lock_guard<std::mutex> guard(m_impl->lock);
    ReadingsLogSettings value = settings;
    value.interval_s = (std::max)(1, (std::min)(3600, value.interval_s));
    value.max_days = (std::max)(0, (std::min)(3650, value.max_days));
    if (value.columns.empty())
        value.columns = L"all";
    //What was collected so far goes to the old folder / with the old columns
    m_impl->HandOff();
    m_impl->settings = value;
    m_impl->ParseColumns();
    m_impl->last_sample_tick = 0;
}

bool CReadingsLogger::IsEnabled() const
{
    std::lock_guard<std::mutex> guard(m_impl->lock);
    return m_impl->settings.enabled;
}

bool CReadingsLogger::WantsSensorSnapshot() const
{
    std::lock_guard<std::mutex> guard(m_impl->lock);
    const ReadingsLogSettings& s = m_impl->settings;
#ifdef WITHOUT_TEMPERATURE
    return false;       //no "fans" column in the lite build
#else
    return s.enabled && (s.columns.empty() || s.columns == L"all" || s.columns.find(L"fans") != std::wstring::npos);
#endif
}

void CReadingsLogger::SetEnabled(bool enabled)
{
    {
        std::lock_guard<std::mutex> guard(m_impl->lock);
        m_impl->settings.enabled = enabled;
        m_impl->last_sample_tick = 0;
        if (!enabled)
            m_impl->HandOff();
    }
}

std::wstring CReadingsLogger::GetFolder() const
{
    std::lock_guard<std::mutex> guard(m_impl->lock);
    return m_impl->Folder();
}

std::wstring CReadingsLogger::GetCurrentFile() const
{
    std::lock_guard<std::mutex> guard(m_impl->lock);
    return m_impl->current_file;
}

bool CReadingsLogger::OpenFolder() const
{
    const std::wstring folder = GetFolder();
    if (!CreateFolderTree(folder))
        return false;
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

void CReadingsLogger::OnMonitorTick()
{
    Impl& impl = *m_impl;
    std::vector<size_t> columns;
    //The first readings after start are rates over CheckIT's own start-up (CPU ~50 %, disk ~99 % while it loads its
    //libraries and sensors): leave the first ticks out of the log
    static int ticks_since_start = 0;
    if (ticks_since_start < 3)
    {
        ++ticks_since_start;
        return;
    }
    {
        std::lock_guard<std::mutex> guard(impl.lock);
        if (!impl.settings.enabled)
            return;
        const ULONGLONG tick = GetTickCount64();
        //Half a monitor interval of slack, so a 5 s interval with 1 s ticks does not slip to 6 s
        const ULONGLONG interval = static_cast<ULONGLONG>(impl.settings.interval_s) * 1000ULL;
        const ULONGLONG slack = static_cast<ULONGLONG>((std::max)(0, theApp.m_general_data.monitor_time_span / 2));
        if (impl.last_sample_tick != 0 && tick - impl.last_sample_tick + slack < interval)
        {
            if (tick - impl.last_flush_tick >= FLUSH_INTERVAL_MS)
            {
                impl.last_flush_tick = tick;
                impl.HandOff();
            }
            return;
        }
        impl.last_sample_tick = tick;
        if (impl.last_flush_tick == 0)
            impl.last_flush_tick = tick;
        columns = impl.columns;
    }

    //The line (outside the lock: the readings are theApp's, written by this thread)
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t day[16];
    swprintf_s(day, L"%04u-%02u-%02u", now.wYear, now.wMonth, now.wDay);
    std::string line;
    line.reserve(256);
    AppendFormat(line, "%04u-%02u-%02u %02u:%02u:%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    for (size_t index : columns)
    {
        line += ',';
        const std::wstring key = COLUMNS[index].key;
        auto temperature = [&](float value) {
            if (value > 0.f)
                AppendFormat(line, "%.1f", value);
        };
        auto percent = [&](int value) {
            if (value >= 0)
                AppendFormat(line, "%d", value);
        };
        if (key == L"up")
            AppendFormat(line, "%llu", static_cast<unsigned long long>(theApp.m_out_speed));
        else if (key == L"down")
            AppendFormat(line, "%llu", static_cast<unsigned long long>(theApp.m_in_speed));
        else if (key == L"today_up")
            AppendFormat(line, "%llu", static_cast<unsigned long long>(theApp.m_today_up_traffic));
        else if (key == L"today_down")
            AppendFormat(line, "%llu", static_cast<unsigned long long>(theApp.m_today_down_traffic));
        else if (key == L"cpu")
            percent(theApp.m_cpu_usage);
        else if (key == L"cpu_clock")
        {
            if (theApp.m_cpu_freq > 0.f)
                AppendFormat(line, "%.2f", theApp.m_cpu_freq);
        }
        else if (key == L"cpu_temp")
            temperature(theApp.m_cpu_temperature);
        else if (key == L"gpu")
            percent(theApp.m_gpu_usage);
        else if (key == L"gpu_temp")
            temperature(theApp.m_gpu_temperature);
        else if (key == L"ram")
            percent(theApp.m_memory_usage);
        else if (key == L"ram_used")
        {
            if (theApp.m_used_memory > 0)
                AppendFormat(line, "%llu", static_cast<unsigned long long>(theApp.m_used_memory) * 1024ULL);
        }
        else if (key == L"ram_temp")
            temperature(theApp.m_memory_temperature);
        else if (key == L"disk")
            percent(theApp.m_hdd_usage);
        else if (key == L"disk_temp")
            temperature(theApp.m_hdd_temperature);
        else if (key == L"board_temp")
            temperature(theApp.m_main_board_temperature);
        else if (key == L"fans")
        {
            std::string fans;
            for (const auto& fan : CRingEngine::Instance().GetFans())
            {
                if (!fan.rpm.valid)
                    continue;
                if (!fans.empty())
                    fans += ';';
                fans += ToUtf8(fan.name);
                AppendFormat(fans, "=%.0f", fan.rpm.value);
            }
            line += CsvCell(fans);
        }
    }
    line += "\r\n";

    std::lock_guard<std::mutex> guard(impl.lock);
    if (!impl.settings.enabled)
        return;
    if (impl.pending_day != day || impl.pending_header != impl.header)
    {
        impl.HandOff();         //the previous day / columns go to their own file
        impl.pending_day = day;
        impl.pending_header = impl.header;
    }
    impl.pending += line;
    const ULONGLONG tick = GetTickCount64();
    if (impl.pending.size() >= FLUSH_BYTES || tick - impl.last_flush_tick >= FLUSH_INTERVAL_MS)
    {
        impl.last_flush_tick = tick;
        impl.HandOff();
    }
}

void CReadingsLogger::Shutdown()
{
    Impl& impl = *m_impl;
    impl.FlushAndWait();
    std::thread writer;
    {
        std::lock_guard<std::mutex> guard(impl.lock);
        impl.stop = true;
        writer.swap(impl.writer);
    }
    impl.wake.notify_all();
    if (writer.joinable())
        writer.join();
    std::lock_guard<std::mutex> guard(impl.lock);
    impl.stop = false;
}
