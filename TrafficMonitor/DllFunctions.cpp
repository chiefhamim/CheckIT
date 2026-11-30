#include "stdafx.h"
#include "DllFunctions.h"

CDllFunctions::CDllFunctions()
{
    // shellscalingapi
    m_shcore_module = ::LoadLibrary(_T("Shcore.dll"));
    if (m_shcore_module != NULL)
    {
        m_getDpiForMonitor = (_GetDpiForMonitor)::GetProcAddress(m_shcore_module, "GetDpiForMonitor");
    }
}

CDllFunctions::~CDllFunctions()
{
    if (m_shcore_module != NULL)
    {
        FreeLibrary(m_shcore_module);
        m_shcore_module = NULL;
    }
}

HRESULT CDllFunctions::GetDpiForMonitor(HMONITOR hmonitor, MONITOR_DPI_TYPE dpiType, UINT* dpiX, UINT* dpiY)
{
    if (m_getDpiForMonitor != nullptr)
        return m_getDpiForMonitor(hmonitor, dpiType, dpiX, dpiY);
    return E_NOINTERFACE;
}

#define TRAFFICMONITOR_DEFINE_STATIC_MEMBER_IN_DLL_FUNCTIONS(member_name, ...) \
    decltype(CDllFunctions::member_name) CDllFunctions::member_name(__VA_ARGS__)

TRAFFICMONITOR_DEFINE_STATIC_MEMBER_IN_DLL_FUNCTIONS(
    D3DCompile,
    _T("d3dcompiler_47.dll"), "D3DCompile");

TRAFFICMONITOR_DEFINE_STATIC_MEMBER_IN_DLL_FUNCTIONS(
    DCompositionCreateDevice,
    _T("dcomp.dll"), "DCompositionCreateDevice");

TRAFFICMONITOR_DEFINE_STATIC_MEMBER_IN_DLL_FUNCTIONS(
    CreateDXGIFactory2,
    _T("dxgi.dll"), "CreateDXGIFactory2");

TRAFFICMONITOR_DEFINE_STATIC_MEMBER_IN_DLL_FUNCTIONS(
    GetDpiForWindow,
    _T("user32.dll"), "GetDpiForWindow");

TRAFFICMONITOR_DEFINE_STATIC_MEMBER_IN_DLL_FUNCTIONS(
    GetWindowDpiAwarenessContext,
    _T("user32.dll"), "GetWindowDpiAwarenessContext");

TRAFFICMONITOR_DEFINE_STATIC_MEMBER_IN_DLL_FUNCTIONS(
    AreDpiAwarenessContextsEqual,
    _T("user32.dll"), "AreDpiAwarenessContextsEqual");

UINT CDllFunctions::GetWindowDpi(HWND hWnd)
{
    if (hWnd == NULL || !GetDpiForWindow.HasValue())
        return 0;
    return GetDpiForWindow(hWnd);
}

bool CDllFunctions::IsWindowPerMonitorV2(HWND hWnd)
{
    if (hWnd == NULL || !GetWindowDpiAwarenessContext.HasValue() || !AreDpiAwarenessContextsEqual.HasValue())
        return false;
    DPI_AWARENESS_CONTEXT context = GetWindowDpiAwarenessContext(hWnd);
    return context != NULL && AreDpiAwarenessContextsEqual(context, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}
