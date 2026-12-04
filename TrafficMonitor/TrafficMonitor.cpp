
// TrafficMonitor.cpp : 定义应用程序的类行为。
//

#include "stdafx.h"
#include "FluentMessageBox.h"
#include "TrafficMonitor.h"
#include "TrafficMonitorDlg.h"
#include "crashtool.h"
#include "UpdateHelper.h"
#include "Test.h"
#include "WIC.h"
#include "auto_start_helper.h"
#include "AppAlreadyRuningDlg.h"
#include "WindowsSettingHelper.h"
#include "DarkModeHelper.h"
#include "SkinManager.h"
#include "SettingsHelper.h"
#include "DllFunctions.h"
#include "CheckitRings.h"
#include "RenderTest.h"
#include "DetailDump.h"
#include "ReadingsLog.h"
#include "DetailFlyout.h"
#include "CheckitMenu.h"
#include "SettingsRender.h"
#include "HistoryTrafficDlg.h"
#include "PolishRenderTest.h"
#include "NetAppTracker.h"
#include <gdiplus.h>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif


// CTrafficMonitorApp

BEGIN_MESSAGE_MAP(CTrafficMonitorApp, CWinApp)
    //ON_COMMAND(ID_HELP, &CWinApp::OnHelp)
    ON_COMMAND(ID_HELP, &CTrafficMonitorApp::OnHelp)
    ON_COMMAND(ID_FREQUENTY_ASKED_QUESTIONS, &CTrafficMonitorApp::OnFrequentyAskedQuestions)
    ON_COMMAND(ID_UPDATE_LOG, &CTrafficMonitorApp::OnUpdateLog)
END_MESSAGE_MAP()


CTrafficMonitorApp* CTrafficMonitorApp::self = NULL;


// CTrafficMonitorApp 构造
CTrafficMonitorApp::CTrafficMonitorApp()
{
    self = this;
    // 支持重新启动管理器
    //m_dwRestartManagerSupportFlags = AFX_RESTART_MANAGER_SUPPORT_RESTART;

    // TODO: 在此处添加构造代码，
    // 将所有重要的初始化放置在 InitInstance 中
    CRASHREPORT::StartCrashReport();
    //COM is initialized in InitInstance (single-threaded apartment for the UI thread, see CWICFactory::Initialize)

    CheckWindows11Taskbar();
    m_theme_color = CCommon::GetWindowsThemeColor();
}

void CTrafficMonitorApp::LoadLanguageConfig()
{
    CIniHelper ini{ m_config_path };
    m_general_data.language.fromConfigString(ini.GetString(_T("general"), _T("language"), L""));
}

void CTrafficMonitorApp::LoadConfig()
{
    CSettingsHelper ini;
    //The bundled skins were renamed (Chinese folder names -> English): keep the user's skin and its own settings.
    //The test and dump modes never write the settings; they read the renamed values from memory.
    if (CSkinManager::MigrateLegacySkinNames(ini, m_skin_path) && !m_render_test)
        ini.Save();

    // A config with no main-window settings is a first run (no TrafficMonitor settings were carried over either): start
    // with the taskbar widget showing CPU, GPU, RAM, mainboard and network, and no floating window. Saved choices win.
    std::wstring first_run_probe;
    const bool first_run_config = !ini.GetString(L"config", L"show_task_bar_wnd", first_run_probe);

    //常规设置
    m_general_data.check_update_when_start = ini.GetBool(_T("general"), _T("check_update_when_start"), !CUpdateHelper::IsUpstreamUpdateDisabled());
    //m_general_data.allow_skin_cover_font = ini.GetBool(_T("general"), _T("allow_skin_cover_font"), true);
    //m_general_data.allow_skin_cover_text = ini.GetBool(_T("general"), _T("allow_skin_cover_text"), true);
    m_general_data.show_all_interface = ini.GetBool(L"general", L"show_all_interface", false);
    bool is_chinese_language{ m_str_table.IsSimplifiedChinese() };     //当前语言是否为简体中文
    m_general_data.update_source = ini.GetInt(L"general", L"update_source", is_chinese_language ? 1 : 0);   //如果当前语言为简体，则默认更新源为Gitee，否则为GitHub
    {
        //Only "CPU time" and "performance counter" exist now; an older value (2: the hardware monitor) already read as the
        //performance counter, so show it as that in the options instead of leaving both choices unselected
        const int method = ini.GetInt(L"general", L"cpu_usage_acquire_method", GeneralSettingData::CA_PDH);
        m_general_data.cpu_usage_acquire_method = (method == GeneralSettingData::CA_CPU_TIME ? GeneralSettingData::CA_CPU_TIME : GeneralSettingData::CA_PDH);
    }
    m_general_data.monitor_time_span = ini.GetInt(L"general", L"monitor_time_span", 1000);
    m_general_data.time_format = ini.GetInt(L"general", L"time_format", GeneralSettingData::TIME_FORMAT_SYSTEM);
    if (m_general_data.time_format < GeneralSettingData::TIME_FORMAT_SYSTEM || m_general_data.time_format > GeneralSettingData::TIME_FORMAT_24H)
        m_general_data.time_format = GeneralSettingData::TIME_FORMAT_SYSTEM;
    if (m_general_data.monitor_time_span < MONITOR_TIME_SPAN_MIN || m_general_data.monitor_time_span > MONITOR_TIME_SPAN_MAX)
        m_general_data.monitor_time_span = 1000;
    m_general_data.hard_disk_name = ini.GetString(L"general", L"hard_disk_name", L"");
    m_general_data.cpu_core_name = ini.GetString(L"general", L"cpu_core_name", L"Core Average");
    m_general_data.hardware_monitor_item = ini.GetInt(L"general", L"hardware_monitor_item", first_run_config ? (HI_CPU | HI_GPU | HI_MBD) : 0);
    std::vector<std::wstring> connections_hide;
    ini.GetStringList(L"general", L"connections_hide", connections_hide, std::vector<std::wstring>{});
    m_general_data.connections_hide.FromVector(connections_hide);
    m_general_data.track_app_usage = ini.GetBool(L"network", L"track_app_usage", true);
    m_general_data.wireless_bluetooth = ini.GetBool(L"wireless", L"bluetooth", true);
    m_general_data.wireless_wifi = ini.GetBool(L"wireless", L"wifi", true);
    m_general_data.wireless_lan = ini.GetBool(L"wireless", L"lan_devices", true);

    //Windows10颜色模式设置
    bool is_windows10_light_theme = CWindowsSettingHelper::IsWindows10LightTheme();
    if (is_windows10_light_theme)
        CCommon::SetColorMode(ColorMode::Light);
    else
        CCommon::SetColorMode(ColorMode::Default);

    //主窗口设置
    m_cfg_data.m_transparency = ini.GetInt(_T("config"), _T("transparency"), 80);
    m_main_wnd_data.m_always_on_top = ini.GetBool(_T("config"), _T("always_on_top"), true);
    m_main_wnd_data.m_lock_window_pos = ini.GetBool(_T("config"), _T("lock_window_pos"), false);
    m_general_data.show_notify_icon = ini.GetBool(_T("config"), _T("show_notify_icon"), true);
    m_cfg_data.m_show_more_info = ini.GetBool(_T("config"), _T("show_cpu_memory"), false);
    m_main_wnd_data.m_mouse_penetrate = ini.GetBool(_T("config"), _T("mouse_penetrate"), false);
    m_cfg_data.m_show_task_bar_wnd = ini.GetBool(_T("config"), _T("show_task_bar_wnd"), first_run_config);
    m_cfg_data.m_position_x = ini.GetInt(_T("config"), _T("position_x"), -1);
    m_cfg_data.m_position_y = ini.GetInt(_T("config"), _T("position_y"), -1);
    m_cfg_data.m_auto_select = ini.GetBool(_T("connection"), _T("auto_select"), true);
    m_cfg_data.m_select_all = ini.GetBool(_T("connection"), _T("select_all"), false);
    m_cfg_data.m_hide_main_window = ini.GetBool(_T("config"), _T("hide_main_window"), first_run_config);
    m_cfg_data.m_connection_name = CCommon::UnicodeToStr(ini.GetString(L"connection", L"connection_name", L"").c_str());
    m_cfg_data.m_skin_name = ini.GetString(_T("config"), _T("skin_selected"), _T(""));
    if (m_cfg_data.m_skin_name.substr(0, 8) == L".\\skins\\")       //如果读取到的皮肤名称前面有".\\skins\\"，则把它删除。（用于和前一个版本保持兼容性）
        m_cfg_data.m_skin_name = m_cfg_data.m_skin_name.substr(7);
    CSkinManager::SkinNameNormalize(m_cfg_data.m_skin_name);

    m_cfg_data.skin_auto_adapt = ini.GetBool(L"skins", L"skin_auto_adapt", false);
    m_cfg_data.skin_name_dark_mode = ini.GetString(L"skins", L"skin_name_dark_mode", L"");
    m_cfg_data.skin_name_light_mode = ini.GetString(L"skins", L"skin_name_light_mode", L"");
    //Default skins: Aurora (dark) and Daylight (light). They only fill keys that are absent, so saved choices stay as they are.
    //A new configuration (no skin chosen yet) starts with the one matching the Windows colour mode and follows it.
    {
        std::wstring key_value;
        if (!ini.GetString(L"skins", L"skin_name_dark_mode", key_value))
            m_cfg_data.skin_name_dark_mode = L"Aurora";
        if (!ini.GetString(L"skins", L"skin_name_light_mode", key_value))
            m_cfg_data.skin_name_light_mode = L"Daylight";
        if (!ini.GetString(_T("config"), _T("skin_selected"), key_value))
        {
            m_cfg_data.m_skin_name = (is_windows10_light_theme ? m_cfg_data.skin_name_light_mode : m_cfg_data.skin_name_dark_mode);
            if (!ini.GetString(L"skins", L"skin_auto_adapt", key_value))
                m_cfg_data.skin_auto_adapt = true;
            if (!ini.GetString(_T("config"), _T("transparency"), key_value))
                m_cfg_data.m_transparency = 100;    //the default skins are translucent by themselves
        }
    }

    m_cfg_data.m_notify_icon_selected = CheckitNotifyIcon(ini.GetInt(_T("config"), _T("notify_icon_selected"), (m_win_version.IsWindows7() || m_win_version.IsWindows8Or8point1() ? 3 : m_cfg_data.m_dft_notify_icon)));       //Win7/8/8.1默认使用蓝色通知区图标，因为隐藏通知区图标后白色图标会看不清，其他系统默认使用白色图标
    m_cfg_data.m_notify_icon_auto_adapt = ini.GetBool(_T("config"), _T("notify_icon_auto_adapt"), true);
    if (m_cfg_data.m_notify_icon_auto_adapt)
        AutoSelectNotifyIcon();
    m_main_wnd_data.swap_up_down = ini.GetBool(_T("config"), _T("swap_up_down"), false);
    m_main_wnd_data.hide_main_wnd_when_fullscreen = ini.GetBool(_T("config"), _T("hide_main_wnd_when_fullscreen"), true);

    //由于主窗口的文本颜色、字体、显示文本设置不再从配置文件读取，这些设置保存在每个皮肤的单独设置中，因此这里只将它们初始化为固定的值
    m_main_wnd_data.text_colors[TDI_UP] = RGB(255, 255, 255);
    m_main_wnd_data.specify_each_item_color = false;
    m_main_wnd_data.font.name = m_str_table.GetLanguageInfo().default_font_name.c_str();
    m_main_wnd_data.font.size = 10;
    m_main_wnd_data.disp_str.Get(TDI_UP) = CommonDisplayItem(TDI_UP).DefaultString(true);       //"▲ " (a symbol label has no colon)
    m_main_wnd_data.disp_str.Get(TDI_DOWN) = CommonDisplayItem(TDI_DOWN).DefaultString(true);
    m_main_wnd_data.disp_str.Get(TDI_CPU) = L"CPU: ";
    m_main_wnd_data.disp_str.Get(TDI_MEMORY) = CommonDisplayItem(TDI_MEMORY).DefaultString(true);

    m_main_wnd_data.speed_short_mode = ini.GetBool(_T("config"), _T("speed_short_mode"), false);
    m_main_wnd_data.separate_value_unit_with_space = ini.GetBool(_T("config"), _T("separate_value_unit_with_space"), true);
    m_main_wnd_data.show_tool_tip = ini.GetBool(_T("config"), _T("show_tool_tip"), true);
    m_main_wnd_data.memory_display = static_cast<MemoryDisplay>(ini.GetInt(L"config", L"memory_display", static_cast<int>(MemoryDisplay::USAGE_PERCENTAGE)));
    m_main_wnd_data.unit_byte = ini.GetBool(_T("config"), _T("unit_byte"), true);
    m_main_wnd_data.speed_unit = static_cast<SpeedUnit>(ini.GetInt(_T("config"), _T("speed_unit"), 0));
    m_main_wnd_data.hide_unit = ini.GetBool(_T("config"), _T("hide_unit"), false);
    m_main_wnd_data.hide_percent = ini.GetBool(_T("config"), _T("hide_percent"), false);
    m_main_wnd_data.double_click_action = static_cast<DoubleClickAction>(ini.GetInt(_T("config"), _T("double_click_action"), 0));
    m_main_wnd_data.double_click_exe = ini.GetString(L"config", L"double_click_exe", (theApp.m_system_dir + L"\\Taskmgr.exe").c_str());

    m_main_wnd_data.m_alow_out_of_border = ini.GetBool(_T("config"), _T("alow_out_of_border"), false);

    m_general_data.traffic_tip_enable = ini.GetBool(L"notify_tip", L"traffic_tip_enable", false);
    m_general_data.traffic_tip_value = ini.GetInt(L"notify_tip", L"traffic_tip_value", 200);
    m_general_data.traffic_tip_unit = ini.GetInt(L"notify_tip", L"traffic_tip_unit", 0);
    m_general_data.memory_usage_tip.enable = ini.GetBool(L"notify_tip", L"memory_usage_tip_enable", false);
    m_general_data.memory_usage_tip.tip_value = ini.GetInt(L"notify_tip", L"memory_tip_value", 80);
    m_general_data.device_battery_tip.enable = ini.GetBool(L"notify_tip", L"device_battery_tip_enable", true);
    m_general_data.device_battery_tip.tip_value = (std::max)(1, (std::min)(99, ini.GetInt(L"notify_tip", L"device_battery_tip_value", 20)));
    m_general_data.cpu_temp_tip.enable = ini.GetBool(L"notify_tip", L"cpu_temperature_tip_enable", false);
    m_general_data.cpu_temp_tip.tip_value = ini.GetInt(L"notify_tip", L"cpu_temperature_tip_value", 80);
    m_general_data.gpu_temp_tip.enable = ini.GetBool(L"notify_tip", L"gpu_temperature_tip_enable", false);
    m_general_data.gpu_temp_tip.tip_value = ini.GetInt(L"notify_tip", L"gpu_temperature_tip_value", 80);
    m_general_data.hdd_temp_tip.enable = ini.GetBool(L"notify_tip", L"hdd_temperature_tip_enable", false);
    m_general_data.hdd_temp_tip.tip_value = ini.GetInt(L"notify_tip", L"hdd_temperature_tip_value", 80);
    m_general_data.mainboard_temp_tip.enable = ini.GetBool(L"notify_tip", L"mainboard_temperature_tip_enable", false);
    m_general_data.mainboard_temp_tip.tip_value = ini.GetInt(L"notify_tip", L"mainboard_temperature_tip_value", 80);

    //任务栏窗口设置
    // A config without taskbar colours is a new config: it starts with the "Vivid" design (colour preset matching the
    // current taskbar theme, rounded usage bars, network sparkline). Existing configs keep every saved choice.
    std::wstring taskbar_back_color_str;
    const bool new_taskbar_config = !ini.GetString(L"task_bar", L"task_bar_back_color", taskbar_back_color_str);
    // The cached light/dark state is otherwise first read by the main timer; read it now so a new config starts
    // with the preset of the current theme (and last_light_mode below gets the right default)
    CWindowsSettingHelper::CheckWindows10LightTheme();
    CTaskbarDefaultStyle::TaskBarStyleData vivid_style;
    CTaskbarDefaultStyle::GetVividStyle(CWindowsSettingHelper::IsWindows10LightTheme(), vivid_style);
    m_taskbar_data.back_color = ini.GetInt(_T("task_bar"), _T("task_bar_back_color"), new_taskbar_config ? vivid_style.back_color : m_taskbar_data.dft_back_color);
    m_taskbar_data.transparent_color = ini.GetInt(_T("task_bar"), _T("transparent_color"), new_taskbar_config ? vivid_style.transparent_color : m_taskbar_data.dft_transparent_color);
    if (m_taskbar_data.IsTaskbarTransparent()) //如果任务栏背景透明，则需要将颜色转换一下
    {
        CCommon::TransparentColorConvert(m_taskbar_data.back_color);
        CCommon::TransparentColorConvert(m_taskbar_data.transparent_color);
    }
    m_taskbar_data.status_bar_color = ini.GetInt(_T("task_bar"), _T("status_bar_color"), new_taskbar_config ? vivid_style.status_bar_color : m_taskbar_data.dft_status_bar_color);
    //m_taskbar_data.text_color = GetPrivateProfileInt(_T("task_bar"), _T("task_bar_text_color"), 0x00ffffffU, m_config_path.c_str());
    if (new_taskbar_config)
        ini.LoadTaskbarWndColors(_T("task_bar"), _T("task_bar_text_color"), m_taskbar_data.text_colors, CTaskbarDefaultStyle::GetVividTextColorString(CWindowsSettingHelper::IsWindows10LightTheme()).c_str());
    else
        ini.LoadTaskbarWndColors(_T("task_bar"), _T("task_bar_text_color"), m_taskbar_data.text_colors, m_taskbar_data.dft_text_colors);
    m_taskbar_data.specify_each_item_color = ini.GetBool(L"task_bar", L"specify_each_item_color", new_taskbar_config);
    //m_cfg_data.m_tbar_show_cpu_memory = ini.GetBool(_T("task_bar"), _T("task_bar_show_cpu_memory"), false);
    m_taskbar_data.display_item.FromInt(ini.GetInt(L"task_bar", L"tbar_display_item", first_run_config
        ? DisplayItemSet{ TDI_UP, TDI_DOWN, TDI_CPU, TDI_MEMORY, TDI_GPU_USAGE, TDI_CPU_TEMP, TDI_GPU_TEMP, TDI_MAIN_BOARD_TEMP }.ToInt()
        : DisplayItemSet{ TDI_UP, TDI_DOWN }.ToInt()));
    m_taskbar_data.show_taskbar_wnd_in_secondary_display = ini.GetBool(L"task_bar", L"show_taskbar_wnd_in_secondary_display", false);
    m_taskbar_data.secondary_display_index = ini.GetInt(L"task_bar", L"secondary_display_index", 0);

    //不含温度监控的版本，不显示温度监控相关项目
#ifdef WITHOUT_TEMPERATURE
    m_taskbar_data.display_item.Remove(TDI_CPU_TEMP);
    m_taskbar_data.display_item.Remove(TDI_GPU_TEMP);
    m_taskbar_data.display_item.Remove(TDI_HDD_TEMP);
    m_taskbar_data.display_item.Remove(TDI_MAIN_BOARD_TEMP);
#endif

    //如果选项设置中关闭了某个硬件监控，则不显示对应的温度监控相关项目
    if (!m_general_data.IsHardwareEnable(HI_CPU))
        m_taskbar_data.display_item.Remove(TDI_CPU_TEMP);
    if (!m_general_data.IsHardwareEnable(HI_GPU))
    {
        m_taskbar_data.display_item.Remove(TDI_GPU_TEMP);
    }
    if (!m_general_data.IsHardwareEnable(HI_HDD))
    {
        m_taskbar_data.display_item.Remove(TDI_HDD_TEMP);
    }
    if (!m_general_data.IsHardwareEnable(HI_MBD))
        m_taskbar_data.display_item.Remove(TDI_MAIN_BOARD_TEMP);

    //m_taskbar_data.swap_up_down = ini.GetBool(_T("task_bar"), _T("task_bar_swap_up_down"), false);

    if (m_taskbar_data.back_color == 0 && !m_taskbar_data.text_colors.empty() && m_taskbar_data.text_colors.begin()->second.label == 0)     //万一读取到的背景色和文本颜色都为0（黑色），则将文本色和背景色设置成默认颜色
    {
        m_taskbar_data.back_color = m_taskbar_data.dft_back_color;
        m_taskbar_data.text_colors.begin()->second.label = m_taskbar_data.dft_text_colors;
    }

    FontInfo default_font;
    default_font.name = m_str_table.GetLanguageInfo().default_font_name.c_str();
    default_font.name = CTaskbarDefaultStyle::GetDefaultFontName(default_font.name);   //"Segoe UI Variable Text" when installed (new configs only)
    default_font.size = 9;
    ini.LoadFontData(_T("task_bar"), m_taskbar_data.font, default_font);

    //载入显示文本设置
    ini.LoadDisplayStr(L"task_bar", m_taskbar_data.disp_str, false);
    ini.LoadPluginDisplayStr(L"plugin_display_str_taskbar_window", m_taskbar_data.disp_str, false);
    //Classic taskbar: the upload / download labels are the coloured triangles ("▲" / "▼"). Earlier builds saved the arrow
    //labels ("↑ ", "↓: ", "↑↓ "): those, and only those, become the triangles; a label the user typed stays as it is.
    {
        auto to_triangles = [](std::wstring& label, const wchar_t* triangles)
        {
            std::wstring core{ label };
            while (!core.empty() && (core.back() == L' ' || core.back() == L':' || core.back() == L'：'))
                core.pop_back();
            if (core == L"↑" || core == L"↓" || core == L"↑↓" || core == L"⇅")
                label = std::wstring(triangles) + L" ";
        };
        to_triangles(m_taskbar_data.disp_str.Get(TDI_UP), L"▲");
        to_triangles(m_taskbar_data.disp_str.Get(TDI_DOWN), L"▼");
        to_triangles(m_taskbar_data.disp_str.Get(TDI_TOTAL_SPEED), L"▲▼");
        //The old English mainboard label "MBD" (TrafficMonitor's default, carried over): every other style says "MB"
        std::wstring& board = m_taskbar_data.disp_str.Get(TDI_MAIN_BOARD_TEMP);
        std::wstring board_core{ board };
        while (!board_core.empty() && (board_core.back() == L' ' || board_core.back() == L':'))
            board_core.pop_back();
        if (board_core == L"MBD")
            board = CommonDisplayItem(TDI_MAIN_BOARD_TEMP).DefaultString(false);
    }

    m_taskbar_data.tbar_wnd_on_left = ini.GetBool(_T("task_bar"), _T("task_bar_wnd_on_left"), false);
    m_taskbar_data.speed_short_mode = ini.GetBool(_T("task_bar"), _T("task_bar_speed_short_mode"), true);
    m_taskbar_data.tbar_wnd_snap = ini.GetBool(_T("task_bar"), _T("task_bar_wnd_snap"), false);
    m_taskbar_data.unit_byte = ini.GetBool(_T("task_bar"), _T("unit_byte"), true);
    m_taskbar_data.speed_unit = static_cast<SpeedUnit>(ini.GetInt(_T("task_bar"), _T("task_bar_speed_unit"), 0));
    m_taskbar_data.hide_unit = ini.GetBool(_T("task_bar"), _T("task_bar_hide_unit"), false);
    m_taskbar_data.hide_percent = ini.GetBool(_T("task_bar"), _T("task_bar_hide_percent"), false);
    m_taskbar_data.value_right_align = ini.GetBool(_T("task_bar"), _T("value_right_align"), true);
    m_taskbar_data.horizontal_arrange = ini.GetBool(_T("task_bar"), _T("horizontal_arrange"), false);
    m_taskbar_data.show_status_bar = ini.GetBool(_T("task_bar"), _T("show_status_bar"), true);
    m_taskbar_data.separate_value_unit_with_space = ini.GetBool(_T("task_bar"), _T("separate_value_unit_with_space"), true);
    m_taskbar_data.show_tool_tip = ini.GetBool(_T("task_bar"), _T("show_tool_tip"), true);
    m_taskbar_data.digits_number = ini.GetInt(_T("task_bar"), _T("digits_number"), 4);
    m_taskbar_data.memory_display = static_cast<MemoryDisplay>(ini.GetInt(L"task_bar", L"memory_display", static_cast<int>(MemoryDisplay::USAGE_PERCENTAGE)));
    m_taskbar_data.double_click_action = static_cast<DoubleClickAction>(ini.GetInt(_T("task_bar"), _T("double_click_action"), 0));
    m_taskbar_data.double_click_exe = ini.GetString(L"task_bar", L"double_click_exe", (theApp.m_system_dir + L"\\Taskmgr.exe").c_str());
    m_taskbar_data.cm_graph_type = ini.GetBool(_T("task_bar"), _T("cm_graph_type"), !new_taskbar_config);     //new configs: bar mode (rounded bars)
    m_taskbar_data.show_graph_dashed_box = ini.GetBool(L"task_bar", L"show_graph_dashed_box", false);
    m_taskbar_data.item_space = ini.GetInt(L"task_bar", L"item_space", 8);
    m_taskbar_data.vertical_margin = ini.GetInt(L"task_bar", L"vertical_margin", 0);
    m_taskbar_data.window_offset_top = ini.GetInt(L"task_bar", L"window_offset_top", 0);
    m_taskbar_data.window_offset_left = ini.GetInt(L"task_bar", L"window_offset_left", 0);
    m_taskbar_data.ValidItemSpace();
    m_taskbar_data.ValidWindowOffsetTop();
    m_taskbar_data.ValidWindowOffsetLeft();
    m_taskbar_data.avoid_overlap_with_widgets = ini.GetBool(_T("task_bar"), _T("avoid_overlap_with_widgets"), false);
    m_taskbar_data.taskbar_left_space_win11 = ini.GetInt(L"task_bar", L"taskbar_left_space_win11", 160);
    m_taskbar_data.taskbar_right_space_win11 = ini.GetInt(L"task_bar", L"taskbar_right_space_win11", 280);

    if (m_win_version.IsWindows10OrLater())     //只有Win10才支持自动适应系统深色/浅色主题
        m_taskbar_data.auto_adapt_light_theme = ini.GetBool(L"task_bar", L"auto_adapt_light_theme", new_taskbar_config);
    else
        m_taskbar_data.auto_adapt_light_theme = false;
    m_taskbar_data.dark_default_style = ini.GetInt(L"task_bar", L"dark_default_style", new_taskbar_config ? TASKBAR_VIVID_DARK_STYLE_INDEX : 0);
    m_taskbar_data.light_default_style = ini.GetInt(L"task_bar", L"light_default_style", new_taskbar_config ? TASKBAR_VIVID_LIGHT_STYLE_INDEX : TASKBAR_DEFAULT_LIGHT_STYLE_INDEX);

    if (m_win_version.IsWindows8OrLater())
        m_taskbar_data.auto_set_background_color = ini.GetBool(L"task_bar", L"auto_set_background_color", false);
    else
        m_taskbar_data.auto_set_background_color = false;

    m_taskbar_data.item_order.Init();
    // First run: CPU, GPU, RAM, mainboard, then network (the modern groups follow this order)
    {
        std::wstring order = ini.GetString(L"task_bar", L"item_order", first_run_config ? L"11,2,5,4,6,3,8,0,1,7,9,10,12" : L"");
        //item_order indexes the built-in items, then the plugin items. 1.0.1 added the video memory item as the last
        //built-in one: in an older list every plugin index moves up by one, and video memory goes after GPU usage.
        if (ini.GetInt(L"task_bar", L"item_order_version", 1) < 2 && !order.empty())
        {
            const int vram_index = static_cast<int>(AllDisplayItems.size()) - 1;
            const int gpu_index = static_cast<int>(std::distance(AllDisplayItems.begin(), AllDisplayItems.find(TDI_GPU_USAGE)));
            std::vector<std::wstring> parts;
            CCommon::StringSplit(order, L',', parts);
            std::wstring migrated;
            for (const auto& part : parts)
            {
                int index = _wtoi(part.c_str());
                if (index >= vram_index)
                    index++;
                migrated += std::to_wstring(index) + L",";
                if (index == gpu_index)
                    migrated += std::to_wstring(vram_index) + L",";
            }
            if (!migrated.empty())
                migrated.pop_back();
            order = migrated;
        }
        m_taskbar_data.item_order.FromString(order);
    }
    m_taskbar_data.plugin_display_item.FromString(ini.GetString(L"task_bar", L"plugin_display_item", L""));
    m_taskbar_data.auto_save_taskbar_color_settings_to_preset = ini.GetBool(L"task_bar", L"auto_save_taskbar_color_settings_to_preset", true);

    m_taskbar_data.show_netspeed_figure = ini.GetBool(L"task_bar", L"show_netspeed_figure", !new_taskbar_config);    //new configs show the sparkline instead
    m_taskbar_data.netspeed_figure_max_value = ini.GetInt(L"task_bar", L"netspeed_figure_max_value", 10);
    m_taskbar_data.netspeed_figure_max_value_unit = ini.GetInt(L"task_bar", L"netspeed_figure_max_value_unit", 1);
    m_taskbar_data.graph_color_following_system = ini.GetBool(L"task_bar", L"graph_color_following_system", true);
    m_taskbar_data.rounded_usage_bar = ini.GetBool(L"task_bar", L"rounded_usage_bar", new_taskbar_config);
    m_taskbar_data.show_net_sparkline = ini.GetBool(L"task_bar", L"show_net_sparkline", new_taskbar_config);
    //Existing configs keep the classic layout; new configs start with the "Rings" style
    m_taskbar_data.taskbar_style = ini.GetInt(L"task_bar", L"taskbar_style", new_taskbar_config ? TASKBAR_STYLE_RINGS : TASKBAR_STYLE_CLASSIC);
    if (m_taskbar_data.taskbar_style < TASKBAR_STYLE_CLASSIC || m_taskbar_data.taskbar_style >= TASKBAR_STYLE_COUNT)
        m_taskbar_data.taskbar_style = TASKBAR_STYLE_CLASSIC;
    m_taskbar_data.net_ring_full_scale = _wcstoui64(ini.GetString(L"task_bar", L"net_ring_full_scale", L"0").c_str(), nullptr, 10);
    m_taskbar_data.click_details = ini.GetBool(L"task_bar", L"click_details", true);
    m_taskbar_data.laptop_mode = ini.GetBool(L"task_bar", L"laptop_mode", false);
    m_taskbar_data.laptop_items = static_cast<unsigned int>(ini.GetInt(L"task_bar", L"laptop_items", TaskBarSettingData::LAPTOP_ITEM_DEFAULT)) & TaskBarSettingData::LAPTOP_ITEM_ALL;
    if (m_taskbar_data.laptop_items == 0)
        m_taskbar_data.laptop_items = TaskBarSettingData::LAPTOP_ITEM_NET;

    if (CTaskBarDlgDrawCommonSupport::CheckSupport())
        m_taskbar_data.disable_d2d = ini.GetBool(L"task_bar", L"disable_d2d", !m_win_version.IsWindows10OrLater());     //Direct2D by default on Windows 10/11
    else
        m_taskbar_data.disable_d2d = true;
    m_taskbar_data.enable_colorful_emoji = ini.GetBool(L"task_bar", L"enable_colorful_emoji", true);
    m_taskbar_data.follow_high_contrast = ini.GetBool(L"task_bar", L"follow_high_contrast", true);
    //A modern style picked in the settings app (or kept from 1.0.0) must not be blocked by GDI / opaque-background
    //settings carried over from TrafficMonitor (saved with the next SaveConfig)
    m_taskbar_data.UnblockModernStyle(CTaskBarDlgDrawCommonSupport::CheckSupport());

    //其他设置
    //m_cfg_data.m_show_internet_ip = ini.GetBool(L"connection_details", L"show_internet_ip", false);
    m_cfg_data.m_use_log_scale = ini.GetBool(_T("histroy_traffic"), _T("use_log_scale"), true);
    m_cfg_data.m_sunday_first = ini.GetBool(_T("histroy_traffic"), _T("sunday_first"), true);
    m_cfg_data.m_view_type = static_cast<HistoryTrafficViewType>(ini.GetInt(_T("histroy_traffic"), _T("view_type"), static_cast<int>(HistoryTrafficViewType::HV_DAY)));

    m_notify_interval = ini.GetInt(_T("other"), _T("notify_interval"), 60);
    m_exit_when_start_by_restart_manager = ini.GetBool(_T("other"), _T("exit_when_start_by_restart_manager"), true);
    m_debug_log = ini.GetBool(_T("other"), _T("debug_log"), false);
    //由于Win7系统中设置任务栏窗口透明色会导致任务栏窗口不可见，因此默认在Win7中禁用透明色的设定
    m_taksbar_transparent_color_enable = ini.GetBool(L"other", L"taksbar_transparent_color_enable", !m_win_version.IsWindows7());
    m_last_light_mode = ini.GetBool(L"other", L"last_light_mode", CWindowsSettingHelper::IsWindows10LightTheme());
    m_show_mouse_panetrate_tip = ini.GetBool(L"other", L"show_mouse_panetrate_tip", true);
    m_show_dot_net_notinstalled_tip = ini.GetBool(L"other", L"show_dot_net_notinstalled_tip", true);

    //CheckIT ring model ([rings]) and the temperature unit ([general] temperature_unit), see CheckitRings.h
    CRingEngine::Instance().Load(ini);
    //The CSV log of readings ([logging]), see ReadingsLog.h
    CReadingsLogger::Instance().Load(ini);
    CDetailFlyout::LoadSettings(ini);
    CCheckitMenu::LoadSettings(ini);
}

void CTrafficMonitorApp::SaveConfig()
{
    CSettingsHelper ini;

    //常规设置
    ini.WriteBool(_T("general"), _T("check_update_when_start"), m_general_data.check_update_when_start);
    //ini.WriteBool(_T("general"), _T("allow_skin_cover_font"), m_general_data.allow_skin_cover_font);
    //ini.WriteBool(_T("general"), _T("allow_skin_cover_text"), m_general_data.allow_skin_cover_text);
    ini.WriteString(_T("general"), _T("language"), m_general_data.language.toConfigString());
    ini.WriteInt(L"general", L"update_source", m_general_data.update_source);
    ini.WriteBool(L"general", L"show_all_interface", m_general_data.show_all_interface);
    ini.WriteInt(L"general", L"cpu_usage_acquire_method", m_general_data.cpu_usage_acquire_method);
    ini.WriteInt(L"general", L"monitor_time_span", m_general_data.monitor_time_span);
    ini.WriteInt(L"general", L"time_format", m_general_data.time_format);
    ini.WriteString(L"general", L"hard_disk_name", m_general_data.hard_disk_name);
    ini.WriteString(L"general", L"cpu_core_name", m_general_data.cpu_core_name);
    ini.WriteInt(L"general", L"hardware_monitor_item", m_general_data.hardware_monitor_item);
    ini.WriteStringList(L"general", L"connections_hide", m_general_data.connections_hide.ToVector());
    ini.WriteBool(L"network", L"track_app_usage", m_general_data.track_app_usage);
    ini.WriteBool(L"wireless", L"bluetooth", m_general_data.wireless_bluetooth);
    ini.WriteBool(L"wireless", L"wifi", m_general_data.wireless_wifi);
    ini.WriteBool(L"wireless", L"lan_devices", m_general_data.wireless_lan);

    //主窗口设置
    ini.WriteInt(L"config", L"transparency", m_cfg_data.m_transparency);
    ini.WriteBool(L"config", L"always_on_top", m_main_wnd_data.m_always_on_top);
    ini.WriteBool(L"config", L"lock_window_pos", m_main_wnd_data.m_lock_window_pos);
    ini.WriteBool(L"config", L"show_notify_icon", m_general_data.show_notify_icon);
    ini.WriteBool(L"config", L"show_cpu_memory", m_cfg_data.m_show_more_info);
    ini.WriteBool(L"config", L"mouse_penetrate", m_main_wnd_data.m_mouse_penetrate);
    ini.WriteBool(L"config", L"show_task_bar_wnd", m_cfg_data.m_show_task_bar_wnd);
    ini.WriteInt(L"config", L"position_x", m_cfg_data.m_position_x);
    ini.WriteInt(L"config", L"position_y", m_cfg_data.m_position_y);
    ini.WriteBool(L"connection", L"auto_select", m_cfg_data.m_auto_select);
    ini.WriteBool(L"connection", L"select_all", m_cfg_data.m_select_all);
    //ini.SaveMainWndColors(L"config", L"text_color", m_main_wnd_data.text_colors);
    //ini.WriteBool(_T("config"), _T("specify_each_item_color"), m_main_wnd_data.specify_each_item_color);
    ini.WriteInt(L"config", L"hide_main_window", m_cfg_data.m_hide_main_window);
    ini.WriteString(L"connection", L"connection_name", CCommon::StrToUnicode(m_cfg_data.m_connection_name.c_str()));
    ini.WriteString(_T("config"), _T("skin_selected"), m_cfg_data.m_skin_name.c_str());

    ini.WriteBool(L"skins", L"skin_auto_adapt", m_cfg_data.skin_auto_adapt);
    ini.WriteString(L"skins", L"skin_name_dark_mode", m_cfg_data.skin_name_dark_mode);
    ini.WriteString(L"skins", L"skin_name_light_mode", m_cfg_data.skin_name_light_mode);

    ini.WriteInt(L"config", L"notify_icon_selected", m_cfg_data.m_notify_icon_selected);
    ini.WriteBool(L"config", L"notify_icon_auto_adapt", m_cfg_data.m_notify_icon_auto_adapt);

    //ini.SaveFontData(L"config", m_main_wnd_data.font);

    ini.WriteBool(L"config", L"swap_up_down", m_main_wnd_data.swap_up_down);
    ini.WriteBool(L"config", L"hide_main_wnd_when_fullscreen", m_main_wnd_data.hide_main_wnd_when_fullscreen);

    //ini.SaveDisplayStr(L"config", m_main_wnd_data.disp_str);
    //ini.SavePluginDisplayStr(L"plugin_display_str_main_window", m_main_wnd_data.disp_str);

    ini.WriteBool(L"config", L"speed_short_mode", m_main_wnd_data.speed_short_mode);
    ini.WriteBool(L"config", L"separate_value_unit_with_space", m_main_wnd_data.separate_value_unit_with_space);
    ini.WriteBool(L"config", L"show_tool_tip", m_main_wnd_data.show_tool_tip);
    ini.WriteInt(L"config", L"memory_display", static_cast<int>(m_main_wnd_data.memory_display));
    ini.WriteBool(L"config", L"unit_byte", m_main_wnd_data.unit_byte);
    ini.WriteInt(L"config", L"speed_unit", static_cast<int>(m_main_wnd_data.speed_unit));
    ini.WriteBool(L"config", L"hide_unit", m_main_wnd_data.hide_unit);
    ini.WriteBool(L"config", L"hide_percent", m_main_wnd_data.hide_percent);
    ini.WriteInt(L"config", L"double_click_action", static_cast<int>(m_main_wnd_data.double_click_action));
    ini.WriteString(L"config", L"double_click_exe", m_main_wnd_data.double_click_exe);

    ini.WriteInt(L"config", L"alow_out_of_border", m_main_wnd_data.m_alow_out_of_border);

    ini.WriteBool(L"notify_tip", L"traffic_tip_enable", m_general_data.traffic_tip_enable);
    ini.WriteInt(L"notify_tip", L"traffic_tip_value", m_general_data.traffic_tip_value);
    ini.WriteInt(L"notify_tip", L"traffic_tip_unit", m_general_data.traffic_tip_unit);
    ini.WriteBool(L"notify_tip", L"memory_usage_tip_enable", m_general_data.memory_usage_tip.enable);
    ini.WriteInt(L"notify_tip", L"memory_tip_value", m_general_data.memory_usage_tip.tip_value);
    ini.WriteBool(L"notify_tip", L"device_battery_tip_enable", m_general_data.device_battery_tip.enable);
    ini.WriteInt(L"notify_tip", L"device_battery_tip_value", m_general_data.device_battery_tip.tip_value);
    ini.WriteBool(L"notify_tip", L"cpu_temperature_tip_enable", m_general_data.cpu_temp_tip.enable);
    ini.WriteInt(L"notify_tip", L"cpu_temperature_tip_value", m_general_data.cpu_temp_tip.tip_value);
    ini.WriteBool(L"notify_tip", L"gpu_temperature_tip_enable", m_general_data.gpu_temp_tip.enable);
    ini.WriteInt(L"notify_tip", L"gpu_temperature_tip_value", m_general_data.gpu_temp_tip.tip_value);
    ini.WriteBool(L"notify_tip", L"hdd_temperature_tip_enable", m_general_data.hdd_temp_tip.enable);
    ini.WriteInt(L"notify_tip", L"hdd_temperature_tip_value", m_general_data.hdd_temp_tip.tip_value);
    ini.WriteBool(L"notify_tip", L"mainboard_temperature_tip_enable", m_general_data.mainboard_temp_tip.enable);
    ini.WriteInt(L"notify_tip", L"mainboard_temperature_tip_value", m_general_data.mainboard_temp_tip.tip_value);

    //任务栏窗口设置
    ini.WriteInt(L"task_bar", L"task_bar_back_color", m_taskbar_data.back_color);
    ini.WriteInt(L"task_bar", L"transparent_color", m_taskbar_data.transparent_color);
    ini.WriteInt(L"task_bar", L"status_bar_color", m_taskbar_data.status_bar_color);
    ini.SaveTaskbarWndColors(L"task_bar", L"task_bar_text_color", m_taskbar_data.text_colors);
    ini.WriteBool(L"task_bar", L"specify_each_item_color", m_taskbar_data.specify_each_item_color);
    //ini.WriteBool(L"task_bar", L"task_bar_show_cpu_memory", m_cfg_data.m_tbar_show_cpu_memory);
    ini.WriteInt(L"task_bar", L"tbar_display_item", m_taskbar_data.display_item.ToInt());
    ini.SaveFontData(L"task_bar", m_taskbar_data.font);
    //ini.WriteBool(L"task_bar", L"task_bar_swap_up_down", m_taskbar_data.swap_up_down);
    ini.WriteBool(L"task_bar", L"show_taskbar_wnd_in_secondary_display", m_taskbar_data.show_taskbar_wnd_in_secondary_display);
    ini.WriteInt(L"task_bar", L"secondary_display_index", m_taskbar_data.secondary_display_index);

    ini.SaveDisplayStr(L"task_bar", m_taskbar_data.disp_str);
    ini.SavePluginDisplayStr(L"plugin_display_str_taskbar_window", m_taskbar_data.disp_str);

    ini.WriteBool(L"task_bar", L"task_bar_wnd_on_left", m_taskbar_data.tbar_wnd_on_left);
    ini.WriteBool(L"task_bar", L"task_bar_wnd_snap", m_taskbar_data.tbar_wnd_snap);
    ini.WriteBool(L"task_bar", L"task_bar_speed_short_mode", m_taskbar_data.speed_short_mode);
    ini.WriteBool(L"task_bar", L"unit_byte", m_taskbar_data.unit_byte);
    ini.WriteInt(L"task_bar", L"task_bar_speed_unit", static_cast<int>(m_taskbar_data.speed_unit));
    ini.WriteBool(L"task_bar", L"task_bar_hide_unit", m_taskbar_data.hide_unit);
    ini.WriteBool(L"task_bar", L"task_bar_hide_percent", m_taskbar_data.hide_percent);
    ini.WriteBool(L"task_bar", L"value_right_align", m_taskbar_data.value_right_align);
    ini.WriteBool(L"task_bar", L"horizontal_arrange", m_taskbar_data.horizontal_arrange);
    ini.WriteBool(L"task_bar", L"show_status_bar", m_taskbar_data.show_status_bar);
    ini.WriteBool(L"task_bar", L"separate_value_unit_with_space", m_taskbar_data.separate_value_unit_with_space);
    ini.WriteBool(L"task_bar", L"show_tool_tip", m_taskbar_data.show_tool_tip);
    ini.WriteInt(L"task_bar", L"digits_number", m_taskbar_data.digits_number);
    ini.WriteInt(L"task_bar", L"memory_display", static_cast<int>(m_taskbar_data.memory_display));
    ini.WriteInt(L"task_bar", L"double_click_action", static_cast<int>(m_taskbar_data.double_click_action));
    ini.WriteString(L"task_bar", L"double_click_exe", m_taskbar_data.double_click_exe);
    ini.WriteBool(L"task_bar", L"cm_graph_type", m_taskbar_data.cm_graph_type);
    ini.WriteBool(L"task_bar", L"show_graph_dashed_box", m_taskbar_data.show_graph_dashed_box);
    ini.WriteInt(L"task_bar", L"item_space", m_taskbar_data.item_space);
    ini.WriteInt(L"task_bar", L"vertical_margin", m_taskbar_data.vertical_margin);
    ini.WriteInt(L"task_bar", L"window_offset_top", m_taskbar_data.window_offset_top);
    ini.WriteInt(L"task_bar", L"window_offset_left", m_taskbar_data.window_offset_left);
    ini.WriteBool(L"task_bar", L"avoid_overlap_with_widgets", m_taskbar_data.avoid_overlap_with_widgets);
    ini.WriteInt(L"task_bar", L"taskbar_left_space_win11", m_taskbar_data.taskbar_left_space_win11);
    ini.WriteInt(L"task_bar", L"taskbar_right_space_win11", m_taskbar_data.taskbar_right_space_win11);

    ini.WriteBool(L"task_bar", L"auto_adapt_light_theme", m_taskbar_data.auto_adapt_light_theme);
    ini.WriteInt(L"task_bar", L"dark_default_style", m_taskbar_data.dark_default_style);
    ini.WriteInt(L"task_bar", L"light_default_style", m_taskbar_data.light_default_style);
    ini.WriteBool(L"task_bar", L"auto_set_background_color", m_taskbar_data.auto_set_background_color);

    ini.WriteString(L"task_bar", L"item_order", m_taskbar_data.item_order.ToString());
    ini.WriteInt(L"task_bar", L"item_order_version", 2);       //2: with the video memory item (1.0.1)
    ini.WriteString(L"task_bar", L"plugin_display_item", m_taskbar_data.plugin_display_item.ToString());
    ini.WriteBool(L"task_bar", L"auto_save_taskbar_color_settings_to_preset", m_taskbar_data.auto_save_taskbar_color_settings_to_preset);

    ini.WriteBool(L"task_bar", L"show_netspeed_figure", m_taskbar_data.show_netspeed_figure);
    ini.WriteInt(L"task_bar", L"netspeed_figure_max_value", m_taskbar_data.netspeed_figure_max_value);
    ini.WriteInt(L"task_bar", L"netspeed_figure_max_value_unit", m_taskbar_data.netspeed_figure_max_value_unit);
    ini.WriteBool(L"task_bar", L"graph_color_following_system", m_taskbar_data.graph_color_following_system);
    ini.WriteBool(L"task_bar", L"rounded_usage_bar", m_taskbar_data.rounded_usage_bar);
    ini.WriteBool(L"task_bar", L"show_net_sparkline", m_taskbar_data.show_net_sparkline);
    ini.WriteInt(L"task_bar", L"taskbar_style", m_taskbar_data.taskbar_style);
    ini.WriteString(L"task_bar", L"net_ring_full_scale", std::to_wstring(m_taskbar_data.net_ring_full_scale));
    ini.WriteBool(L"task_bar", L"click_details", m_taskbar_data.click_details);
    ini.WriteBool(L"task_bar", L"laptop_mode", m_taskbar_data.laptop_mode);
    ini.WriteInt(L"task_bar", L"laptop_items", static_cast<int>(m_taskbar_data.EffectiveLaptopItems()));

    ini.WriteBool(L"task_bar", L"disable_d2d", m_taskbar_data.disable_d2d);
    ini.WriteBool(L"task_bar", L"enable_colorful_emoji", m_taskbar_data.enable_colorful_emoji);
    ini.WriteBool(L"task_bar", L"follow_high_contrast", m_taskbar_data.follow_high_contrast);

    //其他设置
    //ini.WriteBool(L"connection_details", L"show_internet_ip", m_cfg_data.m_show_internet_ip);
    ini.WriteBool(L"histroy_traffic", L"use_log_scale", m_cfg_data.m_use_log_scale);
    ini.WriteBool(L"histroy_traffic", L"sunday_first", m_cfg_data.m_sunday_first);
    ini.WriteInt(L"histroy_traffic", L"view_type", static_cast<int>(m_cfg_data.m_view_type));

    ini.WriteBool(_T("other"), _T("no_multistart_warning"), m_no_multistart_warning);
    ini.WriteBool(_T("other"), _T("exit_when_start_by_restart_manager"), m_exit_when_start_by_restart_manager);
    ini.WriteBool(_T("other"), _T("debug_log"), m_debug_log);
    ini.WriteInt(_T("other"), _T("notify_interval"), m_notify_interval);
    ini.WriteBool(_T("other"), _T("taksbar_transparent_color_enable"), m_taksbar_transparent_color_enable);
    ini.WriteBool(_T("other"), _T("last_light_mode"), m_last_light_mode);
    ini.WriteBool(_T("other"), _T("show_mouse_panetrate_tip"), m_show_mouse_panetrate_tip);
    ini.WriteBool(_T("other"), _T("show_dot_net_notinstalled_tip"), m_show_dot_net_notinstalled_tip);

    ini.WriteString(L"config", L"plugin_disabled", m_cfg_data.plugin_disabled.ToString());

    ini.WriteString(L"app", L"version", VERSION);

    //CheckIT ring model ([rings]) and the temperature unit ([general] temperature_unit), see CheckitRings.h
    CRingEngine::Instance().SaveTo(ini);
    //The CSV log of readings ([logging]), see ReadingsLog.h
    CReadingsLogger::Instance().SaveTo(ini);
    CDetailFlyout::SaveSettings(ini);
    CCheckitMenu::SaveSettings(ini);

    //检查是否保存成功
    if (!ini.Save())
    {
        if (m_cannot_save_config_warning)
        {
            CString info = CCommon::LoadText(IDS_CONNOT_SAVE_CONFIG_WARNING);
            info.Replace(_T("<%file_path%>"), m_config_path.c_str());
            CheckitAfxMessageBox(info, MB_OK | MB_ICONWARNING);
        }
        m_cannot_save_config_warning = false;
        return;
    }
}

void CTrafficMonitorApp::LoadPluginDisabledSettings()
{
    CIniHelper ini{ m_config_path };
    m_cfg_data.plugin_disabled.FromString(ini.GetString(L"config", L"plugin_disabled", L""));
}

void CTrafficMonitorApp::MigrateFromTrafficMonitor()
{
    //CheckIT keeps its own settings in %AppData%\CheckIT, so it never shares files with a TrafficMonitor that is
    //installed on the same computer. On the first run (no config.ini there yet) it takes over the settings and the
    //traffic history that TrafficMonitor saved in %AppData%\TrafficMonitor. The files are copied, never moved, so
    //TrafficMonitor keeps working, and a marker file makes sure this happens only once.
    //Must be called before LoadGlobalConfig(): with no global_cfg.ini, a config.ini in AppData selects AppData mode.
    if (m_appdata_dir.size() < 2)
        return;
    const wstring marker_path{ m_appdata_dir + L"migration.ini" };
    if (CCommon::FileExist((m_appdata_dir + L"config.ini").c_str()) || CCommon::FileExist(marker_path.c_str()))
        return;

    //A portable CheckIT (global_cfg.ini next to the exe says so) keeps its settings next to the exe: nothing to do
    const wstring global_cfg_path{ m_module_dir + L"global_cfg.ini" };
    if (CCommon::FileExist(global_cfg_path.c_str()))
    {
        CIniHelper global_ini{ global_cfg_path };
        if (global_ini.GetBool(L"config", L"portable_mode", false))
            return;
    }

    //m_appdata_dir is "<AppData>\CheckIT\"; TrafficMonitor's folder is its sibling
    wstring old_dir{ m_appdata_dir.substr(0, m_appdata_dir.size() - 1) };
    const size_t index = old_dir.rfind(L'\\');
    if (index == wstring::npos)
        return;
    old_dir = old_dir.substr(0, index + 1) + L"TrafficMonitor\\";

    bool copied{ false };
    for (const wchar_t* file_name : { L"config.ini", L"history_traffic.dat" })
    {
        const wstring src{ old_dir + file_name };
        if (CCommon::FileExist(src.c_str()) && ::CopyFileW(src.c_str(), (m_appdata_dir + file_name).c_str(), TRUE))
            copied = true;
    }

    if (copied)
    {
        CIniHelper marker{ marker_path };
        marker.WriteString(L"migration", L"copied_from", old_dir);
        marker.Save();
    }
}

void CTrafficMonitorApp::LoadGlobalConfig()
{
    bool portable_mode_default{ false };
    wstring global_cfg_path{ m_module_dir + L"global_cfg.ini" };
    if (!CCommon::FileExist(global_cfg_path.c_str()))       //如果global_cfg.ini不存在，则根据AppData/Roaming/CheckIT目录下是否存在config.ini来判断配置文件的保存位置
    {
        portable_mode_default = !CCommon::FileExist((m_appdata_dir + L"config.ini").c_str());
    }

    CIniHelper ini{ global_cfg_path };
    m_general_data.portable_mode = ini.GetBool(L"config", L"portable_mode", portable_mode_default);

    //执行一次保存操作，以检查当前目录是否有写入权限
    m_module_dir_writable = ini.Save();

    if (m_module_dir.find(CCommon::GetTemplateDir()) != wstring::npos)      //如果当前路径是在Temp目录下，则强制将数据保存到Appdata
    {
        m_module_dir_writable = false;
    }

    if (!m_module_dir_writable)              //如果当前目录没有写入权限，则设置配置保存到AppData目录
    {
        m_general_data.portable_mode = false;
    }
}

void CTrafficMonitorApp::SaveGlobalConfig()
{
    CIniHelper ini{ m_module_dir + L"global_cfg.ini" };
    ini.WriteBool(L"config", L"portable_mode", m_general_data.portable_mode);

    //检查是否保存成功
    if (!ini.Save())
    {
        //if (m_cannot_save_global_config_warning)
        //{
        //    CString info;
        //    info.LoadString(IDS_CONNOT_SAVE_CONFIG_WARNING);
        //    info.Replace(_T("<%file_path%>"), m_module_dir.c_str());
        //    AfxMessageBox(info, MB_ICONWARNING);
        //}
        //m_cannot_save_global_config_warning = false;
        //return;
    }
}

int CTrafficMonitorApp::DPI(int pixel)
{
    return m_dpi * pixel / 96;
}

void CTrafficMonitorApp::DPI(CRect& rect)
{
    rect.left = DPI(rect.left);
    rect.right = DPI(rect.right);
    rect.top = DPI(rect.top);
    rect.bottom = DPI(rect.bottom);
}

void CTrafficMonitorApp::DPIFromWindow(CWnd* pWnd)
{
    //Per-monitor DPI aware: the DPI of the monitor the window is on (Windows 10 1607+)
    UINT window_dpi = (pWnd != nullptr ? CDllFunctions::GetWindowDpi(pWnd->GetSafeHwnd()) : 0);
    if (window_dpi != 0)
    {
        m_dpi = static_cast<int>(window_dpi);
        return;
    }
    CWindowDC dc(pWnd);
    HDC hDC = dc.GetSafeHdc();
    m_dpi = GetDeviceCaps(hDC, LOGPIXELSY);
}

void CTrafficMonitorApp::CheckUpdate(bool message)
{
    // CheckIT: the update check is disabled. The update URLs belong to upstream TrafficMonitor, whose release
    // packages are a different product. The automatic check does nothing and the "Check for update" commands
    // are hidden; should a manual check still be requested, it only says that CheckIT does not check online.
    if (CUpdateHelper::IsUpstreamUpdateDisabled())
    {
        if (message)
            CheckitMessageBox(nullptr, CCommon::LoadText(IDS_FORK_UPDATE_DISABLED), MB_OK | MB_ICONINFORMATION);
        return;
    }

    if (m_checking_update)      //如果还在检查更新，则直接返回
        return;
    CFlagLocker update_locker(m_checking_update);
    CWaitCursor wait_cursor;

    wstring version;        //程序版本
    wstring link;           //下载链接
    wstring contents_zh_cn; //更新内容（简体中文）
    wstring contents_en;    //更新内容（English）
    wstring contents_zh_tw; //更新内容（繁体中文）
    CUpdateHelper update_helper;
    update_helper.SetUpdateSource(static_cast<CUpdateHelper::UpdateSource>(m_general_data.update_source));
    if (!update_helper.CheckForUpdate())
    {
        if (message)
            CheckitMessageBox(nullptr, CCommon::LoadText(IDS_CHECK_UPDATE_FAILD), MB_OK | MB_ICONWARNING);
        return;
    }
    version = update_helper.GetVersion();
#ifdef _M_X64
    link = update_helper.GetLink64();
#elif defined _M_ARM64EC
    link = update_helper.GetLinkArm64ec();
#else
    link = update_helper.GetLink();
#endif
    contents_zh_cn = update_helper.GetContentsZhCn();
    contents_en = update_helper.GetContentsEn();
    contents_zh_tw = update_helper.GetContentsZhTw();
    if (version.empty() || link.empty())
    {
        if (message)
        {
            CString info = CCommon::LoadText(IDS_CHECK_UPDATE_ERROR);
            info += _T("\r\nrow_data=");
            info += std::to_wstring(update_helper.IsRowData()).c_str();

            CheckitMessageBox(nullptr, info, MB_OK | MB_ICONWARNING);
        }
        return;
    }
    if (version > VERSION)      //如果服务器上的版本大于本地版本
    {
        CString info;
        //根据语言设置选择对应语言版本的更新内容
        wstring language_tag = m_str_table.GetLanguageInfo().bcp_47;
        wstring contents_lan;
        if (language_tag == L"zh-CN")
            contents_lan = contents_zh_cn;
        else if (language_tag == L"zh-TW")
            contents_lan = contents_zh_tw;
        else
            contents_lan = contents_en;
        if (contents_lan.empty())
            info.Format(CCommon::LoadText(IDS_UPDATE_AVLIABLE), version.c_str());
        else
            info.Format(CCommon::LoadText(IDS_UPDATE_AVLIABLE2), version.c_str(), contents_lan.c_str());

        if (CheckitMessageBox(nullptr, info, MB_YESNO | MB_ICONQUESTION) == IDYES)
        {
            ShellExecute(NULL, _T("open"), link.c_str(), NULL, NULL, SW_SHOW);      //转到下载链接
        }
    }
    else
    {
        if (message)
            CheckitMessageBox(nullptr, CCommon::LoadText(IDS_ALREADY_UPDATED), MB_OK | MB_ICONINFORMATION);
    }
}

void CTrafficMonitorApp::CheckUpdateInThread(bool message)
{
    AfxBeginThread(CheckUpdateThreadFunc, (LPVOID)message);
}

UINT CTrafficMonitorApp::CheckUpdateThreadFunc(LPVOID lpParam)
{
    CCommon::SetThreadLanguage(theApp.m_general_data.language.language_id);     //设置线程语言
#ifndef _DEBUG      //DEBUG下不在启动时检查更新
    theApp.CheckUpdate(lpParam);        //检查更新
#endif
    //检测插件更新
    if (!theApp.m_plugins.GetPlugins().empty())
    {
        theApp.m_plugin_update.CheckForUpdate();
    }
    return 0;
}

#ifndef WITHOUT_TEMPERATURE
namespace
{
    constexpr UINT WM_SHOW_PAWNIO_TIP = WM_APP + 0x50;
    constexpr UINT_PTR PAWNIO_DEFER_TIMER_ID = 1;
    HWND s_hPawnIoNotifyWnd = NULL;

}

//LibreHardwareMonitor 0.9.5+ needs the separately installed PawnIO driver for CPU and mainboard
//temperatures (CheckIT never installs drivers). Instead of silently showing no values,
//write a log line and tell the user how to fix it (the message box has a "don't show again" box).
static void ShowPawnIODriverTip()
{
    if (!theApp.m_general_data.IsHardwareEnable(HI_CPU) && !theApp.m_general_data.IsHardwareEnable(HI_MBD))
        return;
    const wchar_t* text_id{};
    const wchar_t* log_text{};
    switch (OpenHardwareMonitorApi::GetDriverStatus())
    {
    case OpenHardwareMonitorApi::DriverStatus::NotInstalled:
        text_id = IDS_PAWNIO_NOT_INSTALLED;
        log_text = L"LibreHardwareMonitor: CPU and mainboard temperatures need the PawnIO driver (https://pawnio.eu), which is not installed.";
        break;
    case OpenHardwareMonitorApi::DriverStatus::NotAccessible:
        text_id = IDS_PAWNIO_NOT_ACCESSIBLE;
        log_text = L"LibreHardwareMonitor: the PawnIO driver is installed but could not be opened (not elevated, or the driver is not running). CPU and mainboard temperatures are unavailable.";
        break;
    default:
        return;
    }
    CCommon::WriteLog(log_text, theApp.m_log_path.c_str());

    // Prefer an active visible top-level CheckIT dialog (such as Options) as owner so the prompt never opens behind it
    HWND hOwner = NULL;
    HWND hMain = (theApp.m_pMainWnd != nullptr) ? theApp.m_pMainWnd->GetSafeHwnd() : NULL;
    HWND hActive = ::GetActiveWindow();
    if (hActive != NULL && ::IsWindowVisible(hActive) && hActive != hMain && (::GetWindowLongPtrW(hActive, GWL_STYLE) & WS_CHILD) == 0)
        hOwner = hActive;

    //(Fluent dialog: without an owner it gets its own taskbar button; MB_SETFOREGROUND keeps it above the topmost windows)
    CheckitMessageBoxCheck(hOwner, APP_NAME, CCommon::LoadText(text_id).GetString(), MB_OK | MB_ICONWARNING | MB_SETFOREGROUND, IDOK, L"{1FE50BAB-0CCB-4B15-9A8B-BB77E9A66D8E}");
}

static LRESULT CALLBACK PawnIoNotifyWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_SHOW_PAWNIO_TIP)
    {
        // At startup the main floating window is shown on FIRST_SHOW_TIMER (~200 ms); wait briefly if it is still hidden
        HWND hMain = (theApp.m_pMainWnd != nullptr) ? theApp.m_pMainWnd->GetSafeHwnd() : NULL;
        HWND hActive = ::GetActiveWindow();
        const bool dialog_active = (hActive != NULL && ::IsWindowVisible(hActive) && hActive != hMain);
        if (!dialog_active && !theApp.m_cfg_data.m_hide_main_window && (hMain == NULL || !::IsWindowVisible(hMain)))
        {
            ::SetTimer(hWnd, PAWNIO_DEFER_TIMER_ID, 300, nullptr);
            return 0;
        }
        ShowPawnIODriverTip();
        return 0;
    }
    if (uMsg == WM_TIMER && wParam == PAWNIO_DEFER_TIMER_ID)
    {
        ::KillTimer(hWnd, PAWNIO_DEFER_TIMER_ID);
        ShowPawnIODriverTip();
        return 0;
    }
    return ::DefWindowProcW(hWnd, uMsg, wParam, lParam);
}
#endif

UINT CTrafficMonitorApp::InitOpenHardwareMonitorLibThreadFunc(LPVOID lpParam)
{
#ifndef WITHOUT_TEMPERATURE
    CSingleLock sync(&theApp.m_minitor_lib_critical, TRUE);
    theApp.m_pMonitor = OpenHardwareMonitorApi::CreateInstance();
    if (theApp.m_pMonitor == nullptr)
    {
        CheckitMessageBox(nullptr, OpenHardwareMonitorApi::GetErrorMessage().c_str(), MB_ICONERROR | MB_OK | MB_SETFOREGROUND);
    }
    //设置硬件监控的启用状态
    theApp.UpdateOpenHardwareMonitorEnableState();
    //Release the lock before a modal message box, so the monitoring timer is not blocked
    sync.Unlock();
    if (theApp.m_pMonitor != nullptr)
    {
        if (s_hPawnIoNotifyWnd != NULL && ::IsWindow(s_hPawnIoNotifyWnd))
            ::PostMessageW(s_hPawnIoNotifyWnd, WM_SHOW_PAWNIO_TIP, 0, 0);
        else
            ShowPawnIODriverTip();
    }
#endif
    return 0;
}

bool  CTrafficMonitorApp::SetAutoRun(bool auto_run, bool task_scheduler)
{
    if (task_scheduler)
    {
        //使用任务计划的方式设置开机自启动
        return SetAutoRunByTaskScheduler(auto_run);
    }
    else
    {
        //使用添加注册表项的方式实现开机自启动
        return SetAutoRunByRegistry(auto_run);
    }
}

bool CTrafficMonitorApp::GetAutoRun(wstring* auto_run_path, bool task_scheduler)
{
    if (auto_run_path != nullptr)
        auto_run_path->clear();

    if (task_scheduler)
    {
        //使用任务计划的方式实现开机自启动
        return is_auto_start_task_active_for_this_user(auto_run_path);
    }
    else
    {
        //使用添加注册表项的方式实现开机自启动
        CRegKey key;
        if (key.Open(HKEY_CURRENT_USER, _T("Software\\Microsoft\\Windows\\CurrentVersion\\Run")) != ERROR_SUCCESS)
        {
            //打开注册表“Software\\Microsoft\\Windows\\CurrentVersion\\Run”失败，则返回false
            return false;
        }
        wchar_t buff[256];
        ULONG size{ 256 };
        if (key.QueryStringValue(APP_NAME, buff, &size) == ERROR_SUCCESS)       //如果找到了“CheckIT”键
        {
            if (auto_run_path != nullptr)
            {
                //保存路径
                *auto_run_path = buff;
                //去掉前后的引号
                if (!auto_run_path->empty() && auto_run_path->front() == L'\"')
                    *auto_run_path = auto_run_path->substr(1);
                if (!auto_run_path->empty() && auto_run_path->back() == L'\"')
                    auto_run_path->pop_back();
            }
            return (m_module_path_reg == buff); //如果“CheckIT”的值是当前程序的路径，就返回true，否则返回false
        }
        else
        {
            return false;       //没有找到“CheckIT”键，返回false
        }
    }
}

bool CTrafficMonitorApp::SetAutoRunByRegistry(bool auto_run)
{
    CRegKey key;
    //打开注册表项
    if (key.Open(HKEY_CURRENT_USER, _T("Software\\Microsoft\\Windows\\CurrentVersion\\Run")) != ERROR_SUCCESS)
    {
        CheckitAfxMessageBox(CCommon::LoadText(IDS_AUTORUN_FAILED_NO_KEY), MB_OK | MB_ICONWARNING);
        return false;
    }
    if (auto_run)       //写入注册表项
    {
        //通过注册表设置开机自启动项时删除计划任务中的自启动项
        SetAutoRunByTaskScheduler(false);

        if (key.SetStringValue(APP_NAME, m_module_path_reg.c_str()) != ERROR_SUCCESS)
        {
            CheckitAfxMessageBox(CCommon::LoadText(IDS_AUTORUN_FAILED_NO_ACCESS), MB_OK | MB_ICONWARNING);
            return false;
        }
    }
    else        //删除注册表项
    {
        //删除前先检查注册表项是否存在，如果不存在，则直接返回
        wchar_t buff[256];
        ULONG size{ 256 };
        if (key.QueryStringValue(APP_NAME, buff, &size) != ERROR_SUCCESS)
            return false;
        if (key.DeleteValue(APP_NAME) != ERROR_SUCCESS)
        {
            CheckitAfxMessageBox(CCommon::LoadText(IDS_AUTORUN_DELETE_FAILED), MB_OK | MB_ICONWARNING);
            return false;
        }
    }
    return true;
}

bool CTrafficMonitorApp::SetAutoRunByTaskScheduler(bool auto_run)
{
    bool succeed = delete_auto_start_task_for_this_user();     //先删除开机自启动
    if (auto_run)
    {
        //通过计划任务设置开机自启动项时删除注册表中的自启动项
        SetAutoRunByRegistry(false);

        //The full version requires administrator rights (UACExecutionLevel=RequireAdministrator), so its task must
        //run with the highest privileges; the lite version runs as invoker and must not ask for them
#ifdef WITHOUT_TEMPERATURE
        succeed = create_auto_start_task_for_this_user(false);
#else
        succeed = create_auto_start_task_for_this_user(true);
#endif
    }
    return succeed;
}

CString CTrafficMonitorApp::GetSystemInfoString()
{
    CString info;
    info += _T("System Info:\r\n");

    CString strTmp;
    strTmp.Format(_T("Windows Version: %d.%d build %d"), m_win_version.GetMajorVersion(),
        m_win_version.GetMinorVersion(), m_win_version.GetBuildNumber());
    info += strTmp;

    if (m_win_version.IsWine())
        info += _T(" (Wine)");

    info += _T("\r\n");

    strTmp.Format(_T("DPI: %d"), m_dpi);
    info += strTmp;
    info += _T("\r\n");

    info += _T("Version: ");
    info += VERSION;
    info += _T(" ");
#ifdef _M_X64
    info += _T("x64");
#elif defined _M_ARM64EC
    info += _T("Arm64EC");
#else
    info += _T("x86");
#endif

#ifdef WITHOUT_TEMPERATURE
    info += _T(" (Lite)");
#endif

    info += _T("\r\nLast compiled date: ");
    info += CCommon::GetLastCompileTime();

    return info;
}


void CTrafficMonitorApp::InitMenuResourse()
{
    //The context menus are built in code (CheckitMenu.h); IDR_MENU1 / IDR_TASK_BAR_MENU are no longer loaded
    CCheckitMenu::Build(m_main_menu, CheckitMenuKind::Main);
    CCheckitMenu::Build(m_main_menu_plugin, CheckitMenuKind::Main);
    CCheckitMenu::Build(m_taskbar_menu, CheckitMenuKind::Taskbar);
    CCheckitMenu::Build(m_taskbar_menu_plugin, CheckitMenuKind::Taskbar);

    //为插件菜单添加额外项目
    m_main_menu_plugin_sub_menu.CreatePopupMenu();
    m_main_menu_plugin_sub_menu.AppendMenu(MF_STRING | MF_ENABLED, ID_PLUGIN_OPTIONS, CCommon::LoadText(IDS_PLUGIN_OPTIONS, _T("...")));
    m_main_menu_plugin_sub_menu.AppendMenu(MF_STRING | MF_ENABLED, ID_PLUGIN_DETAIL, CCommon::LoadText(IDS_PLUGIN_INFO, _T("...")));
    CMenuIcon::AddIconToMenuItem(m_main_menu_plugin_sub_menu.GetSafeHmenu(), ID_PLUGIN_OPTIONS, FALSE, GetMenuIcon(IDI_SETTINGS));
    CMenuIcon::AddIconToMenuItem(m_main_menu_plugin_sub_menu.GetSafeHmenu(), ID_PLUGIN_DETAIL, FALSE, GetMenuIcon(IDI_INFO));
    //CheckIT ships no plugins: the plugin's own popup is no longer appended to the context menus (the sub menu is
    //still built and kept up to date by UpdatePluginMenu, so nothing that refers to it breaks)

    m_taskbar_menu_plugin_sub_menu.CreatePopupMenu();
    m_taskbar_menu_plugin_sub_menu.AppendMenu(MF_STRING | MF_ENABLED, ID_PLUGIN_OPTIONS_TASKBAR, CCommon::LoadText(IDS_PLUGIN_OPTIONS, _T("...")));
    m_taskbar_menu_plugin_sub_menu.AppendMenu(MF_STRING | MF_ENABLED, ID_PLUGIN_DETAIL_TASKBAR, CCommon::LoadText(IDS_PLUGIN_INFO, _T("...")));
    CMenuIcon::AddIconToMenuItem(m_taskbar_menu_plugin_sub_menu.GetSafeHmenu(), ID_PLUGIN_OPTIONS_TASKBAR, FALSE, GetMenuIcon(IDI_SETTINGS));
    CMenuIcon::AddIconToMenuItem(m_taskbar_menu_plugin_sub_menu.GetSafeHmenu(), ID_PLUGIN_DETAIL_TASKBAR, FALSE, GetMenuIcon(IDI_INFO));

    //The menu items' icons are Segoe Fluent Icons glyphs drawn by CCheckitMenu (no bitmaps: the old position based
    //icons no longer apply). The plugin popup's own icon (CMenuIcon) is still drawn.

#ifdef _DEBUG
    m_main_menu.GetSubMenu(0)->AppendMenu(MF_BYCOMMAND, ID_CMD_TEST, _T("Test Command"));
#endif
}

HICON CTrafficMonitorApp::GetMenuIcon(UINT id)
{
    auto iter = m_menu_icons.find(id);
    if (iter != m_menu_icons.end())
    {
        return iter->second;
    }
    else
    {
        HICON hIcon = CCommon::LoadIconResource(id, DPI(16));
        m_menu_icons[id] = hIcon;
        return hIcon;
    }
}

int CTrafficMonitorApp::CheckitNotifyIcon(int index)
{
    switch (index)
    {
    case 1: return 0;       //pulse (white) -> CheckIT (white)
    case 2: return 3;       //pulse (blue) -> the app icon
    case 5: return 4;       //pulse (black) -> CheckIT (black)
    case 0: case 3: case 4: return index;
    default: return 0;
    }
}

void CTrafficMonitorApp::AutoSelectNotifyIcon()
{
    m_cfg_data.m_notify_icon_selected = CheckitNotifyIcon(m_cfg_data.m_notify_icon_selected);
    if (m_win_version.GetMajorVersion() >= 10)
    {
        bool light_mode = CWindowsSettingHelper::IsWindows10LightTheme();
        if (light_mode)     //浅色模式下，如果图标是白色，则改成黑色
        {
            if (m_cfg_data.m_notify_icon_selected == 0)
                m_cfg_data.m_notify_icon_selected = 4;
        }
        else     //深色模式下，如果图标是黑色，则改成白色
        {
            if (m_cfg_data.m_notify_icon_selected == 4)
                m_cfg_data.m_notify_icon_selected = 0;
        }
    }
}

// 唯一的一个 CTrafficMonitorApp 对象

CTrafficMonitorApp theApp;


// CTrafficMonitorApp 初始化

BOOL CTrafficMonitorApp::InitInstance()
{
    //Initialize OLE/COM as a single-threaded apartment on the UI thread (needed by the shell file dialogs,
    //drag and drop, clipboard and accessibility), and create the WIC factory
    CWICFactory::Initialize();

    //替换掉对话框程序的默认类名
    WNDCLASS wc;
    ::GetClassInfo(AfxGetInstanceHandle(), _T("#32770"), &wc);       //MFC默认的所有对话框的类名为#32770
    wc.lpszClassName = APP_CLASS_NAME;      //将对话框的类名修改为新类名
    AfxRegisterClass(&wc);

    //设置配置文件的路径
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    m_module_path = path;
    if (m_module_path.find(L' ') != wstring::npos)
    {
        //如果路径中有空格，则在程序路径前后添加双引号
        m_module_path_reg = L'\"';
        m_module_path_reg += m_module_path;
        m_module_path_reg += L'\"';
    }
    else
    {
        m_module_path_reg = m_module_path;
    }
    m_module_dir = CCommon::GetModuleDir();
    m_system_dir = CCommon::GetSystemDir();
    m_appdata_dir = CCommon::GetAppDataConfigDir();

    //Render test: no main window, tray icon, hardware library, single-instance check or settings writes (RenderTest.h)
    {
        std::wstring render_test_dir, render_test_config;
        if (CRenderTest::ParseCommandLine(render_test_dir, render_test_config) || CSettingsRender::ParseCommandLine(render_test_dir, render_test_config))
        {
            m_render_test = true;
            m_render_test_exit_code = RunRenderTest(render_test_dir, render_test_config, false);
            return FALSE;       //ExitInstance returns the exit code
        }
        if (CRenderTest::ParseHistoryCommandLine(render_test_dir, render_test_config))
        {
            m_render_test = true;
            m_render_test_exit_code = RunRenderTest(render_test_dir, render_test_config, true);
            return FALSE;
        }
        if (CRenderTest::ParseStylePreviewsCommandLine(render_test_dir, render_test_config))
        {
            m_render_test = true;       //the render test's start-up: settings read, never written
            m_render_test_exit_code = RunRenderTest(render_test_dir, render_test_config, false);
            return FALSE;
        }
    }
    //Detail dump (hidden diagnostic switch): the flyout data of this PC into a text file, no UI (DetailDump.h)
    {
        CDetailDump::Options dump_options;
        if (CDetailDump::ParseCommandLine(dump_options))
        {
            m_render_test = true;       //same exit path: no settings writes, the exit code is the dump's
            m_render_test_exit_code = RunDetailDump(dump_options.config_path, [&]() { return CDetailDump::Run(dump_options); });
            return FALSE;
        }
        //Per-application network usage test (NetAppTracker.h): the tracker alone, a report file, no UI
        int netapps_seconds = 0;
        std::wstring netapps_out;
        if (CNetAppTracker::ParseTestCommandLine(netapps_seconds, netapps_out))
        {
            m_render_test = true;       //same exit path: no settings writes, the exit code is the test's
            m_render_test_exit_code = CNetAppTracker::RunTest(netapps_seconds, netapps_out);
            return FALSE;
        }
        std::wstring polish_test_dir;
        if (CPolishRenderTest::ParseCommandLine(polish_test_dir))
        {
            m_render_test = true;
            m_config_dir = m_module_dir;
            m_config_path = m_config_dir + L"config.ini";
            m_skin_path = m_module_dir + L"skins\\";
            LoadLanguageConfig();
            CCommon::SetThreadLanguage(m_general_data.language.language_id);
            m_str_table.Init();
            Gdiplus::GdiplusStartupInput gdiplusStartupInput;
            GdiplusStartup(&m_gdiplusToken, &gdiplusStartupInput, NULL);
            DPIFromWindow(nullptr);
            INITCOMMONCONTROLSEX InitCtrls{ sizeof(InitCtrls), ICC_WIN95_CLASSES };
            InitCommonControlsEx(&InitCtrls);
            CDarkModeHelper::Init();
            CWinApp::InitInstance();
            m_render_test_exit_code = CPolishRenderTest::Run(polish_test_dir);
            return FALSE;
        }
    }

#ifndef _DEBUG
    MigrateFromTrafficMonitor();
#endif
    LoadGlobalConfig();

#ifdef _DEBUG
    m_config_dir = L".\\";
    m_skin_path = L".\\skins\\";
#else
    if (m_general_data.portable_mode)
        m_config_dir = m_module_dir;
    else
        m_config_dir = m_appdata_dir;
    m_skin_path = m_module_dir + L"skins\\";
#endif
    //AppData里面的程序配置文件路径
    m_config_path = m_config_dir + L"config.ini";
    m_history_traffic_path = m_config_dir + L"history_traffic.dat";
    m_log_path = m_config_dir + L"error.log";

    //#ifndef _DEBUG
    //  //原来的、程序所在目录下的配置文件的路径
    //  wstring config_path_old = m_module_dir + L"config.ini";
    //  wstring history_traffic_path_old = m_module_dir + L"history_traffic.dat";
    //  wstring log_path_old = m_module_dir + L"error.log";
    //  //如果程序所在目录下含有配置文件，则将其移动到AppData对应的目录下面
    //  CCommon::MoveAFile(config_path_old.c_str(), m_config_path.c_str());
    //  CCommon::MoveAFile(history_traffic_path_old.c_str(), m_history_traffic_path.c_str());
    //  CCommon::MoveAFile(log_path_old.c_str(), m_log_path.c_str());
    //#endif // !_DEBUG

    LoadLanguageConfig();

    //初始化界面语言
    CCommon::SetThreadLanguage(m_general_data.language.language_id);

    //初始化字符串资源
    m_str_table.Init();

    //Installer hooks: --set-autorun / --remove-autorun register or remove CheckIT's own sign-in task
    //(Task Scheduler, highest privileges) and the HKCU Run entry, then exit without starting the UI.
    if (wcsstr(m_lpCmdLine, L"--set-autorun") != nullptr)
    {
        SetAutoRunByTaskScheduler(true);
        return FALSE;
    }
    if (wcsstr(m_lpCmdLine, L"--remove-autorun") != nullptr)
    {
        delete_auto_start_task_for_this_user();
        CRegKey key;
        if (key.Open(HKEY_CURRENT_USER, _T("Software\\Microsoft\\Windows\\CurrentVersion\\Run")) == ERROR_SUCCESS)
            key.DeleteValue(APP_NAME);
        return FALSE;
    }

    //检查是否已有实例正在运行
    CIniHelper ini{ m_config_path };
    m_no_multistart_warning = ini.GetBool(_T("other"), _T("no_multistart_warning"), false);
    LPCTSTR mutex_name{};
#ifdef _DEBUG
    mutex_name = _T("CheckIT-Debug-v3SvFePe");
#else
    mutex_name = _T("CheckIT-tIgY01wemtL23IYZ");
#endif
    HANDLE hMutex = ::CreateMutex(NULL, TRUE, mutex_name);
    if (hMutex != NULL)
    {
        // GetLastError() must be read before any other API call changes it
        const bool already_exists = (GetLastError() == ERROR_ALREADY_EXISTS);
        bool took_over_previous = false;
        if (already_exists && wcsstr(m_lpCmdLine, L"--after-restart") != nullptr)
        {
            //"Restart as administrator": the previous instance is closing; wait for it to release the mutex
            const DWORD wait = ::WaitForSingleObject(hMutex, 15000);
            took_over_previous = (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED);
        }
        if (already_exists && !took_over_previous)
        {
            //char buff[128];
            //string cmd_line_str{ CCommon::UnicodeToStr(cmd_line.c_str()) };
            //sprintf_s(buff, "when_start=%d, m_no_multistart_warning=%d, cmd_line=%s", when_start, m_no_multistart_warning, cmd_line_str.c_str());
            //CCommon::WriteLog(buff, _T(".\\start.log"));
            if (!m_no_multistart_warning)
            {
                //查找已存在CheckIT进程的主窗口的句柄
                HWND exist_handel = ::FindWindow(APP_CLASS_NAME, NULL);
                if (exist_handel != NULL)
                {
                    //弹出“CheckIT已在运行”对话框
                    CAppAlreadyRuningDlg dlg(exist_handel);
                    dlg.DoModal();
                }
                else
                {
                    CheckitMessageBox(nullptr, CCommon::LoadText(IDS_AN_INSTANCE_RUNNING), MB_OK | MB_ICONINFORMATION);
                }
            }
            return FALSE;
        }
    }

    //初始化GDI+
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    GdiplusStartup(&m_gdiplusToken, &gdiplusStartupInput, NULL);

    //初始时使用屏幕DPI
    DPIFromWindow(nullptr);

    //载入插件
    LoadPluginDisabledSettings();
    m_plugins.LoadPlugins();

    //从ini文件载入设置
    LoadConfig();

    m_taskbar_default_style.LoadConfig();

    //SaveConfig();

    // 如果一个运行在 Windows XP 上的应用程序清单指定要
    // 使用 ComCtl32.dll 版本 6 或更高版本来启用可视化方式，
    //则需要 InitCommonControlsEx()。  否则，将无法创建窗口。
    INITCOMMONCONTROLSEX InitCtrls;
    InitCtrls.dwSize = sizeof(InitCtrls);
    // 将它设置为包括所有要在应用程序中使用的
    // 公共控件类。
    InitCtrls.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&InitCtrls);

    //Light/dark theme and high contrast state; dark context menus when apps use the dark mode
    CDarkModeHelper::Init();

    CWinApp::InitInstance();


    AfxEnableControlContainer();

    // 创建 shell 管理器，以防对话框包含
    // 任何 shell 树视图控件或 shell 列表视图控件。
    CShellManager* pShellManager = new CShellManager;

    // 激活“Windows Native”视觉管理器，以便在 MFC 控件中启用主题
    CMFCVisualManager::SetDefaultManager(RUNTIME_CLASS(CMFCVisualManagerWindows));

    // 标准初始化
    // 如果未使用这些功能并希望减小
    // 最终可执行文件的大小，则应移除下列
    // 不需要的特定初始化例程
    // 更改用于存储设置的注册表项
    // TODO: 应适当修改该字符串，
    // 例如修改为公司或组织名
    //SetRegistryKey(_T("应用程序向导生成的本地应用程序"));        //暂不使用注册表保存数据

    //启动时检查更新
    if (m_general_data.check_update_when_start)
    {
        CheckUpdateInThread(false);
    }

#ifndef WITHOUT_TEMPERATURE
    {
        WNDCLASSEXW wcex{ sizeof(wcex) };
        wcex.lpfnWndProc = PawnIoNotifyWndProc;
        wcex.hInstance = AfxGetInstanceHandle();
        wcex.lpszClassName = L"CheckITPawnIoNotifyWnd";
        ::RegisterClassExW(&wcex);
        s_hPawnIoNotifyWnd = ::CreateWindowExW(0, wcex.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wcex.hInstance, nullptr);
    }
    //检测是否安装.net framework 4.7.2
    if (!CWindowsSettingHelper::IsDotNetFramework4Point5Installed())
    {
        if (theApp.m_show_dot_net_notinstalled_tip)
        {
            if (CheckitAfxMessageBox(CCommon::LoadText(IDS_DOTNET_NOT_INSTALLED_TIP), MB_OKCANCEL | MB_ICONWARNING | MB_SETFOREGROUND) == IDCANCEL)       //点击“取消”不再提示
            {
                theApp.m_show_dot_net_notinstalled_tip = false;
                SaveConfig();
            }
        }
    }
    else
    {
        //如果没有开启任何一项的硬件监控，则不初始化OpenHardwareMonitor
        if (theApp.m_general_data.IsHardwareEnable(HI_CPU) || theApp.m_general_data.IsHardwareEnable(HI_GPU)
            || theApp.m_general_data.IsHardwareEnable(HI_HDD) || theApp.m_general_data.IsHardwareEnable(HI_MBD))
        {
            //启动初始化OpenHardwareMonitor的线程。由于OpenHardwareMonitor初始化需要一定的时间，为了防止启动时程序卡顿，将其放到后台线程中处理
            InitOpenHardwareLibInThread();
        }
    }
#endif

    //执行测试代码
#ifdef _DEBUG
    CTest::Test();
#endif

    SendSettingsToPlugin();

    CTrafficMonitorDlg dlg;
    m_pMainWnd = &dlg;
    INT_PTR nResponse = dlg.DoModal();
    if (nResponse == IDOK)
    {
        // TODO: 在此放置处理何时用
        //  “确定”来关闭对话框的代码
    }
    else if (nResponse == IDCANCEL)
    {
        // TODO: 在此放置处理何时用
        //  “取消”来关闭对话框的代码
    }
    else if (nResponse == -1)
    {
        TRACE(traceAppMsg, 0, "警告: 对话框创建失败，应用程序将意外终止。\n");
        TRACE(traceAppMsg, 0, "警告: 如果您在对话框上使用 MFC 控件，则无法 #define _AFX_NO_MFC_CONTROLS_IN_DIALOGS。\n");
    }

    // 删除上面创建的 shell 管理器。
    if (pShellManager != NULL)
    {
        delete pShellManager;
    }

#ifndef WITHOUT_TEMPERATURE
    if (s_hPawnIoNotifyWnd != NULL)
    {
        ::DestroyWindow(s_hPawnIoNotifyWnd);
        s_hPawnIoNotifyWnd = NULL;
    }
#endif

#ifndef _AFXDLL
    ControlBarCleanUp();
#endif

    // 由于对话框已关闭，所以将返回 FALSE 以便退出应用程序，
    //  而不是启动应用程序的消息泵。
    return FALSE;
}

void CTrafficMonitorApp::InitOpenHardwareLibInThread()
{
#ifndef WITHOUT_TEMPERATURE
    AfxBeginThread(InitOpenHardwareMonitorLibThreadFunc, NULL);
#endif
}


void CTrafficMonitorApp::UpdateOpenHardwareMonitorEnableState()
{
#ifndef WITHOUT_TEMPERATURE
    if (m_pMonitor != nullptr)
    {
        CSingleLock sync(&theApp.m_minitor_lib_critical, TRUE);
        m_pMonitor->SetCpuEnable(m_general_data.IsHardwareEnable(HI_CPU));
        m_pMonitor->SetGpuEnable(m_general_data.IsHardwareEnable(HI_GPU));
        m_pMonitor->SetHddEnable(m_general_data.IsHardwareEnable(HI_HDD));
        m_pMonitor->SetMainboardEnable(m_general_data.IsHardwareEnable(HI_MBD));
    }
#endif
}

//void CTrafficMonitorApp::UpdateTaskbarWndMenu()
//{
//    //获取“显示设置”子菜单
//    CMenu* pMenu = m_taskbar_menu.GetSubMenu(0)->GetSubMenu(5);
//    ASSERT(pMenu != nullptr);
//    if (pMenu != nullptr)
//    {
//        //将ID_SHOW_MEMORY_USAGE后面的所有菜单项删除
//        if (pMenu->GetMenuItemCount() > 4)
//        {
//            int start_pos = CCommon::GetMenuItemPosition(pMenu, ID_SHOW_MEMORY_USAGE) + 1;
//            while (pMenu->GetMenuItemCount() > start_pos)
//            {
//                pMenu->DeleteMenu(start_pos, MF_BYPOSITION);
//            }
//        }
//
//        //添加温度相关菜单项
//#ifndef WITHOUT_TEMPERATURE
//        if (m_general_data.IsHardwareEnable(HI_GPU))
//            pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_SHOW_GPU, CCommon::LoadText(IDS_GPU_USAGE));
//        if (m_general_data.IsHardwareEnable(HI_CPU))
//            pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_SHOW_CPU_TEMPERATURE, CCommon::LoadText(IDS_CPU_TEMPERATURE));
//        if (m_general_data.IsHardwareEnable(HI_GPU))
//            pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_SHOW_GPU_TEMPERATURE, CCommon::LoadText(IDS_GPU_TEMPERATURE));
//        if (m_general_data.IsHardwareEnable(HI_HDD))
//            pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_SHOW_HDD_TEMPERATURE, CCommon::LoadText(IDS_HDD_TEMPERATURE));
//        if (m_general_data.IsHardwareEnable(HI_MBD))
//            pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_SHOW_MAIN_BOARD_TEMPERATURE, CCommon::LoadText(IDS_MAINBOARD_TEMPERATURE));
//        if (m_general_data.IsHardwareEnable(HI_HDD))
//            pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_SHOW_HDD, CCommon::LoadText(IDS_HDD_USAGE));
//#endif
//
//        pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_SHOW_TOTAL_SPEED, CCommon::LoadText(IDS_TOTAL_NET_SPEED));
//
//        //添加插件菜单项
//        if (!m_plugins.GetPluginItems().empty())
//            pMenu->AppendMenu(MF_SEPARATOR);
//        int plugin_index = 0;
//        for (const auto& plugin_item : m_plugins.GetPluginItems())
//        {
//            pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_SHOW_PLUGIN_ITEM_START + plugin_index, plugin_item->GetItemName());
//            plugin_index++;
//        }
//    }
//}

bool CTrafficMonitorApp::IsForceShowNotifyIcon()
{
    return ((!m_cfg_data.m_show_task_bar_wnd /*|| m_win_version.IsWindows11OrLater()*/)
        && (m_cfg_data.m_hide_main_window || m_main_wnd_data.m_mouse_penetrate));    //如果没有显示任务栏窗口，且隐藏了主窗口或设置了鼠标穿透，则禁用“显示通知区图标”菜单项
}

std::wstring CTrafficMonitorApp::GetPlauginTooltipInfo() const
{
    std::wstring tip_info;
    for (const auto& item : m_plugins.GetPlugins())
    {
        if (item.plugin != nullptr && item.plugin->GetAPIVersion() >= 2)
        {
            std::wstring plugin_tooltip = item.plugin->GetTooltipInfo();
            CCommon::StringNormalize(plugin_tooltip);
            if (!plugin_tooltip.empty())
            {
                tip_info += L"\r\n";
                tip_info += plugin_tooltip.c_str();
            }
        }
    }
    return tip_info;
}

bool CTrafficMonitorApp::IsTaksbarItemDisplayed(CommonDisplayItem item) const
{
    if (m_taskbar_data.laptop_mode)
    {
        if (item.IsPlugin())
            return false;
        const DisplayItem type = item.ItemType();
        unsigned int bit = 0;
        bool has_configured = false;
        bool fallback = false;
        switch (type)
        {
        case TDI_CPU:
        case TDI_CPU_TEMP:
        case TDI_CPU_FREQ:
            bit = TaskBarSettingData::LAPTOP_ITEM_CPU;
            has_configured = m_taskbar_data.display_item.Contains(TDI_CPU) || m_taskbar_data.display_item.Contains(TDI_CPU_TEMP)
                || m_taskbar_data.display_item.Contains(TDI_CPU_FREQ);
            fallback = (type == TDI_CPU);
            break;
        case TDI_GPU_USAGE:
        case TDI_GPU_TEMP:
        case TDI_GPU_VRAM:
            bit = TaskBarSettingData::LAPTOP_ITEM_GPU;
            has_configured = m_taskbar_data.display_item.Contains(TDI_GPU_USAGE) || m_taskbar_data.display_item.Contains(TDI_GPU_TEMP)
                || m_taskbar_data.display_item.Contains(TDI_GPU_VRAM);
            fallback = (type == TDI_GPU_USAGE);
            break;
        case TDI_MEMORY:
            bit = TaskBarSettingData::LAPTOP_ITEM_RAM;
            has_configured = m_taskbar_data.display_item.Contains(TDI_MEMORY);
            fallback = (type == TDI_MEMORY);
            break;
        case TDI_MAIN_BOARD_TEMP:
            bit = TaskBarSettingData::LAPTOP_ITEM_BOARD;
            has_configured = m_taskbar_data.display_item.Contains(TDI_MAIN_BOARD_TEMP);
            fallback = (type == TDI_MAIN_BOARD_TEMP);
            break;
        case TDI_UP:
        case TDI_DOWN:
        case TDI_TOTAL_SPEED:
            bit = TaskBarSettingData::LAPTOP_ITEM_NET;
            has_configured = m_taskbar_data.display_item.Contains(TDI_UP) || m_taskbar_data.display_item.Contains(TDI_DOWN)
                || m_taskbar_data.display_item.Contains(TDI_TOTAL_SPEED);
            fallback = (type == TDI_UP || type == TDI_DOWN);
            break;
        default:
            return false;
        }
        if ((m_taskbar_data.EffectiveLaptopItems() & bit) == 0)
            return false;
        return has_configured ? m_taskbar_data.display_item.Contains(type) : fallback;
    }
    if (item.IsPlugin())
    {
        if (item.PluginItem() != nullptr)
            return m_taskbar_data.plugin_display_item.Contains(item.PluginItem()->GetItemId());
    }
    else
    {
        return m_taskbar_data.display_item.Contains(item.ItemType());
    }
    return false;
}

void CTrafficMonitorApp::SendSettingsToPlugin()
{
    for (const auto& plugin_info : m_plugins.GetPlugins())
    {
        if (plugin_info.plugin != nullptr && plugin_info.plugin->GetAPIVersion() >= 2)
        {
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_NAIN_WND_NET_SPEED_SHORT_MODE, std::to_wstring(m_main_wnd_data.speed_short_mode).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_MAIN_WND_SPERATE_WITH_SPACE, std::to_wstring(m_main_wnd_data.separate_value_unit_with_space).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_MAIN_WND_UNIT_BYTE, std::to_wstring(m_main_wnd_data.unit_byte).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_MAIN_WND_UNIT_SELECT, std::to_wstring(static_cast<int>(m_main_wnd_data.speed_unit)).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_MAIN_WND_NOT_SHOW_UNIT, std::to_wstring(m_main_wnd_data.hide_unit).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_MAIN_WND_NOT_SHOW_PERCENT, std::to_wstring(m_main_wnd_data.hide_percent).c_str());

            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_TASKBAR_WND_NET_SPEED_SHORT_MODE, std::to_wstring(m_taskbar_data.speed_short_mode).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_TASKBAR_WND_SPERATE_WITH_SPACE, std::to_wstring(m_taskbar_data.separate_value_unit_with_space).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_TASKBAR_WND_VALUE_RIGHT_ALIGN, std::to_wstring(m_taskbar_data.value_right_align).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_TASKBAR_WND_NET_SPEED_WIDTH, std::to_wstring(m_taskbar_data.digits_number).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_TASKBAR_WND_UNIT_BYTE, std::to_wstring(m_taskbar_data.unit_byte).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_TASKBAR_WND_UNIT_SELECT, std::to_wstring(static_cast<int>(m_taskbar_data.speed_unit)).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_TASKBAR_WND_NOT_SHOW_UNIT, std::to_wstring(m_taskbar_data.hide_unit).c_str());
            plugin_info.plugin->OnExtenedInfo(ITMPlugin::EI_TASKBAR_WND_NOT_SHOW_PERCENT, std::to_wstring(m_taskbar_data.hide_percent).c_str());
        }
    }
}

void CTrafficMonitorApp::UpdatePluginMenu(CMenu* pMenu, ITMPlugin* plugin, int plugin_cmd_start_index)
{
    if (pMenu != nullptr)
    {
        //删除菜单已经存在的插件命令
        while (pMenu->GetMenuItemCount() > plugin_cmd_start_index)
        {
            if (!pMenu->DeleteMenu(pMenu->GetMenuItemCount() - 1, MF_BYPOSITION))
                break;
        }
        //添加插件命令
        if (plugin != nullptr && plugin->GetAPIVersion() >= 5)
        {
            int plugin_cmd_count = plugin->GetCommandCount();
            //添加分隔符
            if (plugin_cmd_count > 0)
                pMenu->AppendMenu(MF_SEPARATOR);
            for (int i = 0; i < plugin_cmd_count; i++)
            {
                const wchar_t* cmd_name = plugin->GetCommandName(i);
                if (cmd_name != nullptr)
                {
                    pMenu->AppendMenu(MF_STRING | MF_ENABLED, ID_PLUGIN_COMMAND_START + i, cmd_name);
                    //添加命令图标
                    HICON cmd_icon = (HICON)plugin->GetCommandIcon(i);
                    CMenuIcon::AddIconToMenuItem(pMenu->GetSafeHmenu(), ID_PLUGIN_COMMAND_START + i, FALSE, cmd_icon);
                }
            }
        }
    }
}

void CTrafficMonitorApp::CheckWindows11Taskbar()
{
    // 在“Shell_TrayWnd”的子窗口找到类名为“Windows.UI.Composition.DesktopWindowContentBridge”的窗口则认为是Windows11的任务栏
    if (m_win_version.IsWindows11OrLater())
    {
        HWND hTaskbar = ::FindWindow(L"Shell_TrayWnd", NULL);
        m_is_windows11_taskbar = (::FindWindowExW(hTaskbar, 0, L"Windows.UI.Composition.DesktopWindowContentBridge", NULL) != NULL);
    }
    else
    {
        m_is_windows11_taskbar = false;
    }
}

bool CTrafficMonitorApp::DPIFromRect(const RECT& rect, UINT* out_dpi_x, UINT* out_dpi_y)
{
    HMONITOR h_current_monitor = ::MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST);
    HRESULT hr = m_dll_functions.GetDpiForMonitor(h_current_monitor, MDT_EFFECTIVE_DPI, out_dpi_x, out_dpi_y);
    return hr == S_OK;
}

unsigned int CTrafficMonitorApp::GetThemeColor() const
{
    return m_theme_color;
}

void CTrafficMonitorApp::SetThemeColor(COLORREF color)
{
    m_theme_color = color;
}

// CheckIT's own documents are local files (no network): docs\<name> next to the exe, or in the source tree above
// Bin\x64\Release. Opened with the app associated with the file type (.html: the default browser), otherwise with
// Notepad. Returns false when the file is not found; report_missing then also says so in a message box.
static bool OpenLocalDocument(const std::wstring& module_dir, const wchar_t* relative_path, bool report_missing = true)
{
    std::wstring dir = module_dir;
    for (int up = 0; up <= 4; up++)
    {
        while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/'))
            dir.pop_back();
        const std::wstring path = dir + L'\\' + relative_path;
        if (CCommon::FileExist(path.c_str()))
        {
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(NULL, L"open", path.c_str(), NULL, NULL, SW_SHOW)) <= 32)
                ShellExecuteW(NULL, L"open", L"notepad.exe", (L"\"" + path + L"\"").c_str(), NULL, SW_SHOW);
            return true;
        }
        const size_t slash = dir.find_last_of(L"\\/");
        if (slash == std::wstring::npos)
            break;
        dir.erase(slash);
    }
    if (!report_missing)
        return false;
    CString info = CCommon::LoadText(L"TXT_HELP_NOT_FOUND");
    info.Replace(L"<%file%>", relative_path);
    CheckitAfxMessageBox(info, MB_ICONINFORMATION | MB_OK);
    return false;
}

// The illustrated guide (docs\guide\index.html, offline, in the browser); the plain reference when it is missing
static void OpenGuide(const std::wstring& module_dir)
{
    if (!OpenLocalDocument(module_dir, L"docs\\guide\\index.html", false))
        OpenLocalDocument(module_dir, L"docs\\USER_GUIDE.md");
}

void CTrafficMonitorApp::OnHelp()
{
    OpenGuide(m_module_dir);
}


void CTrafficMonitorApp::OnFrequentyAskedQuestions()
{
    OpenGuide(m_module_dir);
}


void CTrafficMonitorApp::OnUpdateLog()
{
    OpenLocalDocument(m_module_dir, L"CHANGELOG.md");
}


int CTrafficMonitorApp::ExitInstance()
{
    // 释放GDI+
    if (m_gdiplusToken != 0)
        Gdiplus::GdiplusShutdown(m_gdiplusToken);

    //Write what the readings log still holds (ReadingsLog.h); nothing to do when logging is off
    CReadingsLogger::Instance().Shutdown();
    //Per-application usage: normally already stopped and saved by the main window (OnClose); idempotent
    CNetAppTracker::Instance().Shutdown();

    const int code = CWinApp::ExitInstance();
    return m_render_test ? m_render_test_exit_code : code;
}

int CTrafficMonitorApp::RunDetailDump(const std::wstring& config_path, const std::function<int()>& run)
{
    //Like RunRenderTest: the normal config.ini (or --config) is read, never written; logs go to %TEMP%
    if (!config_path.empty())
    {
        m_config_path = config_path;
        const size_t slash = config_path.find_last_of(L"\\/");
        m_config_dir = (slash == std::wstring::npos) ? m_module_dir : config_path.substr(0, slash + 1);
    }
    else
    {
        const wstring global_cfg_path{ m_module_dir + L"global_cfg.ini" };
        bool portable = !CCommon::FileExist((m_appdata_dir + L"config.ini").c_str());
        if (CCommon::FileExist(global_cfg_path.c_str()))
            portable = CIniHelper{ global_cfg_path }.GetBool(L"config", L"portable_mode", false);
        m_config_dir = portable ? m_module_dir : m_appdata_dir;
        m_config_path = m_config_dir + L"config.ini";
    }
    m_skin_path = m_module_dir + L"skins\\";
    m_history_traffic_path = m_config_dir + L"history_traffic.dat";
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    m_log_path = std::wstring(temp) + L"CheckIT-dump-details.log";

    LoadLanguageConfig();
    CCommon::SetThreadLanguage(m_general_data.language.language_id);
    m_str_table.Init();
    LoadConfig();
    m_taskbar_default_style.SetReadOnly();     //its destructor saves the presets: not here
    CWinApp::InitInstance();
    return run();
}

int CTrafficMonitorApp::RunRenderTest(const std::wstring& out_dir, const std::wstring& config_path, bool history_only)
{
    //The settings are read from the normal config.ini (portable or AppData, as InitInstance would choose), or from
    //--config; nothing is ever written to them. Logs (the width rule) go to the output folder.
    if (!config_path.empty())
    {
        m_config_path = config_path;
        const size_t slash = config_path.find_last_of(L"\\/");
        m_config_dir = (slash == std::wstring::npos) ? m_module_dir : config_path.substr(0, slash + 1);
    }
    else
    {
        const wstring global_cfg_path{ m_module_dir + L"global_cfg.ini" };
        bool portable = !CCommon::FileExist((m_appdata_dir + L"config.ini").c_str());
        if (CCommon::FileExist(global_cfg_path.c_str()))
            portable = CIniHelper{ global_cfg_path }.GetBool(L"config", L"portable_mode", false);
        m_config_dir = portable ? m_module_dir : m_appdata_dir;
        m_config_path = m_config_dir + L"config.ini";
    }
    m_skin_path = m_module_dir + L"skins\\";
    m_history_traffic_path.clear();
    m_log_path = CRenderTest::LogPath(out_dir);

    LoadLanguageConfig();
    CCommon::SetThreadLanguage(m_general_data.language.language_id);
    m_str_table.Init();

    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    GdiplusStartup(&m_gdiplusToken, &gdiplusStartupInput, NULL);
    DPIFromWindow(nullptr);
    LoadPluginDisabledSettings();
    m_plugins.LoadPlugins();
    LoadConfig();
    m_taskbar_default_style.SetReadOnly();     //its destructor saves the presets: not here
    m_taskbar_default_style.LoadConfig();

    INITCOMMONCONTROLSEX InitCtrls;
    InitCtrls.dwSize = sizeof(InitCtrls);
    InitCtrls.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&InitCtrls);
    CDarkModeHelper::Init();
    CWinApp::InitInstance();

    if (CSettingsRender::IsRequested())
        return CSettingsRender::Run(out_dir);
    if (CRenderTest::IsStylePreviewsRequested())
        return CRenderTest::RunStylePreviews(out_dir);
    return history_only ? CHistoryTrafficDlg::RunRenderHistory(out_dir) : CRenderTest::Run(out_dir);
}

int CTrafficMonitorApp::GetAPIVersion()
{
    return 1;
}

const wchar_t* CTrafficMonitorApp::GetVersion()
{
    return TRAFFICMONITOR_COMPAT_VERSION;
}

double CTrafficMonitorApp::GetMonitorValue(MonitorItem item)
{
    switch (item)
    {
    case MI_UP: return m_out_speed;
    case MI_DOWN: return m_in_speed;
    case MI_CPU: return m_cpu_usage;
    case MI_MEMORY: return m_memory_usage;
    case MI_GPU_USAGE: return m_gpu_usage;
    case MI_CPU_TEMP: return m_cpu_temperature;
    case MI_GPU_TEMP: return m_gpu_temperature;
    case MI_HDD_TEMP: return m_hdd_temperature;
    case MI_MAIN_BOARD_TEMP: return m_main_board_temperature;
    case MI_HDD_USAGE: return m_hdd_usage;
    case MI_CPU_FREQ: return m_cpu_freq;
    case MI_TODAY_UP_TRAFFIC: return m_today_up_traffic;
    case MI_TODAY_DOWN_TRAFFIC: return m_today_down_traffic;
    }
    return 0.0;
}

const wchar_t* CTrafficMonitorApp::GetMonitorValueString(MonitorItem item, int is_main_window)
{
    static CString str_value;
    if (item == MI_TODAY_UP_TRAFFIC)
    {
        str_value = CCommon::KBytesToString(theApp.m_today_up_traffic / 1024u);
    }
    else if (item == MI_TODAY_DOWN_TRAFFIC)
    {
        str_value = CCommon::KBytesToString(theApp.m_today_down_traffic / 1024u);
    }
    else
    {
        DisplayItem display_item{};
        switch (item)
        {
        case MI_UP: display_item = DisplayItem::TDI_UP; break;
        case MI_DOWN: display_item = DisplayItem::TDI_DOWN; break;
        case MI_CPU: display_item = DisplayItem::TDI_CPU; break;
        case MI_MEMORY: display_item = DisplayItem::TDI_MEMORY; break;
        case MI_GPU_USAGE: display_item = DisplayItem::TDI_GPU_USAGE; break;
        case MI_CPU_TEMP: display_item = DisplayItem::TDI_CPU_TEMP; break;
        case MI_GPU_TEMP: display_item = DisplayItem::TDI_GPU_TEMP; break;
        case MI_HDD_TEMP: display_item = DisplayItem::TDI_HDD_TEMP; break;
        case MI_MAIN_BOARD_TEMP: display_item = DisplayItem::TDI_MAIN_BOARD_TEMP; break;
        case MI_HDD_USAGE: display_item = DisplayItem::TDI_HDD_USAGE; break;
        case MI_CPU_FREQ: display_item = DisplayItem::TDI_CPU_FREQ; break;
        }
        str_value = CommonDisplayItem(display_item).GetItemValueText(is_main_window);
    }
    return str_value.GetString();
}

void CTrafficMonitorApp::ShowNotifyMessage(const wchar_t* strMsg)
{
    CTrafficMonitorDlg* pMainWnd = dynamic_cast<CTrafficMonitorDlg*>(m_pMainWnd);
    if (pMainWnd != nullptr)
    {
        pMainWnd->ShowNotifyTip(CCommon::LoadText(IDS_TRAFFICMONITOR_PLUGIN_NITIFICATION), strMsg);
    }
}

unsigned short CTrafficMonitorApp::GetLanguageId() const
{
    return m_general_data.language.language_id;
}

const wchar_t* CTrafficMonitorApp::GetPluginConfigDir() const
{
    static std::wstring config_dir;
    config_dir = m_config_dir;
    config_dir += L"plugins\\";
    return config_dir.c_str();
}

int CTrafficMonitorApp::GetDPI(DPIType type) const
{
    CTrafficMonitorDlg* pMainWnd = CTrafficMonitorDlg::Instance();
    switch (type)
    {
    case DPI_MAIN_WND:
        return m_dpi;
    case DPI_TASKBAR:
        if (pMainWnd != nullptr)
        {
            if (pMainWnd->IsTaskbarWndValid())
                return pMainWnd->GetTaskbarWindow()->GetDPI();
        }
        return m_dpi;
    }
    return 0;
}

void* CTrafficMonitorApp::GetMainWindowHwnd()
{
    return m_pMainWnd->GetSafeHwnd();
}

void* CTrafficMonitorApp::GetTaskbarWindowHwnd()
{
    return CTrafficMonitorDlg::Instance()->GetTaskbarWindow()->GetSafeHwnd();
}

const wchar_t* CTrafficMonitorApp::GetStringRes(const wchar_t* key, const wchar_t* section)
{
    return m_str_table.LoadText(key, section).c_str();
}
