#include "stdafx.h"
#include "TaskbarHelper.h"
#include <algorithm>
#include <tuple>

// 存储任务栏信息
struct TaskbarInfo
{
    HWND hwnd;
    CRect monitor_rect;     // rectangle of the monitor the taskbar is on
};

// 枚举显示器的回调函数
static BOOL CALLBACK MonitorEnumProc(HMONITOR hMonitor, HDC hdcMonitor, LPRECT lprcMonitor, LPARAM dwData)
{
    int* monitor_num = reinterpret_cast<int*>(dwData);
    if (lprcMonitor != nullptr && !::IsRectEmpty(lprcMonitor))
        (*monitor_num)++;
    else
        ASSERT(FALSE);
    return TRUE;
}

// 枚举窗口的回调函数
static BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam)
{
    std::vector<TaskbarInfo>* taskbars = reinterpret_cast<std::vector<TaskbarInfo>*>(lParam);
    TCHAR className[256];
    GetClassName(hwnd, className, 256);

    // 检查是否是副显示器的任务栏
    if (_tcscmp(className, _T("Shell_SecondaryTrayWnd")) == 0)
    {
        TaskbarInfo info;
        info.hwnd = hwnd;
        // Use the monitor the taskbar belongs to, so the order is the order of the monitors
        MONITORINFO monitor_info{};
        monitor_info.cbSize = sizeof(monitor_info);
        HMONITOR hMonitor = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        if (hMonitor != NULL && ::GetMonitorInfo(hMonitor, &monitor_info))
            info.monitor_rect = monitor_info.rcMonitor;
        else
            ::GetWindowRect(hwnd, &info.monitor_rect);
        taskbars->push_back(info);
    }

    return TRUE;
}

void CTaskbarHelper::GetAllSecondaryDisplayTaskbar(std::vector<HWND>& secondary_taskbars)
{
    secondary_taskbars.clear();

    // 获取所有任务栏句柄
    std::vector<TaskbarInfo> taskbars;
    EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&taskbars));

    // 按显示器顺序对任务栏排序: by the monitor's left edge, then its top edge (a strict weak ordering).
    // For the usual left-to-right arrangement this keeps the order (and so the saved display index) of earlier versions.
    std::stable_sort(taskbars.begin(), taskbars.end(), [](const TaskbarInfo& a, const TaskbarInfo& b) {
        return std::tie(a.monitor_rect.left, a.monitor_rect.top) < std::tie(b.monitor_rect.left, b.monitor_rect.top);
    });

    //保存任务栏句柄
    for (const auto& taskbar : taskbars)
    {
        secondary_taskbars.push_back(taskbar.hwnd);
    }
}

int CTaskbarHelper::GetDisplayNum()
{
    int monitor_num{};
    EnumDisplayMonitors(NULL, NULL, MonitorEnumProc, reinterpret_cast<LPARAM>(&monitor_num));
    return monitor_num;
}

int CTaskbarHelper::GetSecondaryTaskbarNum()
{
    std::vector<TaskbarInfo> taskbars;
    EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&taskbars));
    return static_cast<int>(taskbars.size());
}
