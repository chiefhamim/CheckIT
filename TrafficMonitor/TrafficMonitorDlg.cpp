
// TrafficMonitorDlg.cpp : 实现文件
//

#include "stdafx.h"
#include "FluentMessageBox.h"
#include "TrafficMonitor.h"
#include "TrafficMonitorDlg.h"
#include "HoverCard.h"
#include <windowsx.h>
#include "afxdialogex.h"
#include "Test.h"
#include "PluginManagerDlg.h"
#include "SetItemOrderDlg.h"
#include "WindowsSettingHelper.h"
#include "DarkModeHelper.h"
#include "PluginInfoDlg.h"
#include "WIC.h"
#include "SupportedRenderEnums.h"
#include "RenderTest.h"
#include "ClassicalTaskbarDlg.h"
#include "Win11TaskbarDlg.h"
#include "WineTaskbarDlg.h"
#include "TaskbarHelper.h"
#include "SkinManager.h"
#include "DetailData.h"
#include "DeviceBattery.h"
#include "BluetoothInfo.h"
#include "WifiInfo.h"
#include "LanDevices.h"
#include "DetailFlyout.h"
#include "CheckitRings.h"
#include "ReadingsLog.h"
#include "CheckitMenu.h"
#include "UsageHistory.h"
#include "NetAppTracker.h"
#include "FluentControls.h"

#define ID_CHECKIT_RELOAD_SETTINGS 0xC4E1     // posted to itself after the settings app sent "reload"
#define THEME_REFRESH_TIMER 1260              // one-shot: the Windows appearance changed (ApplySystemThemeChange)

namespace
{
    constexpr UINT THEME_REFRESH_DELAY_MS = 120;
    const UINT s_checkit_theme_message = Fluent::ThemeChangedMessage();
}
#define ID_CHECKIT_PLUGIN_OPTIONS 0xC4E2      // ... and "plugin_options:<file>"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif



// CTrafficMonitorDlg 对话框

//静态成员初始化
unsigned int CTrafficMonitorDlg::m_WM_TASKBARCREATED{ ::RegisterWindowMessage(_T("TaskbarCreated")) };  //注册任务栏建立的消息

CTrafficMonitorDlg::CTrafficMonitorDlg(CWnd* pParent /*=NULL*/)
    : CDialog(IDD_TRAFFICMONITOR_DIALOG, pParent)
{
    m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
    m_desktop_dc = ::GetDC(NULL);
}

CTrafficMonitorDlg::~CTrafficMonitorDlg()
{
    if (m_pIfTable != nullptr)
        FreeMibTable(m_pIfTable);

    if (m_tBarDlg != nullptr)
    {
        delete m_tBarDlg;
        m_tBarDlg = nullptr;
    }

    ::ReleaseDC(NULL, m_desktop_dc);

    // Destroy notify area icon handles loaded via LoadImage in OnInitDialog
    // LoadImage creates a copy of the icon resource; each must be freed with DestroyIcon
    for (int i = 0; i < MAX_NOTIFY_ICON; i++)
    {
        if (theApp.m_notify_icons[i] != NULL)
        {
            ::DestroyIcon(theApp.m_notify_icons[i]);
            theApp.m_notify_icons[i] = NULL;
        }
    }
}

CTaskBarDlg* CTrafficMonitorDlg::GetTaskbarWindow() const
{
    if (IsTaskbarWndValid())
        return m_tBarDlg;
    else
        return nullptr;
}

CTrafficMonitorDlg* CTrafficMonitorDlg::Instance()
{
    return dynamic_cast<CTrafficMonitorDlg*>(theApp.m_pMainWnd);
}

void CTrafficMonitorDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CTrafficMonitorDlg, CDialog)
    ON_WM_QUERYDRAGICON()
    ON_WM_TIMER()
    ON_WM_RBUTTONUP()
    ON_WM_LBUTTONDOWN()
    ON_COMMAND(ID_NETWORK_INFO, &CTrafficMonitorDlg::OnNetworkInfo)
    ON_COMMAND(ID_ALWAYS_ON_TOP, &CTrafficMonitorDlg::OnAlwaysOnTop)
    ON_WM_INITMENUPOPUP()
    ON_COMMAND(ID_TRANSPARENCY_100, &CTrafficMonitorDlg::OnTransparency100)
    ON_COMMAND(ID_TRANSPARENCY_80, &CTrafficMonitorDlg::OnTransparency80)
    ON_COMMAND(ID_TRANSPARENCY_60, &CTrafficMonitorDlg::OnTransparency60)
    ON_COMMAND(ID_TRANSPARENCY_40, &CTrafficMonitorDlg::OnTransparency40)
    ON_WM_CLOSE()
    ON_WM_INITMENU()
    ON_COMMAND(ID_LOCK_WINDOW_POS, &CTrafficMonitorDlg::OnLockWindowPos)
    ON_WM_MOVE()
    ON_MESSAGE(MY_WM_NOTIFYICON, &CTrafficMonitorDlg::OnNotifyIcon)
    ON_COMMAND(ID_SHOW_NOTIFY_ICON, &CTrafficMonitorDlg::OnShowNotifyIcon)
    ON_WM_DESTROY()
    ON_COMMAND(ID_SHOW_CPU_MEMORY, &CTrafficMonitorDlg::OnShowCpuMemory)
    ON_COMMAND(ID_MOUSE_PENETRATE, &CTrafficMonitorDlg::OnMousePenetrate)
    ON_COMMAND(ID_SHOW_TASK_BAR_WND, &CTrafficMonitorDlg::OnShowTaskBarWnd)
    ON_COMMAND(ID_APP_ABOUT, &CTrafficMonitorDlg::OnAppAbout)
    ON_COMMAND(ID_SHOW_CPU_MEMORY2, &CTrafficMonitorDlg::OnShowCpuMemory2)
    ON_COMMAND(ID_SHOW_MAIN_WND, &CTrafficMonitorDlg::OnShowMainWnd)
    ON_COMMAND(ID_CHANGE_SKIN, &CTrafficMonitorDlg::OnChangeSkin)
    ON_REGISTERED_MESSAGE(m_WM_TASKBARCREATED, &CTrafficMonitorDlg::OnTaskBarCreated)
    ON_COMMAND(ID_TRAFFIC_HISTORY, &CTrafficMonitorDlg::OnTrafficHistory)
    ON_WM_MOUSEMOVE()
    ON_WM_LBUTTONDBLCLK()
    ON_COMMAND(ID_OPTIONS, &CTrafficMonitorDlg::OnOptions)
    ON_COMMAND(ID_CHECKIT_RELOAD_SETTINGS, &CTrafficMonitorDlg::ReloadSettingsFromConfig)
    ON_COMMAND(ID_CHECKIT_PLUGIN_OPTIONS, &CTrafficMonitorDlg::OnCheckitPluginOptions)
    ON_COMMAND(ID_OPTIONS2, &CTrafficMonitorDlg::OnOptions2)
    ON_MESSAGE(WM_EXITMENULOOP, &CTrafficMonitorDlg::OnExitmenuloop)
    ON_COMMAND(ID_CHANGE_NOTIFY_ICON, &CTrafficMonitorDlg::OnChangeNotifyIcon)
    ON_COMMAND(ID_ALOW_OUT_OF_BORDER, &CTrafficMonitorDlg::OnAlowOutOfBorder)
    ON_COMMAND(ID_CHECK_UPDATE, &CTrafficMonitorDlg::OnCheckUpdate)
    ON_MESSAGE(WM_TASKBAR_MENU_POPED_UP, &CTrafficMonitorDlg::OnTaskbarMenuPopedUp)
    ON_COMMAND(ID_SHOW_NET_SPEED, &CTrafficMonitorDlg::OnShowNetSpeed)
    ON_WM_QUERYENDSESSION()
    ON_WM_ENDSESSION()
    ON_WM_PAINT()
    ON_MESSAGE(WM_DPICHANGED, &CTrafficMonitorDlg::OnDpichanged)
    ON_MESSAGE(WM_TASKBAR_WND_CLOSED, &CTrafficMonitorDlg::OnTaskbarWndClosed)
    ON_MESSAGE(WM_MONITOR_INFO_UPDATED, &CTrafficMonitorDlg::OnMonitorInfoUpdated)
    ON_MESSAGE(WM_DISPLAYCHANGE, &CTrafficMonitorDlg::OnDisplaychange)
    ON_WM_EXITSIZEMOVE()
    ON_COMMAND(ID_PLUGIN_MANAGE, &CTrafficMonitorDlg::OnPluginManage)
    ON_MESSAGE(WM_REOPEN_TASKBAR_WND, &CTrafficMonitorDlg::OnReopenTaksbarWnd)
    ON_COMMAND(ID_OPEN_TASK_MANAGER, &CTrafficMonitorDlg::OnOpenTaskManager)
    ON_MESSAGE(WM_SETTINGS_APPLIED, &CTrafficMonitorDlg::OnSettingsApplied)
    ON_WM_COPYDATA()
    ON_COMMAND(ID_DISPLAY_SETTINGS, &CTrafficMonitorDlg::OnDisplaySettings)
    ON_COMMAND_RANGE(ID_TASKBAR_STYLE_CLASSIC, ID_TASKBAR_STYLE_LAST, &CTrafficMonitorDlg::OnTaskbarStyle)
    ON_WM_LBUTTONUP()
    ON_COMMAND(ID_REFRESH_CONNECTION_LIST, &CTrafficMonitorDlg::OnRefreshConnectionList)
    ON_MESSAGE(WM_TABLET_QUERYSYSTEMGESTURESTATUS, &CTrafficMonitorDlg::OnTabletQuerysystemgesturestatus)
    ON_COMMAND(ID_PLUGIN_OPTIONS, &CTrafficMonitorDlg::OnPluginOptions)
    ON_COMMAND(ID_PLUGIN_DETAIL, &CTrafficMonitorDlg::OnPluginDetail)
    ON_COMMAND(ID_PLUGIN_OPTIONS_TASKBAR, &CTrafficMonitorDlg::OnPluginOptionsTaksbar)
    ON_COMMAND(ID_PLUGIN_DETAIL_TASKBAR, &CTrafficMonitorDlg::OnPluginDetailTaksbar)
    ON_WM_POWERBROADCAST()
    ON_WM_DWMCOLORIZATIONCOLORCHANGED()
    ON_WM_SETTINGCHANGE()
    ON_WM_SYSCOLORCHANGE()
    ON_MESSAGE(WM_THEMECHANGED, &CTrafficMonitorDlg::OnThemeChanged)
    ON_REGISTERED_MESSAGE(s_checkit_theme_message, &CTrafficMonitorDlg::OnCheckitThemeChanged)
    ON_MESSAGE(WM_GETOBJECT, &CTrafficMonitorDlg::OnGetObject)
    ON_WM_CONTEXTMENU()
    ON_COMMAND(ID_ANNOUNCE_READINGS, &CTrafficMonitorDlg::OnAnnounceReadings)
ON_WM_MEASUREITEM()
ON_WM_DRAWITEM()
ON_WM_MENUCHAR()
END_MESSAGE_MAP()


CString CTrafficMonitorDlg::GetMouseTipsInfo()
{
    CString tip_info;
    CString temp;
    temp.Format(_T("%s: %s\r\n (%s: %s/%s: %s)"), CCommon::LoadText(IDS_TRAFFIC_USED_TODAY),
        CCommon::KBytesToString((theApp.m_today_up_traffic + theApp.m_today_down_traffic) / 1024u),
        CCommon::LoadText(IDS_UPLOAD), CCommon::KBytesToString(theApp.m_today_up_traffic / 1024u),
        CCommon::LoadText(IDS_DOWNLOAD), CCommon::KBytesToString(theApp.m_today_down_traffic / 1024u)
    );
    tip_info += temp;
    const CSkinFile::Layout& skin_layout{ theApp.m_cfg_data.m_show_more_info ? m_skin.GetLayoutInfo().layout_l : m_skin.GetLayoutInfo().layout_s }; //当前的皮肤布局
    if (!skin_layout.GetItem(TDI_UP).show)      //如果主窗口中没有显示上传速度，则在提示信息中显示上传速度
    {
        temp.Format(_T("\r\n%s: %s/s"), CCommon::LoadText(IDS_UPLOAD),
            CCommon::DataSizeToString(theApp.m_out_speed, theApp.m_main_wnd_data));
        tip_info += temp;
    }
    if (!skin_layout.GetItem(TDI_DOWN).show)
    {
        temp.Format(_T("\r\n%s: %s/s"), CCommon::LoadText(IDS_DOWNLOAD),
            CCommon::DataSizeToString(theApp.m_in_speed, theApp.m_main_wnd_data));
        tip_info += temp;
    }
    if (!skin_layout.GetItem(TDI_CPU).show)
    {
        temp.Format(_T("\r\n%s: %d %%"), CCommon::LoadText(IDS_CPU_USAGE), theApp.m_cpu_usage);
        tip_info += temp;
    }
    if (!skin_layout.GetItem(TDI_MEMORY).show)
    {
        temp.Format(_T("\r\n%s: %s/%s (%d %%)"), CCommon::LoadText(IDS_MEMORY_USAGE),
            CCommon::KBytesToString(theApp.m_used_memory),
            CCommon::KBytesToString(theApp.m_total_memory), theApp.m_memory_usage);
        tip_info += temp;
    }
    else
    {
        temp.Format(_T("\r\n%s: %s/%s"), CCommon::LoadText(IDS_MEMORY_USAGE),
            CCommon::KBytesToString(theApp.m_used_memory),
            CCommon::KBytesToString(theApp.m_total_memory));
        tip_info += temp;
    }
    if (!skin_layout.GetItem(TDI_CPU_FREQ).show && theApp.m_cpu_freq >= 0)
    {
        temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_CPU_FREQ), CCommon::FreqToString(theApp.m_cpu_freq, theApp.m_main_wnd_data));
        tip_info += temp;
    }
    if (!skin_layout.GetItem(TDI_GPU_USAGE).show && theApp.m_gpu_usage >= 0)
    {
        temp.Format(_T("\r\n%s: %d %%"), CCommon::LoadText(IDS_GPU_USAGE), theApp.m_gpu_usage);
        tip_info += temp;
    }
#ifndef WITHOUT_TEMPERATURE
    if (IsTemperatureNeeded())
    {
        if (theApp.m_general_data.IsHardwareEnable(HI_CPU) && !skin_layout.GetItem(TDI_CPU_TEMP).show && theApp.m_cpu_temperature > 0)
        {
            temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_CPU_TEMPERATURE), CCommon::TemperatureToString(theApp.m_cpu_temperature, theApp.m_main_wnd_data));
            tip_info += temp;
        }
        if (theApp.m_general_data.IsHardwareEnable(HI_GPU) && !skin_layout.GetItem(TDI_GPU_TEMP).show && theApp.m_gpu_temperature > 0)
        {
            temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_GPU_TEMPERATURE), CCommon::TemperatureToString(theApp.m_gpu_temperature, theApp.m_main_wnd_data));
            tip_info += temp;
        }
        if (theApp.m_general_data.IsHardwareEnable(HI_HDD) && !skin_layout.GetItem(TDI_HDD_TEMP).show && theApp.m_hdd_temperature > 0)
        {
            temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_HDD_TEMPERATURE), CCommon::TemperatureToString(theApp.m_hdd_temperature, theApp.m_main_wnd_data));
            tip_info += temp;
        }
        if (theApp.m_general_data.IsHardwareEnable(HI_MBD) && !skin_layout.GetItem(TDI_MAIN_BOARD_TEMP).show && theApp.m_main_board_temperature > 0)
        {
            temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_MAINBOARD_TEMPERATURE), CCommon::TemperatureToString(theApp.m_main_board_temperature, theApp.m_main_wnd_data));
            tip_info += temp;
        }
    }
#endif
    if (!skin_layout.GetItem(TDI_HDD_USAGE).show && theApp.m_hdd_usage >= 0)
    {
        temp.Format(_T("\r\n%s: %d %%"), CCommon::LoadText(IDS_HDD_USAGE), theApp.m_hdd_usage);
        tip_info += temp;
}

    //添加插件项目的鼠标提示
    tip_info += theApp.GetPlauginTooltipInfo().c_str();

    //if (IsTaskbarWndValid())
    //{
    //    tip_info += L"\r\n";
    //    tip_info += m_tBarDlg->GetTaskbarDebugString().c_str();
    //}

    return tip_info;
}

void CTrafficMonitorDlg::SetTransparency()
{
    SetTransparency(theApp.m_cfg_data.m_transparency);
}

void CTrafficMonitorDlg::SetTransparency(int transparency)
{
    SetWindowLong(m_hWnd, GWL_EXSTYLE, GetWindowLong(m_hWnd, GWL_EXSTYLE) | WS_EX_LAYERED);
    if (m_skin.IsPNG())
    {
        m_skin.SetAlpha(transparency * 255 / 100);
    }
    else
    {
        SetLayeredWindowAttributes(0, transparency * 255 / 100, LWA_ALPHA);  //透明度取值范围为0~255
    }
}

void CTrafficMonitorDlg::SetAlwaysOnTop()
{
    //if (!m_is_foreground_fullscreen || (m_is_foreground_fullscreen && !theApp.m_main_wnd_data.hide_main_wnd_when_fullscreen))
    //{
    //  if (m_always_on_top)
    //      SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);         //设置置顶
    //  else
    //      SetWindowPos(&wndNoTopMost, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);       //取消置顶
    //}
    if (theApp.m_cfg_data.m_hide_main_window)
        return;
    else if (theApp.m_main_wnd_data.hide_main_wnd_when_fullscreen && m_is_foreground_fullscreen)        //当设置有程序全屏时隐藏悬浮窗且有程序在全屏运行时，不执行置顶操作
        return;

    if (theApp.m_main_wnd_data.m_always_on_top)
        SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);         //设置置顶
    else
        SetWindowPos(&wndNoTopMost, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);       //取消置顶

}

void CTrafficMonitorDlg::SetMousePenetrate()
{
    if (theApp.m_main_wnd_data.m_mouse_penetrate)
    {
        SetWindowLong(m_hWnd, GWL_EXSTYLE, GetWindowLong(m_hWnd, GWL_EXSTYLE) | WS_EX_TRANSPARENT);     //设置鼠标穿透
    }
    else
    {
        SetWindowLong(m_hWnd, GWL_EXSTYLE, GetWindowLong(m_hWnd, GWL_EXSTYLE) & (~WS_EX_TRANSPARENT));      //取消鼠标穿透
    }
}

POINT CTrafficMonitorDlg::CalculateWindowMoveOffset(CRect rect, bool screen_changed)
{
    POINT mov{};    // 所需偏移量
    if (m_screen_rects.size() != 0)
    {
        // 确保窗口完整在一个监视器内并且可见，判断移动距离并向所需移动距离较小的方向移动
        LONG mov_xy = 0;          // 记录移动距离
        int i = 0;
        for (auto& a : m_screen_rects)
        {
            LONG x = 0, y = 0;
            if (rect.left < a.left)                 // 需要向右移动
                x = a.left - rect.left;
            if (rect.top < a.top)                   // 需要向下移动
                y = a.top - rect.top;

            //防止连接新屏幕时 m_last_screen_rects 的数量小于 m_screen_rects 的数量导致访问到过大的索引
            if (i >= m_last_screen_rects.size())
            {
                break;
            }
            CRect last_screen_rect = m_last_screen_rects[i];
            if (screen_changed && a != last_screen_rect)
            {
                float proportion_width = (float)rect.left / (last_screen_rect.right - rect.Width());
                float proportion_height = (float)rect.top / (last_screen_rect.bottom - rect.Height());
                x = (a.right - rect.Width()) * proportion_width - rect.left;
                y = (a.bottom - rect.Height()) * proportion_height - rect.top;
            }
            else
            {
                if (rect.right > a.right)          // 需要向左移动
                    x = a.right - rect.right;
                if (rect.bottom > a.bottom)        // 需要向上移动
                    y = a.bottom - rect.bottom;
            }
            if (x == 0 && y == 0)           // 窗口已在一个监视器内
            {
                mov.x = 0;
                mov.y = 0;
                break;
            }
            else if (abs(x) + abs(y) < mov_xy || mov_xy == 0)
            {
                mov.x = x;
                mov.y = y;
                mov_xy = abs(x) + abs(y);
            }
            i++;
        }
    }
    return mov;
}

void CTrafficMonitorDlg::CheckWindowPos(bool screen_changed)
{
    if (!theApp.m_main_wnd_data.m_alow_out_of_border)
    {
        CRect rect;
        GetWindowRect(rect);
        MoveWindow(rect + CalculateWindowMoveOffset(rect, screen_changed));
    }
}

void CTrafficMonitorDlg::GetScreenSize()
{
    m_screen_size.cx = GetSystemMetrics(SM_CXSCREEN);
    m_screen_size.cy = GetSystemMetrics(SM_CYSCREEN);

    //::SystemParametersInfo(SPI_GETWORKAREA, 0, &m_screen_rect, 0);   // 获得工作区大小

    //获取所有屏幕工作区的大小
    m_last_screen_rects = m_screen_rects;
    m_screen_rects.clear();
    Monitors monitors;
    for (auto& a : monitors.monitorinfos)
    {
        m_screen_rects.push_back(a.rcWork);
    }
}


void CTrafficMonitorDlg::AutoSelect()
{
    unsigned __int64 max_in_out_bytes{};
    unsigned __int64 in_out_bytes;
    //Search into a local variable and assign once, so the monitor thread never samples a half-finished search
    int connection_selected = 0;
    {
        CSingleLock sync(&m_net_lock, TRUE);
        //自动选择连接时，查找已发送和已接收字节数之和最多的那个连接，并将其设置为当前查看的连接
        for (size_t i{}; i < m_connections.size(); i++)
        {
            const MIB_IF_ROW2* row = CAdapterCommon::FindIfRow(m_pIfTable, m_connections[i].luid);
            if (row != nullptr && row->OperStatus == IfOperStatusUp)     //只选择网络状态为正常的连接
            {
                in_out_bytes = row->InOctets + row->OutOctets;      //64-bit counters
                if (in_out_bytes > max_in_out_bytes)
                {
                    max_in_out_bytes = in_out_bytes;
                    connection_selected = static_cast<int>(i);
                }
            }
        }
        m_connection_selected = connection_selected;
    }
    theApp.m_cfg_data.m_connection_name = GetConnection(m_connection_selected).description_2;
    m_connection_change_flag = true;
}

void CTrafficMonitorDlg::IniConnection()
{
    //Get the interface table (GetIfTable2: 64-bit counters, interfaces identified by LUID). It allocates the table itself.
    MIB_IF_TABLE2* pIfTable = nullptr;
    if (GetIfTable2(&pIfTable) != NO_ERROR)
        pIfTable = nullptr;

    //获取当前所有的连接，并保存到connections容器中（之后再在加锁的情况下替换m_connections）
    vector<NetWorkConection> connections;
    std::vector<ULONG64> ip_adapter_luids;
    if (!theApp.m_general_data.show_all_interface)
    {
        vector<NetWorkConection> all_connections;
        CAdapterCommon::GetAdapterInfo(all_connections);
        for (const auto& item : all_connections)
        {
            if (item.luid.Value != 0)
                ip_adapter_luids.push_back(item.luid.Value);
            if (!theApp.m_general_data.connections_hide.Contains(CCommon::StrToUnicode(item.description.c_str())))
                connections.push_back(item);
        }
        CAdapterCommon::GetIfTableInfo(connections, pIfTable);
    }
    else
    {
        CAdapterCommon::GetAllIfTableInfo(connections, pIfTable);
    }

    //如果在设置了“显示所有网络连接”时设置了“选择全部”，则改为“自动选择”
    if (theApp.m_general_data.show_all_interface && theApp.m_cfg_data.m_select_all)
    {
        theApp.m_cfg_data.m_select_all = false;
        theApp.m_cfg_data.m_auto_select = true;
    }

    //写入调试日志
    if (theApp.m_debug_log)
    {
        CString log_str;
        log_str += _T("正在初始化网络连接...\n");
        log_str += _T("连接列表：\n");
        for (size_t i{}; i < connections.size(); i++)
        {
            log_str += connections[i].description.c_str();
            log_str += _T(", ");
            log_str += CCommon::IntToString(connections[i].index);
            log_str += _T("\n");
        }
        log_str += _T("IfTable:\n");
        for (ULONG i{}; pIfTable != nullptr && i < pIfTable->NumEntries; i++)
        {
            log_str += CCommon::IntToString(i);
            log_str += _T(" ");
            log_str += pIfTable->Table[i].Description;
            log_str += _T("\n");
        }
        CCommon::WriteLog(log_str, (theApp.m_config_dir + L".\\connections.log").c_str());
    }

    //if (m_connection_selected < 0 || m_connection_selected >= m_connections.size() || m_auto_select)
    //  AutoSelect();
    //选择网络连接
    int connection_selected = 0;
    bool kept_previous = false;
    if (theApp.m_cfg_data.m_auto_select)    //自动选择
    {
        //Until AutoSelect runs, keep the previously selected interface if it still exists
        NET_LUID last_luid = GetConnection(m_connection_selected).luid;
        for (size_t i{}; i < connections.size(); i++)
        {
            if (last_luid.Value != 0 && connections[i].luid.Value == last_luid.Value)
            {
                connection_selected = static_cast<int>(i);
                kept_previous = true;
            }
        }
    }
    else        //查找网络名为上次选择的连接
    {
        for (size_t i{}; i < connections.size(); i++)
        {
            if (connections[i].description_2 == m_connection_name_preferd)
                connection_selected = static_cast<int>(i);
        }
    }

    //Publish the new table and connection list to the monitor thread
    {
        CSingleLock sync(&m_net_lock, TRUE);
        if (m_pIfTable != nullptr)
            FreeMibTable(m_pIfTable);
        m_pIfTable = pIfTable;
        m_connections.swap(connections);
        m_ip_adapter_luids.swap(ip_adapter_luids);
        m_connection_selected = connection_selected;
    }

    if (theApp.m_cfg_data.m_auto_select)    //自动选择
    {
        if (m_restart_cnt != -1)    //当m_restart_cnt不等于-1时，即不是第一次初始化时，需要延时5秒再重新初始化连接
        {
            //The previous interface is gone: pick the busiest one now rather than showing the first in the list (often
            //a VPN tunnel) for 5 s; the delayed pass still runs once new interfaces have counted some traffic
            if (!kept_previous)
                AutoSelect();
            KillTimer(DELAY_TIMER);
            SetTimer(DELAY_TIMER, 5000, NULL);
        }
        else
        {
            AutoSelect();
        }
    }
    theApp.m_cfg_data.m_connection_name = GetConnection(m_connection_selected).description_2;

    //根据已获取到的连接在菜单中添加相应项目
    IniConnectionMenu(CCheckitMenu::GetConnectionMenu(theApp.m_main_menu));      //向“选择网络连接”子菜单项添加项目
    IniConnectionMenu(CCheckitMenu::GetConnectionMenu(theApp.m_main_menu_plugin));      //向“选择网络连接”子菜单项添加项目

    IniTaskBarConnectionMenu();     //初始化任务栏窗口中的“选择网络连接”子菜单项

    m_restart_cnt++;    //记录初始化次数
    m_connection_change_flag = true;
}

MIB_IF_ROW2 CTrafficMonitorDlg::GetConnectIfTable(int connection_index)
{
    CSingleLock sync(&m_net_lock, TRUE);
    if (connection_index >= 0 && connection_index < static_cast<int>(m_connections.size()))
    {
        const MIB_IF_ROW2* row = CAdapterCommon::FindIfRow(m_pIfTable, m_connections[connection_index].luid);
        if (row != nullptr)
            return *row;
    }
    return MIB_IF_ROW2();
}

NetWorkConection CTrafficMonitorDlg::GetConnection(int connection_index)
{
    if (connection_index >= 0 && connection_index < static_cast<int>(m_connections.size()))
        return m_connections[connection_index];
    else
        return NetWorkConection();
}

void CTrafficMonitorDlg::IniConnectionMenu(CMenu* pMenu)
{
    ASSERT(pMenu != nullptr);
    if (pMenu != nullptr)
    {
        //先将ID_SELECT_ALL_CONNECTION后面的所有菜单项删除
        int start_pos = CCommon::GetMenuItemPosition(pMenu, ID_SELECT_ALL_CONNECTION) + 1;
        while (pMenu->GetMenuItemCount() > start_pos)
        {
            pMenu->DeleteMenu(start_pos, MF_BYPOSITION);
        }

        CString connection_descr;
        for (size_t i{}; i < m_connections.size(); i++)
        {
            connection_descr = CCommon::StrToUnicode(m_connections[i].description.c_str()).c_str();
            pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_SELECT_ALL_CONNECTION + i + 1, connection_descr);
        }

        //添加“刷新网络列表”命令
        pMenu->AppendMenu(MF_SEPARATOR);
        pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_REFRESH_CONNECTION_LIST, CCommon::LoadText(IDS_REFRESH_CONNECTION_LIST));
    }
}

void CTrafficMonitorDlg::IniTaskBarConnectionMenu()
{
    //向“选择网络连接”子菜单项添加项目
    IniConnectionMenu(CCheckitMenu::GetConnectionMenu(theApp.m_taskbar_menu));
    IniConnectionMenu(CCheckitMenu::GetConnectionMenu(theApp.m_taskbar_menu_plugin));
}

NET_LUID CTrafficMonitorDlg::GetMonitoredLuid()
{
    if (theApp.m_cfg_data.m_select_all)
        return NET_LUID{};
    return GetConnection(m_connection_selected).luid;
}

void CTrafficMonitorDlg::SetConnectionMenuState(CMenu* pMenu)
{
    if (pMenu == nullptr)
        return;
    //Positions are counted from "Automatic" (the menu has "Connection details" and a separator before it)
    const int base = CCommon::GetMenuItemPosition(pMenu, ID_SELETE_CONNECTION);
    if (base < 0)
        return;
    const UINT last = static_cast<UINT>(base) + static_cast<UINT>(m_connections.size()) + 1;
    if (theApp.m_cfg_data.m_select_all)
        pMenu->CheckMenuRadioItem(base, last, base + 1, MF_BYPOSITION | MF_CHECKED);
    else if (theApp.m_cfg_data.m_auto_select)       //m_auto_select为true时为自动选择，选中菜单的第1项
        pMenu->CheckMenuRadioItem(base, last, base, MF_BYPOSITION | MF_CHECKED);
    else        //m_auto_select为false时非自动选择，根据m_connection_selected的值选择对应的项
        pMenu->CheckMenuRadioItem(base, last, base + m_connection_selected + 2, MF_BYPOSITION | MF_CHECKED);

    //没有设置为“选择全部”时，将当前选择项设置为默认菜单项（加粗显示）
    if (!theApp.m_cfg_data.m_select_all)
        pMenu->SetDefaultItem(m_connection_selected + 2, TRUE);
    else
        pMenu->SetDefaultItem(-1, TRUE);
}

void CTrafficMonitorDlg::CloseTaskBarWnd()
{
    if (m_tBarDlg != nullptr)
    {
        if (IsTaskbarWndValid())
            m_tBarDlg->OnCancel();
        delete m_tBarDlg;
        m_tBarDlg = nullptr;
        theApp.m_taskbar_data.update_layered_window_error_code = 0;
    }
}

void CTrafficMonitorDlg::OpenTaskBarWnd()
{
    // 强制初始化theApp.m_is_windows11_taskbar的值
    theApp.CheckWindows11Taskbar();
    if (theApp.m_win_version.IsWine())
        m_tBarDlg = new CWineTaskbarDlg();
    else if (theApp.IsWindows11Taskbar())
        m_tBarDlg = new CWin11TaskbarDlg();
    else
        m_tBarDlg = new CClassicalTaskbarDlg();

    CSupportedRenderEnums supported_render_enums{};
    CTaskBarDlg::DisableRenderFeatureIfNecessary(supported_render_enums);
    auto render_type = supported_render_enums.GetAutoFitEnum();
    // WS_EX_LAYERED 和 WS_EX_NOREDIRECTIONBITMAP 可以共存，见微软示例代码
    // https://github.com/microsoft/Windows-classic-samples/blob/7cbd99ac1d2b4a0beffbaba29ea63d024ceff700/Samples/DynamicDPI/cpp/SampleDesktopWindow.cpp#L179
    // 但是WS_EX_NOREDIRECTIONBITMAP似乎会导致UpdateLayeredWindowIndirect失败
    switch (render_type)
    {
        using namespace DrawCommonHelper;
    case RenderType::D2D1_WITH_DCOMPOSITION:
        m_tBarDlg->Create(IDD_TASK_BAR_DIALOG_NOREDIRECTIONBITMAP, this);
        break;
    // 包括RenderType::D2D1在内的其他值
    default:
        m_tBarDlg->Create(IDD_TASK_BAR_DIALOG, this);
        break;
    }
    m_tBarDlg->ShowWindow(SW_SHOW);
    //m_tBarDlg->ShowInfo();
    //IniTaskBarConnectionMenu();
}

void CTrafficMonitorDlg::AddNotifyIcon()
{
    if (theApp.m_cfg_data.m_show_task_bar_wnd)
        CloseTaskBarWnd();
    //添加通知栏图标
    AddNotifyIconToShell();
    if (theApp.m_cfg_data.m_show_task_bar_wnd)
        OpenTaskBarWnd();
}

void CTrafficMonitorDlg::DeleteNotifyIcon()
{
    if (theApp.m_cfg_data.m_show_task_bar_wnd)
        CloseTaskBarWnd();
    //删除通知栏图标
    ::Shell_NotifyIcon(NIM_DELETE, &m_ntIcon);
    if (theApp.m_cfg_data.m_show_task_bar_wnd)
        OpenTaskBarWnd();
}

void CTrafficMonitorDlg::ShowNotifyTip(const wchar_t* title, const wchar_t* message)
{
    //要显示通知区提示，必须先将通知区图标显示出来
    if (!theApp.m_general_data.show_notify_icon)
    {
        //添加通知栏图标
        AddNotifyIcon();
    }
    //显示通知提示
    m_ntIcon.uFlags |= NIF_INFO;
    //wcscpy_s(m_ntIcon.szInfo, message ? message : _T(""));
    //wcscpy_s(m_ntIcon.szInfoTitle, title ? title : _T(""));
    CCommon::WStringCopy(m_ntIcon.szInfo, 256, message);
    CCommon::WStringCopy(m_ntIcon.szInfoTitle, 64, title);
    ::Shell_NotifyIcon(NIM_MODIFY, &m_ntIcon);
    m_ntIcon.uFlags &= ~NIF_INFO;

    // Also speak the alert for screen reader users (only when a UIA client is connected)
    if (m_uia_root != nullptr && message != nullptr)
        m_uia_root->Announce(message, L"CheckIT.Alert", true);

    //如果不显示通知区域图标，则在弹出通知的一段时间后删除通知区图标
    if (!theApp.m_general_data.show_notify_icon)
    {
        //延迟一定时间后删除通知区图标
        KillTimer(DELETE_NOTIFY_ICON_TIMER);
        SetTimer(DELETE_NOTIFY_ICON_TIMER, 8000, NULL);
    }
}

void CTrafficMonitorDlg::UpdateNotifyIconTip()
{
    CString strTip;         //鼠标指向图标时显示的提示
#ifdef _DEBUG
    strTip = CCommon::LoadText(IDS_TRAFFICMONITOR, _T(" (Debug)"));
#else
    strTip = CCommon::LoadText(IDS_TRAFFICMONITOR);
#endif

    // The tip is limited to 127 characters (NOTIFYICONDATA::szTip). Build short lines in order of
    // importance and stop before a line would be cut, so a value is never truncated in the middle.
    // The complete readout is available through UI Automation and the "Announce readings" command.
    std::vector<CString> lines;
    auto addLine = [&](const CString& label, CommonDisplayItem item)
    {
        CString value = item.GetItemValueText(false);
        value.Trim();
        lines.push_back(label + _T(": ") + value);
    };
    addLine(CCommon::LoadText(IDS_UPLOAD), TDI_UP);
    addLine(CCommon::LoadText(IDS_DOWNLOAD), TDI_DOWN);
    addLine(_T("CPU"), TDI_CPU);
    addLine(CCommon::LoadText(IDS_MEMORY), TDI_MEMORY);
    if (IsTemperatureNeeded())
    {
        if (theApp.m_general_data.IsHardwareEnable(HI_GPU) && theApp.m_gpu_usage >= 0)
            addLine(CCommon::LoadText(IDS_GPU_USAGE), TDI_GPU_USAGE);
        if (theApp.m_general_data.IsHardwareEnable(HI_CPU) && theApp.m_cpu_temperature > 0)
            addLine(CCommon::LoadText(IDS_CPU_TEMPERATURE), TDI_CPU_TEMP);
        if (theApp.m_general_data.IsHardwareEnable(HI_GPU) && theApp.m_gpu_temperature > 0)
            addLine(CCommon::LoadText(IDS_GPU_TEMPERATURE), TDI_GPU_TEMP);
        if (theApp.m_general_data.IsHardwareEnable(HI_HDD) && theApp.m_hdd_temperature > 0)
            addLine(CCommon::LoadText(IDS_HDD_TEMPERATURE), TDI_HDD_TEMP);
        if (theApp.m_general_data.IsHardwareEnable(HI_MBD) && theApp.m_main_board_temperature > 0)
            addLine(CCommon::LoadText(IDS_MAINBOARD_TEMPERATURE), TDI_MAIN_BOARD_TEMP);
        if (theApp.m_general_data.IsHardwareEnable(HI_HDD) && theApp.m_hdd_usage >= 0)
            addLine(CCommon::LoadText(IDS_HDD_USAGE), TDI_HDD_USAGE);
    }

    const int MAX_TIP_LENGTH = static_cast<int>(_countof(m_ntIcon.szTip)) - 1;
    const CString ELLIPSIS_LINE{ _T("\n\u2026") };
    for (size_t i = 0; i < lines.size(); i++)
    {
        CString line = _T("\n") + lines[i];
        bool is_last = (i + 1 == lines.size());
        // Keep room for a trailing ellipsis line unless this is the last line
        int limit = is_last ? MAX_TIP_LENGTH : MAX_TIP_LENGTH - ELLIPSIS_LINE.GetLength();
        if (strTip.GetLength() + line.GetLength() > limit)
        {
            if (strTip.GetLength() + ELLIPSIS_LINE.GetLength() <= MAX_TIP_LENGTH)
                strTip += ELLIPSIS_LINE;
            break;
        }
        strTip += line;
    }

    if (strTip == m_last_notify_tip)
        return;     // nothing changed, avoid a needless round trip to the shell
    m_last_notify_tip = strTip;
    CCommon::WStringCopy(m_ntIcon.szTip, 128, strTip);
    ::Shell_NotifyIcon(NIM_MODIFY, &m_ntIcon);

}

void CTrafficMonitorDlg::SaveHistoryTraffic()
{
    // 使用增量保存，只更新第一行和今天的记录，减少I/O操作
    CSingleLock sync(&m_history_lock, TRUE);
    m_history_traffic.SaveTodayOnly();
    m_last_saved_today_kbytes = m_history_traffic.GetTodayTraffic().kBytes();
    m_last_history_save_tick = GetTickCount64();
}

void CTrafficMonitorDlg::SaveHistoryTrafficFull()
{
    // 完整保存，用于程序退出时确保所有数据都保存
    CSingleLock sync(&m_history_lock, TRUE);
    m_history_traffic.Save();
    m_last_saved_today_kbytes = m_history_traffic.GetTodayTraffic().kBytes();
    m_last_history_save_tick = GetTickCount64();
}

bool CTrafficMonitorDlg::CopyHistoryTraffic(std::vector<HistoryTraffic>& past_days, unsigned __int64& today_up, unsigned __int64& today_down, bool wait)
{
    if (wait)
        ::EnterCriticalSection(&m_history_lock.m_sect);
    else if (!::TryEnterCriticalSection(&m_history_lock.m_sect))
        return false;
    const auto& history = m_history_traffic.GetHistoryTraffics();
    past_days.assign(history.begin(), history.end());
    today_up = theApp.m_today_up_traffic;
    today_down = theApp.m_today_down_traffic;
    ::LeaveCriticalSection(&m_history_lock.m_sect);
    return true;
}

void CTrafficMonitorDlg::MergeHistoryTraffic(const std::vector<HistoryTraffic>& days, int& days_added, int& days_updated)
{
    {
        CSingleLock sync(&m_history_lock, TRUE);
        m_history_traffic.MergeKeepLarger(days, days_added, days_updated);
        //The monitor thread writes today's record from these counters every tick: raise them, never lower them
        const HistoryTraffic& today = m_history_traffic.GetTodayTraffic();
        const unsigned __int64 up = today.up_kBytes * 1024u;
        const unsigned __int64 down = today.down_kBytes * 1024u;
        if (up > theApp.m_today_up_traffic)
            theApp.m_today_up_traffic = up;
        if (down > theApp.m_today_down_traffic)
            theApp.m_today_down_traffic = down;
    }
    CDetailData::Instance().OnTodayCounterChanged();
    SaveHistoryTrafficFull();
}

void CTrafficMonitorDlg::LoadHistoryTraffic()
{
    m_history_traffic.Load();
    CHistoryTrafficFile backup_file(theApp.m_history_traffic_path + L".bak");
    backup_file.LoadSize();     //读取备份文件中流量记录的数量
    
    // 如果备份文件中流量记录的数量大于当前的数量，尝试从备份文件中恢复
    if (backup_file.Size() > m_history_traffic.Size())
    {
        size_t size_before = m_history_traffic.Size();
        backup_file.Load();     //加载备份文件（会清理"未来"的记录）
        size_t backup_size_after_load = backup_file.Size();  //加载后实际的记录数（可能因为清理"未来"记录而减少）
        
        // 加载后，如果备份文件的记录数仍然大于当前文件，才进行恢复
        if (backup_size_after_load > m_history_traffic.Size())
        {
            m_history_traffic.Merge(backup_file, true);
            size_t size_after = m_history_traffic.Size();
            size_t recovered_count = size_after - size_before;  //实际恢复的记录数
            
            // 只有当实际恢复了记录时才记录日志
            if (recovered_count > 0)
            {
                CString log_info = CCommon::LoadTextFormat(IDS_HISTORY_TRAFFIC_LOST_ERROR_LOG, { size_before, recovered_count });
                CCommon::WriteLog(log_info, theApp.m_log_path.c_str());
            }
        }
    }

    theApp.m_today_up_traffic = m_history_traffic.GetTodayUpTraffic();
    theApp.m_today_down_traffic = m_history_traffic.GetTodayDownTraffic();
    m_last_saved_today_kbytes = m_history_traffic.GetTodayTraffic().kBytes();
    m_last_history_save_tick = GetTickCount64();
}

void CTrafficMonitorDlg::BackupHistoryTrafficFile()
{
    // 确保文件已保存到磁盘
    wstring latest_file_path = theApp.m_history_traffic_path;
    wstring backup_file_path = latest_file_path + L".bak";
    
    // 检查当前文件是否存在
    if (!CCommon::FileExist(latest_file_path.c_str()))
    {
        return; // 当前文件不存在，无需备份
    }
    
    // 直接备份当前文件（当前文件是最新的，包含最新的数据）
    // 备份文件可能包含"未来"的记录，但恢复时会自动清理，所以总是备份当前文件即可
    CopyFile(latest_file_path.c_str(), backup_file_path.c_str(), FALSE);
}

void CTrafficMonitorDlg::_OnOptions(int tab, CWnd* pParent)
{
    if (OpenSettingsApp(tab))
        return;
    COptionsDlg optionsDlg(tab, pParent);

    //将选项设置数据传递给选项设置对话框
    if (COptionsDlg::GetUniqueHandel(OPTION_DLG_NAME) == NULL)     //确保此时选项设置对话框已经关闭
    {
        optionsDlg.m_tab1_dlg.m_data = theApp.m_main_wnd_data;
        optionsDlg.m_tab2_dlg.m_data = theApp.m_taskbar_data;
        optionsDlg.m_tab3_dlg.m_data = theApp.m_general_data;
        optionsDlg.m_tab1_dlg.m_text_disable = m_skin.GetLayoutInfo().no_label;
    }

    if (optionsDlg.DoModal() == IDOK)
    {
        ApplySettings(optionsDlg);
    }
}

void CTrafficMonitorDlg::ApplySettings(COptionsDlg& optionsDlg)
{
    if (optionsDlg.m_tab3_dlg.IsAutoRunModified())
    {
        if (!theApp.SetAutoRun(optionsDlg.m_tab3_dlg.m_data.auto_run, optionsDlg.m_tab3_dlg.m_data.auto_run_by_task_scheduler))
            CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_SET_AUTO_RUN_FAILED_WARNING), MB_ICONWARNING | MB_OK);
    }
    ApplySettingsData(optionsDlg.m_tab1_dlg.m_data, optionsDlg.m_tab2_dlg.m_data, optionsDlg.m_tab3_dlg.m_data,
        optionsDlg.m_tab3_dlg.IsShowAllInterfaceModified(), optionsDlg.m_tab3_dlg.IsMonitorTimeSpanModified());
}

void CTrafficMonitorDlg::ApplySettingsData(const MainWndSettingData& main_data, const TaskBarSettingData& taskbar_data, const GeneralSettingData& general_data,
    bool show_all_interface_modified, bool monitor_time_span_modified)
{
    bool is_hardware_monitor_item_changed = (general_data.hardware_monitor_item != theApp.m_general_data.hardware_monitor_item);
    bool is_always_on_top_changed = (main_data.m_always_on_top != theApp.m_main_wnd_data.m_always_on_top);
    bool is_mouse_penerate_changed = (main_data.m_mouse_penetrate != theApp.m_main_wnd_data.m_mouse_penetrate);
    bool is_alow_out_of_border_changed = (main_data.m_alow_out_of_border != theApp.m_main_wnd_data.m_alow_out_of_border);
    bool is_show_notify_icon_changed = (general_data.show_notify_icon != theApp.m_general_data.show_notify_icon);
    bool is_connections_hide_changed = (const_cast<GeneralSettingData&>(general_data).connections_hide.data() != theApp.m_general_data.connections_hide.data());
    bool d2d_turned_on = (theApp.m_taskbar_data.disable_d2d && !taskbar_data.disable_d2d);
    //需要重新关闭再打开任务栏窗口的情况
    bool taskbar_changed = (theApp.m_taskbar_data.show_taskbar_wnd_in_secondary_display != taskbar_data.show_taskbar_wnd_in_secondary_display
        || theApp.m_taskbar_data.secondary_display_index != taskbar_data.secondary_display_index
        || theApp.m_taskbar_data.disable_d2d != taskbar_data.disable_d2d
        || theApp.m_taskbar_data.IsTaskbarTransparent() != taskbar_data.IsTaskbarTransparent()
        || theApp.m_taskbar_data.auto_set_background_color != taskbar_data.auto_set_background_color
        );
    bool is_skin_data_changed = (theApp.m_main_wnd_data.ToSkinSettingData() != main_data.ToSkinSettingData());

    theApp.m_main_wnd_data = main_data;
    theApp.m_taskbar_data = taskbar_data;
    theApp.m_general_data = general_data;
    theApp.SendSettingsToPlugin();
    CNetAppTracker::Instance().SetEnabled(theApp.m_general_data.track_app_usage);    //no-op when unchanged
    //[wireless] switched on or off: start Bluetooth again, or stop what reads for a hidden tab (Start/Stop are no-ops
    //when nothing changes; Wi-Fi and devices start again only when their tab shows)
    if (!theApp.IsRenderTest())
    {
        if (theApp.m_general_data.wireless_bluetooth)
            Bt::CBluetooth::Instance().Start();
        else
            Bt::CBluetooth::Instance().Stop();
        if (!theApp.m_general_data.wireless_wifi)
            Wifi::CWifi::Instance().Stop();
        if (!theApp.m_general_data.wireless_lan)
            Lan::CLanDevices::Instance().Stop();
    }

    CGeneralSettingsDlg::CheckTaskbarDisplayItem();

    SetTextFont();

    //打开了D2D渲染后自动开启“背景透明”并关闭“根据任务栏颜色自动设置背景色”
    if (d2d_turned_on)
    {
        theApp.m_taskbar_data.SetTaskabrTransparent(true);
        theApp.m_taskbar_data.auto_set_background_color = false;
    }

    //CTaskBarDlg::SaveConfig();
    if (IsTaskbarWndValid())
    {
        m_tBarDlg->ApplySettings();
        //如果更改了任务栏窗口字体或显示的文本，则任务栏窗口可能要变化，于是关闭再打开任务栏窗口
        if (taskbar_changed)
        {
            CloseTaskBarWnd();
            OpenTaskBarWnd();
        }
        else
        {
            m_tBarDlg->WidthChanged();
        }
        m_tBarDlg->ApplyWindowTransparentColor();
    }


    if (show_all_interface_modified || is_connections_hide_changed)
        IniConnection();

    if (monitor_time_span_modified)      //如果监控时间间隔改变了，则重设定时器
    {
        KillTimer(MONITOR_TIMER);
        SetTimer(MONITOR_TIMER, theApp.m_general_data.monitor_time_span, NULL);
    }

#ifndef WITHOUT_TEMPERATURE
    if (is_hardware_monitor_item_changed)
    {
        //如果关闭了硬件监控，则析构硬件监控类
        if (theApp.m_general_data.hardware_monitor_item == 0)
        {
            CSingleLock sync(&theApp.m_minitor_lib_critical, TRUE);
            theApp.m_pMonitor.reset();
        }
        else if (theApp.m_pMonitor != nullptr)
        {
            theApp.UpdateOpenHardwareMonitorEnableState();
        }
        else if (IsTemperatureNeeded())
        {
            theApp.InitOpenHardwareLibInThread();
        }
        //更新任务栏窗口右键菜单
        //theApp.UpdateTaskbarWndMenu();
    }
#endif

    if (is_always_on_top_changed)
    {
        SetAlwaysOnTop();
    }

    if (is_mouse_penerate_changed)
    {
        SetMousePenetrate();
        if (!theApp.m_general_data.show_notify_icon && theApp.IsForceShowNotifyIcon())   //鼠标穿透时，如果通知图标没有显示，则将它显示出来，否则无法呼出右键菜单
        {
            //添加通知栏图标
            AddNotifyIcon();
            theApp.m_general_data.show_notify_icon = true;
        }
    }

    if (is_alow_out_of_border_changed)
    {
        CheckWindowPos();
    }

    if (is_show_notify_icon_changed)
    {
        if (theApp.IsForceShowNotifyIcon())
            theApp.m_general_data.show_notify_icon = true;
        if (theApp.m_general_data.show_notify_icon)
            AddNotifyIcon();
        else
            DeleteNotifyIcon();
    }

    if (is_skin_data_changed)
    {
        //将当前皮肤设置保存到SkinManager
        SkinSettingData skin_data = theApp.m_main_wnd_data.ToSkinSettingData();
        CSkinManager::Instance().AddSkinSettingData(theApp.m_cfg_data.m_skin_name, skin_data);
        CSkinManager::Instance().Save();
    }

    theApp.SaveConfig();
    theApp.SaveGlobalConfig();
    CDetailFlyout::RefreshMode();
}

// ---- The settings app: CheckIT.Settings.exe (WinUI 3) in the Settings folder next to CheckIT.exe ----
namespace
{

    const wchar_t* SettingsPageTag(int page)
    {
        static const wchar_t* tags[] = { L"floating", L"taskbar", L"rings", L"general", L"network", L"logging", L"plugins", L"about" };
        return (page >= 0 && page < static_cast<int>(_countof(tags))) ? tags[page] : L"general";
    }

    std::string ToUtf8(const std::wstring& text)
    {
        if (text.empty())
            return {};
        const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(size, '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    // Context values are single ini lines: no line breaks, no '|' inside a field of a '|' list
    std::wstring OneLine(std::wstring text, bool field = false)
    {
        for (auto& ch : text)
        {
            if (ch == L'\r' || ch == L'\n' || ch == L'\t' || (field && ch == L'|'))
                ch = L' ';
        }
        return text;
    }

    const wchar_t* SensorStateKey(RingSensorState state)
    {
        switch (state)
        {
        case RingSensorState::NotInBuild: return L"not_in_build";
        case RingSensorState::MonitoringOff: return L"monitoring_off";
        case RingSensorState::NotFound: return L"not_found";
        case RingSensorState::Found: return L"found";
        default: return L"scanning";
        }
    }

    // Enum identifiers (the settings app parses them by name)
    const wchar_t* SensorTypeKey(RingSensorKind type)
    {
        static const wchar_t* names[] = { L"Voltage", L"Current", L"Power", L"Clock", L"Temperature", L"Load", L"Frequency", L"Fan",
            L"Flow", L"Control", L"Level", L"Factor", L"Data", L"SmallData", L"Throughput", L"TimeSpan", L"Timing", L"Energy", L"Noise",
            L"Conductivity", L"Humidity", L"Other" };
        const int i = static_cast<int>(type);
        return (i >= 0 && i < static_cast<int>(_countof(names))) ? names[i] : L"Other";
    }

    const wchar_t* HardwareTypeKey(RingHardwareKind type)
    {
        static const wchar_t* names[] = { L"Motherboard", L"SuperIO", L"Cpu", L"Memory", L"GpuNvidia", L"GpuAmd", L"GpuIntel", L"Storage",
            L"Network", L"Cooler", L"EmbeddedController", L"Psu", L"Battery", L"PowerMonitor", L"Other" };
        const int i = static_cast<int>(type);
        return (i >= 0 && i < static_cast<int>(_countof(names))) ? names[i] : L"Other";
    }

    // Invariant number text ("12.5", never "12,5")
    std::wstring Invariant(double value)
    {
        wchar_t buffer[64];
        swprintf_s(buffer, L"%g", value);
        for (auto* ch = buffer; *ch != L'\0'; ch++)
        {
            if (*ch == L',')
                *ch = L'.';
        }
        return buffer;
    }

    struct ProcessWindow { DWORD pid; HWND hwnd; };
    BOOL CALLBACK FindProcessWindow(HWND hwnd, LPARAM lp)
    {
        auto* find = reinterpret_cast<ProcessWindow*>(lp);
        DWORD pid = 0;
        ::GetWindowThreadProcessId(hwnd, &pid);
        if (pid == find->pid && ::IsWindowVisible(hwnd) && ::GetWindow(hwnd, GW_OWNER) == nullptr)
        {
            find->hwnd = hwnd;
            return FALSE;
        }
        return TRUE;
    }
}

void CTrafficMonitorDlg::WriteSettingsContext()
{
    std::string text = "\xEF\xBB\xBF";
    auto section_body = [&](const std::vector<std::wstring>& items)
    {
        text += "count = " + std::to_string(items.size()) + "\r\n";
        for (size_t i = 0; i < items.size(); i++)
            text += "item" + std::to_string(i) + " = " + ToUtf8(OneLine(items[i])) + "\r\n";
        text += "\r\n";
    };
    auto section = [&](const char* name, const std::vector<std::wstring>& items)
    {
        text += std::string("[") + name + "]\r\n";
        section_body(items);
    };
    std::vector<std::wstring> cpu_sensors, disks, connections, plugins;
#ifndef WITHOUT_TEMPERATURE
    if (theApp.m_pMonitor != nullptr)
    {
        CSingleLock sync(&theApp.m_minitor_lib_critical, TRUE);
        for (const auto& item : theApp.m_pMonitor->AllCpuTemperature())
            cpu_sensors.push_back(item.first);
        if (!IsGetDiskUsageByPdh())
        {
            for (const auto& item : theApp.m_pMonitor->AllHDDTemperature())
                disks.push_back(item.first);
        }
    }
#endif
    // [connections] item = the adapter description (the same strings connections_hide stores)
    for (const auto& connection : m_connections)
        connections.push_back(CCommon::StrToUnicode(connection.description.c_str()));
    // [plugins] item = name|file name|state|version|author|description; state 0 disabled, 1 loaded, 2 failed to load, 3 version not supported
    for (const auto& plugin : theApp.m_plugins.GetPlugins())
    {
        auto property = [&](ITMPlugin::PluginInfoIndex index)
        {
            auto iter = plugin.properties.find(index);
            return iter != plugin.properties.end() ? OneLine(iter->second, true) : std::wstring();
        };
        const std::wstring file = plugin.file_path.substr(plugin.file_path.find_last_of(L"\\/") + 1);
        const wchar_t* state = L"2";
        if (plugin.state == CPluginManager::PluginState::PS_DISABLE)
            state = L"0";
        else if (plugin.state == CPluginManager::PluginState::PS_SUCCEED)
            state = L"1";
        else if (plugin.state == CPluginManager::PluginState::PS_VERSION_NOT_SUPPORT)
            state = L"3";
        plugins.push_back(property(ITMPlugin::TMI_NAME) + L"|" + OneLine(file, true) + L"|" + state + L"|"
            + property(ITMPlugin::TMI_VERSION) + L"|" + property(ITMPlugin::TMI_AUTHOR) + L"|" + property(ITMPlugin::TMI_DESCRIPTION));
    }
    section("cpu_sensors", cpu_sensors);
    section("disks", disks);
    section("connections", connections);
    section("plugins", plugins);
    // [plugin_items] item = item id|item name|default label, in the plugin item order
    std::vector<std::wstring> plugin_items;
    for (const auto* item : theApp.m_plugins.GetPluginItems())
    {
        if (item == nullptr)
            continue;
        auto text = [](const wchar_t* value) { return OneLine(value != nullptr ? value : L"", true); };
        plugin_items.push_back(text(item->GetItemId()) + L"|" + text(item->GetItemName()) + L"|" + text(item->GetItemLableText()));
    }
    section("plugin_items", plugin_items);
    // Rings & layout: the sensor catalog and the fans (rewritten every second while the settings app runs)
    {
        auto& rings = CRingEngine::Instance();
        auto list_section = [&](const char* name, RingSensorState state, const std::vector<std::wstring>& items)
        {
            text += std::string("[") + name + "]\r\nstate = " + ToUtf8(SensorStateKey(state)) + "\r\n";
            section_body(items);
        };
        std::vector<std::wstring> sensors;
        for (const auto& sensor : rings.GetCatalog())
        {
            sensors.push_back(OneLine(sensor.identifier, true) + L"|" + SensorTypeKey(sensor.type) + L"|" + HardwareTypeKey(sensor.hardware_type) + L"|"
                + (sensor.value.valid ? Invariant(sensor.value.value) : std::wstring()) + L"|" + OneLine(sensor.name, true) + L"|" + OneLine(sensor.hardware_name, true));
        }
        list_section("ring_sensors", rings.GetCatalogState(), sensors);
        std::vector<std::wstring> fans;
        for (const auto& fan : rings.GetFans())
        {
            std::wstring flags;
            if (fan.gpu) flags += L"g";
            if (fan.idle_stop) flags += L"i";
            if (fan.stopped) flags += L"s";
            fans.push_back(OneLine(fan.identifier, true) + L"|" + OneLine(fan.control_identifier, true) + L"|" + HardwareTypeKey(fan.hardware_type) + L"|"
                + (fan.rpm.valid ? Invariant(fan.rpm.value) : std::wstring()) + L"|" + (fan.duty.valid ? Invariant(fan.duty.value) : std::wstring()) + L"|"
                + Invariant(fan.max_rpm) + L"|" + flags + L"|" + OneLine(fan.name, true) + L"|" + OneLine(fan.hardware_name, true));
        }
        list_section("ring_fans", rings.GetFanState(), fans);
        const bool light = IsTaskbarWndValid() && m_tBarDlg->IsTaskbarLight();
        text += "[ring_live]\r\nlink_rx_bps = " + std::to_string(theApp.m_link_rx_bps) + "\r\nlink_tx_bps = " + std::to_string(theApp.m_link_tx_bps)
            + "\r\ntaskbar_light = " + (light ? "1" : "0") + "\r\n\r\n";
    }
    // [skin] current = the skin folder in use
    text += "[skin]" + std::string(1, '\r') + "\ncurrent = " + ToUtf8(OneLine(theApp.m_cfg_data.m_skin_name)) + std::string(1, '\r') + "\n" + std::string(1, '\r') + "\n";
    text += std::string("[usage]\r\ntoday_bytes = ") + std::to_string(theApp.m_today_up_traffic + theApp.m_today_down_traffic) + "\r\n\r\n";
    const std::wstring path = theApp.m_config_dir + L"settings_context.ini";
    HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE)
    {
        DWORD written = 0;
        ::WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        ::CloseHandle(file);
    }
}

bool CTrafficMonitorDlg::OpenSettingsApp(int page)
{
    return OpenSettingsPage(SettingsPageTag(page));
}

void CTrafficMonitorDlg::WriteSettingsRequest(const std::wstring& tag, const std::wstring& action)
{
    //[request] page, action, seq: seq only grows (one more than the last request, at least the time in ms), so the app
    //acts on every new request, also after CheckIT restarts
    const std::wstring path = theApp.m_config_dir + L"settings_request.ini";
    unsigned long long seq = 0;
    {
        std::wstring value;
        if (CIniHelper(path).GetString(L"request", L"seq", value))
            seq = _wcstoui64(value.c_str(), nullptr, 10);
    }
    FILETIME now{};
    ::GetSystemTimeAsFileTime(&now);
    const unsigned long long now_ms = ((static_cast<unsigned long long>(now.dwHighDateTime) << 32) | now.dwLowDateTime) / 10000ULL - 11644473600000ULL;
    seq = (std::max)(seq + 1, now_ms);
    const std::string text = "\xEF\xBB\xBF[request]\r\npage=" + ToUtf8(OneLine(tag)) + "\r\naction=" + ToUtf8(OneLine(action))
        + "\r\nseq=" + std::to_string(seq) + "\r\n";
    //Written next to it and moved over it: the app never reads half a file
    const std::wstring temp = path + L".tmp";
    HANDLE file = ::CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    const BOOL ok = ::WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    ::CloseHandle(file);
    if (!ok || written != text.size() || !::MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        ::DeleteFileW(temp.c_str());
}

bool CTrafficMonitorDlg::OpenSettingsPage(const std::wstring& tag, const std::wstring& action)
{
    const std::wstring exe = theApp.m_module_dir + L"Settings\\CheckIT.Settings.exe";
    if (!CCommon::FileExist(exe.c_str()))
        return false;
    const std::wstring previews = theApp.m_config_dir + L"style_previews";
    //Already open: hand it the request (it watches settings_request.ini) and bring it to the front (CheckIT is the
    //foreground process right now, so it may hand that on)
    if (m_settings_process != nullptr)
    {
        if (::WaitForSingleObject(m_settings_process, 0) == WAIT_TIMEOUT)
        {
            //The gallery shows the readings of now
            if (action == L"skin")
                RenderSkinPreviews(previews);
            else if (action == L"notifyicon")
                RenderNotifyIconPreviews(previews);
            WriteSettingsRequest(tag, action);
            ProcessWindow find{ ::GetProcessId(m_settings_process), nullptr };
            ::EnumWindows(FindProcessWindow, reinterpret_cast<LPARAM>(&find));
            if (find.hwnd != nullptr)
            {
                ::AllowSetForegroundWindow(find.pid);
                if (::IsIconic(find.hwnd))
                    ::ShowWindow(find.hwnd, SW_RESTORE);
                ::SetForegroundWindow(find.hwnd);
            }
            return true;
        }
        ::CloseHandle(m_settings_process);
        m_settings_process = nullptr;
    }
    //The app reads config.ini: write the current state first, and the lists only the engine knows
    theApp.SaveConfig();
    theApp.SaveGlobalConfig();
    WriteSettingsContext();
    RenderStylePreviews(previews);      //style<N>.png: every taskbar style with the current readings
    RenderSkinPreviews(previews);       //skins.ini + skin<i>.png: the skin gallery
    RenderNotifyIconPreviews(previews); //notifyicons.ini + notify<i>*.png: the notification area icons
    WriteSettingsRequest(tag, action);  //the app also reads --page / --action; the file keeps both in step
    std::wstring module_dir = theApp.m_module_dir;
    if (!module_dir.empty() && (module_dir.back() == L'\\' || module_dir.back() == L'/'))
        module_dir.pop_back();
    std::wstring command = L"\"" + exe + L"\" --page " + tag;
    if (!action.empty())
        command += L" --action \"" + OneLine(action) + L"\"";
    command += L" --checkit-dir \"" + module_dir + L"\"";
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!::CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return false;
    ::AllowSetForegroundWindow(pi.dwProcessId);
    ::CloseHandle(pi.hThread);
    m_settings_process = pi.hProcess;
    CRingEngine::Instance().SetCatalogWanted(true);     // Rings & layout lists every sensor and fan
    return true;
}

void CTrafficMonitorDlg::ReloadSettingsFromConfig()
{
    //Read everything again, then apply it against the values in use (ApplySettingsData compares the two)
    const MainWndSettingData old_main = theApp.m_main_wnd_data;
    const TaskBarSettingData old_taskbar = theApp.m_taskbar_data;
    const GeneralSettingData old_general = theApp.m_general_data;
    const MainConfigData old_cfg = theApp.m_cfg_data;
    theApp.LoadConfig();
    theApp.m_taskbar_default_style.LoadConfig();    // presets: otherwise the old ones are written back on exit
    MainWndSettingData main_data = theApp.m_main_wnd_data;
    //The skin's own font, colours and labels are not in LoadConfig's data (it has fixed placeholders for them): keep the
    //ones in use here, so ApplySettingsData sees no change and does not write the placeholders over [skin_<name>] (the
    //settings app's edits). ApplySkin below takes them from [skin_<name>] again.
    main_data.FormSkinSettingData(old_main.ToSkinSettingData());
    const TaskBarSettingData taskbar_data = theApp.m_taskbar_data;
    GeneralSettingData general_data = theApp.m_general_data;
    const MainConfigData new_cfg = theApp.m_cfg_data;
    theApp.m_main_wnd_data = old_main;
    theApp.m_taskbar_data = old_taskbar;
    theApp.m_general_data = old_general;
    //Runtime state stays as it is (window position, what is shown); the settings the app edits come from the file
    theApp.m_cfg_data = old_cfg;
    theApp.m_cfg_data.m_transparency = new_cfg.m_transparency;
    theApp.m_cfg_data.skin_auto_adapt = new_cfg.skin_auto_adapt;
    theApp.m_cfg_data.skin_name_dark_mode = new_cfg.skin_name_dark_mode;
    theApp.m_cfg_data.skin_name_light_mode = new_cfg.skin_name_light_mode;
    theApp.m_cfg_data.m_notify_icon_selected = CTrafficMonitorApp::CheckitNotifyIcon(new_cfg.m_notify_icon_selected);
    theApp.m_cfg_data.m_notify_icon_auto_adapt = new_cfg.m_notify_icon_auto_adapt;
    theApp.m_cfg_data.m_use_log_scale = new_cfg.m_use_log_scale;
    theApp.m_cfg_data.m_sunday_first = new_cfg.m_sunday_first;
    theApp.m_cfg_data.m_view_type = new_cfg.m_view_type;
    theApp.m_cfg_data.m_auto_select = new_cfg.m_auto_select;
    theApp.m_cfg_data.m_select_all = new_cfg.m_select_all;
    theApp.m_cfg_data.m_connection_name = new_cfg.m_connection_name;
    theApp.m_cfg_data.plugin_disabled = new_cfg.plugin_disabled;      // takes effect when CheckIT restarts
    //Autorun lives in the registry / task scheduler (the app sends "autorun:" for it)
    general_data.auto_run = old_general.auto_run;
    general_data.auto_run_by_task_scheduler = old_general.auto_run_by_task_scheduler;
    const bool connection_changed = old_cfg.m_auto_select != new_cfg.m_auto_select || old_cfg.m_select_all != new_cfg.m_select_all
        || old_cfg.m_connection_name != new_cfg.m_connection_name;
    ApplySettingsData(main_data, taskbar_data, general_data,
        general_data.show_all_interface != old_general.show_all_interface || connection_changed,
        general_data.monitor_time_span != old_general.monitor_time_span);
    //Per-skin font, colours and labels ([skin_<name>]): read them again and re-apply the skin in use (or the new one)
    CSkinManager::Instance().Reload();
    std::wstring skin_name = (new_cfg.m_skin_name != old_cfg.m_skin_name ? new_cfg.m_skin_name : old_cfg.m_skin_name);
    //Auto adapt just turned on, or its dark / light skin changed (and no skin was picked directly): show the one for now
    const bool adapt_changed = new_cfg.skin_auto_adapt && (!old_cfg.skin_auto_adapt
        || new_cfg.skin_name_dark_mode != old_cfg.skin_name_dark_mode || new_cfg.skin_name_light_mode != old_cfg.skin_name_light_mode);
    if (adapt_changed && new_cfg.m_skin_name == old_cfg.m_skin_name && theApp.m_win_version.IsWindows10OrLater())
        skin_name = CWindowsSettingHelper::IsWindows10LightTheme() ? new_cfg.skin_name_light_mode : new_cfg.skin_name_dark_mode;
    int skin_index = CSkinManager::Instance().FindSkinIndex(skin_name);
    if (skin_index < 0)
        skin_index = CSkinManager::Instance().FindSkinIndex(old_cfg.m_skin_name);
    ApplySkin(skin_index);      //loads the layout, resizes and redraws the floating window, saves skin_selected
    SetTransparency();
    if (new_cfg.m_notify_icon_selected != old_cfg.m_notify_icon_selected || new_cfg.m_notify_icon_auto_adapt != old_cfg.m_notify_icon_auto_adapt)
    {
        if (theApp.m_cfg_data.m_notify_icon_auto_adapt)
            theApp.AutoSelectNotifyIcon();
        m_ntIcon.hIcon = theApp.m_notify_icons[theApp.m_cfg_data.m_notify_icon_selected];
        if (theApp.m_general_data.show_notify_icon)
        {
            DeleteNotifyIcon();
            AddNotifyIcon();
        }
    }
    if (IsTaskbarWndValid())
    {
        m_tBarDlg->ApplySettings();
        m_tBarDlg->WidthChanged();
        m_tBarDlg->AdjustWindowPos();
        m_tBarDlg->Invalidate(FALSE);
    }
    Invalidate(FALSE);
}

// Commands from the settings app: WM_COPYDATA, dwData 'CKIT', UTF-16 text
BOOL CTrafficMonitorDlg::OnCopyData(CWnd* pWnd, COPYDATASTRUCT* pCopyDataStruct)
{
    if (pCopyDataStruct == nullptr || pCopyDataStruct->dwData != 0x434B4954 || pCopyDataStruct->lpData == nullptr)
        return CDialog::OnCopyData(pWnd, pCopyDataStruct);
    const std::wstring command(static_cast<const wchar_t*>(pCopyDataStruct->lpData), pCopyDataStruct->cbData / sizeof(wchar_t));
    const std::wstring cmd = command.substr(0, command.find(L'\0'));
    if (cmd == L"reload")
    {
        //After the sender's SendMessage returns: it waits for this reply, the reload may take a moment
        PostMessage(WM_COMMAND, ID_CHECKIT_RELOAD_SETTINGS);
        return TRUE;
    }
    if (cmd == L"autorun:1" || cmd == L"autorun:0" || cmd == L"autorun:repair")
    {
        const bool on = cmd != L"autorun:0";
        theApp.m_general_data.auto_run = on;
        return theApp.SetAutoRun(on, theApp.m_general_data.auto_run_by_task_scheduler) ? TRUE : FALSE;
    }
    if (cmd.rfind(L"usage:import|", 0) == 0)
    {
        //Imports a usage history file without any UI; the result goes to [usage] last_import_* (the app reads it back)
        const auto result = CUsageHistory::Instance().ImportTrafficMonitorHistory(cmd.substr(13));
        return result.ok ? TRUE : FALSE;
    }
    if (cmd.rfind(L"import:", 0) == 0)
    {
        //Rings & layout > Import: replaces config.ini (config.ini.bak keeps the old one) and reloads
        bool restart_needed = false;
        return CRingEngine::Instance().ImportSettings(cmd.substr(7), restart_needed) ? TRUE : FALSE;
    }
    if (cmd == L"plugin_manager")
    {
        //The settings app asks for the classic manager itself (not for its own Plug-ins page again)
        m_classic_plugin_manager_requested = true;
        PostMessage(WM_COMMAND, ID_PLUGIN_MANAGE);
        return TRUE;
    }
    if (cmd.rfind(L"plugin_options:", 0) == 0)
    {
        const std::wstring file = cmd.substr(15);
        for (const auto& plugin : theApp.m_plugins.GetPlugins())
        {
            const std::wstring name = plugin.file_path.substr(plugin.file_path.find_last_of(L"\\/") + 1);
            if (plugin.plugin != nullptr && _wcsicmp(name.c_str(), file.c_str()) == 0)
            {
                //Shown after the reply: the sender waits in SendMessage and the options dialog is modal
                m_pending_plugin_options = plugin.plugin;
                PostMessage(WM_COMMAND, ID_CHECKIT_PLUGIN_OPTIONS);
                return TRUE;
            }
        }
        return FALSE;
    }
    if (cmd == L"check-update")
    {
        PostMessage(WM_COMMAND, ID_CHECK_UPDATE);
        return TRUE;
    }
    return FALSE;
}

void CTrafficMonitorDlg::SetItemPosition()
{
    if (theApp.m_cfg_data.m_show_more_info)
    {
        SetWindowPos(nullptr, 0, 0, m_skin.GetLayoutInfo().layout_l.width, m_skin.GetLayoutInfo().layout_l.height, SWP_NOMOVE | SWP_NOZORDER);
    }
    else
    {
        SetWindowPos(nullptr, 0, 0, m_skin.GetLayoutInfo().layout_s.width, m_skin.GetLayoutInfo().layout_s.height, SWP_NOMOVE | SWP_NOZORDER);
    }
}

bool CTrafficMonitorDlg::LoadSkinLayout()
{
    bool rtn = m_skin.Load(CSkinManager::Instance().GetSkinName(m_skin_selected));
    if (m_skin.GetLayoutInfo().no_label)        //如果皮肤布局不显示文本，则不允许交换上传和下载的位置，因为上传和下载的位置已经固定在皮肤中了
        theApp.m_main_wnd_data.swap_up_down = false;
    return rtn;
}

void CTrafficMonitorDlg::LoadBackGroundImage()
{
    CImage img_tmp;
    CSize image_size;
    if (theApp.m_cfg_data.m_show_more_info)
    {
        image_size.SetSize(m_skin.GetLayoutInfo().layout_l.width, m_skin.GetLayoutInfo().layout_l.height);
    }
    else
    {
        image_size.SetSize(m_skin.GetLayoutInfo().layout_s.width, m_skin.GetLayoutInfo().layout_s.height);
    }

    //创建窗口区域
    CImage img_mask;
    //载入掩码图片
    if (theApp.m_cfg_data.m_show_more_info)
        img_tmp.Load((theApp.m_skin_path + CSkinManager::Instance().GetSkinName(m_skin_selected) + BACKGROUND_MASK_L).c_str());
    else
        img_tmp.Load((theApp.m_skin_path + CSkinManager::Instance().GetSkinName(m_skin_selected) + BACKGROUND_MASK_S).c_str());
    CRgn wnd_rgn;
    if (!img_tmp.IsNull())
    {
        CDrawCommon::BitmapStretch(&img_tmp, &img_mask, image_size);        //拉伸掩码图片
        CBitmap bitmap;
        bitmap.Attach(img_mask);
        CDrawCommon::GetRegionFromImage(wnd_rgn, bitmap, 128);      //从掩码图片获得窗口的区域
        bitmap.Detach();
    }
    else
    {
        wnd_rgn.CreateRectRgnIndirect(CRect(CPoint(0, 0), image_size));     //载入掩码图片失败，则使用窗口大小作为窗口区域
    }
    //避免获取到的窗口区域为空
    CRgn empty_rgn;
    empty_rgn.CreateRectRgnIndirect(CRect{});   //创建一个空的CRgn对象
    if (wnd_rgn.EqualRgn(&empty_rgn))
        wnd_rgn.SetRectRgn(CRect(CPoint(0, 0), image_size));    //如果获取到的窗口区域为空，则使用窗口大小作为窗口区域
    SetWindowRgn(wnd_rgn, TRUE);        //设置窗口区域
    wnd_rgn.DeleteObject();
    empty_rgn.DeleteObject();
}

void CTrafficMonitorDlg::SetTextFont()
{
    m_skin.SetSettingData(theApp.m_main_wnd_data.ToSkinSettingData());
}

bool CTrafficMonitorDlg::IsTaskbarWndValid() const
{
    return m_tBarDlg != nullptr && ::IsWindow(m_tBarDlg->GetSafeHwnd());
}

void CTrafficMonitorDlg::TaskbarShowHideItem(DisplayItem type)
{
    if (IsTaskbarWndValid())
    {
        bool show = (theApp.m_taskbar_data.display_item.Contains(type));
        if (show)
        {
            theApp.m_taskbar_data.display_item.Remove(type);
        }
        else
        {
            theApp.m_taskbar_data.display_item.Add(type);
        }
        //CloseTaskBarWnd();
        //OpenTaskBarWnd();
        m_tBarDlg->WidthChanged();
    }
}

void CTrafficMonitorDlg::CheckClickedItem(CPoint point)
{
    const CSkinFile::Layout& skin_layout{ theApp.m_cfg_data.m_show_more_info ? m_skin.GetLayoutInfo().layout_l : m_skin.GetLayoutInfo().layout_s }; //当前的皮肤布局
    for (const auto& layout_item : skin_layout.layout_items)
    {
        CRect rect(CPoint(layout_item.second.x, layout_item.second.y), CSize(layout_item.second.width, layout_item.second.height > 0 ? layout_item.second.height : m_skin.GetLayoutInfo().text_height));
        if (rect.PtInRect(point))
        {
            m_clicked_item = layout_item.first;
            break;
        }
    }
}

void CTrafficMonitorDlg::ApplySkin(int skin_index)
{
    if (skin_index < 0 || skin_index >= CSkinManager::Instance().Size())
        return;
    m_skin_selected = skin_index;
    theApp.m_cfg_data.m_skin_name = CSkinManager::Instance().GetSkinName(m_skin_selected);
    //获取皮肤布局
    LoadSkinLayout();
    //载入背景图片
    LoadBackGroundImage();
    //获取皮肤设置
    SkinSettingData cur_skin_data;
    if (!CSkinManager::Instance().GetSkinSettingDataByIndex(m_skin_selected, cur_skin_data))
    {
        CSkinManager::SkinSettingDataFronSkin(cur_skin_data, m_skin);
    }
    theApp.m_main_wnd_data.FormSkinSettingData(cur_skin_data);
    SetTextFont();
    SetItemPosition();
    Invalidate(FALSE);      //更换皮肤后立即刷新窗口信息
    //重新设置WS_EX_LAYERED样式，以解决在png皮肤和bmp皮肤之间切换时显示不正常的问题
    //清除窗口的分层样式
    SetWindowLong(m_hWnd, GWL_EXSTYLE, GetWindowLong(m_hWnd, GWL_EXSTYLE) & ~WS_EX_LAYERED);
    //重新设置透明度
    SetTransparency();

    theApp.SaveConfig();
}

bool CTrafficMonitorDlg::IsTemperatureNeeded() const
{
    //判断是否需要从OpenHardwareMonitor获取信息。
    ////只有主窗口和任务栏窗口中CPU温度、显卡利用率、显卡温度、硬盘温度和主板温度中至少有一个要显示，才返回true
    //bool needed = false;
    //if (theApp.m_cfg_data.m_show_task_bar_wnd && IsTaskbarWndValid())
    //{
    //    needed |= m_tBarDlg->IsShowCpuTemperature();
    //    needed |= m_tBarDlg->IsShowGpu();
    //    needed |= m_tBarDlg->IsShowGpuTemperature();
    //    needed |= m_tBarDlg->IsShowHddTemperature();
    //    needed |= m_tBarDlg->IsShowMainboardTemperature();
    //    needed |= (::IsWindow(m_tBarDlg->m_tool_tips.GetSafeHwnd()) && m_tBarDlg->m_tool_tips.IsWindowVisible());
    //}

    //if (!theApp.m_cfg_data.m_hide_main_window)
    //{
    //    const CSkinFile::Layout& skin_layout{ theApp.m_cfg_data.m_show_more_info ? m_skin.GetLayoutInfo().layout_l : m_skin.GetLayoutInfo().layout_s }; //当前的皮肤布局
    //    needed |= skin_layout.GetItem(TDI_CPU_TEMP).show;
    //    needed |= skin_layout.GetItem(TDI_GPU_USAGE).show;
    //    needed |= skin_layout.GetItem(TDI_GPU_TEMP).show;
    //    needed |= skin_layout.GetItem(TDI_HDD_TEMP).show;
    //    needed |= skin_layout.GetItem(TDI_MAIN_BOARD_TEMP).show;
    //    needed |= (::IsWindow(m_tool_tips.GetSafeHwnd()) && m_tool_tips.IsWindowVisible());
    //}
    //return needed;

    return theApp.m_general_data.IsHardwareEnable(HI_CPU) || theApp.m_general_data.IsHardwareEnable(HI_GPU)
        || theApp.m_general_data.IsHardwareEnable(HI_HDD) || theApp.m_general_data.IsHardwareEnable(HI_MBD);
}

// CTrafficMonitorDlg 消息处理程序

BOOL CTrafficMonitorDlg::OnInitDialog()
{
    CDialog::OnInitDialog();
    CDeviceBattery::Instance().Start();     //Bluetooth device batteries: a background read once a minute
    //1.0.5 wireless tabs: Bluetooth (and its battery history), Wi-Fi, devices on the network. Slow background polls;
    //the flyout makes the shown one fast. The render test feeds fixed data instead.
    if (!theApp.IsRenderTest())
    {
        Bt::CBluetooth::Instance().SetDataFile(theApp.m_config_dir + L"bluetooth_battery.dat");
        //Bluetooth polls slowly in the background so the battery history has no gaps; Wi-Fi and the network's
        //devices start the first time their tab shows (WirelessFastPolling). Each can be turned off ([wireless]).
        if (theApp.m_general_data.wireless_bluetooth)
            Bt::CBluetooth::Instance().Start();
        //The first GDI+ font lookup reads every installed font: 0.6 s or more on a PC with thousands of fonts. With the
        //floating window hidden the first one came when Settings opened (the skin previews), and the app waited for
        //it. Pay it here, off the UI thread; GDI+ keeps the list for the whole process.
        m_font_warmup = std::thread([]
        {
            Gdiplus::FontFamily family(L"Segoe UI");
            Gdiplus::Font font(&family, 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Bitmap bitmap(16, 16, PixelFormat32bppPARGB);
            Gdiplus::Graphics graphics(&bitmap);
            Gdiplus::SolidBrush brush(Gdiplus::Color(255, 0, 0, 0));
            graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            graphics.DrawString(L"0", 1, &font, Gdiplus::PointF(0.0f, 0.0f), &brush);
        });
    }

    // 设置此对话框的图标。  当应用程序主窗口不是对话框时，框架将自动
    //  执行此操作
    SetIcon(m_hIcon, TRUE);         // 设置大图标
    SetIcon(m_hIcon, FALSE);        // 设置小图标

    // TODO: 在此添加额外的初始化代码
    SetWindowText(APP_NAME);
    //设置隐藏任务栏图标
    ModifyStyleEx(WS_EX_APPWINDOW, WS_EX_TOOLWINDOW);

    theApp.DPIFromWindow(this);
    //获取屏幕大小
    GetScreenSize();
    m_last_screen_rects = m_screen_rects;
    //::SystemParametersInfo(SPI_GETWORKAREA, 0, &m_screen_rect, 0);   // 获得工作区大小

    //初始化菜单
    theApp.InitMenuResourse();
    //theApp.UpdateTaskbarWndMenu();

    //初始化皮肤
    CSkinManager::Instance().Init();
    m_skin_selected = CSkinManager::Instance().FindSkinIndex(theApp.m_cfg_data.m_skin_name);

    //根据当前选择的皮肤获取布局数据
    if (LoadSkinLayout())
    {
        //从SkinManager中获取当前皮肤的设置
        SkinSettingData cur_skin_data;
        CSkinManager::SkinSettingDataFronSkin(cur_skin_data, m_skin);   //获取皮肤的默认设置
        CSkinManager::Instance().GetSkinSettingDataByIndex(m_skin_selected, cur_skin_data); //获取皮肤的用户保存的数据
        theApp.m_main_wnd_data.FormSkinSettingData(cur_skin_data);
    }

    //设置窗口透明度
    SetTransparency();

    IniConnection();    //初始化连接

    //如果启动时设置了鼠标穿透或隐藏主窗口，并且没有显示任务栏窗口，则显示通知区图标
    if ((theApp.m_main_wnd_data.m_mouse_penetrate || theApp.m_cfg_data.m_hide_main_window) && !theApp.m_cfg_data.m_show_task_bar_wnd)
        theApp.m_general_data.show_notify_icon = true;

    //载入通知区图标
    theApp.m_notify_icons[0] = (HICON)LoadImage(AfxGetInstanceHandle(), MAKEINTRESOURCE(IDI_NOFITY_ICON), IMAGE_ICON, theApp.DPI(16), theApp.DPI(16), LR_DEFAULTCOLOR | LR_CREATEDIBSECTION);
    //Slots 1, 2 and 5 held TrafficMonitor's pulse icons; they are not offered any more and hold the CheckIT counterparts
    theApp.m_notify_icons[1] = (HICON)LoadImage(AfxGetInstanceHandle(), MAKEINTRESOURCE(IDI_NOFITY_ICON), IMAGE_ICON, theApp.DPI(16), theApp.DPI(16), LR_DEFAULTCOLOR | LR_CREATEDIBSECTION);
    theApp.m_notify_icons[2] = (HICON)LoadImage(AfxGetInstanceHandle(), MAKEINTRESOURCE(IDR_MAINFRAME), IMAGE_ICON, theApp.DPI(16), theApp.DPI(16), LR_DEFAULTCOLOR | LR_CREATEDIBSECTION);
    theApp.m_notify_icons[3] = (HICON)LoadImage(AfxGetInstanceHandle(), MAKEINTRESOURCE(IDR_MAINFRAME), IMAGE_ICON, theApp.DPI(16), theApp.DPI(16), LR_DEFAULTCOLOR | LR_CREATEDIBSECTION);
    theApp.m_notify_icons[4] = (HICON)LoadImage(AfxGetInstanceHandle(), MAKEINTRESOURCE(IDI_NOFITY_ICON4), IMAGE_ICON, theApp.DPI(16), theApp.DPI(16), LR_DEFAULTCOLOR | LR_CREATEDIBSECTION);
    theApp.m_notify_icons[5] = (HICON)LoadImage(AfxGetInstanceHandle(), MAKEINTRESOURCE(IDI_NOFITY_ICON4), IMAGE_ICON, theApp.DPI(16), theApp.DPI(16), LR_DEFAULTCOLOR | LR_CREATEDIBSECTION);

    //设置通知区域图标
    m_ntIcon.cbSize = sizeof(NOTIFYICONDATA);   //该结构体变量的大小
    theApp.m_cfg_data.m_notify_icon_selected = CTrafficMonitorApp::CheckitNotifyIcon(theApp.m_cfg_data.m_notify_icon_selected);
    m_ntIcon.hIcon = theApp.m_notify_icons[theApp.m_cfg_data.m_notify_icon_selected];       //设置图标
    m_ntIcon.hWnd = this->m_hWnd;               //接收托盘图标通知消息的窗口句柄
    CString atip;           //鼠标指向图标时显示的提示
#ifdef _DEBUG
    atip = CCommon::LoadText(IDS_TRAFFICMONITOR, _T(" (Debug)"));
#else
    atip = CCommon::LoadText(IDS_TRAFFICMONITOR);
#endif
    //wcscpy_s(m_ntIcon.szTip, 128, strTip);
    CCommon::WStringCopy(m_ntIcon.szTip, 128, atip.GetString());
    m_ntIcon.uCallbackMessage = MY_WM_NOTIFYICON;   //应用程序定义的消息ID号
    // No NIF_SHOWTIP: with NOTIFYICON_VERSION_4 the shell sends NIN_POPUPOPEN / NIN_POPUPCLOSE and CheckIT shows its
    // own hover card (szTip stays for screen readers and the classic shell)
    m_ntIcon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; //图标的属性：设置成员uCallbackMessage、hIcon、szTip有效 (NIF_SHOWTIP keeps the standard tooltip with NOTIFYICON_VERSION_4)
    if (theApp.m_general_data.show_notify_icon)
        AddNotifyIconToShell(); //在系统通知区域增加这个图标

    //载入流量历史记录
    LoadHistoryTraffic();

    //Network usage per application (NetAppTracker.h): loads app_traffic.dat; the ETW session starts on its own thread.
    //Before the monitor thread, which folds it every tick.
    CNetAppTracker::Instance().Start(theApp.m_config_dir + L"app_traffic.dat", theApp.m_general_data.track_app_usage);

    //设置1000毫秒触发的定时器
    SetTimer(MAIN_TIMER, 1000, NULL);

    SetTimer(MONITOR_TIMER, theApp.m_general_data.monitor_time_span, NULL);
    //Network baseline now (before the monitor thread runs), so the first sample already has a speed instead of 0 B/s
    {
        unsigned __int64 baseline_in{}, baseline_out{};
        SampleNetworkTraffic(baseline_in, baseline_out);
    }
    AfxBeginThread(MonitorThreadCallback, (LPVOID)this);
    //First sample after 0.3 s; the windows are shown as soon as it is in (OnMonitorInfoUpdated -> FIRST_SHOW_TIMER)
    if (theApp.m_general_data.monitor_time_span > 300)
        SetTimer(FIRST_SAMPLE_TIMER, 300, NULL);

    //初始化窗口位置
    SetItemPosition();
    if (theApp.m_cfg_data.m_position_x != -1 && theApp.m_cfg_data.m_position_y != -1)
        SetWindowPos(nullptr, theApp.m_cfg_data.m_position_x, theApp.m_cfg_data.m_position_y, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
    CheckWindowPos();

    //载入背景图片
    LoadBackGroundImage();

    //设置字体
    SetTextFont();

    //获取启动时的时间
    GetLocalTime(&m_start_time);

    //初始化鼠标提示
    m_tool_tips.Create(this, TTS_ALWAYSTIP);
    m_tool_tips.SetMaxTipWidth(theApp.DPI(600));
    m_tool_tips.AddTool(this, _T(""));
    //The full version runs elevated; let the WM_SETTINGCHANGE broadcast from medium-integrity processes through UIPI
    ::ChangeWindowMessageFilterEx(m_hWnd, WM_SETTINGCHANGE, MSGFLT_ALLOW, nullptr);
    //... and the other appearance broadcasts (accent, visual style, system colours: ApplySystemThemeChange)
    ::ChangeWindowMessageFilterEx(m_hWnd, WM_DWMCOLORIZATIONCOLORCHANGED, MSGFLT_ALLOW, nullptr);
    ::ChangeWindowMessageFilterEx(m_hWnd, WM_THEMECHANGED, MSGFLT_ALLOW, nullptr);
    ::ChangeWindowMessageFilterEx(m_hWnd, WM_SYSCOLORCHANGE, MSGFLT_ALLOW, nullptr);

    //如果程序启动时设置了隐藏主窗口，或窗口的位置在左上角，则先将其不透明度设为0
    if (theApp.m_cfg_data.m_hide_main_window || (theApp.m_cfg_data.m_position_x == 0 && theApp.m_cfg_data.m_position_y == 0))
        SetTransparency(0);

    // (No first-run import offer: usage history is imported from Settings > Network & usage only)

    SetTimer(TASKBAR_TIMER, 100, NULL);

    return TRUE;  // 除非将焦点设置到控件，否则返回 TRUE
}


//当用户拖动最小化窗口时系统调用此函数取得光标
//显示。
HCURSOR CTrafficMonitorDlg::OnQueryDragIcon()
{
    return static_cast<HCURSOR>(m_hIcon);
}

//计算指定秒数的时间内Monitor定时器会触发的次数
static int GetMonitorTimerCount(int second)
{
    int count = second * 1000 / theApp.m_general_data.monitor_time_span;
    if (count <= 0) count = 1;
    return count;
}


void CTrafficMonitorDlg::DoMonitorAcquisition()
{
    //获取网络连接速度
    unsigned __int64 cur_in_speed{}, cur_out_speed{};       //本次监控时间间隔内的下载和上传字节数
    SampleNetworkTraffic(cur_in_speed, cur_out_speed);
    CSkinFile::AddSpeedSample(theApp.m_in_speed, theApp.m_out_speed);     //history for skin sparklines

    m_connection_change_flag = false;    //清除连接发生变化的标志

    //处于自动选择状态时，如果连续30秒没有网速，则可能自动选择的网络不对，此时执行一次自动选择
    if (theApp.m_cfg_data.m_auto_select)
    {
        if (cur_in_speed == 0 && cur_out_speed == 0)
            m_zero_speed_cnt++;
        else
            m_zero_speed_cnt = 0;
        if (m_zero_speed_cnt >= GetMonitorTimerCount(30))
        {
            m_auto_select_request = true;   //AutoSelect runs on the UI thread (HandleNetworkRequests)
            m_zero_speed_cnt = 0;
        }
    }

    {
        CSingleLock history_sync(&m_history_lock, TRUE);

        //检测当前日期是否改变，如果已改变，就向历史流量列表插入一个新的日期
        //Compare the full date: after a resume, the same day of month can be in another month or year.
        SYSTEMTIME current_time;
        GetLocalTime(&current_time);
        const HistoryTraffic& today_traffic = m_history_traffic.GetTodayTraffic();
        if (today_traffic.year != current_time.wYear || today_traffic.month != current_time.wMonth || today_traffic.day != current_time.wDay)
        {
            m_history_traffic.OnDateChanged();
            theApp.m_today_up_traffic = 0;
            theApp.m_today_down_traffic = 0;
            //Write the finished day to the file now with a full save. An incremental save would not write it,
            //and it would be lost if the program did not exit normally.
            SaveHistoryTrafficFull();
        }

        //统计今天已使用的流量
        theApp.m_today_up_traffic += cur_out_speed;
        theApp.m_today_down_traffic += cur_in_speed;
        m_history_traffic.GetTodayTraffic().up_kBytes = theApp.m_today_up_traffic / 1024u;
        m_history_traffic.GetTodayTraffic().down_kBytes = theApp.m_today_down_traffic / 1024u;

        //每隔30秒检查一次是否需要保存流量历史记录：
        //save when 1 MB or more is new since the last save, or when anything is new and the last save is 5 minutes old
        if (m_monitor_time_cnt % GetMonitorTimerCount(30) == GetMonitorTimerCount(30) - 1)
        {
            unsigned __int64 current_kbytes = m_history_traffic.GetTodayTraffic().kBytes();
            unsigned __int64 change_kbytes = (current_kbytes >= m_last_saved_today_kbytes ? current_kbytes - m_last_saved_today_kbytes : current_kbytes);
            ULONGLONG ms_since_last_save = GetTickCount64() - m_last_history_save_tick;
            if (change_kbytes >= 1024u || (change_kbytes > 0 && ms_since_last_save >= 5 * 60 * 1000))
                SaveHistoryTraffic();
        }
    }

    if (m_monitor_time_cnt % GetMonitorTimerCount(3) == GetMonitorTimerCount(3) - 1)
    {
        //重新获取当前连接数量
        static DWORD last_interface_num = -1;
        DWORD interface_num{};
        if (GetNumberOfInterfaces(&interface_num) == NO_ERROR)
        {
            if (last_interface_num != -1 && interface_num != last_interface_num)    //如果连接数发生变化，则重新初始化连接
            {
                if (theApp.m_debug_log)
                {
                    CString info = CCommon::LoadText(IDS_CONNECTION_NUM_CHANGED);
                    info.Replace(_T("<%before%>"), CCommon::IntToString(last_interface_num));
                    info.Replace(_T("<%after%>"), CCommon::IntToString(interface_num));
                    info.Replace(_T("<%cnt%>"), CCommon::IntToString(m_restart_cnt + 1));
                    CCommon::WriteLog(info, theApp.m_log_path.c_str());
                }
                m_reinit_connection_request = true;     //IniConnection runs on the UI thread (HandleNetworkRequests)
            }
            last_interface_num = interface_num;     //(was never updated before, so a change was never detected)
        }

        //The selected interface is no longer in the interface table (e.g. the adapter was removed): re-initialize the connections
        if (m_selected_connection_missing)
        {
            //写入额外的调试信息
            if (theApp.m_debug_log)
            {
                CString log_str;
                log_str = _T("连接名称不匹配：\r\n");
                log_str += _T("Interface not found in IfTable, m_connection_name: ");
                log_str += theApp.m_cfg_data.m_connection_name.c_str();
                CCommon::WriteLog(log_str, (theApp.m_config_dir + L".\\connections.log").c_str());
            }

            m_selected_connection_missing = false;
            m_reinit_connection_request = true;
            CString info = CCommon::LoadText(IDS_CONNECTION_NOT_MATCH);
            info.Replace(_T("<%cnt%>"), CCommon::IntToString(m_restart_cnt + 1));
            CCommon::WriteLog(info, theApp.m_log_path.c_str());
        }
    }

    bool lite_version = false;
#ifdef WITHOUT_TEMPERATURE
    lite_version = true;
#endif

    bool cpu_freq_acquired = false;
    bool gpu_usage_acquired = false;
    m_get_disk_usage_by_pdh = false;

    //获取CPU使用率
    theApp.m_cpu_usage = m_cpu_usage_helper.GetCpuUsage(theApp.m_general_data.cpu_usage_acquire_method == GeneralSettingData::CA_CPU_TIME);

    //获取CPU频率
    //if (lite_version || is_arm64ec || !theApp.m_general_data.IsHardwareEnable(HI_CPU))
    //{
    if (m_cpu_freq_helper.GetCpuFreq(theApp.m_cpu_freq))
        cpu_freq_acquired = true;
    //}

    //获取GPU利用率
    if (lite_version /*|| is_arm64ec*/ || !theApp.m_general_data.IsHardwareEnable(HI_GPU))
    {
        if (m_gpu_usage_helper.GetGpuUsage(theApp.m_gpu_usage))
            gpu_usage_acquired = true;
        else
            theApp.m_gpu_usage = -1;
    }

    //Video memory (PDH, every vendor, also in the lite build)
    //(one counter per adapter: cheap enough to read every tick)
    {
        unsigned long long used{}, total{};
        int percent{};
        if (m_vram_usage_helper.GetVramUsage(used, total, percent))
        {
            theApp.m_gpu_vram_used = used;
            theApp.m_gpu_vram_total = total;
            theApp.m_gpu_vram_usage = percent;
        }
        else
        {
            theApp.m_gpu_vram_usage = -1;
        }
        CDetailData::Instance().SetPdhVram(theApp.m_gpu_vram_used, theApp.m_gpu_vram_total, theApp.m_gpu_vram_usage);
    }

    //获取硬盘利用率
    if (lite_version /*|| is_arm64ec*/ || !theApp.m_general_data.IsHardwareEnable(HI_HDD))
    {
        int disk_index = m_disk_usage_helper.FindDiskIndex(theApp.m_general_data.hard_disk_name);
        //没有找到要监控的硬盘时默认使用总体利用率
        if (disk_index < 0)
        {
            disk_index = m_disk_usage_helper.FindDiskIndex(L"_Total");
            if (disk_index >= 0)
            {
                theApp.m_general_data.hard_disk_name = L"_Total";
            }
            //仍然没有找到使用第1块硬盘
            else
            {
                const auto& disk_names = m_disk_usage_helper.GetDiskNames();
                if (!disk_names.empty())
                {
                    disk_index = 0;
                    theApp.m_general_data.hard_disk_name = disk_names.front();
                }
            }
        }
        if (m_disk_usage_helper.GetDiskUsage(disk_index, theApp.m_hdd_usage))
            m_get_disk_usage_by_pdh = true;
        else
            theApp.m_hdd_usage = -1;
    }

    //获取内存利用率
    MEMORYSTATUSEX statex;
    statex.dwLength = sizeof(statex);
    GlobalMemoryStatusEx(&statex);
    theApp.m_memory_usage = statex.dwMemoryLoad;
    theApp.m_used_memory = static_cast<int>((statex.ullTotalPhys - statex.ullAvailPhys) / 1024);
    theApp.m_total_memory = static_cast<int>(statex.ullTotalPhys / 1024);

#ifndef WITHOUT_TEMPERATURE
    //Generic LHM sensor snapshot for the ring flyouts (DetailData.h): only taken while one of them is open
    OpenHardwareMonitorApi::SensorSnapshot detail_sensors;
    bool detail_sensors_valid = false;
    bool detail_lhm_running = false;
    //Sensor watch of the ring model (CheckitRings.h): the sensors FAN / SENSOR groups read. Monitor thread only; the buffer
    //is kept, so a tick with the same watched sensors copies only their numbers.
    static std::vector<OpenHardwareMonitorApi::WatchedSensor> s_watched;
    static unsigned long long s_watch_generation{};
    static unsigned long long s_watch_request_version{};
    static const void* s_watch_monitor{};
    bool watch_valid = false;
    //获取温度
    //(The early first sample skips it: the first LibreHardwareMonitor update JIT-compiles and reads every sensor, ~0.5 s, and
    //would hold back the first frame. Its values come with the next tick; until then they show as not available.)
    const bool quick_sample = m_quick_first_sample;
    m_quick_first_sample = false;
    if (IsTemperatureNeeded() && theApp.m_pMonitor != nullptr && !quick_sample)
    {
        CSingleLock sync(&theApp.m_minitor_lib_critical, TRUE);
        CString error_info = CCommon::LoadText(IDS_HARDWARE_INFO_ACQUIRE_FAILED_ERROR);

        auto getHardwareInfo = [&]() {
            __try
            {
                theApp.m_pMonitor->GetHardwareInfo();
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                CheckitMessageBox(nullptr, error_info, MB_ICONERROR | MB_OK);
            }
        };

        const bool detail_wanted = CDetailData::Instance().IsSensorSnapshotWanted();
        theApp.m_pMonitor->SetDetailSnapshotWanted(detail_wanted);
        //A new LHM instance (monitoring switched off and on) has no watch yet
        if (s_watch_monitor != theApp.m_pMonitor.get())
        {
            s_watch_monitor = theApp.m_pMonitor.get();
            s_watch_request_version = 0;
            s_watch_generation = 0;
            s_watched.clear();
        }
        {
            std::vector<std::wstring> watch_ids;
            unsigned int watch_kinds = 0;
            if (CRingEngine::Instance().GetWatchRequest(watch_ids, watch_kinds, s_watch_request_version))
                theApp.m_pMonitor->SetSensorWatch(watch_ids, watch_kinds);
        }
        getHardwareInfo();
        detail_lhm_running = true;
        watch_valid = theApp.m_pMonitor->GetWatchedSensors(s_watched, s_watch_generation);
        if (detail_wanted)
            detail_sensors_valid = theApp.m_pMonitor->GetDetailSnapshot(detail_sensors);
        auto monitor_error_message{ OpenHardwareMonitorApi::GetErrorMessage() };
        if (!monitor_error_message.empty())
        {
            CheckitMessageBox(nullptr, monitor_error_message.c_str(), MB_ICONERROR | MB_OK);
        }
        //theApp.m_cpu_temperature = theApp.m_pMonitor->CpuTemperature();
        theApp.m_gpu_temperature = theApp.m_pMonitor->GpuTemperature();
        //theApp.m_hdd_temperature = theApp.m_pMonitor->HDDTemperature();
        theApp.m_main_board_temperature = theApp.m_pMonitor->MainboardTemperature();
        theApp.m_memory_temperature = theApp.m_pMonitor->MemoryTemperature();
        if (!gpu_usage_acquired)
        {
            const float gpu_usage = theApp.m_pMonitor->GpuUsage();     //rounded like the CPU usage (was truncated)
            theApp.m_gpu_usage = (gpu_usage < 0.f ? -1 : static_cast<int>(std::lround(gpu_usage)));
        }
        if (!cpu_freq_acquired)
            theApp.m_cpu_freq = theApp.m_pMonitor->CpuFreq();
        //获取CPU温度
        if (!theApp.m_pMonitor->AllCpuTemperature().empty())
        {
            if (theApp.m_general_data.cpu_core_name == CCommon::LoadText(IDS_AVREAGE_TEMPERATURE).GetString())  //如果选择了平均温度
            {
                theApp.m_cpu_temperature = theApp.m_pMonitor->CpuTemperature();
            }
            else
            {
                auto iter = theApp.m_pMonitor->AllCpuTemperature().find(theApp.m_general_data.cpu_core_name);
                if (iter == theApp.m_pMonitor->AllCpuTemperature().end())
                {
                    // Configured sensor not available: use the preferred (package) sensor for display,
                    // but keep the user's setting so it applies again when the sensor comes back.
                    iter = theApp.m_pMonitor->AllCpuTemperature().find(theApp.m_pMonitor->CpuPreferredTemperatureName());
                    if (iter == theApp.m_pMonitor->AllCpuTemperature().end())
                        iter = theApp.m_pMonitor->AllCpuTemperature().begin();
                }
                theApp.m_cpu_temperature = iter->second;
            }
        }
        else
        {
            theApp.m_cpu_temperature = -1;
        }
        //获取硬盘温度
        if (!theApp.m_pMonitor->AllHDDTemperature().empty())
        {
            auto iter = theApp.m_pMonitor->AllHDDTemperature().find(theApp.m_general_data.hard_disk_name);
            if (iter == theApp.m_pMonitor->AllHDDTemperature().end())
            {
                iter = theApp.m_pMonitor->AllHDDTemperature().begin();
                theApp.m_general_data.hard_disk_name = iter->first;
            }
            theApp.m_hdd_temperature = iter->second;
        }
        else
        {
            theApp.m_hdd_temperature = -1;
        }
        //获取硬盘利用率
        if (!m_get_disk_usage_by_pdh)
        {
            if (!theApp.m_pMonitor->AllHDDUsage().empty())
            {
                auto iter = theApp.m_pMonitor->AllHDDUsage().find(theApp.m_general_data.hard_disk_name);
                if (iter == theApp.m_pMonitor->AllHDDUsage().end())
                {
                    iter = theApp.m_pMonitor->AllHDDUsage().begin();
                    theApp.m_general_data.hard_disk_name = iter->first;
                }
                theApp.m_hdd_usage = iter->second;
            }
            else
            {
                theApp.m_hdd_usage = -1;
            }
        }
    }
#endif

    //Ring flyout details (DetailData.h): 60 s histories and today's peaks every tick, plus the extra data of an open flyout.
    //Runs here, on the monitor thread, before WM_MONITOR_INFO_UPDATED is sent to the UI thread.
    {
        CDetailData::TickInput detail_input;
        detail_input.monitor_interval_ms = theApp.m_general_data.monitor_time_span;
        detail_input.cpu_usage = theApp.m_cpu_usage;
        detail_input.cpu_freq_ghz = theApp.m_cpu_freq;
        detail_input.cpu_temperature = theApp.m_cpu_temperature;
        detail_input.gpu_usage = theApp.m_gpu_usage;
        detail_input.gpu_temperature = theApp.m_gpu_temperature;
        detail_input.board_temperature = theApp.m_main_board_temperature;
        detail_input.memory_temperature = theApp.m_memory_temperature;
        detail_input.in_speed = theApp.m_in_speed;
        detail_input.out_speed = theApp.m_out_speed;
        detail_input.today_up = theApp.m_today_up_traffic;
        detail_input.today_down = theApp.m_today_down_traffic;
        {
            CSingleLock net_sync(&m_net_lock, TRUE);
            detail_input.select_all_connections = theApp.m_cfg_data.m_select_all;
            if (!theApp.m_cfg_data.m_select_all && m_connection_selected >= 0 && m_connection_selected < static_cast<int>(m_connections.size()))
                detail_input.selected_luid = m_connections[m_connection_selected].luid.Value;
        }
#ifndef WITHOUT_TEMPERATURE
        detail_input.lhm_running = detail_lhm_running;
        detail_input.sensors = detail_sensors_valid ? &detail_sensors : nullptr;
#endif
        CDetailData::Instance().OnMonitorTick(detail_input);

        //Ring model: FAN / SENSOR values, the sensor catalog and the fan list (CheckitRings.h)
        CRingEngine::TickInput ring_input;
        ring_input.monitor_interval_ms = theApp.m_general_data.monitor_time_span;
        ring_input.gpu_temperature = theApp.m_gpu_temperature;
#ifndef WITHOUT_TEMPERATURE
        ring_input.lhm_running = detail_lhm_running;
        ring_input.watched = watch_valid ? &s_watched : nullptr;
        ring_input.watch_generation = s_watch_generation;
        ring_input.snapshot = detail_sensors_valid ? &detail_sensors : nullptr;
#endif
        CRingEngine::Instance().OnMonitorTick(ring_input);

        //The CSV log of readings (ReadingsLog.h): one formatted line per interval, no file I/O on this thread
        CReadingsLogger::Instance().OnMonitorTick();

        //Per-application network usage: fold this interval's per-process bytes (nothing to do when not running)
        CNetAppTracker::Instance().OnTick();
    }

    //通知插件获取数据，以及向插件传递监控数据
    for (const auto& plugin_info : theApp.m_plugins.GetPlugins())
    {
        if (plugin_info.plugin != nullptr)
        {
            plugin_info.plugin->DataRequired();
            ITMPlugin::MonitorInfo monitor_info;
            monitor_info.up_speed = theApp.m_out_speed;
            monitor_info.down_speed = theApp.m_in_speed;
            monitor_info.cpu_usage = theApp.m_cpu_usage;
            monitor_info.memory_usage = theApp.m_memory_usage;
            monitor_info.gpu_usage = theApp.m_gpu_usage;
            monitor_info.hdd_usage = theApp.m_hdd_usage;
            monitor_info.cpu_temperature = theApp.m_cpu_temperature;
            monitor_info.gpu_temperature = theApp.m_gpu_temperature;
            monitor_info.hdd_temperature = theApp.m_hdd_temperature;
            monitor_info.cpu_freq = theApp.m_cpu_freq;
            monitor_info.main_board_temperature = theApp.m_main_board_temperature;
            plugin_info.plugin->OnMonitorInfo(monitor_info);
        }
    }

    m_monitor_time_cnt++;

    //发送监控信息更新消息
    SendMessage(WM_MONITOR_INFO_UPDATED);
}

UINT CTrafficMonitorDlg::MonitorThreadCallback(LPVOID dwUser)
{
    CTrafficMonitorDlg* pThis = (CTrafficMonitorDlg*)dwUser;
    while (true)
    {
        //获取一次监控数据
        if (pThis->m_monitor_data_required)
        {
            pThis->DoMonitorAcquisition();
            //获取到监控数据后重置flag
            pThis->m_monitor_data_required = false;
        }
        else
        {
            //Sleep until the next tick (OnTimer) or the exit request sets the event; the timeout is only a safety net.
            //(Polling every 10 ms woke the thread 100 times a second for nothing.)
            ::WaitForSingleObject(pThis->m_monitor_wake_event.m_hObject, 1000);
        }

        // 检查退出标志
        if (pThis->m_is_thread_exit)
        {
            // 触发事件，通知主线程工作线程已退出
            pThis->m_threadExitEvent.SetEvent();
            return 0;
        }
    }

    return 0;
}


void CTrafficMonitorDlg::ExitMonitorThread()
{
    // 通知线程退出
    m_is_thread_exit = true;
    m_monitor_wake_event.SetEvent();

    // 等待线程退出
    ::WaitForSingleObject(m_threadExitEvent.m_hObject, 1000);
}


//Shows the windows once after the start: on the first sample (FIRST_SHOW_TIMER, about 0.3 s after the start) or at the
//latest on the first MAIN_TIMER tick (1 s), as before
void CTrafficMonitorDlg::DoFirstStart()
{
    if (!m_first_start)
        return;
    //将设置窗口置顶的处理放在这里是用于解决
    //放在初始化函数中可能会出现设置置顶无效的问题
    SetAlwaysOnTop();       //设置窗口置顶
    SetMousePenetrate();    //设置鼠标穿透
    if (theApp.m_cfg_data.m_hide_main_window)   //设置隐藏主窗口
        ShowWindow(SW_HIDE);

    //打开任务栏窗口
    if (theApp.m_cfg_data.m_show_task_bar_wnd && m_tBarDlg == nullptr)
        OpenTaskBarWnd();

    //如果窗口的位置为(0, 0)，则在初始化时MoveWindow函数无效，此时再移动一次窗口
    if (theApp.m_cfg_data.m_position_x == 0 && theApp.m_cfg_data.m_position_y == 0)
    {
        SetWindowPos(nullptr, theApp.m_cfg_data.m_position_x, theApp.m_cfg_data.m_position_y, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
    }
    SetTransparency();              //重新设置窗口不透明度

    //检查主窗口所在位置的DPI是否变化
    UINT dpi_x, dpi_y;
    CRect rect;
    GetWindowRect(rect);
    bool rtn = theApp.DPIFromRect(rect, & dpi_x, & dpi_y);
    int dpi = static_cast<int>(dpi_x);
    if (rtn && dpi != theApp.GetDpi())
    {
        theApp.SetDPI(dpi_x);
        m_tool_tips.SetMaxTipWidth(theApp.DPI(600));
        LoadSkinLayout();   //根据当前选择的皮肤获取布局数据
        SetItemPosition();  //初始化窗口位置
        LoadBackGroundImage();
        SetTextFont();      //重新加载字体
        Invalidate(FALSE);  //重绘界面
    }

    m_first_start = false;
    if (!theApp.m_cfg_data.m_hide_main_window)
        Invalidate(FALSE);  //the values of the first sample (OnMonitorInfoUpdated does not draw before the first show)
}


void CTrafficMonitorDlg::OnTimer(UINT_PTR nIDEvent)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    if (nIDEvent == MONITOR_TIMER)
    {
        //通知线程获取监控数据
        m_monitor_data_required = true;
        m_monitor_wake_event.SetEvent();
        HandleNetworkRequests();
    }

    if (nIDEvent == FIRST_SAMPLE_TIMER)
    {
        //First sample soon after the start (the counters have had ~0.3 s since they were opened), so the taskbar window opens
        //with real values instead of waiting for the first MONITOR_TIMER tick
        KillTimer(FIRST_SAMPLE_TIMER);
        m_quick_first_sample = true;
        m_monitor_data_required = true;
        m_monitor_wake_event.SetEvent();
    }

    if (nIDEvent == FIRST_SHOW_TIMER)
    {
        KillTimer(FIRST_SHOW_TIMER);
        DoFirstStart();
    }

    if (nIDEvent == THEME_REFRESH_TIMER)
    {
        KillTimer(THEME_REFRESH_TIMER);
        ApplySystemThemeChange();
    }

    if (nIDEvent == MAIN_TIMER)
    {
        //The settings app is open: keep its live lists fresh; when it has closed, stop the full sensor snapshot
        if (m_settings_process != nullptr)
        {
            if (::WaitForSingleObject(m_settings_process, 0) == WAIT_TIMEOUT)
                WriteSettingsContext();
            else
            {
                ::CloseHandle(m_settings_process);
                m_settings_process = nullptr;
                CRingEngine::Instance().SetCatalogWanted(false);
            }
        }
        m_timer_cnt++;
        if (m_first_start)      //normally done already, on the first sample (FIRST_SHOW_TIMER)
            DoFirstStart();

        if (theApp.m_main_wnd_data.m_always_on_top && !theApp.m_cfg_data.m_hide_main_window)
        {
            //每隔1秒钟就判断一下前台窗口是否全屏
            CRect rect;
            GetWindowRect(rect);
            HMONITOR h_current_monitor = ::MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST);
            m_is_foreground_fullscreen = CCommon::IsForegroundFullscreen(h_current_monitor);
            if (theApp.m_main_wnd_data.hide_main_wnd_when_fullscreen)       //当设置了全屏时隐藏悬浮窗时
            {
                //Only on a change: shown again without taking the focus, and put back on top of the other windows
                if (m_is_foreground_fullscreen || theApp.m_cfg_data.m_hide_main_window)
                {
                    if (IsWindowVisible())
                        ShowWindow(SW_HIDE);
                }
                else if (!IsWindowVisible())
                {
                    ShowWindow(SW_SHOWNOACTIVATE);
                    SetAlwaysOnTop();
                }
            }
            else            //如果没有设置全屏时隐藏悬浮窗，则如果有程序进入全屏状态，则设置一次窗口置顶
            {
                static bool last_foreground_fullscreen;
                if (!last_foreground_fullscreen && m_is_foreground_fullscreen)
                {
                    SetAlwaysOnTop();
                }
                last_foreground_fullscreen = m_is_foreground_fullscreen;
            }
        }

        if (!m_menu_popuped)
        {
            //程序启动后若干秒的时候根据设置重新执行“总是置顶”、“鼠标穿透”和“隐藏主窗口”的操作，防止设置没有生效
            if (m_timer_cnt == 5 || m_timer_cnt == 9)
            {
                if (!theApp.m_cfg_data.m_hide_main_window)
                {
                    SetAlwaysOnTop();
                    SetMousePenetrate();
                }
                else
                {
                    ShowWindow(SW_HIDE);
                }
            }

            if (m_timer_cnt % 300 == 299 && CBaseDialog::IsAllDialogClosed() && !theApp.m_cfg_data.m_hide_main_window && theApp.m_main_wnd_data.m_always_on_top)
            {
                SetAlwaysOnTop();       //每5分钟执行一次设置窗口置顶
            }
        }
        else
        {
            m_tool_tips.Pop();          //显示了右键菜单时，不显示鼠标提示
        }

        if (m_timer_cnt % 30 == 26)     //每隔30秒钟检测一次窗口位置，当窗口位置发生变化时保存设置
        {
            static int last_pos_x{ -1 }, last_pos_y{ -1 };
            if (last_pos_x != theApp.m_cfg_data.m_position_x || last_pos_y != theApp.m_cfg_data.m_position_y)
            {
                theApp.SaveConfig();
                last_pos_x = theApp.m_cfg_data.m_position_x;
                last_pos_y = theApp.m_cfg_data.m_position_y;
            }
        }

        if (m_timer_cnt % 2 == 1)       //每隔2秒钟获取一次屏幕区域
        {
            GetScreenSize();
            CheckWindowPos();
        }

        //只有主窗口和任务栏窗口至少有一个显示时才执行下面的处理
        if (!theApp.m_cfg_data.m_hide_main_window || theApp.m_cfg_data.m_show_task_bar_wnd)
        {
            //Watchdog: the taskbar window should show but does not exist (its creation failed, or it was destroyed
            //without telling us). Seen once right after a previous instance exited; it never came back by itself.
            if (theApp.m_cfg_data.m_show_task_bar_wnd && !IsTaskbarWndValid() && m_timer_cnt % 10 == 5
                && m_taskbar_wnd_recover_cnt < 30)
            {
                m_taskbar_wnd_recover_cnt++;
                CCommon::WriteLog((L"Taskbar window missing, creating it again (" + std::to_wstring(m_taskbar_wnd_recover_cnt) + L")").c_str(), theApp.m_log_path.c_str());
                CloseTaskBarWnd();
                OpenTaskBarWnd();
            }
            //每隔10秒钟检测一次是否可以嵌入任务栏
            if (!theApp.m_win_version.IsWine() && IsTaskbarWndValid() && m_timer_cnt % 10 == 1)
            {
                if (m_tBarDlg->GetCannotInsertToTaskBar() && m_insert_to_taskbar_cnt < MAX_INSERT_TO_TASKBAR_CNT)
                {
                    CloseTaskBarWnd();
                    OpenTaskBarWnd();
                    m_insert_to_taskbar_cnt++;
                    if (m_tBarDlg->GetCannotInsertToTaskBar() && m_insert_to_taskbar_cnt >= WARN_INSERT_TO_TASKBAR_CNT)
                    {
                        //写入错误日志
                        CString info = CCommon::LoadText(IDS_CONNOT_INSERT_TO_TASKBAR_ERROR_LOG);
                        info.Replace(_T("<%cnt%>"), CCommon::IntToString(m_insert_to_taskbar_cnt));
                        info.Replace(_T("<%error_code%>"), CCommon::IntToString(m_tBarDlg->GetErrorCode()));
                        CCommon::WriteLog(info, theApp.m_log_path.c_str());
                        if (m_cannot_insert_to_task_bar_warning)      //确保提示信息只弹出一次
                        {
                            //弹出错误信息
                            m_cannot_insert_to_task_bar_warning = false;
                            CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_CONNOT_INSERT_TO_TASKBAR, _T(" ") + CCommon::IntToString(m_tBarDlg->GetErrorCode())), MB_OK | MB_ICONWARNING);
                        }
                    }
                }
                if (!m_tBarDlg->GetCannotInsertToTaskBar())
                {
                    m_insert_to_taskbar_cnt = 0;
                }
            }
        }

        //检查是否需要弹出鼠标提示
        //setting_data: 消息提示的设置数据
        //value: 当前的值
        //last_value: 传递一个static或可以在此lambda表达式调用结束后继续存在的变量，用于保存上一次的值
        //notify_time: 传递一个static或可以在此lambda表达式调用结束后继续存在的变量，用于记录上次弹出提示的时间（定时器触发次数）
        //tip_str: 要提示的消息
        auto checkNotifyTip = [&](GeneralSettingData::NotifyTipSettings setting_data, int value, int& last_value, int& notify_time, LPCTSTR tip_str)
        {
            if (setting_data.enable)
            {
                if (last_value < setting_data.tip_value && value >= setting_data.tip_value && (m_timer_cnt - notify_time > static_cast<unsigned int>(theApp.m_notify_interval)))
                {
                    ShowNotifyTip(CCommon::LoadText(IDS_TRAFFICMONITOR), tip_str);      //title "CheckIT"
                    notify_time = m_timer_cnt;
                }
                last_value = value;
            }
        };

        //检查是否要弹出内存使用率超出提示
        CString info;
        info.Format(CCommon::LoadText(IDS_MEMORY_UDAGE_EXCEED, _T(" %d%%")), theApp.m_memory_usage);
        static int last_memory_usage;
        static int memory_usage_notify_time{ -theApp.m_notify_interval };       //记录上次弹出提示时的时间
        checkNotifyTip(theApp.m_general_data.memory_usage_tip, theApp.m_memory_usage, last_memory_usage, memory_usage_notify_time, info.GetString());

        //检查是否要弹出CPU温度使用率超出提示
        info.Format(CCommon::LoadText(IDS_CPU_TEMPERATURE_EXCEED, _T(" %d°C")), static_cast<int>(theApp.m_cpu_temperature));
        static int last_cpu_temp;
        static int cpu_temp_notify_time{ -theApp.m_notify_interval };       //记录上次弹出提示时的时间
        checkNotifyTip(theApp.m_general_data.cpu_temp_tip, theApp.m_cpu_temperature, last_cpu_temp, cpu_temp_notify_time, info.GetString());

        //检查是否要弹出显卡温度使用率超出提示
        info.Format(CCommon::LoadText(IDS_GPU_TEMPERATURE_EXCEED, _T(" %d°C")), static_cast<int>(theApp.m_gpu_temperature));
        static int last_gpu_temp;
        static int gpu_temp_notify_time{ -theApp.m_notify_interval };       //记录上次弹出提示时的时间
        checkNotifyTip(theApp.m_general_data.gpu_temp_tip, theApp.m_gpu_temperature, last_gpu_temp, gpu_temp_notify_time, info.GetString());

        //检查是否要弹出硬盘温度使用率超出提示
        info.Format(CCommon::LoadText(IDS_HDD_TEMPERATURE_EXCEED, _T(" %d°C")), static_cast<int>(theApp.m_hdd_temperature));
        static int last_hdd_temp;
        static int hdd_temp_notify_time{ -theApp.m_notify_interval };       //记录上次弹出提示时的时间
        checkNotifyTip(theApp.m_general_data.hdd_temp_tip, theApp.m_hdd_temperature, last_hdd_temp, hdd_temp_notify_time, info.GetString());

        //检查是否要弹出主板温度使用率超出提示
        info.Format(CCommon::LoadText(IDS_MBD_TEMPERATURE_EXCEED, _T(" %d°C")), static_cast<int>(theApp.m_main_board_temperature));
        static int last_main_board_temp;
        static int main_board_temp_notify_time{ -theApp.m_notify_interval };        //记录上次弹出提示时的时间
        checkNotifyTip(theApp.m_general_data.mainboard_temp_tip, theApp.m_main_board_temperature, last_main_board_temp, main_board_temp_notify_time, info.GetString());


        //Bluetooth device battery low: once per device each time it falls to the limit (and once for a device that is
        //already low when CheckIT starts or the device connects)
        if (theApp.m_general_data.device_battery_tip.enable)
        {
            static unsigned long long battery_version = 0;
            static std::map<std::wstring, int> battery_last;      //device id -> last level seen
            const unsigned long long version = CDeviceBattery::Instance().GetVersion();
            if (version != battery_version)
            {
                battery_version = version;
                const int limit = theApp.m_general_data.device_battery_tip.tip_value;
                for (const auto& device : CDeviceBattery::Instance().GetDevices())
                {
                    const std::wstring key = device.id.empty() ? device.name : device.id;
                    auto last = battery_last.find(key);
                    const bool was_above = (last == battery_last.end() || last->second > limit);
                    if (device.percent >= 0 && device.percent <= limit && was_above)
                    {
                        CString tip = CCommon::LoadText(L"IDS_DEVICE_BATTERY_LOW");
                        if (tip.IsEmpty() || tip == L"IDS_DEVICE_BATTERY_LOW")
                            tip = _T("<%1%> battery is low: <%2%>%");
                        tip.Replace(_T("<%1%>"), device.name.c_str());
                        tip.Replace(_T("<%2%>"), std::to_wstring(device.percent).c_str());
                        ShowNotifyTip(CCommon::LoadText(IDS_TRAFFICMONITOR), tip.GetString());
                    }
                    battery_last[key] = device.percent;
                }
            }
        }

        //检查是否要弹出流量使用超出提示
        if (theApp.m_general_data.traffic_tip_enable)
        {
            static __int64 last_today_traffic;
            __int64 traffic_tip_value;
            if (theApp.m_general_data.traffic_tip_unit == 0)
                traffic_tip_value = static_cast<__int64>(theApp.m_general_data.traffic_tip_value) * 1024 * 1024;
            else
                traffic_tip_value = static_cast<__int64>(theApp.m_general_data.traffic_tip_value) * 1024 * 1024 * 1024;

            __int64 today_traffic = theApp.m_today_up_traffic + theApp.m_today_down_traffic;
            if (last_today_traffic < traffic_tip_value && today_traffic >= traffic_tip_value)
            {
                CString info = CCommon::LoadText(IDS_TODAY_TRAFFIC_EXCEED, _T(" ") + CCommon::DataSizeToString(today_traffic));
                ShowNotifyTip(CCommon::LoadText(IDS_TRAFFICMONITOR), info.GetString());
            }
            last_today_traffic = today_traffic;
        }

        //The theme is re-read on WM_SETTINGCHANGE ("ImmersiveColorSet", see OnSettingChange); this is only a safety net
        if (m_timer_cnt % 5 == 0)
            CWindowsSettingHelper::CheckWindows10LightTheme();

        //Light/dark mode: the taskbar default style, the notification area icon and the skin (also applied at once
        //by ApplySystemThemeChange when Windows reports the change)
        ApplyLightModeChange();

        //根据任务栏颜色自动设置任务栏窗口背景色
        if (theApp.m_taskbar_data.auto_set_background_color && theApp.m_win_version.IsWindows8OrLater()
            && IsTaskbarWndValid() && theApp.m_taskbar_data.transparent_color != 0
            && !m_is_foreground_fullscreen && theApp.m_taskbar_data.disable_d2d)
        {
            CRect rect;
            ::GetWindowRect(m_tBarDlg->GetSafeHwnd(), rect);
            int pointx{ rect.left - 1 };
            if (theApp.m_taskbar_data.tbar_wnd_on_left && m_tBarDlg->IsTasksbarOnTopOrBottom())
                pointx = rect.right + 1;
            int pointy = rect.bottom;
            if (pointx < 0) pointx = 0;
            if (pointx >= m_screen_size.cx) pointx = m_screen_size.cx - 1;
            if (pointy < 0) pointy = 0;
            if (pointy >= m_screen_size.cy) pointy = m_screen_size.cy - 1;
            COLORREF color = ::GetPixel(m_desktop_dc, pointx, pointy);        //取任务栏窗口左侧1像素处的颜色作为背景色
            if (!CCommon::IsColorSimilar(color, theApp.m_taskbar_data.back_color) && (/*CWindowsSettingHelper::IsWindows10LightTheme() ||*/ color != 0))
            {
                bool is_taskbar_transparent{ theApp.m_taskbar_data.IsTaskbarTransparent()};
                theApp.m_taskbar_data.back_color = color;
                theApp.m_taskbar_data.SetTaskabrTransparent(is_taskbar_transparent);
                if (is_taskbar_transparent)
                    m_tBarDlg->ApplyWindowTransparentColor();
            }
        }

        //当检测到背景色和文字颜色都为黑色写入错误日志
        static bool erro_log_write{ false };
        if (theApp.m_taskbar_data.back_color == 0 && !theApp.m_taskbar_data.text_colors.empty() && theApp.m_taskbar_data.text_colors.begin()->second.label == 0)
        {
            if (!erro_log_write)
            {
                CString log_str;
                log_str.Format(_T("检查到背景色和文字颜色都为黑色。IsWindows10LightTheme: %d, 系统启动时间：%d/%.2d/%.2d %.2d:%.2d:%.2d"),
                    CWindowsSettingHelper::IsWindows10LightTheme(), m_start_time.wYear, m_start_time.wMonth, m_start_time.wDay, m_start_time.wHour, m_start_time.wMinute, m_start_time.wSecond);
                CCommon::WriteLog(log_str, theApp.m_log_path.c_str());
                erro_log_write = true;
            }
        }
        else
        {
            erro_log_write = false;
        }

        UpdateNotifyIconTip();


    }

    if (nIDEvent == DELAY_TIMER)
    {
        AutoSelect();
        KillTimer(DELAY_TIMER);
    }

    if (nIDEvent == TASKBAR_TIMER)
    {
        ++m_taskbar_timer_cnt;
        if (m_taskbar_timer_cnt % 5 == 0 && theApp.m_cfg_data.m_show_task_bar_wnd && theApp.m_taskbar_data.show_taskbar_wnd_in_secondary_display)
        {
            static int last_taskbar_num = 0;
            int taskbar_num = CTaskbarHelper::GetSecondaryTaskbarNum();
            //如果副显示器的任务栏数量发生变化，则重启任务栏窗口
            if (last_taskbar_num != taskbar_num)
            {
                last_taskbar_num = taskbar_num;
                //延迟一段时间后重启任务栏窗口
                KillTimer(RESTART_TASKBAR_TIMER);
                SetTimer(RESTART_TASKBAR_TIMER, 500, [](HWND, UINT, UINT_PTR, DWORD) {
                    theApp.m_pMainWnd->SendMessage(WM_REOPEN_TASKBAR_WND);
                    ::KillTimer(theApp.m_pMainWnd->GetSafeHwnd(), RESTART_TASKBAR_TIMER);
                });
            }
        }

        if (IsTaskbarWndValid())
        {
            //启动时就隐藏主窗体的情况下，无法收到dpichange消息，故需要手动检查
            //每次100ms*10执行一次屏幕DPI检查，并且尽可能少的检查操作系统版本
            if (m_taskbar_timer_cnt % 10 == 0 && theApp.m_win_version.IsWindows8Point1OrLater())
            {
                CTaskBarDlg::CheckWindowMonitorDPIAndHandle(*m_tBarDlg, [p_TaskBarDlg = m_tBarDlg](UINT new_dpi_x, UINT new_dpi_y)
                                                            {
                                                                // auto s_dpi = std::to_string(new_dpi_x);
                                                                // s_dpi += '\n';
                                                                // TRACE(s_dpi.c_str());
                                                                //考虑到任务栏窗口可能和主窗口不在同一个屏幕上，dpi可能不同
                                                                //设置DPI并刷新窗口
                                                                p_TaskBarDlg->SetDPI(new_dpi_x);
                                                                p_TaskBarDlg->SetTextFont();
                                                                p_TaskBarDlg->CalculateWindowSize(); });
            }

            m_tBarDlg->OnTaskbarTimer();    //follows the taskbar; repaints when needed
        }
    }

    if (nIDEvent == DELETE_NOTIFY_ICON_TIMER)
    {
        DeleteNotifyIcon();
        KillTimer(DELETE_NOTIFY_ICON_TIMER);
    }

    CDialog::OnTimer(nIDEvent);
}


void CTrafficMonitorDlg::OnRButtonUp(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    CheckClickedItem(point);
    bool is_plugin_item_clicked = (m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr);
    ITMPlugin* plugin{};
    if (is_plugin_item_clicked)
    {
        plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
        if (plugin != nullptr && plugin->GetAPIVersion() >= 3)
        {
            if (m_clicked_item.PluginItem()->OnMouseEvent(IPluginItem::MT_RCLICKED, point.x, point.y, (void*)GetSafeHwnd(), 0) != 0)
                return;
        }
    }
    //设置点击鼠标右键弹出菜单
    CMenu* pContextMenu = (is_plugin_item_clicked ? theApp.m_main_menu_plugin.GetSubMenu(0) : theApp.m_main_menu.GetSubMenu(0));
    CPoint point1;  //定义一个用于确定光标位置的位置
    GetCursorPos(&point1);  //获取当前光标的位置，以便使得菜单可以跟随光标
    CRect keyboard_anchor_rect;
    if (m_menu_from_keyboard)
    {
        // Opened from the keyboard: anchor the menu at the window instead of the mouse cursor
        GetWindowRect(keyboard_anchor_rect);
        point1.SetPoint(keyboard_anchor_rect.left, keyboard_anchor_rect.bottom);
    }
    //设置默认菜单项
    switch (theApp.m_main_wnd_data.double_click_action)
    {
    case DoubleClickAction::CONNECTION_INFO:
        pContextMenu->SetDefaultItem(ID_NETWORK_INFO);
        break;
        //case DoubleClickAction::HISTORY_TRAFFIC:
        //  pContextMenu->SetDefaultItem(ID_TRAFFIC_HISTORY);
        //  break;
    case DoubleClickAction::SHOW_MORE_INFO:
        pContextMenu->SetDefaultItem(ID_SHOW_CPU_MEMORY);
        break;
    case DoubleClickAction::OPTIONS:
        pContextMenu->SetDefaultItem(ID_OPTIONS);
        break;
        //case DoubleClickAction::CHANGE_SKIN:
        //  pContextMenu->SetDefaultItem(ID_CHANGE_SKIN);
        //  break;
    default:
        pContextMenu->SetDefaultItem(-1);
        break;
    }

    //(No plugin popup in the menu any more: CheckIT ships no plugins, see CTrafficMonitorApp::InitMenuResourse)
    //更新插件子菜单
    theApp.UpdatePluginMenu(&theApp.m_main_menu_plugin_sub_menu, plugin, 2);
    //Live texts, theme, DPI and the owner-drawn items of the Fluent menu
    CCheckitMenu::Prepare(pContextMenu, CheckitMenuKind::Main, CheckitMenuSource::Main, point1);

    if (m_menu_from_keyboard)
    {
        // Keep the menu from covering the window: place it below, or above when there is no room
        TPMPARAMS tpm_params{ sizeof(TPMPARAMS), keyboard_anchor_rect };
        if (!CCheckitMenu::Track(pContextMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL, point1, this, &tpm_params.rcExclude))
            pContextMenu->TrackPopupMenuEx(TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL, point1.x, point1.y, this, &tpm_params);
    }
    else
    {
        if (!CCheckitMenu::Track(pContextMenu, TPM_LEFTALIGN | TPM_RIGHTBUTTON, point1, this))
            pContextMenu->TrackPopupMenu(TPM_LEFTALIGN | TPM_RIGHTBUTTON, point1.x, point1.y, this); //在指定位置显示弹出菜单
    }

    if (!m_menu_from_keyboard)      // called from OnContextMenu: the current message is WM_CONTEXTMENU, do not pass it to Default()
        CDialog::OnRButtonUp(nFlags, point1);
}


void CTrafficMonitorDlg::OnLButtonDown(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    CheckClickedItem(point);
    bool plugin_item_clicked = false;   //是否响应了插件项目的左键点击事件
    if (m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr)      //点击的是否为插件项目
    {
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
        if (plugin != nullptr && plugin->GetAPIVersion() >= 3)
        {
            if (m_clicked_item.PluginItem()->OnMouseEvent(IPluginItem::MT_LCLICKED, point.x, point.y, (void*)GetSafeHwnd(), 0) != 0)
            {
                plugin_item_clicked = true;
                Invalidate();
            }
        }
    }

    //在未锁定窗口位置时允许通过点击窗口内部来拖动窗口
    if (!theApp.m_main_wnd_data.m_lock_window_pos && !plugin_item_clicked)
        PostMessage(WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(point.x, point.y));
    CDialog::OnLButtonDown(nFlags, point);
}


void CTrafficMonitorDlg::OnNetworkInfo()
{
    // TODO: 在此添加命令处理程序代码
    //弹出“连接详情”对话框
    CNetworkInfoDlg aDlg(m_connections, m_connection_selected);
    ////向CNetworkInfoDlg类传递自启动以来已发送和接收的字节数
    //aDlg.m_in_bytes = m_pIfTable->table[m_connections[m_connection_selected].index].dwInOctets - m_connections[m_connection_selected].in_bytes;
    //aDlg.m_out_bytes = m_pIfTable->table[m_connections[m_connection_selected].index].dwOutOctets - m_connections[m_connection_selected].out_bytes;
    aDlg.m_start_time = m_start_time;
    aDlg.DoModal();
    //SetAlwaysOnTop(); //由于在“连接详情”对话框内设置了取消窗口置顶，所有在对话框关闭后，重新设置窗口置顶
    if (m_tBarDlg != nullptr)
        m_tBarDlg->m_tool_tips.SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);  //重新设置任务栏窗口的提示信息置顶
}


void CTrafficMonitorDlg::OnAlwaysOnTop()
{
    // TODO: 在此添加命令处理程序代码
    theApp.m_main_wnd_data.m_always_on_top = !theApp.m_main_wnd_data.m_always_on_top;
    SetAlwaysOnTop();
    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnTransparency100()
{
    // TODO: 在此添加命令处理程序代码
    theApp.m_cfg_data.m_transparency = 100;
    SetTransparency();
    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnTransparency80()
{
    // TODO: 在此添加命令处理程序代码
    theApp.m_cfg_data.m_transparency = 80;
    SetTransparency();
    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnTransparency60()
{
    // TODO: 在此添加命令处理程序代码
    theApp.m_cfg_data.m_transparency = 60;
    SetTransparency();
    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnTransparency40()
{
    // TODO: 在此添加命令处理程序代码
    theApp.m_cfg_data.m_transparency = 40;
    SetTransparency();
    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnClose()
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    theApp.m_cannot_save_config_warning = true;
    theApp.m_cannot_save_global_config_warning = true;
    theApp.SaveConfig();    //退出前保存设置到ini文件
    theApp.SaveGlobalConfig();
    SaveHistoryTrafficFull();  // 退出时使用完整保存，确保所有数据都保存
    BackupHistoryTrafficFile();
    CNetAppTracker::Instance().Shutdown();     //stops the ETW session (bounded wait) and saves app_traffic.dat

    if (IsTaskbarWndValid())
        m_tBarDlg->OnCancel();

    //确保在退出前关闭所有窗口
    for (const auto& item : CBaseDialog::AllUniqueHandels())
    {
        ::SendMessage(item.second, WM_COMMAND, IDCANCEL, 0);
    }

    CDialog::OnClose();
}


BOOL CTrafficMonitorDlg::OnCommand(WPARAM wParam, LPARAM lParam)
{
    // TODO: 在此添加专用代码和/或调用基类
    UINT uMsg = LOWORD(wParam);
    //CheckIT's own menu commands (Details, Copy, Logging, Import)
    if (lParam == 0 && CCheckitMenu::OnCommand(uMsg, m_hWnd))
        return TRUE;
    //Logging > Logging settings...: the settings window, opened on the Logging page
    if (lParam == 0 && uMsg == ID_CM_LOG_SETTINGS)
    {
        _OnOptions(COptionsDlg::PAGE_LOGGING, (IsTaskbarWndValid() && !IsWindowVisible()) ? static_cast<CWnd*>(m_tBarDlg) : this);
        return TRUE;
    }
    if (lParam == 0 && uMsg == ID_OPEN_RINGS_SETTINGS)
    {
        _OnOptions(COptionsDlg::PAGE_RINGS, (IsTaskbarWndValid() && !IsWindowVisible()) ? static_cast<CWnd*>(m_tBarDlg) : this);
        return TRUE;
    }
    //The network details flyout's gear: the settings on the Network & usage page
    if (lParam == 0 && uMsg == ID_OPEN_NETWORK_SETTINGS)
    {
        _OnOptions(COptionsDlg::PAGE_NETWORK, (IsTaskbarWndValid() && !IsWindowVisible()) ? static_cast<CWnd*>(m_tBarDlg) : this);
        return TRUE;
    }
    if (uMsg == ID_SELECT_ALL_CONNECTION)
    {
        theApp.m_cfg_data.m_select_all = true;
        theApp.m_cfg_data.m_auto_select = false;
        m_connection_change_flag = true;
    }
    //选择了“选择网络连接”子菜单中项目时的处理
    if (uMsg == ID_SELETE_CONNECTION)   //选择了“自动选择”菜单项
    {
        AutoSelect();
        theApp.m_cfg_data.m_auto_select = true;
        theApp.m_cfg_data.m_select_all = false;
        theApp.SaveConfig();
        m_connection_change_flag = true;
    }
    if (uMsg > ID_SELECT_ALL_CONNECTION && uMsg <= ID_SELECT_ALL_CONNECTION + m_connections.size()) //选择了一个网络连接
    {
        {
            CSingleLock sync(&m_net_lock, TRUE);    //not held across SaveConfig, which can show a message box
            m_connection_selected = uMsg - ID_SELECT_ALL_CONNECTION - 1;
        }
        theApp.m_cfg_data.m_connection_name = GetConnection(m_connection_selected).description_2;
        m_connection_name_preferd = theApp.m_cfg_data.m_connection_name;
        theApp.m_cfg_data.m_auto_select = false;
        theApp.m_cfg_data.m_select_all = false;
        theApp.SaveConfig();
        m_connection_change_flag = true;
    }
#ifdef DEBUG
    if (uMsg == ID_CMD_TEST)
    {
        CTest::TestCommand();
        //ShowNotifyTip(CCommon::LoadText(_T("CheckIT "), IDS_NOTIFY, _T("")), _T("测试通知"));

    }
#endif // DEBUG
    //选择了插件命令
    if (uMsg >= ID_PLUGIN_COMMAND_START && uMsg <= ID_PLUGIN_COMMAND_MAX)
    {
        int index = uMsg - ID_PLUGIN_COMMAND_START;
        if (m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr)
        {
            ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
            if (plugin != nullptr && plugin->GetAPIVersion() >= 5)
            {
                plugin->OnPluginCommand(index, (void*)GetSafeHwnd(), nullptr);
            }
        }
    }


    return CDialog::OnCommand(wParam, lParam);
    }


void CTrafficMonitorDlg::OnInitMenu(CMenu* pMenu)
{
    CDialog::OnInitMenu(pMenu);

    // TODO: 在此处添加消息处理程序代码
    m_menu_popuped = true;

    CCheckitMenu::UpdateStates(pMenu);
    pMenu->CheckMenuItem(ID_ALWAYS_ON_TOP, MF_BYCOMMAND | (theApp.m_main_wnd_data.m_always_on_top ? MF_CHECKED : MF_UNCHECKED));
    pMenu->CheckMenuItem(ID_LOCK_WINDOW_POS, MF_BYCOMMAND | (theApp.m_main_wnd_data.m_lock_window_pos ? MF_CHECKED : MF_UNCHECKED));
    pMenu->CheckMenuItem(ID_SHOW_CPU_MEMORY, MF_BYCOMMAND | (theApp.m_cfg_data.m_show_more_info ? MF_CHECKED : MF_UNCHECKED));
    pMenu->CheckMenuItem(ID_MOUSE_PENETRATE, MF_BYCOMMAND | (theApp.m_main_wnd_data.m_mouse_penetrate ? MF_CHECKED : MF_UNCHECKED));
    pMenu->CheckMenuItem(ID_SHOW_TASK_BAR_WND, MF_BYCOMMAND | (theApp.m_cfg_data.m_show_task_bar_wnd ? MF_CHECKED : MF_UNCHECKED));
    pMenu->CheckMenuItem(ID_SHOW_MAIN_WND, MF_BYCOMMAND | (!theApp.m_cfg_data.m_hide_main_window ? MF_CHECKED : MF_UNCHECKED));
    pMenu->CheckMenuItem(ID_ALOW_OUT_OF_BORDER, MF_BYCOMMAND | (theApp.m_main_wnd_data.m_alow_out_of_border ? MF_CHECKED : MF_UNCHECKED));

    //设置“选择连接”子菜单项中各单选项的选择状态
    SetConnectionMenuState(CCheckitMenu::GetConnectionMenu(theApp.m_main_menu));
    SetConnectionMenuState(CCheckitMenu::GetConnectionMenu(theApp.m_main_menu_plugin));

    //设置“窗口不透明度”子菜单下各单选项的选择状态
    switch (theApp.m_cfg_data.m_transparency)
    {
    case 100: pMenu->CheckMenuRadioItem(ID_TRANSPARENCY_100, ID_TRANSPARENCY_40, ID_TRANSPARENCY_100, MF_BYCOMMAND | MF_CHECKED); break;
    case 80: pMenu->CheckMenuRadioItem(ID_TRANSPARENCY_100, ID_TRANSPARENCY_40, ID_TRANSPARENCY_80, MF_BYCOMMAND | MF_CHECKED); break;
    case 60: pMenu->CheckMenuRadioItem(ID_TRANSPARENCY_100, ID_TRANSPARENCY_40, ID_TRANSPARENCY_60, MF_BYCOMMAND | MF_CHECKED); break;
    case 40: pMenu->CheckMenuRadioItem(ID_TRANSPARENCY_100, ID_TRANSPARENCY_40, ID_TRANSPARENCY_40, MF_BYCOMMAND | MF_CHECKED); break;
    default: break;
    }

    if (theApp.IsForceShowNotifyIcon())    //如果没有显示任务栏窗口，且隐藏了主窗口或设置了鼠标穿透，则禁用“显示通知区图标”菜单项
        pMenu->EnableMenuItem(ID_SHOW_NOTIFY_ICON, MF_BYCOMMAND | MF_GRAYED);
    else
        pMenu->EnableMenuItem(ID_SHOW_NOTIFY_ICON, MF_BYCOMMAND | MF_ENABLED);

    pMenu->EnableMenuItem(ID_SELECT_ALL_CONNECTION, MF_BYCOMMAND | (theApp.m_general_data.show_all_interface ? MF_GRAYED : MF_ENABLED));

    pMenu->EnableMenuItem(ID_CHECK_UPDATE, MF_BYCOMMAND | (theApp.IsCheckingForUpdate() ? MF_GRAYED : MF_ENABLED));

    //设置插件命令的勾选状态
    ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
    if (plugin != nullptr && plugin->GetAPIVersion() >= 5)
    {
        for (int i = ID_PLUGIN_COMMAND_START; i <= ID_PLUGIN_COMMAND_MAX; i++)
        {
            bool checked = (plugin->IsCommandChecked(i) != 0);
            pMenu->CheckMenuItem(i, MF_BYCOMMAND | (checked ? MF_CHECKED : MF_UNCHECKED));
        }
    }

    //pMenu->SetDefaultItem(ID_NETWORK_INFO);
}


BOOL CTrafficMonitorDlg::PreTranslateMessage(MSG* pMsg)
{
    // TODO: 在此添加专用代码和/或调用基类
    //屏蔽按回车键和ESC键退出
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_ESCAPE) return TRUE;
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN) return TRUE;

    if (theApp.m_main_wnd_data.show_tool_tip && m_tool_tips.GetSafeHwnd())
    {
        m_tool_tips.RelayEvent(pMsg);
    }

    if (pMsg->message == WM_KEYDOWN)
    {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x80);
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000);
        bool alt = (GetKeyState(VK_MENU) & 0x8000);
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
        if (plugin != nullptr && plugin->GetAPIVersion() >= 4)
        {
            if (m_clicked_item.PluginItem()->OnKeboardEvent(pMsg->wParam, ctrl, shift, alt, (void*)GetSafeHwnd(), 0) != 0)    // main window: KF_TASKBAR_WND not set
                return TRUE;
        }
    }

    return CDialog::PreTranslateMessage(pMsg);
}


void CTrafficMonitorDlg::OnLockWindowPos()
{
    // TODO: 在此添加命令处理程序代码
    theApp.m_main_wnd_data.m_lock_window_pos = !theApp.m_main_wnd_data.m_lock_window_pos;
    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnMove(int x, int y)
{
    CDialog::OnMove(x, y);

    // TODO: 在此处添加消息处理程序代码

    if (!m_first_start)
    {
        theApp.m_cfg_data.m_position_x = x;
        theApp.m_cfg_data.m_position_y = y;
    }

    ////确保窗口不会超出屏幕范围
    //CheckWindowPos();
}



afx_msg LRESULT CTrafficMonitorDlg::OnNotifyIcon(WPARAM wParam, LPARAM lParam)
{
    // With NOTIFYICON_VERSION_4 the event is in LOWORD(lParam) and the anchor point of the icon is in wParam.
    // Keyboard users (Win+B, arrows) get NIN_KEYSELECT for Enter/Space and WM_CONTEXTMENU for Shift+F10/Menu key.
    const UINT notify_event = LOWORD(lParam);
    // Hover: CheckIT's card instead of the plain tooltip
    if (notify_event == NIN_POPUPOPEN)
    {
        if (!m_menu_popuped)
        {
            //Centred on the icon: its rectangle from the shell (the wParam anchor is not reliable on Windows 11)
            NOTIFYICONIDENTIFIER nii{ sizeof(nii) };
            nii.hWnd = m_ntIcon.hWnd;
            nii.uID = m_ntIcon.uID;
            RECT icon{};
            CRect anchor;
            if (SUCCEEDED(::Shell_NotifyIconGetRect(&nii, &icon)) && icon.right > icon.left)
                anchor = icon;
            else
            {
                POINT cursor{};
                ::GetCursorPos(&cursor);
                anchor = CRect(cursor.x - 12, cursor.y - 12, cursor.x + 12, cursor.y + 12);
            }
            CheckitHoverCard::Show(m_hWnd, CheckitHoverCard::Kind::Summary, DetailDevice::CPU, -1, anchor, false);
        }
        return 0;
    }
    if (notify_event == NIN_POPUPCLOSE)
    {
        CheckitHoverCard::Hide();
        return 0;
    }
    if (notify_event == WM_LBUTTONDOWN || notify_event == WM_RBUTTONDOWN || notify_event == WM_CONTEXTMENU)
        CheckitHoverCard::Hide();
    const bool is_select = (notify_event == WM_LBUTTONDOWN);
    const bool is_context_menu = m_notify_icon_v4 ? (notify_event == WM_CONTEXTMENU) : (notify_event == WM_RBUTTONUP);
    // Enter/Space on the icon acts like a double click, so a hidden main window can be shown from the keyboard
    // (the single-click action does nothing while the main window is hidden). It is idempotent, which matters
    // because the shell may send NIN_KEYSELECT twice for one key press.
    const bool is_activate = (notify_event == WM_LBUTTONDBLCLK || notify_event == NIN_KEYSELECT);
    bool dialog_exist{ false };
    HWND handle{};
    if (is_select || is_context_menu || is_activate)
    {
        for (const auto& item : CBaseDialog::AllUniqueHandels())
        {
            if (IsWindow(item.second))
            {
                dialog_exist = true;
                handle = item.second;
                break;
            }
        }
    }

    if (is_select)
    {
        if (!theApp.m_cfg_data.m_hide_main_window)
        {
            if (dialog_exist)       //有打开的对话框时，点击通知区图标后将焦点设置到对话框
            {
                ::SetForegroundWindow(handle);
            }
            else        //没有打开的对话框时，则显示主窗口
            {
                ShowWindow(SW_RESTORE);
                theApp.m_cfg_data.m_hide_main_window = false;
                SetForegroundWindow();
                SetAlwaysOnTop();
                CheckWindowPos();
                theApp.SaveConfig();
            }
        }
    }
    if (is_context_menu)
    {
        if (dialog_exist)       //有打开的对话框时，点击通知区图标后将焦点设置到对话框
        {
            ::SetForegroundWindow(handle);
        }
        else
        {
            //在通知区点击右键弹出右键菜单
            if (IsTaskbarWndValid())        //如果显示了任务栏窗口，则在右击了通知区图标后将焦点设置到任务栏窗口
                m_tBarDlg->SetForegroundWindow();
            else                //否则将焦点设置到主窗口
                SetForegroundWindow();
            CPoint point1;  //定义一个用于确定光标位置的位置
            if (m_notify_icon_v4)
                point1.SetPoint(static_cast<short>(LOWORD(wParam)), static_cast<short>(HIWORD(wParam)));   // anchor of the icon, also valid for keyboard activation
            else
                GetCursorPos(&point1);  //获取当前光标的位置，以便使得菜单可以跟随光标
            ShowNotifyIconMenu(point1);

            CheckWindowPos();
        }
    }
    if (is_activate)
    {
        if (dialog_exist)       //有打开的对话框时，点击通知区图标后将焦点设置到对话框
        {
            ::SetForegroundWindow(handle);
        }
        else        //没有打开的对话框时，则显示主窗口
        {
            ShowWindow(SW_RESTORE);
            theApp.m_cfg_data.m_hide_main_window = false;
            SetForegroundWindow();
            SetAlwaysOnTop();
            CheckWindowPos();
            theApp.SaveConfig();
        }
    }
    return 0;
}


void CTrafficMonitorDlg::OnShowNotifyIcon()
{
    // TODO: 在此添加命令处理程序代码
    if (theApp.m_general_data.show_notify_icon)
    {
        DeleteNotifyIcon();
        theApp.m_general_data.show_notify_icon = false;
    }
    else
    {
        AddNotifyIcon();
        theApp.m_general_data.show_notify_icon = true;
    }
    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnDestroy()
{
    CDeviceBattery::Instance().Stop();
    Bt::CBluetooth::Instance().Stop();
    Wifi::CWifi::Instance().Stop();
    Lan::CLanDevices::Instance().Stop();
    if (m_font_warmup.joinable())
        m_font_warmup.join();       //before GdiplusShutdown (ExitInstance)
    if (m_uia_root != nullptr)
    {
        m_uia_root->Disconnect();
        m_uia_root->Release();
        m_uia_root = nullptr;
    }

    CDialog::OnDestroy();

    //程序退出时删除通知栏图标
    ::Shell_NotifyIcon(NIM_DELETE, &m_ntIcon);

    // 停止监控线程
    ExitMonitorThread();
}


void CTrafficMonitorDlg::OnShowCpuMemory()
{
    // TODO: 在此添加命令处理程序代码
    CRect rect;
    GetWindowRect(rect);
    theApp.m_cfg_data.m_show_more_info = !theApp.m_cfg_data.m_show_more_info;
    if (theApp.m_cfg_data.m_show_more_info)
    {
        rect.right = rect.left + m_skin.GetLayoutInfo().layout_l.width;
        rect.bottom = rect.top + m_skin.GetLayoutInfo().layout_l.width;
        MoveWindow(rect);
        CheckWindowPos();
    }
    else
    {
        rect.right = rect.left + m_skin.GetLayoutInfo().layout_s.width;
        rect.bottom = rect.top + m_skin.GetLayoutInfo().layout_s.height;
        MoveWindow(rect);
        CheckWindowPos();
    }
    LoadBackGroundImage();
    SetItemPosition();
    Invalidate(FALSE);
    theApp.SaveConfig();
}


//任务栏窗口切换显示CPU和内存利用率时的处理
void CTrafficMonitorDlg::OnShowCpuMemory2()
{
    // TODO: 在此添加命令处理程序代码
    if (IsTaskbarWndValid())
    {
        bool show_cpu_memory = (theApp.m_taskbar_data.display_item.Contains(TDI_CPU) || theApp.m_taskbar_data.display_item.Contains(TDI_MEMORY));
        if (show_cpu_memory)
        {
            theApp.m_taskbar_data.display_item.Remove(TDI_CPU);
            theApp.m_taskbar_data.display_item.Remove(TDI_MEMORY);
        }
        else
        {
            theApp.m_taskbar_data.display_item.Add(TDI_CPU);
            theApp.m_taskbar_data.display_item.Add(TDI_MEMORY);
        }
        //theApp.m_cfg_data.m_tbar_show_cpu_memory = !theApp.m_cfg_data.m_tbar_show_cpu_memory;
        //切换显示CPU和内存利用率时，删除任务栏窗口，再重新显示
        //CloseTaskBarWnd();
        //OpenTaskBarWnd();
        m_tBarDlg->WidthChanged();
    }
}


void CTrafficMonitorDlg::OnMousePenetrate()
{
    // TODO: 在此添加命令处理程序代码
    theApp.m_main_wnd_data.m_mouse_penetrate = !theApp.m_main_wnd_data.m_mouse_penetrate;
    SetMousePenetrate();
    if (!theApp.m_general_data.show_notify_icon && theApp.IsForceShowNotifyIcon())   //鼠标穿透时，如果通知图标没有显示，则将它显示出来，否则无法呼出右键菜单
    {
        //添加通知栏图标
        AddNotifyIcon();
        theApp.m_general_data.show_notify_icon = true;
    }

    //设置鼠标穿透后，弹出消息提示用户如何关闭鼠标穿透
    if (theApp.m_main_wnd_data.m_mouse_penetrate && theApp.m_show_mouse_panetrate_tip)
    {
        if (CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_MOUSE_PENETRATE_TIP_INFO), MB_ICONINFORMATION | MB_OKCANCEL) == IDCANCEL)        //点击“取消”后不再提示
        {
            theApp.m_show_mouse_panetrate_tip = false;
        }
    }

    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnShowTaskBarWnd()
{
    // TODO: 在此添加命令处理程序代码
    if (m_tBarDlg != nullptr)
    {
        CloseTaskBarWnd();
    }
    if (!theApp.m_cfg_data.m_show_task_bar_wnd)
    {
        theApp.m_cfg_data.m_show_task_bar_wnd = true;
        OpenTaskBarWnd();
    }
    else
    {
        theApp.m_cfg_data.m_show_task_bar_wnd = false;
        //关闭任务栏窗口后，如果没有显示通知区图标，且没有显示主窗口或设置了鼠标穿透，则将通知区图标显示出来
        if (!theApp.m_general_data.show_notify_icon && theApp.IsForceShowNotifyIcon())
        {
            AddNotifyIcon();
            theApp.m_general_data.show_notify_icon = true;
        }
    }
    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnAppAbout()
{
    // TODO: 在此添加命令处理程序代码
    //弹出“关于”对话框
    _OnOptions(COptionsDlg::PAGE_ABOUT, this);
}


//当资源管理器重启时会触发此消息
LRESULT CTrafficMonitorDlg::OnTaskBarCreated(WPARAM wParam, LPARAM lParam)
{
    if (m_tBarDlg != nullptr)
    {
        CloseTaskBarWnd();
        if (theApp.m_general_data.show_notify_icon)
        {
            //重新添加通知栏图标
            AddNotifyIconToShell();
        }
        OpenTaskBarWnd();
    }
    else
    {
        if (theApp.m_general_data.show_notify_icon)
            AddNotifyIconToShell();
    }
    return LRESULT();
}


void CTrafficMonitorDlg::OnShowMainWnd()
{
    // TODO: 在此添加命令处理程序代码
    if (!theApp.m_cfg_data.m_hide_main_window)
    {
        ShowWindow(SW_HIDE);
        theApp.m_cfg_data.m_hide_main_window = true;
        //隐藏主窗口后，如果没有显示通知栏图标，则将其显示出来
        if (!theApp.m_general_data.show_notify_icon && theApp.IsForceShowNotifyIcon())
        {
            AddNotifyIcon();
            theApp.m_general_data.show_notify_icon = true;
        }
    }
    else
    {
        ShowWindow(SW_RESTORE);
        theApp.m_cfg_data.m_hide_main_window = false;
    }
    theApp.SaveConfig();
}


void CTrafficMonitorDlg::OnChangeSkin()
{
    //Settings > Floating window, scrolled to the skin gallery; the classic dialog only without the settings app
    if (OpenSettingsPage(L"floating", L"skin"))
        return;
    CSkinDlg skinDlg;
    //初始化CSkinDlg对象的数据
    skinDlg.m_skin_selected = m_skin_selected;
    if (skinDlg.DoModal() == IDOK)
    {
        ApplySkin(skinDlg.m_skin_selected);
    }
}



void CTrafficMonitorDlg::OnTrafficHistory()
{
    // TODO: 在此添加命令处理程序代码
    CHistoryTrafficDlg historyDlg(m_history_traffic.GetTraffics());
    historyDlg.DoModal();
}


void CTrafficMonitorDlg::OnMouseMove(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值

    CDialog::OnMouseMove(nFlags, point);
}


void CTrafficMonitorDlg::OnLButtonDblClk(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    CheckClickedItem(point);
    if (m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr)
    {
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
        if (plugin != nullptr && plugin->GetAPIVersion() >= 3)
        {
            if (m_clicked_item.PluginItem()->OnMouseEvent(IPluginItem::MT_DBCLICKED, point.x, point.y, (void*)GetSafeHwnd(), 0) != 0)
                return;
        }
    }

    switch (theApp.m_main_wnd_data.double_click_action)
    {
    case DoubleClickAction::CONNECTION_INFO:
        OnNetworkInfo();            //双击后弹出“连接详情”对话框
        break;
    case DoubleClickAction::HISTORY_TRAFFIC:
        OnTrafficHistory();         //双击后弹出“历史流量统计”对话框
        break;
    case DoubleClickAction::SHOW_MORE_INFO:
        OnShowCpuMemory();          //切换显示CPU和内存利用率
        break;
    case DoubleClickAction::OPTIONS:
        OnOptions();                //双击后弹出“选项设置”对话框
        break;
    case DoubleClickAction::TASK_MANAGER:
        ShellExecuteW(NULL, _T("open"), (theApp.m_system_dir + L"\\Taskmgr.exe").c_str(), NULL, NULL, SW_NORMAL);       //打开任务管理器
        break;
    case DoubleClickAction::SEPCIFIC_APP:
        ShellExecuteW(NULL, _T("open"), (theApp.m_main_wnd_data.double_click_exe).c_str(), NULL, NULL, SW_NORMAL);  //打开指定程序，默认任务管理器
        break;
    case DoubleClickAction::CHANGE_SKIN:
        OnChangeSkin();             //双击后弹出“更换皮肤”对话框
        break;
    default:
        break;
    }
    CDialog::OnLButtonDblClk(nFlags, point);
}


void CTrafficMonitorDlg::OnOptions()
{
    _OnOptions(0, this);
}


//通过任务栏窗口的右键菜单打开“选项”对话框
void CTrafficMonitorDlg::OnOptions2()
{
    CWnd* pParent = this;
    if (IsTaskbarWndValid())
        pParent = m_tBarDlg;
    _OnOptions(1, pParent);
}


afx_msg LRESULT CTrafficMonitorDlg::OnExitmenuloop(WPARAM wParam, LPARAM lParam)
{
    m_menu_popuped = false;
    return 0;
}


void CTrafficMonitorDlg::OnChangeNotifyIcon()
{
    //Settings > General, scrolled to the notification area icon picker; the classic dialog only without the settings app
    if (OpenSettingsPage(L"general", L"notifyicon"))
        return;
    CIconSelectDlg dlg(theApp.m_cfg_data.m_notify_icon_selected);
    dlg.SetAutoAdaptNotifyIcon(theApp.m_cfg_data.m_notify_icon_auto_adapt);
    if (dlg.DoModal() == IDOK)
    {
        theApp.m_cfg_data.m_notify_icon_selected = dlg.GetIconSelected();
        theApp.m_cfg_data.m_notify_icon_auto_adapt = dlg.AutoAdaptNotifyIcon();
        m_ntIcon.hIcon = theApp.m_notify_icons[theApp.m_cfg_data.m_notify_icon_selected];
        if (theApp.m_cfg_data.m_notify_icon_auto_adapt)
            theApp.AutoSelectNotifyIcon();
        if (theApp.m_general_data.show_notify_icon)
        {
            DeleteNotifyIcon();
            AddNotifyIcon();
        }
        theApp.SaveConfig();
    }
}


void CTrafficMonitorDlg::OnAlowOutOfBorder()
{
    // TODO: 在此添加命令处理程序代码
    theApp.m_main_wnd_data.m_alow_out_of_border = !theApp.m_main_wnd_data.m_alow_out_of_border;
    CheckWindowPos();
}


void CTrafficMonitorDlg::OnCheckUpdate()
{
    // TODO: 在此添加命令处理程序代码
    theApp.CheckUpdateInThread(true);
}


afx_msg LRESULT CTrafficMonitorDlg::OnTaskbarMenuPopedUp(WPARAM wParam, LPARAM lParam)
{
    //设置“选择连接”子菜单项中各单选项的选择状态
    SetConnectionMenuState(CCheckitMenu::GetConnectionMenu(theApp.m_taskbar_menu));
    SetConnectionMenuState(CCheckitMenu::GetConnectionMenu(theApp.m_taskbar_menu_plugin));
    return 0;
}


//任务栏窗口切换显示网速时的处理
void CTrafficMonitorDlg::OnShowNetSpeed()
{
    // TODO: 在此添加命令处理程序代码
    if (IsTaskbarWndValid())
    {
        bool show_net_speed = (theApp.m_taskbar_data.display_item.Contains(TDI_UP) || theApp.m_taskbar_data.display_item.Contains(TDI_DOWN));
        if (show_net_speed)
        {
            theApp.m_taskbar_data.display_item.Remove(TDI_UP);
            theApp.m_taskbar_data.display_item.Remove(TDI_DOWN);
        }
        else
        {
            theApp.m_taskbar_data.display_item.Add(TDI_UP);
            theApp.m_taskbar_data.display_item.Add(TDI_DOWN);
        }
        //CloseTaskBarWnd();
        //OpenTaskBarWnd();
        m_tBarDlg->WidthChanged();
    }
}


BOOL CTrafficMonitorDlg::OnQueryEndSession()
{
    if (!CDialog::OnQueryEndSession())
        return FALSE;

    // TODO:  在此添加专用的查询结束会话代码
    theApp.SaveConfig();
    theApp.SaveGlobalConfig();
    SaveHistoryTrafficFull();  // 系统关机时使用完整保存，确保所有数据都保存
    BackupHistoryTrafficFile();

    if (theApp.m_debug_log)
    {
        CCommon::WriteLog(_T("CheckIT进程已被终止，设置已保存。"), (theApp.m_config_dir + L".\\debug.log").c_str());
    }

    return TRUE;
}


void CTrafficMonitorDlg::OnPaint()
{
    CPaintDC dc(this); // device context for painting
                       // TODO: 在此处添加消息处理程序代码
                       // 不为绘图消息调用 CDialog::OnPaint()
    m_skin.DrawInfo(&dc, theApp.m_cfg_data.m_show_more_info);
}


afx_msg LRESULT CTrafficMonitorDlg::OnDpichanged(WPARAM wParam, LPARAM lParam)
{
    static int dpi;
    static CTrafficMonitorDlg* pThis;
    dpi = LOWORD(wParam);
    pThis = this;

    //Apply the rectangle suggested by Windows right away, so the window stays under the mouse while it is dragged
    //across monitors (per-monitor DPI awareness); the size is recalculated from the skin layout below
    const RECT* prc = reinterpret_cast<const RECT*>(lParam);
    if (prc != nullptr)
        SetWindowPos(nullptr, prc->left, prc->top, prc->right - prc->left, prc->bottom - prc->top, SWP_NOZORDER | SWP_NOACTIVATE);

    //由于当悬浮拖动到不同DPI的显示器上时，会短时间内触发多次DPI更改消息，因此这里在收到消息后延迟一段时间后再处理
    KillTimer(DPI_CHANGE_TIMER);
    SetTimer(DPI_CHANGE_TIMER, 500, [](HWND, UINT, UINT_PTR, DWORD) {
        //根据主窗口的位置获取DPI
        CRect rect;
        pThis->GetWindowRect(rect);
        UINT dpi_x, dpi_y;
        if (theApp.DPIFromRect(rect, &dpi_x, &dpi_y))   //获取成功，则使用根据主窗口位置得到的dpi
            dpi = dpi_x;
        TRACE("Dpi changed: %d\n", dpi);

        theApp.SetDPI(dpi);
        //当系统版本小于Windows 8.1时使用原来的行为
        if (pThis->IsTaskbarWndValid() && !theApp.m_win_version.IsWindows8Point1OrLater())
        {
            //为任务栏窗口重新指定DPI
            pThis->m_tBarDlg->SetDPI(dpi);
            //根据新的DPI重新设置任务栏窗口字体
            pThis->m_tBarDlg->SetTextFont();
        }

        pThis->m_tool_tips.SetMaxTipWidth(theApp.DPI(600));
        pThis->LoadSkinLayout();   //根据当前选择的皮肤获取布局数据
        pThis->SetItemPosition();  //初始化窗口位置
        pThis->LoadBackGroundImage();
        pThis->SetTextFont();      //重新加载字体
        pThis->Invalidate(FALSE);  //重绘界面

        pThis->KillTimer(DPI_CHANGE_TIMER);
    });

    return 0;
}


afx_msg LRESULT CTrafficMonitorDlg::OnTaskbarWndClosed(WPARAM wParam, LPARAM lParam)
{
    theApp.m_cfg_data.m_show_task_bar_wnd = false;
    //关闭任务栏窗口后，如果没有显示通知区图标，且没有显示主窗口或设置了鼠标穿透，则将通知区图标显示出来
    if (!theApp.m_general_data.show_notify_icon && theApp.IsForceShowNotifyIcon())
    {
        AddNotifyIcon();
        theApp.m_general_data.show_notify_icon = true;
    }
    return 0;
}



afx_msg LRESULT CTrafficMonitorDlg::OnMonitorInfoUpdated(WPARAM wParam, LPARAM lParam)
{
    //刷新窗口信息. Not before the first show: the main window is still on screen then (only made transparent), and its
    //first paint would hold up the taskbar window even when the main window is set to hidden. DoFirstStart draws it.
    if (!m_first_start)
        Invalidate(FALSE);

    //更新鼠标提示
    if (theApp.m_main_wnd_data.show_tool_tip && m_tool_tips.GetSafeHwnd() != NULL)
    {
        CString tip_info;
        tip_info = GetMouseTipsInfo();
        m_tool_tips.UpdateTipText(tip_info, this);
    }
    //更新任务栏窗口鼠标提示
    if (IsTaskbarWndValid())
    {
        m_tBarDlg->UpdateToolTips();
        m_tBarDlg->Invalidate(FALSE);       //draw the new values now (not on the next taskbar timer)
    }

    // Refresh the UI Automation snapshots (no-op until a UIA client has connected)
    UpdateUiaSnapshot();
    if (IsTaskbarWndValid())
        m_tBarDlg->UpdateUiaSnapshot();

    // Live update of an open details flyout (the data of this tick is complete: CDetailData ran before this message)
    CDetailFlyout::OnMonitorTick();

    //The first sample is in: show the windows now (from a timer: this handler runs inside the monitor thread's SendMessage)
    if (m_first_start)
        SetTimer(FIRST_SHOW_TIMER, 1, NULL);
    return 0;
}


LRESULT CTrafficMonitorDlg::OnDisplaychange(WPARAM wParam, LPARAM lParam)
{
    GetScreenSize();
    CheckWindowPos(true);
    return 0;
}


void CTrafficMonitorDlg::OnExitSizeMove()
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    CheckWindowPos();

    CDialog::OnExitSizeMove();
}


void CTrafficMonitorDlg::OnPluginManage()
{
    //Settings > Plug-ins; the classic manager without the settings app, or when the settings app asked for it
    if (m_classic_plugin_manager_requested)
    {
        m_classic_plugin_manager_requested = false;
        ShowPluginManagerDialog();
        return;
    }
    if (OpenSettingsPage(L"plugins"))
        return;
    ShowPluginManagerDialog();
}

void CTrafficMonitorDlg::ShowPluginManagerDialog()
{
    CPluginManagerDlg dlg;
    dlg.DoModal();
}

void CTrafficMonitorDlg::OpenPluginDetail(ITMPlugin* plugin)
{
    if (plugin == nullptr)
        return;
    const int index = theApp.m_plugins.GetPluginIndex(plugin);
    //Settings > Plug-ins with that plug-in's details open (by its file name)
    const auto& plugins = theApp.m_plugins.GetPlugins();
    if (index >= 0 && index < static_cast<int>(plugins.size()))
    {
        const std::wstring& path = plugins[static_cast<size_t>(index)].file_path;
        const std::wstring file = path.substr(path.find_last_of(L"\\/") + 1);
        if (OpenSettingsPage(L"plugins", L"plugin:" + file))
            return;
    }
    CPluginInfoDlg dlg(index);
    dlg.DoModal();
}

LRESULT CTrafficMonitorDlg::OnReopenTaksbarWnd(WPARAM wParam, LPARAM lParam)
{
    CloseTaskBarWnd();
    OpenTaskBarWnd();
    return 0;
}


void CTrafficMonitorDlg::OnOpenTaskManager()
{
    ShellExecuteW(NULL, _T("open"), (theApp.m_system_dir + L"\\Taskmgr.exe").c_str(), NULL, NULL, SW_NORMAL);       //打开任务管理器
}


afx_msg LRESULT CTrafficMonitorDlg::OnSettingsApplied(WPARAM wParam, LPARAM lParam)
{
    COptionsDlg* pOptionsDlg = (COptionsDlg*)wParam;
    if (pOptionsDlg != nullptr)
    {
        ApplySettings(*pOptionsDlg);
    }
    return 0;
}


//Taskbar window context menu: "Taskbar style" > Classic / Tiles / Rings / Capsule / Bars / Sparkline / Minimal / Gauge / Meter / Columns
void CTrafficMonitorDlg::OnTaskbarStyle(UINT id)
{
    const int style = static_cast<int>(id) - ID_TASKBAR_STYLE_CLASSIC;
    if (style < TASKBAR_STYLE_CLASSIC || style >= TASKBAR_STYLE_COUNT || style == theApp.m_taskbar_data.taskbar_style)
        return;
    theApp.m_taskbar_data.taskbar_style = style;
    //GDI / opaque background / "match the taskbar colour" (often carried over from TrafficMonitor) would keep showing
    //Classic: switch them off, which needs a new taskbar window
    const bool renderer_changed = theApp.m_taskbar_data.UnblockModernStyle(CTaskBarDlgDrawCommonSupport::CheckSupport());
    theApp.SaveConfig();
    if (renderer_changed && IsTaskbarWndValid())
    {
        CloseTaskBarWnd();
        OpenTaskBarWnd();
    }
    else if (IsTaskbarWndValid())
    {
        m_tBarDlg->ApplySettings();
        m_tBarDlg->WidthChanged();
        m_tBarDlg->AdjustWindowPos();
        m_tBarDlg->Invalidate(FALSE);
    }
}

void CTrafficMonitorDlg::OnDisplaySettings()
{
    //"Displayed items": the modern styles are set up on Settings > Readings, Classic on Settings > Taskbar > Items
    const bool modern_style = theApp.m_taskbar_data.taskbar_style != TASKBAR_STYLE_CLASSIC;
    if (modern_style ? OpenSettingsPage(L"rings") : OpenSettingsPage(L"taskbar", L"items"))
        return;
    CSetItemOrderDlg dlg;
    dlg.SetItemOrder(theApp.m_taskbar_data.item_order.GetItemOrderConst());
    dlg.SetDisplayItem(theApp.m_taskbar_data.display_item);
    dlg.SetPluginDisplayItem(theApp.m_taskbar_data.plugin_display_item);
    if (dlg.DoModal() == IDOK)
    {
        theApp.m_taskbar_data.item_order.SetOrder(dlg.GetItemOrder());
        theApp.m_taskbar_data.display_item = dlg.GetDisplayItem();
        theApp.m_taskbar_data.plugin_display_item = dlg.GetPluginDisplayItem();
        //CloseTaskBarWnd();
        //OpenTaskBarWnd();
        if (IsTaskbarWndValid())
            m_tBarDlg->WidthChanged();
    }
}


void CTrafficMonitorDlg::OnLButtonUp(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    //CheckClickedItem(point);
    //if (m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr)
    //{
    //    ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
    //    if (plugin != nullptr && plugin->GetAPIVersion() >= 3)
    //    {
    //        if (m_clicked_item.PluginItem()->OnMouseEvent(IPluginItem::MT_LCLICKED, point.x, point.y, (void*)GetSafeHwnd(), 0) != 0)
    //            return;
    //    }
    //}

    CDialog::OnLButtonUp(nFlags, point);
}


void CTrafficMonitorDlg::OnRefreshConnectionList()
{
    IniConnection();

}


afx_msg LRESULT CTrafficMonitorDlg::OnTabletQuerysystemgesturestatus(WPARAM wParam, LPARAM lParam)
{
    return 0;
}


void CTrafficMonitorDlg::OnCheckitPluginOptions()
{
    ITMPlugin* plugin = m_pending_plugin_options;
    m_pending_plugin_options = nullptr;
    if (plugin == nullptr)
        return;
    ::SetForegroundWindow(GetSafeHwnd());
    if (plugin->ShowOptionsDialog(GetSafeHwnd()) == ITMPlugin::OR_OPTION_NOT_PROVIDED)
        CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_PLUGIN_NO_OPTIONS_INFO), MB_ICONINFORMATION | MB_OK);
}

void CTrafficMonitorDlg::OnPluginOptions()
{
    if (m_clicked_item.IsPlugin())
    {
        //找到对应的插件
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
        if (plugin != nullptr)
        {
            //显示插件的选项设置
            auto rtn = plugin->ShowOptionsDialog(GetSafeHwnd());
            if (rtn == ITMPlugin::OR_OPTION_NOT_PROVIDED)
                CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_PLUGIN_NO_OPTIONS_INFO), MB_ICONINFORMATION | MB_OK);
        }
    }
}


void CTrafficMonitorDlg::OnPluginDetail()
{
    if (m_clicked_item.IsPlugin())
    {
        //找到对应的插件
        OpenPluginDetail(theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem()));
    }
}


void CTrafficMonitorDlg::OnPluginOptionsTaksbar()
{
    //判断任务栏窗口中点击的项目是否是插件项目
    if (IsTaskbarWndValid() && m_tBarDlg->GetClickedItem().IsPlugin())
    {
        //找到对应的插件
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_tBarDlg->GetClickedItem().PluginItem());
        if (plugin != nullptr)
        {
            //显示插件的选项设置
            auto rtn = plugin->ShowOptionsDialog(m_tBarDlg->GetSafeHwnd());
            if (rtn == ITMPlugin::OR_OPTION_CHANGED)    //选项设置有更改，重新打开任务栏窗口
            {
                //CloseTaskBarWnd();
                //OpenTaskBarWnd();
                m_tBarDlg->WidthChanged();
            }
            if (rtn == ITMPlugin::OR_OPTION_NOT_PROVIDED)
                CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_PLUGIN_NO_OPTIONS_INFO), MB_ICONINFORMATION | MB_OK);
        }
    }
}


void CTrafficMonitorDlg::OnPluginDetailTaksbar()
{
    if (IsTaskbarWndValid() && m_tBarDlg->GetClickedItem().IsPlugin())
    {
        //找到对应的插件
        OpenPluginDetail(theApp.m_plugins.GetPluginByItem(m_tBarDlg->GetClickedItem().PluginItem()));
    }
}


UINT CTrafficMonitorDlg::OnPowerBroadcast(UINT nPowerEvent, LPARAM nEventData)
{
    // The system is about to sleep or hibernate: save the traffic history in case it never resumes (e.g. the battery runs out)
    if (nPowerEvent == PBT_APMSUSPEND)
        SaveHistoryTrafficFull();

    // 系统从休眠恢复
    if (nPowerEvent == PBT_APMRESUMESUSPEND)
    {
        //延迟一段时间后重新初始化网络连接
        KillTimer(INIT_CONNECT_TIMER);
        static CTrafficMonitorDlg* pThis = this;
        static int check_times = 0;
        SetTimer(INIT_CONNECT_TIMER, 10000, [](HWND, UINT, UINT_PTR, DWORD) {
            pThis->IniConnection();
            check_times++;

            //写入日志
            CString info = CCommon::LoadTextFormat(IDS_RESTORE_FROM_SLEEP_LOG, {pThis->m_restart_cnt });
            CCommon::WriteLog(info, theApp.m_log_path.c_str());

            //如果连接为空，定时器继续运行，每隔一段时间重新初始化连接
            if (pThis->m_connections.size() == 0)
            {
                //超过20次，结束定时器
                if (check_times >= 20)
                    pThis->KillTimer(INIT_CONNECT_TIMER);
            }
            //成功获取到连接，结束定时器
            else
            {
                pThis->KillTimer(INIT_CONNECT_TIMER);
                check_times = 0;
            }
        });
    }
    return CDialog::OnPowerBroadcast(nPowerEvent, nEventData);
}


void CTrafficMonitorDlg::OnColorizationColorChanged(DWORD dwColorizationColor, BOOL bOpacity)
{
    // 此功能要求 Windows Vista 或更高版本。
    // _WIN32_WINNT 符号必须 >= 0x0600。
    // TODO: 在此添加消息处理程序代码和/或调用默认值

    static DWORD last_color;
    if (last_color != dwColorizationColor)
    {
        last_color = dwColorizationColor;
        BYTE red = (dwColorizationColor >> 16) & 0xFF;
        BYTE green = (dwColorizationColor >> 8) & 0xFF;
        BYTE blue = dwColorizationColor & 0xFF;
        COLORREF theme_color = RGB(red, green, blue);
        theApp.SetThemeColor(theme_color);
    }
    //The accent colour (or the transparency of the taskbar colour) changed: refresh every surface
    ScheduleSystemThemeChange();
    CDialog::OnColorizationColorChanged(dwColorizationColor, bOpacity);
}


void CTrafficMonitorDlg::OnSettingChange(UINT uFlags, LPCTSTR lpszSection)
{
    CDialog::OnSettingChange(uFlags, lpszSection);

    //Light/dark mode or accent changed ("ImmersiveColorSet"), high contrast on/off, the visual style
    //("WindowsThemeElement"): refresh the cached theme now instead of polling the registry every second
    if (CWindowsSettingHelper::IsThemeChangeSetting(lpszSection))
        CWindowsSettingHelper::CheckWindows10LightTheme();
    //Dark/light context menus and the high contrast state
    CDarkModeHelper::OnSettingChange(uFlags, lpszSection);
    if (CWindowsSettingHelper::IsThemeChangeSetting(lpszSection) || uFlags == SPI_SETHIGHCONTRAST
        || (lpszSection != nullptr && _tcscmp(lpszSection, _T("WindowsThemeElement")) == 0))
        ScheduleSystemThemeChange();
}

LRESULT CTrafficMonitorDlg::OnThemeChanged(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    ScheduleSystemThemeChange();
    Default();
    return 0;
}

void CTrafficMonitorDlg::OnSysColorChange()
{
    CDialog::OnSysColorChange();
    ScheduleSystemThemeChange();        //a high contrast theme switch changes the system colours
}

void CTrafficMonitorDlg::ScheduleSystemThemeChange()
{
    //Windows sends these in bursts (several WM_SETTINGCHANGE, then WM_DWMCOLORIZATIONCOLORCHANGED, WM_THEMECHANGED,
    //WM_SYSCOLORCHANGE): one refresh shortly after the last of them
    if (m_hWnd != NULL)
        SetTimer(THEME_REFRESH_TIMER, THEME_REFRESH_DELAY_MS, NULL);
}

// The Windows appearance changed: refresh the cached state once, then tell every CheckIT window. The taskbar widget,
// the details flyout, the hover card and the settings dialogs are tool, layered or child windows that do not all
// receive WM_SETTINGCHANGE / WM_DWMCOLORIZATIONCOLORCHANGED / WM_THEMECHANGED / WM_SYSCOLORCHANGE themselves (and an
// elevated CheckIT only lets some of them through UIPI), so each gets Fluent::ThemeChangedMessage instead, after the
// caches are fresh, and re-reads its palette and repaints.
void CTrafficMonitorDlg::ApplySystemThemeChange()
{
    CWindowsSettingHelper::CheckWindows10LightTheme();     //SystemUsesLightTheme / AppsUseLightTheme
    Fluent::RefreshSystemColors();                         //the accent palette
    CDarkModeHelper::Update();                             //app dark mode, high contrast, the context menus' mode
    ApplyLightModeChange();                                //the taskbar default style, notification icon, skin

    const UINT message = Fluent::ThemeChangedMessage();
    //Every top-level window of the UI thread (flyout, hover card, settings and other dialogs, this one)
    ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND hWnd, LPARAM lParam) -> BOOL
    {
        ::PostMessage(hWnd, static_cast<UINT>(lParam), 0, 0);
        return TRUE;
    }, static_cast<LPARAM>(message));
    //The taskbar widget is a child of the taskbar (another process's window) on most systems: not enumerated above
    if (IsTaskbarWndValid() && (m_tBarDlg->GetStyle() & WS_CHILD) != 0)
        m_tBarDlg->PostMessage(message, 0, 0);
}

LRESULT CTrafficMonitorDlg::OnCheckitThemeChanged(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    //The floating window: its skin colours do not depend on the theme, but its frame and menus may
    Invalidate(FALSE);
    return 0;
}

// The light/dark mode of Windows changed (CWindowsSettingHelper's cached value differs from the last applied one):
// switch the taskbar default style, the notification area icon and the skin. Called on every MAIN_TIMER tick and
// right away by ApplySystemThemeChange.
void CTrafficMonitorDlg::ApplyLightModeChange()
{
    //根据当前Win10颜色模式自动切换任务栏颜色
    bool light_mode = CWindowsSettingHelper::IsWindows10LightTheme();
    if (theApp.m_last_light_mode != light_mode)
    {
        theApp.m_last_light_mode = light_mode;
        bool restart_taskbar_dlg{ false };
        if (theApp.m_taskbar_data.auto_adapt_light_theme)
        {
            int style_index = CWindowsSettingHelper::IsWindows10LightTheme() ? theApp.m_taskbar_data.light_default_style : theApp.m_taskbar_data.dark_default_style;
            theApp.m_taskbar_default_style.ApplyDefaultStyle(style_index, theApp.m_taskbar_data);
            theApp.SaveConfig();
            restart_taskbar_dlg = true;
        }
        bool is_taskbar_transparent{ theApp.m_taskbar_data.IsTaskbarTransparent()};
        if (!is_taskbar_transparent)
        {
            theApp.m_taskbar_data.SetTaskabrTransparent(false);
            restart_taskbar_dlg = true;
        }
        if (restart_taskbar_dlg && IsTaskbarWndValid())
        {
            m_tBarDlg->ApplyWindowTransparentColor();
            //CloseTaskBarWnd();
            //OpenTaskBarWnd();

            //写入调试日志
            if (theApp.m_debug_log)
            {
                CString log_str;
                log_str += _T("检测到 Windows10 深浅色变化。\n");
                log_str += _T("IsWindows10LightTheme: ");
                log_str += std::to_wstring(light_mode).c_str();
                log_str += _T("\n");
                log_str += _T("auto_adapt_light_theme: ");
                log_str += std::to_wstring(theApp.m_taskbar_data.auto_adapt_light_theme).c_str();
                log_str += _T("\n");
                log_str += _T("is_taskbar_transparent: ");
                log_str += std::to_wstring(is_taskbar_transparent).c_str();
                log_str += _T("\n");
                log_str += _T("taskbar_back_color: ");
                log_str += std::to_wstring(theApp.m_taskbar_data.back_color).c_str();
                log_str += _T("\n");
                log_str += _T("taskbar_transparent_color: ");
                log_str += std::to_wstring(theApp.m_taskbar_data.transparent_color).c_str();
                log_str += _T("\n");
                log_str += _T("taskbar_text_colors: ");
                for (const auto& item : theApp.m_taskbar_data.text_colors)
                {
                    log_str += std::to_wstring(item.second.label).c_str();
                    log_str += _T('|');
                    log_str += std::to_wstring(item.second.value).c_str();
                    log_str += _T(", ");
                }
                log_str += _T("\n");
                CCommon::WriteLog(log_str, (theApp.m_config_dir + L".\\debug.log").c_str());
            }
        }

        //根据当前Win10颜色模式自动切换通知区图标
        if (theApp.m_cfg_data.m_notify_icon_auto_adapt)
        {
            int notify_icon_selected = theApp.m_cfg_data.m_notify_icon_selected;
            theApp.AutoSelectNotifyIcon();
            if (notify_icon_selected != theApp.m_cfg_data.m_notify_icon_selected)
            {
                m_ntIcon.hIcon = theApp.m_notify_icons[theApp.m_cfg_data.m_notify_icon_selected];
                if (theApp.m_general_data.show_notify_icon)
                {
                    DeleteNotifyIcon();
                    AddNotifyIcon();
                }
            }
        }

        //根据深色/浅色模式自动切换皮肤
        if (theApp.m_win_version.IsWindows10OrLater() && theApp.m_cfg_data.skin_auto_adapt)
        {
            int skin_index = CSkinManager::Instance().FindSkinIndex(light_mode ? theApp.m_cfg_data.skin_name_light_mode : theApp.m_cfg_data.skin_name_dark_mode);
            ApplySkin(skin_index);
        }
    }
}

void CTrafficMonitorDlg::SampleNetworkTraffic(unsigned __int64& in_bytes, unsigned __int64& out_bytes)
{
    in_bytes = 0;
    out_bytes = 0;

    //GetIfTable2 gives 64-bit counters (the 32-bit MIB_IFROW counters wrap every ~34 s at 1 Gbps) and allocates the table itself
    MIB_IF_TABLE2* pIfTable = nullptr;
    if (GetIfTable2(&pIfTable) != NO_ERROR || pIfTable == nullptr)
    {
        //No counters this time. The baselines and the time stamp are kept, so the next good sample covers the gap.
        theApp.m_in_speed = 0;
        theApp.m_out_speed = 0;
        return;
    }

    //Monotonic time since the last sample (the wall clock has a coarse tick and can jump)
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    static const LONGLONG qpc_frequency = []() {
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);
        return frequency.QuadPart;
    }();
    double elapsed_ms = -1.0;       //negative: no previous sample
    if (m_last_net_sample_qpc != 0 && qpc_frequency > 0)
        elapsed_ms = static_cast<double>(now.QuadPart - m_last_net_sample_qpc) * 1000.0 / static_cast<double>(qpc_frequency);
    //Too close to the previous sample to give a meaningful speed: skip it, the next sample covers this interval
    const double MIN_SAMPLE_INTERVAL_MS = 50.0;
    if (elapsed_ms >= 0.0 && elapsed_ms < MIN_SAMPLE_INTERVAL_MS)
    {
        FreeMibTable(pIfTable);
        return;
    }
    m_last_net_sample_qpc = now.QuadPart;

    bool selected_missing = false;
    {
        CSingleLock sync(&m_net_lock, TRUE);
        if (m_pIfTable != nullptr)
            FreeMibTable(m_pIfTable);
        m_pIfTable = pIfTable;

        //The interfaces counted in this sample, identified by LUID (never by row position, which changes when interfaces come and go)
        std::vector<NET_LUID> luids;
        auto add_luid = [&](NET_LUID luid) {
            if (luid.Value == 0)
                return;
            for (const auto& item : luids)
            {
                if (item.Value == luid.Value)
                    return;
            }
            luids.push_back(luid);
        };
        if (!theApp.m_cfg_data.m_select_all)        //获取当前选中连接的网速
        {
            if (m_connection_selected >= 0 && m_connection_selected < static_cast<int>(m_connections.size()))
                add_luid(m_connections[m_connection_selected].luid);
        }
        else        //获取全部连接的网速
        {
            //Only real hardware interfaces are summed: the traffic of virtual adapters (VPN tunnels, Hyper-V/WSL virtual
            //switches...) also passes through a physical adapter and would be counted twice. Lightweight filter rows and
            //loopback are never in the list. Any adapter can still be selected on its own from the menu.
            for (const auto& connection : m_connections)
            {
                const MIB_IF_ROW2* row = CAdapterCommon::FindIfRow(m_pIfTable, connection.luid);
                if (row != nullptr && CAdapterCommon::IsPhysicalInterface(*row))
                    add_luid(connection.luid);
            }
            //A hardware adapter that is up but has no IP binding carries the traffic of a virtual adapter instead: a Hyper-V
            //external virtual switch (host traffic is on "vEthernet", which is not hardware) or a network bridge. It is not
            //in the connection list, so count it here, otherwise that traffic would be missing from the total.
            if (!m_ip_adapter_luids.empty() && m_pIfTable != nullptr)
            {
                for (ULONG i{}; i < m_pIfTable->NumEntries; i++)
                {
                    const MIB_IF_ROW2& row = m_pIfTable->Table[i];
                    if (row.OperStatus == IfOperStatusUp && CAdapterCommon::IsPhysicalInterface(row)
                        && std::find(m_ip_adapter_luids.begin(), m_ip_adapter_luids.end(), row.InterfaceLuid.Value) == m_ip_adapter_luids.end())
                        add_luid(row.InterfaceLuid);
                }
            }
            //No hardware interface in the list (e.g. some virtual machines): sum every listed connection as before
            if (luids.empty())
            {
                for (const auto& connection : m_connections)
                    add_luid(connection.luid);
            }
        }

        //Per-interface deltas, in and out independently. A counter that went down (adapter reset or reconnected) or an
        //interface without a baseline (it just appeared or was just selected) only restarts that interface's baseline.
        std::map<ULONG64, std::pair<ULONG64, ULONG64>> last_octets;
        ULONG64 link_rx{}, link_tx{};       //fastest link among the counted interfaces (full scale of the speed ring)
        for (const auto& luid : luids)
        {
            const MIB_IF_ROW2* row = CAdapterCommon::FindIfRow(m_pIfTable, luid);
            if (row == nullptr)
            {
                if (!theApp.m_cfg_data.m_select_all)
                    selected_missing = true;
                continue;
            }
            auto iter = m_if_last_octets.find(luid.Value);
            if (iter != m_if_last_octets.end())
            {
                if (row->InOctets >= iter->second.first)
                    in_bytes += row->InOctets - iter->second.first;
                if (row->OutOctets >= iter->second.second)
                    out_bytes += row->OutOctets - iter->second.second;
            }
            last_octets[luid.Value] = std::make_pair(row->InOctets, row->OutOctets);
            if (row->ReceiveLinkSpeed != static_cast<ULONG64>(-1))
                link_rx = (std::max)(link_rx, row->ReceiveLinkSpeed);
            if (row->TransmitLinkSpeed != static_cast<ULONG64>(-1))
                link_tx = (std::max)(link_tx, row->TransmitLinkSpeed);
        }
        m_if_last_octets.swap(last_octets);
        theApp.m_link_rx_bps = link_rx;
        theApp.m_link_tx_bps = link_tx;     //Interfaces that are gone or no longer counted lose their baseline
    }
    m_selected_connection_missing = selected_missing;

    //将当前监控时间间隔的流量转换成每秒时间间隔内的流量
    //After a long gap (resume from sleep, stalled thread) an average would be misleading, so that sample shows no speed.
    //Its bytes still count for the traffic history.
    const double max_interval_ms = (std::max)(10.0 * theApp.m_general_data.monitor_time_span, 5000.0);
    if (elapsed_ms > 0.0 && elapsed_ms <= max_interval_ms)
    {
        theApp.m_in_speed = static_cast<unsigned __int64>(std::llround(in_bytes * 1000.0 / elapsed_ms));
        theApp.m_out_speed = static_cast<unsigned __int64>(std::llround(out_bytes * 1000.0 / elapsed_ms));
    }
    else
    {
        theApp.m_in_speed = 0;
        theApp.m_out_speed = 0;
    }
}


void CTrafficMonitorDlg::HandleNetworkRequests()
{
    //Don't rebuild the connection menus while the menu is shown; the request stays pending until a later timer tick
    if (m_menu_popuped)
        return;
    if (m_reinit_connection_request.exchange(false))
    {
        m_auto_select_request = false;
        IniConnection();
    }
    else if (m_auto_select_request.exchange(false))
    {
        if (theApp.m_cfg_data.m_auto_select)
            AutoSelect();
    }
}


void CTrafficMonitorDlg::OnEndSession(BOOL bEnding)
{
    //The session is really ending (WM_QUERYENDSESSION may not have reached us, e.g. when another application cancelled
    //and the shutdown was forced later): make sure the traffic history is on disk
    if (bEnding)
    {
        SaveHistoryTrafficFull();
        BackupHistoryTrafficFile();
        CNetAppTracker::Instance().Shutdown();     //an ETW session outlives its process (log-off): stop it, save
    }
    CDialog::OnEndSession(bEnding);
}

/////////////////////////////////////////////////////////////////////////////
// Accessibility: UI Automation provider, notify icon and keyboard access to the context menu

void CTrafficMonitorDlg::BuildUiaItems(std::vector<UiaMetricItem>& items) const
{
    items.clear();
    const CSkinFile::Layout& skin_layout{ theApp.m_cfg_data.m_show_more_info ? m_skin.GetLayoutInfo().layout_l : m_skin.GetLayoutInfo().layout_s };
    const int text_height = m_skin.GetLayoutInfo().text_height;
    auto addItem = [&](const CommonDisplayItem& item)
    {
        CSkinFile::LayoutItem layout_item = skin_layout.GetItem(item);
        if (!layout_item.show)
            return;
        UiaMetricItem uia_item;
        const wchar_t* key_name = item.GetItemIniKeyName();
        uia_item.id = (key_name != nullptr ? key_name : L"");
        uia_item.name = item.GetItemName().GetString();
        uia_item.value = item.GetItemValueText(true).GetString();
        uia_item.rect = CRect(CPoint(layout_item.x, layout_item.y), CSize(layout_item.width, layout_item.height > 0 ? layout_item.height : text_height));
        items.push_back(std::move(uia_item));
    };
    for (DisplayItem display_item : AllDisplayItems)
        addItem(display_item);
    for (IPluginItem* plugin_item : theApp.m_plugins.GetPluginItems())
    {
        if (plugin_item != nullptr)
            addItem(plugin_item);
    }
    // Present the items in reading order (top to bottom, then left to right)
    std::stable_sort(items.begin(), items.end(), [](const UiaMetricItem& a, const UiaMetricItem& b)
    {
        if (a.rect.top != b.rect.top)
            return a.rect.top < b.rect.top;
        return a.rect.left < b.rect.left;
    });
}

void CTrafficMonitorDlg::UpdateUiaSnapshot()
{
    if (m_uia_root == nullptr)
        return;
    std::vector<UiaMetricItem> items;
    BuildUiaItems(items);
    m_uia_root->UpdateItems(std::move(items));
}

void CTrafficMonitorDlg::AnnounceReadings()
{
    // Announce what the user can see: the main window, or the taskbar window when the main window is hidden
    if (theApp.m_cfg_data.m_hide_main_window && IsTaskbarWndValid())
    {
        m_tBarDlg->AnnounceReadings();
        return;
    }
    if (m_uia_root == nullptr)
    {
        m_uia_root = CUiaMetricsRoot::Create(m_hWnd, CCommon::LoadText(IDS_TRAFFICMONITOR));
        if (m_uia_root == nullptr)
            return;
    }
    std::vector<UiaMetricItem> items;
    BuildUiaItems(items);
    std::wstring summary = CUiaMetricsRoot::BuildSummary(items);
    m_uia_root->UpdateItems(std::move(items));
    if (summary.empty())
        summary = CCommon::LoadText(L"TXT_ACC_NO_READINGS").GetString();
    m_uia_root->Announce(summary.c_str(), L"CheckIT.Summary", false);
}

void CTrafficMonitorDlg::AddNotifyIconToShell()
{
    // The icon is identified by hWnd + uID. A GUID (NIF_GUID) is not used on purpose: the shell binds a
    // GUID to the path of the executable, so NIM_ADD would fail after the portable exe is moved.
    if (!::Shell_NotifyIcon(NIM_ADD, &m_ntIcon))
        return;
    // Opt in to the modern callback protocol: keyboard activation (NIN_KEYSELECT), WM_CONTEXTMENU
    // with the icon anchor point, and the standard tooltip kept by NIF_SHOWTIP.
    UINT timeout_or_version = m_ntIcon.uVersion;    // uVersion shares a union with uTimeout
    m_ntIcon.uVersion = NOTIFYICON_VERSION_4;
    m_notify_icon_v4 = (::Shell_NotifyIcon(NIM_SETVERSION, &m_ntIcon) != FALSE);
    m_ntIcon.uVersion = timeout_or_version;
}

void CTrafficMonitorDlg::ShowNotifyIconMenu(CPoint point)
{
    CMenu* pMenu = theApp.m_main_menu.GetSubMenu(0);
    if (pMenu == nullptr)
        return;
    pMenu->SetDefaultItem(-1);       //设置没有默认菜单项
    CCheckitMenu::Prepare(pMenu, CheckitMenuKind::Main, CheckitMenuSource::Tray, point);
    UINT flags = TPM_RIGHTBUTTON;
    flags |= (::GetSystemMetrics(SM_MENUDROPALIGNMENT) != 0) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    //The icon is in the taskbar: like the shell's own notification area menus, open next to the taskbar, never over it
    TPMPARAMS tpm_params{ sizeof(TPMPARAMS) };
    MONITORINFO info{ sizeof(info) };
    bool exclude = false;
    if (::GetMonitorInfoW(::MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &info))
    {
        const CRect work{ info.rcWork };
        CRect strip{ info.rcMonitor };
        if (point.y >= work.bottom)
            strip.top = work.bottom, exclude = true, flags |= TPM_VERTICAL;
        else if (point.y < work.top)
            strip.bottom = work.top, exclude = true, flags |= TPM_VERTICAL;
        else if (point.x >= work.right)
            strip.left = work.right, exclude = true, flags |= TPM_HORIZONTAL;
        else if (point.x < work.left)
            strip.right = work.left, exclude = true, flags |= TPM_HORIZONTAL;
        tpm_params.rcExclude = strip;
    }
    SetForegroundWindow();
    if (CCheckitMenu::Track(pMenu, flags, point, this, exclude ? &tpm_params.rcExclude : nullptr))
        return;
    pMenu->TrackPopupMenuEx(flags, point.x, point.y, this, exclude ? &tpm_params : nullptr); //在指定位置显示弹出菜单
    // Let the menu close correctly when the user clicks elsewhere (see the TrackPopupMenu remarks)
    PostMessage(WM_NULL);
}

LRESULT CTrafficMonitorDlg::OnGetObject(WPARAM wParam, LPARAM lParam)
{
    if (static_cast<LONG>(lParam) == static_cast<LONG>(UiaRootObjectId))
    {
        // Create the provider lazily: no snapshot work is done until a UIA client asks for it
        if (m_uia_root == nullptr)
        {
            m_uia_root = CUiaMetricsRoot::Create(m_hWnd, CCommon::LoadText(IDS_TRAFFICMONITOR));
            UpdateUiaSnapshot();
        }
        LRESULT result{};
        if (m_uia_root != nullptr && m_uia_root->HandleGetObject(wParam, lParam, result))
            return result;
    }
    return Default();
}

void CTrafficMonitorDlg::OnContextMenu(CWnd* pWnd, CPoint point)
{
    // Mouse right clicks are handled in OnRButtonUp. Only Shift+F10 and the Menu key,
    // which arrive with the point (-1, -1), are handled here.
    if (point.x != -1 || point.y != -1)
        return;
    m_clicked_item = CommonDisplayItem();
    m_menu_from_keyboard = true;
    OnRButtonUp(0, CPoint(-1, -1));
    m_menu_from_keyboard = false;
}

void CTrafficMonitorDlg::OnAnnounceReadings()
{
    AnnounceReadings();
}

void CTrafficMonitorDlg::OnMeasureItem(int nIDCtl, LPMEASUREITEMSTRUCT lpMeasureItemStruct)
{
    if (!CCheckitMenu::OnMeasureItem(lpMeasureItemStruct))
        CDialog::OnMeasureItem(nIDCtl, lpMeasureItemStruct);
}

void CTrafficMonitorDlg::OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct)
{
    if (!CCheckitMenu::OnDrawItem(lpDrawItemStruct))
        CDialog::OnDrawItem(nIDCtl, lpDrawItemStruct);
}

LRESULT CTrafficMonitorDlg::OnMenuChar(UINT nChar, UINT nFlags, CMenu* pMenu)
{
    bool handled = false;
    const LRESULT result = CCheckitMenu::OnMenuChar(nChar, pMenu != nullptr ? pMenu->GetSafeHmenu() : nullptr, handled);
    return handled ? result : CDialog::OnMenuChar(nChar, nFlags, pMenu);
}
