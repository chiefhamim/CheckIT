#include "stdafx.h"
#include "Win11TaskbarDlg.h"
#include "WindowsSettingHelper.h"
#include <UIAutomation.h>
#include <wrl/client.h>
#include <atomic>
#include <thread>
#include <string>

namespace
{
    // The right edge (screen x) of the taskbar's buttons (Start, Search, Task View, the app buttons). The Windows 11
    // taskbar is XAML: its buttons have no windows, so UI Automation measures them, on a worker thread (a call into
    // Explorer must never block the window that lives inside Explorer's taskbar), at most every few seconds. -1: unknown.
    std::atomic<int> s_buttons_right{ -1 };
    std::atomic<bool> s_measuring{};
    ULONGLONG s_last_measure{};
    constexpr ULONGLONG MEASURE_INTERVAL_MS = 3000;

    int MeasureButtonsRight(HWND taskbar)
    {
        using Microsoft::WRL::ComPtr;
        ComPtr<IUIAutomation> uia;
        if (FAILED(::CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia))) || uia == nullptr)
            return -1;
        ComPtr<IUIAutomationElement> root;
        if (FAILED(uia->ElementFromHandle(taskbar, &root)) || root == nullptr)
            return -1;
        VARIANT type;
        ::VariantInit(&type);
        type.vt = VT_I4;
        type.lVal = UIA_ButtonControlTypeId;
        ComPtr<IUIAutomationCondition> condition;
        ComPtr<IUIAutomationCacheRequest> cache;
        if (FAILED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, type, &condition)) || FAILED(uia->CreateCacheRequest(&cache)))
            return -1;
        cache->AddProperty(UIA_ClassNamePropertyId);
        cache->AddProperty(UIA_AutomationIdPropertyId);
        cache->AddProperty(UIA_BoundingRectanglePropertyId);
        ComPtr<IUIAutomationElementArray> found;
        if (FAILED(root->FindAllBuildCache(TreeScope_Descendants, condition.Get(), cache.Get(), &found)) || found == nullptr)
            return -1;
        int count = 0;
        found->get_Length(&count);
        int right = -1;
        for (int i = 0; i < count; i++)
        {
            ComPtr<IUIAutomationElement> element;
            if (FAILED(found->GetElement(i, &element)) || element == nullptr)
                continue;
            BSTR class_name = nullptr, id = nullptr;
            element->get_CachedClassName(&class_name);
            element->get_CachedAutomationId(&id);
            const std::wstring cls = class_name != nullptr ? class_name : L"";
            const std::wstring aid = id != nullptr ? id : L"";
            ::SysFreeString(class_name);
            ::SysFreeString(id);
            //The tray's buttons (SystemTray.*) and the widgets button (beside the tray on a left-aligned taskbar) do not count
            if (cls != L"Taskbar.TaskListButtonAutomationPeer" && aid != L"StartButton" && aid != L"SearchButton" && aid != L"TaskViewButton")
                continue;
            RECT rect{};
            if (SUCCEEDED(element->get_CachedBoundingRectangle(&rect)) && rect.right > rect.left)
                right = (std::max)(right, static_cast<int>(rect.right));
        }
        return right;
    }

    void RequestButtonsMeasure(HWND taskbar, bool now)
    {
        const ULONGLONG tick = ::GetTickCount64();
        if (taskbar == nullptr || s_measuring || (!now && tick - s_last_measure < MEASURE_INTERVAL_MS))
            return;
        s_last_measure = tick;
        s_measuring = true;
        try
        {
            std::thread([taskbar]()
                {
                    const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                    const int right = MeasureButtonsRight(taskbar);
                    if (SUCCEEDED(hr))
                        ::CoUninitialize();
                    s_buttons_right = right;
                    s_measuring = false;
                }).detach();
        }
        catch (...)
        {
            s_measuring = false;
        }
    }
}

void CWin11TaskbarDlg::AdjustTaskbarWndPos(bool force_adjust)
{
    //The room beside the taskbar buttons changes with their count (the centred buttons move the Start button; on a
    //left-aligned taskbar the measured right edge moves): the layout is computed again for the new room
    RequestButtonsMeasure(m_hTaskbar, force_adjust);
    const int available = GetAvailableWidth();
    if (available != m_last_available)
    {
        const bool first = (m_last_available == INT_MIN);
        m_last_available = available;
        if (!first)
        {
            CalculateWindowSize();
            force_adjust = true;
            Invalidate(FALSE);
        }
    }
    ::GetWindowRect(m_hNotify, m_rcNotify);
    ::GetWindowRect(m_hStart, m_rcStart);
    m_rcStart.MoveToXY(m_rcStart.left - m_rcTaskbar.left, m_rcStart.top - m_rcTaskbar.top);

    //设置窗口大小
    m_rect.right = m_rect.left + m_window_width;
    m_rect.bottom = m_rect.top + m_window_height;

    //Taskbar on the left or right edge (Windows 11 26H2 and later): the items are stacked (the classic vertical layout,
    //CalculateWindowSize) and the window sits centred above the notification area at the bottom (issue #1)
    if (!m_taskbar_on_top_or_bottom)
    {
        if (force_adjust || m_rcNotify.Height() != m_last_notify_width || m_rcNotify.top != m_last_start_pos)
        {
            m_last_notify_width = m_rcNotify.Height();
            m_last_start_pos = m_rcNotify.top;
            const int taskbar_height = m_rcTaskbar.Height();
            int notify_y = m_rcNotify.top - m_rcTaskbar.top;
            //No notification area found (secondary display), or not below the buttons: keep the clock's room free
            if (m_rcNotify.IsRectEmpty() || notify_y <= 0 || notify_y >= taskbar_height)
                notify_y = taskbar_height - DPI(theApp.m_taskbar_data.taskbar_right_space_win11);
            m_rect.MoveToX((std::max)(0, (m_rcTaskbar.Width() - m_rect.Width()) / 2) + DPI(theApp.m_taskbar_data.window_offset_left));
            m_rect.MoveToY((std::max)(0, notify_y - m_rect.Height() - DPI(2)) + DPI(theApp.m_taskbar_data.window_offset_top));
            MoveWindow(m_rect);
        }
        return;
    }
    if (force_adjust || m_rcNotify.Width() != m_last_notify_width || m_rcStart.left != m_last_start_pos)   //如果最小化窗口的宽度改变了，重新设置任务栏窗口的位置
    {
        m_last_notify_width = m_rcNotify.Width();
        m_last_start_pos = m_rcStart.left;
        //任务窗口显示在右侧时，或者Windows11下任务栏左对齐时
        //（Windows11下，如果任务栏设置为左对齐，即使在“任务栏窗口设置”中设置了任务窗口显示在左边，窗口仍然显示在右边）
        if (!theApp.m_taskbar_data.tbar_wnd_on_left || !CWindowsSettingHelper::IsTaskbarCenterAlign())
        {
            ////靠近任务栏图标的情况
            //if (theApp.m_taskbar_data.tbar_wnd_snap && IsTaskbarCloseToIconEnable(theApp.m_taskbar_data.tbar_wnd_on_left))
            //{
            //    m_rect.MoveToX(m_rcMin.right + 2);
            //}
            ////靠近通知区的情况
            //else
            //{
            //通知区窗口的水平位置
            int notify_x_pos = m_rcNotify.left;
            //没有获取到通知区位置的情况
            if (notify_x_pos == 0)
            {
                //Win11副屏没有通知区窗口，这里使用固定的值（88像素的系统时间区域）
                if (m_is_secondary_display)
                    notify_x_pos = m_rcTaskbar.Width() - DPI(88);
                //如果不是副屏，但是仍然没有获取到通知区域的位置，使用配置文件中taskbar_right_space_win11指定的值
                else
                    notify_x_pos = m_rcTaskbar.Width() - DPI(theApp.m_taskbar_data.taskbar_right_space_win11);
            }
            //如果显示了小组件，并且任务栏靠左显示，则留出小组件的位置
            if (theApp.m_taskbar_data.avoid_overlap_with_widgets && CWindowsSettingHelper::IsTaskbarWidgetsBtnShown() && !CWindowsSettingHelper::IsTaskbarCenterAlign())
                m_rect.MoveToX(notify_x_pos - m_rect.Width() + 2 - DPI(theApp.m_taskbar_data.taskbar_left_space_win11));
            else
                m_rect.MoveToX(notify_x_pos - m_rect.Width() + 2);
            //}
        }
        //任务栏窗口显示在左侧时
        else
        {
            //靠近“开始”按钮
            if (theApp.m_taskbar_data.tbar_wnd_snap)
            {
                m_rect.MoveToX(m_rcStart.left - m_rect.Width() - 2);
            }
            //靠近最左侧
            else
            {
                if (CWindowsSettingHelper::IsTaskbarWidgetsBtnShown())
                    m_rect.MoveToX(2 + DPI(theApp.m_taskbar_data.taskbar_left_space_win11));
                else
                    m_rect.MoveToX(2);
            }
        }
        //水平偏移
        m_rect.MoveToX(m_rect.left + DPI(theApp.m_taskbar_data.window_offset_left));
        ////确保水平方向不超出屏幕边界
        //if (m_rect.left < 0)
        //    m_rect.MoveToX(0);
        //if (m_rcTaskbar.Width() > m_rect.Width() && m_rect.right > m_rcTaskbar.Width())
        //    m_rect.MoveToX(m_rcTaskbar.Width() - m_rect.Width());

        //设置任务栏窗口的垂直位置
        //注：这里加上(m_rcTaskbar.Height() - rcStart.Height())用于修正Windows11 build 22621版本后触屏设备任务栏窗口位置不正确的问题。
        //在这种情况下m_rcTaskbar的高度要大于m_rcBar的高度，正常情况下，它们的高度相同
        //但是当任务栏上没有任何图标时，m_rcBar的高度会变为0，因此使用rcStart代替
        m_rect.MoveToY((m_rcStart.Height() - m_rect.Height()) / 2 + (m_rcTaskbar.Height() - m_rcStart.Height()) + DPI(theApp.m_taskbar_data.window_offset_top));
        ////确保垂直方向不超出屏幕边界
        //if (m_rect.top < 0)
        //    m_rect.MoveToY(0);
        //if (m_rcTaskbar.Height() > m_rect.Height() && m_rect.bottom > m_rcTaskbar.Height())
        //    m_rect.MoveToY(m_rcTaskbar.Height() - m_rect.Height());

        MoveWindow(m_rect);
    }
}

int CWin11TaskbarDlg::GetAvailableWidth()
{
    //The room between the taskbar buttons and the notification area (or, for the window left of centred buttons, between
    //the left edge and the Start button). Centred buttons span the Start button to its mirror position; a left-aligned
    //taskbar's buttons end at the right edge UI Automation measured (RequestButtonsMeasure). -1: not known.
    if (m_rcTaskbar.Width() <= 0 || !m_taskbar_on_top_or_bottom)
        return -1;
    const int taskbar_width = m_rcTaskbar.Width();
    const int margin = DPI(4);
    const int offset = DPI(theApp.m_taskbar_data.window_offset_left);
    const bool centred = CWindowsSettingHelper::IsTaskbarCenterAlign();
    const int measured = s_buttons_right.load();
    const int measured_right = measured > 0 ? measured - m_rcTaskbar.left : -1;
    int buttons_right = -1;
    if (centred)
    {
        CRect start;
        ::GetWindowRect(m_hStart, start);
        if (start.IsRectEmpty())
            return -1;
        const int start_left = start.left - m_rcTaskbar.left;
        if (start_left <= 0 || taskbar_width - start_left <= start_left)
            return -1;
        if (theApp.m_taskbar_data.tbar_wnd_on_left)
        {
            //Left of the Start button: snapped to it, or from the left edge (after the widgets button)
            const int left_limit = CWindowsSettingHelper::IsTaskbarWidgetsBtnShown() ? DPI(theApp.m_taskbar_data.taskbar_left_space_win11) : 0;
            return (std::max)(0, start_left - margin - left_limit - 2);
        }
        buttons_right = (std::max)(taskbar_width - start_left, measured_right);
    }
    else
    {
        //Left-aligned: the window is always beside the notification area (AdjustTaskbarWndPos)
        if (measured_right <= 0)
            return -1;
        buttons_right = measured_right;
    }
    //Beside the notification area (AdjustTaskbarWndPos): the window's right edge is fixed
    CRect notify;
    ::GetWindowRect(m_hNotify, notify);
    int notify_x = notify.left - m_rcTaskbar.left;
    if (notify.left == 0)
        notify_x = m_is_secondary_display ? taskbar_width - DPI(88) : taskbar_width - DPI(theApp.m_taskbar_data.taskbar_right_space_win11);
    int right = notify_x + 2 + offset;
    if (!centred && theApp.m_taskbar_data.avoid_overlap_with_widgets && CWindowsSettingHelper::IsTaskbarWidgetsBtnShown())
        right -= DPI(theApp.m_taskbar_data.taskbar_left_space_win11);
    return (std::max)(0, right - buttons_right - margin);
}
void CWin11TaskbarDlg::InitTaskbarWnd()
{
    m_hNotify = ::FindWindowEx(m_hTaskbar, 0, L"TrayNotifyWnd", NULL);
    m_hStart = ::FindWindowEx(m_hTaskbar, nullptr, L"Start", NULL);
    ::GetWindowRect(m_hNotify, m_rcNotify);
}

void CWin11TaskbarDlg::ResetTaskbarPos()
{
}

HWND CWin11TaskbarDlg::GetParentHwnd()
{
    return m_hTaskbar;
}

void CWin11TaskbarDlg::CheckTaskbarOnTopOrBottom()
{
    //Windows 11 26H2 can put the taskbar on the left or right edge again: a taller-than-wide taskbar is vertical (#1)
    CRect rect;
    if (m_hTaskbar != NULL && ::GetWindowRect(m_hTaskbar, rect) && !rect.IsRectEmpty())
        m_taskbar_on_top_or_bottom = (rect.Width() >= rect.Height());
    else
        m_taskbar_on_top_or_bottom = true;
}
