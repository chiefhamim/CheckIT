#pragma once
#include "CommonData.h"
#include "SkinFile.h"

class CIniHelper;

class CSkinManager
{
public:
    void Init();
    void Reload();      // the skin list and every skin's own settings again (the settings app saved config.ini)
    static CSkinManager& Instance();
    std::wstring GetSkinName(int index) const;
    int FindSkinIndex(const std::wstring& skin_name) const;
    bool GetSkinSettingDataByIndex(int index, SkinSettingData& skin_data);
    const vector<wstring>& GetSkinNames() const;
    int Size() const;
    void AddSkinSettingData(const std::wstring& skin_name, const SkinSettingData& data);

    void Save();

    //从一个皮肤文件获取SkinSettingData对象
    static void SkinSettingDataFronSkin(SkinSettingData& skin_setting_data, const CSkinFile& skin_file);

    //去掉皮肤名称前面的斜杠
    static void SkinNameNormalize(std::wstring& skin_name);

    // The bundled skins once had Chinese folder names ("0默认皮肤", "皮肤01", ...); they ship with English names now.
    // The new folder name for an old one, or empty when the name is not one of them.
    static std::wstring LegacySkinNewName(const std::wstring& old_name);
    // The name a user sees for a skin folder: the folder name, or the English name of an old bundled folder
    static std::wstring SkinDisplayName(const std::wstring& folder);
    // A config.ini written before the rename: [config] skin_selected, [skins] skin_name_dark_mode / skin_name_light_mode
    // and the [skin_<name>] sections follow the renamed folders (only when the new folder exists in skin_dir).
    // A skin whose folder no longer exists falls back to Aurora (dark) / Daylight (light).
    // Changes the ini in memory; true when something changed (the caller saves it).
    static bool MigrateLegacySkinNames(CIniHelper& ini, const std::wstring& skin_dir);

private:
    CSkinManager()
    {}

private:
    vector<wstring> m_skins;    //储存皮肤文件的路径
    std::map<std::wstring, SkinSettingData> m_skin_setting_data_map;    //保存每个皮肤的字体、显示文本设置

    static CSkinManager m_instance;
    bool m_init{ false };
};

