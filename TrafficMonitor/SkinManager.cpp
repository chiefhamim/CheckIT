#include "stdafx.h"
#include "SkinManager.h"
#include "Common.h"
#include "TrafficMonitor.h"
#include "SettingsHelper.h"
#include "WindowsSettingHelper.h"

CSkinManager CSkinManager::m_instance;

const std::wstring SKIN_SETTINGS_PREFIX = L"skin_";

void CSkinManager::Init()
{
    if (!m_init)    //防止重复加载
    {
        //获取所有皮肤名称
        CCommon::GetFiles((theApp.m_skin_path + L"*").c_str(), [&](const wstring& file_name)
            {
                if (!CCommon::IsFolder(theApp.m_skin_path + file_name))
                    return;
                //An old bundled folder left behind by an update next to its renamed copy: list the skin once
                const std::wstring new_name = LegacySkinNewName(file_name);
                if (!new_name.empty() && CCommon::IsFolder(theApp.m_skin_path + new_name))
                    return;
                m_skins.push_back(file_name);
            });
        if (m_skins.empty())
            m_skins.push_back(L"");

        //载入所有皮肤的独立设置
        CSettingsHelper ini;
        std::vector<std::wstring> skin_data_app_names = ini.GetAllAppName(SKIN_SETTINGS_PREFIX);
        for (const std::wstring& skin_name : skin_data_app_names)
        {
            std::wstring app_name = SKIN_SETTINGS_PREFIX + skin_name;
            //判断皮肤是否存在
            if (std::find(m_skins.begin(), m_skins.end(), skin_name) != m_skins.end())
            {
                CSkinFile skin_file;
                if (!skin_file.Load(skin_name))
                    continue;
                //获取皮肤所有显示项目
                std::set<CommonDisplayItem> skin_all_items;
                skin_file.GetSkinDisplayItems(skin_all_items);

                SkinSettingData data;
                //文本颜色
                ini.LoadMainWndColors(app_name.c_str(), L"text_color", skin_all_items, data.text_colors, 16384); //根据皮肤是否存在来设置默认的文本颜色，皮肤文件不存在时文本颜色默认为白色
                data.specify_each_item_color = ini.GetBool(app_name.c_str(), L"specify_each_item_color", false);
                //字体
                FontInfo default_font{};
                default_font.name = theApp.m_str_table.GetLanguageInfo().default_font_name.c_str();
                default_font.size = 10;
                ini.LoadFontData(app_name.c_str(), data.font, default_font);
                //显示文本
                ini.LoadDisplayStr(app_name.c_str(), data.disp_str, true);
                ini.LoadPluginDisplayStr(app_name.c_str(), data.disp_str, true);

                m_skin_setting_data_map[skin_name] = data;
            }
        }
        m_init = true;
    }
}

void CSkinManager::Reload()
{
    m_skins.clear();
    m_skin_setting_data_map.clear();
    m_init = false;
    Init();
}

CSkinManager& CSkinManager::Instance()
{
    return m_instance;
}

std::wstring CSkinManager::GetSkinName(int index) const
{
    if (index >= 0 && index < static_cast<int>(m_skins.size()))
        return m_skins[index];
    else
        return std::wstring();
}

int CSkinManager::FindSkinIndex(const std::wstring& skin_name) const
{
    std::wstring _skin_name{ skin_name };
    SkinNameNormalize(_skin_name);
    for (size_t i{}; i < m_skins.size(); i++)
    {
        if (m_skins[i] == _skin_name)
            return static_cast<int>(i);
    }
    return 0;
}

bool CSkinManager::GetSkinSettingDataByIndex(int index, SkinSettingData& skin_data)
{
    std::wstring skin_name = GetSkinName(index);
    if (!skin_name.empty())
    {
        auto iter = m_skin_setting_data_map.find(skin_name);
        if (iter != m_skin_setting_data_map.end())
        {
            skin_data = iter->second;
            return true;
        }
    }
    return false;
}

const vector<wstring>& CSkinManager::GetSkinNames() const
{
    return m_skins;
}

int CSkinManager::Size() const
{
    return static_cast<int>(m_skins.size());
}

void CSkinManager::AddSkinSettingData(const std::wstring& skin_name, const SkinSettingData& data)
{
    m_skin_setting_data_map[skin_name] = data;
}

void CSkinManager::Save()
{
    //保存所有皮肤的独立配置
    CSettingsHelper ini;
    for (const auto& data : m_skin_setting_data_map)
    {
        std::wstring app_name = SKIN_SETTINGS_PREFIX + data.first;
        //文本颜色
        ini.SaveMainWndColors(app_name.c_str(), L"text_color", data.second.text_colors);
        ini.WriteBool(app_name.c_str(), L"specify_each_item_color", data.second.specify_each_item_color);
        //字体
        ini.SaveFontData(app_name.c_str(), data.second.font);
        //显示文本
        ini.SaveDisplayStr(app_name.c_str(), data.second.disp_str);
        ini.SavePluginDisplayStr(app_name.c_str(), data.second.disp_str);
    }

    //移除不存在的皮肤配置
    //获取所有皮肤配置段
    auto all_skin_section = ini.GetAllAppName(SKIN_SETTINGS_PREFIX);
    for (const auto& skin_name : all_skin_section)
    {
        //判断皮肤配置是否存在
        auto iter = m_skin_setting_data_map.find(skin_name);
        //如果皮肤配置不存在，则将它从ini文件中移除
        if (iter == m_skin_setting_data_map.end())
        {
            ini.RemoveSection(SKIN_SETTINGS_PREFIX + skin_name);
        }
    }

    ini.Save();
}

void CSkinManager::SkinSettingDataFronSkin(SkinSettingData& skin_setting_data, const CSkinFile& skin_file)
{
    //获取皮肤所有显示项目
    std::set<CommonDisplayItem> skin_all_items;
    skin_file.GetSkinDisplayItems(skin_all_items);
    //获取皮肤的文字颜色
    skin_setting_data.specify_each_item_color = skin_file.GetSkinInfo().specify_each_item_color;
    int i{};

    for (const auto& item : skin_all_items)
    {
        skin_setting_data.text_colors[item] = skin_file.GetSkinInfo().TextColor(i);
        i++;
    }
    //获取皮肤的字体
    if (!skin_file.GetSkinInfo().font_info.name.IsEmpty())
    {
        skin_setting_data.font = skin_file.GetSkinInfo().font_info;
    }
    else
    {
        skin_setting_data.font.name = theApp.m_str_table.GetLanguageInfo().default_font_name.c_str();
        skin_setting_data.font.size = 10;
    }
    if (skin_file.GetSkinInfo().font_info.size >= MIN_FONT_SIZE && skin_file.GetSkinInfo().font_info.size <= MAX_FONT_SIZE)
        skin_setting_data.font.size = skin_file.GetSkinInfo().font_info.size;

    //获取项目的显示文本
    if (!skin_file.GetLayoutInfo().no_label)
    {
        if (!skin_file.GetSkinInfo().display_text.IsInvalid())
        {
            for (const auto& display_item : skin_all_items)
                skin_setting_data.disp_str.Get(display_item) = skin_file.GetSkinInfo().display_text.GetConst(display_item);
        }
        //获取皮肤默认的显示文本
        else
        {
            //获取所有显示项目的默认显示文本
            for (const auto& display_item : skin_all_items)
                skin_setting_data.disp_str.Get(display_item) = display_item.DefaultString(true);
        }
    }
}

namespace
{
    // The bundled skins: their folder names before CheckIT and now
    struct LegacySkinName { const wchar_t* old_name; const wchar_t* new_name; };
    const LegacySkinName LEGACY_SKIN_NAMES[]
    {
        { L"0默认皮肤", L"Classic" },
        { L"默认皮肤2", L"Classic 2" },
        { L"皮肤01", L"Blossom Pink" },
        { L"皮肤02", L"Ice Blue" },
        { L"皮肤03", L"Night Lake" },
        { L"皮肤04", L"Blue Light" },
        { L"皮肤05", L"Cherry Blossom" },
        { L"皮肤06", L"Starry Space" },
        { L"皮肤07", L"Color Tiles" },
        { L"皮肤08", L"Night Cat" },
        { L"皮肤09", L"Spring Meadow" },
        { L"皮肤10", L"Icons" },
        { L"皮肤10（竖排）", L"Icons (vertical)" },
        { L"皮肤11", L"Metro Tiles" },
        { L"皮肤12", L"Slate" },          // not bundled any more; older installs may still have it
    };
}

std::wstring CSkinManager::LegacySkinNewName(const std::wstring& old_name)
{
    for (const auto& name : LEGACY_SKIN_NAMES)
    {
        if (old_name == name.old_name)
            return name.new_name;
    }
    return std::wstring();
}

std::wstring CSkinManager::SkinDisplayName(const std::wstring& folder)
{
    const std::wstring new_name = LegacySkinNewName(folder);
    if (!new_name.empty())
        return new_name;
    if (folder == L"xml_test")
        return L"XML sample";
    return folder;
}

bool CSkinManager::MigrateLegacySkinNames(CIniHelper& ini, const std::wstring& skin_dir)
{
    bool changed = false;
    //CheckIT ships only Aurora (dark) and Daylight (light). A saved skin whose folder is gone (one of the old bundled
    //skins, under its old Chinese or its English name) falls back to them; skins the user added keep working.
    const bool light_mode = CWindowsSettingHelper::IsWindows10LightTheme();
    auto migrate_value = [&](const wchar_t* section, const wchar_t* key, const wchar_t* fallback)
    {
        std::wstring value;
        if (!ini.GetString(section, key, value))
            return;
        //Older versions wrote ".\skins\<name>" or "\<name>"
        if (value.substr(0, 8) == L".\\skins\\")
            value = value.substr(7);
        SkinNameNormalize(value);
        const std::wstring new_name = LegacySkinNewName(value);
        if (!new_name.empty() && CCommon::IsFolder(skin_dir + new_name))
        {
            ini.WriteString(section, key, new_name);
            changed = true;
        }
        else if ((value.empty() || !CCommon::IsFolder(skin_dir + value)) && CCommon::IsFolder(skin_dir + fallback))
        {
            ini.WriteString(section, key, fallback);
            changed = true;
        }
    };
    migrate_value(L"config", L"skin_selected", light_mode ? L"Daylight" : L"Aurora");
    migrate_value(L"skins", L"skin_name_dark_mode", L"Aurora");
    migrate_value(L"skins", L"skin_name_light_mode", L"Daylight");
    //Each skin's own font, colours and labels
    for (const auto& name : LEGACY_SKIN_NAMES)
    {
        if (CCommon::IsFolder(skin_dir + name.new_name)
            && ini.RenameSection(SKIN_SETTINGS_PREFIX + name.old_name, SKIN_SETTINGS_PREFIX + name.new_name))
            changed = true;
    }
    return changed;
}

void CSkinManager::SkinNameNormalize(std::wstring& skin_name)
{
    //如果名称前面有斜杠，则将它去掉
    if (!skin_name.empty() && (skin_name[0] == L'\\' || skin_name[0] == L'/'))
    {
        skin_name = skin_name.substr(1);
    }

}
