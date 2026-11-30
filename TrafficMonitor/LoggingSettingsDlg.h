#pragma once
#include "TabDlg.h"
#include "SpinEdit.h"

// Logging settings, [logging] in config.ini (the keys, defaults and ranges of the readings logger, ReadingsLog.h):
//   enabled    = false     write the readings to log files
//   interval_s = 5         seconds between two log lines (1..3600)
//   folder     = ""        log folder; empty = the default, <config folder>\logs
//   max_days   = 30        log files older than this many days are deleted (0..3650, 0 keeps every file)
//   columns    = "all"     the CSV columns ("all" or a comma separated list of CReadingsLogger::AllColumns keys)
//
// The readings logger keeps these settings in memory and theApp.SaveConfig() writes them, so the page reads and
// applies them through CReadingsLogger::GetSettings / SetSettings (applied at once).

struct CLoggingSettings
{
    bool enabled{ false };
    int interval_s{ 5 };
    std::wstring folder;            // empty: GetDefaultFolder()
    int max_days{ 30 };
    std::wstring columns{ L"all" };

    static const int INTERVAL_MIN{ 1 }, INTERVAL_MAX{ 3600 };
    static const int MAX_DAYS_MIN{ 0 }, MAX_DAYS_MAX{ 3650 };

    void Load();                    // from the readings logger
    bool Save() const;              // to the readings logger (applied at once; theApp.SaveConfig() writes config.ini)
    void Normalize();
    std::wstring GetFolder() const; // folder, or the default folder when empty
    static std::wstring GetDefaultFolder();
};

class CLoggingSettingsDlg : public CTabDlg
{
    DECLARE_DYNAMIC(CLoggingSettingsDlg)

public:
    CLoggingSettingsDlg(CWnd* pParent = NULL);
    virtual ~CLoggingSettingsDlg();

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_LOGGING_SETTINGS_DIALOG };
#endif

    const CLoggingSettings& GetData() const { return m_data; }

protected:
    CLoggingSettings m_data;
    CSpinEdit m_interval_edit;
    CSpinEdit m_keep_edit;
    bool m_loaded{};
    std::vector<std::pair<std::wstring, HWND>> m_column_checks;   // column key, its check box
    HWND m_file_desc{};             // "Today's file: ..." under the folder row
    void UpdateFileInfo();

    void ReadControls();
    void EnableControls();
    virtual void OnSettingsApplied() override;
    virtual void SetControlMouseWheelEnable(bool enable) override;

    virtual bool InitializeControls() override;

    virtual void DoDataExchange(CDataExchange* pDX);
    DECLARE_MESSAGE_MAP()
public:
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    afx_msg void OnBnClickedEnable();
    afx_msg void OnBnClickedBrowse();
    afx_msg void OnBnClickedOpen();
    afx_msg void OnBnClickedDefault();
};
