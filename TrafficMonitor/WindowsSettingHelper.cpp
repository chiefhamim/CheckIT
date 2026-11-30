#include "stdafx.h"
#include "WindowsSettingHelper.h"
#include "TrafficMonitor.h"

bool CWindowsSettingHelper::m_light_theme{};
bool CWindowsSettingHelper::m_apps_light_theme{ true };
bool CWindowsSettingHelper::IsWindows10LightTheme()
{
    return m_light_theme;
}

void CWindowsSettingHelper::CheckWindows10LightTheme()
{
    if (theApp.m_win_version.IsWindows10OrLater())
    {
        HKEY hKey{};
        DWORD dwThemeData(0);
        DWORD dwAppsThemeData(1);       //apps use the light theme when the value is missing
        LONG lRes = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &hKey);
        if (lRes == ERROR_SUCCESS) {
            GetDWORDRegKeyData(hKey, L"SystemUsesLightTheme", dwThemeData);
            GetDWORDRegKeyData(hKey, L"AppsUseLightTheme", dwAppsThemeData);
            m_light_theme = (dwThemeData != 0);
            m_apps_light_theme = (dwAppsThemeData != 0);
            RegCloseKey(hKey);      //only close the key when it was opened
        }
        else
        {
            m_light_theme = false;
            m_apps_light_theme = true;
        }
    }
    else
    {
        m_light_theme = false;
        m_apps_light_theme = true;
    }
}

bool CWindowsSettingHelper::IsAppsLightTheme()
{
    return m_apps_light_theme;
}

void CWindowsSettingHelper::SetLightThemeForTest(bool light)
{
    m_light_theme = light;
    m_apps_light_theme = light;
}

bool CWindowsSettingHelper::IsThemeChangeSetting(LPCTSTR lpszSection)
{
    //Windows broadcasts WM_SETTINGCHANGE with "ImmersiveColorSet" when the light/dark mode or the accent color changes
    return lpszSection != nullptr && _tcscmp(lpszSection, _T("ImmersiveColorSet")) == 0;
}

bool CWindowsSettingHelper::IsDotNetFramework4Point5Installed()
{
    DWORD netFramewordRelease{};
    if (!GetDWORDRegKeyData(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\NET Framework Setup\\NDP\\v4\\Full", L"Release", netFramewordRelease))
        return false;
    // OpenHardwareMonitorApi targets .NET Framework 4.7.2 (minimum Release key 461808)
    return netFramewordRelease >= 461808;
}

bool CWindowsSettingHelper::IsTaskbarShowingInAllDisplays()
{
    DWORD data{};
    if (!GetDWORDRegKeyData(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"MMTaskbarEnabled", data))
        return true;
    return data != 0;
}

bool CWindowsSettingHelper::IsTaskbarWidgetsBtnShown()
{
    if (!theApp.m_taskbar_data.is_windows_web_experience_detected)
        return false;
    DWORD data{};
    if (!GetDWORDRegKeyData(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"TaskbarDa", data))
        return true;
    return data != 0;
}

bool CWindowsSettingHelper::IsTaskbarCenterAlign()
{
    DWORD data{};
    if (!GetDWORDRegKeyData(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"TaskbarAl", data))
        return true;
    return data != 0;
}

LONG CWindowsSettingHelper::GetDWORDRegKeyData(HKEY hKey, const wstring& strValueName, DWORD& dwValueData)
{
    DWORD dwBufferSize(sizeof(DWORD));
    DWORD dwResult(0);
    LONG lError = ::RegQueryValueExW(hKey, strValueName.c_str(), NULL, NULL, reinterpret_cast<LPBYTE>(&dwResult), &dwBufferSize);
    if (lError == ERROR_SUCCESS)
        dwValueData = dwResult;
    return lError;
}

bool CWindowsSettingHelper::GetDWORDRegKeyData(HKEY keyParent, const wstring& strKeyName, const wstring& strValueName, DWORD& dwValueData)
{
    CRegKey key;
    if (key.Open(keyParent, strKeyName.c_str(), KEY_READ) != ERROR_SUCCESS)
        return false;
    return (key.QueryDWORDValue(strValueName.c_str(), dwValueData) == ERROR_SUCCESS);
}
