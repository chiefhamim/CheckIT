#pragma once
class CWindowsSettingHelper
{
public:
    static bool IsWindows10LightTheme();				//判断Windows是否为浅色主题
    static void CheckWindows10LightTheme();
    static bool IsAppsLightTheme();                     // Whether apps use the light theme (AppsUseLightTheme), refreshed by CheckWindows10LightTheme
    static void SetLightThemeForTest(bool light);       // render test (RenderTest.cpp) only: the theme to render, instead of the registry
    static bool IsThemeChangeSetting(LPCTSTR lpszSection);  // Whether a WM_SETTINGCHANGE section means the light/dark theme may have changed
    static bool IsDotNetFramework4Point5Installed();	//判断是否安装了.Net Framework 4.5 (https://docs.microsoft.com/zh-cn/dotnet/framework/migration-guide/how-to-determine-which-versions-are-installed)
    static bool IsTaskbarShowingInAllDisplays();        //是否在所有显示器上显示了任务栏

    //Windows11相关设置
    static bool IsTaskbarWidgetsBtnShown();             //任务栏是否显示了“小组件”按钮
    static bool IsTaskbarCenterAlign();                  //任务栏是否居中

private:
    static LONG GetDWORDRegKeyData(HKEY hKey, const wstring& strValueName, DWORD& dwValueData);
    static bool GetDWORDRegKeyData(HKEY keyParent, const wstring& strKeyName, const wstring& strValueName, DWORD& dwValueData);

private:
    static 	bool m_light_theme;
    static bool m_apps_light_theme;
};

