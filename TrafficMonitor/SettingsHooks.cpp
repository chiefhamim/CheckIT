// SettingsHooks.cpp: the Network & usage page's import button calls the usage history through this function
// (no weak default any more: without this file the build fails instead of the button silently doing nothing).
// The Logging page calls CReadingsLogger directly (LoggingSettingsDlg.cpp).

#include "stdafx.h"
#include "NetworkUsageSettingsDlg.h"
#include "UsageHistory.h"

// Network & usage page: "Import from TrafficMonitor..." (file dialog, merge keeping the larger value per day, result box)
extern "C" int CheckIT_ImportTrafficMonitorHistory(HWND owner)
{
    CUsageHistory::Instance().ImportTrafficMonitorHistoryInteractive(owner);
    return 1;   // > 0: the page refreshes its history summary
}

