#include "stdafx.h"
#include "WindowsWebExperienceDetector.h"
#ifndef DISABLE_WINDOWS_WEB_EXPERIENCE_DETECTOR
#include <appmodel.h>
#include "DllFunctions.h"
#endif
#include "TrafficMonitor.h"

#ifndef DISABLE_WINDOWS_WEB_EXPERIENCE_DETECTOR
// Package family of the Windows Web Experience Pack, which provides the Windows 11 taskbar "Widgets"
#define WEB_EXPERIENCE_PACKAGE_FAMILY_NAME L"MicrosoftWindows.Client.WebExperience_cw5n1h2txyewy"

static bool DetectWebExperiencePackage()
{
    // GetPackagesByPackageFamily (Windows 8+) is resolved at run time so the program still loads on older systems.
    // Unlike the WinRT PackageManager it needs no COM apartment and does not throw.
    static const CDllFunction<decltype(&::GetPackagesByPackageFamily)> get_packages_by_package_family{ _T("kernel32.dll"), "GetPackagesByPackageFamily" };
    if (!get_packages_by_package_family.HasValue())
        return false;
    UINT32 count{};
    UINT32 buffer_length{};
    LONG rtn = get_packages_by_package_family(WEB_EXPERIENCE_PACKAGE_FAMILY_NAME, &count, nullptr, &buffer_length, nullptr);
    return (rtn == ERROR_SUCCESS || rtn == ERROR_INSUFFICIENT_BUFFER) && count > 0;
}
#endif

bool WindowsWebExperienceDetector::IsDetected() noexcept
{
#ifndef DISABLE_WINDOWS_WEB_EXPERIENCE_DETECTOR
    if (theApp.m_win_version.IsWindows11OrLater())
    {
        // The installed packages do not change while the taskbar window is re-created, so detect only once
        static const bool detected = DetectWebExperiencePackage();
        return detected;
    }
#endif
    return false;
}
