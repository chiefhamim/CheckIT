// LoggingSettingsDlg.cpp: the "Logging" page of the settings window and the [logging] settings (see LoggingSettingsDlg.h)

#include "stdafx.h"
#include "FluentMessageBox.h"
#include "TrafficMonitor.h"
#include "LoggingSettingsDlg.h"
#include "IniHelper.h"
#include "ReadingsLog.h"

// The column check boxes of the "What to log" card (created by the page)
static const UINT IDC_LOG_COLUMN_FIRST = 0xBE40;

/////////////////////////////////////////////////////////////////////////////
// CLoggingSettings

void CLoggingSettings::Load()
{
    const ReadingsLogSettings settings = CReadingsLogger::Instance().GetSettings();
    enabled = settings.enabled;
    interval_s = settings.interval_s;
    folder = settings.folder;
    max_days = settings.max_days;
    columns = settings.columns;
    Normalize();
}

bool CLoggingSettings::Save() const
{
    ReadingsLogSettings settings = CReadingsLogger::Instance().GetSettings();
    settings.enabled = enabled;
    settings.interval_s = interval_s;
    settings.max_days = max_days;
    settings.folder = folder;
    settings.columns = columns.empty() ? std::wstring(L"all") : columns;
    CReadingsLogger::Instance().SetSettings(settings);     // applies at once (starts / stops the writer)
    return true;
}

void CLoggingSettings::Normalize()
{
    interval_s = max(INTERVAL_MIN, min(INTERVAL_MAX, interval_s));
    max_days = max(MAX_DAYS_MIN, min(MAX_DAYS_MAX, max_days));
}

std::wstring CLoggingSettings::GetFolder() const
{
    return folder.empty() ? GetDefaultFolder() : folder;
}

std::wstring CLoggingSettings::GetDefaultFolder()
{
    return theApp.m_config_dir + L"logs";
}

/////////////////////////////////////////////////////////////////////////////
// CLoggingSettingsDlg

IMPLEMENT_DYNAMIC(CLoggingSettingsDlg, CTabDlg)

CLoggingSettingsDlg::CLoggingSettingsDlg(CWnd* pParent /*=NULL*/)
    : CTabDlg(IDD_LOGGING_SETTINGS_DIALOG, pParent)
{
}

CLoggingSettingsDlg::~CLoggingSettingsDlg()
{
}

void CLoggingSettingsDlg::DoDataExchange(CDataExchange* pDX)
{
    CTabDlg::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_SETTINGS_LOG_INTERVAL_EDIT, m_interval_edit);
    DDX_Control(pDX, IDC_SETTINGS_LOG_KEEP_EDIT, m_keep_edit);
}

BEGIN_MESSAGE_MAP(CLoggingSettingsDlg, CTabDlg)
    ON_BN_CLICKED(IDC_SETTINGS_LOG_ENABLE_CHECK, &CLoggingSettingsDlg::OnBnClickedEnable)
    ON_BN_CLICKED(IDC_SETTINGS_LOG_BROWSE_BUTTON, &CLoggingSettingsDlg::OnBnClickedBrowse)
    ON_BN_CLICKED(IDC_SETTINGS_LOG_OPEN_BUTTON, &CLoggingSettingsDlg::OnBnClickedOpen)
    ON_BN_CLICKED(IDC_SETTINGS_LOG_DEFAULT_BUTTON, &CLoggingSettingsDlg::OnBnClickedDefault)
END_MESSAGE_MAP()

bool CLoggingSettingsDlg::InitializeControls()
{
    // Buttons as wide as their (translated) text
    FitButtonsToText({ IDC_SETTINGS_LOG_BROWSE_BUTTON, IDC_SETTINGS_LOG_OPEN_BUTTON, IDC_SETTINGS_LOG_DEFAULT_BUTTON });

    if (IsCardStyle())
    {
        AddCard(L"TXT_SETTINGS_LOGGING_CARD");
        AddRow(RowCtrl(IDC_SETTINGS_LOG_ENABLE_CHECK));
        UseAsRowDescription(RowCtrl(IDC_SETTINGS_LOG_DESC_STATIC));
        AddRow(RowCtrl(IDC_SETTINGS_LOG_INTERVAL_STATIC), nullptr, { RowCtrl(IDC_SETTINGS_LOG_INTERVAL_EDIT), RowCtrl(IDC_SETTINGS_LOG_SECONDS_STATIC) });
        AddRow(RowCtrl(IDC_SETTINGS_LOG_KEEP_STATIC), nullptr, { RowCtrl(IDC_SETTINGS_LOG_KEEP_EDIT), RowCtrl(IDC_SETTINGS_LOG_DAYS_STATIC) });

        // What to log ("log type"): one check box per CSV column; the time is always the first column
        HFONT hFont = reinterpret_cast<HFONT>(::SendDlgItemMessage(m_hWnd, IDC_SETTINGS_LOG_ENABLE_CHECK, WM_GETFONT, 0, 0));
        UINT id = IDC_LOG_COLUMN_FIRST;
        std::vector<HWND> checks;
        for (const auto& column : CReadingsLogger::AllColumns())
        {
            const std::wstring key = column.key;
            std::wstring text_key = L"TXT_LOG_COL_" + key;
            for (auto& ch : text_key)
                ch = static_cast<wchar_t>(towupper(ch));
            CString text = CCommon::LoadText(text_key.c_str());
            if (text.IsEmpty() || text == text_key.c_str())
                text = key.c_str();
            HWND hCheck = ::CreateWindowExW(0, L"Button", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                0, 0, 10, 10, m_hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id++)), AfxGetInstanceHandle(), nullptr);
            if (hCheck == NULL)
                continue;
            if (hFont != NULL)
                ::SendMessage(hCheck, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), FALSE);
            m_column_checks.push_back({ key, hCheck });
            checks.push_back(hCheck);
        }
        AddCard(L"TXT_SETTINGS_LOG_COLUMNS_CARD");
        SettingRow& row = AddRow(CreateRowLabel(L"TXT_SETTINGS_LOG_COLUMNS"), L"TXT_SETTINGS_LOG_COLUMNS_DESC");
        row.below.assign(checks.begin(), checks.end());

        AddCard(L"TXT_SETTINGS_LOG_FOLDER_CARD");
        SettingRow& folder_row = AddRow(CreateRowLabel(L"TXT_SETTINGS_LOG_FOLDER_TITLE"), L"TXT_SETTINGS_LOG_FILE_NONE", {},
            { RowCtrl(IDC_SETTINGS_LOG_FOLDER_EDIT), RowCtrl(IDC_SETTINGS_LOG_BROWSE_BUTTON), RowCtrl(IDC_SETTINGS_LOG_OPEN_BUTTON), RowCtrl(IDC_SETTINGS_LOG_DEFAULT_BUTTON) });
        m_file_desc = folder_row.desc;
    }
    return true;
}

void CLoggingSettingsDlg::UpdateFileInfo()
{
    if (m_file_desc == NULL)
        return;
    // The file written today and its size (a user action opened the page: one file query, no polling)
    const std::wstring file = CReadingsLogger::Instance().GetCurrentFile();
    CString text = CCommon::LoadText(L"TXT_SETTINGS_LOG_FILE_NONE");
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!file.empty() && ::GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &info))
    {
        const ULONGLONG size = (static_cast<ULONGLONG>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
        const size_t slash = file.find_last_of(L"\\/");
        text = CCommon::LoadTextFormat(L"TXT_SETTINGS_LOG_FILE", { (slash == std::wstring::npos ? file : file.substr(slash + 1)).c_str(), CCommon::DataSizeToString(size).GetString() });
    }
    ::SetWindowText(m_file_desc, text);
}

BOOL CLoggingSettingsDlg::OnInitDialog()
{
    CTabDlg::OnInitDialog();

    m_data.Load();
    m_loaded = true;
    CheckDlgButton(IDC_SETTINGS_LOG_ENABLE_CHECK, m_data.enabled ? BST_CHECKED : BST_UNCHECKED);
    m_interval_edit.SetRange(CLoggingSettings::INTERVAL_MIN, CLoggingSettings::INTERVAL_MAX);
    m_interval_edit.SetValue(m_data.interval_s);
    m_keep_edit.SetRange(CLoggingSettings::MAX_DAYS_MIN, CLoggingSettings::MAX_DAYS_MAX);
    m_keep_edit.SetValue(m_data.max_days);
    // The columns: "all", or the listed keys
    {
        const std::wstring list = L"," + m_data.columns + L",";
        const bool all = (m_data.columns == L"all");
        for (const auto& column : m_column_checks)
            ::SendMessage(column.second, BM_SETCHECK, (all || list.find(L"," + column.first + L",") != std::wstring::npos) ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    UpdateFileInfo();
    SetDlgItemText(IDC_SETTINGS_LOG_FOLDER_EDIT, m_data.GetFolder().c_str());
    CEdit* pFolder = static_cast<CEdit*>(GetDlgItem(IDC_SETTINGS_LOG_FOLDER_EDIT));
    if (pFolder != nullptr)
        pFolder->SetCueBanner(CLoggingSettings::GetDefaultFolder().c_str());
    EnableControls();
    return TRUE;
}

void CLoggingSettingsDlg::SetControlMouseWheelEnable(bool enable)
{
    m_interval_edit.SetMouseWheelEnable(enable);
    m_keep_edit.SetMouseWheelEnable(enable);
}

void CLoggingSettingsDlg::EnableControls()
{
    const bool enabled = (IsDlgButtonChecked(IDC_SETTINGS_LOG_ENABLE_CHECK) != 0);
    // Only the edit boxes: disabled static text is drawn embossed in the dark theme
    for (UINT id : { IDC_SETTINGS_LOG_INTERVAL_EDIT, IDC_SETTINGS_LOG_KEEP_EDIT })
    {
        EnableDlgCtrl(id, enabled);
    }
}

void CLoggingSettingsDlg::ReadControls()
{
    if (!m_loaded)
        return;
    m_data.enabled = (IsDlgButtonChecked(IDC_SETTINGS_LOG_ENABLE_CHECK) != 0);
    m_data.interval_s = m_interval_edit.GetValue();
    m_data.max_days = m_keep_edit.GetValue();
    CString folder;
    GetDlgItemText(IDC_SETTINGS_LOG_FOLDER_EDIT, folder);
    folder.Trim();
    // The default folder is stored as "" so that it follows the config folder (portable / AppData)
    if (folder.CompareNoCase(CLoggingSettings::GetDefaultFolder().c_str()) == 0)
        folder.Empty();
    m_data.folder = folder.GetString();
    // Every column checked (or none): "all", so new columns are logged too
    std::wstring columns;
    size_t checked = 0;
    for (const auto& column : m_column_checks)
    {
        if (::SendMessage(column.second, BM_GETCHECK, 0, 0) == BST_CHECKED)
        {
            columns += (columns.empty() ? L"" : L",") + column.first;
            checked++;
        }
    }
    if (!m_column_checks.empty())
        m_data.columns = (checked == 0 || checked == m_column_checks.size()) ? std::wstring(L"all") : columns;
    m_data.Normalize();
}

void CLoggingSettingsDlg::OnOK()
{
    ReadControls();
    if (m_loaded)
        m_data.Save();
    CTabDlg::OnOK();
}

void CLoggingSettingsDlg::OnSettingsApplied()
{
    ReadControls();
    if (m_loaded)
        m_data.Save();
}

void CLoggingSettingsDlg::OnBnClickedEnable()
{
    EnableControls();
}

void CLoggingSettingsDlg::OnBnClickedBrowse()
{
    CString folder;
    GetDlgItemText(IDC_SETTINGS_LOG_FOLDER_EDIT, folder);
    CFolderPickerDialog dlg(folder.IsEmpty() ? nullptr : folder.GetString(), 0, this);
    if (dlg.DoModal() == IDOK)
        SetDlgItemText(IDC_SETTINGS_LOG_FOLDER_EDIT, dlg.GetPathName());
}

void CLoggingSettingsDlg::OnBnClickedOpen()
{
    CString folder;
    GetDlgItemText(IDC_SETTINGS_LOG_FOLDER_EDIT, folder);
    folder.Trim();
    if (folder.IsEmpty())
        folder = CLoggingSettings::GetDefaultFolder().c_str();
    // The folder is created by the logger; open it only when it exists
    const DWORD attributes = ::GetFileAttributes(folder);
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        ShellExecute(NULL, _T("explore"), folder, NULL, NULL, SW_SHOWNORMAL);
    else
        CheckitMessageBox(m_hWnd, CCommon::LoadText(L"TXT_SETTINGS_LOG_FOLDER_MISSING"), MB_ICONINFORMATION | MB_OK);
}

void CLoggingSettingsDlg::OnBnClickedDefault()
{
    SetDlgItemText(IDC_SETTINGS_LOG_FOLDER_EDIT, CLoggingSettings::GetDefaultFolder().c_str());
}
