// UsageHistory.cpp: see UsageHistory.h.
#include "stdafx.h"
#include "FluentMessageBox.h"
#include "UsageHistory.h"
#include "HistoryTrafficFile.h"
#include "TrafficMonitor.h"
#include "TrafficMonitorDlg.h"
#include "DetailData.h"
#include "Common.h"
#include "IniHelper.h"
#include <TlHelp32.h>
#include <ShlObj.h>
#include <ShObjIdl.h>
#include <atlbase.h>

namespace
{
    int DaysInMonth(int year, int month)
    {
        static const int DAYS[12]{ 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0))
            return 29;
        return (month >= 1 && month <= 12) ? DAYS[month - 1] : 30;
    }

    // Monday = 0 ... Sunday = 6
    int Weekday(int day_number)
    {
        return ((day_number % 7) + 7 + 3) % 7;      //1970-01-01 was a Thursday
    }

    int WeekStart(int day_number, int first_day_of_week)
    {
        return day_number - ((Weekday(day_number) - first_day_of_week + 7) % 7);
    }

    UsageTotals TotalsOf(const HistoryTraffic& traffic)
    {
        UsageTotals totals;
        if (traffic.mixed)
            totals.unsplit = (traffic.up_kBytes + traffic.down_kBytes) * 1024ULL;
        else
        {
            totals.up = traffic.up_kBytes * 1024ULL;
            totals.down = traffic.down_kBytes * 1024ULL;
        }
        totals.days_with_data = totals.Total() > 0 ? 1 : 0;
        return totals;
    }

    std::wstring FullPath(const std::wstring& path)
    {
        wchar_t buff[MAX_PATH * 2]{};
        DWORD length = GetFullPathNameW(path.c_str(), static_cast<DWORD>(std::size(buff)), buff, nullptr);
        return (length > 0 && length < std::size(buff)) ? std::wstring(buff) : path;
    }

    // Same file (also through another path spelling, a junction or a hard link)
    bool IsSameFile(const std::wstring& a, const std::wstring& b)
    {
        if (a.empty() || b.empty())
            return false;
        if (_wcsicmp(FullPath(a).c_str(), FullPath(b).c_str()) == 0)
            return true;
        auto file_id = [](const std::wstring& path, BY_HANDLE_FILE_INFORMATION& info) {
            HANDLE file = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (file == INVALID_HANDLE_VALUE)
                return false;
            bool ok = GetFileInformationByHandle(file, &info) != FALSE;
            CloseHandle(file);
            return ok;
        };
        BY_HANDLE_FILE_INFORMATION info_a{}, info_b{};
        return file_id(a, info_a) && file_id(b, info_b) && info_a.dwVolumeSerialNumber == info_b.dwVolumeSerialNumber
            && info_a.nFileIndexHigh == info_b.nFileIndexHigh && info_a.nFileIndexLow == info_b.nFileIndexLow;
    }

    std::wstring FolderOf(const std::wstring& path)
    {
        size_t slash = path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
    }

    // The exe path of a Run-key command line: "\"C:\x\TrafficMonitor.exe\" -args" or "C:\x\TrafficMonitor.exe -args"
    std::wstring ExeFromCommandLine(const std::wstring& command)
    {
        std::wstring text = command;
        size_t start = text.find_first_not_of(L" \t");
        if (start == std::wstring::npos)
            return std::wstring();
        text.erase(0, start);
        if (!text.empty() && text[0] == L'"')
        {
            size_t end = text.find(L'"', 1);
            return end == std::wstring::npos ? text.substr(1) : text.substr(1, end - 1);
        }
        std::wstring lower = text;
        for (auto& ch : lower)
            ch = static_cast<wchar_t>(towlower(ch));
        size_t pos = lower.find(L".exe");
        return pos == std::wstring::npos ? text : text.substr(0, pos + 4);
    }

    // Default source: the main window's history
    // GetSummary sets this when it has a usable cached summary: the copy then does not wait for the monitor thread
    // (which holds the history lock while it writes the history file) and reports "busy" instead.
    thread_local bool t_source_try_only = false;
    thread_local bool t_source_busy = false;

    bool MainWindowSource(std::vector<HistoryTraffic>* past_days, unsigned long long& today_up, unsigned long long& today_down)
    {
        CTrafficMonitorDlg* dlg = CTrafficMonitorDlg::Instance();
        if (dlg == nullptr)
            return false;
        if (past_days != nullptr)
        {
            unsigned __int64 up = 0, down = 0;
            if (!dlg->CopyHistoryTraffic(*past_days, up, down, !t_source_try_only))
            {
                t_source_busy = true;
                return false;
            }
            today_up = up;
            today_down = down;
        }
        else
        {
            //64-bit reads of counters the monitor thread writes (atomic on x64); a value one tick old is fine here
            today_up = theApp.m_today_up_traffic;
            today_down = theApp.m_today_down_traffic;
        }
        return true;
    }
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Dates

std::wstring UsageDate::ToIso() const
{
    wchar_t buff[16];
    swprintf_s(buff, L"%04d-%02d-%02d", year, month, day);
    return buff;
}

int CUsageHistory::DayNumber(const UsageDate& date)
{
    //days_from_civil (Howard Hinnant)
    int y = date.year - (date.month <= 2 ? 1 : 0);
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned mp = static_cast<unsigned>(date.month + (date.month > 2 ? -3 : 9));
    const unsigned doy = (153 * mp + 2) / 5 + static_cast<unsigned>(date.day) - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int>(doe) - 719468;
}

UsageDate CUsageHistory::FromDayNumber(int z)
{
    z += 719468;
    const int era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int y = static_cast<int>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    UsageDate date;
    date.day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    date.month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    date.year = y + (date.month <= 2 ? 1 : 0);
    return date;
}

UsageDate CUsageHistory::Today()
{
    SYSTEMTIME now{};
    GetLocalTime(&now);
    UsageDate date;
    date.year = now.wYear;
    date.month = now.wMonth;
    date.day = now.wDay;
    return date;
}

int CUsageHistory::FirstDayOfWeek()
{
    wchar_t buff[8]{};
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, buff, static_cast<int>(std::size(buff))) > 0)
    {
        int value = buff[0] - L'0';
        if (value >= 0 && value <= 6)
            return value;
    }
    return 0;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Summary

CUsageHistory& CUsageHistory::Instance()
{
    static CUsageHistory instance;
    return instance;
}

void CUsageHistory::Invalidate()
{
    std::lock_guard<std::mutex> lock(m_lock);
    m_dirty = true;
}

void CUsageHistory::SetSource(SourceFunc source)
{
    std::lock_guard<std::mutex> lock(m_lock);
    m_source = std::move(source);
    m_dirty = true;
}

UsageSummary CUsageHistory::ComputeBase(const std::vector<HistoryTraffic>& past_days, const UsageDate& today, int first_day_of_week) const
{
    UsageSummary s;
    s.valid = true;
    s.date = today;
    s.first_day_of_week = first_day_of_week;
    const int today_number = DayNumber(today);
    const int week_start = WeekStart(today_number, first_day_of_week);
    s.week_first = FromDayNumber(week_start);
    const int today_month_index = today.year * 12 + (today.month - 1);

    s.last_30_days.resize(30);
    for (int i = 0; i < 30; i++)
    {
        UsageBucket& bucket = s.last_30_days[i];
        bucket.first = bucket.last = FromDayNumber(today_number - 29 + i);
        bucket.current = (i == 29);
    }
    s.last_12_weeks.resize(12);
    for (int i = 0; i < 12; i++)
    {
        UsageBucket& bucket = s.last_12_weeks[i];
        const int start = week_start - 7 * (11 - i);
        bucket.first = FromDayNumber(start);
        bucket.last = FromDayNumber(start + 6);
        bucket.current = (i == 11);
    }
    s.last_12_months.resize(12);
    for (int i = 0; i < 12; i++)
    {
        UsageBucket& bucket = s.last_12_months[i];
        const int index = today_month_index - (11 - i);
        bucket.first.year = bucket.last.year = index / 12;
        bucket.first.month = bucket.last.month = index % 12 + 1;
        bucket.first.day = 1;
        bucket.last.day = DaysInMonth(bucket.last.year, bucket.last.month);
        bucket.current = (i == 11);
    }

    const int last_month_index = today_month_index - 1;
    int first_number = INT_MAX;
    unsigned long long busiest = 0;
    for (const HistoryTraffic& traffic : past_days)
    {
        UsageDate date{ traffic.year, traffic.month, traffic.day };
        if (date.month < 1 || date.month > 12 || date.day < 1 || date.day > 31)
            continue;
        const int number = DayNumber(date);
        if (number >= today_number)
            continue;       //today comes from the live counter; a future date (clock set back) is ignored
        const UsageTotals totals = TotalsOf(traffic);
        if (totals.Total() == 0)
            continue;
        s.all_time.Add(totals);
        if (number == today_number - 1)
            s.yesterday.Add(totals);
        if (number >= week_start)
            s.this_week.Add(totals);
        else if (number >= week_start - 7)
            s.last_week.Add(totals);
        const int month_index = date.year * 12 + (date.month - 1);
        if (month_index == today_month_index)
            s.this_month.Add(totals);
        else if (month_index == last_month_index)
            s.last_month.Add(totals);
        if (date.year == today.year)
            s.this_year.Add(totals);
        else if (date.year == today.year - 1)
            s.last_year.Add(totals);
        const int day_index = number - (today_number - 29);
        if (day_index >= 0 && day_index < 30)
            s.last_30_days[day_index].totals.Add(totals);
        const int weeks_ago = (week_start - WeekStart(number, first_day_of_week)) / 7;
        if (weeks_ago >= 0 && weeks_ago < 12)
            s.last_12_weeks[11 - weeks_ago].totals.Add(totals);
        const int months_ago = today_month_index - month_index;
        if (months_ago >= 0 && months_ago < 12)
            s.last_12_months[11 - months_ago].totals.Add(totals);
        if (totals.Total() > busiest)
        {
            busiest = totals.Total();
            s.busiest_day = date;
            s.busiest_day_totals = totals;
        }
        if (number < first_number)
        {
            first_number = number;
            s.first_day = date;
        }
    }
    return s;
}

UsageSummary CUsageHistory::GetSummary(bool force_refresh)
{
    // m_lock guards only m_base and m_dirty; the history is copied and summed outside it, so no caller waits behind
    // another one's copy. When only the 60 s age asks for a re-read, the copy does not wait for the history lock (the
    // monitor thread may be writing the file): the cached summary is used and the next call tries again.
    const UsageDate today = Today();
    const ULONGLONG tick = GetTickCount64();
    SourceFunc source;
    bool refresh = false, cached_ok = false;
    {
        std::lock_guard<std::mutex> lock(m_lock);
        source = m_source ? m_source : SourceFunc(MainWindowSource);
        cached_ok = !force_refresh && !m_dirty && m_base.valid && DayNumber(m_base.date) == DayNumber(today);
        refresh = !cached_ok || tick - m_base.tick >= 60000;
    }

    unsigned long long today_up = 0, today_down = 0;
    bool have_live = false;
    if (refresh)
    {
        std::vector<HistoryTraffic> past_days;
        t_source_try_only = cached_ok;
        t_source_busy = false;
        const bool copied = source(&past_days, today_up, today_down);
        t_source_try_only = false;
        if (copied)
        {
            UsageSummary base = ComputeBase(past_days, today, FirstDayOfWeek());
            base.history_read_tick = tick;
            std::lock_guard<std::mutex> lock(m_lock);
            m_base.summary = std::move(base);
            m_base.date = today;
            m_base.tick = tick;
            m_base.valid = true;
            m_dirty = false;
            have_live = true;
        }
        else if (!(t_source_busy && cached_ok))
        {
            return UsageSummary();
        }
    }
    if (!have_live && !source(nullptr, today_up, today_down))
        return UsageSummary();

    UsageSummary s;
    {
        std::lock_guard<std::mutex> lock(m_lock);
        if (!m_base.valid)
            return UsageSummary();
        s = m_base.summary;
    }
    UsageTotals live;
    live.up = today_up;
    live.down = today_down;
    live.days_with_data = live.Total() > 0 ? 1 : 0;
    s.today = live;
    for (UsageTotals* totals : { &s.this_week, &s.this_month, &s.this_year, &s.all_time })
        totals->Add(live);
    for (std::vector<UsageBucket>* buckets : { &s.last_30_days, &s.last_12_weeks, &s.last_12_months })
    {
        if (!buckets->empty())
            buckets->back().totals.Add(live);
    }
    if (live.Total() > 0)
    {
        if (live.Total() > s.busiest_day_totals.Total())
        {
            s.busiest_day = today;
            s.busiest_day_totals = live;
        }
        if (!s.first_day.IsValid())
            s.first_day = today;
    }
    return s;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// TrafficMonitor import

std::vector<std::wstring> CUsageHistory::FindTrafficMonitorHistoryFiles()
{
    std::vector<std::wstring> folders;

    //1. %AppData%\TrafficMonitor (TrafficMonitor's default, non-portable settings folder)
    PWSTR appdata = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata)) && appdata != nullptr)
        folders.push_back(std::wstring(appdata) + L"\\TrafficMonitor\\");
    CoTaskMemFree(appdata);

    //2. A running TrafficMonitor.exe (a portable copy keeps its history next to the exe)
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot != INVALID_HANDLE_VALUE)
    {
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry))
        {
            if (_wcsicmp(entry.szExeFile, L"TrafficMonitor.exe") != 0)
                continue;
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
            if (process == nullptr)
                continue;
            wchar_t path[MAX_PATH * 2]{};
            DWORD size = static_cast<DWORD>(std::size(path));
            if (QueryFullProcessImageNameW(process, 0, path, &size))
                folders.push_back(FolderOf(path));
            CloseHandle(process);
        }
        CloseHandle(snapshot);
    }

    //3. TrafficMonitor's autostart entry (the Run keys)
    for (HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE })
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &key) != ERROR_SUCCESS)
            continue;
        for (DWORD i = 0;; i++)
        {
            wchar_t name[256]{};
            DWORD name_size = static_cast<DWORD>(std::size(name));
            wchar_t data[1024]{};
            DWORD data_size = sizeof(data) - sizeof(wchar_t);
            DWORD type = 0;
            LONG result = RegEnumValueW(key, i, name, &name_size, nullptr, &type, reinterpret_cast<LPBYTE>(data), &data_size);
            if (result == ERROR_NO_MORE_ITEMS)
                break;
            if (result != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ))
                continue;
            std::wstring exe = ExeFromCommandLine(data);
            if (exe.size() >= 18 && _wcsicmp(exe.c_str() + exe.size() - 18, L"TrafficMonitor.exe") == 0)
                folders.push_back(FolderOf(exe));
        }
        RegCloseKey(key);
    }

    std::vector<std::wstring> files;
    for (const auto& folder : folders)
    {
        if (folder.empty())
            continue;
        std::wstring file = FullPath(folder + L"history_traffic.dat");
        if (!CCommon::FileExist(file.c_str()) || IsSameFile(file, theApp.m_history_traffic_path))
            continue;
        bool duplicate = false;
        for (const auto& known : files)
            duplicate |= IsSameFile(known, file);
        if (!duplicate)
            files.push_back(file);
    }
    return files;
}

bool CUsageHistory::ReadHistoryFile(const std::wstring& path, std::vector<HistoryTraffic>& days, std::wstring* error)
{
    days.clear();
    if (!CCommon::FileExist(path.c_str()))
    {
        if (error != nullptr)
            *error = L"The file does not exist: " + path;
        return false;
    }
    CHistoryTrafficFile file(path);
    file.Load();
    for (const HistoryTraffic& traffic : file.GetTraffics())
    {
        if (traffic.kBytes() > 0)
            days.push_back(traffic);
    }
    if (days.empty())
    {
        if (error != nullptr)
            *error = L"The file has no usage records: " + path;
        return false;
    }
    return true;
}

CUsageHistory::ImportResult CUsageHistory::ImportTrafficMonitorHistory(const std::wstring& path, CHistoryTrafficFile* target)
{
    ImportResult result;
    const std::wstring own_path = target != nullptr ? target->GetFilePath() : theApp.m_history_traffic_path;
    if (IsSameFile(path, own_path))
    {
        result.error = L"This is CheckIT's own usage history.";
        return result;
    }
    std::vector<HistoryTraffic> days;
    if (!ReadHistoryFile(path, days, &result.error))
        return result;
    result.days_read = static_cast<int>(days.size());
    int first = INT_MAX, last = INT_MIN;
    for (const auto& day : days)
    {
        UsageDate date{ day.year, day.month, day.day };
        const int number = DayNumber(date);
        if (number < first)
        {
            first = number;
            result.first = date;
        }
        if (number > last)
        {
            last = number;
            result.last = date;
        }
    }
    if (target != nullptr)
    {
        target->MergeKeepLarger(days, result.days_added, result.days_updated);
    }
    else
    {
        CTrafficMonitorDlg* dlg = CTrafficMonitorDlg::Instance();
        if (dlg == nullptr)
        {
            result.error = L"CheckIT's main window is not running.";
            return result;
        }
        dlg->MergeHistoryTraffic(days, result.days_added, result.days_updated);
    }
    result.days_unchanged = (std::max)(0, result.days_read - result.days_added - result.days_updated);
    result.ok = true;
    Invalidate();
    if (target == nullptr)
        SaveLastImport(result);
    return result;
}

void CUsageHistory::SaveLastImport(const ImportResult& result)
{
    // [usage] last_import_*: shown on Settings > Network & usage (theApp.SaveConfig keeps unknown keys of the file)
    CIniHelper ini{ theApp.m_config_path };
    ini.WriteString(L"usage", L"last_import_date", Today().ToIso());
    ini.WriteInt(L"usage", L"last_import_days", result.days_read);
    ini.WriteInt(L"usage", L"last_import_added", result.days_added);
    ini.WriteInt(L"usage", L"last_import_updated", result.days_updated);
    ini.WriteBool(L"usage", L"import_offered", true);
    ini.Save();
}

bool CUsageHistory::GetLastImport(std::wstring& date, int& days, int& added, int& updated)
{
    CIniHelper ini{ theApp.m_config_path };
    date = ini.GetString(L"usage", L"last_import_date", L"");
    days = ini.GetInt(L"usage", L"last_import_days", 0);
    added = ini.GetInt(L"usage", L"last_import_added", 0);
    updated = ini.GetInt(L"usage", L"last_import_updated", 0);
    return !date.empty();
}

void CUsageHistory::OfferTrafficMonitorImport(HWND owner)
{
    // Once per config: [usage] import_offered. Only local files are looked at (no network).
    {
        CIniHelper ini{ theApp.m_config_path };
        if (ini.GetBool(L"usage", L"import_offered", false))
            return;
    }
    const std::vector<std::wstring> candidates = FindTrafficMonitorHistoryFiles();
    if (candidates.empty())
        return;     // asked again on a later start, when TrafficMonitor may have been installed
    {
        CIniHelper ini{ theApp.m_config_path };
        ini.WriteBool(L"usage", L"import_offered", true);
        ini.Save();
    }
    const std::wstring title = CCommon::LoadText(IDS_USAGE_IMPORT_TITLE).GetString();
    const CString question = CCommon::LoadTextFormat(L"TXT_USAGE_IMPORT_OFFER", { candidates.front().c_str() });
    if (CheckitMessageBox(owner, title, question.GetString(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1) != IDYES)
        return;
    CWaitCursor wait_cursor;
    const ImportResult result = ImportTrafficMonitorHistory(candidates.front());
    CString message;
    UINT icon = MB_ICONINFORMATION;
    if (result.ok)
        message = CCommon::LoadTextFormat(IDS_USAGE_IMPORT_DONE, { result.days_read, result.first.ToIso().c_str(), result.last.ToIso().c_str(),
            result.days_added, result.days_updated, result.days_unchanged });
    else
    {
        message = CCommon::LoadTextFormat(IDS_USAGE_IMPORT_FAILED, { candidates.front().c_str(), result.error.c_str() });
        icon = MB_ICONWARNING;
    }
    CheckitMessageBox(owner, title, message.GetString(), MB_OK | icon);
}

void CUsageHistory::ImportTrafficMonitorHistoryInteractive(HWND owner)
{
    const std::wstring title = CCommon::LoadText(IDS_USAGE_IMPORT_TITLE).GetString();
    const std::vector<std::wstring> candidates = FindTrafficMonitorHistoryFiles();

    std::wstring path;
    {
        CComPtr<IFileOpenDialog> dialog;
        if (FAILED(dialog.CoCreateInstance(CLSID_FileOpenDialog)) || dialog == nullptr)
            return;
        const std::wstring history_type = CCommon::LoadText(IDS_USAGE_IMPORT_FILE_TYPE).GetString();
        const std::wstring all_type = CCommon::LoadText(IDS_USAGE_IMPORT_ALL_FILES).GetString();
        const COMDLG_FILTERSPEC types[]{ { history_type.c_str(), L"history_traffic.dat;*.dat" }, { all_type.c_str(), L"*.*" } };
        dialog->SetFileTypes(static_cast<UINT>(std::size(types)), types);
        dialog->SetTitle(title.c_str());
        dialog->SetOptions(FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_DONTADDTORECENT);
        if (!candidates.empty())
        {
            CComPtr<IShellItem> folder;
            if (SUCCEEDED(SHCreateItemFromParsingName(FolderOf(candidates.front()).c_str(), nullptr, IID_PPV_ARGS(&folder))))
                dialog->SetFolder(folder);
            dialog->SetFileName(L"history_traffic.dat");
        }
        if (FAILED(dialog->Show(owner)))
            return;     //cancelled
        CComPtr<IShellItem> item;
        PWSTR file = nullptr;
        if (FAILED(dialog->GetResult(&item)) || item == nullptr || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &file)) || file == nullptr)
            return;
        path = file;
        CoTaskMemFree(file);
    }

    CWaitCursor wait_cursor;
    const ImportResult result = ImportTrafficMonitorHistory(path);
    CString message;
    UINT icon = MB_ICONINFORMATION;
    if (result.ok)
    {
        message = CCommon::LoadTextFormat(IDS_USAGE_IMPORT_DONE, { result.days_read, result.first.ToIso().c_str(), result.last.ToIso().c_str(),
            result.days_added, result.days_updated, result.days_unchanged });
    }
    else
    {
        message = CCommon::LoadTextFormat(IDS_USAGE_IMPORT_FAILED, { path.c_str(), result.error.c_str() });
        icon = MB_ICONWARNING;
    }
    CheckitMessageBox(owner, title, message.GetString(), MB_OK | icon);
}
