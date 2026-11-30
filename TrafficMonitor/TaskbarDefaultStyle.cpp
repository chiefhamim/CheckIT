#include "stdafx.h"
#include "TaskbarDefaultStyle.h"
#include "SettingsHelper.h"
#include "TrafficMonitor.h"
#include "WindowsSettingHelper.h"

CTaskbarDefaultStyle::CTaskbarDefaultStyle()
{
}

CTaskbarDefaultStyle::~CTaskbarDefaultStyle()
{
	SaveConfig();
}

void CTaskbarDefaultStyle::LoadConfig()
{
    CSettingsHelper ini;
    for (int i = 0; i < TASKBAR_DEFAULT_STYLE_NUM; i++)
	{
        COLORREF default_text_color = (TASKBAR_DEFAULT_LIGHT_STYLE(i) ? RGB(0, 0, 0) : RGB(255, 255, 255));
        COLORREF darkmode_default_back_color = 0;
        if (theApp.m_win_version.IsWindows8Or8point1())
            darkmode_default_back_color = RGB(0, 0, 1);
        COLORREF default_back_color = (TASKBAR_DEFAULT_LIGHT_STYLE(i) ? RGB(210, 210, 211) : darkmode_default_back_color);
        COLORREF default_transparent_color = (TASKBAR_DEFAULT_LIGHT_STYLE(i) ? RGB(210, 210, 211) : darkmode_default_back_color);
        COLORREF default_status_bar_color = (TASKBAR_DEFAULT_LIGHT_STYLE(i) ? RGB(165, 165, 165) : 0x005A5A5A);
        wchar_t buff[64];
        swprintf_s(buff, L"default%d_", i + 1);
        wstring key_name = buff;

        bool specify_each_item_color_default = false;
        //为预设2和预设3设置默认的文本颜色
        if (i == 1)
        {
            const wchar_t* str_default_text_color = L"4574711,16777215,5107653,16777215,16632499,16777215,16494036,16777215,14601983,16777215,16760992,10221779,13425662,16777215,4574711,16777215,";
            ini.LoadTaskbarWndColors(L"taskbar_default_style", (key_name + L"text_color").c_str(), m_default_style[i].text_colors, str_default_text_color);
            specify_each_item_color_default = true;
        }
        else if (i == 2)
        {
            const wchar_t* str_default_text_color = L"31957,0,2533120,0,13857281,0,14354551,0,1145775,0,4328380,0,167504,0,31957,0,";
            ini.LoadTaskbarWndColors(L"taskbar_default_style", (key_name + L"text_color").c_str(), m_default_style[i].text_colors, str_default_text_color);
            specify_each_item_color_default = true;
        }
        else if (i == TASKBAR_VIVID_DARK_STYLE_INDEX || i == TASKBAR_VIVID_LIGHT_STYLE_INDEX)
        {
            //"Vivid" presets: per-metric label colours, white / near-black values, transparent background
            bool light = (i == TASKBAR_VIVID_LIGHT_STYLE_INDEX);
            TaskBarStyleData vivid_style;
            GetVividStyle(light, vivid_style);
            ini.LoadTaskbarWndColors(L"taskbar_default_style", (key_name + L"text_color").c_str(), m_default_style[i].text_colors, GetVividTextColorString(light).c_str());
            MigrateVividColors(m_default_style[i].text_colors);
            default_back_color = vivid_style.back_color;
            default_transparent_color = vivid_style.transparent_color;
            default_status_bar_color = vivid_style.status_bar_color;
            specify_each_item_color_default = true;
        }
        else
        {
            ini.LoadTaskbarWndColors(L"taskbar_default_style", (key_name + L"text_color").c_str(), m_default_style[i].text_colors, default_text_color);
        }
        m_default_style[i].back_color = ini.GetInt(L"taskbar_default_style", (key_name + L"back_color").c_str(), default_back_color);
        m_default_style[i].transparent_color = ini.GetInt(L"taskbar_default_style", (key_name + L"transparent_color").c_str(), default_transparent_color);
        m_default_style[i].status_bar_color = ini.GetInt(L"taskbar_default_style", (key_name + L"status_bar_color").c_str(), default_status_bar_color);
        m_default_style[i].specify_each_item_color = ini.GetBool(L"taskbar_default_style", (key_name + L"specify_each_item_color").c_str(), specify_each_item_color_default);
	}
}

void CTaskbarDefaultStyle::SaveConfig() const
{
    if (m_read_only)
        return;
    CSettingsHelper ini;
    for (int i = 0; i < TASKBAR_DEFAULT_STYLE_NUM; i++)
	{
		wchar_t buff[64];
		swprintf_s(buff, L"default%d_", i + 1);
		wstring key_name = buff;
        if (IsTaskBarStyleDataValid(m_default_style[i]))           //保存前检查当前颜色预设是否有效
        {
            ini.SaveTaskbarWndColors(L"taskbar_default_style", (key_name + L"text_color").c_str(), m_default_style[i].text_colors);
            ini.WriteInt(L"taskbar_default_style", (key_name + L"back_color").c_str(), m_default_style[i].back_color);
            ini.WriteInt(L"taskbar_default_style", (key_name + L"transparent_color").c_str(), m_default_style[i].transparent_color);
            ini.WriteInt(L"taskbar_default_style", (key_name + L"status_bar_color").c_str(), m_default_style[i].status_bar_color);
            ini.WriteBool(L"taskbar_default_style", (key_name + L"specify_each_item_color").c_str(), m_default_style[i].specify_each_item_color);
        }
        else
        {
            //写入日志
            CString log_str;
            log_str.Format(_T("在保存预设%d时检测到背景色和文字颜色都为黑色，该预设未被保存。"), i);
            CCommon::WriteLog(log_str, theApp.m_log_path.c_str());
            return;
        }
	}
	ini.Save();
}

void CTaskbarDefaultStyle::ApplyDefaultStyle(int index, TaskBarSettingData & data) const
{
    /*if (index == TASKBAR_DEFAULT_LIGHT_STYLE_INDEX)
    {
        ApplyDefaultLightStyle(data);
    }
    else */if (index >= 0 && index < TASKBAR_DEFAULT_STYLE_NUM)
	{
        if (!IsTaskBarStyleDataValid(m_default_style[index]))
            return;

        data.text_colors = m_default_style[index].text_colors;
        MigrateVividColors(data.text_colors);     //presets saved with the old Vivid palette
		data.back_color = m_default_style[index].back_color;
		data.transparent_color = m_default_style[index].transparent_color;
		data.status_bar_color = m_default_style[index].status_bar_color;
		data.specify_each_item_color = m_default_style[index].specify_each_item_color;
		if (data.transparent_color == data.back_color)
		{
			CCommon::TransparentColorConvert(data.back_color);
			CCommon::TransparentColorConvert(data.transparent_color);
		}
	}
}

//void CTaskbarDefaultStyle::ApplyDefaultLightStyle(TaskBarSettingData& data)
//{
//	for (auto& item : data.text_colors)
//    {
//        item.second.label = RGB(0, 0, 0);
//        item.second.value = RGB(0, 0, 0);
//    }
//	data.back_color = RGB(210, 210, 211);
//	data.transparent_color = RGB(210, 210, 211);
//	data.status_bar_color = RGB(165, 165, 165);
//}

void CTaskbarDefaultStyle::ModifyDefaultStyle(int index, TaskBarSettingData & data)
{
	if (index < 0 || index >= TASKBAR_DEFAULT_STYLE_NUM)
		return;

    m_default_style[index].text_colors = data.text_colors;
	m_default_style[index].back_color = data.back_color;
	m_default_style[index].transparent_color = data.transparent_color;
	m_default_style[index].status_bar_color = data.status_bar_color;
	m_default_style[index].specify_each_item_color = data.specify_each_item_color;
}

bool CTaskbarDefaultStyle::IsTaskBarStyleDataValid(const TaskBarStyleData& data)
{
    for (const auto& item : data.text_colors)
    {
        if (item.second.label != data.back_color || item.second.value != data.back_color)
            return true;
    }
    return false;     //如果文本颜色全部等于背景颜色，则该颜色预设无效
}


/////////////////////////////////////////////////////////////////////////////
// "Vivid" colour style

COLORREF CTaskbarDefaultStyle::GetVividMetricColor(const CommonDisplayItem& item, bool light)
{
    //Text-safe palette: the light variant is used on light taskbars, the dark variant on dark ones
    //Upload/download keep the classic TrafficMonitor gold and orange-red (#FFC000 / #FF4200); darker on light taskbars
    //Refined v1.2 (Figma "refined accent/*"): softer, equally weighted accents that sit well on dark and light taskbars
    const COLORREF upload = light ? RGB(0x94, 0x60, 0x00) : RGB(0xF2, 0xC1, 0x4E);
    const COLORREF download = light ? RGB(0xB2, 0x47, 0x0F) : RGB(0xF4, 0x8A, 0x55);
    //Brand colours of the parts in this PC: AMD red (CPU), T-FORCE logo red (RAM), NVIDIA green (GPU); darker on light taskbars
    const COLORREF cpu = light ? RGB(0xC4, 0x2B, 0x33) : RGB(0xF0, 0x64, 0x6C);
    const COLORREF memory = light ? RGB(0x1F, 0x5F, 0xD6) : RGB(0x69, 0xA3, 0xF8);     //blue (user choice), not T-FORCE red
    const COLORREF temperature = light ? RGB(0xC2, 0x41, 0x0C) : RGB(0xFB, 0x92, 0x3C);
    const COLORREF gpu = light ? RGB(0x3F, 0x7A, 0x12) : RGB(0x9C, 0xCB, 0x52);
    const COLORREF disk = light ? RGB(0x0F, 0x76, 0x6E) : RGB(0x2D, 0xD4, 0xBF);
    if (item.IsPlugin())
        return cpu;
    switch (item.ItemType())
    {
    case TDI_UP: return upload;
    case TDI_DOWN: case TDI_TOTAL_SPEED: case TDI_TODAY_TRAFFIC: return download;
    case TDI_CPU: case TDI_CPU_FREQ: return cpu;
    case TDI_MEMORY: return memory;
    case TDI_GPU_USAGE: return gpu;
    case TDI_HDD_USAGE: return disk;
    case TDI_CPU_TEMP: case TDI_GPU_TEMP: case TDI_HDD_TEMP: case TDI_MAIN_BOARD_TEMP: return temperature;
    default: return cpu;
    }
}

// The Vivid palette before refined v1.2: configs saved with it are moved to the refined colours (MigrateVividColors)
static COLORREF LegacyVividMetricColor(const CommonDisplayItem& item, bool light)
{
    const COLORREF cpu = light ? RGB(0xC0, 0x10, 0x1A) : RGB(0xED, 0x1C, 0x24);
    if (item.IsPlugin())
        return cpu;
    switch (item.ItemType())
    {
    case TDI_UP: return light ? RGB(0xA1, 0x62, 0x07) : RGB(0xFF, 0xC0, 0x00);
    case TDI_DOWN: case TDI_TOTAL_SPEED: case TDI_TODAY_TRAFFIC: return light ? RGB(0xC4, 0x3C, 0x00) : RGB(0xFF, 0x42, 0x00);
    case TDI_CPU: case TDI_CPU_FREQ: return cpu;
    case TDI_MEMORY: return light ? RGB(0x1D, 0x4E, 0xD8) : RGB(0x3B, 0x82, 0xF6);
    case TDI_GPU_USAGE: return light ? RGB(0x4A, 0x78, 0x00) : RGB(0x76, 0xB9, 0x00);
    case TDI_HDD_USAGE: return light ? RGB(0x0F, 0x76, 0x6E) : RGB(0x2D, 0xD4, 0xBF);
    case TDI_CPU_TEMP: case TDI_GPU_TEMP: case TDI_HDD_TEMP: case TDI_MAIN_BOARD_TEMP: return light ? RGB(0xC2, 0x41, 0x0C) : RGB(0xFB, 0x92, 0x3C);
    default: return cpu;
    }
}

bool CTaskbarDefaultStyle::MigrateVividColors(std::map<CommonDisplayItem, TaskbarItemColor>& colors)
{
    //Only colours that are exactly the old preset change; anything the user picked stays
    bool changed = false;
    for (auto& entry : colors)
    {
        for (bool light : { false, true })
        {
            const COLORREF legacy_value = light ? RGB(0x16, 0x16, 0x1D) : RGB(0xFF, 0xFF, 0xFF);
            if (entry.second.label != LegacyVividMetricColor(entry.first, light))
                continue;
            entry.second.label = GetVividLabelColor(entry.first, light);
            if (entry.second.value == legacy_value)
                entry.second.value = GetVividItemValueColor(entry.first, light);
            changed = true;
            break;
        }
    }
    return changed;
}

COLORREF CTaskbarDefaultStyle::GetVividLabelColor(const CommonDisplayItem& item, bool light)
{
    //Refined Classic: the device labels keep their accent; the temperature labels under them are neutral (text/tertiary)
    if (!item.IsPlugin())
    {
        switch (item.ItemType())
        {
        case TDI_CPU_TEMP: case TDI_GPU_TEMP: case TDI_HDD_TEMP: case TDI_MAIN_BOARD_TEMP:
            return light ? RGB(0x86, 0x86, 0x86) : RGB(0x94, 0x94, 0x94);
        default: break;
        }
    }
    return GetVividMetricColor(item, light);
}

COLORREF CTaskbarDefaultStyle::GetVividItemValueColor(const CommonDisplayItem& item, bool light)
{
    //Refined Classic: temperatures in the secondary text colour, network speeds in their arrow colour
    if (!item.IsPlugin())
    {
        switch (item.ItemType())
        {
        case TDI_UP: case TDI_DOWN: case TDI_TOTAL_SPEED: return GetVividMetricColor(item, light);
        case TDI_CPU_TEMP: case TDI_GPU_TEMP: case TDI_HDD_TEMP: case TDI_MAIN_BOARD_TEMP:
            return light ? RGB(0x5F, 0x5F, 0x5F) : RGB(0xC8, 0xC8, 0xC8);
        default: break;
        }
    }
    return GetVividValueColor(light);
}

COLORREF CTaskbarDefaultStyle::GetVividValueColor(bool light)
{
    return light ? RGB(0x1A, 0x1A, 0x1A) : RGB(0xFF, 0xFF, 0xFF);
}

void CTaskbarDefaultStyle::GetVividStyle(bool light, TaskBarStyleData& data)
{
    data.text_colors.clear();
    for (const auto& item : theApp.m_plugins.AllDisplayItemsWithPlugins())
    {
        data.text_colors[item].label = GetVividLabelColor(item, light);
        data.text_colors[item].value = GetVividItemValueColor(item, light);
    }
    //Transparent background (transparent colour == background colour). The colour is only the colour key of the
    //GDI renderer; it is close to the Windows taskbar colour so anti-aliased edges blend well.
    if (light)
    {
        data.back_color = RGB(243, 243, 244);
    }
    else
    {
        data.back_color = 0;
        if (theApp.m_win_version.IsWindows8Or8point1())
            data.back_color = RGB(0, 0, 1);
    }
    data.transparent_color = data.back_color;
    data.status_bar_color = GetVividMetricColor(TDI_DOWN, light);
    data.specify_each_item_color = true;
}

std::wstring CTaskbarDefaultStyle::GetVividTextColorString(bool light)
{
    //Same order as CSettingsHelper::LoadTaskbarWndColors: "label,value," for each item
    std::wstring str;
    for (const auto& item : theApp.m_plugins.AllDisplayItemsWithPlugins())
    {
        str += std::to_wstring(GetVividLabelColor(item, light));
        str += L',';
        str += std::to_wstring(GetVividItemValueColor(item, light));
        str += L',';
    }
    return str;
}

CString CTaskbarDefaultStyle::GetStyleName(int index)
{
    CString name;
    name.Format(_T("%s %d"), CCommon::LoadText(IDS_PRESET).GetString(), index + 1);
    if (index == TASKBAR_VIVID_DARK_STYLE_INDEX)
        name += _T(": ") + CCommon::LoadText(L"TXT_PRESET_VIVID_DARK");
    else if (index == TASKBAR_VIVID_LIGHT_STYLE_INDEX)
        name += _T(": ") + CCommon::LoadText(L"TXT_PRESET_VIVID_LIGHT");
    return name;
}

static int CALLBACK FontFamilyFoundProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lParam)
{
    *reinterpret_cast<bool*>(lParam) = true;
    return 0;   //one match is enough
}

CString CTaskbarDefaultStyle::GetDefaultFontName(const CString& language_default_font)
{
    //Only replace Segoe UI: other languages default to a font that covers their script
    if (language_default_font.CompareNoCase(_T("Segoe UI")) != 0)
        return language_default_font;
    const wchar_t* variable_font_name = L"Segoe UI Variable Text";      //Windows 11 UI font
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(lf.lfFaceName, variable_font_name);
    bool found{ false };
    HDC hdc = ::GetDC(NULL);
    if (hdc != NULL)
    {
        ::EnumFontFamiliesExW(hdc, &lf, FontFamilyFoundProc, reinterpret_cast<LPARAM>(&found), 0);
        ::ReleaseDC(NULL, hdc);
    }
    return found ? CString(variable_font_name) : language_default_font;
}
